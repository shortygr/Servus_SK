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
    lv_obj_t *header;
    lv_obj_t *footer;
    lv_obj_t *speed_lbl;
    lv_obj_t *unit_lbl;
    lv_obj_t *gear_lbl;
    lv_obj_t *arrow_left_img;
    lv_obj_t *arrow_right_img;
} ui_chrome_t;

/* Attach persistent 80px header and 30px footer to a screen.
 * Any existing children on `scr` are preserved and placed in the middle. */
void ui_chrome_attach(lv_obj_t *scr, ui_chrome_t *out_chrome);

/* Update the 3-digit speed value (0..999) across all registered chrome instances. */
void ui_chrome_set_speed(int32_t speed);

/* Get the currently stored speed value (0..999). */
int32_t ui_chrome_get_speed(void);

/* Update the gear indicator across all registered chrome instances.
 * Supported values: 'N', 'n', or '1'..'6' (invalid values fall back to 'N'). */
void ui_chrome_set_gear(char gear);

/* Get the current gear character ('N' or '1'..'6'). */
char ui_chrome_get_gear(void);

/* Configure arrow flashing frequency in Hz (default 30 Hz; 0 disables blinking). */
void ui_chrome_set_blink_hz(uint32_t hz);

/* Enable or disable arrow flashing while keeping the configured frequency. */
void ui_chrome_set_blink_enabled(bool enabled);

#ifdef __cplusplus
}
#endif

#endif /* UI_CHROME_H */