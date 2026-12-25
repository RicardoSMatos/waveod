/*
 * Spatial Reverb (blocks/spatial_reverb.c) and the room it and its editor compute (blocks/spatial_room.h):
 *   - the room: a wall's reflection comes when the mirror image says, the nearer wall's first; a room with the
 *     source and the listener on its middle line is the same at both microphones, mirrored; the points at 0 throw
 *     nothing back; farther from the source there is more reverb; the decay time is Sabine's;
 *   - whatever the knobs, and however they move while it plays: every delay stays inside its line, no line's
 *     gain reaches 1, the output stays finite;
 *   - a point moved: the taps slide, a few frames at a time, to where they go, and stop;
 *   - the size: waits until the knobs rest, then every line is shut and opens again;
 *   - bypassed with nothing left to ring: the signal as it came, and a change of size is taken at once.
 */
#include "blocks/spatial_reverb.c"
#include "test.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define FRAMES 64

static struct room_state *st;
static float *lines;
static float knob[WVFX_KNOBS];
static uint32_t seed = 12345;

static float rnd(void)                         /* 0..1 */
{
    seed = seed * 1664525u + 1013904223u;
    return (float)(seed >> 8) * (1.0f / 16777216.0f);
}

static void start(void)
{
    const struct wvfx_env env = { .abi = WVFX_ABI, .rate = 44100.0f, .max_frames = FRAMES };
    if (!st) {
        st = malloc(sizeof *st);
        lines = malloc(BUF_FLOATS * sizeof(float));
    }
    for (int i = 0; i < SPR_PARAMS; i++)
        knob[params[i].knob] = params[i].def;
    spatial_reverb_block.init(st, lines, &env, knob);
}

/* a block of noise (or of silence) through it; the largest output sample, or -1 if one is not a number */
static float play(float amp, int enabled, float *out)
{
    float io[2 * FRAMES], peak = 0.0f;
    for (int f = 0; f < FRAMES; f++)
        io[2 * f] = io[2 * f + 1] = amp * (2.0f * rnd() - 1.0f);
    float in[2 * FRAMES];
    memcpy(in, io, sizeof in);
    const struct wvfx_io w = { .io = io, .aux = in, .knobs = knob, .frames = FRAMES, .enabled = (uint8_t)enabled };
    spatial_reverb_block.process(st, &w);
    for (int i = 0; i < 2 * FRAMES; i++) {
        if (!(io[i] == io[i]) || fabsf(io[i]) > 1e6f)
            return -1.0f;
        peak = fabsf(io[i]) > peak ? fabsf(io[i]) : peak;
    }
    if (out)
        *out = 0.0f;
    for (int i = 0; out && i < 2 * FRAMES; i++)
        *out = fabsf(io[i] - in[i]) > *out ? fabsf(io[i] - in[i]) : *out;
    return peak;
}

/* everything the engine reads a line at, inside the line */
static int inside(void)
{
    const struct design *d = &st->rv.d;
    int ok = d->pd >= N && d->pd + N <= PD_LEN && d->df + 2 * N <= DF_LEN;
    for (int j = 0; j < 8; j++)
        ok &= d->erdl[j] <= ER_MAX && d->erdr[j] <= ER_MAX && d->erdl[j] + 2 * N <= ER_LEN && d->erdr[j] + 2 * N <= ER_LEN;
    for (int k = 0; k < NL; k++) {
        ok &= d->delay[k] >= 4 * N && d->delay[k] + 2 * N <= FDN_LEN;
        /* the line's gain at any frequency: under 1 (its damping's at DC, its shelf's at most 10 with p37 at 1: 1) */
        ok &= st->full[k] >= 0.0f && st->full[k] < 1.0f - d->damp_p[k] && d->damp_g[k] >= 0.0f && d->damp_g[k] <= st->full[k];
        ok &= d->damp_p[k] >= 0.0f && d->damp_p[k] < 1.0f;
    }
    const uint32_t apl[4] = { AP_LEN(0), AP_LEN(1), AP_LEN(2), AP_LEN(3) };
    for (int i = 0; i < 4; i++)
        ok &= d->apd[i] >= N && d->apd[i] + N <= apl[i] && d->erapd[i] >= N && d->erapd[i] + N <= ERAP_LEN;
    for (int j = 0; j < 8; j++)
        ok &= st->type.ergl[j] >= 0.0f && st->type.ergl[j] <= 3.0f && st->type.ergr[j] >= 0.0f && st->type.ergr[j] <= 3.0f;
    return ok;
}

