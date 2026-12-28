/*
 * 32 knob words per block (fw/preset_format.h PRESET_KNOBS): a block of a waveod library (fw/wv_library.h) with
 * parameters past the original's 15, in a preset: what is loaded, edited, stored, and what the blocks that stay
 * within the 15 store (the same as ever).
 */
#include "fw/flash_map.h"
#include "fw/wv_library.h"
#include "fw/wv_preset.h"
#include "fw/wv_store.h"
#include "host/host.h"
#include "model/favorites.h"
#include "model/rig.h"
#include "sdk/wvfx.h"
#include "test.h"
#include "fw/crc32.h"
#include <string.h>

#define WIDE_ID WVFX_ID(WVFX_VOL, 0x7F20)
#define SMALL_ID WVFX_ID(WVFX_VOL, 0x7F21)

static const uint8_t wide_idx[] = { 0, 14, 15, 20, 31 }, small_idx[] = { 0, 1 };

/* parameter k's default: its word's number, in tenths */
static float def_of(int idx)
{
    return (float)idx / 10.0f;
}

static uint32_t put32(uint8_t *p, uint32_t v)
{
    memcpy(p, &v, 4);
    return 4;
}

static uint32_t entry(uint8_t *e, uint32_t id, const char *name, const uint8_t *idx, int n)
{
    uint8_t *str = e + 24 + 24 * n;
    uint32_t used = (uint32_t)strlen(name) + 1, size;
    memcpy(str, name, used);
    memcpy(str + used, "Test\0P", 7);
    put32(e + 8, id);
    put32(e + 12, 0xffffffffu);
    memset(e + 16, 0, 8);
    e[16] = (uint8_t)n;
    e[22] = (uint8_t)used;                          /* the category */
    for (int k = 0; k < n; k++) {
        uint8_t *p = e + 24 + 24 * k;
        float f[4] = { 0.0f, 10.0f, 0.1f, def_of(idx[k]) };
        p[0] = p[1] = 0xff;                         /* no unit */
        p[2] = (uint8_t)(used + 5), p[3] = 0;       /* the name */
        memcpy(p + 4, f, 16);
        p[20] = idx[k], p[21] = p[22] = 0, p[23] = 0xff;
    }
    size = (24 + 24 * (uint32_t)n + used + 7 + 7) & ~7u;
    put32(e, size);
    put32(e + 4, size);
    return size;
}

/* a library of the two blocks (without code: nothing runs them here), in the flash */
static void put_library(void)
{
    static uint8_t img[1024];
    memset(img, 0, sizeof img);
    uint32_t lists = 0x18 + 4 * 16, at = lists;
    uint8_t *slot = 0;
    memcpy(img, "WVLB", 4);
    put32(img + 0x04, lists);
    put32(img + 0x14, 16);
    for (int m = 0; m < 16; m++) {
        put32(img + 0x18 + 4 * m, at);
        put32(img + at, m == MENU_VOL ? 2 : 0);
        at += 4;
        if (m == MENU_VOL) {
            slot = img + at;
            at += 8;
        }
    }
    at = (at + 7) & ~7u;
    put32(img + 0x08, at);
    put32(slot, at);
    at += entry(img + at, WIDE_ID, "Wide", wide_idx, sizeof wide_idx);
    put32(slot + 4, at);
    at += entry(img + at, SMALL_ID, "Small", small_idx, sizeof small_idx);
    put32(img + 0x0C, at);
    put32(img + 0x10, crc32(0, img + 0x18, at - 0x18));
    memcpy(host_flash_image() + FLASH_WV_LIBRARY, img, sizeof img);
}

/* words stored for `slot` in an encoded preset, -1 = no such slot; their values at *f */
static int stored(const uint8_t *b, int n, int slot, const uint8_t **f)
{
    for (int at = 4; at + 3 <= n; at += 3 + (b[at + 1] | b[at + 2] << 8))
        if (b[at] == 4 && b[at + 3] == slot) {      /* the SLOT chunk of fw/wv_preset.c */
            *f = b + at + 3 + 10;
            return b[at + 3 + 9];
        }
    return -1;
}

static float word(const uint8_t *f, int k)
{
    float v;
    memcpy(&v, f + 4 * k, 4);
    return v;
}

