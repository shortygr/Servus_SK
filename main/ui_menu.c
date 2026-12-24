#include "ui_menu.h"

#include "lvgl.h"
#include "engine_sim.h"
#include "esp_log.h"
#include "message_server.h"
#include "ui_chrome.h"
#include "ui_pictures.h"
#include "ui_rev.h"

#define SWIPE_DISTANCE 40
#define MENU_ICON_SIZE 160

extern const uint8_t rev_icon_data[] asm("_binary_rev_argb_start");
extern const uint8_t pictures_icon_data[] asm("_binary_pictures_argb_start");
extern const uint8_t message_icon_data[] asm("_binary_message_argb_start");

#define MENU_ICON(data_ptr) { \
    .header = { \
        .magic = LV_IMAGE_HEADER_MAGIC, \
        .cf = LV_COLOR_FORMAT_ARGB8888, \
        .w = MENU_ICON_SIZE, \
        .h = MENU_ICON_SIZE, \
        .stride = MENU_ICON_SIZE * 4, \
    }, \
    .data_size = MENU_ICON_SIZE * MENU_ICON_SIZE * 4, \
    .data = (data_ptr), \
}

static const lv_image_dsc_t rev_icon = MENU_ICON(rev_icon_data);
static const lv_image_dsc_t pictures_icon = MENU_ICON(pictures_icon_data);
static const lv_image_dsc_t message_icon = MENU_ICON(message_icon_data);

typedef enum {
    APP_NONE,
    APP_REV,
    APP_PICTURES,
    APP_MESSAGES,
} app_t;

void ui_show_messages_from_json(const char *json_path);

static app_t active_app = APP_NONE;
static lv_obj_t *handle;
static lv_obj_t *overlay;
static lv_point_t swipe_start;

static void engine_data_updated(const engine_sim_data_t *data)
{
    ui_rev_set_rpm(data->rpm);
    ui_chrome_set_fuel_and_distance(data->fuel_pct, data->distance_km);
    if (ui_chrome_get_speed() != (int32_t)data->speed_kmh) {
        ui_chrome_set_speed((int32_t)data->speed_kmh);
    }
    char gear = data->gear == 0 ? 'N' : (char)('0' + data->gear);
    if (ui_chrome_get_gear() != gear) {
        ui_chrome_set_gear(gear);
    }
}

static void close_menu(void)
{
    lv_obj_set_hidden(overlay, true);
    lv_obj_set_hidden(handle, false);
}

static void handle_event(lv_event_t *event)
{
    lv_indev_t *indev = lv_indev_active();
    if (indev == NULL) return;

    lv_point_t point;
    lv_indev_get_point(indev, &point);

    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
        swipe_start = point;
    } else if (lv_event_get_code(event) == LV_EVENT_PRESSING) {
        int32_t dx = point.x - swipe_start.x;
        int32_t dy = swipe_start.y - point.y;
        if (dy >= SWIPE_DISTANCE && dy > LV_ABS(dx)) {
            lv_indev_wait_release(indev);
            lv_obj_set_hidden(handle, true);
            lv_obj_set_hidden(overlay, false);
        }
    }
}

static void overlay_clicked(lv_event_t *event)
{
    LV_UNUSED(event);
    close_menu();
}

static void app_clicked(lv_event_t *event)
{
    app_t selected = (app_t)(uintptr_t)lv_event_get_user_data(event);
    close_menu();
    if (selected == active_app) return;

    switch (selected) {
    case APP_REV:
        ui_rev_screen_show();
        break;
    case APP_PICTURES:
        ui_pictures_show();
        break;
    case APP_MESSAGES:
        ui_show_messages_from_json(MESSAGE_FILE);
        break;
    default:
        return;
    }
    active_app = selected;
}

static void add_app_button(app_t app, const lv_image_dsc_t *image, int32_t x)
{
    lv_obj_t *button = lv_button_create(overlay);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, MENU_ICON_SIZE + 20, MENU_ICON_SIZE + 20);
    lv_obj_align(button, LV_ALIGN_CENTER, x, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(button, 2, 0);
    lv_obj_set_style_border_color(button, lv_color_white(), 0);
    lv_obj_set_style_radius(button, 16, 0);
    lv_obj_add_event_cb(button, app_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)app);

    lv_obj_t *icon = lv_image_create(button);
    lv_image_set_src(icon, image);
    lv_obj_set_clickable(icon, false);
    lv_obj_center(icon);
}

void ui_menu_start(void)
{
    ui_rev_screen_create();
    ui_rev_screen_show();
    active_app = APP_REV;
    esp_err_t err = engine_sim_start(engine_data_updated);
    if (err != ESP_OK) {
        ESP_LOGE("ui_menu", "Could not start engine replay: %s", esp_err_to_name(err));
    }

    handle = lv_obj_create(lv_layer_top());
    lv_obj_set_size(handle, 140, 50);
    lv_obj_align(handle, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(handle, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(handle, 0, 0);
    lv_obj_set_style_pad_all(handle, 0, 0);
    lv_obj_set_scrollable(handle, false);
    lv_obj_set_scroll_chain(handle, false);
    lv_obj_set_press_lock(handle, true);
    lv_obj_add_event_cb(handle, handle_event, LV_EVENT_ALL, NULL);

    lv_obj_t *line = lv_obj_create(handle);
    lv_obj_set_size(line, 100, 5);
    lv_obj_align(line, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_bg_color(line, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(line, 0, 0);
    lv_obj_set_style_radius(line, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_clickable(line, false);
    lv_obj_set_scrollable(line, false);

    overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(overlay, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_70, 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_radius(overlay, 0, 0);
    lv_obj_set_style_pad_all(overlay, 0, 0);
    lv_obj_set_scrollable(overlay, false);
    lv_obj_add_event_cb(overlay, overlay_clicked, LV_EVENT_CLICKED, NULL);

    add_app_button(APP_REV, &rev_icon, -210);
    add_app_button(APP_PICTURES, &pictures_icon, 0);
    add_app_button(APP_MESSAGES, &message_icon, 210);
    lv_obj_set_hidden(overlay, true);
}

void ui_menu_messages_updated(void)
{
    if (active_app == APP_MESSAGES) {
        ui_show_messages_from_json(MESSAGE_FILE);
    }
}
