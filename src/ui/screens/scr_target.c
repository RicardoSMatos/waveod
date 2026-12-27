/*
 * What a link does (a chip or a row's "+" on a key's screen, scr_controls.c; a link or a trigger of the modulators'
 * screen; "Choose" on the footswitch map; a link just made on the assign screen), the rounded style (ui/theme.h),
 * the design's boards 3 and 12. The kind of press was chosen before (the key's screen's rows): the bar names it
 * ("Press B", "Hold B", "Expression pedal 1 · Side A"), with the mode and a hint under it, and at its right the
 * destinations as segments: Blocks, Scenes, Functions, Modulators (an ADSR's trigger: a preset's table only) and
 * MIDI. A pedal has Blocks and MIDI, a modulator's link blocks only (no segments), the global table no blocks and
 * no modulators.
 *   Blocks      the chain's blocks as tiles (on / off as on the strip; the one looked at ringed in its colour, an
 *               amber dot on the one the link acts on), then a card: the block's name and place in the chain, what
 *               to do with it as segments ("Turn it on and off", "Change a knob"; a pedal "On when it moves", "On
 *               with this side"), then rows for what it does now: Knob (the parameter; a sheet lists them);
 *               on and off: Toggle (CB_TOGGLE), and while that is off Only while held and Reversed (a MIDI CC's:
 *               Toggle and Reversed side by side, and a sentence on what its values do)
 *   Scenes      scenes 1-4, then Next / Previous scene
 *   Functions   the footswitch functions, then "Remove this action"
 *   Modulators  MOD 1-4 with their type (an OFF one becomes an ADSR, another type is told it will not trigger)
 *   MIDI        a control change or a program change (a pedal: control changes), what it does, then its values as
 *               cells: Value when off / on, and Sent (or the curve)
 * Under the choice the link has, a row "Only while held" (CW_MOMENT; "Right away" for a function, a scene or a
 * program change, which act once on the way down) where control_moment_ok allows it. A MIDI CC's link has "Only at
 * one value" (CW_VALUE) there, and beside it that value; it starts at the one last received from that CC. Picking
 * sets the link at once, so it is heard. The dock: a parameter's two values on knobs 1 and 2 and its curve on knob 3
 * (a pedal's, a MIDI CC's, a modulator's link); MIDI out's controller (or program) and channel on knobs 1 and 2; none
 * otherwise. A link for one value of its CC sets one value (knob 2, or a cell) and has the CC's on knob 3.
 *
 * Removing ("Remove this action", MENU held): on the global table the link leaves every mode it is in (a footswitch
 * pair's looper off the pair everywhere); on a preset this preset only, a CA_NOTHING link keeping the global ones
 * out (control_keep_out). A new link left without a choice is dropped; a global link opened through a copy of its
 * group in the preset: the copy is taken back unless something changed (ui_ctl_peek).
 *
 * Controls: MENU turns = the cursor over every choice and row, destination after destination; MENU press = take it
 * (a row: flip it or open its sheet; a MIDI value: turn it with MENU, press again to end); MENU hold = remove; the
 * knobs as the dock shows; EXIT or ‹ = back (a new link left without a choice is dropped); EFX = the chain tab
 * (dropped the same way; not while the sheet is up).
 * Touch: tap a destination or a tile = look at it; tap a choice = take it; tap a row = flip it or open it; drag a
 * value sideways = turn it; tap the curve or Sent = the next; drag the functions up / down = scroll. The
 * footswitches and pedals play meanwhile.
 */
#include "model/control.h"
#include "model/param_format.h"
#include "platform/sdram.h"
#include "ui/i18n.h"
#include "ui/images/icons.h"
#include "ui/theme.h"
#include "ui/ui_internal.h"
#include "ui/widgets/dock.h"
#include "ui/widgets/fs_keys.h"
#include "ui/widgets/list_col.h"
#include "ui/widgets/segs.h"
#include "ui/widgets/sheet.h"
#include "ui/widgets/tile.h"
#include "ui/widgets/top_bar.h"
#include <string.h>
#include "ui/sdram_code.h"           /* last: this screen runs from SDRAM */

#define CARD_X     UI_GUTTER
#define CARD_W     (UI_W - 2 * UI_GUTTER)
#define IN_X       12                       /* the card's content from its edges */
#define IN_W       (CARD_W - 2 * IN_X)
#define TILE_Y     (UI_TOPBAR_H + 2)
#define TILE_H     32                       /* under TILE_NAMED_H: the tag alone */
#define TILE_GAP   5
#define TOP_Y      TILE_Y                   /* a card with no tiles over it */
#define BLOCK_Y    (TILE_Y + TILE_H + UI_GAP)
#define BOTTOM     (UI_H - 8)
#define ABOVE_DOCK (UI_H - UI_DOCK_H - UI_GAP)
#define CELL_H     38                       /* MIDI out's values, over the dock */
#define CELL_Y     (ABOVE_DOCK - CELL_H)
#define CELL_W     ((CARD_W - 2 * UI_GAP) / 3)
#define HEAD_Y     10
#define LH_14      17
#define LH_12      14
#define SEG_H      32
#define ACTS_Y     36
#define SEP_Y      (ACTS_Y + SEG_H + 8)
#define ROW_H      42                       /* a row with its sentence */
#define HALF_H     34                       /* a row beside the dock's values: no sentence */
#define ROW_PAD    8
#define RING       2
#define SWITCH_W   46
#define SWITCH_H   28
#define KNOB_D     24
#define CHOICE_H   56                       /* the scenes' and modulators' cards */
#define CHOICE_GAP 8
#define CHOICE_W   ((IN_W - 3 * CHOICE_GAP) / 4)
#define STEP_Y     (HEAD_Y + CHOICE_H + 8)
#define FN_ROW_H   32
#define PAR_ROW_H  34
#define PAR_VIS    5
#define DOT        5
#define DRAG_RANGE 200                      /* px for a value's whole range */
#define C_OFF_TRACK C_PICKED_BG             /* a switch that is off */
#define MAX_STOPS  32
#define PARTS      20
#define ED_EXACT   2

enum { D_BLOCK, D_SCENE, D_FN, D_MOD, D_MIDI, D_KINDS };
enum { A_TOGGLE, A_MOVE, A_GROUP, A_PARAM };                /* what to do with a block */

/* the cursor's stops: a kind and an index */
enum { ST_ACT = 1, ST_KNOB, ST_FLIP, ST_MOMENT, ST_REVERSE, ST_SCENE, ST_STEP, ST_FN, ST_MOD, ST_MIDI, ST_CELL, ST_EXACT,
       ST_VALUE };
#define STOP(t, i) ((t) << 8 | (i))
#define ST_T(s)    ((s) >> 8)
#define ST_I(s)    ((s) & 255)

/* touch tags */
#define T_OUTSIDE  200

struct dest {
    uint8_t kind;
    int8_t slot;
};

/* a row of the card: a name, a sentence under it, a switch at its right (or Knob: a name, a value, ›) */
struct row {
    lv_obj_t *box, *title, *sub, *track, *knob, *value, *chev;
};

struct choice {
    lv_obj_t *box, *top, *name;
};

struct cell {
    lv_obj_t *box, *label, *value;
};

static struct {
    struct tile_named tiles[PRESET_SLOTS];
    lv_obj_t *dots[PRESET_SLOTS];
    lv_obj_t *card, *name, *place, *sep, *sep2, *text;
    struct segs acts, steps, kinds;
    struct row flip, moment, reverse, knob, exact, value;
    struct choice choices[4];               /* scenes 1-4, MOD 1-4 */
    struct list_col fns;
    const lv_font_t *fn_font;
    struct cell cells[3];
    struct dock dock;
    /* the parameters' sheet (on the top layer: made once) */
    struct sheet sh;
    struct list_col pars;
    int8_t par_k[PRESET_KNOBS + 8];
    int npars, par_cur, par_top;
    int sheet_h, sheet_end;                 /* what sheet_set was last given (-1: again) */
    const lv_font_t *par_font;
    /* the choices */
    struct dest dests[PRESET_SLOTS + 4];
    int ndests, cur_dest;
    uint16_t stops[MAX_STOPS];
    int nstops, cur;
    int fn_top;
    int editing;                            /* a MIDI value turned with MENU (0 / 1; ED_EXACT: the CC's), -1 */
    int chosen;                             /* something was picked since the screen opened */
    float drag_from;
    int drag_int;
    /* the card's parts: hidden or shown once per refresh (hiding all, then showing some, would redraw them) */
    lv_obj_t *parts[PARTS];
    uint8_t want[PARTS];
    int nparts, deferring;
} s SDRAM_BSS;

