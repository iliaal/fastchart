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

/* A node's label: its box without its slant, drawn at (0, 0), and how far its
 * letters reach past that on each side. */
typedef struct {
    fastchart_box box;
    double left, right;
} sankey_label;

static sankey_label *fastchart_sankey_measure_labels(const fastchart_sankey_obj *self,
    fastchart_target_t *t, const sankey_node_layout *L, const char *font, double size)
{
    sankey_label *labels = safe_emalloc(self->node_count, sizeof(*labels), 0);
    for (int i = 0; i < self->node_count; i++) {
        const char *text = self->nodes[i].label;
        int w = fastchart_text_width(t, font, size, text);
        labels[i].box = fastchart_label_box(t, font, size, 0, 0, L[i].layer == 0, w, text);
        fastchart_text_overhang(font, size, text, L[i].layer == 0, w,
                                &labels[i].left, &labels[i].right);
    }
    return labels;
}

/* The node rectangles, then the labels without their slant. */
static fastchart_box *fastchart_sankey_boxes(const fastchart_sankey_obj *self,
    const sankey_node_layout *L, const sankey_label *labels, double size,
    int plot_x0, double col_x_step)
{
    int n = self->node_count;
    fastchart_box *boxes = safe_emalloc(n, 2 * sizeof(*boxes), 0);
    for (int i = 0; i < n; i++) {
        int x, y;
        fastchart_sankey_node_pos(&L[i], plot_x0, col_x_step, size, &boxes[i], &x, &y);
        fastchart_box box = labels[i].box;
        boxes[n + i] = (fastchart_box){ x + box.x0, y + box.y0, x + box.x1, y + box.y1 };
    }
    return boxes;
}

/* How many pixels the slant of label i reaches over the node or the label of
 * another, or over the title: 0 when it is clear of all, INFINITY when more of
 * the label than its slant is on one. */
static double fastchart_sankey_slant_overlap(const sankey_label *labels, int n,
    const fastchart_box *boxes, int i, const fastchart_box *title)
{
    double worst = 0, right = labels[i].right;
    const fastchart_box *label = &boxes[n + i];
    fastchart_box reach = *label;
    if (right > 0) reach.x1 += (int)ceil(right);
    for (int j = -1; j < 2 * n; j++) {
        const fastchart_box *other = j < 0 ? title : &boxes[j];
        if (j == i || j == n + i || !fastchart_boxes_overlap(&reach, other)) continue;
        if (fastchart_boxes_overlap(label, other)) return INFINITY;
        worst = fmax(worst, label->x1 + right - other->x0);
    }
    return worst;
}

/* How far label i moves towards its node when its slant reaches `over` pixels
 * over something on its other side: not so far that its first letters, which
 * can lean out on the left, are on a node or a label there. */
static int fastchart_sankey_label_shift(const sankey_label *labels, int n,
    const fastchart_box *boxes, int i, double over)
{
    const fastchart_box *label = &boxes[n + i];
    if (over <= 0 || isinf(over) || label->x0 < boxes[i].x0) return 0;
    int most = SANKEY_SLANT_SHIFT;
    int start = label->x0 - (labels[i].left > 0 ? (int)ceil(labels[i].left) : 0);
    fastchart_box moved = { start - most, label->y0 - 2, label->x1, label->y1 + 2 };
    for (int j = 0; j < 2 * n; j++) {
        if (j == n + i || boxes[j].x0 >= label->x0
            || !fastchart_boxes_overlap(&moved, &boxes[j])) continue;
        if (start - boxes[j].x1 < most) most = start - boxes[j].x1;
    }
    int need = (int)ceil(over);
    if (need > most) need = most;
    return need > 0 ? need : 0;
}

/* The side margins that hold the labels left of the first column and right of
 * the others, with the slant of their font or without. Returns false when that
 * is what they are now, or takes the plot below a quarter of the canvas. */
