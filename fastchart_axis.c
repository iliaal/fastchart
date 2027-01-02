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

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "php_fastchart.h"
#include "fastchart_axis.h"
#include "fastchart_palette.h"
#include "fastchart_text.h"
#include "fastchart_effects.h"
#include "fastchart_target.h"

/* Portable thread-safe gmtime + UTC mktime. POSIX provides
 * gmtime_r and timegm; MSVC ships gmtime_s (arg order swapped)
 * and _mkgmtime. Wrap so the rest of the file stays uniform.
 * Returns false when the timestamp can't be broken down (year
 * overflows struct tm's int tm_year); on failure *out is left
 * indeterminate, so callers must not read it. */
static inline bool fc_gmtime(time_t t, struct tm *out)
{
#if defined(_WIN32) && !defined(__MINGW32__)
    return gmtime_s(out, &t) == 0;
#else
    return gmtime_r(&t, out) != NULL;
#endif
}

static inline time_t fc_timegm(struct tm *tm)
{
#if defined(_WIN32) && !defined(__MINGW32__)
    return _mkgmtime(tm);
#else
    return timegm(tm);
#endif
}

/* Layout constants use a 96-DPI baseline. Vector targets keep that scale;
 * physical raster dimensions carry the requested DPI. */
#define MARGIN_RIGHT_PAD       12
#define MARGIN_TOP_PAD          8
#define MARGIN_BOTTOM_PAD      10
#define MARGIN_LEFT_PAD         8
#define TICK_MARK_LEN_PX        4
#define Y_LABEL_PADDING_PX      6
#define X_LABEL_PADDING_PX      6
#define TITLE_PADDING_BELOW_PX 10

static inline double chart_dpi_scale(const fastchart_obj *chart,
                                      const fastchart_target_t *t)
{
    /* Every vector target is DPI-invariant (both from_svg and from_pdf
     * stamp dpi = 96 and document why); only the raster path scales
     * margins with the physical pixel density. Scaling PDF margins
     * while its page and font sizes stay logical inflated the reserved
     * margins 2x at setDpi(200). */
    if (t && (t->kind == FASTCHART_TARGET_SVG ||
              t->kind == FASTCHART_TARGET_PDF)) return 1.0;
    return chart->dpi > 96 ? (double)chart->dpi / 96.0 : 1.0;
}

#define DPI_PX(chart, t, value) ((int)((value) * chart_dpi_scale((chart), (t)) + 0.5))
#define TICK_MARK_LEN(chart, t)        DPI_PX((chart), (t), TICK_MARK_LEN_PX)
#define Y_LABEL_PADDING(chart, t)      DPI_PX((chart), (t), Y_LABEL_PADDING_PX)
#define X_LABEL_PADDING(chart, t)      DPI_PX((chart), (t), X_LABEL_PADDING_PX)
#define TITLE_PADDING_BELOW(chart, t)  DPI_PX((chart), (t), TITLE_PADDING_BELOW_PX)

int fastchart_zval_to_double(zval *zv, double *out)
{
    /* A value pulled from a user array can be an IS_REFERENCE wrapper
     * (e.g. the array was walked with `foreach ($a as &$v)`); deref so
     * the scalar check sees the referenced number, not the reference. */
    ZVAL_DEREF(zv);
    switch (Z_TYPE_P(zv)) {
        case IS_DOUBLE:
            if (!isfinite(Z_DVAL_P(zv))) return -1;
            *out = Z_DVAL_P(zv);
            return 0;
        case IS_LONG:
            *out = (double)Z_LVAL_P(zv);
            return 0;
        default:
            return -1;
    }
}

/* zend_long is int64_t on 64-bit and int32_t on 32-bit (regardless of
 * how the platform sizes `long`; Windows LLP64 has 32-bit `long` with
 * 64-bit zend_long). Take and return zend_long so timestamps past
 * 2038 round-trip correctly on every PHP-supported platform. */
int fastchart_zval_to_long(zval *zv, zend_long *out)
{
    ZVAL_DEREF(zv);
    switch (Z_TYPE_P(zv)) {
        case IS_LONG:
            *out = Z_LVAL_P(zv);
            return 0;
        case IS_DOUBLE: {
            double d = Z_DVAL_P(zv);
            if (!isfinite(d) ||
                d < (double)ZEND_LONG_MIN || d > FASTCHART_LONG_MAX_AS_DOUBLE) {
                return -1;
            }
            *out = (zend_long)d;
            return 0;
        }
        default:
            return -1;
    }
}

/* Roles map to three buckets: title (title_font_*), axis tick + axis
 * title + xaxis/yaxis/xtitle/ytitle (axis_font_*), and label/annotation
 * (label_font_*). Anything unset falls through to the chart-wide
 * font_path / FASTCHART_DEFAULT_FONT_SIZE.
 *
 * Setters validate the path against open_basedir at the time the user
 * calls them, but draw() runs arbitrarily later. open_basedir can be
 * narrowed via ini_set() between the setter and the render, so the
 * resolver re-checks before the target opens the path through a PHP
 * stream and retains the bytes for FreeType. On a runtime narrowing,
 * fall through to the default font_path or NULL. */
static const char *check_font_path(const zend_string *path)
{
    if (!path) return NULL;
    const char *s = ZSTR_VAL(path);
    if (php_check_open_basedir_ex(s, /*warn=*/0) != 0) return NULL;
    return s;
}

const char *fastchart_resolve_font(fastchart_obj *chart,
                                   fastchart_font_role role)
{
    /* Per-draw cache: invalidated by fastchart_compute_layout at the
     * top of each renderer. First call after invalidation runs the
     * full resolution + open_basedir checks; subsequent calls within
     * the same render hit the cached path for free. */
    if (chart->font_cache_valid) {
        return chart->font_cache_path[(int)role];
    }
    const char *p;
    const char *resolved[FC_FONT_ROLE_COUNT];
    const char *fallback = check_font_path(chart->font_path);
    if ((p = check_font_path(chart->title_font_path)) == NULL) p = fallback;
    resolved[FC_FONT_TITLE] = p;
    if ((p = check_font_path(chart->axis_font_path)) == NULL) p = fallback;
    resolved[FC_FONT_AXIS] = p;
    if ((p = check_font_path(chart->label_font_path)) == NULL) p = fallback;
    resolved[FC_FONT_LABEL] = p;
    resolved[FC_FONT_ANNOTATION] = resolved[FC_FONT_LABEL];
    for (int i = 0; i < FC_FONT_ROLE_COUNT; i++) {
        chart->font_cache_path[i] = resolved[i];
    }
    chart->font_cache_valid = true;
    return chart->font_cache_path[(int)role];
}

double fastchart_resolve_font_size(fastchart_obj *chart,
                                   fastchart_font_role role,
                                   double base_default)
{
    double sz = base_default;
    switch (role) {
        case FC_FONT_TITLE:
            if (chart->title_font_size > 0) sz = chart->title_font_size;
            break;
        case FC_FONT_AXIS:
            if (chart->axis_font_size > 0) sz = chart->axis_font_size;
            break;
        case FC_FONT_LABEL: case FC_FONT_ANNOTATION:
            if (chart->label_font_size > 0) sz = chart->label_font_size;
            break;
        case FC_FONT_ROLE_COUNT:
            break;  /* sentinel; not a real role */
    }
    if (chart->thumbnail_mode) sz *= 0.6;
    return sz;
}

/* Catmull-Rom interpolation of one segment (p1 -> p2) at parameter
 * t in [0, 1], with the surrounding control points p0 (or p1 if
 * none) and p3 (or p2 if none). */
void fastchart_catmull_point(int p0x, int p0y, int p1x, int p1y,
                             int p2x, int p2y, int p3x, int p3y,
                             double t, int *ox, int *oy)
{
    double t2 = t * t;
    double t3 = t2 * t;
    double x = 0.5 * ((2 * p1x) +
                      (-p0x + p2x) * t +
                      (2 * p0x - 5 * p1x + 4 * p2x - p3x) * t2 +
                      (-p0x + 3 * p1x - 3 * p2x + p3x) * t3);
    double y = 0.5 * ((2 * p1y) +
                      (-p0y + p2y) * t +
                      (2 * p0y - 5 * p1y + 4 * p2y - p3y) * t2 +
                      (-p0y + 3 * p1y - 3 * p2y + p3y) * t3);
    *ox = (int)(x + 0.5);
    *oy = (int)(y + 0.5);
}

static void polyline_pass(fastchart_target_t *t, fastchart_obj *chart,
                          const fastchart_pt *pts, int n,
                          int color_handle, int thickness, int dash,
                          int aa_gd_color)
{
    (void)aa_gd_color;
    int i = 0;
    while (i < n) {
        while (i < n && !pts[i].valid) i++;
        int start = i;
        while (i < n && pts[i].valid) i++;
        int end = i;
        int run_n = end - start;
        if (run_n < 2) continue;

        fastchart_point_t *run;
        int cap;
        if (chart->line_interpolation == FASTCHART_INTERP_SMOOTH) {
            cap = 1 + 20 * (run_n - 1);
        } else if (chart->line_interpolation == FASTCHART_INTERP_STEP_AFTER ||
                   chart->line_interpolation == FASTCHART_INTERP_STEP_BEFORE) {
            cap = 1 + 2 * (run_n - 1);
        } else {
            cap = run_n;
        }
        run = emalloc((size_t)cap * sizeof(*run));
        int out = 0;
        run[out++] = (fastchart_point_t){ pts[start].x, pts[start].y };

        if (chart->line_interpolation == FASTCHART_INTERP_STEP_AFTER ||
            chart->line_interpolation == FASTCHART_INTERP_STEP_BEFORE) {
            bool after = (chart->line_interpolation == FASTCHART_INTERP_STEP_AFTER);
            for (int j = start + 1; j < end; j++) {
                int prev_x = pts[j - 1].x, prev_y = pts[j - 1].y;
                int cur_x = pts[j].x, cur_y = pts[j].y;
                run[out++] = after
                    ? (fastchart_point_t){ cur_x, prev_y }
                    : (fastchart_point_t){ prev_x, cur_y };
                run[out++] = (fastchart_point_t){ cur_x, cur_y };
            }
        } else if (chart->line_interpolation == FASTCHART_INTERP_SMOOTH) {
            for (int j = start; j < end - 1; j++) {
                int p0i = (j > start) ? j - 1 : j;
                int p3i = (j + 2 < end) ? j + 2 : j + 1;
                int dx = pts[j + 1].x - pts[j].x;
                int dy = pts[j + 1].y - pts[j].y;
                if (dx < 0) dx = -dx;
                if (dy < 0) dy = -dy;
                int subdiv = (dx + dy) / 4;
                if (subdiv < 2)  subdiv = 2;
                if (subdiv > 20) subdiv = 20;
                for (int k = 1; k <= subdiv; k++) {
                    double tt = (double)k / (double)subdiv;
                    int x, y;
                    fastchart_catmull_point(pts[p0i].x, pts[p0i].y,
                                  pts[j].x,   pts[j].y,
                                  pts[j + 1].x, pts[j + 1].y,
                                  pts[p3i].x, pts[p3i].y,
                                  tt, &x, &y);
                    run[out++] = (fastchart_point_t){ x, y };
                }
            }
        } else {
            for (int j = start + 1; j < end; j++) {
                run[out++] = (fastchart_point_t){ pts[j].x, pts[j].y };
            }
        }

        fastchart_target_polyline(t, run, out, color_handle, thickness, dash);
        efree(run);
    }
}

void fastchart_draw_polyline(fastchart_target_t *t, fastchart_obj *chart,
                             const fastchart_pt *pts, int n,
                             int color, int thickness, bool antialiased)
{
    if (n < 2) return;
    int dash = (chart->line_style == FASTCHART_LINE_DOTTED)
                   ? FASTCHART_DASH_DOTTED
             : (chart->line_style == FASTCHART_LINE_DASHED)
                   ? FASTCHART_DASH_DASHED
                   : FASTCHART_DASH_SOLID;

    (void)antialiased;
    polyline_pass(t, chart, pts, n, color, thickness, dash, -1);
}

void fastchart_draw_marker(fastchart_target_t *t, int x, int y,
                           int style, int size, int color)
{
    if (style == FASTCHART_MARKER_NONE || size <= 0) return;
    int half = size / 2;
    if (half < 1) half = 1;

    switch (style) {
        case FASTCHART_MARKER_CIRCLE:
            fastchart_target_ellipse(t, x, y, size / 2, size / 2,
                                     color, 1, 0);
            break;
        case FASTCHART_MARKER_SQUARE:
            fastchart_target_rect(t, x - half, y - half,
                                  (x + half) - (x - half) + 1,
                                  (y + half) - (y - half) + 1,
                                  color, 1, 0);
            break;
        case FASTCHART_MARKER_DIAMOND: {
            fastchart_point_t pts[4] = {
                { x,        y - half },
                { x + half, y        },
                { x,        y + half },
                { x - half, y        },
            };
            fastchart_target_polygon(t, pts, 4, color, 1, 0);
            break;
        }
        case FASTCHART_MARKER_CROSS:
            fastchart_target_line(t, x - half, y - half, x + half, y + half,
                                  color, 2, FASTCHART_DASH_SOLID);
            fastchart_target_line(t, x - half, y + half, x + half, y - half,
                                  color, 2, FASTCHART_DASH_SOLID);
            break;
        case FASTCHART_MARKER_PLUS:
            fastchart_target_line(t, x - half, y, x + half, y,
                                  color, 2, FASTCHART_DASH_SOLID);
            fastchart_target_line(t, x, y - half, x, y + half,
                                  color, 2, FASTCHART_DASH_SOLID);
            break;
        default:
            break;
    }
}

void fastchart_begin_render(fastchart_obj *chart, fastchart_target_t *t)
{
    /* Invalidate before any render work: open_basedir may narrow between
     * draws, and shadow handles belong to the current target. */
    chart->font_cache_valid = false;
    chart->shadow_color_valid = false;

    (void)chart;
    (void)t;
}

bool fastchart_apply_plot_rect(const fastchart_obj *chart,
                               int *x0, int *y0, int *x1, int *y1)
{
    if (!chart->has_plot_rect) return false;
	int max_x = chart->width > 0 ? (int)chart->width - 1 : 0;
	int max_y = chart->height > 0 ? (int)chart->height - 1 : 0;

	*x0 = chart->plot_x0 < 0 ? 0
		: (chart->plot_x0 > max_x ? max_x : chart->plot_x0);
	*y0 = chart->plot_y0 < 0 ? 0
		: (chart->plot_y0 > max_y ? max_y : chart->plot_y0);
	*x1 = chart->plot_x1 < 0 ? 0
		: (chart->plot_x1 > max_x ? max_x : chart->plot_x1);
	*y1 = chart->plot_y1 < 0 ? 0
		: (chart->plot_y1 > max_y ? max_y : chart->plot_y1);
    return true;
}

void fastchart_compute_layout(fastchart_obj *chart, fastchart_target_t *t,
                              int has_y_axis, int has_x_axis,
                              const char *const *cat_y_labels,
                              int n_cat_y_labels,
                              fastchart_rect *out_plot)
{
    fastchart_compute_layout_ex(chart, t, has_y_axis, has_x_axis,
                                cat_y_labels, n_cat_y_labels,
                                (const char *const *)chart->category_labels,
                                chart->n_category_labels, NULL, out_plot);
}

/* Width of the widest tick label of `range`. */
static int widest_tick_label(fastchart_target_t *t, const fastchart_obj *chart,
                             const char *font, double size,
                             const zend_string *format,
                             const fastchart_value_range *range)
{
    if (!range || !font) return 0;
    int widest = 0;
    /* The drawer formats these labels again and pays for them then. */
    fastchart_label_budget budget = t->tick_labels;
    for (int i = 0; i < range->n_ticks; i++) {
        char *label = fastchart_format_axis_label(t, chart, format,
                                                  range->ticks[i], range);
        if (!label) break;
        int w = 0;
        if (fastchart_text_measure(t, font, size, label, &w, NULL, NULL, 0) == 0
            && w > widest) {
            widest = w;
        }
        efree(label);
    }
    t->tick_labels = budget;
    return widest;
}

int fastchart_tick_label_width(fastchart_target_t *t,
                               const fastchart_obj *chart,
                               const char *font, double size,
                               const zend_string *format,
                               const fastchart_value_range *range, int min_w)
{
    int widest = widest_tick_label(t, chart, font, size, format, range);
    /* A label wider than this would squeeze out the plot. */
    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    if (widest > W / 3) widest = W / 3;
    return widest > min_w ? widest : min_w;
}

int fastchart_later_lines_height(fastchart_target_t *t, const char *font,
                                 double size, const char *text)
{
    int lines = 0, seen = 0, one = 0, two = 0;
    for (; *text; text++) {
        if (*text == '\n') seen++;
        else lines = seen;
    }
    if (lines == 0
        || fastchart_text_measure(t, font, size, "x", NULL, &one, NULL, 0) != 0
        || fastchart_text_measure(t, font, size, "x\nx", NULL, &two, NULL, 0) != 0) {
        return 0;
    }
    return lines * (two - one);
}

int fastchart_extra_lines_height(fastchart_target_t *t, const char *font,
                                 double size, const char *text)
{
    return t->label_layout.no_room ? 0 : fastchart_later_lines_height(t, font, size, text);
}

char *fastchart_join_lines(const char *text)
{
    char *line = emalloc(strlen(text) + 1), *p = line;
    for (bool space = false; *text; text++) {
        if (*text == '\n') {
            space = p > line;
            continue;
        }
        if (space) *p++ = ' ';
        space = false;
        *p++ = *text;
    }
    *p = '\0';
    return line;
}

/* What the letters of a label cover, across its lines. */
typedef struct {
    int n;                  /* lines up to the last that isn't empty */
    int breaks;
    double inner;           /* from its first to its last line with no space between them */
    double above, below;    /* its first line, its last line */
    double highest, lowest; /* any line, for all of them on one */
} label_ink;

static label_ink measure_label_ink(const char *font, double size, const char *text,
                                   fastchart_ink **lines)
{
    label_ink ink = { .n = 1 };
    for (const char *p = text; *p; p++) {
        if (*p == '\n') ink.breaks++;
        else ink.n = ink.breaks + 1;
    }
    fastchart_ink *each = safe_emalloc(ink.breaks + 1, sizeof(*each), 0);
    for (int i = 0; i <= ink.breaks; i++) {
        size_t len = strcspn(text, "\n");
        each[i] = fastchart_text_ink(font, size, text, len);
        ink.highest = fmax(ink.highest, each[i].above);
        ink.lowest = fmax(ink.lowest, each[i].below);
        if (i > 0 && i < ink.n) ink.inner += each[i - 1].below + each[i].above;
        text += len + 1;
    }
    ink.above = each[0].above;
    ink.below = each[ink.n - 1].below;
    if (lines) *lines = each;
    else efree(each);
    return ink;
}

