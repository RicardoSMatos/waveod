/*
 * The editor a block's module carries (sdk/wvui_image.h): found and checked where the module is, then copied and its
 * addresses set. Nothing here runs it, so all of it is tested on the PC (tests/test_editor_image.c); ui/block_ui.c does.
 */
#pragma once

#include <stdint.h>

struct editor_image {
    const uint8_t *data;                        /* the image, in the module */
    const uint8_t *fix;                         /* its list */
    uint32_t size, nfix, crc;
    uint32_t editor;                            /* its struct wvui_editor, an offset */
    uint32_t state_size;
    const char *name;                           /* its button's word, in the module */
};

/* The editor in module `elf` for the block `id`, for a firmware whose table (struct wvui) is `table` bytes on the pedal.
   1 = there is one that can run here; 0 = none, or one that is damaged, another block's or a later firmware's. */
int editor_image_find(const uint8_t *elf, uint32_t elf_size, uint32_t id, uint32_t table, struct editor_image *out);

/* The image copied to `to` (WVUI_IMAGE_MAX bytes), which the CPU sees at `at`. 0 = done, -1 = it is damaged: nothing of
   it may run. */
int editor_image_load(const struct editor_image *im, uint8_t *to, uint32_t at);