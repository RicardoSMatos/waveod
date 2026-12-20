/*
 * Double-precision math for the capture analysis (capture/fit_rw.h): the same C on the pedal and on the PC, so both
 * give the same bits (there is no libm on the pedal, and a PC's differs). exp, log, sin and cos are the algorithms
 * of fdlibm (e_exp.c, e_log.c, k_sin.c, k_cos.c, e_rem_pio2.c), within an ulp of the correctly rounded value; the
 * argument reduction of sin / cos covers |x| < 2^20 pi / 2 (the analysis' phases stay far below), past it NaN.
 *
 * fdlibm: Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved. Developed at SunSoft, a Sun
 * Microsystems, Inc. business. Permission to use, copy, modify, and distribute this software is freely granted,
 * provided that this notice is preserved.
 */
#pragma once
#include <stdint.h>

static inline double cm_fabs(double x) { return __builtin_fabs(x); }
static inline uint64_t cm_bits(double x) { union { double d; uint64_t u; } v = { x }; return v.u; }
static inline double cm_double(uint64_t u) { union { uint64_t u; double d; } v = { u }; return v.d; }
static inline uint32_t cm_hi(double x) { return (uint32_t)(cm_bits(x) >> 32); }
static inline double cm_with_lo0(double x) { return cm_double(cm_bits(x) & 0xFFFFFFFF00000000ull); }
static inline double cm_scale(double x, int k)            /* x 2^k, k in -1021..1023 */
{
    return x * cm_double((uint64_t)(k + 1023) << 52);
}

/* e^x */
static double cm_exp(double x)
{
    static const double ln2hi = 6.93147180369123816490e-01, ln2lo = 1.90821492927058770002e-10,
                        invln2 = 1.44269504088896338700e+00,
                        P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03,
                        P3 = 6.61375632143793436117e-05, P4 = -1.65339022054652515390e-06,
                        P5 = 4.13813679705723846039e-08;
    if (x != x)
        return x;
    if (x > 709.782712893383973096)
        return cm_double(0x7FF0000000000000ull);
    if (x < -745.13321910194110842)
        return 0.0;
    double hi = 0, lo = 0;
    int k = 0;
    uint32_t hx = cm_hi(x) & 0x7FFFFFFFu;
    if (hx > 0x3FD62E42u) {                     /* |x| > ln2 / 2: x = k ln2 + r */
        k = (int)(invln2 * x + (x < 0 ? -0.5 : 0.5));
        hi = x - k * ln2hi;
        lo = k * ln2lo;
        x = hi - lo;
    } else if (hx < 0x3E300000u) {              /* |x| < 2^-28 */
        return 1.0 + x;
    }
    double t = x * x;
    double c = x - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5))));
    if (k == 0)
        return 1.0 - ((x * c) / (c - 2.0) - x);
    double y = 1.0 - ((lo - (x * c) / (2.0 - c)) - hi);
    if (k >= -1021)
        return cm_scale(y, k);
    return cm_scale(y, k + 1000) * cm_double(0x01700000ull << 32);  /* x 2^-1000 */
}

/* the natural logarithm (x > 0; 0 -> -inf, < 0 -> NaN) */
static double cm_log(double x)
{
    static const double ln2_hi = 6.93147180369123816490e-01, ln2_lo = 1.90821492927058770002e-10,
                        Lg1 = 6.666666666666735130e-01, Lg2 = 3.999999999940941908e-01,
                        Lg3 = 2.857142874366239149e-01, Lg4 = 2.222219843214978396e-01,
                        Lg5 = 1.818357216161805012e-01, Lg6 = 1.531383769920937332e-01,
                        Lg7 = 1.479819860511658591e-01;
    uint64_t ix = cm_bits(x);
    int32_t hx = (int32_t)(ix >> 32);
    uint32_t lx = (uint32_t)ix;
    int k = 0;
    if (hx < 0x00100000) {                      /* x < 2^-1022 */
        if (((hx & 0x7FFFFFFF) | lx) == 0)
            return -cm_double(0x7FF0000000000000ull);
        if (hx < 0)
            return (x - x) / 0.0;
        k -= 54;
        x *= 18014398509481984.0;               /* 2^54: subnormal */
        hx = (int32_t)cm_hi(x);
    }
    if (hx >= 0x7FF00000)
        return x + x;
    k += (hx >> 20) - 1023;
    hx &= 0x000FFFFF;
    int i = (hx + 0x95F64) & 0x100000;
    x = cm_double(((uint64_t)(uint32_t)(hx | (i ^ 0x3FF00000)) << 32) | (cm_bits(x) & 0xFFFFFFFFu));  /* x or x / 2 */
    k += i >> 20;
    double f = x - 1.0;
    double dk = k;
    if ((0x000FFFFF & (2 + hx)) < 3) {          /* |f| < 2^-20 */
        if (f == 0.0)
            return k == 0 ? 0.0 : dk * ln2_hi + dk * ln2_lo;
        double R = f * f * (0.5 - 0.33333333333333333 * f);
        return k == 0 ? f - R : dk * ln2_hi - ((R - dk * ln2_lo) - f);
    }
    double s = f / (2.0 + f), z = s * s, w = z * z;
    int ii = hx - 0x6147A;
    int j = 0x6B851 - hx;
    double t1 = w * (Lg2 + w * (Lg4 + w * Lg6));
    double t2 = z * (Lg1 + w * (Lg3 + w * (Lg5 + w * Lg7)));
    double R = t2 + t1;
    ii |= j;
    if (ii > 0) {
        double hfsq = 0.5 * f * f;
        return k == 0 ? f - (hfsq - s * (hfsq + R)) : dk * ln2_hi - ((hfsq - (s * (hfsq + R) + dk * ln2_lo)) - f);
    }
    return k == 0 ? f - s * (f - R) : dk * ln2_hi - ((s * (f - R) - dk * ln2_lo) - f);
}