static void show_now(lv_obj_t *o, int on)
{
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
        return;
    if (on)
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void show(lv_obj_t *o, int on)
{
    for (int i = 0; s.deferring && i < s.nparts; i++)
        if (s.parts[i] == o) {
            s.want[i] = (uint8_t)on;
            return;
        }
    show_now(o, on);
}

static void part(lv_obj_t *o)
{
    if (s.nparts < PARTS)
        s.parts[s.nparts++] = o;
}

static void pos(lv_obj_t *o, int x, int y)
{
    if (lv_obj_get_style_x(o, 0) != x)
        lv_obj_set_x(o, x);
    if (lv_obj_get_style_y(o, 0) != y)
        lv_obj_set_y(o, y);
}

static void size(lv_obj_t *o, int w, int h)
{
    if (lv_obj_get_style_width(o, 0) != w)
        lv_obj_set_width(o, w);
    if (lv_obj_get_style_height(o, 0) != h)
        lv_obj_set_height(o, h);
}

static int text_w(const char *t, const lv_font_t *f)
{
    return lv_text_get_width(t, (uint32_t)strlen(t), f, 0);
}

/* a box's ground and its 2 px border the same (or white: the cursor) */
static void ring(lv_obj_t *b, uint32_t bg, int on)
{
    theme_set_bg(b, bg);
    theme_set_border(b, on ? C_PRIMARY : bg);
}

/* ---------------------------------------------------------------- the link */

static struct control *link(struct ui_ctx *ui)
{
    return &ui_ctl_table(ui)->c[ui->target_link];
}

static int pedal(struct ui_ctx *ui)
{
    return CK_IS_PEDAL(link(ui)->key);
}

/* a modulator: parameters of blocks only (the audio engine moves them, docs/modulators.md) */
static int modulator(struct ui_ctx *ui)
{
    return CK_IS_MOD(link(ui)->key);
}

/* a pedal, a MIDI CC or a modulator: its links follow a position (heel / toe values, a curve) */
static int sweeps(struct ui_ctx *ui)
{
    return CK_SWEEPS(link(ui)->key);
}

static int midi_pc(struct ui_ctx *ui)
{
    return link(ui)->action == CA_MIDI && (link(ui)->flags & CF_PC);
}

/* a MIDI CC's link: it can wait for one value of the CC */
static int exact_ok(struct ui_ctx *ui)
{
    return CK_IS_MIDI(link(ui)->key);
}

static int exact(struct ui_ctx *ui)
{
    return CONTROL_EXACT(link(ui));
}

/* the link follows its position along a curve */
static int curved(struct ui_ctx *ui)
{
    return sweeps(ui) && !exact(ui);
}

static int valid(struct ui_ctx *ui)
{
    return ui->target_link >= 0 && ui->target_link < ui_ctl_table(ui)->count;
}

/* nothing picked yet for a new link: nothing shows as what it does */
static int unset(struct ui_ctx *ui)
{
    return ui->target_new && !s.chosen;
}

static int moment_ok(struct ui_ctx *ui)
{
    return control_moment_ok(ui->rig, ui_ctl_table(ui), link(ui));
}

static void edited(struct ui_ctx *ui)
{
    ui_ctl_edited(ui);
}

/* ---------------------------------------------------------------- the destinations */

static void build_dests(struct ui_ctx *ui)
{
    const struct preset *p = &ui->rig->preset;
    s.ndests = 0;
    for (int pos = 0; pos < p->count && !ui->ctl_global; pos++)     /* the global table: no blocks */
        if (rig_slot_used(ui->rig, p->order[pos]))
            s.dests[s.ndests++] = (struct dest){ D_BLOCK, (int8_t)p->order[pos] };
    if (modulator(ui))
        return;
    if (!pedal(ui)) {
        s.dests[s.ndests++] = (struct dest){ D_SCENE, -1 };
        s.dests[s.ndests++] = (struct dest){ D_FN, -1 };
        if (!ui->ctl_global)                        /* an ADSR's trigger: the preset's table only */
            s.dests[s.ndests++] = (struct dest){ D_MOD, -1 };
    }
    s.dests[s.ndests++] = (struct dest){ D_MIDI, -1 };
}

static int block_count(void)
{
    int n = 0;
    while (n < s.ndests && s.dests[n].kind == D_BLOCK)
        n++;
    return n;
}

static int dest_kind(void)
{
    return s.cur_dest >= 0 && s.cur_dest < s.ndests ? s.dests[s.cur_dest].kind : D_KINDS;
}

/* the destination the link has, -1 when none (or nothing picked yet for a new link) */
static int applied_dest(struct ui_ctx *ui)
{
    const struct control *l = link(ui);
    if (unset(ui))
        return -1;
    for (int i = 0; i < s.ndests; i++) {
        const struct dest *d = &s.dests[i];
        if ((d->kind == D_BLOCK && (l->action == CA_BLOCK || l->action == CA_PARAM) && l->slot == d->slot) ||
            (d->kind == D_SCENE && l->action == CA_SCENE) || (d->kind == D_FN && l->action == CA_FN) ||
            (d->kind == D_MOD && l->action == CA_MOD) || (d->kind == D_MIDI && l->action == CA_MIDI))
            return i;
    }
    return -1;
}

/* the link acts on the destination looked at */
static int here(struct ui_ctx *ui)
{
    return applied_dest(ui) == s.cur_dest && s.cur_dest >= 0;
}

static int has_params(struct ui_ctx *ui, int slot)
{
    struct rig_param p;
    for (int k = 0; k < rig_param_count(ui->rig, slot); k++)
        if (rig_param(ui->rig, slot, k, &p) == 0 && p.def.idx < PRESET_KNOBS)
            return 1;
    return 0;
}

/* what can be done with a block: segments in this order */
static int block_acts(struct ui_ctx *ui, int slot, int *acts)
{
    int n = 0, key = link(ui)->key;
    if (pedal(ui)) {
        acts[n++] = A_MOVE;
        if (key != CK_EXP2)
            acts[n++] = A_GROUP;
    } else if (!modulator(ui)) {
        acts[n++] = A_TOGGLE;
    }
    if (has_params(ui, slot))
        acts[n++] = A_PARAM;
    return n;
}

static int dock_kind(struct ui_ctx *ui);

static int act_lit(struct ui_ctx *ui, int act)
{
    const struct control *l = link(ui);
    if (!here(ui))
        return 0;
    return act == A_TOGGLE ? l->action == CA_BLOCK : act == A_MOVE ? l->action == CA_BLOCK && l->arg :
           act == A_GROUP ? l->action == CA_BLOCK && !l->arg : l->action == CA_PARAM;
}

/* the parameter link's parameter here, -1 */
static int param_here(struct ui_ctx *ui, struct rig_param *p)
{
    return here(ui) && dest_kind() == D_BLOCK ? control_param_index(ui->rig, link(ui), p) : -1;
}

/* an on / off link, on the block looked at: it can be a toggle */
static int flip_ok(struct ui_ctx *ui)
{
    return here(ui) && link(ui)->action == CA_BLOCK && !pedal(ui);
}

static int reverse_ok(struct ui_ctx *ui)
{
    return flip_ok(ui) && link(ui)->arg != CB_TOGGLE;
}

/* the cursor's stops on the destination looked at */
static void build_stops(struct ui_ctx *ui)
{
    s.nstops = 0;
    int kind = dest_kind(), on = here(ui);
    const struct control *l = link(ui);
#define ADD(st) do { if (s.nstops < MAX_STOPS) s.stops[s.nstops++] = (uint16_t)(st); } while (0)
    if (kind == D_BLOCK) {
        int acts[4], n = block_acts(ui, s.dests[s.cur_dest].slot, acts);
        if (!modulator(ui))
            for (int i = 0; i < n; i++)
                ADD(STOP(ST_ACT, i));
        if ((on && l->action == CA_PARAM) || (modulator(ui) && n))
            ADD(STOP(ST_KNOB, 0));
        if (flip_ok(ui))
            ADD(STOP(ST_FLIP, 0));
        if (on && moment_ok(ui))
            ADD(STOP(ST_MOMENT, 0));
        if (reverse_ok(ui))
            ADD(STOP(ST_REVERSE, 0));
    } else if (kind == D_SCENE) {
        for (int i = 0; i < SCENE_COUNT; i++)
            ADD(STOP(ST_SCENE, i));
        ADD(STOP(ST_STEP, 0));
        ADD(STOP(ST_STEP, 1));
        if (on && moment_ok(ui))
            ADD(STOP(ST_MOMENT, 0));
    } else if (kind == D_FN) {
        for (int i = 0; i <= ui_function_count; i++)    /* the last: Remove this action */
            ADD(STOP(ST_FN, i));
        if (on && moment_ok(ui))
            ADD(STOP(ST_MOMENT, 0));
    } else if (kind == D_MOD) {
        for (int i = 0; i < MOD_COUNT; i++)
            ADD(STOP(ST_MOD, i));
        if (on && moment_ok(ui))
            ADD(STOP(ST_MOMENT, 0));
    } else if (kind == D_MIDI) {
        ADD(STOP(ST_MIDI, 0));
        if (!pedal(ui))
            ADD(STOP(ST_MIDI, 1));
        if (on && !midi_pc(ui)) {
            if (!exact(ui))
                ADD(STOP(ST_CELL, 0));
            ADD(STOP(ST_CELL, 1));
        }
        if (on && (sweeps(ui) ? curved(ui) && !midi_pc(ui) : moment_ok(ui)))
            ADD(STOP(ST_CELL, 2));
    }
    if (on && exact_ok(ui)) {
        ADD(STOP(ST_EXACT, 0));
        if (exact(ui) && !dock_kind(ui))                /* with a dock: its knob 3 */
            ADD(STOP(ST_VALUE, 0));
    }
#undef ADD
    if (s.cur >= s.nstops)
        s.cur = s.nstops ? s.nstops - 1 : 0;
}

/* what the link does now among the stops */
static int stop_lit(struct ui_ctx *ui, int st)
{
    const struct control *l = link(ui);
    int i = ST_I(st);
    if (!here(ui))
        return 0;
    switch (ST_T(st)) {
    case ST_ACT: {
        int acts[4], n = block_acts(ui, s.dests[s.cur_dest].slot, acts);
        return i < n && act_lit(ui, acts[i]);
    }
    case ST_SCENE: return l->arg == i;
    case ST_STEP:  return l->arg == (i ? SCENE_PREV : SCENE_NEXT);
    case ST_FN:    return i < ui_function_count && l->arg == ui_functions[i];
    case ST_MOD:   return l->arg == i;
    case ST_MIDI:  return ((l->flags & CF_PC) != 0) == i;
    default:       return 0;
    }
}

static int lit_stop(struct ui_ctx *ui)
{
    for (int i = 0; i < s.nstops; i++)
        if (stop_lit(ui, s.stops[i]))
            return i;
    return 0;
}

static int cursor_on(int st)
{
    return s.cur >= 0 && s.cur < s.nstops && s.stops[s.cur] == st && !sheet_shown(&s.sh);
}

static void set_dest(struct ui_ctx *ui, int i)
{
    s.cur_dest = i < 0 ? 0 : i >= s.ndests ? s.ndests - 1 : i;
    s.cur = 0;
    s.editing = -1;
    build_stops(ui);
    s.cur = lit_stop(ui);
    if (dest_kind() == D_FN && s.cur < s.nstops && ST_T(s.stops[s.cur]) == ST_FN)
        s.fn_top = ST_I(s.stops[s.cur]) - 1;
    ui->rev++;
}

/* the cursor over every stop, destination after destination */
static void step_cursor(struct ui_ctx *ui, int d)
{
    s.editing = -1;
    while (d) {
        int dir = d > 0 ? 1 : -1, i = s.cur + dir;
        if (i >= 0 && i < s.nstops) {
            s.cur = i;
        } else {
            int next = s.cur_dest + dir;
            if (next < 0 || next >= s.ndests)
                break;
            s.cur_dest = next;
            s.cur = 0;
            build_stops(ui);
            s.cur = dir > 0 ? 0 : s.nstops - 1;
        }
        d -= dir;
    }
    if (dest_kind() == D_FN && s.cur < s.nstops && ST_T(s.stops[s.cur]) == ST_FN)
        list_col_keep(&s.fn_top, ST_I(s.stops[s.cur]), s.fns.vis, ui_function_count + 1);
    ui->rev++;
}

/* ---------------------------------------------------------------- changes */

/* the link out ("Remove this action", MENU held), then back: on the global table out of every mode it is in (a
   footswitch's function off the key everywhere), on a preset out of this one only */
static void remove_here(struct ui_ctx *ui)
{
    struct preset_controls *c = ui_ctl_table(ui);
    struct control was = c->c[ui->target_link];
    int key = was.key, modes = 0;
    if (ui->target_new && !s.chosen) {              /* a new link that never went anywhere: dropped on the way out */
        ui_back();
        return;
    }
    if (ui->ctl_global) {
        modes = preset_control_remove_alike(c, ui->target_link);
    } else {                                        /* a preset: it stays out, not the global links back */
        preset_control_remove(c, ui->target_link);
        if (was.action != CA_NOTHING)
            control_keep_out(ui->rig, key, was.modes, was.when == CW_HOLD, (was.flags & CF_ALT) != 0);
        ui_ctl_peek_done(ui);                       /* a copy made to come here stays, with this link out */
    }
    int several = key < CK_TOE && (modes & (modes - 1));          /* more than one mode bit */
    ui->target_new = 0;
    /* a modulator's trigger or knob: the words of the modulators' screen */
    ui_toast(T(several ? MSG_CTL_REMOVED_ALL_MODES : was.action == CA_MOD ? MSG_MODS_TOAST_TRIGGER_GONE :
               CK_IS_MOD(key) ? MSG_MODS_TOAST_LINK_GONE : MSG_COMMON_LINK_REMOVED));
    edited(ui);
    ui_back();
}

/* the link now triggers modulator `mod`: a footswitch's press link holds its gate while down (a long press link
   stays one: a tap); an OFF modulator becomes an ADSR, another type is told (the trigger does nothing until it is
   an ADSR) */
static void trigger(struct ui_ctx *ui, struct control *l, int mod)
{
    if (l->key < CK_KEYS && l->when == CW_PRESS && moment_ok(ui))
        l->when = CW_MOMENT;
    struct preset_mod *m = &ui->rig->preset.mods.m[mod % MOD_COUNT];
    char text[64];
    if (m->type == MOD_ADSR)
        return;
    if (m->type == MOD_OFF) {
        preset_mod_default(m, MOD_ADSR);
        m->type = MOD_ADSR;
        lv_snprintf(text, sizeof text, T(MSG_TARGET_MOD_MADE_ADSR), mod + 1);
    } else {
        lv_snprintf(text, sizeof text, T(MSG_TARGET_MOD_NOT_ADSR), mod + 1);
    }
    ui_toast(text);
}

/* the curve's byte in range (a link for one value keeps the CC's value there) */
static void fix_curve(struct control *l)
{
    if (!CONTROL_EXACT(l) && l->curve >= CC_COUNT)
        l->curve = CC_LINEAR;
}

/* the link takes action / slot / arg (a block's on / off, a scene, a function, a trigger); again keeps it */
static void take(struct ui_ctx *ui, int action, int slot, int arg)
{
    struct control *l = link(ui);
    int again = !unset(ui) && l->action == action && l->arg == arg && (action != CA_BLOCK || l->slot == slot);
    s.chosen = 1;
    if (again) {
        ui->rev++;
        return;
    }
    l->action = (uint8_t)action;
    l->slot = (int8_t)(action == CA_BLOCK ? slot : -1);
    l->arg = (uint8_t)arg;
    l->flags &= CF_ALT;                             /* still the key's second function's when it was */
    if (action == CA_MOD)
        trigger(ui, l, arg);
    fix_curve(l);
    edited(ui);
}

/* parameter k of slot (rig_param order); the same one again keeps its values */
static void take_param(struct ui_ctx *ui, int slot, int k)
{
    struct control *l = link(ui);
    struct rig_param p;
    s.chosen = 1;
    if (!unset(ui) && l->action == CA_PARAM && l->slot == slot && control_param_index(ui->rig, l, &p) == k) {
        ui->rev++;
        return;
    }
    l->slot = (int8_t)slot;
    if (control_set_param(ui->rig, l, k) != 0)
        return;
    fix_curve(l);
    edited(ui);
}

static void take_midi(struct ui_ctx *ui, int program)
{
    struct control *l = link(ui);
    s.chosen = 1;
    if (!unset(ui) && l->action == CA_MIDI && ((l->flags & CF_PC) != 0) == program) {
        ui->rev++;
        return;
    }
    control_set_midi(l, program);
    fix_curve(l);
    edited(ui);
}

/* Only while held / Right away: a press link <-> a momentary one */
static void flip_moment(struct ui_ctx *ui)
{
    struct control *l = link(ui);
    if (!moment_ok(ui))
        return;
    l->when = (uint8_t)(l->when == CW_MOMENT ? CW_PRESS : CW_MOMENT);
    edited(ui);
}

static void flip_toggle(struct ui_ctx *ui)
{
    struct control *l = link(ui);
    if (!flip_ok(ui))
        return;
    l->arg = l->arg == CB_TOGGLE ? CB_ON : CB_TOGGLE;
    if (l->arg == CB_TOGGLE && l->when == CW_MOMENT)
        l->when = CW_PRESS;                         /* it flips on the press, never while held */
    edited(ui);
}

static void flip_reverse(struct ui_ctx *ui)
{
    if (!reverse_ok(ui))
        return;
    link(ui)->arg = (uint8_t)!link(ui)->arg;
    edited(ui);
}

static void set_curve(struct ui_ctx *ui, int v)
{
    struct control *l = link(ui);
    v = (v % CC_COUNT + CC_COUNT) % CC_COUNT;
    if (l->curve == v || CONTROL_EXACT(l))
        return;
    l->curve = (uint8_t)v;
    edited(ui);
}

/* Only at one value: at the one this CC sent last (what the player just tried), 127 when it sent none */
static void flip_exact(struct ui_ctx *ui)
{
    struct control *l = link(ui);
    if (!exact_ok(ui))
        return;
    control_set_exact(l, CONTROL_EXACT(l) ? -1 : ui->last_cc == l->key - CK_MIDI ? ui->last_cc_value : 127);
    edited(ui);
}

static void set_exact_value(struct ui_ctx *ui, int v)
{
    struct control *l = link(ui);
    v = v < 0 ? 0 : v > 127 ? 127 : v;
    if (!CONTROL_EXACT(l) || l->curve == v)
        return;
    control_set_exact(l, v);
    edited(ui);
}

enum { M_OFF, M_ON, M_NUMBER, M_CHANNEL };

static int midi_field(struct ui_ctx *ui, int field)
{
    const struct control *l = link(ui);
    return field == M_NUMBER ? l->arg : field == M_CHANNEL ? l->slot & 15 :
           (int)((field == M_OFF ? l->off : l->on) + 0.5f);
}

/* a MIDI out link's number, channel, OFF / ON value */
static void set_midi(struct ui_ctx *ui, int field, int v)
{
    struct control *l = link(ui);
    int max = field == M_CHANNEL ? 15 : 127;
    v = v < 0 ? 0 : v > max ? max : v;
    if (v == midi_field(ui, field))
        return;
    if (field == M_NUMBER)
        l->arg = (uint8_t)v;
    else if (field == M_CHANNEL)
        l->slot = (int8_t)v;
    else if (field == M_OFF)
        l->off = (float)v;
    else
        l->on = (float)v;
    edited(ui);
}

static void set_value(struct ui_ctx *ui, int which, float v)
{
    struct rig_param p;
    struct control *l = link(ui);
    if (control_param_index(ui->rig, l, &p) < 0)
        return;
    float step = p.def.step > 0 ? p.def.step : 1.0f;
    v = p.def.min + (float)(int)((v - p.def.min) / step + (v >= p.def.min ? 0.5f : -0.5f)) * step;
    v = v < p.def.min ? p.def.min : v > p.def.max ? p.def.max : v;
    float *to = which ? &l->on : &l->off;
    if (*to != v) {
        *to = v;
        edited(ui);
    }
}

static void step_value(struct ui_ctx *ui, int which, int d)
{
    struct rig_param p;
    struct control *l = link(ui);
    if (control_param_index(ui->rig, l, &p) < 0)
        return;
    set_value(ui, which, (which ? l->on : l->off) + (float)d * (p.def.step > 0 ? p.def.step : 1.0f));
}

/* ---------------------------------------------------------------- the parameters' sheet */

static void sheet_close_now(void)
{
    sheet_close(&s.sh);
}

/* the block's parameters (those a link can move) in the sheet, the cursor on the one the link moves */
static void pars_open(struct ui_ctx *ui)
{
    if (dest_kind() != D_BLOCK)
        return;
    int slot = s.dests[s.cur_dest].slot, applied = -1, all_fit = 1;
    struct rig_param p;
    int cur = param_here(ui, &p);
    s.npars = 0;
    for (int k = 0; k < rig_param_count(ui->rig, slot) && s.npars < (int)sizeof s.par_k; k++)
        if (rig_param(ui->rig, slot, k, &p) == 0 && p.def.idx < PRESET_KNOBS) {
            if (k == cur)
                applied = s.npars;
            all_fit &= list_col_fits(p.def.name, UI_W - 2 * SHEET_PAD - 2 * 12 - LIST_COL_END);
            s.par_k[s.npars++] = (int8_t)k;
        }
    if (!s.npars)
        return;
    s.par_font = list_col_font(all_fit);
    s.par_cur = applied >= 0 ? applied : 0;
    s.par_top = 0;
    list_col_rows(&s.pars, s.npars < PAR_VIS ? s.npars : PAR_VIS);
    list_col_keep(&s.par_top, s.par_cur, s.pars.vis, s.npars);
    s.sheet_h = -1;                                 /* the language may have changed: set it again */
    sheet_open(&s.sh);
    ui->rev++;
}

static void par_take(struct ui_ctx *ui, int i)
{
    if (i < 0 || i >= s.npars || dest_kind() != D_BLOCK)
        return;
    int slot = s.dests[s.cur_dest].slot;
    sheet_close_now();
    take_param(ui, slot, s.par_k[i]);
    build_stops(ui);
    for (int j = 0; j < s.nstops; j++)              /* the cursor stays on Change a knob */
        if (stop_lit(ui, s.stops[j]))
            s.cur = j;
    ui->rev++;
}

static void on_sheet(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP) {
        sheet_close_now();
        ui->rev++;
    }
}

