/* SPDX-License-Identifier: BSD-3-Clause
 * Real FFT through a complex one of half the length: Stockham, radix 4, real
 * and imaginary parts apart, so that a compiler can put four butterflies of
 * every pass in one vector. */
#include "fft.h"
#include <math.h>
#include <string.h>

#define CMAX (OVQ_NMAX / 2)
#define PI2 6.28318530717958647692

void fft_init(Fft *f, int n) {
    const int h = n / 2;
    f->n = n;
    float *w = f->w;
    for (int l = h / 4, m = 1; l >= 1; l /= 4, m *= 4)
        for (int p = 1; p <= 3; p++, w += 2 * l)
            for (int j = 0; j < l; j++) {
                const double a = -PI2 * p * j * m / h;
                w[j] = (float)cos(a); w[l + j] = (float)sin(a);
            }
    for (int i = 0; i <= h / 2; i++) {
        const double a = -PI2 * i / n;
        f->rr[i] = (float)cos(a); f->ri[i] = (float)sin(a);
    }
}

/* One butterfly: inputs l apart times m, outputs m apart. */
#define BUTTERFLY(i0, i1, i2, i3, o0, o1, o2, o3, w1r, w1i, w2r, w2i, w3r, w3i) do { \
    const float ar = xr[i0] + xr[i2], ai = xi[i0] + xi[i2], br = xr[i0] - xr[i2], bi = xi[i0] - xi[i2]; \
    const float cr = xr[i1] + xr[i3], ci = xi[i1] + xi[i3], dr = xi[i1] - xi[i3], di = xr[i3] - xr[i1]; \
    const float sr = br + dr, si = bi + di, tr = ar - cr, ti = ai - ci, ur = br - dr, ui = bi - di; \
    yr[o0] = ar + cr; yi[o0] = ai + ci; \
    yr[o1] = sr * (w1r) - si * (w1i); yi[o1] = sr * (w1i) + si * (w1r); \
    yr[o2] = tr * (w2r) - ti * (w2i); yi[o2] = tr * (w2i) + ti * (w2r); \
    yr[o3] = ur * (w3r) - ui * (w3i); yi[o3] = ur * (w3i) + ui * (w3r); \
} while (0)

/* the first pass takes its vectors across butterflies, the others along them */
static void first(int l, const float *restrict w, const float *restrict xr, const float *restrict xi,
                  float *restrict yr, float *restrict yi) {
    for (int j = 0; j < l; j++)
        BUTTERFLY(j, j + l, j + 2 * l, j + 3 * l, 4 * j, 4 * j + 1, 4 * j + 2, 4 * j + 3,
                  w[j], w[l + j], w[2 * l + j], w[3 * l + j], w[4 * l + j], w[5 * l + j]);
}
static inline __attribute__((always_inline)) void pass(int l, int m, const float *restrict w,
        const float *restrict xr, const float *restrict xi, float *restrict yr, float *restrict yi) {
    for (int j = 0; j < l; j++, xr += m, xi += m, yr += 4 * m, yi += 4 * m) {
        const float c1 = w[j], s1 = w[l + j], c2 = w[2 * l + j], s2 = w[3 * l + j], c3 = w[4 * l + j], s3 = w[5 * l + j];
        for (int k = 0; k < m; k++)
            BUTTERFLY(k, k + l * m, k + 2 * l * m, k + 3 * l * m, k, k + m, k + 2 * m, k + 3 * m, c1, s1, c2, s2, c3, s3);
    }
}

