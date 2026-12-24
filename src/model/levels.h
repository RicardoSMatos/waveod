/*
 * What each block does to the level (docs/levels.md; the Levels screen, ui/screens/scr_levels.c): the audio
 * engine's sums (engine/level_taps.h) as one column per step of the chain, each with the change it makes in dB.
 *
 * The columns follow the signal: the blocks in the order it passes them, a merge (MIX) where two rows meet, and at
 * the end OUT, what the outputs do (the rows' output levels and pans, the preset's volume). A block's change is the
 * level at its output against the level at its input; a merge's is the row after it against its two rows together
 * (Mix 50: -6 dB when the two have nothing in common, -3 dB when they are alike); OUT's is the preset's level against what the rows bring to the outputs.
 *
 * The reading is the mean over the last LEVELS_WINDOW frames in which something was played (the chain's input over
 * LEVELS_GATE_DB): about 3 s. With nothing played no frame joins it, so the last reading stays (held). Energies are
 * averaged, never dB, so a gate's or a tail's quiet stretches do not weigh more than the notes.
 */
#pragma once

#include "engine/level_taps.h"
#include "fw/preset_format.h"

#define LEVELS_WINDOW   30              /* frames averaged: 3 s played */
#define LEVELS_COLS     (PRESET_SLOTS + LEVEL_MIXES + 1)
#define LEVELS_GATE_DB  (-50.0f)        /* the input's RMS, on the PRESET meter's scale, that counts as played */
#define LEVELS_FLOOR_DB (-90.0f)        /* a step with less than this at its input has no reading */
#define LEVELS_LIVE_MS  400             /* no played frame for this long: the reading is held */
#define LEVELS_SMALL_DB 0.5f            /* a change under this is nothing to speak of */
#define LEVELS_MAX_DB   24              /* the widest scale; a larger change is drawn cut */

enum levels_kind { LCOL_BLOCK, LCOL_MIX, LCOL_OUT };
enum levels_state { LEVELS_NONE, LEVELS_LIVE, LEVELS_HELD };
/* the name a run of columns shares: the two paths, the two outputs (dual), or a row with ends of its own */
enum levels_group { LGRP_NONE, LGRP_A, LGRP_B, LGRP_L, LGRP_R, LGRP_ROW1, LGRP_ROW2, LGRP_ROW3 };

struct levels_col {
    uint8_t kind;                       /* enum levels_kind */
    int8_t slot;                        /* a block's slot */
    uint8_t mix;                        /* a merge: its place among the merges (level_frame's) */
    uint8_t joint3;                     /* ... the third row's merge, else the mode's */
    int8_t lane;                        /* a block's lane (route_lane) */
    uint8_t group;                      /* enum levels_group */
    uint8_t on;                         /* a block: switched on (the others: 1) */
    uint8_t known;                      /* db holds a reading */
    float db;                           /* the change it makes, -99..99 */
};

struct levels {
    struct levels_col col[LEVELS_COLS];
    uint8_t cols;
    uint8_t plain;                      /* the routing is one of the plain modes */
    uint8_t full;                       /* the scale that holds the largest change: 12, 18 or LEVELS_MAX_DB */
    uint8_t any;                        /* a reading exists */
    uint8_t n, head;                    /* the window: frames kept, where the next goes */
    uint32_t played_ms;                 /* when the last frame joined it */
    float in_db, preset_db;             /* the chain's input and the preset, RMS on the PRESET meter's scale */
    struct level_frame ring[LEVELS_WINDOW];
};

/* The columns of preset `p` (its blocks' on / off too); the readings are kept where a column stays what it was. */
void levels_layout(struct levels *l, const struct preset *p);

/* Forget every reading (another preset, another chain). */
void levels_clear(struct levels *l);

/* The window empties, the readings shown stay until the next played frame replaces them (a knob was turned, a
   block switched: what was measured before is old). */
void levels_restart(struct levels *l);

/* A frame from the engine at time `now_ms`; 1 = something was played in it: it joined the window and the readings
   were worked out again. */
int levels_feed(struct levels *l, const struct level_frame *f, uint32_t now_ms);

int levels_state(const struct levels *l, uint32_t now_ms);      /* enum levels_state */

/* The last block that is on and saturates (a drive, an amp, a capture) after column `col` on its path: a change
   before it is more drive than volume. Its slot, -1 = none (or the column is no block). */
int levels_drive_after(const struct levels *l, const struct preset *p, int col);
