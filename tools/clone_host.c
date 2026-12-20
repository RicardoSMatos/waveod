/*
 * The long IR 2 Clone (blocks/clone/clone.c clone_long_block) built for the PC, for tools/check_clone_long.py.
 *
 *   clone_host CAPTURE CALLS OUT   the block replaying the calls the emulator recorded: CALLS = u32 count, f32 init
 *                                  knobs[15], then per call {u16 frames, u8 enabled, u8 0, f32 knobs[15],
 *                                  f32 io[2 x frames]}; OUT = the io of every call after it
 * CAPTURE is a Clone slot's 0x2000 bytes (studio/waveod_studio/clonecap.py).
 */
#include "sdk/wvfx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const struct wvfx_desc clone_long_block;

static unsigned char *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *p = calloc(1, (size_t)*n + 0x2000);
    if (fread(p, 1, (size_t)*n, f) != (size_t)*n)
        exit(2);
    fclose(f);
    return p;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: clone_host CAPTURE CALLS OUT\n");
        return 2;
    }
    long n;
    unsigned char *cap = slurp(argv[1], &n), *c = slurp(argv[2], &n), *p = c;
    uint32_t count;
    float knobs[WVFX_KNOBS], io[2 * WVFX_MAX_FRAMES];
    memcpy(&count, p, 4);
    memcpy(knobs, p + 4, sizeof knobs);
    p += 4 + sizeof knobs;
    void *state = calloc(1, clone_long_block.state_size);
    struct wvfx_env env = {WVFX_ABI, 44100.0f, WVFX_MAX_FRAMES, 0, 0, cap, 0x2000};
    clone_long_block.init(state, 0, &env, knobs);
    FILE *f = fopen(argv[3], "wb");
    for (uint32_t i = 0; i < count; i++) {
        uint16_t frames;
        memcpy(&frames, p, 2);
        uint8_t enabled = p[2];
        memcpy(knobs, p + 4, sizeof knobs);
        memcpy(io, p + 4 + sizeof knobs, (size_t)frames * 8);
        p += 4 + sizeof knobs + (size_t)frames * 8;
        struct wvfx_io b = {io, io, 0, 0, knobs, 500, frames, enabled, 0};
        clone_long_block.process(state, &b);
        fwrite(io, 8, frames, f);
    }
    fclose(f);
    return 0;
}
