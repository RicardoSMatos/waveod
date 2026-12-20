/*
 * The capture analysis' first stage, the ramp. The test signal's first 5 s are a 300 Hz sine whose level ramps from
 * -60 to 0 dB. Sent through the target, the ramp shows its static curve: for each 0.1 s block, the input's peak
 * against the output's maximum and minimum. The stage fits the clone's saturation to that curve,
 *
 *     y =  A+ (1 - exp(-k+ x))    for x > 0
 *     y = -A- (1 - exp( k- x))    otherwise,
 *
 * and leaves A+, A-, k+, k- in sat[0..3]:
 *   1. the blocks: blk = (float)(0.1 x fs) samples (a float: block b covers samples trunc(b blk) .. trunc((b+1) blk)
 *      - 1), nb = floor(n / blk) of them (the rest of the ramp unused). Per block: P = the input's peak |x|, Q = the
 *      output's maximum, R = its minimum (all three start at 0, so Q >= 0 >= R);
 *   2. A+ = the largest Q, A- = the largest -R (the output's peaks, at the loud end of the ramp);
 *   3. the quiet blocks: n+ = 1 + the first block whose Q reaches A+ / 2, n- = 1 + the first whose R falls to -A- / 2
 *      (0 if none: then the fit below is 0 / 0);
 *   4. k+ and k- by least squares on those blocks: near 0 the curve is y = A k x, so the slope through the origin
 *      sum(x y) / sum(x x), in double, over P against Q (n+ blocks) and P against -R (n- blocks), divided by A;
 *   5. k+ refined: the scales s = 0.8, 0.85 .. 1.2 (the steps in double, s rounded to float each time), each scoring
 *      the squared error of the whole curve (step 6) with k+ s and the first k-; k+ times the best s (the last of
 *      equal errors; 1 if every error is NaN);
 *   6. the curve for the scoring: the 2 nb points (x, y) = (-P, R) from the loudest block down, then (P, Q) from the
 *      quietest up; the model in float with the float library's expf;
 *   7. k- refined the same way, with the refined k+ fixed.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* the least-squares sums over i < n of x[i]^2 and x[i] y[i], in double (each product exact): two lanes (the
   even-numbered points and the odd-numbered ones, each summed in turn), the lanes added, then the last point if n is
   odd */
static void ramp_sums_pairs(const float *x, const float *y, int n, double *sxx, double *sxy)
{
    double xx[2] = { 0.0, 0.0 }, xy[2] = { 0.0, 0.0 };
    for (int i = 0; i < (n & ~1); i++) {
        int lane = i & 1;
        xx[lane] = xx[lane] + (double)x[i] * (double)x[i];
        xy[lane] = xy[lane] + (double)y[i] * (double)x[i];
    }
    double s_xx = xx[0] + xx[1], s_xy = xy[0] + xy[1];
    if (n & 1) {
        s_xx = s_xx + (double)x[n - 1] * (double)x[n - 1];
        s_xy = s_xy + (double)y[n - 1] * (double)x[n - 1];
    }
    *sxx = s_xx;
    *sxy = s_xy;
}

/* the same sums with y negated (the negative side's -R against P), one point after another */
static void ramp_sums_neg(const float *x, const float *y, int n, double *sxx, double *sxy)
{
    double s_xx = 0.0, s_xy = 0.0;
    for (int i = 0; i < n; i++) {
        s_xy = s_xy + -(double)y[i] * (double)x[i];
        s_xx = s_xx + (double)x[i] * (double)x[i];
    }
    *sxx = s_xx;
    *sxy = s_xy;
}

/* the squared error of the curve's n points (x, y) against the model a_pos (1 - exp(e_pos x)) for x > 0,
   a_neg (1 - exp(e_neg x)) otherwise (a_neg = -A-), summed in float in order */
static float ramp_sq_error(const float *x, const float *y, int n, float a_pos, float e_pos, float a_neg, float e_neg)
{
    float err = 0.0f;
    for (int j = 0; j < n; j++) {
        float m = 0.0f < x[j] ? a_pos * (1.0f - cm_expf(e_pos * x[j])) : a_neg * (1.0f - cm_expf(e_neg * x[j]));
        float d = y[j] - m;
        err = d * d + err;
    }
    return err;
}

#define RAMP_ERR_MAX 3.40282347e38f     /* FLT_MAX: the grid searches' first best error */

