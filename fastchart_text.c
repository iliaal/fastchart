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
#include <string.h>
#include <stdio.h>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "php_fastchart.h"
#include "fastchart_text.h"
#include "fastchart_target.h"
#include "fastchart_svg.h"
#include "fastchart_pdf.h"

/* Measure a UTF-8 byte range at the given point size + DPI using
 * FreeType directly. text_len is the byte count (NOT codepoint count);
 * the function does NOT require NUL termination, so callers can pass
 * arbitrary slices of a larger buffer. out_w / out_h receive the
 * pixel-space width and the ascender-to-descender height. Returns 0
 * on success, -1 on FT failure. Width sums each glyph's advance.x
 * (in 26.6 fixed-point pixels). Height is the face's bbox in pixel
 * units at the configured size. */
static int fc_ft_measure(const char *font_path, double size_pt, int dpi,
                         const char *text, size_t text_len,
                         int *out_w, int *out_h)
{
    if (!font_path || !text) return -1;
    if (dpi <= 0) dpi = 96;

    /* The per-thread cache owns the face; do not call FT_Done_Face. */
    FT_Face face = fastchart_ft_face(font_path);
    if (!face) return -1;
    /* Size in 1/64 of a point at the given DPI. Always set: the
     * cached face's size carries over from whatever the last caller
     * configured, and a miss in the advance cache below loads a glyph
     * that must read this size. */
    int32_t size_64 = (int32_t)(size_pt * 64.0);
    if (FT_Set_Char_Size(face, (FT_F26Dot6)size_64, 0, dpi, dpi)) {
        return -1;
    }

    long total_w_64 = 0;
    const unsigned char *p = (const unsigned char *)text;
    const unsigned char *end = p + text_len;
    uint32_t cp;
    /* Shared walker: invalid bytes measure as U+FFFD with a real
     * advance, matching what the SVG/PDF emitters will draw. The advance
     * comes from the measure cache (keyed on the size set above), so a
     * repeated glyph costs no FT_Load_Glyph. */
    while ((p = fc_utf8_next_cp(p, end, &cp)) != NULL) {
        int32_t adv;
        if (fastchart_measured_advance(face, size_64, dpi, cp, &adv) != 0)
            continue;
        total_w_64 += adv;
    }

    int w = (int)((total_w_64 + 32) / 64);
    /* Height: ascender + |descender| (both in font units, scale to px).
     * units_per_EM is the design-space unit count; size_px is the
     * pixel size at the current DPI. */
    double size_px = size_pt * (double)dpi / 72.0;
    int h;
    if (face->units_per_EM > 0) {
        h = (int)((face->ascender - face->descender) * size_px
                  / face->units_per_EM + 0.5);
    } else {
        h = (int)(size_px + 0.5);
    }

    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return 0;
}

/* Per-line vertical advance for multi-line strings. ascender +
 * descender + 20% leading. Falls back to size*1.4 on FT failure. */
static int line_advance(int dpi, const char *font_path, double font_size)
{
    int w, h;
    if (fc_ft_measure(font_path, font_size, dpi, "Mg9j", 4, &w, &h) != 0) {
        return (int)(font_size * 1.4 + 0.5);
    }
    if (h <= 0) return (int)(font_size * 1.4 + 0.5);
    return h * 6 / 5;  /* +20% leading */
}

/* Font loss between setter and draw degrades to missing text. Check face
 * and size before flattening; size_px matches the emitters' rounding. */
static int fc_flatten_usable(const char *font_path, double size_px,
                             char *err_buf, size_t err_buf_n)
{
    FT_Face face = fastchart_ft_face(font_path);
    if (!face) {
        if (err_buf && err_buf_n) {
            snprintf(err_buf, err_buf_n, "font could not be loaded");
        }
        return -1;
    }
    FT_UInt pix = (FT_UInt)(size_px + 0.5);
    if (pix < 1) pix = 1;
    if (FT_Set_Pixel_Sizes(face, 0, pix)) {
        if (err_buf && err_buf_n) {
            snprintf(err_buf, err_buf_n, "font size setup failed");
        }
        return -1;
    }
    return 0;
}

/* Map fastchart_align to FASTCHART_TARGET_ALIGN_*. The numeric values
 * happen to match today; the explicit translation keeps the layers
 * decoupled if either enum is re-ordered. */
