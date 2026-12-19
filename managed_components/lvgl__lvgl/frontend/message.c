#include "lvgl.h"
#include "ui_chrome.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_MESSAGES 128

typedef struct {
    char *issuer;
    char *text;
} msg_entry_t;

typedef struct {
    msg_entry_t items[MAX_MESSAGES];
    size_t count;

    lv_obj_t *scr_list;
    lv_obj_t *scr_detail;

    ui_chrome_t list_chrome;
    ui_chrome_t detail_chrome;

    lv_obj_t *detail_name_lbl;
    lv_obj_t *detail_msg_lbl;
    lv_obj_t *detail_msg_box;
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
    buf[read_bytes] = '\0';
    fclose(f);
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
        free(g_ui.items[i].issuer);
        free(g_ui.items[i].text);
        g_ui.items[i].issuer = NULL;
        g_ui.items[i].text = NULL;
    }
    g_ui.count = 0;
}

static lv_color_t issuer_accent_color(const char *name)
{
    static const uint32_t palette[] = {
        0x38BDF8, /* Sky blue */
        0x34D399, /* Emerald */
        0xFBBF24, /* Amber */
        0xA78BFA, /* Violet */
        0xF472B6, /* Pink */
        0x2DD4BF  /* Teal */
    };
    size_t n = sizeof(palette) / sizeof(palette[0]);
    uint32_t hash = 2166136261u;
    for (const char *p = (name && *name) ? name : "?"; *p; p++) {
        hash ^= (uint8_t)(*p);
        hash *= 16777619u;
    }
    return lv_color_hex(palette[hash % n]);
}

static const lv_font_t *pick_fitting_font(const char *text,
                                          int32_t max_w,
                                          int32_t max_h,
                                          int32_t line_space)
{
    static const lv_font_t *const candidates[] = {
#if LV_FONT_MONTSERRAT_28
        &lv_font_montserrat_28,
#endif
#if LV_FONT_MONTSERRAT_24
        &lv_font_montserrat_24,
#endif
#if LV_FONT_MONTSERRAT_20
        &lv_font_montserrat_20,
#endif
#if LV_FONT_MONTSERRAT_18
        &lv_font_montserrat_18,
#endif
#if LV_FONT_MONTSERRAT_16
        &lv_font_montserrat_16,
#endif
#if LV_FONT_MONTSERRAT_14
        &lv_font_montserrat_14,
#endif
    };

    const size_t count = sizeof(candidates) / sizeof(candidates[0]);
    if (count == 0) {
        return LV_FONT_DEFAULT;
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
    lv_color_t accent = issuer_accent_color(msg->issuer);

    lv_label_set_text(g_ui.detail_name_lbl, msg->issuer);
    lv_obj_set_style_text_color(g_ui.detail_name_lbl, accent, 0);

    lv_screen_load(g_ui.scr_detail);
    lv_obj_update_layout(g_ui.scr_detail);

    int32_t box_w = lv_obj_get_content_width(g_ui.detail_msg_box);
    int32_t box_h = lv_obj_get_content_height(g_ui.detail_msg_box);
    int32_t line_space = 6;

    const lv_font_t *best_font = pick_fitting_font(msg->text, box_w, box_h, line_space);

    lv_obj_set_style_text_font(g_ui.detail_msg_lbl, best_font, 0);
    lv_obj_set_style_text_line_space(g_ui.detail_msg_lbl, line_space, 0);
    lv_label_set_text(g_ui.detail_msg_lbl, msg->text);
}

static void create_detail_screen(void)
{
    g_ui.scr_detail = lv_obj_create(NULL);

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

    g_ui.detail_name_lbl = lv_label_create(body);
    lv_obj_set_width(g_ui.detail_name_lbl, lv_pct(100));
    lv_label_set_long_mode(g_ui.detail_name_lbl, LV_LABEL_LONG_WRAP);
#if LV_FONT_MONTSERRAT_28
    lv_obj_set_style_text_font(g_ui.detail_name_lbl, &lv_font_montserrat_28, 0);
#elif LV_FONT_MONTSERRAT_24
    lv_obj_set_style_text_font(g_ui.detail_name_lbl, &lv_font_montserrat_24, 0);
#endif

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

static void create_name_card(lv_obj_t *parent, const char *issuer, size_t index)
{
    lv_color_t accent = issuer_accent_color(issuer);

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
    lv_label_set_text(name_lbl, issuer);
    lv_label_set_long_mode(name_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(name_lbl, lv_pct(100));
    lv_obj_set_style_text_color(name_lbl, lv_color_hex(0xF0F6FC), 0);
#if LV_FONT_MONTSERRAT_24
    lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_24, 0);
#elif LV_FONT_MONTSERRAT_20
    lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_20, 0);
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
            create_name_card(list, g_ui.items[i].issuer, i);
        }
    }

    ui_chrome_attach(g_ui.scr_list, &g_ui.list_chrome);
}

void ui_show_messages_from_json(const char *json_path)
{
    clear_loaded_messages();

    char *raw_json = read_file_alloc(json_path);
    cJSON *root = raw_json ? cJSON_Parse(raw_json) : NULL;
    free(raw_json);
    const char *error = NULL;
    cJSON *arr = root && cJSON_IsArray(root) ? root :
                 root ? cJSON_GetObjectItemCaseSensitive(root, "messages") : NULL;
    if (!cJSON_IsArray(arr)) {
        LV_LOG_ERROR("Cannot load messages from %s", json_path);
        error = "Cannot load messages from SD card.";
    }
    if (cJSON_IsArray(arr)) {
        cJSON *item = NULL;
        cJSON_ArrayForEach(item, arr) {
            if (g_ui.count >= MAX_MESSAGES) break;

            const cJSON *j_issuer = cJSON_GetObjectItemCaseSensitive(item, "issuer");
            if (!cJSON_IsString(j_issuer)) {
                j_issuer = cJSON_GetObjectItemCaseSensitive(item, "sender");
            }
            const cJSON *j_text = cJSON_GetObjectItemCaseSensitive(item, "text");
            if (!cJSON_IsString(j_text)) {
                j_text = cJSON_GetObjectItemCaseSensitive(item, "message");
            }

            g_ui.items[g_ui.count].issuer = dup_str(
                cJSON_IsString(j_issuer) ? j_issuer->valuestring : "Unknown"
            );
            g_ui.items[g_ui.count].text = dup_str(
                cJSON_IsString(j_text) ? j_text->valuestring : ""
            );
            g_ui.count++;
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