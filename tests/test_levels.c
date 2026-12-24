/* The Levels screen's numbers (engine/level_taps.c, engine/chain_prog.c's taps, model/levels.c): a block with a
   known gain reads that gain, a merge and the outputs what they do, silence gives no reading, and only the chain
   watched is measured. The blocks are gains (the modules' taps are chain.c's run, imitated here). */
#include "engine/chain.h"
#include "engine/level_taps.h"
#include "fw/library.h"
#include "fw/wv_preset.h"
#include "model/levels.h"
#include "model/route.h"
#include "platform/audio.h"
#include "test.h"
#include <math.h>
#include <string.h>

#define N (2 * AUDIO_FRAMES)

static uint32_t seed = 777;

static float noise(void)
{
    seed = seed * 1664525u + 1013904223u;
    return (float)(int)((seed >> 8) % 20001u - 10000u) * 1e-4f;
}

static struct chain watched, other;
static struct levels lv;
static float gain[PRESET_SLOTS];            /* each slot's block: a gain */

struct play {
    const struct preset *p;
    int pos;
};

/* the next n chain positions, as chain.c's run does it: the taps around each block */
static void span(void *ctx, int n, float *io, float *aux)
{
    struct play *pl = ctx;
    (void)aux;
    for (int end = pl->pos + n; pl->pos < end && pl->pos < pl->p->count; pl->pos++) {
        int slot = pl->p->order[pl->pos];
        if (level_taps_on())
            level_taps_slot(slot, 0, io, AUDIO_FRAMES);
        for (int i = 0; i < N; i++)
            io[i] *= gain[slot];
        if (level_taps_on())
            level_taps_slot(slot, 1, io, AUDIO_FRAMES);
    }
}

/* `blocks` audio blocks of chain `c` playing preset `p` with `amp` of noise in, the preset's volume as `vol` */
static void play(const struct chain *c, const struct preset *p, int blocks, float amp, float vol)
{
    static float io[N], aux[N], send[N], ret[N], auxin[N];
    float *extra[3] = { send, ret, auxin };
    struct chain_prog prog;
    route_program(p, &prog);
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < N; i += 2)
            io[i] = io[i + 1] = aux[i] = aux[i + 1] = noise() * amp;
        struct play pl = { p, 0 };
        level_taps_begin(c, io, AUDIO_FRAMES);
        if (prog.n)
            chain_prog_run(&prog, io, aux, extra, AUDIO_FRAMES, span, &pl);
        else
            span(&pl, p->count, io, aux);
        level_taps_end(io, AUDIO_FRAMES);
        for (int i = 0; i < N; i++)
            io[i] *= vol;
        level_taps_preset(io, AUDIO_FRAMES);
    }
}

/* what was handed over goes to the model at time *ms (100 ms a frame); returns the frames that joined the window */
static int feed(uint32_t *ms)
{
    struct level_frame f;
    int joined = 0;
    while (level_taps_read(&f)) {
        *ms += 100;
        joined += levels_feed(&lv, &f, *ms);
    }
    return joined;
}

/* `frames` frames of 100 ms played and read one by one, as the screen reads them; returns how many joined */
static int run(const struct chain *c, const struct preset *p, int frames, float amp, float vol, uint32_t *ms)
{
    int joined = 0;
    for (int i = 0; i < frames; i++) {
        play(c, p, LEVEL_FRAME_BLOCKS, amp, vol);
        joined += feed(ms);
    }
    return joined;
}

static void blocks_in(struct preset *p, const int8_t *cells, const uint8_t *menus, int n, int mode, int split,
                      int merge)
{
    preset_clear(p, "LV");
    for (int i = 0; i < n; i++) {
        p->slot[i].menu = (int8_t)menus[i];
        p->slot[i].on = 1;
        p->route.cell[i] = cells[i];
    }
    p->route.mode = (uint8_t)mode;
    p->route.split = (uint8_t)split;
    p->route.merge = (uint8_t)merge;
    route_apply_order(p);
}

static int near(float a, float b)
{
    return fabsf(a - b) < 0.02f;
}

