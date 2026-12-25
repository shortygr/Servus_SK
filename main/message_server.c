#include "message_server.h"

#include <errno.h>
#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cJSON.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "message_data.h"
#include "ui_menu.h"

#define PASSWORD_FILE MOUNT_POINT "/wifi_password.txt"
#define TEMP_FILE MOUNT_POINT "/message-write.tmp"
#define BACKUP_FILE MOUNT_POINT "/message-write.bak"
#define MAX_JSON_SIZE (64 * 1024)
#define EDITOR_ORIGIN "http://192.168.4.1"
#define EMOJI_PNG_DIR MOUNT_POINT "/emojis/png"
#define EMOJI_BIN_DIR MOUNT_POINT "/emojis/bin"

static const char *TAG = "message_server";
extern const uint8_t editor_start[] asm("_binary_message_editor_html_start");
extern const uint8_t editor_end[] asm("_binary_message_editor_html_end");

static void log_network_heap(const char *stage)
{
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI(TAG, "%s: internal heap free=%zu, largest=%zu, minimum=%zu; PSRAM free=%zu",
             stage, heap_caps_get_free_size(caps), heap_caps_get_largest_free_block(caps),
             heap_caps_get_minimum_free_size(caps), heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

static esp_err_t file_exists(const char *path, bool *exists)
{
    struct stat st;
    if (stat(path, &st) == 0) {
        *exists = true;
        return ESP_OK;
    }
    if (errno == ENOENT) {
        *exists = false;
        return ESP_OK;
    }
    ESP_LOGE(TAG, "Cannot inspect %s: %s", path, strerror(errno));
    return ESP_FAIL;
}

esp_err_t message_server_recover(void)
{
    bool original, backup;
    ESP_RETURN_ON_ERROR(file_exists(MESSAGE_FILE, &original), TAG, "Cannot inspect messages");
    ESP_RETURN_ON_ERROR(file_exists(BACKUP_FILE, &backup), TAG, "Cannot inspect backup");
    if (backup) {
        if (original) {
            if (remove(BACKUP_FILE) != 0) {
                ESP_LOGE(TAG, "Cannot remove message backup: %s", strerror(errno));
                return ESP_FAIL;
            }
        } else if (rename(BACKUP_FILE, MESSAGE_FILE) != 0) {
            ESP_LOGE(TAG, "Cannot restore message backup: %s", strerror(errno));
            return ESP_FAIL;
        } else {
            ESP_LOGW(TAG, "Restored messages after an interrupted write");
        }
    }
    return ESP_OK;
}

static bool valid_messages(const char *json, size_t length)
{
    if (memchr(json, '\0', length) != NULL) {
        return false;
    }
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(json, length + 1, &end, true);
    if (!root) {
        return false;
    }
    bool valid = message_document_valid(root);
    cJSON_Delete(root);
    return valid;
}

static esp_err_t read_messages(char **out, size_t *length)
{
    *out = NULL;
    FILE *file = fopen(MESSAGE_FILE, "rb");
    if (!file) {
        ESP_LOGE(TAG, "Cannot open %s: %s", MESSAGE_FILE, strerror(errno));
        return ESP_FAIL;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        ESP_LOGE(TAG, "Cannot seek messages");
        fclose(file);
        return ESP_FAIL;
    }
    long size = ftell(file);
    if (size <= 0 || size > MAX_JSON_SIZE || fseek(file, 0, SEEK_SET) != 0) {
        ESP_LOGE(TAG, "Invalid message file size or seek failure: %ld", size);
        fclose(file);
        return ESP_FAIL;
    }
    char *data = malloc((size_t)size + 1);
    if (!data) {
        ESP_LOGE(TAG, "Cannot allocate message buffer");
        fclose(file);
        return ESP_ERR_NO_MEM;
    }
    size_t read = fread(data, 1, (size_t)size, file);
    int close_result = fclose(file);
    if (read != (size_t)size || close_result != 0) {
        ESP_LOGE(TAG, "Cannot read message file completely");
        free(data);
        return ESP_FAIL;
    }
    data[read] = '\0';
    if (!valid_messages(data, read)) {
        ESP_LOGE(TAG, "Invalid message JSON");
        free(data);
        return ESP_FAIL;
    }
    *out = data;
    *length = read;
    return ESP_OK;
}

static void message_etag(const char *data, size_t length, char out[19])
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < length; i++) {
        hash ^= (unsigned char)data[i];
        hash *= UINT64_C(1099511628211);
    }
    snprintf(out, 19, "\"%016" PRIx64 "\"", hash);
}

