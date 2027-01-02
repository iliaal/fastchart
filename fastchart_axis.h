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

#ifndef FASTCHART_AXIS_H
#define FASTCHART_AXIS_H

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_text.h"

#define FASTCHART_MAX_TICKS 16

/* (double)ZEND_LONG_MAX rounds UP to 2^63 because LONG_MAX (2^63 - 1) is
 * not representable in IEEE-754 binary64. Casting that double back to
 * zend_long is undefined behaviour per Annex F.4. Use this constant (the
 * largest double <= LONG_MAX, exactly 2^63 - 1024; 2^31 - 1 where zend_long
 * is 32 bits) whenever a double is being clamped or range-checked before
 * a (zend_long) cast.
 * (double)ZEND_LONG_MIN = -2^63 IS exactly representable and round-
 * trips cleanly, so the lower bound stays (double)ZEND_LONG_MIN. */
#define FASTCHART_LONG_MAX_AS_DOUBLE (SIZEOF_ZEND_LONG == 4 ? 2147483647.0 : 9223372036854774784.0)

typedef struct {
    int x0, y0;     /* top-left of plot area, inclusive */
    int x1, y1;     /* bottom-right of plot area, inclusive */
} fastchart_rect;

typedef struct {
    double min;
    double max;
    double tick_step;
    int    n_ticks;
    int    log_scale;       /* 0 linear, 1 base-10 log */
    double log_min;         /* log10(min), valid when log_scale */
    double log_span;        /* log10(max) - log10(min), valid when log_scale */
    double ticks[FASTCHART_MAX_TICKS];
} fastchart_value_range;

/* Range of a time axis. `left_pad` is the width between the plot's left
 * edge and the axis, where GanttChart writes its task names. */
typedef struct {
    zend_long min, max;
    int left_pad;
    const zend_long *sole; /* the data's only timestamp, else NULL */
} fastchart_time_range;

/* Axes whose tick labels the layout makes room for. A NULL member is an
 * axis that is categorical or not drawn. */
typedef struct {
    const fastchart_value_range *y;     /* left */
    const fastchart_value_range *y2;    /* right */
    const fastchart_value_range *x;     /* bottom */
    const fastchart_time_range *time;   /* bottom, for a time axis */
    int n_categories;                   /* bottom, when not all labels are drawn */
    int rows_height;                    /* left, for the names of a chart's rows */
} fastchart_axis_ranges;

static inline void fastchart_range_update(double value,
                                          double *min, double *max,
                                          int *seen)
{
    if (!*seen) {
        *min = *max = value;
        *seen = 1;
        return;
    }
    if (value < *min) *min = value;
    if (value > *max) *max = value;
}

/* Per-render entry hook called once by Chart dispatch before entering
 * a concrete renderer. Invalidates the font-path cache and per-target
 * shadow-color cache so the next resolution uses current state. */
void fastchart_begin_render(fastchart_obj *chart, fastchart_target_t *t);

/* Replace a bespoke renderer's default plot bounds when setPlotRect()
 * is active. The caller supplies its auto-layout bounds first. */
bool fastchart_apply_plot_rect(const fastchart_obj *chart,
                               int *x0, int *y0, int *x1, int *y1);

/* Compute the plot rectangle inside the canvas after subtracting space
 * for title (top), x-axis labels (bottom), and y-axis labels (left).
 * Right margin grows when the chart has a secondary Y axis. Axis
 * titles, when set on the chart, also reserve space.
 *
 * `cat_y_labels` / `n_cat_y_labels` switch the left-margin reservation
 * from the numeric "999999" probe to the actual widest categorical
 * label width, for horizontal-bar layouts where the Y axis is
 * categorical and label widths are arbitrary. Pass NULL / 0 for the
 * default numeric Y axis. */
