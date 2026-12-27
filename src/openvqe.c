/* SPDX-License-Identifier: BSD-3-Clause
 *
 * Every block of 8 ms:
 *   delay   phase-only cross-spectra of the microphone against past speaker
 *           blocks (Knapp & Carter 1976) find the bulk delay
 *   filter  a partitioned frequency-domain Kalman filter (Enzner & Vary 2006)
 *           subtracts the echo; it needs no double-talk detector
 *   gain    one spectral gain takes off steady noise (Gerkmann & Hendriks
 *           2012) and the echo the filter leaves, by decision-directed
 *           Wiener filtering (Ephraim & Malah 1984) */
#include "openvqe.h"
#include "fft.h"
#include <math.h>
#include <string.h>

#define HMAX (OVQ_NMAX / 2)
#define KMAX (HMAX + 1)
#define FK0 4  /* bins the delay finder looks at: 250 to 2200 Hz */
#define FK 32
#define EPS 1e-9f
#ifdef OVQ_TUNE /* experiments only */
#include <stdlib.h>
#define T(name, def) (getenv(name) ? (float)atof(getenv(name)) : (def))
#else
#define T(name, def) (def)
#endif

struct OpenVqe {
    OpenVqeConfig c;
    Fft fft;
    int h, k;                  /* block, bins */
    int parts, delays;         /* filter partitions; delays searched, in blocks */
    float win[OVQ_NMAX];
    float gd, gn2, ge2;
    /* speaker history, in blocks */
    float *far;                /* (delays + 2) blocks */
    int farat;
    /* delay finder */
    cpx *u, *s;                /* [delays][FK] */
    int uat, delay, cand, votes;
    float micw[OVQ_NMAX], farw[OVQ_NMAX];
    /* Kalman filter */
    cpx *X, *W;                /* [parts][KMAX] */
    float *P;
    int xat, turn;
    float xprev[HMAX], psi[KMAX], xpow[KMAX];
    /* suppressor */
    float ebuf[OVQ_NMAX], ybuf[OVQ_NMAX], dbuf[OVQ_NMAX], tail[HMAX];
    float See[KMAX], Syy[KMAX], Sdd[KMAX], leak[KMAX], res[KMAX];
    cpx Sdy[KMAX], Sey[KMAX];
    float noise[KMAX], spp[KMAX], clean[KMAX];
    float slow[KMAX], low[KMAX]; /* the least there was before the echo is known */
    int blocks, known;
};

void openvqe_defaults(OpenVqeConfig *c, int rate) {
    *c = (OpenVqeConfig){.rate = rate, .aec = 1, .aec_tail_ms = 64, .aec_max_delay_ms = 600,
                         .aec_suppress_db = 40, .ns = 1, .ns_suppress_db = 20};
}

static int parts_of(const OpenVqeConfig *c) { return c->aec ? (c->aec_tail_ms + 7) / 8 : 0; }
static int delays_of(const OpenVqeConfig *c) { return c->aec ? c->aec_max_delay_ms / 8 : 0; }
static size_t up(size_t n) { return (n + 15) & ~(size_t)15; }

size_t openvqe_size(const OpenVqeConfig *c) {
    if ((c->rate != 8000 && c->rate != 16000) || c->aec_tail_ms < 8 || c->aec_tail_ms > 512 ||
        c->aec_max_delay_ms < 0 || c->aec_max_delay_ms > 2000) return 0;
    const size_t p = (size_t)parts_of(c), d = (size_t)delays_of(c);
    return up(sizeof(OpenVqe)) + up((d + 2) * HMAX * sizeof(float)) + 2 * up(d * FK * sizeof(cpx)) +
           2 * up(p * KMAX * sizeof(cpx)) + up(p * KMAX * sizeof(float));
}

