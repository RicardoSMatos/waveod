/*
 * Pattern Tremolo (blocks/pattern_tremolo.c) and what its editor draws of it (blocks/pattern_tremolo.h):
 *   - nothing to turn down (Depth 0, every step on Hold at 100 %) and bypassed: the signal passes to the bit;
 *   - a Hold step gives its level, at the Depth; a step starts on its frame whatever the block's size;
 *   - a step of N pulses gives N of them, in a long slot and in a short one of a swung pattern, each up for Duty of
 *     its length, at the step's level and down at the floor;
 *   - the header's sum (the editor's line) is what the block does: steps, patterns, Swing, Smooth, Duty and the
 *     Order together, each side with Ping Pong;
 *   - the pattern is as long as its slots whatever the Swing: Loop, there and back (Bounce), one and two steps
 *     too; Random stays in the steps played and is the same run each time the block starts;
 *   - Sync: a step is the beat's division;
 *   - Ping Pong: a Hold step turns down one side, a pulse too, in turn;
 *   - Retrigger, All: a pick sends the pattern to its first step and pulse, once, and so does a strum; a note that
 *     rings does not; off, nothing does. Accent: even picking is one restart (the first pick), a pick three times
 *     as hard is another, and so is the first after two seconds of silence; one pick in four 8 dB over the others
 *     is one each time; a strum is one;
 *   - the status says the step and the pulse that play; the Output; knobs that are no numbers do no harm.
 */
#define WVFX_ABI 2                              /* 27 parameters */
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

