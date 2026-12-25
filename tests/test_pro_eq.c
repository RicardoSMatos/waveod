/*
 * The Pro EQ block (blocks/pro_eq.c, docs/pro_eq.md) on the PC:
 *
 *   - the descriptor: EQ, 15 parameters on their own knobs, defaults in range, the cuts' "Off" text;
 *   - at its defaults (cuts off, every gain 0 dB, Level 50) the input bit for bit;
 *   - with the knobs still, the global EQ's output (dsp/global_eq.c, Q 0.71) for the same settings, within 1e-4;
 *   - bypassed from the start: the input bit for bit; switched off: one block of fade, then the input;
 *   - knobs jumping every block, the cuts switching: finite and bounded, and no step bigger than the signal's.
 *   - the curve its editor draws (blocks/pro_eq_view.h): tones through the block, their gains on the curve.
 */
#include "test.h"
#include "dsp/global_eq.h"
#include "engine/blocks.h"
#include "model/param_format.h"
#include "sdk/wvfx.h"
#include "blocks/pro_eq_view.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern const struct wvfx_desc pro_eq_block;

#define FRAMES 64

enum {
    K_LOCUT, K_LS_F, K_LS_G, K_B1_F, K_B1_G, K_B2_F, K_B2_G, K_B3_F, K_B3_G, K_B4_F, K_B4_G, K_HS_F, K_HS_G, K_HICUT,
    K_LEVEL
};

struct inst {
    void *state;
    float knobs[WVFX_KNOBS];
};

static void start(struct inst *x)
{
    const struct wvfx_desc *d = &pro_eq_block;
    x->state = calloc(1, d->state_size);
    memset(x->knobs, 0, sizeof x->knobs);
    for (int i = 0; i < d->nparams; i++)
        x->knobs[d->params[i].knob] = d->params[i].def;
}

static void begin(struct inst *x)
{
    struct wvfx_env env = { WVFX_ABI, 44100.0f, FRAMES, 0, 0, 0, 0 };
    pro_eq_block.init(x->state, 0, &env, x->knobs);
}

static void run(struct inst *x, float *io, int enabled)
{
    struct wvfx_io w = { io, io, 0, 0, x->knobs, 500, FRAMES, (uint8_t)enabled, 0 };
    pro_eq_block.process(x->state, &w);
}

/* a reproducible noise, different on L and R */
static uint32_t rnd = 1;
static float noise(void)
{
    rnd = rnd * 1664525u + 1013904223u;
    return (float)(int32_t)rnd * (0.25f / 2147483648.0f);
}

static void fill(float *io)
{
    for (int f = 0; f < 2 * FRAMES; f++)
        io[f] = noise();
}

static void test_descriptor(void)
{
    const struct wvfx_desc *d = &pro_eq_block;
    CHECK(d->magic == WVFX_MAGIC && d->abi == WVFX_ABI && d->id == WVFX_ID(WVFX_EQ, 1) && d->menu == WVFX_EQ &&
              d->nparams == WVFX_MAX_PARAMS && d->buffer_size == 0 && !d->poll && strlen(d->name) < 24,
          "Pro EQ: descriptor");
    uint32_t knobs = 0;
    for (int k = 0; k < d->nparams; k++) {
        struct lib_param p;
        int ok = blocks_param(d, k, &p) == 0 && p.idx < WVFX_KNOBS && !(knobs >> p.idx & 1u) && p.min <= p.def &&
                 p.def <= p.max && p.step > 0.0f && strlen(p.name) <= 15;
        knobs |= 1u << p.idx;
        CHECK(ok, "Pro EQ parameter %d (%s): own knob, default in range, name", k, d->params[k].name);
    }
    struct lib_param p;
    char text[32];
    blocks_param(d, K_LOCUT, &p);
    param_format(&p, p.min, 0, text, sizeof text);
    CHECK(strcmp(text, "Off") == 0, "Pro EQ: the low cut at its minimum is \"%s\"", text);
    param_format(&p, 80.0f, 0, text, sizeof text);
    CHECK(strcmp(text, "80 Hz") == 0, "Pro EQ: the low cut at 80 is \"%s\"", text);
    blocks_param(d, K_HICUT, &p);
    param_format(&p, p.max, 0, text, sizeof text);
    CHECK(strcmp(text, "Off") == 0, "Pro EQ: the high cut at its maximum is \"%s\"", text);
    param_format(&p, 8000.0f, 0, text, sizeof text);
    CHECK(strcmp(text, "8000 Hz") == 0, "Pro EQ: the high cut at 8000 is \"%s\"", text);
}

