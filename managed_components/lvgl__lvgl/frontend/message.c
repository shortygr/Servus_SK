#include "lvgl.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>

/* Helper: read entire file into a null-terminated buffer */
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

/* Helper: deterministic accent color from issuer name */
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
    for (const char *p = name; *p; p++) {
        hash ^= (uint8_t)(*p);
        hash *= 16777619u;
    }
    return lv_color_hex(palette[hash % n]);
}

/* Create a single styled message card */
static void create_message_card(lv_obj_t *parent,
                                const char *issuer,
                                const char *role,
                                const char *time_str,
                                const char *message_text)
{
    lv_color_t accent = issuer_accent_color(issuer ? issuer : "Unknown");

    /* Card container */
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(card, 14, 0);
    lv_obj_set_style_pad_row(card, 8, 0);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x161B22), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x262F3D), 0);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_FULL, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    /* Left accent bar on the card */
    lv_obj_set_style_border_width(card, 3, LV_PART_MAIN);
    lv_obj_set_style_border_side(card, LV_BORDER_SIDE_LEFT, LV_PART_MAIN);
    lv_obj_set_style_border_color(card, accent, LV_PART_MAIN);

    /* Header row: Avatar badge + Issuer + Role + Timestamp */
    lv_obj_t *header = lv_obj_create(card);
    lv_obj_set_width(header, lv_pct(100));
    lv_obj_set_height(header, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header,
                          LV_FLEX_ALIGN_SPACE_BETWEEN,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);
    lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);

    /* Left group: Avatar circle + Name/Role */
    lv_obj_t *left_group = lv_obj_create(header);
    lv_obj_set_width(left_group, LV_SIZE_CONTENT);
    lv_obj_set_height(left_group, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(left_group, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(left_group,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(left_group, 10, 0);
    lv_obj_set_style_bg_opa(left_group, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(left_group, 0, 0);
    lv_obj_set_style_pad_all(left_group, 0, 0);
    lv_obj_clear_flag(left_group, LV_OBJ_FLAG_SCROLLABLE);

    /* Initials avatar badge */
    lv_obj_t *avatar = lv_obj_create(left_group);
    lv_obj_set_size(avatar, 32, 32);
    lv_obj_set_style_radius(avatar, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(avatar, accent, 0);
    lv_obj_set_style_bg_opa(avatar, LV_OPA_20, 0);
    lv_obj_set_style_border_width(avatar, 1, 0);
    lv_obj_set_style_border_color(avatar, accent, 0);
    lv_obj_set_style_pad_all(avatar, 0, 0);
    lv_obj_clear_flag(avatar, LV_OBJ_FLAG_SCROLLABLE);

    char initial[2] = { (issuer && issuer[0]) ? issuer[0] : '?', '\0' };
    lv_obj_t *avatar_lbl = lv_label_create(avatar);
    lv_label_set_text(avatar_lbl, initial);
    lv_obj_set_style_text_color(avatar_lbl, accent, 0);
    lv_obj_set_style_text_font(avatar_lbl, &lv_font_montserrat_14, 0);
    lv_obj_center(avatar_lbl);

    /* Issuer name & optional role pill */
    lv_obj_t *name_lbl = lv_label_create(left_group);
    lv_label_set_text(name_lbl, issuer ? issuer : "Unknown");
    lv_obj_set_style_text_color(name_lbl, lv_color_hex(0xF0F6FC), 0);
    lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_14, 0);

    if (role && role[0] != '\0') {
        lv_obj_t *pill = lv_obj_create(left_group);
        lv_obj_set_size(pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_radius(pill, 6, 0);
        lv_obj_set_style_bg_color(pill, lv_color_hex(0x212834), 0);
        lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(pill, 0, 0);
        lv_obj_set_style_pad_hor(pill, 7, 0);
        lv_obj_set_style_pad_ver(pill, 2, 0);
        lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *role_lbl = lv_label_create(pill);
        lv_label_set_text(role_lbl, role);
        lv_obj_set_style_text_color(role_lbl, lv_color_hex(0x9BA3B0), 0);
        lv_obj_set_style_text_font(role_lbl, &lv_font_montserrat_12, 0);
    }

    /* Right side: optional timestamp */
    if (time_str && time_str[0] != '\0') {
        lv_obj_t *time_lbl = lv_label_create(header);
        lv_label_set_text(time_lbl, time_str);
        lv_obj_set_style_text_color(time_lbl, lv_color_hex(0x6E7681), 0);
        lv_obj_set_style_text_font(time_lbl, &lv_font_montserrat_12, 0);
    }

    /* Message body */
    lv_obj_t *body_lbl = lv_label_create(card);
    lv_obj_set_width(body_lbl, lv_pct(100));
    lv_label_set_long_mode(body_lbl, LV_LABEL_LONG_WRAP);
    lv_label_set_text(body_lbl, message_text ? message_text : "");
    lv_obj_set_style_text_color(body_lbl, lv_color_hex(0xC9D1D9), 0);
    lv_obj_set_style_text_font(body_lbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_line_space(body_lbl, 4, 0);
}

/* Build the full message feed screen from a JSON file */
void ui_show_messages_from_json(const char *json_path)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0D1117), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 16, 0);
    lv_obj_set_style_pad_row(scr, 12, 0);

    /* Top bar title */
    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "Messages");
    lv_obj_set_style_text_color(title, lv_color_hex(0xE6EDF3), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);

    /* Scrollable feed container */
    lv_obj_t *list = lv_obj_create(scr);
    lv_obj_set_width(list, lv_pct(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 10, 0);
    lv_obj_set_style_pad_hor(list, 0, 0);
    lv_obj_set_style_pad_ver(list, 4, 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);

    char *raw_json = read_file_alloc(json_path);
    if (!raw_json) {
        lv_obj_t *err = lv_label_create(list);
        lv_label_set_text(err, "Unable to read messages JSON file.");
        lv_obj_set_style_text_color(err, lv_color_hex(0xF85149), 0);
        return;
    }

    cJSON *root = cJSON_Parse(raw_json);
    free(raw_json);

    if (!root) {
        lv_obj_t *err = lv_label_create(list);
        lv_label_set_text(err, "Invalid JSON syntax.");
        lv_obj_set_style_text_color(err, lv_color_hex(0xF85149), 0);
        return;
    }

    /* Supports either { "messages": [ ... ] } or a top-level [ ... ] array */
    cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "messages");

    if (cJSON_IsArray(arr)) {
        cJSON *item = NULL;
        cJSON_ArrayForEach(item, arr) {
            const cJSON *j_issuer = cJSON_GetObjectItemCaseSensitive(item, "issuer");
            if (!cJSON_IsString(j_issuer)) {
                j_issuer = cJSON_GetObjectItemCaseSensitive(item, "sender");
            }
            const cJSON *j_role = cJSON_GetObjectItemCaseSensitive(item, "role");
            const cJSON *j_time = cJSON_GetObjectItemCaseSensitive(item, "time");
            const cJSON *j_text = cJSON_GetObjectItemCaseSensitive(item, "text");
            if (!cJSON_IsString(j_text)) {
                j_text = cJSON_GetObjectItemCaseSensitive(item, "message");
            }

            create_message_card(
                list,
                cJSON_IsString(j_issuer) ? j_issuer->valuestring : "Unknown",
                cJSON_IsString(j_role) ? j_role->valuestring : "",
                cJSON_IsString(j_time) ? j_time->valuestring : "",
                cJSON_IsString(j_text) ? j_text->valuestring : ""
            );
        }
    }

    cJSON_Delete(root);
}