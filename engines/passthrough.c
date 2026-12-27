/* SPDX-License-Identifier: BSD-3-Clause
 * The microphone, untouched: the floor every score is read against. */
#define OVQ_ENGINE_NAME "passthrough"
#include "ovq_host.h"

static int frame_len;
static void *ovq_create(int rate, const OvqConfig *cfg, int *frame) {
    (void)cfg; (void)ovq_int;
    *frame = frame_len = rate / 100;
    return &frame_len;
}
static int ovq_process(void *st, const int16_t *near, const int16_t *far, int16_t *out) {
    (void)far;
    memcpy(out, near, (size_t)*(int *)st * 2);
    return 0;
}
static void ovq_destroy(void *st) { (void)st; }