static void on_pars(struct ui_ctx *ui, const struct gesture *g)
{
    struct gesture at = *g;                         /* the list sits in the sheet: its rows from the sheet's top */
    at.y -= lv_obj_get_y(s.sh.box);
    int i = list_col_touch(&s.pars, &at, &s.par_top, s.npars);
    if (i >= 0)
        par_take(ui, i);
    else if (i == -2)
        ui->rev++;
}

static void refresh_sheet(void)
{
    int vis = s.pars.vis, end = s.par_cur >= s.npars, h = SHEET_BODY_Y + 2 * LIST_COL_PAD + vis * PAR_ROW_H + SHEET_BOTTOM;
    if (h != s.sheet_h || end != s.sheet_end) {     /* sheet_set centres Close again: only on a change (an idle redraw) */
        s.sheet_h = h;
        s.sheet_end = end;
        sheet_set(&s.sh, h, T(MSG_TARGET_KNOB_SHEET), T(MSG_TOP_CLOSE), end);
    }
    list_col_clamp(&s.par_top, vis, s.npars);
    struct ui_ctx *ui = ui_context();
    int slot = s.dests[s.cur_dest].slot;
    struct rig_param p, now;
    int cur = param_here(ui, &now);
    for (int r = 0; r < vis; r++) {
        int i = s.par_top + r;
        if (i >= s.npars || rig_param(ui->rig, slot, s.par_k[i], &p) != 0)
            continue;
        int lit = s.par_k[i] == cur;
        list_col_paint(&s.pars, r, lit ? C_ACCENT_BG : 0, i == s.par_cur);
        list_col_name(&s.pars, r, s.par_font, 12 - LIST_COL_RING, lv_obj_get_style_width(s.pars.rows[r].box, 0) -
                      2 * 12, p.def.name);
        theme_set_color(s.pars.rows[r].name, lit ? C_ACCENT : C_PRIMARY);
    }
    list_col_thumb(&s.pars, s.par_top, s.npars);
}

