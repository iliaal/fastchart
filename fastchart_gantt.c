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

#include "php.h"
#include "Zend/zend_exceptions.h"

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_axis.h"
#include "fastchart_text.h"

#include <time.h>
#include <math.h>

/* The time mapper clamps to the plot edge. A task entirely outside
 * setTimeRange() keeps its row and label but gets no mark and no dependency
 * arrow: at the edge they would claim a date it does not have. */
static bool gantt_task_in_range(const fastchart_gantt_task *task,
                                zend_long t_min, zend_long t_max)
{
    zend_long mark_start = task->is_milestone ? task->end : task->start;
    return task->end >= t_min && mark_start <= t_max;
}

/* Pixel extent of a task's bar, or of its milestone diamond. */
typedef struct {
    int left, right;
    int yc;
} gantt_mark;

/* Top edge of a row; `row` == `rows` gives the bottom edge of the last one.
 * Rows share the whole height, so they differ by a pixel when it does not
 * divide evenly. */
static int gantt_row_y(const fastchart_rect *bars, int row, int rows)
{
    return bars->y0 + (bars->y1 - bars->y0) * row / rows;
}

/* Horizontal run of a dependency arrow out of one mark and into the next. */
#define GANTT_ARROW_OUT 6
#define GANTT_ARROW_IN  5

