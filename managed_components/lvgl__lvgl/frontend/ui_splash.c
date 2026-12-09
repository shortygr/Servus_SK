#include "ui_splash.h"

extern const lv_image_dsc_t bmw;

typedef struct {
    lv_obj_t *scr;
    lv_timer_t *timer;
    ui_splash_done_cb_t on_done;
    void *user_data;
} splash_ctx_t;

static splash_ctx_t g_splash = {0};

static void finish_splash(void)
{
    if (g_splash.timer) {
        lv_timer_delete(g_splash.timer);
        g_splash.timer = NULL;
    }

    ui_splash_done_cb_t cb = g_splash.on_done;
    void *ud = g_splash.user_data;
    lv_obj_t *old_scr = g_splash.scr;

    g_splash.on_done = NULL;
    g_splash.user_data = NULL;
    g_splash.scr = NULL;

    if (cb) {
        cb(ud);
    }

    if (old_scr && lv_obj_is_valid(old_scr) && lv_screen_active() != old_scr) {
        lv_obj_delete(old_scr);
    }
}

static void splash_timer_cb(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    finish_splash();
}

void ui_splash_skip(void)
{
    if (g_splash.scr || g_splash.timer) {
        finish_splash();
    }
}

void ui_splash_start(uint32_t duration_ms,
                     ui_splash_done_cb_t on_done,
                     void *user_data)
{
    if (g_splash.timer) {
        lv_timer_delete(g_splash.timer);
        g_splash.timer = NULL;
    }
    if (g_splash.scr && lv_obj_is_valid(g_splash.scr) && lv_screen_active() != g_splash.scr) {
        lv_obj_delete(g_splash.scr);
        g_splash.scr = NULL;
    }

    g_splash.on_done = on_done;
    g_splash.user_data = user_data;

    lv_obj_t *scr = lv_obj_create(NULL);
    g_splash.scr = scr;

    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_set_scrollable(scr, false);

    lv_obj_t *logo = lv_image_create(scr);
    lv_image_set_src(logo, &bmw);
    lv_obj_set_style_pad_all(logo, 0, 0);
    lv_obj_center(logo);

    lv_screen_load(scr);

    if (duration_ms == 0) {
        finish_splash();
        return;
    }

    g_splash.timer = lv_timer_create(splash_timer_cb, duration_ms, NULL);
    lv_timer_set_repeat_count(g_splash.timer, 1);
}