void fastchart_compute_layout(fastchart_obj *chart, fastchart_target_t *t,
                              int has_y_axis, int has_x_axis,
                              const char *const *cat_y_labels,
                              int n_cat_y_labels,
                              fastchart_rect *out_plot);

/* Same as fastchart_compute_layout, but the rotated x-axis margin is
 * measured from `cat_x_labels` instead of the chart's category labels.
 * For renderers whose x labels come from their own data (Waterfall bars,
 * BoxPlot per-box fallbacks); the arrays are only read. NULL
 * `ranges` keeps the "999999" probe for a numeric Y axis. */
void fastchart_compute_layout_ex(fastchart_obj *chart, fastchart_target_t *t,
                                 int has_y_axis, int has_x_axis,
                                 const char *const *cat_y_labels,
                                 int n_cat_y_labels,
                                 const char *const *cat_x_labels,
                                 int n_cat_x_labels,
                                 const fastchart_axis_ranges *ranges,
                                 fastchart_rect *out_plot);

/* Pixels to reserve for the tick labels of a numeric axis: the widest
 * label of `range` drawn with `format`, but at least `min_w` and, above
 * that, at most a third of the canvas width. A NULL `range`, for an axis
 * that draws no labels, gives `min_w`. */
int fastchart_tick_label_width(fastchart_target_t *t,
                               const fastchart_obj *chart,
                               const char *font, double size,
                               const zend_string *format,
                               const fastchart_value_range *range, int min_w);

/* Common setup for all standard cartesian families (Line, Area, Bar,
 * Scatter, Bubble, Gantt, Heatmap, etc.). Performs the layout,
 * palette resolution, frame, title, common band drawing, X axis and
 * axis titles. The caller is still responsible for its own Y axis
 * (and optional right Y) plus any range-dependent plot bands that
 * must be drawn before the X axis.
 * Non-cartesian families (Treemap, Sankey, Gauge, Pie, Stock panes
 * etc.) continue to use begin_render + bespoke layout directly. */
void fastchart_render_cartesian_setup(fastchart_obj *chart,
                                      fastchart_target_t *t,
                                      int has_y_axis, int has_x_axis,
                                      const char *const *cat_y_labels,
                                      int n_cat_y_labels,
                                      const fastchart_axis_ranges *ranges,
                                      fastchart_rect *out_plot,
                                      fastchart_palette *out_pal);

/* "Nice" rounded value range that brackets [dmin, dmax]. Picks tick
 * step from {1, 2, 2.5, 5} × 10^N to land roughly `target_ticks` lines.
 * Always emits at least 2 ticks. */
void fastchart_value_range_compute(double dmin, double dmax,
                                   int target_ticks,
                                   fastchart_value_range *out);

/* Set the bounds of a linear range and regenerate its ticks, using the
 * chart's forced interval when it has one. Requires mn < mx. */
void fastchart_value_range_set_bounds(const fastchart_obj *chart,
                                      double mn, double mx,
                                      fastchart_value_range *out);

/* Apply the chart's setYAxisRange() overrides on top of an
 * already-computed `out`. If the user forced min/max, ticks are
 * regenerated using the (also optional) forced interval. No-op if
 * the chart has no overrides. Returns -1 after throwing when a partial
 * override conflicts with the automatically-resolved endpoint. */
int fastchart_value_range_apply_override(const fastchart_obj *chart,
                                         fastchart_value_range *out);

/* Log10 value range; ticks at powers of ten that bracket the data.
 * Both `dmin` and `dmax` must be strictly positive. Returns 0 on
 * success, -1 if dmin <= 0 (caller throws). */
int fastchart_value_range_compute_log(double dmin, double dmax,
                                       fastchart_value_range *out);

/* Map a data y-value to a pixel y (gd: 0 at top). */
int fastchart_y_to_pixel(double y,
	const fastchart_value_range *range, const fastchart_rect *plot);

