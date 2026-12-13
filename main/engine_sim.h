#pragma once

#include "esp_err.h"

/* Starts a FreeRTOS task that simulates a sport motorcycle engine (idle up to
 * a 16000 rpm limiter, gear shifts, coasting) and feeds ui_rev_set_rpm().
 * The rev screen must already be created. */
esp_err_t engine_sim_start(void);