static void test_series(void)
{
    static struct preset p;
    const int8_t cells[3] = { 0, 1, 2 };
    const uint8_t menus[3] = { MENU_DRV, MENU_AMP, MENU_CAB };
    uint32_t ms = 0;
    blocks_in(&p, cells, menus, 3, ROUTE_SERIAL, 0, 0);
    gain[0] = 2.0f, gain[1] = 4.0f, gain[2] = 0.5f;
    memset(&lv, 0, sizeof lv);
    levels_layout(&lv, &p);
    CHECK(lv.cols == 4 && lv.col[0].kind == LCOL_BLOCK && lv.col[3].kind == LCOL_OUT, "series columns %d", lv.cols);
    CHECK(lv.col[0].slot == 0 && lv.col[1].slot == 1 && lv.col[2].slot == 2, "slots in order");
    CHECK(lv.col[1].group == LGRP_NONE, "no group in series");

    level_taps_watch(&watched);
    CHECK(levels_state(&lv, 0) == LEVELS_NONE, "nothing measured yet");

    /* silence: frames come, none joins the window */
    CHECK(run(&watched, &p, 3, 0.0f, 1.0f, &ms) == 0 && levels_state(&lv, ms) == LEVELS_NONE, "silence gives no reading");

    /* a tail's copy and another chain are not measured */
    CHECK(run(&other, &p, 3, 0.5f, 1.0f, &ms) == 0, "another chain is not measured");

    /* played: the gains read as they are, the preset's volume at OUT (40 = x 0.8 = -1.94 dB) */
    CHECK(run(&watched, &p, 5, 0.5f, 0.8f, &ms) == 5, "five frames played");
    CHECK(levels_state(&lv, ms) == LEVELS_LIVE, "live while played");
    CHECK(lv.col[0].known && near(lv.col[0].db, 6.02f), "x2 reads %.2f", (double)lv.col[0].db);
    CHECK(near(lv.col[1].db, 12.04f), "x4 reads %.2f", (double)lv.col[1].db);
    CHECK(near(lv.col[2].db, -6.02f), "x0.5 reads %.2f", (double)lv.col[2].db);
    CHECK(near(lv.col[3].db, -1.94f), "the volume reads %.2f", (double)lv.col[3].db);
    /* noise of +-0.5 on both sides: RMS 0.289 = -10.79 dB, on the PRESET meter's scale -17.60 */
    CHECK(fabsf(lv.in_db + 17.6f) < 0.3f, "input level %.2f", (double)lv.in_db);
    CHECK(near(lv.preset_db - lv.in_db, 6.02f + 12.04f - 6.02f - 1.94f), "the changes add up to the preset's level");
    CHECK(lv.full == 18, "the scale holds 12.04: %d", lv.full);

    /* the guitar stops: the reading is held, and stays what it was */
    CHECK(run(&watched, &p, 6, 0.0f, 0.8f, &ms) == 0, "silence joins nothing");
    CHECK(levels_state(&lv, ms) == LEVELS_HELD && near(lv.col[1].db, 12.04f), "held");

    /* a knob turned: the window starts over, the reading follows at the next frame */
    gain[1] = 1.0f;
    levels_restart(&lv);
    CHECK(near(lv.col[1].db, 12.04f), "the old reading stays until something is played");
    CHECK(run(&watched, &p, 1, 0.5f, 0.8f, &ms) == 1 && near(lv.col[1].db, 0.0f), "x1 reads %.2f", (double)lv.col[1].db);
    CHECK(lv.full == 12, "the scale comes back down: %d", lv.full);

    /* a block that is off is told so; before the amp a drive is more drive than volume, after it nothing is */
    p.slot[1].on = 0;
    levels_layout(&lv, &p);
    CHECK(!lv.col[1].on && near(lv.col[0].db, 6.02f), "off, and the readings kept");
    CHECK(levels_drive_after(&lv, &p, 0) == -1, "the amp is off: nothing saturates after the drive");
    p.slot[1].on = 1;
    levels_layout(&lv, &p);
    CHECK(levels_drive_after(&lv, &p, 0) == 1 && levels_drive_after(&lv, &p, 1) == -1 &&
          levels_drive_after(&lv, &p, 2) == -1, "before the amp only");

    /* a small change next to the scale's limit does not flip the scale */
    gain[1] = 3.9f;                         /* 11.8 dB: inside 12, but not well inside */
    lv.full = 18;
    levels_restart(&lv);
    run(&watched, &p, 1, 0.5f, 0.8f, &ms);
    CHECK(lv.full == 18, "11.8 dB keeps the scale it had: %d", lv.full);

    levels_clear(&lv);
    CHECK(levels_state(&lv, ms) == LEVELS_NONE && !lv.col[0].known, "cleared");
    level_taps_watch(0);
    CHECK(run(&watched, &p, 2, 0.5f, 1.0f, &ms) == 0, "nothing watched, nothing measured");
}

