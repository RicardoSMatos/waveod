/*
 * Spectrum smoothing for the capture analysis: a Gaussian moving average, and the reshaping of a magnitude spectrum
 * onto a mel-spaced grid and back to an evenly spaced one, in dB, smoothed on the way.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* ================================================================== the Gaussian moving average */

/* y[i] = the Gaussian-weighted mean of x around i, i < count, over a window of `width` taps (in double inside):
 *
 *   - the taps: e^(-x^2 / 2), x = (5 / width) (k - c), k = 1 .. width, c = ceil(width / 2): a Gaussian of sigma
 *     width / 5 sampled at 1-based k: x = 0 at k = c, the ends x = 5 / width - 2.5 (k = 1) and 2.5 (k = width), so
 *     for an even width the peak has c - 1 taps before it and c after; scaled so they sum to 1e6 (each tap times
 *     1e6 / sum, the sum in k's order);
 *   - the kernel: the taps reversed, g[j] = scale * w[width - 1 - j], plus one 0 tap at the end when width is even,
 *     so it always has an odd length len; its centre is g[h - 1], h = ceil(len / 2) (as a float);
 *   - a sample whose window lies inside x (i - (h - 1) >= 0 and i + (len - h) < count): (sum g x) * 1e-6, the
 *     kernel's sum restored by the constant (so the 0 tap of an even width counts: 0 * an infinite x is a NaN);
 *   - a sample near an end: only the taps inside x, and the sum divided by those taps' own sum.
 *
 * width 0 gives a kernel of one 0 tap (the taps' sum is 0, the scale infinite and unused): every sample interior,
 * y = 0 (or NaN). x and y may be the same array: every sample reads x as it then stands, in i's order. */
void fit_smooth_gauss(const float *x, float *y, int count, int width)
{
    double *w = fit_alloc((uint32_t)width << 3);
    double a = 5.0 / (double)width;
    double c = cm_ceil((double)width * 0.5);
    double sum = 0.0;
    for (int k = 1; k <= width; k++) {
        double t = a * ((double)k - c);
        double e = cm_exp(t * (t * -0.5));
        sum = sum + e;
        w[k - 1] = e;
    }
    double scale = 1000000.0 / sum;

    int len = width & 1 ? width : width + 1;
    double *g = fit_alloc((uint32_t)len << 3);
    memset(g, 0, (size_t)(uint32_t)len << 3);
    for (int j = 0; j < width; j++)
        g[j] = scale * w[width - 1 - j];

    int h = (int)__builtin_ceilf((float)len * 0.5f);
    int before = h - 1, after = len - h;        /* the taps before and after the centre */
    for (int i = 0; i < count; i++) {
        double v;
        if (i - before >= 0 && count > after + i) {
            double acc = 0.0;
            for (int j = -before; j <= after; j++)
                acc = acc + g[before + j] * (double)x[i + j];
            v = acc * 1e-6;
        } else {
            int lo = i - before < 0 ? i : before;
            int hi = count <= after + i ? count - 1 - i : after;
            double acc = 0.0, gsum = 0.0;
            for (int j = -lo; j <= hi; j++) {
                gsum = gsum + g[before + j];
                acc = acc + g[before + j] * (double)x[i + j];
            }
            v = acc / gsum;
        }
        y[i] = (float)v;
    }
    fit_free(w);
    fit_free(g);
}

/* ================================================================== a spectrum through the mel scale */

/* mel(f) = 2595 log10(1 + f / 700), the log in double, the result rounded to float (as fit.c's grid) */
static float smooth_mel(float f)
{
    return (float)(cm_log10((double)(div_refined(f, 700.0f, 0.00142857142f) + 1.0f)) * 2595.0);
}

/* the inverse: 700 (10^(mel / 2595) - 1), in float */
static float smooth_mel_hz(float mel)
{
    return (cm_powf(10.0f, div_refined(mel, 2595.0f, 0.000385356456f)) - 1.0f) * 700.0f;
}

/* v[0] = first, v[k] = v[k - 1] + step (a running sum), v[n - 1] = last */
static void smooth_ramp(float *v, int n, float first, float step, float last)
{
    v[0] = first;
    float s = v[0];
    for (int k = 1; k < n; k++) {
        s = s + step;
        v[k] = s;
    }
    v[n - 1] = last;
}

