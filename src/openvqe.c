/* SPDX-License-Identifier: BSD-3-Clause
 *
 * Every block of 8 ms:
 *   delay   phase-only cross-spectra of the microphone against past speaker
 *           blocks (Knapp & Carter 1976) find the bulk delay
 *   filter  a partitioned frequency-domain Kalman filter (Enzner & Vary 2006)
 *           subtracts the echo; it needs no double-talk detector
 *   gain    one spectral gain takes off steady noise (Gerkmann & Hendriks
 *           2012) and the echo the filter leaves, or cannot find. Its prior SNR is decision-
 *           directed (Ephraim & Malah 1984); noise gets their log-spectral
 *           gain (1985), echo a Wiener gain
 * with, before them, click.h taking out clicks that come back and a Butterworth
 * high-pass, and after them a slow gain that
 * learns the talker's level from speech alone, which is sound that lasts 40 ms,
 * and a limiter that sees peaks 2 ms ahead. Over 16 kHz all but the limiter and
 * the slow gain work on what is below 8 kHz, and bands.h brings the rest along. */
#include "openvqe.h"
#include "fft.h"
#include <math.h>
#include <string.h>

#define HMAX (OVQ_NMAX / 2)
#define KMAX (HMAX + 1)
#define FK0 4  /* bins the delay finder looks at: 250 to 2200 Hz */
#define FK 32
#define EPS 1e-9f
#define BANDS 16 /* of 4 bins, from B0: 190 to 4200 Hz */
#define B0 3
#define OMAX (HMAX * 3)  /* a block at 48 kHz */
#define LMAX (OMAX / 4) /* what the limiter looks ahead */
#define TALK 5          /* blocks: what is over sooner is no speech */
#define CEIL .891f       /* its ceiling, -1 dBFS */
#ifdef OVQ_TUNE /* experiments only */
#include <stdlib.h>
#define T(name, def) (getenv(name) ? (float)atof(getenv(name)) : (def))
#else
#define T(name, def) (def)
#endif
#include "click.h"
#include "bands.h"

