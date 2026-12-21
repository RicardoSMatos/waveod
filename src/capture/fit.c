/*
 * The capture analysis' top level (capture/fit.h): with the test signal as it went out and as it came back, it fits
 * the clone (struct fit: the saturation, FIR A, FIR B, the IIRs) stage by stage, each stage on its own part of the
 * signal:
 *   1. the setup (fit_setup: sizes, a unit clone) and the parts' places in the two buffers (parts_init, parts_place,
 *      which also takes the recording's trend out);
 *   2. the ramp (0 .. 5 s) -> the saturation (fit_ramp.c);
 *   3. the noise (6 .. 21 s) -> the model's response against the target's (fit_model_response, into a spectrum of
 *      nbins bins, `lin` below);
 *   4. the sweep (23 .. 28 s) -> the spectrum match (fit_match.c: `lin` and three more nbins buffers);
 *   5. two curves over the bins (ones; a taper: ones up to the 80 Hz bin, then a line down to 0.5 at Nyquist): the
 *      refinement's first correction and its exponent's taper;
 *   6. three refinement stages (fit_refine.c), on the sweep (3 passes), the noise (2) and the chirps (30 .. 50 s, 5);
 *   7. the capture written into the caller's record, and checked for NaNs and infinities.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* ================================================================== the setup */

/* the power of two nearest above n (by the float log, then rounded) */
static int pow2_above(int n)
{
    return (int)((double)cm_powf(2.0f, __builtin_ceilf(cm_log10f((float)n) * 3.32192802f)) + 0.5);
}

/* the clone's two IIRs: unity, or after the FIRs a 2nd-order high-pass near 20 Hz for a target with a cabinet (the
   coefficients for 44.1 kHz; at another rate both stay unity) */
static const struct fit_iir IIR_UNITY = { 1.0, 0.0, 0.0, 0.0, 0.0 };
static const struct fit_iir IIR_HP20 = { 0.9959782830249138, -1.9919565660498275, 0.9959782830249138,
                                         -1.991940391776998, 0.991972740322657 };

/* the sizes for the sample rate fs (FIR A 128 taps and FIR B 512 (no cabinet) or 2048 at 44.1 kHz, spectra of 2048
   points, all to powers of two) */
static void fit_sizes(struct fit *f, int fs, int nocab)
{
    f->fs = (float)fs;
    f->nocab = nocab;
    float nyq = f->fs * 0.5f;
    f->inv_nyq = 1.0f / nyq;
    float ratio = div_refined(f->fs, 44100.0f, 2.26757365e-05f);       /* fs / 44100 */
    int nfft = (int)(ratio * 2048.0f);
    f->nfft = pow2_above(nfft);
    f->nbins = (int)__builtin_ceilf((float)f->nfft * 0.5f + 1.0f);
    f->len_a = pow2_above((int)(ratio * 128.0f));
    f->len_b = pow2_above(nocab ? (int)(ratio * 512.0f) : nfft);
    f->seg_len = (int)((double)(f->fs * 0.125f) + 0.5);
}