/* ---------------------------------------------------------------- touch */

static void activate(struct ui_ctx *ui, int st);

static int stop_index(int st)
{
    for (int i = 0; i < s.nstops; i++)
        if (s.stops[i] == st)
            return i;
    return -1;
}

/* a stop touched: the cursor there, then as MENU press */
static void touch_stop(struct ui_ctx *ui, int st)
{
    int i = stop_index(st);
    if (i < 0)
        return;
    s.cur = i;
    s.editing = -1;
    activate(ui, st);
    ui->rev++;
}

static void on_dest_seg(int i)
{
    struct ui_ctx *ui = ui_context();
    int kinds[D_KINDS], n = 0;
    for (int d = 0; d < s.ndests; d++)
        if (!n || kinds[n - 1] != s.dests[d].kind)
            kinds[n++] = s.dests[d].kind;
    if (i < 0 || i >= n || kinds[i] == dest_kind())
        return;
    int a = applied_dest(ui), to = -1;
    for (int d = 0; d < s.ndests && to < 0; d++)    /* blocks: the one the link acts on, else the first */
        if (s.dests[d].kind == kinds[i])
            to = d;
    if (kinds[i] == D_BLOCK && a >= 0 && s.dests[a].kind == D_BLOCK)
        to = a;
    sheet_close_now();
    set_dest(ui, to);
}

static void on_tile(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP && g->tag < block_count() && g->tag != s.cur_dest)
        set_dest(ui, g->tag);
}

static void on_acts(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        touch_stop(ui, STOP(ST_ACT, g->tag));
}

static void on_steps(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        touch_stop(ui, STOP(ST_STEP, g->tag));
}

static void on_kinds(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        touch_stop(ui, STOP(ST_MIDI, g->tag));
}

static void on_stop(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        touch_stop(ui, g->tag);
}

static void on_choice(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        touch_stop(ui, STOP(dest_kind() == D_MOD ? ST_MOD : ST_SCENE, g->tag));
}

static void on_fns(struct ui_ctx *ui, const struct gesture *g)
{
    struct gesture at = *g;                         /* the list sits in the card: its rows from the card's top */
    at.y -= lv_obj_get_style_y(s.card, 0);
    int i = list_col_touch(&s.fns, &at, &s.fn_top, ui_function_count + 1);
    if (i >= 0)
        touch_stop(ui, STOP(ST_FN, i));
    else if (i == -2)
        ui->rev++;
}

/* a drag sideways: a value over DRAG_RANGE px (a curve: a step every 40 px) */
static void drag_value(struct ui_ctx *ui, const struct gesture *g, int field)
{
    struct rig_param p;
    struct control *l = link(ui);
    if (field == M_NUMBER || field == M_CHANNEL || (link(ui)->action == CA_MIDI && field <= M_ON)) {
        int max = field == M_CHANNEL ? 15 : 127;
        if (g->first)
            s.drag_int = midi_field(ui, field);
        set_midi(ui, field, s.drag_int + g->dx * (max + 1) / DRAG_RANGE);
        return;
    }
    if (control_param_index(ui->rig, l, &p) < 0)
        return;
    if (g->first)
        s.drag_from = field == M_ON ? l->on : l->off;
    set_value(ui, field == M_ON, s.drag_from + (float)g->dx * (p.def.max - p.def.min) / DRAG_RANGE);
}

static void drag_curve(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->first)
        s.drag_int = link(ui)->curve;
    set_curve(ui, s.drag_int + g->dx / 40);
}

static void drag_exact(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->first)
        s.drag_int = link(ui)->curve;
    set_exact_value(ui, s.drag_int + g->dx * 128 / DRAG_RANGE);
}

/* the CC's value beside "Only at one value": tap = turn it with MENU, drag */
static void on_value(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        touch_stop(ui, STOP(ST_VALUE, 0));
    else if (g->kind == GESTURE_DRAG && !g->vertical)
        drag_exact(ui, g);
}

/* the dock: a parameter's values (drag) and curve (tap / drag), MIDI out's number and channel (drag) */
static void on_dock(struct ui_ctx *ui, const struct gesture *g)
{
    int kind = dock_kind(ui), i = g->tag;
    if (!kind)
        return;
    if (exact(ui) && (i == 2 || (kind == 1 && i == 0))) {       /* the CC's value; the empty cell */
        if (i == 2 && g->kind == GESTURE_DRAG && !g->vertical)
            drag_exact(ui, g);
        return;
    }
    if (kind == 1 && i == 2 && sweeps(ui)) {
        if (g->kind == GESTURE_TAP)
            set_curve(ui, link(ui)->curve + 1);
        else if (g->kind == GESTURE_DRAG && !g->vertical)
            drag_curve(ui, g);
        return;
    }
    if (g->kind != GESTURE_DRAG || g->vertical || i == 2)
        return;
    drag_value(ui, g, kind == 1 ? (i ? M_ON : M_OFF) : (i ? M_CHANNEL : M_NUMBER));
}

/* MIDI out's cells: the values (drag), Sent or the curve (tap = the next) */
static void on_cell(struct ui_ctx *ui, const struct gesture *g)
{
    int i = g->tag;
    if (i == 2) {
        if (g->kind == GESTURE_TAP)
            touch_stop(ui, STOP(ST_CELL, 2));
        else if (g->kind == GESTURE_DRAG && !g->vertical && sweeps(ui))
            drag_curve(ui, g);
        return;
    }
    if (g->kind == GESTURE_TAP) {
        int at = stop_index(STOP(ST_CELL, i));
        if (at >= 0) {
            s.cur = at;
            ui->rev++;
        }
    } else if (g->kind == GESTURE_DRAG && !g->vertical) {
        drag_value(ui, g, i ? M_ON : M_OFF);
    }
}

/* MENU press or a tap on a stop */
static void activate(struct ui_ctx *ui, int st)
{
    int i = ST_I(st), slot = dest_kind() == D_BLOCK ? s.dests[s.cur_dest].slot : -1;
    switch (ST_T(st)) {
    case ST_ACT: {
        int acts[4], n = block_acts(ui, slot, acts);
        if (i >= n)
            return;
        if (acts[i] == A_PARAM)
            pars_open(ui);
        else if (acts[i] == A_TOGGLE)
            take(ui, CA_BLOCK, slot, link(ui)->action == CA_BLOCK && link(ui)->slot == slot ? link(ui)->arg : 0);
        else
            take(ui, CA_BLOCK, slot, acts[i] == A_MOVE);
        break;
    }
    case ST_KNOB:    pars_open(ui); break;
    case ST_FLIP:    flip_toggle(ui); break;
    case ST_MOMENT:  flip_moment(ui); break;
    case ST_REVERSE: flip_reverse(ui); break;
    case ST_EXACT:   flip_exact(ui); break;
    case ST_VALUE:   s.editing = s.editing == ED_EXACT ? -1 : ED_EXACT; break;
    case ST_SCENE:   take(ui, CA_SCENE, -1, i); break;
    case ST_STEP:    take(ui, CA_SCENE, -1, i ? SCENE_PREV : SCENE_NEXT); break;
    case ST_FN:
        if (i >= ui_function_count)
            remove_here(ui);
        else
            take(ui, CA_FN, -1, ui_functions[i]);
        return;
    case ST_MOD:     take(ui, CA_MOD, -1, i); break;
    case ST_MIDI:    take_midi(ui, i); break;
    case ST_CELL:
        if (i == 2)
            sweeps(ui) ? set_curve(ui, link(ui)->curve + 1) : flip_moment(ui);
        else
            s.editing = s.editing == i ? -1 : i;
        break;
    }
    build_stops(ui);
}

/* ---------------------------------------------------------------- the screen */

static void row_create(struct row *r, lv_obj_t *parent, int tag, int knob)
{
    r->box = theme_box(parent, IN_X, 0, IN_W, ROW_H, knob ? C_BG : C_SURFACE);
    lv_obj_set_style_radius(r->box, R_TILE, 0);
    lv_obj_set_style_border_width(r->box, RING, 0);
    gesture_bind(r->box, on_stop, tag);
    r->title = theme_label(r->box, knob ? &font_label_14 : &font_body_16, knob ? C_SECOND : C_PRIMARY, 0);
    r->sub = theme_label(r->box, &font_label_14, C_SECOND, 0);
    r->value = r->chev = r->track = r->knob = 0;
    if (knob) {
        r->value = theme_label(r->box, &font_body_16, C_PRIMARY, 0);
        lv_label_set_long_mode(r->value, LV_LABEL_LONG_DOT);
        r->chev = theme_icon(r->box, &icon_next_12, C_SECOND);
        show(r->sub, 0);
        return;
    }
    lv_label_set_long_mode(r->title, LV_LABEL_LONG_DOT);
    r->track = theme_box(r->box, 0, 0, SWITCH_W, SWITCH_H, C_OFF_TRACK);
    lv_obj_set_style_radius(r->track, R_ROUND, 0);
    lv_obj_clear_flag(r->track, LV_OBJ_FLAG_CLICKABLE);
    r->knob = theme_box(r->track, 2, (SWITCH_H - KNOB_D) / 2, KNOB_D, KNOB_D, C_PRIMARY);
    lv_obj_set_style_radius(r->knob, R_ROUND, 0);
}