struct OpenVqe {
    OpenVqeConfig c;
    Fft fft;
    int h, k;                  /* block, bins */
    int parts, delays;         /* filter partitions; delays searched, in blocks */
    float win[OVQ_NMAX];
    float gn2, ge2;
    /* speaker history, in blocks */
    float *far;                /* (delays + 2) blocks */
    int farat;
    /* delay finder */
    cpx *u, *s;                /* [delays][FK] */
    int uat, delay, cand, votes, tick;
    float micw[OVQ_NMAX], farw[OVQ_NMAX];
    /* Kalman filter */
    cpx *X, *W;                /* [parts][KMAX] */
    float *P;
    int xat, turn;
    float xprev[HMAX], psi[KMAX], xpow[KMAX];
    /* suppressor */
    float ebuf[OVQ_NMAX], ybuf[OVQ_NMAX], tail[HMAX];
    float See[KMAX], Syy[KMAX], Sdd[KMAX], leak[KMAX], res[KMAX];
    cpx Sdy[KMAX];
    /* the speaker's power, what part of it is left, and how sure that is echo */
    float env[KMAX], usual[KMAX], follow[KMAX];
    struct { float mic, far, micmean, farmean, mm, ff, mf; } band[BANDS];
    float open;
    int seen;                  /* blocks the bands have heard, to 255 */
    float noise[KMAX], spp[KMAX], clean[KMAX];
    float slow[KMAX], low[KMAX]; /* the least there was before the echo is known */
    int blocks, known;
    int found, tried;          /* the delay is the search's, not a guess; blocks spent on the guess */
    /* level */
    float hc[2][3], hs[2][2];   /* high-pass: two biquads */
    int talk, heard;            /* blocks the sound has lasted; how many were speech */
    float early[TALK];          /* the power of blocks that may turn out to be speech */
    int held;                   /* how many */
    float level, gain, target, most;
    float ahead[LMAX], cut;
    Click click;
    int m;                      /* the caller's rate over the engine's */
    Bands *b;                   /* if that is not 1 */
    float top;                  /* the gain at 4 to 7 kHz */
};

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
    return up(sizeof(OpenVqe)) + up((d + 2) * HMAX * sizeof(float)) + 2 * up(d * FK * sizeof(cpx)) +
           2 * up(p * KMAX * sizeof(cpx)) + up(p * KMAX * sizeof(float)) + (c->rate > 16000 ? up(sizeof(Bands)) : 0);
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
    v->far = (float *)m; m += up((d + 2) * HMAX * sizeof(float));
    v->u = (cpx *)m; m += up(d * FK * sizeof(cpx));
    v->s = (cpx *)m; m += up(d * FK * sizeof(cpx));
    v->X = (cpx *)m; m += up(p * KMAX * sizeof(cpx));
    v->W = (cpx *)m; m += up(p * KMAX * sizeof(cpx));
    v->P = (float *)m; m += up(p * KMAX * sizeof(float));
    if (v->m > 1) { v->b = (Bands *)m; bands_init(v->b, v->m); }
    fft_init(&v->fft, 2 * v->h);
    for (int i = 0; i < 2 * v->h; i++) v->win[i] = sinf(3.14159265f * ((float)i + .5f) / (float)(2 * v->h));
    v->gn2 = powf(10.f, -(float)(c->ns ? c->ns_suppress_db : 0) / 10.f);
    v->ge2 = powf(10.f, -(float)c->aec_suppress_db / 10.f);
    v->found = !v->delays;     /* until then the echo is taken to be a short one */
    for (int i = 0; i < v->parts * KMAX; i++) v->P[i] = 1.f;
    for (int k = 0; k < v->k; k++) { v->leak[k] = 1.f; v->follow[k] = 1e-3f; v->spp[k] = .5f; v->clean[k] = 0; }
    if (c->hpf_hz) for (int i = 0; i < 2; i++) { /* the two halves of an order 4 Butterworth */
        const double w = 6.283185307179586 * c->hpf_hz / v->c.rate, a = sin(w) * (i ? .3826834323650898 : .9238795325112867), n0 = 1 / (1 + a);
        v->hc[i][0] = (float)((1 + cos(w)) / 2 * n0); v->hc[i][1] = (float)(2 * cos(w) * n0); v->hc[i][2] = (float)((a - 1) * n0);
    }
    /* a likeness is chance until there is more to it than this */
    for (int b = 0; b < BANDS; b++) v->band[b].mm = v->band[b].ff = 4.f;
    v->gain = v->cut = 1.f;
    v->target = powf(10.f, (float)c->agc_target_db / 10.f);
    v->most = powf(10.f, (float)c->agc_max_db / 20.f);
    return v;
}

int openvqe_frame(const OpenVqe *v) { return v->h * v->m; }
int openvqe_delay_ms(const OpenVqe *v) { return v->found ? v->delay * 8 : -1; }

static float pw(cpx a) { return a.r * a.r + a.i * a.i; }

/* --- delay --- */
static void phases(const OpenVqe *v, const float *buf, cpx *o, float gate) {
    float t[OVQ_NMAX], e = 0;
    cpx S[KMAX];
    for (int i = 0; i < 2 * v->h; i++) { t[i] = buf[i] * v->win[i] * v->win[i]; e += buf[i] * buf[i]; }
    if (e < gate * (float)v->h) { memset(o, 0, FK * sizeof *o); return; }
    fft_fwd(&v->fft, t, S);
    for (int k = 0; k < FK; k++) {
        const cpx a = S[FK0 + k];
        const float g = 1.f / sqrtf(pw(a) + EPS);
        o[k].r = a.r * g; o[k].i = a.i * g;
    }
}

static void move_filter(OpenVqe *v, int by) {
    /* the speaker signal now arrives `by` blocks later, so the path is shorter */
    const int M = v->parts;
    if (by >= M || -by >= M) {
        memset(v->W, 0, (size_t)(M * KMAX) * sizeof *v->W);
        if (!v->found) { /* nor does the likeness hold, heard at a wrong delay */
            for (int b = 0; b < BANDS; b++) { v->band[b].mm = v->band[b].ff = 4.f; v->band[b].mf = 0; }
            v->seen = 0;
        }
    } else if (by > 0) {
        memmove(v->W, v->W + by * KMAX, (size_t)((M - by) * KMAX) * sizeof *v->W);
        memset(v->W + (M - by) * KMAX, 0, (size_t)(by * KMAX) * sizeof *v->W);
    } else {
        memmove(v->W - by * KMAX, v->W, (size_t)((M + by) * KMAX) * sizeof *v->W);
        memset(v->W, 0, (size_t)(-by * KMAX) * sizeof *v->W);
    }
    for (int i = 0; i < M * KMAX; i++) v->P[i] = 1.f;
}