/* The shortest way off its tick, by at most `limit`, for a label that has to go
 * right by `least` or more and can by `most`. */
static double label_shift(double least, double most, double limit)
{
    double shift = least > most ? (least + most) / 2 : least > 0 ? least : fmin(most, 0);
    return fmax(-limit, fmin(shift, limit));
}

void fastchart_label_fit_free(fastchart_label_fit *fit)
{
    if (fit->offsets) efree(fit->offsets);
    if (fit->line) efree(fit->line);
    fit->offsets = NULL;
    fit->line = NULL;
}

void fastchart_fit_label(int angle, const char *font, double size,
                         const char *text, int more, int longest, double part,
                         double gap_before, double gap_after, const char *next,
                         fastchart_label_fit *fit)
{
    double scale = angle == 45 ? 0.7071 : 1.0;
    fastchart_ink *lines;
    label_ink ink = measure_label_ink(font, size, text, &lines);
    double reach = fit->reach;    /* of the label before this one */
    fit->offsets = NULL;
    fit->line = NULL;
    fit->length = 0;
    fit->shift = 0;
    fit->span = more;
    fit->reach = (1 - part) * more + ink.below;
    if (ink.n == 1) goto done;
    if (fit->join) longest = INT_MAX;

    bool same = gap_before == FASTCHART_GAP_SAME;
    /* Without a label before it, it reaches as far as it does alone. */
    double before = part * more + ink.above + 1, after = INFINITY;
    double at_most = fmax(gap_before, gap_after) * scale / 3;
    if (part == 0) before += at_most;    /* nothing on its left at all */
    bool spare = false;    /* the next label leaves room for more of this one */
    if (same) {
        before = after = INFINITY;
    } else {
        if (gap_before > 0) before = gap_before * scale - reach;
        if (gap_after > 0 && next) {
            label_ink other = measure_label_ink(font, size, next, NULL);
            double room = gap_after * scale;
            bool fits = other.inner + other.above + other.below <= room + 0.5 * other.n;
            after = room - (fits && !fit->join ? part * other.inner + other.above : other.highest);
            spare = ink.inner + ink.above + ink.below + other.inner + other.above + other.below <= 2 * room;
        }
    }
    double total = !same ? before + after : gap_after > 0 ? gap_after * scale : INFINITY;
    /* A label at the end of a row looks like the others, as if there were
     * another like it on that side. */
    double end = INFINITY;
    if (!same && (gap_before > 0) != (gap_after > 0)) {
        double inside = fmax(gap_before, gap_after) * scale - ink.above - ink.below;
        end = fmax(ink.inner, ink.inner + (inside - ink.inner) * (ink.n - 1) / ink.n);
        if (inside >= more + 1) end = INFINITY;
    }
    if (!fit->join && more <= end && part * more + ink.above + 1 <= before && fit->reach + 1 <= after
        && more + ink.above + ink.below + 1 <= total) goto done;

    /* The span it can have at its tick, and if it moves off it a little. */
    double most = total - ink.above - ink.below;
    if (part > 0) most = fmin(most, (before - ink.above) / part);
    if (part < 1) most = fmin(most, (after - ink.below) / (1 - part));
    double span;
    if (most >= ink.inner && !fit->join) {
        span = ink.inner + (most - ink.inner) * (ink.n - 1) / ink.n;
        span = fmin(span, fmin(more, end));
    } else {
        double short_by = ink.inner + ink.above + ink.below - total;
        if (!same && !spare) {
            short_by = ink.inner + ink.above + ink.below
                - (gap_before > 0 ? gap_before : gap_after) * scale;
        }
        span = ink.inner;
        if (short_by > 0) span -= fmin(short_by / ink.n, 0.5) * (ink.n - 1);
        double least = part * span + ink.above - before;
        double highest = after - (1 - part) * span - ink.below;
        if (!same) fit->shift = label_shift(least, highest, at_most);
        if (fit->join || short_by > 0.1 || (!same && (least - fit->shift > 0.1 || fit->shift - highest > 0.1))) {
            double shift = fit->shift;
            fit->line = fastchart_join_lines(text);
            fit->length = (int)ceil(fastchart_text_ink(font, size, fit->line, strlen(fit->line)).width);
            if (fit->length <= longest) {
                fit->span = 0;
                if (!same) fit->shift = label_shift(ink.highest - before, after - ink.lowest, at_most);
                fit->reach = ink.lowest + fit->shift;
                goto done;
            }
            efree(fit->line);
            fit->line = NULL;
            fit->length = 0;
            fit->shift = shift;
        }
    }
    double between = (span - ink.inner) / (ink.n - 1);
    fit->offsets = safe_emalloc(ink.breaks + 1, sizeof(*fit->offsets), 0);
    for (int i = ink.breaks; i >= ink.n - 1; i--) fit->offsets[i] = 0;
    for (int i = ink.n - 2; i >= 0; i--) {
        fit->offsets[i] = fit->offsets[i + 1] - lines[i + 1].above - lines[i].below - between;
    }
    fit->span = span;
    fit->reach = (1 - part) * span + ink.below + fit->shift;
done:
    efree(lines);
}

int fastchart_first_label_drop(fastchart_target_t *t, const fastchart_obj *chart,
                               const zend_string *y_format, const char *font,
                               double size, const char *text, int before)
{
    int more = fastchart_extra_lines_height(t, font, size, text);
    if (more == 0) return 0;
    int under = y_format
        ? fastchart_extra_lines_height(t, font, size, ZSTR_VAL(y_format)) : 0;
    if (chart->x_axis_label_angle == 45) {
        if (under == 0) return 0;
        /* Its first line ends left of the tick and runs down to the left. */
        fastchart_ink letters = fastchart_text_ink(font, size, "Hg", 2);
        int mark = TICK_MARK_LEN(chart, t);
        double end = before - 0.707 * more + mark + (int)(4 * chart_dpi_scale(chart, t));
        double top = mark + 2 + 0.707 * letters.above - 1.414 * letters.above
            + fmax(end, 0.707 * letters.above);
        double bottom = under + letters.above / 2 + letters.below + 3;
        return bottom > top ? (int)ceil(bottom - top) : 0;
    }
    double slant = 0;
    if (more + fastchart_text_line_height(t, font, size) <= before) return 0;
    for (const char *line = text; ; ) {
        size_t len = strcspn(line, "\n");
        fastchart_ink ink = fastchart_text_ink(font, size, line, len);
        if (ink.right - ink.width > slant) slant = ink.right - ink.width;
        if (!line[len]) break;
        line += len + 1;
    }
    return (int)ceil(slant) + under;
}

int fastchart_label_room_below(fastchart_target_t *t, int angle, const char *font,
                               double size, const char *text, int y)
{
    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    double length = fastchart_text_width(t, font, size, text);
    if (angle == 45) {
        length = 0.7072 * (length + fastchart_extra_lines_height(t, font, size, text)
                           + fastchart_text_line_height(t, font, size));
    }
    return length < H - 3 - y ? (int)(H - 3 - y - length) : 0;
}

/* What setXAxisLabelFormat() adds to the line with the number where rotated
 * labels are written on one line, 0 where they aren't. */
static int joined_format_width(const fastchart_obj *chart, const char *font,
                               double size, int more, int gap)
{
    const char *format = ZSTR_VAL(chart->x_axis_label_format);
    fastchart_label_fit fit = {0};
    fastchart_fit_label((int)chart->x_axis_label_angle, font, size, format, more, INT_MAX, 1,
                        FASTCHART_GAP_SAME, gap, NULL, &fit);
    int width = fit.length;
    fastchart_label_fit_free(&fit);
    const char *number = strchr(format, '%');
    if (width == 0 || !number) return width;
    while (number > format && number[-1] != '\n') number--;
    return width - (int)fastchart_text_ink(font, size, number, strcspn(number, "\n")).width;
}

/* Horizontal labels are capped to about 10. Rotated ones are narrow enough to
 * show up to about 30. setXLabelStride() multiplies on top of that. */
static int x_category_stride(const fastchart_obj *chart, int n)
{
    int max_visible = chart->x_axis_label_angle == 0 ? 10 : 30;
    int stride = n > max_visible + 2 ? (n + max_visible - 1) / max_visible : 1;
    return chart->x_label_stride > 1 ? stride * (int)chart->x_label_stride : stride;
}

/* Defined with the time axis drawer below, whose ticks and labels it measures. */
static int time_axis_margins(fastchart_target_t *t, const fastchart_obj *chart,
                             const char *font, double size, int label_h,
                             int more, const fastchart_time_range *range,
                             int *left, int *right, int *joined);

void fastchart_compute_layout_ex(fastchart_obj *chart, fastchart_target_t *t,
                                 int has_y_axis, int has_x_axis,
                                 const char *const *cat_y_labels,
                                 int n_cat_y_labels,
                                 const char *const *cat_x_labels,
                                 int n_cat_x_labels,
                                 const fastchart_axis_ranges *ranges,
                                 fastchart_rect *out_plot)
{
    int W, H;
    fastchart_target_get_dims(t, &W, &H);

    if (chart->has_plot_rect) {
		out_plot->x0 = 0;
		out_plot->y0 = 0;
		out_plot->x1 = W - 1;
		out_plot->y1 = H - 1;
		fastchart_apply_plot_rect(chart, &out_plot->x0, &out_plot->y0,
			&out_plot->x1, &out_plot->y1);
        return;
    }

    double dpi_scale = chart_dpi_scale(chart, t);
    int tick_mark_len = TICK_MARK_LEN(chart, t);
    int y_label_pad   = Y_LABEL_PADDING(chart, t);
    int x_label_pad   = X_LABEL_PADDING(chart, t);
    int title_pad     = TITLE_PADDING_BELOW(chart, t);

    int top    = DPI_PX(chart, t, MARGIN_TOP_PAD);
    int bottom = DPI_PX(chart, t, MARGIN_BOTTOM_PAD);
    int left   = DPI_PX(chart, t, MARGIN_LEFT_PAD);
    int right  = DPI_PX(chart, t, MARGIN_RIGHT_PAD);

    /* Each role is resolved through fastchart_resolve_font so the
     * draw-time open_basedir re-check fires before the path reaches
     * FreeType. Layout runs once per draw(), so the per-role
     * resolution cost is bounded. */
    const char *title_font = fastchart_resolve_font(chart, FC_FONT_TITLE);
    const char *axis_font  = fastchart_resolve_font(chart, FC_FONT_AXIS);
    double size = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    /* Per-role sizes: the draw paths honor set{Title,Axis}Font size
     * overrides via fastchart_resolve_font_size, so layout must reserve
     * with the same sizes. Measuring with the base size leaves an
     * oversized title clipping off-canvas and oversized axis labels
     * overrunning the reserved margins into the plot. */
    double title_size      = fastchart_resolve_font_size(chart, FC_FONT_TITLE, size * 1.4);
    double axis_size       = fastchart_resolve_font_size(chart, FC_FONT_AXIS,  size);
    double axis_title_size = fastchart_resolve_font_size(chart, FC_FONT_AXIS,  size * 1.1);

    /* Thumbnail mode suppresses every label / title / tick text, so
     * reserving margin for them just shrinks the plot for no reason.
     * Skip all label-driven reservations and let the plot fill the
     * canvas minus the small base padding constants. */
    bool labels_drawn = !chart->thumbnail_mode;
    fastchart_axis_ranges labeled = {0};
    if (ranges && (chart->tick_mode & FASTCHART_TICK_LABELS)) {
        if (chart->y_axis_visible) {
            labeled.y = ranges->y;
            labeled.y2 = ranges->y2;
        }
        if (chart->x_axis_visible) {
            labeled.x = ranges->x;
            labeled.time = ranges->time;
        }
    }

    int probe_w = 0, probe_h = 0;
    int probe_ok = (axis_font && fastchart_text_measure(t, axis_font, axis_size, "999999",
                                                        &probe_w, &probe_h, NULL, 0) == 0);

    if (labels_drawn && chart->title && ZSTR_LEN(chart->title) > 0 && title_font) {
        int th;
        if (fastchart_text_measure(t, title_font, title_size, ZSTR_VAL(chart->title),
                                   NULL, &th, NULL, 0) == 0) {
            top += th + title_pad;
        }
    }

    /* Y-axis: reserve room for the widest tick label. Numeric axes keep
     * at least a "999999" sample so layout is stable while labels fit it.
     * Categorical axes (horizontal-bar) measure the widest label, falling
     * back to the numeric probe if none can be measured. */
    if (labels_drawn && has_y_axis && probe_ok) {
        int y_label_w = fastchart_tick_label_width(
            t, chart, axis_font, axis_size, chart->y_axis_label_format,
            labeled.y, probe_w);
        if (cat_y_labels && n_cat_y_labels > 0 && axis_font) {
            /* Stride exactly like fastchart_draw_y_axis_categorical
             * (max_visible 20): only labels the drawer renders can clip,
             * so only those need measuring. */
            int stride = 1;
            if (n_cat_y_labels > 20 + 2)
                stride = (n_cat_y_labels + 20 - 1) / 20;
            int widest = 0;
            for (int i = 0; i < n_cat_y_labels; i += stride) {
                if (!cat_y_labels[i]) continue;
                int w = 0;
                if (fastchart_text_measure(t, axis_font, axis_size, cat_y_labels[i],
                                           &w, NULL, NULL, 0) == 0 && w > widest) {
                    widest = w;
                }
            }
            if (widest > y_label_w) y_label_w = widest;
        }
        left += y_label_w + tick_mark_len + y_label_pad;
    }

    /* Y-axis title: rotated 90deg on the left of the y-axis labels.
     * The title's height becomes its visible width after rotation. */
    if (labels_drawn && has_y_axis && chart->y_axis_title && axis_font) {
        int th;
        if (fastchart_text_measure(t, axis_font, axis_title_size, ZSTR_VAL(chart->y_axis_title),
                                   NULL, &th, NULL, 0) == 0) {
            left += th + (int)(8 * dpi_scale + 0.5);
        }
    }

    /* Secondary Y axis: mirror the left-side reservation on the
     * right edge. */
    if (labels_drawn && has_y_axis && chart->secondary_y && probe_ok) {
        int y2_w = fastchart_tick_label_width(
            t, chart, axis_font, axis_size, chart->y_axis_label_format,
            labeled.y2, probe_w);
        int th;
        /* The rotated title shares this strip with the tick labels. The
         * sample width usually leaves it room: widen only when it does not. */
        if (chart->y_axis_title2 && ZSTR_LEN(chart->y_axis_title2) > 0
            && fastchart_text_measure(t, axis_font, axis_title_size,
                                      ZSTR_VAL(chart->y_axis_title2),
                                      NULL, &th, NULL, 0) == 0) {
            int used = fastchart_tick_label_width(
                           t, chart, axis_font, axis_size,
                           chart->y_axis_label_format, labeled.y2, 0)
                     + th + (int)(8 * dpi_scale + 0.5);
            if (used > y2_w) y2_w = used;
        }
        right += y2_w + tick_mark_len + y_label_pad;
        /* The title's later lines run from the edge toward these labels. */
        int more = chart->y_axis_title2 ? fastchart_extra_lines_height(
            t, axis_font, axis_title_size, ZSTR_VAL(chart->y_axis_title2)) : 0;
        if (more > 0) {
            int title_w = MARGIN_LEFT_PAD + (int)axis_title_size + more
                        + fastchart_text_line_height(t, axis_font, axis_title_size) / 4;
            int labels_w = labeled.y2 ? fastchart_tick_label_width(
                               t, chart, axis_font, axis_size, chart->y_axis_label_format,
                               labeled.y2, 0)
                         + tick_mark_len + y_label_pad : 0;
            if (right < title_w + labels_w) right = title_w + labels_w;
        }
    } else if (labels_drawn && has_y_axis && has_x_axis && probe_ok
               && left > right * 2) {
        /* Anchor right margin at left / 2 (visual 2:1 ratio of left to
         * right). The bare MARGIN_RIGHT_PAD next to a full Y-axis
         * label reservation on the left read as visibly off-center;
         * this also gives the rightmost X-axis label half-extent
         * room to extend past plot.x1 without clipping the canvas. */
        right = left / 2;
    }

    /* Lines after an X label's first run below it. A rotated label's last
     * line is at the tick and the earlier ones are left of it. */
    int more = 0;
    int joined = 0;    /* the longest 45 degree label written on one line */
    int drop = 0;      /* how much lower the first label at 90 degrees starts */
    int n_categories = ranges && ranges->n_categories > 0
        ? ranges->n_categories : n_cat_x_labels;
    if (labels_drawn && has_x_axis && probe_ok && chart->x_axis_visible
        && (chart->tick_mode & FASTCHART_TICK_LABELS) && !t->label_layout.no_room) {
        if (ranges && (ranges->x || ranges->time)) {
            if (chart->x_axis_label_format) {
                more = fastchart_extra_lines_height(
                    t, axis_font, axis_size, ZSTR_VAL(chart->x_axis_label_format));
            }
        } else {
            int stride = x_category_stride(chart, n_categories);
            int angle = (int)chart->x_axis_label_angle;
            /* A wider left margin puts the labels closer together. */
            for (int pass = 0; pass < 2; pass++) {
                int gap = stride < n_categories
                    ? (W - right - 1 - left) * stride / n_categories : 0;
                fastchart_label_fit fit = {0};
                joined = 0;
                for (int i = 0; cat_x_labels && i < n_categories && i < n_cat_x_labels; i += stride) {
                    if (!cat_x_labels[i]) continue;
                    int h = fastchart_extra_lines_height(t, axis_font, axis_size,
                                                         cat_x_labels[i]);
                    if (h > more) more = h;
                    if (angle == 0) continue;
                    /* At 45 degrees it ends at its category's center and runs
                     * down to the left. */
                    double at = (i + 0.5) / n_categories;
                    int most = left > W * 2 / 5 ? left : W * 2 / 5;
                    int longest = angle == 90 ? H / 2
                        : (int)((most * (1.0 - at) + at * (W - right) - 2) / 0.7072) - probe_h;
                    bool last = i + stride >= n_categories || i + stride >= n_cat_x_labels;
                    fastchart_fit_label(angle, axis_font, axis_size, cat_x_labels[i], h, longest,
                                        angle == 90 ? 1 : 0.5, i > 0 ? gap : 0, gap,
                                        last ? NULL : cat_x_labels[i + stride], &fit);
                    int length = fit.length;
                    fastchart_label_fit_free(&fit);
                    if (length > joined) joined = length;
                    if (h == 0 || angle != 45) continue;
                    if (length == 0) {
                        length = h + fastchart_text_width(t, axis_font, axis_size, cat_x_labels[i]);
                    }
                    double reach = 0.707 * (probe_h + length) + 2;
                    double before = (reach - at * (W - right)) / (1.0 - at);
                    if (before > W * 2 / 5) before = W * 2 / 5;
                    if (left < before) left = (int)before;
                }
            }
        }
        if (more > H / 3) more = H / 3;
        if (more > 0 && chart->x_axis_label_angle != 0) {
            int before = more + probe_h < W / 3 ? more + probe_h : W / 3;
            if (chart->x_axis_label_angle == 90 && left < before) left = before;
            if (has_y_axis && chart->y_axis_visible && n_cat_x_labels > 0 && cat_x_labels[0]
                && !(ranges && (ranges->x || ranges->time))) {
                drop = fastchart_first_label_drop(t, chart, chart->y_axis_label_format,
                                          axis_font, axis_size, cat_x_labels[0],
                                          (W - right - 1 - left) / (2 * n_categories));
            }
        }
    }

    /* The first and last ticks of a numeric X axis can sit on the plot
     * edges, so half of their centered labels extends past them. Labels at
     * 45 degrees end at their tick and run down to the left of it. */
    int tick_label_w = 0;
    if (labels_drawn && has_x_axis && labeled.x) {
        int angle = (int)chart->x_axis_label_angle;
        tick_label_w = widest_tick_label(t, chart, axis_font, axis_size,
                                         chart->x_axis_label_format, labeled.x);
        if (angle == 0) {
            int half = (tick_label_w < W / 3 ? tick_label_w : W / 3) / 2 + 2;
            if (left < half) left = half;
            if (right < half) right = half;
        } else if (angle == 45) {
            int before = (int)((tick_label_w + probe_h + more) * 0.707) + 2;
            int most = more > 0 ? W * 2 / 5 : W / 3;
            if (before > most) before = most;
            if (left < before) left = before;
        }
        for (int pass = 0; pass < 2 && angle != 0 && more > 0 && labeled.x->n_ticks > 1; pass++) {
            joined = joined_format_width(chart, axis_font, axis_size, more,
                                         (W - right - 1 - left) / (labeled.x->n_ticks - 1));
            if (joined > 0) joined += tick_label_w;
            int before = angle == 45 ? (int)((joined + probe_h) * 0.7072) + 2 : 0;
            if (before > W * 2 / 5) before = W * 2 / 5;
            if (left < before) left = before;
        }
        /* Leave the plot about half of the canvas height. */
        int most = angle == 45 ? (int)(H * 0.707) : H / 2;
        if (tick_label_w > most) tick_label_w = most;
    }
    int time_label_w = 0;
    if (has_x_axis && probe_ok && labeled.time && labels_drawn) {
        /* A wider margin puts the labels closer together. */
        for (int pass = 0; pass < (more > 0 ? 2 : 1); pass++) {
            joined = 0;
            time_label_w = time_axis_margins(t, chart, axis_font, axis_size,
                                             probe_h, more, labeled.time, &left, &right, &joined);
        }
        /* Rotated labels take height instead. Leave the plot some. */
        if (time_label_w > H / 2) time_label_w = H / 2;
    }

    /* X-axis labels. Horizontal labels reserve one line; rotated
     * labels reserve roughly the label width as height. The
     * "999999" numeric probe is fine for un-rotated numeric ticks
     * but understates category labels like "Jan 2025" when the
     * caller set setCategoryLabels(). For rotated layouts the
     * projected vertical extent is what bounds the bottom margin,
     * so when category labels are present we measure the widest
     * and use that instead of the probe. Matches the Y-axis logic
     * above for `cat_y_labels`. */
    int for_lines = 0;
    if (labels_drawn && has_x_axis && probe_ok) {
        int label_w = time_label_w > tick_label_w ? time_label_w : tick_label_w;
        /* The widest-label scan only feeds the rotated (45/90) branches
         * below; the angle-0 branch uses probe_h alone, so skip the scan
         * entirely there. When it does run, stride exactly like
         * fastchart_draw_x_axis_categorical (rotated -> max_visible 30,
         * times the user stride) so only labels that will actually be
         * drawn are measured; a strided-out label can't clip. A numeric X
         * axis draws none: horizontal bars have theirs on the Y axis. */
        if (chart->x_axis_label_angle != 0
            && !(ranges && ranges->x)
            && cat_x_labels && n_cat_x_labels > 0
            && axis_font) {
            int n = n_cat_x_labels;
            int stride = 1;
            if (n > 30 + 2) stride = (n + 30 - 1) / 30;
            if (chart->x_label_stride > 1) stride *= (int)chart->x_label_stride;
            int widest = 0;
            for (int i = 0; i < n; i += stride) {
                const char *lbl = cat_x_labels[i];
                if (!lbl) continue;
                int w = 0;
                if (fastchart_text_measure(t, axis_font, axis_size, lbl,
                                           &w, NULL, NULL, 0) == 0 && w > widest) {
                    widest = w;
                }
            }
            if (widest > label_w) label_w = widest;
        }
        int x_label_w = label_w > probe_w ? label_w : probe_w;
        int needed;
        if (chart->x_axis_label_angle == 90) {
            needed = x_label_w + tick_mark_len + x_label_pad;
            for_lines = joined - x_label_w > drop ? joined - x_label_w : drop;
        } else if (chart->x_axis_label_angle == 45) {
            /* Rotated text ends at its anchor just below the axis and
             * extends down-left; the vertical span below the plot is
             * ≈ 0.707 * (label width + ascender). */
            needed = (int)(((double)x_label_w + probe_h) * 0.707)
                   + tick_mark_len + x_label_pad;
            int longest = more > 0 && label_w + more > joined ? label_w + more : joined;
            if (more > 0 && longest > x_label_w) {
                for_lines = (int)((longest - x_label_w) * 0.707);
            }
            for_lines += drop;
        } else {
            needed = probe_h + tick_mark_len + x_label_pad;
            for_lines = more;
        }
        /* The time axis draws them a text height below its tick marks. */
        if (labeled.time && chart->x_axis_label_angle != 0) needed += probe_h;
        bottom += needed;
    }

    if (labels_drawn && has_x_axis && chart->x_axis_title && axis_font) {
        int th;
        if (fastchart_text_measure(t, axis_font, axis_title_size, ZSTR_VAL(chart->x_axis_title),
                                   NULL, &th, NULL, 0) == 0) {
            bottom += th + (int)(6 * dpi_scale + 0.5);
        }
    }

    /* Later lines only take height that the Y axis can spare. */
    if (for_lines > 0) {
        int rows = 0, row_h = probe_h;
        if (labeled.y) rows = labeled.y->n_ticks;
        if (labeled.y2 && labeled.y2->n_ticks > rows) rows = labeled.y2->n_ticks;
        if (rows > 0 && chart->y_axis_label_format) {
            row_h += fastchart_extra_lines_height(t, axis_font, axis_size,
                                                  ZSTR_VAL(chart->y_axis_label_format));
        }
        for (int i = 0; cat_y_labels && i < n_cat_y_labels; i++) {
            if (!cat_y_labels[i]) continue;
            int h = probe_h + fastchart_extra_lines_height(t, axis_font, axis_size,
                                                           cat_y_labels[i]);
            if (h > row_h) row_h = h;
            rows = n_cat_y_labels;
        }
        int height = rows * row_h;
        if (ranges && ranges->rows_height > height) height = ranges->rows_height;
        int spare = H - top - bottom - height;
        /* The Y-axis titles are centered on the plot, so they move up. Text
         * drawn as paths can be a few percent longer than measured. */
        const zend_string *titles[] = {
            has_y_axis ? chart->y_axis_title : NULL,
            has_y_axis && chart->secondary_y ? chart->y_axis_title2 : NULL,
        };
        for (int i = 0; i < 2; i++) {
            if (!titles[i]) continue;
            int title_len = fastchart_text_width(t, axis_font, axis_title_size,
                                                 ZSTR_VAL(titles[i]));
            int up = H + top - bottom - title_len - title_len / 16;
            if (up < spare) spare = up;
        }
        if (for_lines > spare) for_lines = spare;
        if (for_lines > 0) bottom += for_lines;
    }

    out_plot->x0 = left;
    out_plot->y0 = top;
    out_plot->x1 = W - right - 1;
    out_plot->y1 = H - bottom - 1;

    if (out_plot->x1 < out_plot->x0 + 10) out_plot->x1 = out_plot->x0 + 10;
    if (out_plot->y1 < out_plot->y0 + 10) out_plot->y1 = out_plot->y0 + 10;
}

