/*
 * Block editors (sdk/wvui.h): the list of the blocks that have one, the screen that shows it and the table of
 * functions it is drawn with, which is all an editor sees of the firmware's UI.
 *
 * The editors: the firmware's own (editors[], ui/editors/) and those the build was given from outside the tree
 * (entries[]: struct wvui_entry, by the block's id; CMakeLists.txt's WAVEOD_EDITORS). One built for more of the
 * table than this firmware has is not run (editors.h's editor_runs): its block is edited with its rows.
 *
 * And the one a block's module carries (sdk/wvui_image.h), which goes before the firmware's own for that block. Its code
 * is copied to a place of its own in the SDRAM (engine/pools.h EDITOR_CODE) when its screen is built, so nothing of it
 * reads the flash, and stays there until another editor is built. While it runs safety_editor says whose it is: a crash
 * in it turns that editor off and leaves the preset alone (app/recovery.c).
 *
 * The screen: the top bar with the editor's title and the scene, the editor's area, the dock. An editor with
 * WVUI_PILLS is one more view of the edit screen: that screen's title and its line of pills (widgets/edit_bar.h)
 * stay on top, the editor's own pill lit (a tap = back to the rows; Spectrum = back to the rows with it), and the
 * area is that much lower. One editor is built at a time, when its screen is first shown for a block: its things
 * live in the area until another block's editor takes it, and its state (the editor's own memory, zeroed then) as
 * long. Leaving and coming back finds both as they were; when the screens are built again (the language, the
 * theme) the editor makes its things again on the same state. The screen closes when the block it shows is no
 * longer there (the preset loaded, the slot's effect changed).
 *
 * Controls: knobs 1-3, MENU (turn and press) and EFX go to the editor. What it does not use: a knob turns the
 * parameter its card of the dock was given (dock_param), EXP = what controls the one turned last, and with the
 * pills EFX = on/off and CTRL = models, as on the edit screen. EXIT = back; the others as on every screen.
 * Touch on a parameter's card: drag sideways = turn its knob, hold = what controls it; on its options: tap = choose.
 * A card the editor words itself (dock_param_as) is a parameter's card all the same.
 *
 * An editor with a `live` is called every LIVE_MS while it shows, and reads there what its block shows of itself
 * as it runs (the table's status: engine/chain_status.h).
 */
#include "ui/block_ui.h"
#include "engine/cabir.h"
#include "engine/chain_status.h"
#include "model/control.h"
#include "engine/pools.h"
#include "fw/bytes.h"
#include "platform/cpu.h"
#include "platform/safety.h"
#include "platform/time.h"
#include "sdk/wvfx.h"
#include "sdk/wvui_image.h"
#include "ui/editor_image.h"
#include "ui/editors/editors.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/widgets/dock.h"
#include "ui/widgets/edit_bar.h"
#include "ui/widgets/segs.h"
#include "ui/widgets/top_bar.h"
#include "wvui_entries.h"                       /* generated: WVUI_ENTRIES(X), the editors the build was given */
#include <stdarg.h>
#include <string.h>
#include "platform/sdram.h"
#include "ui/sdram_code.h"           /* last: this screen runs from SDRAM */

#define THINGS 24                               /* things of an editor with a draw or a touch function */
#define LIVE_MS 50                              /* an editor's live: this often */
#define PILLS_Y (UI_TOPBAR_H + 2)               /* the pills' line: the edit screen's with the spectrum */
/* a parameter's options on its card of the dock: under its name, as wide as the card's texts */
#define OPT_X   10
#define OPT_Y   22
#define OPT_W   ((UI_W - 2 * UI_GUTTER - (DOCK_CELLS - 1) * UI_GAP) / DOCK_CELLS - 2 * OPT_X)
#define OPT_H   24

/* An editor and its block. first: the index (rig_param order) of the first of the block's own parameters in a slot,
   -1 = not its block. */
struct block_editor {
    int (*first)(const struct rig *r, int slot);
    const struct wvui_editor *editor;
    uint8_t count;                              /* the block's own parameters */
    uint16_t pill, hint;                        /* enum i18n_msg: block_ui_info */
};

/* Poly Synth with its models: the block with all of the editor's parameters (a Poly Synth of before the models has
   fewer, and no editor). SYNTH_TRY_ID: the entry of the user's library the block with its models is tried as while
   the firmware's own has none; to go when it has. */
#define SYNTH_ID     WVFX_ID(WVFX_FX, 12)
#define SYNTH_TRY_ID 0x57017E02u

static int synth_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    if (rig_slot_item(r, slot, &item) != 0 || item.nparams != POLY_SYNTH_EDITOR_PARAMS)
        return -1;
    return item.id == SYNTH_ID || item.id == SYNTH_TRY_ID ? 0 : -1;
}

/* (here and not rig_mic_first in the list: called through a pointer it would be a function of the ITCM's, where
   the model's code is; called from here it is part of this one, in the SDRAM) */
static int mic_first(const struct rig *r, int slot)
{
    return rig_mic_first(r, slot);
}

/* Studio Comp (blocks/studio_comp.c), a module of the library: by its id and its parameters */
#define COMP_ID WVFX_ID(WVFX_DYN, 4)

static int comp_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    return rig_slot_item(r, slot, &item) == 0 && item.id == COMP_ID && item.nparams == STUDIO_COMP_EDITOR_PARAMS ? 0 : -1;
}

/* Spatial Reverb (blocks/spatial_reverb.c), a module of the library too */
#define ROOM_ID WVFX_ID(WVFX_RVB, 4)

static int room_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    return rig_slot_item(r, slot, &item) == 0 && item.id == ROOM_ID && item.nparams == SPATIAL_REVERB_EDITOR_PARAMS ? 0 : -1;
}

