#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "esp_lv_adapter.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include "engine_sim.h"
#include "ui_rev.h"

static const char *TAG = "engine_sim";

#define SIM_TICK_MS        30
#define SIM_DT             (SIM_TICK_MS / 1000.0f)
#define RPM_IDLE           1300.0f
#define RPM_LIMITER        16000.0f
#define RPM_LIMITER_BOUNCE 15650.0f
#define NUM_GEARS          6

/* Overall ratio relative to 1st gear; rpm scales with this on a shift */
static const float gear_ratio[NUM_GEARS] = {1.00f, 0.72f, 0.58f, 0.49f, 0.43f, 0.39f};
/* Full-throttle acceleration in rpm/s per gear */
static const float gear_accel[NUM_GEARS] = {11000.0f, 8000.0f, 6000.0f, 4800.0f, 3800.0f, 3000.0f};

typedef enum {
    ST_IDLE,
    ST_ACCEL,
    ST_SHIFT,
    ST_COAST,
} sim_state_t;

typedef struct {
    sim_state_t state;
    sim_state_t after_shift;
    float rpm;
    float shift_target;
    float shift_time_left;
    float state_time_left;
    float throttle;
    float shift_rpm;
    float downshift_rpm;
    int gear;
} sim_t;

static float rand_range(float lo, float hi)
{
    return lo + (hi - lo) * ((float)(esp_random() % 10000) / 10000.0f);
}

static void enter_idle(sim_t *s)
{
    s->state = ST_IDLE;
    s->gear = 0;
    s->state_time_left = rand_range(1.5f, 3.5f);
}

static void enter_accel(sim_t *s)
{
    s->state = ST_ACCEL;
    s->throttle = rand_range(0.45f, 1.0f);
    /* Some pulls run into the limiter, others shift early */
    s->shift_rpm = (esp_random() % 4 == 0) ? RPM_LIMITER : rand_range(9500.0f, 15500.0f);
    s->state_time_left = rand_range(1.0f, 6.0f);
}

static void enter_coast(sim_t *s)
{
    s->state = ST_COAST;
    s->downshift_rpm = rand_range(3800.0f, 5500.0f);
    s->state_time_left = rand_range(1.5f, 5.0f);
}

static void start_shift(sim_t *s, int new_gear, sim_state_t next)
{
    s->shift_target = s->rpm * gear_ratio[new_gear] / gear_ratio[s->gear];
    s->shift_time_left = (new_gear > s->gear) ? 0.18f : 0.12f;
    s->gear = new_gear;
    s->after_shift = next;
    s->state = ST_SHIFT;
}

static void sim_step(sim_t *s)
{
    switch (s->state) {
    case ST_IDLE:
        s->rpm += (RPM_IDLE - s->rpm) * 0.15f;
        s->rpm += rand_range(-8.0f, 8.0f);
        s->state_time_left -= SIM_DT;
        if (s->state_time_left <= 0.0f) {
            /* Throttle blip before pulling away */
            s->rpm += rand_range(1500.0f, 4000.0f);
            enter_accel(s);
        }
        break;

    case ST_ACCEL: {
        float power = 0.7f + 0.3f * sinf((float)M_PI * s->rpm / RPM_LIMITER);
        s->rpm += gear_accel[s->gear] * s->throttle * power * SIM_DT;
        s->state_time_left -= SIM_DT;

        if (s->rpm >= RPM_LIMITER) {
            /* Rev limiter: fuel cut drops the needle, then it climbs back */
            s->rpm = RPM_LIMITER_BOUNCE;
        }

        bool want_shift = s->rpm >= s->shift_rpm;
        bool timeout = s->state_time_left <= 0.0f;
        if (want_shift || (timeout && s->rpm >= s->shift_rpm - 1500.0f)) {
            if (s->gear < NUM_GEARS - 1 && (esp_random() % 6 != 0 || s->gear < 2)) {
                start_shift(s, s->gear + 1, ST_ACCEL);
            } else {
                enter_coast(s);
            }
        } else if (timeout) {
            /* Rider backs off before reaching the shift point */
            enter_coast(s);
        }
        break;
    }

    case ST_SHIFT:
        s->rpm += (s->shift_target - s->rpm) * 0.25f;
        s->shift_time_left -= SIM_DT;
        if (s->shift_time_left <= 0.0f) {
            s->rpm = s->shift_target;
            if (s->after_shift == ST_ACCEL) {
                s->state = ST_ACCEL;
                s->state_time_left = rand_range(1.0f, 5.0f);
                s->shift_rpm = (esp_random() % 4 == 0) ? RPM_LIMITER : rand_range(9500.0f, 15500.0f);
            } else {
                s->state = s->after_shift;
            }
        }
        break;

    case ST_COAST: {
        /* Engine braking grows with rpm */
        s->rpm -= (700.0f + 0.25f * s->rpm) * SIM_DT;
        s->state_time_left -= SIM_DT;

        if (s->rpm < s->downshift_rpm && s->gear > 0) {
            start_shift(s, s->gear - 1, ST_COAST);
            s->downshift_rpm = rand_range(3800.0f, 5500.0f);
        } else if (s->state_time_left <= 0.0f && s->rpm > 2500.0f) {
            /* Back on the throttle */
            enter_accel(s);
        } else if (s->gear == 0 && s->rpm <= RPM_IDLE + 100.0f) {
            enter_idle(s);
        }
        break;
    }
    }

    if (s->rpm < RPM_IDLE * 0.9f) {
        s->rpm = RPM_IDLE * 0.9f;
    }
}

static void engine_sim_task(void *arg)
{
    sim_t sim = {
        .rpm = RPM_IDLE,
        .gear = 0,
    };
    enter_idle(&sim);

    TickType_t last_wake = xTaskGetTickCount();
    TickType_t last_heap_log = last_wake;

    while (1) {
        sim_step(&sim);

        float shown = sim.rpm;
        if (shown < 0.0f) {
            shown = 0.0f;
        }
        uint32_t engine_rpm = (uint32_t)shown;

        if (esp_lv_adapter_lock(-1) == ESP_OK) {
            ui_rev_set_rpm(engine_rpm);
            esp_lv_adapter_unlock();
        }

        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(SIM_TICK_MS));

        TickType_t now = xTaskGetTickCount();
        if ((now - last_heap_log) >= pdMS_TO_TICKS(10000)) {
            lv_mem_monitor_t lv_mem;
            bool lv_mem_ok = false;
            if (esp_lv_adapter_lock(-1) == ESP_OK) {
                lv_mem_monitor(&lv_mem);
                lv_mem_ok = true;
                esp_lv_adapter_unlock();
            }
            if (lv_mem_ok) {
                ESP_LOGI(TAG,
                         "Heap: LVGL used=%zu/%zu frag=%d%%; ESP internal free=%zu largest=%zu",
                         lv_mem.total_size - lv_mem.free_size,
                         lv_mem.total_size,
                         lv_mem.frag_pct,
                         heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                         heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
            } else {
                ESP_LOGI(TAG,
                         "Heap: ESP internal free=%zu largest=%zu",
                         heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                         heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
            }
            last_heap_log = now;
        }
    }
}

esp_err_t engine_sim_start(void)
{
    if (xTaskCreate(engine_sim_task, "engine_sim", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Could not create engine simulation task");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
