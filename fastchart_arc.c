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

#include "php.h"
#include "Zend/zend_exceptions.h"

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_axis.h"
#include "fastchart_text.h"

/* A node's label as it is drawn: on one line where its lines don't fit between
 * the nodes. */
typedef struct {
    const char *text;
    char *joined;
    double *offsets;
    int more;        /* how far the last line is right of and below the first */
    int shift;       /* how far right of its node it goes to fit between others */
    int w, h;
} arc_label;

static void arc_free_label(arc_label *label)
{
    if (label->joined) efree(label->joined);
    if (label->offsets) efree(label->offsets);
    memset(label, 0, sizeof(*label));
}

/* `fit` is that of the label before, and becomes this one's. */
static void arc_fit_label(fastchart_target_t *t, const char *font, double size,
                          const char *text, const char *next, bool down,
                          double before, double after, int longest,
                          fastchart_label_fit *fit, arc_label *label)
{
    arc_free_label(label);
    label->text = text;
    fastchart_note_line_breaks(t, text);
    fastchart_label_lines lines = t->label_layout.lines;
    int extra = lines == FASTCHART_LINES_AFTER ? 0
        : fastchart_later_lines_height(t, font, size, text);
    fit->span = extra;
    fit->join = lines == FASTCHART_LINES_JOINED;
    if (lines != FASTCHART_LINES_AFTER) {
        fastchart_fit_label(45, font, size, text, extra, longest, down ? 1 : 0,
                            before, after, next, fit);
    }
    if (fit->line) {
        label->text = label->joined = fit->line;
        extra = 0;
    }
    if (fit->offsets) {
        label->offsets = fit->offsets;
        int n = 1;
        for (const char *p = text; (p = strchr(p, '\n')) != NULL; p++) n++;
        for (int i = n - 1; i >= 0; i--) label->offsets[i] -= label->offsets[0];
    }
    label->more = (int)(0.707 * fit->span);
    label->shift = (int)lround(fit->shift / 0.7071);
    if (fastchart_text_measure(t, font, size, label->text, &label->w, &label->h, NULL, 0) != 0) {
        label->text = NULL;
    }
    label->h += (int)fit->span - extra;
}

/* How far left of its node, at x, a label below it can go on the canvas. */
static int arc_room_left(const char *font, double size, const arc_label *label, double x)
{
    double room = x;
    const char *text = label->text;
    for (int i = 0; text && *text; i++) {
        size_t len = strcspn(text, "\n");
        fastchart_ink ink = fastchart_text_ink(font, size, text, len);
        double down = label->offsets ? label->offsets[i] : 0;
        room = fmin(room, x - (ink.width + ink.above - down) * 0.7072 - 1);
        text += len;
        if (*text) text++;
    }
    return room > 0 ? (int)room : 0;
}

/* How far a label with several lines above its node at x goes up and right to
 * start inside the canvas. Its last line starts at the node. */
static int arc_label_slide(fastchart_target_t *t, const char *font, double size,
                           const arc_label *label, int x)
{
    int start = x - label->more - (int)(0.707 * fastchart_text_line_height(t, font, size));
    return label->more > 0 && start < 2 ? 2 - start : 0;
}

/* How far left of its node, at x, a label with several lines below it starts so
 * that the last one is inside the right edge. */
static int arc_held_back(fastchart_target_t *t, const char *font, double size,
                         const char *text, double x, int W)
{
    int extra = text ? fastchart_extra_lines_height(t, font, size, text) : 0;
    if (extra == 0) return 0;
    int edge = W - 1 - (int)(0.707 * extra) - fastchart_text_line_height(t, font, size) / 4;
    return x > edge ? (int)x - edge : 0;
}

static int arc_node_radius(double incident, double max_incident)
{
    int r = (int)(3.0 + (incident / max_incident) * 6.0);
    return r < 3 ? 3 : r;
}

/* How far from its node's center a label starts. Joined ones all start as far
 * as those of the largest nodes, so that they are equally far apart. */