void test_spatial_reverb(void)
{
    struct spr_room room;
    struct spr_geo g, far;
    float k[SPR_PARAMS];

    /* the room: 12 x 8 m, the source and the listener on its middle line */
    for (int i = 0; i < SPR_PARAMS; i++)
        k[i] = params[i].def;
    spr_room(&room, k);
    spr_geo(&room, &g);
    CHECK(fabsf(room.sx - 2.76f) < 1e-4f && fabsf(room.sy - 4.0f) < 1e-4f && fabsf(room.lx - 8.16f) < 1e-4f,
          "a place's percent: from 5 %% to 95 %% of the room (%.3f %.3f %.3f)", (double)room.sx, (double)room.sy, (double)room.lx);
    CHECK(fabsf(g.direct - 5.4f) < 1e-3f, "the direct way (%.3f m)", (double)g.direct);
    {   /* the left wall (x = 0): its image is as far behind it as the source is before it */
        const float image = sqrtf((room.sx + room.lx) * (room.sx + room.lx)), ms = (image - g.direct) / 343.0f * 1000.0f;
        const float got = 0.5f * (g.tap[SPR_WALL_L].ms[0] + g.tap[SPR_WALL_L].ms[1]);
        CHECK(fabsf(got - ms) < 0.02f, "the wall behind the source: %.3f ms after the direct sound (%.3f)", (double)ms, (double)got);
        CHECK(fabsf(g.tap[SPR_WALL_L].x) < 1e-5f && fabsf(g.tap[SPR_WALL_L].y - 4.0f) < 1e-3f, "... thrown back from the wall");
    }
    CHECK(g.tap[SPR_FLOOR].ms[0] < g.tap[SPR_WALL_F].ms[0] && g.tap[SPR_FLOOR].ms[0] < g.tap[SPR_WALL_L].ms[0],
          "the floor's comes before the walls'");
    CHECK(fabsf(g.tap[SPR_WALL_F].ms[0] - g.tap[SPR_WALL_B].ms[1]) < 1e-3f &&
          fabsf(g.tap[SPR_WALL_F].gain[0] - g.tap[SPR_WALL_B].gain[1]) < 1e-4f &&
          fabsf(g.tap[SPR_WALL_F].gain[1] - g.tap[SPR_WALL_B].gain[0]) < 1e-4f, "on the middle line: one side is the other's mirror");
    CHECK(g.tap[SPR_WALL_F].gain[0] != g.tap[SPR_WALL_F].gain[1], "... and a side wall is louder at the microphone turned to it");
    CHECK(fabsf(g.rt - 1.07f) < 0.01f && fabsf(g.size - 1.0f) < 1e-5f && fabsf(g.h - 4.409f) < 1e-3f,
          "the room as a whole: %.3f s, size %.3f, %.3f m high", (double)g.rt, (double)g.size, (double)g.h);
    k[SPR_POINTS] = 0.0f;
    spr_room(&room, k);
    spr_geo(&room, &far);
    CHECK(far.tap[SPR_POINT].gain[0] == 0.0f && far.tap[SPR_POINT + 2].gain[1] == 0.0f && far.tap[SPR_WALL_L].gain[0] > 0.0f,
          "the points at 0: nothing from them");
    k[SPR_LIS_X] = 100.0f;
    spr_room(&room, k);
    spr_geo(&room, &far);
    CHECK(far.wet > g.wet && far.wet <= 1.5f, "farther from the source: more of the room (%.3f, %.3f)", (double)g.wet, (double)far.wet);
    k[SPR_LIS_X] = k[SPR_SRC_X], k[SPR_LIS_Y] = k[SPR_SRC_Y];
    spr_room(&room, k);
    spr_geo(&room, &far);
    CHECK(far.wet == 0.3f && far.tap[SPR_FLOOR].gain[0] == far.tap[SPR_FLOOR].gain[0] && far.tap[SPR_WALL_L].ms[0] > 0.0f,
          "the listener on the source: still a room");

    /* whatever the knobs */
    start();
    CHECK(inside(), "the default room: every delay inside its line");
    int ok = 1, finite = 1;
    for (int n = 0; n < 400 && ok; n++) {
        for (int i = 0; i < SPR_PARAMS; i++) {
            const float r = rnd();
            knob[params[i].knob] = r < 0.2f ? params[i].min : r < 0.4f ? params[i].max
                                   : params[i].min + (params[i].max - params[i].min) * rnd();
        }
        if (n & 1)
            start();                            /* a preset loaded with them */
        const int blocks = 1 + (int)(rnd() * 90.0f);    /* ... or moved to them, and before the last rested */
        for (int b = 0; b < blocks && ok; b++) {
            finite &= play(0.5f, rnd() > 0.05f, 0) >= 0.0f;
            ok = inside();
        }
    }
    CHECK(ok, "any room, moved at any time: every delay inside its line, every line's gain under 1");
    CHECK(finite, "... and what comes out is a number");
    for (int i = 0; i < WVFX_KNOBS; i++)        /* knob words out of their range (a broken preset) */
        knob[i] = i & 1 ? 1e9f : -1e9f;
    start();
    for (int i = 0; i < WVFX_KNOBS; i++)
        knob[i] = i & 1 ? 1e9f : -1e9f;
    ok = spatial_reverb_block.init(st, lines, &(struct wvfx_env){ .abi = WVFX_ABI, .rate = 44100.0f, .max_frames = FRAMES }, knob) == 0;
    for (int b = 0; b < 200 && ok; b++)
        ok = play(0.5f, 1, 0) >= 0.0f && inside();
    CHECK(ok, "knobs out of their range: the nearest room");
    for (int i = 0; i < WVFX_KNOBS; i++)        /* ... and knobs that are not numbers */
        knob[i] = nanf("");
    ok = spatial_reverb_block.init(st, lines, &(struct wvfx_env){ .abi = WVFX_ABI, .rate = 44100.0f, .max_frames = FRAMES }, knob) == 0;
    for (int b = 0; b < 100 && ok; b++)
        ok = play(0.5f, 1, 0) >= 0.0f && inside();
    CHECK(ok, "knobs that are not numbers: a room all the same");

    /* a point moved: its taps slide */
    start();
    for (int b = 0; b < 50; b++)
        play(0.3f, 1, 0);
    const uint32_t before = st->rv.d.erdl[SPR_POINT];
    knob[params[SPR_P1_X].knob] = 100.0f;
    knob[params[SPR_P1_Y].knob] = 100.0f;
    play(0.3f, 1, 0);
    const uint32_t to = st->tap_to[SPR_POINT], one = st->rv.d.erdl[SPR_POINT];
    CHECK(to != before && st->sliding, "a point moved: its tap has somewhere to go (%u to %u)", (unsigned)before, (unsigned)to);
    CHECK(one != before && (one > before ? one - before : before - one) <= TAP_SLIDE * FRAMES / N,
          "... and goes %d frames per 16 at most (%u in a block)", TAP_SLIDE, (unsigned)(one > before ? one - before : before - one));
    CHECK(st->type.delay[0] == base_delay[0] && !st->opening, "... the reverb's lines as they were");
    for (int b = 0; b < 2000 && st->sliding; b++)
        play(0.3f, 1, 0);
    CHECK(!st->sliding && st->rv.d.erdl[SPR_POINT] == to && st->type.ergl[SPR_POINT] == st->gain_to[SPR_POINT],
          "... until it is there");

    /* the walls jumped (a scene): the decay goes there a little a block */
    start();
    for (int b = 0; b < 50; b++)
        play(0.3f, 1, 0);
    const float rt0 = st->rt;
    knob[params[SPR_WALLS].knob] = 90.0f;
    play(0.3f, 1, 0);
    CHECK(st->gliding && st->rt < rt0 && st->rt >= rt0 / GLIDE_TIME - 1e-6f && st->rt_to < 0.5f * rt0 && st->rv.d.t->r13 == st->high,
          "the walls jumped: the decay time a step on its way (%.4f from %.4f to %.4f)", (double)st->rt, (double)rt0, (double)st->rt_to);
    for (int b = 0; b < 400 && st->gliding; b++)
        play(0.3f, 1, 0);
    CHECK(!st->gliding && st->rt == st->rt_to && st->high == st->high_to && st->cut == st->cut_to &&
          st->ek[K_TIME] == st->rt_to, "... until it is there");

    /* the size waits for the knob to rest */
    start();
    for (int b = 0; b < 50; b++)
        play(0.3f, 1, 0);
    for (int b = 0; b < 40; b++) {              /* turned, a step every 20 blocks (29 ms) */
        if (b % 20 == 0)
            knob[params[SPR_WIDTH].knob] += 0.2f;
        play(0.3f, 1, 0);
    }
    CHECK(st->w == 12.0f && st->type.delay[0] == base_delay[0] && !st->opening, "the width turned: the room waits");
    int blocks = 0;
    while (st->w == 12.0f && blocks < 200) {
        play(0.3f, 1, 0);
        blocks++;
    }
    CHECK(st->w == knob[params[SPR_WIDTH].knob] && blocks * FRAMES >= REST - 21 * FRAMES && blocks * FRAMES <= REST + 3 * FRAMES,
          "... and takes it once it rests (%d blocks later)", blocks);
    CHECK(st->type.delay[0] > base_delay[0] && st->opening && st->rv.d.damp_g[0] == 0.0f && st->rv.d.erdl[0] == st->tap_to[0],
          "... every line shut, the taps where they go");
    float peak = 0.0f;
    for (int b = 0; b < 600; b++) {
        const float p = play(0.3f, 1, 0);
        peak = p > peak ? p : peak;
    }
    CHECK(!st->opening && st->rv.d.damp_g[0] == st->full[0] && st->rv.d.damp_g[NL - 1] == st->full[NL - 1] && st->open[0] == 1.0f,
          "... and open again");
    CHECK(peak > 0.0f && peak < 2.0f, "the new room plays (%.3f)", (double)peak);
    /* never resting, far away: taken every half second */
    start();
    for (int b = 0; b < 400; b++) {
        knob[params[SPR_DEPTH].knob] = 8.0f + 0.05f * (float)b;
        play(0.3f, 1, 0);
    }
    CHECK(st->d > 8.0f && st->d < knob[params[SPR_DEPTH].knob], "the depth turned without rest: taken on the way (%.2f)", (double)st->d);
    start();
    for (int b = 0; b < 800; b++) {             /* a pedal's jitter: near, never at rest */
        knob[params[SPR_DEPTH].knob] = 8.0f + (b & 1 ? 0.1f : 0.2f);
        play(0.3f, 1, 0);
    }
    CHECK(st->d == 8.0f && !st->opening, "... but not for a knob that only trembles");

    /* bypassed: the tail rings on, then the signal as it came */
    start();
    for (int b = 0; b < 100; b++)
        play(0.3f, 1, 0);
    float wet = 0.0f;
    play(0.0f, 0, &wet);
    play(0.0f, 0, &wet);
    CHECK(wet > 1e-4f && !st->rv.idle, "bypassed: the tail rings on (%.5f)", (double)wet);
    for (int b = 0; b < 40000 && !st->rv.idle; b++)
        play(0.0f, 0, 0);
    CHECK(st->rv.idle, "... until nothing is left of it");
    play(0.3f, 0, &wet);
    CHECK(wet == 0.0f, "... then the signal as it came");
    knob[params[SPR_WIDTH].knob] = 30.0f;
    play(0.3f, 0, &wet);
    CHECK(st->w == 30.0f && !st->opening && !st->duck && wet == 0.0f, "nothing rings: a new size is taken at once");
    CHECK(inside(), "... inside its lines");
}