int fastchart_gantt_render_to_target(fastchart_gantt_obj *self, fastchart_target_t *t)
{
    if (self->task_count == 0) {
        zend_throw_error(NULL,
            "FastChart\\GanttChart::draw() requires setTasks() with non-empty data");
        return -1;
    }
    fastchart_gantt_task *tasks = self->tasks;
    int n_tasks = self->task_count;
    zend_long t_min = tasks[0].start, t_max = tasks[0].end;
    for (int i = 1; i < n_tasks; i++) {
        if (tasks[i].start < t_min) t_min = tasks[i].start;
        if (tasks[i].end   > t_max) t_max = tasks[i].end;
    }

    if (self->gantt_has_range_start) t_min = self->gantt_range_start;
    if (self->gantt_has_range_end)   t_max = self->gantt_range_end;
    if (t_max <= t_min) {
        /* A partial range pins one side and auto-fits the other. When
         * the pinned side leaves no room, synthesize the MISSING side
         * a day away instead of overwriting the caller's bound: an
         * explicit end that precedes every task widens the axis
         * backwards, and an explicit start that follows every task
         * widens it forwards. setTimeRange() already rejects a
         * fully-specified end <= start, so the two pinned sides never
         * reach this branch. */
        if (self->gantt_has_range_end && !self->gantt_has_range_start) {
            if (t_max < ZEND_LONG_MIN + 86400) {
                t_min = ZEND_LONG_MIN;
            } else {
                t_min = t_max - 86400;
            }
        } else if (t_min > ZEND_LONG_MAX - 86400) {
            /* Keep a non-zero day-wide span at either zend_long boundary. */
            t_max = ZEND_LONG_MAX;
            t_min = t_max - 86400;
        } else {
            t_max = t_min + 86400;
        }
    }

    /* Palette is initialized before compute_layout here, the reverse of
     * fastchart_render_cartesian_setup. Gantt measures the task labels for
     * the layout and derives the bars rect between layout and draw_frame,
     * so it can't fold into that helper. */
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int label_pad = 0, row_h = 0;
    if (self->gantt_show_labels) {
        const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
        if (font) {
            double base = self->font_size > 0 ? self->font_size : FASTCHART_DEFAULT_FONT_SIZE;
            double size = fastchart_resolve_font_size((fastchart_obj *)self, FC_FONT_LABEL, base);
            int max_w = 0;
            for (int i = 0; i < n_tasks; i++) {
                if (!tasks[i].name) continue;
                int w = 0, h = 0;
                if (fastchart_text_measure(t, font, size, tasks[i].name, &w, &h, NULL, 0) == 0) {
                    if (w > max_w) max_w = w;
                    if (h > row_h) row_h = h;
                }
            }
            label_pad = max_w + 12;
        }
    }
    fastchart_rect plot;
    fastchart_time_range time_range = { t_min, t_max, label_pad, NULL };
    fastchart_axis_ranges ranges = { .time = &time_range, .rows_height = n_tasks * row_h };
    fastchart_compute_layout_ex((fastchart_obj *)self, t, 1, 1, NULL, 0,
                                (const char *const *)self->category_labels,
                                self->n_category_labels, &ranges, &plot);
    fastchart_rect bars = plot;
    bars.x0 += label_pad;
    /* A single long task name can measure wider than the plot,
     * pushing x0 past x1; downstream time→pixel math then runs on a
     * negative width and mirrors the axis. Keep the x1 >= x0 + 10
     * invariant fastchart_compute_layout enforces; labels truncate
     * visually instead. */
    if (bars.x0 > bars.x1 - 10) bars.x0 = bars.x1 - 10;

    fastchart_draw_frame(t, (fastchart_obj *)self, &plot, &pal);
    fastchart_draw_title(t, (fastchart_obj *)self, &plot, &pal);
    fastchart_draw_x_axis_time(t, (fastchart_obj *)self, &bars, &pal,
                               t_min, t_max, NULL);

    int bar_h = (bars.y1 - bars.y0) / n_tasks * 60 / 100;
    if (bar_h < 3) bar_h = 3;
    gantt_mark marks[FASTCHART_MAX_GANTT_TASKS];

    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    double base = self->font_size > 0 ? self->font_size : FASTCHART_DEFAULT_FONT_SIZE;
    double size = fastchart_resolve_font_size((fastchart_obj *)self, FC_FONT_LABEL, base);

    int edge_handle = self->edge_color >= 0
        ? fastchart_target_color_rgb(t, (int)self->edge_color) : -1;

    for (int i = 0; i < n_tasks; i++) {
        int row_y0 = gantt_row_y(&bars, i, n_tasks);
        int row_yc = (row_y0 + gantt_row_y(&bars, i + 1, n_tasks)) / 2;
        fastchart_target_line(t, bars.x0, row_y0, bars.x1, row_y0,
                              pal.grid, 1, FASTCHART_DASH_SOLID);

        int x_start = fastchart_x_time_to_pixel(&bars, tasks[i].start, t_min, t_max);
        int x_end   = fastchart_x_time_to_pixel(&bars, tasks[i].end,   t_min, t_max);
        if (x_end < x_start + 1) x_end = x_start + 1;
        marks[i].left = tasks[i].is_milestone ? x_end - bar_h / 2 : x_start;
        marks[i].right = tasks[i].is_milestone ? x_end + bar_h / 2 : x_end;
        marks[i].yc = row_yc;

        int color = pal.series[i % FASTCHART_PALETTE_SERIES_N];
        if (tasks[i].color_rgb >= 0) {
            color = fastchart_target_color_rgb(t, (int)tasks[i].color_rgb);
        }

        if (!gantt_task_in_range(&tasks[i], t_min, t_max)) {
            /* nothing to draw */
        } else if (tasks[i].is_milestone) {
            int s = bar_h;
            fastchart_point_t diamond[4] = {
                { x_end,           row_yc - s/2 },
                { x_end + s/2,     row_yc       },
                { x_end,           row_yc + s/2 },
                { x_end - s/2,     row_yc       },
            };
            fastchart_target_polygon(t, diamond, 4, color, 1, 0);
            if (edge_handle >= 0) {
                fastchart_target_polygon(t, diamond, 4, edge_handle, 0, 1);
            }
        } else {
            int y0 = row_yc - bar_h / 2;
            int y1 = row_yc + bar_h / 2;
            fastchart_target_rect(t, x_start, y0,
                                  x_end - x_start + 1, y1 - y0 + 1,
                                  color, 1, 0);
            if (edge_handle >= 0) {
                fastchart_target_rect(t, x_start, y0,
                                      x_end - x_start + 1, y1 - y0 + 1,
                                      edge_handle, 0, 1);
            }
        }

        if (self->gantt_show_labels && font && tasks[i].name) {
            int label_x = bars.x0 - 6;
            int label_y = row_yc + (int)(size * 0.35);
            fastchart_text_draw(t, font, size, pal.text,
                                label_x, label_y, FASTCHART_ALIGN_RIGHT,
                                tasks[i].name, NULL, 0);
        }
    }

    /* Dependency arrows run from the right edge of the dependency's mark to
     * the left edge of this task's mark. */
    for (int i = 0; i < n_tasks; i++) {
        for (int d = 0; d < tasks[i].n_deps; d++) {
            int di = tasks[i].deps[d];
            if (di < 0 || di >= n_tasks) continue;
            if (!gantt_task_in_range(&tasks[i], t_min, t_max) ||
                !gantt_task_in_range(&tasks[di], t_min, t_max)) continue;
            int ay = marks[di].yc;
            int by = marks[i].yc;
            /* A diamond at the edge of a narrow chart can reach past the canvas. */
            int ax = MIN(marks[di].right, (int)self->width - 1 - GANTT_ARROW_OUT);
            int bx = MAX(marks[i].left, GANTT_ARROW_IN);
            int out_x = ax + GANTT_ARROW_OUT;
            int in_x = bx - GANTT_ARROW_IN;
            fastchart_target_line(t, ax, ay, out_x, ay, pal.axis, 1, FASTCHART_DASH_SOLID);
            if (in_x >= out_x) {
                in_x = out_x;
                fastchart_target_line(t, out_x, ay, out_x, by, pal.axis, 1, FASTCHART_DASH_SOLID);
            } else {
                /* No room to turn before the mark: go back along the edge of
                 * the task's row instead of across its bar. */
                int gap_y = gantt_row_y(&bars, by > ay ? i : i + 1, n_tasks);
                fastchart_target_line(t, out_x, ay, out_x, gap_y, pal.axis, 1, FASTCHART_DASH_SOLID);
                fastchart_target_line(t, out_x, gap_y, in_x, gap_y, pal.axis, 1, FASTCHART_DASH_SOLID);
                fastchart_target_line(t, in_x, gap_y, in_x, by, pal.axis, 1, FASTCHART_DASH_SOLID);
            }
            fastchart_target_line(t, in_x, by, bx, by, pal.axis, 1, FASTCHART_DASH_SOLID);
            fastchart_target_line(t, bx, by, bx - 4, by - 3, pal.axis, 1, FASTCHART_DASH_SOLID);
            fastchart_target_line(t, bx, by, bx - 4, by + 3, pal.axis, 1, FASTCHART_DASH_SOLID);
        }
    }

    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
