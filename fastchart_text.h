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

#ifndef FASTCHART_TEXT_H
#define FASTCHART_TEXT_H

#include "fastchart_target.h"

typedef enum {
    FASTCHART_ALIGN_LEFT   = 0,
    FASTCHART_ALIGN_CENTER = 1,
    FASTCHART_ALIGN_RIGHT  = 2,
} fastchart_align;

/* Draw `text` at (x, y) with the given alignment. y is the baseline.
 * `text` must be NUL-terminated UTF-8. `color` is a target color
 * handle (allocate via fastchart_target_color* on the same target).
 * Returns 0 on success, -1 if the font cannot be resolved or used.
 * `err_buf` (buf_n bytes) receives a short error string when present. */
int fastchart_text_draw(fastchart_target_t *t,
                        const char *font_path, double font_size,
                        int color, int x, int y,
                        fastchart_align align,
                        const char *text,
                        char *err_buf, size_t err_buf_n);

/* Same as fastchart_text_draw but rotates the text counter-clockwise
 * by `angle_deg` (typical: 0, 45, 90). The anchor (x, y) is the
 * alignment point of the unrotated bounding box. */
int fastchart_text_draw_rotated(fastchart_target_t *t,
                                const char *font_path, double font_size,
                                int color, int x, int y,
                                fastchart_align align, double angle_deg,
                                const char *text,
                                char *err_buf, size_t err_buf_n);

/* The same, with the lines offsets[0], offsets[1], ... pixels below (x, y) on
 * the unrotated text. NULL steps them by the line height. */
int fastchart_text_draw_lines(fastchart_target_t *t,
                              const char *font_path, double font_size,
                              int color, int x, int y,
                              fastchart_align align, double angle_deg,
                              const char *text, const double *offsets,
                              char *err_buf, size_t err_buf_n);

/* What the glyphs of one line cover, in pixels: from `left` to `right` of its
 * start, and `above` to `below` its baseline. All 0 for a blank line. `width`
 * is what the line is aligned by. */
typedef struct {
    double left, right, above, below, width;
} fastchart_ink;

fastchart_ink fastchart_text_ink(const char *font_path, double font_size,
                                 const char *text, size_t len);

/* What the letters of a line cover: from u0 to u1 along it and from v0 to v1
 * across it, where it runs in the direction (cos_t, -sin_t). */
typedef struct {
    double cos_t, sin_t, u0, u1, v0, v1;
    double x0, y0, x1, y1;    /* on the canvas */
    int first, n;             /* the parts of its letters; none for another mark */
} fastchart_text_box;

typedef struct fastchart_text_boxes {
    fastchart_text_box *items, *letters;
    int n, cap, n_letters, letters_cap;
    bool full;    /* there were too many */
    bool line_breaks;    /* a text with more than one line was drawn */
} fastchart_text_boxes;

/* Note a text that is drawn while the chart is only laid out. */
static inline void fastchart_note_line_breaks(fastchart_target_t *t, const char *text)
{
    if (t->boxes && strchr(text, '\n')) t->boxes->line_breaks = true;
}

/* How bad a layout is, up to `most`: a text that is cut by the edge of the canvas
 * counts more than any number of pairs whose letters touch, and those more than
 * pairs where only the boxes around their lines do. Sorts the boxes. */
int fastchart_text_clashes(fastchart_text_boxes *boxes, int width, int height, int most);
void fastchart_text_boxes_free(fastchart_text_boxes *boxes);

/* While a chart is only laid out, a place that its texts must be clear of. */
void fastchart_text_keep_clear(fastchart_target_t *t, double x0, double y0,
                               double x1, double y1);

/* Measure rendered bounds. *out_w and *out_h are populated on success.
 * `t` carries the DPI used during the measurement so the bounds match
 * what the corresponding draw call will produce. `t` may be NULL for a
 * pure-measure context with no canvas. Returns 0 on success, -1 on
 * failure. */
int fastchart_text_measure(fastchart_target_t *t,
                           const char *font_path, double font_size,
                           const char *text,
                           int *out_w, int *out_h,
                           char *err_buf, size_t err_buf_n);

/* Width of a label in pixels, or 0 when it is NULL or can't be measured.
 * Glyphs are drawn at a whole pixel size (4/3 of the point size, rounded),
 * so measure at that size where it is the larger one. */
static inline int fastchart_text_width(fastchart_target_t *t,
    const char *font_path, double font_size, const char *text)
{
    int w = 0;
    double drawn = floor(font_size * (4.0 / 3.0) + 0.5) * 0.75;
    if (drawn > font_size) font_size = drawn;
    fastchart_text_measure(t, font_path, font_size, text, &w, NULL, NULL, 0);
    return w;
}

/* How far the letters of `text` reach past a box of `width` pixels that its
 * lines are aligned in, on each side. More than 0 mostly in a slanted font,
 * and less where they end inside. */
void fastchart_text_overhang(const char *font_path, double font_size,
                             const char *text, bool align_right, int width,
                             double *out_left, double *out_right);

/* Height of one line of text in pixels, from ascender to descender. */
static inline int fastchart_text_line_height(fastchart_target_t *t,
    const char *font_path, double font_size)
{
    int h = 0;
    fastchart_text_measure(t, font_path, font_size, "M", NULL, &h, NULL, 0);
    return h;
}

/* How far the last line's baseline is below the first one: 0 for one line.
 * Blank lines at the end don't count. */
