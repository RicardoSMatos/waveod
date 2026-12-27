/*
 * What moves a block or a knob, the rounded style (ui/theme.h), the design's boards 5, 6 and 13. While the screen is
 * shown the next footswitch stepped on (held: its long press), pedal moved or MIDI CC received gets a link, as does
 * tapping a card or a pill.
 *
 * From a block (CTRL on a block of the chain, ui_link_block; link_param -1): "Step on a footswitch". The bar names
 * the block and says the footswitches take it in stomp mode. A-D as cards with what each does there now ("Now
 * switches AC-Boost", "Every preset · Tap tempo", "Nothing yet · Free" dashed), lit in the block's colour when they
 * switch it ("On a long press · Switches it"); over them a row of pills for the other keys: BANK -, EXP 1, EXP 2,
 * MIDI, BANK +, lit when they switch it. The key switches the block on and off in stomp mode (the toe switch, the
 * pedals, MIDI: every mode; a pedal turns it on when it moves, a CC from 64 up); the same key again takes the link
 * away, and the screen stays for the next one. Knob 1 = another block.
 *
 * From a knob (hold a parameter on the edit screen, or EXP there, ui_link_param): "Move a pedal or step on a
 * switch". EXP 1, EXP 2 and A-D as cards: lit in the block's colour with the values when they move the knob
 * ("20 » 100 · Moves it", "On a long press", "Side B", ...), else how busy the key is ("2 in use", "Free"); BANK -
 * and BANK + as pills over them; under them "Different in each scene" (one value per scene) and MIDI CC (a CC
 * received moves the knob: lit "Moved by CC 80 · 0 » 100"). Footswitches take it in stomp mode, the toe switch, the
 * pedals and MIDI in every mode; then the destination screen opens on it for its values. Knob 1 = another
 * parameter of the block.
 *
 * A footswitch whose group there plays the global table's links (control_from_global) asks first, on a sheet: "D is
 * Tap tempo in every preset", Keep both (the global links copied into the preset with the new one), Replace (the new
 * one alone in this preset) or Cancel (nothing written); the cursor starts on what the screen did before it asked
 * (from a block: Keep both, from a knob: Replace). While it is up the footswitches, pedals and CCs do nothing.
 *
 * Controls: MENU turns = the cursor over the pills and cards (and the two pills under them), MENU press = as a tap,
 * MENU hold = the card's links to the block or knob removed; knob 1 = another block or parameter; EFX = Different
 * in each scene (from a block: the chain tab); EXIT, EXP (or CTRL from a block) = back. The sheet: MENU turns and presses, EXIT = Cancel.
 * Touch: tap a lit card or pill = its link on the destination screen, an unlit one = a new link from that key (MIDI:
 * told to send a CC), hold one = its links removed; tap Different in each scene = flip it.
 */
#include "model/control.h"
#include "model/param_format.h"
#include "platform/sdram.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/ui_internal.h"
#include "ui/widgets/fs_keys.h"
#include "ui/widgets/sheet.h"
#include "ui/widgets/tile.h"
#include "ui/widgets/top_bar.h"
#include <string.h>
#include "ui/sdram_code.h"           /* last: this screen runs from SDRAM */

#define GX         UI_GUTTER
#define FULL_W     (UI_W - 2 * UI_GUTTER)
#define RING       2                        /* a card's or pill's border: the cursor's ring, a lit one's colour */
#define LH_12      14
#define LH_14      17
#define HEAD_Y     (UI_TOPBAR_H + 2)
#define TITLE_LH   24
/* from a block: four cards along the bottom, the pills over them */
#define B_CARD_W   ((FULL_W - 3 * 8) / 4)
#define B_CARD_H   84
#define B_CARD_Y   (UI_H - 10 - B_CARD_H)
#define B_PAD      10                       /* the cards' text from their edges */
#define SLIM_H     24
#define B_PILL_W   ((FULL_W - 4 * UI_GAP) / 5)
#define B_PILL_Y   (B_CARD_Y - 8 - SLIM_H)
/* from a knob: six cards, BANK - / + over A-D, two pills under them */
#define K_CARD_W   ((FULL_W - 5 * UI_GAP) / 6)
#define K_CARD_H   72
#define K_PAD      8
#define WIDE_H     32
#define WIDE_W     ((FULL_W - UI_GAP) / 2)
#define WIDE_Y     (UI_H - 8 - WIDE_H)
#define K_CARD_Y   (WIDE_Y - 8 - K_CARD_H)
#define K_PILL_W   (2 * K_CARD_W + UI_GAP)
#define K_PILL_Y   (K_CARD_Y - 8 - SLIM_H)
#define PILL_PAD   10
#define PILL_GAP   6                        /* between a pill's key and what it says */
/* the question */
#define Q_OPT_H    44
#define Q_GAP      8

enum { IT_A, IT_B, IT_C, IT_D, IT_EXP1, IT_EXP2, IT_BDOWN, IT_BUP, IT_MIDI, IT_SCENE, IT_COUNT };
#define PADS  (IT_EXP2 + 1)                 /* A-D, EXP 1, EXP 2 as cards */
#define PILLS (IT_COUNT - IT_EXP1)          /* EXP 1 .. the scene as pills: index item - IT_EXP1 */

/* touch tags */
#define T_OUTSIDE  200
#define T_Q        210                      /* + 0 Keep both, + 1 Replace */
enum { Q_KEEP, Q_REPLACE, Q_CANCEL };

