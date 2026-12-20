/*
 * Math for the capture analysis: the same C on the pedal and on the PC, so both give the same bits (there is no libm
 * on the pedal, and a PC's differs).
 *
 * Double precision (cm_exp, cm_log, cm_log10, cm_sin, cm_cos): the algorithms of fdlibm (e_exp.c, e_log.c, k_sin.c,
 * k_cos.c, e_rem_pio2.c), within an ulp of the correctly rounded value; the argument reduction of sin / cos covers
 * |x| < 2^20 pi / 2 (the analysis' phases stay far below), past it NaN.
 *
 * Single precision (cm_expf, cm_powf, cm_log10f, cm_cosf): computed in double by short polynomials and rounded to
 * float, about an ulp from the correctly rounded value. Their exact results are part of what the analysis gives:
 * keep them as they are.
 *
 * fdlibm: Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved. Developed at SunSoft, a Sun
 * Microsystems, Inc. business. Permission to use, copy, modify, and distribute this software is freely granted,
 * provided that this notice is preserved.
 */
#pragma once
#include <stdint.h>

/* ------------------------------------------------------------------ bits and conversions */

static inline uint64_t cm_bits(double x) { union { double d; uint64_t u; } v = { x }; return v.u; }
static inline double cm_double(uint64_t u) { union { uint64_t u; double d; } v = { u }; return v.d; }
static inline uint32_t cm_fbits(float x) { union { float f; uint32_t u; } v = { x }; return v.u; }
static inline uint32_t cm_hi(double x) { return (uint32_t)(cm_bits(x) >> 32); }

/* a double to int32 rounded toward zero, saturating at the ends and 0 for a NaN: what the pedal's FPU gives for a C
   cast, where a PC's gives INT32_MIN for anything out of range; the analysis converts with it wherever the value comes
   from the data */
static inline int32_t sat32(double v)
{
    return v >= 2147483647.0 ? 0x7fffffff : v <= -2147483648.0 ? (int32_t)0x80000000 : v != v ? 0 : (int32_t)v;
}

/* x / d as x times inv_d (1/d rounded to float), then one correction step: how the analysis divides by a constant
   (its results depend on these exact bits, which can differ from a plain division's in the last place) */
static inline float div_refined(float x, float d, float inv_d)
{
    float q = x * inv_d;
    int bad = !__builtin_isfinite(q);
    float e = q * d;
    if (!bad) {
        e = e - x;
        bad = !__builtin_isfinite(e);
    }
    e = e * inv_d;
    if (!bad)
        q = q - e;
    return q;
}

static inline double cm_fabs(double x) { return __builtin_fabs(x); }
static inline double cm_sqrt(double x) { return __builtin_sqrt(x); }
static inline double cm_floor(double x) { return __builtin_floor(x); }
static inline double cm_ceil(double x) { return __builtin_ceil(x); }

/* ------------------------------------------------------------------ double precision (fit_math.c) */

double cm_exp(double x);                /* e^x */
double cm_log(double x);                /* ln x (x > 0; 0 -> -inf, < 0 -> NaN) */
double cm_log10(double x);              /* ln x times log10 e */
double cm_sin(double x);
double cm_cos(double x);

/* ------------------------------------------------------------------ single precision (fit_math.c) */

float cm_expf(float a);
float cm_powf(float a, float b);        /* a^b; 0^b: 0 (b > 0) or 1e30; a < 0: only for a whole b, else 0 */
float cm_log10f(float a);               /* a <= 0 (and NaN): -1e30 */
float cm_cosf(float a);
