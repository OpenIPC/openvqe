/* SPDX-License-Identifier: BSD-3-Clause
 *
 * OpenVQE: echo cancellation and noise reduction for one microphone and one
 * speaker. The caller supplies the memory; nothing is allocated. */
#ifndef OPENVQE_H
#define OPENVQE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int rate;             /* 8000 or 16000 */
    int aec;              /* cancel the speaker's echo */
    int aec_tail_ms;      /* length of echo path modelled, after the delay */
    int aec_max_delay_ms; /* how far to look for the echo; 0: do not look */
    int aec_suppress_db;  /* most taken off the echo the filter leaves */
    int ns;               /* reduce steady noise */
    int ns_suppress_db;   /* most taken off the noise */
} OpenVqeConfig;

typedef struct OpenVqe OpenVqe;

void openvqe_defaults(OpenVqeConfig *c, int rate);
/* Bytes openvqe_init() needs, or 0 if the configuration is not usable. */
size_t openvqe_size(const OpenVqeConfig *c);
/* mem: openvqe_size() bytes, aligned to 16. */
OpenVqe *openvqe_init(void *mem, const OpenVqeConfig *c);
/* Samples per call: 8 ms. */
int openvqe_frame(const OpenVqe *v);
/* far may be NULL when nothing plays. out may be near. The output is one
 * frame later than the input. */
void openvqe_process(OpenVqe *v, const int16_t *near, const int16_t *far, int16_t *out);
/* The echo delay in use, in ms, or -1 before one is found. */
int openvqe_delay_ms(const OpenVqe *v);

#ifdef __cplusplus
}
#endif
#endif