static esp_err_t save_messages(const char *data, size_t length)
{
    FILE *file = fopen(TEMP_FILE, "wb");
    if (!file) {
        ESP_LOGE(TAG, "Cannot create temporary message file: %s", strerror(errno));
        return ESP_FAIL;
    }
    bool failed = fwrite(data, 1, length, file) != length;
    if (fflush(file) != 0 || fsync(fileno(file)) != 0) {
        failed = true;
    }
    if (fclose(file) != 0) {
        failed = true;
    }
    if (failed) {
        ESP_LOGE(TAG, "Cannot write temporary message file");
        return ESP_FAIL;
    }
    if (rename(MESSAGE_FILE, BACKUP_FILE) != 0) {
        ESP_LOGE(TAG, "Cannot back up messages: %s", strerror(errno));
        return ESP_FAIL;
    }
    if (rename(TEMP_FILE, MESSAGE_FILE) != 0) {
        ESP_LOGE(TAG, "Cannot replace messages: %s", strerror(errno));
        if (rename(BACKUP_FILE, MESSAGE_FILE) != 0) {
            ESP_LOGE(TAG, "Cannot restore message backup: %s", strerror(errno));
        }
        return ESP_FAIL;
    }
    if (remove(BACKUP_FILE) != 0) {
        ESP_LOGW(TAG, "Cannot remove message backup: %s", strerror(errno));
    }
    return ESP_OK;
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *message)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, message);
}

static esp_err_t editor_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)editor_start, editor_end - editor_start - 1);
}

