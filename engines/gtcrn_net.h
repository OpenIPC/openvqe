/* SPDX-License-Identifier: BSD-3-Clause
 * GTCRN (Rong et al. 2024) by hand, one frame at a time.
 *
 * A Cortex-A7 multiplies 16-bit integers more than twice as fast as floats, so
 * every matrix is 16-bit, with a step for each output. A map of inputs becomes
 * 16-bit just before a layer, scaled by its own largest value; sums are 32-bit
 * and turn back into floats, in which the activations and norms are done.
 * Maps are [band][channel]: a layer adds up columns of its matrix, times x[j]. */
#include <math.h>
#include <string.h>
#include <stdint.h>
#include "gtcrn_weights.h"
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#define INL static inline __attribute__((always_inline))
typedef float v4 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
typedef float v4u __attribute__((vector_size(16), aligned(4)));
#define LD(p) (*(const v4u *)(p))
#define ST(p, v) (*(v4u *)(p) = (v))
#define SEL(m, a, b) ((v4)(((m) & (i4)(a)) | (~(m) & (i4)(b))))

#ifdef __ARM_NEON
INL void imac2s(i4 *y, const int16_t *restrict w, const int16_t *restrict x, int n, int step) {
    int32x4_t a = (int32x4_t)y[0], b = (int32x4_t)y[1];
    for (int j = 0; j < n; j += 4) {
        const int16x4_t s = vld1_s16(x + j);
#define R(l) { const int16x8_t p = vld1q_s16(w); w += step; a = vmlal_lane_s16(a, vget_low_s16(p), s, l); b = vmlal_lane_s16(b, vget_high_s16(p), s, l); }
        R(0) R(1) R(2) R(3)
#undef R
    }
    y[0] = (i4)a; y[1] = (i4)b;
}
INL void imac3(i4 *y, const int16_t *restrict w, const int16_t *restrict x, int n) {
    int32x4_t a = (int32x4_t)y[0], b = (int32x4_t)y[1], c = (int32x4_t)y[2];
    for (int j = 0; j < n; j += 4) {
        const int16x4_t s = vld1_s16(x + j);
#define R(l) { const int16x8_t p = vld1q_s16(w); const int16x4_t q = vld1_s16(w + 8); w += 12; \
        a = vmlal_lane_s16(a, vget_low_s16(p), s, l); b = vmlal_lane_s16(b, vget_high_s16(p), s, l); c = vmlal_lane_s16(c, q, s, l); }
        R(0) R(1) R(2) R(3)
#undef R
    }
    y[0] = (i4)a; y[1] = (i4)b; y[2] = (i4)c;
}
INL void imac4(i4 *y, const int16_t *restrict w, const int16_t *restrict x, int n, int step) {
    int32x4_t a = (int32x4_t)y[0], b = (int32x4_t)y[1], c = (int32x4_t)y[2], d = (int32x4_t)y[3];
    for (int j = 0; j < n; j += 4) {
        const int16x4_t s = vld1_s16(x + j);
#define R(l) { const int16x8_t p = vld1q_s16(w), q = vld1q_s16(w + 8); w += step; \
        a = vmlal_lane_s16(a, vget_low_s16(p), s, l); b = vmlal_lane_s16(b, vget_high_s16(p), s, l); \
        c = vmlal_lane_s16(c, vget_low_s16(q), s, l); d = vmlal_lane_s16(d, vget_high_s16(q), s, l); }
        R(0) R(1) R(2) R(3)
#undef R
    }
    y[0] = (i4)a; y[1] = (i4)b; y[2] = (i4)c; y[3] = (i4)d;
}
INL void imac6(i4 *y, const int16_t *restrict w, const int16_t *restrict x, int n) {
    int32x4_t a = (int32x4_t)y[0], b = (int32x4_t)y[1], c = (int32x4_t)y[2], d = (int32x4_t)y[3], e = (int32x4_t)y[4], f = (int32x4_t)y[5];
    for (int j = 0; j < n; j += 4) {
        const int16x4_t s = vld1_s16(x + j);
#define R(l) { const int16x8_t p = vld1q_s16(w), q = vld1q_s16(w + 8), r = vld1q_s16(w + 16); w += 24; \
        a = vmlal_lane_s16(a, vget_low_s16(p), s, l); b = vmlal_lane_s16(b, vget_high_s16(p), s, l); \
        c = vmlal_lane_s16(c, vget_low_s16(q), s, l); d = vmlal_lane_s16(d, vget_high_s16(q), s, l); \
        e = vmlal_lane_s16(e, vget_low_s16(r), s, l); f = vmlal_lane_s16(f, vget_high_s16(r), s, l); }
        R(0) R(1) R(2) R(3)
#undef R
    }
    y[0] = (i4)a; y[1] = (i4)b; y[2] = (i4)c; y[3] = (i4)d; y[4] = (i4)e; y[5] = (i4)f;
}
/* y[0..4q) += x[0..n) times w[n][4q]; n is a multiple of 4. The sums stay in
 * registers only as variables with names, hence one function for each q. */
