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
#include "Zend/zend_smart_str.h"
#include <math.h>
#include <float.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include "fastchart_target.h"
#include "fastchart_svg.h"
#include "fastchart_text.h"
#include "php_fastchart.h"  /* fc_glyph_cache_entry layout for cache replay */

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Local: append a string literal to buf. Avoids one strlen per call vs
 * smart_str_appends. The `"" s ""` concatenation only compiles when s is
 * a string literal, so a stray pointer arg (whose sizeof would be the
 * pointer width, silently truncating) is a build error rather than a
 * runtime bug. */
#define FC_APPENDS(buf, s) \
	smart_str_appendl((buf), "" s "", sizeof("" s "") - 1)

static const char fc_digit_pairs[201] =
	"0001020304050607080910111213141516171819"
	"2021222324252627282930313233343536373839"
	"4041424344454647484950515253545556575859"
	"6061626364656667686970717273747576777879"
	"8081828384858687888990919293949596979899";

/* Most SVG coordinates have at most four integer digits. Two digits per
 * step avoid the per-digit division loop. */
static zend_always_inline size_t fc_put_uint(char *out, zend_ulong u)
{
	size_t n = 0;
	if (EXPECTED(u < 10000)) {
		unsigned v = (unsigned)u;
		if (v < 10) {
			out[0] = (char)('0' + v);
			return 1;
		}
		if (v >= 100) {
			unsigned hi = v / 100;
			v -= hi * 100;
			if (hi >= 10) {
				memcpy(out, fc_digit_pairs + 2 * hi, 2);
				n = 2;
			} else {
				out[0] = (char)('0' + hi);
				n = 1;
			}
			memcpy(out + n, fc_digit_pairs + 2 * v, 2);
			return n + 2;
		}
		memcpy(out, fc_digit_pairs + 2 * v, 2);
		return 2;
	}
	char rev[MAX_LENGTH_OF_LONG + 1];
	int k = 0;
	while (u >= 100) {
		zend_ulong q = u / 100;
		unsigned r = (unsigned)(u - q * 100);
		rev[k++] = fc_digit_pairs[2 * r + 1];
		rev[k++] = fc_digit_pairs[2 * r];
		u = q;
	}
	if (u >= 10) {
		rev[k++] = fc_digit_pairs[2 * u + 1];
		rev[k++] = fc_digit_pairs[2 * u];
	} else {
		rev[k++] = (char)('0' + u);
	}
	while (k) out[n++] = rev[--k];
	return n;
}

static zend_always_inline void fc_append_int(smart_str *buf, zend_long v)
{
	char tmp[24];
	size_t n = 0;
	zend_ulong u = (zend_ulong)v;
	if (v < 0) {
		tmp[n++] = '-';
		u = (zend_ulong)0 - u;
	}
	n += fc_put_uint(tmp + n, u);
	smart_str_appendl(buf, tmp, n);
}

void fc_svg_fmt_num(smart_str *buf, double v)
{
    /* %.1f-equivalent, locale-independent and allocation-free: this is the
     * hottest formatter (every coordinate of every primitive), so skip
     * snprintf's format-parse + dtoa. Integer-valued inputs (the common
     * case: pixel coords) take the exact fast path; the fractional tail
     * rounds via nearbyint under the default FE_TONEAREST, matching %.1f.
     * Coordinates are canvas-bounded (< 2^31), so the cast is exact. */
    if (v == 0.0) { smart_str_appendc(buf, '0'); return; }
    int neg = v < 0.0;
    double av = neg ? -v : v;
    /* Self-protect the cast below: real coordinates are canvas-bounded,
     * but guard a non-finite or out-of-long-long-range value (a future
     * caller, a pre-clamp coordinate) rather than hit (long long) UB.
     * !(av < 9.0e18) is true for NaN, +Inf, and any av past the cast's
     * safe range (9.0e18 < 2^63). */
    if (!(av < 9.0e18)) { smart_str_appendc(buf, '0'); return; }
    long long ip = (long long)av;                        /* integer part */
    int d = (int)nearbyint((av - (double)ip) * 10.0);    /* first decimal */
    if (d >= 10) { ip++; d -= 10; }                      /* tail rounded to 1.0 */
    if (ip == 0 && d == 0) { smart_str_appendc(buf, '0'); return; }  /* -0.0x -> 0 */
    char out[32];
    size_t n = 0;
    if (neg) out[n++] = '-';
    zend_long zl = (zend_long)ip;
    zend_ulong magnitude = zl < 0 ? (zend_ulong)0 - (zend_ulong)zl : (zend_ulong)zl;
    if (UNEXPECTED(zl < 0)) out[n++] = '-';
    n += fc_put_uint(out + n, magnitude);
    if (d) {
        out[n++] = '.';
        out[n++] = (char)('0' + d);
    }
    smart_str_appendl(buf, out, n);
}

void fc_svg_fmt_color(smart_str *buf, uint32_t rgba)
{
    int a = (int)((rgba >> 24) & 0xFF);
    int r = (int)((rgba >> 16) & 0xFF);
    int g = (int)((rgba >>  8) & 0xFF);
    int b = (int)( rgba        & 0xFF);
    static const char hexd[] = "0123456789ABCDEF";
    if (a == 0xFF) {
        /* Hand-rolled hex emit: this runs once per primitive fill and
         * stroke, and snprintf's format parse alone is ~60x the cost
         * (same rationale as fc_svg_fmt_num above). */
        char tmp[7];
        tmp[0] = '#';
        tmp[1] = hexd[r >> 4]; tmp[2] = hexd[r & 15];
        tmp[3] = hexd[g >> 4]; tmp[4] = hexd[g & 15];
        tmp[5] = hexd[b >> 4]; tmp[6] = hexd[b & 15];
        smart_str_appendl(buf, tmp, sizeof(tmp));
        return;
    }
    /* Emit the channels via locale-immune integer appends. The alpha is
     * emitted with integer math (round-half-up; exact halves cannot
     * occur since a*2000 is even and 255*(2k+1) is odd), matching the
     * previous "%.3f" output byte-for-byte with no locale fixup. */
    FC_APPENDS(buf, "rgba(");
    fc_append_int(buf, (zend_long)r); smart_str_appendc(buf, ',');
    fc_append_int(buf, (zend_long)g); smart_str_appendc(buf, ',');
    fc_append_int(buf, (zend_long)b); smart_str_appendc(buf, ',');
    int mille = (a * 1000 + 127) / 255;   /* alpha in thousandths, 0..996 */
    char ftmp[5];
    ftmp[0] = '0';
    ftmp[1] = '.';
    ftmp[2] = (char)('0' + mille / 100);
    ftmp[3] = (char)('0' + (mille / 10) % 10);
    ftmp[4] = (char)('0' + mille % 10);
    smart_str_appendl(buf, ftmp, sizeof(ftmp));
    smart_str_appendc(buf, ')');
}