/* log10 as the original's library computes it: ln x times log10 e */
static double cm_log10(double x) { return cm_log(x) * 4.34294481903251816668e-01; }

/* sin, cos of y = yh + yl, |y| <= pi/4 */
static double cm_ksin(double x, double y)
{
    static const double S1 = -1.66666666666666324348e-01, S2 = 8.33333333332248946124e-03,
                        S3 = -1.98412698298579493134e-04, S4 = 2.75573137070700676789e-06,
                        S5 = -2.50507602534068634195e-08, S6 = 1.58969099521155010221e-10;
    double z = x * x, v = z * x;
    double r = S2 + z * (S3 + z * (S4 + z * (S5 + z * S6)));
    return x - ((z * (0.5 * y - v * r) - y) - v * S1);
}

static double cm_kcos(double x, double y)
{
    static const double C1 = 4.16666666666666019037e-02, C2 = -1.38888888888741095749e-03,
                        C3 = 2.48015872894767294178e-05, C4 = -2.75573143513906633035e-07,
                        C5 = 2.08757232129817482790e-09, C6 = -1.13596475577881948265e-11;
    double z = x * x, w = z * z;
    double r = z * (C1 + z * (C2 + z * C3)) + w * w * (C4 + z * (C5 + z * C6));
    double hz = 0.5 * z, ww = 1.0 - hz;
    return ww + (((1.0 - ww) - hz) + (z * r - x * y));
}

/* x = n pi/2 + y[0] + y[1], |x| < 2^20 pi/2 (Cody-Waite in three parts); returns n, or 0 with y = NaN past it */
static int cm_rem_pio2(double x, double *y)
{
    static const double invpio2 = 6.36619772367581382433e-01,
                        pio2_1 = 1.57079632673412561417e+00, pio2_1t = 6.07710050650619224932e-11,
                        pio2_2 = 6.07710050630396597660e-11, pio2_2t = 2.02226624879595063154e-21,
                        pio2_3 = 2.02226624871116645580e-21, pio2_3t = 8.47842766036889956997e-32;
    uint32_t ix = cm_hi(x) & 0x7FFFFFFFu;
    if (ix > 0x413921FBu) {
        y[0] = y[1] = (x - x) / 0.0;
        return 0;
    }
    double t = x < 0 ? -x : x;
    int n = (int)(t * invpio2 + 0.5);
    double fn = n;
    double r = t - fn * pio2_1, w = fn * pio2_1t;
    int j = (int)(ix >> 20);
    y[0] = r - w;
    int i = j - (int)((cm_hi(y[0]) >> 20) & 0x7FF);
    if (i > 16) {                               /* second iteration: 118 bits */
        double t2 = r;
        w = fn * pio2_2;
        r = t2 - w;
        w = fn * pio2_2t - ((t2 - r) - w);
        y[0] = r - w;
        i = j - (int)((cm_hi(y[0]) >> 20) & 0x7FF);
        if (i > 49) {                           /* third: 151 bits */
            t2 = r;
            w = fn * pio2_3;
            r = t2 - w;
            w = fn * pio2_3t - ((t2 - r) - w);
            y[0] = r - w;
        }
    }
    y[1] = (r - y[0]) - w;
    if (x < 0) {
        y[0] = -y[0];
        y[1] = -y[1];
        return -n;
    }
    return n;
}

static double cm_sin(double x)
{
    uint32_t ix = cm_hi(x) & 0x7FFFFFFFu;
    if (ix <= 0x3FE921FBu)
        return ix < 0x3E400000u ? x : cm_ksin(x, 0.0);
    if (ix >= 0x7FF00000u)
        return x - x;
    double y[2];
    switch (cm_rem_pio2(x, y) & 3) {
    case 0: return cm_ksin(y[0], y[1]);
    case 1: return cm_kcos(y[0], y[1]);
    case 2: return -cm_ksin(y[0], y[1]);
    default: return -cm_kcos(y[0], y[1]);
    }
}

static double cm_cos(double x)
{
    uint32_t ix = cm_hi(x) & 0x7FFFFFFFu;
    if (ix <= 0x3FE921FBu)
        return ix < 0x3E46A09Eu ? 1.0 : cm_kcos(x, 0.0);
    if (ix >= 0x7FF00000u)
        return x - x;
    double y[2];
    switch (cm_rem_pio2(x, y) & 3) {
    case 0: return cm_kcos(y[0], y[1]);
    case 1: return -cm_ksin(y[0], y[1]);
    case 2: return -cm_kcos(y[0], y[1]);
    default: return cm_ksin(y[0], y[1]);
    }
}

static inline double cm_sqrt(double x) { return __builtin_sqrt(x); }
static inline double cm_floor(double x) { return __builtin_floor(x); }
static inline double cm_ceil(double x) { return __builtin_ceil(x); }