INL void mac(i4 *y, const int16_t *w, const int16_t *x, int n, int q) {
    if (q == 2) imac2s(y, w, x, n, 8);
    else if (q == 3) imac3(y, w, x, n);
    else if (q == 6) imac6(y, w, x, n);
    else for (int i = 0; i < q; i += 4) imac4(y + i, w + 4 * i, x, n, 4 * q);
}
INL i4 mul4(i4 a, const int16_t *w, const int16_t *x) { return (i4)vmlal_s16((int32x4_t)a, vld1_s16(w), vld1_s16(x)); }
INL v4 flt(i4 x) { return (v4)vcvtq_f32_s32((int32x4_t)x); }
INL void narrow8(int16_t *q, v4 a, v4 b) {
    vst1q_s16(q, vcombine_s16(vqmovn_s32(vcvtq_s32_f32((float32x4_t)a)), vqmovn_s32(vcvtq_s32_f32((float32x4_t)b))));
}
INL v4 rcp(v4 x) {
    float32x4_t r = vrecpeq_f32((float32x4_t)x);
    r = vmulq_f32(r, vrecpsq_f32((float32x4_t)x, r));
    return (v4)vmulq_f32(r, vrecpsq_f32((float32x4_t)x, r));
}
INL v4 vmax(v4 a, v4 b) { return (v4)vmaxq_f32((float32x4_t)a, (float32x4_t)b); }
INL v4 vmin(v4 a, v4 b) { return (v4)vminq_f32((float32x4_t)a, (float32x4_t)b); }
#else
INL void mac(i4 *y, const int16_t *w, const int16_t *x, int n, int q) {
    int32_t s[48];
    memcpy(s, y, 16 * (size_t)q);
    for (int j = 0; j < n; j++, w += 4 * q) for (int i = 0; i < 4 * q; i++) s[i] += w[i] * x[j];
    memcpy(y, s, 16 * (size_t)q);
}
INL i4 mul4(i4 a, const int16_t *w, const int16_t *x) { return a + (i4){w[0] * x[0], w[1] * x[1], w[2] * x[2], w[3] * x[3]}; }
INL v4 flt(i4 x) { return (v4){(float)x[0], (float)x[1], (float)x[2], (float)x[3]}; }
INL void narrow8(int16_t *q, v4 a, v4 b) { for (int i = 0; i < 4; i++) { q[i] = (int16_t)a[i]; q[4 + i] = (int16_t)b[i]; } }
INL v4 rcp(v4 x) { return 1.f / x; }
INL v4 vmax(v4 a, v4 b) { return SEL(a > b, a, b); }
INL v4 vmin(v4 a, v4 b) { return SEL(a < b, a, b); }
#endif