static inline int fastchart_text_later_lines(fastchart_target_t *t,
    const char *font_path, double font_size, const char *text)
{
    int h = 0;
    size_t len = text ? strlen(text) : 0;
    while (len > 0 && strchr(" \t\r\n", text[len - 1])) len--;
    if (len == 0 || !memchr(text, '\n', len)) return 0;
    char *lines = estrndup(text, len);
    fastchart_text_measure(t, font_path, font_size, lines, NULL, &h, NULL, 0);
    efree(lines);
    h -= fastchart_text_line_height(t, font_path, font_size);
    return h > 0 ? h : 0;
}

typedef struct {
    int x0, y0, x1, y1;
} fastchart_box;

/* Where a chart title ends, 2 px without one. The first baseline is at
 * 12 + title_h, the height of all lines, and the others follow below. */
static inline int fastchart_title_bottom(fastchart_target_t *t,
    const char *font_path, double font_size, int title_h)
{
    if (title_h <= 0) return 2;
    int line_h = fastchart_text_line_height(t, font_path, font_size);
    return 12 + title_h + (title_h - line_h) + line_h / 4;
}

/* The pixels that a label drawn at (x, y) can cover, w from
 * fastchart_text_width(). */
static inline fastchart_box fastchart_label_box(fastchart_target_t *t,
    const char *font_path, double font_size, int x, int y, bool align_right,
    int w, const char *text)
{
    int h = 0;
    int line_h = fastchart_text_line_height(t, font_path, font_size);
    fastchart_text_measure(t, font_path, font_size, text, NULL, &h, NULL, 0);
    fastchart_box box = {
        align_right ? x - w : x, y - line_h * 4 / 5,
        align_right ? x : x + w, y + (h - line_h) + line_h / 4,
    };
    return box;
}

/* The pixels that a chart title can cover; empty without one. */
static inline fastchart_box fastchart_title_box(fastchart_target_t *t,
    const char *font_path, double font_size, int title_h, int W, const char *title)
{
    fastchart_box box = { 0, 0, 0, 0 };
    if (title_h <= 0) return box;
    int w = fastchart_text_width(t, font_path, font_size, title);
    box = fastchart_label_box(t, font_path, font_size, W / 2 - w / 2 - 1,
                              12 + title_h, false, w + 2, title);
    return box;
}

static inline bool fastchart_boxes_overlap(const fastchart_box *a, const fastchart_box *b)
{
    return a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1;
}

/* Move the span *a..*b into lo..hi, shortening it if it is too long.
 * Leaves it alone when lo..hi is shorter than min_len. */
static inline void fastchart_fit_span(int *a, int *b, int lo, int hi, int min_len)
{
    if (hi - lo < min_len) return;
    int len = *b - *a;
    if (*b > hi) {
        *b = hi;
        *a = hi - len;
    }
    if (*a < lo) {
        *a = lo;
        *b = lo + len < hi ? lo + len : hi;
    }
}

/* Center x for a label with its baseline at y, moved to keep it 2 px inside
 * a canvas W px wide. Stays at x where the label is too wide for that, or
 * beside a title, which it could run into. */
static inline int fastchart_fit_center(fastchart_target_t *t,
    const char *font_path, double font_size, const char *text,
    int x, int y, int W, int title_bottom)
{
    int half = fastchart_text_width(t, font_path, font_size, text) / 2 + 3;
    int line_h = fastchart_text_line_height(t, font_path, font_size);
    if (2 * half > W || y - line_h * 4 / 5 < title_bottom) return x;
    if (x > W - half) return W - half;
    return x < half ? half : x;
}

/* Shared decoder keeps measured and emitted glyphs aligned. Invalid or
 * truncated sequences yield U+FFFD and advance one byte; NULL marks end. */
static zend_always_inline const unsigned char *fc_utf8_next_cp(
    const unsigned char *p, const unsigned char *end, uint32_t *out_cp)
{
	if (p >= end) return NULL;
	unsigned char c0 = p[0];
	if (c0 < 0x80) { *out_cp = c0; return p + 1; }

	/* Every following byte must be a 10xxxxxx continuation. Without
	 * that check a lead byte followed by ASCII (e.g. 0xC2 'A') would be
	 * folded into one bogus codepoint, swallowing the trailing char and
	 * desyncing measurement from emission. Reject overlong encodings,
	 * UTF-16 surrogates, and values above U+10FFFF too; on any invalid
	 * sequence emit U+FFFD and advance exactly one byte. */
	if ((c0 & 0xE0) == 0xC0 && p + 1 < end
	    && (p[1] & 0xC0) == 0x80) {
		uint32_t cp = ((uint32_t)(c0 & 0x1F) << 6) | (p[1] & 0x3F);
		if (cp >= 0x80) { *out_cp = cp; return p + 2; }
	} else if ((c0 & 0xF0) == 0xE0 && p + 2 < end
	    && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
		uint32_t cp = ((uint32_t)(c0 & 0x0F) << 12)
		            | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
		if (cp >= 0x800 && (cp < 0xD800 || cp > 0xDFFF)) {
			*out_cp = cp; return p + 3;
		}
	} else if ((c0 & 0xF8) == 0xF0 && p + 3 < end
	    && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80
	    && (p[3] & 0xC0) == 0x80) {
		uint32_t cp = ((uint32_t)(c0 & 0x07) << 18)
		            | ((uint32_t)(p[1] & 0x3F) << 12)
		            | ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
		if (cp >= 0x10000 && cp <= 0x10FFFF) {
			*out_cp = cp; return p + 4;
		}
	}

	*out_cp = 0xFFFD;
	return p + 1;
}

#endif /* FASTCHART_TEXT_H */