/* XML 1.0 PCDATA allows TAB (0x09), LF (0x0A), CR (0x0D), and Unicode
 * 0x20..0xD7FF / 0xE000..0xFFFD / 0x10000..0x10FFFF. Everything else
 * (C0 controls except TAB/LF/CR, surrogates, ill-formed UTF-8) makes
 * a conforming XML parser reject the document.
 *
 * fc_svg_escape walks the byte string and:
 *   - HTML-escapes the five XML metacharacters
 *   - validates UTF-8 byte sequences (length byte + continuation
 *     bytes + non-overlong + no surrogates)
 *   - replaces XML-invalid C0 bytes and any ill-formed UTF-8 with
 *     U+FFFD (UTF-8 EF BF BD)
 *
 * Embedded NUL is rejected at setter time so the loop normally
 * won't see one; the replacement path catches it defensively. */
static inline void fc_emit_run(smart_str *buf, const char *s,
                               size_t run_start, size_t i)
{
    if (i > run_start) {
        smart_str_appendl(buf, s + run_start, i - run_start);
    }
}

void fc_svg_escape(smart_str *buf, const char *s, size_t len)
{
    if (!s || len == 0) return;
    static const char REPL[] = "\xEF\xBF\xBD";  /* U+FFFD */
    size_t run_start = 0;
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];

        /* Fast path: ASCII printable (0x20..0x7E excluding the five
         * metacharacters): keep walking, the trailing append flushes
         * the run. */
        if (c >= 0x20 && c < 0x80) {
            const char *esc = NULL;
            switch (c) {
                case '&':  esc = "&amp;";   break;
                case '<':  esc = "&lt;";    break;
                case '>':  esc = "&gt;";    break;
                case '"':  esc = "&quot;";  break;
                case '\'': esc = "&apos;";  break;
            }
            if (esc) {
                fc_emit_run(buf, s, run_start, i);
                smart_str_appends(buf, esc);
                run_start = ++i;
            } else {
                i++;
            }
            continue;
        }

        /* Allowed C0 controls pass through. */
        if (c == 0x09 || c == 0x0A || c == 0x0D) { i++; continue; }

        /* C0 controls outside TAB/LF/CR -> U+FFFD. */
        if (c < 0x20) {
            fc_emit_run(buf, s, run_start, i);
            smart_str_appendl(buf, REPL, sizeof(REPL) - 1);
            run_start = ++i;
            continue;
        }

        /* UTF-8 multi-byte. Decode + validate the next sequence.
         *   2-byte: 110xxxxx 10xxxxxx        -> U+0080..U+07FF
         *   3-byte: 1110xxxx 10xxxxxx 10xxxxxx -> U+0800..U+FFFF
         *           (excluding surrogates U+D800..U+DFFF)
         *   4-byte: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx -> U+10000..U+10FFFF
         * Lone continuation bytes (0x80..0xBF leading) and the
         * disallowed C1 range (0xC0, 0xC1, 0xF5..0xFF) are invalid. */
        int n;
        uint32_t cp;
        uint32_t cp_min;
        if      (c < 0xC2)                  { n = 0; cp = 0; cp_min = 0; }
        else if (c < 0xE0) { n = 2; cp = c & 0x1F; cp_min = 0x80; }
        else if (c < 0xF0) { n = 3; cp = c & 0x0F; cp_min = 0x800; }
        else if (c < 0xF5) { n = 4; cp = c & 0x07; cp_min = 0x10000; }
        else               { n = 0; cp = 0; cp_min = 0; }

        if (n == 0 || i + (size_t)n > len) {
            fc_emit_run(buf, s, run_start, i);
            smart_str_appendl(buf, REPL, sizeof(REPL) - 1);
            run_start = ++i;
            continue;
        }

        int ok = 1;
        for (int k = 1; k < n; k++) {
            unsigned char cc = (unsigned char)s[i + k];
            if ((cc & 0xC0) != 0x80) { ok = 0; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok
            || cp < cp_min
            || (cp >= 0xD800 && cp <= 0xDFFF)
            || cp == 0xFFFE || cp == 0xFFFF
            || cp > 0x10FFFF) {
            fc_emit_run(buf, s, run_start, i);
            smart_str_appendl(buf, REPL, sizeof(REPL) - 1);
            /* Advance by one byte only and resync on the next start
             * byte rather than skipping `n` bytes of garbage. */
            run_start = ++i;
            continue;
        }

        i += (size_t)n;
    }
    fc_emit_run(buf, s, run_start, i);
}

void fc_svg_emit_doc_open(smart_str *buf, int width, int height)
{
    FC_APPENDS(buf,
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"
        "<svg xmlns=\"http://www.w3.org/2000/svg\" "
        "xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
        "width=\"");
    smart_str_append_long(buf, width);
    FC_APPENDS(buf, "\" height=\"");
    smart_str_append_long(buf, height);
    FC_APPENDS(buf, "\" viewBox=\"0 0 ");
    smart_str_append_long(buf, width);
    smart_str_appendc(buf, ' ');
    smart_str_append_long(buf, height);
    FC_APPENDS(buf, "\">\n");
    /* Heatmap / Surface / Treemap / QrCode emit grids of adjacent
     * axis-aligned <rect> cells. SVG defaults rect edges to anti-
     * aliased rendering, which leaves a faint 1px gap of background
     * showing through between sub-pixel-aligned neighbours. Pin all
     * <rect> elements to crispEdges so cell boundaries are flush.
     * Chart frames, plot backgrounds, and bar series are also axis-
     * aligned, so crispEdges is a no-loss default for the family. */
    FC_APPENDS(buf, "<style>rect{shape-rendering:crispEdges}</style>\n");
}

