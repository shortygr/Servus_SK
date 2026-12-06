#ifndef UI_SPLASH_H
#define UI_SPLASH_H

#include "lvgl.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*ui_splash_done_cb_t)(void *user_data);

/* Show `bmw` centered on a pure black screen (no header/footer) for
 * `duration_ms` (e.g. 10000 for ~10s), then call `on_done`. */
void ui_splash_start(uint32_t duration_ms,
                     ui_splash_done_cb_t on_done,
                     void *user_data);

/* Optional: skip the remaining splash timer immediately and run `on_done`. */
void ui_splash_skip(void);

#ifdef __cplusplus
}
#endif

#endif /* UI_SPLASH_H */