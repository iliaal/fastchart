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

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "php.h"
#include "Zend/zend_exceptions.h"

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_axis.h"
#include "fastchart_text.h"

/* Vector field: each datum draws an arrow at (x,y) pointing in
 * (dx,dy). Arrow length is proportional to vector magnitude
 * relative to mag_max, capped at one grid cell so dense fields
 * don't overlap. */
int fastchart_vector_render_to_target(fastchart_vector_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    if (self->vector_count <= 0) {
        zend_throw_error(NULL,
            "FastChart\\VectorChart::draw() requires setVectors() with at least one entry");
        return -1;
    }

    int title_h = 0;
    const char *title_font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_TITLE);
    double base_size = self->font_size > 0 ? self->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double title_size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_TITLE, base_size * 1.4);
    if (self->title && ZSTR_LEN(self->title) > 0 && title_font) {
        fastchart_text_measure(t, title_font, title_size, ZSTR_VAL(self->title),
                               NULL, &title_h, NULL, 0);
    }

    double xmin = self->vectors[0].x, xmax = self->vectors[0].x;
    double ymin = self->vectors[0].y, ymax = self->vectors[0].y;
    for (int i = 1; i < self->vector_count; i++) {
        if (self->vectors[i].x < xmin) xmin = self->vectors[i].x;
        if (self->vectors[i].x > xmax) xmax = self->vectors[i].x;
        if (self->vectors[i].y < ymin) ymin = self->vectors[i].y;
        if (self->vectors[i].y > ymax) ymax = self->vectors[i].y;
    }
    if (xmax <= xmin) xmax = xmin + 1.0;
    if (ymax <= ymin) ymax = ymin + 1.0;

    fastchart_value_range xr, yr;
    fastchart_value_range_compute(xmin, xmax, 5, &xr);
    fastchart_value_range_compute(ymin, ymax, 5, &yr);

    /* Tick labels use the AXIS font role (setAxisFont), matching the shared
     * axis renderer, and are suppressed in thumbnail mode and by
     * setTickMode() like there. VectorChart hand-rolls its axis so it must
     * honor all three here. */
    int draw_labels = !self->thumbnail_mode
        && (self->tick_mode & FASTCHART_TICK_LABELS);
    int x_vis = ((fastchart_obj *)self)->x_axis_visible;
    int y_vis = ((fastchart_obj *)self)->y_axis_visible;
    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_AXIS);
    double size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_AXIS, base_size);

    /* Format the Y labels first: the layout widens the left margin when
     * one needs more room than the default reservation. */
    char *y_labels[FASTCHART_MAX_TICKS] = {0};
    int n_y_labels = y_vis && font && draw_labels ? yr.n_ticks : 0;
    for (int i = 0; i < n_y_labels; i++) {
        y_labels[i] = fastchart_format_axis_label(
            t, (fastchart_obj *)self, self->y_axis_label_format,
            yr.ticks[i], &yr);
    }
    fastchart_rect plot;
    /* Rotated X labels need their own height below the plot. */
    int angle = (int)self->x_axis_label_angle;
    fastchart_axis_ranges ranges = { .x = &xr };
    fastchart_compute_layout_ex((fastchart_obj *)self, t, 1, 1,
                                (const char *const *)y_labels, n_y_labels,
                                NULL, 0, angle ? &ranges : NULL, &plot);

    fastchart_target_rect(t, plot.x0, plot.y0,
                          plot.x1 - plot.x0 + 1, plot.y1 - plot.y0 + 1,
                          pal.plot_bg, 1, 0);
    int label_color = self->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)self->axis_label_color)
        : pal.text;

    /* Max arrow length: cap at the smaller plot-axis tick spacing
     * so dense fields don't overlap. */
    double tick_dx = (plot.x1 - plot.x0) / (double)(xr.n_ticks > 1 ? xr.n_ticks - 1 : 1);
    double tick_dy = (plot.y1 - plot.y0) / (double)(yr.n_ticks > 1 ? yr.n_ticks - 1 : 1);
    double cap_px = (tick_dx < tick_dy ? tick_dx : tick_dy) * 0.9;
    if (cap_px < 8) cap_px = 8;
    double mag_max = self->mag_max > 0 ? self->mag_max : 1.0;

    /* Inset the data area by cap_px on each side so an arrow at the
     * extreme data corner pointing outward still fits inside the plot
     * frame. Ticks and arrows share this mapping. */
    int inset = (int)cap_px;
    fastchart_rect field = plot;
    if (plot.x1 - plot.x0 > 2 * inset) { field.x0 += inset; field.x1 -= inset; }
    if (plot.y1 - plot.y0 > 2 * inset) { field.y0 += inset; field.y1 -= inset; }

    /* Light grid. Each axis's gridlines + labels are gated on its
     * visibility flag, matching the shared axis drawers (setXAxisVisible /
     * setYAxisVisible suppress the whole axis, gridlines included). */
    if (y_vis) {
        for (int i = 0; i < yr.n_ticks; i++) {
            int y = fastchart_y_to_pixel(yr.ticks[i], &yr, &field);
            fastchart_target_line(t, plot.x0, y, plot.x1, y,
                                  pal.grid, 1, FASTCHART_DASH_SOLID);
            if (i < n_y_labels && y_labels[i]) {
                fastchart_text_draw(t, font, size, label_color,
                                    plot.x0 - 6, y + (int)(size * 0.4),
                                    FASTCHART_ALIGN_RIGHT, y_labels[i], NULL, 0);
                efree(y_labels[i]);
            }
        }
    }
    if (x_vis) {
        char *x_labels[FASTCHART_MAX_TICKS] = {0};
        int widest = 0, tallest = 0;
        for (int i = 0; font && draw_labels && i < xr.n_ticks; i++) {
            int w = 0, h = 0;
            x_labels[i] = fastchart_format_axis_label(
                t, (fastchart_obj *)self, self->x_axis_label_format,
                xr.ticks[i], &xr);
            if (x_labels[i] && fastchart_text_measure(
                    t, font, size, x_labels[i], &w, &h, NULL, 0) == 0) {
                if (w > widest) widest = w;
                if (h > tallest) tallest = h;
            }
        }
        int label_y = plot.y1 + (int)(size * 1.4);
        fastchart_align align = FASTCHART_ALIGN_CENTER;
        int spacing = widest + tallest / 2;
        if (angle) {
            fastchart_x_label_anchor(t, (fastchart_obj *)self, &plot, tallest,
                                     &label_y, &align);
            /* Parallel lines of text, so their height is what must fit. */
            spacing = tallest + tallest / 2;
            if (angle == 45) spacing = (int)(spacing * 1.415) + 1;
        }
        /* Label every stride-th tick, so neighbours stay half a text height
         * apart. Ticks near 2^52 round to whole numbers, so measure each gap. */
        int x_px[FASTCHART_MAX_TICKS];
        for (int i = 0; i < xr.n_ticks; i++) {
            x_px[i] = fastchart_x_to_pixel(xr.ticks[i], &xr, &field);
        }
        int stride = 1;
        for (int i = stride; i < xr.n_ticks; i += stride) {
            if (x_px[i] - x_px[i - stride] < spacing) {
                stride++;
                i = 0;
            }
        }
        for (int i = 0; i < xr.n_ticks; i++) {
            fastchart_target_line(t, x_px[i], plot.y0, x_px[i], plot.y1,
                                  pal.grid, 1, FASTCHART_DASH_SOLID);
            if (!x_labels[i]) continue;
            if (i % stride == 0) {
                fastchart_draw_x_label(t, (fastchart_obj *)self, font, size,
                                       label_color, x_px[i], label_y, align,
                                       x_labels[i]);
            }
            efree(x_labels[i]);
        }
    }
    fastchart_target_rect(t, plot.x0, plot.y0,
                          plot.x1 - plot.x0 + 1, plot.y1 - plot.y0 + 1,
                          pal.border, 0, 1);

    int have_ramp = (self->color_low_rgb >= 0 && self->color_high_rgb >= 0);
    int lr = 0, lg = 0, lb = 0, hr = 0, hg = 0, hb = 0;
    if (have_ramp) {
        lr = (self->color_low_rgb  >> 16) & 0xFF;
        lg = (self->color_low_rgb  >>  8) & 0xFF;
        lb = (self->color_low_rgb       ) & 0xFF;
        hr = (self->color_high_rgb >> 16) & 0xFF;
        hg = (self->color_high_rgb >>  8) & 0xFF;
        hb = (self->color_high_rgb      ) & 0xFF;
    }
    double mag_range = self->mag_max - self->mag_min;
    if (mag_range <= 0) mag_range = 1.0;

    for (int i = 0; i < self->vector_count; i++) {
        double mag = hypot(self->vectors[i].dx, self->vectors[i].dy);
        double scale = mag_max > 0 ? mag / mag_max : 0.0;
        double len = scale * cap_px;
        if (len < 1.5) continue;
        int ax = fastchart_x_to_pixel(self->vectors[i].x, &xr, &field);
        int ay = fastchart_y_to_pixel(self->vectors[i].y, &yr, &field);
        double ang = atan2(self->vectors[i].dy, self->vectors[i].dx);
        int tx = ax + (int)(cos(ang) * len);
        int ty = ay - (int)(sin(ang) * len);  /* screen-Y is inverted */
        int color;
        if (have_ramp) {
            double frac = (mag - self->mag_min) / mag_range;
            if (frac < 0) frac = 0;
            if (frac > 1) frac = 1;
            int rr = lr + (int)((hr - lr) * frac);
            int gg = lg + (int)((hg - lg) * frac);
            int bb = lb + (int)((hb - lb) * frac);
            color = fastchart_target_color_rgb(
                t, (rr << 16) | (gg << 8) | bb);
        } else if (self->vectors[i].color_rgb >= 0) {
            color = fastchart_target_color_rgb(t, self->vectors[i].color_rgb);
        } else {
            color = pal.series[0];
        }
        fastchart_target_line(t, ax, ay, tx, ty, color, 2, FASTCHART_DASH_SOLID);
        double head_len = len * 0.3;
        if (head_len < 4) head_len = 4;
        double head_ang = 0.4;     /* ~23 degrees */
        int hx1 = tx - (int)(cos(ang - head_ang) * head_len);
        int hy1 = ty + (int)(sin(ang - head_ang) * head_len);
        int hx2 = tx - (int)(cos(ang + head_ang) * head_len);
        int hy2 = ty + (int)(sin(ang + head_ang) * head_len);
        fastchart_point_t tri[3] = {
            { tx, ty },
            { hx1, hy1 },
            { hx2, hy2 },
        };
        fastchart_target_polygon(t, tri, 3, color, 1, 0);
    }

    if (self->title && ZSTR_LEN(self->title) > 0 && title_font && title_h > 0) {
        int title_color = self->title_color >= 0
            ? fastchart_target_color_rgb(t, (int)self->title_color)
            : pal.text;
        fastchart_text_draw(t, title_font, title_size, title_color,
                            W / 2, 12 + title_h, FASTCHART_ALIGN_CENTER,
                            ZSTR_VAL(self->title), NULL, 0);
    }

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