void fc_svg_emit_doc_close(smart_str *buf)
{
    FC_APPENDS(buf, "</svg>\n");
}

void fc_svg_emit_g_open(smart_str *buf, const char *klass)
{
    if (klass && *klass) {
        FC_APPENDS(buf, "<g class=\"");
        fc_svg_escape(buf, klass, strlen(klass));
        FC_APPENDS(buf, "\">");
    } else {
        FC_APPENDS(buf, "<g>");
    }
}

void fc_svg_emit_g_close(smart_str *buf)
{
    FC_APPENDS(buf, "</g>\n");
}

/* Internal: append a stroke-dasharray="..." attribute for the given
 * dash pattern. dash == 0 emits nothing (solid). The patterns are
 * scaled by thickness so a thicker line gets longer dashes/gaps. */
static void fc_svg_emit_dash_attr(smart_str *buf, int dash, int thickness)
{
    if (dash == FASTCHART_DASH_SOLID) return;
    int t = thickness > 0 ? thickness : 1;
    FC_APPENDS(buf, " stroke-dasharray=\"");
    if (dash == FASTCHART_DASH_DOTTED) {
        smart_str_append_long(buf, t);
        smart_str_appendc(buf, ',');
        smart_str_append_long(buf, t * 2);
    } else {
        /* DASHED and any unknown */
        smart_str_append_long(buf, t * 4);
        smart_str_appendc(buf, ',');
        smart_str_append_long(buf, t * 3);
    }
    smart_str_appendc(buf, '"');
}

void fc_svg_emit_line(smart_str *buf,
                      double x0, double y0, double x1, double y1,
                      uint32_t rgba, int thickness, int dash)
{
    FC_APPENDS(buf, "<line x1=\"");
    fc_svg_fmt_num(buf, x0);
    FC_APPENDS(buf, "\" y1=\"");
    fc_svg_fmt_num(buf, y0);
    FC_APPENDS(buf, "\" x2=\"");
    fc_svg_fmt_num(buf, x1);
    FC_APPENDS(buf, "\" y2=\"");
    fc_svg_fmt_num(buf, y1);
    FC_APPENDS(buf, "\" stroke=\"");
    fc_svg_fmt_color(buf, rgba);
    smart_str_appendc(buf, '"');
    if (thickness > 1) {
        FC_APPENDS(buf, " stroke-width=\"");
        smart_str_append_long(buf, thickness);
        smart_str_appendc(buf, '"');
    }
    fc_svg_emit_dash_attr(buf, dash, thickness);
    FC_APPENDS(buf, "/>\n");
}

static void fc_svg_emit_fill_stroke(smart_str *buf,
                                    uint32_t rgba, int fill, int thickness)
{
    if (fill) {
        FC_APPENDS(buf, " fill=\"");
        fc_svg_fmt_color(buf, rgba);
        smart_str_appendc(buf, '"');
    } else {
        FC_APPENDS(buf, " fill=\"none\" stroke=\"");
        fc_svg_fmt_color(buf, rgba);
        smart_str_appendc(buf, '"');
        if (thickness > 1) {
            FC_APPENDS(buf, " stroke-width=\"");
            smart_str_append_long(buf, thickness);
            smart_str_appendc(buf, '"');
        }
    }
}

void fc_svg_emit_rect(smart_str *buf,
                      double x, double y, double w, double h,
                      uint32_t rgba, int fill, int thickness)
{
    FC_APPENDS(buf, "<rect x=\"");
    fc_svg_fmt_num(buf, x);
    FC_APPENDS(buf, "\" y=\"");
    fc_svg_fmt_num(buf, y);
    FC_APPENDS(buf, "\" width=\"");
    fc_svg_fmt_num(buf, w);
    FC_APPENDS(buf, "\" height=\"");
    fc_svg_fmt_num(buf, h);
    smart_str_appendc(buf, '"');
    fc_svg_emit_fill_stroke(buf, rgba, fill, thickness);
    FC_APPENDS(buf, "/>\n");
}

void fc_svg_emit_polygon(smart_str *buf,
                          const int *xs, const int *ys, int n,
                          uint32_t rgba, int fill, int thickness)
{
    if (n < 2) return;
    FC_APPENDS(buf, "<polygon points=\"");
    for (int i = 0; i < n; i++) {
        if (i) smart_str_appendc(buf, ' ');
        fc_append_int(buf, xs[i]);
        smart_str_appendc(buf, ',');
        fc_append_int(buf, ys[i]);
    }
    smart_str_appendc(buf, '"');
    fc_svg_emit_fill_stroke(buf, rgba, fill, thickness);
    FC_APPENDS(buf, "/>\n");
}

void fc_svg_emit_polyline(smart_str *buf,
                           const int *xs, const int *ys, int n,
                           uint32_t rgba, int thickness, int dash)
{
    if (n < 2) return;
    FC_APPENDS(buf, "<polyline points=\"");
    for (int i = 0; i < n; i++) {
        if (i) smart_str_appendc(buf, ' ');
        fc_append_int(buf, xs[i]);
        smart_str_appendc(buf, ',');
        fc_append_int(buf, ys[i]);
    }
    FC_APPENDS(buf, "\" fill=\"none\" stroke=\"");
    fc_svg_fmt_color(buf, rgba);
    smart_str_appendc(buf, '"');
    if (thickness > 1) {
        FC_APPENDS(buf, " stroke-width=\"");
        smart_str_append_long(buf, thickness);
        smart_str_appendc(buf, '"');
    }
    fc_svg_emit_dash_attr(buf, dash, thickness);
    FC_APPENDS(buf, "/>\n");
}

