/*
 * Clone Fast's model (clone_fast.c) played over a whole signal, for the capture's tuning (capture/fit_tune.c): the
 * clone without IR 2 and the knobs,
 *
 *     x -> IIR in -> FIR A -> saturation (4x oversampled) -> IIR out -> z
 *
 * with the block's own code (in the firmware the one copy, in the ITCM), so the tuning scores what the Clone slot
 * will play. From rest at each clone_fast_play_init; blocks of 64 samples, the last one padded with zeros.
 */
#pragma once
#include <stdint.h>

#define CLONE_FAST_PLAY_TAPS 256        /* FIR A's taps at most */

/* the bytes a player takes (any alignment: it aligns itself) */
uint32_t clone_fast_play_size(void);

/* p set up from rest: iir_in, iir_out the biquads b0, b1, b2, a1, a2 (fit.h's struct fit_iir), FIR A fir_a[len_a]
   (len_a <= CLONE_FAST_PLAY_TAPS), the saturation sat = A+, A-, k+, k-; -1: an IIR not a stable biquad (the block
   plays such a capture silent) */
int clone_fast_play_init(void *p, const double *iir_in, const float *fir_a, int len_a, const float *sat,
                         const double *iir_out);

/* z[0..n) = x[0..n) through the model; z may be x */
void clone_fast_play(void *p, const float *x, float *z, int n);