OpenVqe *openvqe_init(void *mem, const OpenVqeConfig *c) {
    const size_t n = openvqe_size(c);
    if (!n) return NULL;
    memset(mem, 0, n);
    OpenVqe *v = mem;
    char *m = (char *)mem + up(sizeof *v);
    v->c = *c;
    v->h = c->rate / 125; v->k = v->h + 1;
    v->parts = parts_of(c); v->delays = delays_of(c);
    const size_t p = (size_t)v->parts, d = (size_t)v->delays;
    v->far = (float *)m; m += up((d + 2) * HMAX * sizeof(float));
    v->u = (cpx *)m; m += up(d * FK * sizeof(cpx));
    v->s = (cpx *)m; m += up(d * FK * sizeof(cpx));
    v->X = (cpx *)m; m += up(p * KMAX * sizeof(cpx));
    v->W = (cpx *)m; m += up(p * KMAX * sizeof(cpx));
    v->P = (float *)m;
    fft_init(&v->fft, 2 * v->h);
    for (int i = 0; i < 2 * v->h; i++) v->win[i] = sinf(3.14159265f * ((float)i + .5f) / (float)(2 * v->h));
    v->gn2 = powf(10.f, -(float)(c->ns ? c->ns_suppress_db : 0) / 10.f);
    v->ge2 = powf(10.f, -(float)c->aec_suppress_db / 10.f);
    v->delay = v->delays ? -1 : 0;
    for (int i = 0; i < v->parts * KMAX; i++) v->P[i] = 1.f;
    for (int k = 0; k < v->k; k++) { v->leak[k] = 1.f; v->spp[k] = .5f; v->clean[k] = 0; }
    return v;
}