static const uint8_t item_key[IT_COUNT] = { CK_A, CK_B, CK_C, CK_D, CK_EXP1A, CK_EXP2, CK_BANK_DOWN, CK_BANK_UP, 0, 0 };
static const uint8_t block_order[] = { IT_BDOWN, IT_EXP1, IT_EXP2, IT_MIDI, IT_BUP, IT_A, IT_B, IT_C, IT_D };
static const uint8_t knob_order[] = { IT_BDOWN, IT_BUP, IT_EXP1, IT_EXP2, IT_A, IT_B, IT_C, IT_D, IT_SCENE, IT_MIDI };
static const char *const pill_names[] = { "EXP 1", "EXP 2", "BANK \xE2\x88\x92", "BANK +", "MIDI", "" };

/* a card: its key, two lines; a free one dashed */
struct pad {
    lv_obj_t *box, *track, *key, *line[2];
    uint8_t dash;
};

/* a pill: its key's name and what it says, in the middle; dropped whole when they do not fit */
struct pill {
    lv_obj_t *box, *track, *keys, *words;
    const lv_font_t *font;
};

static struct {
    lv_obj_t *title, *hint;
    struct pad pads[PADS];
    struct pill pills[PILLS];
    int sel;                                /* IT_* under the cursor */
    int laid;                               /* the layout made: 1 block, 2 knob, 0 none */
    int cc_down;                            /* the MIDI key taken last, until it sends 0 (its button let go); 0 none */
    /* the question, on the top layer (made once) */
    struct sheet sh;
    lv_obj_t *q_text, *q_opt[2], *q_name[2];
    int asking, q_key, q_hold, q_sel;
} s SDRAM_BSS;

