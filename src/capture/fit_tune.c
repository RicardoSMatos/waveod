/*
 * The capture's tuning (capture/fit.h, fit_tune): after the analysis, a fit of the clone's waveform to the recording
 * itself, on short parts of the test signal. The analysis matches magnitudes; this stage looks at what a high-gain
 * target does with the balance of what goes into its clipper, which the magnitude stages cannot see:
 *
 *   - the parameters: a pre-EQ of 14 bands (60 Hz .. 12 kHz, +-18 dB), minimum phase, folded into FIR A (which grows
 *     to 256 taps), and a low-pass as the input IIR (its corner and Q); the saturation stays the analysis';
 *   - for each set of parameters the clone without FIR B is played on the parts, and FIR B is the least-squares FIR
 *     from that to the recording (Levinson on the correlations); the score is what is left of the recording's energy
 *     (dB, as the parts' error-to-signal ratio, each part weighted to the same level);
 *   - the search: Powell's method (line searches by bracketing and Brent), at most `budget` scores;
 *   - before it, the recording's delay against the clone (the shortest of 0 .. 64 samples that scores within 0.1 dB
 *     of the best), so an error in the measured latency does not cost the fit (FIR B is causal: a recording early by
 *     a few samples would leave it nothing to fit);
 *   - after it, a check on a part the search did not see (the chirps from 36 s): the tuned clone replaces the
 *     analysis' only if it is closer to the recording there by TUNE_MARGIN, each at its best gain and lag.
 *
 * At 44.1 kHz only (the bands and the parts are set for it). Bit-exact like the analysis (capture/fit_internal.h):
 * the pedal and a PC give the same bytes.
 *
 * Time (the pedal: about 1.4 s a score, most of it playing the clone; the delay's search and the check about 20 s):
 *   - the work arrays the correlations go over for each block (the FFT's, the two blocks' spectra, the sums) come from
 *     the caller's fast memory (fit_alloc_fast: on the pedal on-chip RAM), as in SDRAM they miss the cache every time;
 *   - the correlations' FFTs in float (tfft); once the delay is set the recording's block spectra are kept, so a
 *     score transforms only the clone, two blocks to an FFT;
 *   - FIR A played directly, four outputs at a time (fir_direct), and the saturator's exponentials in float
 *     (fit_model_nonlinear_fast);
 *   - the delay's search a coarse step first (TUNE_DELAY_STEP).
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

#define TUNE_RATE 44100
#define TUNE_BANDS 14
#define TUNE_PARAMS (TUNE_BANDS + 2)    /* the bands' gains, the low-pass' corner and Q */
#define TUNE_EQ_N 2048                  /* the pre-EQ's spectrum (FFT points) */
#define TUNE_EQ_TAPS 512                /* its impulse response's length */
#define TUNE_FIR_A 256                  /* FIR A after the tuning */
#define TUNE_TAPER 16                   /* FIR A's last taps faded (cos^2) */
#define TUNE_BLOCK 1024                 /* the correlations' blocks (FFTs of 2 TUNE_BLOCK) */
#define TUNE_NFFT (2 * TUNE_BLOCK)
#define TUNE_BINS (TUNE_BLOCK + 1)
#define TUNE_PRE 4096                   /* each part's run-in, before it counts (weight 0) */
#define TUNE_DELAY_MIN 0
#define TUNE_DELAY_MAX 64
#define TUNE_LAG 32                     /* the check's lags: -32 .. 32 */
#define TUNE_BAD 1000.0                 /* the score of a clone that gives a NaN or an infinity */
#define TUNE_MARGIN 0.5                 /* the check: the tuned clone kept only if at least this much closer (dB) */

/* the caller's clock (ms), for the figures in fit_tune_info; 0: none */
uint32_t (*fit_clock)(void);

static uint32_t now(void) { return fit_clock ? fit_clock() : 0u; }

/* the bands (Hz) */
static const float BAND_HZ[TUNE_BANDS] = { 60, 100, 150, 220, 330, 500, 750, 1100, 1600, 2400, 3500, 5000, 7500,
                                           12000 };

/* the parts the search scores on (seconds: noise, sweep, chirps) and the check's */
#ifndef TUNE_PARTS
#define TUNE_PARTS 0
#endif
#if TUNE_PARTS == 0
static const float FIT_PARTS[3][2] = { { 6.5f, 8.3f }, { 23.0f, 28.0f }, { 30.0f, 32.5f } };
#elif TUNE_PARTS == 1
static const float FIT_PARTS[3][2] = { { 6.5f, 7.4f }, { 23.0f, 25.5f }, { 30.0f, 31.25f } };
#else
static const float FIT_PARTS[3][2] = { { 6.5f, 7.1f }, { 23.0f, 24.7f }, { 30.0f, 30.85f } };
#endif
#ifndef TUNE_BRENT
#define TUNE_BRENT 4                    /* a line search's Brent steps at most: past a few, a step gains less than a
                                           score spent on the next direction (at 200 scores within 0.3 dB of 300 on
                                           the cases tried, 1.3 dB on one) */
#endif
#ifndef TUNE_CHECK_END
#define TUNE_CHECK_END 46.0f
#endif
static const float CHECK_PART[2] = { 36.0f, TUNE_CHECK_END };
#ifndef TUNE_DELAY_STEP
#define TUNE_DELAY_STEP 8               /* the delays scored a step apart, then the 3 below the first one within 0.1 dB
                                           (the score falls until the delay is reached, then stays flat): 12 scored
                                           in place of 33, the same delay on every case tried */
#endif

/* a set of parts (at most 3), put end to end, each after a run-in: the input, the recording times the part's weight
   (1 / its RMS; 0 in the run-in) */
struct tune_data {
    int n, parts;
    int start[3], len[3];               /* where each part counts (after its run-in) */
    float w[3];
    double rms[3];                      /* each part's RMS in the recording */
    float *x, *tw;
    double tt;                          /* the weighted recording's energy */
};