static void test_flat(void)
{
    struct inst x;
    start(&x);
    begin(&x);
    int same = 1;
    for (int b = 0; b < 20; b++) {
        float io[2 * FRAMES], in[2 * FRAMES];
        fill(io);
        memcpy(in, io, sizeof io);
        run(&x, io, 1);
        same &= memcmp(io, in, sizeof io) == 0;
    }
    CHECK(same, "Pro EQ: at its defaults the input bit for bit");
    free(x.state);
}

/* the same settings on the Pro EQ and on the global EQ (every stage on, Q 0.71), the knobs still */
static void test_global(void)
{
    struct inst x;
    start(&x);
    static const struct {
        int8_t knob, geq;
        float v;
    } set[] = {
        { K_LOCUT, EQ_LOCUT_F, 90.0f },   { K_LS_F, EQ_LOSHELF_F, 150.0f }, { K_LS_G, EQ_LOSHELF_G, 4.0f },
        { K_B1_F, EQ_B1_F, 300.0f },      { K_B1_G, EQ_B1_G, -6.0f },       { K_B2_F, EQ_B2_F, 800.0f },
        { K_B2_G, EQ_B2_G, 3.0f },        { K_B3_F, EQ_B3_F, 2000.0f },     { K_B3_G, EQ_B3_G, -2.0f },
        { K_B4_F, EQ_B4_F, 4500.0f },     { K_B4_G, EQ_B4_G, 5.0f },        { K_HS_F, EQ_HISHELF_F, 9000.0f },
        { K_HS_G, EQ_HISHELF_G, -8.0f },  { K_HICUT, EQ_HICUT_F, 12000.0f }, { K_LEVEL, EQ_LEVEL, 60.0f },
    };
    float gp[EQ_PARAMS];
    for (int k = 0; k < EQ_PARAMS; k++)
        gp[k] = 1.0f;                                   /* the switches on */
    gp[EQ_LOCUT_Q] = gp[EQ_LOSHELF_Q] = gp[EQ_B1_Q] = gp[EQ_B2_Q] = gp[EQ_B3_Q] = gp[EQ_B4_Q] = gp[EQ_HISHELF_Q] =
        gp[EQ_HICUT_Q] = 0.7099999785423279f;
    for (unsigned i = 0; i < sizeof set / sizeof set[0]; i++) {
        x.knobs[set[i].knob] = set[i].v;
        gp[set[i].geq] = set[i].v;
    }
    begin(&x);
    struct global_eq *g = calloc(1, sizeof *g);
    global_eq_init(g);
    g->level = gp[EQ_LEVEL] * 0.01f;                   /* the global EQ's own level glide done */
    float worst = 0.0f, peak = 0.0f;
    for (int b = 0; b < 400; b++) {
        float a[2 * FRAMES], c[2 * FRAMES];
        fill(a);
        memcpy(c, a, sizeof a);
        run(&x, a, 1);
        global_eq_process(g, c, FRAMES, gp, 1);
        if (b >= 100)
            for (int f = 0; f < 2 * FRAMES; f++) {
                float e = fabsf(a[f] - c[f]);
                worst = e > worst ? e : worst;
                peak = fabsf(c[f]) > peak ? fabsf(c[f]) : peak;
            }
    }
    CHECK(peak > 0.05f && worst < 1e-4f, "Pro EQ: the global EQ's output (largest difference %g, peak %g)", worst,
          peak);
    free(g);
    free(x.state);
}

