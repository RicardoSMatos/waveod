/*
 * FFTs for the capture analysis: radix-2, in double inside, on float data. n a power of two up to FIT_FFT_MAX.
 */
#pragma once
#include <stdint.h>

#define FIT_FFT_MAX 2048

struct fit_fft {
    double re[FIT_FFT_MAX], im[FIT_FFT_MAX];            /* the work arrays */
    double c[FIT_FFT_MAX / 2], s[FIT_FFT_MAX / 2];      /* cos, sin (2 pi j / FIT_FFT_MAX) */
};

/* the twiddle table */
void fit_fft_init(struct fit_fft *t);

/* the complex FFT of re[n], im[n] in place; inverse: the inverse FFT, scaled by 1/n */
void fit_fft_complex(struct fit_fft *t, float *re, float *im, int n, int inverse);

/* the FFT of the real in[n]: bins 0 .. n/2, re/im interleaved in out[n + 2] */
void fit_fft_real(struct fit_fft *t, const float *in, float *out, int n);
