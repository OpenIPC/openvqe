/* SPDX-License-Identifier: BSD-3-Clause
 * What the clips do not cover: a delay that jumps, silence, full scale. */
#include "openvqe.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL " __VA_ARGS__); printf("\n"); fails++; } } while (0)
static unsigned seed = 1;
static float rnd(void) { seed = seed * 1103515245u + 12345u; return (float)((seed >> 16) & 0x7fff) / 16384.f - 1.f; }

static OpenVqe *make(int rate, int aec, int ns) {
    OpenVqeConfig c;
    openvqe_defaults(&c, rate);
    c.aec = aec; c.ns = ns;
    const size_t n = openvqe_size(&c);
    return openvqe_init(calloc(1, n), &c);
}

/* echo of coloured, syllable-like noise; returns dB removed over the last second */
static void echo(int rate) {
    OpenVqe *v = make(rate, 1, 0);
    const int h = openvqe_frame(v), secs = 12, n = rate * secs / h * h;
    int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), *o = calloc((size_t)n, 2);
    float z = 0;
    for (int i = 0; i < n; i++) {
        z = .7f * z + rnd();
        x[i] = (int16_t)(3000.f * z * (.55f + .45f * sinf(6.2832f * 3.f * (float)i / (float)rate)));
    }
    for (int i = 0; i < n; i++) {
        const int lag = (i < n / 2 ? 120 : 330) * rate / 1000;
        float s = 0;
        for (int t = 0; t < 40; t++) if (i - lag - t >= 0) s += (float)x[i - lag - t] * .5f * powf(.85f, (float)t) * (t & 1 ? -1.f : 1.f);
        d[i] = (int16_t)(s + 3.f * rnd());
    }
    int at[2] = {0};
    for (int i = 0; i + h <= n; i += h) {
        openvqe_process(v, d + i, x + i, o + i);
        if (i + h == n / 2) at[0] = openvqe_delay_ms(v);
    }
    at[1] = openvqe_delay_ms(v);
    for (int half = 0; half < 2; half++) {
        const int end = (half + 1) * n / 2;
        double a = 0, b = 0;
        for (int i = end - rate; i < end; i++) { a += (double)d[i] * d[i]; b += (double)o[i] * o[i]; }
        const double erle = 10 * log10(a / (b + 1));
        const int want = half ? 330 : 120;
        printf("%d Hz, echo at %d ms: found %d ms, %.1f dB removed\n", rate, want, at[half], erle);
        CHECK(at[half] <= want && at[half] >= want - 24, "delay");
        CHECK(erle > 25, "echo left");
    }
    free(x); free(d); free(o); free(v);
}

/* room[t]: a decaying path; speech-like speaker signal of n samples */
static void speaker(int16_t *x, int n, int rate) {
    float z = 0;
    for (int i = 0; i < n; i++) {
        z = .7f * z + rnd();
        x[i] = (int16_t)(3000.f * z * (.55f + .45f * sinf(6.2832f * 3.f * (float)i / (float)rate)));
    }
}
static int16_t heard(const int16_t *x, int i, int lag) {
    float s = 3.f * rnd();
    for (int t = 0; t < 40; t++) if (i - lag - t >= 0) s += (float)x[i - lag - t] * .5f * powf(.85f, (float)t) * (t & 1 ? -1.f : 1.f);
    return (int16_t)s;
}

/* every search length it accepts has to find the echo, the shortest too */
static void short_search(int rate) {
    static const int all[] = {8, 16, 24, 32, 120};
    for (int j = 0; j < 5; j++) {
        const int ms = all[j];
        OpenVqeConfig c;
        openvqe_defaults(&c, rate);
        c.ns = 0; c.aec_max_delay_ms = ms;
        OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
        const int h = openvqe_frame(v), n = rate * 3 / h * h, lag = (ms - 6) * rate / 1000;
        int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), *o = calloc((size_t)n, 2);
        speaker(x, n, rate);
        double a = 0, b = 0;
        for (int i = 0; i < n; i++) d[i] = heard(x, i, lag);
        for (int i = 0; i + h <= n; i += h) openvqe_process(v, d + i, x + i, o + i);
        for (int i = n - rate; i < n; i++) { a += (double)d[i] * d[i]; b += (double)o[i] * o[i]; }
        const double erle = 10 * log10(a / (b + 1));
        if (erle <= 25) printf("%d Hz, search %d ms: found %d ms, %.1f dB removed\n", rate, ms, openvqe_delay_ms(v), erle);
        CHECK(openvqe_delay_ms(v) >= 0 && erle > 25, "short search");
        free(x); free(d); free(o); free(v);
    }
}

