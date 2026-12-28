/*
 * waveod's favorites (block presets): a block saved by name, its model and knob values, to be put into any preset
 * (model/favorites.h keeps them, one record each). The format, like waveod's presets (fw/wv_preset.h):
 *
 *   "WF" u8 version u8 flags, then chunks {u8 tag, u16 length (little endian), bytes}
 *
 *   1 NAME    the name (up to FAV_NAME_LEN bytes)
 *   2 MODEL   i8 menu, i16 index, u32 id (the id finds the model again; menu / index are where it was)
 *   3 KNOBS   u8 n (up to FAV_KNOBS), f32 knob[n]: the slot's knob words, as a preset's SLOT chunk holds them
 *   4 NAMES   n x {u8 length, bytes}: the parameter that uses knob word i ("" = none), so the values go back to
 *             the right parameters if a model's knobs move
 *
 * flags: FAV_DEFAULT = the model's own values: choosing the model starts from them instead of its defaults.
 * A reader skips the tags it does not know. FAV_KNOBS is as many words as a preset slot keeps
 * (PRESET_KNOBS); a favorite has the ones its slot stored (15 unless the effect uses more).
 */
#pragma once

#include <stdint.h>

#define FAV_VERSION    1
#define FAV_NAME_LEN   16
#define FAV_KNOBS      32
#define FAV_PNAME_LEN  15
#define FAV_DEFAULT    0x01
#define FAV_RECORD_MAX (4 + 3 + FAV_NAME_LEN + 3 + 7 + 3 + 1 + 4 * FAV_KNOBS + 3 + FAV_KNOBS * (1 + FAV_PNAME_LEN))

struct favorite {
    char name[FAV_NAME_LEN + 1];
    uint8_t flags;                          /* FAV_x */
    int8_t menu;
    int16_t index;
    uint32_t id;
    uint8_t n;                              /* knob words kept */
    float knob[FAV_KNOBS];
    char knob_name[FAV_KNOBS][FAV_PNAME_LEN + 1];
};

/* Encode into out (room for `max` bytes); the length, or -1 when it does not fit or is not a favorite. */
int favorite_encode(const struct favorite *f, uint8_t *out, unsigned max);

/* Decode; -1 when the data is not a favorite (it needs a name and a model; out is then cleared). */
int favorite_decode(const uint8_t *in, unsigned len, struct favorite *out);
