#include "lvgl.h"
#include "ui_chrome.h"
#include "cJSON.h"
#include "image/lv_image_decoder_private.h"
#include "message_data.h"
#include "sd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EMOJI_SIZE 96

#define DECLARE_MESSAGE_FONT(size) \
    extern const lv_font_t message_umlaut_##size; \
    static lv_font_t message_font_##size

#if LV_FONT_MONTSERRAT_14
DECLARE_MESSAGE_FONT(14);
#endif
#if LV_FONT_MONTSERRAT_16
DECLARE_MESSAGE_FONT(16);
#endif
#if LV_FONT_MONTSERRAT_18
DECLARE_MESSAGE_FONT(18);
#endif
#if LV_FONT_MONTSERRAT_20
DECLARE_MESSAGE_FONT(20);
#endif
#if LV_FONT_MONTSERRAT_24
DECLARE_MESSAGE_FONT(24);
#endif
#if LV_FONT_MONTSERRAT_28
DECLARE_MESSAGE_FONT(28);
#endif

#define INIT_MESSAGE_FONT(size) do { \
    message_font_##size = lv_font_montserrat_##size; \
    message_font_##size.fallback = &message_umlaut_##size; \
} while (0)

static void init_message_fonts(void)
{
#if LV_FONT_MONTSERRAT_14
    INIT_MESSAGE_FONT(14);
#endif
#if LV_FONT_MONTSERRAT_16
    INIT_MESSAGE_FONT(16);
#endif
#if LV_FONT_MONTSERRAT_18
    INIT_MESSAGE_FONT(18);
#endif
#if LV_FONT_MONTSERRAT_20
    INIT_MESSAGE_FONT(20);
#endif
#if LV_FONT_MONTSERRAT_24
    INIT_MESSAGE_FONT(24);
#endif
#if LV_FONT_MONTSERRAT_28
    INIT_MESSAGE_FONT(28);
#endif
}

static const lv_font_t *message_default_font(void)
{
#define MATCH_MESSAGE_FONT(size) \
    if (LV_FONT_DEFAULT == &lv_font_montserrat_##size) return &message_font_##size
#if LV_FONT_MONTSERRAT_14
    MATCH_MESSAGE_FONT(14);
#endif
#if LV_FONT_MONTSERRAT_16
    MATCH_MESSAGE_FONT(16);
#endif
#if LV_FONT_MONTSERRAT_18
    MATCH_MESSAGE_FONT(18);
#endif
#if LV_FONT_MONTSERRAT_20
    MATCH_MESSAGE_FONT(20);
#endif
#if LV_FONT_MONTSERRAT_24
    MATCH_MESSAGE_FONT(24);
#endif
#if LV_FONT_MONTSERRAT_28
    MATCH_MESSAGE_FONT(28);
#endif
#undef MATCH_MESSAGE_FONT
    return LV_FONT_DEFAULT;
}

typedef struct {
    char *name;
    char *body;
    char *emoji;
    uint32_t color;
} msg_entry_t;

typedef struct {
    msg_entry_t items[MESSAGE_MAX_COUNT];
    size_t count;

    lv_obj_t *scr_list;
    lv_obj_t *scr_detail;

    ui_chrome_t list_chrome;
    ui_chrome_t detail_chrome;

    lv_obj_t *detail_name_lbl;
    lv_obj_t *detail_msg_lbl;
    lv_obj_t *detail_msg_box;
    lv_obj_t *emoji_box;
    lv_obj_t *emoji_image;
    lv_obj_t *emoji_status;
    lv_image_decoder_dsc_t emoji_decoder;
    bool emoji_open;
    char emoji_path[LV_FS_MAX_PATH_LENGTH + 2];
} msg_ui_t;

static msg_ui_t g_ui = {0};

static char *read_file_alloc(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        LV_LOG_ERROR("Failed to open JSON file: %s", path);
        return NULL;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long size = ftell(f);
    rewind(f);

    if (size <= 0) {
        fclose(f);
        return NULL;
    }

    char *buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }

    size_t read_bytes = fread(buf, 1, (size_t)size, f);
    int close_result = fclose(f);
    if (read_bytes != (size_t)size || close_result != 0) {
        LV_LOG_ERROR("Failed to read JSON file: %s", path);
        free(buf);
        return NULL;
    }
    buf[read_bytes] = '\0';
    return buf;
}

static char *dup_str(const char *s)
{
    if (!s) s = "";
    size_t len = strlen(s);
    char *copy = (char *)malloc(len + 1);
    if (copy) {
        memcpy(copy, s, len + 1);
    }
    return copy;
}

static void clear_loaded_messages(void)
{
    for (size_t i = 0; i < g_ui.count; i++) {
        free(g_ui.items[i].name);
        free(g_ui.items[i].body);
        free(g_ui.items[i].emoji);
    }
    g_ui.count = 0;
}