/* Paint the canvas-wide background honoring the compositing flags
 * (has_plot_rect / transparent_bg / bg_image_path). For charts that draw
 * their own frame instead of calling fastchart_draw_frame. */
void fastchart_paint_canvas_bg(fastchart_target_t *t, fastchart_obj *chart,
                               const fastchart_palette *pal);

/* True when fastchart_paint_canvas_bg leaves the canvas showing through
 * (transparent, background image, or caller-composited plot rect), so an
 * opaque pal.bg fill would hide it rather than match it. */
bool fastchart_reveals_canvas(const fastchart_obj *chart);

/* Ring-sector polygon between r_inner and r_outer over [a0, a1] radians
 * (screen convention, +y down), each edge sampled in steps of at most
 * max_step radians. Writes at most max_pts points into out and returns
 * the count. */
int fastchart_ring_polygon(int cx, int cy, double r_inner, double r_outer,
                           double a0, double a1, double max_step,
                           fastchart_point_t *out, int max_pts);

/* Draw the chart background, plot area, and border. */
void fastchart_draw_frame(fastchart_target_t *t, fastchart_obj *chart,
                          const fastchart_rect *plot,
                          const fastchart_palette *pal);

/* Draw any horizontal plot bands registered via addHorizontalBand().
 * Z-order: behind chart data, in front of the plot background. Each
 * band is a filled, alpha-blended rectangle spanning the full plot
 * width and the [low, high] Y range, clipped to the plot rect.
 * No-op when the chart has no bands. */
void fastchart_draw_plot_bands(fastchart_target_t *t, fastchart_obj *chart,
                               const fastchart_rect *plot,
                               const fastchart_value_range *yrange,
                               const fastchart_palette *pal);

/* Vertical plot bands. Three variants for the three X-axis kinds:
 *  - categorical: x in [0, n_categories] as fractional index
 *  - xrange: x as a data value mapped through a value range
 *  - time: x as a unix timestamp mapped through (t_min, t_max)
 * Each renderer that supports vertical bands picks the right one for
 * its X axis and calls it next to fastchart_draw_plot_bands. Each
 * skips horizontal bands (i.e. only entries with is_vertical=true). */
void fastchart_draw_v_plot_bands_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                             const fastchart_rect *plot,
                                             int n_categories,
                                             const fastchart_palette *pal);

/* Horizontal stripes spanning fractional Y category indices, for
 * horizontal-bar layouts where categories run top-to-bottom. Skips
 * vertical bands. */
void fastchart_draw_h_plot_bands_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                             const fastchart_rect *plot,
                                             int n_categories,
                                             const fastchart_palette *pal);
void fastchart_draw_v_plot_bands_xrange(fastchart_target_t *t, fastchart_obj *chart,
                                        const fastchart_rect *plot,
                                        const fastchart_value_range *xrange,
                                        const fastchart_palette *pal);
void fastchart_draw_v_plot_bands_time(fastchart_target_t *t, fastchart_obj *chart,
                                      const fastchart_rect *plot,
                                      zend_long t_min, zend_long t_max,
                                      const fastchart_palette *pal);

/* Blit one icon (loaded from icon->path) onto im at the given pixel
 * coordinates, centered on (px, py). Respects max_w / max_h while
 * preserving the source image aspect ratio; -1 in either bound means
 * "use the source dimension as-is". Honors open_basedir restrictions
 * via php_check_open_basedir_ex; silently skips unreadable / invalid
 * images so a missing icon doesn't abort the whole render. */
void fastchart_blit_icon(fastchart_target_t *t, const fastchart_icon *icon,
                         int px, int py);

/* Draw the title above the plot area (no-op if title is empty).
 * Includes drop-shadow underneath when the chart has setDropShadow()
 * configured. */
void fastchart_draw_title(fastchart_target_t *t, fastchart_obj *chart,
                          const fastchart_rect *plot,
                          const fastchart_palette *pal);

