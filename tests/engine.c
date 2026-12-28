/* SPDX-License-Identifier: BSD-3-Clause
 * What the clips do not cover: a delay that jumps, silence, full scale, the
 * filter's curve, how gain moves. */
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

/* With noise reduction the microphone is taken 2 ms later: an echo at the end
 * of the search still has to be found at once, and clicks that the speaker
 * plays have to go like any other echo. So few of them give the search little to
 * go by, so they get 8 s; some noise makes it take longer yet, at any rate. */
static void ticking(int rate) {
    for (int ticks = 0; ticks < 2; ticks++) for (int lag = 120; lag <= (ticks ? 120 : 598); lag += 478) {
        OpenVqe *v = make(rate, 1, 1);
        const int h = openvqe_frame(v), n = rate * (ticks ? 12 : 6) / h * h, from = rate * (ticks ? 8 : 2);
        int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), o[384];
        double a = 0, b = 0;
        seed = 7;
        speaker(x, n, rate);
        if (ticks) for (int i = 0; i < n; i++) {
            const float t = (float)(i % (rate / 11)) * (rate > 16000 ? 16000.f / (float)rate : 1.f);
            x[i] = (int16_t)(t < 20 ? 12000.f * powf(.75f, t) * sinf(1.3f * (t + .5f)) : 0);
        }
        for (int i = 0; i < n; i++) d[i] = heard(x, i, lag * rate / 1000);
        for (int i = 0; i < n; i += h) {
            openvqe_process(v, d + i, x + i, o);
            if (i >= from) for (int j = 0; j < h; j++) { a += (double)d[i + j] * d[i + j]; b += (double)o[j] * o[j]; }
        }
        const double erle = 10 * log10(a / (b + 1));
        printf("%d Hz, %s at %d ms with ns: %.1f dB removed\n", rate, ticks ? "ticks" : "speech", lag, erle);
        CHECK(erle > 25, "echo left with noise reduction on");
        free(x); free(d); free(v);
    }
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
        int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), o[384];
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

/* echo without any linear relation to the speaker, only its loudness: it has to
 * go. A talker who then speaks, alone and over it, has to stay. */
static void overdriven(int rate) {
    OpenVqeConfig c;
    openvqe_defaults(&c, rate);
    c.ns = 0; c.aec_max_delay_ms = 0;
    OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
    const int h = openvqe_frame(v), n = rate * 20 / h * h;
    int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), *o = calloc((size_t)n, 2), *t = calloc((size_t)n, 2);
    float z = 0, y = 0, w = 0, loud = 0, a[2] = {0};
    for (int i = 0; i < n; i++) {
        if (i % (rate / 6) == 0) { loud = .5f + .5f * rnd(); loud *= loud; }
        if (i % (rate / 5) == 0) a[0] = .5f + .5f * rnd();
        a[1] += .002f * (a[0] - a[1]); /* the talker's own rhythm */
        z = .7f * z + rnd(); y = .7f * y + rnd(); w = .8f * w + rnd();
        const int both = i >= 16 * rate, alone = i >= 12 * rate && !both;
        x[i] = (int16_t)(alone ? 0 : 8000.f * loud * z);
        t[i] = (int16_t)(alone || both ? 5000.f * a[1] * w : 0);
        d[i] = (int16_t)((alone ? 0 : 2000.f * loud * y) + t[i] + 3.f * rnd());
    }
    for (int i = 0; i + h <= n; i += h) openvqe_process(v, d + i, x + i, o + i);
    double e[4] = {0}; /* echo in and out, talker in and out while both play */
    for (int i = 8 * rate; i < 12 * rate; i++) { e[0] += (double)d[i] * d[i]; e[1] += (double)o[i] * o[i]; }
    for (int i = 16 * rate; i < 18 * rate; i++) { e[2] += (double)t[i] * t[i]; e[3] += (double)o[i] * o[i]; }
    const double gone = 10 * log10(e[0] / (e[1] + 1)), kept = 10 * log10(e[3] / e[2]);
    printf("%d Hz, no linear path: %.1f dB of echo removed, talker over it at %.1f dB\n", rate, gone, kept);
    CHECK(gone > 12, "echo without a linear path left");
    CHECK(kept > -4, "talker muted");
    free(x); free(d); free(o); free(t); free(v);
}