/* Standard Cartesian setup; bespoke renderers manage their own layout. */
void fastchart_render_cartesian_setup(fastchart_obj *chart,
                                      fastchart_target_t *t,
                                      int has_y_axis, int has_x_axis,
                                      const char *const *cat_y_labels,
                                      int n_cat_y_labels,
                                      const fastchart_axis_ranges *ranges,
                                      fastchart_rect *out_plot,
                                      fastchart_palette *out_pal)
{
    fastchart_compute_layout_ex(chart, t, has_y_axis, has_x_axis,
                                cat_y_labels, n_cat_y_labels,
                                (const char *const *)chart->category_labels,
                                chart->n_category_labels, ranges, out_plot);

    fastchart_palette_init(t, (int)chart->theme, out_pal);
    fastchart_palette_apply_overrides(t, chart, out_pal);

    fastchart_draw_frame(t, chart, out_plot, out_pal);
    fastchart_draw_title(t, chart, out_plot, out_pal);
}

static void fastchart_value_range_compute_indexed(double dmin, double dmax,
		int target_ticks, fastchart_value_range *out)
{
	double scale = fmax(fabs(dmin), fabs(dmax));
	double scaled_span = dmax / scale - dmin / scale;
	double step = scale * (scaled_span / (double)(target_ticks - 1));

	if (!isfinite(step) || step <= 0.0) {
		step = DBL_MAX;
	}
	out->min = dmin;
	out->max = dmax;
	out->tick_step = step;
	out->log_scale = 0;
	out->n_ticks = target_ticks;
	for (int i = 0; i < target_ticks; i++) {
		out->ticks[i] = fastchart_lerp_finite(dmin, dmax,
			(double)i / (double)(target_ticks - 1));
	}
}

/* Rounding can leave an accumulated zero tick at -5.55e-17, for example,
 * which prints as "-0.0". */
static inline double fastchart_snap_zero_tick(double v, double step)
{
    return fabs(v) < step * 1e-9 ? 0.0 : v;
}

void fastchart_value_range_compute(double dmin, double dmax,
                                   int target_ticks,
                                   fastchart_value_range *out)
{
    if (target_ticks < 2) target_ticks = 5;
    if (target_ticks > FASTCHART_MAX_TICKS) target_ticks = FASTCHART_MAX_TICKS;

    /* Degenerate / empty data: bracket around 0..1 so the axis still
     * draws something sensible instead of dividing by zero downstream. */
    if (!isfinite(dmin) || !isfinite(dmax) || dmin > dmax) {
        dmin = 0.0;
        dmax = 1.0;
	} else if (dmin == dmax || (dmax - dmin < 1e-12
            && dmax - dmin <= 1e-12 * fmax(fabs(dmin), fabs(dmax)))) {
        /* Rounding noise around one value is drawn as a constant. */
        if (dmin == 0.0) {
            dmax = 1.0;
        } else {
            double pad = fabs(dmin) * 0.1;
			double padded_min = dmin - pad;
			double padded_max = dmax + pad;
            /* A subnormal constant can have a zero rounded padding. */
            if (padded_min == dmin) padded_min = nextafter(dmin, -INFINITY);
            if (padded_max == dmax) padded_max = nextafter(dmax, INFINITY);

			if (isfinite(padded_min)) dmin = padded_min;
			if (isfinite(padded_max)) dmax = padded_max;
        }
    }

	if (!isfinite(dmax - dmin)) {
		fastchart_value_range_compute_indexed(dmin, dmax, target_ticks, out);
		return;
	}

    /* Pick a "nice" tick step using the 1/2/5 × 10^N progression.
     * Extreme finite ranges can overflow the ordinary span or rounded
     * endpoints; those use indexed interpolation so the literal data
     * range is retained without feeding Inf into pixel mapping. */
    double range = dmax - dmin;
    double rough_step = range / (double)(target_ticks - 1);
    double mag = isfinite(rough_step) && rough_step > 0
        ? pow(10.0, floor(log10(rough_step))) : 1.0;
    /* A subnormal span can underflow when divided or rounded to a
     * decimal decade. Its literal endpoints still map to distinct pixels. */
    if (rough_step <= 0.0 || mag <= 0.0) {
        fastchart_value_range_compute_indexed(dmin, dmax, 2, out);
        return;
    }
    double norm = (isfinite(mag) && mag > 0) ? rough_step / mag : 1.0;
    double step;
    if      (norm < 1.5)  step = 1.0  * mag;
    else if (norm < 3.0)  step = 2.0  * mag;
    else if (norm < 4.0)  step = 2.5  * mag;
    else if (norm < 7.0)  step = 5.0  * mag;
    else                  step = 10.0 * mag;

    double nice_min = floor(dmin / step) * step;
    double nice_max = ceil(dmax / step) * step;
    if (!isfinite(nice_min) || !isfinite(nice_max) || !isfinite(step) || step <= 0) {
		fastchart_value_range_compute_indexed(dmin, dmax, target_ticks, out);
		return;
    }

    /* Decimal rounding can move a bound inward by one binary ULP. */
    nice_min = fmin(nice_min, dmin);
    nice_max = fmax(nice_max, dmax);

    out->min = nice_min;
    out->max = nice_max;
    out->tick_step = step;
    out->log_scale = 0;
    out->n_ticks = 0;

    bool stalled = false;
    for (double v = nice_min;
         (v <= nice_max || (isfinite(v - nice_max) && v - nice_max <= step * 0.5))
         && out->n_ticks < FASTCHART_MAX_TICKS;) {
        out->ticks[out->n_ticks++] = fastchart_snap_zero_tick(v, step);
        double next = v + step;
        /* Stop on overflow near DBL_MAX, or when a step smaller than the local
         * ULP rounds back to v. Fall back to the endpoints if addition stalled
         * before reaching nice_max (for example across a power-of-2 boundary). */
        if (!isfinite(next) || next <= v) {
            if (v < nice_max
                    && (!isfinite(nice_max - v) || nice_max - v > step * 0.5)) {
                stalled = true;
            }
            break;
        }
        v = next;
    }
    if (stalled || out->n_ticks < 2) {
        out->ticks[0] = nice_min;
        out->ticks[1] = nice_max;
        out->n_ticks = 2;
    }
}

/* Rounding in accumulated ticks scales with the magnitude of the bounds,
 * not only with the step. */
static double fastchart_tick_snap_tolerance(double step, double mn, double mx)
{
    double ulps = 16.0 * DBL_EPSILON * fmax(fabs(mn), fabs(mx));
    return fmin(fmax(step * 1e-9, ulps), step * 0.25);
}

void fastchart_value_range_set_bounds(const fastchart_obj *chart,
                                      double mn, double mx,
                                      fastchart_value_range *out)
{
    out->min = mn;
    out->max = mx;

    if (chart->has_y_interval) {
        double step = chart->y_interval;
        /* Stride by an integer multiple of the requested interval so the
         * bounded tick array spans the whole range. */
		double span = mx - mn;
		if (!isfinite(span)) {
			fastchart_value_range_compute_indexed(mn, mx,
				FASTCHART_MAX_TICKS, out);
			return;
		}
        double snap = fastchart_tick_snap_tolerance(step, mn, mx);
        double k = ceil((span - snap) / (step * (double)(FASTCHART_MAX_TICKS - 1)));
        if (k > 1.0 && isfinite(k)) {
            step *= k;
            snap = fastchart_tick_snap_tolerance(step, mn, mx);
        }
        out->tick_step = step;
        out->n_ticks = 0;
        /* The forced maximum need not lie on the interval grid. Never
         * label a value beyond it at the clamped plot edge. Snap only
         * the small overshoot caused by floating-point accumulation. */
        for (double v = mn; out->n_ticks < FASTCHART_MAX_TICKS;) {
            if (v > mx) {
                if (v - mx > snap) break;
                v = mx;
            }
            out->ticks[out->n_ticks++] = fastchart_snap_zero_tick(v, step);
            if (v == mx) break;
            double next = v + step;
            /* At large offsets a small step can round back to v. */
            if (next <= v) break;
            v = next;
        }
        if (out->n_ticks < 2) {
            out->ticks[0] = mn;
            out->ticks[1] = mx;
            out->n_ticks = 2;
        }
    } else {
        /* Re-run the nice-tick generator on the forced bounds, keeping
         * only ticks inside [mn, mx]: the generator rounds outward to
         * nice values, and an out-of-range tick would be clamped onto
         * the plot edge by the pixel mapping and drawn there with the
         * wrong label (e.g. "0" rendered at 0.3's position). */
        fastchart_value_range tmp;
        fastchart_value_range_compute(mn, mx, 6, &tmp);
        double eps = fastchart_tick_snap_tolerance(tmp.tick_step, mn, mx);
        out->tick_step = tmp.tick_step;
        out->n_ticks = 0;
        for (int i = 0; i < tmp.n_ticks; i++) {
            if (tmp.ticks[i] >= mn - eps && tmp.ticks[i] <= mx + eps) {
                out->ticks[out->n_ticks++] = fmin(fmax(tmp.ticks[i], mn), mx);
            }
        }
        if (out->n_ticks < 2) {
            out->ticks[0] = mn;
            out->ticks[1] = mx;
            out->n_ticks = 2;
        }
        /* But preserve the user's literal min/max (not the rounded
         * "nice" version), since the user explicitly asked. */
        out->min = mn;
        out->max = mx;
    }
}

