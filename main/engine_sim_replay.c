#include "engine_sim_replay.h"

#include <stddef.h>
#include <string.h>

#define ASC_LINE_SIZE 256
#define DISTANCE_UNITS_PER_KM 360000ULL
#define DISTANCE_UNITS_PER_FUEL_PERCENT (2ULL * DISTANCE_UNITS_PER_KM)
#define MAX_DISTANCE_UNITS ((uint64_t)UINT32_MAX * DISTANCE_UNITS_PER_KM)
#define SHUTDOWN_STEPS (5000u / ENGINE_SIM_PERIOD_MS)

static bool parse_uint(const char **cursor, uint32_t *value)
{
    const char *p = *cursor;
    uint32_t result = 0;
    if (*p < '0' || *p > '9') return false;
    do {
        uint32_t digit = (uint32_t)(*p - '0');
        if (result > (UINT32_MAX - digit) / 10u) return false;
        result = result * 10u + digit;
        p++;
    } while (*p >= '0' && *p <= '9');
    *cursor = p;
    *value = result;
    return true;
}

static bool consume(const char **cursor, char ch)
{
    if (**cursor != ch) return false;
    (*cursor)++;
    return true;
}

static void advance_distance(engine_sim_replay_t *replay, uint32_t speed_kmh)
{
    uint64_t increment = (uint64_t)speed_kmh * ENGINE_SIM_PERIOD_MS;
    if (increment > MAX_DISTANCE_UNITS - replay->distance_units) {
        replay->distance_units = MAX_DISTANCE_UNITS;
    } else {
        replay->distance_units += increment;
    }
}

engine_sim_replay_result_t engine_sim_replay_init(engine_sim_replay_t *replay, FILE *file)
{
    if (replay == NULL || file == NULL) return ENGINE_SIM_REPLAY_INVALID;
    char line[ASC_LINE_SIZE];
    for (int i = 0; i < 2; i++) {
        if (fgets(line, sizeof(line), file) == NULL) {
            return ferror(file) ? ENGINE_SIM_REPLAY_IO_ERROR : ENGINE_SIM_REPLAY_INVALID;
        }
        if (ferror(file)) return ENGINE_SIM_REPLAY_IO_ERROR;
        if (strchr(line, '\n') == NULL) return ENGINE_SIM_REPLAY_INVALID;
    }
    long offset = ftell(file);
    if (offset < 0) return ENGINE_SIM_REPLAY_IO_ERROR;
    *replay = (engine_sim_replay_t){ .file = file, .first_offset = offset };
    return ENGINE_SIM_REPLAY_OK;
}

engine_sim_replay_result_t engine_sim_replay_next(engine_sim_replay_t *replay, engine_sim_data_t *data)
{
    if (replay == NULL || data == NULL || replay->file == NULL) {
        return ENGINE_SIM_REPLAY_INVALID;
    }
    if (replay->shutting_down) {
        if (replay->shutdown_step < SHUTDOWN_STEPS) {
            advance_distance(replay, replay->previous_speed_kmh);
            replay->shutdown_step++;
        }
        uint32_t remaining = SHUTDOWN_STEPS - replay->shutdown_step;
        *data = replay->shutdown_start;
        data->speed_kmh = (uint32_t)((uint64_t)data->speed_kmh * remaining / SHUTDOWN_STEPS);
        data->rpm = (uint32_t)((uint64_t)data->rpm * remaining / SHUTDOWN_STEPS);
        data->distance_km = (uint32_t)(replay->distance_units / DISTANCE_UNITS_PER_KM);
        data->stopped = remaining == 0;
        replay->previous_speed_kmh = data->speed_kmh;
        return ENGINE_SIM_REPLAY_OK;
    }
    char line[ASC_LINE_SIZE];
    uint32_t expected = replay->expected_time_ms;
    if (fgets(line, sizeof(line), replay->file) == NULL) {
        if (ferror(replay->file)) return ENGINE_SIM_REPLAY_IO_ERROR;
        if (expected == 0) return ENGINE_SIM_REPLAY_INVALID;
        if (fseek(replay->file, replay->first_offset, SEEK_SET) != 0) {
            return ENGINE_SIM_REPLAY_IO_ERROR;
        }
        expected = 0;
        if (fgets(line, sizeof(line), replay->file) == NULL) {
            return ferror(replay->file) ? ENGINE_SIM_REPLAY_IO_ERROR : ENGINE_SIM_REPLAY_INVALID;
        }
    }
    if (ferror(replay->file)) return ENGINE_SIM_REPLAY_IO_ERROR;
    if (strchr(line, '\n') == NULL && !feof(replay->file)) return ENGINE_SIM_REPLAY_INVALID;
    const char *p = line;

    uint32_t seconds, millis, gear, rpm, speed;
    if (!parse_uint(&p, &seconds) || !consume(&p, '.') ||
        p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9' ||
        p[2] < '0' || p[2] > '9') {
        return ENGINE_SIM_REPLAY_INVALID;
    }
    millis = (uint32_t)(p[0] - '0') * 100u + (uint32_t)(p[1] - '0') * 10u +
             (uint32_t)(p[2] - '0');
    p += 3;
    if (seconds > (UINT32_MAX - millis) / 1000u ||
        !consume(&p, ';') || !parse_uint(&p, &gear) || gear > 6 ||
        !consume(&p, ';') || !parse_uint(&p, &rpm) ||
        !consume(&p, ';') || !parse_uint(&p, &speed) || speed > 999) {
        return ENGINE_SIM_REPLAY_INVALID;
    }
    uint32_t time_ms = seconds * 1000u + millis;
    if (time_ms != expected || time_ms > UINT32_MAX - ENGINE_SIM_PERIOD_MS) return ENGINE_SIM_REPLAY_INVALID;
    if (*p == '\r') p++;
    if (*p == '\n') p++;
    if (*p != '\0') return ENGINE_SIM_REPLAY_INVALID;

    /* Integrate the previous speed over the 10 ms until this sample. */
    if (replay->has_previous_speed) {
        advance_distance(replay, replay->previous_speed_kmh);
    }
    replay->previous_speed_kmh = speed;
    replay->has_previous_speed = true;
    uint64_t fuel_used = replay->distance_units / DISTANCE_UNITS_PER_FUEL_PERCENT;
    *data = (engine_sim_data_t){
        .time_ms = time_ms, .gear = (uint8_t)gear, .rpm = rpm, .speed_kmh = speed,
        .distance_km = (uint32_t)(replay->distance_units / DISTANCE_UNITS_PER_KM),
        .fuel_pct = fuel_used >= 100 ? 0 : (uint8_t)(100 - fuel_used)
    };
    replay->expected_time_ms = time_ms + ENGINE_SIM_PERIOD_MS;
    if (data->fuel_pct == 0) {
        replay->shutting_down = true;
        replay->shutdown_start = *data;
    }
    return ENGINE_SIM_REPLAY_OK;
}