static void show(lv_obj_t *o, int on)
{
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
        return;
    if (on)
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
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

static void font(lv_obj_t *o, const lv_font_t *f)
{
    if (lv_obj_get_style_text_font(o, 0) != f)
        lv_obj_set_style_text_font(o, f, 0);
}

static int text_w(const char *t, const lv_font_t *f)
{
    return lv_text_get_width(t, (uint32_t)strlen(t), f, 0);
}

static int text_h(const char *t, const lv_font_t *f, int w)
{
    lv_point_t p;
    lv_text_get_size(&p, t, f, 0, 0, w, LV_TEXT_FLAG_NONE);
    return p.y;
}

/* ---------------------------------------------------------------- the links */

static int block_mode(const struct ui_ctx *ui)
{
    return ui->link_param < 0;
}

static int param(struct ui_ctx *ui, struct rig_param *out)
{
    return rig_param(ui->rig, ui->link_slot, ui->link_param, out) == 0 ? out->def.idx : -1;
}

static int on_item(int it, int key)
{
    if (it == IT_MIDI)
        return CK_IS_MIDI(key);
    if (it == IT_EXP1)
        return key == CK_EXP1A || key == CK_EXP1B || key == CK_TOE;
    return it < IT_MIDI && key == item_key[it];
}

/* link l switches the block on / off where this screen puts it (stomp mode; the pedals and MIDI: every mode) */
static int block_link(const struct ui_ctx *ui, const struct control *l)
{
    return l->action == CA_BLOCK && l->slot == ui->link_slot && (CK_EVERY_MODE(l->key) || (l->modes & CM_STOMP));
}

/* the item's first link to the parameter, or to the block's on / off (from table index `from`), or -1 */
static int item_link(struct ui_ctx *ui, int it, int from)
{
    const struct preset_controls *c = &ui->rig->preset.controls;
    if (block_mode(ui)) {
        for (int k = from; k < c->count; k++)
            if (block_link(ui, &c->c[k]) && on_item(it, c->c[k].key))
                return k;
        return -1;
    }
    struct rig_param p;
    int knob = param(ui, &p);
    for (int k = control_find_param(ui->rig, ui->link_slot, knob, from); knob >= 0 && k >= 0;
         k = control_find_param(ui->rig, ui->link_slot, knob, k + 1))
        if (on_item(it, c->c[k].key))
            return k;
    return -1;
}

static int item_links(struct ui_ctx *ui, int it)
{
    int n = 0;
    for (int k = item_link(ui, it, 0); k >= 0; k = item_link(ui, it, k + 1))
        n++;
    return n;
}

/* what the item's keys play in stomp mode (press and long press groups, the preset's or the global ones) */
static int busy(struct ui_ctx *ui, int it)
{
    static const uint8_t exp1[3] = { CK_EXP1A, CK_EXP1B, CK_TOE };
    int n = 0;
    for (int i = 0; i < (it == IT_EXP1 ? 3 : 1); i++) {
        int key = it == IT_EXP1 ? exp1[i] : item_key[it];
        n += control_count(ui->rig, key, CM_STOMP, 0, CA_NONE) + control_count(ui->rig, key, CM_STOMP, 1, CA_NONE);
    }
    return n;
}

static uint32_t block_colour(struct ui_ctx *ui)
{
    return rig_slot_used(ui->rig, ui->link_slot) ? theme_menu_color(ui->rig->preset.slot[ui->link_slot].menu)
                                                 : C_ACCENT;
}

static void edited(struct ui_ctx *ui)
{
    rig_set_dirty(ui->rig, 1);
    ui_changed();
}

/* ---------------------------------------------------------------- changes */

static void add(struct ui_ctx *ui, int key, int hold);
static void ask(struct ui_ctx *ui, int key, int hold);

/* key, a MIDI CC, has a link to the block for one value of it (CONTROL_EXACT) */
SDRAM_FUNC static int by_value(struct ui_ctx *ui, int key)
{
    const struct preset_controls *c = &ui->rig->preset.controls;
    for (int i = 0; i < c->count; i++)
        if (c->c[i].key == key && CONTROL_EXACT(&c->c[i]) && block_link(ui, &c->c[i]))
            return 1;
    return 0;
}

/* the new link written (keep: the global links copied in first); from a block learning goes on, from a knob its
   values open */
static void commit(struct ui_ctx *ui, int key, int hold, int keep)
{
    if (block_mode(ui)) {
        char name[24], from[32], text[64];
        int one = by_value(ui, key), i = control_add_block(ui->rig, key, hold, ui->link_slot, keep);
        if (i < 0) {
            ui_toast(T(MSG_COMMON_TABLE_FULL));
        } else {
            lv_snprintf(from, sizeof from, "%s", ui_key_name(key));
            if (one) {                              /* its links to the block wait for a value each: so does this one */
                control_set_exact(&ui->rig->preset.controls.c[i], ui->cc_value);
                lv_snprintf(from, sizeof from, "%s = %d", ui_key_name(key), ui->cc_value);
            }
            ui_slot_name(ui, ui->link_slot, name, sizeof name);
            lv_snprintf(text, sizeof text, T(MSG_LINK_LINKED), from, name);
            ui_toast(text);
            edited(ui);
        }
        ui_learn(add);
        return;
    }
    int when = hold ? CW_HOLD : CW_PRESS;
    int i = keep ? control_add_param_keep(ui->rig, key, CM_STOMP, when, ui->link_slot, ui->link_param)
                 : control_add_param(ui->rig, key, CM_STOMP, when, ui->link_slot, ui->link_param);
    if (i < 0) {
        ui_toast(T(MSG_COMMON_TABLE_FULL));
        ui_learn(add);
        return;
    }
    edited(ui);
    ui_target(i, 0);
}

/* a key stepped on, moved, received or tapped (held: its long press). From a block the same key again takes the
   link away (a MIDI CC with links for one value each: the same value), and the 0 a button sends when it is let go is
   not that. A footswitch playing the global table's links there asks first. */
static void add(struct ui_ctx *ui, int key, int hold)
{
    struct rig *r = ui->rig;
    int every = CK_EVERY_MODE(key);
    hold = hold && !CK_PRESS_ONLY(key) && !(block_mode(ui) && every);
    if (block_mode(ui) && CK_IS_MIDI(key)) {
        int let_go = !ui->cc_value && s.cc_down == key;
        s.cc_down = ui->cc_value ? key : 0;
        if (let_go) {
            ui_learn(add);
            return;
        }
    }
    if (block_mode(ui)) {
        int k = control_find_block(r, key, ui->link_slot, hold, ui->cc_value);
        if (k >= 0) {
            struct preset_controls *c = &r->preset.controls;
            if (!every && c->c[k].modes != CM_STOMP)
                c->c[k].modes &= (uint8_t)~CM_STOMP;    /* still in the other modes */
            else
                preset_control_remove(c, k);
            ui_toast(T(MSG_COMMON_LINK_REMOVED));
            edited(ui);
            ui_learn(add);
            return;
        }
    }
    int alt = block_mode(ui) && !every && control_alt(r, key, CM_STOMP);
    if (!every && control_from_global(r, key, CM_STOMP, hold, alt)) {
        ask(ui, key, hold);
        return;
    }
    commit(ui, key, hold, 0);                       /* the keys of every mode: in place of the global links */
}

static void open(struct ui_ctx *ui, int it)
{
    int k = item_link(ui, it, 0);
    if (it == IT_SCENE) {
        rig_scene_param_toggle(ui->rig, ui->link_slot, ui->link_param);
        ui_changed();
    } else if (k >= 0) {
        ui_target(k, 0);
    } else if (it == IT_MIDI) {
        ui_toast(T(MSG_LINK_SEND_CC));              /* learning is on */
    } else {
        add(ui, it == IT_EXP1 && ui->rig->preset.exp_group ? CK_EXP1B : item_key[it], 0);
    }
}

static void remove_item(struct ui_ctx *ui, int it)
{
    int n = 0;
    for (int k = item_link(ui, it, 0); k >= 0; k = item_link(ui, it, k)) {
        preset_control_remove(&ui->rig->preset.controls, k);
        n++;
    }
    if (n) {
        ui_toast(T(MSG_COMMON_LINK_REMOVED));
        edited(ui);
    }
}

/* knob 1: another block of the chain (from a block), in chain order */
static void next_block(struct ui_ctx *ui, int d)
{
    const struct preset *p = &ui->rig->preset;
    int n = p->count, at = 0;
    for (int i = 0; i < n; i++)
        if (p->order[i] == ui->link_slot)
            at = i;
    for (int step = 1; step <= n; step++) {
        int slot = p->order[((at + d * step) % n + n) % n];
        if (rig_slot_used(ui->rig, slot)) {
            ui->link_slot = slot;
            return;
        }
    }
}

/* ---------------------------------------------------------------- the question */

/* while it is up a key is told and nothing else: learning stays on, for nothing */
static void swallow(struct ui_ctx *ui, int key, int hold)
{
    (void)key, (void)hold;
    if (s.asking)
        ui_learn(swallow);
    else
        ui_learn(add);
    ui->rev++;
}

static void close_question(void)
{
    sheet_close(&s.sh);
    s.asking = 0;
}

/* the sheet's texts, its cards and the cursor's ring; laid on opening and on each cursor move only */
static void question_fill(struct ui_ctx *ui)
{
    char key[24], words[48], what[40], title[128], text[200];
    struct rig_param p;
    const char *end = T(MSG_SAVE_CANCEL);
    lv_snprintf(key, sizeof key, "%s", ui_key_name(s.q_key));
    fs_key_words(ui, s.q_key, CM_STOMP, s.q_hold, FSW_PLUS, words, sizeof words);
    if (block_mode(ui))
        ui_slot_name(ui, ui->link_slot, what, sizeof what);
    else if (param(ui, &p) >= 0)
        lv_snprintf(what, sizeof what, "%s", p.def.name);
    else
        what[0] = 0;
    int room = UI_W - 6 - (text_w(end, &font_body_16) + 20) - 8 - (SHEET_PAD + 2);
    lv_snprintf(title, sizeof title, T(s.q_hold ? MSG_LINK_Q_TITLE_HOLD : MSG_LINK_Q_TITLE), key, words);
    if (text_w(title, &font_body_16) > room)         /* what it does dropped whole */
        lv_snprintf(title, sizeof title, T(s.q_hold ? MSG_LINK_Q_SHORT_HOLD : MSG_LINK_Q_SHORT), key);
    lv_snprintf(text, sizeof text, T(block_mode(ui) ? MSG_LINK_Q_SWITCH : MSG_LINK_Q_MOVE), key, what, words);
    int tw = UI_W - 2 * (SHEET_PAD + 2), th = text_h(text, &font_label_14, tw);
    theme_set_text(s.q_text, text);
    size(s.q_text, tw, th);
    int y = SHEET_BODY_Y + th + Q_GAP;
    for (int i = 0; i < 2; i++) {
        pos(s.q_opt[i], SHEET_PAD + i * ((UI_W - 2 * SHEET_PAD - Q_GAP) / 2 + Q_GAP), y);
        sheet_card_paint(s.q_opt[i], C_RAISED, s.q_sel == i);
        theme_set_text(s.q_name[i], T(i == Q_KEEP ? MSG_LINK_KEEP : MSG_SAVE_REPLACE));
        lv_obj_center(s.q_name[i]);
    }
    sheet_set(&s.sh, y + Q_OPT_H + SHEET_BOTTOM, title, end, s.q_sel == Q_CANCEL);
}

static void ask(struct ui_ctx *ui, int key, int hold)
{
    s.asking = 1;
    s.q_key = key;
    s.q_hold = hold;
    s.q_sel = block_mode(ui) ? Q_KEEP : Q_REPLACE;  /* what the screen did before it asked */
    question_fill(ui);
    sheet_open(&s.sh);
    ui_learn(swallow);
}

static void answer(struct ui_ctx *ui, int a)
{
    close_question();
    if (a == Q_CANCEL)
        ui_learn(add);
    else
        commit(ui, s.q_key, s.q_hold, a == Q_KEEP);
    ui->rev++;
}

static void on_sheet(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind != GESTURE_TAP || !s.asking)
        return;
    answer(ui, g->tag == T_OUTSIDE ? Q_CANCEL : g->tag - T_Q);
}