/* Like fastchart_draw_title but takes the title baseline directly
 * (no plot rect). Used by charts with a non-rectangular layout
 * (radar, gauge, polar, surface, contour). Includes drop-shadow. */
void fastchart_draw_floating_title(fastchart_target_t *t, fastchart_obj *chart,
                                   const fastchart_palette *pal,
                                   int cx, int baseline);

/* Draw the Y axis: vertical line, tick marks, labels (one per tick),
 * and horizontal grid lines. */
void fastchart_draw_y_axis(fastchart_target_t *t, fastchart_obj *chart,
                           const fastchart_rect *plot,
                           const fastchart_palette *pal,
                           const fastchart_value_range *range);

/* Draw the secondary Y axis on the right edge of the plot. No grid
 * lines (those would clash with the primary axis grid); just the
 * vertical line, tick marks, and labels. Charts that don't enable
 * setSecondaryYAxis() should skip this call. */
void fastchart_draw_y_axis_right(fastchart_target_t *t, fastchart_obj *chart,
                                 const fastchart_rect *plot,
                                 const fastchart_palette *pal,
                                 const fastchart_value_range *range);

/* Draw axis-title text: x_axis_title centered below the X-axis
 * labels, y_axis_title rotated 90deg on the left edge. No-op if
 * the corresponding chart field is NULL or empty. */
void fastchart_draw_axis_titles(fastchart_target_t *t, fastchart_obj *chart,
                                const fastchart_rect *plot,
                                const fastchart_palette *pal);

/* Draw an X axis whose positions are categorical (one tick per index
 * 0..n-1). Optional `labels` array (NULL means just draw indices); if
 * provided, `labels[i]` is rendered under tick i. */
void fastchart_draw_x_axis_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                       const fastchart_rect *plot,
                                       const fastchart_palette *pal,
                                       int n_categories,
                                       const char *const *labels);

/* Draw an X axis whose positions are Unix timestamps. Picks ~5 evenly
 * spaced labels formatted YYYY-MM-DD. */
void fastchart_draw_x_axis_time(fastchart_target_t *t, fastchart_obj *chart,
                                const fastchart_rect *plot,
                                const fastchart_palette *pal,
                                zend_long t_min, zend_long t_max,
                                const zend_long *sole);

/* Compute the X-pixel center of category `idx` of `n` total. */
int fastchart_x_categorical_center(const fastchart_rect *plot, int idx, int n);

/* Mirror of fastchart_x_categorical_center for horizontal-bar charts:
 * returns the pixel y at the center of the i-th category slot when
 * categories run top-to-bottom along the Y axis. */
int fastchart_y_categorical_center(const fastchart_rect *plot, int idx, int n);

/* Map a data x-value to pixel x using the chart's X value range
 * (mirror of fastchart_y_to_pixel). Used by horizontal bar charts
 * where X carries the value axis instead of the category axis. */
int fastchart_x_to_pixel(double x,
	const fastchart_value_range *range, const fastchart_rect *plot);

/* Map a [0,1] fraction onto the pixel span [lo, hi]. Clamps an
 * out-of-range fraction before the int cast. Used for icon/overlay
 * positions whose source coordinate is unbounded user input. */
int fastchart_frac_to_px(double frac, int lo, int hi);

/* Normalize value from the directed interval [start, end] into [0, 1]
 * without overflowing when finite endpoints span opposite DBL_MAX-scale
 * magnitudes. */
double fastchart_normalize_finite(double value, double start, double end);

/* Interpolate between finite endpoints without forming end - start. */
double fastchart_lerp_finite(double start, double end, double fraction);

/* Borrow the typed category-label slots stored on the chart base into
 * a freshly ecalloc()'d const char ** of length `n`. Caller efree()s.
 * Returns NULL when no labels are set or n <= 0. */
const char **fastchart_borrow_category_labels(fastchart_obj *b, int n);