struct tune {
    struct fit f;                       /* for its FFTs and the saturation (fit_model_nonlinear, fit_fir_apply) */
    const struct fit_record *rec;       /* the analysis' capture */
    int len_b;                          /* FIR B's taps after the tuning */
    struct tune_data d;                 /* the search's parts */
    int blocks;                         /* the correlations' blocks over d */
    float *spec[2];                     /* two blocks' spectra (clone, recording: TUNE_BINS complex each, re, im) */
    float *tspec;                       /* the weighted recording's blocks' spectra, once the delay is set (blocks + 3
                                           of TUNE_BINS complex): the scores transform only the clone; 0 before */
    float tc[TUNE_NFFT / 2], ts[TUNE_NFFT / 2];         /* the float FFT's twiddles: cos, sin (2 pi j / TUNE_NFFT) */
    float *fre, *fim;                   /* an FFT's work arrays (TUNE_NFFT) */
    double *acc;                        /* the correlations' spectra (4 x TUNE_BINS: r re, im, c re, im) */
    float *z, *eq, *fir_a, *fir_b;      /* z: the clone without FIR B on the search's parts, weighted */
    double *r, *c, *lv_f, *lv_b, *lv_x; /* the correlations; Levinson's vectors */
    int evals, budget;
    int stop;                           /* the caller's progress hook asked to end (fit_progress) */
    struct fit_tune_info *info;         /* its time figures, added up */
    double best;                        /* the best score so far, its parameters, its FIR B */
    double best_q[TUNE_PARAMS];
    float *best_b;
};

/* ================================================================== the parts */

/* the weighted recording for the parts (ret: the recording after the latency, ret[i] the answer to sent[i]), delayed by
   `delay` more; the weights computed (1 / the part's RMS), or kept as they are (keep) */
static void data_target(struct tune_data *d, const float *ret, const float (*parts)[2], int delay, int keep)
{
    d->tt = 0.0;
    int o = 0;
    for (int p = 0; p < d->parts; p++) {
        int i0 = (int)(parts[p][0] * TUNE_RATE);
        const float *ts = ret + i0 - delay;
        if (!keep) {
            double e = 0.0;
            for (int i = 0; i < d->len[p]; i++)
                e += (double)ts[i] * (double)ts[i];
            double rms = cm_sqrt(e / (double)d->len[p]);
            d->rms[p] = rms;
            d->w[p] = rms > 1e-9 ? (float)(1.0 / rms) : 0.0f;
        }
        for (; o < d->start[p]; o++)
            d->tw[o] = 0.0f;
        for (int i = 0; i < d->len[p]; i++, o++) {
            d->tw[o] = ts[i] * d->w[p];
            d->tt += (double)d->tw[o] * (double)d->tw[o];
        }
    }
    for (; o < d->n; o++)
        d->tw[o] = 0.0f;
}

/* the parts' input (each after TUNE_PRE samples of run-in) and their weighted recording */
static void data_build(struct tune_data *d, const float *sent, const float *ret, const float (*parts)[2], int count,
                       int delay)
{
    int n = 0;
    for (int p = 0; p < count; p++) {
        int i0 = (int)(parts[p][0] * TUNE_RATE), i1 = (int)(parts[p][1] * TUNE_RATE);
        d->start[p] = n + TUNE_PRE;
        d->len[p] = i1 - i0;
        n += TUNE_PRE + i1 - i0;
    }
    d->n = n;
    d->parts = count;
    d->x = fit_alloc((uint32_t)n * 4u);
    d->tw = fit_alloc((uint32_t)n * 4u);
    for (int p = 0; p < count; p++) {
        int i0 = (int)(parts[p][0] * TUNE_RATE);
        memcpy(d->x + d->start[p] - TUNE_PRE, sent + i0 - TUNE_PRE, (size_t)(TUNE_PRE + d->len[p]) * 4u);
    }
    data_target(d, ret, parts, delay, 0);
}

static void data_free(struct tune_data *d)
{
    fit_free(d->x);
    fit_free(d->tw);
}

/* z times the parts' weights, in place (0 in the run-ins) */
static void data_weigh(const struct tune_data *d, float *z)
{
    int o = 0;
    for (int p = 0; p < d->parts; p++) {
        for (; o < d->start[p]; o++)
            z[o] = 0.0f;
        for (int i = 0; i < d->len[p]; i++, o++)
            z[o] = z[o] * d->w[p];
    }
    for (; o < d->n; o++)
        z[o] = 0.0f;
}

/* ================================================================== the parameters -> the clone */

static double tanh_d(double x)
{
    if (x > 20.0)
        return 1.0;
    if (x < -20.0)
        return -1.0;
    double e = cm_exp(2.0 * x);
    return (e - 1.0) / (e + 1.0);
}

static double clamp_d(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }

/* the pre-EQ's impulse response (TUNE_EQ_TAPS) for the bands' gains g (dB): the gains interpolated over ln f at the
   bins of a TUNE_EQ_N point spectrum (held at the ends), made minimum phase by the real cepstrum */
static void tune_eq(struct tune *t, const double *g, float *out)
{
    float *re = fit_alloc(TUNE_EQ_N * 4u), *im = fit_alloc(TUNE_EQ_N * 4u);
    double lb[TUNE_BANDS];
    for (int b = 0; b < TUNE_BANDS; b++)
        lb[b] = cm_log((double)BAND_HZ[b]);
    for (int k = 0; k <= TUNE_EQ_N / 2; k++) {
        double hz = (double)k * TUNE_RATE / TUNE_EQ_N;
        double l = cm_log(hz > 1.0 ? hz : 1.0), db;
        if (l <= lb[0]) {
            db = g[0];
        } else if (l >= lb[TUNE_BANDS - 1]) {
            db = g[TUNE_BANDS - 1];
        } else {
            int b = 0;
            while (l > lb[b + 1])
                b++;
            double u = (l - lb[b]) / (lb[b + 1] - lb[b]);
            db = g[b] + (g[b + 1] - g[b]) * u;
        }
        float v = (float)(db * 0.11512925464970229);        /* ln(10) / 20 */
        re[k] = v;
        if (k > 0 && k < TUNE_EQ_N / 2)
            re[TUNE_EQ_N - k] = v;
    }
    fit_fft_complex(&t->f.fft, re, im, TUNE_EQ_N, 1);       /* the cepstrum (real: the spectrum is even) */
    for (int k = 0; k < TUNE_EQ_N; k++) {                   /* onto its causal half */
        float s = k == 0 || k == TUNE_EQ_N / 2 ? 1.0f : k < TUNE_EQ_N / 2 ? 2.0f : 0.0f;
        re[k] = re[k] * s;
        im[k] = 0.0f;
    }
    fit_fft_complex(&t->f.fft, re, im, TUNE_EQ_N, 0);
    for (int k = 0; k < TUNE_EQ_N; k++) {
        double m = cm_exp((double)re[k]);
        double ph = (double)im[k];
        re[k] = (float)(m * cm_cos(ph));
        im[k] = (float)(m * cm_sin(ph));
    }
    fit_fft_complex(&t->f.fft, re, im, TUNE_EQ_N, 1);
    memcpy(out, re, TUNE_EQ_TAPS * 4u);
    fit_free(re);
    fit_free(im);
}