int fastchart_value_range_apply_override(const fastchart_obj *chart,
                                         fastchart_value_range *out)
{
	if (!chart->has_y_min && !chart->has_y_max && !chart->has_y_interval)
		return 0;
	if (out->log_scale) return 0;  /* log-scale ignores forced bounds */

    double mn = chart->has_y_min ? chart->y_min : out->min;
    double mx = chart->has_y_max ? chart->y_max : out->max;
	if (mx <= mn) {
		zend_value_error(
			"FastChart\\Chart::setYAxisRange() resolved min must be < resolved max");
		return -1;
	}
	fastchart_value_range_set_bounds(chart, mn, mx, out);
	return 0;
}

int fastchart_value_range_compute_log(double dmin, double dmax,
                                       fastchart_value_range *out)
{
    if (!isfinite(dmin) || !isfinite(dmax) || dmin <= 0.0 || dmax <= 0.0) {
        return -1;
    }
    if (dmax < dmin) {
        double t = dmin; dmin = dmax; dmax = t;
    }
    double lo = floor(log10(dmin));
    double hi = ceil(log10(dmax));
    if (hi <= lo) hi = lo + 1.0;

    /* Past FASTCHART_MAX_TICKS decades, label every stride-th decade and
     * pad the span to a whole number of strides so both end decades get
     * ticks. Pad upward first, then downward; if neither fits in the
     * double range, the top decade gets a final, shorter-gap tick. */
    double stride = ceil((hi - lo) / (double)(FASTCHART_MAX_TICKS - 1));
    if (stride < 1.0) stride = 1.0;
    double pad = ceil((hi - lo) / stride) * stride - (hi - lo);
    if (pad > 0.0) {
        if (isfinite(pow(10.0, hi + pad))) {
            hi += pad;
        } else if (pow(10.0, lo - pad) > 0.0) {
            lo -= pad;
        }
    }

    out->min = pow(10.0, lo);
    out->max = pow(10.0, hi);
    out->tick_step = 1.0;        /* ticks sit on whole decades */
    out->log_scale = 1;
    /* Cache the log-domain bounds so the per-point y/x_to_pixel doesn't
     * recompute log10(min)/log10(max) on every call. */
    out->log_min = log10(out->min);
    out->log_span = log10(out->max) - out->log_min;
    /* A subnormal positive dmin (e.g. 5e-324) passes the dmin > 0 guard
     * but pow(10, floor(log10(dmin))) underflows to 0.0, making log_min
     * -Inf and log_span +Inf. Those poison the per-point frac (NaN) which
     * then reaches the (int) cast in y/x_to_pixel. Reject the underflow
     * here so the caller takes its strictly-positive value-error path. */
    if (out->min <= 0.0 || !isfinite(out->log_min) || !isfinite(out->log_span)) {
        return -1;
    }
    out->n_ticks = 0;

    for (double e = lo;
         e <= hi + 0.5 && out->n_ticks < FASTCHART_MAX_TICKS;
         e += stride) {
        out->ticks[out->n_ticks++] = pow(10.0, e);
    }
    if (out->n_ticks >= 2 && out->ticks[out->n_ticks - 1] < out->max) {
        if (out->n_ticks < FASTCHART_MAX_TICKS) out->n_ticks++;
        out->ticks[out->n_ticks - 1] = out->max;
    }
    if (out->n_ticks < 2) {
        out->ticks[0] = out->min;
        out->ticks[1] = out->max;
        out->n_ticks = 2;
    }
    return 0;
}

int fastchart_y_to_pixel(double y, const fastchart_value_range *range,
		const fastchart_rect *plot)
{
	/* Callers reject non-finite data upstream; keep this shared cast
	 * chokepoint defined even when a malformed value gets through. */
	if (!isfinite(y)) return plot->y1;
	double frac;
	if (range->log_scale) {
		if (y <= 0.0) return plot->y1;
		double l_span = range->log_span;
		if (l_span < 1e-12) return plot->y1;
		frac = (log10(y) - range->log_min) / l_span;
	} else {
		double span = range->max - range->min;
		if (EXPECTED(isfinite(span) && span != 0.0)) {
			frac = (y - range->min) / span;
			if (UNEXPECTED(!isfinite(frac))) {
				frac = fastchart_normalize_finite(
					y, range->min, range->max);
			}
		} else {
			frac = fastchart_normalize_finite(
				y, range->min, range->max);
		}
	}
	if (!isfinite(frac)) return plot->y1;
	if (frac < 0.0) frac = 0.0;
	if (frac > 1.0) frac = 1.0;
	int h = plot->y1 - plot->y0;
	return plot->y1 - (int)(frac * (double)h + 0.5);
}

int fastchart_x_to_pixel(double x, const fastchart_value_range *range,
		const fastchart_rect *plot)
{
	if (!isfinite(x)) return plot->x0;
	double frac;
	if (range->log_scale) {
		if (x <= 0.0) return plot->x0;
		double l_span = range->log_span;
		if (l_span < 1e-12) return plot->x0;
		frac = (log10(x) - range->log_min) / l_span;
	} else {
		double span = range->max - range->min;
		if (EXPECTED(isfinite(span) && span != 0.0)) {
			frac = (x - range->min) / span;
			if (UNEXPECTED(!isfinite(frac))) {
				frac = fastchart_normalize_finite(
					x, range->min, range->max);
			}
		} else {
			frac = fastchart_normalize_finite(
				x, range->min, range->max);
		}
	}
	if (!isfinite(frac)) return plot->x0;
	if (frac < 0.0) frac = 0.0;
	if (frac > 1.0) frac = 1.0;
	int w = plot->x1 - plot->x0;
	return plot->x0 + (int)(frac * (double)w + 0.5);
}

int fastchart_frac_to_px(double frac, int lo, int hi)
{
    /* Clamp before the int cast: callers derive frac from user
     * coordinates that addIconAt rejects only for NaN/Inf, so a
     * finite-but-large value would overflow frac*(hi-lo) past INT_MAX
     * and make the cast UB (C11 6.3.1.4p1). A NaN frac (inf/inf from an
     * overflowed axis span) passes both comparisons below, so reject it
     * explicitly first. */
    if (!isfinite(frac)) frac = 0.0;
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    return lo + (int)(frac * (hi - lo) + 0.5);
}

double fastchart_normalize_finite(double value, double start, double end)
{
	if (!isfinite(value) || !isfinite(start) || !isfinite(end)) {
		return 0.0;
	}
	double span = end - start;
	if (EXPECTED(isfinite(span) && span != 0.0)) {
		double fraction = (value - start) / span;
		if (fraction <= 0.0) return 0.0;
		if (fraction >= 1.0) return 1.0;
		return fraction;
	}
	if (start == end) return 0.0;

	double scale = fmax(fabs(start), fabs(end));
	double scaled_start = start / scale;
	double scaled_end = end / scale;
	double fraction = (value / scale - scaled_start)
		/ (scaled_end - scaled_start);
	if (!isfinite(fraction)) return 0.0;
	if (fraction < 0.0) return 0.0;
	if (fraction > 1.0) return 1.0;
	return fraction;
}

double fastchart_lerp_finite(double start, double end, double fraction)
{
    if (fraction <= 0.0) return start;
    if (fraction >= 1.0) return end;
    if ((start < 0.0 && end < 0.0) || (start > 0.0 && end > 0.0)) {
        return start + (end - start) * fraction;
    }
    return start * (1.0 - fraction) + end * fraction;
}

int fastchart_y_categorical_center(const fastchart_rect *plot, int idx, int n)
{
    if (n <= 0) return plot->y0;
    int h = plot->y1 - plot->y0;
    double step = (double)h / (double)n;
    return plot->y0 + (int)(step * (idx + 0.5));
}

/* Load each distinct PNG/JPEG through the target once per render; emit
 * a shared image definition and transformed <use> placements. The loader
 * enforces open_basedir and source caps, then releases raw/base64 bytes. */

static int composite_bg_image(fastchart_target_t *t, int W, int H,
                              const char *path)
{
    if (!path || !*path) return 0;
    fastchart_target_image(t, 0, 0, W, H, path);
    return 1;
}

void fastchart_blit_icon(fastchart_target_t *t, const fastchart_icon *icon,
                         int px, int py)
{
    if (!icon || !icon->path || !*icon->path) return;

	int sw, sh;
	if (fastchart_target_image_dims(t, icon->path, &sw, &sh) != 0) return;

    int max_w = icon->max_w > 0 ? icon->max_w : sw;
    int max_h = icon->max_h > 0 ? icon->max_h : sh;

    int dw = sw, dh = sh;
    if (dw > max_w) {
        dh = (int)((double)dh * (double)max_w / (double)dw + 0.5);
        dw = max_w;
    }
    if (dh > max_h) {
        dw = (int)((double)dw * (double)max_h / (double)dh + 0.5);
        dh = max_h;
    }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    int x = px - dw / 2;
    int y = py - dh / 2;
	fastchart_target_image(t, x, y, dw, dh, icon->path);
}

/* Translate the 0..127 per-band alpha (0=opaque, 127=transparent)
 * to the 0..255 (255=opaque) convention used by fastchart_target_color.
 * The inverse of the (255 - a) >> 1 mapping in fastchart_target_color,
 * with +1 rounding so alpha=0 round-trips to fully opaque. */
static inline int band_alpha_to_255(int gd_alpha)
{
    return fastchart_gd_alpha_to_byte(gd_alpha);
}

void fastchart_draw_plot_bands(fastchart_target_t *t, fastchart_obj *chart,
                               const fastchart_rect *plot,
                               const fastchart_value_range *yrange,
                               const fastchart_palette *pal)
{
    (void)pal;
    if (!chart->plot_bands || chart->n_plot_bands <= 0) return;
    for (int i = 0; i < chart->n_plot_bands; i++) {
        const fastchart_plot_band *b = &chart->plot_bands[i];
        if (b->is_vertical) continue;
        /* Map data Y to pixels. fastchart_y_to_pixel inverts the axis,
         * so the high data value becomes the small pixel y (top). */
        int y_top    = fastchart_y_to_pixel(b->high, yrange, plot);
        int y_bottom = fastchart_y_to_pixel(b->low,  yrange, plot);

        /* Clip to the plot rect. Bands fully outside the visible Y
         * range collapse to a zero-height rectangle and skip. */
        if (y_top < plot->y0) y_top = plot->y0;
        if (y_bottom > plot->y1) y_bottom = plot->y1;
        if (y_top >= y_bottom) continue;

        int r = (b->color_rgb >> 16) & 0xFF;
        int g = (b->color_rgb >> 8) & 0xFF;
        int bl = b->color_rgb & 0xFF;
        int color = fastchart_target_color(t, r, g, bl,
                                           band_alpha_to_255(b->alpha));
        if (color < 0) continue;
        fastchart_target_rect(t, plot->x0 + 1, y_top,
                              (plot->x1 - 1) - (plot->x0 + 1) + 1,
                              y_bottom - y_top + 1,
                              color, 1, 0);
    }
}

/* Shared inner: blit the per-band filled rectangle once x0/x1 pixel
 * bounds are computed by the caller. Bands fully outside the plot
 * rect or with x0 >= x1 are skipped. */
static void fastchart_draw_v_band_at(fastchart_target_t *t,
                                     const fastchart_plot_band *b,
                                     const fastchart_rect *plot,
                                     int x_left, int x_right)
{
    if (x_left < plot->x0) x_left = plot->x0 + 1;
    if (x_right > plot->x1) x_right = plot->x1 - 1;
    if (x_left >= x_right) return;
    int r = (b->color_rgb >> 16) & 0xFF;
    int g = (b->color_rgb >> 8) & 0xFF;
    int bl = b->color_rgb & 0xFF;
    int color = fastchart_target_color(t, r, g, bl,
                                       band_alpha_to_255(b->alpha));
    if (color < 0) return;
    fastchart_target_rect(t, x_left, plot->y0 + 1,
                          x_right - x_left + 1,
                          (plot->y1 - 1) - (plot->y0 + 1) + 1,
                          color, 1, 0);
}

/* Horizontal stripes spanning fractional Y category indices, for
 * horizontal-bar layouts where the category axis runs top-to-bottom.
 * Skips vertical bands (those are X-range stripes drawn separately
 * via the xrange helper). */
void fastchart_draw_h_plot_bands_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                             const fastchart_rect *plot,
                                             int n_categories,
                                             const fastchart_palette *pal)
{
    (void)pal;
    if (!chart->plot_bands || chart->n_plot_bands <= 0) return;
    if (n_categories <= 0) return;
    for (int i = 0; i < chart->n_plot_bands; i++) {
        const fastchart_plot_band *b = &chart->plot_bands[i];
        if (b->is_vertical) continue;
        double frac_lo = b->low  / (double)n_categories;
        double frac_hi = b->high / (double)n_categories;
        /* Clamp the fractional category index to [0,1] before the pixel
         * cast: band edges are finite-checked at the setter but not
         * range-checked, so frac_to_px guards the (int) conversion. */
        int y_top    = fastchart_frac_to_px(frac_lo, plot->y0, plot->y1);
        int y_bottom = fastchart_frac_to_px(frac_hi, plot->y0, plot->y1);
        if (y_top < plot->y0) y_top = plot->y0 + 1;
        if (y_bottom > plot->y1) y_bottom = plot->y1 - 1;
        if (y_top >= y_bottom) continue;

        int r = (b->color_rgb >> 16) & 0xFF;
        int g = (b->color_rgb >> 8) & 0xFF;
        int bl = b->color_rgb & 0xFF;
        int color = fastchart_target_color(t, r, g, bl,
                                           band_alpha_to_255(b->alpha));
        if (color < 0) continue;
        fastchart_target_rect(t, plot->x0 + 1, y_top,
                              (plot->x1 - 1) - (plot->x0 + 1) + 1,
                              y_bottom - y_top + 1,
                              color, 1, 0);
    }
}

void fastchart_draw_v_plot_bands_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                             const fastchart_rect *plot,
                                             int n_categories,
                                             const fastchart_palette *pal)
{
    (void)pal;
    if (!chart->plot_bands || chart->n_plot_bands <= 0) return;
    if (n_categories <= 0) return;
    for (int i = 0; i < chart->n_plot_bands; i++) {
        const fastchart_plot_band *b = &chart->plot_bands[i];
        if (!b->is_vertical) continue;
        /* Categorical X: low/high are fractional category indices.
         * Map index -> pixel by step = span / n_categories, with the
         * categorical-center half-step offset baked in by treating
         * 0..n as the band's natural domain (so band(0, 1) covers
         * the first slot end-to-end). */
        double frac_lo = b->low  / (double)n_categories;
        double frac_hi = b->high / (double)n_categories;
        int x_left  = fastchart_frac_to_px(frac_lo, plot->x0, plot->x1);
        int x_right = fastchart_frac_to_px(frac_hi, plot->x0, plot->x1);
        fastchart_draw_v_band_at(t, b, plot, x_left, x_right);
    }
}

void fastchart_draw_v_plot_bands_xrange(fastchart_target_t *t, fastchart_obj *chart,
                                        const fastchart_rect *plot,
                                        const fastchart_value_range *xrange,
                                        const fastchart_palette *pal)
{
    (void)pal;
    if (!chart->plot_bands || chart->n_plot_bands <= 0) return;
    for (int i = 0; i < chart->n_plot_bands; i++) {
        const fastchart_plot_band *b = &chart->plot_bands[i];
        if (!b->is_vertical) continue;
        int x_left  = fastchart_x_to_pixel(b->low,  xrange, plot);
        int x_right = fastchart_x_to_pixel(b->high, xrange, plot);
        fastchart_draw_v_band_at(t, b, plot, x_left, x_right);
    }
}

void fastchart_draw_v_plot_bands_time(fastchart_target_t *t, fastchart_obj *chart,
                                      const fastchart_rect *plot,
                                      zend_long t_min, zend_long t_max,
                                      const fastchart_palette *pal)
{
    (void)pal;
    if (!chart->plot_bands || chart->n_plot_bands <= 0) return;
    for (int i = 0; i < chart->n_plot_bands; i++) {
        const fastchart_plot_band *b = &chart->plot_bands[i];
        if (!b->is_vertical) continue;
        /* addVerticalBand screens b->low / b->high for NaN/Inf only;
         * a finite-but-out-of-range double (e.g. 1e30) flowing into
         * (zend_long) is UB per C / Annex F. Clamp to the destination
         * range before the cast. */
        double lo = b->low;
        double hi = b->high;
        if (lo < (double)ZEND_LONG_MIN) lo = (double)ZEND_LONG_MIN;
        else if (lo > FASTCHART_LONG_MAX_AS_DOUBLE) lo = FASTCHART_LONG_MAX_AS_DOUBLE;
        if (hi < (double)ZEND_LONG_MIN) hi = (double)ZEND_LONG_MIN;
        else if (hi > FASTCHART_LONG_MAX_AS_DOUBLE) hi = FASTCHART_LONG_MAX_AS_DOUBLE;
        int x_left  = fastchart_x_time_to_pixel(plot, (zend_long)lo, t_min, t_max);
        int x_right = fastchart_x_time_to_pixel(plot, (zend_long)hi, t_min, t_max);
        fastchart_draw_v_band_at(t, b, plot, x_left, x_right);
    }
}

/* Paint the canvas-wide background honoring the compositing flags:
 * has_plot_rect (skip: caller owns/composites the canvas), transparent_bg
 * (skip: leave alpha 0), bg_image_path (base fill + composite), else a
 * plain fill. Shared by fastchart_draw_frame and the charts that draw their
 * own frame instead of going through it (surface, serpentine), so those
 * honor setTransparentBackground / setPlotRect / setBackgroundImage too. */
void fastchart_paint_canvas_bg(fastchart_target_t *t, fastchart_obj *chart,
                               const fastchart_palette *pal)
{
    int W, H;
    fastchart_target_get_dims(t, &W, &H);

    /* setPlotRect implies the caller is compositing multiple charts on
     * one canvas; wiping the whole image to bg would erase neighbours.
     * Skip the canvas-wide fill in that case; each chart's own region is
     * painted separately. The caller pre-fills the canvas they own. */
    if (chart->has_plot_rect) {
        /* no-op: caller manages canvas-wide background */
    } else if (chart->transparent_bg) {
        /* SVG: no-op, implicit transparency. plutovg rasterizes
         * unpainted regions as alpha=0; encoders honor it on PNG/WebP. */
    } else if (chart->bg_image_path) {
        /* Background image: paint a base bg first (so the corners
         * still have something readable if the image load fails or
         * the source has alpha), then composite the image on top
         * stretched to cover the canvas. */
        fastchart_target_rect(t, 0, 0, W, H, pal->bg, 1, 0);
        composite_bg_image(t, W, H, ZSTR_VAL(chart->bg_image_path));
    } else {
        fastchart_target_rect(t, 0, 0, W, H, pal->bg, 1, 0);
    }
}