/* Graphic EQ (blocks/graphic_eq.c), a module of the library too */
#define SLIDERS_ID WVFX_ID(WVFX_EQ, 2)

static int sliders_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    return rig_slot_item(r, slot, &item) == 0 && item.id == SLIDERS_ID && item.nparams == GRAPHIC_EQ_EDITOR_PARAMS ? 0 : -1;
}

/* Pattern Tremolo (blocks/pattern_tremolo.c), a module of the library too */
#define STEPS_ID WVFX_ID(WVFX_MOD, 7)

static int steps_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    return rig_slot_item(r, slot, &item) == 0 && item.id == STEPS_ID && item.nparams == PATTERN_TREMOLO_EDITOR_PARAMS ? 0 : -1;
}

/* Delay (blocks/delay.c), a module of the library */
#define ECHOES_ID WVFX_ID(WVFX_DLY, 1)

static int echoes_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    return rig_slot_item(r, slot, &item) == 0 && item.id == ECHOES_ID && item.nparams == DELAY_EDITOR_PARAMS ? 0 : -1;
}

/* Pro EQ (blocks/pro_eq.c), a module of the library */
#define CURVE_ID WVFX_ID(WVFX_EQ, 1)

static int curve_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    return rig_slot_item(r, slot, &item) == 0 && item.id == CURVE_ID && item.nparams == PRO_EQ_EDITOR_PARAMS ? 0 : -1;
}

/* Gate SC (blocks/gate_sc.c), the application's own */
#define GATE_ID WVFX_ID(WVFX_DYN, 1)

static int gate_first(const struct rig *r, int slot)
{
    struct catalog_item item;
    return rig_slot_item(r, slot, &item) == 0 && item.id == GATE_ID && item.nparams == GATE_SC_EDITOR_PARAMS ? 0 : -1;
}
/* (hint 0: an editor of the whole block, opened from its pill only) */
static const struct block_editor editors[] = {
    { mic_first, &mic_editor, CABIR_PARAMS, MSG_EDIT_MIC, MSG_EDIT_MIC_ROW },
    { synth_first, &poly_synth_editor, POLY_SYNTH_EDITOR_PARAMS, MSG_EDIT_SYNTH, 0 },
    { comp_first, &studio_comp_editor, STUDIO_COMP_EDITOR_PARAMS, MSG_EDIT_COMP, 0 },
    { room_first, &spatial_reverb_editor, SPATIAL_REVERB_EDITOR_PARAMS, MSG_EDIT_ROOM, 0 },
    { sliders_first, &graphic_eq_editor, GRAPHIC_EQ_EDITOR_PARAMS, MSG_EDIT_SLIDERS, 0 },
    { steps_first, &pattern_tremolo_editor, PATTERN_TREMOLO_EDITOR_PARAMS, MSG_EDIT_STEPS, 0 },
    { echoes_first, &delay_editor, DELAY_EDITOR_PARAMS, MSG_EDIT_ECHOES, 0 },
    { curve_first, &pro_eq_editor, PRO_EQ_EDITOR_PARAMS, MSG_EDIT_CURVE, 0 },
    { gate_first, &gate_sc_editor, GATE_SC_EDITOR_PARAMS, MSG_EDIT_GATE, 0 },
};

/* the editors from outside the tree: the whole of their block's parameters, opened from the pill only */
#define X(e) extern const struct wvui_entry e;
WVUI_ENTRIES(X)
#undef X
#define X(e) &e,
static const struct wvui_entry *const entries[] = { WVUI_ENTRIES(X) 0 };
#undef X

/* the editor of a block */
struct found {
    const struct wvui_editor *editor;           /* 0 = the module's: */
    const struct editor_image *image;
    uint32_t id;                                /* ... and its block */
    uint32_t state_size;
    const char *pill, *hint;                    /* block_ui_info */
    int first, count;                           /* its parameters in the slot's (rig_param order) */
};

struct thing {
    lv_obj_t *obj;
    wvui_draw_fn draw;
    wvui_touch_fn touch;
    int16_t tag;
};

struct wvui_gfx {
    lv_layer_t *layer;
    int x, y;                                   /* the thing's top left on the display */
};

static struct {
    struct ui_ctx *ui;
    lv_obj_t *area;
    struct edit_bar bar;                        /* the edit screen's pills: an editor with WVUI_PILLS */
    struct dock dock;
    int8_t bound[DOCK_CELLS];                   /* the editor's parameter on each card (dock_param), -1 = none */
    struct segs opts[DOCK_CELLS];               /* ... and its options, made when first shown */
    uint8_t opt_made[DOCK_CELLS];
    uint8_t step_n[DOCK_CELLS], step_at[DOCK_CELLS];    /* a card's bar in parts (dock_param_as), 0 = whole */
    uint32_t step_tint[DOCK_CELLS];
    int knob;                                   /* the card whose parameter was turned last */
    const struct wvui_editor *ed;               /* the editor built (its state kept), 0 = none */
    uint32_t module, crc;                       /* it is the one in this block's module (0 = the firmware's), this one */
    void *state;
    int slot, first, count;                     /* its block, its parameters in the slot's */
    uint32_t loads;                             /* rig->loads when it was built: another preset's slot is another block */
    int made;                                   /* its things are in the area */
    int opened, param;                          /* block_ui_open: tell the editor once it is built */
    int close;                                  /* the block is gone: back, from tick */
    uint32_t live_at;                           /* when the editor's live was last called */
    struct thing things[THINGS];
    int nthings;
} s SDRAM_BSS;