static void find_delay(OpenVqe *v, const float *d, const float *x) {
    const int h = v->h, D = v->delays;
    memmove(v->micw, v->micw + h, (size_t)h * sizeof(float)); memcpy(v->micw + h, d, (size_t)h * sizeof(float));
    memmove(v->farw, v->farw + h, (size_t)h * sizeof(float)); memcpy(v->farw + h, x, (size_t)h * sizeof(float));
    cpx m[FK];
    v->uat = (v->uat + D - 1) % D;
    phases(v, v->farw, v->u + v->uat * FK, 1e-6f);
    /* a path that is known needs a look less often */
    v->tick++;
    if (v->tick % (v->found ? 4 : 2)) return;
    phases(v, v->micw, m, 1e-9f);
    float best = 0, sum = 0;
    int at = 0;
    const float a = 1.f / 64;
    for (int i = 0; i < D; i++) {
        const cpx *u = v->u + ((v->uat + i) % D) * FK;
        cpx *s = v->s + i * FK;
        float c = 0;
        if (u[0].r == 0 && u[0].i == 0) { /* silent then: nothing to learn */
            for (int k = 0; k < FK; k++) c += pw(s[k]);
        } else for (int k = 0; k < FK; k++) {
            s[k].r += a * (m[k].r * u[k].r + m[k].i * u[k].i - s[k].r);
            s[k].i += a * (m[k].i * u[k].r - m[k].r * u[k].i - s[k].i);
            c += pw(s[k]);
        }
        sum += c;
        if (c > best) { best = c; at = i; }
    }
    /* only blocks in which both sides were heard may vote */
    const cpx *u = v->u + ((v->uat + at) % D) * FK;
    if ((u[0].r == 0 && u[0].i == 0) || (m[0].r == 0 && m[0].i == 0)) return;
    /* unrelated signals leave about FK * a / 2 = 0.25. A tone fits every
     * delay; in a short search the true one does not stand out from its
     * neighbours either, and any of them is near enough */
    if (best > .5f && (D < 16 || best > 3.f * sum / (float)D) && at == v->cand) v->votes++;
    else { v->votes = 0; v->cand = at; }
    /* leave a block of the path ahead of the peak */
    const int want = at > 0 ? at - 1 : 0;
    if (v->votes >= (v->found ? 4 : 6)) {
        const int same = want >= v->delay && want <= v->delay + 2;
        if (!same || !v->found) { /* the first time also to learn as fast as at the start */
            const int by = same ? 0 : want - v->delay;
            move_filter(v, by);
            v->delay += by;
        }
        v->found = 1;
        v->votes = 0;
    }
}

