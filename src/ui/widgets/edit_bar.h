/*
 * What the edit screen (screens/scr_edit.c) and a block's own editor that keeps its buttons (ui/block_ui.c) show
 * the same: the bar's title (the effect, its category and its place), the line of pills (On / Off, the effect ›,
 * the row of three parameters "2/3 ›", the star, the block's own editor when it has one, Spectrum) and a parameter
 * on a card of the dock, with what moves it.
 *
 * On / Off, the effect and the star act here (EFX, CTRL as the buttons, the name screen); the screen binds the row,
 * the editor's and Spectrum's pills to what they do on it.
 */
#pragma once

#include "ui/ui_internal.h"
#include "ui/widgets/block_pills.h"
#include "ui/widgets/dock.h"

struct edit_bar {
    struct block_pills pills;       /* pills.page: the row */
    lv_obj_t *fav, *own, *own_text, *spec, *spec_text;
    int16_t spec_x, own_w;          /* placed from their texts' widths (the editor's pill: its word's) */
};

enum { EDIT_BAR_SPEC = 1, EDIT_BAR_OWN = 2 };   /* the pill of what is showing: amber */

void edit_bar_create(struct edit_bar *b, lv_obj_t *root, int y);
void edit_bar_show(struct edit_bar *b, int on);

/* Block `slot`'s pills on line y: row `row` of `rows` (no button with one), `lit` = EDIT_BAR_x. */
void edit_bar_set(struct edit_bar *b, struct ui_ctx *ui, int slot, int y, int row, int rows, int lit);

/* The top bar: the effect, its category and its place. */
void edit_bar_title(struct ui_ctx *ui, int slot);

/* What moves parameter k (prm) of the slot: the first link's key ("+" with a scene value or more links), or
   "Scene"; "" = nothing. */
void edit_param_source(const struct rig *r, int slot, int k, const struct rig_param *prm, char *out, unsigned size);

/* Parameter k of the slot on card `cell` of a dock (none: the card empty); 1 = there is one. */
int edit_param_dock(struct dock *d, int cell, const struct ui_ctx *ui, int slot, int k);
