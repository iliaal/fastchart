/*
  +----------------------------------------------------------------------+
  | Copyright (c) 2025-2026, Ilia Alshanetsky                            |
  | Copyright (c) 2025-2026, Advanced Internet Designs Inc.              |
  +----------------------------------------------------------------------+
  | This source file is subject to the BSD 3-Clause license that is      |
  | bundled with this package in the file LICENSE.                       |
  +----------------------------------------------------------------------+
  | Author: Ilia Alshanetsky <ilia@ilia.ws>                              |
  +----------------------------------------------------------------------+
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "php.h"
#include "Zend/zend_exceptions.h"

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_axis.h"
#include "fastchart_text.h"

#include <math.h>

/* Match the public setter cap so accepted axes render end-to-end.
 * 128 fastchart_point_t = 1 KB on the stack. The previous 32 silently dropped
 * axes 33..N from charts whose series were built within the
 * advertised FASTCHART_MAX_RADAR_VALUES limit. */
#define MAX_RADAR_AXES   FASTCHART_MAX_RADAR_VALUES

static inline double radar_read_d(const fastchart_radar_series *s, int i)
{
    if (i >= s->len) return 0.0;
    double d = s->values[i];
    return (d < 0 || isnan(d)) ? 0.0 : d;
}

/* Cap a scaled pixel radius before the float-to-int cast. setMaxValue()
 * may be set far below the data, so radius*v/dmax can exceed INT_MAX and
 * the (int) cast would be float-cast-overflow UB. Data past a few plot
 * radii is off-canvas anyway, so saturate instead. */
static double radar_clamp_radius(double rr, double radius)
{
    double lim = radius * 8.0;
    if (rr > lim) return lim;
    if (rr < -lim) return -lim;
    return rr;
}

/* Pixels from the end of a spoke to its label. */
#define RADAR_LABEL_GAP  16

/* One axis label. `box` is what it covers around its anchor, which sits on
 * the spoke's direction (cos_a, sin_a) from the center. */
typedef struct {
    const char *text;
    double cos_a, sin_a;
    fastchart_align align;
    fastchart_box box;
} radar_label;

static fastchart_box radar_label_box(const radar_label *l, int cx, int cy, int radius)
{
    int x = cx + (int)((radius + RADAR_LABEL_GAP) * l->cos_a);
    int y = cy + (int)((radius + RADAR_LABEL_GAP) * l->sin_a);
    return (fastchart_box){ l->box.x0 + x, l->box.y0 + y, l->box.x1 + x, l->box.y1 + y };
}

/* Whether any two labels are less than 2 px apart. */
static bool radar_labels_touch(const radar_label *labels, int n, int cx, int cy, int radius)
{
    fastchart_box boxes[MAX_RADAR_AXES];
    for (int i = 0; i < n; i++) {
        boxes[i] = radar_label_box(&labels[i], cx, cy, radius);
        boxes[i].x1 += 2;
        boxes[i].y1 += 2;
        for (int j = 0; j < i; j++) {
            if (fastchart_boxes_overlap(&boxes[i], &boxes[j])) return true;
        }
    }
    return false;
}

/* The largest radius that keeps the labels 2 px inside the canvas, but at
 * least half of `radius` and 40 px. Stays larger where labels would touch
 * on the smaller circle. */
static int radar_fit_labels(const radar_label *labels, int n, int cx, int cy,
                            int radius, int W, int H)
{
    int lowest = radius / 2 > 40 ? radius / 2 : 40;
    int fitted = radius;
    for (int i = 0; i < n; i++) {
        int r = radius;
        for (; r > lowest; r--) {
            fastchart_box b = radar_label_box(&labels[i], cx, cy, r);
            if (b.x0 >= 2 && b.x1 <= W - 2 && b.y1 <= H - 2) break;
        }
        /* A centered label hardly moves sideways, so it may never fit. */
        if (r <= lowest && labels[i].align == FASTCHART_ALIGN_CENTER) continue;
        if (r < fitted) fitted = r;
    }
    while (fitted < radius && radar_labels_touch(labels, n, cx, cy, fitted)) fitted++;
    return fitted;
}