static int align_to_target(fastchart_align a)
{
    switch (a) {
        case FASTCHART_ALIGN_CENTER: return FASTCHART_TARGET_ALIGN_CENTER;
        case FASTCHART_ALIGN_RIGHT:  return FASTCHART_TARGET_ALIGN_RIGHT;
        case FASTCHART_ALIGN_LEFT:
        default:                     return FASTCHART_TARGET_ALIGN_LEFT;
    }
}

void fastchart_text_overhang(const char *font_path, double font_size,
                             const char *text, bool align_right, int width,
                             double *out_left, double *out_right)
{
    *out_left = *out_right = 0;
    if (!font_path || !text
        || fc_flatten_usable(font_path, font_size * (4.0 / 3.0), NULL, 0) != 0) {
        return;
    }
    FT_Face face = fastchart_ft_face(font_path);
    /* The size set above, in 1/64 of a point at 96 dpi. */
    int32_t size_64 = (int32_t)face->size->metrics.x_ppem * 48;
    bool any = false;
    for (const char *line = text; ; ) {
        const char *nl = strchr(line, '\n');
        const unsigned char *p = (const unsigned char *)line;
        const unsigned char *end = p + (nl ? (size_t)(nl - line) : strlen(line));
        uint32_t cp, first = 0, last = 0;
        long advance = 0;
        int32_t adv;
        while ((p = fc_utf8_next_cp(p, end, &cp)) != NULL) {
            if (!first) first = cp;
            last = cp;
            if (fastchart_measured_advance(face, size_64, 96, cp, &adv) == 0) advance += adv;
        }
        /* Only the ends of a line can reach past its advance width. */
        double past[2] = { 0, 0 };
        for (int i = 0; first && i < 2; i++) {
            if (FT_Load_Glyph(face, FT_Get_Char_Index(face, i ? last : first),
                              FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING)) {
                continue;
            }
            const FT_Glyph_Metrics *m = &face->glyph->metrics;
            past[i] = (i ? m->horiBearingX + m->width - m->horiAdvance
                         : -m->horiBearingX) / 64.0;
        }
        if (first) {
            double start = align_right ? width - advance / 64.0 : 0;
            double left = past[0] - start, right = start + advance / 64.0 + past[1] - width;
            if (!any || left > *out_left) *out_left = left;
            if (!any || right > *out_right) *out_right = right;
            any = true;
        }
        if (!nl) break;
        line = nl + 1;
    }
}

int fastchart_text_draw(fastchart_target_t *t,
                        const char *font_path, double font_size,
                        int color, int x, int y,
                        fastchart_align align,
                        const char *text,
                        char *err_buf, size_t err_buf_n)
{
    if (!font_path || !*font_path) {
        if (err_buf && err_buf_n) snprintf(err_buf, err_buf_n, "no font path set");
        return -1;
    }
    if (!text || !*text) return 0;
    if (t->boxes) {
        return fastchart_text_draw_lines(t, font_path, font_size, color, x, y, align,
                                         0, text, NULL, err_buf, err_buf_n);
    }

    /* SVG path. text-anchor handles horizontal alignment so we don't
     * pre-measure; pass the alignment hint through and emit one
     * <text> per line. size_pt -> CSS px at 96 DPI baseline:
     * px = pt * 4/3. 20% leading matches the measured line advance.
     * Branch on the target's text mode: PATHS flattens to <path>
     * glyphs via FreeType; NATIVE keeps <text>. */
    char family[64];
    /* The family name is consumed only by the NATIVE <text> branch;
     * PATHS mode and every raster/PDF render pay nothing for it. Resolve
     * lazily. The kind check short-circuits before reading the svg union
     * member when the target is PDF. */
    int native = (t->kind != FASTCHART_TARGET_PDF
                  && t->u.svg.text_mode == FASTCHART_SVG_TEXT_NATIVE);
    if (native)
        fastchart_target_resolve_font_family(t, font_path, family,
                                             sizeof(family));
    double size_px = font_size * (4.0 / 3.0);
    uint32_t rgba = fastchart_target_color_to_rgba(t, color);
    int svg_align = align_to_target(align);
    /* Same measured advance the measure path uses, so multi-line
     * layout reservations match what gets drawn. */
    double line_step =
        (double)line_advance(fastchart_target_get_dpi(t), font_path,
                             font_size);
    /* Flattening skips unusable fonts; NATIVE needs no FreeType. */
    int flatten = 0;
#ifdef HAVE_FASTCHART_PDF
    if (t->kind == FASTCHART_TARGET_PDF) flatten = 1;
    else flatten = (t->u.svg.text_mode == FASTCHART_SVG_TEXT_PATHS);
#else
    flatten = (t->u.svg.text_mode == FASTCHART_SVG_TEXT_PATHS);
#endif
    if (flatten && fc_flatten_usable(font_path, size_px,
                                     err_buf, err_buf_n) != 0) {
        return 0;
    }

    /* Emit each line directly from the source pointer + byte length.
     * fc_svg_emit_text and fc_svg_emit_text_as_path both accept a
     * (text, len) pair, so no intermediate NUL-terminated copy (which
     * could split a UTF-8 sequence or truncate long lines) is needed. */
    double line_y = (double)y;
    const char *p = text;
    while (!fastchart_oom_pending()) {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);

        if (len > 0) {
#ifdef HAVE_FASTCHART_PDF
            if (t->kind == FASTCHART_TARGET_PDF) {
                fc_pdf_emit_text_as_path(t->u.pdf.state, (double)x, line_y,
                                          font_path, size_px, rgba,
                                          0.0, svg_align, p, len);
            } else
#endif
            if (t->u.svg.text_mode == FASTCHART_SVG_TEXT_PATHS) {
                fc_svg_emit_text_as_path(t->u.svg.buf, (double)x, line_y,
                                          font_path, size_px, rgba,
                                          0.0, svg_align, p, len);
            } else {
                fc_svg_emit_text(t->u.svg.buf, (double)x, line_y,
                                 family, size_px, rgba,
                                 0.0, svg_align, p, len);
            }
        }
        if (!end) break;
        p = end + 1;
        line_y += line_step;
    }
    return 0;
}