/* --- filter --- */
static void cancel(OpenVqe *v, const float *d, const float *x, float *e, float *y) {
    const int h = v->h, K = v->k, M = v->parts;
    float t[OVQ_NMAX];
    cpx Y[KMAX], E[KMAX];
    float den[KMAX];
    v->xat = (v->xat + M - 1) % M;
    memcpy(t, v->xprev, (size_t)h * sizeof(float)); memcpy(t + h, x, (size_t)h * sizeof(float));
    memcpy(v->xprev, x, (size_t)h * sizeof(float));
    fft_fwd(&v->fft, t, v->X + v->xat * KMAX);
    memset(Y, 0, sizeof Y); memset(den, 0, sizeof den);
    for (int m = 0; m < M; m++) {
        const cpx *restrict X = v->X + ((v->xat + m) % M) * KMAX, *restrict W = v->W + m * KMAX;
        const float *restrict P = v->P + m * KMAX;
        for (int k = 0; k < K; k++) {
            Y[k].r += X[k].r * W[k].r - X[k].i * W[k].i;
            Y[k].i += X[k].r * W[k].i + X[k].i * W[k].r;
            den[k] += P[k] * (X[k].r * X[k].r + X[k].i * X[k].i);
        }
    }
    fft_inv(&v->fft, Y, t);
    memcpy(y, t + h, (size_t)h * sizeof(float));
    for (int i = 0; i < h; i++) e[i] = d[i] - y[i];
    memset(t, 0, (size_t)h * sizeof(float)); memcpy(t + h, e, (size_t)h * sizeof(float));
    fft_fwd(&v->fft, t, E);
    for (int k = 0; k < K; k++) {
        const float q = pw(E[k]);
        v->psi[k] += (q > v->psi[k] ? T("PUP", .5f) : T("PDN", .1f)) * (q - v->psi[k]);
        den[k] = 1.f / (.5f * den[k] + v->psi[k] + EPS);
    }
    const float A2 = 1.f - T("FORGET", 8e-3f);
    for (int m = 0; m < M; m++) {
        const cpx *restrict X = v->X + ((v->xat + m) % M) * KMAX;
        cpx *restrict W = v->W + m * KMAX;
        float *restrict P = v->P + m * KMAX;
        for (int k = 0; k < K; k++) {
            const float g = P[k] * den[k], gx = g * (X[k].r * X[k].r + X[k].i * X[k].i);
            W[k].r += g * (X[k].r * E[k].r + X[k].i * E[k].i);
            W[k].i += g * (X[k].r * E[k].i - X[k].i * E[k].r);
            const float p = A2 * (1.f - .5f * gx) * P[k] + (1.f - A2) * (W[k].r * W[k].r + W[k].i * W[k].i);
            P[k] = p > 1e-8f ? p : 1e-8f;
        }
    }
    /* keep the partitions linear: one of them a block, in turn */
    cpx *W = v->W + v->turn * KMAX;
    fft_inv(&v->fft, W, t);
    memset(t + h, 0, (size_t)h * sizeof(float));
    fft_fwd(&v->fft, t, W);
    v->turn = (v->turn + 1) % M;
}

/* --- gain --- */
static void window(OpenVqe *v, float *buf, const float *in, cpx *S) {
    const int h = v->h;
    float t[OVQ_NMAX];
    memmove(buf, buf + h, (size_t)h * sizeof(float)); memcpy(buf + h, in, (size_t)h * sizeof(float));
    for (int i = 0; i < 2 * h; i++) t[i] = buf[i] * v->win[i];
    fft_fwd(&v->fft, t, S);
}

static void residual(OpenVqe *v, const cpx *D, const cpx *E, const cpx *Y) {
    /* How much of the echo the filter found is still there. Learnt where the
     * microphone holds mostly echo: there it looks like the filter's estimate.
     * A clipping speaker or microphone spreads echo to where the estimate has
     * none, so each bin also answers for a share of the whole estimate. */
    float num = 0, den = 0, all = 0, py[KMAX];
    const float a = .1f, share = T("SHARE", .03f), cap = T("CAP", 4.f), rise = T("RISE", 0.f);
    for (int k = 0; k < v->k; k++) { py[k] = pw(Y[k]); all += py[k]; }
    all *= share / (float)v->k;
    for (int k = 0; k < v->k; k++) {
        py[k] += all;
        v->Syy[k] += a * (py[k] - v->Syy[k]);
        v->Sdd[k] += a * (pw(D[k]) - v->Sdd[k]);
        v->See[k] += a * (pw(E[k]) - v->See[k]);
        v->Sdy[k].r += a * (D[k].r * Y[k].r + D[k].i * Y[k].i - v->Sdy[k].r);
        v->Sdy[k].i += a * (D[k].i * Y[k].r - D[k].r * Y[k].i - v->Sdy[k].i);
        num += pw(v->Sdy[k]) / (v->Sdd[k] + EPS); den += v->Syy[k];
    }
    const float broad = num / (den + EPS), b2 = broad * broad;
    /* The surer it is that only echo is there, the harder it is pushed down. In
     * the first second the filter has found little of it, so there less will do. */
    const float early = v->seen < 125 ? T("EARLY", 20.f) * b2 : 0.f;
    const float over = T("BASE", 1.f) + early + T("OVER", 10.f) * b2 * b2, decay = T("DECAY", .6f);
    for (int k = 0; k < v->k; k++) {
        const float c = pw(v->Sdy[k]) / (v->Sdd[k] * v->Syy[k] + EPS);
        const float r = (v->See[k] + EPS) / (v->Syy[k] + EPS);
        const float w = T("LEAKW", .1f) * b2 * c * c + rise * b2 + (r < v->leak[k] ? T("FALL", 0.f) : 0.f);
        v->leak[k] += w * ((r > cap ? cap : r) - v->leak[k]);
        const float now = over * v->leak[k] * py[k], old = decay * v->res[k];
        v->res[k] = now > old ? now : old;
    }
}

