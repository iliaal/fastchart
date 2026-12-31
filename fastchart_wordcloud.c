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
#include "fastchart_text.h"

/* Word cloud: each word's font size scales with its weight; words are
 * placed largest-first along an Archimedean spiral from the centre,
 * skipping any position whose bounding box collides with an already-
 * placed word. Placement is deterministic (sorted input + fixed spiral).
 * Orientation is horizontal by default. In ORIENT_MIXED, the renderer
 * rotates a deterministic subset of words and swaps each rotated word's
 * collision bounding box to match its glyphs. */

typedef struct { double x0, y0, x1, y1; } wc_box;

/* Spiral steps one word may try, and therefore the highest index the
 * shared spiral cache can be asked for. The placement loop bound and the
 * cache's growth clamp must be the same number: raising only the loop
 * bound would let spiral[s] run one element past the allocation on the
 * step after the clamp pins capacity. */
#define WC_SPIRAL_MAX_STEPS 60000

typedef struct {
	double dx;
	double dy;
} wc_spiral_point;

/* What the glyphs of a word cover around the middle of its first baseline. */
static fastchart_ink word_ink(fastchart_target_t *t, const char *font,
                              double size, const char *text)
{
    fastchart_ink all = { 0, 0, 0, 0, 0 };
    double step = 0;
    if (strchr(text, '\n')) {
        /* The height of one more line. */
        step = fastchart_extra_lines_height(t, font, size, "M\nM");
    }
    bool any = false;
    int k = 0;
    for (const char *line = text; ; k++) {
        size_t len = strcspn(line, "\n");
        fastchart_ink ink = fastchart_text_ink(font, size, line, len);
        if (ink.right > ink.left) {
            double left = ink.left - ink.width / 2, right = ink.right - ink.width / 2;
            double above = ink.above - k * step, below = ink.below + k * step;
            if (!any || left < all.left) all.left = left;
            if (!any || right > all.right) all.right = right;
            if (!any || above > all.above) all.above = above;
            if (!any || below > all.below) all.below = below;
            any = true;
        }
        if (!line[len]) break;
        line += len + 1;
    }
    return all;
}