static void add_box(fastchart_text_box **items, int *n, int *cap, fastchart_text_box box);

/* The same for its letters, with a box for each of their parts, like the dot and
 * the stem of an "i", if `boxes` isn't NULL. */
static fastchart_ink line_ink(const char *font_path, double font_size,
                              const char *text, size_t len, fastchart_text_boxes *boxes)
{
    fastchart_ink ink = { 0, 0, 0, 0, 0 };
    double size_px = font_size * (4.0 / 3.0);
    if (fc_flatten_usable(font_path, size_px, NULL, 0) != 0) return ink;
    FT_Face face = fastchart_ft_face(font_path);
    uint16_t pix = size_px + 0.5 < 1 ? 1 : (uint16_t)(size_px + 0.5);
    const unsigned char *p = (const unsigned char *)text, *end = p + len;
    uint32_t cp;
    bool any = false;
    while ((p = fc_utf8_next_cp(p, end, &cp)) != NULL) {
        const fc_glyph_cache_entry *glyph = fastchart_resolve_glyph(face, pix, cp);
        if (!glyph) continue;
        if (glyph->n_ops > 0) {
            double x0 = ink.width + glyph->x0, x1 = ink.width + glyph->x1;
            if (!any || x0 < ink.left) ink.left = x0;
            if (!any || x1 > ink.right) ink.right = x1;
            if (!any || -glyph->y0 > ink.above) ink.above = -glyph->y0;
            if (!any || glyph->y1 > ink.below) ink.below = glyph->y1;
            any = true;
        }
        const float *at = glyph->pts;
        for (int op = 0; boxes && op < glyph->n_ops; ) {
            /* One part: a move and what follows it. */
            double x0 = at[0], x1 = x0, y0 = at[1], y1 = y0;
            do {
                int n = glyph->ops[op] == 'Q' ? 2 : glyph->ops[op] == 'C' ? 3 : 1;
                for (; n > 0; n--, at += 2) {
                    if (at[0] < x0) x0 = at[0];
                    if (at[0] > x1) x1 = at[0];
                    if (at[1] < y0) y0 = at[1];
                    if (at[1] > y1) y1 = at[1];
                }
                op++;
            } while (op < glyph->n_ops && glyph->ops[op] != 'M');
            add_box(&boxes->letters, &boxes->n_letters, &boxes->letters_cap, (fastchart_text_box) {
                .u0 = ink.width + x0, .u1 = ink.width + x1, .v0 = y0, .v1 = y1,
            });
        }
        ink.width += glyph->advance_x_64 / 64.0;
    }
    return ink;
}

fastchart_ink fastchart_text_ink(const char *font_path, double font_size,
                                 const char *text, size_t len)
{
    return line_ink(font_path, font_size, text, len, NULL);
}

