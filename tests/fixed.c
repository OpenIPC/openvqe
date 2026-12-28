/* SPDX-License-Identifier: BSD-3-Clause
 * num.h against doubles, and the integer engine's output against a checksum:
 * it has to be the same on every target. Input is made with integers only. */
#include "num.h"
#include "click.h"
#include "openvqe.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t seed = 1;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static double val(num a) { return a ? ldexp((double)(a & 0xffff), (int)(a >> 16) - BIAS) : 0; }
static int bad;
static void near(const char *what, num got, double want, double tol) {
    if (fabs(val(got) - want) > tol * fabs(want) && bad++ < 9) printf("FAIL %s: %.9g, not %.9g\n", what, val(got), want);
}

static void numbers(void) {
    for (int n = 0; n < 200000; n++) {
        const num a = mk(rnd(), (int)(rnd() % 80) - 60), b = mk(rnd(), (int)(rnd() % 80) - 60);
        const double x = val(a), y = val(b);
        near("mul", mul(a, b), x * y, 4e-5); near("add", add(a, b), x + y, 4e-5);
        near("dvd", dvd(a, b), x / y, 8e-5); near("sqr", sqr(a), sqrt(x), 4e-5);
        if (x > y) near("sub", sub(a, b), x - y, 4e-5);
        if ((a < b) != (x < y) && bad++ < 9) printf("FAIL order\n");
        const int32_t r = (int32_t)rnd() >> (rnd() % 31), i = (int32_t)rnd() >> (rnd() % 31);
        if (r > -INT32_MAX && i > -INT32_MAX) near("pw", pw(r, i), (double)r * r + (double)i * i, 2e-4);
    }
    /* squared over and over a small number has to end at 0, not start again */
    num a = K(.1);
    for (int n = 0; n < 40; n++) { a = mul(a, a); if (val(a) > .011 && bad++ < 9) printf("FAIL small numbers wrap\n"); }
    if (a) { bad++; printf("FAIL small numbers stay\n"); }
}

/* Without clicks that come back every sample passes, 2 ms late. With them they
 * go, whether they leave the level elsewhere or not, and the rest stays. */
static void clicks(int rate) {
    const int n = rate * 6 / 128 * 128, late = rate / 500, every = rate / 25;
    for (int kind = 0; kind < 3; kind++) { /* none, jumps, ticks */
        Click c;
        memset(&c, 0, sizeof c);
        int32_t out[128], z = 0;
        int16_t *x = calloc((size_t)n, 2), *was = calloc((size_t)n, 2);
        double left = 0, all = 0;
        int differ = 0;
        seed = 5;
        for (int i = 0, level = 0; i < n; i++) {
            /* hiss, and now and then somebody hums */
            z += (((int32_t)rnd() >> 24) - z) >> 2;
            was[i] = (int16_t)(((int32_t)rnd() >> 28) + (i / rate % 2 ? z : 0));
            if (kind == 1 && i % every == 0) level = level ? 0 : 3000;
            const int t = i % every;
            x[i] = (int16_t)(was[i] + level + (kind == 2 && t < 6 ? (t & 1 ? -2400 : 2400) >> t / 2 : 0));
        }
        for (int i = 0; i < n; i += 128) {
            click(&c, x + i, out, 128, rate);
            for (int j = 0; j < 128; j++) {
                const int k = i + j - late;
                if (k < 0) continue;
                differ += out[j] != x[k];
                /* what jumps from one sample to the next where a click is, in the last 2 s */
                if (k > n - 2 * rate && k % every < 6 && j) {
                    const double a = out[j] - out[j - 1] - (was[k] - was[k - 1]), b = x[k] - x[k - 1] - (was[k] - was[k - 1]);
                    left += a * a; all += b * b;
                }
            }
        }
        if (!kind) { if (differ) { bad++; printf("FAIL %d Hz: %d samples changed without a click\n", rate, differ); } }
        else {
            const double db = 10 * log10(all / (left + 1));
            printf("%d Hz: %s %.1f dB down\n", rate, kind == 1 ? "jumps" : "ticks", db);
            if (db < 15) { bad++; printf("FAIL clicks left\n"); }
        }
        free(x); free(was);
    }
}

/* A buzz whose jumps all go one way is a sound, however loud and at any pitch. */
static void buzz(int rate) {
    const int n = rate * 4 / 128 * 128, late = rate / 500;
    int16_t *x = calloc((size_t)n, 2);
    for (int size = 1000; size <= 32000; size *= 2) for (int every = 40; every < rate / 10; every = every * 5 / 3) {
        Click c;
        memset(&c, 0, sizeof c);
        int32_t out[128];
        int differ = 0;
        for (int i = 0; i < n; i++) x[i] = (int16_t)(size - 2 * size * (i % every) / every);
        for (int i = 0; i < n; i += 128) {
            click(&c, x + i, out, 128, rate);
            for (int j = 0; j < 128; j++) if (i + j >= late) differ += out[j] != x[i + j - late];
        }
        if (differ && bad++ < 9) printf("FAIL %d Hz: a buzz of %d every %d changed in %d samples\n", rate, size, every, differ);
    }
    free(x);
}

static uint32_t same(int rate) {
    OpenVqeConfig c;
    openvqe_defaults(&c, rate);
    c.agc = 1;
    OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
    const int h = openvqe_frame(v), n = rate * 10 / h * h, lag = rate / 10;
    int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), o[384];
    int32_t z = 0, t = 0;
    uint32_t sum = 2166136261u;
    seed = 7;
    for (int i = 0; i < n; i++) { /* a speaker in syllables, its echo, a talker at the end, hiss */
        z += (((int32_t)rnd() >> 17) - z) >> 1;
        t += (((int32_t)rnd() >> 17) - t) >> 2;
        x[i] = (int16_t)(i / (rate / 5) % 3 ? z : 0);
        int32_t e = ((int32_t)rnd() >> 26);
        if (i >= lag + 9) e += (x[i - lag] * 3 - x[i - lag - 4] * 2 + x[i - lag - 9]) / 8;
        if (i > n * 2 / 3 && i / (rate / 4) % 2) e += t;
        d[i] = (int16_t)e;
    }
    for (int i = 0; i < n; i += h) {
        openvqe_process(v, d + i, x + i, o);
        for (int j = 0; j < h; j++) { sum = (sum ^ ((uint16_t)o[j] & 255)) * 16777619u; sum = (sum ^ ((uint16_t)o[j] >> 8)) * 16777619u; }
    }
    printf("%d Hz: delay %d ms, output %08x\n", rate, openvqe_delay_ms(v), (unsigned)sum);
    free(x); free(d); free(v);
    return sum;
}

int main(void) {
    numbers();
    clicks(8000); clicks(16000); clicks(32000); clicks(48000);
    buzz(8000); buzz(16000); buzz(48000);
    /* a change of the engine changes these; a change of target must not */
    static const uint32_t want[] = {0x2fc35541, 0xa2ab500a, 0x833a9fa4, 0x7f25d227};
    for (int i = 0; i < 4; i++) if (same((const int[]){8000, 16000, 32000, 48000}[i]) != want[i]) { bad++; printf("FAIL the output is not the one recorded\n"); }
    return bad != 0;
}
