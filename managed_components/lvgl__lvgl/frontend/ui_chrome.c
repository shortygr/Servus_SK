#include "ui_chrome.h"
#include "ui_icons.h"
#include "ui_fonts.h"
#include "lvgl.h"
#include <stdint.h>
#include <stdio.h>

#define FUEL_BAR_COUNT 10
#define FUEL_BAR_WIDTH 10
#define FUEL_BAR_GAP 5
#define FUEL_BAR_SLANT 5
#define FUEL_ICON_GAP 10
#define FUEL_GEAR_GAP 16
#define BLINK_SPEED_LIMIT_KMH 45

#define MAX_CHROME_INSTANCES 16



static uint8_t g_fuel_pct = 100;
static uint32_t g_distance_km;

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

static const lv_font_t *pick_speed_font(void)
{
    return &ChakraPetchSemiBoldItalic;
}

static const lv_font_t *pick_gear_font(void)
{
    return &ChakraPetchSemiBold;
}


/* Draw a slanted parallelogram bar using two triangles (LVGL 9 compatible) */
static void draw_slanted_bar(lv_layer_t *layer,
                             int32_t x, int32_t y,
                             int32_t w, int32_t h,
                             int32_t slant,
                             lv_color_t color)
{
    lv_draw_triangle_dsc_t tri1;
    lv_draw_triangle_dsc_t tri2;

    lv_draw_triangle_dsc_init(&tri1);
    tri1.color = color;
    tri1.opa = LV_OPA_COVER;
    tri1.p[0].x = x;             tri1.p[0].y = y + h;       /* bottom-left */
    tri1.p[1].x = x + slant;     tri1.p[1].y = y;           /* top-left */
    tri1.p[2].x = x + w + slant; tri1.p[2].y = y;           /* top-right */
    lv_draw_triangle(layer, &tri1);

    lv_draw_triangle_dsc_init(&tri2);
    tri2.color = color;
    tri2.opa = LV_OPA_COVER;
    tri2.p[0].x = x;             tri2.p[0].y = y + h;       /* bottom-left */
    tri2.p[1].x = x + w + slant; tri2.p[1].y = y;           /* top-right */
    tri2.p[2].x = x + w;         tri2.p[2].y = y + h;       /* bottom-right */
    lv_draw_triangle(layer, &tri2);
}

static lv_color_t fuel_active_color(uint8_t fuel_pct)
{
    if (fuel_pct <= 10) return lv_color_hex(0xFF0000);
    if (fuel_pct <= 20) return lv_color_hex(0xFFFF00);
    return lv_color_hex(0xFFFFFF);
}

static void apply_fuel_icon_color(lv_obj_t *icon, uint8_t fuel_pct)
{
    lv_obj_set_style_image_recolor(icon, fuel_active_color(fuel_pct), 0);
    lv_obj_set_style_image_recolor_opa(icon, fuel_pct <= 20 ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
}

static void fuel_bars_draw_event_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) return;

    lv_obj_t *obj = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);

    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);

    const int32_t bar_h = lv_area_get_height(&coords) - 4;
    const int32_t base_y = coords.y1 + 2;
    if (bar_h <= 0) return;

    const lv_color_t col_active = fuel_active_color(g_fuel_pct);
    const lv_color_t col_inactive = lv_color_hex(0x4A4A4A);

    for (uint8_t i = 0; i < FUEL_BAR_COUNT; i++) {
        int32_t x = coords.x1 + i * (FUEL_BAR_WIDTH + FUEL_BAR_GAP);
        int32_t fill = (int32_t)g_fuel_pct - i * FUEL_BAR_WIDTH;
        if (fill <= 0) {
            draw_slanted_bar(layer, x, base_y, FUEL_BAR_WIDTH, bar_h, FUEL_BAR_SLANT, col_inactive);
        }
        if (fill > 0) {
            fill = FUEL_BAR_WIDTH;
            draw_slanted_bar(layer, x, base_y, fill, bar_h, FUEL_BAR_SLANT, col_active);
        }
    }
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
    static const lv_image_colorkey_t black_key = {0};
    bool shadow = g_speed >= BLINK_SPEED_LIMIT_KMH;
    lv_opa_t opa = shadow ? LV_OPA_40 :
                   (g_blink_enabled && g_blink_hz > 0 && !g_blink_state_on)
                       ? LV_OPA_TRANSP : LV_OPA_COVER;

    for (size_t i = 0; i < g_instance_count; i++) {
        ui_chrome_t *inst = g_instances[i];
        if (!inst) continue;
        lv_obj_t *arrows[] = {inst->arrow_left_img, inst->arrow_right_img};
        for (size_t j = 0; j < 2; j++) {
            if (!arrows[j]) continue;
            lv_obj_set_style_opa(arrows[j], opa, 0);
            lv_obj_set_style_image_recolor(arrows[j], lv_color_hex(0xA0A0A0), 0);
            lv_obj_set_style_image_recolor_opa(arrows[j], shadow ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_image_colorkey(arrows[j], shadow ? &black_key : NULL, 0);
        }
    }
}

