/*
 * 03 Effect edit (opened from a block), in the rounded style (ui/theme.h): the bar names the effect, its category
 * and its place; under it the chain's blocks as tiles (the edited one ringed), a line of pills (On / Off, the
 * effect ›, the row of three parameters "2/3 ›", the star, the block's own editor when it has one (ui/block_ui.h:
 * Mic on a Cab / IR block on waveod's engine), Spectrum),
 * the next row of parameters in small cards, and the knob dock with the active row: knobs 1-3 turn it.
 *
 * Controls: MENU turns = active row, knobs 1-3 = the row's parameters, EFX = on/off, CTRL = models (browse),
 * EXP = what controls the row's parameter turned last (scr_link.c: scenes, pedals, footswitches), MENU press =
 * the next row (on the rows of the block's own editor: that editor, a Cab / IR block's mic rows the microphones),
 * EXIT = back. A
 * parameter's card names what moves it: a pedal, a footswitch, a modulator ("EXP 1A", "MOD 2"), "Scene" for a
 * value per scene, "+" when there is more.
 * Touch: a tile: tap = edit that block instead, hold = switch it on/off; On / Off = on/off; the effect = models;
 * the row button = the next row; a card of the dock or of the next row: tap = make its row active, drag sideways
 * = turn its knob, swipe up / down = next / previous row, hold = what controls it (as EXP); ‹ = back.
 * The star (tap) = save the block as a favorite (the name screen; model/favorites.h).
 * Spectrum (tap) = the spectrum analyser (ui/widgets/analyzer.h, docs/spectrum.md) in place of the tiles and the next
 * row, the pills above it; its own touches: the legend = block / preset, tap = cursor, hold = freeze. The pill is
 * amber while it shows; a tap closes it.
 */
#include "model/control.h"
#include "ui/block_ui.h"
#include "ui/i18n.h"
#include "ui/images/icons.h"
#include "ui/theme.h"
#include "ui/ui_internal.h"
#include "ui/widgets/analyzer.h"
#include "ui/widgets/block_pills.h"
#include "ui/widgets/card_row.h"
#include "ui/widgets/dock.h"
#include "ui/widgets/tile.h"
#include "ui/widgets/top_bar.h"
#include <string.h>
#include "platform/sdram.h"
#include "ui/sdram_code.h"           /* last: this screen runs from SDRAM */

#define TABS_Y    (UI_TOPBAR_H + 2)
#define TAB_H     26
#define TAB_GAP   4
#define TAB_MAX_W 64                            /* a few blocks: tiles from the left, not stretched */
#define TAB_RING  2                             /* tile_named's ring: its content starts this far in */
#define AVAIL     (UI_W - 2 * UI_GUTTER)
#define PILLS_Y   (TABS_Y + TAB_H + UI_GAP)
#define BAR_R     (UI_W - UI_GUTTER)
#define PILL_PAD  11
#define LH_12     14                            /* the labels' line as laid out (font_label_14's own: 16) */
#define LH_14     17                            /* the body text's (font_body_16's own: 18) */
#define DOCK_Y    (UI_H - UI_DOCK_H)
#define NEXT_Y    (DOCK_Y - UI_GAP - CARD_ROW_H)  /* the next row's cards */
#define HINT_Y    (NEXT_Y - 4 - LH_12)
/* with the spectrum analyser: the pills at the top, the plot down to the dock */
#define SC_PILLS_Y TABS_Y
#define PLOT_Y    (SC_PILLS_Y + PILLS_H + UI_GAP)
#define PLOT_H    (DOCK_Y - UI_GAP - PLOT_Y)

static struct {
    struct tile_named tabs[PRESET_SLOTS];
    int8_t tab_pos[PRESET_SLOTS];               /* chain position shown in each tile */
    struct block_pills pills;
    lv_obj_t *fav, *own, *own_text, *spec, *spec_text;
    int16_t spec_x, own_w;                      /* placed from their texts' widths (the editor's pill: its word's) */
    lv_obj_t *scope;
    lv_obj_t *hint;
    struct card_row next;
    struct dock dock;
} s SDRAM_BSS;

static int selected_slot(const struct ui_ctx *ui)
{
    return ui->sel < ui->topo.count ? ui->topo.node[ui->sel].slot : -1;
}

