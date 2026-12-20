/*
 * The clone model as the capture analysis plays it (the Clone module, blocks/clone/clone.c, plays the same):
 *
 *     x -> IIR in -> FIR A -> [4x upsampling -> saturator -> 4x downsampling] -> IIR out -> FIR B
 *
 * This file has the bracket: the saturator run at four times the rate between two 4x resamplers made of polyphase
 * IIR half-band filters (each 2x stage is two chains of first-order all-pass sections, path A and path B); and the
 * model's response measured against a recording.
 *
 * One all-pass section, coefficient c and state s: y = x c + s; s = x - y c. A stage of order N splits its N
 * coefficients in two: path A the first ceil(N/2), path B the next floor(N/2) (the tables hold them sorted by path).
 * A 2x upsampling stage feeds its input to both paths and gives (A, B) as two samples; a 2x downsampling stage takes
 * a pair (x0, x1) and gives (A(x0) + B(x1) one pair earlier) / 2.
 *   up:   stage 0 (order 7: paths of 4 and 3) 1x -> 2x, then stage 1 (order 5: 3 and 2) 2x -> 4x on each of its
 *         outputs (one state for both)
 *   down: stage 1 (order 4: 2 and 2) 4x -> 2x on each pair, then stage 0 (order 6: 3 and 3) 2x -> 1x
 */
#include "capture/fit_internal.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

struct rs_stage {
    int order;
    float coef[7];                      /* path A's ceil(order / 2) coefficients, then path B's */
};

static const struct rs_stage RS_UP[2] = {
    { 7, { 0.045728147f, 0.332501113f, 0.663202047f, 0.933855832f, 0.168087542f, 0.504485726f, 0.803780854f } },
    { 5, { 0.0542307794f, 0.398796976f, 0.86291784f, 0.199699581f, 0.621096849f } },
};
static const struct rs_stage RS_DOWN[2] = {
    { 6, { 0.0542175248f, 0.383087337f, 0.748720944f, 0.196797967f, 0.573136389f, 0.914293706f } },
    { 4, { 0.0707659498f, 0.51316756f, 0.257853091f, 0.817317367f } },
};

struct rs_state {
    float up[2][7], down[2][7];         /* the all-pass sections' states, per stage */
    float delay[2];                     /* a downsampling stage's path B output, one pair late */
};

#define MODEL_BLOCK 32

/* x through n all-pass sections (coefficients c, states s, updated); n = 0: x */
static float model_allpass_chain(float x, const float *c, float *s, int n)
{
    for (int j = 0; j < n; j++) {
        float y = x * c[j] + s[j];
        s[j] = x - y * c[j];
        x = y;
    }
    return x;
}

/* one 2x upsampling stage: x -> (out[0], out[1]) = (path A, path B) */
static void model_up2(const struct rs_stage *k, float *s, float x, float *out)
{
    int na = k->order - k->order / 2, nb = k->order / 2;
    out[0] = model_allpass_chain(x, k->coef, s, na);
    out[1] = model_allpass_chain(x, k->coef + na, s + na, nb);
}

/* one 2x downsampling stage: (x[0], x[1]) -> (A(x[0]) + the last B) / 2; B(x[1]) the next */
static float model_down2(const struct rs_stage *k, float *s, float *delay, const float *x)
{
    int na = k->order - k->order / 2, nb = k->order / 2;
    float a = model_allpass_chain(x[0], k->coef, s, na);
    float b = model_allpass_chain(x[1], k->coef + na, s + na, nb);
    float y = (a + *delay) * 0.5f;
    *delay = b;
    return y;
}

/* the memoryless saturator (sat = A+, A-, k+, k-): x > 0: A+ (1 - e^(-k+ x)); else -A- (1 - e^(k- x)) (so x = 0
   gives -0, from the second branch) */
static float model_saturate(float x, const float *sat)
{
    if (0.0f < x)
        return sat[0] * (1.0f - cm_expf(x * -sat[2]));
    return -sat[1] * (1.0f - cm_expf(x * sat[3]));
}

/* e^a in float alone (the saturator's argument: never positive unless k is): 2^(a log2 e) as 2^i, i the nearest
   integer, times the Taylor polynomial of degree 6 for 2^f, |f| <= 1/2 (its error under 2e-7); 0 under -87 */
