/* SPDX-License-Identifier: BSD-3-Clause
 * The engine of openvqe.c in integers, for processors without floating point.
 * The method is the same and explained there. Every target gives the same
 * samples: nothing here depends on how a compiler or a library rounds.
 *
 * Samples are Q21 (an input step is 64), spectra the unscaled sums of them;
 * powers and gains are num.h's. */
#if defined(__GNUC__) && !defined(__clang__)
/* GCC 13.3 for NEON turns the shift in pw() into one by zero when it puts r
 * and i in one vector. tests/fixed.c notices. */
#pragma GCC optimize("no-tree-slp-vectorize")
#endif
#include "openvqe.h"
#include "num.h"
#include "click.h"
#include "bands.h"
#include <string.h>

#define NMAX 256
#define HMAX 128
#define KMAX (HMAX + 1)
#define CMAX (NMAX / 2)
#define FK0 5
#define FK 40
#define OMAX (HMAX * 3)
#define LMAX (OMAX / 4)
#define TALK 5
#define CEIL 1868562            /* -1 dBFS */
#define BANDS 16
#define B0 3
#define EPS mk(4398, 0)         /* 1e-9 of full scale squared, Q42 */
#define WQ 25                   /* the filter's weights */
#define WTOP (1 << 28)
#define XS 3                    /* the filter's spectra are this much smaller */

typedef struct { int32_t r, i; } cpi;
typedef struct { int16_t r, i; } cps;
typedef struct { int64_t r, i; } cpl;

struct OpenVqe {
    OpenVqeConfig c;
    int h, k, parts, delays;
    int16_t win[NMAX], tw[NMAX], rot[CMAX + 2]; /* Q15 */
    num gn2, ge2;
    int32_t *far;
    int farat;
    int16_t *u;                 /* [delays][FK][2], Q14 */
    int32_t *s;                 /* the same, Q28 */
    int uat, delay, cand, votes;
    int32_t micw[NMAX], farw[NMAX];
    cps *X;                     /* [parts][KMAX], times 2^xs[part] */
    cpi *W;
    num *P;
    int8_t *xs;
    int xat, turn, tick;
    int32_t xprev[HMAX];
    num psi[KMAX];
    int32_t ebuf[NMAX], ybuf[NMAX], tail[HMAX];
    num See[KMAX], Syy[KMAX], Sdd[KMAX], leak[KMAX], res[KMAX];
    cpl Sdy[KMAX];
    num env[KMAX], usual[KMAX], follow[KMAX];
    struct { num mic, far; int32_t micmean, farmean, mm, ff, mf; } band[BANDS]; /* Q16, Q8 */
    int32_t open;               /* Q15 */
    int seen;
    num noise[KMAX], spp[KMAX], clean[KMAX], slow[KMAX], low[KMAX];
    int blocks, known, found, tried;
    int32_t hc[2][3];           /* Q28 */
    int64_t hs[2][2];
    int talk, heard;
    num early[TALK];
    int held;
    num level, gain, target, most;
    int32_t ahead[LMAX], cut;
    Click click;
    int m;
    Bands *b;
    int32_t top;                /* Q15 */
};

/* --- numbers --- */
INL int32_t mq(int32_t a, int32_t b, int q) { return (int32_t)(((int64_t)a * b + ((int64_t)1 << (q - 1))) >> q); }
INL int32_t clip32(int32_t x) { return x > WTOP ? WTOP : x < -WTOP ? -WTOP : x; }
INL int32_t clip(int64_t x, int32_t top) { return x > top ? top : x < -top ? -top : (int32_t)x; }

/* sine of t / 2^32 turns, Q30 */
static int32_t sine(uint32_t t) {
    const uint32_t q = t >> 30, f = t & 0x3fffffff;
    const uint32_t a = q & 1 ? 0x40000000 - f : f;     /* within a quarter */
    const int co = a > 0x20000000;
    /* radians, Q30: at most pi / 4 */
    const int64_t x = ((int64_t)(co ? 0x40000000 - a : a) * 1686629713) >> 30, z = (x * x) >> 30;
    int64_t y = 1 << 30;
    for (int n = co ? 12 : 13; n > 1; n -= 2) y = (1 << 30) - ((z * y) >> 30) / (n * (n - 1));
    if (!co) y = (x * y) >> 30;
    return (int32_t)(q & 2 ? -y : y);
}
static num db(int n) { /* 10^(n / 10) */
    num a = ONE;
    for (; n > 0; n--) a = mul(a, K(1.2589254));
    for (; n < 0; n++) a = mul(a, K(.79432823));
    return a;
}