/* a switch row at y, w wide: its name, its sentence when the row is tall and it fits whole, the switch */
static void row_switch(struct row *r, int x, int y, int w, int h, const char *title, const char *sub, int on,
                       int cursor)
{
    show(r->box, 1);
    pos(r->box, x, y);
    size(r->box, w, h);
    ring(r->box, C_SURFACE, cursor);
    int tw = w - 2 * ROW_PAD - SWITCH_W - 8;
    int with_sub = sub && h >= ROW_H && text_w(sub, &font_label_14) <= tw;
    theme_set_text(r->title, title);
    size(r->title, tw, LH_14);
    int top = (h - 2 * RING - LH_14 - 1 - LH_12) / 2;   /* the name and its sentence, centred together */
    pos(r->title, ROW_PAD - RING, with_sub ? top : (h - 2 * RING - LH_14) / 2);
    show(r->sub, with_sub);
    if (with_sub) {
        theme_set_text(r->sub, sub);
        pos(r->sub, ROW_PAD - RING, top + LH_14 + 1);
    }
    pos(r->track, w - 2 * RING - ROW_PAD + 4 - SWITCH_W, (h - 2 * RING - SWITCH_H) / 2);
    theme_set_bg(r->track, on ? C_ACCENT : C_OFF_TRACK);
    pos(r->knob, on ? SWITCH_W - 2 - KNOB_D : 2, (SWITCH_H - KNOB_D) / 2);
}

/* the Knob row: its name, the parameter, › (the CC's value: no ›) */
static void row_knob(struct row *r, int x, int y, int w, int h, const char *label, const char *value, int quiet,
                     int cursor)
{
    show(r->box, 1);
    pos(r->box, x, y);
    size(r->box, w, h);
    ring(r->box, C_BG, cursor);
    int lw = text_w(label, &font_label_14), in_h = h - 2 * RING;
    theme_set_text(r->title, label);
    pos(r->title, ROW_PAD, (in_h - LH_12) / 2);
    int vx = ROW_PAD + lw + 8, vw = w - 2 * RING - vx - 12 - 12;
    theme_set_text(r->value, value);
    theme_set_color(r->value, quiet ? C_QUIET : C_PRIMARY);
    size(r->value, vw < 10 ? 10 : vw, LH_14);
    pos(r->value, vx, (in_h - LH_14) / 2);
    pos(r->chev, w - 2 * RING - 8 - 12, (in_h - 12) / 2);
}