/* the mel grid and a unit clone (both FIRs unit impulses, the saturation at 0.5, the IIRs as above) */
static void fit_setup(struct fit *f)
{
    /* the mel grid: mel(f) = 2595 log10(1 + f / 700), 80 Hz .. 10 kHz in 511 equal float steps (added up), each
       back in Hz; the ends exact */
    float mel_lo = (float)(cm_log10(cm_double(0x3FF1D41D40000000ull)) * 2595.0);  /* log10(1 + 80/700) */
    float mel_hi = (float)(cm_log10(cm_double(0x402E924920000000ull)) * 2595.0);  /* log10(1 + 10000/700) */
    float step = div_refined(mel_hi - mel_lo, 511.0f, 0.00195694715f);
    float mel = mel_lo;
    f->mel_hz[0] = 80.0f;
    for (int k = 1; k < FIT_MEL_N - 1; k++) {
        mel = mel + step;
        f->mel_hz[k] = (cm_powf(10.0f, div_refined(mel, 2595.0f, 0.000385356456f)) - 1.0f) * 700.0f;
    }
    f->mel_hz[FIT_MEL_N - 1] = 10000.0f;

    /* the unit clone */
    f->fir_a = fit_alloc((uint32_t)f->len_a * 4u);
    f->fir_b = fit_alloc((uint32_t)f->len_b * 4u);
    memset(f->fir_a, 0, (size_t)f->len_a * 4u);
    memset(f->fir_b, 0, (size_t)f->len_b * 4u);
    f->fir_a[0] = 1.0f;
    f->fir_b[0] = 1.0f;
    for (int k = 0; k < 4; k++)
        f->sat[k] = 0.5f;
    f->iir_in = IIR_UNITY;
    f->iir_out = f->nocab || f->fs != 44100.0f ? IIR_UNITY : IIR_HP20;
}

/* ================================================================== the recording */

/* the test signal's parts in the sent and the recorded buffers */
struct fit_parts {
    float ramp_len, noise_len, sweep_len, chirps_len;   /* in samples: 5, 15, 5 and 20 s */
    const float *sent, *sent_noise, *sent_sweep, *sent_chirps;  /* at 0 s (the ramp), 6, 23 and 30 s */
    float *ret, *ret_noise, *ret_sweep, *ret_chirps;            /* the same in the recording, after the latency */
};

/* the parts' lengths for a sample rate */
static void parts_init(struct fit_parts *p, int fs)
{
    float f = (float)fs;
    p->ramp_len = f * 5.0f;
    p->sweep_len = f * 5.0f;
    p->noise_len = f * 15.0f;
    p->chirps_len = f * 20.0f;
}

/* takes the recording's mean out, then its least-squares line (over t = 1 .. n), in place; float sums in two lanes,
   the even and the odd samples, each with its own sums, then the last if n is odd */
static void detrend(float *y, int n)
{
    if (n <= 0)
        return;
    float mean = fit_sum_pairs(y, n) / (float)n;
    for (int i = 0; i < n; i++)
        y[i] = y[i] - mean;

    float st[2] = { 0 }, sy[2] = { 0 }, stt[2] = { 0 }, sty[2] = { 0 };
    for (int i = 0; i < (n & ~1); i++) {
        int lane = i & 1;
        float t = (float)(i + 1);
        sy[lane] = sy[lane] + y[i];
        sty[lane] = t * y[i] + sty[lane];
        stt[lane] = t * t + stt[lane];
        st[lane] = t + st[lane];
    }
    float Sy = sy[0] + sy[1], Sty = sty[1] + sty[0], Stt = stt[1] + stt[0], St = st[1] + st[0];
    if (n & 1) {
        float t = (float)n;
        Sy = Sy + y[n - 1];
        Sty = t * y[n - 1] + Sty;
        Stt = t * t + Stt;
        St = t + St;
    }
    float N = (float)n;
    float slope = (Sty * N - St * Sy) / (Stt * N - St * St);
    float icpt = (Sy - St * slope) / N;
    for (int i = 0; i < n; i++)
        y[i] = y[i] - (icpt + slope * (float)(i + 1));
}

/* places the parts in the two buffers (the recording's after the latency) and takes the recording's trend out */
static void parts_place(struct fit_parts *p, int fs, const float *sent, float *ret, int n, int latency)
{
    p->sent = sent;
    p->sent_noise = sent + 6 * fs;
    p->sent_sweep = sent + 23 * fs;
    p->sent_chirps = sent + 30 * fs;
    detrend(ret, n);
    float *r = ret + latency;
    p->ret = r;
    p->ret_noise = r + 6 * fs;
    p->ret_sweep = r + 23 * fs;
    p->ret_chirps = r + 30 * fs;
}

/* ================================================================== the weights, the record */

