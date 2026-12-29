/*
 * The block editors built into the firmware (sdk/wvui.h); ui/block_ui.c says which block each one is for.
 */
#pragma once

#include "sdk/wvui.h"
#include <stddef.h>

/* Does a firmware whose table is `table` bytes run this editor (sdk/wvui.h, "What an editor and a firmware built
   at different times can count on")? Its ABI, no more of the table than there is, and the functions every editor
   has (one that comes after `live` in a later header is read only from an editor whose size reaches it). */
static inline __attribute__((always_inline)) int editor_runs(const struct wvui_editor *e, uint32_t table)
{
    return e->abi == WVUI_ABI && e->size >= offsetof(struct wvui_editor, live) + sizeof e->live &&
           e->table >= sizeof(uint32_t) && e->table <= table && e->create && e->refresh && e->input;
}

extern const struct wvui_editor mic_editor;     /* a Cab / User IR block's virtual mics (mic_editor.c) */

/* Poly Synth with its models (poly_synth_editor.c): the block must have this many parameters, in the order of
   poly_synth_read.h */
#define POLY_SYNTH_EDITOR_PARAMS 15
extern const struct wvui_editor poly_synth_editor;

/* Studio Comp (studio_comp_editor.c): the block's parameters are those of blocks/studio_comp_status.h */
#define STUDIO_COMP_EDITOR_PARAMS 12
extern const struct wvui_editor studio_comp_editor;

/* Spatial Reverb (spatial_reverb_editor.c): the block's parameters are those of blocks/spatial_room.h */
#define SPATIAL_REVERB_EDITOR_PARAMS 15
extern const struct wvui_editor spatial_reverb_editor;

/* Graphic EQ (graphic_eq_editor.c): the block's parameters are those of blocks/graphic_eq.h */
#define GRAPHIC_EQ_EDITOR_PARAMS 8
extern const struct wvui_editor graphic_eq_editor;

/* Pattern Tremolo (pattern_tremolo_editor.c): the block's parameters are those of blocks/pattern_tremolo.h */
#define PATTERN_TREMOLO_EDITOR_PARAMS 27
extern const struct wvui_editor pattern_tremolo_editor;

/* Delay (delay_editor.c): the block's parameters are those of blocks/delay_echoes.h */
#define DELAY_EDITOR_PARAMS 10
extern const struct wvui_editor delay_editor;

/* Pro EQ (pro_eq_editor.c): the block's parameters are those of blocks/pro_eq_view.h */
#define PRO_EQ_EDITOR_PARAMS 15
extern const struct wvui_editor pro_eq_editor;

/* Gate SC (gate_sc_editor.c): the block's parameters are those of blocks/gate_sc_status.h */
#define GATE_SC_EDITOR_PARAMS 6
extern const struct wvui_editor gate_sc_editor;
