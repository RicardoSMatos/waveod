/*
 * Graphic EQ (blocks/graphic_eq.c) and what its editor draws of it (blocks/graphic_eq.h):
 *   - every slider at 0: the signal passes untouched, to the bit, two different channels too;
 *   - a band alone gives its dB at its frequency, a cut the mirror of the boost; the top band is a shelf, half its
 *     dB at its frequency;
 *   - the header's sum (the editor's curve) is what the block does, bands together;
 *   - the level; one channel in two is computed as two are;
 *   - a slider back at 0 leaves the signal untouched again; bypassed it passes;
 *   - knobs that are no numbers or out of range do no harm.
 */
#include "blocks/graphic_eq.c"
#include "test.h"
#include <math.h>
#include <string.h>

#define FRAMES 64
#define RATE   44100.0f

static struct state st;
static float knob[WVFX_KNOBS];

static void start(void)
{
    const struct wvfx_env env = { .abi = WVFX_ABI, .rate = RATE, .max_frames = FRAMES };
    for (int i = 0; i < GEQ_PARAMS; i++)
        knob[params[i].knob] = params[i].def;
    graphic_eq_block.init(&st, 0, &env, knob);
}

static void block(float *io, int enabled)
{
    const struct wvfx_io w = { .io = io, .aux = io, .knobs = knob, .frames = FRAMES, .enabled = (uint8_t)enabled };
    graphic_eq_block.process(&st, &w);
}

/* the frequency nearest `hz` with a whole number of periods in what gain() measures over (nothing leaks then) */
static float whole(float hz)
{
    return roundf(hz * (200.0f * FRAMES) / RATE) * RATE / (200.0f * FRAMES);
}

/* a tone of `hz` on both channels (right: the left's, or half of it turned over, so not the same) for 400 blocks;
   the left channel's gain over the last 200, dB */
static float gain(float hz, int two)
{
    double ic = 0.0, is = 0.0, oc = 0.0, os = 0.0;
    hz = whole(hz);
    float io[2 * FRAMES];
    int n = 0;
    for (int b = 0; b < 400; b++) {
        float in[FRAMES];
        for (int f = 0; f < FRAMES; f++, n++) {
            in[f] = 0.1f * sinf(6.2831853f * hz * (float)n / RATE);
            io[2 * f] = in[f];
            io[2 * f + 1] = two ? -0.5f * in[f] : in[f];
        }
        block(io, 1);
        if (b < 200)
            continue;
        for (int f = 0; f < FRAMES; f++) {
            const double p = 6.283185307179586 * (double)hz * (double)(n - FRAMES + f) / (double)RATE;
            ic += (double)in[f] * cos(p), is += (double)in[f] * sin(p);
            oc += (double)io[2 * f] * cos(p), os += (double)io[2 * f] * sin(p);
        }
    }
    return (float)(10.0 * log10((oc * oc + os * os) / (ic * ic + is * is)));
}

/* the header's sum at `hz` for the knobs as they are, dB */
static float curve(float hz)
{
    struct geq_band b[GEQ_BANDS];
    float inv_t[GEQ_BANDS];
    for (int i = 0; i < GEQ_BANDS; i++) {
        geq_set(geq_db(knob[GEQ_100 + i]), i == GEQ_SHELF, &b[i]);
        inv_t[i] = 1.0f / tanf(GEQ_PI * GEQ_HZ[i] / RATE);
    }
    return 10.0f * log10f(geq_power(b, tanf(GEQ_PI * whole(hz) / RATE), inv_t));
}

static unsigned seed = 12345;

static float noise(void)
{
    seed = seed * 1664525u + 1013904223u;
    return ((float)(seed >> 8) / 8388608.0f - 1.0f) * 0.3f;
}

