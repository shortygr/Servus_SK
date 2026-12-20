#include "ui_chrome.h"
#include "ui_icons.h"
#include <stdio.h>


#define MAX_CHROME_INSTANCES 16

static int32_t g_speed = 100;
static char g_gear = 'N';
static uint32_t g_blink_hz = 2;
static bool g_blink_enabled = true;
static bool g_blink_state_on = true;
static lv_timer_t *g_blink_timer = NULL;

static ui_chrome_t *g_instances[MAX_CHROME_INSTANCES] = {0};
static size_t g_instance_count = 0;

/* Fixed size: independent of which large Montserrat fonts are enabled */
static const lv_font_t *pick_large_font(void)
{
#if LV_FONT_MONTSERRAT_48
    return &lv_font_montserrat_48;
#elif LV_FONT_MONTSERRAT_44
    return &lv_font_montserrat_44;
#elif LV_FONT_MONTSERRAT_40
    return &lv_font_montserrat_40;
#elif LV_FONT_MONTSERRAT_36
    return &lv_font_montserrat_36;
#elif LV_FONT_MONTSERRAT_28
    return &lv_font_montserrat_28;
#else
    return LV_FONT_DEFAULT;
#endif
}

static char normalize_gear(char gear)
{
    if (gear == 'n' || gear == 'N') {
        return 'N';
    }
    if (gear >= '1' && gear <= '6') {
        return gear;
    }
    return 'N';
}

static lv_color_t gear_color(char gear)
{
    return (gear == 'N') ? lv_color_hex(0x22C55E) : lv_color_hex(0xF3F4F6);
}

static void apply_gear_to_label(lv_obj_t *lbl, char gear)
{
    if (!lbl) return;
    char buf[2] = { gear, '\0' };
    lv_label_set_text(lbl, buf);
    lv_obj_set_style_text_color(lbl, gear_color(gear), 0);
}

static void apply_arrow_visibility(void)
{
    lv_opa_t opa = (g_blink_enabled && g_blink_hz > 0 && !g_blink_state_on)
                       ? LV_OPA_TRANSP
                       : LV_OPA_COVER;

    for (size_t i = 0; i < g_instance_count; i++) {
        ui_chrome_t *inst = g_instances[i];
        if (!inst) continue;
        if (inst->arrow_left_img) {
            lv_obj_set_style_opa(inst->arrow_left_img, opa, 0);
        }
        if (inst->arrow_right_img) {
            lv_obj_set_style_opa(inst->arrow_right_img, opa, 0);
        }
    }
}

static void blink_timer_cb(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    if (!g_blink_enabled || g_blink_hz == 0) {
        g_blink_state_on = true;
        apply_arrow_visibility();
        return;
    }
    g_blink_state_on = !g_blink_state_on;
    apply_arrow_visibility();
}

static void ensure_blink_timer(void)
{
    /* Half-period in ms for `g_blink_hz` full cycles per second: 1000 / (2 * hz) */
    uint32_t half_period_ms = (g_blink_hz > 0) ? (500u / g_blink_hz) : 0;
    if (half_period_ms == 0 && g_blink_hz > 0) {
        half_period_ms = 1;
    }

    if (!g_blink_enabled || g_blink_hz == 0) {
        if (g_blink_timer) {
            lv_timer_pause(g_blink_timer);
        }
        g_blink_state_on = true;
        apply_arrow_visibility();
        return;
    }

    if (!g_blink_timer) {
        g_blink_timer = lv_timer_create(blink_timer_cb, half_period_ms, NULL);
    } else {
        lv_timer_set_period(g_blink_timer, half_period_ms);
        lv_timer_resume(g_blink_timer);
    }
}

static void register_instance(ui_chrome_t *chrome)
{
    if (!chrome) return;
    for (size_t i = 0; i < g_instance_count; i++) {
        if (g_instances[i] == chrome) return;
    }
    if (g_instance_count < MAX_CHROME_INSTANCES) {
        g_instances[g_instance_count++] = chrome;
    }
}

static void format_speed(char *buf, size_t len, int32_t speed)
{
    if (speed < 0) speed = 0;
    if (speed > 999) speed = 999;
    snprintf(buf, len, "%03ld", (long)speed);
}

void ui_chrome_set_speed(int32_t speed)
{
    if (speed < 0) speed = 0;
    if (speed > 999) speed = 999;
    g_speed = speed;

    char buf[8];
    format_speed(buf, sizeof(buf), g_speed);

    for (size_t i = 0; i < g_instance_count; i++) {
        if (g_instances[i] && g_instances[i]->speed_lbl) {
            lv_label_set_text(g_instances[i]->speed_lbl, buf);
        }
    }
}

int32_t ui_chrome_get_speed(void)
{
    return g_speed;
}

void ui_chrome_set_gear(char gear)
{
    g_gear = normalize_gear(gear);

    for (size_t i = 0; i < g_instance_count; i++) {
        if (g_instances[i] && g_instances[i]->gear_lbl) {
            apply_gear_to_label(g_instances[i]->gear_lbl, g_gear);
        }
    }
}

char ui_chrome_get_gear(void)
{
    return g_gear;
}

void ui_chrome_set_blink_hz(uint32_t hz)
{
    g_blink_hz = hz;
    ensure_blink_timer();
}

void ui_chrome_set_blink_enabled(bool enabled)
{
    g_blink_enabled = enabled;
    ensure_blink_timer();
}

