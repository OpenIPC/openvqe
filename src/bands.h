/* SPDX-License-Identifier: BSD-3-Clause
 * 32 and 48 kHz. The engine works on what is below 8 kHz, at 16 kHz. What is
 * above goes around it, as late as the engine is, and gets the gain that the
 * engine gave to 4 to 7 kHz: noise reaches higher than that, and so does an echo,
 * while of speech little does.
 *
 * The upper part is the input less what the lower one becomes at the full
 * rate, so that together they are the input again, whatever the filter.
 *
 * Integers only, for both engines. */
#ifndef OVQ_BANDS_H
#define OVQ_BANDS_H
#include <stdint.h>
#include <string.h>

/* called twice each: one copy is enough */
#define OVQ_ONCE __attribute__((noinline))
#define BN 128                 /* the engine's block */
#define BT 32                  /* the filter's length, in samples at 16 kHz: 2 ms */
#define BM 3                   /* the most times 16 kHz */

/* half of a low-pass to 7.5 kHz, Kaiser 5.6, Q15: 0.8 dB down at 7 kHz, 21 at 8, 60 at 8.5 */
static const int16_t bands_h2[] = { /* at 32 kHz */
    0, 11, 3, -22, -12, 36, 29, -51, -58, 63, 101, -69, -161, 60, 238, -28, -332, -38, 440, 151, -555, -328,
    673, 599, -785, -1019, 883, 1728, -959, -3253, 1007, 10352, 15360,
}, bands_h3[] = { /* at 48 kHz */
    0, 5, 8, 2, -10, -17, -8, 14, 29, 19, -16, -46, -38, 12, 66, 67, 0, -86, -107, -25, 103, 159, 69, -111,
    -221, -136, 104, 293, 233, -71, -370, -368, 0, 449, 552, 130, -523, -813, -357, 588, 1214, 784, -639, -1990,
    -1811, 671, 4796, 8661, 10238,
};

typedef struct {
    int m;                     /* times 16 kHz */
    int16_t h[BM][BT + 1];     /* the filter, by phase */
    int16_t mic[BT * BM], far[BT * BM]; /* what came in last, at the full rate */
    int32_t in[BT], out[BT];   /* the engine's input and output, at 16 kHz, Q6 */
    int32_t high[BN * BM];     /* the upper part, waiting for the engine, Q6 */
    int32_t gain;              /* the last block's, Q15 */
} Bands;

static void bands_init(Bands *b, int m) {
    const int16_t *h = m == 2 ? bands_h2 : bands_h3;
    b->m = m; b->gain = 32768;
    for (int i = 0; i <= BT * m; i++) b->h[i % m][i / m] = h[i <= BT * m / 2 ? i : BT * m - i];
}

/* 16 kHz in, the full rate out: n samples to n * m, all Q6 */
static OVQ_ONCE void bands_up(const Bands *b, int32_t *past, const int32_t *in, int32_t *out) {
    const int m = b->m;
    int32_t x[BT + BN];
    memcpy(x, past, sizeof b->in); memcpy(x + BT, in, BN * sizeof *x);
    for (int i = 0; i < BN; i++) for (int p = 0; p < m; p++) {
        const int16_t *h = b->h[p];
        const int most = p ? BT : BT + 1;
        int64_t s = 0;
        for (int k = 0; k < most; k++) s += (int64_t)x[BT + i - k] * h[k];
        out[i * m + p] = (int32_t)((s * m + (1 << 14)) >> 15);
    }
    memcpy(past, x + BN, sizeof b->in);
}

/* the full rate in, 16 kHz out; x keeps the BT * m samples before in */
static OVQ_ONCE void bands_down(const Bands *b, int16_t *past, const int16_t *in, int16_t *x, int16_t *out) {
    const int m = b->m, t = BT * m;
    const int16_t *h = m == 2 ? bands_h2 : bands_h3;
    memcpy(x, past, (size_t)t * 2);
    if (in) memcpy(x + t, in, (size_t)(BN * m) * 2); else memset(x + t, 0, (size_t)(BN * m) * 2);
    for (int i = 0; i < BN; i++) {
        const int16_t *a = x + i * m;
        int32_t s = (1 << 14) + a[t / 2] * h[t / 2];
        for (int k = 0; k < t / 2; k++) s += (a[k] + a[t - k]) * h[k];
        s >>= 15;
        out[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
    }
    memcpy(past, x + BN * m, (size_t)t * 2);
}

/* low, farlow: BN samples for the engine. high: BN * m, the upper part of what
 * the engine puts out in this call. far may be NULL, farlow too. */
static void bands_split(Bands *b, const int16_t *near, const int16_t *far, int16_t *low, int16_t *farlow, int32_t *high) {
    const int n = BN * b->m;
    int16_t x[(BT + BN) * BM];
    int32_t l[BN], u[BN * BM];
    if (farlow) bands_down(b, b->far, far, x, farlow);
    bands_down(b, b->mic, near, x, low);
    for (int i = 0; i < BN; i++) l[i] = low[i] * 64;
    bands_up(b, b->in, l, u);
    memcpy(high, b->high, (size_t)n * sizeof *high);
    for (int i = 0; i < n; i++) b->high[i] = x[i] * 64 - u[i]; /* x[i] came BT before */
}

/* The engine's output e with the upper part to it, at the full rate. gain: what
 * the engine gave to 4 to 7 kHz, Q15. */
static void bands_join(Bands *b, const int32_t *e, const int32_t *high, int32_t gain, int32_t *out) {
    const int m = b->m;
    bands_up(b, b->out, e, out);
    for (int i = 0; i < BN; i++) {
        const int32_t g = (b->gain * (BN - i) + gain * i) / BN; /* as the engine's blocks overlap */
        for (int p = 0; p < m; p++) out[i * m + p] += (int32_t)(((int64_t)high[i * m + p] * g + (1 << 14)) >> 15);
    }
    b->gain = gain;
}
#endif