/* the active row holds parameters of the block's own editor (ui/block_ui.h): MENU opens it */
static int own_row(const struct ui_ctx *ui, const struct block_ui_info *own)
{
    return ui->edit_row >= own->first / 3 && ui->edit_row <= (own->first + own->count - 1) / 3;
}

static int row_count(const struct ui_ctx *ui)
{
    int n = rig_param_count(ui->rig, selected_slot(ui));
    return n ? (n + 2) / 3 : 1;
}

/* the row shown in the next row's cards: round to the first */
static int next_row(const struct ui_ctx *ui)
{
    return (ui->edit_row + 1) % row_count(ui);
}

static void show(lv_obj_t *o, int on)
{
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
        return;                             /* as it is: no redraw */
    if (on)
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static int text_w(const char *t, const lv_font_t *f)
{
    return lv_text_get_width(t, (uint32_t)strlen(t), f, 0);
}

/* ---------------------------------------------------------------- touch */

static void on_tab(struct ui_ctx *ui, const struct gesture *g)
{
    int pos = s.tab_pos[g->tag];
    if (g->kind == GESTURE_TAP && pos != ui->sel) {
        ui_edit(pos);
    } else if (g->kind == GESTURE_LONG) {
        rig_toggle(ui->rig, ui->rig->preset.order[pos]);
        ui_changed();
    }
}

static void on_model(struct ui_ctx *ui, const struct gesture *g)
{
    (void)ui;
    if (g->kind == GESTURE_TAP)
        ui_press(BTN_CTRL);
}

static void on_power(struct ui_ctx *ui, const struct gesture *g)
{
    (void)ui;
    if (g->kind == GESTURE_TAP)
        ui_press(BTN_EFX);
}

/* the row button: the next row, round to the first */
static void on_page(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind != GESTURE_TAP)
        return;
    ui->edit_row = next_row(ui);
    ui->rev++;
}

/* the block's own editor, told the active row (the microphones: mic B from a row of its settings) */
static void on_own(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        block_ui_open(ui, ui->edit_row * 3);
}

static void on_spec(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind != GESTURE_TAP)
        return;
    ui->edit_scope = !ui->edit_scope;
    if (!ui->edit_scope)
        analyzer_stop();
    ui->rev++;
}

static void on_fav(struct ui_ctx *ui, const struct gesture *g)
{
    int slot = selected_slot(ui);
    if (g->kind == GESTURE_TAP && slot >= 0)
        ui_name_favorite(slot, -1);
}

static void on_scope(struct ui_ctx *ui, const struct gesture *g)
{
    if (analyzer_touch(g)) {
        ui->scope_mode = ui->scope_mode == ANALYZER_BLOCK ? ANALYZER_PRESET : ANALYZER_BLOCK;
        ui->rev++;
    }
}

/* a parameter card of row `row`, column i */
static void card_touch(struct ui_ctx *ui, const struct gesture *g, int row, int i)
{
    int slot = selected_slot(ui), rows = row_count(ui), k = row * 3 + i;
    if (g->kind == GESTURE_DRAG || g->kind == GESTURE_DRAG_END) {
        if (g->vertical) {                  /* a swipe: the next / previous row */
            int d = gesture_swipe_y(g), to = ui->edit_row + (d < 0 ? 1 : -1);
            if (d && to >= 0 && to < rows) {
                ui->edit_row = to;
                ui->rev++;
            }
            return;
        }
        if (ui->edit_row != row) {
            ui->edit_row = row;
            ui->rev++;
        }
        if (g->kind == GESTURE_DRAG && k < rig_param_count(ui->rig, slot)) {
            ui->edit_knob = i;
            ui_param_drag(ui, slot, k, g);
        }
        return;
    }
    if (g->kind == GESTURE_LONG && k < rig_param_count(ui->rig, slot)) {   /* what controls it */
        ui->edit_knob = i;
        ui_link_param(slot, k);
        return;
    }
    if (g->kind == GESTURE_TAP && ui->edit_row != row) {
        ui->edit_row = row;
        ui->rev++;
    }
}

static void on_dock(struct ui_ctx *ui, const struct gesture *g)
{
    card_touch(ui, g, ui->edit_row, g->tag);
}

static void on_next(struct ui_ctx *ui, const struct gesture *g)
{
    card_touch(ui, g, next_row(ui), g->tag);
}

