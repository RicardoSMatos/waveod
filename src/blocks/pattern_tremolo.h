/*
 * Pattern Tremolo (blocks/pattern_tremolo.c): what the block shares with its editor
 * (ui/editors/pattern_tremolo_editor.c). The order of its parameters, the sums of its pattern as both compute them,
 * and the block's status (sdk/wvfx.h, WVFX_STATUS): the step that plays.
 *
 * The pattern is 1 to 16 steps, each a level of 0..100 %, played in a loop. Time is counted in steps: t runs from
 * 0 to the number of steps and starts again.
 *
 *   a step's gain   1 - Depth (1 - level): at Depth 100 % a step at 0 is silence, at Depth 0 nothing moves
 *   Swing           the steps on the off-beat (the 2nd, 4th...) start late, by up to half a step at 100 % (2/3 of
 *                   the way, 67 %, is the triplet feel). The step before lasts that much longer, so the pattern
 *                   stays as long as it was: steps x a step's time
 *   Smooth          a step's gain is reached from the one before over a fade (ptr_shape) that starts with the
 *                   step: PTR_DECLICK frames at 0 % (a cut that does not click), the shortest step at 100 %
 *   Ping Pong       a step turns down one side only: the 1st, 3rd... the left, the 2nd, 4th... the right
 *
 * Depends on nothing.
 */
#pragma once

#include <stdint.h>

/* the block's parameters, in its descriptor's order (rows of three on the edit screen) */
enum {
    PTR_RATE, PTR_SYNC, PTR_SWING, PTR_DEPTH, PTR_SMOOTH, PTR_OUTPUT, PTR_STEPS, PTR_PINGPONG, PTR_RETRIGGER,
    PTR_STEP1,
    PTR_PARAMS = PTR_STEP1 + 16,
};

#define PTR_MAX_STEPS 16
#define PTR_RATE_MIN  0.5f                      /* steps a second */
#define PTR_RATE_MAX  40.0f
#define PTR_DIVISIONS 11                        /* Sync on: the Rate is one of these, a step's length */
#define PTR_SWING_MAX 0.5f                      /* of a step, at Swing 100 % */
#define PTR_DECLICK   64.0f                     /* frames (1.5 ms): the shortest fade between two gains */

#define PTR_INLINE static inline __attribute__((always_inline))

/* a step in beats, by the Rate's division (the firmware's list: 1/1 1/2 1/2D 1/2T 1/4 1/4D 1/4T 1/8 1/8D 1/8T 1/16) */
static const float PTR_BEATS[PTR_DIVISIONS] = {
    4.0f, 2.0f, 3.0f, 4.0f / 3.0f, 1.0f, 1.5f, 2.0f / 3.0f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f,
};

PTR_INLINE float ptr_clamp(float x, float lo, float hi)
{
    return !(x >= lo) ? lo : x > hi ? hi : x;   /* (not a number: lo) */
}

/* a knob that counts, 0..n-1 */
PTR_INLINE int ptr_option(float v, int n)
{
    return (int)(ptr_clamp(v, 0.0f, (float)(n - 1)) + 0.5f);
}

/* the steps played, 1..16 */
PTR_INLINE int ptr_steps(float knob)
{
    return 1 + ptr_option(knob - 1.0f, PTR_MAX_STEPS);
}

/* a step's time in seconds: 1 / Rate, or with Sync on a division of the beat */
PTR_INLINE float ptr_step_seconds(float rate, int sync, uint32_t beat_ms)
{
    if (!sync)
        return 1.0f / ptr_clamp(rate, PTR_RATE_MIN, PTR_RATE_MAX);
    const float s = 0.001f * (float)(beat_ms & 0xffffu) * PTR_BEATS[ptr_option(rate, PTR_DIVISIONS)];
    return s > 0.001f ? s : 0.001f;
}

/* how late the off-beat steps start, in steps, for the Swing knob (%) */
PTR_INLINE float ptr_swing(float knob)
{
    return ptr_clamp(knob, 0.0f, 100.0f) * (0.01f * PTR_SWING_MAX);
}

/* a step's gain, for its level (%) and the Depth (0..1) */
PTR_INLINE float ptr_gain(float level, float depth)
{
    const float l = ptr_clamp(level, 0.0f, 100.0f);
    return l >= 100.0f ? 1.0f : 1.0f - depth * (1.0f - 0.01f * l);     /* (a step at 100 % is 1 to the bit) */
}

/* where step i starts, in steps (i = steps: where the pattern ends) */
PTR_INLINE float ptr_start(int i, int steps, float swing)
{
    return (float)i + ((i & 1) && i < steps ? swing : 0.0f);
}

/* the step that plays at t */
PTR_INLINE int ptr_step_at(float t, int steps, float swing)
{
    int k = (int)t;
    if (k >= steps)
        k = steps - 1;
    return (k & 1) && t - (float)k < swing ? k - 1 : k;
}

/* the fade between two steps, in steps: `declick` is PTR_DECLICK frames in steps */
PTR_INLINE float ptr_fade(float smooth, int steps, float swing, float declick)
{
    const float least = steps >= 2 ? 1.0f - swing : 1.0f;       /* the shortest step */
    const float f = ptr_clamp(smooth, 0.0f, 100.0f) * 0.01f * least;
    return f < declick ? (declick < least ? declick : least) : f;
}

/* the fade's shape, 0..1 over u = 0..1: no corner at either end */
PTR_INLINE float ptr_shape(float u)
{
    return u * u * (3.0f - 2.0f * u);
}

/* what one side (0 left, 1 right) makes of a step's gain */
PTR_INLINE float ptr_side(float gain, int step, int side, int pingpong)
{
    return pingpong && (step & 1) != side ? 1.0f : gain;
}

/* The gain at t (0..steps) of a pattern that has played around at least once: gain[] the steps' own (ptr_gain, or
   one side's), fade from ptr_fade. */
PTR_INLINE float ptr_gain_at(const float *gain, int steps, float swing, float fade, float t)
{
    const int i = ptr_step_at(t, steps, swing);
    const float u = (t - ptr_start(i, steps, swing)) / fade, now = gain[i], before = gain[i ? i - 1 : steps - 1];
    return u >= 1.0f ? now : before + (now - before) * ptr_shape(u < 0.0f ? 0.0f : u);
}

/* The status: where the pattern is. `restarts` counts the times Retrigger sent it back to the first step since the
   block started (it wraps). */
#define PATTERN_TREMOLO_STATUS 1

struct pattern_tremolo_status {
    uint8_t version;                            /* PATTERN_TREMOLO_STATUS */
    uint8_t step;                               /* the step that plays, 0..steps-1 */
    uint8_t steps;
    uint8_t running;                            /* 0: the block is off, the pattern waits at its first step */
    uint32_t restarts;
};
