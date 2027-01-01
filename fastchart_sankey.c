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

/* Sankey layout state per node. Cached for one render pass. */
typedef struct {
    int    layer;          /* topological column, 0..max_layer */
    double in_total;       /* sum of incoming flow */
    double out_total;      /* sum of outgoing flow */
    double y0;             /* top of node rect (pixels) */
    double height;         /* node rect height (pixels) */
    double in_cursor;      /* y of next inbound ribbon attachment */
    double out_cursor;     /* y of next outbound ribbon attachment */
} sankey_node_layout;

/* Compute per-node topological layer: longest path from any source.
 * Sources (no incoming) sit at layer 0. Returns 0 on success, -1 if the
 * graph contains a cycle. */
static int fastchart_sankey_compute_layers(
    const fastchart_sankey_link *links, int link_count,
    sankey_node_layout *L, int node_count, int *max_layer_out)
{
    /* setNodes/setLinks bound these counts and validate endpoints. Keep
     * scratch space bounded without allocating on every render. */
    int incoming[FASTCHART_MAX_SANKEY_NODES];
    int first_link[FASTCHART_MAX_SANKEY_NODES];
    int next_link[FASTCHART_MAX_SANKEY_LINKS];
    int queue[FASTCHART_MAX_SANKEY_NODES];
    int head = 0, tail = 0;
    for (int i = 0; i < node_count; i++) {
        L[i].layer = 0;
        incoming[i] = 0;
        first_link[i] = -1;
    }
    for (int e = 0; e < link_count; e++) {
        incoming[links[e].to]++;
        next_link[e] = first_link[links[e].from];
        first_link[links[e].from] = e;
    }
    for (int i = 0; i < node_count; i++) {
        if (incoming[i] == 0) queue[tail++] = i;
    }

    int mx = 0;
    while (head < tail) {
        int from = queue[head++];
        int target = L[from].layer + 1;
        for (int e = first_link[from]; e != -1; e = next_link[e]) {
            int to = links[e].to;
            if (target > L[to].layer) {
                L[to].layer = target;
                if (target > mx) mx = target;
            }
            /* Parallel links each contribute to the incoming count. A
             * node is ready only after all its predecessors are final. */
            if (--incoming[to] == 0) queue[tail++] = to;
        }
    }
    if (head != node_count) return -1;
    *max_layer_out = mx;
    return 0;
}

/* Minimum bar heights can consume more space than the flow ratios imply.
 * Find the largest shared scale that fits all columns, without changing
 * ribbon proportions. The caller already checked that the minima fit. */
static double fastchart_sankey_fit_height(
    const sankey_node_layout *L, int node_count,
    double *heights, const int *counts, int n_layers,
    double col_max, double limit, int avail_h, int gap)
{
    double low = 0.0;
    double high = limit;
    for (int step = 0; step < 24; step++) {
        double scale = (low + high) * 0.5;
        memset(heights, 0, n_layers * sizeof(*heights));
        for (int i = 0; i < node_count; i++) {
            double size = L[i].in_total > L[i].out_total
                ? L[i].in_total : L[i].out_total;
            double h = (size / col_max) * scale;
            heights[L[i].layer] += h < 2 ? 2 : h;
        }

        bool fits = true;
        for (int c = 0; c < n_layers; c++) {
            if (heights[c] + (counts[c] - 1) * gap > avail_h) {
                fits = false;
                break;
            }
        }
        if (fits) low = scale;
        else high = scale;
    }
    return low;
}

/* Cubic Bezier path between two attachment points, expressed as a
 * pair of curves (top edge + bottom edge of the ribbon) flattened
 * to a polygon. Returns vertex count. */
