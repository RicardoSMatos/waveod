/*
 * The sweep stage of the capture analysis. The analysis measures the target's linear response twice through the
 * clone fitted so far: first with the noise part of the test signal (fit_model_response), then here with the sweep
 * part. Both give |H(f)|, the magnitude of the transfer from the clone's output to the recording (fit_transfer,
 * Welch's H1 = |Sxy| / Sxx). This stage smooths the sweep's |H| a little, lifts its deep notches with a soft floor
 * 60 dB under the noise measurement's peak, and returns the ratio noise |H| / sweep |H| per bin, which the refinement
 * takes with both responses and the bins' frequencies.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* a fixed 50-tap FIR the sweep goes through before the clone: roughly a band emphasis, -20 dB at 20 Hz, -2 dB at
   200 Hz, +12 dB at 1 kHz, +24 dB near 4 kHz, -4 dB at 12 kHz (at 44.1 kHz) */
#define MATCH_NTAPS 50
static const float MATCH_TAPS[MATCH_NTAPS] = {
    2.36821008f, 3.57428002f, 3.09571004f, -0.392399013f, -3.15094995f,
    -3.83070993f, -2.21564007f, -0.882995009f, -0.212944001f, -0.19314f,
    0.223961994f, 0.404027998f, 0.378322005f, 0.0894064009f, 0.193555996f,
    0.283547014f, 0.343944997f, 0.0529306009f, -0.0379724987f, -0.0676138997f,
    0.0733582973f, -0.0264890008f, -0.0229163002f, 0.0236044005f, 0.085258998f,
    -0.00927979033f, 0.0438198f, 0.0233258009f, 0.134894997f, 0.00628683995f,
    -0.0259121992f, -0.0195527002f, 0.0853129998f, -0.0184777994f, -0.0766421035f,
    -0.0785638988f, 0.0335091017f, 0.0272959992f, -0.0993169025f, -0.0953475013f,
    0.0532824993f, 0.0342740007f, -0.0936421007f, -0.0669772997f, -0.0113530997f,
    0.0399198011f, -0.0771979019f, -0.0979806036f, 0.00203220011f, 0.0430492982f,
};

/* The sweep stage. x[n]: the sent sweep; rec: the recorded one; noise_mag[nbins]: |H| from the noise stage
 * (fit_model_response; read only). Out, f->nbins each:
 *
 *   mag:   the sweep's |H|, smoothed and floored as below;
 *   freqs: the bins' frequencies (fit_transfer's second output, untouched here);
 *   ratio: noise_mag / mag.
 *
 * Step by step:
 *   1. y = x through the fixed FIR (fit_fir_apply, MATCH_TAPS), then the clone as fit_model_response plays it: IIR
 *      in, the nonlinear section (fit_model_nonlinear), IIR out, each from rest;
 *   2. mag, freqs = fit_transfer(y against rec);
 *   3. mag smoothed by two Gaussian moving averages (fit_smooth_gauss): over (int)(nbins x 0.001) bins into a
 *      temporary, then over (int)(nbins x 0.005) back into mag (1 and 5 bins for the fit's 1025 at 44.1 kHz). Below
 *      1000 bins (nfft 1024 or less: a sample rate of about 22.05 kHz or less) the first width is 0, which
 *      fit_smooth_gauss turns into zeros (or NaNs): the sweep's |H| is erased and mag ends up all at the floor of
 *      step 4;
 *   4. a soft floor at m = 0.001 x the noise response's peak (-60 dB; the peak taken from 0, so 0 for an all-negative
 *      or empty one): every value v < 2m becomes v^2 / 4m + m, as v (v c) + m with c = (2m - m) / (2m)^2, which
 *      meets the identity at 2m with the same slope and gives m at 0 (m = 0 makes c a NaN: then every v < 0 turns NaN);
 *   5. ratio[i] = (1e6 noise_mag[i]) / (1e6 mag[i] + 2^-23), in double, rounded to float. */
void fit_match_sweep(struct fit *f, const float *x, const float *rec, int n, const float *noise_mag, float *ratio,
                     float *mag, float *freqs)
{
    const int nbins = f->nbins;
    float *y = fit_alloc((uint32_t)n * 4u);
    float *tmp = fit_alloc((uint32_t)nbins * 4u);

    /* 1. the sweep through the fixed FIR and the clone */
    fit_fir_apply(f, MATCH_TAPS, MATCH_NTAPS, x, n, y);
    fit_iir_run(&f->iir_in, y, y, n);
    fit_model_nonlinear(f, y, n, y);
    fit_iir_run(&f->iir_out, y, y, n);

    /* 2. |H| from the clone's output to the recording, and the bins' frequencies */
    fit_transfer(f, y, rec, n, mag, freqs);

    /* 3. two light Gaussian smoothings, mag -> tmp -> mag */
    double bins = (double)nbins;
    fit_smooth_gauss(mag, tmp, nbins, (int)(bins * 0.001));
    fit_smooth_gauss(tmp, mag, nbins, (int)(bins * 0.005));

    /* 4. the soft floor, 60 dB under the noise response's peak */
    float peak = 0.0f;
    for (int i = 0; i < nbins; i++)
        if (peak < noise_mag[i])
            peak = noise_mag[i];
    float floor_ = (float)(0.001 * (double)peak);
    float knee = floor_ + floor_;
    float c = (knee - floor_) / (knee * knee);
    for (int i = 0; i < nbins; i++) {
        float v = mag[i];
        if (v < knee)
            mag[i] = v * (v * c) + floor_;
    }

    /* 5. the ratio of the two responses */
    for (int i = 0; i < nbins; i++)
        ratio[i] = (float)((1000000.0 * (double)noise_mag[i]) / (1000000.0 * (double)mag[i] + 0x1p-23));

    fit_free(y);
    fit_free(tmp);
}
