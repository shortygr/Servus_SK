#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>

#include "ui_chrome.h"

static uint16_t framebuffer[1024 * 600];

static void flush_display(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    (void)area;
    (void)pixels;
    lv_display_flush_ready(display);
}

static void check_speed(ui_chrome_t *chrome, lv_obj_t *screen,
                        const char *hundreds, const char *tens, const char *ones,
                        const lv_area_t positions[4])
{
    const char *expected[] = {hundreds, tens, ones};
    lv_obj_update_layout(screen);
    for (size_t i = 0; i < 3; i++) {
        lv_area_t area;
        lv_obj_get_coords(chrome->speed_digits[i], &area);
        assert(strcmp(lv_label_get_text(chrome->speed_digits[i]), expected[i]) == 0);
        assert(area.x1 == positions[i].x1 && area.x2 == positions[i].x2);
        assert(area.y1 == positions[i].y1 && area.y2 == positions[i].y2);
    }
    lv_area_t unit;
    lv_obj_get_coords(chrome->unit_lbl, &unit);
    assert(unit.x1 == positions[3].x1 && unit.x2 == positions[3].x2);
    assert(unit.y1 == positions[3].y1 && unit.y2 == positions[3].y2);
}

static void check_arrows(const ui_chrome_t chromes[2], lv_opa_t expected)
{
    for (size_t i = 0; i < 2; i++) {
        assert(lv_obj_get_style_opa(chromes[i].arrow_left_img, LV_PART_MAIN) == expected);
        assert(lv_obj_get_style_opa(chromes[i].arrow_right_img, LV_PART_MAIN) == expected);
    }
}

static void check_shadow(const ui_chrome_t chromes[2], bool shadow)
{
    for (size_t i = 0; i < 2; i++) {
        lv_obj_t *arrows[] = {chromes[i].arrow_left_img, chromes[i].arrow_right_img};
        for (size_t j = 0; j < 2; j++) {
            lv_color_t color = lv_obj_get_style_image_recolor(arrows[j], LV_PART_MAIN);
            assert(lv_obj_get_style_image_recolor_opa(arrows[j], LV_PART_MAIN) ==
                   (shadow ? LV_OPA_COVER : LV_OPA_TRANSP));
            assert((lv_obj_get_style_image_colorkey(arrows[j], LV_PART_MAIN) != NULL) == shadow);
            assert(color.red == color.green && color.green == color.blue);
        }
    }
}

static void advance_blink(void)
{
    lv_tick_inc(250);
    lv_timer_handler();
}

static void check_fuel_layout(lv_obj_t *screen, const ui_chrome_t *chrome)
{
    lv_obj_update_layout(screen);
    lv_area_t fuel, icon, bars, left_arrow, right_arrow, gear, unit;
    lv_obj_get_coords(chrome->fuel_box, &fuel);
    lv_obj_get_coords(chrome->fuel.fuel_icon, &icon);
    lv_obj_get_coords(chrome->fuel.bars_area, &bars);
    lv_obj_get_coords(chrome->arrow_left_img, &left_arrow);
    lv_obj_get_coords(chrome->arrow_right_img, &right_arrow);
    lv_obj_get_coords(chrome->gear_lbl, &gear);
    lv_obj_get_coords(chrome->unit_lbl, &unit);
    assert(lv_obj_get_parent(chrome->fuel.fuel_icon) == chrome->fuel_box);
    assert(lv_obj_get_parent(chrome->fuel.bars_area) == chrome->fuel_box);
    assert(lv_obj_get_style_bg_opa(chrome->fuel_box, LV_PART_MAIN) == LV_OPA_TRANSP);
    assert(icon.x1 >= fuel.x1 && icon.x2 <= fuel.x2 && icon.y1 >= fuel.y1 && icon.y2 <= fuel.y2);
    assert(bars.x1 >= fuel.x1 && bars.x2 <= fuel.x2 && bars.y1 >= fuel.y1 && bars.y2 <= fuel.y2);
    assert(icon.x2 < bars.x1);
    assert(unit.x2 < left_arrow.x1 && right_arrow.x2 < fuel.x1 && fuel.x2 < gear.x1);
    assert(lv_area_get_width(&fuel) < 300);
}