/* --- FFT: fft.c's, real and imaginary parts together --- */
INL cpi turned(int32_t r, int32_t i, int16_t c, int16_t s) {
    return (cpi){(mw(r, c) - mw(i, s)) * 2, (mw(r, s) + mw(i, c)) * 2};
}
/* never -32768, which has no opposite in 16 bits */
INL int16_t q15(int32_t x) { x = (x + (1 << 14)) >> 15; return (int16_t)(x > 32767 ? 32767 : x < -32767 ? -32767 : x); }
/* down: divide by the length on the way */
static cpi *cfft(const OpenVqe *v, cpi *x, cpi *y, int down) {
    const int h = v->h;
    const int16_t *w = v->tw;
    int l = h / 4, m = 1;
    const int s = down ? 2 : 0, r = down ? 2 : 0;
    for (; l >= 1; l /= 4, m *= 4) {
        const int q = l * m;
        for (int j = 0; j < l; j++, w += 6) {
            const cpi *a = x + j * m;
            cpi *o = y + 4 * j * m;
            for (int k = 0; k < m; k++, a++, o++) {
                const cpi a0 = {(a[0].r + r) >> s, (a[0].i + r) >> s}, a1 = {(a[q].r + r) >> s, (a[q].i + r) >> s};
                const cpi a2 = {(a[2 * q].r + r) >> s, (a[2 * q].i + r) >> s}, a3 = {(a[3 * q].r + r) >> s, (a[3 * q].i + r) >> s};
                const int32_t ar = a0.r + a2.r, ai = a0.i + a2.i, br = a0.r - a2.r, bi = a0.i - a2.i;
                const int32_t cr = a1.r + a3.r, ci = a1.i + a3.i, dr = a1.i - a3.i, di = a3.r - a1.r;
                o[0] = (cpi){ar + cr, ai + ci};
                if (j) {
                    o[m] = turned(br + dr, bi + di, w[0], w[1]);
                    o[2 * m] = turned(ar - cr, ai - ci, w[2], w[3]);
                    o[3 * m] = turned(br - dr, bi - di, w[4], w[5]);
                } else { o[m] = (cpi){br + dr, bi + di}; o[2 * m] = (cpi){ar - cr, ai - ci}; o[3 * m] = (cpi){br - dr, bi - di}; }
            }
        }
        cpi *t = x; x = y; y = t;
    }
    if (m < h) { /* a factor of two is left */
        const int q = h / 2, d = down != 0;
        for (int k = 0; k < q; k++) {
            const cpi a = {(x[k].r + d) >> d, (x[k].i + d) >> d}, b = {(x[k + q].r + d) >> d, (x[k + q].i + d) >> d};
            y[k] = (cpi){a.r + b.r, a.i + b.i}; y[k + q] = (cpi){a.r - b.r, a.i - b.i};
        }
        x = y;
    }
    return x;
}
static void fwd(const OpenVqe *v, const int32_t *x, cpi *X) {
    const int h = v->h;
    cpi a[CMAX], b[CMAX];
    for (int i = 0; i < h; i++) a[i] = (cpi){x[2 * i], x[2 * i + 1]};
    const cpi *z = cfft(v, a, b, 0);
    for (int k = 1; k <= h / 2; k++) {
        const cpi p = z[k], q = z[h - k];
        const int32_t er = (p.r >> 1) + (q.r >> 1), ei = (p.i >> 1) - (q.i >> 1);
        const cpi t = turned((p.i >> 1) + (q.i >> 1), (q.r >> 1) - (p.r >> 1), v->rot[2 * k], v->rot[2 * k + 1]);
        X[h - k] = (cpi){er - t.r, t.i - ei};
        X[k] = (cpi){er + t.r, ei + t.i};
    }
    X[0] = (cpi){z[0].r + z[0].i, 0}; X[h] = (cpi){z[0].r - z[0].i, 0};
}
static void inv(const OpenVqe *v, const cpi *X, int32_t *x) { /* scaled: x == inv(fwd(x)) */
    const int h = v->h;
    cpi a[CMAX], b[CMAX];
    for (int k = 1; k <= h / 2; k++) {
        const cpi p = X[k], q = X[h - k];
        const int32_t er = (p.r >> 1) + (q.r >> 1), ei = (p.i >> 1) - (q.i >> 1), dr = (p.r >> 1) - (q.r >> 1), di = (p.i >> 1) + (q.i >> 1);
        const cpi o = turned(dr, di, v->rot[2 * k], (int16_t)-v->rot[2 * k + 1]);
        a[h - k] = (cpi){er + o.i, ei - o.r};
        a[k] = (cpi){er - o.i, -(ei + o.r)};
    }
    a[0] = (cpi){(X[0].r >> 1) + (X[h].r >> 1), (X[h].r >> 1) - (X[0].r >> 1)};
    const cpi *z = cfft(v, a, b, 1);
    for (int i = 0; i < h; i++) { x[2 * i] = z[i].r; x[2 * i + 1] = -z[i].i; }
}

/* --- set-up --- */
void openvqe_defaults(OpenVqeConfig *c, int rate) {
    *c = (OpenVqeConfig){.rate = rate, .aec = 1, .aec_tail_ms = 64, .aec_max_delay_ms = 600,
                         .aec_suppress_db = 40, .ns = 1, .ns_suppress_db = 20, .hpf_hz = 80, .agc_target_db = -20, .agc_max_db = 24};
}
static int parts_of(const OpenVqeConfig *c) { return c->aec ? (c->aec_tail_ms + 7) / 8 : 0; }
static int delays_of(const OpenVqeConfig *c) { return c->aec ? c->aec_max_delay_ms / 8 : 0; }
static size_t up(size_t n) { return (n + 15) & ~(size_t)15; }

size_t openvqe_size(const OpenVqeConfig *c) {
    if ((c->rate != 8000 && c->rate != 16000 && c->rate != 32000 && c->rate != 48000) || c->aec_tail_ms < 8 || c->aec_tail_ms > 512 ||
        c->aec_max_delay_ms < 0 || c->aec_max_delay_ms > 2000 ||
        (c->hpf_hz && (c->hpf_hz < 20 || c->hpf_hz > 500)) || (c->agc && (c->agc_target_db < -40 ||
        c->agc_target_db > -6 || c->agc_max_db < 0 || c->agc_max_db > 40))) return 0;
    const size_t p = (size_t)parts_of(c), d = (size_t)delays_of(c);
    return up(sizeof(OpenVqe)) + up((d + 2) * HMAX * 4) + up(d * FK * 4) + up(d * FK * 8) +
           up(p * KMAX * sizeof(cps)) + up(p * KMAX * sizeof(cpi)) + up(p * KMAX * sizeof(num)) + up(p) + (c->rate > 16000 ? up(sizeof(Bands)) : 0);
}