static int question_input(struct ui_ctx *ui, const struct input_event *ev)
{
    int d = ui_turned(ev, ENC_MENU);
    if (d) {
        s.q_sel = ((s.q_sel + d) % 3 + 3) % 3;
        question_fill(ui);
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {
        answer(ui, s.q_sel);
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT)) {
        answer(ui, Q_CANCEL);
        return 1;
    }
    /* the knobs and the other buttons wait (knob 1 would change what the answer writes to); the footswitches go to
       the learning, which keeps them quiet */
    return ev->type == IN_TURN || ui_pressed(ev, BTN_EFX) || ui_pressed(ev, BTN_CTRL) || ui_pressed(ev, BTN_EXP);
}

static void question_create(void)
{
    if (s.sh.dim)
        return;                                     /* on the top layer: made once */
    sheet_create(&s.sh, on_sheet, T_OUTSIDE);
    s.q_text = theme_label(s.sh.box, &font_label_14, C_SECOND, 0);
    lv_label_set_long_mode(s.q_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s.q_text, SHEET_PAD + 2, SHEET_BODY_Y);
    for (int i = 0; i < 2; i++) {
        s.q_opt[i] = sheet_card(s.sh.box, SHEET_PAD, SHEET_BODY_Y, (UI_W - 2 * SHEET_PAD - Q_GAP) / 2, Q_OPT_H, R_CARD);
        gesture_bind(s.q_opt[i], on_sheet, T_Q + i);
        s.q_name[i] = theme_label(s.q_opt[i], &font_body_16, i == Q_REPLACE ? C_ACCENT : C_PRIMARY, 0);
        lv_obj_center(s.q_name[i]);
    }
}

/* ---------------------------------------------------------------- cards and pills */

static void on_touch(struct ui_ctx *ui, const struct gesture *g)
{
    if (s.asking)
        return;
    s.sel = g->tag;
    if (g->kind == GESTURE_TAP)
        open(ui, g->tag);
    else if (g->kind == GESTURE_LONG && g->tag != IT_SCENE)
        remove_item(ui, g->tag);
    ui->rev++;
}

static void pad_dash(lv_event_t *e)
{
    struct pad *p = lv_event_get_user_data(e);
    lv_area_t a;
    if (!p->dash)
        return;
    lv_obj_get_coords(p->box, &a);
    tile_dashes(lv_event_get_layer(e), &a, R_CARD, C_ACCENT);
}