static esp_err_t emojis_get(httpd_req_t *req)
{
    DIR *png_dir = opendir(EMOJI_PNG_DIR);
    if (png_dir == NULL) {
        ESP_LOGE(TAG, "Cannot open %s: %s", EMOJI_PNG_DIR, strerror(errno));
        return send_error(req, "500 Internal Server Error", "Cannot open emoji PNG directory.");
    }
    DIR *bin_dir = opendir(EMOJI_BIN_DIR);
    if (bin_dir == NULL) {
        ESP_LOGE(TAG, "Cannot open %s: %s", EMOJI_BIN_DIR, strerror(errno));
        closedir(png_dir);
        return send_error(req, "500 Internal Server Error", "Cannot open emoji BIN directory.");
    }
    closedir(bin_dir);

    cJSON *names = cJSON_CreateArray();
    bool failed = names == NULL;
    while (!failed) {
        errno = 0;
        struct dirent *entry = readdir(png_dir);
        if (entry == NULL) {
            if (errno != 0) {
                ESP_LOGE(TAG, "Cannot read emoji directory: %s", strerror(errno));
                failed = true;
            }
            break;
        }
        const char *ext = strrchr(entry->d_name, '.');
        if (ext == NULL || strcasecmp(ext, ".png") != 0) continue;
        size_t length = (size_t)(ext - entry->d_name);
        if (length == 0 || length > MESSAGE_EMOJI_NAME_MAX) continue;
        char name[MESSAGE_EMOJI_NAME_MAX + 1];
        memcpy(name, entry->d_name, length);
        name[length] = '\0';
        if (!message_emoji_name_valid(name)) continue;

        char png_path[sizeof(EMOJI_PNG_DIR) + MESSAGE_EMOJI_NAME_MAX + 5];
        char bin_path[sizeof(EMOJI_BIN_DIR) + MESSAGE_EMOJI_NAME_MAX + 5];
        snprintf(png_path, sizeof(png_path), EMOJI_PNG_DIR "/%s%.4s", name, ext);
        snprintf(bin_path, sizeof(bin_path), EMOJI_BIN_DIR "/%s.bin", name);
        struct stat png_stat, bin_stat;
        if (stat(png_path, &png_stat) != 0) {
            ESP_LOGE(TAG, "Cannot inspect emoji %s: %s", png_path, strerror(errno));
            failed = true;
            break;
        }
        if (stat(bin_path, &bin_stat) != 0) {
            if (errno != ENOENT) {
                ESP_LOGE(TAG, "Cannot inspect emoji %s: %s", bin_path, strerror(errno));
                failed = true;
                break;
            }
            ESP_LOGW(TAG, "Skipping emoji without PNG/BIN pair: %s", name);
            continue;
        }
        if (!S_ISREG(png_stat.st_mode) || !S_ISREG(bin_stat.st_mode)) continue;
        cJSON *item = cJSON_CreateString(name);
        if (item == NULL) {
            failed = true;
        } else if (!cJSON_AddItemToArray(names, item)) {
            cJSON_Delete(item);
            failed = true;
        }
    }
    if (closedir(png_dir) != 0) failed = true;
    char *json = failed ? NULL : cJSON_PrintUnformatted(names);
    cJSON_Delete(names);
    if (json == NULL) {
        ESP_LOGE(TAG, "Cannot build emoji list");
        return send_error(req, "500 Internal Server Error", "Cannot list emojis.");
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t result = httpd_resp_sendstr(req, json);
    cJSON_free(json);
    return result;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static esp_err_t emoji_get(httpd_req_t *req)
{
    char query[MESSAGE_EMOJI_NAME_MAX * 3 + 16];
    char encoded[MESSAGE_EMOJI_NAME_MAX * 3 + 1];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "name", encoded, sizeof(encoded)) != ESP_OK) {
        return send_error(req, "400 Bad Request", "Invalid emoji name.");
    }
    char name[MESSAGE_EMOJI_NAME_MAX + 1];
    size_t out = 0;
    for (size_t i = 0; encoded[i] != '\0'; i++) {
        unsigned char c = (unsigned char)encoded[i];
        if (c == '%') {
            if (encoded[i + 1] == '\0' || encoded[i + 2] == '\0') {
                return send_error(req, "400 Bad Request", "Invalid emoji name.");
            }
            int high = hex_digit(encoded[i + 1]);
            int low = hex_digit(encoded[i + 2]);
            if (high < 0 || low < 0) return send_error(req, "400 Bad Request", "Invalid emoji name.");
            c = (unsigned char)((high << 4) | low);
            i += 2;
        }
        if (c == 0 || out >= MESSAGE_EMOJI_NAME_MAX) {
            return send_error(req, "400 Bad Request", "Invalid emoji name.");
        }
        name[out++] = (char)c;
    }
    name[out] = '\0';
    if (out == 0 || !message_emoji_name_valid(name)) {
        return send_error(req, "400 Bad Request", "Invalid emoji name.");
    }
    char path[sizeof(EMOJI_PNG_DIR) + MESSAGE_EMOJI_NAME_MAX + 5];
    snprintf(path, sizeof(path), EMOJI_PNG_DIR "/%s.png", name);
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        ESP_LOGW(TAG, "Cannot open emoji %s: %s", path, strerror(errno));
        return send_error(req, "404 Not Found", "Emoji not found.");
    }
    httpd_resp_set_type(req, "image/png");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buffer[1024];
    size_t count;
    esp_err_t result = ESP_OK;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        result = httpd_resp_send_chunk(req, buffer, count);
        if (result != ESP_OK) break;
    }
    if (ferror(file)) {
        ESP_LOGE(TAG, "Cannot read emoji %s", path);
        result = ESP_FAIL;
    }
    if (fclose(file) != 0) result = ESP_FAIL;
    if (result == ESP_OK) result = httpd_resp_send_chunk(req, NULL, 0);
    return result;
}

static esp_err_t messages_get(httpd_req_t *req)
{
    char *data;
    size_t length;
    if (message_server_recover() != ESP_OK || read_messages(&data, &length) != ESP_OK) {
        return send_error(req, "500 Internal Server Error", "Cannot read message.json from SD card.");
    }
    char etag[19];
    message_etag(data, length, etag);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "ETag", etag);
    esp_err_t result = httpd_resp_send(req, data, length);
    free(data);
    return result;
}