static const struct wvui table;
static int showing(const struct ui_ctx *ui);

static int selected_slot(const struct ui_ctx *ui)
{
    return ui->sel < ui->topo.count ? ui->topo.node[ui->sel].slot : -1;
}

#ifndef WAVEOD_HOST
/* the editor in the module of `item`, 0 = none that runs here. Asked at every refresh: the last answer is kept (the
   library's own CRC says when another one is in the flash) */
static const struct editor_image *module_editor(const struct ui_ctx *ui, const struct catalog_item *item)
{
    static struct {
        const uint8_t *elf;
        uint32_t id, library;
        int there;
        struct editor_image image;
    } last SDRAM_BSS;
    const struct library *l = &ui->rig->cat.wvl;
    const uint32_t library = l->base ? rd32(l->base + 0x10) : 0;
    if (!item->engine.elf || item->block || !WVFX_IS_ID(item->id) || settings_editor_is_off(ui->settings, item->id))
        return 0;
    if (item->engine.elf != last.elf || item->id != last.id || library != last.library) {
        last.elf = item->engine.elf;
        last.id = item->id;
        last.library = library;
        last.there = editor_image_find(item->engine.elf, item->engine.elf_size, item->id, table.size, &last.image);
    }
    return last.there ? &last.image : 0;
}

/* its code where it runs: the editor there, 0 = the image is damaged */
static const struct wvui_editor *code_in_place(const struct editor_image *im)
{
    _Static_assert(EDITOR_CODE_SIZE == WVUI_IMAGE_MAX, "the room there is and what a module may bring");
    if (editor_image_load(im, (uint8_t *)EDITOR_CODE, EDITOR_CODE) != 0)
        return 0;
    cpu_code_written((const void *)EDITOR_CODE, im->size);
    return (const struct wvui_editor *)(EDITOR_CODE + im->editor);
}
#else
/* (the simulator runs no module: their code is the pedal's) */
static const struct editor_image *module_editor(const struct ui_ctx *ui, const struct catalog_item *item)
{
    (void)ui;
    (void)item;
    return 0;
}

static const struct wvui_editor *code_in_place(const struct editor_image *im)
{
    (void)im;
    return 0;
}
#endif

/* a call into the editor built, which may be a module's code */
#define RUN(call) do { \
        const uint32_t was_ = safety_editor; \
        safety_editor = s.module; \
        call; \
        safety_editor = was_; \
    } while (0)

static int find(const struct ui_ctx *ui, int slot, struct found *out)
{
    struct catalog_item item;
    if (slot < 0)
        return 0;
    const int known = rig_slot_item(ui->rig, slot, &item) == 0;
    const struct editor_image *im = known ? module_editor(ui, &item) : 0;
    if (im) {
        *out = (struct found){ .image = im, .id = item.id, .state_size = im->state_size, .pill = im->name,
                               .count = item.nparams };
        return 1;
    }
    for (unsigned i = 0; i < sizeof editors / sizeof editors[0]; i++) {
        int k = editors[i].first(ui->rig, slot);
        if (k >= 0 && editor_runs(editors[i].editor, table.size)) {
            *out = (struct found){ .editor = editors[i].editor, .state_size = editors[i].editor->state_size,
                                   .pill = T(editors[i].pill), .hint = editors[i].hint ? T(editors[i].hint) : 0,
                                   .first = k, .count = editors[i].count };
            return 1;
        }
    }
    if (!entries[0] || !known)
        return 0;
    for (int i = 0; entries[i]; i++)
        if (entries[i]->id == item.id && editor_runs(entries[i]->editor, table.size)) {
            *out = (struct found){ .editor = entries[i]->editor, .state_size = entries[i]->editor->state_size,
                                   .pill = entries[i]->name, .count = item.nparams };
            return 1;
        }
    return 0;
}

/* the editor built is this one: a module's by its block and its bytes (its code is a copy), the firmware's by itself */
static int is_built(const struct found *f)
{
    return s.ed && (f->image ? s.module == f->id && s.crc == f->image->crc : !s.module && s.ed == f->editor);
}

int block_ui_info(const struct ui_ctx *ui, int slot, struct block_ui_info *out)
{
    struct found f;
    if (!find(ui, slot, &f))
        return 0;
    out->pill = f.pill;
    out->hint = f.hint;
    out->first = f.first;
    out->count = f.count;
    return 1;
}

void block_ui_open(struct ui_ctx *ui, int param)
{
    struct found f;
    if (!find(ui, selected_slot(ui), &f))
        return;
    s.opened = 1;
    s.param = param - f.first;
    ui_go(SCR_BLOCK);
}

/* ---------------------------------------------------------------- the table: what an editor calls */

static uint32_t colour(uint32_t c)
{
    if (!(c & WVUI_ROLE))
        return c;
    switch (c) {
    case WVUI_C_BG:      return C_BG;
    case WVUI_C_SURFACE: return C_SURFACE;
    case WVUI_C_SUNK:    return C_SUNK;
    case WVUI_C_RAISED:  return C_RAISED;
    case WVUI_C_PRIMARY: return C_PRIMARY;
    case WVUI_C_SECOND:  return C_SECOND;
    case WVUI_C_QUIET:   return C_QUIET;
    case WVUI_C_ACCENT:  return C_ACCENT;
    case WVUI_C_EDGE:    return C_EDGE;
    case WVUI_C_PICKED:  return C_PICKED_BG;
    case WVUI_C_DEEP:    return C_DEEP;
    case WVUI_C_BLOCK:   return theme_menu_color(s.ui->rig->preset.slot[s.slot].menu);
    case WVUI_C_BLOCK_DIM: return theme_menu_dim(s.ui->rig->preset.slot[s.slot].menu);
    case WVUI_C_MID:     return C_MID;
    case WVUI_C_FAINT:   return C_FAINT;
    case WVUI_C_LEVEL:   return C_TUNED;
    default:             return C_BG;
    }
}

