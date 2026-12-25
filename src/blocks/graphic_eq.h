/*
 * Graphic EQ (blocks/graphic_eq.c): its bands, as the block and its editor (ui/editors/graphic_eq_editor.c) both
 * compute them. Seven sliders an octave apart, 100 Hz to 6.4 kHz, +-15 dB each, and one for the level.
 *
 * The structure is the one of an analog graphic equaliser, where every band hangs on the same amplifier: the bands
 * that boost add to its forward path, those that cut to its feedback,
 *
 *     H = (1 + sum of n U) / (1 + sum of m U)        n = G - 1 for a band that boosts, m = G - 1 for one that cuts
 *                                                    (G the slider's gain as a ratio, >= 1; the other is 0)
 *
 * U is the band's filter, 1 at its frequency: for the six lower bands a band-pass with Q = GEQ_Q sqrt(G), so that a
 * band alone is the classic bell of Q GEQ_Q whatever its slider says, exactly its dB at its centre; for the top
 * band a first-order high-pass with its corner at sqrt(G) times 6.4 kHz, so that the band alone is a shelf that
 * passes half its dB at 6.4 kHz. A cut is the mirror of the same boost. Neighbours add as on the analog ones: two
 * sliders up side by side give more than either says between them, all of them up a little more than a level
 * (tools/check_graphic_eq.py prints how much).
 *
 * Frequencies here are those of the block's filters (state-variable, by the bilinear transform): a frequency f is
 * given as t = tan(pi f / rate), and a band's is its own t.
 *
 * Depends on nothing but GEQ_EXP2(x), 2^x, which whoever includes this defines (the block: the SDK's, the editor:
 * the firmware's); the root is the processor's.
 */
#pragma once

#include <stdint.h>

/* the block's parameters, in its descriptor's order (rows of three on the edit screen) */
enum { GEQ_100, GEQ_200, GEQ_400, GEQ_800, GEQ_1K6, GEQ_3K2, GEQ_6K4, GEQ_LEVEL, GEQ_PARAMS };

#define GEQ_BANDS 7
#define GEQ_SHELF 6                             /* the top band */
#define GEQ_RANGE 15.0f                         /* dB each way, the bands and the level */
#define GEQ_STEP  0.5f
#define GEQ_Q     0.9f                          /* a bell alone: about an octave and a half wide */
#define GEQ_RATE  44100.0f                      /* the pedal's (the editor's drawing) */
#define GEQ_PI    3.14159265f

#define GEQ_INLINE static inline __attribute__((always_inline))

static const float GEQ_HZ[GEQ_BANDS] = { 100.0f, 200.0f, 400.0f, 800.0f, 1600.0f, 3200.0f, 6400.0f };

/* a band at a setting */
struct geq_band {
    float n, m;                                 /* its weight forward (a boost) and in the feedback (a cut) */
    float c;                                    /* a bell: its band-pass's damping, 1 / Q; the shelf: its
                                                   high-pass's corner over the band's frequency */
};

/* the processor's own root on the pedal (no library call, no errno) */
GEQ_INLINE float geq_sqrt(float x)
{
#if defined(__arm__)
    __asm__("vsqrt.f32 %0, %1" : "=t"(x) : "t"(x));
    return x;
#else
    return __builtin_sqrtf(x);
#endif
}

/* a setting in its range; what is not a number is 0 */
GEQ_INLINE float geq_db(float db)
{
    return db != db ? 0.0f : db < -GEQ_RANGE ? -GEQ_RANGE : db > GEQ_RANGE ? GEQ_RANGE : db;
}

/* tan x for 0 <= x <= 0.5 (a band's frequency: 0.456 at most), by its series: no library in a module */
GEQ_INLINE float geq_tan(float x)
{
    const float q = x * x;
    return x * (1.0f + q * (0.33333333f + q * (0.13333333f + q * (0.05396825f + q * (0.02186949f + q * 0.00886324f)))));
}

GEQ_INLINE void geq_set(float db, int shelf, struct geq_band *b)
{
    const float mag = db < 0.0f ? -db : db;
    const float gain = GEQ_EXP2(mag * 0.16609640474f), root = geq_sqrt(gain);
    b->n = db > 0.0f ? gain - 1.0f : 0.0f;
    b->m = db < 0.0f ? gain - 1.0f : 0.0f;
    b->c = shelf ? root : 1.0f / (GEQ_Q * root);
}

/* What the bands as set do to a frequency, as a ratio of powers (10 log10 of it: dB). t: the frequency's tan,
   inv_t: one over each band's. */
GEQ_INLINE float geq_power(const struct geq_band *b, float t, const float *inv_t)
{
    float nr = 1.0f, ni = 0.0f, mr = 1.0f, mi = 0.0f;
    for (int i = 0; i < GEQ_BANDS; i++) {
        if (b[i].n == 0.0f && b[i].m == 0.0f)
            continue;
        const float s = t * inv_t[i];
        float re, im;                           /* U at this frequency */
        if (i == GEQ_SHELF) {                   /* js / (js + c) */
            const float d = 1.0f / (s * s + b[i].c * b[i].c);
            re = s * s * d;
            im = s * b[i].c * d;
        } else {                                /* j s k / (1 - s^2 + j s k) */
            const float e = 1.0f - s * s, k = s * b[i].c, d = 1.0f / (e * e + k * k);
            re = k * k * d;
            im = k * e * d;
        }
        nr += b[i].n * re;
        ni += b[i].n * im;
        mr += b[i].m * re;
        mi += b[i].m * im;
    }
    return (nr * nr + ni * ni) / (mr * mr + mi * mi);
}