/* More texts than this are not checked against each other. */
#define MAX_TEXT_BOXES 1000

void fastchart_text_boxes_free(fastchart_text_boxes *boxes)
{
    if (boxes->items) efree(boxes->items);
    if (boxes->letters) efree(boxes->letters);
    memset(boxes, 0, sizeof(*boxes));
}

static void add_box(fastchart_text_box **items, int *n, int *cap, fastchart_text_box box)
{
    for (int i = 0; i < 4; i++) {
        double u = i & 1 ? box.u1 : box.u0, v = i & 2 ? box.v1 : box.v0;
        double x = u * box.cos_t + v * box.sin_t, y = v * box.cos_t - u * box.sin_t;
        if (i == 0 || x < box.x0) box.x0 = x;
        if (i == 0 || x > box.x1) box.x1 = x;
        if (i == 0 || y < box.y0) box.y0 = y;
        if (i == 0 || y > box.y1) box.y1 = y;
    }
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 64;
        *items = safe_erealloc(*items, *cap, sizeof(box), 0);
    }
    (*items)[(*n)++] = box;
}

static void keep_box(fastchart_text_boxes *boxes, fastchart_text_box box)
{
    if (boxes->n == MAX_TEXT_BOXES) boxes->full = true;
    if (!boxes->full) add_box(&boxes->items, &boxes->n, &boxes->cap, box);
}

void fastchart_text_keep_clear(fastchart_target_t *t, double x0, double y0,
                               double x1, double y1)
{
    if (!t->boxes) return;
    keep_box(t->boxes, (fastchart_text_box) {
        .cos_t = 1, .u0 = x0, .u1 = x1, .v0 = y0, .v1 = y1,
    });
}

/* The boxes of one line that is drawn at x, y. */
static void keep_line(fastchart_text_boxes *boxes, const char *font, double size,
                      double x, double y, fastchart_align align, double cos_t,
                      double sin_t, const char *text, size_t len)
{
    if (boxes->full) return;
    int first = boxes->n_letters;
    fastchart_ink ink = line_ink(font, size, text, len, boxes);
    if (ink.right <= ink.left) return;
    double u = x * cos_t - y * sin_t, v = x * sin_t + y * cos_t;
    if (align == FASTCHART_ALIGN_CENTER) u -= ink.width / 2;
    if (align == FASTCHART_ALIGN_RIGHT) u -= ink.width;
    fastchart_text_box box = {
        .cos_t = cos_t, .sin_t = sin_t, .u0 = u + ink.left, .u1 = u + ink.right,
        .v0 = v - ink.above, .v1 = v + ink.below,
        .first = first, .n = boxes->n_letters - first,
    };
    for (int i = first; i < boxes->n_letters; i++) {
        fastchart_text_box *letter = &boxes->letters[i];
        int at = i;
        letter->cos_t = cos_t;
        letter->sin_t = sin_t;
        letter->u0 += u;
        letter->u1 += u;
        letter->v0 += v;
        letter->v1 += v;
        add_box(&boxes->letters, &at, &boxes->letters_cap, *letter);
    }
    keep_box(boxes, box);
}

/* By how much two boxes overlap in the directions of `a`. */
static double overlap_along(const fastchart_text_box *a, const fastchart_text_box *b)
{
    double u0 = INFINITY, u1 = -INFINITY, v0 = INFINITY, v1 = -INFINITY;
    for (int i = 0; i < 4; i++) {
        double bu = i & 1 ? b->u1 : b->u0, bv = i & 2 ? b->v1 : b->v0;
        double x = bu * b->cos_t + bv * b->sin_t, y = bv * b->cos_t - bu * b->sin_t;
        double u = x * a->cos_t - y * a->sin_t, v = x * a->sin_t + y * a->cos_t;
        u0 = fmin(u0, u);
        u1 = fmax(u1, u);
        v0 = fmin(v0, v);
        v1 = fmax(v1, v);
    }
    return fmin(fmin(a->u1, u1) - fmax(a->u0, u0), fmin(a->v1, v1) - fmax(a->v0, v0));
}

static double box_overlap(const fastchart_text_box *a, const fastchart_text_box *b)
{
    if (b->x0 >= a->x1 || b->x1 <= a->x0 || b->y0 >= a->y1 || b->y1 <= a->y0) return 0;
    return fmin(overlap_along(a, b), overlap_along(b, a));
}

