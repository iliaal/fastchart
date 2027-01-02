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
#include "fastchart_category_labels.h"
#include "fastchart_text.h"

/* Derive each slot from the full plot span instead of accumulating a
 * truncated width. The caller guarantees at least one pixel per bar. */
static void pareto_bar_bounds(int x0, int x1, int i, int count,
                              int *left, int *right)
{
    int span = x1 - x0;
    int b0 = x0 + (int)((double)span * i / count);
    int b1 = x0 + (int)((double)span * (i + 1) / count);
    int slot = b1 - b0;
    int gap = slot / 8;
    if (gap < 1) gap = 1;
    /* Keep a positive bar inside even a one- or two-pixel slot. */
    if (gap > (slot - 1) / 2) gap = (slot - 1) / 2;
    *left = b0 + gap;
    *right = b1 - gap;
}

/* Pareto chart: bar series (left Y axis, absolute values) + a
 * cumulative-percentage line overlay (right Y axis, 0..100%).
 * Caller controls bar order; the rendering does NOT re-sort. */
int fastchart_pareto_render_to_target(fastchart_pareto_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    if (self->bar_count <= 0) {
        zend_throw_error(NULL,
            "FastChart\\ParetoChart::draw() requires setBars() with at least one bar");
        return -1;
    }

    double total = 0.0;
    for (int i = 0; i < self->bar_count; i++) {
        total += self->bars[i].value;
    }
    /* Bar values are individually finite at setter time, but their sum can
     * still overflow to Inf, which would send NaN (inf/inf) through the
     * cumulative-pct clamp and into an int cast. */
    if (!isfinite(total)) {
        zend_throw_error(NULL,
            "FastChart\\ParetoChart::draw() bar values overflow when summed");
        return -1;
    }
    if (total <= 0.0) {
        zend_throw_error(NULL,
            "FastChart\\ParetoChart::draw() requires at least one positive bar");
        return -1;
    }
    double y_max = 0.0;
    for (int i = 0; i < self->bar_count; i++) {
        if (self->bars[i].value > y_max) y_max = self->bars[i].value;
    }
    fastchart_value_range yr;
    fastchart_value_range_compute(0, y_max, 5, &yr);
    /* Honor a forced left-axis range (setYAxisRange), like the other value
     * charts. Pareto bars are 0-based, so only the max is meaningful here. */
	if (fastchart_value_range_apply_override((fastchart_obj *)self,
			&yr) != 0) {
		return -1;
	}
    /* A forced minimum doesn't move the baseline: label from zero. */
    if (yr.min != 0.0) {
        fastchart_value_range_set_bounds((fastchart_obj *)self, 0.0,
                                         yr.max > 0 ? yr.max : y_max, &yr);
    }

    int top_pad = 16;
    int title_h = 0;
    const char *title_font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_TITLE);
    double base_size = self->font_size > 0 ? self->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double title_size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_TITLE, base_size * 1.4);
    if (self->title && ZSTR_LEN(self->title) > 0 && title_font) {
        if (fastchart_text_measure(t, title_font, title_size, ZSTR_VAL(self->title),
                                   NULL, &title_h, NULL, 0) == 0) {
            top_pad += title_h + 8;
        }
    }
    /* Tick/category labels use the axis role; bar values keep the label role. */
    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_AXIS);
    double size = fastchart_resolve_font_size((fastchart_obj *)self, FC_FONT_AXIS, base_size);
    const zend_string *tick_fmt = self->y_axis_label_format
        ? self->y_axis_label_format : self->value_label_format;
    /* Tick labels end 6 px left of the plot and start 8 px into the canvas. */
    int plot_x0 = 14 + fastchart_tick_label_width(
        t, (fastchart_obj *)self, font, size, tick_fmt,
        self->y_axis_visible ? &yr : NULL, 60 - 14);
    /* The percent labels start 6 px right of the plot. */
    int pct_w = 0;
    if (self->y_axis_visible && font
        && fastchart_text_measure(t, font, size, "100%", &pct_w, NULL, NULL, 0) == 0
        && pct_w > W / 3) {
        pct_w = W / 3;
    }
    int plot_x1 = W - (pct_w > 60 - 14 ? pct_w + 14 : 60);
    int plot_y0 = top_pad;
    int plot_y1 = H - 48;
    bool labels_drawn = self->x_axis_visible && font;
    if (labels_drawn && self->x_axis_label_angle != 0) {
        fastchart_rect plot = { plot_x0, plot_y0, plot_x1, plot_y1 };
        fastchart_rect least = fastchart_category_label_limit(&plot, self->bar_count, 1);
        int stride = (int)self->x_label_stride;
        /* Less width for the plot puts the labels closer together. */
        for (int pass = 0; pass < 2; pass++) {
            fastchart_label_row row = { .y_labels = self->y_axis_visible, .y_format = tick_fmt };
            for (int i = 0; i < self->bar_count; i += stride) {
                fastchart_category_label_room(t, (fastchart_obj *)self, font, size,
                                              self->bars[i].label, (i + 0.5) / self->bar_count,
                                              i + stride < self->bar_count ? self->bars[i + stride].label : NULL,
                                              (i + stride + 0.5) / self->bar_count,
                                              &least, &plot, &row);
            }
        }
        plot_x0 = plot.x0;
        plot_y1 = plot.y1;
    }
    fastchart_apply_plot_rect((fastchart_obj *)self,
                              &plot_x0, &plot_y0, &plot_x1, &plot_y1);
    if (plot_x1 <= plot_x0 || plot_y1 <= plot_y0) {
        zend_value_error(
            "FastChart\\ParetoChart::draw() canvas is too small for margins");
        return -1;
    }
    fastchart_rect ann_plot = { plot_x0, plot_y0, plot_x1, plot_y1 };

    fastchart_target_rect(t, plot_x0, plot_y0,
                          plot_x1 - plot_x0 + 1, plot_y1 - plot_y0 + 1,
                          pal.plot_bg, 1, 0);
    fastchart_draw_plot_bands(t, (fastchart_obj *)self, &ann_plot,
                              &yr, &pal);
    fastchart_draw_v_plot_bands_categorical(t, (fastchart_obj *)self,
                                            &ann_plot, self->bar_count, &pal);

    const char *label_font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    double label_size = fastchart_resolve_font_size((fastchart_obj *)self, FC_FONT_LABEL, base_size);
    int label_color = self->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)self->axis_label_color)
        : pal.text;
    const char *fmt = self->value_label_format
        ? ZSTR_VAL(self->value_label_format) : "%.0f";
    for (int k = 0; self->y_axis_visible && k < yr.n_ticks; k++) {
        int y = fastchart_y_to_pixel(yr.ticks[k], &yr, &ann_plot);
        fastchart_target_line(t, plot_x0, y, plot_x1, y,
                              pal.grid, 1, FASTCHART_DASH_SOLID);
        char *buf = font ? fastchart_format_axis_label(
            t, (fastchart_obj *)self, tick_fmt, yr.ticks[k], &yr) : NULL;
        if (buf) {
            fastchart_text_draw(t, font, size, label_color,
                                plot_x0 - 6, y + (int)(size * 0.4),
                                FASTCHART_ALIGN_RIGHT, buf, NULL, 0);
            efree(buf);
        }
    }
    for (int k = 0; self->y_axis_visible && k <= 4; k++) {
        double pct = k * 25.0;
        int y = plot_y1 - (int)(pct / 100.0 * (plot_y1 - plot_y0));
        if (font) {
            char buf[16];
            snprintf(buf, sizeof(buf), "%d%%", (int)pct);
            fastchart_text_draw(t, font, size, label_color,
                                plot_x1 + 6, y + (int)(size * 0.4),
                                FASTCHART_ALIGN_LEFT, buf, NULL, 0);
        }
    }
    fastchart_target_rect(t, plot_x0, plot_y0,
                          plot_x1 - plot_x0 + 1, plot_y1 - plot_y0 + 1,
                          pal.border, 0, 1);

    /* Every category needs at least one pixel for a distinct bar. */
    if (plot_x1 - plot_x0 < self->bar_count) {
        zend_value_error(
            "FastChart\\ParetoChart::draw() canvas is too narrow for the number of bars");
        return -1;
    }
    int label_y = plot_y1 + (int)(size * 1.4);
    fastchart_align label_align = FASTCHART_ALIGN_CENTER;
    fastchart_category_label_anchor(t, (fastchart_obj *)self, font, size,
                                    plot_y1, &label_y, &label_align);
    fastchart_label_row label_row = {0};
    for (int i = 0; i < self->bar_count; i++) {
        int bx, right;
        pareto_bar_bounds(plot_x0, plot_x1, i, self->bar_count, &bx, &right);
        int bar_w = right - bx;
        int by = fastchart_y_to_pixel(self->bars[i].value, &yr, &ann_plot);
        int bh = plot_y1 - by;
        int color = self->bars[i].color_rgb >= 0
            ? fastchart_target_color_rgb(t, self->bars[i].color_rgb)
            : pal.series[i % FASTCHART_PALETTE_SERIES_N];
        fastchart_target_rect(t, bx, by, bar_w, bh, color, 1, 0);
        fastchart_target_rect(t, bx, by, bar_w, bh, pal.border, 0, 1);

        if (labels_drawn && self->bars[i].label && i % self->x_label_stride == 0) {
            int next = i + (int)self->x_label_stride, x = bx + bar_w / 2, next_x = x;
            if (next < self->bar_count) {
                int nx, nr;
                pareto_bar_bounds(plot_x0, plot_x1, next, self->bar_count, &nx, &nr);
                next_x = nx + (nr - nx) / 2;
            }
            int angle = (int)self->x_axis_label_angle;
            int below = 0;
            if (i == 0 && angle != 0 && self->y_axis_visible) {
                below = fastchart_first_label_drop(t, (fastchart_obj *)self, tick_fmt, font, size,
                                                   self->bars[i].label, x - plot_x0);
                int room = fastchart_label_room_below(t, angle, font, size,
                                                      self->bars[i].label, label_y);
                if (below > room) below = room;
            }
            fastchart_draw_spaced_x_label(t, (fastchart_obj *)self, font, size, label_color,
                                          x, label_y + below, label_align, self->bars[i].label,
                                          next_x - x, next_x > x ? self->bars[next].label : NULL,
                                          &label_row);
        }
        if (label_font && ((fastchart_obj *)self)->show_values) {
            char *buf = fastchart_format_value_label(
                t, (fastchart_obj *)self, fmt, self->bars[i].value);
            if (buf) {
                fastchart_text_draw(t, label_font, label_size * 0.9, pal.text,
                                    bx + bar_w / 2, by - 4,
                                    FASTCHART_ALIGN_CENTER, buf, NULL, 0);
                efree(buf);
            }
        }
    }

    /* Cumulative line + markers, anchored at each bar's right edge. */
    int line_color = self->line_color >= 0
        ? fastchart_target_color_rgb(t, self->line_color)
        : pal.series[1 % FASTCHART_PALETTE_SERIES_N];
    double cum = 0.0;
    int prev_x = 0, prev_y = 0;
    bool have_prev = false;
    for (int i = 0; i < self->bar_count; i++) {
        cum += self->bars[i].value;
        double pct = cum / total;
        if (pct > 1.0) pct = 1.0;
        int left, px;
        pareto_bar_bounds(plot_x0, plot_x1, i, self->bar_count, &left, &px);
        int py = plot_y1 - (int)(pct * (plot_y1 - plot_y0));
        if (have_prev) {
            fastchart_target_line(t, prev_x, prev_y, px, py,
                                  line_color, 2, FASTCHART_DASH_SOLID);
        }
        fastchart_target_ellipse(t, px, py, 6, 6, line_color, 1, 0);
        fastchart_target_ellipse(t, px, py, 6, 6, pal.border, 0, 1);
        prev_x = px; prev_y = py;
        have_prev = true;
    }

    if (self->title && ZSTR_LEN(self->title) > 0 && title_font && title_h > 0) {
        int title_color = self->title_color >= 0
            ? fastchart_target_color_rgb(t, (int)self->title_color)
            : pal.text;
        fastchart_text_draw(t, title_font, title_size, title_color,
                            W / 2, 12 + title_h, FASTCHART_ALIGN_CENTER,
                            ZSTR_VAL(self->title), NULL, 0);
    }

    /* Threshold lines (addHorizontalLine) map onto the left value axis. */
    fastchart_draw_h_annotations(t, (fastchart_obj *)self, &ann_plot, &pal,
                                 &yr);
    fastchart_draw_v_annotations_categorical(t, (fastchart_obj *)self,
                                             &ann_plot, &pal, self->bar_count);

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
