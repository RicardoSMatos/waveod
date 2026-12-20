/*
 * The capture analysis' signal tools (capture/fit_internal.h): sums in a fixed order, the IIR, a FIR by FFT, DFTs of
 * any length, linear interpolation and the minimum-phase response of a magnitude spectrum.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* ================================================================== sums */

/* x[0] + x[2] + ... + x[2(h - 1)]: the even-numbered terms and the odd-numbered ones in two partial sums, then the
   last term if h is odd */
static float sum_lane(const float *x, int h)
{
    if (h == 1)
        return x[0] + 0.0f;
    int q = h >> 1;
    float even = x[0], odd = 0.0f;
    for (int k = 1; k < q; k++) {
        odd = x[2 * (2 * k - 1)] + odd;
        even = x[2 * (2 * k)] + even;
    }
    float s = even + (x[2 * (2 * q - 1)] + odd);
    if (h & 1)
        s = x[2 * (h - 1)] + s;
    return s;
}

float fit_sum_pairs(const float *x, int n)
{
    float s = 0.0f;
    if (n >= 2)
        s = sum_lane(x + 1, n >> 1) + sum_lane(x, n >> 1);
    if (n & 1)
        s = x[n - 1] + s;
    return s;
}

/* x[0]^2 + x[2]^2 + ... (h terms) summed in order from 0 */
static float sumsq_lane(const float *x, int h)
{
    float s = 0.0f;
    for (int k = 0; k < h; k++)
        s = s + x[2 * k] * x[2 * k];
    return s;
}

/* x[0]^2 + ... + x[n - 1]^2: the even and the odd samples apart, then the last if n is odd */
static float sumsq_pairs(const float *x, int n)
{
    float s = 0.0f;
    if (n >= 2)
        s = sumsq_lane(x + 1, n >> 1) + sumsq_lane(x, n >> 1);
    if (n & 1)
        s = x[n - 1] * x[n - 1] + s;
    return s;
}

/* ================================================================== the IIR */

/* each output rounded to float before its 1/1000 and after it */
void fit_iir_run(const struct fit_iir *c, const float *in, float *out, int n)
{
    double s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < n; i++) {
        double w = (1000.0 * (double)in[i] - c->a2 * s2) - c->a1 * s1;
        double y = (c->b2 * s2 + c->b1 * s1) + c->b0 * w;
        out[i] = (float)(0.001 * (double)(float)y);
        s2 = s1;
        s1 = w;
    }
}

/* ================================================================== a FIR by FFT: uniformly partitioned overlap-save
   convolution (as the clone engine plays FIR B): blocks of 32 samples, FFTs of 64, up to 64 partitions (2048 taps).
   Each partition's spectrum is the rfft of its 32 taps padded to 64 (bins 0..32); each block's, the complex FFT of
   the last 64 inputs; the output is the second half of the inverse FFT of the sum of block x partition products. */
#define CONV_BLOCK 32
#define CONV_PARTS 64

struct fir_conv {
    float h[CONV_PARTS][128];           /* the partitions' spectra, bins 0..32 interleaved re/im (the rest 0) */
    float ring[CONV_PARTS][128];        /* the blocks' spectra (64 complex bins), the newest at slot */
    float hist[2 * CONV_BLOCK];         /* the last 64 inputs */
    int nparts, slot;
};

/* sets c up for h[len] (len <= 2048), from rest */
static void pconv_init(struct fit_fft *fft, struct fir_conv *c, const float *h, int len)
{
    memset(c->hist, 0, sizeof c->hist);
    memset(c->ring, 0, sizeof c->ring);
    memset(c->h, 0, sizeof c->h);
    c->slot = 0;
    c->nparts = (int)__builtin_ceilf((float)len * (1.0f / CONV_BLOCK));
    for (int p = 0; p < c->nparts; p++) {
        float taps[2 * CONV_BLOCK] = { 0 };
        int n = p == c->nparts - 1 ? len - CONV_BLOCK * p : CONV_BLOCK;
        memcpy(taps, h + CONV_BLOCK * p, (size_t)n * 4u);
        float bins[128] = { 0 };
        fit_fft_real(fft, taps, bins, 2 * CONV_BLOCK);
        memcpy(c->h[p], bins, sizeof c->h[p]);
    }
}

