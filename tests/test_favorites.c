/* Favorites: their format (fw/wv_favorite.c), their records (model/favorites.c) and the rig saving and applying them
   (model/rig.c, with the engine stubbed by test_scenes.c). */
#include "fw/wv_favorite.h"
#include "fw/wv_store.h"
#include "model/favorites.h"
#include "model/rig.h"
#include "model/route.h"
#include "test.h"
#include <stdio.h>
#include <string.h>

static void fav(struct favorite *f, const char *name, int menu, uint32_t id, int n)
{
    memset(f, 0, sizeof *f);
    snprintf(f->name, sizeof f->name, "%s", name);
    f->menu = (int8_t)menu;
    f->index = 3;
    f->id = id;
    f->n = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        f->knob[i] = 0.5f * (float)i;
        snprintf(f->knob_name[i], sizeof f->knob_name[i], "P%d", i);
    }
}

static void test_format(void)
{
    static struct favorite f, g;
    static uint8_t buf[FAV_RECORD_MAX];
    fav(&f, "MEU TS", 3, 0x02000010, FAV_KNOBS);
    snprintf(f.knob_name[7], sizeof f.knob_name[7], "%s", "LONG NAME HERE!");
    memset(f.knob_name[9], 0, sizeof f.knob_name[9]);     /* a knob word no parameter uses */
    f.flags = FAV_DEFAULT;
    int n = favorite_encode(&f, buf, sizeof buf);
    CHECK(n > 0 && n <= FAV_RECORD_MAX, "32 knobs and their names fit a record (%d bytes)", n);
    CHECK(favorite_decode(buf, (unsigned)n, &g) == 0 && memcmp(&f, &g, sizeof f) == 0, "read back as written");
    CHECK(favorite_encode(&f, buf, (unsigned)n - 1) == -1, "too little room: refused");

    fav(&g, "", 3, 1, 2);
    CHECK(favorite_encode(&g, buf, sizeof buf) == -1, "no name: refused");
    fav(&g, "X", -1, 1, 2);
    CHECK(favorite_encode(&g, buf, sizeof buf) == -1, "no model: refused");

    /* an unknown chunk is skipped; a chunk running past the end stops the reading */
    fav(&f, "PLATE", 11, 0x0B000001, 4);
    n = favorite_encode(&f, buf, sizeof buf);
    memmove(buf + 4 + 6, buf + 4, (size_t)n - 4);
    const uint8_t extra[6] = { 99, 3, 0, 1, 2, 3 };
    memcpy(buf + 4, extra, sizeof extra);
    CHECK(favorite_decode(buf, (unsigned)n + 6, &g) == 0 && memcmp(&f, &g, sizeof f) == 0, "an unknown chunk skipped");
    CHECK(favorite_decode(buf, 12, &g) == -1 && g.menu == -1, "cut short before the model: not a favorite");
    buf[2] = FAV_VERSION + 1;
    CHECK(favorite_decode(buf, (unsigned)n + 6, &g) == -1, "another version: not read");
}

static void test_records(void)
{
    static struct favorite f, g;
    static int16_t list[FAVORITES];
    wvs_open();
    for (int k = 0; k < FAVORITES; k++)
        favorites_delete(k);
    CHECK(favorites_free() == 0 && favorites_list(list, FAVORITES) == 0, "none at first");

    fav(&f, "SOLO", 5, 0x500, 4);
    CHECK(favorites_put(0, &f) == 0, "written");
    fav(&f, "MEU TS", 3, 0x300, 15);
    f.flags = FAV_DEFAULT;
    favorites_put(1, &f);
    fav(&f, "CRUNCH", 3, 0x301, 15);
    favorites_put(2, &f);
    CHECK(favorites_get(1, &g) == 0 && strcmp(g.name, "MEU TS") == 0 && g.n == 15 && g.knob[3] == 1.5f,
          "read back");
    CHECK(favorites_find("CRUNCH") == 2 && favorites_find("crunch") == -1 && favorites_free() == 3, "found by name");
    int n = favorites_list(list, FAVORITES);
    CHECK(n == 3 && list[0] == 2 && list[1] == 1 && list[2] == 0, "listed by category, then name (%d %d %d)",
          list[0], list[1], list[2]);
    CHECK(favorites_default(3, 0x300) == 1 && favorites_default(3, 0x301) == -1, "the model's default");

    fav(&f, "MEU TS 2", 3, 0x300, 15);       /* another default for the same model takes the mark */
    f.flags = FAV_DEFAULT;
    favorites_put(3, &f);
    CHECK(favorites_default(3, 0x300) == 3 && favorites_get(1, &g) == 0 && !(g.flags & FAV_DEFAULT),
          "one default per model");

    CHECK(favorites_delete(0) == 0 && favorites_get(0, &g) == -1 && favorites_free() == 0, "deleted");
    wvs_open();                             /* as after a restart */
    CHECK(favorites_get(0, &g) == -1 && favorites_get(3, &g) == 0 && favorites_list(list, FAVORITES) == 3,
          "still so after reading the store again");
    for (int k = 0; k < FAVORITES; k++)
        favorites_delete(k);
}

void test_favorites(void)
{
    test_format();
    test_records();
}

/* the rig: a block saved and given back, into its own block, into an empty cell, by name, and as the model's
   default; needs the firmware's library */
