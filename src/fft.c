/* SPDX-License-Identifier: BSD-3-Clause
 * Real FFT through a complex one of half the length (Stockham, radix 2). */
#include "fft.h"
#include <math.h>
#include <string.h>

void fft_init(Fft *f, int n) {
    const int h = n / 2;
    f->n = n;
    for (int i = 0; i < h; i++) {
        const double a = -2 * 3.14159265358979323846 * i / h;
        f->w[i].r = (float)cos(a); f->w[i].i = (float)sin(a);
    }
    for (int i = 0; i <= h / 2; i++) {
        const double a = -2 * 3.14159265358979323846 * i / n;
        f->rw[i].r = (float)cos(a); f->rw[i].i = (float)sin(a);
    }
}

/* in place on a; b is scratch */
static void cfft(const Fft *f, cpx *restrict a, cpx *restrict b) {
    const int h = f->n / 2;
    cpx *s = a, *d = b;
    for (int l = h / 2, m = 1; l >= 1; l /= 2, m *= 2) {
        for (int j = 0; j < l; j++) {
            const cpx w = f->w[j * m];
            const cpx *restrict p = s + j * m, *restrict q = p + l * m;
            cpx *restrict u = d + 2 * j * m, *restrict v = u + m;
            for (int k = 0; k < m; k++) {
                const float tr = p[k].r - q[k].r, ti = p[k].i - q[k].i;
                u[k].r = p[k].r + q[k].r; u[k].i = p[k].i + q[k].i;
                v[k].r = tr * w.r - ti * w.i; v[k].i = tr * w.i + ti * w.r;
            }
        }
        cpx *t = s; s = d; d = t;
    }
    if (s != a) memcpy(a, s, (size_t)h * sizeof *a);
}

void fft_fwd(const Fft *f, const float *x, cpx *X) {
    const int h = f->n / 2;
    cpx b[OVQ_NMAX / 2];
    memcpy(X, x, (size_t)f->n * sizeof *x);
    cfft(f, X, b);
    const cpx z = X[0];
    X[0].r = z.r + z.i; X[h].r = z.r - z.i; X[0].i = X[h].i = 0;
    for (int k = 1; k <= h / 2; k++) {
        const cpx p = X[k], q = X[h - k], w = f->rw[k];
        const float er = .5f * (p.r + q.r), ei = .5f * (p.i - q.i), or = .5f * (p.i + q.i), oi = -.5f * (p.r - q.r);
        const float tr = or * w.r - oi * w.i, ti = or * w.i + oi * w.r;
        X[k].r = er + tr; X[k].i = ei + ti;
        X[h - k].r = er - tr; X[h - k].i = ti - ei;
    }
}

void fft_inv(const Fft *f, const cpx *X, float *x) {
    const int h = f->n / 2;
    const float g = 1.f / (float)h;
    cpx a[OVQ_NMAX / 2], b[OVQ_NMAX / 2];
    /* conjugate in, conjugate out: the forward transform inverts */
    a[0].r = .5f * (X[0].r + X[h].r); a[0].i = -.5f * (X[0].r - X[h].r);
    for (int k = 1; k <= h / 2; k++) {
        const cpx p = X[k], q = X[h - k], w = f->rw[k];
        const float er = .5f * (p.r + q.r), ei = .5f * (p.i - q.i), dr = .5f * (p.r - q.r), di = .5f * (p.i + q.i);
        const float or = dr * w.r + di * w.i, oi = di * w.r - dr * w.i;
        a[k].r = er - oi; a[k].i = -(ei + or);
        a[h - k].r = er + oi; a[h - k].i = -(or - ei);
    }
    cfft(f, a, b);
    for (int i = 0; i < h; i++) { x[2 * i] = a[i].r * g; x[2 * i + 1] = -a[i].i * g; }
}
