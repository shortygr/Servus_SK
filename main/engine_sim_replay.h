#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define ENGINE_SIM_PERIOD_MS 10u

typedef struct {
    uint32_t time_ms;
    uint32_t rpm;
    uint32_t speed_kmh;
    uint32_t distance_km;
    uint8_t fuel_pct;
    uint8_t gear; /* 0 is neutral, 1..6 are gears. */
    bool stopped;
} engine_sim_data_t;

typedef struct {
    FILE *file;
    long first_offset;
    uint32_t expected_time_ms;
    uint64_t distance_units;
    uint32_t previous_speed_kmh;
    bool has_previous_speed;
    bool shutting_down;
    uint16_t shutdown_step;
    engine_sim_data_t shutdown_start;
} engine_sim_replay_t;

typedef enum {
    ENGINE_SIM_REPLAY_OK,
    ENGINE_SIM_REPLAY_INVALID,
    ENGINE_SIM_REPLAY_IO_ERROR,
} engine_sim_replay_result_t;

/* The caller owns the open binary-mode stream and keeps it open during replay. */
engine_sim_replay_result_t engine_sim_replay_init(engine_sim_replay_t *replay, FILE *file);
engine_sim_replay_result_t engine_sim_replay_next(engine_sim_replay_t *replay, engine_sim_data_t *data);