OpenVqe *openvqe_init(void *mem, const OpenVqeConfig *c) {
    const size_t n = openvqe_size(c);
    if (!n) return NULL;
    memset(mem, 0, n);
    OpenVqe *v = mem;
    char *m = (char *)mem + up(sizeof *v);
    v->c = *c;
    v->m = c->rate > 16000 ? c->rate / 16000 : 1;
    v->c.rate = c->rate / v->m;
    v->h = v->c.rate / 125; v->k = v->h + 1;
    v->parts = parts_of(c); v->delays = delays_of(c);
    const size_t p = (size_t)v->parts, d = (size_t)v->delays;
    v->far = (int32_t *)m; m += up((d + 2) * HMAX * 4);
    v->u = (int16_t *)m; m += up(d * FK * 4);
    v->s = (int32_t *)m; m += up(d * FK * 8);
    v->X = (cps *)m; m += up(p * KMAX * sizeof(cps));
    v->W = (cpi *)m; m += up(p * KMAX * sizeof(cpi));
    v->P = (num *)m; m += up(p * KMAX * sizeof(num));
    v->xs = (int8_t *)m; m += up(p);
    if (v->m > 1) { v->b = (Bands *)m; bands_init(v->b, v->m); }
    const uint32_t turn = (uint32_t)(((uint64_t)1 << 32) / (uint32_t)v->h), quarter = 1u << 30;
    int16_t *w = v->tw;
    for (int l = v->h / 4, q = 1; l >= 1; l /= 4, q *= 4)
        for (int j = 0; j < l; j++) for (uint32_t i = 1; i <= 3; i++) {
            const uint32_t a = i * (uint32_t)(j * q) * turn;
            *w++ = q15(sine(a + quarter)); *w++ = q15(-sine(a));
        }
    for (int i = 0; i <= v->h / 2; i++) { v->rot[2 * i] = q15(sine((uint32_t)i * (turn / 2) + quarter)); v->rot[2 * i + 1] = q15(-sine((uint32_t)i * (turn / 2))); }
    for (int i = 0; i < 2 * v->h; i++) v->win[i] = q15(sine((uint32_t)(2 * i + 1) * (turn / 8)));
    v->gn2 = db(c->ns ? -c->ns_suppress_db : 0);
    v->ge2 = db(-c->aec_suppress_db);
    v->found = !v->delays;
    for (int i = 0; i < v->parts * KMAX; i++) v->P[i] = ONE;
    for (int k = 0; k < v->k; k++) { v->leak[k] = ONE; v->spp[k] = K(.5); v->follow[k] = K(.001); }
    if (c->hpf_hz) for (int i = 0; i < 2; i++) {
        const uint32_t a = (uint32_t)(((uint64_t)c->hpf_hz << 32) / (uint32_t)v->c.rate);
        const int64_t one = 1 << 30, co = sine(a + quarter), al = ((int64_t)sine(a) * (i ? 410903207 : 992008094)) >> 30;
        const int64_t n0 = ((int64_t)1 << 60) / (one + al);
        v->hc[i][0] = (int32_t)(((one + co) / 2 * n0) >> 32); v->hc[i][1] = (int32_t)((co * n0) >> 31); v->hc[i][2] = (int32_t)(((al - one) * n0) >> 32);
    }
    for (int b = 0; b < BANDS; b++) v->band[b].mm = v->band[b].ff = 4 << 16;
    v->gain = ONE; v->cut = 1 << 30;
    v->target = mul(db(c->agc_target_db), mk(1, 36));
    v->most = sqr(db(c->agc_max_db));
    return v;
}
int openvqe_frame(const OpenVqe *v) { return v->h * v->m; }
int openvqe_delay_ms(const OpenVqe *v) { return v->found ? v->delay * 8 : -1; }

/* --- delay --- */
static void phases(const OpenVqe *v, const int32_t *buf, int16_t *o, int gate) {
    int32_t t[NMAX];
    cpi S[KMAX];
    uint64_t e = 0;
    for (int i = 0; i < 2 * v->h; i++) {
        t[i] = mw(mw(buf[i], v->win[i]), v->win[i]) * 4;
        const int32_t b = buf[i] >> 3;
        e += (uint64_t)((int64_t)b * b);
    }
    if (e < (uint64_t)gate * (uint64_t)v->h) { memset(o, 0, FK * 4); return; }
    fwd(v, t, S);
    for (int k = 0; k < FK; k++) {
        int32_t r = S[FK0 + k].r, i = S[FK0 + k].i;
        const uint32_t any = (uint32_t)(r < 0 ? -r : r) | (uint32_t)(i < 0 ? -i : i);
        if (!any) { o[2 * k] = o[2 * k + 1] = 0; continue; }
        const int z = __builtin_clz(any) - 17;
        if (z > 0) { r *= 1 << z; i *= 1 << z; } else { r >>= -z; i >>= -z; }
        const int32_t g = (1 << 29) / (int32_t)root((uint32_t)(r * r) + (uint32_t)(i * i)); /* Q29 / 2^14..2^15.5 */
        o[2 * k] = (int16_t)((r * (g >> 1)) >> 14); o[2 * k + 1] = (int16_t)((i * (g >> 1)) >> 14);
    }
}

