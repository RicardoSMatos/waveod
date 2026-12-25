/*
 * Studio Comp (blocks/studio_comp.c) and what its editor reads of it (blocks/studio_comp_status.h):
 *   - the static curve: nothing under the knee, the slope over it, the two joined without a step;
 *   - a steady tone is reduced by what the curve says, on both detectors;
 *   - the status: a point every STC_POINT_FRAMES, counted, the newest last, each with the highest level and the
 *     most reduction of its time; a look that comes late finds the points it missed, up to STC_POINTS of them;
 *   - bypassed, the signal passes untouched and the points say no reduction;
 *   - no more bytes than asked for.
 */
#include "blocks/studio_comp.c"
#include "test.h"
#include <math.h>
#include <string.h>

#define FRAMES 64

static struct state st;
static float knob[WVFX_KNOBS];

static void start(void)
{
    const struct wvfx_env env = { .abi = WVFX_ABI, .rate = 44100.0f, .max_frames = FRAMES };
    for (int i = 0; i < STC_PARAMS; i++)
        knob[params[i].knob] = params[i].def;
    studio_comp_block.init(&st, 0, &env, knob);
}

/* `blocks` blocks of a 1 kHz tone at `db`; the last block's largest output sample over its largest input sample, dB */
static float play(float db, int blocks, int enabled, int *phase)
{
    float io[2 * FRAMES], in = 0.0f, out = 0.0f;
    const float amp = powf(10.0f, db / 20.0f);
    for (int b = 0; b < blocks; b++) {
        for (int f = 0; f < FRAMES; f++, (*phase)++)
            io[2 * f] = io[2 * f + 1] = amp * sinf(6.2831853f * 1000.0f * (float)*phase / 44100.0f);
        in = out = 0.0f;
        for (int f = 0; f < FRAMES; f++)
            in = fabsf(io[2 * f]) > in ? fabsf(io[2 * f]) : in;
        const struct wvfx_io w = { .io = io, .aux = io, .knobs = knob, .frames = FRAMES, .enabled = (uint8_t)enabled };
        studio_comp_block.process(&st, &w);
        for (int f = 0; f < FRAMES; f++)
            out = fabsf(io[2 * f]) > out ? fabsf(io[2 * f]) : out;
    }
    return 20.0f * log10f(out / in);
}