/* ---------------------------------------------------------------- creating */

static lv_obj_t *pill(lv_obj_t *root, int w)
{
    lv_obj_t *o = theme_box(root, 0, PILLS_Y, w, PILLS_H, C_SURFACE);
    lv_obj_set_style_radius(o, R_ROUND, 0);
    return o;
}

/* a pill of one word, right of nothing yet: refresh places it */
static lv_obj_t *word_pill(lv_obj_t *root, const char *word, lv_obj_t **text)
{
    lv_obj_t *o = pill(root, 2 * PILL_PAD + text_w(word, &font_body_16));
    lv_obj_t *t = theme_label(o, &font_body_16, C_PRIMARY, 0);
    lv_label_set_text(t, word);
    lv_obj_center(t);
    if (text)
        *text = t;
    return o;
}

static void create(struct ui_ctx *ui, lv_obj_t *root)
{
    (void)ui;
    for (int i = 0; i < PRESET_SLOTS; i++) {
        struct tile_named *n = &s.tabs[i];
        tile_named_create(n, root);
        lv_obj_clear_flag(n->t.track, LV_OBJ_FLAG_HIDDEN);     /* a hold switches the block: its bar */
        gesture_bind_hold(n->t.box, on_tab, i, n->t.track);
        lv_obj_add_flag(n->t.box, LV_OBJ_FLAG_HIDDEN);
    }

    block_pills_create(&s.pills, root, PILLS_Y);
    gesture_bind(s.pills.power, on_power, 0);
    gesture_bind(s.pills.model, on_model, 0);
    gesture_bind(s.pills.page, on_page, 0);
    block_pills_show(&s.pills, 1, 1);
    s.spec = word_pill(root, T(MSG_EDIT_SPECTRUM), &s.spec_text);
    s.spec_x = (int16_t)(BAR_R - lv_obj_get_style_width(s.spec, 0));
    lv_obj_set_x(s.spec, s.spec_x);
    gesture_bind(s.spec, on_spec, 0);
    s.own = word_pill(root, "", &s.own_text);       /* its word: refresh_pills, from the block's editor */
    gesture_bind(s.own, on_own, 0);
    s.fav = pill(root, PILLS_H);
    lv_obj_center(theme_icon(s.fav, &icon_star, C_PRIMARY));
    gesture_bind(s.fav, on_fav, 0);

    s.scope = analyzer_create(root, UI_GUTTER, PLOT_Y, AVAIL, PLOT_H);
    gesture_bind(s.scope, on_scope, 0);

    s.hint = theme_label(root, &font_label_14, C_SECOND, 0);
    theme_one_line(s.hint, AVAIL - 4);
    lv_obj_set_pos(s.hint, UI_GUTTER + 2, HINT_Y);
    card_row_create(&s.next, root, NEXT_Y, on_next);

    dock_create(&s.dock, root);
    for (int i = 0; i < DOCK_CELLS; i++)
        gesture_bind(s.dock.cell[i].box, on_dock, i);
}

/* ---------------------------------------------------------------- refreshing */

/* the chain's effects as tiles in chain order (the split and merge are on the chain screen), the edited one ringed */
static void refresh_tabs(struct ui_ctx *ui, int shown)
{
    const struct preset *p = &ui->rig->preset;
    int n = 0;
    for (int i = 0; i < ui->topo.count && shown; i++)
        if (ui->topo.node[i].kind == NODE_EFFECT)
            s.tab_pos[n++] = (int8_t)i;
    int w = n ? (AVAIL - (n - 1) * TAB_GAP) / n : 0;
    for (int i = 0; i < PRESET_SLOTS; i++) {
        struct tile_named *t = &s.tabs[i];
        show(t->t.box, i < n);
        if (i >= n)
            continue;
        int x = UI_GUTTER + i * (TAB_MAX_W + TAB_GAP), tw = TAB_MAX_W;
        if (w <= TAB_MAX_W) {               /* many: edge to edge, the pixels left over between them */
            x = i * (AVAIL + TAB_GAP) / n;
            tw = (i + 1) * (AVAIL + TAB_GAP) / n - TAB_GAP - x;
            x += UI_GUTTER;
        }
        int pos = s.tab_pos[i], sl = p->order[pos], menu = p->slot[sl].menu;
        tile_named_place(t, x, TABS_Y, tw, TAB_H);
        tile_named_set(t, ui_slot_tag(ui, sl), "", menu, p->slot[sl].on,
                       pos == ui->sel ? theme_menu_color(menu) : 0);
        /* the hold bar inside the ring and the rounded corners */
        lv_obj_set_pos(t->t.track, R_TILE - TAB_RING, TAB_H - 2 - 2 - TAB_RING);
        lv_obj_set_width(t->t.track, tw - 2 * R_TILE);
    }
}