/* q = x in 16 bits; returns what one step is worth. n: a multiple of 8 */
INL float quant(int16_t *restrict q, const float *restrict x, int n) {
    v4 a = {0}, b = {0};
    for (int i = 0; i < n; i += 8) { const v4 u = LD(x + i), v = LD(x + i + 4); a = vmax(a, vmax(u, -u)); b = vmax(b, vmax(v, -v)); }
    a = vmax(a, b);
    float m = a[0] > a[1] ? a[0] : a[1]; m = m > a[2] ? m : a[2]; m = m > a[3] ? m : a[3];
    m = m > 1e-12f ? m : 1e-12f;
    const float k = 32000.f / m;
    for (int i = 0; i < n; i += 8) narrow8(q + i, LD(x + i) * k, LD(x + i + 4) * k);
    return m / 32000.f;
}
/* continued fraction of tanh; within 0.0014 */
INL v4 vtanh(v4 x) {
    const v4 hi = {3.65f, 3.65f, 3.65f, 3.65f};
    x = vmin(vmax(x, -hi), hi);
    const v4 s = x * x;
    return x * (945.f + s * (105.f + s)) * rcp(945.f + s * (420.f + s * 15.f));
}
INL v4 vsigm(v4 x) { return .5f + .5f * vtanh(.5f * x); }
INL v4 leaky(v4 x, float a) { return SEL(x < 0, x * a, x); }

/* H = 4 q hidden values; x in steps of k */
INL void gru(int q, int n, const int16_t *x, float k, const int16_t *w, const float *ws, const int16_t *r, const float *rs, const float *b, float *h) {
    const int H = 4 * q;
    const float one = 1.f / 32000;
    i4 a[12], c[12];
    v4 z[4], g[4], o[4];
    int16_t hq[16];
    memset(a, 0, sizeof(i4) * 3 * (size_t)q); memset(c, 0, sizeof(i4) * 3 * (size_t)q);
    if (q == 1) { int16_t t[8]; narrow8(t, LD(h) * 32000.f, LD(h)); memcpy(hq, t, 8); }
    else for (int i = 0; i < H; i += 8) narrow8(hq + i, LD(h + i) * 32000.f, LD(h + i + 4) * 32000.f);
    mac(a, w, x, n, 3 * q); mac(c, r, hq, H, 3 * q);
    for (int i = 0; i < q; i++) {
        z[i] = LD(b + 4 * i) + flt(a[i]) * (LD(ws + 4 * i) * k) + flt(c[i]) * (LD(rs + 4 * i) * one);
        g[i] = LD(b + H + 4 * i) + flt(a[q + i]) * (LD(ws + H + 4 * i) * k) + flt(c[q + i]) * (LD(rs + H + 4 * i) * one);
    }
    for (int i = 0; i < q; i++) { z[i] = vsigm(z[i]); g[i] = vsigm(g[i]); }
    for (int i = 0; i < q; i++)
        o[i] = vtanh(LD(b + 2 * H + 4 * i) + flt(a[2 * q + i]) * (LD(ws + 2 * H + 4 * i) * k)
                     + g[i] * (LD(b + 3 * H + 4 * i) + flt(c[2 * q + i]) * (LD(rs + 2 * H + 4 * i) * one)));
    for (int i = 0; i < q; i++) ST(h + 4 * i, o[i] + z[i] * (LD(h + 4 * i) - o[i]));
}
#define GRU(n) n##_w, n##_w_s, n##_r, n##_r_s, n##_b

typedef struct {
    int16_t past[6][11][35][16]; /* a ring of the frames each block's convolution looks back on */
    float step[6][11];
    int at[6];
    float tra[6][16], inter[2][2][33][8];
} Net;
typedef struct {
    const int16_t *p1w; const float *p1s, *p1b, *a1; const int16_t *dw; const float *ds, *db, *a2; const int16_t *p2w; const float *p2s, *p2b;
    const int16_t *gw; const float *gws; const int16_t *gr; const float *grs, *gb; const int16_t *fw; const float *fs, *fb; int d;
} Block;
#define B(n, d) {n##_p1w, n##_p1w_s, n##_p1b, n##_a1, n##_dw, n##_dw_s, n##_db, n##_a2, n##_p2w, n##_p2w_s, n##_p2b, GRU(n##_g), n##_f_w, n##_f_w_s, n##_f_b, d}
static const Block blocks[6] = {B(e0, 1), B(e1, 2), B(e2, 5), B(d0, 5), B(d1, 2), B(d2, 1)};

