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
/* Baseline of the title's first line. */
#define RADAR_TITLE_Y    24

/* One axis label. `ink` is what its letters cover around its anchor, which
 * sits on the spoke's direction (cos_a, sin_a) from the center. */
typedef struct {
    const char *text;
    double cos_a, sin_a;
    fastchart_align align;
    fastchart_ink_box ink;
} radar_label;

/* The labels of a chart and what they shouldn't touch. */
typedef struct {
    const radar_label *labels;
    int n;
    const fastchart_ink_box *others;   /* legend, title, text annotations */
    int n_others;
    int cx, cy, W, H;
} radar_layout;

static fastchart_ink_box radar_label_ink(const radar_layout *r, int i, int radius)
{
    const radar_label *l = &r->labels[i];
    int x = r->cx + (int)((radius + RADAR_LABEL_GAP) * l->cos_a);
    int y = r->cy + (int)((radius + RADAR_LABEL_GAP) * l->sin_a);
    return (fastchart_ink_box){ l->ink.x0 + x, l->ink.y0 + y, l->ink.x1 + x, l->ink.y1 + y };
}

/* Whether two texts, or a text and the legend, are less than 2 px apart. */
static bool radar_near(const fastchart_ink_box *a, const fastchart_ink_box *b)
{
    return a->x0 < a->x1 && b->x0 < b->x1    /* neither is only spaces */
        && a->x0 < b->x1 + 2 && b->x0 < a->x1 + 2
        && a->y0 < b->y1 + 2 && b->y0 < a->y1 + 2;
}

/* How far a label is past the left, top, right and bottom edge. */
static void radar_past_edges(const radar_layout *r, const fastchart_ink_box *ink, double past[4])
{
    past[0] = -ink->x0;
    past[1] = -ink->y0;
    past[2] = ink->x1 - r->W;
    past[3] = ink->y1 - r->H;
}

/* Whether a label around a circle of `radius` pixels is near another or near
 * something else, or is cut more than around one of `full` pixels. */
static bool radar_labels_clash(const radar_layout *r, int full, int radius)
{
    fastchart_ink_box inks[MAX_RADAR_AXES];
    for (int i = 0; i < r->n; i++) {
        fastchart_ink_box before = radar_label_ink(r, i, full);
        inks[i] = radar_label_ink(r, i, radius);
        if (inks[i].x0 >= inks[i].x1) continue;
        double was[4], is[4];
        radar_past_edges(r, &before, was);
        radar_past_edges(r, &inks[i], is);
        for (int k = 0; k < 4; k++) {
            if (is[k] > 0 && is[k] > was[k]) return true;
        }
        for (int j = 0; j < r->n_others; j++) {
            if (radar_near(&inks[i], &r->others[j])) return true;
        }
        for (int j = 0; j < i; j++) {
            if (radar_near(&inks[i], &inks[j])) return true;
        }
    }
    return false;
}

/* `full`, or if that cuts labels the largest radius that keeps those 2 px
 * inside the canvas, but at least half of `full` and 40 px. Stays larger
 * where labels would touch each other or something else on that circle. */
static int radar_fit_labels(const radar_layout *r, int full)
{
    int lowest = full / 2 > 40 ? full / 2 : 40;
    int radius = full;
    if (full <= lowest) return full;
    for (int i = 0; i < r->n; i++) {
        double past[4];
        fastchart_ink_box ink = radar_label_ink(r, i, full);
        if (ink.x0 >= ink.x1) continue;
        radar_past_edges(r, &ink, past);
        for (int k = 0; k < 4; k++) {
            if (past[k] <= 0) continue;
            int fits = full;
            double now[4];
            do {
                ink = radar_label_ink(r, i, --fits);
                radar_past_edges(r, &ink, now);
            } while (now[k] > -2 && fits > lowest);
            /* A label that hardly moves away from this edge may never fit. */
            double moves = k % 2 ? r->labels[i].sin_a : r->labels[i].cos_a;
            if (now[k] > -2 && fabs(moves) <= 0.3) continue;
            if (fits < radius) radius = fits;
        }
    }
    while (radius < full && radar_labels_clash(r, full, radius)) radius++;
    return radius;
}