static int fastchart_sankey_ribbon_polygon(
    double x0, double y0_top, double y0_bot,
    double x1, double y1_top, double y1_bot,
    fastchart_point_t *out, int max_pts)
{
    int seg = 24;
    if (2 * (seg + 1) > max_pts) seg = max_pts / 2 - 1;
    double cx0 = x0 + (x1 - x0) * 0.5;
    double cx1 = x0 + (x1 - x0) * 0.5;
    /* Both edges share the same x samples. Keep the top edge forward
     * and the bottom edge reversed so the winding is unchanged. */
    int n = 2 * (seg + 1);
    for (int i = 0; i <= seg; i++) {
        double tt = (double)i / seg;
        double mt = 1.0 - tt;
        double bx = mt*mt*mt*x0
            + 3*mt*mt*tt*cx0
            + 3*mt*tt*tt*cx1
            + tt*tt*tt*x1;
        double top = mt*mt*mt*y0_top
            + 3*mt*mt*tt*y0_top
            + 3*mt*tt*tt*y1_top
            + tt*tt*tt*y1_top;
        double bot = mt*mt*mt*y0_bot
            + 3*mt*mt*tt*y0_bot
            + 3*mt*tt*tt*y1_bot
            + tt*tt*tt*y1_bot;
        int x = (int)(bx + 0.5);
        out[i].x = x;
        out[i].y = (int)(top + 0.5);
        out[n - 1 - i].x = x;
        out[n - 1 - i].y = (int)(bot + 0.5);
    }
    return n;
}

#define SANKEY_NODE_W    14
#define SANKEY_LABEL_GAP 6

/* Geometry of a node: its rectangle and where its label goes, to the left
 * of the first column and to the right of the others. */
static void fastchart_sankey_node_pos(const sankey_node_layout *n,
    int plot_x0, double col_x_step, double size, fastchart_box *rect,
    int *label_x, int *label_y)
{
    int nh = (int)n->height;
    if (nh < 2) nh = 2;
    rect->x0 = (int)(plot_x0 + col_x_step * n->layer);
    rect->x1 = rect->x0 + SANKEY_NODE_W;
    rect->y0 = (int)n->y0;
    rect->y1 = rect->y0 + nh;
    *label_x = n->layer == 0 ? rect->x0 - SANKEY_LABEL_GAP : rect->x1 + SANKEY_LABEL_GAP;
    *label_y = rect->y0 + nh / 2 + (int)(size * 0.4);
}

/* A label with a slant can be this much closer to its node. */
#define SANKEY_SLANT_SHIFT 4

/* How far label i moves towards its node when its slant reaches `over` pixels
 * over something on its other side: not so far that its first letters, which
 * can lean out on the left, are on a node or a label there. */
static int fastchart_sankey_label_shift(const fastchart_sankey_obj *self,
    const char *font, double size, const fastchart_box *boxes, int i, int over)
{
    if (over <= 0 || over == INT_MAX) return 0;
    int n = self->node_count, most = SANKEY_SLANT_SHIFT, left, right;
    fastchart_text_overhang(font, size, self->nodes[i].label, &left, &right);
    fastchart_box label = boxes[n + i];
    label.x0 -= most + left + 1;    /* rounded down */
    label.y0 -= 2;
    label.y1 += 2;
    for (int j = 0; j < 2 * n; j++) {
        if (j == n + i || boxes[j].x0 >= boxes[n + i].x0
            || !fastchart_boxes_overlap(&label, &boxes[j])) continue;
        int room = SANKEY_SLANT_SHIFT - (boxes[j].x1 - label.x0);
        if (room < most) most = room;
    }
    if (over < most) return over + 1;
    return most > 0 ? most : 0;
}

/* The node rectangles, then the labels without their slant. */
static fastchart_box *fastchart_sankey_boxes(const fastchart_sankey_obj *self,
    fastchart_target_t *t, const sankey_node_layout *L, const char *font,
    double size, int plot_x0, double col_x_step)
{
    int n = self->node_count;
    fastchart_box *boxes = safe_emalloc(n, 2 * sizeof(*boxes), 0);
    for (int i = 0; i < n; i++) {
        const char *text = self->nodes[i].label;
        int x, y;
        fastchart_sankey_node_pos(&L[i], plot_x0, col_x_step, size, &boxes[i], &x, &y);
        boxes[n + i] = fastchart_label_box(t, font, size, x, y, L[i].layer == 0,
            fastchart_text_width(t, font, size, text), text);
    }
    return boxes;
}

