/*
 * The capture's test signal: what the pedal sends to the target and what the analysis later compares with the
 * target's answer.
 *
 * A sample at t (the sample index, a float from 0) at the rate fs, type 0 or 1 (1: quieter ramp, noise and sweep,
 * for a target that drives harder). The sections, by t in samples (seconds at 44.1 kHz), the levels relative to full
 * scale before the caller's own gain:
 *
 *    0 ..  5 s  a 300 Hz sine, ramped -60 -> -30 dB in the first second and -30 -> 0 dB in the next four, times
 *               -7 dB (type 0) or -10 dB (type 1)
 *    5 ..  6 s  silence
 *    6 s        the latency marker: +1 at 6 fs, -1 at 6 fs + 1 (full scale, both types)
 *    6 .. 21 s  gaussian noise x 0.214, clipped to +-1, modulated by 0.625 + 0.375 sin(2 pi 1 Hz t), times -52 dB
 *               (type 0) or -55 dB (type 1)
 *   21 .. 23 s  silence
 *   23 .. 28 s  an exponential sine sweep, sin(32 pi (e^(1.25 t) - 1)): 20 Hz up to ~10.4 kHz, times -12 dB (type 0)
 *               or -15 dB (type 1)
 *   28 .. 30 s  silence
 *   30 .. 50 s  exponential chirps, sin(6 pi (e^(20 t / 3) - 1)), 20 Hz -> ~15.6 kHz restarting each second, under an
 *               envelope that decays 20 dB over 7497 samples (170 ms) and restarts, smoothed by a low-pass biquad;
 *               the level climbs 0.2 dB a second from -3.8 dB, times -15 dB, the same for both types
 *   50 s ..     silence
 *
 * Every time inside a section is taken as (sample + 1) / 44100, by the constant 1/44100, whatever fs is. The noise
 * and the chirps' filter keep state from sample to sample (struct gen_state): a signal is made in one pass from its
 * first sample, from a fresh state each time.
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

struct gen_state {
    uint32_t seed[2];                   /* the random generator's 64-bit state, low word first */
    int gauss_odd;                      /* 1: the pair's second normal deviate is next */
    double gauss_r, gauss_th;           /* the pair's -2 ln u1 and 2 pi u2 */
    float w1, w2;                       /* the chirps' envelope filter: w[n-1], w[n-2] */
};

/* the chirps' envelope filter: a 2nd-order low-pass in direct form II (DC gain 1) */
static const float GEN_B0 = 0.0572003685f, GEN_B1 = 0.1144007f, GEN_B2 = 0.0572003685f;
static const float GEN_A1 = -1.21887898f, GEN_A2 = 0.447680801f;

static const float GEN_DT = 2.26757365e-05f;                /* 1/44100 */
static const float GEN_2PI = 6.28318548f;                   /* 2 pi */

/* a random 31-bit number: a 64-bit linear congruential generator, s = s * 0x5851F42D4C957F2D + 0x14057B7EF767814F
   (from 0), giving 31 bits of its top half; but the carry of the low halves' product into the top half is taken as
   (lo x mlo) >> 31 where the exact product's is >> 32, so the sequence is its own, not the textbook one */
static uint32_t gen_rand(struct gen_state *g)
{
    const uint32_t mlo = 0x4C957F2Du, mhi = 0x5851F42Du, clo = 0xF767814Fu, chi = 0x14057B7Eu;
    uint64_t low = (uint64_t)g->seed[0] * mlo;
    uint32_t cross = (uint32_t)(low >> 31);
    uint32_t lo = (uint32_t)low + clo, carry = lo < clo;
    uint32_t hi = g->seed[0] * mhi + g->seed[1] * mlo + cross + chi + carry;
    g->seed[0] = lo;
    g->seed[1] = hi;
    return hi & 0x7FFFFFFFu;
}

/* a normal deviate by Box-Muller in double, from two random numbers (u1 floored at 1e-100); the pair's second draw
   repeats cos(theta) where the textbook takes sin(theta), so every value comes twice */
static float gen_gauss(struct gen_state *g)
{
    if (g->gauss_odd) {
        g->gauss_odd = 0;
        return (float)(cm_sqrt(g->gauss_r) * cm_cos(g->gauss_th));
    }
    g->gauss_odd = 1;
    double u1 = (double)(int32_t)gen_rand(g) / 2147483647.0;
    const double tiny = cm_double(0x2B2BFF2EE48E0530ull);     /* 1e-100 */
    if (u1 < tiny)
        u1 = tiny;
    g->gauss_r = cm_log(u1) * -2.0;
    double u2 = (double)(int32_t)gen_rand(g) / 2147483647.0;
    g->gauss_th = u2 * (double)6.28318548f;
    return (float)(cm_sqrt(g->gauss_r) * cm_cos(g->gauss_th));
}

/* zero by the exponent field: 0, so a denormal counts too */
static int gen_is_zero(float x) { return (cm_fbits(x) & 0x7f800000u) == 0; }