void fc_svg_emit_ellipse(smart_str *buf,
                          double cx, double cy, double rx, double ry,
                          uint32_t rgba, int fill, int thickness)
{
    if (rx == ry) {
        FC_APPENDS(buf, "<circle cx=\"");
        fc_svg_fmt_num(buf, cx);
        FC_APPENDS(buf, "\" cy=\"");
        fc_svg_fmt_num(buf, cy);
        FC_APPENDS(buf, "\" r=\"");
        fc_svg_fmt_num(buf, rx);
        smart_str_appendc(buf, '"');
    } else {
        FC_APPENDS(buf, "<ellipse cx=\"");
        fc_svg_fmt_num(buf, cx);
        FC_APPENDS(buf, "\" cy=\"");
        fc_svg_fmt_num(buf, cy);
        FC_APPENDS(buf, "\" rx=\"");
        fc_svg_fmt_num(buf, rx);
        FC_APPENDS(buf, "\" ry=\"");
        fc_svg_fmt_num(buf, ry);
        smart_str_appendc(buf, '"');
    }
    fc_svg_emit_fill_stroke(buf, rgba, fill, thickness);
    FC_APPENDS(buf, "/>\n");
}

void fc_svg_emit_path_arc(smart_str *buf,
                           double cx, double cy, double rx, double ry,
                           double start_deg, double end_deg,
                           uint32_t rgba, int fill, int thickness)
{
    /* Angle convention: 0° at east, increasing clockwise (matching
     * SVG's screen coords where +y is south). No axis flip needed. */
    double sweep = end_deg - start_deg;
    if (sweep < 0) sweep += 360.0;  /* normalise */

    double s_rad = start_deg * M_PI / 180.0;
    double e_rad = end_deg   * M_PI / 180.0;
    double x0 = cx + rx * cos(s_rad);
    double y0 = cy + ry * sin(s_rad);
    double x1 = cx + rx * cos(e_rad);
    double y1 = cy + ry * sin(e_rad);

    /* SVG skips an arc command whose endpoints are equal, so a full
     * circle cannot be one path command. Coordinates are written to one
     * decimal, so a sweep just short of a full turn can print equal
     * endpoints too; the missing gap is at most 0.1px per axis, so draw the
     * full circle. */
    if (sweep >= 359.999
            || (sweep > 180.0 && fabs(x1 - x0) <= 0.1 && fabs(y1 - y0) <= 0.1)) {
        /* Draw as two half-arcs joined. For a filled wedge that's the
         * whole circle, just emit an <ellipse>. */
        if (fill) {
            fc_svg_emit_ellipse(buf, cx, cy, rx, ry, rgba, 1, 0);
            return;
        }
        /* Open arc full circle -> ellipse stroke. */
        fc_svg_emit_ellipse(buf, cx, cy, rx, ry, rgba, 0, thickness);
        return;
    }

    int large = (sweep > 180.0) ? 1 : 0;
    int sweep_flag = 1;  /* CW to match gd */

    FC_APPENDS(buf, "<path d=\"");
    if (fill) {
        smart_str_appendc(buf, 'M');
        fc_svg_fmt_num(buf, cx);
        smart_str_appendc(buf, ',');
        fc_svg_fmt_num(buf, cy);
        FC_APPENDS(buf, " L");
        fc_svg_fmt_num(buf, x0);
        smart_str_appendc(buf, ',');
        fc_svg_fmt_num(buf, y0);
    } else {
        smart_str_appendc(buf, 'M');
        fc_svg_fmt_num(buf, x0);
        smart_str_appendc(buf, ',');
        fc_svg_fmt_num(buf, y0);
    }
    FC_APPENDS(buf, " A");
    fc_svg_fmt_num(buf, rx);
    smart_str_appendc(buf, ',');
    fc_svg_fmt_num(buf, ry);
    FC_APPENDS(buf, " 0 ");
    smart_str_append_long(buf, large);
    smart_str_appendc(buf, ',');
    smart_str_append_long(buf, sweep_flag);
    smart_str_appendc(buf, ' ');
    fc_svg_fmt_num(buf, x1);
    smart_str_appendc(buf, ',');
    fc_svg_fmt_num(buf, y1);
    if (fill) {
        FC_APPENDS(buf, " Z\"");
        FC_APPENDS(buf, " fill=\"");
        fc_svg_fmt_color(buf, rgba);
        smart_str_appendc(buf, '"');
    } else {
        smart_str_appendc(buf, '"');
        FC_APPENDS(buf, " fill=\"none\" stroke=\"");
        fc_svg_fmt_color(buf, rgba);
        smart_str_appendc(buf, '"');
        if (thickness > 1) {
            FC_APPENDS(buf, " stroke-width=\"");
            smart_str_append_long(buf, thickness);
            smart_str_appendc(buf, '"');
        }
    }
    FC_APPENDS(buf, "/>\n");
}

/* Unquoted, a CSS family name is a sequence of identifiers, which cannot
 * hold a dot or start with a digit. Renderers drop the whole list otherwise,
 * as for "Source Sans 3". */
static bool fc_svg_family_needs_quotes(const char *family)
{
    for (const char *p = family; *p; p++) {
        if (*p == '.') return true;
        if (p != family && p[-1] != ' ') continue;
        const char *word = *p == '-' ? p + 1 : p;
        if (*word >= '0' && *word <= '9') return true;
    }
    return false;
}

