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

/* Each node gets a precomputed angular wedge [start, end] (radians)
 * based on its share of its siblings' total value, independent of an
 * explicit parent value. Root sits at depth 0; each child is one
 * level deeper. Rings sized so the outermost ring still
 * leaves room for the title. */
typedef struct {
    double start_rad;
    double end_rad;
    double child_total;
    double child_cursor;
} sunburst_wedge;

static void fastchart_sunburst_compute_wedges(
    const fastchart_sunburst_node *nodes, int node_count,
    sunburst_wedge *wedges)
{
    if (node_count <= 0) return;
    wedges[0].start_rad = -M_PI_2;
    wedges[0].end_rad   = -M_PI_2 + 2.0 * M_PI;
    wedges[0].child_cursor = wedges[0].start_rad;
    /* DFS storage interleaves siblings with their descendants. Accumulate
     * by parent in input order, then visit each child once: its parent
     * always precedes it, so the parent's wedge is already available.
     * A separate cursor preserves sibling order across nested subtrees. */
    for (int i = 1; i < node_count; i++) {
        wedges[nodes[i].parent].child_total += nodes[i].value;
    }
    for (int i = 1; i < node_count; i++) {
        sunburst_wedge *parent = &wedges[nodes[i].parent];
        double sum = parent->child_total;
        /* The setter rejects overflowed child totals. Keep zero-total
         * branches at their zero-initialized, zero-width wedges. */
        if (!(sum > 0.0) || !isfinite(sum)) continue;
        double parent_span = parent->end_rad - parent->start_rad;
        double share = nodes[i].value / sum;
        wedges[i].start_rad = parent->child_cursor;
        wedges[i].end_rad = parent->child_cursor + parent_span * share;
        wedges[i].child_cursor = wedges[i].start_rad;
        parent->child_cursor = wedges[i].end_rad;
    }
}

int fastchart_sunburst_render_to_target(fastchart_sunburst_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    if (self->node_count <= 0 || self->total_value <= 0.0) {
        zend_throw_error(NULL,
            "FastChart\\SunburstChart::draw() requires setHierarchy() with positive values");
        return -1;
    }

    int top_pad = 12;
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

    int avail = W < (H - top_pad) ? W : (H - top_pad);
    int cx = W / 2;
    int cy = top_pad + (H - top_pad) / 2;
    int outer_r = (avail / 2) - 20;
    if (outer_r < 32) outer_r = 32;
    int plot_x0 = cx - outer_r, plot_y0 = cy - outer_r;
    int plot_x1 = cx + outer_r, plot_y1 = cy + outer_r;
    if (fastchart_apply_plot_rect((fastchart_obj *)self,
            &plot_x0, &plot_y0, &plot_x1, &plot_y1)) {
        cx = (plot_x0 + plot_x1) / 2;
        cy = (plot_y0 + plot_y1) / 2;
        int plot_w = plot_x1 - plot_x0;
        int plot_h = plot_y1 - plot_y0;
        outer_r = (plot_w < plot_h ? plot_w : plot_h) / 2;
        if (outer_r < 1) return 0;
    }
    /* Innermost ring (depth 1) starts at a small radius so depth 0
     * (root) is a small donut hole carrying the root label. Ring
     * width tapers slightly toward the outside so all max_depth
     * rings fit inside outer_r. */
    int n_rings = self->max_depth;     /* depths 1..max_depth */
    if (n_rings <= 0) n_rings = 1;
    int inner_hole = outer_r / (n_rings + 2);
    double ring_w = (double)(outer_r - inner_hole) / (double)n_rings;

    sunburst_wedge *wedges = ecalloc(self->node_count, sizeof(*wedges));
    fastchart_sunburst_compute_wedges(self->nodes, self->node_count, wedges);

    /* Render outer rings first, then inner rings on top so wedge
     * borders draw cleanly. */
    int leaf_idx = 0;
    fastchart_point_t pts[128];
    for (int d = self->max_depth; d >= 1; d--) {
        double r0 = inner_hole + ring_w * (d - 1);
        double r1 = inner_hole + ring_w * d;
        for (int i = 1; i < self->node_count; i++) {
            if (self->nodes[i].depth != d) continue;
            int color;
            if (self->nodes[i].color_rgb >= 0) {
                color = fastchart_target_color_rgb(t, self->nodes[i].color_rgb);
            } else {
                color = pal.series[leaf_idx % FASTCHART_PALETTE_SERIES_N];
                leaf_idx++;
            }
            int npts = fastchart_ring_polygon(
                cx, cy, r0, r1,
                wedges[i].start_rad, wedges[i].end_rad, M_PI / 30.0,
                pts, (int)(sizeof(pts) / sizeof(pts[0])));
            if (npts >= 4) {
                fastchart_target_polygon(t, pts, npts, color, 1, 0);
                fastchart_target_polygon(t, pts, npts, pal.border, 0, 1);
            }
        }
    }

    if (!fastchart_reveals_canvas((fastchart_obj *)self)) {
        fastchart_target_ellipse(t, cx, cy, inner_hole, inner_hole,
                                 pal.bg, 1, 0);
    }
    fastchart_target_ellipse(t, cx, cy, inner_hole, inner_hole,
                             pal.border, 0, 1);
    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    double size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_LABEL, base_size);
    if (font && self->node_count > 0 && self->nodes[0].label) {
        fastchart_text_draw(t, font, size, pal.text,
                            cx, cy + (int)(size * 0.4),
                            FASTCHART_ALIGN_CENTER,
                            self->nodes[0].label, NULL, 0);
    }

    if (self->title && ZSTR_LEN(self->title) > 0 && title_font && title_h > 0) {
        int title_color = self->title_color >= 0
            ? fastchart_target_color_rgb(t, (int)self->title_color)
            : pal.text;
        fastchart_text_draw(t, title_font, title_size, title_color,
                            W / 2, 12 + title_h, FASTCHART_ALIGN_CENTER,
                            ZSTR_VAL(self->title), NULL, 0);
    }

    efree(wedges);
    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