static void move_filter(OpenVqe *v, int by) {
    const int M = v->parts;
    if (by >= M || -by >= M) {
        memset(v->W, 0, (size_t)(M * KMAX) * sizeof *v->W);
        if (!v->found) {
            for (int b = 0; b < BANDS; b++) { v->band[b].mm = v->band[b].ff = 4 << 16; v->band[b].mf = 0; }
            v->seen = 0;
        }
    } else if (by > 0) {
        memmove(v->W, v->W + by * KMAX, (size_t)((M - by) * KMAX) * sizeof *v->W);
        memset(v->W + (M - by) * KMAX, 0, (size_t)(by * KMAX) * sizeof *v->W);
    } else {
        memmove(v->W - by * KMAX, v->W, (size_t)((M + by) * KMAX) * sizeof *v->W);
        memset(v->W, 0, (size_t)(-by * KMAX) * sizeof *v->W);
    }
    for (int i = 0; i < M * KMAX; i++) v->P[i] = ONE;
}

static void slide(int32_t *buf, const int32_t *in, int h) {
    memmove(buf, buf + h, (size_t)h * 4); memcpy(buf + h, in, (size_t)h * 4);
}

static void find_delay(OpenVqe *v, const int32_t *d, const int32_t *x) {
    const int h = v->h, D = v->delays;
    slide(v->micw, d, h); slide(v->farw, x, h);
    int16_t m[2 * FK];
    v->uat = (v->uat + D - 1) % D;
    phases(v, v->farw, v->u + v->uat * 2 * FK, 68719);
    v->tick++;
    if (v->tick % (v->found ? 4 : 2)) return;
    phases(v, v->micw, m, 69);
    uint32_t best = 0;
    uint64_t sum = 0;
    int at = 0;
    for (int i = 0; i < D; i++) {
        const int16_t *u = v->u + ((v->uat + i) % D) * 2 * FK;
        int32_t *s = v->s + i * 2 * FK;
        const int hear = u[0] || u[1]; /* silent then: nothing to learn */
        uint32_t c = 0;
        for (int k = 0; k < 2 * FK; k += 2) {
            if (hear) {
                s[k] += (m[k] * u[k] + m[k + 1] * u[k + 1] - s[k]) >> 6;
                s[k + 1] += (m[k + 1] * u[k] - m[k] * u[k + 1] - s[k + 1]) >> 6;
            }
            const int32_t a = s[k] >> 15, b = s[k + 1] >> 15;
            c += (uint32_t)(a * a + b * b);
        }
        sum += c;
        if (c > best) { best = c; at = i; }
    }
    const int16_t *u = v->u + ((v->uat + at) % D) * 2 * FK;
    if ((!u[0] && !u[1]) || (!m[0] && !m[1])) return;
    if (best > 1u << 25 && (D < 16 || (uint64_t)best * (uint32_t)D > 3 * sum) && at == v->cand) v->votes++;
    else { v->votes = 0; v->cand = at; }
    const int want = at > 0 ? at - 1 : 0;
    if (v->votes >= (v->found ? 4 : 6)) {
        const int same = want >= v->delay && want <= v->delay + 2;
        if (!same || !v->found) {
            const int by = same ? 0 : want - v->delay;
            move_filter(v, by);
            v->delay += by;
        }
        v->found = 1;
        v->votes = 0;
    }
}