/* the clone for the parameters q: the input low-pass into iir, FIR A (TUNE_FIR_A taps) into fir_a */
static void tune_model(struct tune *t, const double *q, struct fit_iir *iir, float *fir_a)
{
    double g[TUNE_BANDS];
    for (int b = 0; b < TUNE_BANDS; b++)
        g[b] = 18.0 * tanh_d(q[b] / 18.0);
    tune_eq(t, g, t->eq);

    /* FIR A: the analysis' through the pre-EQ, cut to TUNE_FIR_A taps, the last ones faded */
    const float *a0 = t->rec->data + t->rec->fir_a_off;
    int la = t->rec->fir_a_len;
    for (int i = 0; i < TUNE_FIR_A; i++) {
        double s = 0.0;
        for (int j = 0; j < la && j <= i; j++)
            if (i - j < TUNE_EQ_TAPS)
                s += (double)a0[j] * (double)t->eq[i - j];
        fir_a[i] = (float)s;
    }
    for (int i = 0; i < TUNE_TAPER; i++) {
        double c = cm_cos(1.5707963267948966 * (double)i / (double)(TUNE_TAPER - 1));
        fir_a[TUNE_FIR_A - TUNE_TAPER + i] = (float)((double)fir_a[TUNE_FIR_A - TUNE_TAPER + i] * c * c);
    }

    /* the input low-pass (RBJ): 16 kHz x 2^q (2^-4 .. 2^0.4), Q 0.7071 x 2^q (2^-2 .. 2^2) */
    double fc = 16000.0 * cm_exp(0.6931471805599453 * clamp_d(q[TUNE_BANDS], -4.0, 0.4));
    double qq = 0.7071067811865476 * cm_exp(0.6931471805599453 * clamp_d(q[TUNE_BANDS + 1], -2.0, 2.0));
    double w0 = 6.283185307179586 * fc / TUNE_RATE;
    double al = cm_sin(w0) / (2.0 * qq), cs = cm_cos(w0), a0n = 1.0 + al;
    iir->b0 = (1.0 - cs) * 0.5 / a0n;
    iir->b1 = (1.0 - cs) / a0n;
    iir->b2 = iir->b0;
    iir->a1 = -2.0 * cs / a0n;
    iir->a2 = (1.0 - al) / a0n;
}

/* z[0..n) filtered by h[len] from rest, in place, directly: each output the sum of h[j] z[i - j] in the order of j,
   from 0. From the end back, so each output overwrites an input no later output needs; four outputs at a time where
   all taps reach, sharing each tap's load, the four inputs they need turning round four registers (on the pedal
   about four times quicker than one output at a time, and than fit_fir_apply's partitioned FFTs, for 256 taps). */
static void fir_direct(const float *h, int len, float *z, int n)
{
    int i = n - 1;
    if ((len & 3) == 0)
        for (; i - 3 >= len - 1; i -= 4) {
            const float *x = z + i;         /* output i - k needs x[-k - j] */
            float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
            float a = x[0], b = x[-1], c = x[-2], d;
            for (int j = 0; j < len; j += 4) {
                float h0 = h[j], h1 = h[j + 1], h2 = h[j + 2], h3 = h[j + 3];
                d = x[-j - 3];
                s0 = s0 + h0 * a;
                s1 = s1 + h0 * b;
                s2 = s2 + h0 * c;
                s3 = s3 + h0 * d;
                a = x[-j - 4];
                s0 = s0 + h1 * b;
                s1 = s1 + h1 * c;
                s2 = s2 + h1 * d;
                s3 = s3 + h1 * a;
                b = x[-j - 5];
                s0 = s0 + h2 * c;
                s1 = s1 + h2 * d;
                s2 = s2 + h2 * a;
                s3 = s3 + h2 * b;
                c = x[-j - 6];
                s0 = s0 + h3 * d;
                s1 = s1 + h3 * a;
                s2 = s2 + h3 * b;
                s3 = s3 + h3 * c;
            }
            z[i] = s0;
            z[i - 1] = s1;
            z[i - 2] = s2;
            z[i - 3] = s3;
        }
    for (; i >= 0; i--) {                   /* the start, where not all taps reach (and any len) */
        int m = i + 1 < len ? i + 1 : len;
        float s = 0.0f;
        for (int j = 0; j < m; j++)
            s = s + h[j] * z[i - j];
        z[i] = s;
    }
}

/* z[n] = x through the clone without FIR B: the input IIR, FIR A (len_a), the saturator at 4x, the output IIR */
static void tune_play(struct tune *t, const struct fit_iir *in, const float *fir_a, int len_a, const float *x, int n,
                      float *z)
{
    fit_iir_run(in, x, z, n);
    uint32_t t0 = now();
    fir_direct(fir_a, len_a, z, n);
    uint32_t t1 = now();
    fit_model_nonlinear_fast(&t->f, z, n, z);
    t->info->ms_fir += t1 - t0;
    t->info->ms_nl += now() - t1;
    fit_iir_run(&t->rec->iir_out, z, z, n);
}

/* ================================================================== FIR B by least squares */

