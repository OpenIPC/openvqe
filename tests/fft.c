/* SPDX-License-Identifier: BSD-3-Clause
 * The FFT against the sum it stands for, and back. */
#include "fft.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    int bad = 0;
    for (int n = 8; n <= OVQ_NMAX; n *= 2) {
        Fft f;
        float x[OVQ_NMAX], y[OVQ_NMAX];
        cpx X[OVQ_NMAX / 2 + 1];
        double err = 0, sum = 0, back = 0, in = 0;
        fft_init(&f, n);
        for (int i = 0; i < n; i++) x[i] = (float)rand() / (float)RAND_MAX - .5f;
        fft_fwd(&f, x, X);
        for (int k = 0; k <= n / 2; k++) {
            double a = 0, b = 0;
            for (int i = 0; i < n; i++) {
                const double t = 6.28318530717958647692 * i * k / n;
                a += x[i] * cos(t); b -= x[i] * sin(t);
            }
            err += pow(a - X[k].r, 2) + pow(b - X[k].i, 2); sum += a * a + b * b;
        }
        fft_inv(&f, X, y);
        for (int i = 0; i < n; i++) { back += pow(x[i] - y[i], 2); in += x[i] * x[i]; }
        const double e = 10 * log10(err / sum + 1e-30), r = 10 * log10(back / in + 1e-30);
        printf("%3d points: %.0f dB from the sum, %.0f dB there and back\n", n, e, r);
        bad |= e > -120 || r > -120;
    }
    return bad;
}
