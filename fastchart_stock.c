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
#include <string.h>

#include "php.h"
#include "Zend/zend_exceptions.h"

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_axis.h"
#include "fastchart_text.h"
#include "fastchart_numeric.h"

static inline void fastchart_stock_close_parts(
    double close, double scale, double *scaled, double *residual)
{
    *scaled = close / scale;
    *residual = close - *scaled * scale;
}

int fastchart_stock_render_to_target(fastchart_stock_obj *self, fastchart_target_t *t)
{
    if (!self->candles || self->candle_count == 0) {
        zend_throw_error(NULL,
            "FastChart\\StockChart::draw() requires setOhlcv() with one or more rows");
        return -1;
    }

    fastchart_candle *candles = self->candles;
    int n = self->candle_count;
    bool any_volume = self->any_volume;

    zend_long t_min = candles[0].ts;
    zend_long t_max = candles[n - 1].ts;
    /* Widen both sides so that a single candle sits in the middle, skipping
     * the saturated edge: stepping past it is signed overflow (UB). */
    if (t_min == t_max) {
        if (t_min > ZEND_LONG_MIN) t_min--;
        if (t_max < ZEND_LONG_MAX) t_max++;
    }
    /* Pad the time domain by half a bar-step on each end so the
     * first and last candles sit inside the plot rect instead of
     * straddling the Y-axis line (left) or running past the right
     * edge. Matches the half-step behaviour of categorical X axes
     * (fastchart_x_categorical_center adds 0.5 inside cells).
     *
     * Compute step in double so an adversarial t_min == LONG_MIN /
     * t_max == LONG_MAX span doesn't UB on the subtract. Skip
     * padding when t_min/t_max sit close enough to the zend_long
     * extremes that the pad itself would overflow; at that scale
     * the half-step offset is invisible relative to the domain. */
    if (n > 1) {
        double step_d = ((double)t_max - (double)t_min) / (double)(n - 1);
        if (step_d > 0 && step_d <= FASTCHART_LONG_MAX_AS_DOUBLE) {
            zend_long step = (zend_long)step_d;
            if (step > 0
                && t_min >= ZEND_LONG_MIN + step / 2
                && t_max <= ZEND_LONG_MAX - step / 2) {
                t_min -= step / 2;
                t_max += step / 2;
            }
        }
    }

    double y_min = candles[0].low, y_max = candles[0].high;
    double v_max = 0;
    for (int i = 0; i < n; i++) {
        if (candles[i].low  < y_min) y_min = candles[i].low;
        if (candles[i].high > y_max) y_max = candles[i].high;
        if (candles[i].has_volume && candles[i].volume > v_max) v_max = candles[i].volume;
    }

    /* Expand the price y-range to include any finite values in the
     * price overlays (Bollinger upper / lower bands, Parabolic SAR
     * dots). Without this, an overlay value outside the candle
     * high/low gets clamped against the plot edge by
     * fastchart_y_to_pixel() and visually flattens against the
     * boundary instead of telling the user something useful. */
    for (int o = 0; o < self->overlay_count; o++) {
        const fastchart_price_overlay *ov = &self->overlays[o];
        const double *bufs[3] = { ov->a, ov->b, ov->c };
        for (int b = 0; b < 3; b++) {
            if (!bufs[b]) continue;
            for (int i = 0; i < ov->n; i++) {
                double d = bufs[b][i];
                if (!isfinite(d)) continue;
                if (d < y_min) y_min = d;
                if (d > y_max) y_max = d;
            }
        }
    }

    /* Generic combo overlays (base addOverlaySeries) are drawn against
     * this same price range by fastchart_draw_overlays_time(). Fold their
     * finite values in too, or a point outside the candle high/low clips
     * against the plot edge (same reason as the price overlays above). */
    {
        const fastchart_obj *base = (const fastchart_obj *)self;
        for (int o = 0; o < base->n_combo_overlays; o++) {
            const fastchart_combo_overlay *ov = &base->combo_overlays[o];
            for (int i = 0; i < ov->n; i++) {
                double d = ov->values[i];
                if (!isfinite(d)) continue;
                if (d < y_min) y_min = d;
                if (d > y_max) y_max = d;
            }
        }
    }

    bool show_volume = self->volume_pane && any_volume;

    /* MA periods were validated as >= 2 in addMovingAverage() /
     * setMovingAverages(); cap each here to <= n so the inner
     * sliding-window or EMA recurrence stays bounded. Carry the type
     * tag (MA_SMA / MA_EMA) along to the draw loop. */
    int sma_periods[FASTCHART_MAX_SMA];
    int sma_types[FASTCHART_MAX_SMA];
    int sma_count = 0;
    for (int i = 0; i < self->sma_count; i++) {
        if (self->sma_periods[i] <= n) {
            sma_periods[sma_count] = self->sma_periods[i];
            sma_types[sma_count] = self->sma_types[i];
            sma_count++;
        }
    }

    fastchart_value_range yrange;
    if (self->y_axis_scale == FASTCHART_SCALE_LOG) {
        if (fastchart_value_range_compute_log(y_min, y_max, &yrange) != 0) {
            /* `candles` aliases self->candles, which
             * fastchart_stock_release_extras frees. Do NOT efree the
             * alias here or the next unset($obj) double-frees. */
            zend_value_error("FastChart\\StockChart::draw(): log Y-axis requires strictly-positive prices");
            return -1;
        }
    } else {
        fastchart_value_range_compute(y_min, y_max, 6, &yrange);
		if (fastchart_value_range_apply_override((fastchart_obj *)self,
				&yrange) != 0) {
			return -1;
		}
    }

    fastchart_rect plot;
    /* The candles are sorted by timestamp. */
    const zend_long *sole = candles[0].ts == candles[n - 1].ts
        ? &candles[0].ts : NULL;
    fastchart_time_range time_range = { t_min, t_max, 0, sole };
    fastchart_axis_ranges ranges = { .y = &yrange, .time = &time_range };
    fastchart_compute_layout_ex((fastchart_obj *)self, t, 1, 1, NULL, 0,
                                (const char *const *)self->category_labels,
                                self->n_category_labels, &ranges, &plot);

    int n_indicator_panes = self->indicator_pane_count;

    fastchart_rect price_pane = plot;
    fastchart_rect volume_pane = { 0, 0, 0, 0 };
    fastchart_rect indicator_panes[FASTCHART_MAX_INDICATOR_PANES] = {{0,0,0,0}};

    {
        int total_h = plot.y1 - plot.y0;
        int gap = 6;
        int sub_count = (show_volume ? 1 : 0) + n_indicator_panes;
        if (sub_count > 0) {
            int sub_share = (int)(total_h * 0.20);
            if (sub_share < 30) sub_share = 30;
            int sub_h_each = (sub_share * sub_count > total_h * 60 / 100)
                ? (total_h * 60 / 100) / sub_count
                : sub_share;
            if (sub_h_each < 24) sub_h_each = 24;
            int total_sub_h = sub_h_each * sub_count + gap * sub_count;
            /* The 24px floor can exceed the 60% cap when several panes
             * share a short canvas, pushing the price pane to negative
             * height and the subpanes above plot.y0. Shrink the panes to
             * preserve a minimum price-pane height, then clamp so the
             * price pane can never invert. */
            int min_price_h = 40;
            if (total_sub_h > total_h - min_price_h) {
                int avail = total_h - min_price_h - gap * sub_count;
                sub_h_each = avail / sub_count;
                if (sub_h_each < 1) sub_h_each = 1;
                total_sub_h = sub_h_each * sub_count + gap * sub_count;
            }
            price_pane.y1 = plot.y1 - total_sub_h;
            if (price_pane.y1 < plot.y0) price_pane.y1 = plot.y0;

            int cur_y = price_pane.y1 + gap;
            int slot = 0;
            if (show_volume) {
                volume_pane.x0 = plot.x0;
                volume_pane.x1 = plot.x1;
                volume_pane.y0 = cur_y;
                volume_pane.y1 = cur_y + sub_h_each - 1;
                cur_y += sub_h_each + gap;
                slot++;
                (void)slot;
            }
            for (int p = 0; p < n_indicator_panes; p++) {
                indicator_panes[p].x0 = plot.x0;
                indicator_panes[p].x1 = plot.x1;
                indicator_panes[p].y0 = cur_y;
                indicator_panes[p].y1 = cur_y + sub_h_each - 1;
                cur_y += sub_h_each + gap;
            }
        }
    }

    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    fastchart_draw_frame(t, (fastchart_obj *)self, &plot, &pal);

    /* Sub-pane borders. Each pane gets its own rectangle so the
     * boundaries between price / volume / indicator are clear. */
    if (show_volume || n_indicator_panes > 0) {
        fastchart_target_rect(t, price_pane.x0, price_pane.y0,
            price_pane.x1 - price_pane.x0 + 1, price_pane.y1 - price_pane.y0 + 1,
            pal.border, 0, 1);
    }
    if (show_volume) {
        fastchart_target_rect(t, volume_pane.x0, volume_pane.y0,
            volume_pane.x1 - volume_pane.x0 + 1, volume_pane.y1 - volume_pane.y0 + 1,
            pal.border, 0, 1);
    }
    for (int p = 0; p < n_indicator_panes; p++) {
        fastchart_target_rect(t, indicator_panes[p].x0, indicator_panes[p].y0,
            indicator_panes[p].x1 - indicator_panes[p].x0 + 1,
            indicator_panes[p].y1 - indicator_panes[p].y0 + 1,
            pal.border, 0, 1);
    }

    fastchart_draw_title(t, (fastchart_obj *)self, &plot, &pal);
    fastchart_draw_y_axis(t, (fastchart_obj *)self, &price_pane, &pal, &yrange);
    fastchart_draw_plot_bands(t, (fastchart_obj *)self, &price_pane, &yrange, &pal);
    fastchart_draw_v_plot_bands_time(t, (fastchart_obj *)self, &price_pane,
                                     t_min, t_max, &pal);
    fastchart_draw_x_axis_time(t, (fastchart_obj *)self, &plot, &pal,
                               t_min, t_max, sole);
    fastchart_draw_axis_titles(t, (fastchart_obj *)self, &plot, &pal);

    /* Candle width: divide the available x-span into (n + 1) cells
     * and use ~70% as the body width. Wicks always sit at the
     * center-x of the cell. */
    int candle_w;
    if (n > 1) {
        int span = price_pane.x1 - price_pane.x0;
        candle_w = (int)((double)span / (double)(n + 1) * 0.7);
        if (candle_w < 2) candle_w = 2;
        if (candle_w > 30) candle_w = 30;
    } else {
        candle_w = 12;
    }
    int half_w = candle_w / 2;
    if (half_w < 1) half_w = 1;

    int candle_style = (int)self->candle_style;

    /* Vector-candle precompute: 4-tuple per bar (volume strength
     * category) using the same algorithm as the pinescript "Vector
     * Candles" indicator. baseT is the rolling window for both the
     * volume average and the climax-volume max. va[i]: 0 = neutral,
     * 2 = rising (vol >= 1.5x avg), 1 = climax (vol >= 2x avg OR
     * volume*range >= max(volume*range over baseT)). For volume-
     * scaled bodies (STYLE_VOLUME) we just need the avg. */
    /* MSVC's C compiler treats const int as a runtime value, so a
     * later `int dq[baseT + 1]` declaration tripped C2057 (expected
     * constant expression). Macro form is portable. */
#define baseT 10
    int *va = NULL;
    double *vol_scale = NULL;

    /* Sliding-window state for rolling volume average over the previous
     * baseT bars. Both the vector and volume blocks consume the same
     * (sum, cnt) shape, so one running window updated each step
     * avoids an O(n*baseT) recompute. */
    double win_sum = 0;
    int    win_cnt = 0;

    if (candle_style == FASTCHART_STYLE_VECTOR) {
        va = ecalloc(n, sizeof(int));
        /* Monotone deque over the previous baseT climax values; the front holds
         * the maximum. One spare ring slot distinguishes full from empty. */
        int dq[baseT + 1];
        int dq_head = 0, dq_tail = 0;
        const int DQ_CAP = baseT + 1;
        for (int i = 0; i < n; i++) {
            /* Volume-avg window for step i = previous baseT bars. */
            if (i >= 1 && candles[i - 1].has_volume) {
                win_sum += candles[i - 1].volume; win_cnt++;
            }
            if (i >= baseT + 1 && candles[i - 1 - baseT].has_volume) {
                win_sum -= candles[i - 1 - baseT].volume; win_cnt--;
            }
            /* Evict before pushing: DQ_CAP-1 is the usable capacity, and another
             * entry would wrap tail to head and falsely signal empty. */
            while (dq_head != dq_tail && dq[dq_head] < i - baseT) {
                dq_head = (dq_head + 1) % DQ_CAP;
            }
            /* Push (i-1) into climax-max deque: drop tail entries
             * whose value is <= the new one (they can never be the
             * max of any future window that includes i-1). Skip bars
             * without volume. */
            if (i >= 1 && candles[i - 1].has_volume) {
                double cv_new = candles[i - 1].volume *
                    (candles[i - 1].high - candles[i - 1].low);
                while (dq_head != dq_tail) {
                    int back = (dq_tail == 0) ? DQ_CAP - 1 : dq_tail - 1;
                    int bidx = dq[back];
                    double cv_back = candles[bidx].volume *
                        (candles[bidx].high - candles[bidx].low);
                    if (cv_back > cv_new) break;
                    dq_tail = back;
                }
                dq[dq_tail] = i - 1;
                dq_tail = (dq_tail + 1) % DQ_CAP;
            }
            if (!candles[i].has_volume) { va[i] = 0; continue; }
            double avg = win_cnt > 0 ? win_sum / win_cnt : candles[i].volume;
            double climax = candles[i].volume *
                (candles[i].high - candles[i].low);
            double climax_max = 0;
            bool have_max = false;
            if (dq_head != dq_tail) {
                int fidx = dq[dq_head];
                climax_max = candles[fidx].volume *
                    (candles[fidx].high - candles[fidx].low);
                have_max = true;
            }
            if (avg > 0 && (candles[i].volume >= avg * 2 ||
                            (have_max && climax >= climax_max))) {
                va[i] = 1;
            } else if (avg > 0 && candles[i].volume >= avg * 1.5) {
                va[i] = 2;
            } else {
                va[i] = 0;
            }
        }
    } else if (candle_style == FASTCHART_STYLE_VOLUME) {
        vol_scale = ecalloc(n, sizeof(double));
        for (int i = 0; i < n; i++) {
            if (i >= 1 && candles[i - 1].has_volume) {
                win_sum += candles[i - 1].volume; win_cnt++;
            }
            if (i >= baseT + 1 && candles[i - 1 - baseT].has_volume) {
                win_sum -= candles[i - 1 - baseT].volume; win_cnt--;
            }
            if (!candles[i].has_volume) { vol_scale[i] = 1.0; continue; }
            double avg = win_cnt > 0 ? win_sum / win_cnt : candles[i].volume;
            double r = avg > 0 ? candles[i].volume / avg : 1.0;
            /* Cap to [0.2x, 2.0x] of the base body width so a single
             * monster-volume bar doesn't blow the layout. */
            if (r < 0.2) r = 0.2;
            if (r > 2.0) r = 2.0;
            vol_scale[i] = r;
        }
    }

    /* Vector-candle palette: 4 categories matching the TradingView
     * indicator convention. Lime + fuchsia mark high-volume climax
     * bars by direction (so the up/down distinction is preserved
     * where the signal is strongest). Rising-volume bars (150-200%
     * of the trailing avg) collapse to a single blue/purple
     * regardless of direction: the candle body shape carries
     * direction; color carries strength. Neutral bars fall back to
     * gray so the eye is drawn to the unusual ones. */
    int v_climax_up = 0;     /* lime: high buying climax */
    int v_climax_dn = 0;     /* fuchsia: high selling climax */
    int v_rising    = 0;     /* purple: moderate-high volume, either direction */
    int v_neutral   = 0;     /* gray: standard market conditions */
    if (candle_style == FASTCHART_STYLE_VECTOR) {
        v_climax_up = fastchart_target_color_rgb(t, 0x00E640);
        v_climax_dn = fastchart_target_color_rgb(t, 0xE600C0);
        v_rising    = fastchart_target_color_rgb(t, 0x6B5BFF);
        v_neutral   = fastchart_target_color_rgb(t, 0x9D9D9D);
    }

    for (int i = 0; i < n; i++) {
        int x = fastchart_x_time_to_pixel(&price_pane,
                                          candles[i].ts, t_min, t_max);
        int y_open  = fastchart_y_to_pixel(candles[i].open,  &yrange, &price_pane);
        int y_high  = fastchart_y_to_pixel(candles[i].high,  &yrange, &price_pane);
        int y_low   = fastchart_y_to_pixel(candles[i].low,   &yrange, &price_pane);
        int y_close = fastchart_y_to_pixel(candles[i].close, &yrange, &price_pane);

        int up = candles[i].close >= candles[i].open;
        int color = up ? pal.up : pal.down;
        if (candle_style == FASTCHART_STYLE_VECTOR) {
            color = (va[i] == 1) ? (up ? v_climax_up : v_climax_dn)
                  : (va[i] == 2) ? v_rising
                  : v_neutral;
        }

        int hw = half_w;
        if (candle_style == FASTCHART_STYLE_VOLUME && vol_scale) {
            hw = (int)((double)half_w * vol_scale[i] + 0.5);
            if (hw < 1) hw = 1;
        }

        switch (candle_style) {
            case FASTCHART_STYLE_BAR:
                /* Vertical line for high-low; left tick at open,
                 * right tick at close. Classic Western HLC bar. */
                fastchart_target_line(t, x, y_high, x, y_low, color, 1, FASTCHART_DASH_SOLID);
                fastchart_target_line(t, x - half_w, y_open,  x, y_open,  color, 1, FASTCHART_DASH_SOLID);
                fastchart_target_line(t, x, y_close, x + half_w, y_close, color, 1, FASTCHART_DASH_SOLID);
                break;

            case FASTCHART_STYLE_DIAMOND: {
                /* High-low wick + small diamond at the close.
                 * dh is clamped to half_w so the diamond never grows
                 * past the cell; a hard floor of 4 (the previous code)
                 * produced an 8-pixel polygon at dense scales where
                 * half_w=1, which clobbered neighboring cells. */
                fastchart_target_line(t, x, y_high, x, y_low, color, 1, FASTCHART_DASH_SOLID);
                int dh = half_w < 2 ? 2 : half_w;
                fastchart_point_t pts[4] = {
                    { x,      y_close - dh },
                    { x + dh, y_close      },
                    { x,      y_close + dh },
                    { x - dh, y_close      },
                };
                fastchart_target_polygon(t, pts, 4, color, 1, 0);
                break;
            }

            case FASTCHART_STYLE_I_CAP:
                /* High-low wick + horizontal cap at high and low. */
                fastchart_target_line(t, x, y_high, x, y_low, color, 1, FASTCHART_DASH_SOLID);
                fastchart_target_line(t, x - half_w, y_high, x + half_w, y_high, color, 1, FASTCHART_DASH_SOLID);
                fastchart_target_line(t, x - half_w, y_low,  x + half_w, y_low,  color, 1, FASTCHART_DASH_SOLID);
                break;

            case FASTCHART_STYLE_HOLLOW: {
                /* Bullish: outline-only (hollow) body. Bearish: filled.
                 * Wick always drawn. TradingView-style hollow candles. */
                fastchart_target_line(t, x, y_high, x, y_low, color, 1, FASTCHART_DASH_SOLID);
                int y_top = up ? y_close : y_open;
                int y_bot = up ? y_open  : y_close;
                if (y_top == y_bot) {
                    fastchart_target_line(t, x - half_w, y_top, x + half_w, y_top, color, 1, FASTCHART_DASH_SOLID);
                } else if (up) {
                    fastchart_target_rect(t, x - half_w, y_top,
                                          2 * half_w + 1, y_bot - y_top + 1,
                                          color, 0, 1);
                } else {
                    fastchart_target_rect(t, x - half_w, y_top,
                                          2 * half_w + 1, y_bot - y_top + 1,
                                          color, 1, 0);
                }
                break;
            }

            case FASTCHART_STYLE_VOLUME: {
                /* Standard candle, but the body width scales by
                 * volume / rolling-avg. Wick stays at the cell center. */
                fastchart_target_line(t, x, y_high, x, y_low, color, 1, FASTCHART_DASH_SOLID);
                int y_top = up ? y_close : y_open;
                int y_bot = up ? y_open  : y_close;
                if (y_top == y_bot) {
                    fastchart_target_line(t, x - hw, y_top, x + hw, y_top, color, 1, FASTCHART_DASH_SOLID);
                } else {
                    fastchart_target_rect(t, x - hw, y_top,
                                          2 * hw + 1, y_bot - y_top + 1,
                                          color, 1, 0);
                }
                break;
            }

            case FASTCHART_STYLE_VECTOR: {
                fastchart_target_line(t, x, y_high, x, y_low, color, 1, FASTCHART_DASH_SOLID);
                int y_top = up ? y_close : y_open;
                int y_bot = up ? y_open  : y_close;
                if (y_top == y_bot) {
                    fastchart_target_line(t, x - half_w, y_top, x + half_w, y_top, color, 1, FASTCHART_DASH_SOLID);
                } else {
                    fastchart_target_rect(t, x - half_w, y_top,
                                          2 * half_w + 1, y_bot - y_top + 1,
                                          color, 1, 0);
                }
                break;
            }

            case FASTCHART_STYLE_CANDLE:
            default: {
                /* High-low wick + filled body. Doji (open == close)
                 * collapses to a horizontal line at the open. */
                fastchart_target_line(t, x, y_high, x, y_low, color, 1, FASTCHART_DASH_SOLID);
                int y_top = up ? y_close : y_open;
                int y_bot = up ? y_open  : y_close;
                if (y_top == y_bot) {
                    fastchart_target_line(t, x - half_w, y_top, x + half_w, y_top, color, 1, FASTCHART_DASH_SOLID);
                } else {
                    fastchart_target_rect(t, x - half_w, y_top,
                                          2 * half_w + 1, y_bot - y_top + 1,
                                          color, 1, 0);
                }
                break;
            }
        }
    }
    if (va) efree(va);
    if (vol_scale) efree(vol_scale);

    if (sma_count > 0) {
        /* Split each close into a bounded main part and the residual left by
         * that scaling. Main parts prevent overflow; residuals preserve tiny
         * values that would underflow beside much larger opposite-sign data. */
        double close_scale = 0.0;
        for (int i = 0; i < n; i++) {
            close_scale = fmax(close_scale, fabs(candles[i].close));
        }
        close_scale = fastchart_binary_scale(close_scale);

        for (int s = 0; s < sma_count; s++) {
            int period = sma_periods[s];
            int type = sma_types[s];
            int color = pal.series[s % FASTCHART_PALETTE_SERIES_N];
            int prev_x = 0, prev_y = 0;
            int has_prev = 0;

            if (type == FASTCHART_MA_EMA) {
                fastchart_sum sum_scaled = {0}, sum_residual = {0};
                for (int k = 0; k < period; k++) {
                    double scaled, residual;
                    fastchart_stock_close_parts(
                        candles[k].close, close_scale, &scaled, &residual);
                    fastchart_sum_add(&sum_scaled, scaled);
                    fastchart_sum_add(&sum_residual, residual);
                }
                double ema_scaled = fastchart_sum_value(&sum_scaled) / period;
                double ema_residual = fastchart_sum_value(&sum_residual) / period;
                double alpha = 2.0 / ((double)period + 1.0);
                for (int i = period - 1; i < n; i++) {
                    if (i >= period) {
                        double scaled, residual;
                        fastchart_stock_close_parts(
                            candles[i].close, close_scale, &scaled, &residual);
                        ema_scaled = alpha * scaled + (1.0 - alpha) * ema_scaled;
                        ema_residual = alpha * residual
                            + (1.0 - alpha) * ema_residual;
                    }
                    double value = ema_scaled * close_scale + ema_residual;
                    int x = fastchart_x_time_to_pixel(&price_pane,
                                                      candles[i].ts, t_min, t_max);
                    int y = fastchart_y_to_pixel(value, &yrange, &price_pane);
                    if (has_prev) {
                        fastchart_target_line(t, prev_x, prev_y, x, y,
                                              color, 2, FASTCHART_DASH_SOLID);
                    }
                    prev_x = x; prev_y = y; has_prev = 1;
                }
            } else if (type == FASTCHART_MA_WMA) {
                fastchart_sum sum_close_scaled = {0}, sum_close_residual = {0};
                fastchart_sum sum_weighted_scaled = {0};
                fastchart_sum sum_weighted_residual = {0};
                for (int k = 0; k < period; k++) {
                    double scaled, residual;
                    fastchart_stock_close_parts(
                        candles[k].close, close_scale, &scaled, &residual);
                    fastchart_sum_add(&sum_close_scaled, scaled);
                    fastchart_sum_add(&sum_close_residual, residual);
                    fastchart_sum_product(&sum_weighted_scaled, k + 1, scaled);
                    fastchart_sum_product(&sum_weighted_residual, k + 1, residual);
                }
                double denom = (double)period * (double)(period + 1) / 2.0;
                for (int i = period - 1; i < n; i++) {
                    if (i >= period) {
                        double new_scaled, new_residual;
                        double drop_scaled, drop_residual;
                        fastchart_stock_close_parts(
                            candles[i].close, close_scale,
                            &new_scaled, &new_residual);
                        fastchart_stock_close_parts(
                            candles[i - period].close, close_scale,
                            &drop_scaled, &drop_residual);
                        fastchart_sum_product(&sum_weighted_scaled,
                            period, new_scaled);
                        fastchart_sum_add(&sum_weighted_scaled,
                            -sum_close_scaled.sum);
                        fastchart_sum_add(&sum_weighted_scaled,
                            -sum_close_scaled.correction);
                        fastchart_sum_product(&sum_weighted_residual,
                            period, new_residual);
                        fastchart_sum_add(&sum_weighted_residual,
                            -sum_close_residual.sum);
                        fastchart_sum_add(&sum_weighted_residual,
                            -sum_close_residual.correction);
                        fastchart_sum_add(&sum_close_scaled, new_scaled);
                        fastchart_sum_add(&sum_close_scaled, -drop_scaled);
                        fastchart_sum_add(&sum_close_residual, new_residual);
                        fastchart_sum_add(&sum_close_residual, -drop_residual);
                    }
                    double value = fastchart_sum_value(&sum_weighted_scaled)
                        / denom * close_scale
                        + fastchart_sum_value(&sum_weighted_residual) / denom;
                    int x = fastchart_x_time_to_pixel(&price_pane,
                                                      candles[i].ts, t_min, t_max);
                    int y = fastchart_y_to_pixel(value, &yrange, &price_pane);
                    if (has_prev) {
                        fastchart_target_line(t, prev_x, prev_y, x, y,
                                              color, 2, FASTCHART_DASH_SOLID);
                    }
                    prev_x = x; prev_y = y; has_prev = 1;
                }
            } else {
                fastchart_sum sum_scaled = {0}, sum_residual = {0};
                for (int k = 0; k < period; k++) {
                    double scaled, residual;
                    fastchart_stock_close_parts(
                        candles[k].close, close_scale, &scaled, &residual);
                    fastchart_sum_add(&sum_scaled, scaled);
                    fastchart_sum_add(&sum_residual, residual);
                }
                for (int i = period - 1; i < n; i++) {
                    if (i >= period) {
                        double new_scaled, new_residual;
                        double drop_scaled, drop_residual;
                        fastchart_stock_close_parts(
                            candles[i].close, close_scale,
                            &new_scaled, &new_residual);
                        fastchart_stock_close_parts(
                            candles[i - period].close, close_scale,
                            &drop_scaled, &drop_residual);
                        /* Keep cancellation separate from the incoming value. */
                        fastchart_sum_add(&sum_scaled, new_scaled);
                        fastchart_sum_add(&sum_scaled, -drop_scaled);
                        fastchart_sum_add(&sum_residual, new_residual);
                        fastchart_sum_add(&sum_residual, -drop_residual);
                    }
                    double value = fastchart_sum_value(&sum_scaled)
                        / period * close_scale
                        + fastchart_sum_value(&sum_residual) / period;
                    int x = fastchart_x_time_to_pixel(&price_pane,
                                                      candles[i].ts, t_min, t_max);
                    int y = fastchart_y_to_pixel(value, &yrange, &price_pane);
                    if (has_prev) {
                        fastchart_target_line(t, prev_x, prev_y, x, y,
                                              color, 2, FASTCHART_DASH_SOLID);
                    }
                    prev_x = x; prev_y = y; has_prev = 1;
                }
            }
        }
    }

    /* Price overlays share the candle pane and its Y range. */
    for (int o = 0; o < self->overlay_count; o++) {
        fastchart_price_overlay *ov = &self->overlays[o];
        int color = ov->color_rgb >= 0
            ? fastchart_target_color_rgb(t, ov->color_rgb)
            : pal.series[(self->sma_count + o + 1) % FASTCHART_PALETTE_SERIES_N];
        if (ov->kind == FASTCHART_OVERLAY_BOLL) {
            /* Three lines: middle, upper, lower. The middle is the
             * SMA used to centre the bands and is drawn at full
             * weight; upper/lower share the same colour at thinner
             * stroke. NaN warm-up region is broken correctly. */
            const double *lines[3] = { ov->a, ov->b, ov->c };
            for (int s_idx = 0; s_idx < 3 && lines[s_idx]; s_idx++) {
                int thickness = s_idx == 0 ? 2 : 1;
                int prev_x = 0, prev_y = 0, has_prev = 0;
                for (int i = 0; i < ov->n; i++) {
                    if (isnan(lines[s_idx][i])) { has_prev = 0; continue; }
                    int x = fastchart_x_time_to_pixel(&price_pane,
                                                      candles[i].ts, t_min, t_max);
                    int y = fastchart_y_to_pixel(lines[s_idx][i], &yrange, &price_pane);
                    if (has_prev) {
                        fastchart_target_line(t, prev_x, prev_y, x, y,
                                              color, thickness, FASTCHART_DASH_SOLID);
                    }
                    prev_x = x; prev_y = y; has_prev = 1;
                }
            }
        } else if (ov->kind == FASTCHART_OVERLAY_PSAR) {
            for (int i = 0; i < ov->n; i++) {
                if (isnan(ov->a[i])) continue;
                int x = fastchart_x_time_to_pixel(&price_pane,
                                                  candles[i].ts, t_min, t_max);
                int y = fastchart_y_to_pixel(ov->a[i], &yrange, &price_pane);
                fastchart_target_ellipse(t, x, y, 2, 2, color, 1, 0);
            }
        } else if (ov->kind == FASTCHART_OVERLAY_VWAP) {
            int prev_x = 0, prev_y = 0, has_prev = 0;
            for (int i = 0; i < ov->n; i++) {
                if (isnan(ov->a[i])) { has_prev = 0; continue; }
                int x = fastchart_x_time_to_pixel(&price_pane,
                                                  candles[i].ts, t_min, t_max);
                int y = fastchart_y_to_pixel(ov->a[i], &yrange, &price_pane);
                if (has_prev) {
                    fastchart_target_line(t, prev_x, prev_y, x, y,
                                          color, 2, FASTCHART_DASH_SOLID);
                }
                prev_x = x; prev_y = y; has_prev = 1;
            }
        } else if (ov->kind == FASTCHART_OVERLAY_ZIGZAG) {
            /* Pivot line: NaN marks non-pivot bars, so connect each
             * pivot to the next WITHOUT breaking across the gaps. */
            int prev_x = 0, prev_y = 0, has_prev = 0;
            for (int i = 0; i < ov->n; i++) {
                if (isnan(ov->a[i])) continue;
                int x = fastchart_x_time_to_pixel(&price_pane,
                                                  candles[i].ts, t_min, t_max);
                int y = fastchart_y_to_pixel(ov->a[i], &yrange, &price_pane);
                if (has_prev) {
                    fastchart_target_line(t, prev_x, prev_y, x, y,
                                          color, 2, FASTCHART_DASH_SOLID);
                }
                prev_x = x; prev_y = y; has_prev = 1;
            }
        }
    }

    /* Volume pane: filled bars from baseline up. Default color
     * tracks candle direction (up-day green, down-day red) but the
     * setVolumeColors() override wins when present. */
    if (show_volume && v_max > 0) {
        int baseline = volume_pane.y1;
        int vh = volume_pane.y1 - volume_pane.y0;
        int bw = candle_w;
        int half_bw = bw / 2;
        if (half_bw < 1) half_bw = 1;

        int *vol_colors = NULL;
        if (self->volume_colors && self->volume_colors_count > 0) {
            int vcn = self->volume_colors_count;
            vol_colors = ecalloc((size_t)vcn, sizeof(int));
            for (int i = 0; i < vcn; i++) {
                int c = self->volume_colors[i];
                vol_colors[i] = (c >= 0) ? fastchart_target_color_rgb(t, c) : -1;
            }
        }

        int vcn = self->volume_colors_count;
        for (int i = 0; i < n; i++) {
            if (!candles[i].has_volume) continue;
            int x = fastchart_x_time_to_pixel(&volume_pane,
                                              candles[i].ts, t_min, t_max);
            /* Normalize before scaling: a raw volume near DBL_MAX makes
             * vh * volume overflow to Inf, and (int)Inf is UB. */
            double vfrac = candles[i].volume / v_max;
            if (!isfinite(vfrac)) vfrac = 0.0;
            else if (vfrac < 0.0) vfrac = 0.0;
            else if (vfrac > 1.0) vfrac = 1.0;
            int top = baseline - (int)((double)vh * vfrac);

            int color = candles[i].close >= candles[i].open ? pal.up : pal.down;
            if (vol_colors && i < vcn && vol_colors[i] >= 0) color = vol_colors[i];

            int x0 = x - half_bw;
            int x1 = x + half_bw;
            int y0 = top;
            int y1 = baseline - 1;
            fastchart_target_rect(t, x0, y0, x1 - x0 + 1, y1 - y0 + 1,
                                  color, 1, 0);
        }
        if (vol_colors) efree(vol_colors);
    }

    /* Indicator panes. Each pane has its own y-range computed from
     * the supplied values (bounded by optional 'min' and 'max' from
     * the opts dict). Drawn as a 2px line; reference line if
     * configured; pane name in the top-left corner. */
    if (n_indicator_panes > 0) {
        double base = self->font_size > 0 ? self->font_size : FASTCHART_DEFAULT_FONT_SIZE;
        double size = fastchart_resolve_font_size(
            (fastchart_obj *)self, FC_FONT_LABEL, base);
        const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);

        for (int slot = 0; slot < n_indicator_panes; slot++) {
            fastchart_indicator_pane *pane = &self->indicator_panes[slot];
            if (!pane->values || pane->value_count == 0) continue;

            /* Multi-series pane (MACD, Stochastic): pmin/pmax must
             * span all populated series so the layout fits each line.
             * The histogram series (when set) also contributes to
             * the y-range. */
            const double *all_series[3] = { pane->values, pane->values2, pane->values3 };
            int valid = 0;
            double pmin = 0, pmax = 0;
            int upto = pane->value_count < n ? pane->value_count : n;
            for (int s = 0; s < 3; s++) {
                if (!all_series[s]) continue;
                for (int i = 0; i < upto; i++) {
					double d = all_series[s][i];
					if (!isfinite(d)) continue;
                    fastchart_range_update(d, &pmin, &pmax, &valid);
                }
            }
            if (!valid) continue;
            /* Histogram bars start at 0, so the axis has to reach it. */
            if (pane->values3 && pane->histogram_third) {
                fastchart_range_update(0.0, &pmin, &pmax, &valid);
            }
            if (pane->has_min) pmin = pane->min;
            if (pane->has_max) pmax = pane->max;

            fastchart_value_range pr;
            fastchart_value_range_compute(pmin, pmax, 4, &pr);

            int color = pane->has_color
                ? fastchart_target_color_rgb(t, pane->color_rgb)
                : pal.series[(slot + 4) % FASTCHART_PALETTE_SERIES_N];

            if (pane->has_reference &&
                fastchart_value_on_axis(pane->reference, &pr)) {
                int ry = fastchart_y_to_pixel(pane->reference, &pr, &indicator_panes[slot]);
                fastchart_target_line(t,
                    indicator_panes[slot].x0 + 1, ry,
                    indicator_panes[slot].x1 - 1, ry,
                    pal.grid, 1, FASTCHART_DASH_DASHED);
            }

            /* Histogram (third series) drawn FIRST so the line series
             * sit on top. Bars span baseline 0 to value, half-cell
             * wide. Per-bar colour: pal.up if value >= 0, pal.down
             * otherwise, the conventional MACD histogram. */
            if (pane->values3 && pane->histogram_third) {
                int baseline_y = fastchart_y_to_pixel(0.0, &pr, &indicator_panes[slot]);
                int span = indicator_panes[slot].x1 - indicator_panes[slot].x0;
                int bar_w = (n > 1) ? (int)((double)span / (double)(n + 1) * 0.6) : 4;
                if (bar_w < 1) bar_w = 1;
                if (bar_w > 10) bar_w = 10;
                int half_bw = bar_w / 2;
                for (int i = 0; i < upto; i++) {
                    if (isnan(pane->values3[i])) continue;
                    int x = fastchart_x_time_to_pixel(&indicator_panes[slot],
                                                      candles[i].ts, t_min, t_max);
                    int y = fastchart_y_to_pixel(pane->values3[i], &pr, &indicator_panes[slot]);
                    int top = y < baseline_y ? y : baseline_y;
                    int bot = y > baseline_y ? y : baseline_y;
                    int hcol = pane->values3[i] >= 0 ? pal.up : pal.down;
                    fastchart_target_rect(t, x - half_bw, top,
                                          2 * half_bw + 1, bot - top + 1,
                                          hcol, 1, 0);
                }
            }

            for (int s_idx = 0; s_idx < 3; s_idx++) {
                const double *vals = all_series[s_idx];
                if (!vals) continue;
                if (s_idx == 2 && pane->histogram_third) continue;
                int line_color = color;
                if (s_idx == 1) {
                    line_color = pane->color2_rgb >= 0
                        ? fastchart_target_color_rgb(t, pane->color2_rgb)
                        : pal.series[(slot + 5) % FASTCHART_PALETTE_SERIES_N];
                } else if (s_idx == 2) {
                    line_color = pane->color3_rgb >= 0
                        ? fastchart_target_color_rgb(t, pane->color3_rgb)
                        : pal.series[(slot + 6) % FASTCHART_PALETTE_SERIES_N];
                }
                int prev_x = 0, prev_y = 0;
                int has_prev = 0;
                for (int i = 0; i < upto; i++) {
                    if (isnan(vals[i])) { has_prev = 0; continue; }
                    int x = fastchart_x_time_to_pixel(&indicator_panes[slot],
                                                      candles[i].ts, t_min, t_max);
                    int y = fastchart_y_to_pixel(vals[i], &pr, &indicator_panes[slot]);
                    if (has_prev) {
                        fastchart_target_line(t, prev_x, prev_y, x, y,
                                              line_color, 2, FASTCHART_DASH_SOLID);
                    }
                    prev_x = x;
                    prev_y = y;
                    has_prev = 1;
                }
            }

            if (font && pane->name) {
                fastchart_text_draw(t, font, size * 0.9, color,
                    indicator_panes[slot].x0 + 6,
                    indicator_panes[slot].y0 + (int)(size * 1.1),
                    FASTCHART_ALIGN_LEFT, pane->name, NULL, 0);
            }
        }
    }

    /* Combo overlays draw onto the price pane using the price y
     * range. Allocate a flat timestamps array since the helper
     * walks a contiguous long[] rather than the candle struct. */
    {
        zend_long *ts_arr = ecalloc((size_t)n, sizeof(zend_long));
        for (int i = 0; i < n; i++) ts_arr[i] = candles[i].ts;
        fastchart_draw_overlays_time(t, (fastchart_obj *)self, &price_pane, &pal, &yrange,
                                      t_min, t_max, ts_arr, n);
        efree(ts_arr);
    }

    /* Annotations: only Y annotations apply within the price pane;
     * X annotations apply across the whole chart. */
    fastchart_draw_h_annotations(t, (fastchart_obj *)self, &price_pane, &pal, &yrange);
    fastchart_draw_v_annotations_time(t, (fastchart_obj *)self, &plot, &pal, t_min, t_max);

    if (sma_count > 0) {
        int legend_colors[FASTCHART_MAX_SMA];
        const char *legend_labels[FASTCHART_MAX_SMA];
        char *legend_label_storage = ecalloc((size_t)sma_count, 16);
        for (int s = 0; s < sma_count; s++) {
            legend_colors[s] = pal.series[s % FASTCHART_PALETTE_SERIES_N];
            char *slot = legend_label_storage + s * 16;
            const char *kind = "SMA";
            if (sma_types[s] == FASTCHART_MA_EMA) kind = "EMA";
            else if (sma_types[s] == FASTCHART_MA_WMA) kind = "WMA";
            snprintf(slot, 16, "%s(%d)", kind, sma_periods[s]);
            legend_labels[s] = slot;
        }
        fastchart_draw_legend(t, (fastchart_obj *)self, &price_pane, &pal,
                              sma_count, legend_colors, legend_labels);
        efree(legend_label_storage);
    }

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);

    /* IconPlot: x is a unix timestamp (mapped via the candle time
     * range), y is a price (mapped via the price pane Y range). Drawn
     * after MA overlays so icons don't get hidden by trend lines. */
    if (self->icons && self->n_icons > 0) {
        for (int i = 0; i < self->n_icons; i++) {
            const fastchart_icon *ic = &self->icons[i];
            /* addIconAt rejects only NaN/Inf; a finite-but-huge x would
             * make the zend_long cast UB. Clamp like fastchart_axis.c
             * does; out-of-range icons are off-plot either way. */
            double ts_d = ic->x;
            if (ts_d < (double)ZEND_LONG_MIN) ts_d = (double)ZEND_LONG_MIN;
            else if (ts_d > FASTCHART_LONG_MAX_AS_DOUBLE) ts_d = FASTCHART_LONG_MAX_AS_DOUBLE;
            zend_long ts = (zend_long)ts_d;
            int px = fastchart_x_time_to_pixel(&price_pane, ts, t_min, t_max);
            int py = fastchart_y_to_pixel(ic->y, &yrange, &price_pane);
            fastchart_blit_icon(t, ic, px, py);
        }
    }
#undef baseT
    return 0;
}
