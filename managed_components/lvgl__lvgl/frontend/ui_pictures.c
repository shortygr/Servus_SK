#include "ui_pictures.h"

#include "esp_log.h"
#include "lvgl.h"
/* Retain the decoded buffer between redraws instead of repeatedly reading the SD card. */
#include "image/lv_image_decoder_private.h"
#include "sd.h"
#include "ui_chrome.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define PICTURE_DIR MOUNT_POINT "/ressource"
#define PICTURE_DRIVE "S:"
#define BODY_PADDING 16
#define DETAIL_BACK_HEIGHT 44
#define DETAIL_GAP 12

#if !LV_USE_FS_STDIO || LV_FS_STDIO_LETTER != 'S' || !LV_BIN_DECODER_RAM_LOAD
#error "Picture screen requires the S: stdio driver and binary images decoded to RAM"
#endif

static const char *TAG = "ui_pictures";

typedef struct {
    lv_obj_t *list_screen;
    lv_obj_t *detail_screen;
    lv_obj_t *list;
    lv_obj_t *picture_box;
    lv_obj_t *picture;
    lv_obj_t *detail_status;
    ui_chrome_t list_chrome;
    ui_chrome_t detail_chrome;
    lv_image_decoder_dsc_t decoder;
    bool decoder_open;
    char image_path[LV_FS_MAX_PATH_LENGTH + 2];
} picture_ui_t;

static picture_ui_t g_ui;

static void release_picture(void)
{
    if (g_ui.decoder_open) {
        lv_image_set_src(g_ui.picture, NULL);
        lv_image_decoder_close(&g_ui.decoder);
        g_ui.decoder_open = false;
    }
}

static void show_detail_error(const char *message)
{
    lv_label_set_text(g_ui.detail_status, message);
    lv_obj_set_hidden(g_ui.detail_status, false);
}

static void back_cb(lv_event_t *e)
{
    LV_UNUSED(e);
    lv_screen_load(g_ui.list_screen);
}

static void detail_unload_cb(lv_event_t *e)
{
    LV_UNUSED(e);
    release_picture();
}

static void picture_cb(lv_event_t *e)
{
    const char *name = lv_event_get_user_data(e);
    ESP_LOGI(TAG, "Opening picture: %s", name);
    release_picture();
    lv_obj_set_hidden(g_ui.detail_status, true);
    lv_screen_load(g_ui.detail_screen);
    lv_obj_update_layout(g_ui.detail_screen);

    int len = snprintf(g_ui.image_path, sizeof(g_ui.image_path), PICTURE_DRIVE PICTURE_DIR "/%s", name);
    if (len < 0 || (size_t)len >= sizeof(g_ui.image_path) ||
        (size_t)len - strlen(PICTURE_DRIVE) >= LV_FS_MAX_PATH_LENGTH) {
        ESP_LOGE(TAG, "Picture path is too long: %s", name);
        show_detail_error("Picture path is too long.");
        return;
    }

    /* FatFS ignores case, while LVGL's binary decoder requires ".bin". */
    memcpy(g_ui.image_path + len - 4, ".bin", 4);

    lv_image_header_t header;
    if (lv_image_decoder_get_info(g_ui.image_path, &header) != LV_RESULT_OK ||
        header.w == 0 || header.h == 0) {
        ESP_LOGE(TAG, "Cannot read picture header: %s", g_ui.image_path);
        show_detail_error("Cannot read picture.");
        return;
    }

    lv_image_decoder_args_t args = { .no_cache = true };
    if (lv_image_decoder_open(&g_ui.decoder, g_ui.image_path, &args) != LV_RESULT_OK) {
        ESP_LOGE(TAG, "Cannot decode picture: %s", g_ui.image_path);
        show_detail_error("Cannot decode picture.");
        return;
    }
    g_ui.decoder_open = true;

    if (g_ui.decoder.decoded == NULL) {
        ESP_LOGE(TAG, "Picture was not fully decoded: %s", g_ui.image_path);
        release_picture();
        show_detail_error("Cannot decode picture.");
        return;
    }

    int32_t width = lv_obj_get_content_width(g_ui.picture_box);
    int32_t height = lv_obj_get_content_height(g_ui.picture_box);
    if (width <= 0 || height <= 0) {
        ESP_LOGE(TAG, "Picture area has no usable size");
        release_picture();
        show_detail_error("Picture area is too small.");
        return;
    }

    uint32_t scale = LV_SCALE_NONE;
    if (header.w > (uint32_t)width) scale = (uint32_t)width * LV_SCALE_NONE / header.w;
    if (header.h > (uint32_t)height) {
        uint32_t height_scale = (uint32_t)height * LV_SCALE_NONE / header.h;
        if (height_scale < scale) scale = height_scale;
    }
    if (scale == 0) scale = 1;

    lv_image_set_src(g_ui.picture, g_ui.decoder.decoded);
    if (lv_image_get_src(g_ui.picture) != g_ui.decoder.decoded) {
        ESP_LOGE(TAG, "Cannot display picture: %s", g_ui.image_path);
        release_picture();
        show_detail_error("Cannot display picture.");
        return;
    }
    lv_image_set_scale(g_ui.picture, scale);
    lv_obj_center(g_ui.picture);
}

