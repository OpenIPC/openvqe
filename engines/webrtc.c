/* SPDX-License-Identifier: BSD-3-Clause
 * The C cores of WebRTC's older audio processing: AEC (float) or AECM
 * (fixed), NS (float) or NSX (fixed), and the legacy digital AGC.
 *
 *   aec=0|aec|aecm   ns=0|float|fixed   agc=0|1
 */
#define OVQ_ENGINE_NAME "webrtc"
#include "ovq_host.h"
#include "webrtc/modules/audio_processing/aec/include/echo_cancellation.h"
#include "webrtc/modules/audio_processing/aecm/include/echo_control_mobile.h"
#include "webrtc/modules/audio_processing/agc/legacy/gain_control.h"
#include "webrtc/modules/audio_processing/ns/include/noise_suppression.h"
#include "webrtc/modules/audio_processing/ns/include/noise_suppression_x.h"

typedef struct { void *aec, *aecm, *agc; NsHandle *ns; NsxHandle *nsx; int n, delay; int32_t mic_level; } St;

static void *ovq_create(int rate, const OvqConfig *c, int *frame) {
    static St s;
    if (rate != 8000 && rate != 16000) return NULL;
    *frame = s.n = rate / 100;
    s.delay = ovq_int(c, "delay_ms", 0);
    const char *aec = ovq_str(c, "aec", "0"), *ns = ovq_str(c, "ns", "float");
    if (!strcmp(aec, "aec")) {
        if (!(s.aec = WebRtcAec_Create()) || WebRtcAec_Init(s.aec, rate, rate)) return NULL;
        AecConfig k = {(int16_t)ovq_int(c, "aec_level", kAecNlpModerate), kAecFalse, kAecFalse, kAecFalse};
        WebRtcAec_set_config(s.aec, k);
    } else if (!strcmp(aec, "aecm")) {
        if (!(s.aecm = WebRtcAecm_Create()) || WebRtcAecm_Init(s.aecm, rate)) return NULL;
        AecmConfig k = {AecmTrue, (int16_t)ovq_int(c, "aec_level", 3)};
        WebRtcAecm_set_config(s.aecm, k);
    }
    if (!strcmp(ns, "float")) {
        if (!(s.ns = WebRtcNs_Create()) || WebRtcNs_Init(s.ns, (uint32_t)rate)) return NULL;
        WebRtcNs_set_policy(s.ns, ovq_int(c, "ns_level", 2));
    } else if (!strcmp(ns, "fixed")) {
        if (!(s.nsx = WebRtcNsx_Create()) || WebRtcNsx_Init(s.nsx, (uint32_t)rate)) return NULL;
        WebRtcNsx_set_policy(s.nsx, ovq_int(c, "ns_level", 2));
    }
    if (ovq_int(c, "agc", 0)) {
        if (!(s.agc = WebRtcAgc_Create()) || WebRtcAgc_Init(s.agc, 0, 255, kAgcModeAdaptiveDigital, (uint32_t)rate)) return NULL;
        WebRtcAgcConfig k = {(int16_t)ovq_int(c, "agc_target", 3), (int16_t)ovq_int(c, "agc_gain", 9), kAgcTrue};
        WebRtcAgc_set_config(s.agc, k);
        s.mic_level = 127;
    }
    return &s;
}

static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out) {
    St *s = st;
    size_t n = (size_t)s->n;
    int16_t x[160], y[160];
    float a[160], b[160], *pa = a, *pb = b;
    memcpy(x, near, n * 2);
    if (s->aec) {
        for (size_t i = 0; i < n; i++) a[i] = far[i];
        if (WebRtcAec_BufferFarend(s->aec, a, n)) return -1;
        for (size_t i = 0; i < n; i++) a[i] = x[i];
        const float *in = a;
        WebRtcAec_Process(s->aec, &in, 1, &pb, n, (int16_t)s->delay, 0);
        for (size_t i = 0; i < n; i++) x[i] = (int16_t)(b[i] > 32767 ? 32767 : b[i] < -32768 ? -32768 : b[i]);
    } else if (s->aecm) {
        if (WebRtcAecm_BufferFarend(s->aecm, far, n)) return -1;
        WebRtcAecm_Process(s->aecm, x, NULL, y, n, (int16_t)s->delay);
        memcpy(x, y, n * 2);
    }
    if (s->ns) {
        for (size_t i = 0; i < n; i++) a[i] = x[i];
        const float *in = a;
        WebRtcNs_Analyze(s->ns, a);
        WebRtcNs_Process(s->ns, &in, 1, &pb);
        for (size_t i = 0; i < n; i++) x[i] = (int16_t)(b[i] > 32767 ? 32767 : b[i] < -32768 ? -32768 : b[i]);
    } else if (s->nsx) {
        const int16_t *in = x;
        int16_t *o = y;
        WebRtcNsx_Process(s->nsx, &in, 1, &o);
        memcpy(x, y, n * 2);
    }
    if (s->agc) {
        int16_t *o = y, *in = x;
        int32_t lvl = 0;
        uint8_t sat;
        WebRtcAgc_VirtualMic(s->agc, &in, 1, n, s->mic_level, &lvl);
        if (WebRtcAgc_Process(s->agc, (const int16_t *const *)&in, 1, n, &o, lvl, &s->mic_level, 0, &sat)) return -1;
        memcpy(x, y, n * 2);
    }
    (void)pa;
    memcpy(out, x, n * 2);
    return 0;
}
static void ovq_destroy(void *st) { (void)st; }