static esp_err_t messages_write(httpd_req_t *req, bool append_only)
{
    char origin[sizeof(EDITOR_ORIGIN)];
    if (httpd_req_get_hdr_value_str(req, "Origin", origin, sizeof(origin)) != ESP_OK ||
        strcmp(origin, EDITOR_ORIGIN) != 0) {
        return send_error(req, "403 Forbidden", "Use the editor at " EDITOR_ORIGIN ".");
    }
    char expected[19];
    if (httpd_req_get_hdr_value_str(req, "If-Match", expected, sizeof(expected)) != ESP_OK) {
        return send_error(req, "400 Bad Request", "Missing message version.");
    }
    if (req->content_len == 0 || req->content_len > MAX_JSON_SIZE) {
        return send_error(req, "413 Payload Too Large", "Message file must be between 1 byte and 64 KiB.");
    }
    char *data = malloc(req->content_len + 1);
    if (!data) {
        return send_error(req, "500 Internal Server Error", "Out of memory.");
    }
    size_t received = 0;
    while (received < req->content_len) {
        int n = httpd_req_recv(req, data + received, req->content_len - received);
        if (n <= 0) {
            ESP_LOGE(TAG, "Cannot receive message update: %d", n);
            free(data);
            return ESP_FAIL;
        }
        received += n;
    }
    data[received] = '\0';
    if (!valid_messages(data, received)) {
        free(data);
        return send_error(req, "400 Bad Request", "Invalid message JSON.");
    }
    char *current;
    size_t current_length;
    if (message_server_recover() != ESP_OK || read_messages(&current, &current_length) != ESP_OK) {
        free(data);
        return send_error(req, "500 Internal Server Error", "Cannot read message.json from SD card.");
    }
    char actual[19];
    message_etag(current, current_length, actual);
    if (strcmp(expected, actual) != 0) {
        free(current);
        free(data);
        return send_error(req, "409 Conflict", "Messages changed elsewhere. Reload before editing.");
    }
    if (append_only) {
        const char *current_end = NULL;
        const char *updated_end = NULL;
        cJSON *current_root = cJSON_ParseWithLengthOpts(current, current_length + 1, &current_end, true);
        cJSON *updated_root = cJSON_ParseWithLengthOpts(data, received + 1, &updated_end, true);
        bool append_valid = current_root != NULL && updated_root != NULL;
        const cJSON *current_items = append_valid ? cJSON_GetObjectItemCaseSensitive(current_root, "messages") : NULL;
        const cJSON *updated_items = append_valid ? cJSON_GetObjectItemCaseSensitive(updated_root, "messages") : NULL;
        int current_count = cJSON_GetArraySize(current_items);
        int updated_count = cJSON_GetArraySize(updated_items);
        append_valid = append_valid && current_count < MESSAGE_MAX_COUNT &&
                       updated_count == current_count + 1;
        for (int i = 0; append_valid && i < current_count; i++) {
            append_valid = cJSON_Compare(cJSON_GetArrayItem(current_items, i),
                                         cJSON_GetArrayItem(updated_items, i), true);
        }
        cJSON_Delete(current_root);
        cJSON_Delete(updated_root);
        if (!append_valid) {
            free(current);
            free(data);
            return send_error(req, "400 Bad Request", "This page can only add a new message.");
        }
    }
    free(current);
    esp_err_t result = save_messages(data, received);
    free(data);
    if (result != ESP_OK) {
        return send_error(req, "500 Internal Server Error", "Could not save messages to SD card.");
    }
    ESP_LOGI(TAG, "Messages saved; waiting for display lock");
    if (esp_lv_adapter_lock(-1) != ESP_OK) {
        ESP_LOGE(TAG, "Messages saved but LVGL could not be locked");
        return send_error(req, "500 Internal Server Error", "Messages saved, but display refresh failed.");
    }
    ESP_LOGI(TAG, "Display lock acquired; refreshing messages if active");
    ui_menu_messages_updated();
    esp_lv_adapter_unlock();
    ESP_LOGI(TAG, "Display refresh complete; sending save response");
    result = httpd_resp_sendstr(req, "Saved.");
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Could not send save response: %s", esp_err_to_name(result));
    } else {
        ESP_LOGI(TAG, "Save response sent");
    }
    log_network_heap("After save response");
    return result;
}

static esp_err_t messages_post(httpd_req_t *req)
{
    return messages_write(req, true);
}

static esp_err_t messages_put(httpd_req_t *req)
{
    return messages_write(req, false);
}

