/*
 * A block as a WebAssembly module that a web page can play: the preview of an effect package (docs/wvfx_package.md,
 * "Interface, version 1"). tools/wvfx_preview.py builds it with the block's own source, unchanged, and
 * -DWVFX_DESC=<the descriptor's name>, as sdk/wvfx_module.c is for the pedal.
 *
 * It imports nothing. One instance of the module is one instance of the block.
 */
#include "wvfx.h"

#ifndef WVFX_DESC
#error "WVFX_DESC: the name of the block's descriptor"
#endif

#define EXPORT(name) __attribute__((export_name(#name))) name
#define FLOATS       (2 * WVFX_MAX_FRAMES)
#define PAGE         65536u

extern const struct wvfx_desc WVFX_DESC;
extern unsigned char __heap_base;               /* the linker's: past the stack and the data */

static float knobs[WVFX_KNOBS_2], io[FLOATS], aux[FLOATS], send[FLOATS], ret[FLOATS];
static unsigned char status[4096];
static void *state, *buffer;

int EXPORT(fx_abi)(void) { return 1; }
const struct wvfx_desc *EXPORT(fx_desc)(void) { return &WVFX_DESC; }
float *EXPORT(fx_knobs)(void) { return knobs; }
float *EXPORT(fx_io)(void) { return io; }
unsigned char *EXPORT(fx_status_at)(void) { return status; }

int EXPORT(fx_start)(float rate)
{
    uint32_t s = ((uint32_t)&__heap_base + 31u) & ~31u;
    uint32_t b = s + ((WVFX_DESC.state_size + 31u) & ~31u);
    uint32_t end = b + WVFX_DESC.buffer_size, have = (uint32_t)__builtin_wasm_memory_size(0) * PAGE;
    if (end > have && __builtin_wasm_memory_grow(0, (end - have + PAGE - 1u) / PAGE) == (__SIZE_TYPE__)-1)
        return WVFX_ERR_NO_MEMORY;
    state = (void *)s;                          /* zeros, as memory starts */
    buffer = (void *)b;
    const struct wvfx_env env = { .abi = WVFX_DESC.abi, .rate = rate, .max_frames = WVFX_MAX_FRAMES };
    return WVFX_DESC.init(state, buffer, &env, knobs);
}

void EXPORT(fx_block)(uint32_t beat_ms, int enabled)
{
    for (int i = 0; i < FLOATS; i++)
        aux[i] = io[i];
    const struct wvfx_io x = { .io = io, .aux = aux, .send = send, .ret = ret, .knobs = knobs, .beat_ms = beat_ms,
                               .frames = WVFX_MAX_FRAMES, .enabled = enabled != 0 };
    WVFX_DESC.process(state, &x);
    if (WVFX_DESC.poll)
        WVFX_DESC.poll(state, knobs);
}

int EXPORT(fx_status)(int size)
{
    if (!(WVFX_DESC.flags & WVFX_STATUS) || !WVFX_DESC.status || size <= 0)
        return 0;
    return WVFX_DESC.status(state, status, size < (int)sizeof status ? size : (int)sizeof status);
}

/* The Cortex-M7's fused multiply-add, which WebAssembly does not have (the compiler's own would call this one). The
   product is exact in double; the sum is rounded to odd there, so the rounding to float is the only one. */
float fmaf(float a, float b, float c)
{
    double p = (double)a * b, s = p + c, t = s - p, err = (p - (s - t)) + ((double)c - t);
    if (err != 0.0) {
        union { double d; uint64_t u; } v = { s };
        if (!(v.u & 1))
            v.u += (err > 0.0) == (s > 0.0) ? 1 : (uint64_t)-1;
        s = v.d;
    }
    return (float)s;
}