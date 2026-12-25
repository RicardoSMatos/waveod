/*
 * The Delay's echoes as sums (blocks/delay.c, docs/delay.md): when each repeat comes back and how loud on each
 * side, from the block's knobs. For what draws them (ui/editors/delay_editor.c); tests/test_delay_echoes.c holds
 * them against the block itself, type by type, so that this table cannot drift from the block's.
 *
 * What it is: the block's routing with everything in the loop taken as a wire. A note played on both sides alike
 * (a guitar) goes into the lines, comes back after the Time, is fed back by the Feedback through the type's
 * matrix and leaves by the type's pans; each time round the drive's curve takes a quarter of a dB of a quiet
 * repeat (DLE_LOOP), so the repeats of Feedback 100 % still fade. What it is not: the loop's tone (the cuts, the
 * drive on a loud repeat, the companders, the diffusers), the modulation, the ducker, the sweep and the moving pans,
 * and the sign of a repeat (a negative Feedback, an inverted side): the sums are the repeats' sizes.
 *
 * The includer brings sinf and cosf (the firmware's dsp/fmath.h, or math.h).
 */
#pragma once

#include <stdint.h>

#define DLE_INLINE static inline __attribute__((always_inline))

/* the block's parameters, in its own order (its knobs are numbered the same) */
enum { DLE_TYPE, DLE_TIME, DLE_FB, DLE_MIX, DLE_LEVEL, DLE_LOWCUT, DLE_HICUT, DLE_MODRATE, DLE_MODDEPTH, DLE_SYNC,
       DLE_PARAMS };

#define DLE_TYPES     24
#define DLE_DIVISIONS 11                        /* Time's values with Sync on: 1/1 .. 1/16 */
#define DLE_RATE      44100.0f
#define DLE_TMAX      ((float)(4u * 44100u + 512u - 64u) / DLE_RATE)   /* the lines' length, s */
#define DLE_LAT       (23.0f / DLE_RATE)        /* what every read adds to the Time */
#define DLE_ROT       0.329997f                 /* Rotating: the turn of each repeat, x pi/2 */
#define DLE_LOOP      0.971515f                 /* a quiet repeat through the drive's curve: its slope at rest */

/* how a type routes its two lines */
enum {
    DLE_MONO,                                   /* one line, both sides into it, heard in the middle */
    DLE_STEREO,                                 /* a line a side, the right's time x ratio */
    DLE_PINGPONG,                               /* both sides into the left line, each line feeds the other */
    DLE_DUAL,                                   /* a line a side, panned apart */
    DLE_ROTATE,                                 /* a line a side, the feedback turns between them */
};

struct dle_shape {
    uint8_t mode;
    float ratio;                                /* the right line's time / the left's */
    float fbr;                                  /* the right line's feedback / the left's */
};

static const struct dle_shape DLE_SHAPE[DLE_TYPES] = {
    { DLE_MONO, 1.0f, 1.0f },                   /* Digital Mono */
    { DLE_STEREO, 1.0f, 1.0f },                 /* Digital Stereo */
    { DLE_MONO, 1.0f, 1.0f },                   /* Analog Mono */
    { DLE_STEREO, 1.0f, 1.0f },                 /* Analog Stereo */
    { DLE_STEREO, 0.95f, 1.0f },                /* Tape Wide */
    { DLE_PINGPONG, 1.0f, 1.0f },               /* Ping-Pong */
    { DLE_DUAL, 1.0f, 1.0f },                   /* Dual */
    { DLE_STEREO, 1.0f, 1.0f },                 /* Sweep */
    { DLE_STEREO, 1.0f, 1.0f },                 /* Ducking */
    { DLE_MONO, 1.0f, 1.0f },                   /* Early Digital */
    { DLE_MONO, 1.0f, 1.0f },                   /* Rack Digital */
    { DLE_STEREO, 0.99f, 0.25003f },            /* Ambient */
    { DLE_MONO, 1.0f, 1.0f },                   /* Bucket Deluxe */
    { DLE_MONO, 1.0f, 1.0f },                   /* BBD Mono */
    { DLE_STEREO, 0.945f, 1.0333333f },         /* BBD Stereo */
    { DLE_STEREO, 1.0f, 1.0f },                 /* Bucket Stereo */
    { DLE_MONO, 1.0f, 1.0f },                   /* Dark Copy */
    { DLE_MONO, 1.0f, 1.0f },                   /* Compact BBD */
    { DLE_MONO, 1.0f, 1.0f },                   /* Diffused */
    { DLE_STEREO, 1.0f, 1.0f },                 /* Breeze */
    { DLE_MONO, 1.0f, 1.0f },                   /* Panning */
    { DLE_STEREO, 0.975f, 1.0f },               /* Trem Echo */
    { DLE_DUAL, 1.0f, 1.0f },                   /* Wander */
    { DLE_ROTATE, 1.0f, 1.0f },                 /* Rotating */
};

/* the beats of Time's values with Sync on */
static const float DLE_BEATS[DLE_DIVISIONS] = {
    4.0f, 2.0f, 3.0f, 4.0f / 3.0f, 1.0f, 1.5f, 2.0f / 3.0f, 0.5f, 0.75f, 1.0f / 3.0f, 0.25f,
};

/* The repeats of a note played once on both sides, one at a time: dle_design gives the first, dle_next the one
   after it. */