/* a speaker the microphone does not hear, as with headphones: once that is
 * clear, somebody talking passes untouched */
static void unheard(int rate) {
    OpenVqeConfig c;
    openvqe_defaults(&c, rate);
    c.ns = c.hpf_hz = 0;
    OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
    const int h = openvqe_frame(v), late = h + (rate > 16000 ? rate / 500 : 0), n = rate * 6 / h * h;
    int16_t *x = calloc((size_t)n, 2), *d = calloc((size_t)n, 2), *o = calloc((size_t)n, 2);
    seed = 7; speaker(x, n, rate);
    seed = 99; speaker(d, n, rate);
    for (int i = 0; i + h <= n; i += h) openvqe_process(v, d + i, x + i, o + i);
    double a = 0, b = 0;
    for (int i = n / 2; i < n; i++) { const double e = o[i] - d[i - late]; a += (double)d[i - late] * d[i - late]; b += e * e; }
    printf("%d Hz, speaker not heard: delay %d, error at %.1f dB\n", rate, openvqe_delay_ms(v), 10 * log10((b + 1) / a));
    CHECK(b < 1e-3 * a, "a talker cancelled without echo");
    free(x); free(d); free(o); free(v);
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
    /* 45 dB down is not a hiss; taken for noise it stays at 31 */
    CHECK(left[0] > (left[1] < 51 ? left[1] : 51) - 6, "echo taken for noise");
}

static void extremes(int rate) {
    OpenVqe *v = make(rate, 1, 1);
    const int h = openvqe_frame(v);
    int16_t a[384], b[384], o[384];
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

static double tone(int rate, int hpf, float hz) {
    OpenVqeConfig c;
    openvqe_defaults(&c, rate);
    c.ns = 0; c.hpf_hz = hpf;
    OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
    const int h = openvqe_frame(v), n = rate * 2 / h * h;
    int16_t a[384], o[384];
    double p = 0, q = 0;
    for (int i = 0; i < n; i += h) {
        for (int j = 0; j < h; j++) a[j] = (int16_t)(1000 + 8000 * sin(6.283185307 * hz * (i + j) / rate)); /* and an offset */
        openvqe_process(v, a, NULL, o);
        if (i >= n / 2) for (int j = 0; j < h; j++) { p += (a[j] - 1000.) * (a[j] - 1000.); q += (double)o[j] * o[j]; }
    }
    free(v);
    return 10 * log10((q + 1e-9) / p);
}
static void highpass(int rate) {
    static const int cut[] = {80, 150, 500};
    for (int i = 0; i < 3; i++) {
        const float f = (float)cut[i];
        const double low = tone(rate, cut[i], f / 2), at = tone(rate, cut[i], f), up = tone(rate, cut[i], f * 2);
        printf("%d Hz, high-pass at %d: %.1f dB an octave below, %.1f there, %.2f an octave above\n", rate, cut[i], low, at, up);
        CHECK(low < -22 && fabs(at + 3) < .3 && fabs(up) < .1, "filter");
    }
}

/* a talker, 0.7 s on and 0.3 s off over a quiet room, at db dBFS for secs */
static double talk(OpenVqe *v, int rate, double db, int secs, int *peak, double *room) {
    const int h = openvqe_frame(v), n = rate * secs / h * h;
    const double g = 32768 * pow(10, db / 20);
    int16_t a[384], o[384];
    double p = 0, q = 0, z = 0;
    int np = 0, nq = 0;
    for (int i = 0; i < n; i += h) {
        const int on = i % rate < rate * 7 / 10, past = i % rate - rate * 7 / 10;
        for (int j = 0; j < h; j++) {
            z = .7 * z + rnd();
            const double s = g * (on ? 1.24 * z : 0) + 6 * rnd(); /* 1.24: to RMS 1 */
            a[j] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        openvqe_process(v, a, NULL, o);
        for (int j = 0; j < h; j++) if (abs(o[j]) > *peak) *peak = abs(o[j]);
        if (i < n - 2 * rate) continue;
        for (int j = 0; j < h; j++) {
            if (on && i % rate > rate / 10) { p += (double)o[j] * o[j]; np++; }
            if (past > rate / 10) { q += (double)o[j] * o[j]; nq++; }
        }
    }
    *room = 10 * log10(q / nq + 1e-9) - 90.3;
    return 10 * log10(p / np + 1e-9) - 90.3;
}
static void level(int rate) {
    OpenVqeConfig c;
    openvqe_defaults(&c, rate);
    c.ns = 0; c.agc = 1;
    static const double in[] = {-60, -40, -26, -12};
    double room;
    for (int i = 0; i < 4; i++) {
        OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
        int peak = 0;
        const double l = talk(v, rate, in[i], 12, &peak, &room), want = in[i] + c.agc_max_db < c.agc_target_db ? in[i] + c.agc_max_db : c.agc_target_db;
        printf("%d Hz, talker at %.0f dBFS: %.1f, asked for %.0f, peak %d\n", rate, in[i], l, want, peak);
        CHECK(fabs(l - want) < 1, "level");
        CHECK(peak <= 29205, "over the ceiling"); /* -1 dBFS */
        free(v);
    }
    /* quiet, then a shout at full scale: no peak gets through while gain falls;
     * then a long pause: the room stays where it is */
    OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
    int peak = 0;
    talk(v, rate, -44, 10, &peak, &room);
    double after;
    talk(v, rate, -3, 6, &peak, &after);
    printf("%d Hz, shout: peak %d\n", rate, peak);
    CHECK(peak > 20000 && peak <= 29205, "shout over the ceiling");
    talk(v, rate, -44, 14, &peak, &room);
    int16_t a[384], o[384];
    double q = 0;
    const int h = openvqe_frame(v), n = rate * 20 / h;
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < h; j++) a[j] = (int16_t)(6 * rnd());
        openvqe_process(v, a, NULL, o);
        if (i >= n * 3 / 4) for (int j = 0; j < h; j++) q += (double)o[j] * o[j];
    }
    const double now = 10 * log10(q / (n - n * 3 / 4) / h + 1e-9) - 90.3;
    printf("%d Hz, room between words %.1f dBFS, after 20 s of pause %.1f\n", rate, room, now);
    CHECK(now < room + 1, "the pause brought up the room");
    free(v);
}