static const lv_font_t *font_of(int font)
{
    return font == WVUI_F_LABEL ? &font_label_14 : font == WVUI_F_TAG ? &font_tag_15 : &font_body_16;
}

static int t_param(int i, struct wvui_param *out)
{
    struct rig_param p;
    if (i < 0 || i >= s.count || rig_param(s.ui->rig, s.slot, s.first + i, &p) != 0)
        return -1;
    out->value = p.value;
    out->min = p.def.min;
    out->max = p.def.max;
    out->step = p.def.step;
    out->frac = ui_param_frac(&p);
    _Static_assert(sizeof out->text == sizeof p.text, "an editor gets the whole of the text, its end with it");
    memcpy(out->text, p.text, sizeof out->text);
    return 0;
}

static void t_set(int i, float value)
{
    if (i < 0 || i >= s.count)
        return;
    rig_param_set(s.ui->rig, s.slot, s.first + i, value);
    ui_changed();
}

static void t_nudge(int i, int steps)
{
    if (i < 0 || i >= s.count)
        return;
    rig_param_nudge(s.ui->rig, s.slot, s.first + i, steps);
    ui_changed();
}

static void t_title(const char *title, const char *note)
{
    char name[32];
    if (!note) {
        ui_slot_name(s.ui, s.slot, name, sizeof name);
        note = name;
    }
    top_bar_sub_note(title, note);
}

static void t_changed(void)
{
    ui_changed();
}

/* card `cell` shows no parameter's options */
static void options_off(int cell)
{
    if (s.opt_made[cell])
        segs_show(&s.opts[cell], 0);
}

#define STEP_GAP 3

/* a card's bar in parts: drawn over its track, which is then only the place */
static void steps_draw(lv_event_t *e)
{
    const int cell = (int)(intptr_t)lv_event_get_user_data(e), n = s.step_n[cell];
    lv_area_t a;
    lv_draw_rect_dsc_t d;
    if (n < 2)
        return;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    lv_draw_rect_dsc_init(&d);
    d.radius = 1;
    const int w = lv_area_get_width(&a) + STEP_GAP;
    for (int i = 0; i < n; i++) {
        lv_area_t part = { a.x1 + w * i / n, a.y1, a.x1 + w * (i + 1) / n - STEP_GAP - 1, a.y2 };
        d.bg_color = rgb(i == s.step_at[cell] ? s.step_tint[cell] : C_RAISED);
        lv_draw_rect(lv_event_get_layer(e), &d, &part);
    }
}

