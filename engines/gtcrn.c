/* SPDX-License-Identifier: BSD-3-Clause */
/* GTCRN with its network written by hand for a camera, gtcrn_net.h. 16 kHz only. */
#define OVQ_ENGINE_NAME "gtcrn-16bit"
#include "ovq_host.h"
#include <math.h>
#include "kiss_fftr.h"
#define FFTN 512
#define HOP 256
#include "gtcrn_net.h"
static struct {
    kiss_fftr_cfg f, b;
    float win[FFTN], in[FFTN], tail[HOP], x[FFTN], y[FFTN];
    float re[257], im[257];
    Net net;
} g;
static void *ovq_create(int rate, const OvqConfig *c, int *frame) {
    (void)c;
    if (rate != 16000) return NULL;
    *frame = HOP;
    g.f = kiss_fftr_alloc(FFTN, 0, NULL, NULL);
    g.b = kiss_fftr_alloc(FFTN, 1, NULL, NULL);
    for (int i = 0; i < FFTN; i++) g.win[i] = sinf(3.14159265f * (float)i / FFTN);
    return &g;
}
static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out) {
    (void)st; (void)far;
    kiss_fft_cpx s[HOP + 1];
    memmove(g.in, g.in + HOP, sizeof g.tail);
    for (int i = 0; i < HOP; i++) g.in[HOP + i] = near[i] / 32768.f;
    for (int i = 0; i < FFTN; i++) g.x[i] = g.in[i] * g.win[i];
    kiss_fftr(g.f, g.x, s);
    for (int i = 0; i <= HOP; i++) { g.re[i] = s[i].r; g.im[i] = s[i].i; }
    net_run(&g.net, g.re, g.im);
    for (int i = 0; i <= HOP; i++) { s[i].r = g.re[i]; s[i].i = g.im[i]; }
    kiss_fftri(g.b, s, g.y);
    for (int i = 0; i < HOP; i++) {
        float v = (g.tail[i] + g.y[i] * g.win[i] / FFTN) * 32768.f;
        g.tail[i] = g.y[HOP + i] * g.win[HOP + i] / FFTN;
        out[i] = (int16_t)(v > 32767.f ? 32767.f : v < -32768.f ? -32768.f : v);
    }
    return 0;
}
static void ovq_destroy(void *st) { (void)st; free(g.f); free(g.b); }
