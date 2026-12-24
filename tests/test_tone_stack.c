/* The amps' tone stacks stay stable (blocks/amps/amp.h, tone3_settle): their coefficients are rounded to single precision,
   and at some knob values the original's rounding leaves a pole outside the unit circle, so the amp grows by itself
   until it gives out no numbers at all (issue #35: Supero 2 OD loaded with Tone 1 at 46). */
#include "sdk/wvfx.h"
#include "test.h"
#include <math.h>
#include <string.h>

extern const struct wvfx_desc supero_od_block, supero_cl_block, calif_bass_block;

static union { double align; uint8_t bytes[0x8000]; } mem;

/* loaded with the knobs `k`, a quarter of a second of a 110 Hz note, then silence: the loudest sample of the first quarter
   and of the last, over `seconds` */
static void play(const struct wvfx_desc *d, const float *k, float seconds, double *first, double *last)
{
    struct wvfx_env env = { WVFX_ABI, 44100.0f, 64, 0, 0, 0, 0 };
    float knobs[WVFX_KNOBS] = { 0 }, io[128], aux[128], snd[128], ret[128] = { 0 };
    for (int i = 0; i < d->nparams; i++)
        knobs[d->params[i].knob] = k[i];
    memset(&mem, 0, sizeof mem);
    *first = *last = 0;
    if (d->state_size > sizeof mem || d->init(mem.bytes, 0, &env, knobs)) {
        *last = INFINITY;
        return;
    }
    int blocks = (int)(seconds * 44100.0f / 64.0f), part = 44100 / 256;
    for (int b = 0; b < blocks; b++) {
        for (int f = 0; f < 64; f++)
            io[2 * f] = io[2 * f + 1] = b < part ? 0.3f * sinf(6.2831853f * 110.0f * (float)(b * 64 + f) / 44100.0f) : 0;
        memcpy(aux, io, sizeof aux);
        struct wvfx_io x = { io, aux, snd, ret, knobs, 500, 64, 1, 0 };
        d->process(mem.bytes, &x);
        double *peak = b < part ? first : b >= blocks - part ? last : 0;
        for (int i = 0; i < 128 && peak; i++)
            *peak = isfinite(io[i]) ? fmax(*peak, fabs(io[i])) : INFINITY;
    }
}

/* the offset (the mean over a second) after `seconds` of notes, each half cycle of them a little different */
static double offset(const struct wvfx_desc *d, const float *k, int seconds)
{
    struct wvfx_env env = { WVFX_ABI, 44100.0f, 64, 0, 0, 0, 0 };
    float knobs[WVFX_KNOBS] = { 0 }, io[128], aux[128], snd[128], ret[128] = { 0 };
    for (int i = 0; i < d->nparams; i++)
        knobs[d->params[i].knob] = k[i];
    memset(&mem, 0, sizeof mem);
    if (d->state_size > sizeof mem || d->init(mem.bytes, 0, &env, knobs))
        return INFINITY;
    double sum = 0;
    for (int b = 0; b < seconds * 689; b++) {
        for (int f = 0; f < 64; f++) {
            float t = (float)((b * 64 + f) % 22050) / 44100.0f;
            io[2 * f] = io[2 * f + 1] = 0.4f * expf(-5.0f * t) * (sinf(691.15f * t) + 0.4f * fabsf(sinf(1382.3f * t)));
        }
        memcpy(aux, io, sizeof aux);
        struct wvfx_io x = { io, aux, snd, ret, knobs, 500, 64, 1, 0 };
        d->process(mem.bytes, &x);
        for (int f = 0; f < 64 && b >= (seconds - 1) * 689; f++)
            sum += io[2 * f];
    }
    return fabs(sum / (689 * 64));
}

void test_tone_stack(void)
{
    double first, last;
    static const float report[5] = { 50, 46, 41, 41, 55 };          /* the preset of issue #35 */
    play(&supero_od_block, report, 2.5f, &first, &last);
    CHECK(first < 10 && last < 0.01, "Supero 2 OD, Tone 1 at 46: %g while it plays, %g two seconds after", first, last);
    for (int v = 0; v <= 100; v++) {
        const float k[5] = { 50, (float)v, 50, (float)v, 50 };
        play(&supero_od_block, k, 0.75f, &first, &last);
        CHECK(first < 10 && last < 0.05, "Supero 2 OD, both Tones at %d: %g while it plays, %g after", v, first, last);
    }
    static const float between[5] = { 35.3f, 45.77f, 54.65f, 30.46f, 45.29f };  /* as an expression pedal leaves them */
    play(&supero_od_block, between, 2.5f, &first, &last);
    CHECK(first < 10 && last < 0.05, "Supero 2 OD, Tone 1 at 45.77: %g while it plays, %g after", first, last);
    static const uint8_t edge[7][3] = { { 0, 21, 50 }, { 0, 48, 50 }, { 0, 88, 50 }, { 0, 50, 24 }, { 0, 50, 31 }, { 1, 3 }, { 1, 58 } };
    for (int i = 0; i < 7; i++) {               /* a pole on the unit circle itself: an offset that builds up while it plays */
        const float od[5] = { 50, edge[i][1], 50, edge[i][2], 50 }, cl[3] = { 50, edge[i][1], 50 };
        double o = edge[i][0] ? offset(&supero_cl_block, cl, 8) : offset(&supero_od_block, od, 8);
        CHECK(o < 0.05, "Supero 2 %s, Tone %d %d: an offset of %g", edge[i][0] ? "CL" : "OD", edge[i][1], edge[i][2], o);
    }
    static const float bass[5] = { 57, 50, 89, 95, 83 };
    play(&calif_bass_block, bass, 6, &first, &last);
    CHECK(first < 100 && last < 0.05, "Calif Bass at 57 50 89 95 83: %g while it plays, %g six seconds after", first, last);
}