/* How many pixels the slant of label i reaches over the node or the label of
 * another, or over the title: 0 when it is clear of all, INT_MAX when more of
 * the label than its slant is on one. */
static int fastchart_sankey_slant_overlap(const fastchart_sankey_obj *self,
    const char *font, double size, const fastchart_box *boxes, int i,
    const fastchart_box *title)
{
    int n = self->node_count, worst = 0, left, right;
    fastchart_text_overhang(font, size, self->nodes[i].label, &left, &right);
    fastchart_box label = boxes[n + i];
    if (right > 0) label.x1 += ++right;    /* it's rounded down */
    for (int j = -1; j < 2 * n; j++) {
        const fastchart_box *other = j < 0 ? title : &boxes[j];
        if (j == i || j == n + i || !fastchart_boxes_overlap(&label, other)) continue;
        int over = label.x1 - other->x0;
        if (over > 2 * right) return INT_MAX;
        if (over > worst) worst = over;
    }
    return worst;
}

/* The side margins that hold the labels left of the first column and right of
 * the others, with the slant of their font or without. Returns false when that
 * is what they are now, or takes the plot below a quarter of the canvas. */
static bool fastchart_sankey_margins(const fastchart_sankey_obj *self,
    fastchart_target_t *t, const sankey_node_layout *L, int n_layers,
    const char *font, double size, int W, bool slanted, int *plot_x0, int *plot_x1)
{
    int x0 = *plot_x0;
    int slant = 0;    /* the widest part of a label past its width */
    for (int i = 0; i < self->node_count; i++) {
        if (L[i].layer != 0) continue;
        int left = 0, right;
        if (slanted) fastchart_text_overhang(font, size, self->nodes[i].label, &left, &right);
        if (left > slant) slant = left;
        int need = (left > 1 ? left + 1 : 2) + SANKEY_LABEL_GAP
            + fastchart_text_width(t, font, size, self->nodes[i].label);
        if (need > x0) x0 = need;
    }

    /* A column starts at x0 + (x1 - node width - x0) * layer / last layer. */
    double right = *plot_x1;
    for (int i = 0; i < self->node_count; i++) {
        if (L[i].layer == 0) continue;
        int over_left, over_right = 0;
        if (slanted) fastchart_text_overhang(font, size, self->nodes[i].label, &over_left, &over_right);
        if (over_right > slant) slant = over_right;
        double start = W - (over_right > 1 ? over_right + 1 : 2)
            - SANKEY_LABEL_GAP - SANKEY_NODE_W
            - fastchart_text_width(t, font, size, self->nodes[i].label);
        double limit = x0 + (start - x0) * (n_layers - 1) / L[i].layer + SANKEY_NODE_W;
        if (limit < right) right = limit;
    }
    int x1 = (int)right;
    if ((x0 == *plot_x0 && x1 == *plot_x1) || right - x0 < W / 4 - 2 * slant) return false;
    *plot_x0 = x0;
    *plot_x1 = x1;
    return true;
}

/* How far labels reach over what they shouldn't with the columns between
 * plot_x0 and plot_x1: a canvas edge in *cut, the title or the node or label
 * of another in *over. INT_MAX is more than a slant. */
static void fastchart_sankey_check_labels(const fastchart_sankey_obj *self,
    fastchart_target_t *t, const sankey_node_layout *L, int n_layers,
    const char *font, double size, int W, const fastchart_box *title,
    int plot_x0, int plot_x1, int *cut, int *over)
{
    double step = (double)(plot_x1 - plot_x0 - SANKEY_NODE_W) / (n_layers > 1 ? n_layers - 1 : 1);
    fastchart_box *boxes = fastchart_sankey_boxes(self, t, L, font, size, plot_x0, step);
    *cut = *over = 0;
    for (int i = 0; i < self->node_count; i++) {
        const fastchart_box *label = &boxes[self->node_count + i];
        int left, right;
        fastchart_text_overhang(font, size, self->nodes[i].label, &left, &right);
        if (left - label->x0 > *cut) *cut = left - label->x0;
        if (label->x1 + right - W > *cut) *cut = label->x1 + right - W;
        int reach = fastchart_boxes_overlap(title, &boxes[i]) ? INT_MAX
            : fastchart_sankey_slant_overlap(self, font, size, boxes, i, title);
        reach -= fastchart_sankey_label_shift(self, font, size, boxes, i, reach);
        if (reach > *over) *over = reach;
    }
    efree(boxes);
}