/* the float FFT of TUNE_NFFT points in place (the correlations': float is enough there, and on the pedal several
   times quicker than fit_fft_complex's doubles): bit reversal, then radix-2 stages, the first ones a cache block at a
   time; inverse: scaled by 1 / TUNE_NFFT */
#define TFFT_BLOCK 256
static void tfft_stage(const struct tune *t, float *re, float *im, int s0, int s1, int len, int inv)
{
    int step = TUNE_NFFT / len, h = len / 2;
    for (int s = s0; s < s1; s += len)
        for (int k = 0; k < h; k++) {
            float wr = t->tc[k * step], wi = inv ? t->ts[k * step] : -t->ts[k * step];
            int p = s + k, q = p + h;
            float xr = re[q] * wr - im[q] * wi, xi = re[q] * wi + im[q] * wr;
            re[q] = re[p] - xr;
            im[q] = im[p] - xi;
            re[p] = re[p] + xr;
            im[p] = im[p] + xi;
        }
}

static void tfft(const struct tune *t, float *re, float *im, int inv)
{
    const int n = TUNE_NFFT;
    for (int i = 1, j = 0; i < n; i++) {
        int b = n >> 1;
        for (; j & b; b >>= 1)
            j ^= b;
        j |= b;
        if (i < j) {
            float x = re[i];
            re[i] = re[j];
            re[j] = x;
            x = im[i];
            im[i] = im[j];
            im[j] = x;
        }
    }
    for (int b = 0; b < n; b += TFFT_BLOCK)
        for (int len = 2; len <= TFFT_BLOCK; len <<= 1)
            tfft_stage(t, re, im, b, b + TFFT_BLOCK, len, inv);
    for (int len = 2 * TFFT_BLOCK; len <= n; len <<= 1)
        tfft_stage(t, re, im, 0, n, len, inv);
    if (inv)
        for (int i = 0; i < n; i++) {
            re[i] = re[i] * (1.0f / TUNE_NFFT);
            im[i] = im[i] * (1.0f / TUNE_NFFT);
        }
}

/* block ba of xa and block bb of xb (TUNE_BLOCK samples each, zero past n), each padded to TUNE_NFFT, by one complex
   FFT (xa the real part, xb the imaginary): into s, TUNE_BINS complex bins (re, im) of xa's block, then TUNE_BINS of
   xb's */
static void block_two(struct tune *t, const float *xa, int ba, const float *xb, int bb, int n, float *s)
{
    float *re = t->fre, *im = t->fim;
    memset(re, 0, TUNE_NFFT * 4u);
    memset(im, 0, TUNE_NFFT * 4u);
    for (int i = 0; i < TUNE_BLOCK; i++) {
        int a = ba * TUNE_BLOCK + i, c = bb * TUNE_BLOCK + i;
        if (a < n)
            re[i] = xa[a];
        if (c < n)
            im[i] = xb[c];
    }
    tfft(t, re, im, 0);
    for (int k = 0; k < TUNE_BINS; k++) {   /* Z = (F(k) + conj F(-k)) / 2, T = (F(k) - conj F(-k)) / 2i */
        int m = (TUNE_NFFT - k) & (TUNE_NFFT - 1);
        float fr = re[k], fi = im[k], mr = re[m], mi = im[m];
        s[2 * k] = (fr + mr) * 0.5f;
        s[2 * k + 1] = (fi - mi) * 0.5f;
        s[2 * TUNE_BINS + 2 * k] = (fi + mi) * 0.5f;
        s[2 * TUNE_BINS + 2 * k + 1] = (mr - fr) * 0.5f;
    }
}

/* block b of the weighted clone zw and of the weighted recording tw (block_two) */
static void block_pair(struct tune *t, const float *zw, const float *tw, int n, int b, float *s)
{
    block_two(t, zw, b, tw, b, n, s);
}

/* out[0..len) = the first len lags of the inverse FFT of the half spectrum (re, im)[TUNE_BINS] */
static void lags(struct tune *t, const double *sre, const double *sim, double *out, int len)
{
    float *re = t->fre, *im = t->fim;
    for (int k = 0; k < TUNE_BINS; k++) {
        re[k] = (float)sre[k];
        im[k] = (float)sim[k];
        if (k > 0 && k < TUNE_BLOCK) {
            re[TUNE_NFFT - k] = (float)sre[k];
            im[TUNE_NFFT - k] = (float)-sim[k];
        }
    }
    tfft(t, re, im, 1);
    for (int i = 0; i < len; i++)
        out[i] = re[i];
}

/* the window of block b against block b itself (spectra: A the clone's, Z1 the clone's next block, T0, T1 the
   recording's), added into the correlations' spectra */
static void accumulate(double *rr, const float *A, const float *Z1, const float *T0, const float *T1)
{
    double *ri = rr + TUNE_BINS, *cr = ri + TUNE_BINS, *ci = cr + TUNE_BINS;
    for (int k = 0; k < TUNE_BINS; k++) {
        double sg = (k & 1) ? -1.0 : 1.0;
        double ar = A[2 * k], ai = A[2 * k + 1];
        double zr = ar + sg * (double)Z1[2 * k], zi = ai + sg * (double)Z1[2 * k + 1];
        double tr = (double)T0[2 * k] + sg * (double)T1[2 * k], ti = (double)T0[2 * k + 1] + sg * (double)T1[2 * k + 1];
        rr[k] += ar * zr + ai * zi;             /* conj(A) times the window */
        ri[k] += ar * zi - ai * zr;
        cr[k] += ar * tr + ai * ti;
        ci[k] += ar * ti - ai * tr;
    }
}

/* the recording's blocks' spectra into t->tspec (two blocks to an FFT), for the weighted recording as it is now */
static void recording_spectra(struct tune *t)
{
    float *s = t->spec[0];
    for (int b = 0; b < t->blocks + 2; b += 2) {
        block_two(t, t->d.tw, b, t->d.tw, b + 1, t->d.n, s);
        memcpy(t->tspec + (size_t)b * 2 * TUNE_BINS, s, 2u * TUNE_BINS * 4u);
        memcpy(t->tspec + (size_t)(b + 1) * 2 * TUNE_BINS, s + 2 * TUNE_BINS, 2u * TUNE_BINS * 4u);
    }
}

