# Replacing the LVGL Demo with Your App

## What the current app does

The entry point is `app_main()` in [`main/main.c`](./main/main.c). It currently:

1. Initializes the ESP32-S3 RGB LCD and GT911 touch controller through `waveshare_esp32_s3_rgb_lcd_init()`.
2. Turns on the display backlight.
3. Initializes the ESP LVGL adapter and registers the 1024 x 600 display and touch input.
4. Starts the adapter's LVGL task.
5. Calls `lv_demo_widgets()` to show the LVGL Widgets demo.

The board-specific LCD and touch setup is in [`components/rgb_lcd_port/`](./components/rgb_lcd_port/). Keep that initialization in place when replacing the demo; initially, only replace the final demo call.

## First step: show your own screen

In `main/main.c`:

1. Remove `#include "lv_demos.h"`.
2. Replace the `lv_demo_widgets()` call with your UI code, keeping it inside the existing `esp_lv_adapter_lock()` / `esp_lv_adapter_unlock()` pair.

For example, replace the current locked block with:

```c
    if (esp_lv_adapter_lock(-1) == ESP_OK) {
        lv_obj_t *screen = lv_obj_create(NULL);
        lv_obj_t *label = lv_label_create(screen);
        lv_label_set_text(label, "My app");
        lv_obj_center(label);
        lv_screen_load(screen);
        esp_lv_adapter_unlock();
    }
```

This creates a screen with a centered label. You can add buttons, images, layouts, and event callbacks to this screen using LVGL APIs.

## Keep LVGL calls thread-safe

The adapter runs LVGL in its own task. When calling LVGL from `app_main()` or another task after `esp_lv_adapter_start()`, acquire the adapter lock first and release it afterward:

```c
if (esp_lv_adapter_lock(-1) == ESP_OK) {
    /* Create or update LVGL objects here. */
    esp_lv_adapter_unlock();
}
```

Do not hold the lock while doing slow work such as waiting for network requests or long delays. Do that work outside the lock, then lock briefly to update the UI. Event callbacks that run as part of LVGL processing generally should not try to acquire the same lock again.

## Organize the app as it grows

For a quick prototype, keep the UI in `main/main.c`. Once it grows, move it into files such as `main/ui.c` and `main/ui.h`:

- Put UI creation in a function such as `ui_create()`.
- Put UI update functions in the same module, and call them under the adapter lock when needed.
- Add `ui.c` to `SRCS` in [`main/CMakeLists.txt`](./main/CMakeLists.txt). The main component already includes its own directory, so `ui.h` can be included from `main.c`.
- Keep display initialization, touch registration, and adapter startup in `app_main()`.

## Remove the demo dependency

The project currently enables the Widgets demo in [`sdkconfig.defaults`](./sdkconfig.defaults), and `main.c` includes `lv_demos.h`. Once you no longer use any LVGL demos, remove the include and demo call. You can also disable the Widgets demo option in `idf.py menuconfig` (or remove its setting from `sdkconfig.defaults`) to avoid building demo code.

The LVGL and adapter dependencies are declared in [`main/idf_component.yml`](./main/idf_component.yml); keep them for your own LVGL app.

## Build and run

From the project directory in an ESP-IDF terminal:

```powershell
idf.py build
idf.py -p COMx flash monitor
```

Replace `COMx` with the serial port for your board. In VS Code, the equivalent workflow is **ESP-IDF: Build project**, followed by **ESP-IDF: Flash device** and **ESP-IDF: Monitor device**.

If the display or touch behavior needs adjustment, review the rotation and tear-avoidance settings in `main.c` and the panel/touch configuration in `components/rgb_lcd_port/`.
