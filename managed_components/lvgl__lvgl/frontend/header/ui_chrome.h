#ifndef UI_CHROME_H
#define UI_CHROME_H

#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_CHROME_HEADER_HEIGHT 80
#define UI_CHROME_FOOTER_HEIGHT 30
#define UI_CHROME_ARROW_GAP_PX  50

typedef struct {
    lv_obj_t *root;
    lv_obj_t *fuel_icon;
    lv_obj_t *bars_area;
    lv_obj_t *dist_label;
    lv_obj_t *bottom_line;
    uint8_t fuel_pct;       /* 0..100 */
    uint32_t distance_km;   /* e.g. remaining range / trip distance */
} ui_fuel_t;

typedef struct {
    lv_obj_t *header;
    lv_obj_t *footer;
    lv_obj_t *fuel_box;
    ui_fuel_t fuel;
    lv_obj_t *speed_digits[3];
    lv_obj_t *unit_lbl;
    lv_obj_t *gear_lbl;
    lv_obj_t *arrow_left_img;
    lv_obj_t *arrow_right_img;
} ui_chrome_t;


/* Attach persistent 80px header and 30px footer to a screen.
 * Any existing children on `scr` are preserved and placed in the middle. */
void ui_chrome_attach(lv_obj_t *scr, ui_chrome_t *out_chrome);

/* Update the speed (0..999) across all registered chrome instances. */
void ui_chrome_set_speed(int32_t speed);

/* Get the currently stored speed value (0..999). */
int32_t ui_chrome_get_speed(void);

/* Update the fuel level (clamped to 0..100) and stored distance on all screens. */
void ui_chrome_set_fuel_and_distance(uint8_t fuel_pct, uint32_t distance_km);

/* Update the gear indicator across all registered chrome instances.
 * Supported values: 'N', 'n', or '1'..'6' (invalid values fall back to 'N'). */
void ui_chrome_set_gear(char gear);

/* Get the current gear character ('N' or '1'..'6'). */
char ui_chrome_get_gear(void);

/* Configure arrow flashing frequency in Hz (default 2 Hz; 0 disables blinking).
 * Flashing is active only below 45 km/h; otherwise the arrows show as dim shadows. */
void ui_chrome_set_blink_hz(uint32_t hz);

/* Enable or disable arrow flashing while keeping the configured frequency.
 * The speed limit applies even when flashing is enabled. */
void ui_chrome_set_blink_enabled(bool enabled);

#ifdef __cplusplus
}
#endif

#endif /* UI_CHROME_H */