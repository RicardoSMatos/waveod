/*
 * Not an effect: a block with as many parameters as a slot has knob words, for tools/check_params32.py. The left
 * output is the input times Gain L (word 31), the right one times Gain R (word 15, the first past the original's); the
 * others do nothing. Their lists and names are long so that one block does not fit in one answer of the editor
 * protocol, nor a chain of them.
 */
#include "sdk/wvfx.h"

#define LIST "Option number one\0Option number two\0Option number three\0Option number four\0Option number five\0" \
             "Option number six\0Option number seven\0Option number eight\0Option number nine\0Option number ten\0"
#define P(n) { "Wide parameter " #n, 0.0f, 9.0f, 1.0f, (float)((n) % 10), n, 0, 0, 0, LIST, 0 }
#define G(name, def, k) { name, 0.0f, 1.0f, 0.01f, def, k, 0, 0, 0, 0, "%.2f" }

static const struct wvfx_param params[] = {
    P(0), P(1), P(2), P(3), P(4), P(5), P(6), P(7), P(8), P(9), P(10), P(11), P(12), P(13), P(14), G("Gain R", 0.25f, 15),
    P(16), P(17), P(18), P(19), P(20), P(21), P(22), P(23), P(24), P(25), P(26), P(27), P(28), P(29), P(30),
    G("Gain L", 0.5f, 31),
};

struct state {
    uint32_t abi;
};

static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    (void)buffer;
    (void)knobs;
    ((struct state *)state)->abi = env->abi;
    return env->abi != WVFX_ABI;                    /* what the block was built for is what it gets */
}

static void process(void *state, const struct wvfx_io *io)
{
    (void)state;
    float l = io->enabled ? io->knobs[31] : 1.0f, r = io->enabled ? io->knobs[15] : 1.0f;
    for (int f = 0; f < io->frames; f++) {
        io->io[2 * f] *= l;
        io->io[2 * f + 1] *= r;
    }
}

const struct wvfx_desc wide_block_block = {
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_VOL, 0x7F20),
    .menu = WVFX_VOL,
    .nparams = sizeof params / sizeof params[0],
    .name = "Wide Block",
    .category = "Test",
    .params = params,
    .state_size = sizeof(struct state),
    .init = init,
    .process = process,
};
