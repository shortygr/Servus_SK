#pragma once

#include "esp_err.h"

/* Call with the LVGL adapter lock held, after the rev screen is created.
 * Starting again while running has no effect; restarting after stop begins at idle. */
esp_err_t engine_sim_start(void);

/* Call with the LVGL adapter lock held. */
void engine_sim_stop(void);