static void pad_create(struct pad *p, lv_obj_t *root, int it)
{
    static const char *const names[PADS] = { "A", "B", "C", "D", "EXP 1", "EXP 2" };
    p->box = theme_box(root, 0, 0, 10, 10, C_SURFACE);
    lv_obj_set_style_radius(p->box, R_CARD, 0);
    lv_obj_set_style_border_width(p->box, RING, 0);
    lv_obj_set_style_border_color(p->box, rgb(C_SURFACE), 0);
    lv_obj_add_event_cb(p->box, pad_dash, LV_EVENT_DRAW_MAIN_END, p);
    p->track = theme_box(p->box, 0, 0, 10, 2, C_BG);
    lv_obj_set_style_bg_opa(p->track, LV_OPA_TRANSP, 0);
    gesture_bind_hold(p->box, on_touch, it, p->track);
    p->key = theme_label(p->box, &font_letter_26, C_SECOND, 0);
    lv_label_set_text_static(p->key, names[it]);
    for (int i = 0; i < 2; i++)
        p->line[i] = theme_label(p->box, &font_label_14, C_SECOND, 0);
    p->dash = 0;
}

static void pill_create(struct pill *p, lv_obj_t *root, int it)
{
    p->box = theme_box(root, 0, 0, 10, 10, C_SURFACE);
    lv_obj_set_style_radius(p->box, R_TILE, 0);
    lv_obj_set_style_border_width(p->box, RING, 0);
    lv_obj_set_style_border_color(p->box, rgb(C_SURFACE), 0);
    p->track = theme_box(p->box, 0, 0, 10, 2, C_BG);
    lv_obj_set_style_bg_opa(p->track, LV_OPA_TRANSP, 0);
    if (it == IT_SCENE)
        gesture_bind(p->box, on_touch, it);
    else
        gesture_bind_hold(p->box, on_touch, it, p->track);
    p->keys = theme_label(p->box, &font_label_14, C_SECOND, 0);
    p->words = theme_label(p->box, &font_label_14, C_PRIMARY, 0);
    p->font = &font_label_14;
}

/* a card's ground, ring (the cursor's white over a lit one's colour) and key colour; dashed: no ground */
static void pad_paint(struct pad *p, uint32_t bg, uint32_t ring, uint32_t key, int dash)
{
    lv_opa_t opa = dash ? LV_OPA_TRANSP : LV_OPA_COVER;
    if (lv_obj_get_style_bg_opa(p->box, 0) != opa)
        lv_obj_set_style_bg_opa(p->box, opa, 0);
    theme_set_bg(p->box, bg);
    lv_opa_t ro = ring || !dash ? LV_OPA_COVER : LV_OPA_TRANSP;
    if (lv_obj_get_style_border_opa(p->box, 0) != ro)
        lv_obj_set_style_border_opa(p->box, ro, 0);
    theme_set_border(p->box, ring ? ring : bg);
    theme_set_color(p->key, key);
    uint8_t d = (uint8_t)(dash && !ring);
    if (d != p->dash) {
        p->dash = d;
        lv_obj_invalidate(p->box);
    }
}

/* a pill's key and what it says (dropped whole when there is no room for it), in its middle */
static void pill_set(struct pill *p, const char *keys, uint32_t kcol, const char *words, uint32_t wcol, uint32_t bg,
                     uint32_t ring)
{
    int w = (int)lv_obj_get_style_width(p->box, 0) - 2 * RING, h = (int)lv_obj_get_style_height(p->box, 0) - 2 * RING;
    int lh = lv_font_get_line_height(p->font), kw = keys[0] ? text_w(keys, p->font) : 0;
    int ww = words && words[0] ? text_w(words, p->font) : 0;
    if (kw + (kw && ww ? PILL_GAP : 0) + ww > w - 2 * PILL_PAD)
        ww = 0;
    theme_set_text(p->keys, keys);
    theme_set_color(p->keys, kcol);
    theme_set_text(p->words, ww ? words : "");
    theme_set_color(p->words, wcol);
    show(p->words, ww > 0);
    int x = (w - kw - (kw && ww ? PILL_GAP : 0) - ww) / 2;
    pos(p->keys, x, (h - lh) / 2);
    pos(p->words, x + kw + (kw ? PILL_GAP : 0), (h - lh) / 2);
    theme_set_bg(p->box, bg);
    theme_set_border(p->box, ring ? ring : bg);
}

/* the cards and pills where this kind of screen has them */
static void lay(int block)
{
    if (s.laid == (block ? 1 : 2))
        return;
    s.laid = block ? 1 : 2;
    for (int i = 0; i < PADS; i++) {
        struct pad *p = &s.pads[i];
        int on = !block || i <= IT_D, col = block ? i : i <= IT_D ? i + 2 : i - IT_EXP1;
        show(p->box, on);
        if (!on)
            continue;
        int w = block ? B_CARD_W : K_CARD_W, h = block ? B_CARD_H : K_CARD_H, in = (block ? B_PAD : K_PAD) - RING;
        pos(p->box, GX + col * (w + (block ? 8 : UI_GAP)), block ? B_CARD_Y : K_CARD_Y);
        size(p->box, w, h);
        pos(p->track, in, h - 2 * RING - 5);
        size(p->track, w - 2 * in - 2 * RING, 2);
        font(p->key, block ? &font_letter_26 : &font_body_16);
        pos(p->key, in, block ? 1 : 3);
        font(p->line[1], block ? &font_body_16 : &font_label_14);
        for (int l = 0; l < 2; l++) {
            lv_label_set_long_mode(p->line[l], block ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_WRAP);
            lv_obj_set_width(p->line[l], w - 2 * in - 2 * RING);
            lv_obj_set_x(p->line[l], in);
            if (block)
                lv_obj_set_height(p->line[l], l ? LH_14 : LH_12);
        }
        if (block) {
            lv_obj_set_y(p->line[0], h - 2 * RING - B_PAD + RING - LH_14 - LH_12);
            lv_obj_set_y(p->line[1], h - 2 * RING - B_PAD + RING - LH_14);
        }
    }
    for (int i = 0; i < PILLS; i++) {
        struct pill *p = &s.pills[i];
        int it = IT_EXP1 + i, x = 0, y = block ? B_PILL_Y : K_PILL_Y, w = 0, h = SLIM_H, on;
        if (block) {
            static const uint8_t col[PILLS] = { 1, 2, 0, 4, 3, 0 };
            on = it != IT_SCENE;
            x = GX + col[i] * (B_PILL_W + UI_GAP);
            w = B_PILL_W;
        } else {
            on = it != IT_EXP1 && it != IT_EXP2;
            if (it == IT_BDOWN || it == IT_BUP) {
                x = GX + (it == IT_BDOWN ? 2 : 4) * (K_CARD_W + UI_GAP);
                w = K_PILL_W;
            } else {
                x = GX + (it == IT_MIDI ? WIDE_W + UI_GAP : 0);
                y = WIDE_Y;
                w = WIDE_W;
                h = WIDE_H;
            }
        }
        show(p->box, on);
        if (!on)
            continue;
        pos(p->box, x, y);
        size(p->box, w, h);
        lv_obj_set_style_radius(p->box, h == WIDE_H ? R_ROUND : R_TILE, 0);
        pos(p->track, PILL_PAD - RING, h - 2 * RING - 4);
        size(p->track, w - 2 * PILL_PAD, 2);
        p->font = h == WIDE_H ? &font_body_16 : &font_label_14;
        font(p->keys, p->font);
        font(p->words, p->font);
    }
}