/* the pills from the right: Spectrum, the block's own editor, the star, the row; then On / Off and the effect from
   the left */
static void refresh_pills(struct ui_ctx *ui, int slot, int rows, int scope)
{
    const struct rig *r = ui->rig;
    struct block_ui_info own;
    int has_own = block_ui_info(ui, slot, &own), y = scope ? SC_PILLS_Y : PILLS_Y;
    uint32_t c = theme_menu_color(r->preset.slot[slot].menu);
    block_pills_y(&s.pills, y);
    lv_obj_set_y(s.spec, y);
    lv_obj_set_y(s.own, y);
    lv_obj_set_y(s.fav, y);
    theme_set_bg(s.spec, scope ? C_ACCENT : C_SURFACE);
    theme_set_color(s.spec_text, scope ? C_BG : C_PRIMARY);
    int x = s.spec_x - PILLS_GAP;
    show(s.own, has_own);
    if (has_own) {
        if (strcmp(lv_label_get_text(s.own_text), own.pill) != 0) {
            lv_label_set_text(s.own_text, own.pill);
            s.own_w = (int16_t)(2 * PILL_PAD + text_w(own.pill, &font_body_16));
            lv_obj_set_width(s.own, s.own_w);
        }
        x -= s.own_w;
        lv_obj_set_x(s.own, x);
        x -= PILLS_GAP;
    }
    x -= PILLS_H;
    lv_obj_set_x(s.fav, x);
    int right = block_pills_page(&s.pills, ui->edit_row, rows, x - PILLS_GAP);
    int pw = block_pills_power(&s.pills, r, slot, c, UI_GUTTER), mx = UI_GUTTER + pw + PILLS_GAP;
    char name[32];
    ui_slot_name(ui, slot, name, sizeof name);
    block_pills_model(&s.pills, name, r->preset.slot[slot].on, c, mx, right - mx - PILLS_MODEL_FIXED);
}

/* what moves parameter k (prm) of the slot: the first link's key ("+" with a scene value or more links), or
   "Scene"; "" = nothing */
static void source_text(const struct rig *r, int slot, int k, const struct rig_param *prm, char *out, unsigned size)
{
    int scene = rig_scene_param(r, slot, k), link = control_find_param(r, slot, prm->def.idx, 0);
    out[0] = 0;
    if (link >= 0) {
        int more = scene || control_find_param(r, slot, prm->def.idx, link + 1) >= 0;
        lv_snprintf(out, size, "%s%s", ui_key_name(r->preset.controls.c[link].key), more ? " +" : "");
    } else if (scene) {
        lv_snprintf(out, size, "%s", T(MSG_CHAIN_P_SCENE));
    }
}

static void refresh_dock(struct ui_ctx *ui, int slot)
{
    const struct rig *r = ui->rig;
    int np = rig_param_count(r, slot);
    uint32_t c = theme_menu_color(r->preset.slot[slot].menu);
    for (int i = 0; i < DOCK_CELLS; i++) {
        int k = ui->edit_row * 3 + i;
        struct rig_param p;
        char source[32];
        if (k >= np || rig_param(r, slot, k, &p) != 0) {
            dock_empty(&s.dock, i);
            continue;
        }
        source_text(r, slot, k, &p, source, sizeof source);
        dock_set_source(&s.dock, i, p.def.name, source, C_ACCENT, p.text, ui_param_frac(&p), c, 0);
    }
}

