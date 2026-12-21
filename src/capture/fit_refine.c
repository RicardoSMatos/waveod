/*
 * The capture analysis' refinement stage: how the clone's linear response is split between FIR A (before the
 * saturator) and FIR B (after it).
 *
 * The analysis calls it three times, once per part of the test signal, after the sweep stage (fit_match_sweep) has
 * left three spectra of f->nbins bins:
 *     the sweep (5 s, 3 passes), then the noise (15 s, 2 passes), then the chirps (20 s, 5 passes)
 *
 *   a_mag[nbins]  FIR A's magnitude response, as wanted: at first the sweep stage's ratio, the noise's |H| over the
 *                 sweep's (|H|: Welch's H1 from the clone's output to the recording, fit_transfer)
 *   b_mag[nbins]  the magnitude the stages after the saturator are assumed to have: at first the sweep's |H|
 *                 (smoothed and floored by the sweep stage)
 *   freqs[nbins]  the bins' frequencies (fit_transfer and fit_smooth_mel write them again on the way)
 *
 * a_mag x b_mag is the clone's whole linear response; a pass moves part of it from one side of the saturator to
 * the other without changing the product, towards the split at which the post-filter the target asks for is the
 * one assumed. One pass:
 *   1. the correction c = clamp(c^(rate x taper), 0.2, 5) per bin (c from the last pass, 1 at first; taper: 1 up to
 *      80 Hz, then down to 0.5 at the Nyquist frequency, from the caller; rate 1, x 0.9 every pass), smoothed twice
 *      through the mel scale (fit_smooth_mel);
 *   2. b_mag *= c, a_mag /= c; a_mag smoothed below 60 Hz (fit_spectrum_smooth) and resampled onto f->len_a bins
 *      (fit_smooth_mel), and FIR A = its minimum-phase response (fit_min_phase_ir);
 *   3. the clone up to FIR B played on the sent signal: IIR in, FIR A, the saturator at 4x (fit_model_nonlinear),
 *      IIR out;
 *   4. post = |H| from that output to the target's recording (fit_transfer: |Sxy| / Sxx): what the stages after the
 *      saturator have to be; the next c = post / b_mag, smoothed through the mel scale; and FIR B = the
 *      minimum-phase response of post itself (fit_min_phase_ir, nbins bins -> f->len_b taps; not of the smoothed c);
 *   5. FIR B played after them, and resid = |H| from the whole clone to the recording (fit_transfer): 1 where it
 *      matches; the pass's error = the mean of |ln(resid + 2^-23)| at the 512 mel points of f->mel_hz (80 Hz ..
 *      10 kHz);
 *   6. an error below the best so far: this pass is the best (c, both FIRs, a_mag and b_mag saved); more than 1.2
 *      times the best: back to the best, and the rate halved; else nothing.
 * At the end the best pass' FIR A, FIR B, a_mag and b_mag are put back (c is not an output). The best so far starts
 * at an error of 100 with a snapshot of zeros (c: ones): when no pass is ever the best (no passes, or every error NaN
 * or 100 or more), FIR A, FIR B, a_mag and b_mag come back as zeros.
 *
 * The 2nd fit_smooth_mel call of a pass reads its frequencies from the buffer the 1st wrote and writes freqs; the
 * 4th reads and writes freqs, the same buffer.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* the stage's buffers, all in one heap block */
struct refine_work {
    float *corr;                    /* c, then the next c (post / b_mag, smoothed) */
    float *taper;                   /* the exponent per bin (a copy of the caller's) */
    float *work;                    /* c smoothed once; post / b_mag before its smoothing */
    float *resid_mel;               /* resid at the 512 mel points */
    float *grid;                    /* a mel smoothing's output frequencies (the next one's input frequencies) */
    float *post;                    /* |H| from the clone up to FIR B to the recording */
    float *resid;                   /* |H| from the whole clone to the recording */
    float *best_corr;               /* the best pass' c (at first a copy of the ones) */
    float *best_a_mag, *best_b_mag; /* (nbins each up to here) */
    float *a_short;                 /* a_mag on len_a bins */
    float *best_fir_a;              /* len_a */
    float *best_fir_b;              /* len_b */
    float *y;                       /* n: the clone's output */
};

static void refine_carve(struct refine_work *w, float *base, int nbins, int len_a, int len_b)
{
    float **parts[10] = { &w->corr, &w->taper, &w->work, &w->resid_mel, &w->grid, &w->post, &w->resid, &w->best_corr,
                          &w->best_a_mag, &w->best_b_mag };
    for (int k = 0; k < 10; k++)
        *parts[k] = base + k * nbins;
    w->a_short = base + 10 * nbins;
    w->best_fir_a = w->a_short + len_a;
    w->best_fir_b = w->best_fir_a + len_a;
    w->y = w->best_fir_b + len_b;
}

/* step 1's power: c = c^(rate taper), limited to 0.2 .. 5 (compared and limited in double; a NaN stays) */
static void refine_correction_power(float *corr, const float *taper, float rate, int nbins)
{
    for (int k = 0; k < nbins; k++) {
        float p = cm_powf(corr[k], rate * taper[k]);
        double v = 5.0f < p ? 5.0 : (double)p < 0.2 ? 0.2 : (double)p;
        corr[k] = (float)v;
    }
}

/* the clone up to FIR B on x[n] into y (step 3), from rest */
static void refine_play_pre(struct fit *f, const float *x, float *y, int n)
{
    fit_iir_run(&f->iir_in, x, y, n);
    fit_fir_apply(f, f->fir_a, f->len_a, y, n, y);
    fit_model_nonlinear(f, y, n, y);
    fit_iir_run(&f->iir_out, y, y, n);
}