/* every step on Hold, at these levels */
static void hold(const float *level)
{
    for (int i = 0; i < PTR_MAX_STEPS; i++) {
        knob[PTR_PATTERN1 + i] = 0.0f;
        knob[PTR_LEVEL1 + i] = level[i];
    }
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

/* The block against the header's sum for the knobs as they are (Loop or Bounce): the second time around the
   pattern, one side. The block's fade starts on the frame after an edge, so the sum is taken a frame or two around
   each. Returns the largest miss. */
static float against(int side)
{
    static float l[400000], r[400000];
    const int steps = ptr_steps(knob[PTR_STEPS]), slots = ptr_slots(steps, ptr_option(knob[PTR_ORDER], PTR_ORDERS));
    const int pp = knob[PTR_PINGPONG] >= 0.5f;
    const float frames = step_frames(), swing = ptr_swing(knob[PTR_SWING]), duty = ptr_duty(knob[PTR_DUTY]);
    const float depth = knob[PTR_DEPTH] * 0.01f, floor = 1.0f - depth;
    float top[PTR_MAX_STEPS], len[2 * PTR_MAX_STEPS], fade[2 * PTR_MAX_STEPS];
    int pulses[PTR_MAX_STEPS];
    for (int i = 0; i < steps; i++) {
        top[i] = ptr_gain(knob[PTR_LEVEL1 + i], depth);
        pulses[i] = ptr_pulses(knob[PTR_PATTERN1 + i]);
    }
    for (int k = 0; k < slots; k++) {
        const int i = ptr_slot_step(k, steps);
        len[k] = ptr_start(k + 1, slots, swing) - ptr_start(k, slots, swing);
        fade[k] = ptr_fade(knob[PTR_SMOOTH], ptr_stretch(pulses[i], duty, len[k], slots, swing, 1.0f / frames),
                           PTR_DECLICK / frames) / len[k];
    }
    const int n = (int)(2.0f * (float)slots * frames);
    if (n > 400000)
        return 99.0f;
    start();
    gains(l, r, n, FRAMES);
    const float *y = side ? r : l;
    float worst = 0.0f;
    for (int j = (int)((float)slots * frames) + 4; j < n - 4; j++) {
        float lo = 2.0f, hi = -1.0f;
        for (int d = -1; d <= 3; d++) {
            const float t = fmodf(((float)(j + d)) / frames, (float)slots);
            const int k = ptr_step_at(t, slots, swing), i = ptr_slot_step(k, steps);
            const int b = ptr_slot_step(k ? k - 1 : slots - 1, steps);
            const float g = ptr_step_gain(top[i], floor, i, pulses[i], duty, fade[k],
                                          ptr_step_end(top[b], floor, b, pulses[b], side, pp),
                                          (t - ptr_start(k, slots, swing)) / len[k], side, pp);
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
    static const float FULL[PTR_MAX_STEPS] = { 100.0f, 100.0f, 100.0f, 100.0f, 100.0f, 100.0f, 100.0f, 100.0f };
    static const float NONE[PTR_MAX_STEPS] = { 0.0f };
    static const float LEVELS[PTR_MAX_STEPS] = { 100.0f, 0.0f, 60.0f, 30.0f, 100.0f, 45.0f, 80.0f, 10.0f };
    float io[2 * FRAMES], in[2 * FRAMES];
    static float l[120000], r[120000], l2[120000];
    struct pattern_tremolo_status s;

    CHECK(pattern_tremolo_block.abi == 2 && pattern_tremolo_block.nparams == PTR_PARAMS && PTR_PARAMS == 27,
          "27 parameters: ABI 2 (%d, %d)", (int)pattern_tremolo_block.abi, (int)pattern_tremolo_block.nparams);
    CHECK((params[PTR_RATE].sync & 0xf0) == 0x10 && (params[PTR_RATE].sync & 0x0f) == PTR_SYNC &&
          (params[PTR_SYNC].sync & 0xf0) == 0x20, "the Rate's switch is Sync");
    for (int i = 0; i < PTR_PARAMS; i++)
        CHECK(params[i].knob == i, "parameter %d is knob word %d", i, i);
    CHECK(sizeof s == 12 && params[PTR_PATTERN1].max == PTR_PATTERNS - 1 && params[PTR_ORDER].max == PTR_ORDERS - 1,
          "the status is 12 bytes; 9 patterns, 3 orders");

    /* nothing to turn down: to the bit, the two channels different */
    for (int kind = 0; kind < 3; kind++) {
        defaults();
        if (kind == 0)
            knob[PTR_DEPTH] = 0.0f;             /* (its pulses stay: they go nowhere) */
        else if (kind == 1)
            hold(FULL);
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
        CHECK(same, "%s: untouched", kind == 0 ? "Depth 0" : kind == 1 ? "every step on Hold at 100 %" : "bypassed");
    }

    /* a Hold step its level, at the Depth; the same whatever the block's size */
    defaults();
    hold(LEVELS);
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_RATE] = 10.0f;                     /* 4410 frames a step */
    start();
    gains(l, 0, 8 * 4410, FRAMES);
    for (int i = 0; i < 8; i++)
        CHECK(fabsf(l[i * 4410 + 2205] - 0.01f * LEVELS[i]) < 1e-6f, "step %d: %.4f in its middle", i + 1,
              (double)l[i * 4410 + 2205]);
    CHECK(l[4410 - 2] == 1.0f && l[4410 + 70] == 0.0f, "step 2 starts on its frame, a cut of 64 frames (%.3f, %.3f)",
          (double)l[4410 - 2], (double)l[4410 + 70]);
    knob[PTR_DEPTH] = 50.0f;
    start();
    gains(l, 0, 3 * 4410, FRAMES);
    CHECK(fabsf(l[4410 + 2205] - 0.5f) < 1e-6f && fabsf(l[2 * 4410 + 2205] - 0.8f) < 1e-6f,
          "Depth 50 %%: a step at 0 is half, one at 60 is 0.8 (%.4f, %.4f)", (double)l[4410 + 2205],
          (double)l[2 * 4410 + 2205]);
    /* ... and its pulses: up at that level, down at the floor */
    knob[PTR_PATTERN1 + 2] = 2.0f;              /* 2x: 1102 frames up, 1103 down, twice */
    start();
    gains(l, 0, 3 * 4410, FRAMES);
    CHECK(fabsf(l[2 * 4410 + 551] - 0.8f) < 1e-6f && fabsf(l[2 * 4410 + 1654] - 0.5f) < 1e-6f &&
          fabsf(l[2 * 4410 + 2756] - 0.8f) < 1e-6f && fabsf(l[2 * 4410 + 3859] - 0.5f) < 1e-6f,
          "a step of 2x at 60, Depth 50 %%: 0.8 and 0.5, twice (%.3f %.3f %.3f %.3f)", (double)l[2 * 4410 + 551],
          (double)l[2 * 4410 + 1654], (double)l[2 * 4410 + 2756], (double)l[2 * 4410 + 3859]);
    /* the pattern it starts with, swung and rounded: the block's size does not show */
    defaults();
    knob[PTR_RATE] = 10.0f;
    knob[PTR_SWING] = 67.0f;
    knob[PTR_SMOOTH] = 40.0f;
    knob[PTR_PINGPONG] = 1.0f;
    start();
    gains(l, r, 16 * 4410, FRAMES);
    start();
    gains(l2, 0, 16 * 4410, 17);
    CHECK(!memcmp(l, l2, 16 * 4410 * sizeof(float)), "blocks of 17 frames give what blocks of 64 do");

    /* N pulses are N: two steps of them, the second time around (the first slot long, the second short with Swing),
       counted as the gain comes up through a half; and each is up for Duty of its length */
    static const float SWING[] = { 0.0f, 67.0f, 100.0f }, DUTY[] = { 10.0f, 50.0f, 90.0f };
    for (int pat = 1; pat < PTR_PATTERNS; pat++)
        for (int b = 0; b < 3; b++)
            for (int c = 0; c < 3; c++) {
                defaults();
                hold(FULL);
                knob[PTR_STEPS] = 2.0f;
                knob[PTR_PATTERN1] = knob[PTR_PATTERN1 + 1] = (float)pat;
                knob[PTR_SMOOTH] = 0.0f;
                knob[PTR_RATE] = 2.0f;          /* 22050 frames a step */
                knob[PTR_SWING] = SWING[b];
                knob[PTR_DUTY] = DUTY[c];
                start();
                gains(l, 0, 4 * 22050, FRAMES);
                const int edge[3] = { 2 * 22050, 2 * 22050 + (int)((1.0f + ptr_swing(SWING[b])) * 22050.0f), 4 * 22050 };
                int ups[2] = { 0, 0 }, on[2] = { 0, 0 };
                for (int k = 0; k < 2; k++)
                    for (int j = edge[k]; j < edge[k + 1]; j++) {
                        ups[k] += l[j - 1] < 0.5f && l[j] >= 0.5f;
                        on[k] += l[j] >= 0.5f;
                    }
                const float d0 = (float)on[0] / (float)(edge[1] - edge[0]), d1 = (float)on[1] / (float)(edge[2] - edge[1]);
                CHECK(ups[0] == PTR_PULSES[pat] && ups[1] == PTR_PULSES[pat] && fabsf(d0 - 0.01f * DUTY[c]) < 0.01f &&
                      fabsf(d1 - 0.01f * DUTY[c]) < 0.01f,
                      "%dx, Swing %.0f, Duty %.0f: %d and %d pulses, up for %.3f and %.3f of the time", PTR_PULSES[pat],
                      (double)SWING[b], (double)DUTY[c], ups[0], ups[1], (double)d0, (double)d1);
            }

    /* the header's sum is the block's */
    static const int STEPS[] = { 1, 2, 3, 5, 8 };
    static const float SMOOTH[] = { 0.0f, 40.0f, 100.0f };
    static const float MIXED[PTR_MAX_STEPS] = { 0.0f, 8.0f, 3.0f, 0.0f, 1.0f, 7.0f, 5.0f, 0.0f };  /* Hold 16x 3x Hold 1x 12x 6x Hold */
    for (int a = 0; a < 5; a++)
        for (int b = 0; b < 3; b++)
            for (int c = 0; c < 3; c++)
                for (int v = 0; v < 8; v++) {   /* Ping Pong and its side, the Order, the patterns, the Duty */
                    const int pp = v & 1, bounce = (v >> 1) & 1, mixed = v >> 2;
                    defaults();
                    knob[PTR_STEPS] = (float)STEPS[a];
                    knob[PTR_SWING] = SWING[b];
                    knob[PTR_SMOOTH] = SMOOTH[c];
                    knob[PTR_DEPTH] = 90.0f;
                    knob[PTR_RATE] = 10.0f;
                    knob[PTR_PINGPONG] = (float)pp;
                    knob[PTR_ORDER] = bounce ? PTR_BOUNCE : PTR_LOOP;
                    knob[PTR_DUTY] = DUTY[(a + b + c + v) % 3];
                    if (mixed)
                        for (int i = 0; i < PTR_MAX_STEPS; i++) {
                            knob[PTR_PATTERN1 + i] = MIXED[i];
                            knob[PTR_LEVEL1 + i] = LEVELS[(i + 3) & 7];
                        }
                    const float miss = against(pp);
                    CHECK(miss < 2e-4f, "%d steps, Swing %.0f, Smooth %.0f, Duty %.0f, Ping Pong %d, %s, %s: the sum misses the block by %.5f",
                          STEPS[a], (double)SWING[b], (double)SMOOTH[c], (double)knob[PTR_DUTY], pp, bounce ? "Bounce" : "Loop",
                          mixed ? "mixed" : "as it starts", (double)miss);
                }

    /* the pattern is as long as its slots, swung or not: the status's step, 20 times around, Loop and Bounce */
    for (int a = 0; a < 5; a++)
        for (int order = PTR_LOOP; order <= PTR_BOUNCE; order++) {
            defaults();
            knob[PTR_STEPS] = (float)STEPS[a];
            knob[PTR_ORDER] = (float)order;
            knob[PTR_SWING] = 100.0f;
            knob[PTR_RATE] = 10.0f;
            start();
            const int slots = ptr_slots(STEPS[a], order);
            const float frames = step_frames();
            int wrong = 0, total = 0, most = 0;
            for (int f = 0; f < (int)(20.0f * (float)slots * frames); f += FRAMES, total++) {
                for (int i = 0; i < 2 * FRAMES; i++)
                    io[i] = 0.5f;
                block(io, FRAMES, 1);
                pattern_tremolo_block.status(&st, &s, sizeof s);
                const float t = fmodf((float)(f + FRAMES) / frames, (float)slots);
                const float edge = t - floorf(t);   /* (near an edge, or the late start: either step) */
                if (s.step != ptr_slot_step(ptr_step_at(t, slots, 0.5f), STEPS[a]) && edge > 0.03f &&
                    fabsf(edge - 0.5f) > 0.03f && edge < 0.97f)
                    wrong++;
                most = s.step > most ? s.step : most;
            }
            CHECK(!wrong && most == STEPS[a] - 1 && s.steps == STEPS[a] && s.running == 1 && s.version == PATTERN_TREMOLO_STATUS,
                  "%d steps swung, %s: the step the status says is the sum's (%d of %d wrong)", STEPS[a],
                  order ? "there and back" : "in a loop", wrong, total);
        }
    CHECK(ptr_slots(4, PTR_BOUNCE) == 6 && ptr_slot_step(3, 4) == 3 && ptr_slot_step(4, 4) == 2 && ptr_slot_step(5, 4) == 1 &&
          ptr_slots(2, PTR_BOUNCE) == 2 && ptr_slots(1, PTR_BOUNCE) == 1, "four steps there and back: 1 2 3 4 3 2");
    CHECK(pattern_tremolo_block.flags & WVFX_STATUS, "the block says it has a status");
    CHECK(pattern_tremolo_block.status(&st, &s, 2) == 2, "as much of the status as there is room for");

    /* Random: any of the steps played, more than a few of them, and the same run each time the block starts */
    for (int steps = 3; steps <= 8; steps += 5) {
        defaults();
        hold(LEVELS);
        knob[PTR_STEPS] = (float)steps;
        knob[PTR_ORDER] = PTR_RANDOM;
        knob[PTR_RATE] = 10.0f;
        start();
        unsigned seen = 0;
        int out = 0;
        for (int f = 0; f < 25 * 4410; f += FRAMES) {
            gains(l + f, 0, FRAMES, FRAMES);
            pattern_tremolo_block.status(&st, &s, sizeof s);
            out += s.step >= steps;
            seen |= 1u << s.step;
        }
        int kinds = 0;
        for (int i = 0; i < 8; i++)
            kinds += (seen >> i) & 1;
        start();
        gains(l2, 0, 25 * 4410 / FRAMES * FRAMES, FRAMES);
        CHECK(!out && kinds >= 3 && !memcmp(l, l2, 25 * 4410 / FRAMES * FRAMES * sizeof(float)),
              "Random, %d steps: %d of them in 25 slots, none outside, the same run again", steps, kinds);
    }

    /* the status: the pulse that plays */
    defaults();
    hold(FULL);
    knob[PTR_STEPS] = 1.0f;
    knob[PTR_PATTERN1] = 4.0f;                  /* 4x */
    knob[PTR_RATE] = 1.0f;                      /* 11025 frames a pulse */
    start();
    for (int p = 0; p < 4; p++) {
        gains(l, 0, p ? 11008 : 5504, FRAMES);
        pattern_tremolo_block.status(&st, &s, sizeof s);
        CHECK(s.pulse == p && s.pulses == 4 && s.step == 0, "4x: pulse %d of %d plays", s.pulse + 1, s.pulses);
    }
    knob[PTR_PATTERN1] = 0.0f;
    gains(l, 0, FRAMES, FRAMES);
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.pulse == 0 && s.pulses == 0, "turned to Hold: no pulses");

    /* Swing: the second step starts late */
    defaults();
    hold(LEVELS);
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
    hold(LEVELS);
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
    CHECK(s.step == 5 || s.step == 6, "at 75 BPM steps of 17640 frames: step %d after three more", s.step + 1);
    beat = 500;

    /* Ping Pong: a Hold step by its number */
    defaults();
    hold(NONE);
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_RATE] = 10.0f;
    knob[PTR_PINGPONG] = 1.0f;
    start();
    gains(l, r, 4 * 4410, FRAMES);
    CHECK(l[2205] == 0.0f && r[2205] == 1.0f && l[4410 + 2205] == 1.0f && r[4410 + 2205] == 0.0f &&
          l[2 * 4410 + 2205] == 0.0f && r[2 * 4410 + 2205] == 1.0f, "Ping Pong: a step turns down one side, in turn");
    /* ... a pulse by its number in its step: one step of 4x at 50 % */
    defaults();
    knob[PTR_STEPS] = 1.0f;
    knob[PTR_LEVEL1] = 50.0f;
    knob[PTR_PATTERN1] = 4.0f;
    knob[PTR_SMOOTH] = 0.0f;
    knob[PTR_RATE] = 1.0f;                      /* 11025 frames a pulse: up for 5512 */
    knob[PTR_PINGPONG] = 1.0f;
    start();
    gains(l, r, 44100, FRAMES);
    for (int p = 0; p < 4; p++) {
        const float *own = p & 1 ? r : l, *other = p & 1 ? l : r;
        CHECK(fabsf(own[p * 11025 + 2756] - 0.5f) < 1e-6f && own[p * 11025 + 8268] == 0.0f &&
              other[p * 11025 + 2756] == 1.0f && other[p * 11025 + 8268] == 1.0f,
              "Ping Pong, pulse %d: the %s at 0.5 then 0, the other side passes", p + 1, p & 1 ? "right" : "left");
    }

    /* Retrigger: All */
    CHECK(params[PTR_RETRIGGER].max == 2.0f, "Retrigger: Off, Accent, All");
    for (int on = 0; on < 3; on++) {
        defaults();
        knob[PTR_RETRIGGER] = on ? 2.0f : 0.0f;
        knob[PTR_ORDER] = on == 2 ? PTR_RANDOM : PTR_LOOP;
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
                CHECK(s.step == 0 && s.pulse == 0, "a restart: the first step plays, its first pulse%s",
                      on == 2 ? " (Random)" : "");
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

    /* the restart does not click: no jump between two frames larger than the cut's. From a silent Hold step, and
       from the down part of a pulse */
    for (int pulses = 0; pulses < 2; pulses++) {
        defaults();
        hold(NONE);
        knob[PTR_LEVEL1] = 100.0f;
        knob[PTR_PATTERN1] = pulses ? 1.0f : 0.0f;  /* 1x: down from 11025, the pick comes at 16000 */
        knob[PTR_STEPS] = pulses ? 1.0f : 8.0f;
        knob[PTR_RETRIGGER] = 2.0f;
        knob[PTR_SMOOTH] = 0.0f;
        knob[PTR_RATE] = 2.0f;
        start();
        float jump = 0.0f, last = 0.0f, low = 1.0f;
        const int when = pulses ? 16000 : 30000;
        for (int f = 0; f < when + 4096; f += FRAMES) {
            for (int i = 0; i < FRAMES; i++) {
                io[2 * i] = 0.004f;             /* the left: steady and too quiet to be a pick, to see the gain */
                io[2 * i + 1] = pick(f + i, when, 196.0f, 0.3f, 300.0f);
            }
            block(io, FRAMES, 1);
            for (int i = 0; i < FRAMES; i++) {
                const float g = io[2 * i] / 0.004f;
                if (f + i > FRAMES && fabsf(g - last) > jump)
                    jump = fabsf(g - last);
                last = g;
                low = g < low ? g : low;
            }
        }
        pattern_tremolo_block.status(&st, &s, sizeof s);
        CHECK(s.restarts == 1 && low == 0.0f && fabsf(last - 1.0f) < 1e-6f && jump < 1.5f / 64.0f + 1e-4f,
              "a restart from %s: the gain comes back in 64 frames (largest jump %.4f)",
              pulses ? "the down part of a pulse" : "a silent step", (double)jump);
    }

    /* a knob that moves the gain that plays: the same cut */
    defaults();
    knob[PTR_RATE] = 0.5f;                      /* step 1, 2x: up for 22050 frames */
    start();
    gains(l, 0, 4096, FRAMES);
    knob[PTR_LEVEL1] = 0.0f;
    gains(l, 0, 128, FRAMES);
    CHECK(l[0] < 1.0f && l[0] > 0.99f && l[70] == 0.0f, "the step that plays set to 0: there in 64 frames (%.4f, %.4f)",
          (double)l[0], (double)l[70]);

    /* fewer steps than where it is, and fewer slots */
    defaults();
    knob[PTR_RATE] = 10.0f;
    start();
    gains(l, 0, 6 * 4410 + 2048, FRAMES);
    knob[PTR_STEPS] = 3.0f;
    gains(l, 0, 64, FRAMES);
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(s.step < 3 && s.steps == 3, "Steps 8 -> 3 in step 7: step %d plays", s.step + 1);
    defaults();
    knob[PTR_RATE] = 10.0f;
    knob[PTR_STEPS] = 5.0f;
    knob[PTR_ORDER] = PTR_BOUNCE;               /* 1 2 3 4 5 4 3 2 */
    start();
    gains(l, 0, 6 * 4410 + 2048, FRAMES);
    pattern_tremolo_block.status(&st, &s, sizeof s);
    const int back = s.step;
    knob[PTR_ORDER] = PTR_LOOP;
    gains(l, 0, 64, FRAMES);
    pattern_tremolo_block.status(&st, &s, sizeof s);
    CHECK(back == 2 && s.step < 5, "Bounce -> Loop on the way back (step %d): step %d plays", back + 1, s.step + 1);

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
    CHECK(io[5] == 1.0f && s.running == 0 && s.step == 0 && s.pulse == 0, "then untouched, the pattern at its first step");

    /* knobs that are no numbers, or far out */
    for (int shift = 0; shift < 3; shift++) {
        defaults();
        for (int i = 0; i < PTR_PARAMS; i++)
            knob[i] = (i + shift) % 3 == 0 ? NAN : (i + shift) % 3 == 1 ? 1e9f : -1e9f;
        start();
        int finite = 1;
        for (int b = 0; b < 200; b++) {
            for (int i = 0; i < 2 * FRAMES; i++)
                io[i] = noise();
            block(io, FRAMES, 1);
            for (int i = 0; i < 2 * FRAMES; i++)
                finite = finite && isfinite(io[i]) && fabsf(io[i]) < 8.0f;
        }
        pattern_tremolo_block.status(&st, &s, sizeof s);
        CHECK(finite && s.step < PTR_MAX_STEPS && s.pulse < 16, "knobs that are no numbers (%d): the output stays a signal", shift);
    }
}