static void choice_create(struct choice *c, lv_obj_t *parent, int i)
{
    c->box = theme_box(parent, IN_X + i * (CHOICE_W + CHOICE_GAP), HEAD_Y, CHOICE_W, CHOICE_H, C_BG);
    lv_obj_set_style_radius(c->box, R_TILE, 0);
    lv_obj_set_style_border_width(c->box, RING, 0);
    gesture_bind(c->box, on_choice, i);
    c->top = theme_label(c->box, &font_body_16, C_SECOND, 0);
    lv_obj_set_pos(c->top, 10 - RING, 8 - RING);
    c->name = theme_label(c->box, &font_body_16, C_PRIMARY, 0);
    lv_obj_set_size(c->name, CHOICE_W - 2 * 10, LH_14);
    lv_label_set_long_mode(c->name, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(c->name, 10 - RING, CHOICE_H - 8 - LH_14 - RING);
}

static void cell_create(struct cell *c, lv_obj_t *root, int i)
{
    c->box = theme_box(root, CARD_X + i * (CELL_W + UI_GAP), CELL_Y, CELL_W, CELL_H, C_SUNK);
    lv_obj_set_style_radius(c->box, R_CARD, 0);
    lv_obj_set_style_border_width(c->box, RING, 0);
    gesture_bind(c->box, on_cell, i);
    c->label = theme_label(c->box, &font_label_14, C_SECOND, 0);
    lv_obj_set_pos(c->label, 10 - RING, 3);
    theme_one_line(c->label, CELL_W - 2 * 10);
    c->value = theme_label(c->box, &font_body_16, C_PRIMARY, 0);
    lv_obj_set_pos(c->value, 10 - RING, 3 + LH_12);
    theme_one_line(c->value, CELL_W - 2 * 10);
}

static void sheet_create_once(void)
{
    if (s.sh.dim)
        return;                                     /* on the top layer: made once (a new language keeps it) */
    sheet_create(&s.sh, on_sheet, T_OUTSIDE);
    list_col_create(&s.pars, s.sh.box, SHEET_PAD, SHEET_BODY_Y, UI_W - 2 * SHEET_PAD, PAR_ROW_H, PAR_VIS, on_pars);
    theme_set_bg(s.pars.card, C_RAISED);
}

static void create(struct ui_ctx *ui, lv_obj_t *root)
{
    (void)ui;
    for (int i = 0; i < PRESET_SLOTS; i++) {
        tile_named_create(&s.tiles[i], root);
        tile_named_place(&s.tiles[i], 0, TILE_Y, 30, TILE_H);
        gesture_bind(s.tiles[i].t.box, on_tile, i);
        s.dots[i] = theme_box(s.tiles[i].t.box, 0, 4, DOT, DOT, C_ACCENT);
        lv_obj_set_style_radius(s.dots[i], R_ROUND, 0);
        lv_obj_clear_flag(s.dots[i], LV_OBJ_FLAG_CLICKABLE);
    }
    s.card = theme_box(root, CARD_X, BLOCK_Y, CARD_W, 100, C_SURFACE);
    lv_obj_set_style_radius(s.card, R_CARD, 0);
    s.name = theme_label(s.card, &font_body_16, C_PRIMARY, 0);
    lv_obj_set_height(s.name, LH_14);
    lv_label_set_long_mode(s.name, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s.name, IN_X, HEAD_Y);
    s.place = theme_label(s.card, &font_label_14, C_SECOND, 0);
    segs_create(&s.acts, s.card, ACTS_Y, SEG_H, &font_body_16, on_acts);
    segs_ground(&s.acts, C_BG);
    segs_create(&s.steps, s.card, STEP_Y, SEG_H, &font_body_16, on_steps);
    segs_ground(&s.steps, C_BG);
    segs_create(&s.kinds, s.card, HEAD_Y, SEG_H, &font_body_16, on_kinds);
    segs_ground(&s.kinds, C_BG);
    s.sep = theme_box(s.card, IN_X, SEP_Y, IN_W, 1, C_RAISED);
    s.sep2 = theme_box(s.card, IN_X, SEP_Y, IN_W, 1, C_RAISED);
    for (int i = 0; i < 4; i++)
        choice_create(&s.choices[i], s.card, i);
    list_col_create(&s.fns, s.card, 0, 0, CARD_W, FN_ROW_H, LIST_COL_MAX, on_fns);
    int all_fit = 1;
    for (int i = 0; i < ui_function_count; i++)
        all_fit &= list_col_fits(fs_fn_name(ui_functions[i]), CARD_W - LIST_COL_PAD - LIST_COL_END - 2 * IN_X);
    all_fit &= list_col_fits(T(MSG_TARGET_REMOVE_ROW), CARD_W - LIST_COL_PAD - LIST_COL_END - 2 * IN_X);
    s.fn_font = list_col_font(all_fit);
    row_create(&s.knob, s.card, STOP(ST_KNOB, 0), 1);
    row_create(&s.flip, s.card, STOP(ST_FLIP, 0), 0);
    row_create(&s.moment, s.card, STOP(ST_MOMENT, 0), 0);
    row_create(&s.reverse, s.card, STOP(ST_REVERSE, 0), 0);
    row_create(&s.exact, s.card, STOP(ST_EXACT, 0), 0);
    row_create(&s.value, s.card, 0, 1);
    show_now(s.value.chev, 0);
    gesture_bind(s.value.box, on_value, 0);
    s.text = theme_label(s.card, &font_label_14, C_SECOND, 0);
    lv_obj_set_width(s.text, IN_W);
    lv_label_set_long_mode(s.text, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(s.text, 2, 0);
    lv_obj_set_pos(s.text, IN_X, HEAD_Y + SEG_H + 10);
    for (int i = 0; i < 3; i++)
        cell_create(&s.cells[i], root, i);
    dock_create(&s.dock, root);
    for (int i = 0; i < DOCK_CELLS; i++)
        gesture_bind(s.dock.cell[i].box, on_dock, i);
    s.nparts = 0;
    lv_obj_t *const parts[] = { s.name, s.place, s.acts.box, s.steps.box, s.kinds.box, s.sep, s.sep2,
                                s.choices[0].box, s.choices[1].box, s.choices[2].box, s.choices[3].box, s.fns.card,
                                s.knob.box, s.flip.box, s.moment.box, s.reverse.box, s.exact.box, s.value.box, s.text };
    for (unsigned i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        part(parts[i]);
        show_now(parts[i], 0);
    }
    sheet_create_once();
}

static void enter(struct ui_ctx *ui)
{
    s.chosen = 0;
    s.editing = -1;
    s.fn_top = 0;
    sheet_close_now();
    build_dests(ui);
    int a = applied_dest(ui);
    s.cur_dest = a >= 0 ? a : 0;                    /* a new link starts at the first destination */
    s.cur = 0;
    build_stops(ui);
    s.cur = lit_stop(ui);
    if (dest_kind() == D_FN && s.cur < s.nstops && ST_T(s.stops[s.cur]) == ST_FN)
        s.fn_top = ST_I(s.stops[s.cur]) - 1;
}

/* leaving by any way: a new link without a choice goes */
static void leave(struct ui_ctx *ui)
{
    int dropped = ui->target_new && !s.chosen && valid(ui);
    sheet_close_now();
    s.editing = -1;
    if (dropped) {
        preset_control_remove(ui_ctl_table(ui), ui->target_link);
        ui_changed();
    }
    ui->target_new = 0;
    ui_ctl_peek_end(ui, dropped);           /* a group copied only to come here, nothing changed: as it was */
}

/* the link went (another preset loaded): back */
static void tick(struct ui_ctx *ui)
{
    if (!valid(ui)) {
        ui->target_new = 0;
        ui_back();
    }
}

/* ---------------------------------------------------------------- drawing */

/* the bar: the link's key and kind of press; under it the mode (dropped whole when it does not fit) and a hint;
   the destinations at the right */
static void refresh_bar(struct ui_ctx *ui)
{
    static const uint16_t kind_names[D_KINDS] = { MSG_TARGET_DEST_BLOCKS, MSG_TARGET_DEST_SCENES,
                                                  MSG_TARGET_DEST_FUNCTIONS, MSG_MODS_OVERVIEW, 0 };
    static const char *texts[D_KINDS] SDRAM_BSS;
    const struct control *l = link(ui);
    char title[64], note[128], mode[48] = "";
    int key = l->key;
    if (CK_IS_PEDAL(key)) {
        char pedal_name[40];
        lv_snprintf(pedal_name, sizeof pedal_name, T(MSG_CTLKEY_EXP), key == CK_EXP2 ? 2 : 1);
        if (key == CK_EXP2)
            lv_snprintf(title, sizeof title, "%s", pedal_name);
        else
            lv_snprintf(title, sizeof title, "%s \xC2\xB7 %s", pedal_name,
                        T(key == CK_EXP1A ? MSG_CTLKEY_SIDE_A : MSG_CTLKEY_SIDE_B));
    } else if (key == CK_TOE) {
        lv_snprintf(title, sizeof title, "%s", T(MSG_CTLMAP_TOE));
    } else if (CK_IS_MIDI(key)) {
        lv_snprintf(title, sizeof title, "MIDI CC %d", key - CK_MIDI);
    } else if (CK_IS_MOD(key)) {
        lv_snprintf(title, sizeof title, T(MSG_MODS_MODULATOR), key - CK_MOD1 + 1);
    } else if (l->flags & CF_ALT) {
        lv_snprintf(title, sizeof title, T(MSG_CTLKEY_SH_SECOND), ui_key_name(key));
    } else {
        lv_snprintf(title, sizeof title, T(l->when == CW_HOLD ? MSG_TARGET_HOLD_TITLE : MSG_TARGET_PRESS_TITLE),
                    ui_key_name(key));
    }
    if (!CK_IS_MOD(key))
        lv_snprintf(mode, sizeof mode, "%s", T(key >= CK_TOE || l->modes == CM_ALL ? MSG_CTLKEY_IN_EVERY :
                                               l->modes & CM_STOMP ? MSG_CTLKEY_IN_STOMP :
                                               l->modes & CM_SCENE ? MSG_CTLKEY_IN_SCENES : MSG_CTLKEY_IN_PRESET));
    /* the destinations: one segment per kind there is */
    int n = 0, shown = 0, last = -1;
    for (int d = 0; d < s.ndests; d++) {
        int k = s.dests[d].kind;
        if (k != last)
            texts[n++] = kind_names[k] ? T(kind_names[k]) : "MIDI";
        last = k;
        if (d == s.cur_dest)
            shown = n - 1;
    }
    int segw = 0;
    if (n > 1) {
        segw = 4;
        for (int i = 0; i < n; i++)
            segw += text_w(texts[i], &font_label_14) + 2 * 11;   /* top_bar_segments' padding */
    }
    int room = UI_W - UI_GUTTER - segw - UI_GAP - (UI_GUTTER + 32 + 10);
    const char *hint = T(unset(ui) || applied_dest(ui) < 0 ? MSG_TARGET_HINT_TAP : MSG_TARGET_HINT_HOLD);
    const char *every = ui->ctl_global ? T(MSG_FSKEYS_EVERY) : "";
    const char *sep = " \xC2\xB7 ", *lead = "";
    /* a footswitch's title too long beside the destinations ("Pressionar Tecla do preset"): the key's name alone,
       the kind of press first in the note */
    int composed = key < CK_TOE || CK_IS_EXT(key);
    if (composed && text_w(title, &font_body_16) > room) {
        lead = T(l->flags & CF_ALT ? MSG_CTLKEY_SECOND_FN : l->when == CW_HOLD ? MSG_CTLKEY_HOLD : MSG_CTLKEY_PRESS);
        lv_snprintf(title, sizeof title, "%s", ui_key_name(key));
    }
    /* the parts that fit whole, dropped in this order: the mode, the hint, both, "Every preset" too, all */
    static const uint8_t drops[6] = { 0, 4, 8, 12, 14, 15 };            /* bits: 1 lead, 2 every, 4 mode, 8 hint */
    for (int d = 0; d < 6; d++) {
        const char *parts[4] = { lead, every, mode, hint };
        note[0] = 0;
        for (int i = 0; i < 4; i++)
            if (parts[i][0] && !(drops[d] >> i & 1))
                lv_snprintf(note + strlen(note), sizeof note - strlen(note), "%s%s", note[0] ? sep : "", parts[i]);
        if (text_w(note, &font_label_14) <= room)
            break;
    }
    top_bar_sub_note(title, note);
    if (n > 1)
        top_bar_segments(texts, n, shown, on_dest_seg);
}

/* the chain's blocks as tiles: on / off as on the strip, the one looked at ringed in its colour, the cursor's
   ring white is on the card; an amber dot on the one the link acts on */
static void refresh_tiles(struct ui_ctx *ui)
{
    const struct preset *p = &ui->rig->preset;
    int nb = block_count(), on = dest_kind() == D_BLOCK, a = applied_dest(ui);
    int w = nb ? (CARD_W - (nb - 1) * TILE_GAP) / nb : 0;
    for (int i = 0; i < PRESET_SLOTS; i++) {
        struct tile_named *t = &s.tiles[i];
        show(t->t.box, on && i < nb);
        if (!on || i >= nb)
            continue;
        int sl = s.dests[i].slot, menu = p->slot[sl].menu;
        tile_named_place(t, CARD_X + i * (w + TILE_GAP), TILE_Y, w, TILE_H);
        tile_named_set(t, ui_slot_tag(ui, sl), "", menu, p->slot[sl].on, i == s.cur_dest ? theme_menu_color(menu) : 0);
        show(s.dots[i], i == a);
        pos(s.dots[i], w - DOT - 5, 4);
    }
}

/* the card's name line: the block's name and its place in the chain, the place dropped whole when both do not fit */
static void refresh_head(struct ui_ctx *ui, int slot)
{
    const struct preset *p = &ui->rig->preset;
    char name[32], place[48] = "";
    ui_slot_name(ui, slot, name, sizeof name);
    for (int at = 0; at < p->count; at++) {
        if (p->order[at] != slot)
            continue;
        ui_place_text(ui, ui->topo.node[at].cell, place, sizeof place);
        if (!place[0]) {                            /* a plain chain: "4th in the chain" */
            int n = at + 1, last = n % 10, teen = n % 100 >= 11 && n % 100 <= 13;
            uint16_t suffix = teen || last > 3 || !last ? MSG_TARGET_ORD_N : last == 1 ? MSG_TARGET_ORD_1 :
                              last == 2 ? MSG_TARGET_ORD_2 : MSG_TARGET_ORD_3;
            lv_snprintf(place, sizeof place, T(MSG_TARGET_PLACE), n, T(suffix));
        }
    }
    int nw = text_w(name, &font_body_16), pw = text_w(place, &font_label_14);
    int both = place[0] && nw + 8 + pw <= IN_W;
    show(s.name, 1);
    theme_set_text(s.name, name);
    size(s.name, both ? nw + 1 : IN_W, LH_14);
    show(s.place, both);
    if (both) {
        theme_set_text(s.place, place);
        pos(s.place, IN_X + nw + 8, HEAD_Y + 3);
    }
}

static const char *act_name(int act)
{
    return T(act == A_TOGGLE ? MSG_TARGET_ACT_TOGGLE : act == A_MOVE ? MSG_TARGET_ACT_MOVE :
             act == A_GROUP ? MSG_TARGET_ACT_GROUP : MSG_TARGET_ACT_PARAM);
}

/* the moment row's words: holding something, or acting once on the way down */
static void moment_words(struct ui_ctx *ui, const char **title, const char **sub)
{
    int holds = control_holds(link(ui));
    *title = T(holds ? MSG_TARGET_MOMENT : MSG_TARGET_NOW);
    *sub = T(holds ? MSG_TARGET_MOMENT_SUB : MSG_TARGET_NOW_SUB);
}

static void card_at(int y, int h)
{
    pos(s.card, CARD_X, y);
    size(s.card, CARD_W, h);
}

/* the card's parts hidden unless shown before show_parts */
static void hide_card_parts(void)
{
    s.deferring = 1;
    memset(s.want, 0, sizeof s.want);
}

static void show_parts(void)
{
    s.deferring = 0;
    for (int i = 0; i < s.nparts; i++)
        show_now(s.parts[i], s.want[i]);
}

/* "Only at one value" at x, y in the card, w wide: with no dock to set it on, the CC's value beside it */
static void refresh_exact(struct ui_ctx *ui, int x, int y, int w, int h, int dock)
{
    int on = exact(ui), half = on && !dock ? (w - UI_GAP) / 2 : w;
    row_switch(&s.exact, x, y, half, h, T(MSG_TARGET_EXACT), on ? 0 : T(MSG_TARGET_EXACT_SUB), on,
               cursor_on(STOP(ST_EXACT, 0)));
    if (half == w)
        return;
    char value[8];
    lv_snprintf(value, sizeof value, "= %d", link(ui)->curve);
    row_knob(&s.value, x + half + UI_GAP, y, w - half - UI_GAP, h, T(MSG_TARGET_EXACT_VALUE), value, 0,
             cursor_on(STOP(ST_VALUE, 0)));
    int edit = s.editing == ED_EXACT;
    theme_set_bg(s.value.box, edit ? C_ACCENT_BG : C_BG);
    theme_set_color(s.value.value, edit ? C_ACCENT : C_PRIMARY);
}

/* a MIDI CC's on / off of a block: Toggle and Reversed, then Only at one value, then what the CC's values do */
static void refresh_block_cc(struct ui_ctx *ui, int y)
{
    const struct control *l = link(ui);
    int rev = reverse_ok(ui), one = exact(ui), w = rev ? (IN_W - UI_GAP) / 2 : IN_W;
    row_switch(&s.flip, IN_X, y, w, HALF_H, T(MSG_TARGET_ACT_FLIP), 0, l->arg == CB_TOGGLE, cursor_on(STOP(ST_FLIP, 0)));
    if (rev)
        row_switch(&s.reverse, IN_X + w + UI_GAP, y, IN_W - w - UI_GAP, HALF_H, T(MSG_TARGET_REVERSE), 0, l->arg != 0,
                   cursor_on(STOP(ST_REVERSE, 0)));
    y += HALF_H + UI_GAP;
    refresh_exact(ui, IN_X, y, IN_W, HALF_H, 0);
    y += HALF_H + UI_GAP;
    show(s.text, 1);
    pos(s.text, IN_X, y);
    theme_set_text(s.text, T(l->arg == CB_TOGGLE ? (one ? MSG_TARGET_FLIP_AT : MSG_TARGET_FLIP_CC) :
                             l->arg ? (one ? MSG_TARGET_OFF_AT : MSG_TARGET_REVERSE_CC) :
                             one ? MSG_TARGET_ON_AT : MSG_TARGET_ON_CC));
}

static void refresh_block(struct ui_ctx *ui, int dock)
{
    int slot = s.dests[s.cur_dest].slot, acts[4], n = block_acts(ui, slot, acts), mod = modulator(ui), on = here(ui);
    const struct control *l = link(ui);
    struct rig_param p;
    card_at(BLOCK_Y, (dock ? ABOVE_DOCK : BOTTOM) - BLOCK_Y);
    refresh_head(ui, slot);
    int y = ACTS_Y;
    if (!mod) {
        const char *texts[4];
        unsigned lit = 0;
        for (int i = 0; i < n; i++) {
            texts[i] = act_name(acts[i]);
            lit |= (unsigned)act_lit(ui, acts[i]) << i;
        }
        show(s.acts.box, n > 0);
        segs_fill(&s.acts, texts, n, lit, 0, IN_X, IN_W);
        segs_cursor(&s.acts, s.cur < s.nstops && ST_T(s.stops[s.cur]) == ST_ACT && !sheet_shown(&s.sh) ?
                             ST_I(s.stops[s.cur]) : -1);
        y = SEP_Y;
    }
    int knob = (on && l->action == CA_PARAM) || (mod && n), moment = on && moment_ok(ui), rev = reverse_ok(ui);
    int flip = flip_ok(ui);
    show(s.sep, !mod && (knob || moment || flip));
    if (!mod)
        y += 4;
    const char *title, *sub;
    moment_words(ui, &title, &sub);
    if (knob) {                                     /* beside it (half) the moment row without its sentence */
        int one = on && exact_ok(ui), w = moment || one ? (IN_W - UI_GAP) / 2 : IN_W;
        int k = param_here(ui, &p);
        row_knob(&s.knob, IN_X, y, w, HALF_H, T(MSG_TARGET_KNOB), k >= 0 ? p.def.name : "\xE2\x80\x93", k < 0,
                 cursor_on(STOP(ST_KNOB, 0)));
        if (moment)
            row_switch(&s.moment, IN_X + w + UI_GAP, y, IN_W - w - UI_GAP, HALF_H, title, 0, l->when == CW_MOMENT,
                       cursor_on(STOP(ST_MOMENT, 0)));
        else
            show(s.moment.box, 0);
        if (one)
            refresh_exact(ui, IN_X + w + UI_GAP, y, IN_W - w - UI_GAP, HALF_H, 1);
        show(s.reverse.box, 0);
        show(s.sep2, 0);
        return;
    }
    show(s.knob.box, 0);
    if (flip && exact_ok(ui)) {
        refresh_block_cc(ui, y);
        return;
    }
    /* Toggle; under it Only while held and Reversed side by side, without their sentences (either alone: whole) */
    if (flip) {
        row_switch(&s.flip, IN_X, y, IN_W, ROW_H, T(MSG_TARGET_ACT_FLIP),
                   T(MSG_TARGET_FLIP_SUB), l->arg == CB_TOGGLE, cursor_on(STOP(ST_FLIP, 0)));
        y += ROW_H + 4;
    }
    show(s.sep2, flip && (moment || rev));
    if (flip && (moment || rev)) {
        pos(s.sep2, IN_X, y);
        y += 4;
    }
    int both = moment && rev, w = both ? (IN_W - UI_GAP) / 2 : IN_W, h = both ? HALF_H : ROW_H;
    if (moment)
        row_switch(&s.moment, IN_X, y, w, h, title, sub, l->when == CW_MOMENT, cursor_on(STOP(ST_MOMENT, 0)));
    else
        show(s.moment.box, 0);
    if (rev)
        row_switch(&s.reverse, both ? IN_X + w + UI_GAP : IN_X, y, both ? IN_W - w - UI_GAP : IN_W, h, T(MSG_TARGET_REVERSE),
                   T(MSG_TARGET_REVERSE_SUB), l->arg != 0, cursor_on(STOP(ST_REVERSE, 0)));
    else
        show(s.reverse.box, 0);
}

/* a row under the choice: Only while held, or a MIDI CC's Only at one value */
static int under_row(struct ui_ctx *ui)
{
    return here(ui) && (moment_ok(ui) || exact_ok(ui));
}

/* that row under a scene's, a function's or a modulator's choice, at y in the card */
static void refresh_moment_at(struct ui_ctx *ui, int y)
{
    int on = under_row(ui);
    show(s.sep, on);
    if (on && exact_ok(ui)) {
        pos(s.sep, IN_X, y);
        refresh_exact(ui, IN_X, y + 4, IN_W, ROW_H, 0);
        return;
    }
    if (!on) {
        show(s.moment.box, 0);
        return;
    }
    const char *title, *sub;
    moment_words(ui, &title, &sub);
    pos(s.sep, IN_X, y);
    row_switch(&s.moment, IN_X, y + 4, IN_W, ROW_H, title, sub, link(ui)->when == CW_MOMENT,
               cursor_on(STOP(ST_MOMENT, 0)));
}

static void refresh_choices(struct ui_ctx *ui, int kind)
{
    static const uint16_t types[MOD_TYPES] = { MSG_MOD_SHORT_OFF, MSG_MOD_SHORT_LFO, MSG_MOD_SHORT_ENV,
                                               MSG_MOD_SHORT_SEQ, MSG_MOD_SHORT_ADSR };
    struct rig *r = ui->rig;
    card_at(TOP_Y, BOTTOM - TOP_Y);
    for (int i = 0; i < 4; i++) {
        struct choice *c = &s.choices[i];
        int st = STOP(kind == D_MOD ? ST_MOD : ST_SCENE, i), lit = stop_lit(ui, st);
        char top[16], name[32];
        if (kind == D_MOD) {
            lv_snprintf(top, sizeof top, "MOD %d", i + 1);
            lv_snprintf(name, sizeof name, "%s", T(types[r->preset.mods.m[i].type % MOD_TYPES]));
        } else {
            lv_snprintf(top, sizeof top, "%d", i + 1);
            if (r->preset.scenes.name[i][0])            /* as the footswitch cards name it */
                lv_snprintf(name, sizeof name, "%s", r->preset.scenes.name[i]);
            else
                lv_snprintf(name, sizeof name, T(MSG_FSKEYS_SCENE), i + 1);
        }
        show(c->box, 1);
        ring(c->box, lit ? C_ACCENT_BG : C_BG, cursor_on(st));
        theme_set_text(c->top, top);
        theme_set_color(c->top, lit ? C_ACCENT : C_SECOND);
        theme_set_text(c->name, name);
        theme_set_color(c->name, lit ? C_ACCENT : C_PRIMARY);
    }
    int y = HEAD_Y + CHOICE_H + 8;
    if (kind == D_SCENE) {
        const char *texts[2] = { T(MSG_FSKEYS_SCENE_NEXT), T(MSG_FSKEYS_SCENE_PREV) };
        unsigned lit = (unsigned)stop_lit(ui, STOP(ST_STEP, 0)) | (unsigned)stop_lit(ui, STOP(ST_STEP, 1)) << 1;
        show(s.steps.box, 1);
        segs_fill(&s.steps, texts, 2, lit, 0, IN_X, IN_W);
        int c = s.cur < s.nstops && ST_T(s.stops[s.cur]) == ST_STEP && !sheet_shown(&s.sh) ? ST_I(s.stops[s.cur]) : -1;
        segs_cursor(&s.steps, c);
        y = STEP_Y + SEG_H + 8;
    }
    refresh_moment_at(ui, y);
}

static void refresh_fns(struct ui_ctx *ui)
{
    int on = under_row(ui), total = ui_function_count + 1;
    int vis = on ? 5 : 6;
    card_at(TOP_Y, BOTTOM - TOP_Y);
    show(s.fns.card, 1);
    list_col_rows(&s.fns, vis);
    list_col_clamp(&s.fn_top, vis, total);
    int w = lv_obj_get_style_width(s.fns.rows[0].box, 0) - 2 * (IN_X - LIST_COL_PAD);
    for (int r = 0; r < vis; r++) {
        int i = s.fn_top + r, st = STOP(ST_FN, i), lit = stop_lit(ui, st), rem = i == ui_function_count;
        show(s.fns.rows[r].box, i < total);
        if (i >= total)
            continue;
        list_col_paint(&s.fns, r, lit ? C_ACCENT_BG : 0, cursor_on(st));
        list_col_name(&s.fns, r, s.fn_font, IN_X - LIST_COL_PAD - LIST_COL_RING, w,
                      rem ? T(MSG_TARGET_REMOVE_ROW) : fs_fn_name(ui_functions[i]));
        theme_set_color(s.fns.rows[r].name, lit ? C_ACCENT : rem ? C_SECOND : C_PRIMARY);
    }
    list_col_thumb(&s.fns, s.fn_top, total);
    refresh_moment_at(ui, 2 * LIST_COL_PAD + vis * FN_ROW_H);
}

/* the MIDI card: control or program change, what it does; the values as cells */
static void refresh_midi(struct ui_ctx *ui, int dock)
{
    const struct control *l = link(ui);
    int on = here(ui), pc = midi_pc(ui), n = pedal(ui) ? 1 : 2;
    int cells = on && !(pc && sweeps(ui)), one = on && exact(ui);
    int card_h = (cells ? CELL_Y - UI_GAP : dock ? ABOVE_DOCK : BOTTOM) - TOP_Y;
    card_at(TOP_Y, card_h);
    const char *texts[2] = { T(MSG_TARGET_MIDI_CC), T(MSG_TARGET_MIDI_PC) };
    unsigned lit = (unsigned)stop_lit(ui, STOP(ST_MIDI, 0)) | (unsigned)stop_lit(ui, STOP(ST_MIDI, 1)) << 1;
    show(s.kinds.box, 1);
    segs_fill(&s.kinds, texts, n, lit, 0, IN_X, IN_W);
    segs_cursor(&s.kinds, s.cur < s.nstops && ST_T(s.stops[s.cur]) == ST_MIDI ? ST_I(s.stops[s.cur]) : -1);
    char text[256];
    uint16_t how = !on ? 0 : one ? MSG_TARGET_MIDI_AT :
                   pc ? (CK_IS_MIDI(l->key) ? MSG_TARGET_MIDI_PC_CC : MSG_TARGET_MIDI_PC_HOW) :
                   pedal(ui) ? MSG_TARGET_MIDI_PEDAL : CK_IS_MIDI(l->key) ? MSG_TARGET_MIDI_FOLLOW :
                   l->when == CW_MOMENT ? MSG_TARGET_MIDI_HELD : MSG_TARGET_MIDI_FLIPS;
    if (on && exact_ok(ui)) {                       /* the row below takes the room of where it goes */
        lv_snprintf(text, sizeof text, "%s", T(how));
        refresh_exact(ui, IN_X, card_h - HALF_H - ROW_PAD, IN_W, HALF_H, 1);
    } else {
        lv_snprintf(text, sizeof text, "%s%s%s", T(MSG_TARGET_MIDI_WHERE), how ? " " : "", how ? T(how) : "");
    }
    show(s.text, 1);
    pos(s.text, IN_X, HEAD_Y + SEG_H + 10);
    theme_set_text(s.text, text);
    /* the cells: Value when off / on (a control change), Sent or the curve */
    static const uint16_t curves[CC_COUNT] = { MSG_TARGET_CURVE_LINEAR, MSG_TARGET_CURVE_SLOW, MSG_TARGET_CURVE_FAST };
    for (int i = 0; i < 3; i++) {
        struct cell *c = &s.cells[i];
        /* a CC key's program change: no cell; a link for one value of its CC: what it sends */
        int shown = on && (one ? i == 1 && !pc : i == 2 ? !(pc && sweeps(ui)) : !pc);
        show(c->box, shown);
        if (!shown)
            continue;
        char value[24];
        const char *label;
        int st = STOP(ST_CELL, i), edit = s.editing == i;
        if (i < 2) {
            label = T(one ? MSG_TARGET_SENDS : sweeps(ui) ? (pedal(ui) ? (i ? MSG_TARGET_TOE_S : MSG_TARGET_HEEL_S) :
                                    (i ? MSG_TARGET_AT_127_S : MSG_TARGET_AT_0_S)) :
                      (i ? MSG_TARGET_VALUE_ON : MSG_TARGET_VALUE_OFF));
            lv_snprintf(value, sizeof value, "%d", midi_field(ui, i ? M_ON : M_OFF));
        } else if (sweeps(ui)) {
            label = T(MSG_TARGET_CURVE_S);
            lv_snprintf(value, sizeof value, "%s", T(curves[l->curve % CC_COUNT]));
        } else {
            label = T(MSG_TARGET_SENT);
            lv_snprintf(value, sizeof value, "%s", T(l->when == CW_HOLD ? MSG_TARGET_SENT_HOLD :
                                                     l->when != CW_MOMENT ? MSG_TARGET_SENT_PRESS :
                                                     control_holds(l) ? MSG_TARGET_SENT_HELD : MSG_TARGET_NOW));
        }
        pos(c->box, CARD_X + (pc || one ? 0 : i) * (CELL_W + UI_GAP), CELL_Y);
        ring(c->box, edit ? C_ACCENT_BG : C_SUNK, cursor_on(st));
        theme_set_text(c->label, label);
        theme_set_text(c->value, value);
        theme_set_color(c->value, edit ? C_ACCENT : C_PRIMARY);
    }
}

/* what the dock shows: 1 a parameter's values, 2 MIDI out's number and channel, 0 nothing */
static int dock_kind(struct ui_ctx *ui)
{
    struct rig_param p;
    if (param_here(ui, &p) >= 0)
        return 1;
    return here(ui) && dest_kind() == D_MIDI ? 2 : 0;
}

/* a parameter's end labels: a pedal's, a modulator's (0 / 100 %), a MIDI CC's (its value 0 / 127), else the
   values when off / on */
static const char *end_label(struct ui_ctx *ui, int toe)
{
    if (pedal(ui))
        return T(toe ? MSG_TARGET_TOE_S : MSG_TARGET_HEEL_S);
    if (modulator(ui))
        return toe ? "MOD 100 %" : "MOD 0 %";
    if (sweeps(ui))
        return T(toe ? MSG_TARGET_AT_127_S : MSG_TARGET_AT_0_S);
    return T(toe ? MSG_TARGET_VALUE_ON : MSG_TARGET_VALUE_OFF);
}

/* the third cell: the CC's value a link waits for, empty for the others */
static void dock_exact(struct ui_ctx *ui)
{
    char v[8];
    int at = link(ui)->curve;
    if (!exact(ui)) {
        dock_empty(&s.dock, 2);
        return;
    }
    lv_snprintf(v, sizeof v, "= %d", at);
    dock_set(&s.dock, 2, T(MSG_TARGET_EXACT_VALUE), "", v, (float)at / 127.0f, C_ACCENT, 0);
}

static void refresh_dock(struct ui_ctx *ui, int kind)
{
    static const uint16_t curves[CC_COUNT] = { MSG_TARGET_CURVE_LINEAR, MSG_TARGET_CURVE_SLOW, MSG_TARGET_CURVE_FAST };
    for (int i = 0; i < DOCK_CELLS; i++)
        show(s.dock.cell[i].box, kind != 0);
    if (!kind)
        return;
    const struct control *l = link(ui);
    char a[16], b[16];
    if (kind == 2) {
        lv_snprintf(a, sizeof a, "%d", l->arg);
        lv_snprintf(b, sizeof b, "%d", (l->slot & 15) + 1);
        dock_set(&s.dock, 0, T(midi_pc(ui) ? MSG_TARGET_PROGRAM : MSG_CTLKEY_CONTROLLER), "", a, (float)l->arg / 127.0f,
                 C_ACCENT, 0);
        dock_set(&s.dock, 1, T(MSG_TARGET_CHANNEL_S), "", b, (float)(l->slot & 15) / 15.0f, C_ACCENT, 0);
        dock_exact(ui);
        return;
    }
    struct rig_param p;
    if (control_param_index(ui->rig, l, &p) < 0)
        return;
    const char *tag = ui_slot_tag(ui, l->slot);
    uint32_t col = theme_menu_color(ui->rig->preset.slot[l->slot].menu);
    float span = p.def.max > p.def.min ? p.def.max - p.def.min : 1.0f;
    param_format(&p.def, l->off, 0, a, sizeof a);
    param_format(&p.def, l->on, 0, b, sizeof b);
    if (exact(ui)) {
        dock_empty(&s.dock, 0);
        dock_set(&s.dock, 1, T(MSG_TARGET_SETS), tag, b, (l->on - p.def.min) / span, col, 0);
        dock_exact(ui);
        return;
    }
    dock_set(&s.dock, 0, end_label(ui, 0), tag, a, (l->off - p.def.min) / span, col, 0);
    dock_set(&s.dock, 1, end_label(ui, 1), tag, b, (l->on - p.def.min) / span, col, 0);
    if (sweeps(ui))
        dock_set(&s.dock, 2, T(MSG_TARGET_CURVE_S), "", T(curves[l->curve % CC_COUNT]), -1, C_ACCENT, 0);
    else
        dock_empty(&s.dock, 2);
}

static void refresh(struct ui_ctx *ui)
{
    if (!valid(ui))
        return;                                     /* tick goes back */
    build_dests(ui);
    if (s.cur_dest >= s.ndests)
        s.cur_dest = s.ndests ? s.ndests - 1 : 0;
    build_stops(ui);
    refresh_bar(ui);
    refresh_tiles(ui);
    int kind = dest_kind(), dock = dock_kind(ui);
    hide_card_parts();
    show(s.card, s.ndests > 0);
    if (kind != D_MIDI)
        for (int i = 0; i < 3; i++)
            show(s.cells[i].box, 0);
    if (kind == D_BLOCK)
        refresh_block(ui, dock);
    else if (kind == D_SCENE || kind == D_MOD)
        refresh_choices(ui, kind);
    else if (kind == D_FN)
        refresh_fns(ui);
    else if (kind == D_MIDI)
        refresh_midi(ui, dock);
    show_parts();
    refresh_dock(ui, dock);
    if (sheet_shown(&s.sh))
        refresh_sheet();
}

/* ---------------------------------------------------------------- input */

static int sheet_input(struct ui_ctx *ui, const struct input_event *ev)
{
    int d = ui_turned(ev, ENC_MENU);
    if (d) {
        s.par_cur += d;
        s.par_cur = s.par_cur < 0 ? 0 : s.par_cur > s.npars ? s.npars : s.par_cur;
        if (s.par_cur < s.npars)
            list_col_keep(&s.par_top, s.par_cur, s.pars.vis, s.npars);
        ui->rev++;
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {
        if (s.par_cur < s.npars)
            par_take(ui, s.par_cur);
        else
            sheet_close_now();
        ui->rev++;
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT)) {
        sheet_close_now();
        ui->rev++;
        return 1;
    }
    return ui_turned(ev, ENC_KNOB1) || ui_turned(ev, ENC_KNOB2) || ui_turned(ev, ENC_KNOB3) || ui_pressed(ev, BTN_EFX);
}

static int input(struct ui_ctx *ui, const struct input_event *ev)
{
    if (!valid(ui))
        return 0;
    if (sheet_shown(&s.sh))
        return sheet_input(ui, ev);
    int d = ui_turned(ev, ENC_MENU);
    if (d && s.editing >= 0) {                      /* a MIDI value turned with MENU */
        int f = s.editing ? M_ON : M_OFF;
        if (s.editing == ED_EXACT)
            set_exact_value(ui, link(ui)->curve + (ev->fast ? ev->fast : d));
        else
            set_midi(ui, f, midi_field(ui, f) + (ev->fast ? ev->fast : d));
        return 1;
    }
    if (d) {
        step_cursor(ui, d);
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {                 /* acts on release: held = remove */
        ui_menu_down();
        return 1;
    }
    if (ui_menu_held(ev)) {
        remove_here(ui);
        return 1;
    }
    if (ui_menu_click(ev)) {
        if (s.cur >= 0 && s.cur < s.nstops)
            activate(ui, s.stops[s.cur]);
        ui->rev++;
        return 1;
    }
    int kind = dock_kind(ui);
    for (int k = ENC_KNOB1; k <= ENC_KNOB3; k++) {
        d = ui_turned(ev, k);
        if (!d)
            continue;
        int i = k - ENC_KNOB1;
        if (exact(ui) && kind && i == 2)
            set_exact_value(ui, link(ui)->curve + (ev->fast ? ev->fast : d));
        else if (kind == 1 && (i == 1 || (i == 0 && !exact(ui))))      /* exact: no value at 0 to set */
            step_value(ui, i, ev->fast ? ev->fast : d);
        else if (kind == 1 && sweeps(ui))
            set_curve(ui, link(ui)->curve + d);
        else if (kind == 2 && i < 2)
            set_midi(ui, i ? M_CHANNEL : M_NUMBER, midi_field(ui, i ? M_CHANNEL : M_NUMBER) +
                     (!i && ev->fast ? ev->fast : d));
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT)) {
        if (s.editing >= 0) {
            s.editing = -1;
            ui->rev++;
            return 1;
        }
        ui_back();
        return 1;
    }
    return 0;
}

const struct screen screen_target = { create, enter, refresh, input, leave, tick };
