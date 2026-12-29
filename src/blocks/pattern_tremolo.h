/*
 * Pattern Tremolo (blocks/pattern_tremolo.c): what the block shares with its editor
 * (ui/editors/pattern_tremolo_editor.c). The order of its parameters, the sums of its pattern as both compute them,
 * and the block's status (sdk/wvfx.h, WVFX_STATUS): the step and the pulse that play.
 *
 * The pattern is 1 to 8 steps. A step has a level of 0..100 % and a pattern of its own: Hold, or a number of pulses
 * (1 to 16) that fill it. Time is counted in steps.
 *
 *   the floor       1 - Depth: as far down as anything goes. At Depth 100 % it is silence, at Depth 0 nothing moves
 *   a step's top    1 - Depth (1 - level): its volume. A step at 100 % is untouched, one at 0 is at the floor
 *   Hold            the step stays at its top
 *   N pulses        the step in N equal parts, each at the top for Duty of its length and at the floor after
 *   slots           the places in time the steps are played in. Loop: as many as the steps, in their order. Back and
 *                   forth: 1 2 .. n .. 2 and again (2n - 2 slots). Random: as many as the steps, any step in each
 *   Swing           the slots on the off-beat (the 2nd, 4th...) start late, by up to half a step at 100 % (2/3 of
 *                   the way, 67 %, is the triplet feel). The slot before lasts that much longer, so the pattern
 *                   stays as long as it was. A step's pulses fill its slot, long or short
 *   Smooth          a gain is reached from the one before over a fade (ptr_shape) that starts with the change:
 *                   PTR_DECLICK frames at 0 % (a cut that does not click), and at 100 % the whole stretch between
 *                   two changes: a pulse's shorter part, and for Hold the shortest slot
 *   Ping Pong       what turns down does it on one side only, in turn, and the other side passes: a Hold step by
 *                   its number (the 1st, 3rd... the left), a pulse by its number in its step
 *
 * Depends on nothing.
 */
#pragma once

#include <stdint.h>

#define PTR_MAX_STEPS 8

/* the block's parameters, in its descriptor's order (rows of three on the edit screen) */
enum {
    PTR_RATE, PTR_SYNC, PTR_SWING, PTR_DEPTH, PTR_SMOOTH, PTR_OUTPUT, PTR_STEPS, PTR_PINGPONG, PTR_RETRIGGER,
    PTR_DUTY, PTR_ORDER,
    PTR_LEVEL1,
    PTR_PATTERN1 = PTR_LEVEL1 + PTR_MAX_STEPS,
    PTR_PARAMS = PTR_PATTERN1 + PTR_MAX_STEPS,
};

#define PTR_RATE_MIN  0.1f                      /* steps a second */
#define PTR_RATE_MAX  10.0f
#define PTR_DIVISIONS 11                        /* Sync on: the Rate is one of these, a step's length */
#define PTR_SWING_MAX 0.5f                      /* of a step, at Swing 100 % */
#define PTR_DUTY_MIN  10.0f                     /* % of a pulse */
#define PTR_DUTY_MAX  90.0f
#define PTR_DECLICK   64.0f                     /* frames (1.5 ms): the shortest fade between two gains */
#define PTR_PATTERNS  9                         /* Hold, then the pulses of PTR_PULSES */

enum { PTR_LOOP, PTR_BOUNCE, PTR_RANDOM, PTR_ORDERS };

#define PTR_INLINE static inline __attribute__((always_inline))

/* a step in beats, by the Rate's division (the firmware's list: 1/1 1/2 1/2D 1/2T 1/4 1/4D 1/4T 1/8 1/8D 1/8T 1/16) */
static const float PTR_BEATS[PTR_DIVISIONS] = {
    4.0f, 2.0f, 3.0f, 4.0f / 3.0f, 1.0f, 1.5f, 2.0f / 3.0f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f,
};

/* the pulses of a step's pattern (0: Hold) */
static const uint8_t PTR_PULSES[PTR_PATTERNS] = { 0, 1, 2, 3, 4, 6, 8, 12, 16 };

PTR_INLINE float ptr_clamp(float x, float lo, float hi)
{
    return !(x >= lo) ? lo : x > hi ? hi : x;   /* (not a number: lo) */
}

/* a knob that counts, 0..n-1 */
PTR_INLINE int ptr_option(float v, int n)
{
    return (int)(ptr_clamp(v, 0.0f, (float)(n - 1)) + 0.5f);
}

/* the steps played, 1..8 */
PTR_INLINE int ptr_steps(float knob)
{
    return 1 + ptr_option(knob - 1.0f, PTR_MAX_STEPS);
}

/* the pulses of a step, for its Pattern knob */
PTR_INLINE int ptr_pulses(float knob)
{
    return PTR_PULSES[ptr_option(knob, PTR_PATTERNS)];
}

/* the part of a pulse at the top, 0.1..0.9, for the Duty knob (%) */
PTR_INLINE float ptr_duty(float knob)
{
    return ptr_clamp(knob, PTR_DUTY_MIN, PTR_DUTY_MAX) * 0.01f;
}

/* a step's time in seconds: 1 / Rate, or with Sync on a division of the beat */
PTR_INLINE float ptr_step_seconds(float rate, int sync, uint32_t beat_ms)
{
    if (!sync)
        return 1.0f / ptr_clamp(rate, PTR_RATE_MIN, PTR_RATE_MAX);
    const float s = 0.001f * (float)(beat_ms & 0xffffu) * PTR_BEATS[ptr_option(rate, PTR_DIVISIONS)];
    return s > 0.001f ? s : 0.001f;
}