static uint16_t fuel_pixel(const ui_chrome_t *chrome, unsigned bar)
{
    lv_area_t bars;
    lv_obj_get_coords(chrome->fuel.bars_area, &bars);
    return framebuffer[(bars.y1 + 12) * 800 + bars.x1 + (int32_t)bar * 15 + 7];
}

static void count_fuel_draws(lv_event_t *event)
{
    unsigned *count = lv_event_get_user_data(event);
    (*count)++;
}

int main(void)
{
    lv_init();
    lv_display_t *display = lv_display_create(800, 480);
    assert(display != NULL);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, framebuffer, NULL, sizeof(framebuffer), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, flush_display);
    lv_obj_t *screens[3];
    ui_chrome_t chromes[3] = {0};
    lv_area_t positions[2][4];
    lv_area_t fuel_positions[2];
    ui_chrome_set_fuel_and_distance(50, 120);
    for (size_t i = 0; i < 2; i++) {
        screens[i] = lv_obj_create(NULL);
        ui_chrome_attach(screens[i], &chromes[i]);
        assert(chromes[i].fuel.fuel_pct == 50 && chromes[i].fuel.distance_km == 120);
        check_fuel_layout(screens[i], &chromes[i]);
        lv_obj_get_coords(chromes[i].fuel_box, &fuel_positions[i]);
        lv_obj_update_layout(screens[i]);
        for (size_t digit = 0; digit < 3; digit++) {
            lv_obj_get_coords(chromes[i].speed_digits[digit], &positions[i][digit]);
        }
        lv_obj_get_coords(chromes[i].unit_lbl, &positions[i][3]);
    }
    for (size_t n = 0; n < 6; n++) {
        ui_chrome_set_gear(n % 2 == 0 ? '1' : 'N');
        for (size_t i = 0; i < 2; i++) {
            lv_area_t fuel;
            check_fuel_layout(screens[i], &chromes[i]);
            lv_obj_get_coords(chromes[i].fuel_box, &fuel);
            assert(fuel.x1 == fuel_positions[i].x1 && fuel.x2 == fuel_positions[i].x2);
            assert(fuel.y1 == fuel_positions[i].y1 && fuel.y2 == fuel_positions[i].y2);
        }
    }

    lv_screen_load(screens[0]);
    lv_refr_now(display);
    uint16_t active_fuel = fuel_pixel(&chromes[0], 4);
    uint16_t inactive_fuel = fuel_pixel(&chromes[0], 5);
    assert(active_fuel != inactive_fuel);
    ui_chrome_set_fuel_and_distance(0, 42);
    lv_refr_now(display);
    assert(fuel_pixel(&chromes[0], 0) == inactive_fuel);
    lv_screen_load(screens[1]);
    lv_refr_now(display);
    assert(fuel_pixel(&chromes[1], 0) == inactive_fuel);
    assert(chromes[0].fuel.distance_km == 42 && chromes[1].fuel.distance_km == 42);
    screens[2] = lv_obj_create(NULL);
    ui_chrome_attach(screens[2], &chromes[2]);
    assert(chromes[2].fuel.fuel_pct == 0 && chromes[2].fuel.distance_km == 42);
    check_fuel_layout(screens[2], &chromes[2]);
    ui_chrome_set_fuel_and_distance(255, 99);
    for (size_t i = 0; i < 3; i++) {
        assert(chromes[i].fuel.fuel_pct == 100 && chromes[i].fuel.distance_km == 99);
        lv_screen_load(screens[i]);
        lv_refr_now(display);
        assert(fuel_pixel(&chromes[i], 9) == active_fuel);
    }
    lv_screen_load(screens[0]);
    lv_refr_now(display);
    unsigned fuel_draws = 0;
    lv_obj_add_event_cb(chromes[0].fuel.bars_area, count_fuel_draws, LV_EVENT_DRAW_MAIN, &fuel_draws);
    ui_chrome_set_fuel_and_distance(100, 100);
    lv_refr_now(display);
    assert(fuel_draws == 0 && chromes[0].fuel.distance_km == 100);
    lv_area_t bars;
    lv_obj_get_coords(chromes[0].fuel.bars_area, &bars);
    uint16_t last_bar[15 * 24];
    for (int y = 0; y < 24; y++) {
        for (int x = 0; x < 15; x++) {
            last_bar[y * 15 + x] = framebuffer[(bars.y1 + y) * 800 + bars.x1 + 135 + x];
        }
    }
    ui_chrome_set_fuel_and_distance(99, 100);
    lv_refr_now(display);
    assert(fuel_draws > 0);
    for (size_t i = 0; i < 3; i++) {
        assert(chromes[i].fuel.fuel_pct == 99 && chromes[i].fuel.distance_km == 100);
    }
    bool changed = false;
    for (int y = 0; y < 24; y++) {
        for (int x = 0; x < 15; x++) {
            if (last_bar[y * 15 + x] != framebuffer[(bars.y1 + y) * 800 + bars.x1 + 135 + x]) {
                changed = true;
            }
        }
    }
    assert(changed);
    fuel_draws = 0;
    ui_chrome_set_fuel_and_distance(99, 100);
    lv_refr_now(display);
    assert(fuel_draws == 0);
    const struct {
        uint8_t level;
        uint16_t color;
    } fuel_colors[] = {
        {21, 0xFFFF}, {20, 0xFFE0}, {11, 0xFFE0},
        {10, 0xF800}, {1, 0xF800}, {0, 0xF800}
    };
    for (size_t c = 0; c < sizeof(fuel_colors) / sizeof(fuel_colors[0]); c++) {
        ui_chrome_set_fuel_and_distance(fuel_colors[c].level, 100);
        lv_refr_now(display);
        assert(fuel_pixel(&chromes[0], 9) == inactive_fuel);
        if (fuel_colors[c].level >= 10) {
            bool bar_has_color = false;
            for (int32_t y = bars.y1; y <= bars.y2; y++) {
                for (int32_t x = bars.x1; x < bars.x1 + 15; x++) {
                    if (framebuffer[y * 800 + x] == fuel_colors[c].color) bar_has_color = true;
                }
            }
            assert(bar_has_color);
        } else if (fuel_colors[c].level == 1) {
            bool red_partial_bar = false;
            for (int32_t y = bars.y1; y <= bars.y2; y++) {
                for (int32_t x = bars.x1; x < bars.x1 + 15; x++) {
                    uint16_t pixel = framebuffer[y * 800 + x];
                    unsigned red = (pixel >> 11) & 31;
                    unsigned green = (pixel >> 5) & 63;
                    unsigned blue = pixel & 31;
                    if (red > 8 && red * 2 > green + 4 && red > blue + 2) {
                        red_partial_bar = true;
                    }
                }
            }
            assert(red_partial_bar);
        }
        lv_area_t icon;
        lv_obj_get_coords(chromes[0].fuel.fuel_icon, &icon);
        bool icon_has_color = false;
        for (int32_t y = icon.y1; y <= icon.y2; y++) {
            for (int32_t x = icon.x1; x <= icon.x2; x++) {
                if (framebuffer[y * 800 + x] == fuel_colors[c].color) icon_has_color = true;
            }
        }
        assert(icon_has_color);
        for (size_t i = 0; i < 3; i++) {
            assert(lv_obj_get_style_image_recolor_opa(chromes[i].fuel.fuel_icon, LV_PART_MAIN) ==
                   (fuel_colors[c].level <= 20 ? LV_OPA_COVER : LV_OPA_TRANSP));
        }
    }
    const struct {
        int32_t speed;
        const char *hundreds;
        const char *tens;
        const char *ones;
    } cases[] = {
        {0, "", "", "0"}, {1, "", "", "1"}, {9, "", "", "9"},
        {10, "", "1", "0"}, {99, "", "9", "9"}, {100, "1", "0", "0"},
        {188, "1", "8", "8"}, {999, "9", "9", "9"},
        {-1, "", "", "0"}, {1000, "9", "9", "9"}
    };
    for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        ui_chrome_set_speed(cases[c].speed);
        for (size_t i = 0; i < 2; i++) {
            check_speed(&chromes[i], screens[i], cases[c].hundreds, cases[c].tens,
                        cases[c].ones, positions[i]);
        }
    }
    ui_chrome_set_speed(46);
    check_arrows(chromes, LV_OPA_40);
    check_shadow(chromes, true);
    lv_screen_load(screens[0]);
    lv_obj_update_layout(screens[0]);
    lv_refr_now(display);
    lv_area_t arrow_area;
    lv_obj_get_coords(chromes[0].arrow_left_img, &arrow_area);
    uint16_t pixel = framebuffer[(arrow_area.y1 + 21) * 800 + arrow_area.x1 + 28];
    int red = (pixel >> 11) & 31;
    int green = (pixel >> 5) & 63;
    int blue = pixel & 31;
    assert(red > 2 && red < 20);
    assert(green >= red * 2 - 2 && green <= red * 2 + 2);
    assert(blue >= red - 1 && blue <= red + 1);
    uint16_t corner = framebuffer[arrow_area.y1 * 800 + arrow_area.x1];
    assert(((corner >> 11) & 31) < red);
    assert(corner == framebuffer[arrow_area.y1 * 800 + arrow_area.x1 - 1]);
    advance_blink();
    check_arrows(chromes, LV_OPA_40);
    ui_chrome_set_speed(44);
    check_arrows(chromes, LV_OPA_COVER);
    check_shadow(chromes, false);
    lv_refr_now(display);
    pixel = framebuffer[(arrow_area.y1 + 21) * 800 + arrow_area.x1 + 28];
    assert(((pixel >> 5) & 63) > ((pixel >> 11) & 31) * 2 + 5);
    lv_tick_inc(125);
    lv_timer_handler();
    ui_chrome_set_speed(43);
    lv_tick_inc(125);
    lv_timer_handler();
    check_arrows(chromes, LV_OPA_TRANSP);
    ui_chrome_set_speed(45);
    check_arrows(chromes, LV_OPA_40);
    check_shadow(chromes, true);
    advance_blink();
    check_arrows(chromes, LV_OPA_40);
    ui_chrome_set_speed(44);
    check_arrows(chromes, LV_OPA_COVER);
    check_shadow(chromes, false);
    advance_blink();
    check_arrows(chromes, LV_OPA_TRANSP);
    ui_chrome_set_blink_enabled(false);
    check_arrows(chromes, LV_OPA_COVER);
    advance_blink();
    check_arrows(chromes, LV_OPA_COVER);
    ui_chrome_set_blink_enabled(true);
    advance_blink();
    check_arrows(chromes, LV_OPA_TRANSP);
    ui_chrome_set_blink_hz(0);
    check_arrows(chromes, LV_OPA_COVER);
    advance_blink();
    check_arrows(chromes, LV_OPA_COVER);
    ui_chrome_set_blink_hz(2);
    ui_chrome_set_speed(0);
    advance_blink();
    check_arrows(chromes, LV_OPA_TRANSP);
    lv_display_set_resolution(display, 1024, 600);
    for (size_t i = 0; i < 3; i++) check_fuel_layout(screens[i], &chromes[i]);
    return 0;
}