void fc_svg_emit_text(smart_str *buf,
                       double x, double y,
                       const char *family, double size_px,
                       uint32_t rgba, double angle_deg, int align,
                       const char *text, size_t text_len)
{
    if (!text || text_len == 0) return;
    FC_APPENDS(buf, "<text x=\"");
    fc_svg_fmt_num(buf, x);
    FC_APPENDS(buf, "\" y=\"");
    fc_svg_fmt_num(buf, y);
    FC_APPENDS(buf, "\" font-family=\"");
    /* family is pre-resolved and already attribute-safe per
     * fastchart_target_resolve_font_family; still pass through
     * escape in case a future caller bypasses the resolver. */
    bool quoted = fc_svg_family_needs_quotes(family);
    if (quoted) smart_str_appendc(buf, '\'');
    fc_svg_escape(buf, family, strlen(family));
    if (quoted) smart_str_appendc(buf, '\'');
    FC_APPENDS(buf, ", sans-serif\" font-size=\"");
    fc_svg_fmt_num(buf, size_px);
    FC_APPENDS(buf, "\" fill=\"");
    fc_svg_fmt_color(buf, rgba);
    smart_str_appendc(buf, '"');
    if (align == FASTCHART_TARGET_ALIGN_CENTER) {
        FC_APPENDS(buf, " text-anchor=\"middle\"");
    } else if (align == FASTCHART_TARGET_ALIGN_RIGHT) {
        FC_APPENDS(buf, " text-anchor=\"end\"");
    }
    /* fastchart_text_draw_rotated uses CCW degrees; SVG rotate()
     * needs negative degrees for that direction. */
    if (angle_deg != 0.0) {
        FC_APPENDS(buf, " transform=\"rotate(");
        fc_svg_fmt_num(buf, -angle_deg);
        smart_str_appendc(buf, ' ');
        fc_svg_fmt_num(buf, x);
        smart_str_appendc(buf, ' ');
        fc_svg_fmt_num(buf, y);
        FC_APPENDS(buf, ")\"");
    }
    smart_str_appendc(buf, '>');
    fc_svg_escape(buf, text, text_len);
    FC_APPENDS(buf, "</text>\n");
}

/* --- Glyph-to-path text emission ---------------------------------- *
 *
 * Walks each codepoint, FT_Load_Glyphs the outline (unhinted, no
 * bitmap), and runs FT_Outline_Decompose with callbacks that
 * accumulate path-d data into a smart_str. Output goes inside one
 * <g transform="translate(x y) [rotate(-angle x y)]" fill="#rrggbb">
 * containing a single <path d="..."/> with all glyphs pre-translated
 * by their cumulative pen advance.
 *
 * Coordinate system flip: FreeType outlines have +y up. SVG has +y
 * down. We negate y in each point as we emit, so the path data is
 * directly in SVG coordinates and no scale(1,-1) wrapper is needed.
 *
 * Errors: any FT_* failure produces an empty <g> (nothing emitted).
 * The chart still renders without the text, so raster output is not
 * broken by a font failure.                                             */

/* Capture ctx for the cache-build pass: records ops + pts at pen_x=0
 * into growing buffers, then hands ownership to the glyph cache. */
typedef struct {
	char  *ops;
	float *pts;
	int    n_ops;
	int    n_pts;
	int    cap_ops;
	int    cap_pts;
	int    ok;        /* 0 on allocation failure */
	double scale;     /* outline unit -> pixel; (1/64) for FT loaded at px */
} fc_path_cap_ctx;

/* Write v into out as %.2f with trailing zeros trimmed, locale-independent
 * and allocation-free (see fc_svg_fmt_num); returns the byte count, at
 * most FC_NUM2_MAX. Used per glyph-outline coordinate, so it fills a
 * caller buffer instead of growing the smart_str piece by piece. */
#define FC_NUM2_MAX 24
static size_t fc_fmt_num2(char *out, double v)
{
	if (v == 0.0) { out[0] = '0'; return 1; }
	int neg = v < 0.0;
	double av = neg ? -v : v;
	/* Guard the cast below (see fc_svg_fmt_num): glyph coords are em-bounded
	 * today, but keep the two formatters consistent so a future unbounded
	 * caller can't hit (long long) UB. */
	if (!(av < 9.0e18)) { out[0] = '0'; return 1; }
	long long ip = (long long)av;
	/* Two decimals: round t = frac * 100 half-to-even, as nearbyint()
	 * does under the default FE_TONEAREST, without the libm call. t is
	 * in [0, 100), so t - (int)t is exact. x87 excess precision could
	 * keep t wider than the double nearbyint() would get, so such
	 * builds keep the call. */
	double t = (av - (double)ip) * 100.0;
#if defined(FLT_EVAL_METHOD) && FLT_EVAL_METHOD != 0
	int d = (int)nearbyint(t);
#else
	int d = (int)t;
	double r = t - (double)d;
	if (r > 0.5 || (r == 0.5 && (d & 1))) d++;
#endif
	if (d >= 100) { ip++; d -= 100; }
	if (ip == 0 && d == 0) { out[0] = '0'; return 1; }
	size_t n = 0;
	if (neg) out[n++] = '-';
	/* Same digits as smart_str_append_long((zend_long)ip). */
	zend_long zl = (zend_long)ip;
	zend_ulong u = (zend_ulong)zl;
	if (zl < 0) { out[n++] = '-'; u = (zend_ulong)0 - u; }
	n += fc_put_uint(out + n, u);
	if (d) {
		out[n++] = '.';
		out[n++] = fc_digit_pairs[2 * d];
		if (fc_digit_pairs[2 * d + 1] != '0')
			out[n++] = fc_digit_pairs[2 * d + 1];
	}
	return n;
}

/* Capture-pass callbacks: record FT outline at pen_x=0 into ops/pts.
 * Y is flipped here so the cached stream is in SVG-oriented coords
 * (matching what the emit pass produces). */
static int fc_cap_grow(fc_path_cap_ctx *c, int extra_ops, int extra_pts)
{
	if (c->n_ops + extra_ops > c->cap_ops) {
		int n = c->cap_ops ? c->cap_ops * 2 : 16;
		while (n < c->n_ops + extra_ops) n *= 2;
		char *nb = realloc(c->ops, (size_t)n);
		if (!nb) { c->ok = 0; return 1; }
		c->ops = nb;
		c->cap_ops = n;
	}
	if (c->n_pts + extra_pts > c->cap_pts) {
		int n = c->cap_pts ? c->cap_pts * 2 : 32;
		while (n < c->n_pts + extra_pts) n *= 2;
		float *nb = realloc(c->pts, (size_t)n * sizeof(float));
		if (!nb) { c->ok = 0; return 1; }
		c->pts = nb;
		c->cap_pts = n;
	}
	return 0;
}