/* the next row in small cards, and the hint over them: what MENU does */
static void refresh_next(struct ui_ctx *ui, int slot, int rows, int shown)
{
    const struct rig *r = ui->rig;
    int np = rig_param_count(r, slot), row = next_row(ui);
    struct block_ui_info own;
    shown = shown && rows > 1;
    show(s.hint, shown);
    if (shown) {
        int on_own = block_ui_info(ui, slot, &own) && own_row(ui, &own);
        theme_set_text(s.hint, on_own ? own.hint : T(MSG_EDIT_NEXT_ROW));
    }
    card_row_show(&s.next, shown);
    for (int i = 0; i < 3; i++) {
        int k = row * 3 + i;
        struct rig_param p;
        if (!shown || k >= np || rig_param(r, slot, k, &p) != 0) {
            card_row_set(&s.next, i, 0, "", "");
            continue;
        }
        char source[32];
        source_text(r, slot, k, &p, source, sizeof source);
        card_row_set(&s.next, i, p.def.name, source, p.text);
    }
}

static void refresh(struct ui_ctx *ui)
{
    const struct rig *r = ui->rig;
    int slot = selected_slot(ui);
    if (slot < 0)
        return;                         /* only reachable with a block selected */
    int rows = row_count(ui);
    if (ui->edit_row >= rows)
        ui->edit_row = rows - 1;
    int scope = ui->edit_scope;

    /* the bar: the effect, its category and its place */
    char name[32], note[64], place[32];
    ui_slot_name(ui, slot, name, sizeof name);
    const char *cat = ui_menu_name(r->preset.slot[slot].menu);
    ui_place_text(ui, r->preset.route.cell[slot], place, sizeof place);
    if (place[0])
        lv_snprintf(note, sizeof note, "%s \xC2\xB7 %s", cat, place);
    else
        lv_snprintf(note, sizeof note, T(MSG_EDIT_NOTE_PLACE), cat, ui->sel + 1, r->preset.count);
    top_bar_sub_note(name, note);
    top_bar_scene();

    refresh_tabs(ui, !scope);
    refresh_pills(ui, slot, rows, scope);
    refresh_next(ui, slot, rows, !scope);
    if (scope) {
        analyzer_show(1);
        analyzer_watch(&r->chain, slot, (enum analyzer_mode)ui->scope_mode, theme_menu_color(r->preset.slot[slot].menu));
    } else {
        analyzer_show(0);
    }
    refresh_dock(ui, slot);
}

static int input(struct ui_ctx *ui, const struct input_event *ev)
{
    int slot = selected_slot(ui);
    int d = ui_turned(ev, ENC_MENU);
    if (d) {
        int rows = row_count(ui);
        ui->edit_row = ((ui->edit_row + d) % rows + rows) % rows;
        ui->rev++;
        return 1;
    }
    for (int i = 0; i < 3; i++)
        if (ev->type == IN_TURN && ev->id == ENC_KNOB1 + i && slot >= 0) {
            int k = ui->edit_row * 3 + i;
            if (k < rig_param_count(ui->rig, slot)) {
                ui->edit_knob = i;
                rig_param_nudge(ui->rig, slot, k, ev->fast);
                ui_changed();
            }
            return 1;
        }
    if (ui_pressed(ev, BTN_EFX) && slot >= 0) {
        rig_toggle(ui->rig, slot);
        ui_changed();
        return 1;
    }
    if (ui_pressed(ev, BTN_EXP) && slot >= 0) {
        int k = ui->edit_row * 3 + ui->edit_knob, n = rig_param_count(ui->rig, slot);
        ui_link_param(slot, k < n ? k : ui->edit_row * 3);
        return 1;
    }
    if (ui_pressed(ev, BTN_CTRL) && slot >= 0) {
        ui->browse_slot = slot;
        ui->browse_cell = -1;
        ui->browse_pos = ui->sel;
        ui_go(SCR_BROWSE);
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {
        struct block_ui_info own;
        if (block_ui_info(ui, slot, &own) && own_row(ui, &own)) {
            block_ui_open(ui, ui->edit_row * 3);
        } else {                            /* the next row, round (EXIT goes back) */
            ui->edit_row = next_row(ui);
            ui->rev++;
        }
        return 1;
    }
    return 0;
}

static void leave(struct ui_ctx *ui)
{
    (void)ui;
    analyzer_stop();                            /* no tap while another screen shows */
}

static void tick(struct ui_ctx *ui)
{
    if (ui->edit_scope)
        analyzer_tick();
}

const struct screen screen_edit = { create, 0, refresh, input, leave, tick };