static bool fastchart_sankey_margins(const fastchart_sankey_obj *self,
    const sankey_node_layout *L, int n_layers, const sankey_label *labels,
    int W, bool slanted, int *plot_x0, int *plot_x1)
{
    int x0 = *plot_x0;
    double slant = 0;    /* the widest part of a label past its width */
    for (int i = 0; i < self->node_count; i++) {
        if (L[i].layer != 0) continue;
        int w = labels[i].box.x1 - labels[i].box.x0;
        double left = slanted ? labels[i].left : 0;
        slant = fmax(slant, left);
        int need = (int)ceil(fmax(left + 1, 2)) + SANKEY_LABEL_GAP + w;
        if (need > x0) x0 = need;
    }

    /* A column starts at x0 + (x1 - node width - x0) * layer / last layer. */
    double x1 = *plot_x1;
    for (int i = 0; i < self->node_count; i++) {
        if (L[i].layer == 0) continue;
        int w = labels[i].box.x1 - labels[i].box.x0;
        double right = slanted ? labels[i].right : 0;
        slant = fmax(slant, right);
        double start = W - ceil(fmax(right + 1, 2)) - SANKEY_LABEL_GAP - SANKEY_NODE_W - w;
        double limit = x0 + (start - x0) * (n_layers - 1) / L[i].layer + SANKEY_NODE_W;
        if (limit < x1) x1 = limit;
    }
    if ((x0 == *plot_x0 && (int)x1 == *plot_x1) || x1 - x0 < W / 4 - 2 * slant) return false;
    *plot_x0 = x0;
    *plot_x1 = (int)x1;
    return true;
}

/* How far labels reach over what they shouldn't with the columns between
 * plot_x0 and plot_x1: a canvas edge in *cut, the title or the node or label
 * of another in *over, which is INFINITY for more than a slant. */
static void fastchart_sankey_check_labels(const fastchart_sankey_obj *self,
    const sankey_node_layout *L, int n_layers, const sankey_label *labels,
    double size, int W, const fastchart_box *title,
    int plot_x0, int plot_x1, double *cut, double *over)
{
    double step = (double)(plot_x1 - plot_x0 - SANKEY_NODE_W) / (n_layers > 1 ? n_layers - 1 : 1);
    fastchart_box *boxes = fastchart_sankey_boxes(self, L, labels, size, plot_x0, step);
    *cut = *over = 0;
    int n = self->node_count;
    for (int i = 0; i < n; i++) {
        const fastchart_box *label = &boxes[n + i];
        *cut = fmax(*cut, fmax(labels[i].left - label->x0, label->x1 + labels[i].right - W));
        double reach = fastchart_boxes_overlap(title, &boxes[i]) ? INFINITY
            : fastchart_sankey_slant_overlap(labels, n, boxes, i, title);
        reach -= fastchart_sankey_label_shift(labels, n, boxes, i, reach);
        *over = fmax(*over, reach);
    }
    efree(boxes);
}

/* Widen the side margins until the labels left of the first column and
 * right of the others end inside the canvas. Leaves the plot alone when
 * that would take it below a quarter of the canvas width, or leave a label
 * on another column or on the title. Where the slant of a label is still cut
 * or on one of these then, the margins hold it too, if that leaves none there. */
static void fastchart_sankey_fit_labels(const fastchart_sankey_obj *self,
    const sankey_node_layout *L, int n_layers, const sankey_label *labels,
    double size, int W, const fastchart_box *title,
    int *plot_x0, int *plot_x1)
{
    int from_x0 = *plot_x0, from_x1 = *plot_x1;
    double cut, over;
    for (int slanted = 0; slanted < 2; slanted++) {
        int x0 = from_x0, x1 = from_x1;
        if (fastchart_sankey_margins(self, L, n_layers, labels, W, slanted, &x0, &x1)) {
            fastchart_sankey_check_labels(self, L, n_layers, labels, size, W,
                                          title, x0, x1, &cut, &over);
            if (slanted ? over <= 0 : !isinf(over)) {
                *plot_x0 = x0;
                *plot_x1 = x1;
            }
        }
        if (slanted) return;
        fastchart_sankey_check_labels(self, L, n_layers, labels, size, W, title,
                                      *plot_x0, *plot_x1, &cut, &over);
        if (cut <= 0 && over <= 0) return;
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
    sankey_label *labels = NULL;
    if (font && !forced_plot) {
        title = fastchart_title_box(t, title_font, title_size,
            title_h, W, title_h > 0 ? ZSTR_VAL(self->title) : NULL);
        labels = fastchart_sankey_measure_labels(self, t, L, font, size);
        fastchart_sankey_fit_labels(self, L, n_layers, labels, size, W, &title,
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
            if (labels) efree(labels);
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
    fastchart_box *boxes = labels
        ? fastchart_sankey_boxes(self, L, labels, size, plot_x0, col_x_step) : NULL;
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
                double over = fastchart_sankey_slant_overlap(labels, self->node_count, boxes, i, &title);
                label_x -= fastchart_sankey_label_shift(labels, self->node_count, boxes, i, over);
            }
            fastchart_text_draw(t, font, size, pal.text, label_x, label_y,
                                L[i].layer == 0 ? FASTCHART_ALIGN_RIGHT : FASTCHART_ALIGN_LEFT,
                                self->nodes[i].label, NULL, 0);
        }
    }
    if (boxes) efree(boxes);
    if (labels) efree(labels);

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