/* card `cell`'s bar: n parts with part `at` in `tint`; n < 2 = whole again */
static void bar_steps(int cell, int n, int at, uint32_t tint)
{
    struct dock_cell *c = &s.dock.cell[cell];
    if (n < 2)
        n = 0;
    if (n == s.step_n[cell] && (!n || (at == s.step_at[cell] && tint == s.step_tint[cell])))
        return;
    if (!n != !s.step_n[cell]) {
        lv_obj_set_style_bg_opa(c->track, n ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        if (n)
            lv_obj_add_flag(c->fill, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_clear_flag(c->fill, LV_OBJ_FLAG_HIDDEN);
    }
    s.step_n[cell] = (uint8_t)n;
    s.step_at[cell] = (uint8_t)at;
    s.step_tint[cell] = tint;
    lv_obj_invalidate(c->track);
}

static void t_dock(int cell, const char *label, const char *value, float frac)
{
    if (cell < 0 || cell >= DOCK_CELLS)
        return;
    s.bound[cell] = -1;
    options_off(cell);
    bar_steps(cell, 0, 0, 0);
    dock_set(&s.dock, cell, label, "", value, frac, colour(WVUI_C_BLOCK), 0);
}

/* a tap on option g->tag of the parameter on card `cell` */
static void option_tap(struct ui_ctx *ui, const struct gesture *g, int cell)
{
    struct rig_param p;
    int i = s.bound[cell];
    if (g->kind != GESTURE_TAP || !showing(ui) || i < 0 || rig_param(ui->rig, s.slot, s.first + i, &p) != 0)
        return;
    s.knob = cell;
    rig_param_set(ui->rig, s.slot, s.first + i, p.def.min + (float)g->tag * (p.def.step > 0 ? p.def.step : 1.0f));
    ui_changed();
}

static void on_option0(struct ui_ctx *ui, const struct gesture *g) { option_tap(ui, g, 0); }
static void on_option1(struct ui_ctx *ui, const struct gesture *g) { option_tap(ui, g, 1); }
static void on_option2(struct ui_ctx *ui, const struct gesture *g) { option_tap(ui, g, 2); }

/* the names a parameter gives its values ("Off\0On\0": value 0, 1...): how many, 0 = none or more than `max` */
static int option_names(const struct lib_param *p, const char **names, int max)
{
    int n = 0;
    for (const char *o = p->options; o && *o; o += strlen(o) + 1) {
        if (n == max)
            return 0;
        names[n++] = o;
    }
    return n;
}

/* the n options of p on card `cell`, the chosen one in the block's colour (dead: in grey) */
static void options_on(int cell, const struct rig_param *p, const char *const *texts, int n, int dead)
{
    static const gesture_handler taps[DOCK_CELLS] = { on_option0, on_option1, on_option2 };
    struct segs *g = &s.opts[cell];
    if (!s.opt_made[cell]) {
        segs_create(g, s.dock.cell[cell].box, OPT_Y, OPT_H, &font_tag_15, taps[cell]);
        segs_ground(g, C_SUNK);
        lv_obj_set_style_radius(g->box, OPT_H / 2, 0);
        for (int i = 0; i < SEGS_MAX; i++)
            lv_obj_set_style_radius(g->seg[i], OPT_H / 2 - 2, 0);
        s.opt_made[cell] = 1;
    }
    int at = (int)((p->value - p->def.min) / (p->def.step > 0 ? p->def.step : 1.0f) + 0.5f);
    segs_tint(g, !dead, colour(WVUI_C_BLOCK));
    segs_fill(g, texts, n, 1u << at, dead ? (1u << n) - 1 : 0, OPT_X, OPT_W);
    segs_show(g, 1);
}

static void t_dock_param(int cell, int i, int look, const char *note)
{
    struct rig_param p;
    char source[32];
    if (cell < 0 || cell >= DOCK_CELLS)
        return;
    s.bound[cell] = -1;
    bar_steps(cell, 0, 0, 0);
    if (i < 0 || i >= s.count || rig_param(s.ui->rig, s.slot, s.first + i, &p) != 0) {
        options_off(cell);
        dock_empty(&s.dock, cell);
        return;
    }
    s.bound[cell] = (int8_t)i;
    struct dock_cell *c = &s.dock.cell[cell];
    const char *names[SEGS_MAX];
    int n = look == WVUI_OPTIONS ? option_names(&p.def, names, SEGS_MAX) : 0, dead = note != 0;
    if (dead)
        lv_snprintf(source, sizeof source, "%s", note);
    else
        edit_param_source(s.ui->rig, s.slot, s.first + i, &p, source, sizeof source);
    if (n >= 2) {
        dock_set_source(&s.dock, cell, p.def.name, source, dead ? C_SECOND : C_ACCENT, "", -1.0f, 0, 0);
        options_on(cell, &p, names, n, dead);
        return;
    }
    options_off(cell);
    dock_set_source(&s.dock, cell, p.def.name, source, dead ? C_SECOND : C_ACCENT, p.text, ui_param_frac(&p),
                    dead ? C_FAINT : colour(WVUI_C_BLOCK), 0);
    if (dead)
        theme_set_color(c->value, C_QUIET);
}

static void t_dock_param_as(int cell, int i, const char *label, const char *value, const char *note, int steps,
                            int at, int dead)
{
    struct rig_param p;
    char source[32];
    if (cell < 0 || cell >= DOCK_CELLS)
        return;
    s.bound[cell] = -1;
    options_off(cell);
    if (i < 0 || i >= s.count || rig_param(s.ui->rig, s.slot, s.first + i, &p) != 0) {
        bar_steps(cell, 0, 0, 0);
        dock_empty(&s.dock, cell);
        return;
    }
    s.bound[cell] = (int8_t)i;
    source[0] = 0;
    if (!dead)
        edit_param_source(s.ui->rig, s.slot, s.first + i, &p, source, sizeof source);
    const int moved = source[0] != 0;           /* a pedal, a scene: said before the editor's note */
    if (!moved && note)
        lv_snprintf(source, sizeof source, "%s", note);
    if (dead || steps < 2)
        steps = 0;
    dock_set_source(&s.dock, cell, label ? label : p.def.name, source, moved ? C_ACCENT : C_SECOND,
                    value ? value : p.text, steps ? 0.0f : ui_param_frac(&p), dead ? C_FAINT : colour(WVUI_C_BLOCK), 0);
    if (dead)
        theme_set_color(s.dock.cell[cell].value, C_QUIET);
    bar_steps(cell, steps, at, colour(WVUI_C_BLOCK));
}

static wvui_obj *t_box(wvui_obj *parent, int x, int y, int w, int h, uint32_t c, int radius)
{
    lv_obj_t *o = theme_box(parent ? (lv_obj_t *)parent : s.area, x, y, w, h, colour(c));
    if (radius != WVUI_R_NONE)
        lv_obj_set_style_radius(o, radius == WVUI_R_TILE ? R_TILE : R_CARD, 0);
    return (wvui_obj *)o;
}

static wvui_obj *t_label(wvui_obj *parent, int x, int y, int w, int font, uint32_t c)
{
    lv_obj_t *l = theme_label(parent ? (lv_obj_t *)parent : s.area, font_of(font), colour(c), 0);
    if (w > 0) {
        theme_one_line(l, w);
        if (x == WVUI_CENTER)
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    if (x == WVUI_CENTER && y == WVUI_CENTER)
        lv_obj_center(l);
    else if (x == WVUI_CENTER)
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    else if (y == WVUI_CENTER)
        lv_obj_align(l, LV_ALIGN_LEFT_MID, x, 0);
    else
        lv_obj_set_pos(l, x, y);
    return (wvui_obj *)l;
}

static int is_label(const lv_obj_t *o)
{
    return lv_obj_check_type(o, &lv_label_class);
}

static void t_text(wvui_obj *label, const char *text)
{
    theme_set_text((lv_obj_t *)label, text);
}

static void t_font(wvui_obj *label, int font)
{
    lv_obj_t *l = (lv_obj_t *)label;
    if (lv_obj_get_style_text_font(l, 0) != font_of(font))
        lv_obj_set_style_text_font(l, font_of(font), 0);
}

static void t_colour(wvui_obj *obj, uint32_t c)
{
    lv_obj_t *o = (lv_obj_t *)obj;
    if (is_label(o))
        theme_set_color(o, colour(c));
    else
        theme_set_bg(o, colour(c));
}

static void t_place(wvui_obj *obj, int x, int y, int w, int h)
{
    lv_obj_t *o = (lv_obj_t *)obj;
    if (x != WVUI_KEEP)
        lv_obj_set_x(o, x);
    if (y != WVUI_KEEP)
        lv_obj_set_y(o, y);
    if (w != WVUI_KEEP)
        lv_obj_set_width(o, w);
    if (h != WVUI_KEEP)
        lv_obj_set_height(o, h);
}

static void t_show(wvui_obj *obj, int on)
{
    lv_obj_t *o = (lv_obj_t *)obj;
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
        return;                             /* as it is: no redraw */
    if (on)
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void t_ring(wvui_obj *box, int width, uint32_t c)
{
    lv_obj_set_style_border_width((lv_obj_t *)box, width, 0);
    lv_obj_set_style_border_color((lv_obj_t *)box, rgb(colour(c)), 0);
}

/* the thing of an object, made when it has none; 0 = the list is full (an editor with more: raise THINGS) */
static struct thing *thing_of(lv_obj_t *o)
{
    for (int i = 0; i < s.nthings; i++)
        if (s.things[i].obj == o)
            return &s.things[i];
    LV_ASSERT_MSG(s.nthings < THINGS, "raise THINGS");
    if (s.nthings >= THINGS)
        return 0;
    struct thing *t = &s.things[s.nthings++];
    *t = (struct thing){ .obj = o };
    return t;
}

static void draw_cb(lv_event_t *e)
{
    const struct thing *t = lv_event_get_user_data(e);
    lv_area_t a;
    lv_obj_get_coords(t->obj, &a);
    struct wvui_gfx g = { lv_event_get_layer(e), a.x1, a.y1 };
    RUN(t->draw(s.state, &table, &g, lv_area_get_width(&a), lv_area_get_height(&a)));
}

static void t_on_draw(wvui_obj *box, wvui_draw_fn fn)
{
    struct thing *t = thing_of((lv_obj_t *)box);
    if (!t)
        return;
    t->draw = fn;
    lv_obj_add_event_cb(t->obj, draw_cb, LV_EVENT_DRAW_MAIN_END, t);
}

static void touched(struct ui_ctx *ui, const struct gesture *g)
{
    const struct thing *t = &s.things[g->tag];
    lv_area_t a;
    if (!showing(ui))                           /* the block went under the finger: nothing of it is set */
        return;
    lv_obj_get_coords(t->obj, &a);
    struct wvui_touch w = {
        .kind = g->kind == GESTURE_TAP ? WVUI_TAP : g->kind == GESTURE_LONG ? WVUI_HOLD
                : g->kind == GESTURE_DRAG ? WVUI_DRAG : WVUI_DRAG_END,
        .first = (uint8_t)g->first,
        .tag = t->tag,
        .x = (int16_t)(g->x - a.x1),
        .y = (int16_t)(g->y - a.y1),
        .dx = (int16_t)g->dx,
        .dy = (int16_t)g->dy,
    };
    RUN(t->touch(s.state, &table, &w));
}

static void t_on_touch(wvui_obj *box, wvui_touch_fn fn, int tag)
{
    struct thing *t = thing_of((lv_obj_t *)box);
    if (!t)
        return;
    t->touch = fn;
    t->tag = (int16_t)tag;
    gesture_bind(t->obj, touched, (int)(t - s.things));
}

static void t_redraw(wvui_obj *box)
{
    lv_obj_invalidate((lv_obj_t *)box);
}

static int t_text_width(const char *text, int font)
{
    return lv_text_get_width(text, (uint32_t)strlen(text), font_of(font), 0);
}

static int t_line_height(int font)
{
    return lv_font_get_line_height(font_of(font));
}

static int t_format(char *out, unsigned size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = lv_vsnprintf(out, size, fmt, ap);
    va_end(ap);
    return n;
}

static void t_disc(wvui_gfx *g, int cx, int cy, int r, uint32_t fill, uint32_t edge, int edge_w)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = rgb(colour(fill));
    d.bg_opa = fill == WVUI_C_NONE ? LV_OPA_TRANSP : LV_OPA_COVER;
    d.border_color = rgb(colour(edge));
    d.border_width = edge == WVUI_C_NONE ? 0 : edge_w;
    lv_area_t a = { g->x + cx - r, g->y + cy - r, g->x + cx + r, g->y + cy + r };
    lv_draw_rect(g->layer, &d, &a);
}

static void t_line(wvui_gfx *g, int x1, int y1, int x2, int y2, int w, uint32_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width = w;
    d.color = rgb(colour(c));
    d.round_start = d.round_end = 1;
    d.p1.x = g->x + x1, d.p1.y = g->y + y1, d.p2.x = g->x + x2, d.p2.y = g->y + y2;
    lv_draw_line(g->layer, &d);
}

static void t_curve(wvui_gfx *g, int x, const int16_t *y, int n, int width, int w, uint32_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width = w;
    d.round_start = d.round_end = 1;
    d.color = rgb(colour(c));
    for (int i = 1; i < n; i++) {
        d.p1.x = g->x + x + (width - 1) * (i - 1) / (n - 1);
        d.p2.x = g->x + x + (width - 1) * i / (n - 1);
        d.p1.y = g->y + y[i - 1];
        d.p2.y = g->y + y[i];
        lv_draw_line(g->layer, &d);
    }
}

static void t_word(wvui_gfx *g, int x, int y, int w, const char *text, int font, uint32_t c)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = font_of(font);
    d.color = rgb(colour(c));
    d.align = LV_TEXT_ALIGN_CENTER;
    d.text = text;
    lv_area_t a = { g->x + x, g->y + y, g->x + x + w - 1, g->y + y + lv_font_get_line_height(d.font) - 1 };
    lv_draw_label(g->layer, &d, &a);
}

static void t_fill(wvui_gfx *g, int x, int y, int w, int h, int radius, uint32_t c)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = radius;
    d.bg_color = rgb(colour(c));
    lv_area_t a = { g->x + x, g->y + y, g->x + x + w - 1, g->y + y + h - 1 };
    lv_draw_rect(g->layer, &d, &a);
}

/* a trace: runs of columns of one height are one box */
static void t_columns(wvui_gfx *g, int x, int y, const uint8_t *v, int n, int w, int down, uint32_t c)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = rgb(colour(c));
    for (int i = 0; i < n;) {
        int j = i + 1;
        while (j < n && v[j] == v[i])
            j++;
        if (v[i]) {
            const int x0 = g->x + x + i * w, top = g->y + (down ? y : y - v[i]);
            lv_area_t a = { x0, top, x0 + (j - i) * w - 1, top + v[i] - 1 };
            lv_draw_rect(g->layer, &d, &a);
        }
        i = j;
    }
}