/* the refinement's order: the part (0 the noise, 1 the sweep, 2 the chirps) and its number of passes */
static const struct { int part, passes; } REFINE_ORDER[3] = { { 1, 3 }, { 0, 2 }, { 2, 5 } };

/* the two weight curves over the nbins bins (5. above): flat all ones; taper the same up to bin lo - 1 (lo =
   floor(80 Hz / nyquist x nbins), the floor in double), then from there a line of nbins - lo float steps of
   -0.5 / (nbins - lo), added up one by one, its last point set to 0.5 exactly: 1 at bin lo - 1 down to 0.5 at
   Nyquist */
static void fit_weights(const struct fit *f, float *flat, float *taper)
{
    int n = f->nbins;
    for (int i = 0; i < n; i++)
        flat[i] = 1.0f;
    memcpy(taper, flat, (size_t)((uint32_t)n << 2));

    int lo = (int)sat32(cm_floor((double)(f->inv_nyq * 80.0f * (float)n)));
    int cnt = n - lo;
    float *line = fit_alloc((uint32_t)(cnt + 1) << 2);
    float step = -0.5f / (float)cnt;
    line[0] = 1.0f;
    for (int i = 1; i <= cnt; i++)
        line[i] = line[i - 1] + step;
    line[cnt] = 0.5f;
    memcpy(taper + lo - 1, line, (size_t)((uint32_t)(cnt + 1) << 2));
    fit_free(line);
}

/* the capture into the record (7. above): the IIRs, the saturation, the lengths, then the data area cleared and the
   IRs copied to the offsets the record itself gives (FIR A at 0, FIR B right after it) */
static void fit_write_record(const struct fit *f, struct fit_record *rec)
{
    rec->zero[0] = 0;
    rec->zero[1] = 0;
    rec->data_bytes = sizeof rec->data;
    memcpy(&rec->iir_in, &f->iir_in, sizeof rec->iir_in);
    memcpy(&rec->iir_out, &f->iir_out, sizeof rec->iir_out);
    memcpy(rec->sat, f->sat, sizeof rec->sat);
    rec->fir_a_off = 0;
    rec->fir_a_len = f->len_a;
    rec->fir_b_off = f->len_a;
    rec->fir_b_len = f->len_b;
    memset(rec->data, 0, sizeof rec->data);
    memcpy(rec->data + rec->fir_a_off, f->fir_a, (size_t)((uint32_t)rec->fir_a_len << 2));
    memcpy(rec->data + rec->fir_b_off, f->fir_b, (size_t)((uint32_t)rec->fir_b_len << 2));
}

/* a double / a float neither NaN nor infinite, by its exponent field */
static int finite_d(double x) { return (cm_hi(x) & 0x7ff00000u) != 0x7ff00000u; }
static int finite_f(float x) { return (cm_fbits(x) & 0x7f800000u) != 0x7f800000u; }

/* every number of the record finite */
static int fit_record_finite(const struct fit_record *rec)
{
    const struct fit_iir *iir[2] = { &rec->iir_in, &rec->iir_out };
    for (int k = 0; k < 2; k++)
        if (!finite_d(iir[k]->b0) || !finite_d(iir[k]->b1) || !finite_d(iir[k]->b2) || !finite_d(iir[k]->a1) ||
            !finite_d(iir[k]->a2))
            return 0;
    for (int k = 0; k < 4; k++)
        if (!finite_f(rec->sat[k]))
            return 0;
    for (uint32_t k = 0; k < sizeof rec->data / sizeof rec->data[0]; k++)
        if (!finite_f(rec->data[k]))
            return 0;
    return 1;
}

/* ================================================================== the analysis */

int (*fit_progress)(int stage, int done, int total);
static int steps;                       /* the analysis' steps done (fit_step) */
static struct {
    int stage, done, total;             /* the last report, repeated by fit_poll */
    uint32_t at;                        /* when (fit_clock) */
    int stopped;                        /* the hook asked to end */
} rp;

