/* SPDX-License-Identifier: BSD-3-Clause
 * Clicks that come back: a camera's sensor, a radio or a power supply that
 * wakes and sleeps to a clock makes the microphone's level jump many times a
 * second. The noise estimate cannot learn them, since something short and far
 * over the noise is what speech is, too.
 *
 * In the difference from sample to sample a click is a few samples far outside
 * the others, whatever happens around it. A line between the slopes before and
 * behind takes their place and the sum is taken again, which is how clicks are
 * taken off old records (Vaseghi & Rayner 1990), with the simplest of
 * predictors.
 *
 * Nothing is touched until eight clicks of a like size have been heard, each
 * far over what is around it, and after that only what is like them. Jumps
 * have to go up and down in turn, or the level has to be back before the next:
 * a buzz like a saw's teeth does neither, and is a sound to keep. 2 ms of
 * delay show whether a sound is over as soon as it came.
 *
 * Integers only, for both engines; the same samples everywhere. */
#ifndef OVQ_CLICK_H
#define OVQ_CLICK_H
#include <stdint.h>
#include <string.h>

#ifndef T
#define T(name, def) (def)
#endif
#define CL_PAST 12             /* samples kept behind the one put out */
#define CL_LOOK 96             /* and ahead of it, at 48 kHz */
#define CL_MOST 384            /* a block, at the most */
#define CL_NEED 8

typedef struct {
    int32_t x[CL_PAST + CL_LOOK]; /* what came in */
    int32_t d[CL_PAST + CL_LOOK]; /* its differences, mended */
    int32_t sum;               /* what has been cut out, Q12 */
    int32_t back;              /* what part of it to forget a sample, Q16: as fast as
                                * the level is seen to drift back after a jump */
    int32_t mean;              /* mean size of a surprise, Q8 */
    int32_t size;              /* a click's largest */
    int jumps;                 /* over 0: they leave the level elsewhere, -8 to 8 */
    int oneway, last;          /* over 0: they go one way and stay there, -8 to 8; the last jump */
    int skip;                  /* samples of the last click still to pass */
    int count, idle;           /* clicks alike; samples since the last */
    int heard;
    int16_t far[CL_LOOK];      /* the speaker, to wait as long as the microphone does */
} Click;

static inline int32_t cl_abs(int32_t a) { return a < 0 ? -a : a; }
static inline int32_t cl_odd(const int32_t *d) { return cl_abs(d[0] - d[-1] * 7 / 8); } /* how far from expected */
static inline int cl_like(int32_t a, int32_t b) { return a > b / 2 && a < 2 * b; }

/* A click may start at d[2], and 2 ms are known from d[0]. */
static void cl_look(Click *c, int32_t *d, int ms) {
    const int32_t base = c->mean / 256 + 1;
    const int last = 2 * ms, most = ms + ms / 2;
    int32_t top = 0, after = 0, u = 0, w = 0, jump = 0;
    int end = 2;
    for (int j = 2; j < 2 + ms / 2; j++) { const int32_t o = cl_odd(d + j); top = o > top ? o : top; }
    const int32_t fine = 3 * base > top / 32 ? 3 * base : top / 32;
    for (int j = 2; j < most; j++) if (cl_odd(d + j) > fine) end = j;
    end++;
    for (int j = end + 1; j <= last; j++) { after += cl_odd(d + j); w += d[j]; }
    if (after * 3 > (last - end) * fine * (int)T("CLKA", 3)) return; /* it goes on */
    w /= last - end;
    for (int j = -8; j < 0; j++) u += d[j] / 8;
    for (int j = 0; j <= end; j++) jump += d[j] - u - (w - u) * (j + 1) / (end + 2);
    const int alike = c->count && cl_like(top, c->size);
    if (alike && c->count >= CL_NEED && (c->jumps <= 0 || c->oneway <= 0) && top >= (int)T("CLKT", 16) * base) {
        /* what ends where it began must do so when bridged, too */
        int32_t left = c->jumps > 0 ? 0 : jump;
        for (int j = 0; j <= end; j++) {
            const int32_t o = left / (end + 1 - j);
            d[j] = u + (w - u) * (j + 1) / (end + 2) + o; left -= o;
        }
        c->skip = end + 1;
    }
    if (top < (int)T("CLKQ", 24) * base) return;
    if (alike) {
        c->count += c->count < 2 * CL_NEED; c->size += (top - c->size) / 8;
        if (cl_abs(jump) > top / 2) {
            const int32_t to = (int32_t)((int64_t)(u - w) * 65536 / jump); /* the slope it left behind */
            c->jumps += c->jumps < 8;
            /* at this slope, less than 1/50 of the last one is left after 4 of its times */
            if ((jump > 0) == (c->last > 0) && (int64_t)to * c->idle < 4 * 65536) c->oneway += c->oneway < 8; else c->oneway -= c->oneway > -8;
            c->last = jump;
            c->back += ((to < 64 ? 64 : to > 4096 ? 4096 : to) - c->back) / 8;
        } else c->jumps -= c->jumps > -8;
        c->idle = 0;
    } else if (c->count <= 1) { c->size = top; c->count = 1; c->idle = c->jumps = c->oneway = 0; c->last = jump; c->back = 512; }
    else c->count--;
    c->skip = end + 1;
}

/* The speaker 2 ms later, so that its echo is as far behind it as ever.
 * in may be NULL: silence. */
static void click_far(Click *c, const int16_t *in, int16_t *out, int n, int rate) {
    const int late = rate / 500;
    for (int i = 0; i < n; i++) out[i] = i < late ? c->far[i] : in ? in[i - late] : 0;
    for (int i = 0; i < late; i++) c->far[i] = in ? in[n - late + i] : 0;
}

/* n samples in, n out, 2 ms later. n is at most CL_MOST. */
static void click(Click *c, const int16_t *in, int32_t *out, int n, int rate) {
    const int ms = rate / 1000, kept = CL_PAST + 2 * ms, start = rate / 10;
    int32_t x[CL_PAST + CL_LOOK + CL_MOST], d[CL_PAST + CL_LOOK + CL_MOST];
    memcpy(x, c->x, (size_t)kept * sizeof *x); memcpy(d, c->d, (size_t)kept * sizeof *d);
    for (int i = 0; i < n; i++) { x[kept + i] = in[i]; d[kept + i] = in[i] - x[kept + i - 1]; }
    for (int i = CL_PAST; i < CL_PAST + n; i++) {
        const int32_t a = cl_odd(d + i + 2) * 256; /* a click has a foot of 2 samples */
        if (c->heard < start) c->heard++;
        else if (!c->skip && a > 8 * c->mean) cl_look(c, d + i, ms);
        if (c->skip) c->skip--; /* a click does not count towards the mean */
        else {
            c->mean += ((c->heard < start || a < 3 * c->mean ? a : 3 * c->mean) - c->mean) / 64;
            if (c->mean < 128) c->mean = 128;
        }
        if (++c->idle > rate / 2) { c->idle = 0; c->count -= c->count > 0; }
        c->sum += (x[i] - x[i - 1] - d[i]) * 4096 - (int32_t)((int64_t)c->sum * c->back / 65536);
        if (cl_abs(c->sum) > 65535 * 4096) c->sum = c->sum > 0 ? 65535 * 4096 : -65535 * 4096;
        const int32_t y = x[i] - c->sum / 4096;
        out[i - CL_PAST] = y > 32767 ? 32767 : y < -32768 ? -32768 : y;
    }
    memcpy(c->x, x + n, (size_t)kept * sizeof *x); memcpy(c->d, d + n, (size_t)kept * sizeof *d);
}
#endif
