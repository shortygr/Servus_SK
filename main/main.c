#include <assert.h>

#include "esp_log.h"
#include "esp_lv_adapter.h"

#include "engine_sim.h"
#include "ui_pictures.h"
#include "message_server.h"
#include "rgb_lcd_port.h"
#include "sd.h"
#include "ui_splash.h"
#include "ui_rev.h"


static const char *TAG = "Servus_SK";


/* Forward declaration from your messages UI */
void ui_show_messages_from_json(const char *json_path);


static void on_splash_finished_cb(void *user_data)
{
    const char *json_path = (const char *)user_data;
    ESP_LOGI(TAG, "Display messages from %s", json_path);

    if (esp_lv_adapter_lock(-1) == ESP_OK) {
        ui_show_messages_from_json(json_path);
        esp_lv_adapter_unlock();
    } else {
        ESP_LOGE(TAG, "Could not lock LVGL to display messages");
    }
}

void app_start_ui(void)
{
    ESP_ERROR_CHECK(message_server_recover());

    if (esp_lv_adapter_lock(-1) == ESP_OK) {
        ui_splash_start(5000, on_splash_finished_cb, MESSAGE_FILE);
        esp_lv_adapter_unlock();
    } else {
        ESP_LOGE(TAG, "Could not lock LVGL for splash screen");
    }
}

void app_main(void)
{
    const esp_lv_adapter_rotation_t rotation = ESP_LV_ADAPTER_ROTATE_0;
    const esp_lv_adapter_tear_avoid_mode_t tear_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_DEFAULT_RGB;

    esp_lcd_panel_handle_t panel_handle = NULL;
    esp_lcd_touch_handle_t tp_handle = NULL;

    ESP_ERROR_CHECK(waveshare_esp32_s3_rgb_lcd_init(
        tear_mode,
        rotation,
        &panel_handle,
        &tp_handle));

    ESP_ERROR_CHECK(sd_mmc_init());

    wavesahre_rgb_lcd_bl_on();

    esp_lv_adapter_config_t adapter_config = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter_config.task_stack_size = 12 * 1024;
    adapter_config.stack_in_psram = true;
    ESP_ERROR_CHECK(esp_lv_adapter_init(&adapter_config));

    esp_lv_adapter_display_config_t disp_config = ESP_LV_ADAPTER_DISPLAY_RGB_DEFAULT_CONFIG(
        panel_handle,
        NULL,
        EXAMPLE_LCD_H_RES,
        EXAMPLE_LCD_V_RES,
        rotation);
    disp_config.profile.use_psram = true;

    lv_display_t *disp = esp_lv_adapter_register_display(&disp_config);
    assert(disp != NULL);

    if (tp_handle != NULL) {
        esp_lv_adapter_touch_config_t touch_config = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, tp_handle);
        lv_indev_t *touch = esp_lv_adapter_register_touch(&touch_config);
        assert(touch != NULL);
    }

    ESP_ERROR_CHECK(esp_lv_adapter_start());

 //   app_start_ui();

    ui_pictures_show();

//    if (esp_lv_adapter_lock(-1) == ESP_OK) {
//        ui_rev_screen_create();
//        ui_rev_screen_show();
//        esp_lv_adapter_unlock();
//    }

//    ESP_ERROR_CHECK(engine_sim_start());

    // ESP_ERROR_CHECK(message_server_recover());
    // ESP_LOGI(TAG, "Display messages from %s", MESSAGE_FILE);
    // if (esp_lv_adapter_lock(-1) == ESP_OK) {
    //     ui_show_messages_from_json(MESSAGE_FILE);
    //     esp_lv_adapter_unlock();
    // } else {
    //     ESP_LOGE(TAG, "Could not lock LVGL to display messages");
    // }

    esp_err_t err = message_server_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Message server failed to start: %s", esp_err_to_name(err));
    }

    while (1) 
    {
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