static int compare_boxes(const void *a, const void *b)
{
    double l = ((const fastchart_text_box *)a)->x0, r = ((const fastchart_text_box *)b)->x0;
    return (l > r) - (l < r);
}

/* In pixels. Less than this doesn't show. */
#define VISIBLE_CUT 0.25
#define VISIBLE_OVERLAP 0.65

enum { CLASH_BOXES = 1, CLASH_LETTERS = 1000, CLASH_CUT = 1000000 };

static int pair_clash(const fastchart_text_boxes *boxes, const fastchart_text_box *a,
                      const fastchart_text_box *b)
{
    if ((a->n == 0 && b->n == 0) || box_overlap(a, b) <= VISIBLE_OVERLAP) return 0;
    if (a->n == 0 || b->n == 0) return CLASH_LETTERS;
    for (int i = a->first; i < a->first + a->n; i++) {
        const fastchart_text_box *letter = &boxes->letters[i];
        if (box_overlap(letter, b) <= VISIBLE_OVERLAP) continue;
        for (int j = b->first; j < b->first + b->n; j++) {
            if (box_overlap(letter, &boxes->letters[j]) > VISIBLE_OVERLAP) return CLASH_LETTERS;
        }
    }
    return CLASH_BOXES;
}

int fastchart_text_clashes(fastchart_text_boxes *boxes, int width, int height, int most)
{
    int n = 0;
    if (boxes->n > 1) qsort(boxes->items, boxes->n, sizeof(*boxes->items), compare_boxes);
    for (int i = 0; i < boxes->n && n < most; i++) {
        const fastchart_text_box *a = &boxes->items[i];
        /* A level text at the top, like the highest Y label, is where it is in
         * every layout. */
        double over = a->sin_t == 0 ? 0 : -a->y0;
        over = fmax(fmax(over, a->y1 - height), fmax(-a->x0, a->x1 - width));
        if (a->n > 0 && over > VISIBLE_CUT) n += CLASH_CUT;
        for (int j = i + 1; j < boxes->n && n < most; j++) {
            if (boxes->items[j].x0 >= a->x1) break;
            n += pair_clash(boxes, a, &boxes->items[j]);
        }
    }
    return n;
}

int fastchart_text_draw_rotated(fastchart_target_t *t,
                                const char *font_path, double font_size,
                                int color, int x, int y,
                                fastchart_align align, double angle_deg,
                                const char *text,
                                char *err_buf, size_t err_buf_n)
{
    return fastchart_text_draw_lines(t, font_path, font_size, color, x, y, align,
                                     angle_deg, text, NULL, err_buf, err_buf_n);
}