bool fastchart_reveals_canvas(const fastchart_obj *chart)
{
    return chart->transparent_bg || chart->bg_image_path || chart->has_plot_rect;
}

/* Build a ring-arc polygon (a "quadrilateral" with the inner / outer
 * edges sampled along the arc). We approximate the arc with a
 * chord-fan: split the angular span into segments of at most max_step
 * radians so the polygon edges hug the true arc. */
int fastchart_ring_polygon(
    int cx, int cy, double r_inner, double r_outer,
    double a0, double a1, double max_step,
    fastchart_point_t *out, int max_pts)
{
    /* Range-check before the cast: (int) of a NaN or huge span is
     * undefined. */
    double span_seg = ceil((a1 - a0) / max_step);
    int seg = 1;
    if (span_seg > 1.0) {
        seg = span_seg < (double)max_pts ? (int)span_seg : max_pts;
    }
    /* Need 2*(seg+1) points: outer arc forward + inner arc backward. */
    int needed = 2 * (seg + 1);
    if (needed > max_pts) {
        seg = max_pts / 2 - 1;
    }
    int n = 0;
    for (int i = 0; i <= seg; i++) {
        double a = a0 + (a1 - a0) * i / seg;
        out[n].x = cx + (int)(r_outer * cos(a) + 0.5);
        out[n].y = cy + (int)(r_outer * sin(a) + 0.5);
        n++;
    }
    for (int i = seg; i >= 0; i--) {
        double a = a0 + (a1 - a0) * i / seg;
        out[n].x = cx + (int)(r_inner * cos(a) + 0.5);
        out[n].y = cy + (int)(r_inner * sin(a) + 0.5);
        n++;
    }
    return n;
}

void fastchart_draw_frame(fastchart_target_t *t, fastchart_obj *chart,
                          const fastchart_rect *plot,
                          const fastchart_palette *pal)
{
    fastchart_paint_canvas_bg(t, chart, pal);

    /* Plot area background stays opaque so chart elements remain
     * readable on top of a transparent canvas or a busy bg image. */
    fastchart_target_rect(t, plot->x0, plot->y0,
                          plot->x1 - plot->x0 + 1,
                          plot->y1 - plot->y0 + 1,
                          pal->plot_bg, 1, 0);

    /* Border-side bitmask: draw selected sides individually. The
     * Y-axis line gets its own dedicated draw call elsewhere, so
     * suppressing BORDER_LEFT here is safe (the Y axis still shows). */
    zend_long sides = chart->border_sides;
    if (sides & FASTCHART_BORDER_TOP)
        fastchart_target_line(t, plot->x0, plot->y0, plot->x1, plot->y0,
                              pal->border, 1, FASTCHART_DASH_SOLID);
    if (sides & FASTCHART_BORDER_BOTTOM)
        fastchart_target_line(t, plot->x0, plot->y1, plot->x1, plot->y1,
                              pal->border, 1, FASTCHART_DASH_SOLID);
    if (sides & FASTCHART_BORDER_LEFT)
        fastchart_target_line(t, plot->x0, plot->y0, plot->x0, plot->y1,
                              pal->border, 1, FASTCHART_DASH_SOLID);
    if (sides & FASTCHART_BORDER_RIGHT)
        fastchart_target_line(t, plot->x1, plot->y0, plot->x1, plot->y1,
                              pal->border, 1, FASTCHART_DASH_SOLID);
}

/* Centered title at canvas-coord baseline. Used by charts with
 * non-rectangular layouts (radar / gauge / surface / polar /
 * contour) that pass the baseline directly, and by the
 * plot-relative variant below which derives the baseline from
 * `plot->y0`. */
void fastchart_draw_floating_title(fastchart_target_t *t, fastchart_obj *chart,
                                   const fastchart_palette *pal,
                                   int cx, int baseline)
{
    if (!chart->title || ZSTR_LEN(chart->title) == 0) return;
    if (chart->thumbnail_mode) return;
    const char *font = fastchart_resolve_font(chart, FC_FONT_TITLE);
    if (!font) return;
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_TITLE, base * 1.4);
    int color = chart->title_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->title_color)
        : pal->text;
    /* Drop shadow intentionally does NOT apply to the chart title.
     * On every theme it produces a stuttered "doubled" look against
     * a flat background; the effect is meant for filled shapes
     * (bars / pies / area polygons) where it reads as depth. */
    fastchart_text_draw(t, font, size, color, cx, baseline,
                        FASTCHART_ALIGN_CENTER, ZSTR_VAL(chart->title),
                        NULL, 0);
}

void fastchart_draw_title(fastchart_target_t *t, fastchart_obj *chart,
                          const fastchart_rect *plot,
                          const fastchart_palette *pal)
{
    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    /* Centre over the plot rect, not the canvas. With auto-layout the
     * two coincide; with setPlotRect (compositing several charts on
     * one canvas) we want each title above its own plot. */
    int cx = chart->has_plot_rect ? (plot->x0 + plot->x1) / 2
                                  : W / 2;
    fastchart_draw_floating_title(t, chart, pal,
                                  cx,
                                  plot->y0 - TITLE_PADDING_BELOW(chart, t));
}

static int decimal_exponent(double value)
{
    return (int)floor(log10(fabs(value)));
}

/* Significant digits needed for a nice step such as 2.5e300 or 2e-9. */
static int step_significant_digits(double step)
{
    double scale = pow(10.0, decimal_exponent(step));
    if (!isfinite(scale) || scale <= 0.0) return 17;
    double mantissa = step / scale;
    for (int digits = 1; digits < 17; digits++) {
        double scaled = mantissa * pow(10.0, digits - 1);
        if (fabs(scaled - round(scaled)) <= 1e-9 * (scaled + 1.0)) return digits;
    }
    return 17;
}

/* Fixed decimals stay exact below 1e15 (DBL_DIG), but at larger magnitudes
 * %.0f prints hundreds of binary-expansion digits, and steps below 1e-6
 * collapse under the six-decimal cap; both use %e for the whole axis. */
static bool tick_labels_need_exponent(const fastchart_value_range *range)
{
    double step = range->tick_step;
    if (!range->log_scale && isfinite(step) && step > 0.0 && step < 1e-6) return true;
    for (int i = 0; i < range->n_ticks; i++) {
        double magnitude = fabs(range->ticks[i]);
        if (magnitude >= 1e15) return true;
        if (range->log_scale && magnitude > 0.0 && magnitude < 1e-6) return true;
    }
    return false;
}

static char *format_tick_label_exponent(double value, double step)
{
    if (value == 0.0 || !isfinite(value) || !isfinite(step) || step <= 0.0) {
        return fastchart_format_double_label("%g", value);
    }
    int digits = decimal_exponent(value) - decimal_exponent(step)
               + step_significant_digits(step);
    if (digits < 1) digits = 1;
    if (digits > 17) digits = 17;

    char buf[64];
    snprintf(buf, sizeof(buf), "%.*e", digits - 1, value);
    char *mark = strchr(buf, 'e');
    if (mark && memchr(buf, '.', (size_t)(mark - buf))) {
        char *end = mark;
        while (end > buf && end[-1] == '0') end--;
        if (end > buf && end[-1] == '.') end--;
        memmove(end, mark, strlen(mark) + 1);
    }
    return estrdup(buf);
}

static char *format_tick_label(double value, const fastchart_value_range *range)
{
    double step = range->tick_step;
    if (tick_labels_need_exponent(range)) {
        return format_tick_label_exponent(value, step);
    }
    static const char *const formats[] = {
        "%.0f", "%.1f", "%.2f", "%.3f", "%.4f", "%.5f", "%.6f"
    };
    if (range->log_scale) {
        /* Log ticks are decades with a step of one decade, so each
         * fractional tick needs as many decimals as its own exponent. */
        int decimals = 0;
        if (value > 0.0 && value < 1.0) decimals = -decimal_exponent(value * (1.0 + 1e-9));
        if (decimals > 6) decimals = 6;
        return fastchart_format_double_label(formats[decimals], value);
    }
    /* Find the step's decimal precision: 2.5 needs one digit and 0.25 needs
     * two. A magnitude-only rule mislabels fractional ticks. */
    int decimals = 0;
    if (isfinite(step) && step > 0.0) {
        while (decimals < 6) {
            double scaled = step * pow(10.0, decimals);
            double eps = 1e-9 * (scaled + 1.0);
            if (fabs(scaled - round(scaled)) <= eps) break;
            decimals++;
        }
        /* A forced minimum can put the ticks off the step's grid, as in
         * 0.5, 1.5, 2.5, so they need their own decimals too. The second
         * term of the tolerance covers the drift of adding up the step. */
        double largest = 0.0;
        for (int i = 0; i < range->n_ticks; i++) {
            largest = fmax(largest, fabs(range->ticks[i]));
        }
        for (int i = 0; i < range->n_ticks; i++) {
            while (decimals < 6) {
                double unit = pow(10.0, decimals);
                double scaled = range->ticks[i] * unit;
                double eps = (1e-9 * step + 64.0 * DBL_EPSILON * largest) * unit;
                if (fabs(scaled - round(scaled)) <= eps) break;
                decimals++;
            }
        }
    }
    return fastchart_format_double_label(formats[decimals], value);
}

char *fastchart_format_axis_label(fastchart_target_t *t,
                                  const fastchart_obj *chart,
                                  const zend_string *format, double value,
                                  const fastchart_value_range *range)
{
    return format
        ? fastchart_format_tick_label(t, chart, ZSTR_VAL(format), value)
        : format_tick_label(value, range);
}

void fastchart_draw_y_axis(fastchart_target_t *t, fastchart_obj *chart,
                           const fastchart_rect *plot,
                           const fastchart_palette *pal,
                           const fastchart_value_range *range)
{
    if (!chart->y_axis_visible) return;

    fastchart_target_line(t, plot->x0, plot->y0, plot->x0, plot->y1,
                          pal->axis, 1, FASTCHART_DASH_SOLID);

    const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
    if (!font) return;
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base);
    int label_color = chart->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->axis_label_color)
        : pal->text;

    bool draw_points = (chart->tick_mode & FASTCHART_TICK_POINTS) != 0;
    bool draw_labels = (chart->tick_mode & FASTCHART_TICK_LABELS) != 0;
    if (chart->thumbnail_mode) draw_labels = false;

    for (int i = 0; i < range->n_ticks; i++) {
        double v = range->ticks[i];
        int y = fastchart_y_to_pixel(v, range, plot);

        fastchart_target_line(t, plot->x0 + 1, y, plot->x1, y,
                              pal->grid, 1, FASTCHART_DASH_SOLID);

        if (draw_points) {
            fastchart_target_line(t, plot->x0 - TICK_MARK_LEN(chart, t), y,
                                  plot->x0 - 1, y,
                                  pal->axis, 1, FASTCHART_DASH_SOLID);
        }

        if (!draw_labels) continue;

        char *buf = fastchart_format_axis_label(
            t, chart, chart->y_axis_label_format, v, range);
        if (!buf) continue;
        int label_x = plot->x0 - TICK_MARK_LEN(chart, t) - Y_LABEL_PADDING(chart, t) / 2;
        int label_y = y + (int)(size * 0.35 * chart_dpi_scale(chart, t));  /* baseline correction */
        fastchart_text_draw(t, font, size, label_color,
                            label_x, label_y, FASTCHART_ALIGN_RIGHT,
                            buf, NULL, 0);
        efree(buf);
    }

    /* Zero shelf: when the data range crosses zero, draw a heavier
     * horizontal axis-color line at y=0 to separate negative from
     * positive values visually. */
    if (chart->zero_shelf && range->min < 0.0 && range->max > 0.0) {
        int zy = fastchart_y_to_pixel(0.0, range, plot);
        fastchart_target_line(t, plot->x0 + 1, zy, plot->x1, zy,
                              pal->axis, 1, FASTCHART_DASH_SOLID);
    }
}

void fastchart_draw_y_axis_right(fastchart_target_t *t, fastchart_obj *chart,
                                 const fastchart_rect *plot,
                                 const fastchart_palette *pal,
                                 const fastchart_value_range *range)
{
    if (!chart->y_axis_visible) return;

    fastchart_target_line(t, plot->x1, plot->y0, plot->x1, plot->y1,
                          pal->axis, 1, FASTCHART_DASH_SOLID);

    const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
    if (!font) return;
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base);
    int label_color = chart->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->axis_label_color)
        : pal->text;
    bool draw_points = (chart->tick_mode & FASTCHART_TICK_POINTS) != 0;
    bool draw_labels = (chart->tick_mode & FASTCHART_TICK_LABELS) != 0;
    if (chart->thumbnail_mode) draw_labels = false;

    for (int i = 0; i < range->n_ticks; i++) {
        double v = range->ticks[i];
        int y = fastchart_y_to_pixel(v, range, plot);

        if (draw_points) {
            fastchart_target_line(t, plot->x1 + 1, y,
                                  plot->x1 + TICK_MARK_LEN(chart, t), y,
                                  pal->axis, 1, FASTCHART_DASH_SOLID);
        }
        if (!draw_labels) continue;

        char *buf = fastchart_format_axis_label(
            t, chart, chart->y_axis_label_format, v, range);
        if (!buf) continue;
        int label_x = plot->x1 + TICK_MARK_LEN(chart, t) + Y_LABEL_PADDING(chart, t) / 2;
        int label_y = y + (int)(size * 0.35 * chart_dpi_scale(chart, t));
        fastchart_text_draw(t, font, size, label_color,
                            label_x, label_y, FASTCHART_ALIGN_LEFT,
                            buf, NULL, 0);
        efree(buf);
    }
}

void fastchart_draw_axis_titles(fastchart_target_t *t, fastchart_obj *chart,
                                const fastchart_rect *plot,
                                const fastchart_palette *pal)
{
    if (chart->thumbnail_mode) return;
    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    int color = chart->axis_title_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->axis_title_color)
        : pal->text;

    if (chart->x_axis_title && ZSTR_LEN(chart->x_axis_title) > 0) {
        const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
        double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base * 1.1);
        if (font) {
            int cx = (plot->x0 + plot->x1) / 2;
            int baseline = H - MARGIN_BOTTOM_PAD - 2
                         - fastchart_extra_lines_height(t, font, size,
                                                        ZSTR_VAL(chart->x_axis_title));
            fastchart_text_draw(t, font, size, color,
                                cx, baseline, FASTCHART_ALIGN_CENTER,
                                ZSTR_VAL(chart->x_axis_title), NULL, 0);
        }
    }

    if (chart->y_axis_title && ZSTR_LEN(chart->y_axis_title) > 0) {
        const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
        double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base * 1.1);
        if (font) {
            int cy = (plot->y0 + plot->y1) / 2;
            int x = MARGIN_LEFT_PAD + (int)(size);
            int tw = 0, th = 0;
            if (fastchart_text_measure(t, font, size, ZSTR_VAL(chart->y_axis_title),
                                       &tw, &th, NULL, 0) == 0) {
                int y = cy + tw / 2;
                fastchart_text_draw_rotated(t, font, size, color,
                                            x, y, FASTCHART_ALIGN_LEFT, 90.0,
                                            ZSTR_VAL(chart->y_axis_title), NULL, 0);
            }
        }
    }

    if (chart->y_axis_title2 && ZSTR_LEN(chart->y_axis_title2) > 0 && chart->secondary_y) {
        const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
        double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base * 1.1);
        if (font) {
            int cy = (plot->y0 + plot->y1) / 2;
            int x = W - MARGIN_LEFT_PAD - (int)(size);
            int tw = 0, th = 0;
            if (fastchart_text_measure(t, font, size, ZSTR_VAL(chart->y_axis_title2),
                                       &tw, &th, NULL, 0) == 0) {
                int y = cy - tw / 2;
                fastchart_text_draw_rotated(t, font, size, color,
                                            x, y, FASTCHART_ALIGN_LEFT, 270.0,
                                            ZSTR_VAL(chart->y_axis_title2), NULL, 0);
            }
        }
    }
}

int fastchart_x_categorical_center(const fastchart_rect *plot, int idx, int n)
{
    if (n <= 0) return plot->x0;
    int w = plot->x1 - plot->x0;
    /* Half-step at each end so first/last labels don't sit on the axis. */
    double step = (double)w / (double)n;
    return plot->x0 + (int)(step * (idx + 0.5));
}

void fastchart_x_label_anchor(const fastchart_target_t *t,
                              const fastchart_obj *chart,
                              const fastchart_rect *plot, int label_h,
                              int *y, fastchart_align *align)
{
    int below_tick = plot->y1 + TICK_MARK_LEN(chart, t);
    int gap = (int)(4 * chart_dpi_scale(chart, t));
    *align = FASTCHART_ALIGN_RIGHT;
    if (chart->x_axis_label_angle == 0) {
        *y = below_tick + label_h + gap;
        *align = FASTCHART_ALIGN_CENTER;
    } else if (chart->x_axis_label_angle == 45) {
        /* Right-aligned rotated text ends at the anchor and extends
         * down-left into the reserved margin; only the end character's
         * rotated ascender pokes back up toward the plot, by
         * sin(45°) * ascender. */
        *y = below_tick + (int)((double)label_h * 0.707) + 2;
    } else { /* 90 */
        /* Vertical label hangs fully downward from the anchor; its
         * ascender projects horizontally, so only breathing room is
         * needed below the tick. */
        *y = below_tick + gap;
    }
}

void fastchart_draw_x_label(fastchart_target_t *t, const fastchart_obj *chart,
                            const char *font, double size, int color,
                            int x, int y, fastchart_align align,
                            const char *text)
{
    fastchart_label_row row = {0};
    fastchart_draw_spaced_x_label(t, chart, font, size, color, x, y, align, text, 0, NULL, &row);
}