/* Widen the side margins until the labels left of the first column and
 * right of the others end inside the canvas. Leaves the plot alone when
 * that would take it below a quarter of the canvas width, or leave a label
 * on another column or on the title. The margins also hold the slant of the
 * labels, unless that puts the slant of one over one of these by as many
 * pixels as it is cut by otherwise. */
static void fastchart_sankey_fit_labels(const fastchart_sankey_obj *self,
    fastchart_target_t *t, const sankey_node_layout *L, int n_layers,
    const char *font, double size, int W, const fastchart_box *title,
    int *plot_x0, int *plot_x1)
{
    int from_x0 = *plot_x0, from_x1 = *plot_x1, cut_now, over;
    fastchart_sankey_check_labels(self, t, L, n_layers, font, size, W, title,
                                  *plot_x0, *plot_x1, &cut_now, &over);
    for (int slanted = 0; slanted < 2; slanted++) {
        int x0 = from_x0, x1 = from_x1, cut;
        if (!fastchart_sankey_margins(self, t, L, n_layers, font, size, W,
                                      slanted, &x0, &x1)) continue;
        fastchart_sankey_check_labels(self, t, L, n_layers, font, size, W, title,
                                      x0, x1, &cut, &over);
        if (over == INT_MAX || (slanted && over > 0 && over >= cut_now)) continue;
        *plot_x0 = x0;
        *plot_x1 = x1;
        cut_now = cut;
    }
}

