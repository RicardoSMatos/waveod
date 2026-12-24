/*
 * The Levels screen's taps (docs/levels.md): what each block of the running chain does to the level. While a chain
 * is watched, the audio interrupt sums the squared samples at the chain's input, at every block's input and
 * output, around every merge, at the outputs and after the preset's volume, and hands the sums over about ten
 * times a second. The main loop makes levels of them (model/levels.h); nothing is worked out in the interrupt.
 *
 * Only the chain watched is measured, in chain_process: a spillover tail's copy, a dry run (chain_dry_run, from
 * the main loop) and the bench's single slots are not. Nothing is summed, and nothing is handed over, while the
 * chain does not run (suspended, the tuner's mute). No cost in the interrupt while nothing is watched, beyond one
 * flag read per block of the chain.
 *
 * The summing itself is in the SDRAM and not in the ITCM, unlike the rest of what the interrupt runs: it only runs
 * while the Levels screen shows, and the ITCM has no room to give to that. What stays in the ITCM are the flag
 * tests below.
 */
#pragma once

#include "engine/chain.h"

#define LEVEL_MIXES        4            /* merges measured, in the order the steps take them (two exist) */
#define LEVEL_FRAME_BLOCKS 69           /* audio blocks per hand-over: 100 ms */
/* A sample of 1.0 on the PRESET meter's scale (audio_engine.c: FULL_SCALE / CONV_SCALE, -6.8 dB): an RMS times
   this reads as that meter does. */
#define LEVEL_SCALE        (980586112.0f / 2147483648.0f)

/* Sums of squared samples, both sides of the stereo signal together, over `samples` frames. */
struct level_frame {
    uint32_t samples;                   /* frames summed; 0 = nothing */
    float in;                           /* the chain's input (the guitar, with a looper's PRE loop and USB re-amping) */
    float outs;                         /* what goes to the outputs, before the rows' levels and pans: the chain's
                                           output in series, else each row at its OUT step (the sides it keeps) */
    float preset;                       /* after the preset's volume and pan (the PRESET meter's point, without the
                                           spillover's tails) */
    float slot_in[PRESET_SLOTS];        /* by slot; 0 for a slot that did not run */
    float slot_out[PRESET_SLOTS];
    float mix_in[LEVEL_MIXES];          /* a merge: its two strands before it, together */
    float mix_out[LEVEL_MIXES];         /* and the strand after it */
};

/* Main loop: measure chain `c` from its next block on (0 = stop). The sums start afresh. */
void level_taps_watch(const struct chain *c);

/* Main loop: the sums start afresh and what was handed over is dropped (a setting changed: a frame that holds the
   sound of before and after would read neither). */
void level_taps_restart(void);

/* Main loop: the frame handed over since the last call; 0 = none. */
int level_taps_read(struct level_frame *out);

/* ---- the interrupt's side (engine/chain.c, chain_prog.c, audio_engine.c) */

extern const struct chain *volatile level_taps_chain;   /* the one measured, 0 = none */
extern uint8_t level_taps_live;         /* this block of the chain is measured (between begin and end) */
extern uint8_t level_taps_counted;      /* a block was measured: the preset's level closes it */

static inline int level_taps_on(void)
{
    return level_taps_live;
}

float level_energy(const float *x, int n);              /* the sum of n samples squared */

void level_taps_slot(int slot, int after, const float *io, int frames);        /* a block's input / output */
void level_taps_mix(int nth, float before, float after);                       /* a merge's energies */
/* a strand of n samples at its OUT step: the sides (left, right) the row keeps */
void level_taps_outs(const float *x, int n, int left, int right);

void level_taps_begin_(const float *io, int frames);
void level_taps_end_(const float *io, int frames);
void level_taps_preset_(const float *io, int frames);

/* chain_process: its input. The chain watched is measured, another (a spillover tail's) is not. */
static inline void level_taps_begin(const struct chain *c, const float *io, int frames)
{
    if (c == level_taps_chain)
        level_taps_begin_(io, frames);
}

/* chain_process: its output */
static inline void level_taps_end(const float *io, int frames)
{
    if (level_taps_live)
        level_taps_end_(io, frames);
}

/* after the preset's level */
static inline void level_taps_preset(const float *io, int frames)
{
    if (level_taps_counted)
        level_taps_preset_(io, frames);
}