/* 64 or 128 points, or any other power of two; the result is in *r, *i */
static void cfft(const Fft *f, float *a, float *b, float **out) {
    const int h = f->n / 2;
    const float *w = f->w;
    int l = h / 4, m = 1;
    first(l, w, a, a + CMAX, b, b + CMAX);
    w += 6 * l;
    for (l /= 4, m = 4; l >= 1; l /= 4, m *= 4) {
        float *t = a; a = b; b = t;
        if (m == 4) pass(l, 4, w, a, a + CMAX, b, b + CMAX);
        else pass(l, m & ~15, w, a, a + CMAX, b, b + CMAX);
        w += 6 * l;
    }
    if (m < h) { /* a factor of two is left */
        const int q = h / 2;
        float *restrict x = b, *restrict y = a;
        for (int k = 0; k < q; k++) {
            y[k] = x[k] + x[k + q]; y[k + q] = x[k] - x[k + q];
            y[CMAX + k] = x[CMAX + k] + x[CMAX + k + q]; y[CMAX + k + q] = x[CMAX + k] - x[CMAX + k + q];
        }
        b = a;
    }
    *out = b;
}

void fft_fwd(const Fft *f, const float *x, cpx *X) {
    const int h = f->n / 2;
    float a[2 * CMAX], b[2 * CMAX], *z, lr[CMAX / 2 + 1], li[CMAX / 2 + 1], ur[CMAX / 2 + 1], ui[CMAX / 2 + 1];
    for (int i = 0; i < h; i++) { a[i] = x[2 * i]; a[CMAX + i] = x[2 * i + 1]; }
    cfft(f, a, b, &z);
    const float *restrict zr = z, *restrict zi = z + CMAX;
    for (int k = 1; k <= h / 2; k++) {
        const float pr = zr[k], pi = zi[k], qr = zr[h - k], qi = zi[h - k], wr = f->rr[k], wi = f->ri[k];
        const float er = .5f * (pr + qr), ei = .5f * (pi - qi), or = .5f * (pi + qi), oi = -.5f * (pr - qr);
        const float tr = or * wr - oi * wi, ti = or * wi + oi * wr;
        lr[k] = er + tr; li[k] = ei + ti; ur[h / 2 - k] = er - tr; ui[h / 2 - k] = ti - ei;
    }
    for (int k = 1; k <= h / 2; k++) { X[k].r = lr[k]; X[k].i = li[k]; }
    for (int k = 0; k < h / 2; k++) { X[h / 2 + k].r = ur[k]; X[h / 2 + k].i = ui[k]; }
    X[0].r = zr[0] + zi[0]; X[h].r = zr[0] - zi[0]; X[0].i = X[h].i = 0;
}

void fft_inv(const Fft *f, const cpx *X, float *x) {
    const int h = f->n / 2;
    const float g = 1.f / (float)h;
    float a[2 * CMAX], b[2 * CMAX], *z, ur[CMAX / 2 + 1], ui[CMAX / 2 + 1];
    /* conjugate in, conjugate out: the forward transform inverts */
    for (int k = 0; k < h / 2; k++) { ur[k] = X[h / 2 + k].r; ui[k] = X[h / 2 + k].i; }
    for (int k = 1; k <= h / 2; k++) {
        const float pr = X[k].r, pi = X[k].i, qr = ur[h / 2 - k], qi = ui[h / 2 - k], wr = f->rr[k], wi = f->ri[k];
        const float er = .5f * (pr + qr), ei = .5f * (pi - qi), dr = .5f * (pr - qr), di = .5f * (pi + qi);
        const float or = dr * wr + di * wi, oi = di * wr - dr * wi;
        a[k] = er - oi; a[CMAX + k] = -(ei + or);
        b[h / 2 - k] = er + oi; b[CMAX + h / 2 - k] = ei - or;
    }
    /* the upper half, already the right way round */
    for (int k = 0; k < h / 2; k++) { a[h / 2 + k] = b[k]; a[CMAX + h / 2 + k] = b[CMAX + k]; }
    a[0] = .5f * (X[0].r + X[h].r); a[CMAX] = -.5f * (X[0].r - X[h].r);
    cfft(f, a, b, &z);
    for (int i = 0; i < h; i++) { x[2 * i] = z[i] * g; x[2 * i + 1] = -z[CMAX + i] * g; }
}