/* A small, overdriven or moving speaker makes echo that no linear filter finds.
 * It still rises and falls with the speaker, and a talker does not. So the
 * part of the speaker's power that is left is followed bin by bin, and where
 * the microphone's bands move as the speaker's do, what is left is taken for
 * echo and pushed down hard. */
static void unfound(OpenVqe *v, const cpx *D, const cpx *E) {
    const int bands = v->k < B0 + 4 * BANDS ? (v->k - B0) / 4 : BANDS; /* 15 at 8 kHz */
    const cpx *X = v->X + v->xat * KMAX;
    float now = 0, usual = 0, left = 0, may = EPS, hiss = EPS;
    for (int k = B0; k < B0 + 4 * bands; k++) {
        now += v->env[k]; usual += v->usual[k];
        left += pw(E[k]); may += v->follow[k] * v->env[k]; hiss += v->noise[k];
    }
    const int hear = now > .01f * usual && now > 1e-5f;
    v->seen += hear && v->seen < 255;
    v->tried += hear && !v->found;
    const float slow = 1.f / (float)(1 << (31 - __builtin_clz((unsigned)v->seen + 1)));
    if (hear) for (int b = 0; b < bands; b++) {
        float m = 0, f = 0;
        for (int k = B0 + 4 * b; k < B0 + 4 * b + 4; k++) { m += pw(D[k]); f += v->env[k]; }
        v->band[b].mic += .3f * (m - v->band[b].mic); v->band[b].far += .3f * (f - v->band[b].far);
        m = log2f(v->band[b].mic + 1e-6f); f = log2f(v->band[b].far + 1e-6f);
        m -= v->band[b].micmean += slow * (m - v->band[b].micmean);
        f -= v->band[b].farmean += slow * (f - v->band[b].farmean);
        v->band[b].mm += (m * m - v->band[b].mm) / 128;
        v->band[b].ff += (f * f - v->band[b].ff) / 128;
        v->band[b].mf += (m * f - v->band[b].mf) / 128;
    }
    /* far more is left than the speaker accounts for: somebody talks. Let go
     * at once, take hold again over 80 ms, and trust the likeness less */
    const float room = 2.f - left / (8.f * may), wide = room < 0 ? 0 : room > 1 ? 1 : room;
    v->open = wide < v->open + .1f ? wide : v->open + .1f;
    float mm = EPS, ff = EPS, mf = 0;
    for (int b = 0; b < bands; b++) {
        if (wide <= 0 && left > 4.f * hiss) v->band[b].mf *= 1.f - 1.f / 64;
        mm += v->band[b].mm; ff += v->band[b].ff; mf += v->band[b].mf;
    }
    /* of recordings with echo alone most reach .75, of those with a talker few */
    const float sure = (mf / sqrtf(mm * ff) - .7f) * 20.f;
    const float push = 300.f * v->open * (sure < 0 ? 0 : sure > 1 ? 1 : sure);
    const float up = 1.f + .7f * .03f, down = 1.f - .3f * .03f;
    for (int k = 0; k < v->k; k++) {
        const float p = pw(X[k]) + EPS, was = .85f * v->env[k], e = p > was ? p : was, part = v->follow[k] * e;
        v->env[k] = e;
        v->usual[k] += .01f * (e - v->usual[k]);
        /* 7 blocks of 10 lie below it */
        if (e > .1f * v->usual[k] && e > 1e-6f) v->follow[k] *= v->See[k] > part ? up : down;
        if (v->follow[k] < 1e-6f) v->follow[k] = 1e-6f;
        if (push * part > v->res[k]) v->res[k] = push * part;
    }
}

