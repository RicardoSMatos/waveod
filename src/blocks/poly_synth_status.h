/*
 * What Poly Synth shows of itself as it runs (sdk/wvfx.h: a block's status), for its editor's Play part
 * (ui/editors/poly_synth_editor.c): the input's level its Gate is compared with, and the notes its voices play.
 * The block fills one when asked, from what it keeps anyway; the editor shows nothing of a version it does not
 * know. Depends on nothing, like the block.
 */
#pragma once

#include <stdint.h>

#define POLY_SYNTH_STATUS 1                     /* the version */
#define POLY_SYNTH_VOICES 6

enum { PSV_FREE, PSV_FALLING, PSV_HELD };       /* a voice: silent; its note ended, falling; its note on */

struct poly_synth_status {
    uint8_t version;                            /* POLY_SYNTH_STATUS */
    uint8_t voices;                             /* how many of note[] and state[] are the block's */
    uint8_t pad[2];
    float level;                                /* the input's peak over the last 13 ms, 1 = full scale: what Gate
                                                   is compared with */
    int8_t note[POLY_SYNTH_VOICES];             /* MIDI (60 = C4) */
    uint8_t state[POLY_SYNTH_VOICES];           /* PSV_... */
};