/* correlations() with the recording's spectra from t->tspec: the clone's blocks two to an FFT */
static void correlations_cached(struct tune *t, const float *zw)
{
    double *rr = t->acc;
    for (int k = 0; k < 4 * TUNE_BINS; k++)
        rr[k] = 0.0;
    float *cur = t->spec[0], *nxt = t->spec[1];     /* blocks b, b + 1; then b + 2, b + 3 */
    block_two(t, zw, 0, zw, 1, t->d.n, cur);
    for (int b = 0; b < t->blocks; b += 2) {
        block_two(t, zw, b + 2, zw, b + 3, t->d.n, nxt);
        const float *T = t->tspec + (size_t)b * 2 * TUNE_BINS;
        accumulate(rr, cur, cur + 2 * TUNE_BINS, T, T + 2 * TUNE_BINS);
        if (b + 1 < t->blocks)
            accumulate(rr, cur + 2 * TUNE_BINS, nxt, T + 2 * TUNE_BINS, T + 4 * TUNE_BINS);
        float *s = cur;
        cur = nxt;
        nxt = s;
    }
    lags(t, rr, rr + TUNE_BINS, t->r, t->len_b);
    lags(t, rr + 2 * TUNE_BINS, rr + 3 * TUNE_BINS, t->c, t->len_b);
}

/* r[k] = sum zw[i] zw[i + k] and c[k] = sum zw[i] tw[i + k], k < len_b, by blocks: block b against the window of
   blocks b and b+1 (block b+1 shifted by TUNE_BLOCK: its spectrum times (-1)^k), summed over the blocks */
static void correlations(struct tune *t, const float *zw)
{
    double *rr = t->acc, *ri = rr + TUNE_BINS, *cr = ri + TUNE_BINS, *ci = cr + TUNE_BINS;
    for (int k = 0; k < 4 * TUNE_BINS; k++)
        rr[k] = 0.0;
    float *cur = t->spec[0], *nxt = t->spec[1];
    block_pair(t, zw, t->d.tw, t->d.n, 0, cur);
    for (int b = 0; b < t->blocks; b++) {
        block_pair(t, zw, t->d.tw, t->d.n, b + 1, nxt);
        accumulate(rr, cur, nxt, cur + 2 * TUNE_BINS, nxt + 2 * TUNE_BINS);
        float *s = cur;
        cur = nxt;
        nxt = s;
    }
    lags(t, rr, ri, t->r, t->len_b);
    lags(t, cr, ci, t->c, t->len_b);
}

/* h[L] solving the symmetric Toeplitz system (r: its first column) h = c, by Levinson's recursion; the score (dB) of
   the fit: 10 log10((tt - c.h) / tt) */
static double levinson(struct tune *t, const double *r, const double *c, int L, double tt, float *h)
{
    double *f = t->lv_f, *b = t->lv_b, *x = t->lv_x;
    double r0 = r[0] * (1.0 + 1e-6);
    if (!(r0 > 0.0))
        return TUNE_BAD;
    f[0] = 1.0 / r0;
    x[0] = c[0] / r0;
    for (int n = 1; n < L; n++) {
        double ef = 0.0, ex = 0.0;
        for (int i = 0; i < n; i++) {
            ef += r[n - i] * f[i];
            ex += r[n - i] * x[i];
        }
        double den = 1.0 - ef * ef;
        if (!(den > 1e-300))
            return TUNE_BAD;
        for (int i = 0; i < n; i++)                         /* b = the old f reversed */
            b[i] = f[n - 1 - i];
        f[n] = -ef * b[n - 1] / den;
        for (int i = n - 1; i > 0; i--)
            f[i] = (f[i] - ef * b[i - 1]) / den;
        f[0] = f[0] / den;
        double k = c[n] - ex;
        x[n] = 0.0;
        for (int i = 0; i <= n; i++)                        /* x += k times the new f reversed */
            x[i] += k * f[n - i];
    }
    double ch = 0.0;
    for (int i = 0; i < L; i++) {
        ch += c[i] * x[i];
        h[i] = (float)x[i];
    }
    double e = tt - ch;
    if (!(e == e) || !(tt > 0.0))
        return TUNE_BAD;
    if (e < tt * 1e-12)
        e = tt * 1e-12;
    return 10.0 * cm_log10(e / tt);
}

/* t->z holds the clone without FIR B played on the search's parts, already weighted: FIR B into h, the score */
static double fit_fir_b(struct tune *t, float *h)
{
    uint32_t t0 = now();
    if (t->tspec)
        correlations_cached(t, t->z);
    else
        correlations(t, t->z);
    uint32_t t1 = now();
    double s = levinson(t, t->r, t->c, t->len_b, t->d.tt, h);
    t->info->ms_corr += t1 - t0;
    t->info->ms_solve += now() - t1;
    return s;
}

/* ================================================================== the score of a parameter set */

static double score(struct tune *t, const double *q)
{
    if (t->evals >= t->budget)
        return TUNE_BAD;
    t->evals++;
    if (fit_progress && fit_progress(1, t->evals, t->budget)) {
        t->stop = 1;                    /* the search ends here: no more scores */
        t->budget = t->evals;
    }
    struct fit_iir in;
    uint32_t t0 = now();
    tune_model(t, q, &in, t->fir_a);
    uint32_t t1 = now();
    tune_play(t, &in, t->fir_a, TUNE_FIR_A, t->d.x, t->d.n, t->z);
    data_weigh(&t->d, t->z);
    t->info->ms_model += t1 - t0;
    t->info->ms_play += now() - t1;
    double s = fit_fir_b(t, t->fir_b);
    if (!(s == s))
        s = TUNE_BAD;
    if (s < t->best) {
        t->best = s;
        memcpy(t->best_q, q, sizeof t->best_q);
        memcpy(t->best_b, t->fir_b, (size_t)t->len_b * 4u);
    }
    return s;
}

/* ================================================================== Powell's method */

#define GOLD 1.618034
#define CGOLD 0.3819660

