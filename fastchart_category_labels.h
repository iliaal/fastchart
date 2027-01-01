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

#ifndef FASTCHART_CATEGORY_LABELS_H
#define FASTCHART_CATEGORY_LABELS_H

#include <math.h>

#include "fastchart_axis.h"

/* Category labels at 45 or 90 degrees for ParetoChart, ViolinPlot and
 * MarimekkoChart, which lay out their own plot. */

/* Set the baseline and alignment of rotated labels below plot_y1. Leaves
 * those of level labels alone. */
static inline void fastchart_category_label_anchor(fastchart_target_t *t,
    const fastchart_obj *chart, const char *font, double size, int plot_y1,
    int *y, fastchart_align *align)
{
    if (chart->x_axis_label_angle == 0) return;
    fastchart_rect plot = { 0, 0, 0, plot_y1 };
    int h = 0;
    fastchart_text_measure(t, font, size, "Mg9", NULL, &h, NULL, 0);
    fastchart_x_label_anchor(t, chart, &plot, h, y, align);
}

/* The smallest plot that rotated labels may leave: a quarter of `plot` each
 * way, but at least min_w x min_h where it has that much. */
static inline fastchart_rect fastchart_category_label_limit(
    const fastchart_rect *plot, int min_w, int min_h)
{
    int w = plot->x1 - plot->x0, h = plot->y1 - plot->y0;
    int keep_w = w / 4 > min_w ? w / 4 : min_w;
    int keep_h = h / 4 > min_h ? h / 4 : min_h;
    fastchart_rect least = *plot;
    if (keep_w < w) least.x0 = plot->x1 - keep_w;
    if (keep_h < h) least.y1 = plot->y0 + keep_h;
    return least;
}

/* Move the left and bottom edges of `plot` in, down to `least`, until a
 * rotated label centered at the fraction `at` of its width is on the canvas. */
static inline void fastchart_category_label_room(fastchart_target_t *t,
    const fastchart_obj *chart, const char *font, double size,
    const char *text, double at, const fastchart_rect *least,
    fastchart_rect *plot)
{
    int W, H, h = 0, y = 0;
    fastchart_align align;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_category_label_anchor(t, chart, font, size, 0, &y, &align);
    fastchart_text_measure(t, font, size, text, NULL, &h, NULL, 0);
    int w = fastchart_text_width(t, font, size, text);
    /* The text ends at its anchor. At 45 degrees it comes from the lower left. */
    double left = h, below = w;
    if (chart->x_axis_label_angle == 45) left = below = (w + h) * 0.7072;
    double x0 = (left + 2 - at * plot->x1) / (1 - at);
    double y1 = H - 3 - y - below;
    if (x0 > plot->x0) plot->x0 = x0 < least->x0 ? (int)ceil(x0) : least->x0;
    if (y1 < plot->y1) plot->y1 = y1 > least->y1 ? (int)y1 : least->y1;
}

#endif /* FASTCHART_CATEGORY_LABELS_H */
