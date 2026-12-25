/*
 * Pro EQ (blocks/pro_eq.c) as the global EQ's parameters, for what draws the block's response: the block is the
 * global EQ in the chain (the same eight stages, the same designs), so its curve is the global EQ's own
 * (dsp/global_eq.h, global_eq_response_db) for the 31 parameters its fifteen knobs come to:
 *
 *   - the Q is the block's, 0.71, on every stage;
 *   - a cut is on unless its knob is at its Off end (Low Cut at 19, High Cut at 20000);
 *   - a shelf or a band is on unless its gain is 0 dB, where the block leaves it out.
 *
 * tests/test_pro_eq.c holds this against the block itself: tones through pro_eq.c, their gains against the curve.
 * The stages' table is the editor's too (ui/editors/pro_eq_editor.c): which knobs a stage has.
 */
#pragma once

#include "fw/globals_format.h"

enum {
    PEV_LOCUT, PEV_LS_F, PEV_LS_G, PEV_B1_F, PEV_B1_G, PEV_B2_F, PEV_B2_G, PEV_B3_F, PEV_B3_G, PEV_B4_F, PEV_B4_G,
    PEV_HS_F, PEV_HS_G, PEV_HICUT, PEV_LEVEL, PEV_PARAMS
};

#define PEV_STAGES    8
#define PEV_Q         0.7099999785423279f   /* pro_eq.c's Q */
#define PEV_LOCUT_OFF 19.0f                 /* the low cut's knob at its minimum: off */
#define PEV_HICUT_OFF 20000.0f              /* the high cut's at its maximum: off */
#define PEV_INLINE    static inline __attribute__((always_inline))

/* a stage: its frequency's knob, its gain's (-1: a cut), and its switch in the global EQ's parameters (its
   frequency, Q and gain follow it there) */
static const struct pev_stage {
    int8_t f, g;
    uint8_t eq;
} PEV_STAGE[PEV_STAGES] = {
    { PEV_LOCUT, -1, EQ_LOCUT_ON },       { PEV_LS_F, PEV_LS_G, EQ_LOSHELF_ON }, { PEV_B1_F, PEV_B1_G, EQ_B1_ON },
    { PEV_B2_F, PEV_B2_G, EQ_B2_ON },     { PEV_B3_F, PEV_B3_G, EQ_B3_ON },      { PEV_B4_F, PEV_B4_G, EQ_B4_ON },
    { PEV_HS_F, PEV_HS_G, EQ_HISHELF_ON }, { PEV_HICUT, -1, EQ_HICUT_ON },
};

/* whether a stage does something with the knobs as they are */
PEV_INLINE int pev_live(const float *k, int stage)
{
    const struct pev_stage *s = &PEV_STAGE[stage];
    if (s->g >= 0)
        return k[s->g] != 0.0f;
    return s->f == PEV_LOCUT ? k[PEV_LOCUT] > PEV_LOCUT_OFF : k[PEV_HICUT] < PEV_HICUT_OFF;
}

/* the block's knobs as the global EQ's parameters */
PEV_INLINE void pev_global(const float *k, float eq[EQ_PARAMS])
{
    for (int i = 0; i < PEV_STAGES; i++) {
        const struct pev_stage *s = &PEV_STAGE[i];
        eq[s->eq] = pev_live(k, i) ? 1.0f : 0.0f;
        eq[s->eq + 1] = k[s->f];
        eq[s->eq + 2] = PEV_Q;
        if (s->g >= 0)
            eq[s->eq + 3] = k[s->g];
    }
    eq[EQ_LEVEL] = k[PEV_LEVEL];
}