static void create_detail_screen(void)
{
    g_ui.detail_screen = lv_obj_create(NULL);
    lv_obj_add_event_cb(g_ui.detail_screen, detail_unload_cb, LV_EVENT_SCREEN_UNLOAD_START, NULL);

    lv_obj_t *body = lv_obj_create(g_ui.detail_screen);
    lv_obj_set_width(body, lv_pct(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(body, BODY_PADDING, 0);
    /* Match the back button's space below the image to center it in the body. */
    lv_obj_set_style_pad_bottom(body, BODY_PADDING + DETAIL_BACK_HEIGHT + DETAIL_GAP, 0);
    lv_obj_set_style_pad_row(body, DETAIL_GAP, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_scrollable(body, false);

    lv_obj_t *back = lv_button_create(body);
    lv_obj_set_size(back, LV_SIZE_CONTENT, DETAIL_BACK_HEIGHT);
    lv_obj_set_style_radius(back, 10, 0);
    lv_obj_set_style_pad_hor(back, 16, 0);
    lv_obj_set_style_bg_color(back, lv_color_hex(0x212834), 0);
    lv_obj_set_style_border_width(back, 1, 0);
    lv_obj_set_style_border_color(back, lv_color_hex(0x30363D), 0);
    lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *label = lv_label_create(back);
    lv_label_set_text(label, LV_SYMBOL_LEFT "  Back");
#if LV_FONT_MONTSERRAT_18
    lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
#endif
    lv_obj_set_style_text_color(label, lv_color_hex(0xE6EDF3), 0);
    lv_obj_center(label);

    g_ui.picture_box = lv_obj_create(body);
    lv_obj_set_width(g_ui.picture_box, lv_pct(100));
    lv_obj_set_flex_grow(g_ui.picture_box, 1);
    lv_obj_set_style_bg_opa(g_ui.picture_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g_ui.picture_box, 0, 0);
    lv_obj_set_style_pad_all(g_ui.picture_box, 0, 0);
    lv_obj_set_scrollable(g_ui.picture_box, false);

    g_ui.picture = lv_image_create(g_ui.picture_box);
    g_ui.detail_status = lv_label_create(g_ui.picture_box);
    lv_obj_set_width(g_ui.detail_status, lv_pct(100));
    lv_obj_set_style_text_align(g_ui.detail_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(g_ui.detail_status, lv_color_hex(0xE6EDF3), 0);
    lv_obj_center(g_ui.detail_status);
    lv_obj_set_hidden(g_ui.detail_status, true);

    ui_chrome_attach(g_ui.detail_screen, &g_ui.detail_chrome);
}

static void create_list_screen(void)
{
    g_ui.list_screen = lv_obj_create(NULL);
    g_ui.list = lv_obj_create(g_ui.list_screen);
    lv_obj_set_width(g_ui.list, lv_pct(100));
    lv_obj_set_flex_grow(g_ui.list, 1);
    lv_obj_set_flex_flow(g_ui.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(g_ui.list, 12, 0);
    lv_obj_set_style_pad_all(g_ui.list, 16, 0);
    lv_obj_set_style_bg_opa(g_ui.list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g_ui.list, 0, 0);
    lv_obj_set_scroll_dir(g_ui.list, LV_DIR_VER);
    ui_chrome_attach(g_ui.list_screen, &g_ui.list_chrome);
}

static void add_list_status(const char *text)
{
    lv_obj_t *label = lv_label_create(g_ui.list);
    lv_label_set_text(label, text);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(label, lv_color_hex(0xE6EDF3), 0);
}

static void free_card_name_cb(lv_event_t *e)
{
    lv_free(lv_event_get_user_data(e));
}

static bool add_picture_card(const char *name)
{
    char *card_name = lv_strdup(name);
    if (card_name == NULL) {
        ESP_LOGE(TAG, "Cannot allocate picture name: %s", name);
        return false;
    }

    lv_obj_t *card = lv_obj_create(g_ui.list);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(card, 18, 0);
    lv_obj_set_style_pad_ver(card, 16, 0);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x212834), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(card, 3, LV_PART_MAIN);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_LEFT, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, lv_color_hex(0x38BDF8), LV_PART_MAIN);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);

    lv_obj_t *label = lv_label_create(card);
    lv_label_set_text_fmt(label, "%.*s", (int)(strlen(name) - 4), name);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_color(label, lv_color_hex(0xF0F6FC), 0);
#if LV_FONT_MONTSERRAT_24
    lv_obj_set_style_text_font(label, &lv_font_montserrat_24, 0);
#elif LV_FONT_MONTSERRAT_20
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
#endif
    lv_obj_add_event_cb(card, picture_cb, LV_EVENT_CLICKED, card_name);
    lv_obj_add_event_cb(card, free_card_name_cb, LV_EVENT_DELETE, card_name);
    return true;
}

static void refresh_list(void)
{
    lv_obj_clean(g_ui.list);
    DIR *dir = opendir(PICTURE_DIR);
    if (dir == NULL) {
        ESP_LOGE(TAG, "Cannot open %s: %s", PICTURE_DIR, strerror(errno));
        add_list_status("Cannot open /sdcard/ressource.");
        return;
    }

    size_t count = 0;
    bool failed = false;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (entry == NULL) {
            if (errno != 0) {
                ESP_LOGE(TAG, "Cannot read %s: %s", PICTURE_DIR, strerror(errno));
                failed = true;
            }
            break;
        }

        const char *ext = strrchr(entry->d_name, '.');
        if (ext == NULL || strcasecmp(ext, ".bin") != 0) continue;

        char path[LV_FS_MAX_PATH_LENGTH];
        int len = snprintf(path, sizeof(path), PICTURE_DIR "/%s", entry->d_name);
        if (len < 0 || (size_t)len >= sizeof(path)) {
            ESP_LOGE(TAG, "Picture path is too long: %s", entry->d_name);
            failed = true;
            continue;
        }
        struct stat st;
        if (stat(path, &st) != 0) {
            ESP_LOGE(TAG, "Cannot stat %s: %s", path, strerror(errno));
            failed = true;
            continue;
        }
        if (!S_ISREG(st.st_mode)) continue;
        if (add_picture_card(entry->d_name)) count++;
        else failed = true;
    }
    if (closedir(dir) != 0) {
        ESP_LOGE(TAG, "Cannot close %s: %s", PICTURE_DIR, strerror(errno));
        failed = true;
    }
    if (failed) add_list_status("Some pictures could not be listed. See log.");
    else if (count == 0) add_list_status("No .bin pictures found.");
}

void ui_pictures_show(void)
{
    if (g_ui.list_screen == NULL) {
        create_detail_screen();
        create_list_screen();
    }
    release_picture();
    refresh_list();
    lv_screen_load(g_ui.list_screen);
}