/* Push a hot-spot into chart->image_map_areas. Called from chart
 * renderers as they draw each data-point geometry. `idx` selects
 * the matching entry in chart->image_map_entries; the helper is a
 * no-op when no setImageMap() data covers that index (so renderers
 * can call it unconditionally without branching). Each pushed area
 * owns references to the entry's immutable strings. The rect form
 * stores (x, y, w, h); getImageMap() converts to <area> coords at
 * emit time. The poly form takes pairs of (x, y); n_xy is the total
 * int count (2 * vertex_count) and must not exceed
 * FASTCHART_IMAGE_MAP_MAX_COORDS. */
void fastchart_push_image_map_rect(fastchart_obj *b, int idx,
                                    int x, int y, int w, int h);
void fastchart_push_image_map_poly(fastchart_obj *b, int idx,
                                    const int *xy, int n_xy);
/* Release the previous render's string references and clear its
 * hot-spots while retaining reusable area-array capacity. Renderers
 * call this once at the top of draw(). */
void fastchart_reset_image_map_areas(fastchart_obj *b);
void fastchart_reserve_image_map_areas(fastchart_obj *b, int cap);

/* Height that the lines after the first add to `text`: 0 for one line. */
int fastchart_later_lines_height(fastchart_target_t *t, const char *font,
                                 double size, const char *text);

/* The same for the margins, which may leave no room for those lines. */
int fastchart_extra_lines_height(fastchart_target_t *t, const char *font,
                                 double size, const char *text);

/* How a rotated label is drawn next to others. Distances are across its lines,
 * toward the label after it. */
typedef struct {
    bool join;        /* draw all lines on one, however long it gets */
    double *offsets;  /* of the lines from the last one, if not the usual ones */
    char *line;       /* its text on one line, if it is drawn that way */
    int length;       /* the width of that, or 0 */
    double span;      /* from the first line to the last */
    double shift;     /* how far to move it off its tick */
    double reach;     /* how far its letters go past its tick */
} fastchart_label_fit;

#define FASTCHART_GAP_SAME -1  /* all labels are like this one, gap_after apart */

/* Fit a label at `angle` degrees (45 or 90) between the ones before and after
 * it, which are at the given distances (0: there is none). Lines that are too
 * close to the other labels move closer together, and then on one line, unless
 * that is longer than `longest`. `more` is the usual distance from the first
 * line to the last, and `part` how much of it is before the tick. *fit holds the
 * result for the label before this one and gets the one for this. */
void fastchart_fit_label(int angle, const char *font, double size,
                         const char *text, int more, int longest, double part,
                         double gap_before, double gap_after, const char *next,
                         fastchart_label_fit *fit);
void fastchart_label_fit_free(fastchart_label_fit *fit);

/* How much lower the first of an axis' rotated labels starts, `before` pixels
 * after the Y axis, so that its lines left of that are clear of the lowest Y
 * tick label. 0 where none is that far left. */
int fastchart_first_label_drop(fastchart_target_t *t, const fastchart_obj *chart,
                               const zend_string *y_format, const char *font,
                               double size, const char *text, int before);

/* How much lower than y a rotated label can end on the canvas. */
int fastchart_label_room_below(fastchart_target_t *t, int angle, const char *font,
                               double size, const char *text, int y);

/* A copy of `text` with its lines on one. */
char *fastchart_join_lines(const char *text);

/* Baseline and alignment of a tick label below the X axis at the chart's
 * setXAxisLabelAngle(). `label_h` is the ascender height in pixels. */
void fastchart_x_label_anchor(const fastchart_target_t *t,
                              const fastchart_obj *chart,
                              const fastchart_rect *plot, int label_h,
                              int *y, fastchart_align *align);

/* Draw one X tick label at the chart's setXAxisLabelAngle(). */
void fastchart_draw_x_label(fastchart_target_t *t, const fastchart_obj *chart,
                            const char *font, double size, int color,
                            int x, int y, fastchart_align align,
                            const char *text);