/* Good to 1 part in 10^5 and free of library calls, so that the loops below
 * become vectors. x > 0; for expn, 0 <= x < 80. */
static inline float isqrt(float x) { /* 1 / sqrt(x) */
    union { float f; int32_t i; } u = {x};
    u.i = 0x5f375a86 - (u.i >> 1);
    u.f *= 1.5f - .5f * x * u.f * u.f;
    u.f *= 1.5f - .5f * x * u.f * u.f;
    return u.f * (1.5f - .5f * x * u.f * u.f);
}
static inline float expn(float x) { /* exp(-x) */
    const float t = 127.f - x * 1.44269504f;
    const int32_t n = (int32_t)t;
    const float f = t - (float)n;
    union { int32_t i; float f; } u = {n * (1 << 23)};
    return u.f * (1.f + f * (.69314718f + f * (.24015361f + f * (.05582632f + f * (.00898934f + f * .00187758f)))));
}

static void learn_noise(OpenVqe *v, const float *restrict p, const float *restrict r, int echo) {
    /* prior: the speech expected where there is any, 10 dB over the noise */
    const float prior = T("PRIOR", 10.f), up = T("NUP", .2f), lowb = T("LOWB", 3.f), part = prior / (1.f + prior);
    const int K = v->k;
    float *restrict noise = v->noise, *restrict spp = v->spp;
    v->blocks += v->blocks < 1000; /* only the start matters; an int lasts 199 days */
    /* Until the echo is known, what the microphone hears may be echo and not
     * noise. It is learnt as noise all the same, since there may be no echo;
     * once there is, only the quietest it has been counts, times LOWB, as
     * the least of a varying power lies below its mean. */
    const int learnt = echo && !v->known;
    v->known |= echo && v->blocks >= 16;
    if (v->c.aec && (!v->known || learnt)) for (int k = 0; k < K; k++) {
        v->slow[k] += (v->blocks < 4 ? 1.f / (float)v->blocks : .2f) * (p[k] - v->slow[k]);
        if (v->blocks == 4 || (v->blocks > 4 && v->slow[k] < v->low[k])) v->low[k] = v->slow[k];
        const float quiet = lowb * v->low[k];
        if (v->known && quiet < noise[k]) noise[k] = quiet;
    }
    if (v->blocks < 16) {
        const float a = 1.f / (float)v->blocks;
        for (int k = 0; k < K; k++) noise[k] += a * (p[k] - noise[k]);
    } else for (int k = 0; k < K; k++) {
        /* only where the echo does not cover the noise */
        const float n = noise[k], a = r[k] < .5f * n ? 1.f : 0.f;
        const float z = p[k] / (n + EPS) * part, zz = z < 50.f ? z : 50.f;
        const float pr = 1.f / (1.f + (1.f + prior) * expn(zz)), sp = spp[k] + a * .1f * (pr - spp[k]);
        const float m = sp < pr ? sp : pr, q = m > .99f ? .99f : pr; /* never sure for long */
        spp[k] = sp;
        noise[k] = n + a * up * (1.f - q) * (p[k] - n);
    }
}