void test_studio_comp(void)
{
    struct studio_comp_status s, late;
    int phase = 0;

    /* the curve */
    CHECK(stc_reduction(-40.0f, -24.0f, 4.0f, 6.0f) == 0.0f, "under the knee: nothing");
    CHECK(fabsf(stc_reduction(-12.0f, -24.0f, 4.0f, 6.0f) - 9.0f) < 1e-5f, "12 dB over at 4:1: 9 dB");
    CHECK(fabsf(stc_reduction(-24.0f, -24.0f, 4.0f, 6.0f) - 0.75f * 9.0f / 12.0f) < 1e-5f, "at the threshold: the knee's");
    CHECK(fabsf(stc_reduction(-21.0f, -24.0f, 4.0f, 6.0f) - 0.75f * 3.0f) < 1e-4f, "the knee meets the slope");
    CHECK(fabsf(stc_reduction(-27.0f, -24.0f, 4.0f, 6.0f)) < 1e-6f, "the knee starts at nothing");
    CHECK(stc_reduction(0.0f, -24.0f, 1.0f, 6.0f) == 0.0f, "1:1 reduces nothing");
    CHECK(fabsf(stc_auto_gain(-24.0f, 4.0f, 0.0f) - 9.0f) < 1e-5f, "Auto Gain: half of 18 dB");

    /* a steady tone, Peak then RMS: 12 dB over a threshold of -24 at 4:1 */
    for (int det = 0; det < 2; det++) {
        start();
        knob[STC_DETECTOR] = (float)det;
        const float g = play(-12.0f, 700, 1, &phase);
        CHECK(fabsf(g + 9.0f) < 0.1f, "detector %d: a tone 12 dB over is 9 dB down (%.3f)", det, (double)g);
    }

    /* the status: nothing yet, then a point every 8 blocks */
    start();
    CHECK(studio_comp_block.flags & WVFX_STATUS, "the block says it has a status");
    CHECK(studio_comp_block.status(&st, &s, sizeof s) == (int)sizeof s, "all of it");
    CHECK(s.version == STUDIO_COMP_STATUS && s.points == STC_POINTS && s.frames == STC_POINT_FRAMES && s.count == 0,
          "a block that has not played: no point");
    CHECK(s.level[STC_POINTS - 1] == 255 && s.reduce[STC_POINTS - 1] == 0, "... and silence in their place");
    play(-40.0f, STC_POINT_FRAMES / FRAMES - 1, 1, &phase);
    studio_comp_block.status(&st, &s, sizeof s);
    CHECK(s.count == 0, "not a point before its time");
    play(-40.0f, 1, 1, &phase);
    studio_comp_block.status(&st, &s, sizeof s);
    CHECK(s.count == 1, "a point every %d frames", STC_POINT_FRAMES);
    CHECK(s.level[STC_POINTS - 1] == 80 && s.reduce[STC_POINTS - 1] == 0, "a tone at -40 dB: level %d, reduction %d",
          s.level[STC_POINTS - 1], s.reduce[STC_POINTS - 1]);
    CHECK(s.level[STC_POINTS - 2] == 255, "the one before it: none yet");

    /* louder: the newest point has it, the older ones are behind it */
    play(-12.0f, 8 * 40, 1, &phase);
    studio_comp_block.status(&st, &s, sizeof s);
    CHECK(s.count == 41, "40 more points (%u)", (unsigned)s.count);
    CHECK(s.level[STC_POINTS - 1] == 24, "a tone at -12 dB (%d)", s.level[STC_POINTS - 1]);
    CHECK(s.reduce[STC_POINTS - 1] >= 35 && s.reduce[STC_POINTS - 1] <= 37, "reduced by 9 dB (%d quarters)",
          s.reduce[STC_POINTS - 1]);
    CHECK(s.reduce[0] > 0 && s.level[0] == 24, "the oldest of the %d is of the loud tone too", STC_POINTS);

    /* a look that comes late: what it missed is there, in order */
    play(-40.0f, 8 * 5, 1, &phase);
    studio_comp_block.status(&st, &late, sizeof late);
    CHECK(late.count - s.count == 5, "5 points later");
    CHECK(late.level[STC_POINTS - 1] == 80 && late.level[STC_POINTS - 5] >= 79 && late.level[STC_POINTS - 6] == 24,
          "the 5 new ones last, the loud tone before them (%d %d %d)", late.level[STC_POINTS - 1],
          late.level[STC_POINTS - 5], late.level[STC_POINTS - 6]);
    CHECK(memcmp(late.level, s.level + 5, STC_POINTS - 5) == 0, "the rest moved 5 to the left");
    CHECK(late.reduce[STC_POINTS - 5] > late.reduce[STC_POINTS - 1], "the reduction falls with the release");

    /* bypassed: the signal as it came, no reduction in the points */
    start();
    play(-6.0f, 8 * 3, 1, &phase);
    const float g = play(-6.0f, 8 * 4, 0, &phase);
    studio_comp_block.status(&st, &s, sizeof s);
    CHECK(fabsf(g) < 1e-4f, "bypassed: untouched (%.5f dB)", (double)g);
    CHECK(s.reduce[STC_POINTS - 1] == 0 && s.reduce[STC_POINTS - 5] > 0, "... and its points reduce nothing (%d, before %d)",
          s.reduce[STC_POINTS - 1], s.reduce[STC_POINTS - 5]);

    /* fewer bytes asked for */
    memset(&s, 0xEE, sizeof s);
    CHECK(studio_comp_block.status(&st, &s, 8) == 8 && s.version == STUDIO_COMP_STATUS && s.level[0] == 0xEE,
          "no more than asked for");
}