void fastchart_draw_spaced_x_label(fastchart_target_t *t, const fastchart_obj *chart,
                                   const char *font, double size, int color,
                                   int x, int y, fastchart_align align,
                                   const char *text, int gap_after, const char *next,
                                   fastchart_label_row *row)
{
    int angle = (int)chart->x_axis_label_angle;
    if (angle == 0) {
        fastchart_text_draw(t, font, size, color, x, y, align, text, NULL, 0);
        return;
    }
    fastchart_note_line_breaks(t, text);
    size *= 1 - t->label_layout.smaller;
    fastchart_label_lines lines = t->label_layout.lines;
    int more = fastchart_later_lines_height(t, font, size, text);
    if (lines == FASTCHART_LINES_AFTER) {
        row->drawn = true;
        row->x = x;
        row->fit.reach = more + size / 2;
        fastchart_text_draw_rotated(t, font, size, color, x, y, align, angle, text, NULL, 0);
        return;
    }
    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    /* One line that ends at x, y and is still on the canvas. */
    int longest = H - 2 - y;
    if (angle == 45) {
        fastchart_ink ink = fastchart_text_ink(font, size, "Hg", 2);
        longest = (int)fmin((x - 1) / 0.7072 - ink.above, (H - 1 - y) / 0.7072 - ink.below);
    }
    fastchart_label_fit *fit = &row->fit;
    if (row->stacked) longest = 0;
    double gap_before = row->same ? FASTCHART_GAP_SAME : row->drawn ? x - row->x : 0;
    fit->join = lines == FASTCHART_LINES_JOINED;
    fastchart_fit_label(angle, font, size, text, more, longest, angle == 90 ? 1 : 0.5,
                        gap_before, gap_after, next, fit);
    /* The labels of a number or time axis are all on one line or none is. */
    if (row->same && !row->drawn && fit->length == 0) row->stacked = true;
    row->drawn = true;
    row->x = x;

    x += (int)lround(angle == 45 ? fit->shift / 0.7071 : fit->shift);
    if (fit->line) {
        fastchart_text_draw_rotated(t, font, size, color, x, y, align, angle, fit->line, NULL, 0);
    } else if (fit->offsets) {
        /* The first line stays below the axis at 45 degrees. */
        if (angle == 45) y -= (int)floor(fit->offsets[0] * 0.707);
        fastchart_text_draw_lines(t, font, size, color, x, y, align, angle, text,
                                  fit->offsets, NULL, 0);
    } else {
        /* The last line sits where a one-line label would, and the others go
         * to its left, where such a label's own height goes. */
        x -= angle == 45 ? (int)(more * 0.707) : more;
        fastchart_text_draw_rotated(t, font, size, color, x, y, align, angle, text, NULL, 0);
    }
    fastchart_label_fit_free(fit);
}

void fastchart_draw_x_axis_numeric(fastchart_target_t *t, fastchart_obj *chart,
                                   const fastchart_rect *plot,
                                   const fastchart_palette *pal,
                                   const fastchart_value_range *range)
{
    if (!chart->x_axis_visible) return;

    fastchart_target_line(t, plot->x0, plot->y1, plot->x1, plot->y1,
                          pal->axis, 1, FASTCHART_DASH_SOLID);

    const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
    if (!font) return;
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base);
    int label_color = chart->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->axis_label_color)
        : pal->text;

    bool draw_points = (chart->tick_mode & FASTCHART_TICK_POINTS) != 0;
    bool draw_labels = (chart->tick_mode & FASTCHART_TICK_LABELS) != 0;
    if (chart->thumbnail_mode) draw_labels = false;

    /* Measure once: ascender pixel height at the chart's DPI so the
     * label's TOP sits below plot.y1 + tick. Falls back to the
     * point-size heuristic when measurement fails (no font installed,
     * etc.). A plain `size * 1.2` undersizes the offset: the rendered
     * ascender at 11pt + 96 DPI is already ~12px tall. */
    int probe_h = 0;
    if (fastchart_text_measure(t, font, size, "Mg9", NULL, &probe_h, NULL, 0) != 0) {
        probe_h = (int)(size * 1.2 * chart_dpi_scale(chart, t));
    }
    int label_y;
    fastchart_align align;
    fastchart_x_label_anchor(t, chart, plot, probe_h, &label_y, &align);
    int gap = range->n_ticks > 1
        ? fastchart_x_to_pixel(range->ticks[1], range, plot)
          - fastchart_x_to_pixel(range->ticks[0], range, plot) : 0;
    fastchart_label_row row = { .same = true };

    for (int i = 0; i < range->n_ticks; i++) {
        double v = range->ticks[i];
        int x = fastchart_x_to_pixel(v, range, plot);

        fastchart_target_line(t, x, plot->y0, x, plot->y1 - 1,
                              pal->grid, 1, FASTCHART_DASH_SOLID);

        if (draw_points) {
            fastchart_target_line(t, x, plot->y1 + 1,
                                  x, plot->y1 + TICK_MARK_LEN(chart, t),
                                  pal->axis, 1, FASTCHART_DASH_SOLID);
        }

        if (!draw_labels) continue;
        char *buf = fastchart_format_axis_label(
            t, chart, chart->x_axis_label_format, v, range);
        if (!buf) continue;
        fastchart_draw_spaced_x_label(t, chart, font, size, label_color,
                                      x, label_y, align, buf, gap, NULL, &row);
        efree(buf);
    }

    /* Zero shelf: when the value range crosses zero, draw a heavier
     * vertical axis-color line at x=0 to separate negative from
     * positive values visually. */
    if (chart->zero_shelf && range->min < 0.0 && range->max > 0.0) {
        int zx = fastchart_x_to_pixel(0.0, range, plot);
        fastchart_target_line(t, zx, plot->y0, zx, plot->y1 - 1,
                              pal->axis, 1, FASTCHART_DASH_SOLID);
    }
}

void fastchart_draw_y_axis_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                       const fastchart_rect *plot,
                                       const fastchart_palette *pal,
                                       int n_categories,
                                       const char *const *labels)
{
    if (!chart->y_axis_visible) return;

    fastchart_target_line(t, plot->x0, plot->y0, plot->x0, plot->y1,
                          pal->axis, 1, FASTCHART_DASH_SOLID);

    if (n_categories <= 0) return;
    const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
    if (!font) return;

    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base);
    int label_color = chart->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->axis_label_color)
        : pal->text;
    bool draw_points = (chart->tick_mode & FASTCHART_TICK_POINTS) != 0;
    bool draw_labels = (chart->tick_mode & FASTCHART_TICK_LABELS) != 0;
    if (chart->thumbnail_mode) draw_labels = false;

    /* Cap labels to ~20 visible categories. */
    int max_visible = 20;
    int stride = 1;
    if (n_categories > max_visible + 2) {
        stride = (n_categories + max_visible - 1) / max_visible;
    }

    for (int i = 0; i < n_categories; i += stride) {
        int y = fastchart_y_categorical_center(plot, i, n_categories);
        if (draw_points) {
            fastchart_target_line(t, plot->x0 - TICK_MARK_LEN(chart, t), y,
                                  plot->x0 - 1, y,
                                  pal->axis, 1, FASTCHART_DASH_SOLID);
        }
        if (!draw_labels) continue;

        char fallback[16];
        const char *txt;
        if (labels && labels[i]) {
            txt = labels[i];
        } else {
            snprintf(fallback, sizeof(fallback), "%d", i);
            txt = fallback;
        }
        int label_x = plot->x0 - TICK_MARK_LEN(chart, t) - Y_LABEL_PADDING(chart, t) / 2;
        int label_y = y + (int)(size * 0.35 * chart_dpi_scale(chart, t));
        fastchart_text_draw(t, font, size, label_color,
                            label_x, label_y, FASTCHART_ALIGN_RIGHT,
                            txt, NULL, 0);
    }
}

void fastchart_draw_x_axis_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                       const fastchart_rect *plot,
                                       const fastchart_palette *pal,
                                       int n_categories,
                                       const char *const *labels)
{
    if (!chart->x_axis_visible) return;

    fastchart_target_line(t, plot->x0, plot->y1, plot->x1, plot->y1,
                          pal->axis, 1, FASTCHART_DASH_SOLID);

    if (n_categories <= 0) return;
    const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
    if (!font) return;

    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base);
    int label_color = chart->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->axis_label_color)
        : pal->text;
    bool draw_points = (chart->tick_mode & FASTCHART_TICK_POINTS) != 0;
    bool draw_labels = (chart->tick_mode & FASTCHART_TICK_LABELS) != 0;
    if (chart->thumbnail_mode) draw_labels = false;

    int stride = x_category_stride(chart, n_categories);
    fastchart_label_row row = {0};

    /* Measure ascender height once at the chart's DPI so the label
     * top sits below plot.y1 + tick. The point-size * 1.2 heuristic
     * undershoots in mixed FreeType configurations and at high DPI,
     * leaving the label clipping into the plot rect. */
    int probe_h_x = 0;
    if (fastchart_text_measure(t, font, size, "Mg9", NULL, &probe_h_x, NULL, 0) != 0) {
        probe_h_x = (int)(size * 1.2 * chart_dpi_scale(chart, t));
    }
    int label_y;
    fastchart_align align;
    fastchart_x_label_anchor(t, chart, plot, probe_h_x, &label_y, &align);
    /* Last-resort clamp: if the rotated-label anchor still falls below the
     * canvas (margin reservation can't expand a too-small canvas), pin it just
     * inside the bottom edge. The label body may still clip on a canvas shorter
     * than the label, but the anchor stays in the viewport. */
    if (draw_labels) {
        int canvas_w = 0, canvas_h = 0;
        fastchart_target_get_dims(t, &canvas_w, &canvas_h);
        (void)canvas_w;
        if (canvas_h > 2 && label_y > canvas_h - 2) {
            label_y = canvas_h - 2;
        }
    }

    for (int i = 0; i < n_categories; i += stride) {
        int x = fastchart_x_categorical_center(plot, i, n_categories);
        if (draw_points) {
            fastchart_target_line(t, x, plot->y1 + 1,
                                  x, plot->y1 + TICK_MARK_LEN(chart, t),
                                  pal->axis, 1, FASTCHART_DASH_SOLID);
        }
        if (!draw_labels) continue;

        char fallback[16];
        const char *txt;
        if (labels && labels[i]) {
            txt = labels[i];
        } else {
            snprintf(fallback, sizeof(fallback), "%d", i);
            txt = fallback;
        }
        /* The earlier lines of the first rotated label can be under the Y
         * labels. Then it starts below the lowest of those. */
        int next = i + stride;
        int gap = next < n_categories
            ? fastchart_x_categorical_center(plot, next, n_categories) - x : 0;
        int below = 0;
        if (i == 0 && chart->x_axis_label_angle != 0 && chart->y_axis_visible) {
            below = fastchart_first_label_drop(t, chart, chart->y_axis_label_format,
                                               font, size, txt, x - plot->x0);
            int room = fastchart_label_room_below(t, (int)chart->x_axis_label_angle,
                                                  font, size, txt, label_y);
            if (below > room) below = room;
        }
        fastchart_draw_spaced_x_label(t, chart, font, size, label_color,
                                      x, label_y + below, align, txt, gap,
                                      !gap ? NULL : labels && labels[next] ? labels[next] : "0", &row);
    }
}

int fastchart_x_time_to_pixel(const fastchart_rect *plot,
                              zend_long ts, zend_long t_min, zend_long t_max)
{
    /* Promote to double before subtracting: setOhlcv accepts the
     * full zend_long range, so t_max - t_min as zend_long arithmetic
     * is signed overflow UB on adversarial timestamps (e.g. LLONG_MIN
     * .. LLONG_MAX). Double has 53 bits of mantissa, enough to lose a
     * few seconds of precision at the extremes but never to overflow. */
    double span = (double)t_max - (double)t_min;
    if (!(span > 0)) return plot->x0;
    double frac = ((double)ts - (double)t_min) / span;
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    int w = plot->x1 - plot->x0;
    return plot->x0 + (int)(frac * (double)w + 0.5);
}

void fastchart_draw_legend(fastchart_target_t *t, fastchart_obj *chart,
                           const fastchart_rect *plot,
                           const fastchart_palette *pal,
                           int n_entries,
                           const int *colors,
                           const char *const *labels)
{
    if (n_entries < 1) return;
    if (chart->legend_position == FASTCHART_LEGEND_NONE) return;

    /* Defer the "no usable font" decision to fastchart_resolve_font:
     * it knows about per-role overrides, so a chart with no global
     * font_path but an explicit setLabelFont() must still draw the
     * legend. The earlier `if (!chart->font_path) return;` short-
     * circuited that path. */
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_LABEL, base);
    const char *font = fastchart_resolve_font(chart, FC_FONT_LABEL);
    if (!font) return;

    int swatch_w  = 14;
    int swatch_h  = 10;
    int row_pad   = 4;
    int outer_pad = 6;
    int gap       = 6;     /* swatch -> text gap */
    int margin    = 6;     /* gap to plot border */

    int row_h, dummy;
    if (fastchart_text_measure(t, font, size, "Mg9", &dummy, &row_h, NULL, 0) != 0) {
        row_h = (int)(size * 1.4);
    }
    if (row_h < swatch_h) row_h = swatch_h;

    int max_label_w = 0;
    int rows = 0;
    for (int i = 0; i < n_entries; i++) {
        if (!labels[i]) continue;
        int w, h;
        if (fastchart_text_measure(t, font, size, labels[i], &w, &h, NULL, 0) == 0) {
            if (w > max_label_w) max_label_w = w;
        }
        rows++;
    }
    if (rows == 0) return;

    int box_w = outer_pad * 2 + swatch_w + gap + max_label_w;
    int box_h = outer_pad * 2 + rows * row_h + (rows - 1) * row_pad;

    int x0, y0;
    switch (chart->legend_position) {
        case FASTCHART_LEGEND_TOP_LEFT:
            x0 = plot->x0 + margin;
            y0 = plot->y0 + margin;
            break;
        case FASTCHART_LEGEND_BOTTOM_RIGHT:
            x0 = plot->x1 - box_w - margin;
            y0 = plot->y1 - box_h - margin;
            break;
        case FASTCHART_LEGEND_BOTTOM_LEFT:
            x0 = plot->x0 + margin;
            y0 = plot->y1 - box_h - margin;
            break;
        case FASTCHART_LEGEND_TOP_RIGHT:
        default:
            x0 = plot->x1 - box_w - margin;
            y0 = plot->y0 + margin;
            break;
    }
    int x1 = x0 + box_w;
    int y1 = y0 + box_h;
    if (x0 < plot->x0 + 6) x0 = plot->x0 + 6;
    if (y0 < plot->y0 + 6) y0 = plot->y0 + 6;

    fastchart_target_rect(t, x0, y0, x1 - x0 + 1, y1 - y0 + 1,
                          pal->plot_bg, 1, 0);
    fastchart_target_rect(t, x0, y0, x1 - x0 + 1, y1 - y0 + 1,
                          pal->border, 0, 1);

    int row_y = y0 + outer_pad;
    for (int i = 0; i < n_entries; i++) {
        if (!labels[i]) continue;
        int sx0 = x0 + outer_pad;
        int sy0 = row_y + (row_h - swatch_h) / 2;
        fastchart_target_rect(t, sx0, sy0, swatch_w, swatch_h,
                              colors[i], 1, 0);
        fastchart_target_rect(t, sx0, sy0, swatch_w, swatch_h,
                              pal->border, 0, 1);

        int tx = sx0 + swatch_w + gap;
        int ty = row_y + row_h - 2;
        fastchart_text_draw(t, font, size, pal->text,
                            tx, ty, FASTCHART_ALIGN_LEFT,
                            labels[i], NULL, 0);

        row_y += row_h + row_pad;
    }
}

void fastchart_draw_series_legend(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_rect *plot,
                                  const fastchart_palette *pal,
                                  int n_series, const char *const *labels)
{
    if (n_series < 2) return;

    int colors[FASTCHART_MAX_SERIES];
    const char *lbls[FASTCHART_MAX_SERIES];
    int count = 0;
    for (int s = 0; s < n_series && count < FASTCHART_MAX_SERIES; s++) {
        if (!labels[s]) continue;
        colors[count] = pal->series[s % FASTCHART_PALETTE_SERIES_N];
        lbls[count] = labels[s];
        count++;
    }
    if (count > 0) {
        fastchart_draw_legend(t, chart, plot, pal, count, colors, lbls);
    }
}

bool fastchart_charge_label(fastchart_target_t *t, const fastchart_obj *chart,
                            fastchart_label_channel channel, size_t len)
{
    fastchart_label_budget *b = channel == FC_LABEL_CHANNEL_TICK
        ? &t->tick_labels : &t->element_labels;
    if (b->exhausted) return false;
    ZEND_ASSERT(b->used <= FASTCHART_MAX_RENDER_TEXT_BYTES);
    if (len > FASTCHART_MAX_RENDER_TEXT_BYTES - b->used) {
        /* Stop at the first label that does not fit so the kept set is
         * a draw-order prefix rather than whichever later labels are
         * short enough to squeeze in. */
        b->exhausted = true;
        if (chart->strict && !EG(exception)) {
            zend_value_error("FastChart: %s labels exceed the %d-byte "
                             "per-render text limit",
                             channel == FC_LABEL_CHANNEL_TICK
                                 ? "axis tick" : "per-element",
                             (int)FASTCHART_MAX_RENDER_TEXT_BYTES);
        }
        return false;
    }
    b->used += len;
    return true;
}

char *fastchart_format_budget_label(fastchart_target_t *t,
                                    const fastchart_obj *chart,
                                    fastchart_label_channel channel,
                                    const char *fmt, double value)
{
    const fastchart_label_budget *b = channel == FC_LABEL_CHANNEL_TICK
        ? &t->tick_labels : &t->element_labels;
    if (b->exhausted) return NULL;
    char stack_buf[32];
    int need = snprintf(stack_buf, sizeof(stack_buf), fmt, value);
    bool fits = need >= 0 && (size_t)need < sizeof(stack_buf);
    if (need < 0) need = 0;
    if (!fastchart_charge_label(t, chart, channel, (size_t)need)) return NULL;
    if (fits) return estrndup(stack_buf, (size_t)need);
    char *buf = emalloc((size_t)need + 1);
    snprintf(buf, (size_t)need + 1, fmt, value);
    return buf;
}

void fastchart_draw_value_label(fastchart_target_t *t, fastchart_obj *chart,
                                const fastchart_palette *pal,
                                int x, int y, double value)
{
    if (!chart->show_values) return;
    if (!isfinite(value)) return;
    const char *font = fastchart_resolve_font(chart, FC_FONT_LABEL);
    if (!font) return;
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_LABEL, base * 0.85);

    const char *fmt = chart->value_format ? ZSTR_VAL(chart->value_format) : "%g";
    char *buf = fastchart_format_value_label(t, chart, fmt, value);
    if (!buf) return;

    int label_y = y - 6;
    fastchart_text_draw(t, font, size, pal->text,
                        x, label_y, FASTCHART_ALIGN_CENTER, buf, NULL, 0);
    efree(buf);
}