static void suppress(OpenVqe *v, cpx *restrict E, int echo) {
    const float dd = T("DD", .96f), gn2 = v->gn2, ge2 = v->ge2, ns = v->c.ns ? 1.f : 0.f;
    const float lsa = .5614595f * T("LSA", 1.f);
    /* with nothing to do the signal passes */
    const float least = v->c.ns || echo ? 0.f : 1.f;
    const int K = v->k;
    float p[KMAX], gain[KMAX], none[KMAX] = {0}, *restrict clean = v->clean;
    const float *restrict r = echo ? v->res : none, *restrict noise = v->noise;
    for (int k = 0; k < K; k++) p[k] = E[k].r * E[k].r + E[k].i * E[k].i + EPS;
    learn_noise(v, p, r, echo && v->found);
    if (v->c.agc) { /* speech is what stands 6 dB over noise and echo, 300 to 3400 Hz */
        float a = 0, b = EPS;
        for (int k = 5; k < 55; k++) { a += p[k]; b += noise[k] + r[k]; }
        v->talk = v->blocks < 16 || a <= 4.f * b ? 0 : v->talk < TALK ? v->talk + 1 : TALK;
    }
    float top = 0;
    for (int k = 0; k < K; k++) {
        const float n = ns * noise[k], bad = n + r[k] + EPS, w = 1.f / bad;
        const float post = p[k] * w, over = post > 1.f ? post - 1.f : 0.f;
        const float xi = dd * clean[k] * w + (1.f - dd) * over, g = xi / (1.f + xi);
        /* The gain that is best for the logarithm of the spectrum (Ephraim &
         * Malah 1985) is g exp(E1(nu) / 2). exp(E1(nu)) is 1 + .5615 / nu near
         * both ends; the cubic makes it good to .01 dB between them. It keeps
         * more of weak speech than g does. The echo's share gets g alone. */
        const float gp = g * post, nu = gp < 50.f ? gp : 50.f, c = 1.f + nu * (.80552895f + nu * (.226141f + nu * .26510366f));
        const float kept = g * (g + lsa * n * w / (post * c)), g2 = kept < 1.f ? kept : 1.f;
        clean[k] = g2 * p[k];
        /* what stays: noise by its floor, echo by its own but not under the noise */
        const float f = (gn2 * noise[k] + ge2 * r[k]) / (noise[k] + r[k] + EPS), fl = f > least ? f : least;
        const float x = g2 > fl ? g2 : fl, y = x < 1.f ? x : 1.f, gg = y * isqrt(y);
        E[k].r *= gg; E[k].i *= gg;
        gain[k] = gg;
    }
    if (v->m > 1) for (int k = 64; k < 112; k++) top += gain[k] / 48;
    v->top = top;
}

/* --- level --- */
static void highpass(OpenVqe *v, float *d) {
    for (int i = 0; i < 2; i++) {
        const float b = v->hc[i][0], a1 = v->hc[i][1], a2 = v->hc[i][2];
        float s = v->hs[i][0], t = v->hs[i][1];
        for (int n = 0; n < v->h; n++) {
            const float x = d[n], y = b * x + s;
            s = t - 2.f * b * x + a1 * y;
            t = b * x + a2 * y;
            d[n] = y;
        }
        /* a filter left alone must not decay into denormals */
        v->hs[i][0] = fabsf(s) > 1e-12f ? s : 0; v->hs[i][1] = fabsf(t) > 1e-12f ? t : 0;
    }
}

static void level(OpenVqe *v, float *o) {
    const int h = v->h * v->m, L = h / 4, talk = v->talk == TALK;
    float a[OMAX + LMAX], e = 0, need[OMAX + LMAX];
    memcpy(a, v->ahead, (size_t)L * sizeof *a);
    for (int i = 0; i < h; i++) e += o[i] * o[i];
    e /= (float)h;
    /* the mean power of speech, over some 0.8 s of it */
    if (!v->talk) v->held = 0;
    else if (e > 1e-8f) v->early[v->held++] = e;
    if (talk) { /* the first blocks count as well, now that it is speech */
        for (int i = 0; i < v->held; i++) {
            v->level += (v->heard ? .01f : 1.f) * (v->early[i] - v->level);
            v->heard += v->heard < 1000;
        }
        v->held = 0;
    }
    const float was = v->gain;
    float want = v->heard < 6 ? was : sqrtf(v->target / (v->level + EPS));
    want = want > v->most ? v->most : want;
    /* down at 30 dB a second. Up at 10, and only while somebody talks: a
     * pause must not bring up the room */
    const float down = .9727f, up = 1.0093f;
    v->gain = want < was ? (want > was * down ? want : was * down) : !talk ? was : want < was * up ? want : was * up;
    const float step = (v->gain - was) / (float)h;
    for (int i = 0; i < h; i++) a[L + i] = o[i] * (was + step * (float)(i + 1));
    /* Gain falls in a line of at most 2 ms to where a peak just fits, and
     * comes back over some 60 ms. */
    float g = 1.f;
    for (int i = L + h - 1; i >= 0; i--) {
        const float x = fabsf(a[i]), fit = x > CEIL ? CEIL / x : 1.f;
        g += 1.f / (float)L;
        need[i] = g = fit < g ? fit : g;
    }
    g = v->cut;
    const float back = 1.f / (.06f * (float)(v->c.rate * v->m));
    for (int i = 0; i < h; i++) {
        g += back * (1.f - g);
        g = need[i] < g ? need[i] : g;
        o[i] = a[i] * g;
    }
    v->cut = g;
    memcpy(v->ahead, a + h, (size_t)L * sizeof *a);
}