int fastchart_radar_render_to_target(fastchart_radar_obj *self, fastchart_target_t *t)
{
    if (self->n_series == 0) {
        zend_throw_error(NULL,
            "FastChart\\RadarChart::draw() requires setSeries() with at least 3 axes per series");
        return -1;
    }
    fastchart_radar_series *series = self->series;
    int n_series = self->n_series;

    int n_axes = 0;
    for (int s = 0; s < n_series; s++) {
        if (series[s].len > n_axes) n_axes = series[s].len;
    }
    if (n_axes > MAX_RADAR_AXES) n_axes = MAX_RADAR_AXES;
    if (n_axes < 3) {
        zend_throw_error(NULL,
            "FastChart\\RadarChart::draw() requires setSeries() with at least 3 axes per series");
        return -1;
    }

    double dmax = 0.0;
    for (int s = 0; s < n_series; s++) {
        for (int i = 0; i < n_axes; i++) {
            double v = radar_read_d(&series[s], i);
            if (v > dmax) dmax = v;
        }
    }
    if (self->radar_max > 0) dmax = self->radar_max;
    if (dmax <= 0) dmax = 1.0;

    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    int title_h = (self->title && ZSTR_LEN(self->title) > 0) ? 32 : 8;
    int cx = W / 2;
    int cy = (title_h + H) / 2;
    int radius = (W < H ? W : H) / 2 - 60;
    if (radius < 40) radius = 40;
    int plot_x0 = cx - radius, plot_y0 = cy - radius;
    int plot_x1 = cx + radius, plot_y1 = cy + radius;
    bool forced_plot = fastchart_apply_plot_rect((fastchart_obj *)self,
        &plot_x0, &plot_y0, &plot_x1, &plot_y1);
    if (forced_plot) {
        cx = (plot_x0 + plot_x1) / 2;
        cy = (plot_y0 + plot_y1) / 2;
        int plot_w = plot_x1 - plot_x0;
        int plot_h = plot_y1 - plot_y0;
        radius = (plot_w < plot_h ? plot_w : plot_h) / 2;
        if (radius < 1) return 0;
    }

    /* Pre-compute the per-axis sin/cos table once. The grid loop,
     * spoke loop, label loop, and series polygon loop all share
     * these N angles, so without the cache each axis paid for 4
     * cos+sin evaluations per render. */
    double cos_a[MAX_RADAR_AXES];
    double sin_a[MAX_RADAR_AXES];
    for (int i = 0; i < n_axes; i++) {
        double angle = -M_PI / 2.0 + 2 * M_PI * i / n_axes;
        cos_a[i] = cos(angle);
        sin_a[i] = sin(angle);
    }

    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    double base = self->font_size > 0 ? self->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size((fastchart_obj *)self, FC_FONT_LABEL, base);
    fastchart_obj *chart_base = (fastchart_obj *)self;
    radar_label labels[MAX_RADAR_AXES];
    int n_labels = 0;
    if (font && chart_base->category_labels) {
        for (int i = 0; i < n_axes && i < chart_base->n_category_labels; i++) {
            const char *text = chart_base->category_labels[i];
            if (!text || !*text) continue;
            if (!fastchart_charge_element_label(t, chart_base, strlen(text))) break;
            radar_label *l = &labels[n_labels++];
            l->text = text;
            l->cos_a = cos_a[i];
            l->sin_a = sin_a[i];
            if (cos_a[i] > 0.3) l->align = FASTCHART_ALIGN_LEFT;
            else if (cos_a[i] < -0.3) l->align = FASTCHART_ALIGN_RIGHT;
            else l->align = FASTCHART_ALIGN_CENTER;
            if (forced_plot) continue;
            int w = fastchart_text_width(t, font, size, text);
            l->box = fastchart_label_box(t, font, size,
                l->align == FASTCHART_ALIGN_CENTER ? -w / 2 : 0, (int)(size * 0.35),
                l->align == FASTCHART_ALIGN_RIGHT, w, text);
        }
        if (!forced_plot) {
            radius = radar_fit_labels(labels, n_labels, cx, cy, radius, W, H);
        }
    }

    const int rings = 4;
    for (int r = 1; r <= rings; r++) {
        double rr = (double)radius * (double)r / (double)rings;
        fastchart_point_t poly[MAX_RADAR_AXES];
        for (int i = 0; i < n_axes; i++) {
            poly[i].x = cx + (int)(rr * cos_a[i]);
            poly[i].y = cy + (int)(rr * sin_a[i]);
        }
        fastchart_target_polygon(t, poly, n_axes, pal.grid, 0, 1);
    }
    for (int i = 0; i < n_axes; i++) {
        int tx = cx + (int)(radius * cos_a[i]);
        int ty = cy + (int)(radius * sin_a[i]);
        fastchart_target_line(t, cx, cy, tx, ty, pal.axis, 1, FASTCHART_DASH_SOLID);
    }

    for (int i = 0; i < n_labels; i++) {
        const radar_label *l = &labels[i];
        int lx = cx + (int)((radius + RADAR_LABEL_GAP) * l->cos_a);
        int ly = cy + (int)((radius + RADAR_LABEL_GAP) * l->sin_a);
        fastchart_text_draw(t, font, size, pal.text,
                            lx, ly + (int)(size * 0.35),
                            l->align, l->text, NULL, 0);
    }

    int legend_colors[FASTCHART_MAX_RADAR_SERIES];
    const char *legend_labels[FASTCHART_MAX_RADAR_SERIES];
    int legend_count = 0;

    for (int s = 0; s < n_series; s++) {
        int color = pal.series[s % FASTCHART_PALETTE_SERIES_N];
        if (series[s].color_rgb >= 0) {
            color = fastchart_target_color_rgb(t, (int)series[s].color_rgb);
        }
        fastchart_point_t poly[MAX_RADAR_AXES];
        for (int i = 0; i < n_axes; i++) {
            double v = radar_read_d(&series[s], i);
            double scaled = (double)radius * v;
            /* Normalize first only when the intermediate product overflows;
             * keep ordinary finite inputs' pixel rounding unchanged. */
            double rr = radar_clamp_radius(isfinite(scaled)
                ? scaled / dmax : (v / dmax) * (double)radius,
                (double)radius);
            poly[i].x = cx + (int)(rr * cos_a[i]);
            poly[i].y = cy + (int)(rr * sin_a[i]);
        }
        if (self->radar_filled) {
            uint32_t rgba = fastchart_target_color_to_rgba(t, color);
            int rr = (rgba >> 16) & 0xFF;
            int gg = (rgba >>  8) & 0xFF;
            int bb =  rgba        & 0xFF;
            /* gd_alpha 90 → byte 255 - 90*2 = 75. */
            int alpha = fastchart_target_color(t, rr, gg, bb, 75);
            fastchart_target_polygon(t, poly, n_axes, alpha, 1, 0);
        }
        fastchart_target_polygon(t, poly, n_axes, color, 0, 2);
        for (int i = 0; i < n_axes; i++) {
            fastchart_draw_marker(t, poly[i].x, poly[i].y,
                                  FASTCHART_MARKER_CIRCLE, 5, color);
        }
        if (series[s].label && legend_count < FASTCHART_MAX_RADAR_SERIES) {
            legend_colors[legend_count] = color;
            legend_labels[legend_count] = series[s].label;
            legend_count++;
        }
    }

    fastchart_draw_floating_title(t, (fastchart_obj *)self, &pal, W / 2, 24);

    /* Legend: reuse the standard helper with a synthetic "plot rect"
     * spanning the entire canvas so positioning works. */
    if (legend_count > 0) {
        fastchart_rect plot = forced_plot
            ? (fastchart_rect){ plot_x0, plot_y0, plot_x1, plot_y1 }
            : (fastchart_rect){ 10, title_h, W - 10, H - 10 };
        fastchart_draw_legend(t, (fastchart_obj *)self, &plot, &pal,
                              legend_count, legend_colors, legend_labels);
    }

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
