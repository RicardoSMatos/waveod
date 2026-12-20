/*
 * A Clone capture for the long IR 2 variant (blocks/clone/clone.c, clone_long_block): the original's own capture
 * format (clone.c's header) with "WVCL" in its first 4 bytes. The original's Clone module never reads them, so on
 * the original firmware such a slot plays as one of its own captures (IR 2 cut at 1024 taps); waveod plays it on
 * clone_long_block, which keeps IR 2 up to 1920 taps (a slot holds 1886 of them after a 128-tap IR 1) and IR 1 up
 * to 256. The Studio writes it (waveod_studio/clonecap.py, docs/clone_import.md).
 *
 *   0x00  "WVCL"
 *   0x08  CRC-16 (Modbus) of 0x0c..0x2288, big-endian, as the original's editor writes its own; not checked here
 *   0x12, 0x13  0 (as the original wants)
 *   0x18  the model, 0x78..0x87 the two IRs' offsets and lengths, 0x88 the data: clone.c
 */
#pragma once

#include <stdint.h>

#define CLONE_LONG_MAGIC 0x4C435657u            /* "WVCL" */

static inline int clone_long_is(const void *data, uint32_t size)
{
    const uint8_t *d = (const uint8_t *)data;
    if (!d || size < 0x88)
        return 0;
    uint32_t magic, len1, len2;
    __builtin_memcpy(&magic, d, 4);
    __builtin_memcpy(&len1, d + 0x7c, 4);
    __builtin_memcpy(&len2, d + 0x84, 4);
    return magic == CLONE_LONG_MAGIC && !d[0x12] && !d[0x13] && len1 && len2;
}
