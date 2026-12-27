/* SPDX-License-Identifier: BSD-3-Clause */
/* GTCRN with its network turned into plain C by onnx2c, to be timed on a
 * camera. The generated C is not optimised: its CPU figure is an upper bound.
 * docs/gtcrn.md says how deps/gtcrn_c/gtcrn_net.c is made. 16 kHz only. */
#define OVQ_ENGINE_NAME "gtcrn-c"
#include "ovq_host.h"
#include <math.h>
#include "kiss_fftr.h"
#define N 512
#define H 256
void entry(const float mix[1][257][1][2], const float cc[2][1][16][16][33], const float tc[2][3][1][1][16],
           const float ic[2][1][33][16], float enh[1][257][1][2], float cc2[2][1][16][16][33],
           float tc2[2][3][1][1][16], float ic2[2][1][33][16]);
static struct {
    kiss_fftr_cfg f, b;
    float win[N], in[N], tail[H], x[N], y[N];
    float mix[1][257][1][2], enh[1][257][1][2];
    float cc[2][2][1][16][16][33], tc[2][2][3][1][1][16], ic[2][2][1][33][16];
    int k;
} g;
static void *ovq_create(int rate, const OvqConfig *c, int *frame) {
    (void)c;
    if (rate != 16000) return NULL;
    *frame = H;
    g.f = kiss_fftr_alloc(N, 0, NULL, NULL);
    g.b = kiss_fftr_alloc(N, 1, NULL, NULL);
    for (int i = 0; i < N; i++) g.win[i] = sinf((float)M_PI * (float)i / N);
    return &g;
}
static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out) {
    (void)st; (void)far;
    kiss_fft_cpx s[H + 1];
    memmove(g.in, g.in + H, sizeof g.tail);
    for (int i = 0; i < H; i++) g.in[H + i] = near[i] / 32768.f;
    for (int i = 0; i < N; i++) g.x[i] = g.in[i] * g.win[i];
    kiss_fftr(g.f, g.x, s);
    for (int i = 0; i <= H; i++) { g.mix[0][i][0][0] = s[i].r; g.mix[0][i][0][1] = s[i].i; }
    const int a = g.k, b = g.k ^= 1;
    entry(g.mix, g.cc[a], g.tc[a], g.ic[a], g.enh, g.cc[b], g.tc[b], g.ic[b]);
    for (int i = 0; i <= H; i++) { s[i].r = g.enh[0][i][0][0]; s[i].i = g.enh[0][i][0][1]; }
    kiss_fftri(g.b, s, g.y);
    for (int i = 0; i < H; i++) {
        float v = (g.tail[i] + g.y[i] * g.win[i] / N) * 32768.f;
        g.tail[i] = g.y[H + i] * g.win[H + i] / N;
        out[i] = (int16_t)(v > 32767.f ? 32767.f : v < -32768.f ? -32768.f : v);
    }
    return 0;
}
static void ovq_destroy(void *st) { (void)st; }
