#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "engine_sim_replay.h"

static FILE *fixture(const char *path, const char *content)
{
    FILE *file = fopen(path, "w+b");
    assert(file != NULL);
    size_t length = strlen(content);
    assert(fwrite(content, 1, length, file) == length);
    assert(fseek(file, 0, SEEK_SET) == 0);
    return file;
}

static void test_loop_and_errors(const char *path)
{
    engine_sim_replay_t replay;
    engine_sim_data_t data;
    const char *asc = "header\r\nunits\r\n0.000;0;1234;5\r\n0.010;6;6789;123";
    FILE *file = fixture(path, asc);
    assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_OK);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.time_ms == 0 && data.gear == 0 && data.rpm == 1234 && data.speed_kmh == 5);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.time_ms == 10 && data.gear == 6 && data.rpm == 6789 && data.speed_kmh == 123);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.time_ms == 0 && data.gear == 0 && data.rpm == 1234 && data.speed_kmh == 5);
    fclose(file);

    file = fixture(path, "header\nunits\n0.000;2;5000;40\n");
    assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_OK);
    for (int i = 0; i < 3; i++) {
        assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
        assert(data.time_ms == 0 && data.gear == 2 && data.rpm == 5000 && data.speed_kmh == 40);
    }
    fclose(file);

    file = fixture(path, "header\nunits\n");
    assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_OK);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_INVALID);
    fclose(file);
    file = fixture(path, "header\nunits");
    assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_INVALID);
    fclose(file);
    const char *bad[] = {
        "h\nu\n0.001;0;0;0\n",
        "h\nu\n0.000;7;0;0\n",
        "h\nu\n0.000;0;4294967296;0\n",
        "h\nu\n0.000;0;0;-1\n",
        "h\nu\n0.000;0;0;1000\n",
        "h\nu\n0.00",
        "h\nu\n0.000;0;0;0;1\n",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        file = fixture(path, bad[i]);
        assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_OK);
        assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_INVALID);
        fclose(file);
    }
    file = fixture(path, "h\nu\n0.000;0;0;0\n0.020;0;0;0\n");
    assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_OK);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_INVALID);
    fclose(file);
    assert(remove(path) == 0);
}

static void test_recording(const char *path)
{
    FILE *file = fopen(path, "rb");
    assert(file != NULL);
    FILE *replay_file = fopen(path, "rb");
    assert(replay_file != NULL);

    char header[256];
    assert(fgets(header, sizeof(header), file));
    assert(fgets(header, sizeof(header), file));
    engine_sim_replay_t replay;
    engine_sim_data_t data, first = {0};
    assert(engine_sim_replay_init(&replay, replay_file) == ENGINE_SIM_REPLAY_OK);
    unsigned seconds, millis, gear, rpm, speed;
    size_t count = 0;
    while (fscanf(file, "%u.%u;%u;%u;%u", &seconds, &millis, &gear, &rpm, &speed) == 5) {
        assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
        assert(data.time_ms == seconds * 1000u + millis);
        assert(data.gear == gear && data.rpm == rpm && data.speed_kmh == speed);
        if (count++ == 0) first = data;
    }
    assert(feof(file) && count > 1);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.time_ms == first.time_ms && data.gear == first.gear &&
           data.rpm == first.rpm && data.speed_kmh == first.speed_kmh);
    fclose(replay_file);
    fclose(file);
}

static void test_distance_and_fuel(const char *path)
{
    FILE *file = fixture(path, "h\nu\n0.000;0;0;100\n0.010;0;0;0\n");
    engine_sim_replay_t replay;
    engine_sim_data_t data;
    assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_OK);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.distance_km == 0 && data.fuel_pct == 100);
    for (unsigned i = 1; i <= 14399; i++) {
        assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
        if (i == 7198) assert(data.distance_km == 0 && data.fuel_pct == 100);
        if (i == 7199) assert(data.distance_km == 1 && data.fuel_pct == 100);
        if (i == 14398) assert(data.distance_km == 1 && data.fuel_pct == 100);
    }
    assert(data.distance_km == 2 && data.fuel_pct == 99);
    replay.distance_units = 200ULL * 3600000 - 1000;
    replay.previous_speed_kmh = 100;
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.distance_km == 200 && data.fuel_pct == 0);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.fuel_pct == 0);
    fclose(file);
    assert(remove(path) == 0);
}

static void test_empty_fuel_shutdown(const char *path)
{
    FILE *file = fixture(path, "h\nu\n0.000;2;5000;100\n0.010;5;9000;200\n");
    engine_sim_replay_t replay;
    engine_sim_data_t data;
    assert(engine_sim_replay_init(&replay, file) == ENGINE_SIM_REPLAY_OK);
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    replay.distance_units = 200ULL * 3600000 - 1000;
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.fuel_pct == 0 && data.speed_kmh == 200 && data.rpm == 9000 && !data.stopped);
    long stopped_offset = ftell(file);
    for (unsigned step = 1; step <= 500; step++) {
        assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
        assert(data.fuel_pct == 0 && data.gear == 5 && data.time_ms == 10);
        assert(data.speed_kmh == (uint32_t)(200 * (500 - step) / 500));
        assert(data.rpm == (uint32_t)(9000 * (500 - step) / 500));
        assert(data.stopped == (step == 500));
        assert(ftell(file) == stopped_offset);
    }
    assert(engine_sim_replay_next(&replay, &data) == ENGINE_SIM_REPLAY_OK);
    assert(data.stopped && data.speed_kmh == 0 && data.rpm == 0);
    fclose(file);
    assert(remove(path) == 0);
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    test_loop_and_errors(argv[2]);
    test_distance_and_fuel(argv[2]);
    test_empty_fuel_shutdown(argv[2]);
    test_recording(argv[1]);
    puts("engine simulation replay tests passed");
    return 0;
}
