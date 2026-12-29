/*
 * Pattern Tremolo (blocks/pattern_tremolo.c) and what its editor draws of it (blocks/pattern_tremolo.h):
 *   - nothing to turn down (Depth 0, every step at 100 %) and bypassed: the signal passes to the bit;
 *   - each step gives its level, at the Depth; a step starts on its frame whatever the block's size;
 *   - the header's sum (the editor's curve) is what the block does: steps, Swing and Smooth together, and the
 *     pattern is as long as its steps whatever the Swing, an odd number of steps and one step too;
 *   - Sync: a step is the beat's division;
 *   - Ping Pong: a step turns down one side, the other passes;
 *   - Retrigger, All: a pick sends the pattern to its first step, once, and so does a strum; a note that rings
 *     does not; off, nothing does. Accent: even picking is one restart (the first pick), a pick three times as
 *     hard is another, and so is the first after two seconds of silence; one pick in four 8 dB over the others
 *     is one each time; a strum is one;
 *   - the status says the step that plays; the Output; knobs that are no numbers do no harm.
 */
#define WVFX_ABI 2                              /* 25 parameters */
#include "blocks/pattern_tremolo.c"
#include "test.h"
#include <math.h>
#include <string.h>

#define FRAMES 64
#define RATE   44100.0f

static struct state st;
static float knob[WVFX_KNOBS];
static uint32_t beat = 500;

static void defaults(void)
{
    memset(knob, 0, sizeof knob);
    for (int i = 0; i < PTR_PARAMS; i++)
        knob[params[i].knob] = params[i].def;
}

static void start(void)
{
    const struct wvfx_env env = { .abi = WVFX_ABI, .rate = RATE, .max_frames = FRAMES };
    pattern_tremolo_block.init(&st, 0, &env, knob);
}

static void block(float *io, int frames, int enabled)
{
    const struct wvfx_io w = { .io = io, .aux = io, .knobs = knob, .beat_ms = beat, .frames = (uint16_t)frames,
                               .enabled = (uint8_t)enabled };
    pattern_tremolo_block.process(&st, &w);
}

static uint32_t seed = 12345;
static float noise(void)
{
    seed = seed * 1664525u + 1013904223u;
    return (float)(int32_t)seed * (0.5f / 2147483648.0f);
}

/* `n` frames of a steady 1 on both sides through the block (on), `size` frames a block: the gains, left and right */
static void gains(float *l, float *r, int n, int size)
{
    float io[2 * FRAMES];
    for (int at = 0; at < n; at += size) {
        const int f = n - at < size ? n - at : size;
        for (int i = 0; i < 2 * f; i++)
            io[i] = 1.0f;
        block(io, f, 1);
        for (int i = 0; i < f; i++) {
            l[at + i] = io[2 * i];
            if (r)
                r[at + i] = io[2 * i + 1];
        }
    }
}

/* a step's frames as the knobs are */
static float step_frames(void)
{
    return ptr_step_seconds(knob[PTR_RATE], knob[PTR_SYNC] >= 0.5f, beat) * RATE;
}

/* The block against the header's sum for the knobs as they are: the second time around the pattern, one side. The
   block's fade starts on the frame after the step's edge, so the sum is taken a frame or two around each. Returns
   the largest miss. */
static float against(int side)
{
    static float l[400000], r[400000];
    const int steps = ptr_steps(knob[PTR_STEPS]);
    const float frames = step_frames(), swing = ptr_swing(knob[PTR_SWING]);
    const float fade = ptr_fade(knob[PTR_SMOOTH], steps, swing, PTR_DECLICK / frames);
    float gain[PTR_MAX_STEPS];
    for (int i = 0; i < steps; i++)
        gain[i] = ptr_side(ptr_gain(knob[PTR_STEP1 + i], knob[PTR_DEPTH] * 0.01f), i, side, knob[PTR_PINGPONG] >= 0.5f);
    const int n = (int)(2.0f * (float)steps * frames);
    if (n > 400000)
        return 99.0f;
    start();
    gains(l, r, n, FRAMES);
    const float *y = side ? r : l;
    float worst = 0.0f;
    for (int j = (int)((float)steps * frames) + 4; j < n - 4; j++) {
        float lo = 2.0f, hi = -1.0f;
        for (int d = -1; d <= 3; d++) {
            const float t = fmodf(((float)(j + d)) / frames, (float)steps);
            const float g = ptr_gain_at(gain, steps, swing, fade, t);
            lo = g < lo ? g : lo;
            hi = g > hi ? g : hi;
        }
        const float miss = y[j] < lo ? lo - y[j] : y[j] > hi ? y[j] - hi : 0.0f;
        worst = miss > worst ? miss : worst;
    }
    return worst;
}