void test_favorites_rig(void)
{
    static struct rig r;
    static struct favorite f, g;
    CHECK(rig_init(&r, RIG_AVOID_NONE) == 0, "rig with the library");
    rig_load(&r, 0);
    int slot = -1;
    for (int pos = 0; pos < r.preset.count && slot < 0; pos++) {
        int s = r.preset.order[pos];
        if (rig_param_count(&r, s) >= 2)
            slot = s;
    }
    CHECK(slot >= 0, "a block with parameters in 01A");
    if (slot < 0)
        return;
    struct rig_param p0, p1;
    rig_param(&r, slot, 0, &p0);
    rig_param(&r, slot, 1, &p1);
    float want0 = p0.def.min + (p0.def.max - p0.def.min) * 0.25f, want1 = p1.def.min + (p1.def.max - p1.def.min) * 0.75f;
    rig_param_set(&r, slot, 0, want0);
    rig_param_set(&r, slot, 1, want1);
    rig_param(&r, slot, 0, &p0);
    rig_param(&r, slot, 1, &p1);
    want0 = p0.value;
    want1 = p1.value;
    CHECK(rig_favorite_of(&r, slot, "MEU BLOCO", &f) == 0 && f.id == r.preset.slot[slot].id && f.n == PRESET_KNOBS_V1 &&
          f.knob_name[p0.def.idx][0], "saved: model, %d knob words, names (%s)", f.n, f.knob_name[p0.def.idx]);

    rig_param_set(&r, slot, 0, p0.def.max);
    rig_param_set(&r, slot, 1, p1.def.min);
    CHECK(rig_favorite_apply(&r, &f, slot, -1) == slot && r.preset.slot[slot].knobs[p0.def.idx] == want0 &&
          r.preset.slot[slot].knobs[p1.def.idx] == want1, "applied to its block: the values back");

    int cell = -1;
    for (int c = 0; c < ROUTE_CELLS && cell < 0; c++)
        if (route_slot_at(&r.preset, c) < 0)
            cell = c;
    int s2 = cell >= 0 ? rig_favorite_apply(&r, &f, -1, cell) : -1;
    CHECK(s2 >= 0 && s2 != slot && r.preset.slot[s2].id == f.id && r.preset.slot[s2].knobs[p0.def.idx] == want0 &&
          r.preset.route.cell[s2] == cell, "applied into empty cell %d: a new block, the same values", cell);

    /* scenes in play, knobs captured by the scenes (KNOBS NA CENA: AUTO): the values are the block's, no scene
       parameter is made on the way (the Studio's block clipboard pastes through here) */
    int auto_was = r.scene_auto, mode_was = r.scene_mode;
    r.scene_auto = 1;
    r.scene_mode = 1;
    rig_scene(&r, 1);
    rig_param_set(&r, slot, 0, p0.def.max);         /* turned in scene 2: parameter 1 is a scene's from now on */
    r.preset_wide++;                                /* parameter 2 moved without becoming one */
    rig_param_set(&r, slot, 1, p1.def.min);
    r.preset_wide--;
    int sp0 = rig_scene_param(&r, slot, 0), sp1 = rig_scene_param(&r, slot, 1);
    CHECK(rig_scene_editing(&r) && rig_favorite_apply(&r, &f, slot, -1) == slot && !rig_scene_param(&r, slot, 1) &&
          r.preset.slot[slot].knobs[p1.def.idx] == want1 && sp0 && !sp1,
          "scenes in play: parameter 2 applied to the block, not captured by the scenes");
    rig_scene(&r, 0);
    r.scene_auto = auto_was;
    r.scene_mode = mode_was;

    /* the knob words moved: the names put them back */
    g = f;
    int a = p0.def.idx, b = p1.def.idx;
    g.knob[a] = f.knob[b];
    g.knob[b] = f.knob[a];
    memcpy(g.knob_name[a], f.knob_name[b], sizeof g.knob_name[a]);
    memcpy(g.knob_name[b], f.knob_name[a], sizeof g.knob_name[b]);
    rig_param_set(&r, slot, 0, p0.def.max);
    rig_param_set(&r, slot, 1, p1.def.min);
    rig_favorite_apply(&r, &g, slot, -1);
    CHECK(r.preset.slot[slot].knobs[a] == want0 && r.preset.slot[slot].knobs[b] == want1,
          "knob words in other places: matched by name");

    g = f;
    g.id = 0x7EADBEEF;
    CHECK(rig_favorite_apply(&r, &g, slot, -1) == -2, "a model not on the pedal: refused");

    /* the model's default: choosing it starts from the favorite's values */
    wvs_open();
    f.flags = FAV_DEFAULT;
    CHECK(favorites_put(5, &f) == 0, "saved as the model's default");
    int menu = r.preset.slot[slot].menu, index = r.preset.slot[slot].index, other = index ? 0 : 1;
    CHECK(rig_replace(&r, slot, menu, other) == 0 && r.preset.slot[slot].index == other, "another model in the block");
    CHECK(rig_replace(&r, slot, menu, index) == 0 && r.preset.slot[slot].knobs[p0.def.idx] == want0 &&
          r.preset.slot[slot].knobs[p1.def.idx] == want1, "the model chosen again: the default favorite's values");
    favorites_delete(5);
    rig_replace(&r, slot, menu, other);
    rig_replace(&r, slot, menu, index);
    CHECK(r.preset.slot[slot].knobs[p0.def.idx] == p0.def.def, "no default: the model's own defaults");
}