/* --- filter --- */
INL int32_t step(int32_t x, int s) { /* x * 2^-s within +-WTOP */
    if (s > 0) return s > 31 ? 0 : clip32(x >> s);
    return s < -28 ? (x > 0 ? WTOP : x < 0 ? -WTOP : 0) : clip((int64_t)x * (1 << -s), WTOP);
}
INL int bits(const cpi *x, int n) { /* how many the largest part takes, without the sign */
    uint32_t any = 0;
    for (int k = 0; k < n; k++) any |= (uint32_t)(x[k].r < 0 ? -x[k].r : x[k].r) | (uint32_t)(x[k].i < 0 ? -x[k].i : x[k].i);
    return any ? 32 - __builtin_clz(any) : 0;
}
static void cancel(OpenVqe *v, const int32_t *d, const int32_t *x, int32_t *e, int32_t *y) {
    const int h = v->h, N = v->k, M = v->parts;
    int32_t t[NMAX];
    cpi Y[KMAX], E[KMAX], acc[KMAX];
    num den[KMAX];
    int8_t es[KMAX];
    v->xat = (v->xat + M - 1) % M;
    memcpy(t, v->xprev, (size_t)h * 4); memcpy(t + h, x, (size_t)h * 4); memcpy(v->xprev, x, (size_t)h * 4);
    fwd(v, t, Y);
    cps *now = v->X + v->xat * KMAX;
    const int b = bits(Y, N), xs = b > 15 ? b - 15 : 0;
    for (int k = 0; k < N; k++) now[k] = (cps){(int16_t)(Y[k].r >> xs), (int16_t)(Y[k].i >> xs)};
    v->xs[v->xat] = (int8_t)xs;
    memset(acc, 0, sizeof acc); memset(den, 0, sizeof den);
    /* the sum keeps room for all partitions at the scale of the loudest */
    int top = 0, room = 1;
    for (int m = 0; m < M; m++) top = v->xs[m] > top ? v->xs[m] : top;
    while (1 << (room - 1) < M) room++;
    for (int m = 0; m < M; m++) {
        const int at = (v->xat + m) % M, down = top - v->xs[at] + room, e2 = 2 * (v->xs[at] - XS);
        const cps *X = v->X + at * KMAX;
        const cpi *W = v->W + m * KMAX;
        const num *P = v->P + m * KMAX;
        for (int k = 0; k < N; k++) {
            const int16_t r = X[k].r, i = X[k].i;
            const int32_t wr = W[k].r, wi = W[k].i;
            acc[k].r += (mw(wr, r) - mw(wi, i)) >> down;
            acc[k].i += (mw(wi, r) + mw(wr, i)) >> down;
            den[k] = add(den[k], mul(P[k], mk((uint32_t)(r * r) + (uint32_t)(i * i), e2)));
        }
    }
    const int back = top + room - (WQ - 16);
    for (int k = 0; k < N; k++) {
        if (back > 0) Y[k] = (cpi){clip((int64_t)acc[k].r * (1 << back), 1 << 29), clip((int64_t)acc[k].i * (1 << back), 1 << 29)};
        else Y[k] = (cpi){clip(acc[k].r >> -back, 1 << 29), clip(acc[k].i >> -back, 1 << 29)};
    }
    inv(v, Y, t);
    memcpy(y, t + h, (size_t)h * 4);
    for (int i = 0; i < h; i++) { y[i] = clip(y[i], 1 << 22); e[i] = clip((int64_t)d[i] - y[i], 1 << 22); }
    memset(t, 0, (size_t)h * 4); memcpy(t + h, e, (size_t)h * 4);
    fwd(v, t, E);
    for (int k = 0; k < N; k++) {
        const num q = pw(E[k].r >> XS, E[k].i >> XS);
        v->psi[k] = q > v->psi[k] ? mix(v->psi[k], q, K(.5)) : mix(v->psi[k], q, K(.1));
        den[k] = dvd(ONE, add(add(mul(K(.5), den[k]), v->psi[k]), mk(69, 0)));
        /* the error in 16 bits, the top one at 2^14 */
        const uint32_t any = (uint32_t)(E[k].r < 0 ? -E[k].r : E[k].r) | (uint32_t)(E[k].i < 0 ? -E[k].i : E[k].i);
        const int z = any ? __builtin_clz(any) - 17 : 0;
        es[k] = (int8_t)z;
        if (z >= 0) { E[k].r *= 1 << z; E[k].i *= 1 << z; } else { E[k].r >>= -z; E[k].i >>= -z; }
    }
    const num bottom = mk(43980, -42), half = K(.5); /* 1e-8 */
    for (int m = 0; m < M; m++) {
        const int at = (v->xat + m) % M, e2 = 2 * (v->xs[at] - XS), se = 2 * XS - 1 - WQ - 16 - v->xs[at] + BIAS;
        const cps *X = v->X + at * KMAX;
        cpi *W = v->W + m * KMAX;
        num *P = v->P + m * KMAX;
        for (int k = 0; k < N; k++) {
            const int16_t xr = X[k].r, xi = X[k].i;
            const num x2 = mk((uint32_t)(xr * xr) + (uint32_t)(xi * xi), e2);
            if (!x2) continue;
            const num g = mul(P[k], den[k]);
            /* the error times the gain first: 16 bits by 16 */
            const int32_t f = (int32_t)((g & 0xffff) >> 1), r = E[k].r * f, i = E[k].i * f;
            const int s = es[k] + se - (int)(g >> 16);
            W[k].r = clip32(W[k].r + step(mw(r, xr) + mw(i, xi), s));
            W[k].i = clip32(W[k].i + step(mw(i, xr) - mw(r, xi), s));
            P[k] = most(mul(P[k], sub(ONE, mul(half, mul(g, x2)))), bottom);
        }
    }
    /* one partition a block, in turn: keep it linear, and trust it less for
     * the time since its last turn */
    cpi *W = v->W + v->turn * KMAX;
    num *P = v->P + v->turn * KMAX;
    inv(v, W, t);
    memset(t + h, 0, (size_t)h * 4);
    fwd(v, t, W);
    const num a1 = mul(K(.008), mk((uint32_t)M, 0)), a2 = sub(ONE, a1);
    for (int k = 0; k < N; k++) {
        const int32_t r = W[k].r >> (WQ - 12), i = W[k].i >> (WQ - 12);
        P[k] = most(add(mul(a2, P[k]), mul(a1, mk((uint32_t)(r * r) + (uint32_t)(i * i), -24))), bottom);
    }
    v->turn = (v->turn + 1) % M;
}

/* --- gain --- */
static void window(OpenVqe *v, int32_t *buf, const int32_t *in, cpi *S) {
    int32_t t[NMAX];
    slide(buf, in, v->h);
    for (int i = 0; i < 2 * v->h; i++) t[i] = mw(buf[i], v->win[i]) * 2;
    fwd(v, t, S);
}
INL int64_t tenth(int64_t s, int64_t x) { return s + (((x - s) * 6554) >> 16); }
INL num pwl(int64_t r, int64_t i) {
    const uint64_t a = (uint64_t)(r < 0 ? -r : r), b = (uint64_t)(i < 0 ? -i : i), o = a | b;
    const int s = o >> 31 ? 33 - __builtin_clzll(o) : 0;
    const num p = pw((int32_t)(a >> s), (int32_t)(b >> s));
    return p ? p + ((uint32_t)(2 * s) << 16) : 0;
}

