#include "ui_rev.h"
#include "ui_chrome.h"

#define REV_MAX_KRPM      16u
#define REV_MAX_RPM       (REV_MAX_KRPM * 1000u)
#define REV_REDLINE_RPM   14000u
#define REV_RED_COLOR     0xFF1A1Au
#define REV_RED_TEXT      0xFF3B3Bu

typedef struct {
    lv_obj_t *scr;
    lv_obj_t *gauge_area;
    ui_chrome_t chrome;
    uint32_t rpm;
} rev_ui_t;

static rev_ui_t g_rev = {
    .rpm = 0
};

static const lv_font_t *pick_scale_font(void)
{
#if LV_FONT_MONTSERRAT_32
    return &lv_font_montserrat_32;
#elif LV_FONT_MONTSERRAT_20
    return &lv_font_montserrat_16;
#elif LV_FONT_MONTSERRAT_14
    return &lv_font_montserrat_14;
#else
    return LV_FONT_DEFAULT;
#endif
}

static const char *const scale_labels[] = {
    "0", "2", "4", "6", "8", "10", "12", "14", "16"
};

/* Compute Y along the rising curve for normalized position t in [0.0 .. 1.0].
 * Lower values sit lower on screen; higher RPM rises toward the top-right. */
static float curve_y_norm(float t)
{
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    /* Gentle progressive curve similar to sport cluster sweep */
    return t * t * 0.78f + t * 0.22f;
}

/* Draw a filled quad/trapezoid segment using two triangles or polygon */
static void draw_sweep_segment(lv_layer_t *layer,
                               int32_t x0, int32_t y0_top, int32_t y0_bot,
                               int32_t x1, int32_t y1_top, int32_t y1_bot,
                               lv_color_t color)
{
    lv_draw_triangle_dsc_t tri1;
    lv_draw_triangle_dsc_t tri2;

    lv_draw_triangle_dsc_init(&tri1);
    tri1.color = color;
    tri1.opa = LV_OPA_COVER;
    tri1.p[0].x = x0; tri1.p[0].y = y0_bot;
    tri1.p[1].x = x0; tri1.p[1].y = y0_top;
    tri1.p[2].x = x1; tri1.p[2].y = y1_top;
    lv_draw_triangle(layer, &tri1);

    lv_draw_triangle_dsc_init(&tri2);
    tri2.color = color;
    tri2.opa = LV_OPA_COVER;
    tri2.p[0].x = x0; tri2.p[0].y = y0_bot;
    tri2.p[1].x = x1; tri2.p[1].y = y1_top;
    tri2.p[2].x = x1; tri2.p[2].y = y1_bot;
    lv_draw_triangle(layer, &tri2);
}