static double line_score(struct tune *t, const double *p, const double *d, double a)
{
    double q[TUNE_PARAMS];
    for (int i = 0; i < TUNE_PARAMS; i++)
        q[i] = p[i] + a * d[i];
    return score(t, q);
}

static double sign_of(double a, double b) { return b >= 0.0 ? cm_fabs(a) : -cm_fabs(a); }

/* minimises the score along p + a d: a bracket from a = 0, 1 (golden steps and parabolic ones, at most 100 brackets
   out), then Brent's method to a relative tolerance of 0.1; *fret: the score at the minimum (fp: at a = 0); the step */
static double line_min(struct tune *t, const double *p, const double *d, double fp, double *fret)
{
    double ax = 0.0, bx = 1.0, fa = fp, fb = line_score(t, p, d, bx);
    if (fb > fa) {
        double s = ax; ax = bx; bx = s;
        s = fa; fa = fb; fb = s;
    }
    double cx = bx + GOLD * (bx - ax), fc = line_score(t, p, d, cx);
    while (fb > fc) {
        double r = (bx - ax) * (fb - fc), q = (bx - cx) * (fb - fa);
        double dq = cm_fabs(q - r) > 1e-21 ? cm_fabs(q - r) : 1e-21;
        double u = bx - ((bx - cx) * q - (bx - ax) * r) / (2.0 * sign_of(dq, q - r));
        double ulim = bx + 100.0 * (cx - bx), fu;
        if ((bx - u) * (u - cx) > 0.0) {
            fu = line_score(t, p, d, u);
            if (fu < fc) {
                ax = bx; bx = u; fa = fb; fb = fu;
                break;
            }
            if (fu > fb) {
                cx = u; fc = fu;
                break;
            }
            u = cx + GOLD * (cx - bx);
            fu = line_score(t, p, d, u);
        } else if ((cx - u) * (u - ulim) > 0.0) {
            fu = line_score(t, p, d, u);
            if (fu < fc) {
                bx = cx; cx = u; u = cx + GOLD * (cx - bx);
                fb = fc; fc = fu; fu = line_score(t, p, d, u);
            }
        } else if ((u - ulim) * (ulim - cx) >= 0.0) {
            u = ulim;
            fu = line_score(t, p, d, u);
        } else {
            u = cx + GOLD * (cx - bx);
            fu = line_score(t, p, d, u);
        }
        ax = bx; bx = cx; cx = u;
        fa = fb; fb = fc; fc = fu;
        if (t->evals >= t->budget)
            break;
    }
    /* Brent on [min(ax, cx), max(ax, cx)] from bx */
    double a = ax < cx ? ax : cx, b = ax < cx ? cx : ax;
    double x = bx, w = bx, v = bx, fx = fb, fw = fb, fv = fb, e = 0.0, dd = 0.0;
    for (int it = 0; it < TUNE_BRENT && t->evals < t->budget; it++) {
        double xm = 0.5 * (a + b), tol1 = 0.1 * cm_fabs(x) + 1e-11, tol2 = 2.0 * tol1;
        if (cm_fabs(x - xm) <= tol2 - 0.5 * (b - a))
            break;
        if (cm_fabs(e) > tol1) {
            double r = (x - w) * (fx - fv), q = (x - v) * (fx - fw), pp = (x - v) * q - (x - w) * r;
            q = 2.0 * (q - r);
            if (q > 0.0)
                pp = -pp;
            q = cm_fabs(q);
            double et = e;
            e = dd;
            if (cm_fabs(pp) >= cm_fabs(0.5 * q * et) || pp <= q * (a - x) || pp >= q * (b - x)) {
                e = x >= xm ? a - x : b - x;
                dd = CGOLD * e;
            } else {
                dd = pp / q;
                double u = x + dd;
                if (u - a < tol2 || b - u < tol2)
                    dd = sign_of(tol1, xm - x);
            }
        } else {
            e = x >= xm ? a - x : b - x;
            dd = CGOLD * e;
        }
        double u = cm_fabs(dd) >= tol1 ? x + dd : x + sign_of(tol1, dd);
        double fu = line_score(t, p, d, u);
        if (fu <= fx) {
            if (u >= x)
                a = x;
            else
                b = x;
            v = w; w = x; x = u;
            fv = fw; fw = fx; fx = fu;
        } else {
            if (u < x)
                a = u;
            else
                b = u;
            if (fu <= fw || w == x) {
                v = w; w = u; fv = fw; fw = fu;
            } else if (fu <= fv || v == x || v == w) {
                v = u; fv = fu;
            }
        }
    }
    *fret = fx;
    return x;
}

/* Powell's method from p (directions: the axes times 0.3), until the score stops falling or the budget ends */
static void powell(struct tune *t, double *p, double f0)
{
    double xi[TUNE_PARAMS][TUNE_PARAMS], pt[TUNE_PARAMS], ptt[TUNE_PARAMS], xit[TUNE_PARAMS];
    memset(xi, 0, sizeof xi);
    for (int i = 0; i < TUNE_PARAMS; i++)
        xi[i][i] = 0.3;
    double fret = f0;                   /* the score at p, already computed */
    for (int iter = 0; iter < 50 && t->evals < t->budget; iter++) {
        double fp = fret, del = 0.0;
        int big = 0;
        memcpy(pt, p, sizeof pt);
        for (int i = 0; i < TUNE_PARAMS; i++) {
            double fptt = fret;
            double a = line_min(t, p, xi[i], fret, &fret);
            for (int j = 0; j < TUNE_PARAMS; j++) {
                xi[i][j] *= a;
                p[j] += xi[i][j];
            }
            if (fptt - fret > del) {
                del = fptt - fret;
                big = i;
            }
        }
        if (2.0 * (fp - fret) <= 1e-4 * (cm_fabs(fp) + cm_fabs(fret)) + 1e-25)
            break;
        for (int j = 0; j < TUNE_PARAMS; j++) {
            ptt[j] = 2.0 * p[j] - pt[j];
            xit[j] = p[j] - pt[j];
        }
        double fptt = score(t, ptt);
        if (fptt < fp) {
            double s = fp - fret - del;
            double tt = 2.0 * (fp - 2.0 * fret + fptt) * s * s - del * (fp - fptt) * (fp - fptt);
            if (tt < 0.0) {
                double a = line_min(t, p, xit, fret, &fret);
                for (int j = 0; j < TUNE_PARAMS; j++) {
                    xit[j] *= a;
                    p[j] += xit[j];
                }
                memcpy(xi[big], xi[TUNE_PARAMS - 1], sizeof xi[big]);
                memcpy(xi[TUNE_PARAMS - 1], xit, sizeof xit);
            }
        }
    }
}