static void residual(OpenVqe *v, const cpi *D, const cpi *E, const cpi *Y) {
    num up = 0, den = 0, all = 0, py[KMAX], coh[KMAX];
    const int N = v->k;
    for (int k = 0; k < N; k++) { py[k] = pw(Y[k].r, Y[k].i); all = add(all, py[k]); }
    all = dvd(mul(all, K(.03)), mk((uint32_t)N, 0));
    for (int k = 0; k < N; k++) {
        py[k] = add(py[k], all);
        v->Syy[k] = mix(v->Syy[k], py[k], K(.1));
        v->Sdd[k] = mix(v->Sdd[k], pw(D[k].r, D[k].i), K(.1));
        v->See[k] = mix(v->See[k], pw(E[k].r, E[k].i), K(.1));
        v->Sdy[k].r = tenth(v->Sdy[k].r, ((int64_t)D[k].r * Y[k].r + (int64_t)D[k].i * Y[k].i) >> 12);
        v->Sdy[k].i = tenth(v->Sdy[k].i, ((int64_t)D[k].i * Y[k].r - (int64_t)D[k].r * Y[k].i) >> 12);
        coh[k] = mul(pwl(v->Sdy[k].r, v->Sdy[k].i), mk(1, 24));
        coh[k] = dvd(coh[k], add(v->Sdd[k], EPS));
        up = add(up, coh[k]); den = add(den, v->Syy[k]);
    }
    const num broad = dvd(up, add(den, EPS)), b2 = mul(broad, broad);
    const num early = v->seen < 125 ? mul(K(20.), b2) : 0, over = add(add(ONE, early), mul(K(10.), mul(b2, b2)));
    for (int k = 0; k < N; k++) {
        const num yy = add(v->Syy[k], EPS), c = dvd(coh[k], yy), r = dvd(add(v->See[k], EPS), yy);
        v->leak[k] = mix(v->leak[k], least(r, K(4.)), least(mul(mul(K(.1), b2), mul(c, c)), ONE));
        v->res[k] = most(mul(over, mul(v->leak[k], py[k])), mul(K(.6), v->res[k]));
    }
}

INL int32_t lg(num a) { /* log2 in Q8, good to .09: 0 is as quiet as it gets */
    return a ? (((int32_t)(a >> 16) - BIAS + 15) * 256) + (int32_t)((a & 0x7fff) >> 7) : 0;
}
static void unfound(OpenVqe *v, const cpi *D, const cpi *E) {
    const int bands = v->k < B0 + 4 * BANDS ? (v->k - B0) / 4 : BANDS; /* 15 at 8 kHz */
    const cps *X = v->X + v->xat * KMAX;
    const int xs = v->xs[v->xat];
    const num quiet = mk(43980440, 0), tiny = mk(4398, 10); /* 1e-5 and 1e-6 of full scale */
    num now = 0, usual = 0, left = 0, may = EPS, hiss = EPS;
    for (int k = B0; k < B0 + 4 * bands; k++) {
        now = add(now, v->env[k]); usual = add(usual, v->usual[k]);
        left = add(left, pw(E[k].r, E[k].i)); may = add(may, mul(v->follow[k], v->env[k])); hiss = add(hiss, v->noise[k]);
    }
    const int hear = now > mul(K(.01), usual) && now > quiet;
    v->seen += hear && v->seen < 255;
    v->tried += hear && !v->found;
    const int slow = 31 - __builtin_clz((uint32_t)v->seen + 1);
    if (hear) for (int b = 0; b < bands; b++) {
        num m = 0, f = 0;
        for (int k = B0 + 4 * b; k < B0 + 4 * b + 4; k++) { m = add(m, pw(D[k].r, D[k].i)); f = add(f, v->env[k]); }
        v->band[b].mic = mix(v->band[b].mic, m, K(.3)); v->band[b].far = mix(v->band[b].far, f, K(.3));
        int32_t a = lg(add(v->band[b].mic, tiny)), c = lg(add(v->band[b].far, tiny));
        /* means in Q16 */
        v->band[b].micmean += (a * 256 - v->band[b].micmean) >> slow; v->band[b].farmean += (c * 256 - v->band[b].farmean) >> slow;
        a -= v->band[b].micmean >> 8; c -= v->band[b].farmean >> 8;
        v->band[b].mm += (a * a - v->band[b].mm) >> 7;
        v->band[b].ff += (c * c - v->band[b].ff) >> 7;
        v->band[b].mf += (a * c - v->band[b].mf) >> 7;
    }
    const num lim = mul(K(8.), may);
    const int32_t wide = left >= mul(K(2.), lim) ? 0 : left <= lim ? 32768 : 65536 - fix(dvd(left, lim), 15);
    v->open = wide < v->open + 3277 ? wide : v->open + 3277;
    int64_t mm = 1, ff = 1, mf = 0;
    const int talk = !wide && left > mul(K(4.), hiss);
    for (int b = 0; b < bands; b++) {
        if (talk) v->band[b].mf -= v->band[b].mf >> 6;
        mm += v->band[b].mm; ff += v->band[b].ff; mf += v->band[b].mf;
    }
    num push = 0;
    if (mf > 0 && mm > 0 && ff > 0) {
        const num alike = dvd(mk64((uint64_t)mf, 0), sqr(mul(mk64((uint64_t)mm, 0), mk64((uint64_t)ff, 0))));
        push = mul(mul(K(300.), mk((uint32_t)v->open, -15)), least(mul(K(20.), sub(alike, K(.7))), ONE));
    }
    const num up = K(1.021), down = K(.991), least_part = mk(1100, -30);
    for (int k = 0; k < v->k; k++) {
        const num e = most(add(mk((uint32_t)(X[k].r * X[k].r) + (uint32_t)(X[k].i * X[k].i), 2 * xs), EPS), mul(K(.85), v->env[k]));
        const num part = mul(v->follow[k], e);
        v->env[k] = e;
        v->usual[k] = mix(v->usual[k], e, K(.01));
        if (e > mul(K(.1), v->usual[k]) && e > tiny) v->follow[k] = most(mul(v->follow[k], v->See[k] > part ? up : down), least_part);
        if (push) v->res[k] = most(v->res[k], mul(push, part));
    }
}