static float exp_neg_fast(float a)
{
    if (!(a > -87.0f))
        return 0.0f;
    if (a > 87.0f)
        a = 87.0f;
    float y = a * 1.44269502f;
    int i = (int)(y + 0.5f);
    if ((float)i > y + 0.5f)
        i--;
    float f = y - (float)i;
    float p = 1.0f + f * (0.693147182f + f * (0.240226507f + f * (0.0555041087f + f * (0.00961812911f
              + f * (0.00133335581f + f * 0.000154035304f)))));
    union { uint32_t u; float v; } s = { (uint32_t)(i + 127) << 23 };
    return p * s.v;
}

/* model_saturate with exp_neg_fast (fit_model_nonlinear_fast) */
static float model_saturate_fast(float x, const float *sat)
{
    if (0.0f < x)
        return sat[0] * (1.0f - exp_neg_fast(x * -sat[2]));
    return -sat[1] * (1.0f - exp_neg_fast(x * sat[3]));
}

/* x[0..n) (n <= 32) through the nonlinear section in place, by three passes over the block: all n samples up to 4x,
   the 4n saturated in place, then all down again; the resampler's state carries over from call to call */
static void model_nonlinear_block(struct rs_state *rs, const float *sat, float *x, int n, int fast)
{
    float os[4 * MODEL_BLOCK];
    for (int i = 0; i < n; i++) {
        float half[2];
        model_up2(&RS_UP[0], rs->up[0], x[i], half);
        model_up2(&RS_UP[1], rs->up[1], half[0], os + 4 * i);
        model_up2(&RS_UP[1], rs->up[1], half[1], os + 4 * i + 2);
    }
    if (fast)
        for (int i = 0; i < 4 * n; i++)
            os[i] = model_saturate_fast(os[i], sat);
    else
        for (int i = 0; i < 4 * n; i++)
            os[i] = model_saturate(os[i], sat);
    for (int i = 0; i < n; i++) {
        float half[2];
        half[0] = model_down2(&RS_DOWN[1], rs->down[1], &rs->delay[1], os + 4 * i);
        half[1] = model_down2(&RS_DOWN[1], rs->down[1], &rs->delay[1], os + 4 * i + 2);
        x[i] = model_down2(&RS_DOWN[0], rs->down[0], &rs->delay[0], half);
    }
}

/* by blocks of 32; the last, partial, block padded with zeros and run whole */
static void model_nonlinear(const struct fit *f, const float *in, int n, float *out, int fast)
{
    struct rs_state rs;
    float io[MODEL_BLOCK];
    const float sat[4] = { f->sat[0], f->sat[1], f->sat[2], f->sat[3] };
    memset(&rs, 0, sizeof rs);
    int t = 0;
    for (; t + MODEL_BLOCK <= n; t += MODEL_BLOCK) {
        memcpy(io, in + t, MODEL_BLOCK * 4);
        model_nonlinear_block(&rs, sat, io, MODEL_BLOCK, fast);
        memcpy(out + t, io, MODEL_BLOCK * 4);
    }
    int rest = n % MODEL_BLOCK;
    if (rest > 0) {
        memset(io, 0, MODEL_BLOCK * 4);
        memmove(io, in + n - rest, (size_t)rest * 4u);
        model_nonlinear_block(&rs, sat, io, MODEL_BLOCK, fast);
        memmove(out + n - rest, io, (size_t)rest * 4u);
    }
}

void fit_model_nonlinear(const struct fit *f, const float *in, int n, float *out) { model_nonlinear(f, in, n, out, 0); }

void fit_model_nonlinear_fast(const struct fit *f, const float *in, int n, float *out)
{
    model_nonlinear(f, in, n, out, 1);
}

/* IIR in, the nonlinear section, IIR out (FIR A and FIR B still unit impulses when the analysis calls it), each from
   rest; then |Sxy| / Sxx by Welch (fit_transfer) against ref */
void fit_model_response(struct fit *f, const float *x, const float *ref, int n, float *mag)
{
    float *y = fit_alloc((uint32_t)n * 4u);
    fit_iir_run(&f->iir_in, x, y, n);
    fit_model_nonlinear(f, y, n, y);
    fit_iir_run(&f->iir_out, y, y, n);
    float *freqs = fit_alloc((uint32_t)f->nbins * 4u);
    fit_transfer(f, y, ref, n, mag, freqs);
    fit_free(y);
    fit_free(freqs);
}
