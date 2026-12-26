#pragma once

#include "esp_err.h"
#include "engine_sim_replay.h"

/* Called on the LVGL task after new data is available. Updates may be
 * coalesced if LVGL is busy; the callback receives the latest complete sample. */
typedef void (*engine_sim_update_cb_t)(const engine_sim_data_t *data);

/* Start once, after the LVGL adapter is running. Playback continues across screens. */
esp_err_t engine_sim_start(engine_sim_update_cb_t callback);

/* Thread-safe snapshot of the latest sample. */
void engine_sim_get_data(engine_sim_data_t *data);
