/* SPDX-License-Identifier: BSD-3-Clause
 * RNNoise. It runs at 48 kHz only, so 8 and 16 kHz are resampled up and back
 * with SpeexDSP's resampler; the cost and the delay of that are counted. */
#define OVQ_ENGINE_NAME OVQ_RNN
#include "ovq_host.h"
#include <rnnoise.h>
#include <speex/speex_resampler.h>

typedef struct { DenoiseState *d; SpeexResamplerState *up, *down; int n; } St;
static void *ovq_create(int rate, const OvqConfig *c, int *frame) {
    static St s;
    int e = 0;
    (void)c; (void)ovq_int;
    if (48000 % rate) return NULL;
    *frame = s.n = rate / 100;
    s.d = rnnoise_create(NULL);
    if (rate != 48000) {
        s.up = speex_resampler_init(1, (spx_uint32_t)rate, 48000, 3, &e);
        s.down = speex_resampler_init(1, 48000, (spx_uint32_t)rate, 3, &e);
    }
    return s.d && !e ? &s : NULL;
}
static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out) {
    St *s = st;
    float x[480];
    int16_t w[480];
    (void)far;
    spx_uint32_t in = (spx_uint32_t)s->n, on = 480;
    if (s->up) speex_resampler_process_int(s->up, 0, near, &in, w, &on);
    else memcpy(w, near, sizeof w);
    for (int i = 0; i < 480; i++) x[i] = w[i];
    rnnoise_process_frame(s->d, x, x);
    for (int i = 0; i < 480; i++) w[i] = (int16_t)(x[i] > 32767 ? 32767 : x[i] < -32768 ? -32768 : x[i]);
    in = 480; on = (spx_uint32_t)s->n;
    if (s->down) speex_resampler_process_int(s->down, 0, w, &in, out, &on);
    else memcpy(out, w, sizeof w);
    return on == (spx_uint32_t)s->n ? 0 : -1;
}
static void ovq_destroy(void *st) { rnnoise_destroy(((St *)st)->d); }