static void release_emoji(void)
{
    if (g_ui.emoji_open) {
        lv_image_set_src(g_ui.emoji_image, NULL);
        lv_image_decoder_close(&g_ui.emoji_decoder);
        g_ui.emoji_open = false;
    }
}

static void detail_unload_cb(lv_event_t *event)
{
    LV_UNUSED(event);
    release_emoji();
}

static void show_emoji(const char *name)
{
    release_emoji();
    lv_obj_set_hidden(g_ui.emoji_box, name[0] == '\0');
    lv_obj_set_hidden(g_ui.emoji_status, true);
    if (name[0] == '\0') return;

    int len = snprintf(g_ui.emoji_path, sizeof(g_ui.emoji_path),
                       "S:" MOUNT_POINT "/emojis/bin/%s.bin", name);
    lv_image_header_t header;
    if (len < 0 || (size_t)len >= sizeof(g_ui.emoji_path) ||
        (size_t)len - 2 >= LV_FS_MAX_PATH_LENGTH ||
        lv_image_decoder_get_info(g_ui.emoji_path, &header) != LV_RESULT_OK ||
        header.w == 0 || header.h == 0) {
        LV_LOG_ERROR("Cannot read emoji: %s", name);
        lv_label_set_text(g_ui.emoji_status, "Emoji unavailable");
        lv_obj_set_hidden(g_ui.emoji_status, false);
        return;
    }
    lv_image_decoder_args_t args = { .no_cache = true };
    if (lv_image_decoder_open(&g_ui.emoji_decoder, g_ui.emoji_path, &args) != LV_RESULT_OK) {
        LV_LOG_ERROR("Cannot decode emoji: %s", name);
        lv_label_set_text(g_ui.emoji_status, "Emoji unavailable");
        lv_obj_set_hidden(g_ui.emoji_status, false);
        return;
    }
    g_ui.emoji_open = true;
    if (g_ui.emoji_decoder.decoded == NULL) {
        LV_LOG_ERROR("Emoji was not fully decoded: %s", name);
        release_emoji();
        lv_label_set_text(g_ui.emoji_status, "Emoji unavailable");
        lv_obj_set_hidden(g_ui.emoji_status, false);
        return;
    }
    uint32_t scale = LV_SCALE_NONE;
    if (header.w > EMOJI_SIZE) scale = EMOJI_SIZE * LV_SCALE_NONE / header.w;
    if (header.h > EMOJI_SIZE) {
        uint32_t height_scale = EMOJI_SIZE * LV_SCALE_NONE / header.h;
        if (height_scale < scale) scale = height_scale;
    }
    if (scale == 0) scale = 1;
    lv_image_set_src(g_ui.emoji_image, g_ui.emoji_decoder.decoded);
    if (lv_image_get_src(g_ui.emoji_image) != g_ui.emoji_decoder.decoded) {
        LV_LOG_ERROR("Cannot display emoji: %s", name);
        release_emoji();
        lv_label_set_text(g_ui.emoji_status, "Emoji unavailable");
        lv_obj_set_hidden(g_ui.emoji_status, false);
        return;
    }
    lv_image_set_scale(g_ui.emoji_image, scale);
    lv_obj_center(g_ui.emoji_image);
}

static const lv_font_t *pick_fitting_font(const char *text,
                                          int32_t max_w,
                                          int32_t max_h,
                                          int32_t line_space)
{
    static const lv_font_t *const candidates[] = {
#if LV_FONT_MONTSERRAT_28
        &message_font_28,
#endif
#if LV_FONT_MONTSERRAT_24
        &message_font_24,
#endif
#if LV_FONT_MONTSERRAT_20
        &message_font_20,
#endif
#if LV_FONT_MONTSERRAT_18
        &message_font_18,
#endif
#if LV_FONT_MONTSERRAT_16
        &message_font_16,
#endif
#if LV_FONT_MONTSERRAT_14
        &message_font_14,
#endif
    };

    const size_t count = sizeof(candidates) / sizeof(candidates[0]);
    if (count == 0) {
        return message_default_font();
    }

    if (!text) text = "";
    if (max_w < 20) max_w = 20;
    if (max_h < 20) max_h = 20;

    for (size_t i = 0; i < count; i++) {
        const lv_font_t *f = candidates[i];
        lv_point_t measured = {0, 0};
        lv_text_get_size(&measured, text, f, 0, line_space, max_w, LV_TEXT_FLAG_NONE);
        if (measured.y <= max_h) {
            return f;
        }
    }

    return candidates[count - 1];
}

static void back_btn_cb(lv_event_t *e)
{
    LV_UNUSED(e);
    if (g_ui.scr_list) {
        lv_screen_load(g_ui.scr_list);
    }
}