/* the echo moves, and the speaker stops too soon to be sure of it: silence
 * must not decide */
static void silence_votes(int rate) {
    int moved = 0;
    for (int stop = 56; stop < 70; stop += 2) { /* when it is about to change */ /* blocks heard after the move */
        OpenVqe *v = make(rate, 1, 0);
        const int h = openvqe_frame(v), first = 250 * h, n = first + (stop + 75) * h;
        int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), o[128];
        speaker(x, first + stop * h, rate);
        for (int i = 0; i < n; i++) d[i] = heard(x, i, (i < first ? 120 : 330) * rate / 1000);
        int before = 0;
        for (int i = 0; i + h <= n; i += h) {
            openvqe_process(v, d + i, x + i, o);
            /* the last echo ends 42 blocks after the speaker stops */
            if (i / h == 250 + stop + 46) before = openvqe_delay_ms(v);
        }
        moved += openvqe_delay_ms(v) != before;
        free(x); free(d); free(v);
    }
    printf("%d Hz: silence moved the delay in %d of 7 runs\n", rate, moved);
    CHECK(!moved, "delay chosen in silence");
}

/* playback from the first sample must not pass for background noise */
static void early(int rate) {
    double left[2];
    for (int late = 0; late < 2; late++) {
        OpenVqe *v = make(rate, 1, 0);
        const int h = openvqe_frame(v), lead = late ? 60 * h : 0, n = rate * 3 / 2 / h * h + lead;
        int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), *o = calloc((size_t)n, 2);
        seed = 7;
        speaker(x + lead, n - lead, rate);
        for (int i = 0; i < n; i++) d[i] = heard(x, i, 40 * rate / 1000);
        for (int i = 0; i + h <= n; i += h) openvqe_process(v, d + i, x + i, o + i);
        printf("%d Hz, playback %s:", rate, late ? "after 0.5 s" : "at once    ");
        for (int q = 0; q < 3; q++) {
            double a = 0, b = 0;
            for (int i = lead + q * rate / 2; i < lead + (q + 1) * rate / 2 && i < n; i++) { a += (double)d[i] * d[i]; b += (double)o[i] * o[i]; }
            printf(" %5.1f", 10 * log10(a / (b + 1)));
            if (q == 1) left[late] = 10 * log10(a / (b + 1));
        }
        printf(" dB removed, by half seconds\n");
        free(x); free(d); free(o); free(v);
    }
    CHECK(left[0] > left[1] - 6, "echo taken for noise");
}

static void extremes(int rate) {
    OpenVqe *v = make(rate, 1, 1);
    const int h = openvqe_frame(v);
    int16_t a[128], b[128], o[128];
    /* silence, then a full-scale square on both sides, then silence */
    int loud = 0;
    for (int f = 0; f < 1500; f++) {
        for (int i = 0; i < h; i++) a[i] = b[i] = f / 500 == 1 ? ((i / 20) & 1 ? 32767 : -32768) : 0;
        openvqe_process(v, a, f % 7 ? b : NULL, o);
        if (f > 1100) for (int i = 0; i < h; i++) loud |= abs(o[i]) > 1;
    }
    CHECK(!loud, "%d Hz: not silent again after silence", rate);
    /* and still passes a voice-like tone at its level */
    double p = 0, q = 0;
    for (int f = 0; f < 250; f++) {
        for (int i = 0; i < h; i++) a[i] = (int16_t)(8000 * sinf(6.2832f * 440.f * (float)(f * h + i) / (float)rate) * (sinf((float)f * .1f) > 0));
        openvqe_process(v, a, NULL, o);
        for (int i = 0; i < h; i++) { p += (double)a[i] * a[i]; q += (double)o[i] * o[i]; }
    }
    printf("%d Hz: tone after extremes %.1f dB\n", rate, 10 * log10(q / p));
    CHECK(fabs(10 * log10(q / p)) < 1.5, "level");
    free(v);
}

int main(int argc, char **argv) {
    const char *only = argc > 1 ? argv[1] : "";
    OpenVqeConfig c;
    openvqe_defaults(&c, 44100);
    CHECK(!openvqe_size(&c), "44.1 kHz accepted");
    for (int r = 8000; r <= 16000; r *= 2) {
        if (!*only || !strcmp(only, "echo")) echo(r);
        if (!*only || !strcmp(only, "short")) short_search(r);
        if (!*only || !strcmp(only, "silence")) silence_votes(r);
        if (!*only || !strcmp(only, "early")) early(r);
        if (!*only || !strcmp(only, "extremes")) extremes(r);
    }
    return fails != 0;
}
