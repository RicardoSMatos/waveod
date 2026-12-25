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
#include "ui/block_ui.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/ui_internal.h"
#include "ui/widgets/analyzer.h"
#include "ui/widgets/card_row.h"
#include "ui/widgets/dock.h"
#include "ui/widgets/edit_bar.h"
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
    struct edit_bar bar;                        /* the pills */
    lv_obj_t *scope;
    lv_obj_t *hint;
    struct card_row next;
    struct dock dock;
} s SDRAM_BSS;

static int selected_slot(const struct ui_ctx *ui)
{
    return ui->sel < ui->topo.count ? ui->topo.node[ui->sel].slot : -1;
}

/* the active row holds parameters of the block's own editor, one MENU opens (ui/block_ui.h) */
static int own_row(const struct ui_ctx *ui, const struct block_ui_info *own)
{
    return own->hint && ui->edit_row >= own->first / 3 && ui->edit_row <= (own->first + own->count - 1) / 3;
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

    edit_bar_create(&s.bar, root, PILLS_Y);
    gesture_bind(s.bar.pills.page, on_page, 0);
    gesture_bind(s.bar.spec, on_spec, 0);
    gesture_bind(s.bar.own, on_own, 0);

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

static void refresh_dock(struct ui_ctx *ui, int slot)
{
    for (int i = 0; i < DOCK_CELLS; i++)
        edit_param_dock(&s.dock, i, ui, slot, ui->edit_row * 3 + i);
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
        edit_param_source(r, slot, k, &p, source, sizeof source);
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

    edit_bar_title(ui, slot);

    refresh_tabs(ui, !scope);
    edit_bar_set(&s.bar, ui, slot, scope ? SC_PILLS_Y : PILLS_Y, ui->edit_row, rows, scope ? EDIT_BAR_SPEC : 0);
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