void openvqe_process(OpenVqe *v, const int16_t *near, const int16_t *far, int16_t *out) {
    const int h = v->h, L = v->delays + 2;
    float d[HMAX], e[HMAX], y[HMAX] = {0}, x[HMAX], t[OVQ_NMAX];
    cpx E[KMAX], D[KMAX], Y[KMAX];
    int32_t high[OMAX];
    int16_t mic[OMAX], wait[OMAX], low[HMAX], farlow[HMAX];
    if (v->c.ns && T("CLICK", 1)) { /* at the full rate: a filter smears a click */
        click(&v->click, near, high, h * v->m, v->c.rate * v->m);
        for (int i = 0; i < h * v->m; i++) mic[i] = (int16_t)high[i];
        near = mic;
        if (v->c.aec) { click_far(&v->click, far, wait, h * v->m, v->c.rate * v->m); far = wait; }
    }
    if (v->m > 1) {
        bands_split(v->b, near, far, low, v->c.aec ? farlow : NULL, high);
        near = low; far = farlow;
    }
    for (int i = 0; i < h; i++) d[i] = (float)near[i] * (1.f / 32768);
    if (v->c.hpf_hz) highpass(v, d);
    int echo = 0;
    if (v->c.aec) {
        for (int i = 0; i < h; i++) x[i] = far ? (float)far[i] * (1.f / 32768) : 0;
        v->farat = (v->farat + 1) % L;
        memcpy(v->far + v->farat * HMAX, x, (size_t)h * sizeof(float));
        if (v->delays) find_delay(v, d, x);
        /* A second of the speaker that has not borne out the guess ends it: the
         * microphone may not hear the speaker, and a talker is best left alone. */
        echo = v->found || v->tried < 125;
        if (echo) cancel(v, d, v->far + ((v->farat + L - v->delay) % L) * HMAX, e, y);
    }
    if (!echo) memcpy(e, d, (size_t)h * sizeof(float));
    window(v, v->ebuf, e, E);
    if (v->c.aec) {
        window(v, v->ybuf, y, Y);
        for (int k = 0; k < v->k; k++) { D[k].r = E[k].r + Y[k].r; D[k].i = E[k].i + Y[k].i; }
        if (echo) { residual(v, D, E, Y); unfound(v, D, E); }
    }
    float less = 1.f; /* what the filter took off below 8 kHz has to go above, too */
    if (v->m > 1 && echo) {
        float a = EPS, b = EPS;
        for (int k = 64; k < 112; k++) { a += pw(E[k]); b += pw(D[k]); }
        if (a < b) less = sqrtf(a / b);
    }
    suppress(v, E, echo);
    fft_inv(&v->fft, E, t);
    for (int i = 0; i < h; i++) {
        e[i] = v->tail[i] + t[i] * v->win[i];
        v->tail[i] = t[h + i] * v->win[h + i];
    }
    float full[OMAX], *o = e;
    if (v->m > 1) {
        int32_t q[HMAX], z[OMAX];
        for (int i = 0; i < h; i++) q[i] = (int32_t)(e[i] * 2097152.f);
        bands_join(v->b, q, high, (int32_t)(v->top * less * 32768.f), z);
        for (int i = 0; i < h * v->m; i++) full[i] = (float)z[i] * (1.f / 2097152);
        o = full;
    }
    if (v->c.agc) level(v, o);
    for (int i = 0; i < h * v->m; i++) {
        const float s = o[i] * 32768.f;
        out[i] = (int16_t)(s > 32767.f ? 32767 : s < -32768.f ? -32768 : (int)lrintf(s));
    }
}