int fit_report(int stage, int done, int total)
{
    rp.stage = stage;
    rp.done = done;
    rp.total = total;
    rp.at = fit_clock ? fit_clock() : 0u;
    if (fit_progress && fit_progress(stage, done, total))
        rp.stopped = 1;
    return rp.stopped;
}

void fit_poll(void)
{
    if (fit_progress && fit_clock && fit_clock() - rp.at >= 100u)
        fit_report(rp.stage, rp.done, rp.total);
}

int fit_stopped(void) { return rp.stopped; }

void fit_step(void)
{
    steps++;
    fit_report(0, steps, FIT_STEPS);
}

int fit_analysis(const float *sent, float *ret, int n, int latency, int fs, int nocab, struct fit_record *rec)
{
    /* the sizes need FFTs of at most FIT_FFT_MAX points and the record room for both FIRs: 44.1 kHz at most */
    if (fs < FIT_RATE_MIN || fs > FIT_RATE_MAX)
        return FIT_BAD_RATE;
    if (latency < 0 || n - latency < 50 * fs)           /* the chirps end at 50 s */
        return FIT_TOO_SHORT;

    steps = 0;
    rp.stopped = 0;
    fit_report(0, 0, FIT_STEPS);
    /* 1. the setup and the parts (a stop leaves what it took of the capture heap: capture_begin starts it anew) */
    struct fit *f = fit_alloc_fast((uint32_t)sizeof *f);         /* its FFT work arrays: hot */
    memset(f, 0, sizeof *f);
    fit_sizes(f, fs, nocab);
    fit_fft_init(&f->fft);
    fit_setup(f);
    struct fit_parts parts;
    parts_init(&parts, fs);
    parts_place(&parts, fs, sent, ret, n, latency);

    /* 2. the ramp -> the saturation */
    fit_ramp(parts.sent, parts.ret, sat32(parts.ramp_len), f->fs, f->sat);
    fit_step();
    if (rp.stopped)
        return FIT_STOPPED;

    /* 3. the noise -> the model's response */
    uint32_t bytes = (uint32_t)f->nbins << 2;
    float *lin = fit_alloc(bytes);
    fit_model_response(f, parts.sent_noise, parts.ret_noise, sat32(parts.noise_len), lin);
    fit_step();
    if (rp.stopped)
        return FIT_STOPPED;

    /* 4. the sweep -> the spectrum match */
    float *s1 = fit_alloc(bytes), *s2 = fit_alloc(bytes), *s3 = fit_alloc(bytes);
    fit_match_sweep(f, parts.sent_sweep, parts.ret_sweep, sat32(parts.sweep_len), lin, s1, s2, s3);
    fit_step();
    if (rp.stopped)
        return FIT_STOPPED;

    /* 5. the curves */
    float *ones = fit_alloc(bytes), *taper = fit_alloc(bytes);
    fit_weights(f, ones, taper);

    /* 6. the three refinement stages */
    const float *const part_sent[3] = { parts.sent_noise, parts.sent_sweep, parts.sent_chirps };
    float *const part_ret[3] = { parts.ret_noise, parts.ret_sweep, parts.ret_chirps };
    const int part_len[3] = { sat32(parts.noise_len), sat32(parts.sweep_len), sat32(parts.chirps_len) };
    for (int p = 0; p < 3; p++) {
        int m = REFINE_ORDER[p].part;
        fit_refine(f, part_sent[m], part_ret[m], part_len[m], REFINE_ORDER[p].passes, s1, s2, s3, ones, taper);
        if (rp.stopped)
            return FIT_STOPPED;
    }
    fit_free(ones);
    fit_free(taper);
    fit_free(lin);
    fit_free(s1);
    fit_free(s2);
    fit_free(s3);

    /* 7. the capture */
    fit_write_record(f, rec);
    fit_free(f->fir_a);
    fit_free(f->fir_b);
    fit_free(f);
    return fit_record_finite(rec) ? FIT_OK : FIT_NOT_FINITE;
}