static void block(Net *s, int n, const float x[33][16], float y[33][16]) {
    const Block *b = blocks + n;
    float a[33][8], h[33][8], e[8], g[8], t[33][16], k;
    int16_t aq[35][8], tq[33][16];
    const int at = s->at[n], D = 2 * b->d, i1 = (at + 1 + b->d) % (D + 1), i0 = (at + 1) % (D + 1);
    s->at[n] = at == D ? 0 : at + 1;
    const int16_t (*p[3])[16] = {(const int16_t (*)[16])s->past[n][i0] + 1, (const int16_t (*)[16])s->past[n][i1] + 1, (const int16_t (*)[16])s->past[n][at] + 1};
    for (int f = 0; f < 33; f++) { ST(a[f], LD(x[f])); ST(a[f] + 4, LD(x[f] + 4)); }
    memset(aq[0], 0, 16); memset(aq[34], 0, 16);
    k = quant(aq[1], a[0], 264);
    v4 m[4];
    for (int i = 0; i < 4; i++) m[i] = LD(b->p1s + 4 * i) * k;
    for (int f = 0; f < 33; f++) {
        i4 u[4] = {{0}};
        mac(u, b->p1w, aq[f], 24, 4);
        for (int i = 0; i < 4; i++) ST(t[f] + 4 * i, leaky(LD(b->p1b + 4 * i) + flt(u[i]) * m[i], *b->a1));
    }
    s->step[n][at] = quant(s->past[n][at][1], t[0], 528);
    const float k0 = s->step[n][i0], k1 = s->step[n][i1], k2 = s->step[n][at];
    for (int f = 0; f < 33; f++) for (int i = 0; i < 16; i += 4) {
        const int16_t *w = b->dw + i;
        i4 u[3] = {{0}};
        for (int c = 0; c < 3; c++) for (int j = 0; j < 3; j++) u[c] = mul4(u[c], w + 48 * c + 16 * j, p[c][f + j - 1] + i);
        ST(t[f] + i, leaky(LD(b->db + i) + (flt(u[0]) * k0 + flt(u[1]) * k1 + flt(u[2]) * k2) * LD(b->ds + i), *b->a2));
    }
    k = quant(tq[0], t[0], 528);
    v4 sum[2] = {{0}, {0}};
    for (int i = 0; i < 2; i++) m[i] = LD(b->p2s + 4 * i) * k;
    for (int f = 0; f < 33; f++) {
        i4 u[2] = {{0}};
        mac(u, b->p2w, tq[f], 16, 2);
        for (int i = 0; i < 2; i++) { const v4 o = LD(b->p2b + 4 * i) + flt(u[i]) * m[i]; ST(h[f] + 4 * i, o); sum[i] += o * o; }
    }
    ST(e, sum[0] * (1.f / 33)); ST(e + 4, sum[1] * (1.f / 33));
    int16_t q[16];
    k = quant(q, e, 8);
    gru(4, 8, q, k, b->gw, b->gws, b->gr, b->grs, b->gb, s->tra[n]);
    k = quant(q, s->tra[n], 16);
    i4 u[2] = {{0}};
    mac(u, b->fw, q, 16, 2);
    for (int i = 0; i < 2; i++) ST(g + 4 * i, vsigm(LD(b->fb + 4 * i) + flt(u[i]) * (LD(b->fs + 4 * i) * k)));
    for (int f = 0; f < 33; f++) for (int i = 0; i < 8; i += 4) {
        const v4 l = LD(h[f] + i) * LD(g + i), r = LD(x[f] + 8 + i);
        ST(y[f] + 2 * i, __builtin_shuffle(l, r, (i4){0, 4, 1, 5})); ST(y[f] + 2 * i + 4, __builtin_shuffle(l, r, (i4){2, 6, 3, 7}));
    }
}

