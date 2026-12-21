/*
 * The capture analysis' parts (capture/fit.h): the state they share and the functions one file gives another.
 *
 * Bit-exact by construction: every float and double operation is written in the order it has to run (sums of many
 * terms included: the recordings run to 2.2 million samples, where a float sum's order shows), with no contraction
 * into fused multiply-adds (-ffp-contract=off), the float library of capture/fit_math.c and the FFTs of
 * capture/fit_fft.c. Saturating conversions (sat32) wherever a value from the data becomes an integer, so a NaN or a
 * huge value converts the same on the pedal and on a PC.
 */
#pragma once
#include <string.h>
#include "capture/fit.h"
#include "capture/fit_fft.h"
#include "capture/fit_math.h"

/* the analysis' next step done: fit_progress told (fit.c) */
void fit_step(void);
int fit_report(int stage, int done, int total);    /* fit_progress through here: nonzero once it asked to stop */
void fit_poll(void);                                /* fit_report again when 100 ms went by (fit_clock) */
int fit_stopped(void);

#define FIT_MEL_N 512                   /* the points of the mel grid the refinement scores its passes on */

/* the analysis' state */
struct fit {
    /* the settings and the sizes for them (fit.c, fit_setup) */
    float fs;                           /* the sample rate */
    int nocab;                          /* 1: the target has no cabinet */
    int len_a, len_b;                   /* FIR A's and FIR B's lengths: 128, and 512 (no cabinet) or 2048 at 44.1 kHz */
    int nfft, nbins;                    /* the spectra's FFT length (2048 at 44.1 kHz) and its bins, nfft / 2 + 1 */
    int seg_len;                        /* the spectra's segments, round(fs / 8) samples */
    float inv_nyq;                      /* 1 / (fs / 2) */
    float mel_hz[FIT_MEL_N];            /* 512 points evenly spaced in mel from 80 Hz to 10 kHz, in Hz */
    /* the clone being fitted */
    struct fit_iir iir_in, iir_out;     /* the input and output IIRs */
    float sat[4];                       /* the saturation: A+, A-, k+, k- (the ramp stage's) */
    float *fir_a, *fir_b;               /* FIR A (len_a taps, before the saturator) and FIR B (len_b, after it) */
    struct fit_fft fft;                 /* the FFTs' tables and work arrays */
};

/* ---- fit_dsp.c: sums, filters, spectra */

/* x[0] + ... + x[n - 1]: the even and the odd samples in two sums (each itself in two partial sums), then the last if
   n is odd */
float fit_sum_pairs(const float *x, int n);

/* out = in through the biquad c (direct form II, in double, the signal scaled by 1000 in and 1/1000 out), from rest;
   in may be out */
void fit_iir_run(const struct fit_iir *c, const float *in, float *out, int n);

/* out[0..n) = x filtered by h[len] (len <= 2048) from rest, by FFT; out may be x */
void fit_fir_apply(struct fit *f, const float *h, int len, const float *x, int n, float *out);

/* out[i] = the line through the points (xs, ys) (xs rising, n >= 2) at q[i], i < m */
void fit_interp_linear(const float *xs, int n, const float *ys, const float *q, int m, float *out);

/* a geometric [1 2 1] / 4 smoothing in place of a magnitude spectrum's bins below hz */
void fit_spectrum_smooth(const struct fit *ft, float *p, int n, float hz);

/* out[0..len) = the minimum-phase impulse response with the magnitude spectrum mag[0..n) (bins 0 .. Nyquist) */
void fit_min_phase_ir(const float *mag, int n, float *out, int len);

/* ---- fit_smooth.c: smoothing of spectra */

/* y[0..count) = x smoothed by a Gaussian moving average `width` taps wide; x may be y */
void fit_smooth_gauss(const float *x, float *y, int count, int width);

/* the magnitude spectrum mag at the frequencies f[n] -> out[m] at m evenly spaced frequencies (into out_f), smoothed
   on a mel scale in dB */
void fit_smooth_mel(const float *mag, const float *f, int n, int m, int smooth, float *out, float *out_f);

/* ---- fit_spectrum.c: the transfer function */

/* mag[nbins] = |H| from x to y (n samples each) by Welch's method, freq[nbins] = the bins' frequencies */
void fit_transfer(struct fit *f, const float *x, const float *y, int n, float *mag, float *freq);

/* ---- fit_model.c: the clone */

/* out[0..n) = in through the saturator at 4x (between the 4x resamplers) with f's saturation, from rest; in may be
   out */
void fit_model_nonlinear(const struct fit *f, const float *in, int n, float *out);

/* the same with the exponentials in float alone (fit_tune: about twice as quick on the pedal; the result differs by
   a few parts in 1e7) */
void fit_model_nonlinear_fast(const struct fit *f, const float *in, int n, float *out);

/* the clone without its FIRs played on x[n], then its transfer function to ref into mag[nbins] */
void fit_model_response(struct fit *f, const float *x, const float *ref, int n, float *mag);

/* ---- the stages */

/* fit_ramp.c: the saturation A+, A-, k+, k- from the ramp (sent, ret: its n samples) */
void fit_ramp(const float *sent, const float *ret, int n, float fs, float *sat);

/* fit_match.c: the sweep's |H| (mag), the noise's over it (ratio) and the bins' frequencies */
void fit_match_sweep(struct fit *f, const float *x, const float *rec, int n, const float *noise_mag, float *ratio,
                     float *mag, float *freqs);

/* fit_refine.c: FIR A and FIR B from one part of the signal (passes passes) */
void fit_refine(struct fit *f, const float *x, const float *ref, int n, int passes, float *a_mag, float *b_mag,
                float *freqs, const float *ones, const float *taper);