struct dle {
    float time[2];                              /* s between the repeats of the left line, of the right */
    float dry, wet;                             /* the mix law, without the Level */
    float a[2];                                 /* this repeat in the left line and in the right, the note = 1 */
    float m[4];                                 /* the next from it: L from L, L from R, R from L, R from R */
    uint8_t mode;
};

DLE_INLINE float dle_clamp(float x, float lo, float hi)
{
    return !(x > lo) ? lo : x > hi ? hi : x;    /* (a NaN: lo) */
}

DLE_INLINE int dle_option(float v, int n)
{
    const int i = (int)(dle_clamp(v, 0.0f, (float)(n - 1)) + 0.5f);
    return i;
}

/* the tempo's beat in ms as the blocks are told it, from the tempo in BPM */
DLE_INLINE uint32_t dle_beat_ms(int bpm)
{
    return 60000u / (uint32_t)(bpm >= 40 && bpm <= 300 ? bpm : 120);
}

/* the Time in seconds the block makes of its knob: ms, or with Sync on a division of the beat */
DLE_INLINE float dle_seconds(float time, int sync, uint32_t beat_ms)
{
    const float ms = sync ? (float)(beat_ms & 0xffffu) * DLE_BEATS[dle_option(time, DLE_DIVISIONS)] :
                            dle_clamp(time, 1.0f, 4000.0f);
    return dle_clamp(ms * 0.001f, 0.001f, DLE_TMAX);
}

/* the division whose Time is the nearest to `seconds` at this tempo; `now` (the one chosen) wins a tie */
DLE_INLINE int dle_division(float seconds, uint32_t beat_ms, int now)
{
    int best = dle_option((float)now, DLE_DIVISIONS);
    float d = dle_seconds((float)best, 1, beat_ms) - seconds;
    float least = d < 0.0f ? -d : d;
    for (int i = 0; i < DLE_DIVISIONS; i++) {
        d = dle_seconds((float)i, 1, beat_ms) - seconds;
        d = d < 0.0f ? -d : d;
        if (d < least) {
            least = d;
            best = i;
        }
    }
    return best;
}

/* the mix law's wet over 2 x Mix (modfx/modfx.h's fit) */
DLE_INLINE float dle_wet_curve(float x)
{
    return 2.43122421e-05f + x * (0.162042543f + x * (0.258689888f + x * (0.137863031f + x * (0.424911704f +
           x * (-0.221082798f + x * 0.234550510f)))));
}

/* k: the block's knobs (DLE_PARAMS of them); the first repeat */
DLE_INLINE void dle_design(const float *k, uint32_t beat_ms, struct dle *e)
{
    const struct dle_shape *t = &DLE_SHAPE[dle_option(k[DLE_TYPE], DLE_TYPES)];
    const float tl = dle_seconds(k[DLE_TIME], k[DLE_SYNC] >= 0.5f, beat_ms) - 3.33333335e-4f;
    const float tr = t->mode == DLE_STEREO || t->mode == DLE_PINGPONG || t->mode == DLE_DUAL ? tl * t->ratio : tl;
    const float fb = dle_clamp(k[DLE_FB], -100.0f, 100.0f) * (0.01f * DLE_LOOP);
    const float mix = dle_clamp(k[DLE_MIX], 0.0f, 100.0f) * 0.01f;
    e->mode = t->mode;
    e->time[0] = dle_clamp(tl, 0.001f, DLE_TMAX) + DLE_LAT;
    e->time[1] = dle_clamp(tr, 0.001f, DLE_TMAX) + DLE_LAT;
    e->wet = mix >= 0.5f ? 1.0f : dle_wet_curve(2.0f * mix);
    e->dry = mix <= 0.5f ? 1.0f : 2.0f - 2.0f * mix;
    e->m[0] = e->m[1] = e->m[2] = e->m[3] = 0.0f;
    e->a[0] = e->a[1] = DLE_LOOP;
    if (t->mode == DLE_MONO) {
        e->m[0] = fb;
        e->a[0] = 2.0f * DLE_LOOP;              /* both sides in the one line */
        e->a[1] = 0.0f;
        e->time[1] = e->time[0];
    } else if (t->mode == DLE_PINGPONG) {
        e->m[1] = e->m[2] = fb;
        e->a[0] = 2.0f * DLE_LOOP;
        e->a[1] = 0.0f;
    } else if (t->mode == DLE_ROTATE) {
        const float sn = sinf(1.57079633f * DLE_ROT), cs = cosf(1.57079633f * DLE_ROT);
        e->m[0] = e->m[3] = fb * cs;
        e->m[2] = fb * sn;
        e->m[1] = -e->m[2];
    } else {
        e->m[0] = fb;
        e->m[3] = fb * t->fbr;
    }
}

DLE_INLINE void dle_next(struct dle *e)
{
    const float l = e->a[0] * e->m[0] + e->a[1] * e->m[1], r = e->a[0] * e->m[2] + e->a[1] * e->m[3];
    e->a[0] = l;
    e->a[1] = r;
}

/* this repeat's size as it is heard on each side, before the mix (x e->wet) */
DLE_INLINE void dle_heard(const struct dle *e, float *l, float *r)
{
    const float a = e->a[0] < 0.0f ? -e->a[0] : e->a[0], b = e->a[1] < 0.0f ? -e->a[1] : e->a[1];
    if (e->mode == DLE_MONO) {
        *l = *r = 0.5f * a;                     /* the one line, in the middle */
    } else {
        *l = a;
        *r = b;
    }
}