void ui_chrome_attach(lv_obj_t *scr, ui_chrome_t *out_chrome)
{
    if (!scr) return;

    uint32_t existing_children = lv_obj_get_child_count(scr);

    lv_obj_set_style_bg_color(scr, lv_color_hex(0x09090B), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_style_pad_row(scr, 0, 0);
    lv_obj_set_scrollable(scr, false);

    /* 80 px Header */
    lv_obj_t *header = lv_obj_create(scr);
    lv_obj_set_width(header, lv_pct(100));
    lv_obj_set_height(header, UI_CHROME_HEADER_HEIGHT);
    lv_obj_set_style_bg_color(header, lv_color_hex(0x09090B), 0);
    lv_obj_set_style_bg_opa(header, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_radius(header, 0, 0);
    lv_obj_set_style_pad_left(header, 24, 0);
    lv_obj_set_style_pad_right(header, 24, 0);
    lv_obj_set_style_pad_top(header, 12, 0);
    lv_obj_set_style_pad_bottom(header, 4, 0);
    lv_obj_set_scrollable(header, false);
    lv_obj_move_to_index(header, 0);

    /* Left side: [100] + [km/h aligned near top] */
    lv_obj_t *speed_row = lv_obj_create(header);
    lv_obj_set_size(speed_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(speed_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(speed_row,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_bg_opa(speed_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(speed_row, 0, 0);
    lv_obj_set_style_pad_all(speed_row, 0, 0);
    lv_obj_set_style_pad_column(speed_row, 8, 0);
    lv_obj_align(speed_row, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_scrollable(speed_row, false);

    char speed_buf[8];
    format_speed(speed_buf, sizeof(speed_buf), g_speed);

    lv_obj_t *speed_lbl = lv_label_create(speed_row);
    lv_label_set_text(speed_lbl, speed_buf);
    lv_obj_set_style_text_color(speed_lbl, lv_color_hex(0xF3F4F6), 0);
    lv_obj_set_style_text_font(speed_lbl, pick_large_font(), 0);
    lv_obj_set_style_pad_all(speed_lbl, 0, 0);

    lv_obj_t *unit_lbl = lv_label_create(speed_row);
    lv_label_set_text(unit_lbl, "km/h");
    lv_obj_set_style_text_color(unit_lbl, lv_color_hex(0xD1D5DB), 0);
#if LV_FONT_MONTSERRAT_14
    lv_obj_set_style_text_font(unit_lbl, &lv_font_montserrat_14, 0);
#elif LV_FONT_MONTSERRAT_12
    lv_obj_set_style_text_font(unit_lbl, &lv_font_montserrat_12, 0);
#endif
    lv_obj_set_style_pad_top(unit_lbl, 8, 0);

    /* Center row: left arrow left of center, right arrow right of center, 50px gap */
    lv_obj_t *arrows_box = lv_obj_create(header);
    lv_obj_set_size(arrows_box, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(arrows_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(arrows_box,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(arrows_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(arrows_box, 0, 0);
    lv_obj_set_style_pad_all(arrows_box, 0, 0);
    lv_obj_set_style_pad_column(arrows_box, UI_CHROME_ARROW_GAP_PX, 0);
    lv_obj_align(arrows_box, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_scrollable(arrows_box, false);

    lv_obj_t *left_img = lv_image_create(arrows_box);
    lv_image_set_src(left_img, &arrow_left);
    lv_obj_set_style_pad_all(left_img, 0, 0);

    lv_obj_t *right_img = lv_image_create(arrows_box);
    lv_image_set_src(right_img, &arrow_right);
    lv_obj_set_style_pad_all(right_img, 0, 0);

    /* Right side: Gear indicator ('N' green initially, '1'..'6' white) */
    lv_obj_t *gear_lbl = lv_label_create(header);
    lv_obj_set_style_text_font(gear_lbl, pick_large_font(), 0);
    lv_obj_set_style_pad_all(gear_lbl, 0, 0);
    lv_obj_align(gear_lbl, LV_ALIGN_RIGHT_MID, 0, 0);
    apply_gear_to_label(gear_lbl, g_gear);

    /* 30 px Empty Footer */
    lv_obj_t *footer = lv_obj_create(scr);
    lv_obj_set_width(footer, lv_pct(100));
    lv_obj_set_height(footer, UI_CHROME_FOOTER_HEIGHT);
    lv_obj_set_style_bg_color(footer, lv_color_hex(0x09090B), 0);
    lv_obj_set_style_bg_opa(footer, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(footer, 0, 0);
    lv_obj_set_style_radius(footer, 0, 0);
    lv_obj_set_style_pad_all(footer, 0, 0);
    lv_obj_set_scrollable(footer, false);

    /* Keep any pre-existing content children between header (index 0) and footer (last) */
    if (existing_children > 0) {
        for (uint32_t i = 0; i < existing_children; i++) {
            lv_obj_t *child = lv_obj_get_child(scr, 1);
            lv_obj_move_to_index(child, (int32_t)(lv_obj_get_child_count(scr) - 2));
        }
    }

    if (out_chrome) {
        out_chrome->header = header;
        out_chrome->footer = footer;
        out_chrome->speed_lbl = speed_lbl;
        out_chrome->unit_lbl = unit_lbl;
        out_chrome->gear_lbl = gear_lbl;
        out_chrome->arrow_left_img = left_img;
        out_chrome->arrow_right_img = right_img;
        register_instance(out_chrome);
    }

    apply_arrow_visibility();
    ensure_blink_timer();
}
