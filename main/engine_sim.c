#include "engine_sim.h"

#include <errno.h>
#include <string.h>

#include "esp_log.h"
#include "esp_lv_adapter.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "sd.h"

#define SIM_NOTIFY_UPDATE (1u << 0)
#define SIM_NOTIFY_STOP   (1u << 1)

#define REPLAY_PATH MOUNT_POINT "/data/20261221_10ms.asc"

static const char *TAG = "engine_sim";
static portMUX_TYPE data_lock = portMUX_INITIALIZER_UNLOCKED;
static engine_sim_data_t latest_data;
static engine_sim_update_cb_t update_cb;
static bool notification_pending;
static bool started;
static TaskHandle_t notifier_task;

void engine_sim_get_data(engine_sim_data_t *data)
{
    if (data == NULL) {
        ESP_LOGE(TAG, "Cannot read simulation data into a null pointer");
        return;
    }
    portENTER_CRITICAL(&data_lock);
    *data = latest_data;
    portEXIT_CRITICAL(&data_lock);
}

static void notify_lvgl(void *user_data)
{
    (void)user_data;
    engine_sim_data_t data;
    notification_pending = false;
    engine_sim_get_data(&data);
    update_cb(&data);
}

static void engine_sim_notifier_task(void *arg)
{
    (void)arg;
    for (;;) {
        uint32_t events;
        xTaskNotifyWait(0, UINT32_MAX, &events, portMAX_DELAY);
        if (events & SIM_NOTIFY_UPDATE) {
            esp_err_t err = esp_lv_adapter_lock(-1);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Could not lock LVGL: %s", esp_err_to_name(err));
                if (events & SIM_NOTIFY_STOP) {
                    xTaskNotify(notifier_task, events, eSetBits);
                    vTaskDelay(pdMS_TO_TICKS(ENGINE_SIM_PERIOD_MS));
                }
                continue;
            }
            if (!notification_pending) {
                if (lv_async_call(notify_lvgl, NULL) == LV_RESULT_OK) {
                    notification_pending = true;
                } else {
                    ESP_LOGE(TAG, "Could not schedule LVGL update");
                    if (events & SIM_NOTIFY_STOP) {
                        xTaskNotify(notifier_task, events, eSetBits);
                    }
                    esp_lv_adapter_unlock();
                    if (events & SIM_NOTIFY_STOP) {
                        vTaskDelay(pdMS_TO_TICKS(ENGINE_SIM_PERIOD_MS));
                    }
                    continue;
                }
            }
            esp_lv_adapter_unlock();
        }
        if (events & SIM_NOTIFY_STOP) {
            vTaskDelete(NULL);
            return;
        }
    }
}

static void engine_sim_task(void *arg)
{
    (void)arg;
    FILE *file = fopen(REPLAY_PATH, "rb");
    if (file == NULL) {
        ESP_LOGE(TAG, "Cannot open %s: %s", REPLAY_PATH, strerror(errno));
        xTaskNotify(notifier_task, SIM_NOTIFY_STOP, eSetBits);
        vTaskDelete(NULL);
        return;
    }
    engine_sim_replay_t replay;
    engine_sim_replay_result_t result = engine_sim_replay_init(&replay, file);
    if (result != ENGINE_SIM_REPLAY_OK) {
        ESP_LOGE(TAG, "%s ASC header in %s",
                 result == ENGINE_SIM_REPLAY_IO_ERROR ? "Cannot read" : "Invalid",
                 REPLAY_PATH);
        fclose(file);
        xTaskNotify(notifier_task, SIM_NOTIFY_STOP, eSetBits);
        vTaskDelete(NULL);
        return;
    }

    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        engine_sim_data_t data;
        result = engine_sim_replay_next(&replay, &data);
        if (result != ENGINE_SIM_REPLAY_OK) {
            ESP_LOGE(TAG, "%s ASC sample at replay time %lu ms in %s",
                     result == ENGINE_SIM_REPLAY_IO_ERROR ? "Cannot read" : "Invalid",
                     (unsigned long)replay.expected_time_ms, REPLAY_PATH);
            fclose(file);
            xTaskNotify(notifier_task, SIM_NOTIFY_STOP, eSetBits);
            vTaskDelete(NULL);
            return;
        }

        portENTER_CRITICAL(&data_lock);
        latest_data = data;
        portEXIT_CRITICAL(&data_lock);

        if (data.stopped) {
            fclose(file);
            xTaskNotify(notifier_task, SIM_NOTIFY_UPDATE | SIM_NOTIFY_STOP, eSetBits);
            vTaskDelete(NULL);
            return;
        }
        xTaskNotify(notifier_task, SIM_NOTIFY_UPDATE, eSetBits);
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(ENGINE_SIM_PERIOD_MS));
    }
}

esp_err_t engine_sim_start(engine_sim_update_cb_t callback)
{
    if (callback == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (started) {
        return ESP_ERR_INVALID_STATE;
    }
    if (pdMS_TO_TICKS(ENGINE_SIM_PERIOD_MS) == 0 ||
        pdMS_TO_TICKS(ENGINE_SIM_PERIOD_MS) * 1000u != ENGINE_SIM_PERIOD_MS * configTICK_RATE_HZ) {
        ESP_LOGE(TAG, "FreeRTOS tick rate cannot represent 10 ms playback");
        return ESP_ERR_INVALID_STATE;
    }

    update_cb = callback;
    if (xTaskCreate(engine_sim_notifier_task, "sim_notify", 3072, NULL, 5,
                    &notifier_task) != pdPASS) {
        ESP_LOGE(TAG, "Could not create simulation notifier task");
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(engine_sim_task, "engine_sim", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Could not create simulation task");
        vTaskDelete(notifier_task);
        notifier_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    started = true;
    return ESP_OK;
}