void test_params32_rig(void)
{
    static struct rig r;
    static uint8_t buf[WVP_MAX];
    static struct favorite fav;
    const uint8_t *f = 0;
    uint8_t *lib = host_flash_image() + FLASH_WV_LIBRARY;
    memset(host_flash_image() + FLASH_WV_STORE, 0xff, FLASH_WV_STORE_SIZE);
    put_library();
    CHECK(rig_init(&r, RIG_AVOID_NONE) == 0, "rig with a library of waveod's");
    int menu = MENU_VOL, wide = 0, small = 0;
    int ok = catalog_resolve(&r.cat, &menu, WIDE_ID, &wide) == RESOLVE_EXACT &&
             catalog_resolve(&r.cat, &menu, SMALL_ID, &small) == RESOLVE_EXACT;
    CHECK(ok, "the two blocks in the catalog");
    if (!ok)
        return;

    static struct preset p;
    preset_clear(&p, "WIDE");
    r.preset = p;
    int a = rig_place(&r, 0, MENU_VOL, wide), b = rig_place(&r, 1, MENU_VOL, small);
    CHECK(a >= 0 && b >= 0 && rig_param_count(&r, a) == 5, "both in a preset");
    struct preset_slot *s = &r.preset.slot[a];
    CHECK(s->knobs[15] == def_of(15) && s->knobs[20] == def_of(20) && s->knobs[31] == def_of(31) && s->kn == 32,
          "chosen: every parameter at its default");
    rig_param_set(&r, a, 3, 7.0f);
    rig_param_set(&r, a, 4, 9.0f);
    CHECK(s->knobs[20] == 7.0f && s->knobs[31] == 9.0f, "parameters on words 20 and 31 turned");

    int n = wvp_encode(&r.preset, buf, sizeof buf);
    CHECK(stored(buf, n, a, &f) == 32 && word(f, 20) == 7.0f && word(f, 31) == 9.0f, "stored: 32 words");
    CHECK(stored(buf, n, b, &f) == PRESET_KNOBS_V1, "a block within the original's 15: 15 words, as ever");

    /* a scene's value and a pedal on words past the 15, through the flash */
    r.scene_mode = 1;
    CHECK(rig_scene_param_toggle(&r, a, 4) == 1, "word 31: a scene parameter");
    rig_scene(&r, 2);
    rig_param_set(&r, a, 4, 2.0f);
    struct preset_controls *c = &r.preset.controls;
    c->c[c->count++] = (struct control){ .key = CK_EXP2, .modes = 7, .action = CA_PARAM, .slot = (int8_t)a, .arg = 20,
                                         .off = 0.0f, .on = 10.0f };
    CHECK(rig_save(&r, 7) == 0, "saved");
    rig_load(&r, 0);
    rig_load(&r, 7);
    CHECK(s->id == WIDE_ID && s->kn == 32 && s->knobs[20] == 7.0f && s->knobs[31] == 2.0f, "loaded again: the same");
    rig_scene(&r, 0);
    CHECK(s->knobs[31] == 9.0f, "scene 1: its value of word 31 (%g)", (double)s->knobs[31]);
    rig_exp(&r, 2, 1.0f);
    CHECK(s->knobs[20] == 10.0f, "EXP 2 moves word 20 (%g)", (double)s->knobs[20]);

    /* a favorite: every word; into another block of the model, by the words it has */
    CHECK(rig_favorite_of(&r, a, "WIDE", &fav) == 0 && fav.n == 32 && fav.knob[31] == 9.0f, "a favorite: %d words", fav.n);
    CHECK(rig_favorite_of(&r, b, "SMALL", &fav) == 0 && fav.n == PRESET_KNOBS_V1, "of the small block: %d", fav.n);

    /* another model in its place, and back: nothing of the words past the 15 is left */
    s->knobs[25] = 5.0f;
    CHECK(rig_replace(&r, a, MENU_VOL, small) == 0 && s->kn == PRESET_KNOBS_V1 && s->knobs[20] == 0.0f &&
          s->knobs[25] == 0.0f, "replaced: 15 words again");
    CHECK(rig_replace(&r, a, MENU_VOL, wide) == 0 && s->kn == 32 && s->knobs[20] == def_of(20) && s->knobs[25] == 0.0f,
          "and back: defaults");

    /* stored with 15 words (a firmware from before, or the block had fewer parameters): the rest at the defaults;
       with 21: only the ones past those */
    static const struct { int have; float w20, w31; } kept[] = { { 15, 2.0f, 3.1f }, { 21, 6.0f, 3.1f }, { 32, 6.0f, 6.0f } };
    for (int i = 0; i < 3; i++) {
        preset_clear(&p, "SHORT");
        p.slot[0].menu = MENU_VOL;
        p.slot[0].id = WIDE_ID;
        p.slot[0].on = 1;
        p.slot[0].kn = (uint8_t)kept[i].have;
        for (int k = 0; k < PRESET_KNOBS; k++)
            p.slot[0].knobs[k] = 6.0f;
        p.count = 1;
        p.order[0] = 0;
        n = wvp_encode(&p, buf, sizeof buf);
        CHECK(stored(buf, n, 0, &f) == kept[i].have && wvp_decode(buf, (unsigned)n, &p) == 0, "%d words stored", kept[i].have);
        rig_resolve(&r, &p);
        const struct preset_slot *q = &p.slot[0];
        CHECK(q->knobs[14] == 6.0f && q->knobs[20] == kept[i].w20 && q->knobs[31] == kept[i].w31 && q->kn == 32,
              "... read: word 20 %g, word 31 %g", (double)q->knobs[20], (double)q->knobs[31]);
    }

    /* the module not installed: what was stored goes through a load and a save */
    memset(lib, 0xff, 1024);
    CHECK(rig_init(&r, RIG_AVOID_NONE) == 0, "the library gone");
    rig_load(&r, 7);
    CHECK(r.preset.slot[a].id == WIDE_ID && rig_save(&r, 8) == 0, "the preset still loads and is saved");
    put_library();
    rig_init(&r, RIG_AVOID_NONE);
    rig_load(&r, 8);
    CHECK(s->id == WIDE_ID && s->knobs[20] == 7.0f && s->knobs[31] == 2.0f, "installed again: its 32 words are there");

    memset(lib, 0xff, 1024);
    memset(host_flash_image() + FLASH_WV_STORE, 0xff, FLASH_WV_STORE_SIZE);
}