static void test_bypass(void)
{
    struct inst x;
    start(&x);
    x.knobs[K_B2_G] = 12.0f;
    x.knobs[K_LOCUT] = 200.0f;
    x.knobs[K_LEVEL] = 80.0f;
    begin(&x);
    float io[2 * FRAMES], in[2 * FRAMES];
    int same = 1;
    for (int b = 0; b < 10; b++) {          /* bypassed from the start: the init's wet is 1, one fade block */
        fill(io);
        memcpy(in, io, sizeof io);
        run(&x, io, 0);
        if (b > 0)
            same &= memcmp(io, in, sizeof io) == 0;
    }
    CHECK(same, "Pro EQ: bypassed, the input bit for bit");
    for (int b = 0; b < 10; b++) {
        fill(io);
        run(&x, io, 1);
    }
    fill(io);
    memcpy(in, io, sizeof io);
    run(&x, io, 1);
    CHECK(memcmp(io, in, sizeof io) != 0, "Pro EQ: on, it changes the signal");
    same = 1;
    for (int b = 0; b < 5; b++) {
        fill(io);
        memcpy(in, io, sizeof io);
        run(&x, io, 0);
        if (b > 0)
            same &= memcmp(io, in, sizeof io) == 0;
    }
    CHECK(same, "Pro EQ: switched off, one block of fade, then the input");
    free(x.state);
}

/* knobs jumping every block (a 100 Hz tone in): finite, bounded, and no jump from one sample to the next bigger
   than the tone and the most the EQ can add could make */
static void test_moving(void)
{
    struct inst x;
    start(&x);
    begin(&x);
    const struct wvfx_desc *d = &pro_eq_block;
    int finite = 1;
    float most = 0.0f, last = 0.0f;
    uint32_t r = 7;
    long t = 0;
    for (int b = 0; b < 3000; b++) {
        for (int k = 0; k < d->nparams; k++) {
            const struct wvfx_param *p = &d->params[k];
            r = r * 1664525u + 1013904223u;
            if ((r >> 24) < 40) {
                float u = (float)(r >> 8 & 0xffff) / 65535.0f;
                x.knobs[p->knob] = p->min + floorf(u * (p->max - p->min) / p->step) * p->step;
            }
        }
        float io[2 * FRAMES];
        for (int f = 0; f < FRAMES; f++, t++)
            io[2 * f] = io[2 * f + 1] = 0.25f * sinf(6.2831853f * 100.0f * (float)t / 44100.0f);
        run(&x, io, (b / 200) % 4 != 3);
        for (int f = 0; f < FRAMES; f++) {
            float v = io[2 * f];
            finite &= isfinite(v) && fabsf(v) < 8.0f;
            float step = fabsf(v - last);
            most = step > most ? step : most;
            last = v;
        }
    }
    CHECK(finite, "Pro EQ: knobs moving every block, finite and bounded");
    /* the tone moves by at most 0.0036 a sample; the stages' gain (+20 dB peaks, a +6 dB level) might make it 0.5 */
    CHECK(most < 0.5f, "Pro EQ: knobs moving every block, the largest step from one sample to the next %g", most);
    free(x.state);
}

/* ---------------------------------------------------------------- the curve an editor draws (blocks/pro_eq_view.h) */

/* the gain in dB the block gives a tone of `hz` (a multiple of 2 Hz, so the half second measured is whole cycles),
   the knobs still: half a second to settle, then the tone's own part of the output */
static float tone_db(struct inst *x, float hz)
{
    const double w = 6.283185307179586 * hz / 44100.0;
    const int from = 22080, n = 22050;
    double re = 0.0, im = 0.0;
    begin(x);
    for (int at = 0; at < from + n; at += FRAMES) {
        float io[2 * FRAMES];
        for (int f = 0; f < FRAMES; f++)
            io[2 * f] = io[2 * f + 1] = 0.25f * (float)sin(w * (at + f));
        run(x, io, 1);
        for (int f = 0; f < FRAMES; f++) {
            const int k = at + f;
            if (k >= from && k < from + n) {
                re += io[2 * f] * cos(w * k);
                im += io[2 * f] * sin(w * k);
            }
        }
    }
    return (float)(20.0 * log10(2.0 * sqrt(re * re + im * im) / n / 0.25));
}