/* The labels of an axis, from left to right. Starts as zeros, with `same` set
 * where all have the format of a number or time axis. */
typedef struct {
    bool same;
    bool drawn, stacked;
    int x;
    bool y_labels;  /* with labels on the Y axis, in y_format */
    const zend_string *y_format;
    double at;  /* the same in parts of the axis, while that is laid out */
    fastchart_label_fit fit;
} fastchart_label_row;

/* The same for one of several labels, with the distance to the next one and its
 * text, or 0 and NULL for the last. */
void fastchart_draw_spaced_x_label(fastchart_target_t *t, const fastchart_obj *chart,
                                   const char *font, double size, int color,
                                   int x, int y, fastchart_align align,
                                   const char *text, int gap_after, const char *next,
                                   fastchart_label_row *row);

/* Numeric X axis (ticks + gridlines + labels) for charts that put the
 * value axis on X (horizontal-bar). Mirror of fastchart_draw_y_axis. */
void fastchart_draw_x_axis_numeric(fastchart_target_t *t, fastchart_obj *chart,
                                   const fastchart_rect *plot,
                                   const fastchart_palette *pal,
                                   const fastchart_value_range *range);

/* Categorical Y axis (labels + tick marks on the left edge) for
 * charts that put the category axis on Y (horizontal-bar). Mirror of fastchart_draw_x_axis_categorical. */
void fastchart_draw_y_axis_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                       const fastchart_rect *plot,
                                       const fastchart_palette *pal,
                                       int n_categories,
                                       const char *const *labels);

/* Compute the X-pixel for a Unix-timestamp `ts` within [t_min, t_max]. */
int fastchart_x_time_to_pixel(const fastchart_rect *plot,
                              zend_long ts, zend_long t_min, zend_long t_max);

/* Coerce a zval (long or double, with bounded long-string parsing) to
 * a double. Returns 0 on success, -1 on type mismatch. */
int fastchart_zval_to_double(zval *zv, double *out);

/* Coerce a zval to a zend_long. Returns 0 on success, -1 on type
 * mismatch / non-finite double / out-of-range double. */
int fastchart_zval_to_long(zval *zv, zend_long *out);

/* Draw a single point marker. `style` is one of FASTCHART_MARKER_*;
 * `size` is the marker's enclosing diameter in pixels. NONE renders
 * nothing. */
void fastchart_draw_marker(fastchart_target_t *t, int x, int y,
                           int style, int size, int color);

/* Font roles map the calling site to one of three setter buckets
 * (title, axis, label). Distinct X-axis vs Y-axis vs axis-title
 * roles were collapsed because the resolver and the existing setter
 * surface (setAxisFont) bucket them together; if a future API splits
 * them, restore the per-axis variants here. */
typedef enum {
    FC_FONT_TITLE,
    FC_FONT_AXIS,
    FC_FONT_LABEL,
    FC_FONT_ANNOTATION,
    FC_FONT_ROLE_COUNT
} fastchart_font_role;

const char *fastchart_resolve_font(fastchart_obj *chart,
                                   fastchart_font_role role);
double fastchart_resolve_font_size(fastchart_obj *chart,
                                   fastchart_font_role role,
                                   double base_default);

typedef struct {
    int x, y;
    bool valid;   /* false marks a gap (NaN data point) */
} fastchart_pt;

/* Draw a polyline through `pts` honoring the chart's
 * line_interpolation setting. Linear emits one target line for each
 * consecutive valid pair; smooth uses Catmull-Rom with ~10 sub-
 * segments per interval. Gaps (valid=false) break the polyline. */
void fastchart_draw_polyline(fastchart_target_t *t, fastchart_obj *chart,
                             const fastchart_pt *pts, int n,
                             int color, int thickness, bool antialiased);

