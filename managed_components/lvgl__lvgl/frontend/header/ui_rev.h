#ifndef UI_REV_H
#define UI_REV_H

#include "lvgl.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Create (or return existing) third screen with graphical rev counter. */
lv_obj_t *ui_rev_screen_create(void);

/* Load the rev counter screen. */
void ui_rev_screen_show(void);

/* Update engine speed in RPM (e.g., 0..16500). */
void ui_rev_set_rpm(uint32_t rpm);

/* Read last set engine speed in RPM. */
uint32_t ui_rev_get_rpm(void);

#ifdef __cplusplus
}
#endif

#endif /* UI_REV_H */