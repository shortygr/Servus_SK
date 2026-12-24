cmake_minimum_required(VERSION 3.16)
project(servus_ui_tests LANGUAGES C CXX)

set(LV_CONF_SKIP ON CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../managed_components/lvgl__lvgl" lvgl)
target_compile_definitions(lvgl PUBLIC LV_FONT_MONTSERRAT_48=1)

add_executable(ui_chrome_speed_test
    ui_chrome_speed_test.c
    ../managed_components/lvgl__lvgl/frontend/ui_chrome.c
    ../managed_components/lvgl__lvgl/frontend/ui_icons.c)
target_include_directories(ui_chrome_speed_test PRIVATE
    ../managed_components/lvgl__lvgl/frontend/header)
target_link_libraries(ui_chrome_speed_test PRIVATE lvgl)
enable_testing()
add_test(NAME ui_chrome_speed COMMAND ui_chrome_speed_test)

add_executable(engine_sim_replay_test engine_sim_replay_test.c ../main/engine_sim_replay.c)
target_include_directories(engine_sim_replay_test PRIVATE ../main)
add_test(NAME engine_sim_replay COMMAND engine_sim_replay_test
    "${CMAKE_CURRENT_LIST_DIR}/../data/20261221_10ms.asc"
    "${CMAKE_CURRENT_BINARY_DIR}/engine_sim_fixture.asc")
