#include "message_server.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

#define PASSWORD_FILE MOUNT_POINT "/wifi_password.txt"
#define TEMP_FILE MOUNT_POINT "/message-write.tmp"
#define BACKUP_FILE MOUNT_POINT "/message-write.bak"
#define MAX_JSON_SIZE (64 * 1024)
#define EDITOR_ORIGIN "http://192.168.4.1"

static const char *TAG = "message_server";
extern const uint8_t editor_start[] asm("_binary_message_editor_html_start");
extern const uint8_t editor_end[] asm("_binary_message_editor_html_end");
void ui_show_messages_from_json(const char *json_path);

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
    cJSON *messages = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "messages");
    bool valid = cJSON_IsArray(messages);
    cJSON *item;
    cJSON_ArrayForEach(item, messages) {
        if (!cJSON_IsObject(item)) {
            valid = false;
            break;
        }
    }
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

static esp_err_t messages_put(httpd_req_t *req)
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
    free(current);
    if (strcmp(expected, actual) != 0) {
        free(data);
        return send_error(req, "409 Conflict", "Messages changed elsewhere. Reload before editing.");
    }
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
    ESP_LOGI(TAG, "Display lock acquired; refreshing messages");
    ui_show_messages_from_json(MESSAGE_FILE);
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
    const httpd_uri_t get = { .uri = "/api/messages", .method = HTTP_GET, .handler = messages_get };
    const httpd_uri_t put = { .uri = "/api/messages", .method = HTTP_PUT, .handler = messages_put };
    err = httpd_register_uri_handler(server, &editor);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &get);
    if (err == ESP_OK) err = httpd_register_uri_handler(server, &put);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Cannot register HTTP handlers: %s", esp_err_to_name(err));
        httpd_stop(server);
        return err;
    }
    ESP_LOGI(TAG, "Connect to SERVUS_SK and open " EDITOR_ORIGIN);
    log_network_heap("Server started");
    return ESP_OK;
}