static esp_err_t read_password(char *password, size_t capacity)
{
    char input[67];
    FILE *file = fopen(PASSWORD_FILE, "rb");
    if (!file) {
        ESP_LOGE(TAG, "Cannot open %s: %s", PASSWORD_FILE, strerror(errno));
        return ESP_FAIL;
    }
    size_t length = fread(input, 1, sizeof(input), file);
    bool failed = ferror(file);
    if (fclose(file) != 0) {
        failed = true;
    }
    if (failed || length == sizeof(input)) {
        ESP_LOGE(TAG, "Cannot read Wi-Fi password or file is too long");
        return ESP_FAIL;
    }
    while (length > 0 && (input[length - 1] == '\r' || input[length - 1] == '\n')) {
        length--;
    }
    if (length < 8 || length > 63 || length >= capacity) {
        ESP_LOGE(TAG, "Wi-Fi password must contain 8 to 63 printable ASCII characters");
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < length; i++) {
        if ((unsigned char)input[i] < 32 || (unsigned char)input[i] > 126) {
            ESP_LOGE(TAG, "Wi-Fi password contains non-printable or non-ASCII characters");
            return ESP_ERR_INVALID_ARG;
        }
    }
    memcpy(password, input, length);
    password[length] = '\0';
    memset(input, 0, sizeof(input));
    return ESP_OK;
}

esp_err_t message_server_start(void)
{
    wifi_config_t wifi_config = {
        .ap = {
            .ssid = "SERVUS_SK",
            .ssid_len = sizeof("SERVUS_SK") - 1,
            .channel = 1,
            .max_connection = 4,
            .authmode = WIFI_AUTH_WPA2_PSK,
        },
    };
    ESP_RETURN_ON_ERROR(read_password((char *)wifi_config.ap.password, sizeof(wifi_config.ap.password)),
                        TAG, "Wi-Fi password unavailable");
    ESP_RETURN_ON_ERROR(nvs_flash_init(), TAG, "NVS initialization failed");
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "Network initialization failed");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "Event loop initialization failed");
    if (!esp_netif_create_default_wifi_ap()) {
        ESP_LOGE(TAG, "Cannot create access point interface");
        return ESP_FAIL;
    }
    wifi_init_config_t wifi_init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&wifi_init), TAG, "Wi-Fi initialization failed");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "Cannot select Wi-Fi RAM storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "Cannot set access point mode");
    esp_err_t err = esp_wifi_set_config(WIFI_IF_AP, &wifi_config);
    memset(wifi_config.ap.password, 0, sizeof(wifi_config.ap.password));
    ESP_RETURN_ON_ERROR(err, TAG, "Cannot configure access point");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "Cannot start access point");

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
#if CONFIG_SPIRAM && CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM && CONFIG_SPIRAM_XIP_FROM_PSRAM
    config.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#else
    ESP_LOGW(TAG, "HTTP server stack uses internal memory; PSRAM task stacks and XIP are not enabled");
#endif
    httpd_handle_t server = NULL;
    err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Cannot start HTTP server: %s (internal free: %zu, largest: %zu; PSRAM free: %zu, largest: %zu)",
                 esp_err_to_name(err),
                 heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
                 heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        return err;
    }
    const httpd_uri_t editor = { .uri = "/", .method = HTTP_GET, .handler = editor_get };
    const httpd_uri_t admin = { .uri = "/admin", .method = HTTP_GET, .handler = editor_get };
    const httpd_uri_t get = { .uri = "/api/messages", .method = HTTP_GET, .handler = messages_get };
    const httpd_uri_t post = { .uri = "/api/messages", .method = HTTP_POST, .handler = messages_post };
    const httpd_uri_t put = { .uri = "/api/admin/messages", .method = HTTP_PUT, .handler = messages_put };
    const httpd_uri_t emojis = { .uri = "/api/emojis", .method = HTTP_GET, .handler = emojis_get };
    const httpd_uri_t emoji = { .uri = "/api/emoji", .method = HTTP_GET, .handler = emoji_get };
    err = httpd_register_uri_handler(server, &editor);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &admin);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &get);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &post);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &put);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &emojis);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &emoji);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Cannot register HTTP handlers: %s", esp_err_to_name(err));
        httpd_stop(server);
        return err;
    }
    ESP_LOGI(TAG, "Connect to SERVUS_SK and open " EDITOR_ORIGIN);
    log_network_heap("Server started");
    return ESP_OK;
}