static void issuer_card_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;

    size_t idx = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= g_ui.count || !g_ui.scr_detail) return;

    const msg_entry_t *msg = &g_ui.items[idx];
    lv_label_set_text(g_ui.detail_name_lbl, msg->name);
    lv_obj_set_style_text_color(g_ui.detail_name_lbl, lv_color_hex(msg->color), 0);

    lv_screen_load(g_ui.scr_detail);
    show_emoji(msg->emoji);
    lv_obj_update_layout(g_ui.scr_detail);

    int32_t box_w = lv_obj_get_content_width(g_ui.detail_msg_box);
    int32_t box_h = lv_obj_get_content_height(g_ui.detail_msg_box);
    int32_t line_space = 6;

    const lv_font_t *best_font = pick_fitting_font(msg->body, box_w, box_h, line_space);

    lv_obj_set_style_text_font(g_ui.detail_msg_lbl, best_font, 0);
    lv_obj_set_style_text_line_space(g_ui.detail_msg_lbl, line_space, 0);
    lv_label_set_text(g_ui.detail_msg_lbl, msg->body);
}

static void create_detail_screen(void)
{
    g_ui.scr_detail = lv_obj_create(NULL);
    lv_obj_add_event_cb(g_ui.scr_detail, detail_unload_cb, LV_EVENT_SCREEN_UNLOAD_START, NULL);

    lv_obj_t *body = lv_obj_create(g_ui.scr_detail);
    lv_obj_set_width(body, lv_pct(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(body, 16, 0);
    lv_obj_set_style_pad_row(body, 12, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_scrollable(body, false);

    lv_obj_t *back_btn = lv_button_create(body);
    lv_obj_set_size(back_btn, LV_SIZE_CONTENT, 44);
    lv_obj_set_style_radius(back_btn, 10, 0);
    lv_obj_set_style_pad_hor(back_btn, 16, 0);
    lv_obj_set_style_bg_color(back_btn, lv_color_hex(0x212834), 0);
    lv_obj_set_style_border_width(back_btn, 1, 0);
    lv_obj_set_style_border_color(back_btn, lv_color_hex(0x30363D), 0);
    lv_obj_add_event_cb(back_btn, back_btn_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back_lbl = lv_label_create(back_btn);
    lv_label_set_text(back_lbl, LV_SYMBOL_LEFT "  Back");
#if LV_FONT_MONTSERRAT_18
    lv_obj_set_style_text_font(back_lbl, &lv_font_montserrat_18, 0);
#endif
    lv_obj_set_style_text_color(back_lbl, lv_color_hex(0xE6EDF3), 0);
    lv_obj_center(back_lbl);

    lv_obj_t *heading = lv_obj_create(body);
    lv_obj_set_width(heading, lv_pct(100));
    lv_obj_set_height(heading, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(heading, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(heading, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(heading, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(heading, 0, 0);
    lv_obj_set_style_pad_all(heading, 0, 0);
    lv_obj_set_scrollable(heading, false);

    g_ui.detail_name_lbl = lv_label_create(heading);
    lv_obj_set_flex_grow(g_ui.detail_name_lbl, 1);
    lv_label_set_long_mode(g_ui.detail_name_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(g_ui.detail_name_lbl, message_default_font(), 0);
#if LV_FONT_MONTSERRAT_28
    lv_obj_set_style_text_font(g_ui.detail_name_lbl, &message_font_28, 0);
#elif LV_FONT_MONTSERRAT_24
    lv_obj_set_style_text_font(g_ui.detail_name_lbl, &message_font_24, 0);
#endif
    g_ui.emoji_box = lv_obj_create(heading);
    lv_obj_set_size(g_ui.emoji_box, EMOJI_SIZE, EMOJI_SIZE);
    lv_obj_set_style_bg_opa(g_ui.emoji_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g_ui.emoji_box, 0, 0);
    lv_obj_set_style_pad_all(g_ui.emoji_box, 0, 0);
    lv_obj_set_scrollable(g_ui.emoji_box, false);
    g_ui.emoji_image = lv_image_create(g_ui.emoji_box);
    g_ui.emoji_status = lv_label_create(g_ui.emoji_box);
    lv_obj_set_width(g_ui.emoji_status, lv_pct(100));
    lv_label_set_long_mode(g_ui.emoji_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(g_ui.emoji_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(g_ui.emoji_status, lv_color_white(), 0);
    lv_obj_center(g_ui.emoji_status);

    g_ui.detail_msg_box = lv_obj_create(body);
    lv_obj_set_width(g_ui.detail_msg_box, lv_pct(100));
    lv_obj_set_flex_grow(g_ui.detail_msg_box, 1);
    lv_obj_set_style_bg_color(g_ui.detail_msg_box, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_bg_opa(g_ui.detail_msg_box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g_ui.detail_msg_box, 1, 0);
    lv_obj_set_style_border_color(g_ui.detail_msg_box, lv_color_hex(0x262F3D), 0);
    lv_obj_set_style_radius(g_ui.detail_msg_box, 14, 0);
    lv_obj_set_style_pad_all(g_ui.detail_msg_box, 14, 0);
    lv_obj_set_scrollable(g_ui.detail_msg_box, false);

    g_ui.detail_msg_lbl = lv_label_create(g_ui.detail_msg_box);
    lv_obj_set_width(g_ui.detail_msg_lbl, lv_pct(100));
    lv_label_set_long_mode(g_ui.detail_msg_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(g_ui.detail_msg_lbl, lv_color_hex(0xE6EDF3), 0);

    ui_chrome_attach(g_ui.scr_detail, &g_ui.detail_chrome);
}

static void create_name_card(lv_obj_t *parent, const msg_entry_t *msg, size_t index)
{
    lv_color_t accent = lv_color_hex(msg->color);

    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(card, 18, 0);
    lv_obj_set_style_pad_ver(card, 16, 0);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 3, LV_PART_MAIN);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_LEFT, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, accent, LV_PART_MAIN);
    lv_obj_set_clickable(card, true);
    lv_obj_set_scrollable(card, false);

    lv_obj_set_style_bg_color(card, lv_color_hex(0x212834), LV_STATE_PRESSED);

    lv_obj_add_event_cb(card, issuer_card_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)index);

    lv_obj_t *name_lbl = lv_label_create(card);
    lv_label_set_text(name_lbl, msg->name);
    lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(name_lbl, lv_pct(100));
    lv_obj_set_style_text_color(name_lbl, lv_color_hex(0xF0F6FC), 0);
    lv_obj_set_style_text_font(name_lbl, message_default_font(), 0);
#if LV_FONT_MONTSERRAT_24
    lv_obj_set_style_text_font(name_lbl, &message_font_24, 0);
#elif LV_FONT_MONTSERRAT_20
    lv_obj_set_style_text_font(name_lbl, &message_font_20, 0);
#endif
}

static void create_list_screen(const char *error)
{
    g_ui.scr_list = lv_obj_create(NULL);

    lv_obj_t *list = lv_obj_create(g_ui.scr_list);
    lv_obj_set_width(list, lv_pct(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 12, 0);
    lv_obj_set_style_pad_all(list, 16, 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);

    if (error) {
        lv_obj_t *label = lv_label_create(list);
        lv_label_set_text(label, error);
        lv_obj_set_width(label, lv_pct(100));
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_color(label, lv_color_hex(0xE6EDF3), 0);
    } else {
        for (size_t i = 0; i < g_ui.count; i++) {
            create_name_card(list, &g_ui.items[i], i);
        }
    }

    ui_chrome_attach(g_ui.scr_list, &g_ui.list_chrome);
}

void ui_show_messages_from_json(const char *json_path)
{
    init_message_fonts();
    release_emoji();
    clear_loaded_messages();

    char *raw_json = read_file_alloc(json_path);
    cJSON *root = raw_json ? cJSON_Parse(raw_json) : NULL;
    free(raw_json);
    const char *error = NULL;
    cJSON *arr = root ? cJSON_GetObjectItemCaseSensitive(root, "messages") : NULL;
    if (!message_document_valid(root)) {
        LV_LOG_ERROR("Cannot load messages from %s", json_path);
        error = "Cannot load messages from SD card.";
    } else {
        cJSON *item = NULL;
        cJSON_ArrayForEach(item, arr) {
            msg_entry_t *msg = &g_ui.items[g_ui.count];
            msg->name = dup_str(cJSON_GetObjectItemCaseSensitive(item, "name")->valuestring);
            msg->body = dup_str(cJSON_GetObjectItemCaseSensitive(item, "body")->valuestring);
            msg->emoji = dup_str(cJSON_GetObjectItemCaseSensitive(item, "emoji")->valuestring);
            msg->color = (uint32_t)strtoul(cJSON_GetObjectItemCaseSensitive(item, "color")->valuestring + 1, NULL, 16);
            g_ui.count++;
            if (!msg->name || !msg->body || !msg->emoji) {
                LV_LOG_ERROR("Cannot allocate messages");
                clear_loaded_messages();
                error = "Cannot load messages: out of memory.";
                break;
            }
        }
    }

    cJSON_Delete(root);

    lv_obj_t *old_list = g_ui.scr_list;
    lv_obj_t *old_detail = g_ui.scr_detail;
    create_detail_screen();
    create_list_screen(error);
    lv_screen_load(g_ui.scr_list);
    if (old_list) lv_obj_delete(old_list);
    if (old_detail) lv_obj_delete(old_detail);
}