INL num fall(num x) { /* exp(-x), x < 80 */
    const uint32_t t = (uint32_t)fix(mul(x, K(1.44269504)), 16), f = 65536 - (t & 0xffff);
    /* 2^f, f in (0, 1], Q15 */
    uint32_t y = 62;
    y = 295 + ((y * f) >> 16); y = 1829 + ((y * f) >> 16); y = 7869 + ((y * f) >> 16); y = 22713 + ((y * f) >> 16); y = 32768 + ((y * f) >> 16);
    return mk(y, -16 - (int)(t >> 16));
}

static void learn_noise(OpenVqe *v, const num *p, const num *r, int echo) {
    const int N = v->k;
    num *noise = v->noise, *spp = v->spp;
    v->blocks += v->blocks < 1000;
    const int learnt = echo && !v->known;
    const num part = dvd(ONE, mk((uint32_t)v->blocks, 0));
    v->known |= echo && v->blocks >= 16;
    if (v->c.aec && (!v->known || learnt)) for (int k = 0; k < N; k++) {
        v->slow[k] = mix(v->slow[k], p[k], v->blocks < 4 ? part : K(.2));
        if (v->blocks == 4 || (v->blocks > 4 && v->slow[k] < v->low[k])) v->low[k] = v->slow[k];
        const num quiet = mul(K(3.), v->low[k]);
        if (v->known && quiet < noise[k]) noise[k] = quiet;
    }
    if (v->blocks < 16) {
        for (int k = 0; k < N; k++) noise[k] = mix(noise[k], p[k], part);
    } else for (int k = 0; k < N; k++) {
        if (r[k] >= mul(K(.5), noise[k])) continue; /* the echo covers the noise */
        const num z = least(mul(dvd(p[k], add(noise[k], EPS)), K(10. / 11)), K(50.));
        const num pr = dvd(ONE, add(ONE, mul(K(11.), fall(z))));
        spp[k] = mix(spp[k], pr, K(.1));
        const num q = least(spp[k], pr) > K(.99) ? K(.99) : pr;
        noise[k] = mix(noise[k], p[k], mul(K(.2), sub(ONE, q)));
    }
}

static void suppress(OpenVqe *v, cpi *E, int echo) {
    const int N = v->k;
    num p[KMAX], none[KMAX] = {0};
    const num *r = echo ? v->res : none, *noise = v->noise, low = v->c.ns || echo ? 0 : ONE;
    for (int k = 0; k < N; k++) p[k] = add(pw(E[k].r, E[k].i), EPS);
    learn_noise(v, p, r, echo && v->found);
    if (v->c.agc) {
        num a = 0, b = EPS;
        for (int k = 5; k < 55; k++) { a = add(a, p[k]); b = add(b, add(noise[k], r[k])); }
        v->talk = v->blocks < 16 || a <= mul(K(4.), b) ? 0 : v->talk < TALK ? v->talk + 1 : TALK;
    }
    v->top = 32768;
    if (low) return; /* nothing to do */
    int32_t top = 0;
    for (int k = 0; k < N; k++) {
        const num n = v->c.ns ? noise[k] : 0, w = dvd(ONE, add(add(n, r[k]), EPS)), post = mul(p[k], w);
        const num xi = add(mul(K(.96), mul(v->clean[k], w)), mul(K(.04), sub(post, ONE))), g = dvd(xi, add(ONE, xi));
        num kept = mul(g, g);
        if (n) {
            const num nu = least(mul(g, post), K(50.));
            const num c = add(ONE, mul(nu, add(K(.80552895), mul(nu, add(K(.226141), mul(nu, K(.26510366)))))));
            kept = add(kept, mul(g, dvd(mul(K(.5614595), mul(n, w)), mul(post, c))));
        }
        const num g2 = least(kept, ONE);
        v->clean[k] = mul(g2, p[k]);
        const num fl = dvd(add(mul(v->gn2, noise[k]), mul(v->ge2, r[k])), add(add(noise[k], r[k]), EPS));
        const int32_t q = fix(sqr(least(most(g2, fl), ONE)), 15);
        const int16_t gg = (int16_t)(q > 32767 ? 32767 : q);
        E[k].r = mw(E[k].r, gg) * 2; E[k].i = mw(E[k].i, gg) * 2;
        if (k >= 64 && k < 112) top += gg;
    }
    v->top = top / 48;
}

/* --- level --- */
static void highpass(OpenVqe *v, int32_t *d) {
    for (int i = 0; i < 2; i++) {
        const int64_t b = v->hc[i][0], a1 = v->hc[i][1], a2 = v->hc[i][2];
        int64_t s = v->hs[i][0], t = v->hs[i][1];
        for (int n = 0; n < v->h; n++) { /* 6 more bits inside: the poles are close to 1 */
            const int64_t bx = b * d[n] * 64, y = (bx + s + (1 << 27)) >> 28;
            s = t - 2 * bx + a1 * y;
            t = bx + a2 * y;
            d[n] = (int32_t)((y + 32) >> 6);
        }
        v->hs[i][0] = s; v->hs[i][1] = t;
    }
}

