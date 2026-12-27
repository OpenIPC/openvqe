/* SPDX-License-Identifier: BSD-3-Clause
 * SpeexDSP: echo canceller and preprocessor (noise, gain, residual echo).
 * Built twice, FLOATING_POINT and FIXED_POINT. */
#ifndef OVQ_ENGINE_NAME
#define OVQ_ENGINE_NAME "speexdsp"
#endif
#include "ovq_host.h"
#include <speex/speex_echo.h>
#include <speex/speex_preprocess.h>

typedef struct { SpeexEchoState *echo; SpeexPreprocessState *pre; } St;

static void *ovq_create(int rate, const OvqConfig *c, int *frame) {
    static St s;
    /* the preprocessor wants 10-20 ms, and the canceller an FFT-friendly size */
    *frame = rate / 1000 * 16;
    s.pre = speex_preprocess_state_init(*frame, rate);
    int ns = ovq_int(c, "ns", 1), agc = ovq_int(c, "agc", 0), v;
    speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_DENOISE, &ns);
    v = -ovq_int(c, "ns_db", 15);
    speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_NOISE_SUPPRESS, &v);
    speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_AGC, &agc);
#ifndef FIXED_POINT
    if (agc) {
        float lvl = (float)ovq_int(c, "agc_level", 8000);
        speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_AGC_LEVEL, &lvl);
        v = ovq_int(c, "agc_max_db", 20);
        speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_AGC_MAX_GAIN, &v);
    }
#endif
    if (ovq_int(c, "aec", 0)) {
        s.echo = speex_echo_state_init(*frame, rate / 1000 * ovq_int(c, "aec_tail_ms", 128));
        speex_echo_ctl(s.echo, SPEEX_ECHO_SET_SAMPLING_RATE, &rate);
        speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_ECHO_STATE, s.echo);
        v = -ovq_int(c, "echo_db", 40);
        speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_ECHO_SUPPRESS, &v);
        v = -ovq_int(c, "echo_active_db", 15);
        speex_preprocess_ctl(s.pre, SPEEX_PREPROCESS_SET_ECHO_SUPPRESS_ACTIVE, &v);
    }
    return &s;
}
static int flen(St *s) { int n; speex_preprocess_ctl(s->pre, SPEEX_PREPROCESS_GET_PSD_SIZE, &n); return n; }
static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out) {
    St *s = st;
    if (s->echo) speex_echo_cancellation(s->echo, near, far, out);
    else memcpy(out, near, (size_t)flen(s) * 2);
    speex_preprocess_run(s->pre, out);
    return 0;
}
static void ovq_destroy(void *st) {
    St *s = st;
    if (s->echo) speex_echo_state_destroy(s->echo);
    speex_preprocess_state_destroy(s->pre);
}