/* Whether a label can be past an edge, from its width and the height of its
 * lines. Letters reach out of that by less than their size. */
static bool radar_near_edge(fastchart_target_t *t, const radar_layout *r,
                            const char *font, double size, int radius)
{
    int reach = (int)ceil(size * 4 / 3);
    for (int i = 0; i < r->n; i++) {
        const radar_label *l = &r->labels[i];
        int w = fastchart_text_width(t, font, size, l->text);
        int x = r->cx + (int)((radius + RADAR_LABEL_GAP) * l->cos_a);
        int y = r->cy + (int)((radius + RADAR_LABEL_GAP) * l->sin_a) + (int)(size * 0.35);
        if (l->align == FASTCHART_ALIGN_CENTER) x -= w / 2;
        fastchart_box box = fastchart_label_box(t, font, size, x, y,
            l->align == FASTCHART_ALIGN_RIGHT, w, l->text);
        if (box.x0 < reach || box.y0 < reach
            || box.x1 > r->W - reach || box.y1 > r->H - reach) return true;
    }
    return false;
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
        }
    }

    /* Legend: reuse the standard helper with a synthetic "plot rect"
     * spanning the entire canvas so positioning works. */
    int legend_colors[FASTCHART_MAX_RADAR_SERIES];
    const char *legend_labels[FASTCHART_MAX_RADAR_SERIES];
    for (int s = 0; s < n_series; s++) legend_labels[s] = series[s].label;
    fastchart_rect legend_plot = forced_plot
        ? (fastchart_rect){ plot_x0, plot_y0, plot_x1, plot_y1 }
        : (fastchart_rect){ 10, title_h, W - 10, H - 10 };

    radar_layout layout = { .labels = labels, .n = n_labels, .cx = cx, .cy = cy, .W = W, .H = H };
    if (!forced_plot && radar_near_edge(t, &layout, font, size, radius)) {
        for (int i = 0; i < n_labels; i++) {
            fastchart_ink_box ink = fastchart_text_ink_box(t, font, size, labels[i].align, labels[i].text);
            int down = (int)(size * 0.35);
            labels[i].ink = (fastchart_ink_box){ ink.x0, ink.y0 + down, ink.x1, ink.y1 + down };
        }
        fastchart_ink_box *others = safe_emalloc(chart_base->text_annotation_count + 2,
                                                 sizeof(*others), 0);
        int n = fastchart_text_annotation_inks(t, chart_base, others);
        fastchart_box legend;
        if (fastchart_legend_box(t, chart_base, &legend_plot, n_series, legend_labels, &legend)) {
            others[n++] = (fastchart_ink_box){ legend.x0, legend.y0, legend.x1, legend.y1 };
        }
        const char *title_font = fastchart_resolve_font(chart_base, FC_FONT_TITLE);
        if (title_h > 8 && title_font && !self->thumbnail_mode) {
            fastchart_ink_box ink = fastchart_text_ink_box(t, title_font,
                fastchart_resolve_font_size(chart_base, FC_FONT_TITLE, base * 1.4),
                FASTCHART_ALIGN_CENTER, ZSTR_VAL(self->title));
            others[n++] = (fastchart_ink_box){ ink.x0 + W / 2, ink.y0 + RADAR_TITLE_Y,
                                               ink.x1 + W / 2, ink.y1 + RADAR_TITLE_Y };
        }
        layout.others = others;
        layout.n_others = n;
        radius = radar_fit_labels(&layout, radius);
        efree(others);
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
        legend_colors[s] = color;
    }

    fastchart_draw_floating_title(t, (fastchart_obj *)self, &pal, W / 2, RADAR_TITLE_Y);

    fastchart_draw_legend(t, chart_base, &legend_plot, &pal,
                          n_series, legend_colors, legend_labels);

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
