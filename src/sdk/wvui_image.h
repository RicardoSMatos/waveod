/*
 * A block's editor inside its module (tools/wvfx.py build): one more section of the module's ELF, which the loader of
 * the block (engine/module_loader.c) does not look at, so a firmware from before it plays the block and shows its rows.
 *
 *   section WVUI_SECTION, SHT_PROGBITS, no flags (nothing loads it with the block), all fields little endian:
 *
 *     struct wvui_image, then the rest of the image: the editor's code and constants, linked at 0 (sdk/wvui_image.ld);
 *     then nfix words: the offsets in the image of its absolute addresses, in rising order.
 *
 * An address in the image is an offset from its start (a function's with bit 0 set), and 0 is none: the header is at 0.
 * To run it: copy `size` bytes to RAM, add the place it was copied to to every word the list names.
 */
#pragma once

#include <stdint.h>

#define WVUI_SECTION      ".wvui"
#define WVUI_IMAGE_MAGIC  0x49555657u           /* "WVUI" */
#define WVUI_IMAGE_FORMAT 1u
#define WVUI_IMAGE_MAX    0x8000u               /* the most an image takes: the room the firmware keeps for one */
#define WVUI_STATE_MAX    0x10000u              /* ... and an editor's state */
#define WVUI_NAME_MAX     16                    /* its button's word, with its end */

struct wvui_image {
    uint32_t magic, format;
    uint32_t size;                              /* bytes of the image, this header with it (a multiple of 4) */
    uint32_t entry;                             /* its struct wvui_entry (sdk/wvui.h) */
    uint32_t nfix;
    uint32_t crc;                               /* CRC-32 of what follows this header, the list with it */
};