int openvqe_frame(const OpenVqe *v) { return v->h; }
int openvqe_delay_ms(const OpenVqe *v) { return v->delay < 0 ? -1 : v->delay * 8; }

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
    if (v->delay < 0 || by >= M || -by >= M) {
        memset(v->W, 0, (size_t)(M * KMAX) * sizeof *v->W);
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
    phases(v, v->micw, m, 1e-9f);
    float best = 0, sum = 0;
    int at = 0;
    const float a = 1.f / 128;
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
    /* unrelated signals leave about FK * a / 2 = 0.125. A tone fits every
     * delay; in a short search the true one does not stand out from its
     * neighbours either, and any of them is near enough */
    if (best > .5f && (D < 16 || best > 3.f * sum / (float)D) && at == v->cand) v->votes++;
    else { v->votes = 0; v->cand = at; }
    /* leave a block of the path ahead of the peak */
    const int want = at > 0 ? at - 1 : 0;
    if (v->votes >= 12 && (v->delay < 0 || want < v->delay || want > v->delay + 2)) {
        move_filter(v, want - v->delay);
        v->delay = want;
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
    const float A2 = 1.f - T("FORGET", 2e-4f);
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
    /* keep the partitions linear: two of them a block, in turn */
    for (int j = 0; j < 2 && j < M; j++) {
        cpx *W = v->W + v->turn * KMAX;
        fft_inv(&v->fft, W, t);
        memset(t + h, 0, (size_t)h * sizeof(float));
        fft_fwd(&v->fft, t, W);
        v->turn = (v->turn + 1) % M;
    }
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
    /* the surer it is that only echo is there, the harder it is pushed down */
    const float over = T("BASE", 1.f) + T("OVER", 10.f) * b2 * b2, decay = T("DECAY", .6f);
    for (int k = 0; k < v->k; k++) {
        const float c = pw(v->Sdy[k]) / (v->Sdd[k] * v->Syy[k] + EPS);
        const float r = (v->See[k] + EPS) / (v->Syy[k] + EPS);
        const float w = T("LEAKW", .1f) * b2 * c * c + rise * b2 + (r < v->leak[k] ? T("FALL", 0.f) : 0.f);
        v->leak[k] += w * ((r > cap ? cap : r) - v->leak[k]);
        const float now = over * v->leak[k] * py[k], old = decay * v->res[k];
        v->res[k] = now > old ? now : old;
    }
}

static void suppress(OpenVqe *v, cpx *E, int echo) {
    const float prior = T("PRIOR", 31.6f), dd = T("DD", .96f), nup = T("NUP", .2f), bias = T("NBIAS", 1.f), lowb = T("LOWB", 3.f); /* 15 dB: the speech expected where there is any */
    v->blocks++;
    /* Until the echo is known, what the microphone hears may be echo and not
     * noise. It is learnt as noise all the same, since there may be no echo;
     * once there is, only the quietest it has been counts, times LOWB, as
     * the least of a varying power lies below its mean. */
    const int learnt = echo && !v->known;
    v->known |= echo && v->blocks >= 16;
    for (int k = 0; k < v->k; k++) {
        const float p = pw(E[k]) + EPS;
        const float r = echo ? v->res[k] : 0;
        if (v->c.aec && (!v->known || learnt)) {
            v->slow[k] += (v->blocks < 4 ? 1.f / (float)v->blocks : .2f) * (p - v->slow[k]);
            if (v->blocks == 4 || (v->blocks > 4 && v->slow[k] < v->low[k])) v->low[k] = v->slow[k];
            const float quiet = lowb * v->low[k];
            if (v->known && quiet < v->noise[k]) v->noise[k] = quiet;
        }
        if (v->blocks < 16) v->noise[k] += (p - v->noise[k]) / (float)v->blocks;
        else if (r < .5f * v->noise[k]) {
            const float g = p / (v->noise[k] + EPS), z = g * (prior / (1.f + prior));
            const float pr = 1.f / (1.f + (1.f + prior) * expf(-(z < 50.f ? z : 50.f)));
            v->spp[k] += .1f * (pr - v->spp[k]);
            const float q = v->spp[k] > .99f && pr > .99f ? .99f : pr;
            v->noise[k] += nup * (q * v->noise[k] + (1.f - q) * p - v->noise[k]);
        }
        const float n = v->c.ns ? bias * v->noise[k] : 0, bad = n + r + EPS;
        const float post = p / bad - 1.f, xi = dd * v->clean[k] / bad + (1.f - dd) * (post > 0 ? post : 0);
        float g = xi / (1.f + xi);
        v->clean[k] = g * g * p;
        /* what stays: noise by its floor, echo by its own but not under the noise */
        float fl = (v->gn2 * (v->c.ns ? n : v->noise[k]) + v->ge2 * r) / (v->noise[k] + r + EPS);
        if (!v->c.ns && !echo) fl = 1.f;
        const float gg = g * g > fl ? g : sqrtf(fl < 1.f ? fl : 1.f);
        E[k].r *= gg; E[k].i *= gg;
    }
}

void openvqe_process(OpenVqe *v, const int16_t *near, const int16_t *far, int16_t *out) {
    const int h = v->h, L = v->delays + 2;
    float d[HMAX], e[HMAX], y[HMAX] = {0}, x[HMAX], t[OVQ_NMAX];
    cpx E[KMAX], D[KMAX], Y[KMAX];
    for (int i = 0; i < h; i++) d[i] = (float)near[i] * (1.f / 32768);
    int echo = 0;
    if (v->c.aec) {
        for (int i = 0; i < h; i++) x[i] = far ? (float)far[i] * (1.f / 32768) : 0;
        v->farat = (v->farat + 1) % L;
        memcpy(v->far + v->farat * HMAX, x, (size_t)h * sizeof(float));
        if (v->delays) find_delay(v, d, x);
        if (v->delay >= 0) {
            cancel(v, d, v->far + ((v->farat + L - v->delay) % L) * HMAX, e, y);
            echo = 1;
        }
    }
    if (!echo) memcpy(e, d, (size_t)h * sizeof(float));
    window(v, v->ebuf, e, E);
    if (v->c.aec) {
        window(v, v->dbuf, d, D); window(v, v->ybuf, y, Y);
        if (echo) residual(v, D, E, Y);
    }
    suppress(v, E, echo);
    fft_inv(&v->fft, E, t);
    for (int i = 0; i < h; i++) {
        const float s = (v->tail[i] + t[i] * v->win[i]) * 32768.f;
        v->tail[i] = t[h + i] * v->win[h + i];
        out[i] = (int16_t)(s > 32767.f ? 32767 : s < -32768.f ? -32768 : (int)lrintf(s));
    }
}