/* 32 samples through, in place */
static void pconv_block(struct fit_fft *fft, struct fir_conv *c, float *x)
{
    float re[64], im[64], acc[66];
    memmove(c->hist, c->hist + CONV_BLOCK, CONV_BLOCK * 4);
    memcpy(c->hist + CONV_BLOCK, x, CONV_BLOCK * 4);
    for (int k = 0; k < 64; k++) {
        re[k] = c->hist[k];
        im[k] = 0.0f;
    }
    fit_fft_complex(fft, re, im, 64, 0);
    for (int k = 0; k < 64; k++) {
        c->ring[c->slot][2 * k] = re[k];
        c->ring[c->slot][2 * k + 1] = im[k];
    }
    memset(acc, 0, sizeof acc);
    for (int q = 0; q < c->nparts; q++) {           /* block slot + q (older as q grows) times partition q */
        const float *X = c->ring[(c->slot + q) % c->nparts], *H = c->h[q];
        for (int k = 0; k < 33; k++) {
            float ar = X[2 * k], ai = X[2 * k + 1], br = H[2 * k], bi = H[2 * k + 1];
            float pr = ar * br - ai * bi, pi = ar * bi + ai * br;
            acc[2 * k] = pr + acc[2 * k];
            acc[2 * k + 1] = pi + acc[2 * k + 1];
        }
    }
    c->slot = c->slot - 1 < 0 ? c->slot - 1 + c->nparts : c->slot - 1;
    for (int k = 0; k <= 32; k++) {                 /* the full spectrum of a real signal */
        re[k] = acc[2 * k];
        im[k] = acc[2 * k + 1];
        if (k > 0 && k < 32) {
            re[64 - k] = acc[2 * k];
            im[64 - k] = -acc[2 * k + 1];
        }
    }
    fit_fft_complex(fft, re, im, 64, 1);
    memcpy(x, re + CONV_BLOCK, CONV_BLOCK * 4);
}

/* by blocks of 32; the last, partial, padded with zeros */
void fit_fir_apply(struct fit *f, const float *h, int len, const float *x, int n, float *out)
{
    struct fir_conv *c = fit_alloc_fast((uint32_t)sizeof *c);
    float io[CONV_BLOCK];
    pconv_init(&f->fft, c, h, len);
    int t = 0;
    for (; t + CONV_BLOCK <= n; t += CONV_BLOCK) {
        memcpy(io, x + t, CONV_BLOCK * 4);
        pconv_block(&f->fft, c, io);
        memcpy(out + t, io, CONV_BLOCK * 4);
    }
    int rest = n % CONV_BLOCK;
    if (rest) {
        memset(io, 0, CONV_BLOCK * 4);
        memcpy(io, x + n - rest, (size_t)rest * 4u);
        pconv_block(&f->fft, c, io);
        memcpy(out + n - rest, io, (size_t)rest * 4u);
    }
    fit_free(c);
}

/* ================================================================== DFTs of any length (254 points in the fit):
   tables of n sines and cosines of 2 pi i / n (dft_table); the term of x[j] in bin k turns by (j k) mod n; the sums
   run in j's order */

/* sin and cos of 2 pi i / n, i < n: the first half from the library (in double, rounded to float), the second the
   first's negative */
static void dft_table(int n, float *sn, float *cs)
{
    int h = (int)((float)n * 0.5f);
    float w = 6.28318548f / (float)n;
    for (int i = 0; i < h; i++) {
        double a = (double)((float)i * w);
        sn[i] = (float)cm_sin(a);
        cs[i] = (float)cm_cos(a);
    }
    for (int i = h; i < n; i++) {
        sn[i] = -sn[i - h];
        cs[i] = -cs[i - h];
    }
}

/* real x[n] -> X[k] = (1/n) (sum x cos, sum x sin), interleaved re/im, k < n */
static void dft_real(const float *x, float *out, int n, const float *sn, const float *cs)
{
    float inv = 1.0f / (float)n;
    for (int k = 0; k < n; k++) {
        float re = 0.0f, im = 0.0f;
        for (int j = 0; j < n; j++) {
            int i = (int)(((int64_t)j * k) % n);
            re = re + cs[i] * x[j];
            im = im + x[j] * sn[i];
        }
        out[2 * k] = re * inv;
        out[2 * k + 1] = inv * im;
    }
}

/* complex x[n] -> X[k] = sum x e^(-i 2 pi j k / n), unscaled, interleaved re/im */
static void dft_complex(const float *x, float *out, int n, const float *sn, const float *cs)
{
    for (int k = 0; k < n; k++) {
        float re = 0.0f, im = 0.0f;
        for (int j = 0; j < n; j++) {
            int i = (int)(((int64_t)j * k) % n);
            float xr = x[2 * j], xi = x[2 * j + 1];
            re = sn[i] * xi + (cs[i] * xr + re);
            im = cs[i] * xi + (sn[i] * -xr + im);
        }
        out[2 * k] = re;
        out[2 * k + 1] = im;
    }
}