/* 0 .. 5 s: a 300 Hz sine; its level in dB goes linearly from -60 at t = 0 to -30 at t = fs - 1, then from -30 at
   t = fs to 0 at t = 5 fs - 1 */
static float gen_ramp(int type, float t, float fs)
{
    float ph = ((GEN_2PI * 300.0f) * GEN_DT) * (t + 1.0f);
    float s = (float)cm_sin((double)ph);
    float db;
    if (t < fs)
        db = t * (30.0f / (fs - 1.0f)) - 60.0f;
    else
        db = (30.0f / (fs * 4.0f - 1.0f)) * (t - fs) - 30.0f;
    float y = s * cm_powf(10.0f, db * 0.05f);
    return y * (type == 0 ? 0.446683526f : 0.316227704f);           /* -7 / -10 dB */
}

/* 6 .. 21 s, d = t - 6 fs: the latency doublet (+1, -1) on the first two samples, then gaussian noise (each value
   twice, see gen_gauss()) x 0.214, clipped to +-1, under a 1 Hz modulation 0.625 + 0.375 sin, in double */
static float gen_noise(struct gen_state *g, int type, float d)
{
    if (gen_is_zero(d))
        return 1.0f;
    if (d == 1.0f)
        return -1.0f;
    float x = gen_gauss(g) * 0.214132756f;
    float clip = 1.0f < x ? 1.0f : x > -1.0f ? x : -1.0f;
    float arg = ((d + 1.0f) * GEN_2PI) * GEN_DT;
    float m = (float)(cm_sin((double)arg) * 0.375 + 0.625);
    float y = clip * m;
    return y * (type == 0 ? 0.00251191552f : 0.00177830004f);       /* -52 / -55 dB */
}

/* 23 .. 28 s, d = t - 23 fs: sin(32 pi (e^(1.25 s) - 1)), s = (d + 1) / 44100, the exponent as (s * 20) / 16 */
static float gen_sweep(int type, float d)
{
    float u = ((d + 1.0f) * 20.0f) * GEN_DT;
    u = u * 0.0625f;
    double v = (cm_exp((double)u) - 1.0) * (double)(GEN_2PI * 16.0f);
    float s = (float)cm_sin(v);
    return s * (type == 0 ? 0.251188576f : 0.177827895f);           /* -12 / -15 dB */
}

/* 30 .. 50 s, d = t - 30 fs, n = d as an integer:
   - the envelope 10^(-k / 7497) (k = n mod 7497: 1 down to 0.1, -20 dB, in 7497 samples), through the low-pass,
     at most 1 (no floor);
   - the chirp sin(6 pi (e^(s 20 / 3) - 1)), s = (n mod fs + 1) / 44100: its phase restarts each second (fs as an
     integer), so it is out of step with the envelope; the phase is rounded to float before the sine;
   - the level -3.8 dB + 0.2 dB per whole second since 30 s (by 1/44100), then -15 dB; type plays no part */
static float gen_chirps(struct gen_state *g, float d, float fs)
{
    int32_t n = sat32(d);
    float env = cm_powf(10.0f, (float)(n % 7497) * -0.000133404494f);

    float w2 = g->w2, w1 = g->w1;
    float w = (env - w2 * GEN_A2) - w1 * GEN_A1;
    float lp = (w2 * GEN_B2 + w1 * GEN_B1) + w * GEN_B0;
    g->w2 = w1;
    g->w1 = w;
    lp = lp < 1.0f ? lp : 1.0f;

    float x = (float)((n % sat32(fs) + 1) * 20) * GEN_DT;
    float u = div_refined(x, 3.0f, 0.333333343f);
    float ph = (float)((cm_exp((double)u) - 1.0) * (double)(GEN_2PI * 3.0f));
    double s = cm_sin((double)ph);

    float sec = d * GEN_DT;
    float db = (float)(cm_floor((double)sec) * 0.2 - 3.8);
    float y = (float)(s * (double)cm_powf(10.0f, db * 0.05f));
    return (lp * y) * 0.177827895f;                                 /* -15 dB */
}

/* one sample of the test signal */
static float gen_sample(struct gen_state *g, int type, float t, float fs)
{
    if (t < fs * 5.0f)
        return gen_ramp(type, t, fs);
    if (fs * 6.0f <= t && t < fs * 21.0f)
        return gen_noise(g, type, t - fs * 6.0f);
    if (fs * 23.0f <= t && t < fs * 28.0f)
        return gen_sweep(type, t - fs * 23.0f);
    if (fs * 30.0f <= t && t < fs * 50.0f)
        return gen_chirps(g, t - fs * 30.0f, fs);
    return 0.0f;
}

/* any type but 0 plays as 1 */
void fit_test_signal(float *dst, uint32_t n, int type, int fs, float level)
{
    struct gen_state g;
    memset(&g, 0, sizeof g);
    for (uint32_t t = 0; t < n; t++)
        dst[t] = level * gen_sample(&g, type ? 1 : 0, (float)t, (float)fs);
}