/* how late the off-beat slots start, in steps, for the Swing knob (%) */
PTR_INLINE float ptr_swing(float knob)
{
    return ptr_clamp(knob, 0.0f, 100.0f) * (0.01f * PTR_SWING_MAX);
}

/* a step's top, for its level (%) and the Depth (0..1) */
PTR_INLINE float ptr_gain(float level, float depth)
{
    const float l = ptr_clamp(level, 0.0f, 100.0f);
    return l >= 100.0f ? 1.0f : 1.0f - depth * (1.0f - 0.01f * l);     /* (a step at 100 % is 1 to the bit) */
}

/* the slots of one time around, for the steps and the Order */
PTR_INLINE int ptr_slots(int steps, int order)
{
    return order == PTR_BOUNCE && steps > 2 ? 2 * steps - 2 : steps;
}

/* the step a slot plays (Loop, Back and forth; Random: the block picks one as the slot starts) */
PTR_INLINE int ptr_slot_step(int slot, int steps)
{
    return slot < steps ? slot : 2 * (steps - 1) - slot;
}

/* where slot i starts, in steps (i = slots: where the pattern ends) */
PTR_INLINE float ptr_start(int i, int slots, float swing)
{
    return (float)i + ((i & 1) && i < slots ? swing : 0.0f);
}

/* the slot that plays at t */
PTR_INLINE int ptr_step_at(float t, int slots, float swing)
{
    int k = (int)t;
    if (k >= slots)
        k = slots - 1;
    return (k & 1) && t - (float)k < swing ? k - 1 : k;
}

/* the stretch a fade may take in a slot that lasts `len` steps, in steps: for Hold the shortest slot of the
   pattern; for pulses the shorter part of one less a frame (`frame` in steps), so that a fade is over by the
   frame the next one starts on, wherever the pulse's edges fall between two frames */
PTR_INLINE float ptr_stretch(int pulses, float duty, float len, int slots, float swing, float frame)
{
    if (pulses <= 0)
        return slots >= 2 ? 1.0f - swing : 1.0f;
    const float s = len * (duty < 0.5f ? duty : 1.0f - duty) / (float)pulses;
    return s > 2.0f * frame ? s - frame : s;
}

/* the fade between two gains, in steps: `stretch` from ptr_stretch, `declick` is PTR_DECLICK frames in steps */
PTR_INLINE float ptr_fade(float smooth, float stretch, float declick)
{
    const float f = ptr_clamp(smooth, 0.0f, 100.0f) * 0.01f * stretch;
    return f < declick ? (declick < stretch ? declick : stretch) : f;
}

/* the fade's shape, 0..1 over u = 0..1: no corner at either end */
PTR_INLINE float ptr_shape(float u)
{
    return u * u * (3.0f - 2.0f * u);
}

/* whether what turns down does it on this side (0 left, 1 right): `count` is the step's number for Hold, the
   pulse's number in its step for pulses */
PTR_INLINE int ptr_own(int count, int side, int pingpong)
{
    return !pingpong || (count & 1) == side;
}

/* where a step leaves one side's gain as it ends */
PTR_INLINE float ptr_step_end(float top, float floor, int step, int pulses, int side, int pingpong)
{
    if (pulses <= 0)
        return ptr_own(step, side, pingpong) ? top : 1.0f;
    return ptr_own(pulses - 1, side, pingpong) ? floor : 1.0f;
}

/* One side's gain at x (0..1) of a step that plays in a slot: top and floor as above, `fade` the slot's (ptr_fade)
   as a part of the slot, `before` where the gain was as the slot started. */
PTR_INLINE float ptr_step_gain(float top, float floor, int step, int pulses, float duty, float fade, float before,
                               float x, int side, int pingpong)
{
    if (pulses <= 0) {
        const float to = ptr_own(step, side, pingpong) ? top : 1.0f, u = x / fade;
        return u >= 1.0f ? to : before + (to - before) * ptr_shape(u < 0.0f ? 0.0f : u);
    }
    const float f = (x < 0.0f ? 0.0f : x) * (float)pulses;
    int p = (int)f;
    if (p >= pulses)
        p = pulses - 1;
    const float in = f - (float)p, fd = fade * (float)pulses;
    const int own = ptr_own(p, side, pingpong);
    const float a = own ? top : 1.0f, b = own ? floor : 1.0f;
    if (in < duty) {
        const float from = p ? (ptr_own(p - 1, side, pingpong) ? floor : 1.0f) : before, u = in / fd;
        return u >= 1.0f ? a : from + (a - from) * ptr_shape(u);
    }
    const float u = (in - duty) / fd;
    return u >= 1.0f ? b : a + (b - a) * ptr_shape(u);
}

/* The status: where the pattern is. `restarts` counts the times Retrigger sent it back to the first step since the
   block started (it wraps). */
#define PATTERN_TREMOLO_STATUS 2

struct pattern_tremolo_status {
    uint8_t version;                            /* PATTERN_TREMOLO_STATUS */
    uint8_t step;                               /* the step that plays, 0..steps-1 */
    uint8_t steps;
    uint8_t running;                            /* 0: the block is off, the pattern waits at its first step */
    uint32_t restarts;
    uint8_t pulse;                              /* the pulse of that step that plays, 0.. (Hold: 0) */
    uint8_t pulses;                             /* the pulses of that step (Hold: 0) */
    uint8_t pad[2];
};