void fastchart_draw_bar_tip_label(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_palette *pal,
                                  const fastchart_rect *plot,
                                  int x_tip, int y, int gap, double value)
{
    if (!chart->show_values) return;
    if (!isfinite(value)) return;
    const char *font = fastchart_resolve_font(chart, FC_FONT_LABEL);
    if (!font) return;
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_LABEL, base * 0.85);

    const char *fmt = chart->value_format ? ZSTR_VAL(chart->value_format) : "%g";
    char *buf = fastchart_format_value_label(t, chart, fmt, value);
    if (!buf) return;

    /* Beyond the tip, or inside the bar when that would leave the canvas or
     * run into the category labels. */
    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    int w = fastchart_text_width(t, font, size, buf);
    bool rightwards = value >= 0;
    if (rightwards ? x_tip + gap + w > W - 2 : x_tip - gap - w < plot->x0) {
        rightwards = !rightwards;
    }
    fastchart_text_draw(t, font, size, pal->text,
                        rightwards ? x_tip + gap : x_tip - gap,
                        y + (int)(size * 0.35 * chart_dpi_scale(chart, t)),
                        rightwards ? FASTCHART_ALIGN_LEFT : FASTCHART_ALIGN_RIGHT,
                        buf, NULL, 0);
    efree(buf);
}

/* Resolve an overlay's stroke color: an explicit color if the caller
 * set one, else the rotating palette index derived from `slot`.
 * Returns a target color handle. */
static int combo_overlay_color(fastchart_target_t *t, const fastchart_palette *pal,
                               const fastchart_combo_overlay *ov, int slot)
{
    if (ov->has_color) {
        return fastchart_target_color_rgb(t, ov->color);
    }
    return pal->series[(slot + 4) % FASTCHART_PALETTE_SERIES_N];
}

void fastchart_draw_overlays_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                          const fastchart_rect *plot,
                                          const fastchart_palette *pal,
                                          const fastchart_value_range *yrange,
                                          const fastchart_value_range *yrange_right,
                                          int n_categories)
{
    if (chart->n_combo_overlays <= 0) return;
    if (n_categories <= 0) return;

    for (int slot = 0; slot < chart->n_combo_overlays; slot++) {
        const fastchart_combo_overlay *ov = &chart->combo_overlays[slot];

        bool is_area = ov->is_area;
        const fastchart_value_range *rng =
            (ov->right_axis && yrange_right) ? yrange_right : yrange;
        int color = combo_overlay_color(t, pal, ov, slot);
        int thick = ov->thickness;

        /* Build a points array. Missing / non-numeric entries break
         * the polyline (matching the line-gap convention). */
        fastchart_pt *pts = ecalloc((size_t)n_categories, sizeof(fastchart_pt));
        for (int i = 0; i < n_categories; i++) {
            if (i < ov->n && isfinite(ov->values[i])) {
                pts[i].x = fastchart_x_categorical_center(plot, i, n_categories);
                pts[i].y = fastchart_y_to_pixel(ov->values[i], rng, plot);
                pts[i].valid = true;
            } else {
                pts[i].valid = false;
            }
        }

        if (is_area) {
            /* Build a closed polygon: top edge through valid points,
             * then bottom edge along zero baseline (or plot bottom
             * for log scale). Translucent fill so layered overlays
             * stay readable. */
            int zero_y = fastchart_y_to_pixel(rng->log_scale ? rng->min : 0.0, rng, plot);
            uint32_t rgba = fastchart_target_color_to_rgba(t, color);
            int r = (int)((rgba >> 16) & 0xFFu);
            int g = (int)((rgba >>  8) & 0xFFu);
            int b = (int)( rgba        & 0xFFu);
            /* 80 in the libgd 0..127 alpha convention -> 95 in 0..255. */
            int alpha_color = fastchart_target_color(t, r, g, b, 95);

            /* Sized for every valid point: a fixed cap would truncate the
             * top edge at the head of the series while the bottom edge
             * walks in from the tail, closing a self-crossing polygon. */
            fastchart_point_t *poly = safe_emalloc((size_t)n_categories,
                                         2 * sizeof(fastchart_point_t), 0);
            /* Fill each contiguous run of valid points as its own closed
             * polygon so a null/gap breaks the fill (matching the line
             * gap) instead of painting straight across the missing
             * category. */
            int i = 0;
            while (i < n_categories) {
                if (!pts[i].valid) { i++; continue; }
                int j = i;
                while (j < n_categories && pts[j].valid) j++;
                int np = 0;
                for (int k = i; k < j; k++) {
                    poly[np].x = pts[k].x; poly[np].y = pts[k].y; np++;
                }
                for (int k = j - 1; k >= i; k--) {
                    poly[np].x = pts[k].x; poly[np].y = zero_y; np++;
                }
                if (np >= 3 && alpha_color >= 0) {
                    fastchart_target_polygon(t, poly, np, alpha_color, 1, 0);
                }
                i = j;
            }
            efree(poly);
        }

        fastchart_draw_polyline(t, chart, pts, n_categories,
                                color, thick, !is_area);
        efree(pts);
    }
}

/* Overlay rendering for horizontal-bar layouts: value axis is X,
 * category axis is Y. Same overlay source (chart->combo_overlays),
 * same per-entry shape (type / values / color / thickness). Unlike
 * the categorical helper, lines / area-fill axes flip: y comes from
 * the categorical center, x comes from the value range. Area fill
 * closes against x=0 (the value-axis zero shelf) instead of the
 * y baseline. */
void fastchart_draw_overlays_horizontal_bar(fastchart_target_t *t, fastchart_obj *chart,
                                            const fastchart_rect *plot,
                                            const fastchart_palette *pal,
                                            const fastchart_value_range *xrange,
                                            int n_categories)
{
    if (chart->n_combo_overlays <= 0) return;
    if (n_categories <= 0) return;

    for (int slot = 0; slot < chart->n_combo_overlays; slot++) {
        const fastchart_combo_overlay *ov = &chart->combo_overlays[slot];

        bool is_area = ov->is_area;
        int color = combo_overlay_color(t, pal, ov, slot);
        int thick = ov->thickness;

        fastchart_pt *pts = ecalloc((size_t)n_categories, sizeof(fastchart_pt));
        for (int i = 0; i < n_categories; i++) {
            if (i < ov->n && isfinite(ov->values[i])) {
                pts[i].x = fastchart_x_to_pixel(ov->values[i], xrange, plot);
                pts[i].y = fastchart_y_categorical_center(plot, i, n_categories);
                pts[i].valid = true;
            } else {
                pts[i].valid = false;
            }
        }

        if (is_area) {
            int zero_x = fastchart_x_to_pixel(xrange->log_scale ? xrange->min : 0.0,
                                              xrange, plot);
            uint32_t rgba = fastchart_target_color_to_rgba(t, color);
            int r = (int)((rgba >> 16) & 0xFFu);
            int g = (int)((rgba >>  8) & 0xFFu);
            int b = (int)( rgba        & 0xFFu);
            int alpha_color = fastchart_target_color(t, r, g, b, 95);

            /* Sized for every valid point; see the categorical helper
             * above for why a fixed cap self-crosses. */
            fastchart_point_t *poly = safe_emalloc((size_t)n_categories,
                                         2 * sizeof(fastchart_point_t), 0);
            /* One closed polygon per contiguous run of valid points so a
             * gap breaks the fill instead of spanning the missing row. */
            int i = 0;
            while (i < n_categories) {
                if (!pts[i].valid) { i++; continue; }
                int j = i;
                while (j < n_categories && pts[j].valid) j++;
                int np = 0;
                for (int k = i; k < j; k++) {
                    poly[np].x = pts[k].x; poly[np].y = pts[k].y; np++;
                }
                for (int k = j - 1; k >= i; k--) {
                    poly[np].x = zero_x; poly[np].y = pts[k].y; np++;
                }
                if (np >= 3 && alpha_color >= 0) {
                    fastchart_target_polygon(t, poly, np, alpha_color, 1, 0);
                }
                i = j;
            }
            efree(poly);
        }

        fastchart_draw_polyline(t, chart, pts, n_categories,
                                color, thick, !is_area);
        efree(pts);
    }
}

void fastchart_draw_overlays_time(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_rect *plot,
                                  const fastchart_palette *pal,
                                  const fastchart_value_range *yrange,
                                  zend_long t_min, zend_long t_max,
                                  zend_long *timestamps, int n_candles)
{
    if (chart->n_combo_overlays <= 0) return;
    if (n_candles <= 0) return;

    for (int slot = 0; slot < chart->n_combo_overlays; slot++) {
        const fastchart_combo_overlay *ov = &chart->combo_overlays[slot];

        int color = combo_overlay_color(t, pal, ov, slot);
        int thick = ov->thickness;

        fastchart_pt *pts = ecalloc((size_t)n_candles, sizeof(fastchart_pt));
        for (int i = 0; i < n_candles; i++) {
            if (i < ov->n && isfinite(ov->values[i])) {
                pts[i].x = fastchart_x_time_to_pixel(plot, timestamps[i], t_min, t_max);
                pts[i].y = fastchart_y_to_pixel(ov->values[i], yrange, plot);
                pts[i].valid = true;
            } else {
                pts[i].valid = false;
            }
        }
        fastchart_draw_polyline(t, chart, pts, n_candles, color, thick, true);
        efree(pts);
    }
}

static int annotation_color(const fastchart_palette *pal, fastchart_target_t *t,
                            zval *color_zv)
{
    if (color_zv && Z_TYPE_P(color_zv) == IS_LONG) {
        zend_long c = Z_LVAL_P(color_zv);
        if (c >= 0 && c <= 0xFFFFFF) {
            return fastchart_target_color_rgb(t, (int)c);
        }
    }
    return pal->axis;
}

static zval *find_annotations(fastchart_obj *chart)
{
    zval *list = zend_hash_str_find(Z_ARRVAL(chart->config),
                                    "annotations", sizeof("annotations") - 1);
    if (!list || Z_TYPE_P(list) != IS_ARRAY) return NULL;
    return list;
}

/* The value-to-pixel mappers clamp to the plot edge, so a reference value
 * outside the axis has to be dropped before mapping. The slack keeps a
 * value that equals an axis end up to rounding, so it is a few ulps: a
 * fraction of the span reaches far past the end of a wide axis. A log
 * axis takes it per end, or the top would swallow the low decades. */
bool fastchart_value_on_axis(double v, const fastchart_value_range *range)
{
    if (!isfinite(v)) return false;
    const double ulps = 4.0 * DBL_EPSILON;
    if (range->log_scale) {
        return v > 0.0 && v >= range->min * (1.0 - ulps)
            && v <= range->max * (1.0 + ulps);
    }
    double slack = ulps * fmax(fabs(range->min), fabs(range->max));
    return v >= range->min - slack && v <= range->max + slack;
}

void fastchart_draw_h_annotations(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_rect *plot,
                                  const fastchart_palette *pal,
                                  const fastchart_value_range *yrange)
{
    zval *list = find_annotations(chart);
    if (!list) return;

    double size = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    const char *font = fastchart_resolve_font(chart, FC_FONT_ANNOTATION);

    zval *entry;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(list), entry) {
        if (Z_TYPE_P(entry) != IS_ARRAY) continue;
        zval *kind = zend_hash_str_find(Z_ARRVAL_P(entry), "kind", 4);
        if (!kind || Z_TYPE_P(kind) != IS_STRING) continue;
        if (strcmp(Z_STRVAL_P(kind), "h") != 0) continue;

        zval *value_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "value", 5);
        if (!value_zv || Z_TYPE_P(value_zv) != IS_DOUBLE) continue;
        double v = Z_DVAL_P(value_zv);

        if (!fastchart_value_on_axis(v, yrange)) continue;
        int y = fastchart_y_to_pixel(v, yrange, plot);

        int color = annotation_color(pal, t,
            zend_hash_str_find(Z_ARRVAL_P(entry), "color", 5));
        fastchart_target_line(t, plot->x0 + 1, y, plot->x1 - 1, y,
                              color, 1, FASTCHART_DASH_DASHED);

        zval *label_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "label", 5);
        const char *label = fastchart_label_or_null(label_zv);
        if (label && font) {
            int tx = plot->x1 - 6;
            int ty = y - 4;
            fastchart_text_draw(t, font, size, color,
                                tx, ty, FASTCHART_ALIGN_RIGHT,
                                label, NULL, 0);
        }
    } ZEND_HASH_FOREACH_END();
}

/* Shared body for vertical annotations. The three coord systems differ
 * only in how `position` becomes a pixel x, supplied as a callback. */
typedef int (*v_pos_to_x)(const fastchart_rect *plot, double position, void *ctx);

static int v_pos_categorical(const fastchart_rect *plot, double position, void *ctx)
{
    int n = *(int *)ctx;
    if (n <= 0) return -1;
    /* Range-guard before the cast: position is finite-checked at the
     * setter but not bounded, so a finite-but-extreme index would make
     * the (int) conversion UB. Mirror v_pos_time's pre-cast guard. */
    if (!isfinite(position) || position < -0.5 || position >= (double)n) {
        return -1;
    }
    int idx = (int)floor(position + 0.5);
    if (idx < 0 || idx >= n) return -1;
    return fastchart_x_categorical_center(plot, idx, n);
}

typedef struct { double xmin; double xmax; } v_continuous_ctx;
static int v_pos_continuous(const fastchart_rect *plot, double position, void *ctx)
{
    v_continuous_ctx *c = (v_continuous_ctx *)ctx;
    double span = c->xmax - c->xmin;
    if (span <= 0) return -1;
    if (position < c->xmin || position > c->xmax) return -1;
    /* Finite bounds can still have an infinite span. */
    double frac = fastchart_normalize_finite(position, c->xmin, c->xmax);
    return plot->x0 + (int)(frac * (plot->x1 - plot->x0) + 0.5);
}

typedef struct { zend_long t_min; zend_long t_max; } v_time_ctx;
static int v_pos_time(const fastchart_rect *plot, double position, void *ctx)
{
    v_time_ctx *c = (v_time_ctx *)ctx;
    if (!isfinite(position) ||
        position < (double)ZEND_LONG_MIN || position > FASTCHART_LONG_MAX_AS_DOUBLE) {
        return -1;
    }
    zend_long ts = (zend_long)position;
    if (ts < c->t_min || ts > c->t_max) return -1;
    return fastchart_x_time_to_pixel(plot, ts, c->t_min, c->t_max);
}

static void draw_v_annotations_with_mapper(fastchart_target_t *t, fastchart_obj *chart,
                                            const fastchart_rect *plot,
                                            const fastchart_palette *pal,
                                            v_pos_to_x mapper, void *ctx)
{
    zval *list = find_annotations(chart);
    if (!list) return;

    double size = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    const char *font = fastchart_resolve_font(chart, FC_FONT_ANNOTATION);

    zval *entry;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(list), entry) {
        if (Z_TYPE_P(entry) != IS_ARRAY) continue;
        zval *kind = zend_hash_str_find(Z_ARRVAL_P(entry), "kind", 4);
        if (!kind || Z_TYPE_P(kind) != IS_STRING) continue;
        if (strcmp(Z_STRVAL_P(kind), "v") != 0) continue;

        zval *value_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "value", 5);
        if (!value_zv || Z_TYPE_P(value_zv) != IS_DOUBLE) continue;

        int x = mapper(plot, Z_DVAL_P(value_zv), ctx);
        if (x < plot->x0 || x > plot->x1) continue;

        int color = annotation_color(pal, t,
            zend_hash_str_find(Z_ARRVAL_P(entry), "color", 5));
        fastchart_target_line(t, x, plot->y0 + 1, x, plot->y1 - 1,
                              color, 1, FASTCHART_DASH_DASHED);

        zval *label_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "label", 5);
        const char *label = fastchart_label_or_null(label_zv);
        if (label && font) {
            int ty = plot->y0 + (int)(size * 1.2 * chart_dpi_scale(chart, t)) + 2;
            fastchart_text_draw(t, font, size, color,
                                x + 4, ty, FASTCHART_ALIGN_LEFT,
                                label, NULL, 0);
        }
    } ZEND_HASH_FOREACH_END();
}

void fastchart_draw_v_annotations_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                              const fastchart_rect *plot,
                                              const fastchart_palette *pal,
                                              int n_categories)
{
    int ctx = n_categories;
    draw_v_annotations_with_mapper(t, chart, plot, pal, v_pos_categorical, &ctx);
}

void fastchart_draw_v_annotations_continuous(fastchart_target_t *t, fastchart_obj *chart,
                                             const fastchart_rect *plot,
                                             const fastchart_palette *pal,
                                             const fastchart_value_range *xrange)
{
    v_continuous_ctx ctx = { xrange->min, xrange->max };
    draw_v_annotations_with_mapper(t, chart, plot, pal, v_pos_continuous, &ctx);
}

void fastchart_draw_v_annotations_time(fastchart_target_t *t, fastchart_obj *chart,
                                       const fastchart_rect *plot,
                                       const fastchart_palette *pal,
                                       zend_long t_min, zend_long t_max)
{
    v_time_ctx ctx = { t_min, t_max };
    draw_v_annotations_with_mapper(t, chart, plot, pal, v_pos_time, &ctx);
}

/* Annotation rendering for horizontal-bar layouts where the value
 * axis is X and the category axis is Y. Walks the shared annotation
 * list once and dispatches:
 *   - "h" entries (addHorizontalLine, value-axis annotation)
 *     -> vertical screen line at fastchart_x_to_pixel(value)
 *   - "v" entries (addVerticalLine, category-axis annotation,
 *     value = fractional category index)
 *     -> horizontal screen line at the corresponding category center
 * The user-facing API names are tied to the default vertical-bar
 * orientation; on horizontal-bar the visual roles swap but the
 * semantics remain "h = value, v = category". */
