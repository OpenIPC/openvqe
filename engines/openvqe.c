/* SPDX-License-Identifier: BSD-3-Clause
 *   aec=0|1  aec_tail_ms  aec_max_delay_ms  aec_db   ns=0|1  ns_db
 *   hpf_hz   agc=0|1  agc_target_db  agc_max_db
 * Here echo, high-pass and gain control are off unless asked for. */
#ifdef OVQ_FIXED
#define OVQ_ENGINE_NAME "openvqe-fixed"
#else
#define OVQ_ENGINE_NAME "openvqe"
#endif
#include "ovq_host.h"
#include "openvqe.h"
static void *ovq_create(int rate, const OvqConfig *c, int *frame) {
    OpenVqeConfig k;
    openvqe_defaults(&k, rate);
    k.aec = ovq_int(c, "aec", 0);
    k.aec_tail_ms = ovq_int(c, "aec_tail_ms", k.aec_tail_ms);
    k.aec_max_delay_ms = ovq_int(c, "aec_max_delay_ms", k.aec_max_delay_ms);
    k.aec_suppress_db = ovq_int(c, "aec_db", k.aec_suppress_db);
    k.ns = ovq_int(c, "ns", 1);
    k.ns_suppress_db = ovq_int(c, "ns_db", k.ns_suppress_db);
    k.hpf_hz = ovq_int(c, "hpf_hz", 0);
    k.agc = ovq_int(c, "agc", 0);
    k.agc_target_db = ovq_int(c, "agc_target_db", k.agc_target_db);
    k.agc_max_db = ovq_int(c, "agc_max_db", k.agc_max_db);
    const size_t n = openvqe_size(&k);
    if (!n) return NULL; /* reported as a rate or setting it cannot run */
    void *mem = malloc(n);
    if (!mem) { fprintf(stderr, "openvqe: no memory for %zu bytes\n", n); exit(1); }
    OpenVqe *v = openvqe_init(mem, &k);
    *frame = openvqe_frame(v);
    return v;
}
static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out) {
    openvqe_process(st, near, far, out);
    return 0;
}
static void ovq_destroy(void *st) {
    if (getenv("OVQ_DEBUG")) fprintf(stderr, "delay %d ms\n", openvqe_delay_ms(st));
    free(st);
}
