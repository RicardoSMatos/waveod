/*
 * A block's status (sdk/wvfx.h: WVFX_STATUS, status) asked of a slot of the chain (engine/chain_status.h):
 *   - given only by a block that says it has one (the flag), that has the function, in a slot that runs;
 *   - what follows poll in the descriptor of a block without the flag is never read as a function;
 *   - no more bytes than asked for, whatever the block returns;
 *   - a module's (a descriptor in the pools): only when all of it is inside what was loaded.
 */
#include "engine/chain_status.h"
#include "test.h"
#include <string.h>

static int calls;

static int give(const void *state, void *out, int size)
{
    const uint8_t *from = state;
    calls++;
    for (int i = 0; i < size && i < 6; i++)
        ((uint8_t *)out)[i] = from[i];
    return size < 6 ? size : 6;
}

static int too_many(const void *state, void *out, int size)
{
    (void)state;
    calls++;
    memset(out, 0x55, (size_t)size);
    return size + 100;
}

static int negative(const void *state, void *out, int size)
{
    (void)state; (void)out; (void)size;
    calls++;
    return -3;
}

static struct chain c;

void test_status(void)
{
    static const uint8_t state[6] = { 1, 2, 3, 4, 5, 6 };
    struct wvfx_desc with = { .magic = WVFX_MAGIC, .abi = WVFX_ABI, .flags = WVFX_STATUS, .status = give };
    struct wvfx_desc without = with, none = with;
    uint8_t out[8];
    without.flags = 0;                          /* the field is there (a built-in's), the block does not say so */
    none.status = 0;

    memset(&c, 0, sizeof c);
    for (int i = 0; i < PRESET_SLOTS; i++)
        c.slot[i].menu = -1;
    struct chain_slot *s = &c.slot[2];
    s->menu = WVFX_FX;
    s->status = MODULE_OK;
    s->state = (void *)(uintptr_t)state;
    s->block = &with;

    memset(out, 0xEE, sizeof out);
    CHECK(chain_status(&c, 2, out, sizeof out) == 6 && memcmp(out, state, 6) == 0 && out[6] == 0xEE, "the block's bytes");
    CHECK(chain_status(&c, 2, out, 4) == 4, "no more than asked for");
    calls = 0;
    CHECK(chain_status(&c, 2, out, 0) == 0 && chain_status(&c, -1, out, 8) == 0 &&
          chain_status(&c, PRESET_SLOTS, out, 8) == 0 && chain_status(&c, 1, out, 8) == 0 && calls == 0,
          "no room, no such slot, an empty slot: %d calls", calls);

    s->block = &without;
    CHECK(chain_status(&c, 2, out, 8) == 0 && calls == 0, "a block that does not say it has one: %d calls", calls);
    s->block = &none;
    CHECK(chain_status(&c, 2, out, 8) == 0, "a block that says so and has none");

    s->block = &with;
    s->status = MODULE_INIT_FAILED;
    CHECK(chain_status(&c, 2, out, 8) == 0 && calls == 0, "a slot that does not run: %d calls", calls);
    s->status = MODULE_OK;

    with.status = too_many;
    CHECK(chain_status(&c, 2, out, 5) == 5, "a block that returns more than there is room for");
    with.status = negative;
    CHECK(chain_status(&c, 2, out, 5) == 0, "a block that returns less than nothing");

    /* a module's descriptor is in the pools; one that is not all there (here: nowhere in them) is not called */
    with.status = give;
    s->mod.desc = 0x00000010u;
    calls = 0;
    CHECK(chain_status(&c, 2, out, 8) == 0 && calls == 0, "a module's descriptor outside what was loaded: %d calls", calls);
}