/* Sample the Catmull-Rom spline segment p1->p2 at parameter t in
 * [0,1], with p0 and p3 as the surrounding control points; writes the
 * rounded pixel coords through the ox and oy out-params. Shared by the
 * line and area renderers so a smooth area's top edge matches a smooth
 * line. */
void fastchart_catmull_point(int p0x, int p0y, int p1x, int p1y,
                             int p2x, int p2y, int p3x, int p3y,
                             double t, int *ox, int *oy);

/* Draw a numeric value label above (x, y) for the setShowValues()
 * rendering path. Picks the value font + size and
 * applies the chart's value_format (default "%g"). No-op if the
 * chart has no font or show_values is off. `value` is the raw
 * datum, NaN values render nothing. */
void fastchart_draw_value_label(fastchart_target_t *t, fastchart_obj *chart,
                                const fastchart_palette *pal,
                                int x, int y, double value);

/* Value label of a horizontal bar whose tip is at (x_tip, y), `gap` pixels
 * past the tip. */
void fastchart_draw_bar_tip_label(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_palette *pal,
                                  const fastchart_rect *plot,
                                  int x_tip, int y, int gap, double value);

/* Per-render label channels, each holding FASTCHART_MAX_RENDER_TEXT_BYTES:
 * ELEMENT for labels drawn once per data point, cell, slice, or category;
 * TICK for axis tick labels produced by an application-supplied format.
 * Separate channels keep a long tick format from starving value labels. */
typedef enum {
    FC_LABEL_CHANNEL_ELEMENT,
    FC_LABEL_CHANNEL_TICK
} fastchart_label_channel;

/* Charge `len` drawn bytes to a channel. Returns false once the channel
 * is exhausted: every later label on it in the same render is skipped,
 * and strict mode throws ValueError once. Charge only text that will be
 * drawn. */
bool fastchart_charge_label(fastchart_target_t *t, const fastchart_obj *chart,
                            fastchart_label_channel channel, size_t len);

/* Format one label with `fmt` and charge it to `channel`. Returns an
 * emalloc'd string, or NULL when the label must be skipped. */
char *fastchart_format_budget_label(fastchart_target_t *t,
                                    const fastchart_obj *chart,
                                    fastchart_label_channel channel,
                                    const char *fmt, double value);

#define fastchart_charge_element_label(t_, chart_, len_) \
    fastchart_charge_label((t_), (chart_), FC_LABEL_CHANNEL_ELEMENT, (len_))
#define fastchart_format_value_label(t_, chart_, fmt_, value_) \
    fastchart_format_budget_label((t_), (chart_), FC_LABEL_CHANNEL_ELEMENT, \
                                  (fmt_), (value_))
#define fastchart_format_tick_label(t_, chart_, fmt_, value_) \
    fastchart_format_budget_label((t_), (chart_), FC_LABEL_CHANNEL_TICK, \
                                  (fmt_), (value_))

/* Text of one numeric axis tick: `format` when the application set one,
 * else the decimals that the range's tick step needs. Returns an emalloc'd
 * string, or NULL when the label must be skipped. */
char *fastchart_format_axis_label(fastchart_target_t *t,
                                  const fastchart_obj *chart,
                                  const zend_string *format, double value,
                                  const fastchart_value_range *range);

/* Walk overlay series stored on chart->combo_overlays and
 * draw each as a line or area on top of the existing plot, using
 * the supplied yrange for left-axis overlays and yrange_right (may
 * be NULL) for right-axis ones. Caller passes the categorical-
 * X-axis cell count so position math stays consistent. */
/* Overlay rendering for horizontal-bar layouts (value axis is X,
 * category axis is Y). Mirror of fastchart_draw_overlays_categorical
 * with the axes swapped. */
void fastchart_draw_overlays_horizontal_bar(fastchart_target_t *t, fastchart_obj *chart,
                                            const fastchart_rect *plot,
                                            const fastchart_palette *pal,
                                            const fastchart_value_range *xrange,
                                            int n_categories);