static void blink_timer_cb(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    if (!g_blink_enabled || g_blink_hz == 0 || g_speed >= BLINK_SPEED_LIMIT_KMH) {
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

    if (!g_blink_enabled || g_blink_hz == 0 || g_speed >= BLINK_SPEED_LIMIT_KMH) {
        if (g_blink_timer) {
            lv_timer_pause(g_blink_timer);
        }
        g_blink_state_on = true;
        apply_arrow_visibility();
        return;
    }

    apply_arrow_visibility();
    if (!g_blink_timer) {
        g_blink_timer = lv_timer_create(blink_timer_cb, half_period_ms, NULL);
    } else {
        lv_timer_set_period(g_blink_timer, half_period_ms);
        lv_timer_reset(g_blink_timer);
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

static void apply_speed(lv_obj_t *const digits[3], int32_t speed)
{
    static const char *const digit_text[] = {
        "0", "1", "2", "3", "4", "5", "6", "7", "8", "9"
    };
    lv_label_set_text_static(digits[0], speed >= 100 ? digit_text[speed / 100] : "");
    lv_label_set_text_static(digits[1], speed >= 10 ? digit_text[(speed / 10) % 10] : "");
    lv_label_set_text_static(digits[2], digit_text[speed % 10]);
}

void ui_chrome_set_speed(int32_t speed)
{
    if (speed < 0) speed = 0;
    if (speed > 999) speed = 999;
    bool crossed_blink_limit = (g_speed < BLINK_SPEED_LIMIT_KMH) !=
                               (speed < BLINK_SPEED_LIMIT_KMH);
    g_speed = speed;
    if (crossed_blink_limit) {
        ensure_blink_timer();
    }

    for (size_t i = 0; i < g_instance_count; i++) {
        if (g_instances[i]) {
            apply_speed(g_instances[i]->speed_digits, g_speed);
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

static ui_fuel_t create_fuel_box(lv_obj_t *header)
{
    const int32_t bars_width = FUEL_BAR_COUNT * FUEL_BAR_WIDTH +
                               (FUEL_BAR_COUNT - 1) * FUEL_BAR_GAP + FUEL_BAR_SLANT;
    const lv_font_t *gear_font = pick_large_font();
    int32_t gear_width = lv_font_get_glyph_width(gear_font, 'N', 0);
    for (uint32_t c = '1'; c <= '6'; c++) {
        int32_t width = lv_font_get_glyph_width(gear_font, c, 0);
        if (width > gear_width) gear_width = width;
    }

    ui_fuel_t fuel = {.fuel_pct = g_fuel_pct, .distance_km = g_distance_km};
    fuel.root = lv_obj_create(header);
    lv_obj_set_size(fuel.root, fuel_pump.header.w + FUEL_ICON_GAP + bars_width,
                    LV_MAX((int32_t)fuel_pump.header.h, 24));
    lv_obj_set_flex_flow(fuel.root, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(fuel.root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(fuel.root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(fuel.root, 0, 0);
    lv_obj_set_style_pad_all(fuel.root, 0, 0);
    lv_obj_set_style_pad_column(fuel.root, FUEL_ICON_GAP, 0);
    lv_obj_align(fuel.root, LV_ALIGN_RIGHT_MID, -(gear_width + FUEL_GEAR_GAP + 15), 0);
    lv_obj_set_scrollable(fuel.root, false);

    fuel.fuel_icon = lv_image_create(fuel.root);
    lv_image_set_src(fuel.fuel_icon, &fuel_pump);
    lv_obj_set_style_pad_all(fuel.fuel_icon, 0, 0);
    apply_fuel_icon_color(fuel.fuel_icon, g_fuel_pct);

    fuel.bars_area = lv_obj_create(fuel.root);
    lv_obj_set_size(fuel.bars_area, bars_width, 24);
    lv_obj_set_style_bg_opa(fuel.bars_area, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(fuel.bars_area, 0, 0);
    lv_obj_set_style_pad_all(fuel.bars_area, 0, 0);
    lv_obj_set_scrollable(fuel.bars_area, false);
    lv_obj_add_event_cb(fuel.bars_area, fuel_bars_draw_event_cb, LV_EVENT_DRAW_MAIN, NULL);
    return fuel;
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

    /* Left side: fixed digit cells and unit */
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

    lv_obj_t *digit_row = lv_obj_create(speed_row);
    lv_obj_set_size(digit_row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(digit_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_bg_opa(digit_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(digit_row, 0, 0);
    lv_obj_set_style_pad_all(digit_row, 0, 0);
    lv_obj_set_style_pad_column(digit_row, 0, 0);
    lv_obj_set_scrollable(digit_row, false);

    const lv_font_t *speed_font = pick_speed_font();
    int32_t digit_width = 0;
    for (uint32_t c = '0'; c <= '9'; c++) {
        int32_t width = lv_font_get_glyph_width(speed_font, c, 0);
        if (width > digit_width) digit_width = width;
    }

    lv_obj_t *speed_digits[3];
    for (size_t i = 0; i < 3; i++) {
        speed_digits[i] = lv_label_create(digit_row);
        lv_label_set_long_mode(speed_digits[i], LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_size(speed_digits[i], digit_width, lv_font_get_line_height(speed_font));
        lv_obj_set_style_text_color(speed_digits[i], lv_color_hex(0xF3F4F6), 0);
        lv_obj_set_style_text_font(speed_digits[i], speed_font, 0);
        lv_obj_set_style_text_align(speed_digits[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_all(speed_digits[i], 0, 0);
    }
    apply_speed(speed_digits, g_speed);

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

    ui_fuel_t fuel = create_fuel_box(header);

    lv_obj_t *left_img = lv_image_create(arrows_box);
    lv_image_set_src(left_img, &arrow_left);
    lv_obj_set_style_pad_all(left_img, 0, 0);

    lv_obj_t *right_img = lv_image_create(arrows_box);
    lv_image_set_src(right_img, &arrow_right);
    lv_obj_set_style_pad_all(right_img, 0, 0);

    /* Right side: Gear indicator ('N' green initially, '1'..'6' white) */
    lv_obj_t *gear_lbl = lv_label_create(header);
    lv_obj_set_style_text_font(gear_lbl, pick_gear_font(), 0);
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
        out_chrome->fuel_box = fuel.root;
        out_chrome->fuel = fuel;
        for (size_t i = 0; i < 3; i++) {
            out_chrome->speed_digits[i] = speed_digits[i];
        }
        out_chrome->unit_lbl = unit_lbl;
        out_chrome->gear_lbl = gear_lbl;
        out_chrome->arrow_left_img = left_img;
        out_chrome->arrow_right_img = right_img;
        register_instance(out_chrome);
    }

    apply_arrow_visibility();
    ensure_blink_timer();
}


void ui_chrome_set_fuel_and_distance(uint8_t fuel_pct, uint32_t distance_km)
{
    if (fuel_pct > 100) fuel_pct = 100;
    bool fuel_changed = fuel_pct != g_fuel_pct;
    bool distance_changed = distance_km != g_distance_km;
    if (!fuel_changed && !distance_changed) return;

    g_fuel_pct = fuel_pct;
    g_distance_km = distance_km;

    for (size_t i = 0; i < g_instance_count; i++) {
        if (!g_instances[i]) continue;
        ui_fuel_t *fuel = &g_instances[i]->fuel;
        fuel->fuel_pct = fuel_pct;
        fuel->distance_km = distance_km;
        if (fuel_changed && fuel->fuel_icon) {
            apply_fuel_icon_color(fuel->fuel_icon, fuel_pct);
        }
        if (fuel_changed && fuel->bars_area) {
            lv_obj_invalidate(fuel->bars_area);
        }
        if (distance_changed && fuel->dist_label) {
            char buf[24];
            snprintf(buf, sizeof(buf), "%lu km", (unsigned long)distance_km);
            lv_label_set_text(fuel->dist_label, buf);
        }
    }
}