int fastchart_sankey_render_to_target(fastchart_sankey_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    if (self->node_count <= 0 || self->link_count <= 0) {
        zend_throw_error(NULL,
            "FastChart\\SankeyChart::draw() requires both setNodes() and setLinks()");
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

    sankey_node_layout *L = ecalloc(self->node_count, sizeof(*L));
    int max_layer = 0;
    if (fastchart_sankey_compute_layers(
            self->links, self->link_count, L, self->node_count, &max_layer) != 0) {
        efree(L);
        zend_throw_error(NULL,
            "FastChart\\SankeyChart::draw() requires an acyclic flow graph");
        return -1;
    }
    for (int e = 0; e < self->link_count; e++) {
        L[self->links[e].from].out_total += self->links[e].value;
        L[self->links[e].to].in_total    += self->links[e].value;
        if (!isfinite(L[self->links[e].from].out_total) ||
            !isfinite(L[self->links[e].to].in_total)) {
            efree(L);
            zend_throw_error(NULL,
                "FastChart\\SankeyChart::draw() flow total overflow");
            return -1;
        }
    }

    /* Per-node "size" = max(in, out). Use the largest column total
     * to derive a px-per-unit ratio that fits the plot vertically. */
    double col_max = 0.0;
    int n_layers = max_layer + 1;
    double *col_totals = ecalloc(n_layers, sizeof(*col_totals));
    int    *col_counts = ecalloc(n_layers, sizeof(*col_counts));
    for (int i = 0; i < self->node_count; i++) {
        double sz = L[i].in_total > L[i].out_total
            ? L[i].in_total : L[i].out_total;
        if (!isfinite(sz)) {
            efree(L); efree(col_totals); efree(col_counts);
            zend_throw_error(NULL,
                "FastChart\\SankeyChart::draw() flow total overflow");
            return -1;
        }
        col_totals[L[i].layer] += sz;
        if (!isfinite(col_totals[L[i].layer])) {
            efree(L); efree(col_totals); efree(col_counts);
            zend_throw_error(NULL,
                "FastChart\\SankeyChart::draw() flow total overflow");
            return -1;
        }
        col_counts[L[i].layer] += 1;
        if (col_totals[L[i].layer] > col_max) col_max = col_totals[L[i].layer];
    }
    if (col_max <= 0) {
        efree(L); efree(col_totals); efree(col_counts);
        zend_throw_error(NULL,
            "FastChart\\SankeyChart::draw() has zero flow total");
        return -1;
    }

    /* Right margin sized for the rightmost column's labels; left
     * margin sized for the leftmost column's labels. Both columns
     * use the OUTER side of their node bars for text, so the inner
     * plot region stays clear of label collisions with ribbons. */
    int plot_x0 = 140, plot_x1 = W - 140;
    int plot_y0 = top_pad + 12, plot_y1 = H - 16;
    bool forced_plot = fastchart_apply_plot_rect((fastchart_obj *)self,
                              &plot_x0, &plot_y0, &plot_x1, &plot_y1);
    int node_w = SANKEY_NODE_W;
    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    double size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_LABEL, base_size);
    int avail_h = plot_y1 - plot_y0;
    int node_gap = 8;
    /* Reserve gap space for the most crowded column. */
    int max_count = 1;
    for (int c = 0; c < n_layers; c++) {
        if (col_counts[c] > max_count) max_count = col_counts[c];
    }
    if (avail_h < max_count * 2) {
        efree(L);
        efree(col_totals);
        efree(col_counts);
        return 0;
    }
    if (max_count > 1) {
        int max_gap = (avail_h - max_count * 2) / (max_count - 1);
        if (node_gap > max_gap) node_gap = max_gap;
    }
    /* Clamp the numerator to 0 instead of falling back to an absolute
     * 1.0 px/unit scale: the fallback severed the "pixel heights bounded
     * by avail_h" invariant, so a huge finite link value reached the int
     * casts below out of int range (float-cast-overflow UB). At 0 the
     * nodes degrade to their 2px minimum height instead. */
    double px_avail = avail_h - (max_count - 1) * node_gap;
    if (px_avail < 0.0) px_avail = 0.0;
    double px_per_unit = px_avail / col_max;
    bool ratio_scale = !isfinite(px_per_unit) || px_per_unit == 0.0;

    if (plot_x1 - plot_x0 < node_w) {
        efree(L);
        efree(col_totals);
        efree(col_counts);
        return 0;
    }
    /* Visit nodes in input order and track the next top in each column.
     * Retry only if a minimum-height node pushed a column out of bounds. */
    for (int pass = 0; pass < 2; pass++) {
        bool overflow = false;
        for (int c = 0; c < n_layers; c++) col_totals[c] = plot_y0;
        for (int i = 0; i < self->node_count; i++) {
            int layer = L[i].layer;
            double y = col_totals[layer];
            double sz = L[i].in_total > L[i].out_total
                ? L[i].in_total : L[i].out_total;
            double h = ratio_scale
                ? (sz / col_max) * px_avail
                : sz * px_per_unit;
            if (!isfinite(h)) {
                efree(L); efree(col_totals); efree(col_counts);
                zend_throw_error(NULL,
                    "FastChart\\SankeyChart::draw() flow total overflow");
                return -1;
            }
            if (h < 2) h = 2;
            L[i].y0 = y;
            L[i].height = h;
            L[i].in_cursor = y;
            L[i].out_cursor = y;
            col_totals[layer] = y + (h + node_gap);
            /* Ignore rounding of a column that exactly fits in pixels. */
            if (y + h > plot_y1 + 1e-9) overflow = true;
        }
        if (!overflow || pass != 0) break;

        px_avail = fastchart_sankey_fit_height(
            L, self->node_count, col_totals, col_counts, n_layers,
            col_max, px_avail, avail_h, node_gap);
        ratio_scale = true;
    }

    /* Horizontal spacing of the node columns. */
    fastchart_box title = { 0, 0, 0, 0 };
    if (font && !forced_plot) {
        title = fastchart_title_box(t, title_font, title_size,
            title_h, W, title_h > 0 ? ZSTR_VAL(self->title) : NULL);
        fastchart_sankey_fit_labels(self, t, L, n_layers, font, size, W, &title,
                                    &plot_x0, &plot_x1);
    }
    double col_x_step = (double)(plot_x1 - plot_x0 - node_w)
        / (n_layers > 1 ? n_layers - 1 : 1);

    /* Ribbons (drawn first, behind node rects). Color tinted from
     * source node's color or palette[from%N]. */
    fastchart_point_t ribbon_pts[64];
    for (int e = 0; e < self->link_count; e++) {
        const fastchart_sankey_link *lk = &self->links[e];
        sankey_node_layout *src = &L[lk->from];
        sankey_node_layout *dst = &L[lk->to];
        double h = ratio_scale
            ? (lk->value / col_max) * px_avail
            : lk->value * px_per_unit;
        if (!isfinite(h)) {
            efree(L); efree(col_totals); efree(col_counts);
            zend_throw_error(NULL,
                "FastChart\\SankeyChart::draw() flow total overflow");
            return -1;
        }
        double sx = plot_x0 + col_x_step * src->layer + node_w;
        double dx = plot_x0 + col_x_step * dst->layer;
        double s_top = src->out_cursor;
        double s_bot = src->out_cursor + h;
        double d_top = dst->in_cursor;
        double d_bot = dst->in_cursor + h;
        src->out_cursor += h;
        dst->in_cursor  += h;
        int npts = fastchart_sankey_ribbon_polygon(
            sx, s_top, s_bot, dx, d_top, d_bot,
            ribbon_pts, (int)(sizeof(ribbon_pts) / sizeof(ribbon_pts[0])));
        int color;
        if (self->nodes[lk->from].color_rgb >= 0) {
            color = fastchart_target_color_rgb(t, self->nodes[lk->from].color_rgb);
        } else {
            color = pal.series[lk->from % FASTCHART_PALETTE_SERIES_N];
        }
        if (npts >= 4) {
            fastchart_target_polygon(t, ribbon_pts, npts, color, 1, 0);
        }
    }

    /* Node rects + labels. */
    fastchart_box *boxes = font && !forced_plot
        ? fastchart_sankey_boxes(self, t, L, font, size, plot_x0, col_x_step) : NULL;
    for (int i = 0; i < self->node_count; i++) {
        int color = self->nodes[i].color_rgb >= 0
            ? fastchart_target_color_rgb(t, self->nodes[i].color_rgb)
            : pal.series[i % FASTCHART_PALETTE_SERIES_N];
        fastchart_box rect;
        int label_x, label_y;
        fastchart_sankey_node_pos(&L[i], plot_x0, col_x_step, size,
                                  &rect, &label_x, &label_y);
        int nh = rect.y1 - rect.y0;
        fastchart_target_rect(t, rect.x0, rect.y0, node_w, nh, color, 1, 0);
        fastchart_target_rect(t, rect.x0, rect.y0, node_w, nh, pal.border, 0, 1);
        if (font && self->nodes[i].label) {
            /* Leftmost column (layer 0): label to the LEFT of the
             * node, right-aligned. All other columns including the
             * rightmost: label to the RIGHT of the node, left-
             * aligned. Putting every interior label on the right
             * side keeps the visual flow direction consistent
             * (left-to-right) and avoids label/ribbon collisions
             * since the OUTER side of leftmost / rightmost columns
             * has no ribbons. */
            if (boxes && L[i].layer > 0) {
                /* Off the next node, if only its slant is on it. */
                int over = fastchart_sankey_slant_overlap(self, font, size, boxes, i, &title);
                label_x -= fastchart_sankey_label_shift(self, font, size, boxes, i, over);
            }
            fastchart_text_draw(t, font, size, pal.text, label_x, label_y,
                                L[i].layer == 0 ? FASTCHART_ALIGN_RIGHT : FASTCHART_ALIGN_LEFT,
                                self->nodes[i].label, NULL, 0);
        }
    }
    if (boxes) efree(boxes);

    if (self->title && ZSTR_LEN(self->title) > 0 && title_font && title_h > 0) {
        int title_color = self->title_color >= 0
            ? fastchart_target_color_rgb(t, (int)self->title_color)
            : pal.text;
        fastchart_text_draw(t, title_font, title_size, title_color,
                            W / 2, 12 + title_h, FASTCHART_ALIGN_CENTER,
                            ZSTR_VAL(self->title), NULL, 0);
    }

    efree(L);
    efree(col_totals);
    efree(col_counts);
    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