int fastchart_wordcloud_render_to_target(fastchart_wordcloud_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    if (self->word_count <= 0) {
        zend_throw_error(NULL,
            "FastChart\\WordCloud::draw() requires setWords()");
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

    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    if (!font) return 0;   /* no font => nothing measurable to place */

    int n = self->word_count;
    int *order = ecalloc(n, sizeof(int));
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = 1; i < n; i++) {
        int key = order[i], j = i - 1;
        while (j >= 0 && self->words[order[j]].weight < self->words[key].weight) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = key;
    }

    double wmin = self->words[0].weight, wmax = self->words[0].weight;
    for (int i = 1; i < n; i++) {
        if (self->words[i].weight < wmin) wmin = self->words[i].weight;
        if (self->words[i].weight > wmax) wmax = self->words[i].weight;
    }
    double max_font = (W < H ? W : H) / 8.0;
    if (max_font < base_size) max_font = base_size;
    if (max_font > 96.0) max_font = 96.0;
    double min_font = max_font / 4.0;
    if (min_font < 8.0) min_font = 8.0;

    int plot_x0 = 8, plot_x1 = W - 8;
    int plot_y0 = top_pad + 6, plot_y1 = H - 8;
    fastchart_apply_plot_rect((fastchart_obj *)self,
                              &plot_x0, &plot_y0, &plot_x1, &plot_y1);
    double cx = (plot_x0 + plot_x1) / 2.0;
    double cy = (plot_y0 + plot_y1) / 2.0;

    wc_box *placed = ecalloc(n, sizeof(*placed));
    int placed_n = 0;
    long spiral_budget = 2000000L;
	wc_spiral_point *spiral = NULL;
	unsigned char *blocked = NULL;
	int spiral_n = 0;
	int spiral_cap = 0;

    /* Uniform bucket grid over the canvas: collision candidates come
     * from the cells a box overlaps instead of the whole placed list,
     * which goes quadratic as the canvas saturates.
     * Decisions are EXACTLY the full scan's: boxes are inserted
     * inflated by the 1px collision margin, so any pair that could
     * satisfy the margin test shares a cell, and the final test below
     * is the same AABB comparison. */
    enum { WC_CELL = 32 };
    int grid_w = W / WC_CELL + 2;
    int grid_h = H / WC_CELL + 2;
    int *cell_head = emalloc((size_t)grid_w * grid_h * sizeof(int));
    memset(cell_head, 0xFF, (size_t)grid_w * grid_h * sizeof(int)); /* -1 */
    int node_cap = 256, node_n = 0;
    int *node_box  = emalloc((size_t)node_cap * sizeof(int));
    int *node_next = emalloc((size_t)node_cap * sizeof(int));
    /* Boxes of words whose whole spiral walk failed. Every spiral step
     * puts all words' boxes on the same centre, and placed boxes and
     * blocked steps only accumulate, so a word whose box is at least as
     * wide and as tall as a failed one fails at every step too. */
    double *fail_w = emalloc((size_t)n * sizeof(double));
    double *fail_h = emalloc((size_t)n * sizeof(double));
    int fail_n = 0;

    /* With a line break in any word, words are placed by what their glyphs
     * cover. */
    bool by_ink = false;
    for (int i = 0; i < n && !by_ink; i++) {
        by_ink = self->words[i].text && strchr(self->words[i].text, '\n');
    }

    for (int oi = 0; oi < n; oi++) {
        int wi = order[oi];
        const char *text = self->words[wi].text;
        if (!text || !*text) continue;

        double fs;
        if (wmax - wmin < 1e-9) fs = (min_font + max_font) / 2.0;
        else fs = min_font + (self->words[wi].weight - wmin) / (wmax - wmin)
                  * (max_font - min_font);

        int tw = 0, th = 0;
        if (fastchart_text_measure(t, font, fs, text, &tw, &th, NULL, 0) != 0) continue;
        if (tw <= 0 || th <= 0) continue;

        /* In MIXED mode, rotate ~1/3 of words 90 degrees, picked
         * deterministically by stable index. The collision box and the
         * bounds check use the rotated extent (width/height swapped). */
        int vertical = (self->orientation == FASTCHART_WC_ORIENT_MIXED) && (wi % 3 == 1);
        double box_w = vertical ? th : tw;
        double box_h = vertical ? tw : th;
        fastchart_ink ink = { 0, 0, 0, 0, 0 };
        if (by_ink) {
            ink = word_ink(t, font, fs, text);
            double ink_w = ink.right - ink.left, ink_h = ink.above + ink.below;
            if (ink_w <= 0 || ink_h <= 0) continue;
            box_w = vertical ? ink_h : ink_w;
            box_h = vertical ? ink_w : ink_h;
        }
        /* An impossible fit must not consume the shared search budget:
         * smaller words later in the list may still fit. */
        if (box_w > plot_x1 - plot_x0 || box_h > plot_y1 - plot_y0) continue;
        double hw = box_w / 2.0, hh = box_h / 2.0;

        int dominated = 0;
        for (int f = 0; f < fail_n; f++) {
            if (box_w >= fail_w[f] && box_h >= fail_h[f]) {
                dominated = 1;
                break;
            }
        }

        double bx = cx, by = cy;
        int ok = 0;
        /* A step is in bounds only if |dx| <= ax and |dy| <= ay, so only
         * while the spiral radius 1.5*sqrt(s) <= hypot(ax, ay). From s_far
         * on (2px of slack for rounding) every step fails the bounds test,
         * so the steps this word has left are charged to the budget in one
         * subtraction instead of being walked. ax, ay >= 0 (impossible fits
         * were skipped above) and plot coordinates are <= 65535, so s_far
         * stays below 1e9 and fits a 32-bit long. */
        double ax = (plot_x1 - plot_x0) / 2.0 - hw;
        double ay = (plot_y1 - plot_y0) / 2.0 - hh;
        double reach = (sqrt(ax * ax + ay * ay) + 2.0) / 1.5;
        /* A word ruled out by a failed box takes the s_far exit at its
         * first step, charging the budget exactly what its walk would. */
        long s_far = dominated ? 0 : (long)(reach * reach) + 1;
        for (long s = 0; s < WC_SPIRAL_MAX_STEPS && !ok && spiral_budget > 0;
             s++, spiral_budget--) {
			if (s >= s_far) {
				long rest = WC_SPIRAL_MAX_STEPS - s;
				spiral_budget -= rest < spiral_budget ? rest : spiral_budget;
				break;
			}
			if (s == spiral_n) {
				if (spiral_n >= spiral_cap) {
					int new_cap = spiral_cap > 0 ? spiral_cap * 2 : 1024;
					if (new_cap > WC_SPIRAL_MAX_STEPS) {
						new_cap = WC_SPIRAL_MAX_STEPS;
					}
					spiral = spiral
						? erealloc(spiral, (size_t)new_cap * sizeof(*spiral))
						: emalloc((size_t)new_cap * sizeof(*spiral));
					blocked = blocked
						? erealloc(blocked, (size_t)new_cap)
						: emalloc((size_t)new_cap);
					spiral_cap = new_cap;
				}
				double tt = (double)s;
				double ang = tt * 2.39996322972865332;
				double rad = 1.5 * sqrt(tt);
				spiral[s].dx = rad * cos(ang);
				spiral[s].dy = rad * sin(ang);
				blocked[s] = 0;
				spiral_n++;
			}
			/* Step s is blocked once its centre lies within 0.5px of a
			 * placed box: every later candidate there contains that
			 * centre, so it fails the 1px-margin collision test below,
			 * with half a pixel to spare for rounding. */
			if (blocked[s]) continue;
			bx = cx + spiral[s].dx;
			by = cy + spiral[s].dy;
            wc_box cand = { bx - hw, by - hh, bx + hw, by + hh };
            if (cand.x0 < plot_x0 || cand.x1 > plot_x1 ||
                cand.y0 < plot_y0 || cand.y1 > plot_y1) {
                /* Out of bounds: keep spiralling. A word that never fits
                 * inside the plot rect is dropped below (ok stays 0). */
                continue;
            }
            ok = 1;
            int qx0 = (int)cand.x0 / WC_CELL, qx1 = (int)cand.x1 / WC_CELL;
            int qy0 = (int)cand.y0 / WC_CELL, qy1 = (int)cand.y1 / WC_CELL;
            if (qx1 >= grid_w) qx1 = grid_w - 1;
            if (qy1 >= grid_h) qy1 = grid_h - 1;
            for (int cy2 = qy0; cy2 <= qy1 && ok; cy2++) {
                for (int cx2 = qx0; cx2 <= qx1 && ok; cx2++) {
                    for (int ni = cell_head[cy2 * grid_w + cx2];
                         ni != -1; ni = node_next[ni]) {
                        int p = node_box[ni];
                        if (!(cand.x1 < placed[p].x0 - 1 || cand.x0 > placed[p].x1 + 1 ||
                              cand.y1 < placed[p].y0 - 1 || cand.y0 > placed[p].y1 + 1)) {
                            ok = 0;
                            if (bx >= placed[p].x0 - 0.5 && bx <= placed[p].x1 + 0.5 &&
                                by >= placed[p].y0 - 0.5 && by <= placed[p].y1 + 0.5) {
                                blocked[s] = 1;
                            }
                            break;
                        }
                    }
                }
            }
        }
        if (!ok) {
            if (spiral_budget <= 0) break;
            /* Budget left means the walk ran to its end. */
            if (!dominated) {
                fail_w[fail_n] = box_w;
                fail_h[fail_n] = box_h;
                fail_n++;
            }
            continue;
        }

        placed[placed_n].x0 = bx - hw;
        placed[placed_n].y0 = by - hh;
        placed[placed_n].x1 = bx + hw;
        placed[placed_n].y1 = by + hh;

        /* Insert into the grid inflated by the collision margin. */
        {
            int ix0 = (int)(placed[placed_n].x0 - 1) / WC_CELL;
            int ix1 = (int)(placed[placed_n].x1 + 1) / WC_CELL;
            int iy0 = (int)(placed[placed_n].y0 - 1) / WC_CELL;
            int iy1 = (int)(placed[placed_n].y1 + 1) / WC_CELL;
            if (ix0 < 0) ix0 = 0;
            if (iy0 < 0) iy0 = 0;
            if (ix1 >= grid_w) ix1 = grid_w - 1;
            if (iy1 >= grid_h) iy1 = grid_h - 1;
            for (int cy2 = iy0; cy2 <= iy1; cy2++) {
                for (int cx2 = ix0; cx2 <= ix1; cx2++) {
                    if (node_n >= node_cap) {
                        node_cap *= 2;
                        node_box  = erealloc(node_box,
                                             (size_t)node_cap * sizeof(int));
                        node_next = erealloc(node_next,
                                             (size_t)node_cap * sizeof(int));
                    }
                    node_box[node_n]  = placed_n;
                    node_next[node_n] = cell_head[cy2 * grid_w + cx2];
                    cell_head[cy2 * grid_w + cx2] = node_n;
                    node_n++;
                }
            }
        }
        placed_n++;

        /* Palette colour keyed on the word's stable index, not its
         * weight rank, so a word keeps its colour when weights change. */
        int color = self->words[wi].color_rgb >= 0
            ? fastchart_target_color_rgb(t, self->words[wi].color_rgb)
            : pal.series[wi % FASTCHART_PALETTE_SERIES_N];
        /* The first baseline, and the middle of the lines on it, seen from the
         * centre of the box. */
        double drop = th * 0.35, shift = 0;
        if (by_ink) {
            drop = (ink.above - ink.below) / 2.0;
            shift = -(ink.left + ink.right) / 2.0;
        }
        if (vertical) {
            /* 90 deg CCW about a pivot offset so the glyph box centres
             * on (bx, by) after rotation. */
            fastchart_text_draw_rotated(t, font, fs, color,
                                        (int)(bx + drop), (int)(by - shift),
                                        FASTCHART_ALIGN_CENTER, 90.0,
                                        text, NULL, 0);
        } else {
            fastchart_text_draw(t, font, fs, color,
                                (int)(bx + shift), (int)(by + drop),
                                FASTCHART_ALIGN_CENTER, text, NULL, 0);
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

    efree(order);
    efree(placed);
    efree(cell_head);
    efree(node_box);
    efree(node_next);
    efree(fail_w);
    efree(fail_h);
	if (spiral) efree(spiral);
	if (blocked) efree(blocked);
    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