#ifdef WAVEOD_HOST
/* the simulator runs no module (their code is the pedal's): a status given to it stands for the block's */
static uint8_t fake[128];
static int fake_n;

void block_ui_fake_status(const uint8_t *bytes, int n)
{
    fake_n = n < 0 ? 0 : n > (int)sizeof fake ? (int)sizeof fake : n;
    memcpy(fake, bytes, (size_t)fake_n);
}
#endif

static int t_status(void *out, int size)
{
#ifdef WAVEOD_HOST
    if (fake_n && size > 0) {
        int n = fake_n < size ? fake_n : size;
        memcpy(out, fake, (size_t)n);
        return n;
    }
#endif
    return chain_status(&s.ui->rig->chain, s.slot, out, size);
}

static int t_tempo(void)
{
    return rig_tempo(s.ui->rig);
}

static const struct wvui table = {
    .size = sizeof(struct wvui),
    .param = t_param,
    .set = t_set,
    .nudge = t_nudge,
    .title = t_title,
    .changed = t_changed,
    .dock = t_dock,
    .dock_param = t_dock_param,
    .dock_param_as = t_dock_param_as,
    .box = t_box,
    .label = t_label,
    .text = t_text,
    .font = t_font,
    .colour = t_colour,
    .place = t_place,
    .show = t_show,
    .ring = t_ring,
    .on_draw = t_on_draw,
    .on_touch = t_on_touch,
    .redraw = t_redraw,
    .text_width = t_text_width,
    .line_height = t_line_height,
    .format = t_format,
    .disc = t_disc,
    .line = t_line,
    .curve = t_curve,
    .word = t_word,
    .fill = t_fill,
    .columns = t_columns,
    .status = t_status,
    .tempo = t_tempo,
};