int fastchart_text_draw_lines(fastchart_target_t *t,
                              const char *font_path, double font_size,
                              int color, int x, int y,
                              fastchart_align align, double angle_deg,
                              const char *text, const double *offsets,
                              char *err_buf, size_t err_buf_n)
{
    if (!font_path || !*font_path) {
        if (err_buf && err_buf_n) snprintf(err_buf, err_buf_n, "no font path set");
        return -1;
    }
    if (!text || !*text) return 0;
    fastchart_note_line_breaks(t, text);

    /* SVG path. fc_svg_emit_text handles rotation via transform=
     * "rotate(angle, x, y)"; text-anchor handles alignment.
     *
     * Multi-line: split on \n and emit one rotated <text> per line.
     * Each line's anchor is offset PERPENDICULAR to the rotation
     * direction so the lines stack along the rotated y-axis. For
     * rotation by angle θ (CCW), a vertical line-step of S becomes:
     *   delta_x = S * sin(θ)
     *   delta_y = S * cos(θ)
     * One element with raw \n bytes would not work: SVG <text>
     * collapses \n to whitespace, while measure() reports the
     * multi-line height. */
    char family[64];
    /* Family name only feeds the NATIVE <text> branch; resolve lazily so
     * PATHS mode and PDF/raster renders skip the cache scan + snprintfs. */
    int native = (t->kind != FASTCHART_TARGET_PDF && !t->boxes
                  && t->u.svg.text_mode == FASTCHART_SVG_TEXT_NATIVE);
    if (native)
        fastchart_target_resolve_font_family(t, font_path, family,
                                             sizeof(family));
    double size_px = font_size * (4.0 / 3.0);
    uint32_t rgba = fastchart_target_color_to_rgba(t, color);
    int svg_align = align_to_target(align);
    /* Same measured advance the measure path uses; see draw above. */
    double line_step =
        (double)line_advance(fastchart_target_get_dpi(t), font_path,
                             font_size);
    /* Flattening skips unusable fonts. */
    int flatten = 0;
#ifdef HAVE_FASTCHART_PDF
    if (t->kind == FASTCHART_TARGET_PDF) flatten = 1;
    else flatten = (t->u.svg.text_mode == FASTCHART_SVG_TEXT_PATHS);
#else
    flatten = (t->u.svg.text_mode == FASTCHART_SVG_TEXT_PATHS);
#endif
    if (flatten && fc_flatten_usable(font_path, size_px,
                                     err_buf, err_buf_n) != 0) {
        return 0;
    }
    double rad = angle_deg * M_PI / 180.0;
    double sin_t = sin(rad);
    double cos_t = cos(rad);

    int line_no = 0;
    const char *p = text;
    while (!fastchart_oom_pending()) {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);

        if (len > 0) {
            double offset = offsets ? offsets[line_no] : line_no * line_step;
            double line_x = (double)x + offset * sin_t;
            double line_y = (double)y + offset * cos_t;
            if (t->boxes) {
                keep_line(t->boxes, font_path, font_size, line_x, line_y, align,
                          cos_t, sin_t, p, len);
            } else
#ifdef HAVE_FASTCHART_PDF
            if (t->kind == FASTCHART_TARGET_PDF) {
                fc_pdf_emit_text_as_path(t->u.pdf.state, line_x, line_y,
                                          font_path, size_px, rgba,
                                          angle_deg, svg_align, p, len);
            } else
#endif
            if (t->u.svg.text_mode == FASTCHART_SVG_TEXT_PATHS) {
                fc_svg_emit_text_as_path(t->u.svg.buf, line_x, line_y,
                                          font_path, size_px, rgba,
                                          angle_deg, svg_align, p, len);
            } else {
                fc_svg_emit_text(t->u.svg.buf, line_x, line_y,
                                 family, size_px, rgba,
                                 angle_deg, svg_align, p, len);
            }
        }
        if (!end) break;
        p = end + 1;
        line_no++;
    }
    return 0;
}

int fastchart_text_measure(fastchart_target_t *t,
                           const char *font_path, double font_size,
                           const char *text,
                           int *out_w, int *out_h,
                           char *err_buf, size_t err_buf_n)
{
    if (!font_path || !*font_path) {
        if (err_buf && err_buf_n) {
            snprintf(err_buf, err_buf_n, "no font path set");
        }
        return -1;
    }
    if (!text || !*text) {
        if (out_w) *out_w = 0;
        if (out_h) *out_h = 0;
        return 0;
    }

    int dpi = t ? fastchart_target_get_dpi(t) : 96;

    /* Multi-line: width = max line width, height = first ascender +
     * (n_lines - 1) * advance. Mirror the draw path's per-line
     * stepping so layout reservations match what gets drawn. */
    if (strchr(text, '\n')) {
        int adv = line_advance(dpi, font_path, font_size);
        int max_w = 0, n_lines = 0;
        int first_h = 0;
        const char *p = text;
        while (1) {
            const char *end = strchr(p, '\n');
            size_t len = end ? (size_t)(end - p) : strlen(p);
            n_lines++;
            if (len > 0) {
                int w = 0, h = 0;
                if (fc_ft_measure(font_path, font_size, dpi, p, len, &w, &h) != 0) {
                    /* Mirror the single-line path: a measurement failure
                     * must surface, not be silently skipped with stale
                     * bounds (callers reserve layout from out_w/out_h). */
                    if (err_buf && err_buf_n) {
                        snprintf(err_buf, err_buf_n, "FreeType measure failed");
                    }
                    return -1;
                }
                if (w > max_w) max_w = w;
                if (first_h == 0) first_h = h;
            }
            if (!end) break;
            p = end + 1;
        }
        if (out_w) *out_w = max_w;
        if (out_h) *out_h = first_h + (n_lines - 1) * adv;
        return 0;
    }

    int w = 0, h = 0;
    if (fc_ft_measure(font_path, font_size, dpi, text, strlen(text), &w, &h) != 0) {
        if (err_buf && err_buf_n) {
            snprintf(err_buf, err_buf_n, "FreeType measure failed");
        }
        return -1;
    }
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return 0;
}
