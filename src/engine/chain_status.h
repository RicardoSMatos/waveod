/*
 * What a block shows of itself as it runs (sdk/wvfx.h: WVFX_STATUS, status), asked of the block in a slot of the
 * chain. Main loop. For the block's editor (ui/block_ui.c gives it to the editor as its table's status).
 *
 * Inline, so that it is its caller's code wherever that is (the screens run from SDRAM; the chain's own code is
 * the audio path's).
 */
#pragma once

#include "engine/chain.h"
#include "engine/pools.h"
#include "sdk/wvfx.h"

/* Up to `size` bytes of the status of the block in `slot` into `out`; how many, 0 = it gives none (a block without
   one, a slot that does not run). A module's descriptor is read past poll only with WVFX_STATUS, and then only
   when all of it and the function are inside what was loaded. */
static inline __attribute__((always_inline)) int chain_status(const struct chain *c, int slot, void *out, int size)
{
    if (slot < 0 || slot >= PRESET_SLOTS || size <= 0)
        return 0;
    const struct chain_slot *s = &c->slot[slot];
    const struct wvfx_desc *d = s->block;
    if (s->menu < 0 || !d || s->status != MODULE_OK || !(d->flags & WVFX_STATUS))
        return 0;
    if (s->mod.desc && !pool_ptr(s->mod.desc, sizeof(struct wvfx_desc)))
        return 0;
    int (*fn)(const void *, void *, int) = d->status;
    if (!fn || (s->mod.desc && !pool_ptr((uint32_t)(uintptr_t)fn & ~1u, 2)))
        return 0;
    int n = fn(s->state, out, size);
    return n < 0 ? 0 : n > size ? size : n;
}