void fastchart_draw_overlays_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                          const fastchart_rect *plot,
                                          const fastchart_palette *pal,
                                          const fastchart_value_range *yrange,
                                          const fastchart_value_range *yrange_right,
                                          int n_categories);

/* Time-axis variant for StockChart overlays. */
void fastchart_draw_overlays_time(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_rect *plot,
                                  const fastchart_palette *pal,
                                  const fastchart_value_range *yrange,
                                  zend_long t_min, zend_long t_max,
                                  zend_long *timestamps, int n_candles);

/* Draw a legend in the position the chart's `legend_position`
 * field selects (one of FASTCHART_LEGEND_*). One row per series
 * with a color swatch and a label. `colors[i]` and `labels[i]`
 * are paired. A label may be NULL, in which case the row is
 * skipped. The legend has an opaque background so it overdraws
 * data underneath, so callers place this last. No-op if
 * n_entries < 1, the chart has no font, or position == LEGEND_NONE. */
void fastchart_draw_legend(fastchart_target_t *t, fastchart_obj *chart,
                           const fastchart_rect *plot,
                           const fastchart_palette *pal,
                           int n_entries,
                           const int *colors,
                           const char *const *labels);

/* Build and draw the series legend: one swatch+label per labeled
 * series, colored by the rotating palette index `s % PALETTE_SERIES_N`.
 * A labeled series always gets an entry, even when it carries no data.
 * `labels[s]` is NULL for an unlabeled series. No-op for fewer than two
 * series or when none is labeled. */
void fastchart_draw_series_legend(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_rect *plot,
                                  const fastchart_palette *pal,
                                  int n_series, const char *const *labels);

/* False for a value the axis does not show. */
bool fastchart_value_on_axis(double v, const fastchart_value_range *range);

/* Draw any horizontal-line annotations stored on the chart. The
 * y-mapping uses the supplied value_range. Out-of-range
 * annotations are skipped. */
void fastchart_draw_h_annotations(fastchart_target_t *t, fastchart_obj *chart,
                                  const fastchart_rect *plot,
                                  const fastchart_palette *pal,
                                  const fastchart_value_range *yrange);

/* Vertical annotation drawing variants, one per X-coordinate
 * system. `position` in the annotation is interpreted per the
 * chart's X axis. */
/* Annotation rendering for horizontal-bar layouts. Walks the shared
 * annotation list once and draws "h" entries (value-axis) as vertical
 * lines through xrange, and "v" entries (category-axis) as horizontal
 * lines through fractional category indices. */
void fastchart_draw_horizontal_bar_annotations(fastchart_target_t *t, fastchart_obj *chart,
                                               const fastchart_rect *plot,
                                               const fastchart_palette *pal,
                                               const fastchart_value_range *xrange,
                                               int n_categories);

void fastchart_draw_v_annotations_categorical(fastchart_target_t *t, fastchart_obj *chart,
                                              const fastchart_rect *plot,
                                              const fastchart_palette *pal,
                                              int n_categories);

void fastchart_draw_v_annotations_continuous(fastchart_target_t *t, fastchart_obj *chart,
                                             const fastchart_rect *plot,
                                             const fastchart_palette *pal,
                                             const fastchart_value_range *xrange);

void fastchart_draw_v_annotations_time(fastchart_target_t *t, fastchart_obj *chart,
                                       const fastchart_rect *plot,
                                       const fastchart_palette *pal,
                                       zend_long t_min, zend_long t_max);

/* Walk chart->config["text_annotations"] and render each free-floating
 * label at the stored canvas pixel coordinates. Per-entry color
 * defaults to pal->text. No-op if there are no annotations. */
void fastchart_draw_text_annotations(fastchart_target_t *t, fastchart_obj *chart,
                                     const fastchart_palette *pal);

#endif /* FASTCHART_AXIS_H */