/* A quiet room that ticks and never speaks: 3 blocks at most of something loud,
 * unevenly spaced so that nothing learns them. It must stay as quiet as it is. */
static void room(int rate) {
    OpenVqeConfig c;
    openvqe_defaults(&c, rate);
    c.aec = 0; c.agc = 1;
    OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
    const int h = openvqe_frame(v), n = rate * 20 / h * h;
    int16_t a[384], o[384];
    double p = 0, q = 0;
    int next = rate, left = 0;
    for (int i = 0; i < n; i += h) {
        for (int j = 0; j < h; j++) {
            if (--next < 0) { left = rate / 125; next = rate / 25 + (int)((rnd() + 1) * (float)rate / 25); }
            a[j] = (int16_t)(12 * rnd() + (left-- > 0 ? 400 * rnd() : 0));
        }
        openvqe_process(v, a, NULL, o);
        double e = 0;
        for (int j = 0; j < h; j++) e += (double)o[j] * o[j];
        if (i > rate && i < 4 * rate) p += e / 3;
        if (i >= n - 3 * rate) q += e / 3;
    }
    const double rise = 10 * log10(q / p);
    printf("%d Hz, a ticking room after 20 s: %+.1f dB\n", rate, rise);
    CHECK(rise < 1.5, "ticks taken for speech brought up the room");
    free(v);
}

/* What is above 8 kHz: nothing to do gives the input back; noise goes, and an
 * echo, and the upper part of a click; a voice stays. */