static int fc_cap_move(const FT_Vector *to, void *u)
{
	fc_path_cap_ctx *c = u;
	if (!c->ok) return 0;
	if (fc_cap_grow(c, 1, 2)) return 0;
	c->ops[c->n_ops++] = 'M';
	c->pts[c->n_pts++] = (float)(to->x * c->scale);
	c->pts[c->n_pts++] = (float)(-to->y * c->scale);
	return 0;
}
static int fc_cap_line(const FT_Vector *to, void *u)
{
	fc_path_cap_ctx *c = u;
	if (!c->ok) return 0;
	if (fc_cap_grow(c, 1, 2)) return 0;
	c->ops[c->n_ops++] = 'L';
	c->pts[c->n_pts++] = (float)(to->x * c->scale);
	c->pts[c->n_pts++] = (float)(-to->y * c->scale);
	return 0;
}
static int fc_cap_conic(const FT_Vector *ctrl, const FT_Vector *to, void *u)
{
	fc_path_cap_ctx *c = u;
	if (!c->ok) return 0;
	if (fc_cap_grow(c, 1, 4)) return 0;
	c->ops[c->n_ops++] = 'Q';
	c->pts[c->n_pts++] = (float)(ctrl->x * c->scale);
	c->pts[c->n_pts++] = (float)(-ctrl->y * c->scale);
	c->pts[c->n_pts++] = (float)(to->x * c->scale);
	c->pts[c->n_pts++] = (float)(-to->y * c->scale);
	return 0;
}
static int fc_cap_cubic(const FT_Vector *c1, const FT_Vector *c2,
                         const FT_Vector *to, void *u)
{
	fc_path_cap_ctx *c = u;
	if (!c->ok) return 0;
	if (fc_cap_grow(c, 1, 6)) return 0;
	c->ops[c->n_ops++] = 'C';
	c->pts[c->n_pts++] = (float)(c1->x * c->scale);
	c->pts[c->n_pts++] = (float)(-c1->y * c->scale);
	c->pts[c->n_pts++] = (float)(c2->x * c->scale);
	c->pts[c->n_pts++] = (float)(-c2->y * c->scale);
	c->pts[c->n_pts++] = (float)(to->x * c->scale);
	c->pts[c->n_pts++] = (float)(-to->y * c->scale);
	return 0;
}

static const FT_Outline_Funcs fc_cap_funcs = {
	fc_cap_move, fc_cap_line, fc_cap_conic, fc_cap_cubic, 0, 0
};

/* Replay a cached glyph command stream into `out` with pen_x applied
 * to each X coordinate. Same %.2f / trim-trailing-zero format as
 * fc_fmt_num2. */
static void fc_replay_cached_glyph(smart_str *out, const fc_glyph_cache_entry *e,
                                    double pen_x)
{
	/* One op is a letter plus up to three "x y" pairs: format it into a
	 * stack buffer and append once, instead of one smart_str call (and
	 * capacity check) per character. */
	char line[1 + 6 * (FC_NUM2_MAX + 1)];
	int pi = 0;
	for (int oi = 0; oi < e->n_ops; oi++) {
		char op = e->ops[oi];
		int n = (op == 'M' || op == 'L') ? 1
		      : (op == 'Q') ? 2
		      : 3;
		size_t len = 0;
		line[len++] = op;
		for (int k = 0; k < n; k++) {
			len += fc_fmt_num2(line + len, pen_x + e->pts[pi]);
			line[len++] = ' ';
			len += fc_fmt_num2(line + len, e->pts[pi + 1]);
			if (k + 1 < n) line[len++] = ' ';
			pi += 2;
		}
		smart_str_appendl(out, line, len);
	}
}

/* UTF-8 walking goes through fc_utf8_next_cp (fastchart_text.h). */
#define fc_utf8_next fc_utf8_next_cp

/* FT_Library and FT_Face are both shared. The face cache (4-slot LRU
 * in fastchart_target.c) skips the FT_New_Face cost; opening a font
 * parses the entire file once. The size mutation (FT_Set_Pixel_Sizes)
 * still happens every call because callers want different sizes for
 * title vs axis labels; that's microseconds. */
/* Resolve one codepoint via the glyph cache. On miss: FT_Load_Glyph
 * + FT_Outline_Decompose with the capture callbacks, insert into the
 * cache. Returns the (possibly-just-inserted) entry, or NULL on FT
 * failure.
 *
 * Exposed (non-static) so fastchart_apply_text_overlays in
 * fastchart_target.c can resolve glyphs without duplicating the
 * FT load + decompose plumbing. */
const fc_glyph_cache_entry *fastchart_resolve_glyph(FT_Face face,
                                                     uint16_t pix_size,
                                                     uint32_t codepoint)
{
	const fc_glyph_cache_entry *hit =
	    fastchart_glyph_cache_get(face, pix_size, codepoint);
	if (hit) return hit;

	FT_UInt gi = FT_Get_Char_Index(face, codepoint);
	if (FT_Load_Glyph(face, gi,
	                   FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING)) {
		return NULL;
	}

	int32_t advance_x_64 = (int32_t)face->glyph->advance.x;

	fc_path_cap_ctx cap = {0};
	cap.scale = 1.0 / 64.0;
	cap.ok = 1;
	FT_Outline_Decompose(&face->glyph->outline, &fc_cap_funcs, &cap);

	if (!cap.ok) {
		free(cap.ops);
		free(cap.pts);
		/* Insert advance-only entry so the next lookup still hits.
		 * Whitespace glyphs and capture-OOM both land here. */
		fastchart_glyph_cache_insert(face, pix_size, codepoint,
		                              advance_x_64, NULL, 0, NULL, 0);
		return fastchart_glyph_cache_get(face, pix_size, codepoint);
	}

	/* uint16_t casts: FT bounds outline.n_points to FT_Short (<= 32767),
	 * so n_pts <= ~65534 and n_ops <= n_points + 1 fit. Revisit if a
	 * FreeType major ever lifts that bound. */
	fastchart_glyph_cache_insert(face, pix_size, codepoint,
	                              advance_x_64,
	                              cap.ops, (uint16_t)cap.n_ops,
	                              cap.pts, (uint16_t)cap.n_pts);
	return fastchart_glyph_cache_get(face, pix_size, codepoint);
}

