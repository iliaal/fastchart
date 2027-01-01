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
#include <stdlib.h>

#include "php.h"
#include "Zend/zend_exceptions.h"

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_axis.h"
#include "fastchart_category_labels.h"
#include "fastchart_text.h"
#include "fastchart_numeric.h"

/* Violin plot: per group, a gaussian kernel-density estimate of the
 * sample distribution is mirrored about the group's column centre to
 * form the violin silhouette, with a median tick overlaid. Bandwidth
 * uses Silverman's rule of thumb. */

#define VIOLIN_GRID 48

static int violin_dcmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int fastchart_violin_render_to_target(fastchart_violin_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    if (self->group_count <= 0) {
        zend_throw_error(NULL,
            "FastChart\\ViolinPlot::draw() requires setGroups()");
        return -1;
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
            top_pad += title_h + 10;
        }
    }

    /* setGroups() keeps only finite values in nonempty groups. */
    double vmin = self->groups[0].values[0], vmax = vmin;
    for (int g = 0; g < self->group_count; g++) {
        for (int i = 0; i < self->groups[g].n; i++) {
            double v = self->groups[g].values[i];
            if (v < vmin) vmin = v;
            if (v > vmax) vmax = v;
        }
    }
    if (vmax - vmin < 1e-9) { vmax += 0.5; vmin -= 0.5; }

    int label_band = (int)(base_size * 1.6);
    int plot_x0 = 40, plot_x1 = W - 16;
    int plot_y0 = top_pad + 8, plot_y1 = H - 12 - label_band;
    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_AXIS);
    double size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_AXIS, base_size);
    bool labels_drawn = self->x_axis_visible && font;
    if (labels_drawn && self->x_axis_label_angle != 0) {
        fastchart_rect plot = { plot_x0, plot_y0, plot_x1, plot_y1 };
        fastchart_rect least = fastchart_category_label_limit(&plot, 10, 10);
        int stride = (int)self->x_label_stride;
        /* Less width for the plot puts the labels closer together. */
        for (int pass = 0; pass < 2; pass++) {
            fastchart_label_row row = {0};
            for (int g = 0; g < self->group_count; g += stride) {
                fastchart_category_label_room(t, (fastchart_obj *)self, font, size,
                                              self->groups[g].label, (g + 0.5) / self->group_count,
                                              g + stride < self->group_count ? self->groups[g + stride].label : NULL,
                                              (g + stride + 0.5) / self->group_count,
                                              &least, &plot, &row);
            }
        }
        plot_x0 = plot.x0;
        plot_y1 = plot.y1;
    }
    fastchart_apply_plot_rect((fastchart_obj *)self,
                              &plot_x0, &plot_y0, &plot_x1, &plot_y1);
    double plot_h = plot_y1 - plot_y0;
    if (plot_x1 - plot_x0 < 10 || plot_h < 10) return 0;

    double col_w = (double)(plot_x1 - plot_x0) / self->group_count;
    double half_max = col_w / 2.0 * 0.85;

    int label_color = self->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)self->axis_label_color)
        : pal.text;

    int label_y = plot_y1 + (int)(size * 1.1);
    fastchart_align label_align = FASTCHART_ALIGN_CENTER;
    fastchart_category_label_anchor(t, (fastchart_obj *)self, font, size,
                                    plot_y1, &label_y, &label_align);

    fastchart_point_t poly[2 * VIOLIN_GRID + 2];
    fastchart_label_row label_row = {0};

    for (int g = 0; g < self->group_count; g++) {
        fastchart_violin_group *grp = &self->groups[g];
        double cx = plot_x0 + col_w * (g + 0.5);
        int color = grp->color_rgb >= 0
            ? fastchart_target_color_rgb(t, grp->color_rgb)
            : pal.series[g % FASTCHART_PALETTE_SERIES_N];

        /* Center before accumulation so a large common offset does not
         * erase the spread that determines the kernel bandwidth. */
        double origin = grp->values[0];
        fastchart_sum sum = {0};
        int n = grp->n;
        for (int i = 0; i < n; i++) {
            fastchart_sum_add(&sum, grp->values[i] - origin);
        }
        double mean = fastchart_sum_value(&sum) / n;
        fastchart_sum var = {0};
        for (int i = 0; i < n; i++) {
            double d = (grp->values[i] - origin) - mean;
            fastchart_sum_add(&var, d * d);
        }
        double sd = n > 1 ? sqrt(fastchart_sum_value(&var) / (n - 1)) : 0.0;
        double h = sd > 0.0 ? 1.06 * sd * pow((double)n, -0.2) : 0.0;
        if (h < (vmax - vmin) * 0.01) h = (vmax - vmin) * 0.02;  /* floor */
        int sample_stride = n > 1024 ? (n + 1023) / 1024 : 1;

        /* Ordered groups need no scratch copy for the median or sampling. */
        const double *sorted = grp->values;
        double *scratch = NULL;
        for (int i = 1; i < n; i++) {
            if (grp->values[i] < grp->values[i - 1]) {
                scratch = emalloc(sizeof(double) * n);
                memcpy(scratch, grp->values, sizeof(double) * n);
                qsort(scratch, n, sizeof(double), violin_dcmp);
                sorted = scratch;
                break;
            }
        }
        /* Striding the original order can alias periodic data and erase
         * an entire mode. Reuse the median's sorted copy for subsampling;
         * retain the original accumulation order when using every value. */
        const double *samples = sample_stride > 1 ? sorted : grp->values;
        int sampled = (n + sample_stride - 1) / sample_stride;
        bool repeated_samples = false;
        for (int i = sample_stride; i < n; i += sample_stride) {
            if (samples[i] == samples[i - sample_stride]) {
                repeated_samples = true;
                break;
            }
        }
        double density_scale = sampled * h * 2.5066282746310002; /* sqrt(2pi) */

        /* Density over the global value grid. Cache each grid point's
         * pixel y so the two polygon passes below don't recompute it. */
        double dens[VIOLIN_GRID];
        double yv[VIOLIN_GRID];
        double dmax = 0.0;
        for (int j = 0; j < VIOLIN_GRID; j++) {
            double x = vmin + (vmax - vmin) * ((double)j / (VIOLIN_GRID - 1));
            yv[j] = plot_y1 - (x - vmin) / (vmax - vmin) * plot_h;
            double s = 0.0;
            if (repeated_samples) {
                /* Reuse the kernel for consecutive equal sampled values,
                 * but keep each addition in order to preserve rounding. */
                for (int i = 0; i < n;) {
                    double value = samples[i];
                    double u = (x - value) / h;
                    double weight = exp(-0.5 * u * u);
                    do {
                        s += weight;
                        i += sample_stride;
                    } while (i < n && samples[i] == value);
                }
            } else {
                for (int i = 0; i < n; i += sample_stride) {
                    double u = (x - samples[i]) / h;
                    s += exp(-0.5 * u * u);
                }
            }
            dens[j] = s / density_scale;
            if (dens[j] > dmax) dmax = dens[j];
        }
        if (dmax <= 0.0) dmax = 1.0;

        int np = 0;
        for (int j = 0; j < VIOLIN_GRID; j++) {
            double w = dens[j] / dmax * half_max;
            poly[np].x = (int)(cx + w);
            poly[np].y = (int)yv[j];
            np++;
        }
        for (int j = VIOLIN_GRID - 1; j >= 0; j--) {
            double w = dens[j] / dmax * half_max;
            poly[np].x = (int)(cx - w);
            poly[np].y = (int)yv[j];
            np++;
        }
        fastchart_target_polygon(t, poly, np, color, 1, 0);
        fastchart_target_polygon(t, poly, np, pal.border, 0, 1);

        double med = n % 2 ? sorted[n / 2]
                           : (sorted[n / 2 - 1] + sorted[n / 2]) / 2.0;
        double my = plot_y1 - (med - vmin) / (vmax - vmin) * plot_h;
        fastchart_target_line(t, (int)(cx - half_max * 0.5), (int)my,
                              (int)(cx + half_max * 0.5), (int)my,
                              pal.text, 2, FASTCHART_DASH_SOLID);
        if (scratch) efree(scratch);

        if (labels_drawn && grp->label && g % self->x_label_stride == 0) {
            int next = g + (int)self->x_label_stride;
            bool last = next >= self->group_count;
            fastchart_draw_spaced_x_label(t, (fastchart_obj *)self, font, size, label_color,
                                          (int)cx, label_y, label_align, grp->label,
                                          last ? 0 : (int)(col_w * (next - g)),
                                          last ? NULL : self->groups[next].label, &label_row);
        }
    }

    if (self->title && ZSTR_LEN(self->title) > 0 && title_font && title_h > 0) {
        int title_color = self->title_color >= 0
            ? fastchart_target_color_rgb(t, (int)self->title_color) : pal.text;
        fastchart_text_draw(t, title_font, title_size, title_color,
                            W / 2, 12 + title_h, FASTCHART_ALIGN_CENTER,
                            ZSTR_VAL(self->title), NULL, 0);
    }

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