/* complex X[n] -> x[k] = (1/n) Re sum X e^(i 2 pi j k / n), real */
static void idft_real(const float *x, float *out, int n, const float *sn, const float *cs)
{
    float inv = 1.0f / (float)n;
    for (int k = 0; k < n; k++) {
        float acc = 0.0f;
        for (int j = 0; j < n; j++) {
            int i = (int)(((int64_t)j * k) % n);
            acc = acc + cs[i] * x[2 * j];
            acc = acc - sn[i] * x[2 * j + 1];
        }
        out[k] = acc * inv;
    }
}

/* ================================================================== spectra */

/* dst = src with every value below peak x 10^(db/20) raised to it (peak = max |src|; nothing if the peak is 0 or
   db >= 0): a floor under a magnitude spectrum */
static void spectrum_floor(const float *src, int n, float db, float *dst)
{
    memcpy(dst, src, (size_t)(n > 0 ? n : 0) * 4u);
    float peak = 0.0f;
    for (int i = 0; i < n; i++) {
        float a = (float)cm_fabs((double)src[i]);
        if (peak < a)
            peak = a;
    }
    if (peak == 0.0f || db >= 0.0f)
        return;
    float floor_ = peak * cm_powf(10.0f, db * 0.05f);
    for (int i = 0; i < n; i++)
        dst[i] = cm_fabs((double)src[i]) < (double)floor_ ? floor_ : src[i];
}

/* p[i] = (p[i]^2 q[i-1] p[i+1])^(1/4) in place for i < count (q: the values already smoothed, q[-1] = p[0]),
   count = floor(hz / nyquist x n), nothing if it is 1 or less */
void fit_spectrum_smooth(const struct fit *ft, float *p, int n, float hz)
{
    int count = (int)sat32(cm_floor((double)(hz * ft->inv_nyq * (float)n)));
    float left = p[0];
    for (int i = 0; count > 1 && i < count; i++) {
        float v = (float)cm_sqrt(cm_sqrt((double)(i == 0 ? p[0] * p[1] : p[i + 1] * left)) * (double)p[i]);
        p[i] = v;
        left = v;
    }
}

/* Y = the n-point spectrum X folded onto its first half: Y0 = X0, Yk = Xk + conj(X(n-k)) for 0 < k < n/2, Y(n/2) =
   conj(X(n/2)) if n is even, the rest 0 (complex, interleaved); n < 3: Y = X. Applied to a real cepstrum, it keeps
   the causal part (doubled) of the even sequence: the minimum-phase cepstrum. */
static void spectrum_fold(const float *x, int n, float *y)
{
    if (n < 3) {
        memcpy(y, x, (size_t)n * 8u);
        return;
    }
    int half = (n + 1) >> 1;                /* the bins kept: 0 .. half - 1, plus n/2 if n is even */
    y[0] = x[0];
    y[1] = x[1];
    for (int k = 1; k < (n & 1 ? half : n >> 1); k++) {
        y[2 * k] = x[2 * (n - k)] + x[2 * k];
        y[2 * k + 1] = x[2 * k + 1] - x[2 * (n - k) + 1];
    }
    int kept = half;
    if (!(n & 1)) {
        y[n] = x[n];
        y[n + 1] = -x[n + 1];
        kept = (n >> 1) + 1;
    }
    memset(y + 2 * kept, 0, (size_t)(n - kept) * 8u);
}

/* the index of v's nearest value at or below x (the smallest x - v[i] >= 0, the first of equals); -1 if none */
static int nearest_below(float x, const float *v, int n)
{
    int best = -1;
    float d_best = 3.40282347e38f;
    for (int i = 0; i < n; i++) {
        float d = x - v[i];
        if (d >= 0.0f && d < d_best) {
            d_best = d;
            best = i;
        }
    }
    return best;
}

/* each q on the segment from the nearest xs at or below it (the last point continues the last segment); 3.4e38 below
   xs's least */
void fit_interp_linear(const float *xs, int n, const float *ys, const float *q, int m, float *out)
{
    for (int i = 0; i < m; i++) {
        int j = nearest_below(q[i], xs, n);
        if (j < 0) {
            out[i] = 3.40282347e38f;
            continue;
        }
        if (j == n - 1)
            j = n - 2;
        float slope = (ys[j + 1] - ys[j]) / (xs[j + 1] - xs[j]);
        float icpt = ys[j] - xs[j] * slope;
        out[i] = slope * q[i] + icpt;
    }
}