void fc_svg_emit_text_as_path(smart_str *buf,
                               double x, double y,
                               const char *font_path, double size_px,
                               uint32_t rgba, double angle_deg, int align,
                               const char *text, size_t text_len)
{
	if (!text || text_len == 0 || !font_path) return;

	FT_Face face = fastchart_ft_face(font_path);
	if (!face) return;

	FT_UInt pix = (FT_UInt)(size_px + 0.5);
	if (pix < 1) pix = 1;
	if (FT_Set_Pixel_Sizes(face, 0, pix)) {
		return;
	}

	/* Single pass. The cache mutates (swap-to-front + LRU evict) on
	 * every miss, so we read each resolved entry before the next
	 * resolve can shuffle it, replaying it into `d` and accumulating
	 * pen_x. The alignment shift is applied in the <g transform>
	 * wrapper emitted after `d` is fully built, so pen_x (the summed
	 * advance over every resolved glyph) is exactly the run width
	 * the wrapper needs. */
	smart_str d = {0};
	double pen_x = 0.0;
	{
		const unsigned char *p = (const unsigned char *)text;
		const unsigned char *e = p + text_len;
		uint32_t cp;
		while (!fastchart_oom_pending()
		       && (p = fc_utf8_next(p, e, &cp))) {
			const fc_glyph_cache_entry *g =
			    fastchart_resolve_glyph(face, (uint16_t)pix, cp);
			if (!g) continue;
			/* Read everything we need BEFORE any other resolve call
			 * can rearrange the cache. */
			double adv = g->advance_x_64 / 64.0;
			if (g->n_ops > 0) {
				fc_replay_cached_glyph(&d, g, pen_x);
			}
			pen_x += adv;
		}
	}

	smart_str_0(&d);

	double shift = 0.0;
	if (align == FASTCHART_TARGET_ALIGN_CENTER) shift = -pen_x / 2.0;
	else if (align == FASTCHART_TARGET_ALIGN_RIGHT) shift = -pen_x;

	if (d.s && ZSTR_LEN(d.s) > 0) {
		FC_APPENDS(buf, "<g transform=\"translate(");
		if (angle_deg != 0.0) {
			/* fastchart_text_draw_rotated uses CCW degrees; SVG
			 * rotate() needs negative degrees. Pivot at the anchor
			 * (x, y) and apply the alignment shift AFTER the rotate,
			 * along the rotated baseline, matching the <text> path,
			 * where text-anchor shifts along the glyph run. A
			 * pre-rotation shift displaces the whole run in unrotated
			 * space by up to the text width. */
			fc_svg_fmt_num(buf, x);
			smart_str_appendc(buf, ' ');
			fc_svg_fmt_num(buf, y);
			FC_APPENDS(buf, ") rotate(");
			fc_svg_fmt_num(buf, -angle_deg);
			smart_str_appendc(buf, ')');
			if (shift != 0.0) {
				FC_APPENDS(buf, " translate(");
				fc_svg_fmt_num(buf, shift);
				FC_APPENDS(buf, " 0)");
			}
		} else {
			fc_svg_fmt_num(buf, x + shift);
			smart_str_appendc(buf, ' ');
			fc_svg_fmt_num(buf, y);
			smart_str_appendc(buf, ')');
		}
		FC_APPENDS(buf, "\" fill=\"");
		fc_svg_fmt_color(buf, rgba);
		FC_APPENDS(buf, "\"><path d=\"");
		smart_str_append_smart_str(buf, &d);
		FC_APPENDS(buf, "\"/></g>\n");
	}

	smart_str_free(&d);
	/* face is cache-owned; no FT_Done_Face here. */
}

void fc_svg_emit_clip_open(smart_str *buf, const char *id_ns, int id,
                            double x, double y, double w, double h)
{
    FC_APPENDS(buf, "<defs><clipPath id=\"");
    if (id_ns && *id_ns) smart_str_appends(buf, id_ns);
    FC_APPENDS(buf, "fcc");
    smart_str_append_long(buf, id);
    FC_APPENDS(buf, "\"><rect x=\"");
    fc_svg_fmt_num(buf, x);
    FC_APPENDS(buf, "\" y=\"");
    fc_svg_fmt_num(buf, y);
    FC_APPENDS(buf, "\" width=\"");
    fc_svg_fmt_num(buf, w);
    FC_APPENDS(buf, "\" height=\"");
    fc_svg_fmt_num(buf, h);
    FC_APPENDS(buf, "\"/></clipPath></defs><g clip-path=\"url(#");
    if (id_ns && *id_ns) smart_str_appends(buf, id_ns);
    FC_APPENDS(buf, "fcc");
    smart_str_append_long(buf, id);
    FC_APPENDS(buf, ")\">\n");
}

void fc_svg_emit_clip_close(smart_str *buf)
{
    FC_APPENDS(buf, "</g>\n");
}

void fc_svg_emit_image_def(smart_str *buf, const char *id_ns, int id,
		int width, int height, const char *mime, const char *b64)
{
    if (!mime || !b64) return;
	FC_APPENDS(buf, "<defs><image id=\"");
	if (id_ns && *id_ns) smart_str_appends(buf, id_ns);
	FC_APPENDS(buf, "fci");
	smart_str_append_long(buf, id);
	FC_APPENDS(buf, "\" width=\"");
	smart_str_append_long(buf, width);
	FC_APPENDS(buf, "\" height=\"");
	smart_str_append_long(buf, height);
	FC_APPENDS(buf, "\" preserveAspectRatio=\"none\" href=\"data:");
    smart_str_appends(buf, mime);
    FC_APPENDS(buf, ";base64,");
    smart_str_appends(buf, b64);
	FC_APPENDS(buf, "\"/></defs>");
}

static void fc_svg_emit_scale(smart_str *buf, double value)
{
	char number[64];
	zend_gcvt(value, 17, '.', 'e', number);
	smart_str_appends(buf, number);
}

