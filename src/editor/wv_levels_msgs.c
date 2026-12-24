/*
 * Group 0xF of the editor protocol, protocol 29: what each block of the edited preset does to the level, as the
 * pedal's Levels screen shows it (docs/levels.md, model/levels.h), for waveod Studio. Requests and answers as in
 * editor/wv_msgs.c.
 *
 *   0x1F00002E levels  {}                       -> {u32 gen, u32 loads, u8 state, u8 scale, u8 flags, u8 columns,
 *                                                  f32 input, f32 preset, per column {u8 kind, i8 slot, u8 merge,
 *                                                  u8 group, u8 flags, i8 drive, f32 change, f32 input}}
 *
 * gen, loads: the rig's, as 0x1F000015 gives them (the columns are that preset's). state: enum levels_state (0 =
 * nothing played yet, 1 = live, 2 = held: the last reading stays). scale: the dB the pedal's own chart goes to
 * (12, 18 or 24). flags: 1 = the routing is one of the plain modes. input, preset: the chain's input and the
 * preset's level, RMS in dB on the PRESET meter's scale, over the same window as the columns.
 *
 * A column is a step of the chain in the order the signal passes them. kind: enum levels_kind (0 a block, 1 a
 * merge, 2 the outputs). slot: a block's (-1 for the others). merge: 1 = the third row's merge, 0 = the mode's.
 * group: enum levels_group (the path, output or row the column belongs to). flags: 1 = on, 2 = change and input
 * hold a reading. drive: the slot of the last drive, amp or capture after this block on its path (-1 = none, or
 * the block is off): a change before it is more drive than volume. change: what the step does to the level, dB.
 * input: the level at its input, dB (a merge: its two strands together; the outputs: what the rows bring).
 *
 * The audio engine measures while the pedal's Levels screen shows or for 1.5 s after each of these requests
 * (model/levels_live.h): an editor shows the reading by asking a few times a second, and stops the measuring by
 * no longer asking. The first answer after a pause has the columns and no reading yet.
 */
#include "editor/server.h"
#include "fw/bytes.h"
#include "model/levels_live.h"
#include "platform/sdram.h"
#include "platform/time.h"
#include <string.h>
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

#define HEAD 20
#define COL  14

static uint8_t out[HEAD + LEVELS_COLS * COL] SDRAM_BSS;

static void pf32(uint8_t *p, float v)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    put32le(p, u);
}

void msg_waveod_levels(const struct msg *m)
{
    const struct rig *r = srv.rig;
    uint32_t now = time_ms();
    levels_live_lease(r, now);
    const struct levels *l = levels_live();
    int state = levels_state(l, now);
    put32le(out, r->gen);
    put32le(out + 4, r->loads);
    out[8] = (uint8_t)state;
    out[9] = l->full;
    out[10] = l->plain != 0;
    out[11] = l->cols;
    pf32(out + 12, state == LEVELS_NONE ? 0.0f : l->in_db);
    pf32(out + 16, state == LEVELS_NONE ? 0.0f : l->preset_db);
    uint8_t *p = out + HEAD;
    for (int i = 0; i < l->cols; i++, p += COL) {
        const struct levels_col *c = &l->col[i];
        int known = c->known && state != LEVELS_NONE;
        p[0] = c->kind;
        p[1] = (uint8_t)c->slot;
        p[2] = c->joint3;
        p[3] = c->group;
        p[4] = (uint8_t)((c->on ? 1 : 0) | (known ? 2 : 0));
        p[5] = (uint8_t)(c->on ? levels_drive_after(l, &r->preset, i) : -1);
        pf32(p + 6, known ? c->db : 0.0f);
        pf32(p + 10, known ? c->in_db : 0.0f);
    }
    reply(m->cmd, out, (uint32_t)(HEAD + l->cols * COL));
}
