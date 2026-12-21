/*
 * FFTs for the capture analysis (capture/fit_fft.h): an iterative radix-2 transform in double, the twiddles from one
 * table of cos / sin (2 pi j / FIT_FFT_MAX), each computed from an angle of at most pi / 4.
 */
#include "capture/fit_fft.h"
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* sin and cos of x, |x| <= pi / 4, to double precision (Taylor series) */
static void sincos_small(double x, double *s, double *c)
{
    double x2 = x * x, ts = x, tc = 1.0, ss = x, cc = 1.0;
    for (int k = 1; k < 13; k++) {
        ts *= -x2 / ((2 * k) * (2 * k + 1));
        tc *= -x2 / ((2 * k - 1) * (2 * k));
        ss += ts;
        cc += tc;
    }
    *s = ss;
    *c = cc;
}

/* c[j], s[j] = cos, sin (2 pi j / FIT_FFT_MAX), j < FIT_FFT_MAX / 2 */
void fit_fft_init(struct fit_fft *t)
{
    const uint32_t N = FIT_FFT_MAX, E = N / 8;                  /* E steps = pi / 4 */
    const double w = 6.283185307179586476925286766559 / N;
    for (uint32_t j = 0; j < N / 2; j++) {
        uint32_t o = j / E, r = j % E;                          /* j = o E + r: o octants past 0 */
        double a, b;                                            /* sin, cos of the reduced angle */
        if (o & 1)
            sincos_small((double)(E - r) * w, &a, &b);
        else
            sincos_small((double)r * w, &a, &b);
        double sn, cs;
        switch (o) {                                            /* angle = o pi/4 + r w */
        case 0: sn = a; cs = b; break;                          /* r w */
        case 1: sn = b; cs = a; break;                          /* pi/2 - (E - r) w */
        case 2: sn = b; cs = -a; break;                         /* pi/2 + r w */
        default: sn = a; cs = -b; break;                        /* pi - (E - r) w */
        }
        t->c[j] = cs;
        t->s[j] = sn;
    }
}

/* the butterflies of the stage of length len on the groups in [s0, s1) (each group: len points from s, its two halves
   joined by the twiddles cos, sin (2 pi k / len)) */
static void stage(const struct fit_fft *t, double *re, double *im, uint32_t s0, uint32_t s1, uint32_t len, int inv)
{
    uint32_t step = FIT_FFT_MAX / len, h = len / 2;
    for (uint32_t s = s0; s < s1; s += len)
        for (uint32_t k = 0; k < h; k++) {
            double wr = t->c[k * step], wi = inv ? t->s[k * step] : -t->s[k * step];
            uint32_t p = s + k, q = p + h;
            double xr = re[q] * wr - im[q] * wi, xi = re[q] * wi + im[q] * wr;
            re[q] = re[p] - xr;
            im[q] = im[p] - xi;
            re[p] += xr;
            im[p] += xi;
        }
}

/* the stages up to this length run a block of it at a time, so the block stays in the data cache through them (the
   butterflies of a stage are independent of each other: the order changes nothing in the result) */
#define FFT_CACHE_BLOCK 256u

/* in place on re[n], im[n] (doubles): bit reversal, then the butterflies, each group's points in order (the work
   arrays live in SDRAM: walking them by twiddle, a stride at a time, misses the cache on every point) */
static void fft_d(const struct fit_fft *t, double *re, double *im, uint32_t n, int inv)
{
    for (uint32_t i = 1, j = 0; i < n; i++) {
        uint32_t b = n >> 1;
        for (; j & b; b >>= 1)
            j ^= b;
        j |= b;
        if (i < j) {
            double x = re[i];
            re[i] = re[j];
            re[j] = x;
            x = im[i];
            im[i] = im[j];
            im[j] = x;
        }
    }
    uint32_t blk = n < FFT_CACHE_BLOCK ? n : FFT_CACHE_BLOCK;
    for (uint32_t b = 0; b < n; b += blk)
        for (uint32_t len = 2; len <= blk; len <<= 1)
            stage(t, re, im, b, b + blk, len, inv);
    for (uint32_t len = blk << 1; len <= n; len <<= 1)
        stage(t, re, im, 0, n, len, inv);
}

void fit_fft_complex(struct fit_fft *t, float *re, float *im, int n, int inverse)
{
    fit_poll();                             /* the caller's progress hook now and then (fit.h) */
    for (int k = 0; k < n; k++) {
        t->re[k] = re[k];
        t->im[k] = im[k];
    }
    fft_d(t, t->re, t->im, (uint32_t)n, inverse);
    for (int k = 0; k < n; k++) {
        re[k] = (float)(inverse ? t->re[k] / n : t->re[k]);
        im[k] = (float)(inverse ? t->im[k] / n : t->im[k]);
    }
}

void fit_fft_real(struct fit_fft *t, const float *in, float *out, int n)
{
    fit_poll();
    for (int k = 0; k < n; k++) {
        t->re[k] = in[k];
        t->im[k] = 0;
    }
    fft_d(t, t->re, t->im, (uint32_t)n, 0);
    for (int k = 0; k <= n / 2; k++) {
        out[2 * k] = (float)t->re[k];
        out[2 * k + 1] = (float)t->im[k];
    }
}