/* step 5's error: the mean of |ln(r + 2^-23)| over the 512 mel points (the sum in float, each term added in double;
   the mean by the exponent: / 512) */
static float refine_mel_error(const float *resid_mel)
{
    float acc = 0.0f;
    for (int j = 0; j < FIT_MEL_N; j++)
        acc = (float)(cm_fabs(cm_log((double)(resid_mel[j] + 1.1920929e-07f))) + (double)acc);
    return acc * 0.001953125f;
}

/* the best pass' state <-> its snapshot (save: into the snapshot; else back from it) */
static void refine_snapshot(const struct fit *f, struct refine_work *w, int save, float *a_mag, float *b_mag)
{
    float *fir_a = f->fir_a, *fir_b = f->fir_b;
    size_t nb = (size_t)(uint32_t)f->nbins * 4u, la = (size_t)(uint32_t)f->len_a * 4u;
    size_t lb = (size_t)(uint32_t)f->len_b * 4u;
    if (save) {
        memcpy(w->best_corr, w->corr, nb);
        memcpy(w->best_fir_a, fir_a, la);
        memcpy(w->best_fir_b, fir_b, lb);
        memcpy(w->best_a_mag, a_mag, nb);
        memcpy(w->best_b_mag, b_mag, nb);
    } else {
        memcpy(w->corr, w->best_corr, nb);
        memcpy(fir_a, w->best_fir_a, la);
        memcpy(fir_b, w->best_fir_b, lb);
        memcpy(a_mag, w->best_a_mag, nb);
        memcpy(b_mag, w->best_b_mag, nb);
    }
}

/* the stage: x[n] the sent part, ref the recorded one, passes the number of passes; a_mag, b_mag, freqs as above;
   ones and taper: the first correction and its exponent per bin (nbins each); the clone's FIR A and FIR B (f->fir_a,
   f->fir_b) are its outputs */
void fit_refine(struct fit *f, const float *x, const float *ref, int n, int passes, float *a_mag, float *b_mag,
                float *freqs, const float *ones, const float *taper)
{
    const int nbins = f->nbins, len_a = f->len_a, len_b = f->len_b;
    float *fir_a = f->fir_a, *fir_b = f->fir_b;
    uint32_t words = (uint32_t)nbins * 10u + (uint32_t)len_a * 2u + (uint32_t)len_b + (uint32_t)n;
    float *base = fit_alloc(words << 2);
    struct refine_work w;
    refine_carve(&w, base, nbins, len_a, len_b);
    uint32_t nb = (uint32_t)nbins << 2;
    memcpy(w.corr, ones, nb);
    memcpy(w.taper, taper, nb);
    memcpy(w.work, w.corr, nb);
    memcpy(w.best_corr, w.corr, nb);
    memset(w.best_a_mag, 0, nb);                    /* the snapshot of zeros (see the top) */
    memset(w.best_b_mag, 0, nb);
    memset(w.best_fir_a, 0, (uint32_t)len_a << 2);
    memset(w.best_fir_b, 0, (uint32_t)len_b << 2);

    float rate = 1.0f, best = 100.0f;
    for (int pass = 0; pass < passes; pass++) {
        fit_step();
        if (fit_stopped())                  /* the caller ends it (fit.h fit_progress) */
            return;
        /* 1. the correction */
        refine_correction_power(w.corr, w.taper, rate, nbins);
        float next_rate = rate * 0.9f;
        fit_smooth_mel(w.corr, freqs, nbins, nbins, 1, w.work, w.grid);
        fit_smooth_mel(w.work, w.grid, nbins, nbins, 1, w.corr, freqs);

        /* 2. the split moves by c; FIR A from a_mag */
        for (int k = 0; k < nbins; k++)
            b_mag[k] = b_mag[k] * w.corr[k];
        for (int k = 0; k < nbins; k++)
            a_mag[k] = a_mag[k] / w.corr[k];
        fit_spectrum_smooth(f, a_mag, nbins, 60.0f);
        fit_smooth_mel(a_mag, freqs, nbins, len_a, 1, w.a_short, w.grid);
        fit_min_phase_ir(w.a_short, len_a, fir_a, len_a);

        /* 3, 4. the clone up to FIR B, what is left for after the saturator, the next c and FIR B */
        refine_play_pre(f, x, w.y, n);
        fit_transfer(f, w.y, ref, n, w.post, freqs);
        for (int k = 0; k < nbins; k++)
            w.work[k] = (float)((1000000.0 * (double)w.post[k]) / (1000000.0 * (double)b_mag[k] + 0x1p-23));
        fit_smooth_mel(w.work, freqs, nbins, nbins, 1, w.corr, freqs);
        fit_min_phase_ir(w.post, nbins, fir_b, len_b);

        /* 5. the whole clone against the recording */
        fit_fir_apply(f, fir_b, len_b, w.y, n, w.y);
        fit_transfer(f, w.y, ref, n, w.resid, freqs);
        fit_interp_linear(freqs, nbins, w.resid, f->mel_hz, FIT_MEL_N, w.resid_mel);
        float e = refine_mel_error(w.resid_mel);

        /* 6. keep the best, step back from a much worse one */
        rate = next_rate;
        if (e < best) {
            refine_snapshot(f, &w, 1, a_mag, b_mag);
            best = e;
        } else if (1.2 * (double)best < (double)e) {
            refine_snapshot(f, &w, 0, a_mag, b_mag);
            rate = (float)(0.5 * (double)rate);
        }
    }

    /* the best pass' outputs (c is not one) */
    memcpy(fir_a, w.best_fir_a, (uint32_t)len_a << 2);
    memcpy(fir_b, w.best_fir_b, (uint32_t)len_b << 2);
    memcpy(a_mag, w.best_a_mag, nb);
    memcpy(b_mag, w.best_b_mag, nb);
    fit_free(base);
}