static void test_paths(void)
{
    static struct preset p;
    /* row 1: a block, the split, two blocks, the merge, a block; row 2: two blocks */
    const int8_t cells[6] = { 0, 1, 2, 3, 6, 7 };
    const uint8_t menus[6] = { MENU_DYN, MENU_DRV, MENU_AMP, MENU_RVB, MENU_AMP, MENU_EQ };
    uint32_t ms = 0;
    blocks_in(&p, cells, menus, 6, ROUTE_PARALLEL, 1, 3);
    for (int i = 0; i < PRESET_SLOTS; i++)
        gain[i] = 1.0f;
    gain[1] = 2.0f;                         /* path A: +6 */
    gain[4] = 0.0f;                         /* path B: nothing comes out of it */
    memset(&lv, 0, sizeof lv);
    levels_layout(&lv, &p);
    /* head, path A (2), path B (2), MIX, tail, OUT */
    CHECK(lv.cols == 8, "columns %d", lv.cols);
    CHECK(lv.col[0].group == LGRP_NONE && lv.col[1].group == LGRP_A && lv.col[2].group == LGRP_A &&
          lv.col[3].group == LGRP_B && lv.col[4].group == LGRP_B, "the paths' names");
    CHECK(lv.col[5].kind == LCOL_MIX && lv.col[5].mix == 0 && !lv.col[5].joint3, "the merge after both paths");
    CHECK(lv.col[6].kind == LCOL_BLOCK && lv.col[6].slot == 3 && lv.col[7].kind == LCOL_OUT, "tail and outputs");
    /* the head is before both amps, path A's drive before its amp only, the tail before nothing */
    CHECK(levels_drive_after(&lv, &p, 0) == 4 && levels_drive_after(&lv, &p, 1) == 2 &&
          levels_drive_after(&lv, &p, 3) == -1 && levels_drive_after(&lv, &p, 6) == -1, "what saturates after");

    level_taps_watch(&watched);
    CHECK(run(&watched, &p, 3, 0.5f, 1.0f, &ms) == 3, "played");
    CHECK(near(lv.col[1].db, 6.02f), "path A's block %.2f", (double)lv.col[1].db);
    CHECK(lv.col[3].known && lv.col[3].db <= -99.0f, "a block that gives nothing out: %.1f", (double)lv.col[3].db);
    CHECK(!lv.col[4].known, "and the block after it has nothing to read");
    /* Mix 50 takes half of path A, path B is silent: -6.02 against what came in */
    CHECK(near(lv.col[5].db, -6.02f), "the merge %.2f", (double)lv.col[5].db);
    CHECK(near(lv.col[7].db, 0.0f), "the outputs at volume 50: %.2f", (double)lv.col[7].db);

    /* both paths alike: Mix 50 gives back one of them, 3 dB under the two together */
    gain[4] = 2.0f;
    levels_restart(&lv);
    run(&watched, &p, 1, 0.5f, 1.0f, &ms);
    CHECK(near(lv.col[5].db, -3.01f), "two paths alike %.2f", (double)lv.col[5].db);

    /* dual: no merge; each output keeps one side of its row, so nothing is lost at OUT */
    blocks_in(&p, cells, menus, 6, ROUTE_DUAL, 1, 6);
    levels_clear(&lv);
    levels_layout(&lv, &p);
    int mixes = 0;
    for (int i = 0; i < lv.cols; i++)
        mixes += lv.col[i].kind == LCOL_MIX;
    CHECK(mixes == 0 && lv.col[lv.cols - 1].kind == LCOL_OUT, "dual has no merge");
    CHECK(lv.col[1].group == LGRP_L && lv.col[lv.cols - 2].group == LGRP_R, "left and right");
    level_taps_watch(0);
    level_taps_watch(&watched);
    run(&watched, &p, 2, 0.5f, 1.0f, &ms);
    CHECK(near(lv.col[lv.cols - 1].db, 0.0f), "dual outputs %.2f", (double)lv.col[lv.cols - 1].db);
    level_taps_watch(0);
}

void test_level_view(void)
{
    test_series();
    test_paths();
}