static void gauge_draw_event_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN) return;

    lv_obj_t *obj = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);

    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);

    const int32_t w = lv_area_get_width(&coords);
    const int32_t h = lv_area_get_height(&coords);
    if (w < 60 || h < 60) return;

    const int32_t plot_left   = coords.x1 + 24;
    const int32_t plot_right  = coords.x2 - 24;
    const int32_t plot_w      = plot_right - plot_left;
    const int32_t base_y      = coords.y2 - 36; /* baseline above "RPM x 1000" */
    /* Vertical room: bottom caption (36) and tick labels on top (52) */
    const int32_t avail       = h - 36 - 52;
    const int32_t end_thick   = avail * 45 / 100;
    const int32_t max_rise    = avail - end_thick;
    const int32_t start_thick = end_thick * 35 / 100;

    float active_frac = (float)g_rev.rpm / (float)REV_MAX_RPM;
    if (active_frac < 0.0f) active_frac = 0.0f;
    if (active_frac > 1.0f) active_frac = 1.0f;

    float red_start_frac = (float)REV_REDLINE_RPM / (float)REV_MAX_RPM;

    const int32_t steps = 32;
    for (int32_t s = 0; s < steps; s++) {
        float t0 = (float)s / (float)steps;
        float t1 = (float)(s + 1) / (float)steps;

        int32_t x0 = plot_left + (int32_t)(t0 * (float)plot_w);
        int32_t x1 = plot_left + (int32_t)(t1 * (float)plot_w);

        int32_t y0_bot = base_y - (int32_t)(curve_y_norm(t0) * (float)max_rise);
        int32_t y1_bot = base_y - (int32_t)(curve_y_norm(t1) * (float)max_rise);

        int32_t th0 = start_thick + (int32_t)(t0 * (float)(end_thick - start_thick));
        int32_t th1 = start_thick + (int32_t)(t1 * (float)(end_thick - start_thick));

        int32_t y0_top = y0_bot - th0;
        int32_t y1_top = y1_bot - th1;

        /* Inactive background track */
        draw_sweep_segment(layer,
                           x0, y0_top, y0_bot,
                           x1, y1_top, y1_bot,
                           lv_color_hex(0x1E293B));

        /* Active filled portion up to current RPM */
        if (t0 < active_frac) {
            float seg_end = (t1 < active_frac) ? t1 : active_frac;
            float ratio = (t1 > t0) ? ((seg_end - t0) / (t1 - t0)) : 0.0f;
            int32_t xe = x0 + (int32_t)(ratio * (float)(x1 - x0));
            int32_t ye_bot = y0_bot + (int32_t)(ratio * (float)(y1_bot - y0_bot));
            int32_t ye_top = y0_top + (int32_t)(ratio * (float)(y1_top - y0_top));

            lv_color_t seg_col = (t0 >= red_start_frac)
                                     ? lv_color_hex(REV_RED_COLOR)
                                     : lv_color_hex(0xCBD5E1);

            draw_sweep_segment(layer,
                               x0, y0_top, y0_bot,
                               xe, ye_top, ye_bot,
                               seg_col);
        }
    }

    /* Major & minor ticks + labels from 0 to 16 (step 2 for labels, step 1 for ticks) */
    const lv_font_t *scale_font = pick_scale_font();
    for (uint32_t k = 0; k <= REV_MAX_KRPM; k++) {
        float t = (float)k / (float)REV_MAX_KRPM;
        int32_t tx = plot_left + (int32_t)(t * (float)plot_w);
        int32_t ty_bot = base_y - (int32_t)(curve_y_norm(t) * (float)max_rise);
        int32_t th = start_thick + (int32_t)(t * (float)(end_thick - start_thick));
        int32_t ty_top = ty_bot - th;

        bool is_major = ((k % 2u) == 0u);
        lv_color_t tick_col = (k * 1000u >= REV_REDLINE_RPM)
                                  ? lv_color_hex(REV_RED_COLOR)
                                  : lv_color_hex(0x94A3B8);

        lv_draw_line_dsc_t line_dsc;
        lv_draw_line_dsc_init(&line_dsc);
        line_dsc.color = tick_col;
        line_dsc.opa = LV_OPA_COVER;
        line_dsc.width = is_major ? 2 : 1;
        line_dsc.p1.x = tx;
        line_dsc.p1.y = ty_top - (is_major ? 8 : 4);
        line_dsc.p2.x = tx;
        line_dsc.p2.y = ty_top - 1;
        lv_draw_line(layer, &line_dsc);

        if (is_major) {
            lv_draw_label_dsc_t lbl_dsc;
            lv_draw_label_dsc_init(&lbl_dsc);
            lbl_dsc.color = (k * 1000u >= REV_REDLINE_RPM)
                                ? lv_color_hex(REV_RED_TEXT)
                                : lv_color_hex(0xE2E8F0);
            lbl_dsc.opa = LV_OPA_COVER;
            lbl_dsc.font = scale_font;
            lbl_dsc.text = scale_labels[k / 2u];
            lbl_dsc.align = LV_TEXT_ALIGN_CENTER;

            lv_area_t lbl_area = {
                .x1 = tx - 24,
                .y1 = ty_top - 50,
                .x2 = tx + 24,
                .y2 = ty_top - 10
            };
            lv_draw_label(layer, &lbl_dsc, &lbl_area);
        }
    }

    /* Axis caption centered under gauge */
    lv_draw_label_dsc_t cap_dsc;
    lv_draw_label_dsc_init(&cap_dsc);
    cap_dsc.color = lv_color_hex(0x94A3B8);
    cap_dsc.opa = LV_OPA_COVER;
#if LV_FONT_MONTSERRAT_12
    cap_dsc.font = &lv_font_montserrat_12;
#else
    cap_dsc.font = scale_font;
#endif
    cap_dsc.text = "RPM x 1000";
    cap_dsc.align = LV_TEXT_ALIGN_CENTER;

    lv_area_t cap_area = {
        .x1 = plot_left,
        .y1 = base_y + 10,
        .x2 = plot_right,
        .y2 = coords.y2 - 2
    };
    lv_draw_label(layer, &cap_dsc, &cap_area);
}

void ui_rev_set_rpm(uint32_t rpm)
{
    if (rpm > REV_MAX_RPM) {
        rpm = REV_MAX_RPM;
    }
    if (g_rev.rpm == rpm) {
        return;
    }
    g_rev.rpm = rpm;
    if (g_rev.gauge_area) {
        lv_obj_invalidate(g_rev.gauge_area);
    }
}

uint32_t ui_rev_get_rpm(void)
{
    return g_rev.rpm;
}

lv_obj_t *ui_rev_screen_create(void)
{
    if (g_rev.scr) {
        return g_rev.scr;
    }

    g_rev.scr = lv_obj_create(NULL);

    /* Body between 80px header and 30px footer */
    lv_obj_t *body = lv_obj_create(g_rev.scr);
    lv_obj_set_width(body, lv_pct(100));
    lv_obj_set_flex_grow(body, 1);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(body, 16, 0);
    lv_obj_set_style_pad_row(body, 10, 0);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_scrollable(body, false);

    /* Graphical sweep rev counter filling remaining body space */
    g_rev.gauge_area = lv_obj_create(body);
    lv_obj_set_width(g_rev.gauge_area, lv_pct(100));
    lv_obj_set_flex_grow(g_rev.gauge_area, 1);
    lv_obj_set_style_bg_color(g_rev.gauge_area, lv_color_hex(0x09090B), 0);
    lv_obj_set_style_bg_opa(g_rev.gauge_area, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(g_rev.gauge_area, 0, 0);
    lv_obj_set_style_pad_all(g_rev.gauge_area, 0, 0);
    lv_obj_set_scrollable(g_rev.gauge_area, false);
    lv_obj_add_event_cb(g_rev.gauge_area, gauge_draw_event_cb, LV_EVENT_DRAW_MAIN, NULL);

    ui_chrome_attach(g_rev.scr, &g_rev.chrome);
    return g_rev.scr;
}

void ui_rev_screen_show(void)
{
    lv_obj_t *scr = ui_rev_screen_create();
    lv_screen_load(scr);
}