void fastchart_draw_horizontal_bar_annotations(fastchart_target_t *t, fastchart_obj *chart,
                                               const fastchart_rect *plot,
                                               const fastchart_palette *pal,
                                               const fastchart_value_range *xrange,
                                               int n_categories)
{
    zval *list = find_annotations(chart);
    if (!list) return;

    double size = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    const char *font = fastchart_resolve_font(chart, FC_FONT_ANNOTATION);

    zval *entry;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(list), entry) {
        if (Z_TYPE_P(entry) != IS_ARRAY) continue;
        zval *kind_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "kind", 4);
        if (!kind_zv || Z_TYPE_P(kind_zv) != IS_STRING) continue;
        zval *value_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "value", 5);
        if (!value_zv || Z_TYPE_P(value_zv) != IS_DOUBLE) continue;
        double v = Z_DVAL_P(value_zv);

        int color = annotation_color(pal, t,
            zend_hash_str_find(Z_ARRVAL_P(entry), "color", 5));
        zval *label_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "label", 5);
        const char *label = fastchart_label_or_null(label_zv);

        if (strcmp(Z_STRVAL_P(kind_zv), "h") == 0) {
            /* Value-axis annotation: vertical screen line at x=value. */
            if (!fastchart_value_on_axis(v, xrange)) continue;
            int x = fastchart_x_to_pixel(v, xrange, plot);
            fastchart_target_line(t, x, plot->y0 + 1, x, plot->y1 - 1,
                                  color, 1, FASTCHART_DASH_DASHED);
            if (label && font) {
                int ty = plot->y0 + (int)(size * 1.2 * chart_dpi_scale(chart, t)) + 2;
                fastchart_text_draw(t, font, size, color,
                                    x + 4, ty, FASTCHART_ALIGN_LEFT,
                                    label, NULL, 0);
            }
        } else if (strcmp(Z_STRVAL_P(kind_zv), "v") == 0) {
            /* Category-axis annotation: horizontal screen line at
             * y=category-center. v is a fractional category index. */
            if (n_categories <= 0) continue;
            /* Bound before the cast: v is finite-checked at the setter but
             * not magnitude-bounded, so a finite-but-extreme index would
             * make the (int) conversion UB. Mirror v_pos_categorical. */
            if (!isfinite(v) || v < -0.5 || v >= (double)n_categories) continue;
            int idx = (int)floor(v + 0.5);
            if (idx < 0 || idx >= n_categories) continue;
            int y = fastchart_y_categorical_center(plot, idx, n_categories);
            fastchart_target_line(t, plot->x0 + 1, y, plot->x1 - 1, y,
                                  color, 1, FASTCHART_DASH_DASHED);
            if (label && font) {
                int tx = plot->x1 - 6;
                int ty = y - 4;
                fastchart_text_draw(t, font, size, color,
                                    tx, ty, FASTCHART_ALIGN_RIGHT,
                                    label, NULL, 0);
            }
        }
    } ZEND_HASH_FOREACH_END();
}

void fastchart_draw_text_annotations(fastchart_target_t *t, fastchart_obj *chart,
                                     const fastchart_palette *pal)
{
    zval *list_zv = zend_hash_str_find(Z_ARRVAL(chart->config),
                                       "text_annotations",
                                       sizeof("text_annotations") - 1);
    if (!list_zv || Z_TYPE_P(list_zv) != IS_ARRAY) return;

    const char *font = fastchart_resolve_font(chart, FC_FONT_ANNOTATION);
    if (!font) return;
    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_ANNOTATION, base);

    zval *entry;
    ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(list_zv), entry) {
        if (Z_TYPE_P(entry) != IS_ARRAY) continue;
        zval *t_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "text", sizeof("text") - 1);
        zval *x_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "x", sizeof("x") - 1);
        zval *y_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "y", sizeof("y") - 1);
        if (!t_zv || !x_zv || !y_zv) continue;
        if (Z_TYPE_P(t_zv) != IS_STRING) continue;

        int x = (int)Z_LVAL_P(x_zv);
        int y = (int)Z_LVAL_P(y_zv);
        int color = pal->text;
        zval *c_zv = zend_hash_str_find(Z_ARRVAL_P(entry), "color", sizeof("color") - 1);
        if (c_zv && Z_TYPE_P(c_zv) == IS_LONG) {
            color = fastchart_target_color_rgb(t, (int)Z_LVAL_P(c_zv));
        }

        fastchart_text_draw(t, font, size, color, x, y,
                            FASTCHART_ALIGN_LEFT, Z_STRVAL_P(t_zv), NULL, 0);
    } ZEND_HASH_FOREACH_END();
}

/* Most ticks fastchart_draw_x_axis_time() draws. */
#define TIME_AXIS_MAX_TICKS 64

/* Timestamps of the ticks on a time axis, in order. `*calendar` tells whether
 * they follow setDateAxisStride(), which also picks the label format. */
static int time_axis_ticks(const fastchart_obj *chart,
                           zend_long t_min, zend_long t_max,
                           const zend_long *sole,
                           zend_long ticks[TIME_AXIS_MAX_TICKS], bool *calendar)
{
    /* Calendar-aware stride: emit ticks at unit boundaries (week
     * starts, month starts, etc.) instead of evenly-spaced dividers
     * across the range. Reverts to auto-density when every == 0.
     * fc_gmtime fails when t_min's year overflows struct tm; candle
     * timestamps arrive unclamped from setOhlcv, so reading tm_buf
     * after a failed break-down would be UB. Fall through to the
     * numeric auto-density path below in that case. */
    struct tm tm_buf;
    *calendar = chart->date_axis_every > 0 && fc_gmtime((time_t)t_min, &tm_buf);
    if (*calendar) {
        switch (chart->date_axis_unit) {
            case FASTCHART_DATE_DAY:
                tm_buf.tm_hour = 0; tm_buf.tm_min = 0; tm_buf.tm_sec = 0;
                break;
            case FASTCHART_DATE_WEEK:
                /* Snap to Monday (tm_wday: Sun=0..Sat=6). */
                tm_buf.tm_hour = 0; tm_buf.tm_min = 0; tm_buf.tm_sec = 0;
                {
                    int dow = tm_buf.tm_wday == 0 ? 6 : tm_buf.tm_wday - 1;
                    tm_buf.tm_mday -= dow;
                }
                break;
            case FASTCHART_DATE_MONTH:
                tm_buf.tm_hour = 0; tm_buf.tm_min = 0; tm_buf.tm_sec = 0;
                tm_buf.tm_mday = 1;
                break;
            case FASTCHART_DATE_QUARTER:
                tm_buf.tm_hour = 0; tm_buf.tm_min = 0; tm_buf.tm_sec = 0;
                tm_buf.tm_mday = 1;
                tm_buf.tm_mon -= tm_buf.tm_mon % 3;
                break;
            case FASTCHART_DATE_YEAR:
                tm_buf.tm_hour = 0; tm_buf.tm_min = 0; tm_buf.tm_sec = 0;
                tm_buf.tm_mday = 1;
                tm_buf.tm_mon = 0;
                break;
        }
        time_t cur = fc_timegm(&tm_buf);
        if (cur < t_min) {
            /* Advance one unit so we always start inside the range. */
            switch (chart->date_axis_unit) {
                case FASTCHART_DATE_DAY:     tm_buf.tm_mday += 1; break;
                case FASTCHART_DATE_WEEK:    tm_buf.tm_mday += 7; break;
                case FASTCHART_DATE_MONTH:   tm_buf.tm_mon  += 1; break;
                case FASTCHART_DATE_QUARTER: tm_buf.tm_mon  += 3; break;
                case FASTCHART_DATE_YEAR:    tm_buf.tm_year += 1; break;
            }
            cur = fc_timegm(&tm_buf);
        }

        /* At most 64 ticks are drawn. Widen a stride that needs more, or
         * the ticks stop early and the rest of the axis stays blank. Count
         * calendar units: an average month length is off near a boundary. */
        zend_long every = chart->date_axis_every;
        double units = 0.0;
        struct tm tm_end;
        if (chart->date_axis_unit == FASTCHART_DATE_DAY
                || chart->date_axis_unit == FASTCHART_DATE_WEEK) {
            units = floor(((double)t_max - (double)cur) / 86400.0
                / (chart->date_axis_unit == FASTCHART_DATE_WEEK ? 7.0 : 1.0));
        } else if (!fc_gmtime((time_t)t_max, &tm_end)) {
            units = HUGE_VAL;
        } else {
            double years = (double)tm_end.tm_year - (double)tm_buf.tm_year;
            double months = years * 12.0 + (tm_end.tm_mon - tm_buf.tm_mon);
            units = chart->date_axis_unit == FASTCHART_DATE_YEAR ? years
                : chart->date_axis_unit == FASTCHART_DATE_QUARTER
                    ? floor(months / 3.0) : months;
        }
        if (units >= 64.0 * (double)every) {
            every *= (zend_long)fmin(units / (64.0 * (double)every), 1000.0) + 1;
        }
        int n = 0;
        while (cur <= t_max && n < TIME_AXIS_MAX_TICKS) {
            ticks[n++] = (zend_long)cur;
            for (zend_long e = 0; e < every; e++) {
                switch (chart->date_axis_unit) {
                    case FASTCHART_DATE_DAY:     tm_buf.tm_mday += 1; break;
                    case FASTCHART_DATE_WEEK:    tm_buf.tm_mday += 7; break;
                    case FASTCHART_DATE_MONTH:   tm_buf.tm_mon  += 1; break;
                    case FASTCHART_DATE_QUARTER: tm_buf.tm_mon  += 3; break;
                    case FASTCHART_DATE_YEAR:    tm_buf.tm_year += 1; break;
                }
            }
            cur = fc_timegm(&tm_buf);
        }
        return n;
    }

    /* The range around a single timestamp is a second wide on each side,
     * so evenly spaced ticks would repeat its label across the axis. */
    if (sole) {
        ticks[0] = *sole;
        return 1;
    }

    /* Rotated labels are narrower so they can pack more densely. */
    const int N = (chart->x_axis_label_angle == 0) ? 5 : 8;
    int n = 0;
    for (int i = 0; i < N; i++) {
        /* Cast each side to double before subtracting (see comment
         * in fastchart_x_time_to_pixel). The intermediate is clamped
         * to zend_long range before the final cast so an extreme
         * span doesn't UB the double->zend_long conversion either. */
        double dt = (double)t_max - (double)t_min;
        double ts_d = (double)t_min + dt * (double)i / (double)(N - 1);
        if (ts_d < (double)ZEND_LONG_MIN) ts_d = (double)ZEND_LONG_MIN;
        else if (ts_d > FASTCHART_LONG_MAX_AS_DOUBLE) ts_d = FASTCHART_LONG_MAX_AS_DOUBLE;
        /* A range of a few seconds has fewer timestamps than ticks. */
        if (n == 0 || ticks[n - 1] != (zend_long)ts_d) ticks[n++] = (zend_long)ts_d;
    }
    return n;
}

/* Text of one time axis tick: `fallback`, or an allocated string the caller
 * frees when setXAxisLabelFormat() is set. NULL once the tick label budget
 * runs out. */
static char *time_axis_label(fastchart_target_t *t, const fastchart_obj *chart,
                             zend_long ts, bool calendar, char fallback[64])
{
    if (chart->x_axis_label_format) {
        /* Numeric format expects a double; pass the timestamp. */
        return fastchart_format_tick_label(t, chart,
            ZSTR_VAL(chart->x_axis_label_format), (double)ts);
    }
    struct tm tm_lbl;
    if (!fc_gmtime((time_t)ts, &tm_lbl)) {
        snprintf(fallback, 64, "%lld", (long long)ts);
    } else if (calendar && chart->date_axis_unit == FASTCHART_DATE_QUARTER) {
        snprintf(fallback, 64, "%d-Q%d", tm_lbl.tm_year + 1900,
                 (tm_lbl.tm_mon / 3) + 1);
    } else {
        const char *fmt = "%Y-%m-%d";
        if (calendar && chart->date_axis_unit == FASTCHART_DATE_YEAR) {
            fmt = "%Y";
        } else if (calendar && chart->date_axis_unit == FASTCHART_DATE_MONTH) {
            fmt = "%Y-%m";
        }
        strftime(fallback, 64, fmt, &tm_lbl);
    }
    return fallback;
}

/* Widen the side margins so the time axis labels stay on the canvas, and
 * return the widest label. Neither margin gets smaller. They count at most a
 * third of the canvas width per label, or it would squeeze out the plot. */
static int time_axis_margins(fastchart_target_t *t, const fastchart_obj *chart,
                             const char *font, double size, int label_h,
                             int more, const fastchart_time_range *range,
                             int *left, int *right, int *joined)
{
    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    int angle = (int)chart->x_axis_label_angle;
    int widest = 0;
    zend_long ticks[TIME_AXIS_MAX_TICKS];
    bool calendar;
    int n = time_axis_ticks(chart, range->min, range->max, range->sole,
                            ticks, &calendar);
    /* The drawer formats these labels again and pays for them then. */
    fastchart_label_budget budget = t->tick_labels;
    for (int i = 0; i < n; i++) {
        char fallback[64];
        char *label = time_axis_label(t, chart, ticks[i], calendar, fallback);
        if (!label) break;
        /* The layout and GanttChart keep at least 10 px for the plot and the
         * axis, so wide task names don't mirror it. */
        fastchart_rect axis = { *left + range->left_pad, 0, W - *right - 1, 0 };
        if (axis.x1 < *left + 10) axis.x1 = *left + 10;
        if (axis.x0 > axis.x1 - 10) axis.x0 = axis.x1 - 10;
        int x = fastchart_x_time_to_pixel(&axis, ticks[i], range->min, range->max);
        int w = 0, line = 0;
        int measured = fastchart_text_measure(t, font, size, label, &w, NULL, NULL, 0);
        if (measured == 0 && more > 0 && angle != 0 && n > 1) {
            int gap = 0;
            for (int k = 1; k < n; k++) {
                int dx = fastchart_x_time_to_pixel(&axis, ticks[k], range->min, range->max)
                    - fastchart_x_time_to_pixel(&axis, ticks[k - 1], range->min, range->max);
                if (k == 1 || dx < gap) gap = dx;
            }
            fastchart_label_fit fit = {0};
            fastchart_fit_label(angle, font, size, label, more,
                                angle == 45 ? (int)(W * 2 / 5 / 0.7072) - label_h : H / 2,
                                1, FASTCHART_GAP_SAME, gap, NULL, &fit);
            line = fit.length;
            fastchart_label_fit_free(&fit);
            if (line > *joined) *joined = line;
        }
        if (label != fallback) efree(label);
        if (measured != 0) continue;
        if (w > widest) widest = w;
        int length = line > 0 ? line : w + more;
        if (w > W / 3) w = W / 3;
        /* The first line of several is left of the tick, and has more room. */
        int most = more > 0 && angle == 45 ? (int)(W * 2 / 5 / 0.7072) - label_h : W / 3;
        if (length > most && line == 0) length = most;

        /* Level labels are centered on their tick. Rotated ones end there
         * and run to the left of it (45) or straight down (90). */
        int before = angle == 0 ? w / 2 + 2
            : angle == 45 ? (int)((length + label_h) * 0.707) + 2 : 0;
        int after = angle == 0 ? w / 2 + 2 : 0;
        if (x < before && *left < before - range->left_pad) {
            *left = before - range->left_pad;
        }
        if (x + after > W - 1 && *right < after) *right = after;
    }
    t->tick_labels = budget;
    return widest;
}

void fastchart_draw_x_axis_time(fastchart_target_t *t, fastchart_obj *chart,
                                const fastchart_rect *plot,
                                const fastchart_palette *pal,
                                zend_long t_min, zend_long t_max,
                                const zend_long *sole)
{
    if (!chart->x_axis_visible) return;
    fastchart_target_line(t, plot->x0, plot->y1, plot->x1, plot->y1,
                          pal->axis, 1, FASTCHART_DASH_SOLID);

    if (t_max <= t_min) return;
    const char *font = fastchart_resolve_font(chart, FC_FONT_AXIS);
    if (!font) return;

    double base = chart->font_size > 0 ? chart->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size(chart, FC_FONT_AXIS, base);
    int angle = (int)chart->x_axis_label_angle;
    int label_color = chart->axis_label_color >= 0
        ? fastchart_target_color_rgb(t, (int)chart->axis_label_color)
        : pal->text;
    bool draw_points = (chart->tick_mode & FASTCHART_TICK_POINTS) != 0;
    bool draw_labels = (chart->tick_mode & FASTCHART_TICK_LABELS) != 0;
    if (chart->thumbnail_mode) draw_labels = false;

    /* Same measured-ascender rule as numeric/categorical: the
     * fixed-multiplier heuristic clips into the plot rect when
     * FreeType's ascender exceeds 1.2 * point-size at the chart's
     * DPI. */
    int probe_h_t = 0;
    if (fastchart_text_measure(t, font, size, "Mg9", NULL, &probe_h_t, NULL, 0) != 0) {
        probe_h_t = (int)(size * 1.2 * chart_dpi_scale(chart, t));
    }
    int label_y;
    fastchart_align align;
    if (angle == 0) {
        label_y = plot->y1 + TICK_MARK_LEN(chart, t) + probe_h_t
                + (int)(4 * chart_dpi_scale(chart, t));
        align = FASTCHART_ALIGN_CENTER;
    } else {
        label_y = plot->y1 + TICK_MARK_LEN(chart, t) + probe_h_t;
        align = FASTCHART_ALIGN_RIGHT;
    }

    zend_long ticks[TIME_AXIS_MAX_TICKS];
    bool calendar;
    int n = time_axis_ticks(chart, t_min, t_max, sole, ticks, &calendar);
    fastchart_label_row row = { .same = true };
    int gap = 0;
    for (int i = 1; i < n; i++) {
        int dx = fastchart_x_time_to_pixel(plot, ticks[i], t_min, t_max)
            - fastchart_x_time_to_pixel(plot, ticks[i - 1], t_min, t_max);
        if (i == 1 || dx < gap) gap = dx;
    }
    for (int i = 0; i < n; i++) {
        int x = fastchart_x_time_to_pixel(plot, ticks[i], t_min, t_max);
        if (draw_points) {
            fastchart_target_line(t, x, plot->y1 + 1,
                                  x, plot->y1 + TICK_MARK_LEN(chart, t),
                                  pal->axis, 1, FASTCHART_DASH_SOLID);
        }
        if (!draw_labels) continue;

        char fallback[64];
        char *buf = time_axis_label(t, chart, ticks[i], calendar, fallback);
        /* Tick channel exhausted: keep the tick mark only. */
        if (!buf) continue;
        fastchart_draw_spaced_x_label(t, chart, font, size, label_color,
                                      x, label_y, align, buf, gap, NULL, &row);
        if (buf != fallback) efree(buf);
    }
}