/* ---------------------------------------------------------------- text */

/* when a link acts: "On press", "On a long press", "While held", "Second function"; a pedal's side, the toe switch */
static const char *when_words(const struct control *l)
{
    if (l->key == CK_EXP1A || l->key == CK_EXP1B)
        return T(l->key == CK_EXP1A ? MSG_CTLKEY_SIDE_A : MSG_CTLKEY_SIDE_B);
    if (l->key == CK_TOE)
        return T(MSG_CTLMAP_TOE);
    if (l->flags & CF_ALT)
        return T(MSG_CTLKEY_SECOND_FN);
    if (l->when == CW_HOLD)
        return T(MSG_TARGET_SENT_HOLD);
    if (l->when == CW_MOMENT)
        return T(control_holds(l) ? MSG_TARGET_SENT_HELD : MSG_TARGET_NOW);
    return 0;
}

/* "+N" after words when they share their card with more links, if it fits */
static void plus(char *out, unsigned size, int n, const lv_font_t *f, int room)
{
    unsigned len = (unsigned)strlen(out);
    if (n < 2 || len + 8 > size)
        return;
    lv_snprintf(out + len, size - len, "%s+%d", out[0] ? " " : "", n - 1);
    if (text_w(out, f) > room)
        out[len] = 0;
}

/* "20 » 100" */
static void values(struct ui_ctx *ui, const struct control *l, char *out, unsigned size)
{
    struct rig_param p;
    char lo[24], hi[24];
    out[0] = 0;
    if (control_param_index(ui->rig, l, &p) < 0)
        return;
    param_format(&p.def, l->off, 0, lo, sizeof lo);
    param_format(&p.def, l->on, 0, hi, sizeof hi);
    if (CONTROL_EXACT(l))                               /* a CC's link for one value: "= 5 · 100" */
        lv_snprintf(out, size, "= %d \xC2\xB7 %s", l->curve, hi);
    else
        lv_snprintf(out, size, "%s \xC2\xBB %s", lo, hi);
}

/* from a block, card it: what the key does now in stomp mode, or how it switches the block */
static void block_pad(struct ui_ctx *ui, int it, uint32_t col)
{
    struct pad *p = &s.pads[it];
    struct rig *r = ui->rig;
    int key = item_key[it], k = item_link(ui, it, 0), cursor = s.sel == it;
    int room = (int)lv_obj_get_style_width(p->box, 0) - 2 * B_PAD;
    char top[48] = "", name[48] = "";
    uint32_t top_col = C_SECOND, name_col = C_PRIMARY, bg = C_SURFACE, key_col = C_SECOND;
    int dash = 0;
    if (k >= 0) {
        const char *w = when_words(&r->preset.controls.c[k]);
        lv_snprintf(top, sizeof top, "%s", w ? w : T(MSG_TARGET_SENT_PRESS));
        plus(top, sizeof top, item_links(ui, it), &font_label_14, room);
        lv_snprintf(name, sizeof name, "%s", T(MSG_LINK_SWITCHES_IT));
        top_col = col;
        bg = fs_dim(col);
        key_col = C_PRIMARY;
    } else if (!busy(ui, it)) {
        int nothing = control_source(r, key, CM_STOMP, 0, control_alt(r, key, CM_STOMP)) == CS_NOTHING;
        lv_snprintf(top, sizeof top, "%s", T(nothing ? MSG_LINK_NOTHING_HERE : MSG_LINK_NOTHING_YET));
        lv_snprintf(name, sizeof name, "%s", T(MSG_LINK_FREE));
        name_col = key_col = C_ACCENT;
        dash = 1;
    } else {
        int hold = control_count(r, key, CM_STOMP, 0, CA_NONE) == 0;
        struct fs_what what = fs_key_words(ui, key, CM_STOMP, hold, FSW_PLUS, name, sizeof name);
        int global = control_from_global(r, key, CM_STOMP, hold, control_alt(r, key, CM_STOMP));
        lv_snprintf(top, sizeof top, "%s", T(global ? MSG_FSKEYS_EVERY : hold ? MSG_TARGET_SENT_HOLD :
                                             what.kind == FSK_BLOCK ? MSG_LINK_NOW_SWITCHES :
                                             what.kind == FSK_PARAM ? MSG_LINK_NOW_MOVES : MSG_LINK_NOW));
    }
    theme_set_text(p->line[0], top);
    theme_set_color(p->line[0], top_col);
    theme_set_text(p->line[1], name);
    theme_set_color(p->line[1], name_col);
    pad_paint(p, bg, cursor ? C_PRIMARY : k >= 0 ? col : 0, key_col, dash);
}

