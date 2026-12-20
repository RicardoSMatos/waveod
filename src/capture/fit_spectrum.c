/*
 * The capture analysis' transfer-function estimate. The magnitude of a transfer function from x to y by Welch's
 * method: both cut into the same overlapping Hamming-windowed segments, each segment's spectra X and Y accumulated as
 * the auto-spectrum Sxx = sum |X|^2 and the cross-spectrum Sxy = sum conj(X) Y, then |H| = |Sxy| / Sxx (the H1
 * estimator: what in y is not coherent with x averages out of the cross-spectrum). No 1/segments normalisation: it
 * cancels in the ratio.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* ================================================================== the window */

/* the symmetric Hamming window, w[k] = 0.54 - 0.46 cos(2 pi k / (n - 1)), in float with the float library's cos
   (n = 1 gives 0 / 0: a NaN) */
static void spec_hamming(float *w, int n)
{
    float den = (float)(n - 1);
    for (int k = 0; k < n; k++)
        w[k] = 0.54f - cm_cosf((float)k * 6.28318548f / den) * 0.46f;
}

/* ================================================================== one segment, the spectra */

/* one channel's segment, ready for its FFT: seg = src[0..w) x 1000 (in double, rounded to float), its mean taken out
   and the window applied; then buf (nfft points) = seg zero-padded if w <= nfft, else seg's `chunks` pieces of nfft
   (the last one shorter) summed: the segment wrapped onto the FFT length (time aliasing: in the fit the segments are
   fs / 8 = 5513 samples and the FFT 2048 points, so its bins are the 2048-point DFT's of the whole segment). */
static void spec_segment(const float *src, int w, const float *win, float *seg, float *buf, int nfft, int chunks)
{
    memcpy(seg, src, (size_t)w * 4u);
    for (int i = 0; i < w; i++)
        seg[i] = (float)(1000.0 * (double)seg[i]);
    float mean = fit_sum_pairs(seg, w) / (float)w;
    for (int i = 0; i < w; i++)
        seg[i] = win[i] * (seg[i] - mean);

    memset(buf, 0, (size_t)nfft * 4u);
    if (w <= nfft) {
        memcpy(buf, seg, (size_t)w * 4u);
        return;
    }
    for (int c = 0, rest = w; c < chunks; c++, rest -= nfft) {
        const float *piece = seg + c * nfft;
        int m = rest < nfft ? rest : nfft;
        for (int j = 0; j < m; j++)
            buf[j] = piece[j] + buf[j];
    }
}

/* the two spectra X, Y (nbins complex bins, interleaved) into the sums: Sxx += |X|^2, Sxy += conj(X) Y (re, im) */
static void spec_accumulate(const float *X, const float *Y, int nbins, float *sxx, float *sxy_re, float *sxy_im)
{
    for (int k = 0; k < nbins; k++) {
        float xr = X[2 * k], xi = X[2 * k + 1], yr = Y[2 * k], yi = Y[2 * k + 1];
        sxx[k] = xi * xi + (xr * xr + sxx[k]);
        sxy_re[k] = yi * xi + (yr * xr + sxy_re[k]);
        sxy_im[k] = (yi * xr + sxy_im[k]) - yr * xi;
    }
}

/* ================================================================== the estimate */

/* mag[k] = |H| at bin k < nbins between x (the input) and y (the output), both n samples, by segments of f->seg_len
   samples (Hamming-windowed, 50 % overlap: hop w - w/2; the last segment pulled back to end at sample n) and
   f->nfft-point FFTs (nbins = f->nbins = nfft / 2 + 1); freq[k] = the bins' frequencies, fs k / nfft.
     |H| = |Sxy| / (Sxx + 2^-23), the magnitude in double: sqrt((double)(re^2 + im^2)) / (double)(Sxx + 2^-23).
   Both signals are scaled by 1000 first (cancels in the ratio). */
void fit_transfer(struct fit *f, const float *x, const float *y, int n, float *mag, float *freq)
{
    const int w = f->seg_len, nfft = f->nfft, nbins = f->nbins;
    float *win = fit_alloc((uint32_t)w * 4u);
    float *xseg = fit_alloc((uint32_t)w * 4u);
    float *yseg = fit_alloc((uint32_t)w * 4u);
    float *xbuf = fit_alloc((uint32_t)nfft * 4u);
    float *ybuf = fit_alloc((uint32_t)nfft * 4u);
    float *X = fit_alloc((uint32_t)nbins * 8u);
    float *Y = fit_alloc((uint32_t)nbins * 8u);
    float *sxx = fit_alloc((uint32_t)nbins * 4u);
    float *sxy_re = fit_alloc((uint32_t)nbins * 4u);
    float *sxy_im = fit_alloc((uint32_t)nbins * 4u);
    memset(sxx, 0, (size_t)nbins * 4u);
    memset(sxy_re, 0, (size_t)nbins * 4u);
    memset(sxy_im, 0, (size_t)nbins * 4u);

    spec_hamming(win, w);

    int hop = w - w / 2;
    int chunks = (int)__builtin_ceilf((float)w / (float)nfft);
    int last = 0;
    for (int pos = 0; pos < n && !last;) {
        int start = n - w < pos ? n - w : pos;          /* the last segment ends at n */
        last = n - w <= pos;
        spec_segment(x + start, w, win, xseg, xbuf, nfft, chunks);
        fit_fft_real(&f->fft, xbuf, X, nfft);
        spec_segment(y + start, w, win, yseg, ybuf, nfft, chunks);
        fit_fft_real(&f->fft, ybuf, Y, nfft);
        spec_accumulate(X, Y, nbins, sxx, sxy_re, sxy_im);
        pos = start + hop;
    }

    for (int k = 0; k < nbins; k++) {
        float cross2 = sxy_re[k] * sxy_re[k] + sxy_im[k] * sxy_im[k];
        mag[k] = (float)(cm_sqrt((double)cross2) / (double)(sxx[k] + 1.1920929e-07f));
        freq[k] = f->fs * ((float)k / (float)nfft);
    }

    fit_free(win);
    fit_free(xseg);
    fit_free(yseg);
    fit_free(xbuf);
    fit_free(ybuf);
    fit_free(X);
    fit_free(Y);
    fit_free(sxx);
    fit_free(sxy_re);
    fit_free(sxy_im);
}