void test_graphic_eq(void)
{
    float io[2 * FRAMES], in[2 * FRAMES];
    const struct wvfx_desc *d = &graphic_eq_block;

    CHECK(d->magic == WVFX_MAGIC && d->abi == WVFX_ABI && d->id == WVFX_ID(WVFX_EQ, 2) && d->menu == WVFX_EQ &&
          d->nparams == GEQ_PARAMS, "the descriptor");
    for (int i = 0; i < GEQ_BANDS; i++)
        CHECK(fabsf(geq_tan(GEQ_PI * GEQ_HZ[i] / RATE) / tanf(GEQ_PI * GEQ_HZ[i] / RATE) - 1.0f) < 2e-6f,
              "band %d: the series is the tangent", i);

    /* flat: to the bit, the two channels different */
    start();
    int same = 1;
    for (int b = 0; b < 50; b++) {
        for (int i = 0; i < 2 * FRAMES; i++)
            in[i] = io[i] = noise();
        block(io, 1);
        same = same && !memcmp(io, in, sizeof io);
    }
    CHECK(same, "every slider at 0: untouched");

    /* a band alone */
    for (int i = 0; i < GEQ_BANDS; i++) {
        for (int sign = -1; sign <= 1; sign += 2) {
            start();
            knob[GEQ_100 + i] = (float)sign * 15.0f;
            graphic_eq_block.init(&st, 0, &(struct wvfx_env){ .abi = WVFX_ABI, .rate = RATE, .max_frames = FRAMES }, knob);
            const float g = gain(GEQ_HZ[i], 0), want = (float)sign * (i == GEQ_SHELF ? 7.5f : 15.0f);
            CHECK(fabsf(g - want) < 0.02f, "band %d at %+d dB alone: %.3f dB at its frequency", i, sign * 15, (double)g);
        }
    }
    start();
    knob[GEQ_6K4] = 15.0f;
    CHECK(gain(19000.0f, 0) > 14.5f, "the top band is a shelf: its dB at the top");
    start();
    knob[GEQ_800] = 6.0f;                       /* set while it plays: it glides there */
    const float moved = gain(800.0f, 0);
    CHECK(fabsf(moved - 6.0f) < 0.02f, "a slider moved while it plays arrives: %.3f dB", (double)moved);

    /* the editor's sum is the block's, bands together, one channel and two */
    static const float SET[3][GEQ_BANDS] = {
        { 15, 15, 15, 15, 15, 15, 15 }, { 12, -12, 12, -12, 12, -12, 12 }, { -4.5f, 9, 0, -15, 7.5f, 3, -10 },
    };
    static const float AT[5] = { 70.0f, 283.0f, 800.0f, 2263.0f, 9000.0f };
    for (int n = 0; n < 3; n++)
        for (int a = 0; a < 5; a++) {
            start();
            for (int i = 0; i < GEQ_BANDS; i++)
                knob[GEQ_100 + i] = SET[n][i];
            const struct wvfx_env env = { .abi = WVFX_ABI, .rate = RATE, .max_frames = FRAMES };
            graphic_eq_block.init(&st, 0, &env, knob);
            const float one = gain(AT[a], 0);
            graphic_eq_block.init(&st, 0, &env, knob);
            const float two = gain(AT[a], 1), want = curve(AT[a]);
            CHECK(fabsf(one - want) < 0.03f, "set %d at %.0f Hz: the curve says %.3f, the block gives %.3f", n,
                  (double)AT[a], (double)want, (double)one);
            CHECK(fabsf(two - one) < 1e-3f, "set %d at %.0f Hz: two channels as one (%.4f, %.4f)", n, (double)AT[a],
                  (double)two, (double)one);
        }

    /* the level */
    start();
    knob[GEQ_LEVEL] = -9.0f;
    const float level = gain(1000.0f, 1);
    CHECK(fabsf(level + 9.0f) < 0.01f, "the level: %.3f dB", (double)level);

    /* a slider back at 0: untouched again */
    start();
    knob[GEQ_400] = 12.0f;
    (void)gain(400.0f, 1);
    knob[GEQ_400] = 0.0f;
    (void)gain(400.0f, 1);
    same = 1;
    for (int b = 0; b < 10; b++) {
        for (int i = 0; i < 2 * FRAMES; i++)
            in[i] = io[i] = noise();
        block(io, 1);
        same = same && !memcmp(io, in, sizeof io);
    }
    CHECK(same, "a slider back at 0: untouched again");
    CHECK(!st.live[GEQ_400], "... and its band is left out");

    /* bypassed */
    start();
    knob[GEQ_100] = 15.0f, knob[GEQ_6K4] = -15.0f, knob[GEQ_LEVEL] = 10.0f;
    (void)gain(100.0f, 1);
    same = 1;
    for (int b = 0; b < 10; b++) {
        for (int i = 0; i < 2 * FRAMES; i++)
            in[i] = io[i] = noise();
        block(io, 0);
        if (b)                                  /* (the first block fades out) */
            same = same && !memcmp(io, in, sizeof io);
    }
    CHECK(same, "bypassed: the signal passes");

    /* knobs that are no numbers, or out of range */
    start();
    for (int i = 0; i < GEQ_PARAMS; i++)
        knob[i] = i & 1 ? NAN : i & 2 ? 1e9f : -1e9f;
    int finite = 1;
    for (int b = 0; b < 100; b++) {
        for (int i = 0; i < 2 * FRAMES; i++)
            io[i] = noise();
        block(io, 1);
        for (int i = 0; i < 2 * FRAMES; i++)
            finite = finite && isfinite(io[i]) && fabsf(io[i]) < 100.0f;
    }
    CHECK(finite, "knobs out of range: the output stays a number");
}