/* from a knob, card it: the values and when, or how busy the key is; bottom up */
static void knob_pad(struct ui_ctx *ui, int it, uint32_t col)
{
    struct pad *p = &s.pads[it];
    int k = item_link(ui, it, 0), cursor = s.sel == it;
    int tw = (int)lv_obj_get_style_width(p->box, 0) - 2 * K_PAD, bottom = K_CARD_H - 2 * RING - K_PAD + RING;
    char val[56] = "", words[48] = "";
    int vh = 0, wh = 0;
    if (k >= 0) {
        const struct control *l = &ui->rig->preset.controls.c[k];
        values(ui, l, val, sizeof val);
        if (text_w(val, &font_label_14) > tw)       /* "-12.0dB »" over "6.0dB" */
            for (char *at = val; at[0] && at[1] && at[2]; at++)
                if (at[0] == '\xC2' && at[1] == '\xBB' && at[2] == ' ') {
                    at[2] = '\n';
                    break;
                }
        vh = text_h(val, &font_label_14, tw);
        const char *w = when_words(l);
        if (!w && !(l->modes & CM_STOMP) && !CK_EVERY_MODE(l->key))
            w = T(l->modes & CM_SCENE ? MSG_CTLKEY_IN_SCENES : MSG_CTLKEY_IN_PRESET);
        lv_snprintf(words, sizeof words, "%s", w ? w : T(MSG_LINK_MOVES_IT));
        plus(words, sizeof words, item_links(ui, it), &font_label_14, 1000);
        wh = text_h(words, &font_label_14, tw);
        if (vh + wh > 3 * LH_12) {                  /* no room under the key: what it says drops whole */
            words[0] = 0;
            wh = 0;
        }
    } else {
        int n = busy(ui, it);
        if (n)
            lv_snprintf(words, sizeof words, T(MSG_LINK_IN_USE_N), n);
        else
            lv_snprintf(words, sizeof words, "%s", T(MSG_LINK_FREE));
        wh = LH_12;
    }
    theme_set_text(p->line[0], val);
    theme_set_color(p->line[0], col);
    font(p->line[0], &font_label_14);
    show(p->line[0], vh > 0);
    pos(p->line[0], K_PAD - RING, bottom - wh - vh);
    size(p->line[0], tw, vh > 0 ? vh : LH_12);
    theme_set_text(p->line[1], words);
    show(p->line[1], wh > 0);
    pos(p->line[1], K_PAD - RING, bottom - wh);
    size(p->line[1], tw, wh > 0 ? wh : LH_12);
    pad_paint(p, k >= 0 ? fs_dim(col) : C_SURFACE, cursor ? C_PRIMARY : k >= 0 ? col : 0,
              k >= 0 ? C_PRIMARY : C_SECOND, 0);
}

/* a pill: lit (the block's colour) when its key acts on the block or knob */
static void refresh_pill(struct ui_ctx *ui, int it, uint32_t col)
{
    struct pill *p = &s.pills[it - IT_EXP1];
    int k = it == IT_SCENE ? -1 : item_link(ui, it, 0), cursor = s.sel == it, block = block_mode(ui);
    int room = (int)lv_obj_get_style_width(p->box, 0) - 2 * PILL_PAD;
    char kbuf[40], words[64] = "";
    lv_snprintf(kbuf, sizeof kbuf, "%s", pill_names[it - IT_EXP1]);
    uint32_t kcol = k >= 0 ? C_PRIMARY : C_SECOND, wcol = col;
    if (it == IT_SCENE) {
        int on = rig_scene_param(ui->rig, ui->link_slot, ui->link_param);
        lv_snprintf(kbuf, sizeof kbuf, "%s", T(MSG_LINK_PER_SCENE));
        lv_snprintf(words, sizeof words, "%s", T(on ? MSG_LINK_YES : MSG_LINK_NO));
        wcol = on ? C_ACCENT : C_PRIMARY;
    } else if (it == IT_MIDI && !block) {
        if (k >= 0) {
            const struct control *l = &ui->rig->preset.controls.c[k];
            lv_snprintf(kbuf, sizeof kbuf, T(MSG_LINK_MOVED_BY), l->key - CK_MIDI);
            values(ui, l, words, sizeof words);
        } else {
            lv_snprintf(kbuf, sizeof kbuf, "%s", T(MSG_LINK_MIDI_CC));
        }
    } else if (k >= 0 && it == IT_MIDI) {
        const struct control *l = &ui->rig->preset.controls.c[k];
        if (CONTROL_EXACT(l))
            lv_snprintf(words, sizeof words, "CC %d = %d", l->key - CK_MIDI, l->curve);
        else
            lv_snprintf(words, sizeof words, "CC %d", l->key - CK_MIDI);
    } else if (!block) {                            /* BANK - / + from a knob */
        if (k >= 0) {
            values(ui, &ui->rig->preset.controls.c[k], words, sizeof words);
        } else {
            int n = busy(ui, it);
            if (n)
                lv_snprintf(words, sizeof words, T(MSG_LINK_IN_USE_N), n);
            else
                lv_snprintf(words, sizeof words, "%s", T(MSG_LINK_FREE));
            wcol = C_SECOND;
        }
    }
    if (k >= 0)
        plus(words, sizeof words, item_links(ui, it), p->font, room - text_w(kbuf, p->font) - PILL_GAP);
    pill_set(p, kbuf, kcol, words, wcol, k >= 0 ? fs_dim(col) : C_SURFACE, cursor ? C_PRIMARY : k >= 0 ? col : 0);
}