/* ---------------------------------------------------------------- the screen */

/* the editor's own pill, lit: back to the rows */
static void on_own(struct ui_ctx *ui, const struct gesture *g)
{
    (void)ui;
    if (g->kind == GESTURE_TAP)
        ui_back();
}

/* Spectrum: back to the rows, with it */
static void on_spec(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind != GESTURE_TAP)
        return;
    ui->edit_scope = 1;
    ui_back();
}

/* a card of the dock with a parameter: as on the edit screen */
static void on_dock(struct ui_ctx *ui, const struct gesture *g)
{
    int cell = g->tag, i = s.bound[cell];
    if (i < 0 || !showing(ui))
        return;
    if (g->kind == GESTURE_DRAG && !g->vertical) {
        s.knob = cell;
        ui_param_drag(ui, s.slot, s.first + i, g);
    } else if (g->kind == GESTURE_LONG) {
        s.knob = cell;
        ui_link_param(s.slot, s.first + i);
    }
}

static void create(struct ui_ctx *ui, lv_obj_t *root)
{
    s.ui = ui;
    s.area = theme_box(root, 0, UI_TOPBAR_H, WVUI_W, WVUI_H, C_BG);
    lv_obj_set_style_bg_opa(s.area, LV_OPA_TRANSP, 0);
    edit_bar_create(&s.bar, root, PILLS_Y);
    gesture_bind(s.bar.own, on_own, 0);
    gesture_bind(s.bar.spec, on_spec, 0);
    edit_bar_show(&s.bar, 0);
    dock_create(&s.dock, root);
    for (int i = 0; i < DOCK_CELLS; i++) {
        gesture_bind(s.dock.cell[i].box, on_dock, i);
        lv_obj_add_event_cb(s.dock.cell[i].track, steps_draw, LV_EVENT_DRAW_MAIN_END, (void *)(intptr_t)i);
        s.bound[i] = -1;
        s.opt_made[i] = 0;                      /* (they went with the old root's too) */
        s.step_n[i] = 0;
    }
    s.made = 0;                                 /* the things went with the old root's (ui.c's rebuild) */
    s.nthings = 0;
}

_Static_assert(WVUI_W == UI_W && WVUI_H == UI_H - UI_TOPBAR_H - UI_DOCK_H, "the editors' area is what the bars leave");
_Static_assert(WVUI_GUTTER == UI_GUTTER && WVUI_GAP == UI_GAP && WVUI_KNOBS == DOCK_CELLS, "sdk/wvui.h: the screens'");
_Static_assert(WVUI_PILLS_H == PILLS_Y - UI_TOPBAR_H + PILLS_H + UI_GAP, "sdk/wvui.h: the pills' line and its gap");

