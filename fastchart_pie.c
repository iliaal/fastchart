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
#include "fastchart_effects.h"

/* Keep a label that an exploded slice pushed outwards on the canvas. (lx, ly)
 * is the leader's end; the text starts 4 px beyond it. */
static void fastchart_pie_label_fit(fastchart_target_t *t, const char *font,
                                    double size, const char *text,
                                    bool right_side, int W, int H,
                                    int *lx, int *ly)
{
    int w = fastchart_text_width(t, font, size, text) + 4;
    int line_h = fastchart_text_line_height(t, font, size);
    if (right_side) {
        if (*lx > W - 2 - w) *lx = W - 2 - w;
    } else if (*lx < w + 2) {
        *lx = w + 2;
    }
    if (*ly > H - line_h / 2) *ly = H - line_h / 2;
    if (*ly < line_h / 2) *ly = line_h / 2;
}

/* Nested-donut render: each setRings() ring becomes a concentric band.
 * Rings are drawn outermost-first as full disks so each inner ring
 * overpaints the previous one's center, leaving a clean annulus per
 * ring. ring[0] is the innermost band. */
static int fastchart_pie_render_rings(fastchart_pie_obj *self,
                                      fastchart_target_t *t)
{
    int ring_count = self->ring_count;

    fastchart_rect plot;
    fastchart_palette pal;
    fastchart_render_cartesian_setup((fastchart_obj *)self, t, 0, 0, NULL, 0,
                                     NULL, &plot, &pal);

    fastchart_reset_image_map_areas((fastchart_obj *)self);

    int cx = (plot.x0 + plot.x1) / 2;
    int cy = (plot.y0 + plot.y1) / 2;
    int avail_w = (plot.x1 - plot.x0);
    int avail_h = (plot.y1 - plot.y0);
    int diameter = (avail_w < avail_h ? avail_w : avail_h) - 60;
    if (diameter < 40) diameter = 40;
    int radius = diameter / 2;

    int edge_handle = self->edge_color >= 0
        ? fastchart_target_color_rgb(t, (int)self->edge_color)
        : pal.border;

    for (int r = ring_count - 1; r >= 0; r--) {
        fastchart_pie_ring *ring = &self->rings[r];
        if (ring->count == 0 || ring->total <= 0.0) continue;
        int ring_radius = (int)((double)radius * (double)(r + 1) / (double)ring_count);
        if (ring_radius < 2) ring_radius = 2;

        double start_deg = -90.0;
        for (int i = 0; i < ring->count; i++) {
            double sweep = 360.0 * (ring->slices[i].value / ring->total);
            int color = ring->slices[i].color_rgb >= 0
                ? fastchart_target_color_rgb(t, ring->slices[i].color_rgb)
                : pal.series[i % FASTCHART_PALETTE_SERIES_N];
            /* Ring wedges have no radial border, so run each one a degree
             * under the next to keep the background out of the antialiased
             * seam. Rings start at -90, so 270 closes the turn. The summed
             * start of a tiny last wedge can round past 270, and an end below
             * the start reads as a full turn. */
            double s_deg = start_deg;
            double e_deg = fmax(s_deg, fmin(start_deg + sweep + 1.0, 270.0));
            fastchart_target_arc(t, cx, cy, ring_radius, ring_radius,
                                 s_deg, e_deg, color, 1, 0);
            fastchart_target_arc(t, cx, cy, ring_radius, ring_radius,
                                 s_deg, e_deg, edge_handle, 0, 1);
            start_deg += sweep;
        }
    }

    /* Separator rings: redraw each band boundary as a thin circle so
     * adjacent rings read as distinct even with similar palette hues. */
    for (int r = 0; r < ring_count; r++) {
        int ring_radius = (int)((double)radius * (double)(r + 1) / (double)ring_count);
        fastchart_target_ellipse(t, cx, cy, ring_radius, ring_radius,
                                 edge_handle, 0, 1);
    }

    double donut = self->donut_hole_ratio;
    if (donut > 0) {
        int inner = (int)((double)radius / (double)ring_count);
        int hole = (int)((double)inner * donut);
        if (hole < 2) hole = 2;
        fastchart_target_ellipse(t, cx, cy, hole, hole, pal.plot_bg, 1, 0);
    }

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}