/* a picked note into `io` from frame `at` of a take: a sine of `hz` that starts at `level` and falls with `ms` */
static float pick(int frame, int at, float hz, float level, float ms)
{
    if (frame < at)
        return 0.0f;
    const float t = (float)(frame - at) / RATE;
    return level * expf(-t * 1000.0f / ms) * sinf(6.2831853f * hz * t);
}

void test_pattern_tremolo(void)
{
    float io[2 * FRAMES], in[2 * FRAMES];
    static float l[120000], r[120000], l2[120000];
    struct pattern_tremolo_status s;

    CHECK(pattern_tremolo_block.abi == 2 && pattern_tremolo_block.nparams == PTR_PARAMS,
          "25 parameters: ABI 2 (%d, %d)", (int)pattern_tremolo_block.abi, (int)pattern_tremolo_block.nparams);
    CHECK((params[PTR_RATE].sync & 0xf0) == 0x10 && (params[PTR_RATE].sync & 0x0f) == PTR_SYNC &&
          (params[PTR_SYNC].sync & 0xf0) == 0x20, "the Rate's switch is Sync");
    for (int i = 0; i < PTR_PARAMS; i++)
        CHECK(params[i].knob == i, "parameter %d is knob word %d", i, i);

    /* nothing to turn down: to the bit, the two channels different */
    for (int kind = 0; kind < 3; kind++) {
        defaults();
        if (kind == 0)
            knob[PTR_DEPTH] = 0.0f;
        else if (kind == 1)
            for (int i = 0; i < PTR_MAX_STEPS; i++)
                knob[PTR_STEP1 + i] = 100.0f;
        knob[PTR_RETRIGGER] = 1.0f;
        knob[PTR_PINGPONG] = kind == 1;
        start();
        int same = 1;
        for (int b = 0; b < 400; b++) {
            for (int i = 0; i < 2 * FRAMES; i++)
                in[i] = io[i] = noise();
            block(io, FRAMES, kind != 2);
            same = same && (!memcmp(io, in, sizeof io) || (b == 0 && kind != 2));    /* (it comes on over a block) */
        }
        CHECK(same, "%s: untouched", kind == 0 ? "Depth 0" : kind == 1 ? "every step at 100 %" : "bypassed");
    }

    /* each step its level, at the Depth; the same whatever the block's size */
    defaults();
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_RATE] = 10.0f;                     /* 4410 frames a step */
    start();
    gains(l, 0, 8 * 4410, FRAMES);
    for (int i = 0; i < 8; i++)
        CHECK(fabsf(l[i * 4410 + 2205] - 0.01f * params[PTR_STEP1 + i].def) < 1e-6f, "step %d: %.4f in its middle",
              i + 1, (double)l[i * 4410 + 2205]);
    CHECK(l[4410 - 2] == 1.0f && l[4410 + 70] == 0.0f, "step 2 starts on its frame, a cut of 64 frames (%.3f, %.3f)",
          (double)l[4410 - 2], (double)l[4410 + 70]);
    start();
    gains(l2, 0, 8 * 4410, 17);
    CHECK(!memcmp(l, l2, 8 * 4410 * sizeof(float)), "blocks of 17 frames give what blocks of 64 do");
    knob[PTR_DEPTH] = 50.0f;
    start();
    gains(l, 0, 3 * 4410, FRAMES);
    CHECK(fabsf(l[4410 + 2205] - 0.5f) < 1e-6f && fabsf(l[2 * 4410 + 2205] - 0.8f) < 1e-6f,
          "Depth 50 %%: a step at 0 is half, one at 60 is 0.8 (%.4f, %.4f)", (double)l[4410 + 2205],
          (double)l[2 * 4410 + 2205]);

    /* the header's sum is the block's */
    static const int STEPS[] = { 1, 2, 5, 8, 16 };
    static const float SWING[] = { 0.0f, 67.0f, 100.0f }, SMOOTH[] = { 0.0f, 40.0f, 100.0f };
    for (int a = 0; a < 5; a++)
        for (int b = 0; b < 3; b++)
            for (int c = 0; c < 3; c++)
                for (int pp = 0; pp < 2; pp++) {
                    defaults();
                    knob[PTR_STEPS] = (float)STEPS[a];
                    knob[PTR_SWING] = SWING[b];
                    knob[PTR_SMOOTH] = SMOOTH[c];
                    knob[PTR_DEPTH] = 90.0f;
                    knob[PTR_RATE] = 31.0f;
                    knob[PTR_PINGPONG] = (float)pp;
                    const float miss = against(pp);
                    CHECK(miss < 2e-4f, "%d steps, Swing %.0f, Smooth %.0f, Ping Pong %d: the sum misses the block by %.5f",
                          STEPS[a], (double)SWING[b], (double)SMOOTH[c], pp, (double)miss);
                }

    /* the pattern is as long as its steps, swung or not: the status's step, 20 times around */
    for (int a = 0; a < 5; a++) {
        defaults();
        knob[PTR_STEPS] = (float)STEPS[a];
        knob[PTR_SWING] = 100.0f;
        knob[PTR_RATE] = 40.0f;
        start();
        const float frames = step_frames();
        int wrong = 0, total = 0;
        for (int f = 0; f < (int)(20.0f * (float)STEPS[a] * frames); f += FRAMES, total++) {
            for (int i = 0; i < 2 * FRAMES; i++)
                io[i] = 0.5f;
            block(io, FRAMES, 1);
            pattern_tremolo_block.status(&st, &s, sizeof s);
            const float t = fmodf((float)(f + FRAMES) / frames, (float)STEPS[a]);
            const float edge = t - floorf(t);   /* (near an edge, or the late start: either step) */
            if (s.step != ptr_step_at(t, STEPS[a], 0.5f) && edge > 0.03f && fabsf(edge - 0.5f) > 0.03f && edge < 0.97f)
                wrong++;
        }
        CHECK(!wrong && s.steps == STEPS[a] && s.running == 1 && s.version == PATTERN_TREMOLO_STATUS,
              "%d steps swung: the step the status says is the sum's (%d of %d wrong)", STEPS[a], wrong, total);
    }
    CHECK(pattern_tremolo_block.flags & WVFX_STATUS, "the block says it has a status");
    CHECK(pattern_tremolo_block.status(&st, &s, 2) == 2, "as much of the status as there is room for");

    /* Swing: the second step starts late */
    defaults();
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_RATE] = 10.0f;
    knob[PTR_SWING] = 67.0f;
    start();
    gains(l, 0, 2 * 4410, FRAMES);
    const int late = 4410 + (int)(0.335f * 4410.0f);
    CHECK(l[late - 8] == 1.0f && l[late + 70] == 0.0f, "Swing 67 %%: step 2 starts a third of a step late (%.3f, %.3f)",
          (double)l[late - 8], (double)l[late + 70]);

    /* Sync: a step is the division */
    defaults();
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_SYNC] = 1.0f;
    knob[PTR_RATE] = 7.0f;                      /* 1/8 */
    beat = 400;                                 /* 150 BPM: 200 ms, 8820 frames */
    start();
    gains(l, 0, 3 * 8820, FRAMES);
    CHECK(l[8820 - 8] == 1.0f && l[8820 + 70] == 0.0f && l[2 * 8820 - 8] == 0.0f && fabsf(l[2 * 8820 + 70] - 0.6f) < 1e-6f,
          "Sync 1/8 at 150 BPM: steps of 8820 frames");
    beat = 800;                                 /* the tempo halves while it plays */
    gains(l, 0, 3 * 17640, FRAMES);
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.step == 4 || s.step == 5, "at 75 BPM steps of 17640 frames: step %d after three more", s.step + 1);
    beat = 500;

    /* Ping Pong */
    defaults();
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_RATE] = 10.0f;
    knob[PTR_PINGPONG] = 1.0f;
    for (int i = 0; i < PTR_MAX_STEPS; i++)
        knob[PTR_STEP1 + i] = 0.0f;
    start();
    gains(l, r, 4 * 4410, FRAMES);
    CHECK(l[2205] == 0.0f && r[2205] == 1.0f && l[4410 + 2205] == 1.0f && r[4410 + 2205] == 0.0f &&
          l[2 * 4410 + 2205] == 0.0f && r[2 * 4410 + 2205] == 1.0f, "Ping Pong: a step turns down one side, in turn");

    /* Retrigger: All */
    CHECK(params[PTR_RETRIGGER].max == 2.0f, "Retrigger: Off, Accent, All");
    for (int on = 0; on < 2; on++) {
        defaults();
        knob[PTR_RETRIGGER] = on ? 2.0f : 0.0f;
        knob[PTR_RATE] = 2.0f;                  /* a step is 22050 frames */
        start();
        /* a pick at 30000 (in step 2), another at 52000, then one that rings for two seconds */
        uint32_t before = 0;
        int at_first = -1, at_second = -1;
        for (int f = 0; f < 3 * 44100; f += FRAMES) {
            for (int i = 0; i < FRAMES; i++)
                io[2 * i] = io[2 * i + 1] = pick(f + i, 30000, 196.0f, 0.3f, 300.0f) +
                                            (f + i >= 52000 ? pick(f + i, 52000, 110.0f, 0.5f, 2500.0f) : 0.0f);
            block(io, FRAMES, 1);
            pattern_tremolo_block.status(&st, &s, sizeof s);
            if (s.restarts != before) {
                if (at_first < 0)
                    at_first = f;
                else if (at_second < 0)
                    at_second = f;
                before = s.restarts;
                CHECK(s.step == 0, "a restart: the first step plays");
            }
        }
        if (on)
            CHECK(s.restarts == 2 && at_first == 30000 / FRAMES * FRAMES && at_second == 52000 / FRAMES * FRAMES,
                  "Retrigger: two picks, two restarts, in their blocks (%u at %d and %d)", (unsigned)s.restarts,
                  at_first, at_second);
        else
            CHECK(s.restarts == 0, "Retrigger off: no restart (%u)", (unsigned)s.restarts);
    }
    /* a strum is one restart: three strings 50 ms apart, each louder than what rings; a pick 300 ms on is another */
    defaults();
    knob[PTR_RETRIGGER] = 2.0f;
    start();
    for (int f = 0; f < 44100; f += FRAMES) {
        for (int i = 0; i < FRAMES; i++)
            io[2 * i] = io[2 * i + 1] = pick(f + i, 8000, 110.0f, 0.1f, 1500.0f) + pick(f + i, 8000 + 2205, 165.0f, 0.3f, 1500.0f) +
                                        pick(f + i, 8000 + 4410, 220.0f, 0.9f, 1500.0f) +
                                        (f + i >= 8000 + 17640 ? 3.0f * pick(f + i, 8000 + 17640, 330.0f, 0.9f, 1500.0f) : 0.0f);
        block(io, FRAMES, 1);
        pattern_tremolo_block.status(&st, &s, sizeof s);
        if (f < 8000 + 17640 - FRAMES)
            CHECK(s.restarts <= 1, "a strum: one restart (%u at frame %d)", (unsigned)s.restarts, f);
    }
    CHECK(s.restarts == 2, "the strum, then a pick 400 ms after its start: two restarts (%u)", (unsigned)s.restarts);

    /* a low note that rings and beats is no pick; one played quietly under the floor neither */
    defaults();
    knob[PTR_RETRIGGER] = 2.0f;
    start();
    for (int f = 0; f < 4 * 44100; f += FRAMES) {
        for (int i = 0; i < FRAMES; i++) {
            const float t = (float)(f + i) / RATE;
            io[2 * i] = io[2 * i + 1] = 0.2f * expf(-t * 0.6f) * (sinf(6.2831853f * 82.4f * t) + 0.7f * sinf(6.2831853f * 85.0f * t)) +
                                        pick(f + i, 100000, 440.0f, 0.004f, 200.0f);
        }
        block(io, FRAMES, 1);
    }
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.restarts == 1, "a low note beating for four seconds: its own pick only (%u)", (unsigned)s.restarts);

    /* Accent. Picks half a second apart, each ringing into the next (11 dB down by then): eight of one strength are
       one restart, the first; the ninth, three times as hard, is the second; four more like the first eight none;
       then two seconds of silence, and one like them is the third. */
    {
        static const float hz[4] = { 196.0f, 247.0f, 294.0f, 220.0f };
        for (int mode = 1; mode <= 2; mode++) {
            defaults();
            knob[PTR_RETRIGGER] = (float)mode;
            start();
            uint32_t before = 0, at[3] = { 0, 0, 0 };
            for (int f = 0; f < 10 * 44100; f += FRAMES) {
                for (int i = 0; i < FRAMES; i++) {
                    float v = 0.0f;
                    for (int n = 0; n < 14; n++) {
                        const int when = 4410 + n * 22050 + (n == 13 ? 2 * 44100 : 0);
                        if (f + i >= when)
                            v += pick(f + i, when, hz[n & 3], n == 8 ? 0.6f : 0.2f, 400.0f);
                    }
                    io[2 * i] = io[2 * i + 1] = v;
                }
                block(io, FRAMES, 1);
                pattern_tremolo_block.status(&st, &s, sizeof s);
                if (s.restarts != before) {
                    if (before < 3)
                        at[before] = (uint32_t)f;
                    before = s.restarts;
                }
            }
            if (mode == 1)
                CHECK(s.restarts == 3 && at[0] == 4410 / FRAMES * FRAMES && at[1] == (4410 + 8 * 22050) / FRAMES * FRAMES &&
                      at[2] / FRAMES - (4410 + 13 * 22050 + 2 * 44100) / FRAMES <= 1,     /* (a sine: it starts at 0) */
                      "Accent: the first pick, the hard one, the one after the silence (%u at %u, %u, %u)",
                      (unsigned)s.restarts, (unsigned)at[0], (unsigned)at[1], (unsigned)at[2]);
            else
                CHECK(s.restarts == 14, "All, the same playing: each of the 14 picks (%u)", (unsigned)s.restarts);
        }
    }
    /* Accent: sixteen picks half a second apart, every fourth 8 dB over the others: each of those restarts it */
    defaults();
    knob[PTR_RETRIGGER] = 1.0f;
    start();
    for (int f = 0; f < 9 * 44100; f += FRAMES) {
        for (int i = 0; i < FRAMES; i++) {
            float v = 0.0f;
            for (int n = 0; n < 16; n++)
                if (f + i >= 4410 + n * 22050)
                    v += pick(f + i, 4410 + n * 22050, n & 1 ? 247.0f : 196.0f, n & 3 ? 0.2f : 0.5f, 400.0f);
            io[2 * i] = io[2 * i + 1] = v;
        }
        block(io, FRAMES, 1);
    }
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.restarts == 4, "Accent: one pick in four 8 dB over the others, four restarts (%u)", (unsigned)s.restarts);

    /* Accent, the strum: its strings are one pick, and what they come to together is what the next one has to
       pass: a strum like the one before, a second later and over what still rings of it, is no restart */
    defaults();
    knob[PTR_RETRIGGER] = 1.0f;
    start();
    for (int f = 0; f < 2 * 44100; f += FRAMES) {
        for (int i = 0; i < FRAMES; i++) {
            float v = 0.0f;
            for (int n = 0; n < 2; n++) {
                const int when = 8000 + n * 44100;
                if (f + i >= when)
                    v += pick(f + i, when, 110.0f, 0.1f, 600.0f) + pick(f + i, when + 2205, 165.0f, 0.3f, 600.0f) +
                         pick(f + i, when + 4410, 220.0f, 0.9f, 600.0f);
            }
            io[2 * i] = io[2 * i + 1] = v;
        }
        block(io, FRAMES, 1);
    }
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.restarts == 1, "Accent: two strums alike a second apart, one restart (%u)", (unsigned)s.restarts);

    /* the restart does not click: no jump between two frames larger than the cut's */
    defaults();
    knob[PTR_RETRIGGER] = 2.0f;
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_RATE] = 2.0f;
    for (int i = 0; i < PTR_MAX_STEPS; i++)
        knob[PTR_STEP1 + i] = i ? 0.0f : 100.0f;
    start();
    float jump = 0.0f, last = 0.0f;
    for (int f = 0; f < 44100; f += FRAMES) {
        for (int i = 0; i < FRAMES; i++) {
            io[2 * i] = 0.004f;                 /* the left: steady and too quiet to be a pick, to see the gain */
            io[2 * i + 1] = pick(f + i, 30000, 196.0f, 0.3f, 300.0f);
        }
        block(io, FRAMES, 1);
        for (int i = 0; i < FRAMES; i++) {
            const float g = io[2 * i] / 0.004f;
            if (f + i > FRAMES && fabsf(g - last) > jump)
                jump = fabsf(g - last);
            last = g;
        }
    }
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.restarts == 1 && fabsf(last - 1.0f) < 1e-6f && jump < 1.5f / 64.0f + 1e-4f,
          "a restart from a silent step: the gain comes back in 64 frames (largest jump %.4f)", (double)jump);

    /* a knob that moves the step that plays: the same cut */
    defaults();
    knob[PTR_RATE] = 0.5f;
    start();
    gains(l, 0, 4096, FRAMES);
    knob[PTR_STEP1] = 0.0f;
    gains(l, 0, 128, FRAMES);
    CHECK(l[0] < 1.0f && l[0] > 0.99f && l[70] == 0.0f, "the step that plays set to 0: there in 64 frames (%.4f, %.4f)",
          (double)l[0], (double)l[70]);

    /* fewer steps than where it is */
    defaults();
    knob[PTR_RATE] = 40.0f;
    knob[PTR_STEPS] = 16.0f;
    start();
    gains(l, 0, 12 * 1103, FRAMES);
    knob[PTR_STEPS] = 3.0f;
    gains(l, 0, 64, FRAMES);
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.step < 3 && s.steps == 3, "Steps 16 -> 3 in step 12: step %d plays", s.step + 1);

    /* the Output; bypassed and back in a block */
    defaults();
    knob[PTR_DEPTH] = 0.0f;
    knob[PTR_OUTPUT] = 6.0f;
    start();
    gains(l, 0, 2 * FRAMES, FRAMES);
    CHECK(fabsf(l[2 * FRAMES - 1] - 1.9953f) < 1e-3f, "Output +6 dB: %.4f", (double)l[2 * FRAMES - 1]);
    for (int i = 0; i < 2 * FRAMES; i++)
        io[i] = 1.0f;
    block(io, FRAMES, 0);
    CHECK(io[0] < 1.9953f && io[0] > 1.9f && fabsf(io[2 * FRAMES - 1] - 1.0f) < 1e-5f, "bypassed: the dry signal after one block");
    for (int i = 0; i < 2 * FRAMES; i++)
        io[i] = 1.0f;
    block(io, FRAMES, 0);
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(io[5] == 1.0f && s.running == 0 && s.step == 0, "then untouched, the pattern at its first step");

    /* knobs that are no numbers, or far out */
    defaults();
    for (int i = 0; i < PTR_PARAMS; i++)
        knob[i] = i % 3 == 0 ? NAN : i % 3 == 1 ? 1e9f : -1e9f;
    start();
    int finite = 1;
    for (int b = 0; b < 200; b++) {
        for (int i = 0; i < 2 * FRAMES; i++)
            io[i] = noise();
        block(io, FRAMES, 1);
        for (int i = 0; i < 2 * FRAMES; i++)
            finite = finite && isfinite(io[i]) && fabsf(io[i]) < 8.0f;
    }
    CHECK(finite, "knobs that are no numbers: the output stays a signal");
}