/* the editor of the block being edited, built when it is not the one built */
static void enter(struct ui_ctx *ui)
{
    int slot = selected_slot(ui);
    struct found f;
    int opened = s.opened;
    s.opened = 0;
    s.close = !find(ui, slot, &f);
    if (s.close)
        return;
    if (!is_built(&f) || slot != s.slot || ui->rig->loads != s.loads) {         /* another block: its own state */
        void *state = lv_malloc(f.state_size ? f.state_size : 1);
        if (!state) {
            s.close = 1;
            return;
        }
        memset(state, 0, f.state_size);
        if (s.state)
            lv_free(s.state);
        s.state = state;
        if (s.made) {                           /* first: its things call the code that is about to go */
            lv_obj_clean(s.area);
            s.made = 0;
            s.nthings = 0;
        }
        s.module = f.image ? f.id : 0;
        s.crc = f.image ? f.image->crc : 0;
        s.ed = f.image ? code_in_place(f.image) : f.editor;
        s.slot = slot;
        s.loads = ui->rig->loads;
        if (!s.ed) {
            s.close = 1;
            return;
        }
    }
    s.first = f.first;
    s.count = f.count;
    if (!s.made) {
        int pills = (s.ed->flags & WVUI_PILLS) != 0, h = WVUI_H - (pills ? WVUI_PILLS_H : 0);
        lv_obj_set_y(s.area, UI_H - UI_DOCK_H - h);
        lv_obj_set_height(s.area, h);
        edit_bar_show(&s.bar, pills);
        for (int i = 0; i < DOCK_CELLS; i++) {
            s.bound[i] = -1;
            options_off(i);
            bar_steps(i, 0, 0, 0);
        }
        s.knob = 0;
        s.nthings = 0;
        s.made = 1;
        RUN(s.ed->create(s.state, &table, WVUI_W, h));
    }
    if (opened && s.ed->open)
        RUN(s.ed->open(s.state, &table, s.param));
}

/* the editor built is the selected block's still */
static int showing(const struct ui_ctx *ui)
{
    struct found f;
    return s.ed && s.made && !s.close && selected_slot(ui) == s.slot && ui->rig->loads == s.loads &&
           find(ui, s.slot, &f) && is_built(&f) && f.first == s.first;
}

static void refresh(struct ui_ctx *ui)
{
    if (!showing(ui)) {
        s.close = 1;                            /* not from here: this may be the screen being shown (ui.c's show) */
        return;
    }
    if (s.ed->flags & WVUI_PILLS) {
        edit_bar_title(ui, s.slot);
        edit_bar_set(&s.bar, ui, s.slot, PILLS_Y, 0, 1, EDIT_BAR_OWN);
    }
    RUN(s.ed->refresh(s.state, &table));
    top_bar_scene();
}

static int input(struct ui_ctx *ui, const struct input_event *ev)
{
    struct wvui_input in = { 0 };
    int knob = -1, known = 1;
    if (!showing(ui))
        return 0;
    if (ev->type == IN_TURN && ev->id >= ENC_KNOB1 && ev->id < ENC_KNOB1 + WVUI_KNOBS) {
        knob = ev->id - ENC_KNOB1;
        in.kind = WVUI_TURN;
        in.control = (uint8_t)(WVUI_KNOB1 + knob);
    } else if (ev->type == IN_TURN && ev->id == ENC_MENU) {
        in.kind = WVUI_TURN;
        in.control = WVUI_MENU;
    } else if (ui_pressed(ev, BTN_MENU) || ui_pressed(ev, BTN_EFX)) {
        in.kind = WVUI_PRESS;
        in.control = ui_pressed(ev, BTN_MENU) ? WVUI_MENU : WVUI_EFX;
    } else {
        known = 0;                              /* not the editor's (EXIT: back, ui.c) */
    }
    in.delta = ev->delta;
    in.fast = ev->fast;
    if (known) {
        int used;
        RUN(used = s.ed->input(s.state, &table, &in));
        if (used)
            return 1;
    }

    /* what the editor left: the parameter on a knob's card, then the edit screen's buttons */
    if (knob >= 0 && s.bound[knob] >= 0) {
        s.knob = knob;
        rig_param_nudge(ui->rig, s.slot, s.first + s.bound[knob], ev->fast);
        ui_changed();
        return 1;
    }
    if (ui_pressed(ev, BTN_EXP)) {
        int i = s.bound[s.knob];
        for (int c = 0; i < 0 && c < DOCK_CELLS; c++)
            i = s.bound[c];
        if (i >= 0)
            ui_link_param(s.slot, s.first + i);
        else                                    /* no parameter on the dock: EXP 1's links, as on every screen */
            ui_controls(ui->rig->preset.exp_group ? CK_EXP1B : CK_EXP1A, 0, -1);
        return 1;
    }
    if (!(s.ed->flags & WVUI_PILLS))
        return 0;
    if (ui_pressed(ev, BTN_EFX)) {
        rig_toggle(ui->rig, s.slot);
        ui_changed();
        return 1;
    }
    if (ui_pressed(ev, BTN_CTRL)) {
        ui->browse_slot = s.slot;
        ui->browse_cell = -1;
        ui->browse_pos = ui->sel;
        ui_go(SCR_BROWSE);
        return 1;
    }
    return 0;
}

static void tick(struct ui_ctx *ui)
{
    if (s.close) {
        s.close = 0;
        ui_back();
        return;
    }
    if (!s.ed || !s.ed->live)
        return;
    uint32_t now = time_ms();
    if ((uint32_t)(now - s.live_at) < LIVE_MS)
        return;
    s.live_at = now;
    if (showing(ui))
        RUN(s.ed->live(s.state, &table));
}

const struct screen screen_block = { create, enter, refresh, input, 0, tick };