/* the block's tones against the global EQ's curve for the knobs as pro_eq_view.h hands them over; the largest
   difference in dB where the curve is over -50 dB */
static float view_worst(struct inst *x)
{
    static const float hz[] = { 30, 60, 100, 250, 500, 1000, 2500, 5000, 10000, 16000, 20000 };
    float eq[EQ_PARAMS], worst = 0.0f;
    pev_global(x->knobs, eq);
    for (unsigned i = 0; i < sizeof hz / sizeof hz[0]; i++) {
        const float want = global_eq_response_db(eq, hz[i]), e = fabsf(tone_db(x, hz[i]) - want);
        if (want > -50.0f && e > worst)
            worst = e;
    }
    return worst;
}

/* The curve Pro EQ's editor draws is the global EQ's for the knobs as pro_eq_view.h maps them: here the block
   itself plays tones and their gains are held against that curve, at its defaults, with every stage on, and with
   each cut at its Off end and one step inside it (where the mapping's switches are). */
static void test_view(void)
{
    struct inst x;
    start(&x);
    CHECK(PEV_PARAMS == pro_eq_block.nparams, "Pro EQ's curve: the view's knobs are the block's (%d)", PEV_PARAMS);
    for (int i = 0; i < PEV_STAGES; i++)
        CHECK(!pev_live(x.knobs, i), "Pro EQ's curve: stage %d does nothing at the defaults", i);
    float w = view_worst(&x), flat = fabsf(tone_db(&x, 1000.0f));
    CHECK(w < 0.01f && flat < 0.001f, "Pro EQ's curve, defaults: flat (worst %g dB, 1 kHz %g dB)", w, flat);

    static const float set[PEV_PARAMS] = { 90, 150, 4, 300, -6, 800, 3, 2000, -2, 4500, 5, 9000, -8, 12000, 60 };
    memcpy(x.knobs, set, sizeof set);
    for (int i = 0; i < PEV_STAGES; i++)
        CHECK(pev_live(x.knobs, i), "Pro EQ's curve: stage %d is on", i);
    w = view_worst(&x);
    CHECK(w < 0.1f, "Pro EQ's curve, every stage on: the block's tones on it (worst %g dB)", w);
    free(x.state);

    /* each gain alone at its ends, the level at its top */
    for (int g = PEV_LS_G; g <= PEV_HS_G; g += 2)
        for (int up = 0; up < 2; up++) {
            start(&x);
            x.knobs[g] = up ? 20.0f : -20.0f;
            x.knobs[PEV_LEVEL] = 100.0f;
            w = view_worst(&x);
            CHECK(w < 0.1f, "Pro EQ's curve, knob %d at %+d dB, Level 100: the block's tones on it (worst %g dB)", g,
                  up ? 20 : -20, w);
            free(x.state);
        }

    /* the cuts' Off ends: off is flat, one step inside is not, and the curve says so both times */
    static const struct {
        int knob;
        float off, on, hz;
    } cut[2] = { { PEV_LOCUT, 19.0f, 20.0f, 30.0f }, { PEV_HICUT, 20000.0f, 19999.0f, 20000.0f } };
    for (int c = 0; c < 2; c++) {
        start(&x);
        x.knobs[cut[c].knob] = cut[c].off;
        float off = tone_db(&x, cut[c].hz), w_off = view_worst(&x);
        x.knobs[cut[c].knob] = cut[c].on;
        float on = tone_db(&x, cut[c].hz), w_on = view_worst(&x);
        CHECK(fabsf(off) < 0.001f && w_off < 0.01f, "Pro EQ's curve, cut %d at Off: flat (%g dB at %g Hz, worst %g)",
              c, off, cut[c].hz, w_off);
        CHECK(on < -0.3f && w_on < 0.1f, "Pro EQ's curve, cut %d one step in: %g dB at %g Hz, on the curve (worst %g)",
              c, on, cut[c].hz, w_on);
        free(x.state);
    }
}

void test_pro_eq(void)
{
    test_descriptor();
    test_flat();
    test_global();
    test_bypass();
    test_moving();
    test_view();
}