static double above(const int16_t *x, int n, int rate) { /* power over 9 kHz: two high-pass biquads */
    const double w = 6.283185307 * 9000 / rate, al = sin(w) / 1.41421356, a0 = 1 + al, b = (1 + cos(w)) / 2 / a0;
    double p = 0, z[2][4] = {{0}};
    for (int i = 0; i < n; i++) {
        double y = x[i];
        for (int k = 0; k < 2; k++) {
            const double in = y, t = b * (in - 2 * z[k][0] + z[k][1]) + 2 * cos(w) / a0 * z[k][2] - (1 - al) / a0 * z[k][3];
            z[k][1] = z[k][0]; z[k][0] = in; z[k][3] = z[k][2]; z[k][2] = y = t;
        }
        p += y * y;
    }
    return 10 * log10(p / n + 1e-9);
}
static void wide(int rate) {
    if (rate <= 16000) return;
    const int n = rate * 6 / (rate / 125) * (rate / 125);
    int16_t *x = calloc((size_t)n, 2), *f = calloc((size_t)n, 2), *o = calloc((size_t)n, 2);
    for (int what = 0; what < 5; what++) { /* as it is, noise, echo, clicks, bursts over noise */
        OpenVqeConfig c;
        openvqe_defaults(&c, rate);
        c.hpf_hz = 0; c.ns = what != 0 && what != 2; c.aec = what == 2;
        OpenVqe *v = openvqe_init(calloc(1, openvqe_size(&c)), &c);
        const int h = openvqe_frame(v), late = h + rate / 500 * (1 + c.ns), end = n - 2 * rate;
        for (int i = 0; i < n; i++) {
            const int t = i % (rate / 25);
            f[i] = what == 2 ? (int16_t)(8000 * rnd() * (i / (rate / 5) % 3 != 0)) : 0;
            x[i] = what == 0 ? (int16_t)(8000 * rnd()) : what == 2 ? (int16_t)(i > rate / 20 ? f[i - rate / 20] / 3 : 0) :
                   (int16_t)((what == 3 ? 8 : 100) * rnd() + (what == 3 && t < 3 ? (t == 1 ? 6000 : 3000) * (i / (rate / 25) % 2 ? 1 : -1) : 0) +
                             (what == 4 && i % (rate / 2) < rate / 5 ? 4000 * rnd() : 0));
        }
        for (int i = 0; i < n; i += h) openvqe_process(v, x + i, f + i, o + i);
        if (!what) {
            int worst = 0;
            for (int i = late; i < n; i++) if (abs(o[i] - x[i - late]) > worst) worst = abs(o[i] - x[i - late]);
            printf("%d Hz, nothing to do: off by %d at most\n", rate, worst);
            CHECK(worst <= 3, "changed with nothing to do, or late by something else");
        } else {
            static const char *const name[] = {"", "noise", "echo", "clicks", "bursts"};
            const double was = above(x + end - late, n - end, rate), is = above(o + end, n - end, rate);
            printf("%d Hz, %s above 9 kHz: %.1f to %.1f dB\n", rate, name[what], was, is);
            CHECK(what == 4 ? is > was - 1 : is < was - 12, "the part above 8 kHz");
        }
        free(v);
    }
    free(x); free(f); free(o);
}

int main(int argc, char **argv) {
    const char *only = argc > 1 ? argv[1] : "";
    OpenVqeConfig c;
    openvqe_defaults(&c, 44100);
    CHECK(!openvqe_size(&c), "44.1 kHz accepted");
    openvqe_defaults(&c, 16000); c.hpf_hz = 5;
    CHECK(!openvqe_size(&c), "5 Hz high-pass accepted");
    openvqe_defaults(&c, 16000); c.agc = 1; c.agc_target_db = 0;
    CHECK(!openvqe_size(&c), "0 dBFS target accepted");
    static const int rates[] = {8000, 16000, 32000, 48000};
    for (int i = 0; i < 4; i++) {
        const int r = rates[i];
        if (!*only || !strcmp(only, "echo")) echo(r);
        if (!*only || !strcmp(only, "ticking")) ticking(r);
        if (!*only || !strcmp(only, "short")) short_search(r);
        if (!*only || !strcmp(only, "silence")) silence_votes(r);
        if (!*only || !strcmp(only, "early")) early(r);
        if (!*only || !strcmp(only, "unheard")) unheard(r);
        if (!*only || !strcmp(only, "overdriven")) overdriven(r);
        if (!*only || !strcmp(only, "extremes")) extremes(r);
        if (!*only || !strcmp(only, "highpass")) highpass(r);
        if (!*only || !strcmp(only, "level")) level(r);
        if (!*only || !strcmp(only, "room")) room(r);
        if (!*only || !strcmp(only, "wide")) wide(r);
    }
    return fails != 0;
}