/* ================================================================== the check */

/* the error-to-signal ratio (dB) of y against the check's weighted recording, at y's best gain and at the best lag in
   -TUNE_LAG .. TUNE_LAG; that gain into *gain */
static double check_score(const struct tune_data *d, const float *y, double *gain)
{
    double best = TUNE_BAD;
    *gain = 1.0;
    for (int lag = -TUNE_LAG; lag <= TUNE_LAG; lag++) {
        double yt = 0.0, yy = 0.0;
        for (int p = 0; p < d->parts; p++) {
            int i0 = d->start[p] > TUNE_LAG ? d->start[p] : TUNE_LAG;
            int i1 = d->start[p] + d->len[p] < d->n - TUNE_LAG ? d->start[p] + d->len[p] : d->n - TUNE_LAG;
            for (int i = i0; i < i1; i++) {
                double yv = (double)y[i - lag] * (double)d->w[p];
                yt += yv * (double)d->tw[i];
                yy += yv * yv;
            }
        }
        if (!(yy > 0.0) || !(d->tt > 0.0))
            continue;
        double e = 1.0 - yt * yt / (yy * d->tt);
        if (e < 1e-12)
            e = 1e-12;
        double s = 10.0 * cm_log10(e);
        if (s < best) {
            best = s;
            *gain = yt / yy;
        }
    }
    return best;
}

/* the whole clone (in, fir_a[len_a], fir_b[len_b]) on the check's parts, scored */
static double check_clone(struct tune *t, const struct tune_data *d, const struct fit_iir *in, const float *fir_a,
                          int len_a, const float *fir_b, int len_b, double *gain)
{
    float *y = fit_alloc((uint32_t)d->n * 4u);
    tune_play(t, in, fir_a, len_a, d->x, d->n, y);
    fit_fir_apply(&t->f, fir_b, len_b, y, d->n, y);
    double s = check_score(d, y, gain);
    fit_free(y);
    return s == s ? s : TUNE_BAD;
}

/* ================================================================== the stage */

int fit_tune(const float *sent, const float *ret, int n, int latency, int fs, int nocab, int budget,
             struct fit_record *rec, struct fit_tune_info *info)
{
    struct fit_tune_info dummy;
    if (!info)
        info = &dummy;
    memset(info, 0, sizeof *info);
    if (fs != TUNE_RATE)
        return FIT_TUNE_SKIPPED;
    if (latency < 0 || n - latency < 50 * fs)
        return FIT_TUNE_SKIPPED;
    if (rec->fir_a_len < 1 || rec->fir_a_len > TUNE_FIR_A || rec->fir_a_off < 0 || rec->fir_b_off < 0 ||
        rec->fir_b_len < 1 || rec->fir_b_len > 2048 ||
        rec->fir_a_off + rec->fir_a_len > (int)(sizeof rec->data / 4) ||
        rec->fir_b_off + rec->fir_b_len > (int)(sizeof rec->data / 4))
        return FIT_TUNE_SKIPPED;
    const float *r = ret + latency;

    struct tune *t = fit_alloc_fast((uint32_t)sizeof *t);     /* the hot work arrays in fast memory */
    memset(t, 0, sizeof *t);
    fit_fft_init(&t->f.fft);
    for (int j = 0; j < TUNE_NFFT / 2; j++) {
        t->tc[j] = (float)t->f.fft.c[j * (FIT_FFT_MAX / TUNE_NFFT)];
        t->ts[j] = (float)t->f.fft.s[j * (FIT_FFT_MAX / TUNE_NFFT)];
    }
    t->f.fs = (float)fs;
    memcpy(t->f.sat, rec->sat, sizeof t->f.sat);
    t->rec = rec;
    t->info = info;
    uint32_t tm0 = now();
    t->len_b = nocab ? 512 : TUNE_BLOCK;
    t->budget = budget;
    t->best = TUNE_BAD;
    t->eq = fit_alloc(TUNE_EQ_TAPS * 4u);
    t->fir_a = fit_alloc(TUNE_FIR_A * 4u);
    t->fir_b = fit_alloc((uint32_t)t->len_b * 4u);
    t->best_b = fit_alloc((uint32_t)t->len_b * 4u);
    t->r = fit_alloc((uint32_t)t->len_b * 8u);
    t->c = fit_alloc((uint32_t)t->len_b * 8u);
    t->lv_f = fit_alloc((uint32_t)t->len_b * 8u);
    t->lv_b = fit_alloc((uint32_t)t->len_b * 8u);
    t->lv_x = fit_alloc((uint32_t)t->len_b * 8u);
    t->fre = fit_alloc_fast(TUNE_NFFT * 4u);
    t->fim = fit_alloc_fast(TUNE_NFFT * 4u);
    t->acc = fit_alloc_fast(4u * TUNE_BINS * 8u);
    t->spec[0] = fit_alloc_fast(4u * TUNE_BINS * 4u);
    t->spec[1] = fit_alloc_fast(4u * TUNE_BINS * 4u);