static void level(OpenVqe *v, int32_t *o) {
    const int h = v->h * v->m, L = h / 4, talk = v->talk == TALK;
    int32_t a[OMAX + LMAX], need[OMAX + LMAX];
    memcpy(a, v->ahead, (size_t)L * sizeof *a);
    uint64_t sum = 0;
    for (int i = 0; i < h; i++) { const int64_t x = o[i] >> 3; sum += (uint64_t)(x * x); }
    const num e = mk64(sum / (uint32_t)h, 0);
    if (!v->talk) v->held = 0;
    else if (e > mk(687, 0)) v->early[v->held++] = e;
    if (talk) {
        for (int i = 0; i < v->held; i++) {
            v->level = v->heard ? mix(v->level, v->early[i], K(.01)) : v->early[i];
            v->heard += v->heard < 1000;
        }
        v->held = 0;
    }
    const num was = v->gain, down = mul(was, K(.9727)), rise = mul(was, K(1.0093));
    const num want = v->heard < 6 ? was : least(sqr(dvd(v->target, add(v->level, mk(69, 0)))), v->most);
    v->gain = want < was ? most(want, down) : !talk ? was : least(want, rise);
    int64_t g = (int64_t)fix(was, 20) << 8;
    const int64_t step = (((int64_t)fix(v->gain, 20) << 8) - g) / h;
    for (int i = 0; i < h; i++) { g += step; a[L + i] = clip(((int64_t)o[i] * (int32_t)(g >> 8)) >> 20, 1 << 30); }
    int32_t f = 1 << 30;
    for (int i = L + h - 1; i >= 0; i--) {
        const int32_t x = a[i] < 0 ? -a[i] : a[i], fit = x > CEIL ? (int32_t)((((uint32_t)CEIL << 11) / (uint32_t)(x >> 5)) << 14) : 1 << 30;
        f = f > (1 << 30) - (1 << 30) / L ? 1 << 30 : f + (1 << 30) / L;
        need[i] = f = fit < f ? fit : f;
    }
    f = v->cut;
    const int back = v->c.rate * v->m * 6 / 100;
    for (int i = 0; i < h; i++) {
        f += ((1 << 30) - f) / back;
        f = need[i] < f ? need[i] : f;
        o[i] = mq(a[i], f, 30);
    }
    v->cut = f;
    memcpy(v->ahead, a + h, (size_t)L * sizeof *a);
}

void openvqe_process(OpenVqe *v, const int16_t *near, const int16_t *far, int16_t *out) {
    const int h = v->h, L = v->delays + 2;
    int32_t d[HMAX], e[HMAX], y[HMAX] = {0}, x[HMAX], t[NMAX];
    cpi E[KMAX], D[KMAX], Y[KMAX];
    int32_t high[OMAX], full[OMAX], *o = e;
    int16_t mic[OMAX], wait[OMAX], low[HMAX], farlow[HMAX];
    if (v->c.ns) { /* at the full rate: a filter smears a click */
        click(&v->click, near, high, h * v->m, v->c.rate * v->m);
        for (int i = 0; i < h * v->m; i++) mic[i] = (int16_t)high[i];
        near = mic;
        if (v->c.aec) { click_far(&v->click, far, wait, h * v->m, v->c.rate * v->m); far = wait; }
    }
    if (v->m > 1) {
        bands_split(v->b, near, far, low, v->c.aec ? farlow : NULL, high);
        near = low; far = farlow;
    }
    for (int i = 0; i < h; i++) d[i] = near[i] * 64;
    if (v->c.hpf_hz) highpass(v, d);
    int echo = 0;
    if (v->c.aec) {
        for (int i = 0; i < h; i++) x[i] = far ? far[i] * 64 : 0;
        v->farat = (v->farat + 1) % L;
        memcpy(v->far + v->farat * HMAX, x, (size_t)h * 4);
        if (v->delays) find_delay(v, d, x);
        echo = v->found || v->tried < 125;
        if (echo) cancel(v, d, v->far + ((v->farat + L - v->delay) % L) * HMAX, e, y);
    }
    if (!echo) memcpy(e, d, (size_t)h * 4);
    window(v, v->ebuf, e, E);
    if (v->c.aec) {
        window(v, v->ybuf, y, Y);
        for (int k = 0; k < v->k; k++) D[k] = (cpi){E[k].r + Y[k].r, E[k].i + Y[k].i};
        if (echo) { residual(v, D, E, Y); unfound(v, D, E); }
    }
    int32_t less = 32768; /* what the filter took off below 8 kHz has to go above, too */
    if (v->m > 1 && echo) {
        num a = EPS, b = EPS;
        for (int k = 64; k < 112; k++) { a = add(a, pw(E[k].r, E[k].i)); b = add(b, pw(D[k].r, D[k].i)); }
        if (a < b) less = fix(sqr(dvd(a, b)), 15);
    }
    suppress(v, E, echo);
    inv(v, E, t);
    for (int i = 0; i < h; i++) {
        e[i] = v->tail[i] + mw(t[i], v->win[i]) * 2;
        v->tail[i] = mw(t[h + i], v->win[h + i]) * 2;
    }
    if (v->m > 1) { bands_join(v->b, e, high, (v->top * (less >> 1)) >> 14, full); o = full; }
    if (v->c.agc) level(v, o);
    for (int i = 0; i < h * v->m; i++) {
        const int32_t s = (o[i] + 32) >> 6;
        out[i] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
    }
}