/* out[0..len) = k to / (len - 1) by repeated float adds from 0, the last set to `to` exactly (len >= 2) */
static void linspace_acc(float *out, int len, float to)
{
    float step = to / (float)(len - 1);
    out[0] = 0.0f;
    for (int k = 1; k < len; k++)
        out[k] = out[k - 1] + step;
    out[len - 1] = to;
}

/* out = the minimum-phase spectrum (m complex bins, interleaved) whose magnitude is mag[n] (a whole spectrum, real),
   by the real cepstrum:
     L = ln(mag floored at 100 dB under its peak, + 2^-23), resampled to m points if n != m (linearly over the same
     span, then its upper half mirrored onto the lower: L[k] = L[m-1-k] for k < m/2);
     c = DFT(L), folded onto its causal half (spectrum_fold), back by DFT;
     out = exp(that), each bin as exp(re) (cos im, sin im), in double rounded to float. */
static void min_phase(const float *mag, int n, int m, float *out)
{
    float *logm = fit_alloc((uint32_t)n * 4u);
    spectrum_floor(mag, n, -100.0f, logm);
    for (int i = 0; i < n; i++)
        logm[i] = (float)cm_log((double)(logm[i] + 1.1920929e-07f));

    float *l = fit_alloc((uint32_t)m * 4u);
    if (n == m) {
        memcpy(l, logm, (size_t)m * 4u);
    } else {
        float *xs = fit_alloc((uint32_t)n * 4u);
        linspace_acc(xs, n, (float)(n - 1));
        float *q = fit_alloc((uint32_t)m * 4u);
        linspace_acc(q, m, (float)(n - 1));
        fit_interp_linear(xs, n, logm, q, m, l);
        fit_free(xs);
        fit_free(q);
        for (int k = 0; k < m >> 1; k++)
            l[k] = l[m - 1 - k];
    }

    float *ceps = fit_alloc((uint32_t)m * 8u);
    float *sn = fit_alloc((uint32_t)m * 4u);
    float *cs = fit_alloc((uint32_t)m * 4u);
    dft_table(m, sn, cs);
    dft_real(l, ceps, m, sn, cs);
    float *fold = fit_alloc((uint32_t)m * 8u);
    spectrum_fold(ceps, m, fold);
    float *z = fit_alloc((uint32_t)m * 8u);
    dft_complex(fold, z, m, sn, cs);
    fit_free(sn);
    fit_free(cs);

    for (int k = 0; k < m; k++) {
        float r = (float)cm_exp((double)z[2 * k]);
        out[2 * k] = (float)(cm_cos((double)z[2 * k + 1]) * (double)r);
        out[2 * k + 1] = (float)(cm_sin((double)z[2 * k + 1]) * (double)r);
    }

    fit_free(logm);
    fit_free(l);
    fit_free(ceps);
    fit_free(fold);
    fit_free(z);
}

/* the whole spectrum (M = 2n - 2 bins, mirrored: mag[n-2] .. mag[1] above Nyquist) through min_phase, back to time
   (idft_real), cut to len samples, its mean taken out, and scaled to the energy of the uncut response */
void fit_min_phase_ir(const float *mag, int n, float *out, int len)
{
    int full = 2 * n - 2;
    float *spec = fit_alloc((uint32_t)full * 4u);
    memset(spec, 0, (size_t)full * 4u);
    memcpy(spec, mag, (size_t)n * 4u);
    for (int k = 0; k < full - n; k++)
        spec[n + k] = mag[n - 2 - k];
    float *z = fit_alloc((uint32_t)full * 8u);
    memset(z, 0, (size_t)full * 8u);
    min_phase(spec, full, full, z);

    float *ir = fit_alloc((uint32_t)full * 4u);
    float *sn = fit_alloc((uint32_t)full * 4u);
    float *cs = fit_alloc((uint32_t)full * 4u);
    dft_table(full, sn, cs);
    idft_real(z, ir, full, sn, cs);
    fit_free(sn);
    fit_free(cs);
    float energy = full ? sumsq_pairs(ir, full) : 0.0f;

    memcpy(out, ir, (size_t)len * 4u);
    float mean = fit_sum_pairs(out, len) / (float)len;
    for (int i = 0; i < len; i++)
        out[i] = out[i] - mean;
    float gain = (float)cm_sqrt((double)(energy / sumsq_pairs(out, len)));
    for (int i = 0; i < len; i++)
        out[i] = out[i] * gain;

    fit_free(spec);
    fit_free(ir);
    fit_free(z);
}
