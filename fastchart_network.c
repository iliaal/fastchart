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
#include <stdint.h>
#include <string.h>

#include "php.h"
#include "Zend/zend_exceptions.h"

#include "php_fastchart.h"
#include "fastchart_palette.h"
#include "fastchart_target.h"
#include "fastchart_axis.h"
#include "fastchart_text.h"

/* SSE2 is baseline on x86-64; MSVC x86 builds use it for scalar doubles
 * under /arch:SSE2 (the default), so packed and scalar round alike. */
#if (defined(__x86_64__) && defined(__SSE2__)) || defined(_M_X64) \
	|| (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#  define FC_NET_SSE2 1
#  define FC_NET_PACKED 1
#  include <emmintrin.h>
#elif defined(__aarch64__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
#  define FC_NET_NEON 1
#  define FC_NET_PACKED 1
#  include <arm_neon.h>
#endif

/* Fruchterman-Reingold layout with a seeded PRNG and fixed iteration
 * count for deterministic output. Repulsion costs O(n^2) per pass. */

/* xorshift32; seed must be non-zero. */
static inline uint32_t fc_xs_next(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}
static inline double fc_xs_unit(uint32_t *s)
{
    return (double)fc_xs_next(s) / (double)UINT32_MAX;
}

/* gcc 15+ can vectorize a running-sum loop, which
 * changes FMA association versus the scalar path's sequential
 * dxi += ux * force and makes layouts diverge. Keep that loop scalar.
 * GCC before 14 has no novector pragma; fc_net_row_stream unrolls its
 * two-pair update there so SLP packing cannot break FMA parity. */
#if defined(__clang__)
#  define FC_NET_NOVECTOR_LOOP _Pragma("clang loop vectorize(disable) interleave(disable)")
#elif defined(__GNUC__) && __GNUC__ >= 14
#  define FC_NET_NOVECTOR_LOOP _Pragma("GCC novector")
#else
#  define FC_NET_NOVECTOR_LOOP
#endif

#ifdef FC_NET_PACKED
/* Register-resident packed repulsion for row i (m = n - i - 1 > 0).
 * Processes pairs two at a time using packed sqrt and the three divisions
 * (all correctly rounded like the scalar ops), keeping offsets, squared
 * distances and force terms off the heap instead of staging six n-element
 * scratch arrays. Squared distances use the scalar path's own expression
 * (ddx * ddx + ddy * ddy), and force accumulation runs sequentially in
 * pair order with vectorization disabled so FMA association matches the
 * scalar loop. Leaves dx[i]/dy[i] untouched until success. Returns false
 * as soon as any d < 0.01; earlier pairs may already have updated
 * dx[i+1..n) and dy[i+1..n), so the caller restores its snapshot and
 * reruns the row with the scalar jitter path. */
static bool fc_net_row_stream(const double *px, const double *py,
                              double *dx, double *dy, int i, int n, double k2)
{
	const int m = n - i - 1;
	const double pxi = px[i], pyi = py[i];
	double dxi = dx[i], dyi = dy[i];
	int t = 0;
#ifdef FC_NET_SSE2
	const __m128d vk2 = _mm_set1_pd(k2);
	const __m128d vmin = _mm_set1_pd(0.01);
#else
	const float64x2_t vk2 = vdupq_n_f64(k2);
	const float64x2_t vmin = vdupq_n_f64(0.01);
#endif
	for (; t + 2 <= m; t += 2) {
		int j = i + 1 + t;
		double rxb[2], ryb[2], qb[2], fb[2], uxb[2], uyb[2];
		for (int u = 0; u < 2; u++) {
			double ddx = pxi - px[j + u];
			double ddy = pyi - py[j + u];
			rxb[u] = ddx;
			ryb[u] = ddy;
			qb[u] = ddx * ddx + ddy * ddy;
		}
#ifdef FC_NET_SSE2
		__m128d d = _mm_sqrt_pd(_mm_loadu_pd(qb));
		if (_mm_movemask_pd(_mm_cmplt_pd(d, vmin))) return false;
		_mm_storeu_pd(fb, _mm_div_pd(vk2, d));
		_mm_storeu_pd(uxb, _mm_div_pd(_mm_loadu_pd(rxb), d));
		_mm_storeu_pd(uyb, _mm_div_pd(_mm_loadu_pd(ryb), d));
#else
		float64x2_t d = vsqrtq_f64(vld1q_f64(qb));
		uint64x2_t lt = vcltq_f64(d, vmin);
		if (vgetq_lane_u64(lt, 0) | vgetq_lane_u64(lt, 1)) return false;
		vst1q_f64(fb, vdivq_f64(vk2, d));
		vst1q_f64(uxb, vdivq_f64(vld1q_f64(rxb), d));
		vst1q_f64(uyb, vdivq_f64(vld1q_f64(ryb), d));
#endif
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ < 14
		/* GCC < 14 lacks #pragma GCC novector and will SLP-pack a 2-iter loop
		 * into vmulpd, breaking FMA contraction parity with the scalar loop
		 * (seen on GCC 12 -march=x86-64-v3). Keep both steps unrolled. */
		{
			double force = fb[0], ux = uxb[0], uy = uyb[0];
			dxi += ux * force; dyi += uy * force;
			dx[j] -= ux * force; dy[j] -= uy * force;
		}
		{
			double force = fb[1], ux = uxb[1], uy = uyb[1];
			dxi += ux * force; dyi += uy * force;
			dx[j + 1] -= ux * force; dy[j + 1] -= uy * force;
		}
#else
		FC_NET_NOVECTOR_LOOP
		for (int u = 0; u < 2; u++) {
			double force = fb[u];
			double ux = uxb[u], uy = uyb[u];
			dxi += ux * force; dyi += uy * force;
			dx[j + u] -= ux * force; dy[j + u] -= uy * force;
		}
#endif
	}
	for (; t < m; t++) {
		int j = i + 1 + t;
		double ddx = pxi - px[j];
		double ddy = pyi - py[j];
		double d = sqrt(ddx * ddx + ddy * ddy);
		if (d < 0.01) return false;
		double force = k2 / d;
		double ux = ddx / d, uy = ddy / d;
		dxi += ux * force; dyi += uy * force;
		dx[j] -= ux * force; dy[j] -= uy * force;
	}
	dx[i] = dxi; dy[i] = dyi;
	return true;
}
#endif

/* FASTCHART_NETWORK_SCALAR=1 forces the pre-packed pair loop. Used by
 * tests/635 to compare packed and scalar layouts in one process. */
static int fc_net_force_scalar(void)
{
	/* PHP's putenv() mutates environ under this lock in ZTS builds. */
	tsrm_env_lock();
	const char *e = getenv("FASTCHART_NETWORK_SCALAR");
	int force = e != NULL && e[0] != '\0' && e[0] != '0';
	tsrm_env_unlock();
	return force;
}

int fastchart_network_render_to_target(fastchart_network_obj *self, fastchart_target_t *t)
{
    fastchart_palette pal;
    fastchart_palette_init(t, (int)self->theme, &pal);
    fastchart_palette_apply_overrides(t, (fastchart_obj *)self, &pal);

    int W, H;
    fastchart_target_get_dims(t, &W, &H);
    fastchart_paint_canvas_bg(t, (fastchart_obj *)self, &pal);

    /* Node-only graphs are valid (isolated/disconnected nodes); the
     * edge loops below all no-op cleanly at link_count == 0. Only nodes
     * are required. */
    if (self->node_count <= 0) {
        zend_throw_error(NULL,
            "FastChart\\NetworkChart::draw() requires setNodes()");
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

    int margin = 48;
    int plot_x0 = margin, plot_x1 = W - margin;
    int plot_y0 = top_pad + margin / 2, plot_y1 = H - margin;
    fastchart_apply_plot_rect((fastchart_obj *)self,
                              &plot_x0, &plot_y0, &plot_x1, &plot_y1);
    double plot_w = plot_x1 - plot_x0;
    double plot_h = plot_y1 - plot_y0;
    if (plot_w < 20.0 || plot_h < 20.0) return 0;

    int n = self->node_count;
    int *degree = ecalloc(n, sizeof(*degree));
    for (int e = 0; e < self->link_count; e++) {
        degree[self->links[e].from]++;
        degree[self->links[e].to]++;
    }
	double *px = self->layout_x;
	double *py = self->layout_y;
	bool cache_hit = self->layout_valid && px && py
		&& self->layout_count == n
		&& self->layout_x0 == plot_x0 && self->layout_y0 == plot_y0
		&& self->layout_x1 == plot_x1 && self->layout_y1 == plot_y1;

	if (!cache_hit) {
		px = ecalloc((size_t)n, sizeof(*px));
		py = ecalloc((size_t)n, sizeof(*py));
		double *dx = ecalloc((size_t)n, sizeof(*dx));
		double *dy = ecalloc((size_t)n, sizeof(*dy));
#ifdef FC_NET_PACKED
		/* Rollback snapshot of dx[i+1..n) and dy[i+1..n) for rare d < 0.01 retries. */
		double *sx = safe_emalloc((size_t)n, 2 * sizeof(double), 0);
		double *sy = sx + n;
		const int force_scalar = fc_net_force_scalar();
#endif

		uint32_t rng = (uint32_t)self->seed;
		if (rng == 0) rng = 1;
		for (int i = 0; i < n; i++) {
			px[i] = plot_x0 + fc_xs_unit(&rng) * plot_w;
			py[i] = plot_y0 + fc_xs_unit(&rng) * plot_h;
		}

		double area = plot_w * plot_h;
		double k = 0.8 * sqrt(area / (double)n);
		if (k < 1.0) k = 1.0;
		double k2 = k * k;
		int iters = (int)self->iterations;
		if (iters < 1) iters = 1;
    /* Repulsion is O(n^2) per pass, so total work is O(n^2 * iters).
     * Scale the iteration count down for large graphs so a single
     * render can't pin a CPU on adversarial input (n up to 512,
     * user-settable iters up to 5000). Small graphs keep their full
     * requested count. */
		long pairs = (long)n * n;
		long budget = 60000000L;
		if (pairs > 0 && (long)iters * pairs > budget) {
			iters = (int)(budget / pairs);
			if (iters < 1) iters = 1;
		}
		double temp0 = plot_w * 0.1;

		for (int it = 0; it < iters; it++) {
			for (int i = 0; i < n; i++) { dx[i] = 0.0; dy[i] = 0.0; }

			for (int i = 0; i < n; i++) {
#ifdef FC_NET_PACKED
				if (!force_scalar) {
				int m = n - i - 1;
				if (m <= 0) continue;
				memcpy(sx, dx + i + 1, (size_t)m * sizeof(double));
				memcpy(sy, dy + i + 1, (size_t)m * sizeof(double));
				if (EXPECTED(fc_net_row_stream(px, py, dx, dy, i, n, k2))) {
					continue;
				}
				memcpy(dx + i + 1, sx, (size_t)m * sizeof(double));
				memcpy(dy + i + 1, sy, (size_t)m * sizeof(double));
				}
#endif
				for (int j = i + 1; j < n; j++) {
					double ddx = px[i] - px[j];
					double ddy = py[i] - py[j];
					double dist = sqrt(ddx * ddx + ddy * ddy);
					if (dist < 0.01) {
						ddx = fc_xs_unit(&rng) - 0.5;
						ddy = fc_xs_unit(&rng) - 0.5;
						dist = sqrt(ddx * ddx + ddy * ddy) + 0.01;
					}
					double force = k2 / dist;
					double ux = ddx / dist, uy = ddy / dist;
					dx[i] += ux * force; dy[i] += uy * force;
					dx[j] -= ux * force; dy[j] -= uy * force;
				}
			}
			for (int e = 0; e < self->link_count; e++) {
				int a = self->links[e].from, b = self->links[e].to;
				double ddx = px[a] - px[b];
				double ddy = py[a] - py[b];
				double dist = sqrt(ddx * ddx + ddy * ddy);
				if (dist < 0.01) dist = 0.01;
				double force = (dist * dist) / k;
				double ux = ddx / dist, uy = ddy / dist;
				dx[a] -= ux * force; dy[a] -= uy * force;
				dx[b] += ux * force; dy[b] += uy * force;
			}

			double temp = temp0 * (1.0 - (double)it / iters);
			if (temp < 0.5) temp = 0.5;
			for (int i = 0; i < n; i++) {
				double dlen = sqrt(dx[i] * dx[i] + dy[i] * dy[i]);
				if (dlen > 0.0) {
					double step = dlen < temp ? dlen : temp;
					px[i] += (dx[i] / dlen) * step;
					py[i] += (dy[i] / dlen) * step;
				}
				if (px[i] < plot_x0) px[i] = plot_x0;
				if (px[i] > plot_x1) px[i] = plot_x1;
				if (py[i] < plot_y0) py[i] = plot_y0;
				if (py[i] > plot_y1) py[i] = plot_y1;
			}
		}

		double minx = px[0], maxx = px[0], miny = py[0], maxy = py[0];
		for (int i = 1; i < n; i++) {
			if (px[i] < minx) minx = px[i];
			if (px[i] > maxx) maxx = px[i];
			if (py[i] < miny) miny = py[i];
			if (py[i] > maxy) maxy = py[i];
		}
		double spanx = maxx - minx, spany = maxy - miny;
		int pad = 24;
		for (int i = 0; i < n; i++) {
			px[i] = spanx > 1e-6
				? plot_x0 + pad + (px[i] - minx) / spanx *
					(plot_w - 2 * pad)
				: (plot_x0 + plot_x1) / 2.0;
			py[i] = spany > 1e-6
				? plot_y0 + pad + (py[i] - miny) / spany *
					(plot_h - 2 * pad)
				: (plot_y0 + plot_y1) / 2.0;
		}
#ifdef FC_NET_PACKED
		efree(sx);
#endif
		efree(dx);
		efree(dy);

		double *old_x = self->layout_x;
		double *old_y = self->layout_y;
		self->layout_x = px;
		self->layout_y = py;
		self->layout_count = n;
		self->layout_x0 = plot_x0;
		self->layout_y0 = plot_y0;
		self->layout_x1 = plot_x1;
		self->layout_y1 = plot_y1;
		self->layout_valid = true;
		if (old_x) efree(old_x);
		if (old_y) efree(old_y);
	}

    /* Edges first. */
    double max_val = 0.0;
    for (int e = 0; e < self->link_count; e++) {
        if (self->links[e].value > max_val) max_val = self->links[e].value;
    }
    if (max_val <= 0.0) max_val = 1.0;
    for (int e = 0; e < self->link_count; e++) {
        const fastchart_graph_link *lk = &self->links[e];
        int thickness = (int)(1.0 + (lk->value / max_val) * 3.0);
        if (thickness < 1) thickness = 1;
        fastchart_target_line(t, (int)px[lk->from], (int)py[lk->from],
                              (int)px[lk->to], (int)py[lk->to],
                              pal.border, thickness, FASTCHART_DASH_SOLID);
    }

    const char *font = fastchart_resolve_font((fastchart_obj *)self, FC_FONT_LABEL);
    double size = fastchart_resolve_font_size(
        (fastchart_obj *)self, FC_FONT_LABEL, base_size);
    int max_deg = 1;
    for (int i = 0; i < n; i++) if (degree[i] > max_deg) max_deg = degree[i];
    for (int i = 0; i < n; i++) {
        int color = self->nodes[i].color_rgb >= 0
            ? fastchart_target_color_rgb(t, self->nodes[i].color_rgb)
            : pal.series[i % FASTCHART_PALETTE_SERIES_N];
        int r = (int)(4.0 + 6.0 * sqrt((double)degree[i] / max_deg));
        if (r < 4) r = 4;
        fastchart_target_ellipse(t, (int)px[i], (int)py[i], r, r, color, 1, 0);
        fastchart_target_ellipse(t, (int)px[i], (int)py[i], r, r, pal.border, 0, 1);
        if (font && self->nodes[i].label) {
            fastchart_text_draw(t, font, size, pal.text,
                                (int)px[i], (int)(py[i] - r - 2),
                                FASTCHART_ALIGN_CENTER,
                                self->nodes[i].label, NULL, 0);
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

	efree(degree);
    fastchart_draw_text_annotations(t, (fastchart_obj *)self, &pal);
    return 0;
}