/* the magnitude spectrum mag[n] at the frequencies f[n] (rising) -> out[m] on m evenly spaced frequencies from f[0] to
 * f[n - 1] (written to out_f[m]), through the mel scale and dB:
 *
 *   1. dB: 20 log10 |mag| (the float library; a 0 gives -inf);
 *   2. if smooth: a Gaussian moving average over (int)(n * 0.002) bins (2 for 1025 bins; 0, below n = 500, flattens
 *      the spectrum to 0 dB, see fit_smooth_gauss);
 *   3. resampled (linearly, in Hz) onto n points evenly spaced in mel from mel(f[0]) to mel(f[n - 1]) (their Hz
 *      ends set to f[0], f[n - 1] exactly);
 *   4. if smooth: a Gaussian moving average over 2 (n / m) of those points (integer division: 2 when m = n);
 *   5. if m differs from n: resampled (linearly, in mel) onto m points evenly spaced in mel over the same range;
 *   6. resampled (linearly, in Hz: the m mel points' frequencies, their ends again f[0] and f[n - 1]) onto out_f;
 *   7. back from dB: out = 10^(out / 20).
 *
 * m <= n (step 5 works in buffers of n); the refinement passes m = n, or m = FIR A's length to resample a_mag onto
 * FIR A's bins. n, m >= 2. f may be out_f (with m = n): the grids take its ends first, but step 3 then reads the
 * evenly spaced frequencies out_f has been given in its place. */
void fit_smooth_mel(const float *mag, const float *f, int n, int m, int smooth, float *out, float *out_f)
{
    /* db, work: n values; mel_n, hz_n: the n-point mel grid in mel and in Hz; mel_m, hz_m: the m-point one */
    float *bufs[6];
    const uint32_t sizes[6] = { (uint32_t)n << 2, (uint32_t)n << 2, (uint32_t)n << 2, (uint32_t)n << 2,
                                (uint32_t)m << 2, (uint32_t)m << 2 };
    for (int k = 0; k < 6; k++)
        bufs[k] = fit_alloc(sizes[k]);
    float *db = bufs[0], *work = bufs[1], *mel_n = bufs[2], *hz_n = bufs[3], *mel_m = bufs[4], *hz_m = bufs[5];
    memset(db, 0, (size_t)sizes[0]);
    memset(work, 0, (size_t)sizes[1]);

    /* the mel grids and their frequencies */
    float mel_lo = smooth_mel(f[0]);
    float mel_hi = smooth_mel(f[n - 1]);
    smooth_ramp(mel_n, n, mel_lo, (mel_hi - mel_lo) / (float)(n - 1), mel_hi);
    for (int k = 0; k < n; k++)
        hz_n[k] = smooth_mel_hz(mel_n[k]);
    hz_n[0] = f[0];
    float step_m = (mel_hi - mel_lo) / (float)(m - 1);
    hz_n[n - 1] = f[n - 1];
    smooth_ramp(mel_m, m, mel_lo, step_m, mel_hi);
    for (int k = 0; k < m; k++)
        hz_m[k] = smooth_mel_hz(mel_m[k]);
    hz_m[0] = f[0];
    hz_m[m - 1] = f[n - 1];

    /* the output's frequencies */
    float f_lo = f[0], f_hi = f[n - 1];
    out_f[0] = f_lo;
    smooth_ramp(out_f, m, out_f[0], (f_hi - f_lo) / (float)(m - 1), f_hi);

    for (int k = 0; k < n; k++)
        db[k] = cm_log10f(mag[k]) * 20.0f;

    if (smooth) {
        fit_smooth_gauss(db, work, n, (int)((double)n * 0.002));
        memcpy(db, work, (size_t)sizes[0]);
    }
    fit_interp_linear(f, n, db, hz_n, n, work);
    if (smooth) {
        fit_smooth_gauss(work, db, n, n / m * 2);
        memcpy(work, db, (size_t)sizes[0]);
    }
    if (n == m)
        memcpy(db, work, (size_t)sizes[0]);
    else
        fit_interp_linear(mel_n, n, work, mel_m, m, db);
    fit_interp_linear(hz_m, m, db, out_f, m, out);
    for (int k = 0; k < m; k++)
        out[k] = cm_powf(10.0f, out[k] * 0.05f);
    for (int k = 0; k < 6; k++)
        fit_free(bufs[k]);
}