void fc_svg_emit_image_use(smart_str *buf, const char *id_ns, int id,
		int x, int y, int w, int h, int source_w, int source_h)
{
	FC_APPENDS(buf, "<use href=\"#");
	if (id_ns && *id_ns) smart_str_appends(buf, id_ns);
	FC_APPENDS(buf, "fci");
	smart_str_append_long(buf, id);
	if (w == source_w && h == source_h) {
		FC_APPENDS(buf, "\" x=\"");
		smart_str_append_long(buf, x);
		FC_APPENDS(buf, "\" y=\"");
		smart_str_append_long(buf, y);
		FC_APPENDS(buf, "\"/>\n");
		return;
	}
	FC_APPENDS(buf, "\" transform=\"translate(");
	smart_str_append_long(buf, x);
	smart_str_appendc(buf, ' ');
	smart_str_append_long(buf, y);
	FC_APPENDS(buf, ") scale(");
	fc_svg_emit_scale(buf, (double)w / (double)source_w);
	smart_str_appendc(buf, ' ');
	fc_svg_emit_scale(buf, (double)h / (double)source_h);
	FC_APPENDS(buf, ")\"/>\n");
}

/* Internal: emit a <linearGradient id="fcgN" ...> + two <stop>s.
 * x1/y1/x2/y2 are in percent units to keep userSpaceOnUse off; the
 * referenced shape applies the gradient to its own bbox. */
static void fc_svg_emit_gradient_def(smart_str *buf, const char *id_ns,
                                      int id,
                                      uint32_t from_rgb, uint32_t to_rgb,
                                      int dir)
{
    const char *x1, *y1, *x2, *y2;
    if (dir == 1) {
        x1 = "0%"; y1 = "0%"; x2 = "100%"; y2 = "0%";
    } else {
        x1 = "0%"; y1 = "0%"; x2 = "0%"; y2 = "100%";
    }
    /* Treat the high byte as alpha if the caller composed a full
     * 0xAARRGGBB; default to opaque when the caller passed a bare
     * 24-bit RGB (the common case from Bar/Pie). Translucent
     * gradients (AreaChart honoring setAreaAlpha) compose alpha
     * explicitly into the high byte. */
    uint32_t from_a = (from_rgb >> 24) & 0xFFu;
    if (from_a == 0) from_a = 0xFF;
    uint32_t to_a   = (to_rgb   >> 24) & 0xFFu;
    if (to_a   == 0) to_a   = 0xFF;
    uint32_t from = (from_a << 24) | (from_rgb & 0xFFFFFFu);
    uint32_t to   = (to_a   << 24) | (to_rgb   & 0xFFFFFFu);

    FC_APPENDS(buf, "<defs><linearGradient id=\"");
    if (id_ns && *id_ns) smart_str_appends(buf, id_ns);
    FC_APPENDS(buf, "fcg");
    smart_str_append_long(buf, id);
    FC_APPENDS(buf, "\" x1=\"");
    smart_str_appends(buf, x1);
    FC_APPENDS(buf, "\" y1=\"");
    smart_str_appends(buf, y1);
    FC_APPENDS(buf, "\" x2=\"");
    smart_str_appends(buf, x2);
    FC_APPENDS(buf, "\" y2=\"");
    smart_str_appends(buf, y2);
    FC_APPENDS(buf, "\"><stop offset=\"0%\" stop-color=\"");
    fc_svg_fmt_color(buf, from);
    FC_APPENDS(buf, "\"/><stop offset=\"100%\" stop-color=\"");
    fc_svg_fmt_color(buf, to);
    FC_APPENDS(buf, "\"/></linearGradient></defs>");
}

void fc_svg_emit_gradient_rect_ref(smart_str *buf, const char *id_ns, int id,
                                    double x, double y, double w, double h)
{
    FC_APPENDS(buf, "<rect x=\"");
    fc_svg_fmt_num(buf, x);
    FC_APPENDS(buf, "\" y=\"");
    fc_svg_fmt_num(buf, y);
    FC_APPENDS(buf, "\" width=\"");
    fc_svg_fmt_num(buf, w);
    FC_APPENDS(buf, "\" height=\"");
    fc_svg_fmt_num(buf, h);
    FC_APPENDS(buf, "\" fill=\"url(#");
    if (id_ns && *id_ns) smart_str_appends(buf, id_ns);
    FC_APPENDS(buf, "fcg");
    smart_str_append_long(buf, id);
    FC_APPENDS(buf, ")\"/>\n");
}

void fc_svg_emit_gradient_rect(smart_str *buf, const char *id_ns, int id,
                                double x, double y, double w, double h,
                                uint32_t from_rgb, uint32_t to_rgb,
                                int dir)
{
    fc_svg_emit_gradient_def(buf, id_ns, id, from_rgb, to_rgb, dir);
	fc_svg_emit_gradient_rect_ref(buf, id_ns, id, x, y, w, h);
}

void fc_svg_emit_gradient_polygon_ref(smart_str *buf, const char *id_ns,
                                       int id, const int *xs, const int *ys,
                                       int n)
{
	if (n < 2) return;
    FC_APPENDS(buf, "<polygon points=\"");
    for (int i = 0; i < n; i++) {
        if (i) smart_str_appendc(buf, ' ');
        fc_append_int(buf, xs[i]);
        smart_str_appendc(buf, ',');
        fc_append_int(buf, ys[i]);
    }
    FC_APPENDS(buf, "\" fill=\"url(#");
    if (id_ns && *id_ns) smart_str_appends(buf, id_ns);
    FC_APPENDS(buf, "fcg");
    smart_str_append_long(buf, id);
    FC_APPENDS(buf, ")\"/>\n");
}

void fc_svg_emit_gradient_polygon(smart_str *buf, const char *id_ns, int id,
                                   const int *xs, const int *ys, int n,
                                   uint32_t from_rgb, uint32_t to_rgb,
                                   int dir)
{
	if (n < 2) return;
	fc_svg_emit_gradient_def(buf, id_ns, id, from_rgb, to_rgb, dir);
	fc_svg_emit_gradient_polygon_ref(buf, id_ns, id, xs, ys, n);
}