/* x += norm(y through the matrix) */
INL void linear_norm_add(float x[33][16], const float y[33][16], const int16_t *w, const float *ws, const float *b, const float *nw, const float *nb) {
    float z[33][16];
    int16_t q[33][16];
    const float k = quant(q[0], y[0], 528);
    v4 c[4], m = {0}, s = {0};
    for (int i = 0; i < 4; i++) c[i] = LD(ws + 4 * i) * k;
    for (int f = 0; f < 33; f++) {
        i4 u[4] = {{0}};
        mac(u, w, q[f], 16, 4);
        for (int i = 0; i < 4; i++) { const v4 o = LD(b + 4 * i) + flt(u[i]) * c[i]; ST(z[f] + 4 * i, o); m += o; }
    }
    const float mu = (m[0] + m[1] + m[2] + m[3]) / 528;
    for (int i = 0; i < 528; i += 4) { const v4 d = LD(z[0] + i) - mu; s += d * d; }
    const float g = 1.f / sqrtf((s[0] + s[1] + s[2] + s[3]) / 528 + 1e-8f);
    for (int i = 0; i < 528; i += 4) ST(x[0] + i, LD(x[0] + i) + (LD(z[0] + i) - mu) * g * LD(nw + i) + LD(nb + i));
}
#define DUAL(n) static void dual_##n(Net *s, float x[33][16]) { \
    float y[33][16]; int16_t q[33][16]; \
    float k = quant(q[0], x[0], 528), a[4] = {0}, b[4] = {0}, c[4] = {0}, d[4] = {0}; \
    for (int f = 0; f < 33; f++) { \
        gru(1, 8, q[f], k, GRU(r##n##_a1f), a); gru(1, 8, q[f] + 8, k, GRU(r##n##_a2f), b); ST(y[f], LD(a)); ST(y[f] + 8, LD(b)); \
    } \
    for (int f = 32; f >= 0; f--) { \
        gru(1, 8, q[f], k, GRU(r##n##_a1b), c); gru(1, 8, q[f] + 8, k, GRU(r##n##_a2b), d); ST(y[f] + 4, LD(c)); ST(y[f] + 12, LD(d)); \
    } \
    linear_norm_add(x, (const float (*)[16])y, r##n##_af_w, r##n##_af_w_s, r##n##_af_b, r##n##_anw, r##n##_anb); \
    k = quant(q[0], x[0], 528); \
    for (int f = 0; f < 33; f++) { \
        float *h = s->inter[n][0][f], *g = s->inter[n][1][f]; \
        gru(2, 8, q[f], k, GRU(r##n##_b1), h); gru(2, 8, q[f] + 8, k, GRU(r##n##_b2), g); \
        memcpy(y[f], h, 32); memcpy(y[f] + 8, g, 32); \
    } \
    linear_norm_add(x, (const float (*)[16])y, r##n##_bf_w, r##n##_bf_w_s, r##n##_bf_b, r##n##_bnw, r##n##_bnb); \
}
DUAL(0) DUAL(1)

INL void add16(float *x, const float *a, const float *b, int n) { for (int i = 0; i < n; i += 4) ST(x + i, LD(a + i) + LD(b + i)); }

/* re, im: 257 bins, changed in place */
static void net_run(Net *s, float *restrict re, float *restrict im) {
    float in[132][4], e[5][65][16], x[65][16], mag[257], k; /* in: magnitude, real, imaginary, 0 by band */
    int16_t q[70][16], iq[136][4];
    v4 m[4];
    memset(in, 0, sizeof in); memset(q, 0, sizeof q); memset(iq, 0, sizeof iq);
    for (int i = 0; i < 257; i++) mag[i] = sqrtf(re[i] * re[i] + im[i] * im[i] + 1e-12f);
    for (int i = 0; i < 65; i++) { in[i][0] = mag[i]; in[i][1] = re[i]; in[i][2] = im[i]; }
    for (int i = 0; i < 192; i++) {
        const v4 v = {mag[65 + i], re[65 + i], im[65 + i], 0};
        float *t = in[65 + erb_at[i]];
        ST(t, LD(t) + v * erb_w[2 * i]); ST(t + 4, LD(t + 4) + v * erb_w[2 * i + 1]);
    }
    k = quant(iq[3], in[0], 520); /* seven bands from 2 f - 3 on */
    for (int i = 0; i < 4; i++) m[i] = LD(c0_w_s + 4 * i) * k;
    for (int f = 0; f < 65; f++) {
        i4 u[4] = {{0}};
        mac(u, c0_w + (f == 0 ? 0 : f == 64 ? 896 : 448), iq[2 * f], 28, 4);
        for (int i = 0; i < 4; i++) ST(e[0][f] + 4 * i, leaky(LD(c0_b + 4 * i) + flt(u[i]) * m[i], *c0_a));
    }
    k = quant(q[2], e[0][0], 65 * 16);
    for (int i = 0; i < 4; i++) m[i] = LD(c1_w_s + 4 * i) * k;
    for (int f = 0; f < 33; f++) {
        i4 u[4] = {{0}};
        for (int t = 0; t < 5; t++) for (int g = 0; g < 2; g++) { /* two groups, side by side in the matrix */
#ifdef __ARM_NEON
            imac2s(u + 2 * g, c1_w + 128 * t + 8 * g, q[2 * f + t] + 8 * g, 8, 16);
#else
            for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) u[2 * g + i / 4][i % 4] += c1_w[128 * t + 16 * j + 8 * g + i] * q[2 * f + t][8 * g + j];
#endif
        }
        for (int i = 0; i < 4; i++) ST(e[1][f] + 4 * i, leaky(LD(c1_b + 4 * i) + flt(u[i]) * m[i], *c1_a));
    }
    for (int i = 0; i < 3; i++) block(s, i, (const float (*)[16])e[i + 1], e[i + 2]);
    memcpy(x, e[4], 33 * 64);
    dual_0(s, x); dual_1(s, x);
    for (int i = 0; i < 3; i++) { float t[33][16]; add16(t[0], x[0], e[4 - i][0], 528); block(s, 3 + i, (const float (*)[16])t, x); }
    add16(x[0], x[0], e[1][0], 528);
    memset(q, 0, sizeof q);
    k = quant(q[1], x[0], 528); /* band i at q[1 + i] */
    for (int i = 0; i < 4; i++) m[i] = LD(c3_w_s + 4 * i) * k;
    for (int o = 0; o < 65; o++) { /* taps t with 2 i + t - 2 = o */
        i4 u[4] = {{0}};
        for (int t = o & 1; t < 5; t += 2) for (int g = 0; g < 2; g++) {
            const int16_t *z = q[1 + (o + 2 - t) / 2] + 8 * g;
#ifdef __ARM_NEON
            imac2s(u + 2 * g, c3_w + 128 * t + 8 * g, z, 8, 16);
#else
            for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) u[2 * g + i / 4][i % 4] += c3_w[128 * t + 16 * j + 8 * g + i] * z[j];
#endif
        }
        for (int i = 0; i < 4; i++) ST(x[o] + 4 * i, leaky(LD(c3_b + 4 * i) + flt(u[i]) * m[i], *c3_a));
    }
    add16(x[0], x[0], e[0][0], 65 * 16);
    memset(q, 0, sizeof q);
    k = quant(q[1], x[0], 65 * 16);
    float mr[132], mi[132];
    for (int o = 0; o < 129; o++) {
        i4 r = {0}, i = {0};
        for (int t = o & 1; t < 5; t += 2)
            for (int j = 0; j < 16; j += 4) { r = mul4(r, c4_w + 32 * t + j, q[1 + (o + 2 - t) / 2] + j); i = mul4(i, c4_w + 32 * t + 16 + j, q[1 + (o + 2 - t) / 2] + j); }
        mr[o] = (float)(r[0] + r[1] + r[2] + r[3]) * c4_w_s[0] * k + c4_b[0]; mi[o] = (float)(i[0] + i[1] + i[2] + i[3]) * c4_w_s[1] * k + c4_b[1];
    }
    mr[129] = mr[130] = mr[131] = mi[129] = mi[130] = mi[131] = 0;
    for (int o = 0; o < 132; o += 4) { ST(mr + o, vtanh(LD(mr + o))); ST(mi + o, vtanh(LD(mi + o))); }
    for (int i = 0; i < 257; i++) {
        float a, c;
        if (i < 65) { a = mr[i]; c = mi[i]; }
        else {
            const float *w = inv_w + 2 * (i - 65); const int at = 65 + inv_at[i - 65];
            a = w[0] * mr[at] + w[1] * mr[at + 1]; c = w[0] * mi[at] + w[1] * mi[at + 1];
        }
        const float r = re[i] * a - im[i] * c; im[i] = im[i] * a + re[i] * c; re[i] = r;
    }
}
