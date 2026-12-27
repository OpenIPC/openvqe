/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef OVQ_FFT_H
#define OVQ_FFT_H
#define OVQ_NMAX 256
typedef struct { float r, i; } cpx;
/* w: the twiddles of every pass, 6 for each quarter of a butterfly row */
typedef struct { int n; float w[OVQ_NMAX], rr[OVQ_NMAX / 4 + 1], ri[OVQ_NMAX / 4 + 1]; } Fft;
/* n: a power of two up to OVQ_NMAX. n / 2 + 1 bins. */
void fft_init(Fft *f, int n);
void fft_fwd(const Fft *f, const float *x, cpx *X);
void fft_inv(const Fft *f, const cpx *X, float *x); /* scaled: inv(fwd(x)) == x */
#endif
