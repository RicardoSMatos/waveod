/*
 * A block with its own screen in its module (tests/screen_editor.c), for tools/check_module_editor.py: a gain in dB.
 * SCREEN_BLOCK_N makes several of them (ids and names of their own).
 */
#include "sdk/wvfx.h"

#ifndef SCREEN_BLOCK_N
#define SCREEN_BLOCK_N 0
#endif
#define TEXT_(n) #n
#define TEXT(n) TEXT_(n)

static const struct wvfx_param params[] = {
    { .name = "Gain", .min = -24, .max = 12, .step = 1, .def = -6, .knob = 0 },
    { .name = "Pan", .min = -100, .max = 100, .step = 1, .def = 0, .knob = 1 },
};

static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    (void)state; (void)buffer; (void)env; (void)knobs;
    return 0;
}

static void process(void *state, const struct wvfx_io *io)
{
    (void)state;
    if (!io->enabled)
        return;
    float g = wvfx_db(io->knobs[0]), p = io->knobs[1] * 0.01f;
    float l = g * (p > 0 ? 1.0f - p : 1.0f), r = g * (p < 0 ? 1.0f + p : 1.0f);
    for (int i = 0; i < io->frames; i++) {
        io->io[2 * i] *= l;
        io->io[2 * i + 1] *= r;
    }
}

const struct wvfx_desc screen_block_block = {
    .magic = WVFX_MAGIC, .abi = WVFX_ABI, .id = WVFX_ID(WVFX_FX, 0x7e00 + SCREEN_BLOCK_N), .menu = WVFX_FX,
    .nparams = 2, .name = "Screen " TEXT(SCREEN_BLOCK_N), .category = "Test", .params = params,
    .state_size = 4, .init = init, .process = process,
};