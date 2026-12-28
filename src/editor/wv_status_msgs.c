/*
 * Group 0xF of the editor protocol, protocol 32: what a block of the preset in play shows of itself as it runs
 * (sdk/wvfx.h: WVFX_STATUS, status; engine/chain_status.h), for waveod Studio, which runs the block's editor
 * (sdk/wvui.h) and gives it these bytes as the pedal's edit screen does (ui/block_ui.c, the table's status).
 * Requests and answers as in editor/wv_msgs.c.
 *
 *   0x1F00002F status  {u32 slot, u32 size}     -> {u32 slot, u32 id, u32 loads, u32 n, n bytes}
 *
 * slot: the block's, as 0x1F000015 numbers them. size: the most bytes wanted (what the editor asks its table for;
 * no more than WV_STATUS_MAX come). id: the block in the slot (the library's, as 0x1F000015 gives it; 0 = an empty
 * slot, or none of the catalog's). loads: the rig's, as 0x1F000015 gives it. n: how many bytes follow, 0 = the
 * block gives none (it has no status, the slot does not run, it is empty).
 *
 * What the bytes are is between the block and its editor (a header of the two): the answer says whose they are
 * (id, loads), so that an editor is never given another block's after the slot changed under it.
 *
 * Nothing is measured for it: the block keeps what it shows anyway. A block that keeps a history (Studio Comp and
 * Gate SC: the last 371 ms and a count of the points made) loses nothing when it is asked less often than that.
 */
#include "editor/server.h"
#include "engine/chain_status.h"
#include "fw/bytes.h"
#include "model/rig.h"
#include "platform/sdram.h"
#include <string.h>
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

#define HEAD 16

static uint8_t out[HEAD + WV_STATUS_MAX] SDRAM_BSS;

void msg_waveod_status(const struct msg *m)
{
    const struct rig *r = srv.rig;
    uint32_t slot = msg_word(m, 2), size = msg_word(m, 3), id = 0;
    int n = 0;
    if (size > WV_STATUS_MAX)
        size = WV_STATUS_MAX;
    if (slot < PRESET_SLOTS) {
        struct catalog_item item;
        if (rig_slot_item(r, (int)slot, &item) == 0)
            id = item.id;
        memset(out + HEAD, 0, size);
        n = chain_status(&r->chain, (int)slot, out + HEAD, (int)size);
    }
    put32le(out, slot);
    put32le(out + 4, id);
    put32le(out + 8, r->loads);
    put32le(out + 12, (uint32_t)n);
    reply(m->cmd, out, (uint32_t)(HEAD + n));
}