static int arc_label_radius(const fastchart_target_t *t, double incident, double max_incident)
{
    return arc_node_radius(t->label_layout.lines == FASTCHART_LINES_JOINED ? max_incident : incident,
                           max_incident);
}

/* Arc diagram: nodes sit on a single baseline, each link is drawn as a
 * semicircular (elliptical for long spans) open arc connecting its two
 * endpoints. Link arcs bulge to one side of the baseline per the
 * orientation setting; node markers and labels sit on the opposite
 * side so they never collide with the ribbons. */

int fastchart_arc_render_to_target(fastchart_arc_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    if (self->node_count <= 0 || self->link_count <= 0) {
        zend_throw_error(NULL,
            "FastChart\\ArcDiagram::draw() requires both setNodes() and setLinks()");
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

    /* Per-node incident flow drives marker size; per-link value drives
     * arc stroke width. */
    double *incident = ecalloc(self->node_count, sizeof(*incident));
    double max_incident = 0.0, max_val = 0.0;
    for (int e = 0; e < self->link_count; e++) {
        const fastchart_graph_link *lk = &self->links[e];
        incident[lk->from] += lk->value;
        incident[lk->to]   += lk->value;
        if (lk->value > max_val) max_val = lk->value;
    }
    for (int i = 0; i < self->node_count; i++) {
        if (incident[i] > max_incident) max_incident = incident[i];
    }
    if (max_val <= 0.0) max_val = 1.0;
    if (max_incident <= 0.0) max_incident = 1.0;

    int side_pad = 40;
    int label_band = (int)(base_size * 3.0);
    int plot_x0 = side_pad, plot_x1 = W - side_pad;
    int plot_y0 = top_pad + 8, plot_y1 = H - 12;
    fastchart_apply_plot_rect((fastchart_obj *)self,
                              &plot_x0, &plot_y0, &plot_x1, &plot_y1);
    if (plot_x1 <= plot_x0) { efree(incident); return 0; }

    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    double size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_LABEL, base_size);
    size *= 1 - t->label_layout.smaller;
    arc_label *labels = ecalloc(self->node_count, sizeof(*labels));
    bool lines = false;
    for (int i = 0; i < self->node_count; i++) {
        lines = lines || (self->nodes[i].label && strchr(self->nodes[i].label, '\n')
                          && !t->label_layout.no_room);
    }
    /* Less width for the plot puts the labels closer together. */
    int least_x1 = 0;
    for (int pass = 0, old_x1 = 0; font && pass < (lines ? 4 : 1) && plot_x1 != old_x1; pass++) {
        double gap = self->node_count > 1
            ? (double)(plot_x1 - plot_x0) / (self->node_count - 1) : 0;
        bool down = self->orientation == FASTCHART_ARC_ORIENT_DOWN;
        fastchart_label_fit fit = {0};
        double before = 0;
        double base = self->orientation == FASTCHART_ARC_ORIENT_SPLIT
            ? (plot_y0 + plot_y1) / 2.0 : plot_y1 - label_band;
        for (int i = 0; i < self->node_count; i++) {
            const char *text = self->nodes[i].label;
            const char *next = i + 1 < self->node_count ? self->nodes[i + 1].label : NULL;
            int r = arc_label_radius(t, incident[i], max_incident);
            double cx = plot_x0 + gap * i, after = 0;
            if (next) {
                /* A larger node pushes its label along the baseline, and the
                 * right edge holds one back. */
                int pushed = arc_label_radius(t, incident[i + 1], max_incident) - r;
                after = gap + (down ? -pushed : pushed);
                if (!down) {
                    after += arc_held_back(t, font, size, text, cx, W)
                        - arc_held_back(t, font, size, next, cx + gap, W);
                }
                if (after < 1) after = 1;
            }
            if (text) {
                /* How long it can be on one line. */
                double longest = down
                    ? fmin(W - 4 - plot_x0 - ((plot_x1 - plot_x0) / 2.0) * i / self->node_count,
                           (plot_y1 - plot_y0) * 7 / 8)
                    : fmin(cx, H - base - r - size * 0.6);
                longest = longest / 0.7072 - fastchart_text_line_height(t, font, size);
                arc_fit_label(t, font, size, text, next, down, before, after,
                              (int)longest, &fit, &labels[i]);
                if (!down && before == 0 && labels[i].shift < 0) {
                    int room = arc_room_left(font, size, &labels[i], cx);
                    if (labels[i].shift < -room) labels[i].shift = -room;
                }
            }
            before = text ? after : 0;
        }
        if (self->orientation != FASTCHART_ARC_ORIENT_DOWN) break;
        /* These labels rise at 45 degrees from their nodes: make room above
         * and to the right, giving up at most half of the plot, or seven eighths
         * of its height for labels with several lines. */
        int min_x1 = pass == 0 ? (plot_x0 + plot_x1) / 2 : least_x1;
        least_x1 = min_x1;
        old_x1 = plot_x1;
        for (int i = 1; i < self->node_count; i++) {
            if (!labels[i].text) continue;
            double x1 = plot_x0 + (W - 4 - labels[i].shift - labels[i].w * 0.7072 - plot_x0)
                * (self->node_count - 1) / i;
            if (x1 < plot_x1) plot_x1 = x1 > min_x1 ? (int)x1 : min_x1;
        }
        for (int i = 0; i < self->node_count; i++) {
            if (!labels[i].text) continue;
            double cx = self->node_count > 1
                ? plot_x0 + (double)(plot_x1 - plot_x0) * i / (self->node_count - 1)
                : (plot_x0 + plot_x1) / 2.0;
            int rise = 9 + (int)(size * 0.2) + (int)((labels[i].w + labels[i].h) * 0.7072) + 1
                + arc_label_slide(t, font, size, &labels[i], (int)cx);
            int most = lines && strchr(self->nodes[i].label, '\n')
                ? (plot_y1 - plot_y0) * 7 / 8 : (plot_y1 - plot_y0) / 2;
            if (rise > most) rise = most;
            if (rise > label_band) label_band = rise;
        }
    }

    double base_y;
    int arc_h_up, arc_h_dn;
    switch (self->orientation) {
        case FASTCHART_ARC_ORIENT_DOWN:
            base_y = plot_y0 + label_band;
            arc_h_up = 0;
            arc_h_dn = (int)(plot_y1 - base_y);
            break;
        case FASTCHART_ARC_ORIENT_SPLIT: {
            base_y = (plot_y0 + plot_y1) / 2.0;
            int up = (int)(base_y - plot_y0);
            int dn = (int)(plot_y1 - base_y) - label_band;
            arc_h_up = up;
            arc_h_dn = dn > 4 ? dn : 4;
            break;
        }
        case FASTCHART_ARC_ORIENT_UP:
        default:
            base_y = plot_y1 - label_band;
            arc_h_up = (int)(base_y - plot_y0);
            arc_h_dn = 0;
            break;
    }
    if (arc_h_up < 0) arc_h_up = 0;
    if (arc_h_dn < 0) arc_h_dn = 0;

    double step = self->node_count > 1
        ? (double)(plot_x1 - plot_x0) / (self->node_count - 1)
        : 0.0;
    double *node_x = ecalloc(self->node_count, sizeof(*node_x));
    for (int i = 0; i < self->node_count; i++) {
        node_x[i] = self->node_count > 1
            ? plot_x0 + step * i
            : (plot_x0 + plot_x1) / 2.0;
    }

    /* Link arcs (drawn first, behind the node markers). */
    for (int e = 0; e < self->link_count; e++) {
        const fastchart_graph_link *lk = &self->links[e];
        double xa = node_x[lk->from], xb = node_x[lk->to];
        double cx = (xa + xb) / 2.0;
        double rx = fabs(xb - xa) / 2.0;
        if (rx < 1.0) rx = 1.0;

        int up;   /* arc bulges upward? */
        if (self->orientation == FASTCHART_ARC_ORIENT_DOWN) {
            up = 0;
        } else if (self->orientation == FASTCHART_ARC_ORIENT_SPLIT) {
            up = lk->to > lk->from;
        } else {
            up = 1;
        }
        int arc_h = up ? arc_h_up : arc_h_dn;
        double ry = rx < arc_h ? rx : arc_h;
        if (ry < 2.0) ry = 2.0;

        int color = self->nodes[lk->from].color_rgb >= 0
            ? fastchart_target_color_rgb(t, self->nodes[lk->from].color_rgb)
            : pal.series[lk->from % FASTCHART_PALETTE_SERIES_N];
        int thickness = (int)(1.0 + (lk->value / max_val) * 5.0);
        if (thickness < 1) thickness = 1;

        /* 0deg = east, increasing clockwise (screen y down). Top half
         * = 180->360 (through north); bottom half = 0->180. */
        double start_deg = up ? 180.0 : 0.0;
        double end_deg   = up ? 360.0 : 180.0;
        fastchart_target_arc(t, (int)cx, (int)base_y, (int)rx, (int)ry,
                             start_deg, end_deg, color, 0, thickness);
    }

    int labels_below = (self->orientation != FASTCHART_ARC_ORIENT_DOWN);
    for (int i = 0; i < self->node_count; i++) {
        int color = self->nodes[i].color_rgb >= 0
            ? fastchart_target_color_rgb(t, self->nodes[i].color_rgb)
            : pal.series[i % FASTCHART_PALETTE_SERIES_N];
        int r = arc_node_radius(incident[i], max_incident);
        int cx = (int)node_x[i];
        int cy = (int)base_y;
        fastchart_target_ellipse(t, cx, cy, r, r, color, 1, 0);
        fastchart_text_keep_clear(t, cx - r * 0.7, cy - r * 0.7, cx + r * 0.7, cy + r * 0.7);
        fastchart_target_ellipse(t, cx, cy, r, r, pal.border, 0, 1);

        if (labels[i].text) {
            r = arc_label_radius(t, incident[i], max_incident);
            int ly = labels_below
                ? cy + r + (int)(size * 0.6)
                : cy - r - (int)(size * 0.2);
            /* Later lines run down and to the right. Keep them off the node
             * above a label and inside the right edge below one. */
            int more = labels[i].more;
            cx += labels[i].shift;
            if (labels_below) {
                int reach = more + fastchart_text_line_height(t, font, size) / 4;
                if (more > 0 && cx > W - 1 - reach) cx = W - 1 - reach;
            } else if (more > 0) {
                int slide = arc_label_slide(t, font, size, &labels[i], cx);
                int room = ly - (int)((labels[i].w + labels[i].h) * 0.7072) - top_pad;
                if (slide > room) slide = room > 0 ? room : 0;
                cx += slide - more;
                ly -= slide + more;
            }
            fastchart_text_draw_lines(t, font, size, pal.text, cx, ly,
                                      labels_below ? FASTCHART_ALIGN_RIGHT
                                                   : FASTCHART_ALIGN_LEFT,
                                      45.0, labels[i].text, labels[i].offsets, NULL, 0);
        }
    }

    if (self->title && ZSTR_LEN(self->title) > 0 && title_font && title_h > 0) {
        int title_color = self->title_color >= 0
            ? fastchart_target_color_rgb(t, (int)self->title_color)
            : pal.text;
        fastchart_text_draw(t, title_font, title_size, title_color,
                            W / 2, 12 + title_h, FASTCHART_ALIGN_CENTER,
                            ZSTR_VAL(self->title), NULL, 0);
    }

    for (int i = 0; i < self->node_count; i++) arc_free_label(&labels[i]);
    efree(labels);
    efree(incident);
    efree(node_x);
    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