int fastchart_pie_render_to_target(fastchart_pie_obj *self, fastchart_target_t *t)
{
    if (self->ring_count > 0) {
        return fastchart_pie_render_rings(self, t);
    }
    if (self->slice_count == 0) {
        zend_throw_error(NULL,
            "FastChart\\PieChart::draw() requires setSlices() with one or more positive values");
        return -1;
    }

    /* Render-time copy of the typed slices so "Other" aggregation
     * doesn't mutate the persistent self->slices state. The temporary
     * doesn't own the label pointers; aggregation uses the
     * persistent copy's strings and the optional self->pie_other_label
     * for the Other bucket, so no per-slot ownership churn. */
    fastchart_pie_slice slices[FASTCHART_MAX_SLICES];
    int n_slices = self->slice_count;
    double total = self->total;
    /* setExplode keys and setImageMap entries are documented as
     * setSlices()-index-aligned. Skipped entries and "Other" aggregation
     * compact the drawn slices, so each drawn slot carries its original
     * setSlices() index here; the synthesized Other bucket gets -1 (no
     * explode offset, no image-map hot-spot). */
    int orig_idx[FASTCHART_MAX_SLICES];
    for (int i = 0; i < n_slices; i++) {
        slices[i] = self->slices[i];
        orig_idx[i] = slices[i].index;
    }

    if (self->pie_other_threshold > 0.0 && total > 0.0 && n_slices > 1) {
        double threshold_value = total * (self->pie_other_threshold / 100.0);
        fastchart_pie_slice kept[FASTCHART_MAX_SLICES];
        int kept_idx[FASTCHART_MAX_SLICES];
        int n_kept = 0;
        double other_sum = 0.0;
        int other_count = 0;
        for (int i = 0; i < n_slices; i++) {
            if (slices[i].value < threshold_value) {
                other_sum += slices[i].value;
                other_count++;
            } else if (n_kept < FASTCHART_MAX_SLICES) {
                kept_idx[n_kept] = orig_idx[i];
                kept[n_kept++] = slices[i];
            }
        }
        if (other_count > 0 && n_kept < FASTCHART_MAX_SLICES) {
            kept[n_kept].label = self->pie_other_label
                ? ZSTR_VAL(self->pie_other_label) : (char *)"Other";
            kept[n_kept].idx_label[0] = '\0';
            kept[n_kept].value = other_sum;
            kept[n_kept].color_rgb = -1;
            kept[n_kept].radius_value = 0.0;
            kept_idx[n_kept] = -1;
            n_kept++;
        }
        for (int i = 0; i < n_kept; i++) {
            slices[i] = kept[i];
            orig_idx[i] = kept_idx[i];
        }
        n_slices = n_kept;
    }

    /* Variable-radius normalization runs over the slices actually drawn,
     * not the setter-time max: if the largest-radius slice was folded
     * into the "Other" bucket by setOtherThreshold, the surviving slices
     * must still scale up to the full radius. Recompute the max here. */
    double max_radius_value = 0.0;
    if (self->pie_variable_radius) {
        for (int i = 0; i < n_slices; i++) {
            if (slices[i].radius_value > max_radius_value) {
                max_radius_value = slices[i].radius_value;
            }
        }
    }

    double donut = self->donut_hole_ratio;
    if (donut < 0) donut = 0;
    if (donut >= 1.0) donut = 0.95;

    fastchart_rect plot;
    fastchart_palette pal;
    /* No axes for pie charts: pass 0/0 so layout reserves space
     * only for the title. */
    fastchart_render_cartesian_setup((fastchart_obj *)self, t, 0, 0, NULL, 0,
                                     NULL, &plot, &pal);

    /* Pie geometry: largest disk that fits, centered in the plot
     * rect, with a margin reserved for label leaders / outside text. */
    int cx = (plot.x0 + plot.x1) / 2;
    int cy = (plot.y0 + plot.y1) / 2;
    int avail_w = (plot.x1 - plot.x0);
    int avail_h = (plot.y1 - plot.y0);
    int diameter = (avail_w < avail_h ? avail_w : avail_h) - 60;
    if (diameter < 40) diameter = 40;

    const zend_long *explode = self->explode;
    int explode_count = self->explode_count;

    int *slice_colors = ecalloc((size_t)n_slices, sizeof(int));
    for (int i = 0; i < n_slices; i++) {
        if (slices[i].color_rgb >= 0) {
            slice_colors[i] = fastchart_target_color_rgb(t, slices[i].color_rgb);
        } else {
            slice_colors[i] = pal.series[i % FASTCHART_PALETTE_SERIES_N];
        }
    }

    int edge_handle = self->edge_color >= 0
        ? fastchart_target_color_rgb(t, (int)self->edge_color)
        : pal.border;

	fastchart_reset_image_map_areas((fastchart_obj *)self);
	if (self->n_image_map_entries > 0) {
		fastchart_reserve_image_map_areas((fastchart_obj *)self, n_slices);
	}

	int radius = diameter / 2;

	/* Where each slice was drawn, for its label: an exploded or
	 * variable-radius slice differs from the plain disk. */
	int drawn_cx[FASTCHART_MAX_SLICES];
	int drawn_cy[FASTCHART_MAX_SLICES];
	int drawn_r[FASTCHART_MAX_SLICES];
	/* How far exploded slices reach past the disk on each side. */
	int reach_left = 0, reach_right = 0;

    /* Sweep window from setStartAngle/setEndAngle. Default 0..360 maps
     * to a full pie starting at 12 o'clock (-90). A narrower window
     * (e.g. 0..180) draws a semi-circle, rotated by the start offset.
     * A degenerate or oversized span falls back to the full circle. */
    double pie_span = self->pie_end_deg - self->pie_start_deg;
    double pie_base;
    if (!(pie_span > 0.0) || pie_span > 360.0) {
        pie_span = 360.0;
        pie_base = -90.0;
    } else {
        pie_base = -90.0 + self->pie_start_deg;
    }

    double start_deg = pie_base;
    for (int i = 0; i < n_slices; i++) {
        double sweep = pie_span * (slices[i].value / total);
        int color = slice_colors[i];
        double s_deg = start_deg;
        double e_deg = start_deg + sweep;

        /* Variable-radius (rose) pie: scale this slice's outer radius
         * by its radius metric, normalised to the largest. A 0.35 floor
         * keeps the smallest slices visible; slices without a metric
         * (e.g. the aggregated "Other" bucket) draw at full radius. */
        int slice_radius = radius;
        if (self->pie_variable_radius && max_radius_value > 0.0 &&
            slices[i].radius_value > 0.0) {
            double frac = slices[i].radius_value / max_radius_value;
            if (frac < 0.35) frac = 0.35;
            if (frac > 1.0)  frac = 1.0;
            slice_radius = (int)((double)radius * frac);
            if (slice_radius < 2) slice_radius = 2;
        }

        /* Explode this slice radially outward by `offset` pixels
         * along its mid-angle. Slices not mentioned stay at center.
         * Computed before the image-map poly so the clickable area
         * tracks the exploded slice rather than its un-offset origin. */
        int slice_cx = cx, slice_cy = cy;
        if (explode && orig_idx[i] >= 0 && orig_idx[i] < explode_count) {
            zend_long off = explode[orig_idx[i]];
            if (off > 0) {
                /* Cap to the slice diameter; beyond that the slice
                 * center is off-canvas anyway, and an unclamped large
                 * `off` overflows the int cast on `off * cos()` (UB
                 * per C11 6.3.1.4p1). setExplode accepts any positive
                 * zend_long, so PHP_INT_MAX flows here untouched. */
                if (off > diameter) off = diameter;
                double mid_rad = (start_deg + sweep / 2.0) * M_PI / 180.0;
                slice_cx = cx + (int)((double)off * cos(mid_rad));
                slice_cy = cy + (int)((double)off * sin(mid_rad));
            }
        }

        drawn_cx[i] = slice_cx;
        drawn_cy[i] = slice_cy;
        drawn_r[i] = slice_radius;
        if (cx - slice_cx > reach_left) reach_left = cx - slice_cx;
        if (slice_cx - cx > reach_right) reach_right = slice_cx - cx;

        /* Image-map poly per slice. Plain pies use a center wedge.
         * Donuts use an annular polygon so the center hole is not
         * clickable. */
        int poly_xy[FASTCHART_IMAGE_MAP_MAX_COORDS];
        int poly_n = 0;
        int inner_r = 0;
        if (donut > 0) {
            int hole = (int)((double)diameter * donut);
            if (hole < 4) hole = 4;
            inner_r = hole / 2;
            if (inner_r >= slice_radius) inner_r = slice_radius - 1;
            if (inner_r < 1) inner_r = 0;
        }
        if (inner_r > 0) {
            for (int k = 0; k < 6 && poly_n + 1 < FASTCHART_IMAGE_MAP_MAX_COORDS; k++) {
                double t_frac = (double)k / 5.0;
                double th = (s_deg + (e_deg - s_deg) * t_frac) * M_PI / 180.0;
                poly_xy[poly_n++] = slice_cx + (int)((double)slice_radius * cos(th));
                poly_xy[poly_n++] = slice_cy + (int)((double)slice_radius * sin(th));
            }
            for (int k = 5; k >= 0 && poly_n + 1 < FASTCHART_IMAGE_MAP_MAX_COORDS; k--) {
                double t_frac = (double)k / 5.0;
                double th = (s_deg + (e_deg - s_deg) * t_frac) * M_PI / 180.0;
                poly_xy[poly_n++] = slice_cx + (int)((double)inner_r * cos(th));
                poly_xy[poly_n++] = slice_cy + (int)((double)inner_r * sin(th));
            }
        } else {
            poly_xy[poly_n++] = slice_cx;
            poly_xy[poly_n++] = slice_cy;
            for (int k = 0; k < 6 && poly_n + 1 < FASTCHART_IMAGE_MAP_MAX_COORDS; k++) {
                double t_frac = (double)k / 5.0;
                double th = (s_deg + (e_deg - s_deg) * t_frac) * M_PI / 180.0;
                poly_xy[poly_n++] = slice_cx + (int)((double)slice_radius * cos(th));
                poly_xy[poly_n++] = slice_cy + (int)((double)slice_radius * sin(th));
            }
        }
        /* fc_image_map_push rejects idx < 0, so the Other bucket (-1)
         * gets no hot-spot. */
        fastchart_push_image_map_poly((fastchart_obj *)self, orig_idx[i],
                                       poly_xy, poly_n);

        fastchart_shadow_filled_arc(t, (fastchart_obj *)self,
                                    slice_cx, slice_cy, slice_radius * 2,
                                    s_deg, e_deg);

        fastchart_target_arc(t, slice_cx, slice_cy, slice_radius, slice_radius,
                             s_deg, e_deg, color, 1, 0);
        fastchart_target_arc(t, slice_cx, slice_cy, slice_radius, slice_radius,
                             s_deg, e_deg, edge_handle, 0, 1);
        double rs = s_deg * M_PI / 180.0;
        double re = e_deg * M_PI / 180.0;
        fastchart_target_line(t, slice_cx, slice_cy,
            slice_cx + (int)((double)slice_radius * cos(rs)),
            slice_cy + (int)((double)slice_radius * sin(rs)),
            edge_handle, 1, FASTCHART_DASH_SOLID);
        fastchart_target_line(t, slice_cx, slice_cy,
            slice_cx + (int)((double)slice_radius * cos(re)),
            slice_cy + (int)((double)slice_radius * sin(re)),
            edge_handle, 1, FASTCHART_DASH_SOLID);
        start_deg += sweep;
    }

    /* Donut overdraw: paint a plot-bg-colored disk over the center.
     * With explode, the donut hole stays centered, the standard
     * appearance. */
    if (donut > 0) {
        int hole = (int)((double)diameter * donut);
        if (hole < 4) hole = 4;
        int hole_r = hole / 2;
        fastchart_target_ellipse(t, cx, cy, hole_r, hole_r,
                                 pal.plot_bg, 1, 0);
    }

    /* Slice labels: percentage at the slice's mid-angle. Position
     * mode picks INSIDE (default), OUTSIDE (with leader line), or
     * NONE. Format string defaults to "%.0f%%"; the user-supplied
     * format receives the percentage as the sole sprintf argument. */
    const char *font = (self->slice_label_position != FASTCHART_LABEL_NONE)
        ? fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL) : NULL;
    if (font) {
        const char *fmt = self->slice_label_format
            ? ZSTR_VAL(self->slice_label_format)
            : "%.0f%%";
        double base = self->font_size > 0 ? self->font_size : FASTCHART_DEFAULT_FONT_SIZE;
        double size = fastchart_resolve_font_size(
            (fastchart_obj *)self, FC_FONT_LABEL, base);
        int W, H;
        fastchart_target_get_dims(t, &W, &H);

        double inside_frac = donut > 0 ? (donut + 1.0) / 2.0 : 0.7;
        double inside_r = (diameter / 2.0) * inside_frac;
        double outside_r = (diameter / 2.0) + 14.0;

        start_deg = pie_base;
        for (int i = 0; i < n_slices; i++) {
            double sweep = pie_span * (slices[i].value / total);
            if (sweep < 4.0) { start_deg += sweep; continue; }
            /* INSIDE draws only slices of at least 8 degrees (below);
             * skip the rest before charging their label. */
            bool inside = self->slice_label_position != FASTCHART_LABEL_LEFT
                && self->slice_label_position != FASTCHART_LABEL_RIGHT
                && self->slice_label_position != FASTCHART_LABEL_OUTSIDE;
            if (inside && sweep < 8.0) { start_deg += sweep; continue; }

            double mid_rad = (start_deg + sweep / 2.0) * M_PI / 180.0;
            double cos_mid = cos(mid_rad);
            double sin_mid = sin(mid_rad);
            char *buf = fastchart_format_value_label(
                t, (fastchart_obj *)self, fmt, 100.0 * slices[i].value / total);
            if (!buf) break;

            int scx = drawn_cx[i], scy = drawn_cy[i];
            bool full = drawn_r[i] == radius;
            /* Where the leader leaves the slice. */
            double rim_r = full ? diameter / 2.0 : (double)drawn_r[i];
            bool exploded = scx != cx || scy != cy;

            if (self->slice_label_position == FASTCHART_LABEL_LEFT ||
                self->slice_label_position == FASTCHART_LABEL_RIGHT) {
                /* Force all labels to one side with leader lines from
                 * the slice rim. Useful when many small slices crowd
                 * a particular sector and OUTSIDE-mode labels overlap. */
                bool right_side = (self->slice_label_position == FASTCHART_LABEL_RIGHT);
                int lx = right_side
                    ? cx + (int)((diameter / 2.0) + 14.0) + reach_right
                    : cx - (int)((diameter / 2.0) + 14.0) - reach_left;
                int ly = scy + (int)(outside_r * sin_mid);
                int rim_x = scx + (int)(rim_r * cos_mid);
                int rim_y = scy + (int)(rim_r * sin_mid);
                if (reach_left > 0 || reach_right > 0) {
                    fastchart_pie_label_fit(t, font, size, buf, right_side,
                                            W, H, &lx, &ly);
                }
                fastchart_target_line(t, rim_x, rim_y, lx, ly,
                                      pal.axis, 1, FASTCHART_DASH_SOLID);
                fastchart_align align = right_side
                    ? FASTCHART_ALIGN_LEFT : FASTCHART_ALIGN_RIGHT;
                int anchor_x = lx + (right_side ? 4 : -4);
                fastchart_text_draw(t, font, size, pal.text,
                                    anchor_x, ly + (int)(size * 0.35),
                                    align, buf, NULL, 0);
            } else if (self->slice_label_position == FASTCHART_LABEL_OUTSIDE) {
                int lx = scx + (int)(outside_r * cos_mid);
                int ly = scy + (int)(outside_r * sin_mid);
                int rim_x = scx + (int)(rim_r * cos_mid);
                int rim_y = scy + (int)(rim_r * sin_mid);
                bool right_side = (cos_mid >= 0);
                if (exploded) {
                    fastchart_pie_label_fit(t, font, size, buf, right_side,
                                            W, H, &lx, &ly);
                }
                fastchart_target_line(t, rim_x, rim_y, lx, ly,
                                      pal.axis, 1, FASTCHART_DASH_SOLID);
                fastchart_align align = right_side
                    ? FASTCHART_ALIGN_LEFT : FASTCHART_ALIGN_RIGHT;
                int anchor_x = lx + (right_side ? 4 : -4);
                fastchart_text_draw(t, font, size, pal.text,
                                    anchor_x, ly + (int)(size * 0.35),
                                    align, buf, NULL, 0);
            } else {
                /* INSIDE: skip labels for very small slices to
                 * avoid overlap. The 8-degree threshold roughly
                 * matches the GDChart default. */
                if (sweep >= 8.0) {
                    double label_r = full ? inside_r
                        : donut > 0 ? (donut * diameter / 2.0 + drawn_r[i]) / 2.0
                        : drawn_r[i] * inside_frac;
                    int lx = scx + (int)(label_r * cos_mid);
                    int ly = scy + (int)(label_r * sin_mid);
                    fastchart_text_draw(t, font, size, pal.text,
                                        lx, ly + (int)(size * 0.35),
                                        FASTCHART_ALIGN_CENTER, buf, NULL, 0);
                }
            }
            efree(buf);
            start_deg += sweep;
        }
    }

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    efree(slice_colors);
    return 0;
}