/* ---------------------------------------------------------------- screen */

static void create(struct ui_ctx *ui, lv_obj_t *root)
{
    (void)ui;
    s.title = theme_label(root, &font_value_20, C_PRIMARY, 0);
    lv_obj_set_width(s.title, FULL_W);
    lv_obj_set_style_text_align(s.title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_x(s.title, GX);
    theme_one_line(s.title, FULL_W);
    s.hint = theme_label(root, &font_label_14, C_SECOND, 0);
    lv_label_set_long_mode(s.hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s.hint, FULL_W);
    lv_obj_set_style_text_align(s.hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_x(s.hint, GX);
    for (int i = 0; i < PADS; i++)
        pad_create(&s.pads[i], root, i);
    for (int i = 0; i < PILLS; i++)
        pill_create(&s.pills[i], root, IT_EXP1 + i);
    s.laid = 0;
    s.sel = IT_A;
    question_create();
}

static void enter(struct ui_ctx *ui)
{
    s.asking = 0;
    s.cc_down = 0;
    ui_learn(add);
}

static void leave(struct ui_ctx *ui)
{
    (void)ui;
    close_question();
}

static void refresh(struct ui_ctx *ui)
{
    struct rig_param p;
    char name[24] = "?", knob[24] = "?", title[64], hint[160];
    int block = block_mode(ui);
    if (rig_slot_used(ui->rig, ui->link_slot))
        ui_slot_name(ui, ui->link_slot, name, sizeof name);
    if (!block && param(ui, &p) >= 0)
        lv_snprintf(knob, sizeof knob, "%s", p.def.name);
    if (block) {
        top_bar_sub(name);
        top_bar_status(T(MSG_CTLKEY_IN_STOMP), 0);
    } else {
        top_bar_sub_note(name, knob);
    }

    lay(block);
    const uint8_t *order = block ? block_order : knob_order;
    int n = block ? (int)sizeof block_order : (int)sizeof knob_order, found = 0;
    for (int i = 0; i < n; i++)
        found |= order[i] == s.sel;
    if (!found)
        s.sel = IT_A;

    /* the heading, in the middle of the room over the pills */
    lv_snprintf(title, sizeof title, "%s", T(block ? MSG_LINK_STEP : MSG_LINK_MOVE));
    lv_snprintf(hint, sizeof hint, T(block ? MSG_LINK_STEP_HINT : MSG_LINK_MOVE_HINT), block ? name : knob);
    int hh = text_h(hint, &font_label_14, FULL_W), bottom = (block ? B_PILL_Y : K_PILL_Y) - 8;
    int y = HEAD_Y + (bottom - HEAD_Y - TITLE_LH - 4 - hh) / 2;
    theme_set_text(s.title, title);
    theme_set_text(s.hint, hint);
    pos(s.title, GX, y);
    pos(s.hint, GX, y + TITLE_LH + 4);
    size(s.hint, FULL_W, hh);

    uint32_t col = block_colour(ui);
    for (int i = 0; i < n; i++) {
        int it = order[i];
        if (it < PADS && (!block || it <= IT_D)) {
            if (block)
                block_pad(ui, it, col);
            else
                knob_pad(ui, it, col);
        } else {
            refresh_pill(ui, it, col);
        }
    }
}

static int input(struct ui_ctx *ui, const struct input_event *ev)
{
    if (s.asking && sheet_shown(&s.sh))
        return question_input(ui, ev);
    int d = ui_turned(ev, ENC_MENU);
    if (d) {
        const uint8_t *order = block_mode(ui) ? block_order : knob_order;
        int n = block_mode(ui) ? (int)sizeof block_order : (int)sizeof knob_order, at = 0;
        for (int i = 0; i < n; i++)
            if (order[i] == s.sel)
                at = i;
        s.sel = order[((at + d) % n + n) % n];
        ui->rev++;
        return 1;
    }
    d = ui_turned(ev, ENC_KNOB1);
    if (d && block_mode(ui)) {
        next_block(ui, d);
        ui->rev++;
        return 1;
    }
    if (d) {
        int n = rig_param_count(ui->rig, ui->link_slot);
        if (n) {
            ui->link_param = ((ui->link_param + d) % n + n) % n;
            ui->rev++;
        }
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {                 /* acts on release: held = remove */
        ui_menu_down();
        return 1;
    }
    if (ui_menu_held(ev)) {
        if (s.sel != IT_SCENE)
            remove_item(ui, s.sel);
        return 1;
    }
    if (ui_menu_click(ev)) {
        open(ui, s.sel);
        ui->rev++;
        return 1;
    }
    if (ui_pressed(ev, BTN_EFX)) {                  /* a knob: Different in each scene; a block: the chain tab */
        if (block_mode(ui)) {
            ui_tab(SCR_CHAIN);
            return 1;
        }
        rig_scene_param_toggle(ui->rig, ui->link_slot, ui->link_param);
        ui_changed();
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT) || ui_pressed(ev, BTN_EXP) || (block_mode(ui) && ui_pressed(ev, BTN_CTRL))) {
        ui_back();
        return 1;
    }
    return 0;
}

const struct screen screen_link = { create, enter, refresh, input, leave, 0 };
