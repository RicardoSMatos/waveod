/*
 * Block editors on the pedal: which blocks have a screen of their own (sdk/wvui.h), and the one screen that shows
 * it (SCR_BLOCK). The edit screen asks block_ui_info for the block it edits and opens the editor with block_ui_open.
 */
#pragma once

#include "ui/ui_internal.h"

struct block_ui_info {
    const char *pill;               /* the word of its pill on the edit screen: "Mic" */
    const char *hint;               /* over the next row while MENU opens it: "Microphone · push MENU"; 0 = an
                                       editor of the whole block, opened from its pill only */
    int first, count;               /* the editor's parameters in the slot (rig_param order); with a hint, MENU on a
                                       row of the edit screen that holds one of them opens the editor */
};

/* The editor of the block in `slot`: 1 = it has one. */
int block_ui_info(const struct ui_ctx *ui, int slot, struct block_ui_info *out);

/* Open the editor of the block being edited (ui->sel), told the parameter (rig_param order) the edit screen's
   active row starts at. Nothing when the block has none. */
void block_ui_open(struct ui_ctx *ui, int param);

#ifdef WAVEOD_HOST
/* The simulator only (it runs no module): n bytes that stand for the status of the block an editor shows, whatever
   the block (0 bytes: the block's own again). */
void block_ui_fake_status(const uint8_t *bytes, int n);
#endif