    /* the delay: the start's clone (flat EQ) scored against the recording at each delay (the parts' weights those of
       delay 0 throughout, then set for the delay chosen) */
    double q[TUNE_PARAMS] = { 0 };
    struct fit_iir in;
    int delay = 16;
    double dbest = TUNE_BAD;
    data_build(&t->d, sent, r, FIT_PARTS, 3, 0);
    t->blocks = (t->d.n + TUNE_BLOCK - 1) / TUNE_BLOCK;
    t->z = fit_alloc((uint32_t)t->d.n * 4u);
    tune_model(t, q, &in, t->fir_a);
    tune_play(t, &in, t->fir_a, TUNE_FIR_A, t->d.x, t->d.n, t->z);
    data_weigh(&t->d, t->z);
    double ds[(TUNE_DELAY_MAX - TUNE_DELAY_MIN) / 2 + 1];
    for (int k = 0; TUNE_DELAY_MIN + 2 * k <= TUNE_DELAY_MAX; k++)
        ds[k] = TUNE_BAD + 1.0;                                       /* not scored */
    for (int k = 0; TUNE_DELAY_MIN + 2 * k <= TUNE_DELAY_MAX; k += TUNE_DELAY_STEP / 2) {
        data_target(&t->d, r, FIT_PARTS, TUNE_DELAY_MIN + 2 * k, 1);
        ds[k] = fit_fir_b(t, t->fir_b);
        if (ds[k] < dbest)
            dbest = ds[k];
        if (fit_progress)
            fit_progress(1, 0, budget);
    }
    if (TUNE_DELAY_STEP > 2) {          /* below the first coarse delay within 0.1 dB, the fine ones */
        int k0 = 0;
        while (!(ds[k0] <= dbest + 0.1))
            k0 += TUNE_DELAY_STEP / 2;
        for (int k = k0 - TUNE_DELAY_STEP / 2 + 1; k < k0; k++) {
            if (k < 0)
                continue;
            data_target(&t->d, r, FIT_PARTS, TUNE_DELAY_MIN + 2 * k, 1);
            ds[k] = fit_fir_b(t, t->fir_b);
            if (ds[k] < dbest)
                dbest = ds[k];
        }
    }
    for (int k = (TUNE_DELAY_MAX - TUNE_DELAY_MIN) / 2; k >= 0; k--)  /* the shortest within 0.1 dB of the best: */
        if (ds[k] <= dbest + 0.1)                                     /* past it the score is flat (FIR B takes */
            delay = TUNE_DELAY_MIN + 2 * k;                           /* the rest), and each sample is latency */
    info->delay = delay;
    data_target(&t->d, r, FIT_PARTS, delay, 0);
    t->tspec = fit_alloc((uint32_t)(t->blocks + 3) * 2u * TUNE_BINS * 4u);
    recording_spectra(t);
    info->ms_delay = now() - tm0;
    info->ms_corr = info->ms_solve = 0;

    /* the search */
    int status = FIT_TUNE_KEPT;
    int silent = !(t->d.tt > 0.0);           /* or a part 60 dB under the loudest (a recording that stopped) */
    double loud = 0.0;
    for (int p = 0; p < 3; p++)
        loud = t->d.rms[p] > loud ? t->d.rms[p] : loud;
    for (int p = 0; p < 3; p++)
        silent |= !(t->d.rms[p] > loud * 1e-3) || !(t->d.w[p] > 0.0f);
    if (!silent) {
        info->start = score(t, q);
        powell(t, q, info->start);
    }
    info->evals = t->evals;
    info->stopped = t->stop;
    info->end = silent ? 0.0 : t->best;
    data_free(&t->d);
    fit_free(t->z);
    fit_free(t->tspec);
    t->tspec = 0;

    uint32_t tm1 = now();
    if (!silent && !t->stop) {
        /* the check: the analysis' clone against the tuned one */
        struct tune_data cd;
        data_build(&cd, sent, r, &CHECK_PART, 1, delay);
        double g0, g1;
        info->check_before = check_clone(t, &cd, &rec->iir_in, rec->data + rec->fir_a_off, rec->fir_a_len,
                                         rec->data + rec->fir_b_off, rec->fir_b_len, &g0);
        tune_model(t, t->best_q, &in, t->fir_a);
        info->check_after = check_clone(t, &cd, &in, t->fir_a, TUNE_FIR_A, t->best_b, t->len_b, &g1);
        /* the level stays FIR B's least-squares one (the recording's on the search's parts); the check's gains, the
           tuned clone's over the analysis', for the record */
        info->gain = g0 > 0.0 && g1 > 0.0 ? (float)(g1 / g0) : 1.0f;
        data_free(&cd);
        for (int b = 0; b < TUNE_BANDS; b++)
            info->gain_db[b] = (float)(18.0 * tanh_d(t->best_q[b] / 18.0));
        info->lowpass_hz = (float)(16000.0 * cm_exp(0.6931471805599453 * clamp_d(t->best_q[TUNE_BANDS], -4.0, 0.4)));
        info->lowpass_q = (float)(0.7071067811865476 *
                                  cm_exp(0.6931471805599453 * clamp_d(t->best_q[TUNE_BANDS + 1], -2.0, 2.0)));

        int finite = 1;
        for (int i = 0; i < TUNE_FIR_A; i++)
            finite &= (cm_fbits(t->fir_a[i]) & 0x7f800000u) != 0x7f800000u;
        for (int i = 0; i < t->len_b; i++)
            finite &= (cm_fbits(t->best_b[i]) & 0x7f800000u) != 0x7f800000u;
        if (finite && info->check_after < info->check_before - TUNE_MARGIN) {
            rec->iir_in = in;
            rec->fir_a_off = 0;
            rec->fir_a_len = TUNE_FIR_A;
            rec->fir_b_off = TUNE_FIR_A;
            rec->fir_b_len = t->len_b;
            memset(rec->data, 0, sizeof rec->data);
            memcpy(rec->data, t->fir_a, TUNE_FIR_A * 4u);
            memcpy(rec->data + TUNE_FIR_A, t->best_b, (size_t)t->len_b * 4u);
            status = FIT_TUNE_DONE;
        }
    }
    info->ms_check = now() - tm1;

    fit_free(t->fre);
    fit_free(t->fim);
    fit_free(t->acc);
    fit_free(t->spec[0]);
    fit_free(t->spec[1]);
    fit_free(t->eq);
    fit_free(t->fir_a);
    fit_free(t->fir_b);
    fit_free(t->best_b);
    fit_free(t->r);
    fit_free(t->c);
    fit_free(t->lv_f);
    fit_free(t->lv_b);
    fit_free(t->lv_x);
    fit_free(t);
    return status;
}