/* a / b, divided by the FPU at run time. With no quiet blocks (a silent recording) the slope is 0 / 0: the NaN then
   comes from the FPU, whose sign differs between processors (negative on x86, positive on the pedal's), and it ends
   up in the record (which the analysis then rejects as not finite: FIT_NOT_FINITE). The volatile keeps a compiler
   that proves the zeros on some path from folding the division to a NaN of its own, so a build gives its processor's
   NaN however it is optimised. */
static double ramp_div(double a, double b)
{
    volatile double den = b;
    return a / den;
}

void fit_ramp(const float *sent, const float *ret, int n, float fs, float *sat)
{
    /* 1. the blocks */
    float blk = (float)(0.1 * (double)fs);
    int nb = sat32(__builtin_floorf((float)n / blk));
    float *peaks = fit_alloc((uint32_t)nb * 12u);
    memset(peaks, 0, (size_t)((uint32_t)nb * 12u));
    float *in_pk = peaks, *out_max = peaks + nb, *out_min = peaks + 2 * nb;

    /* 2. per block the input's peak, the output's max and min; A+ / A- the largest max / -min */
    float a_pos = 0.0f, a_neg = 0.0f;
    for (int b = 0; b < nb; b++) {
        int end = sat32((float)(b + 1) * blk), start = sat32((float)b * blk);
        for (int j = start; j < end; j++) {
            float a = (float)cm_fabs((double)sent[j]);
            if (in_pk[b] < a)
                in_pk[b] = a;
            float y = ret[j];
            if (out_max[b] < y)
                out_max[b] = y;
            if (y < out_min[b])
                out_min[b] = y;
        }
        if (a_pos < out_max[b])
            a_pos = out_max[b];
        float m = -out_min[b];
        if (a_neg < m)
            a_neg = m;
    }

    /* 6. the curve: x = -P / P, y = R / Q, from the most negative input to the most positive */
    float *curve = fit_alloc((uint32_t)nb * 16u);
    int npts = 2 * nb;
    float *cx = curve, *cy = curve + npts;
    for (int k = 0; k < nb; k++) {
        cx[k] = -in_pk[nb - 1 - k];
        cx[nb + k] = in_pk[k];
        cy[k] = out_min[nb - 1 - k];
        cy[nb + k] = out_max[k];
    }

    /* 3. the quiet blocks: up to and including the first at half the peak */
    double half = 0.5 * (double)a_pos;
    int n_pos = 0;
    for (int i = 0; i < nb; i++)
        if (half <= (double)out_max[i]) {
            n_pos = i + 1;
            break;
        }
    double neg_half = -0.5 * (double)a_neg;
    int n_neg = 0;
    for (int i = 0; i < nb; i++)
        if ((double)out_min[i] <= neg_half) {
            n_neg = i + 1;
            break;
        }

    /* 4. the slopes through the origin, then k = slope / A */
    double sxx, sxy;
    ramp_sums_pairs(in_pk, out_max, n_pos, &sxx, &sxy);
    double slope_pos = ramp_div(sxy, sxx);
    ramp_sums_neg(in_pk, out_min, n_neg, &sxx, &sxy);
    double slope_neg = ramp_div(sxy, sxx);
    float k_pos = (float)slope_pos / a_pos;
    float k_neg = (float)slope_neg / a_neg;

    /* 5. k+ by the grid x0.8 .. x1.2, k- as it is */
    float best = RAMP_ERR_MAX, best_s = 1.0f, s = 0.8f;
    do {
        float kp = k_pos * s;
        float err = ramp_sq_error(cx, cy, npts, a_pos, -kp, -a_neg, k_neg);
        if (err <= best) {
            best = err;
            best_s = s;
        }
        s = (float)((double)s + 0.05);
    } while ((double)s <= 1.2);
    k_pos = k_pos * best_s;

    /* 7. k- by the same grid, the refined k+ fixed */
    best = RAMP_ERR_MAX;
    best_s = 1.0f;
    s = 0.8f;
    do {
        float kn = s * k_neg;
        float err = ramp_sq_error(cx, cy, npts, a_pos, -k_pos, -a_neg, kn);
        if (err <= best) {
            best = err;
            best_s = s;
        }
        s = (float)((double)s + 0.05);
    } while ((double)s <= 1.2);

    sat[0] = a_pos;
    sat[1] = a_neg;
    sat[2] = k_pos;
    sat[3] = k_neg * best_s;
    fit_free(peaks);
    fit_free(curve);
}
