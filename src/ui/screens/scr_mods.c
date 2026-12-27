/*
 * Modulators (CONTROLS: the second segment along the bottom opens the overview; a modulator's row in the list view
 * opens it straight away): the preset's four modulators (fw/preset_format.h struct preset_mods; docs/modulators.md),
 * in the rounded style (ui/theme.h). Two views:
 *
 *   overview   the four as cards: the number, the type, what it does (shape and rate, steps, what starts it), a
 *              small drawing of it playing and what it moves. MENU or EFX = a card; MENU press or a tap = open it;
 *              EXIT or CTRL = back (to CONTROLS).
 *   modulator  the top bar's title "Modulator 2", what it moves under it and 1-4 at its right (another one); the
 *              types as segments; a panel with the drawing (widgets/mod_graph.c: LFO: two cycles of its shape and the
 *              point running along them, the random shapes what it did over the last seconds; ENVELOPE: its value
 *              over the last seconds; SEQUENCE: a bar per step, the one playing amber, the glides as ramps, the step
 *              under the cursor or on the dock ringed; ADSR: its shape, stages as wide as their times, and the point
 *              where it is now), a caption and the value now; a line of pills: an ADSR's triggers ("Starts with"
 *              Switch A, + to learn one: the next footswitch, toe switch or MIDI CC used; a footswitch holds the
 *              gate while down, in the footswitch mode now), then what it moves ("Moves" Flanger DEPTH 0 » 100, + =
 *              a new link through the destination screen, scr_target.c), as long as the table has them, scrolled
 *              sideways (a few pill objects shown on the items in view); the settings in rows of three on the knob
 *              dock (a sequence's second row, its tempo and the step last pointed at, behind the page pill; an ADSR's
 *              next row as small cards over the dock).
 *
 * Controls (a modulator): knobs 1-3 = the dock's three cards, whatever the cursor is on (a card with nothing, or a
 * rate that follows the tempo: nothing); MENU turns = the cursor (the types, an LFO's drawing, the dock's rows, a
 * sequence's steps, the triggers, the links, the +s; on a step the dock shows it, knob 2); MENU press = the next type
 * / the next shape / the dock's next row (the bar's note says so) / a step 5 % up / the link's or trigger's
 * destination (a trigger's when: K3 there) / a new trigger or link; MENU hold = remove the link or trigger; EFX or
 * 1-4 in the bar = another modulator; EXIT, CTRL or ‹ = back where it was opened from (the overview, or the screen
 * that opened it).
 * Touch: a type = that type; a pill: tap = cursor, again = MENU press, drag sideways = a footswitch trigger's when (a
 * link: scrolls the line), hold = remove it; a card: tap = the cursor on the dock with its row, again = its next
 * value, drag sideways = its knob, swipe up / down = the next / previous row; the page pill = the next row; + = add
 * at once; the drawing: a sequence's steps are set where the finger is (tap or drag), an LFO's tap = the next
 * shape, an ADSR's tap plays it (a tap of a trigger).
 * Changes are part of the preset (EDITADO, saved with it) and play at once (ui_ctl_edited: model/modulation.c).
 */
#include "engine/modulators.h"
#include "model/control.h"
#include "model/param_format.h"
#include "platform/sdram.h"
#include "platform/time.h"
#include "ui/footswitch.h"
#include "ui/i18n.h"
#include "ui/images/icons.h"
#include "ui/theme.h"
#include "ui/ui_internal.h"
#include "ui/widgets/block_pills.h"
#include "ui/widgets/card_row.h"
#include "ui/widgets/dock.h"
#include "ui/widgets/mod_graph.h"
#include "ui/widgets/segs.h"
#include "ui/widgets/top_bar.h"
#include <string.h>
#include "ui/sdram_code.h"           /* last: this screen runs from SDRAM */

#define AVAIL        (UI_W - 2 * UI_GUTTER)
#define DOCK_Y       (UI_H - UI_DOCK_H)
#define BOTTOM       (DOCK_Y - 8)                   /* the views end 8 px over the dock (the boards') */
#define RING         2                              /* the cursor's white ring: a border, the content inside it */
#define DRAG_PX      24
#define LH_12        14                             /* the labels' line as laid out (font_label_14's own: 16) */
#define LH_14        17                             /* the body text's (font_body_16's own: 18) */
#define LH_20        27                             /* font_value_20's line, 5 px */
/* the overview's cards */
#define OV_Y         (UI_TOPBAR_H + 2)
#define OV_GAP       8
#define OV_W         ((AVAIL - OV_GAP) / 2)
#define OV_H         ((UI_H - 8 - OV_Y - OV_GAP) / 2)
#define OV_PAD       10
#define OV_BASE      28                             /* the header's baseline */
#define OV_GRAPH_Y   41
#define OV_GRAPH_H   40
#define OV_MOVES_Y   83
/* a modulator */
#define SEG_Y        (UI_TOPBAR_H + 2)
#define SEG_H        30
#define PANEL_Y      (SEG_Y + SEG_H + UI_GAP)
#define STRIP_H      30
#define STRIP_Y      (BOTTOM - STRIP_H)
#define NEXT_Y       (DOCK_Y - UI_GAP - CARD_ROW_H)  /* an ADSR's next row */
#define STRIP_Y_ADSR (NEXT_Y - UI_GAP - STRIP_H)
#define PANEL_H      (STRIP_Y - UI_GAP - PANEL_Y)
#define PANEL_H_ADSR (STRIP_Y_ADSR - UI_GAP - PANEL_Y)
#define IN_PAD       10                             /* the panel's texts and drawing in from its sides */
#define CAP_Y        6
#define NOW_W        44                             /* room kept for the value now */
#define ITEMS        CONTROL_MAX                    /* the line's pills: triggers, then links (a table's entries) */
#define PILL_MIN     64                             /* the narrowest pill */
#define POOL         8                              /* pill objects: the most the line shows at once, bound to them */
#define PILL_PAD     11
#define PILL_IN      6                              /* between a pill's name and the rest */
#define TRACK_IN     12                             /* the hold bar's track in from a pill's ends */
#define ITEM_GAP     8
#define GROUP_GAP    22
#define STRIP_X0     2
#define NAME_MAX     150
#define REST_MAX     200
#define ROWS_MAX     4
#define STOPS_MAX    (2 + ROWS_MAX + MOD_STEPS + ITEMS + 2)   /* types, shape, the dock's rows, steps, items, the +s */

/* a window as wide as the line shows whole pills (PILL_MIN + a gap each) and one cut at each end */
_Static_assert(POOL >= AVAIL / (PILL_MIN + ITEM_GAP) + 2, "the pill pool must cover the line's window");

enum mod_field { MF_TYPE, MF_SHAPE, MF_SYNC, MF_RATE, MF_PHASE, MF_SENS, MF_ATTACK, MF_RELEASE, MF_STEPS, MF_GLIDE,
                 MF_TRIG, MF_CURVE_A, MF_DECAY, MF_CURVE_D, MF_SUSTAIN, MF_HOLD, MF_CURVE_R, MF_RETRIG,
                 MF_PICK,                   /* an ADSR's pick level (PICK mode) */
                 MF_STEP_AT,                /* a sequence's step the cursor was last on (s.step_at) */
                 MF_STEP };                 /* MF_STEP + i: step i */

/* where the MENU knob's cursor stands: what it is and which (a dock's row, a step, a table index). K_SET is no
   stop: knob() turning a setting (id: its field) */
enum stop_kind { K_TYPE, K_SHAPE, K_ROW, K_STEP, K_TRIG, K_ADD_TRIG, K_LINK, K_ADD_LINK, K_SET };
struct stop {
    uint8_t kind, id;
};

enum view { V_OVERVIEW, V_MOD };

struct card {
    lv_obj_t *box, *num, *type, *sum, *moves;
    struct mod_graph graph;
};

struct pill {
    lv_obj_t *box, *name, *rest, *track;
};

static struct {
    lv_obj_t *ov, *det;                     /* the two views */
    struct card card[MOD_COUNT];
    struct segs types;
    lv_obj_t *panel, *caption, *now, *hint;
    struct mod_graph graph;
    lv_obj_t *strip, *line, *starts, *moves, *add[2], *wait, *wait_text;
    struct pill pill[POOL];                 /* item i shows on pill i % POOL while in the line's window */
    int8_t bound[POOL];                     /* the item a pill shows, -1 = none (hidden) */
    struct dock dock;
    struct card_row next;
    struct block_pills page;                /* only its page pill: a sequence's second row */
    int view, mod, ov_cur;
    int from_ov;                            /* the modulator was opened from the overview: EXIT goes back to it */
    int8_t fields[ROWS_MAX][3];             /* the settings, three a row (-1 = none): knobs 1-3 */
    int nrows, row;                         /* row: the one on the dock */
    int step_at;                            /* a sequence's step on its second row's card */
    uint8_t trigs[ITEMS], links[ITEMS];     /* table entries: an ADSR's triggers (CA_MOD), the modulator's links */
    int ntrigs, nlinks;
    struct stop stops[STOPS_MAX];
    int nstops;
    struct stop at;                         /* the cursor */
    int follow;                             /* the cursor moved: the line scrolls to it */
    int scroll, drag_scroll, drag_start, strip_w, strip_total;
    /* the line laid out: each item's pill (x, width, its name's and the rest's widths), the labels and the +s */
    int16_t pill_x[ITEMS], pill_w[ITEMS], name_w[ITEMS], rest_w[ITEMS];
    int16_t label_x[2], add_x[2], add_w[2];   /* 0: Starts with / + trigger, 1: Moves / + link */
    uint32_t last_tick;
} s SDRAM_BSS;

static const uint16_t kind_names[MOD_TYPES] = { MSG_MODS_KIND_OFF, MSG_MODS_KIND_LFO, MSG_MODS_KIND_ENV,
                                                MSG_MODS_KIND_SEQ, MSG_MODS_KIND_ADSR };
static const uint16_t form_names[MS_SHAPES] = {
    MSG_MODS_FORM_SINE, MSG_MODS_FORM_TRIANGLE, MSG_MODS_FORM_SQUARE, MSG_MODS_FORM_SAW_UP, MSG_MODS_FORM_SAW_DOWN,
    MSG_MODS_FORM_RANDOM, MSG_MODS_FORM_SMOOTH,
};
static const uint16_t mode_names[MT_COUNT] = { MSG_MODS_MODE_HOLD, MSG_MODS_MODE_LATCH, MSG_MODS_MODE_SHOT,
                                               MSG_MODS_MODE_PICK };

static struct preset_mod *mod_of(struct ui_ctx *ui, int i)
{
    return &ui->rig->preset.mods.m[i & 3];
}

static struct preset_mod *the_mod(struct ui_ctx *ui)
{
    return mod_of(ui, s.mod);
}

static struct preset_controls *table(struct ui_ctx *ui)
{
    return ui_ctl_table(ui);
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int mini(int a, int b)
{
    return a < b ? a : b;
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

static int same(struct stop a, struct stop b)
{
    return a.kind == b.kind && a.id == b.id;
}

static struct stop stop_of(int kind, int id)
{
    return (struct stop){ (uint8_t)kind, (uint8_t)id };
}

/* ---------------------------------------------------------------- settings and stops */

/* a rate that follows the tempo: its card is grey (shows the division) and its knob turns nothing */
static int quiet_field(const struct preset_mod *m, int f)
{
    return f == MF_RATE && m->sync;
}

static void set_rows(const struct preset_mod *m)
{
    static const int8_t lfo[1][3] = { { MF_RATE, MF_SYNC, MF_PHASE } };
    static const int8_t env[1][3] = { { MF_SENS, MF_ATTACK, MF_RELEASE } };
    static const int8_t seq[2][3] = { { MF_RATE, MF_STEPS, MF_GLIDE }, { MF_SYNC, MF_STEP_AT, -1 } };
    static const int8_t adsr[4][3] = { { MF_ATTACK, MF_DECAY, MF_SUSTAIN }, { MF_RELEASE, MF_TRIG, MF_RETRIG },
                                       { MF_CURVE_A, MF_CURVE_D, MF_CURVE_R }, { MF_PICK, MF_HOLD, -1 } };
    const int8_t (*rows)[3] = 0;
    int n = 0;
    switch (m->type) {
    case MOD_LFO:  rows = lfo; n = 1; break;
    case MOD_ENV:  rows = env; n = 1; break;
    case MOD_SEQ:  rows = seq; n = 2; break;
    case MOD_ADSR: rows = adsr; n = m->trig == MT_SHOT || m->trig == MT_PICK ? 4 : 3; break;
    default:       break;
    }
    if (n)
        memcpy(s.fields, rows, (size_t)n * 3);
    if (m->type == MOD_ADSR && m->trig == MT_SHOT) {    /* a one shot's hold time; a pick's level too */
        s.fields[3][0] = MF_HOLD;
        s.fields[3][1] = -1;
    }
    s.nrows = n;
}

static void add_stop(int kind, int id)
{
    if (s.nstops < STOPS_MAX)
        s.stops[s.nstops++] = stop_of(kind, id);
}

static int stop_index(struct stop a)
{
    for (int i = 0; i < s.nstops; i++)
        if (same(s.stops[i], a))
            return i;
    return -1;
}

static int row_of(int field)
{
    for (int r = 0; r < s.nrows; r++)
        for (int k = 0; k < 3; k++)
            if (s.fields[r][k] == field)
                return r;
    return -1;
}

/* the settings, triggers and links of the modulator shown, and the cursor's stops along them */
static void collect(struct ui_ctx *ui)
{
    const struct preset_mod *m = the_mod(ui);
    int adsr = m->type == MOD_ADSR, steps = m->steps >= 1 && m->steps <= MOD_STEPS ? m->steps : 1;
    set_rows(m);
    const struct preset_controls *c = table(ui);
    s.ntrigs = s.nlinks = 0;
    for (int i = 0; adsr && i < c->count && i < ITEMS; i++)        /* every one: the line is as long as needed */
        if (c->c[i].action == CA_MOD && c->c[i].arg == s.mod && !CK_IS_MOD(c->c[i].key))
            s.trigs[s.ntrigs++] = (uint8_t)i;
    for (int i = 0; i < c->count && i < ITEMS; i++)
        if (c->c[i].key == CK_MOD1 + s.mod)
            s.links[s.nlinks++] = (uint8_t)i;

    s.nstops = 0;
    add_stop(K_TYPE, 0);
    if (m->type == MOD_LFO)
        add_stop(K_SHAPE, 0);
    for (int r = 0; r < s.nrows; r++)                /* the dock: a row at a time, knobs 1-3 on its cards */
        add_stop(K_ROW, r);
    for (int i = 0; m->type == MOD_SEQ && i < steps; i++)
        add_stop(K_STEP, i);
    for (int k = 0; k < s.ntrigs; k++)
        add_stop(K_TRIG, s.trigs[k]);
    if (adsr)
        add_stop(K_ADD_TRIG, 0);
    for (int k = 0; k < s.nlinks; k++)
        add_stop(K_LINK, s.links[k]);
    add_stop(K_ADD_LINK, 0);

    if (s.step_at >= steps)
        s.step_at = steps - 1;
    if (stop_index(s.at) < 0) {             /* gone: the + of its kind, the last step or row, else the types */
        if (s.at.kind == K_LINK)
            s.at = stop_of(K_ADD_LINK, 0);
        else if (s.at.kind == K_TRIG && adsr)
            s.at = stop_of(K_ADD_TRIG, 0);
        else if (s.at.kind == K_STEP && m->type == MOD_SEQ)
            s.at = stop_of(K_STEP, steps - 1);
        else if (s.at.kind == K_ROW && s.nrows)
            s.at = stop_of(K_ROW, s.nrows - 1);
        else
            s.at = stop_of(K_TYPE, 0);
    }
    if (s.at.kind == K_ROW)                 /* the dock shows the cursor's row; a step's, on a step */
        s.row = s.at.id;
    if (s.at.kind == K_STEP && row_of(MF_STEP_AT) >= 0)
        s.row = row_of(MF_STEP_AT);
    if (s.row >= s.nrows)
        s.row = s.nrows > 0 ? s.nrows - 1 : 0;
}

/* the line's item i: trigger i, then link i - ntrigs */
static struct stop item_stop(int i)
{
    return i < s.ntrigs ? stop_of(K_TRIG, s.trigs[i]) : stop_of(K_LINK, s.links[i - s.ntrigs]);
}

static void cursor_to(struct stop a)
{
    s.at = a;
    s.follow = 1;
    if (a.kind == K_ROW)
        s.row = a.id;
    if (a.kind == K_STEP) {                 /* the step on its card: the dock shows that row */
        s.step_at = a.id;
        if (row_of(MF_STEP_AT) >= 0)
            s.row = row_of(MF_STEP_AT);
    }
}

static void step_cursor(int d)
{
    int i = stop_index(s.at);
    cursor_to(s.stops[clampi((i < 0 ? 0 : i) + d, 0, s.nstops - 1)]);
}

/* another row on the dock; a cursor on the dock (or on a step, the row left) goes along */
static void to_row(struct ui_ctx *ui, int r)
{
    if (r < 0 || r >= s.nrows || r == s.row)
        return;
    s.row = r;
    if (s.at.kind == K_ROW || s.at.kind == K_STEP)
        s.at = stop_of(K_ROW, r);
    ui->rev++;
}

/* ---------------------------------------------------------------- changes */

static void edited(struct ui_ctx *ui)
{
    ui_ctl_edited(ui);
}

/* a time in ms d steps on (finer when short) */
static int step_ms(int ms, int d, int lo, int hi)
{
    for (; d > 0; d--)
        ms += ms < 20 ? 1 : ms < 100 ? 5 : ms < 500 ? 10 : ms < 5000 ? 50 : 250;
    for (; d < 0; d++)
        ms -= ms <= 20 ? 1 : ms <= 100 ? 5 : ms <= 500 ? 10 : ms <= 5000 ? 50 : 250;
    return clampi(ms, lo, hi);
}

static int adsr_ms(int ms, int d)
{
    return step_ms(ms, d, 0, MOD_ADSR_MS);
}

static void mod_knob(struct ui_ctx *ui, int field, int d)
{
    struct preset_mod *m = the_mod(ui);
    if (field == MF_TYPE) {
        int t = clampi(m->type + d, MOD_OFF, MOD_TYPES - 1);
        if (t != m->type && m->type == MOD_OFF) {
            preset_mod_default(m, t);
        } else if (t == MOD_ADSR && m->type != MOD_ADSR) {  /* the times the envelope left: the ADSR's own */
            struct preset_mod a;
            preset_mod_default(&a, MOD_ADSR);
            m->attack = a.attack;
            m->release = a.release;
        } else if (t == MOD_ENV) {                          /* an ADSR's times may be out of the envelope's range */
            m->attack = (uint16_t)clampi(m->attack, 1, 2000);
            m->release = (uint16_t)clampi(m->release, 10, 5000);
        }
        m->type = (uint8_t)t;
    } else if (field == MF_SHAPE) {
        m->shape = (uint8_t)(((m->shape + d) % MS_SHAPES + MS_SHAPES) % MS_SHAPES);
    } else if (field == MF_SYNC) {
        m->sync = (uint8_t)clampi(m->sync + d, 0, 11);
    } else if (field == MF_RATE) {
        int c = (int)(m->rate * 100.0f + 0.5f);     /* hundredths of a Hz */
        for (; d > 0; d--)
            c += c < 100 ? 5 : c < 500 ? 10 : c < 1000 ? 50 : 100;
        for (; d < 0; d++)
            c -= c <= 100 ? 5 : c <= 500 ? 10 : c <= 1000 ? 50 : 100;
        m->rate = (float)clampi(c, 5, 2000) * 0.01f;
    } else if (field == MF_PHASE) {
        m->phase = (uint8_t)clampi(m->phase + 5 * d, 0, 95);
    } else if (field == MF_SENS) {
        m->sens = (int8_t)clampi(m->sens + d, -20, 40);
    } else if (field == MF_ATTACK) {
        m->attack = (uint16_t)(m->type == MOD_ADSR ? adsr_ms(m->attack, d) : step_ms(m->attack, d, 1, 2000));
    } else if (field == MF_RELEASE) {
        m->release = (uint16_t)(m->type == MOD_ADSR ? adsr_ms(m->release, d) : step_ms(m->release, d, 10, 5000));
    } else if (field == MF_DECAY) {
        m->decay = (uint16_t)adsr_ms(m->decay, d);
    } else if (field == MF_HOLD) {
        m->hold = (uint16_t)adsr_ms(m->hold, d);
    } else if (field == MF_TRIG) {
        m->trig = (uint8_t)(((m->trig + d) % MT_COUNT + MT_COUNT) % MT_COUNT);
    } else if (field == MF_CURVE_A || field == MF_CURVE_D || field == MF_CURVE_R) {
        int8_t *c = &m->curve[field == MF_CURVE_A ? 0 : field == MF_CURVE_D ? 1 : 2];
        *c = (int8_t)clampi(*c + 5 * d, -100, 100);
    } else if (field == MF_SUSTAIN) {
        m->sustain = (uint8_t)clampi(m->sustain + 5 * d, 0, 100);
    } else if (field == MF_RETRIG) {
        if (d & 1)
            m->retrig = !m->retrig;
    } else if (field == MF_PICK) {
        m->thresh = (int8_t)clampi(m->thresh + d, MOD_DB_MIN, 0);
    } else if (field == MF_STEPS) {
        m->steps = (uint8_t)clampi(m->steps + d, 1, MOD_STEPS);
    } else if (field == MF_GLIDE) {
        m->glide = (uint8_t)clampi(m->glide + 5 * d, 0, 100);
    } else if (field == MF_STEP_AT || (field >= MF_STEP && field < MF_STEP + MOD_STEPS)) {
        uint8_t *v = &m->step[field == MF_STEP_AT ? s.step_at % MOD_STEPS : field - MF_STEP];
        *v = (uint8_t)clampi(*v + 5 * d, 0, 100);
    }
}

static void learned(struct ui_ctx *ui, int key, int hold);

/* modulator `mod` shown, the cursor on its types; a trigger one was waiting for is not waited for any more */
static void choose(struct ui_ctx *ui, int mod)
{
    if (ui->learned == learned)
        ui_learn(0);
    s.mod = ((mod % MOD_COUNT) + MOD_COUNT) % MOD_COUNT;
    s.at = stop_of(K_TYPE, 0);
    s.row = 0;
    s.step_at = 0;
    s.scroll = 0;
    mod_graph_set_mod(&s.graph, s.mod);
    collect(ui);
    ui->rev++;
}

static void pick(int i)
{
    if (i != s.mod)                                 /* the one shown: nothing moves */
        choose(ui_context(), i);
}

/* a footswitch trigger's when: while down (the gate), press, long press (taps) */
static void trig_when(struct ui_ctx *ui, int i, int d)
{
    struct control *l = &table(ui)->c[i];
    if (l->key >= CK_KEYS || (l->flags & CF_ALT))
        return;
    static const uint8_t order[3] = { CW_MOMENT, CW_PRESS, CW_HOLD };
    int at = l->when == CW_PRESS ? 1 : l->when == CW_HOLD ? 2 : 0;
    l->when = order[((at + d) % 3 + 3) % 3];
    edited(ui);
}

static int turns_when(struct ui_ctx *ui, int i)
{
    const struct control *l = &table(ui)->c[i];
    return l->key < CK_KEYS && !(l->flags & CF_ALT);
}

/* knob 1 at stop a */
static void knob(struct ui_ctx *ui, struct stop a, int d)
{
    struct preset_mod *m = the_mod(ui);
    int type = m->type;
    switch (a.kind) {
    case K_TYPE:  mod_knob(ui, MF_TYPE, d); break;
    case K_SHAPE: mod_knob(ui, MF_SHAPE, d); break;
    case K_SET:   mod_knob(ui, a.id, d); break;
    case K_STEP:  mod_knob(ui, MF_STEP + a.id, d); break;
    case K_TRIG:  trig_when(ui, a.id, d); return;
    default:      return;
    }
    if (m->type != type) {
        s.row = 0;
        if (ui->learned == learned)                 /* no longer an ADSR: no trigger to wait for */
            ui_learn(0);
    }
    collect(ui);                                    /* a type, sync or mode change shows other settings */
    edited(ui);
}

/* a new link that does nothing yet: the destination screen gives it a parameter, or drops it */
static void add_link(struct ui_ctx *ui)
{
    struct control l = { .key = (uint8_t)(CK_MOD1 + s.mod), .modes = CM_ALL, .when = CW_PRESS, .action = CA_FN,
                         .slot = -1, .arg = FSF_NONE };
    if (preset_control_add(table(ui), &l) != 0) {   /* the table is full (CONTROL_MAX, every key's links) */
        ui_toast(T(MSG_COMMON_TABLE_FULL));
        return;
    }
    cursor_to(stop_of(K_LINK, table(ui)->count - 1));
    collect(ui);
    ui_target(table(ui)->count - 1, 1);
}

/* the link or trigger under the cursor; the cursor keeps its place in the stops */
static void remove_at(struct ui_ctx *ui)
{
    if (s.at.kind != K_LINK && s.at.kind != K_TRIG)
        return;
    int was = stop_index(s.at), trig = s.at.kind == K_TRIG;
    preset_control_remove(table(ui), s.at.id);
    collect(ui);
    if (was >= 0)
        cursor_to(s.stops[clampi(was, 0, s.nstops - 1)]);
    ui_toast(T(trig ? MSG_MODS_TOAST_TRIGGER_GONE : MSG_MODS_TOAST_LINK_GONE));
    edited(ui);
}

/* + (Starts with): the footswitch, toe switch or MIDI CC the player uses next triggers the ADSR. A footswitch holds
   its gate while down (in the footswitch mode now; a press on an ALTERNADO key), the rest tap it (every mode). */
static void learned(struct ui_ctx *ui, int key, int hold)
{
    (void)hold;
    ui->rev++;                              /* the wait is over whatever came: "Waiting..." is the + again */
    if (the_mod(ui)->type != MOD_ADSR)
        return;
    if (CK_IS_PEDAL(key)) {
        ui_toast(T(MSG_MODS_TOAST_PEDAL));
        return;
    }
    if (!CK_VALID(key) || CK_IS_MOD(key))
        return;
    int mode = footswitch_mode_bit(ui);
    int modes = key >= CK_TOE ? CM_ALL : mode;
    const struct preset_controls *c = table(ui);
    for (int k = 0; k < s.ntrigs; k++)
        if (c->c[s.trigs[k]].key == key && (c->c[s.trigs[k]].modes & modes)) {
            cursor_to(stop_of(K_TRIG, s.trigs[k]));
            ui_toast(T(MSG_MODS_TOAST_HAS));
            ui->rev++;
            return;
        }
    int alt = key < CK_KEYS && control_edit_alternate(ui->rig, c, key, mode);
    struct control l = { .key = (uint8_t)key, .modes = (uint8_t)modes,
                         .when = (uint8_t)(key < CK_KEYS && !alt ? CW_MOMENT : CW_PRESS), .action = CA_MOD,
                         .slot = -1, .arg = (uint8_t)s.mod };
    /* a key whose press runs from the global table (scene mode's A = scene 1...): the trigger joins those links,
       it does not take their place (they are copied in: the table must hold them too) */
    if (control_own_group(ui->rig, key, modes, 0, 0) != 0 || preset_control_add(table(ui), &l) != 0) {
        ui_toast(T(MSG_COMMON_TABLE_FULL));
        return;
    }
    cursor_to(stop_of(K_TRIG, table(ui)->count - 1));
    collect(ui);
    edited(ui);
}

static void add_trigger(struct ui_ctx *ui)
{
    if (ui->learned == learned) {
        ui_learn(0);
    } else {
        ui_learn(learned);
        ui_toast(T(MSG_MODS_TOAST_LEARN));
    }
    ui->rev++;
}

/* MENU press, or a second tap: the next type or shape, the dock's next row, a trigger's or link's destination
   (scr_target.c: a trigger's when on its K3), a new trigger or link; a step: 5 % up */
static void activate(struct ui_ctx *ui)
{
    int type = the_mod(ui)->type;
    switch (s.at.kind) {
    case K_TRIG:
    case K_LINK:     ui_target(s.at.id, 0); break;
    case K_ADD_TRIG: add_trigger(ui); break;
    case K_ADD_LINK: add_link(ui); break;
    case K_TYPE:     knob(ui, s.at, type == MOD_TYPES - 1 ? -type : 1); break;   /* round to Off */
    case K_ROW:      to_row(ui, s.nrows ? (s.row + 1) % s.nrows : 0); break;
    default:         knob(ui, s.at, 1); break;
    }
}

/* a modulator; from_overview: EXIT goes back to the overview (else to the screen that opened it) */
static void open_mod(struct ui_ctx *ui, int mod, int from_overview)
{
    s.view = V_MOD;
    s.from_ov = from_overview;
    choose(ui, mod);
}

static void to_overview(struct ui_ctx *ui)
{
    if (ui->learned == learned)
        ui_learn(0);
    s.view = V_OVERVIEW;
    s.ov_cur = s.mod;
    ui->rev++;
}

/* ---------------------------------------------------------------- text */

static void rate_text(const struct preset_mod *m, char *out, unsigned size)
{
    int c = (int)(m->rate * 100.0f + 0.5f);
    if (m->sync)
        lv_snprintf(out, size, "%s", param_sync_divisions[(m->sync - 1) % 11]);
    else
        lv_snprintf(out, size, "%d.%02d Hz", c / 100, c % 100);
}

/* "250 ms", "1.25 s" */
static void ms_text(int ms, char *out, unsigned size)
{
    if (ms < 1000)
        lv_snprintf(out, size, "%d ms", ms);
    else
        lv_snprintf(out, size, "%d.%02d s", ms / 1000, ms % 1000 / 10);
}

/* a stage's curve: -100 slow start .. +100 fast start */
static void curve_text(int c, char *out, unsigned size)
{
    if (c)
        lv_snprintf(out, size, "%+d", c);
    else
        lv_snprintf(out, size, "%s", T(MSG_MODS_STRAIGHT));
}

/* a table, not a switch: the compiler's own lookup table for a switch would land in ITCM's constants */
static const uint16_t field_labels[MF_STEP] = {
    [MF_RATE] = MSG_MODS_SET_RATE,       [MF_SYNC] = MSG_MODS_SET_SYNC,         [MF_PHASE] = MSG_MODS_SET_PHASE,
    [MF_SENS] = MSG_MODS_SET_SENS,       [MF_ATTACK] = MSG_MODS_SET_ATTACK,     [MF_RELEASE] = MSG_MODS_SET_RELEASE,
    [MF_STEPS] = MSG_MODS_SET_STEPS,     [MF_GLIDE] = MSG_MODS_SET_GLIDE,       [MF_TRIG] = MSG_MODS_SET_MODE,
    [MF_CURVE_A] = MSG_MODS_SET_CURVE_A, [MF_DECAY] = MSG_MODS_SET_DECAY,       [MF_CURVE_D] = MSG_MODS_SET_CURVE_D,
    [MF_SUSTAIN] = MSG_MODS_SET_SUSTAIN, [MF_HOLD] = MSG_MODS_SET_HOLD,         [MF_CURVE_R] = MSG_MODS_SET_CURVE_R,
    [MF_RETRIG] = MSG_MODS_SET_RETRIG,   [MF_PICK] = MSG_MODS_SET_PICK,
};

/* a card's name: "Step 3" for a sequence's step */
static const char *field_label(int f, char *buf, unsigned size)
{
    if (f == MF_STEP_AT) {
        lv_snprintf(buf, size, T(MSG_MODS_SET_STEP), s.step_at + 1);
        return buf;
    }
    return T(field_labels[f >= 0 && f < MF_STEP_AT ? f : MF_RETRIG]);
}

static void field_value(const struct preset_mod *m, int f, char *out, unsigned size)
{
    switch (f) {
    case MF_RATE:    rate_text(m, out, size); break;
    case MF_SYNC:    lv_snprintf(out, size, "%s", m->sync ? param_sync_divisions[(m->sync - 1) % 11] :
                                                            T(MSG_MODS_SYNC_NO)); break;
    case MF_PHASE:   lv_snprintf(out, size, "%d%%", m->phase); break;
    case MF_SENS:    lv_snprintf(out, size, "%+d dB", m->sens); break;
    case MF_ATTACK:  ms_text(m->attack, out, size); break;
    case MF_RELEASE: ms_text(m->release, out, size); break;
    case MF_DECAY:   ms_text(m->decay, out, size); break;
    case MF_HOLD:    ms_text(m->hold, out, size); break;
    case MF_STEPS:   lv_snprintf(out, size, "%d", m->steps); break;
    case MF_GLIDE:   lv_snprintf(out, size, "%d%%", m->glide); break;
    case MF_SUSTAIN: lv_snprintf(out, size, "%d%%", m->sustain); break;
    case MF_TRIG:    lv_snprintf(out, size, "%s", T(mode_names[m->trig % MT_COUNT])); break;
    case MF_CURVE_A: curve_text(m->curve[0], out, size); break;
    case MF_CURVE_D: curve_text(m->curve[1], out, size); break;
    case MF_CURVE_R: curve_text(m->curve[2], out, size); break;
    case MF_STEP_AT: lv_snprintf(out, size, "%d%%", m->step[s.step_at % MOD_STEPS]); break;
    case MF_PICK:    lv_snprintf(out, size, "%d dB", m->thresh); break;
    default:         lv_snprintf(out, size, "%s", T(m->retrig ? MSG_MODS_RETRIG_ZERO : MSG_MODS_RETRIG_HERE)); break;
    }
}

/* a time's place along the knob's steps (step_ms) */
static int ms_index(int ms)
{
    return ms <= 20 ? ms : ms <= 100 ? 20 + (ms - 20) / 5 : ms <= 500 ? 36 + (ms - 100) / 10 :
           ms <= 5000 ? 76 + (ms - 500) / 50 : 166 + (ms - 5000) / 250;
}

static float ms_frac(int ms, int lo, int hi)
{
    return (float)(ms_index(ms) - ms_index(lo)) / (float)(ms_index(hi) - ms_index(lo));
}

/* the dock's bar: the value along the knob's steps; -1 = a choice, no bar */
static float field_frac(const struct preset_mod *m, int f)
{
    int env = m->type == MOD_ENV, c = (int)(m->rate * 100.0f + 0.5f);
    switch (f) {
    case MF_RATE:    return m->sync ? -1.0f : (float)(c <= 100 ? (c - 5) / 5 : c <= 500 ? 19 + (c - 100) / 10 :
                                                      c <= 1000 ? 59 + (c - 500) / 50 : 69 + (c - 1000) / 100) / 79.0f;
    case MF_PHASE:   return (float)m->phase / 95.0f;
    case MF_SENS:    return (float)(m->sens + 20) / 60.0f;
    case MF_ATTACK:  return env ? ms_frac(m->attack, 1, 2000) : ms_frac(m->attack, 0, MOD_ADSR_MS);
    case MF_RELEASE: return env ? ms_frac(m->release, 10, 5000) : ms_frac(m->release, 0, MOD_ADSR_MS);
    case MF_DECAY:   return ms_frac(m->decay, 0, MOD_ADSR_MS);
    case MF_HOLD:    return ms_frac(m->hold, 0, MOD_ADSR_MS);
    case MF_STEPS:   return (float)(m->steps - 1) / (float)(MOD_STEPS - 1);
    case MF_GLIDE:   return (float)m->glide * 0.01f;
    case MF_SUSTAIN: return (float)m->sustain * 0.01f;
    case MF_CURVE_A: return (float)(m->curve[0] + 100) / 200.0f;
    case MF_CURVE_D: return (float)(m->curve[1] + 100) / 200.0f;
    case MF_CURVE_R: return (float)(m->curve[2] + 100) / 200.0f;
    case MF_STEP_AT: return (float)m->step[s.step_at % MOD_STEPS] * 0.01f;
    case MF_PICK:    return (float)(m->thresh - MOD_DB_MIN) / (float)-MOD_DB_MIN;
    default:         return -1.0f;
    }
}

/* a link's block and the rest ("Flanger", "DEPTH 0 » 100 · slow"); one that moves no parameter: all in name */
static void link_parts(struct ui_ctx *ui, const struct control *l, char *name, unsigned ns, char *rest, unsigned rs)
{
    struct rig_param p;
    rest[0] = 0;
    if (l->action != CA_PARAM || control_param_index(ui->rig, l, &p) < 0) {
        ui_link_text(ui, l, name, ns);
        return;
    }
    char lo[16], hi[16];
    ui_slot_name(ui, l->slot, name, ns);
    param_format(&p.def, l->off, 0, lo, sizeof lo);
    param_format(&p.def, l->on, 0, hi, sizeof hi);
    if (l->curve == CC_SLOW || l->curve == CC_FAST)
        lv_snprintf(rest, rs, "%s %s \xC2\xBB %s \xC2\xB7 %s", p.def.name, lo, hi,
                    T(l->curve == CC_SLOW ? MSG_MODS_CURVE_SLOW : MSG_MODS_CURVE_FAST));
    else
        lv_snprintf(rest, rs, "%s %s \xC2\xBB %s", p.def.name, lo, hi);
}

/* "Moves Flanger DEPTH +2" for modulator mod; "" when it moves nothing */
static void moves_text(struct ui_ctx *ui, int mod, char *out, unsigned size)
{
    const struct preset_controls *c = table(ui);
    int first = -1, n = 0;
    for (int i = 0; i < c->count; i++)
        if (c->c[i].key == CK_MOD1 + mod && n++ == 0)
            first = i;
    out[0] = 0;
    if (first < 0)
        return;
    char what[80], name[32];
    struct rig_param p;
    const struct control *l = &c->c[first];
    if (l->action == CA_PARAM && control_param_index(ui->rig, l, &p) >= 0) {
        ui_slot_name(ui, l->slot, name, sizeof name);
        lv_snprintf(what, sizeof what, "%s %s", name, p.def.name);
    } else {
        ui_link_text(ui, l, what, sizeof what);
    }
    if (n > 1) {
        char more[96];
        lv_snprintf(more, sizeof more, "%s +%d", what, n - 1);
        lv_snprintf(out, size, T(MSG_MODS_MOVES_LINK), more);
    } else {
        lv_snprintf(out, size, T(MSG_MODS_MOVES_LINK), what);
    }
}

/* a trigger: "Switch A", "MIDI CC 80"; the rest: when, and the footswitch mode it is in ("while held · Presets") */
static void trig_name(const struct control *l, char *out, unsigned size)
{
    if (l->key < 4)
        lv_snprintf(out, size, T(MSG_MODS_SWITCH), ui_key_name(l->key));
    else
        lv_snprintf(out, size, "%s", ui_key_name(l->key));
}

static void trig_rest(const struct control *l, char *out, unsigned size)
{
    static const uint16_t whens[3] = { MSG_MODS_WHEN_PRESS, MSG_MODS_WHEN_HOLD, MSG_MODS_WHEN_MOMENT };
    const char *when = l->key < CK_KEYS ? T(whens[l->when % 3]) : "";
    const char *mode = "";
    if (l->key < CK_TOE && l->modes != CM_ALL)
        mode = T(l->modes & CM_STOMP ? MSG_TOP_PILL_STOMP : l->modes & CM_SCENE ? MSG_TOP_PILL_SCENES :
                                                                                MSG_TOP_PILL_PRESET);
    if (CONTROL_EXACT(l))                           /* a MIDI CC's link for one value: a tap at it */
        lv_snprintf(out, size, "= %d", l->curve);
    else
        lv_snprintf(out, size, "%s%s%s", when, when[0] && mode[0] ? " \xC2\xB7 " : "", mode);
}

/* ---------------------------------------------------------------- the drawing */

/* the drawing's step under the finger set to its height */
static void graph_step(struct ui_ctx *ui, const struct gesture *g)
{
    struct preset_mod *m = the_mod(ui);
    int i = mod_graph_step_at(&s.graph, g->x), pc = mod_graph_value_at(&s.graph, g->y);
    if (i < 0 || (m->step[i] == pc && g->kind != GESTURE_TAP))
        return;
    m->step[i] = (uint8_t)pc;
    cursor_to(stop_of(K_STEP, i));                  /* its step ringed */
    edited(ui);
}

/* ---------------------------------------------------------------- touch */

static void on_card(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        open_mod(ui, g->tag, 1);
}

static void on_type(struct ui_ctx *ui, const struct gesture *g)
{
    int t = g->tag - the_mod(ui)->type;
    if (g->kind == GESTURE_TAP && t)
        knob(ui, stop_of(K_TYPE, 0), t);
}

static void on_panel(struct ui_ctx *ui, const struct gesture *g)
{
    const struct preset_mod *m = the_mod(ui);
    if (m->type == MOD_SEQ && (g->kind == GESTURE_TAP || g->kind == GESTURE_DRAG))
        graph_step(ui, g);
    else if (m->type == MOD_LFO && g->kind == GESTURE_TAP)
        knob(ui, stop_of(K_SHAPE, 0), 1);
    else if (m->type == MOD_ADSR && g->kind == GESTURE_TAP)
        mods_tap(s.mod);                            /* heard as a tap of a trigger */
}

static void bind_window(struct ui_ctx *ui, int all);

/* the line scrolled to x: the pills follow the items into its window */
static void scroll_to(struct ui_ctx *ui, int x)
{
    int max = s.strip_total - s.strip_w;
    s.scroll = clampi(x, 0, max > 0 ? max : 0);
    lv_obj_set_x(s.line, -s.scroll);
    bind_window(ui, 0);
}

/* the line of pills dragged sideways */
static void on_strip(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind != GESTURE_DRAG || g->vertical)
        return;
    if (g->first)
        s.drag_scroll = s.scroll;
    scroll_to(ui, s.drag_scroll - g->dx);
}

/* a sideways drag: the cursor to `at`, then what a turns (a trigger's when, a card's setting) a step each DRAG_PX */
static void drag_knob(struct ui_ctx *ui, const struct gesture *g, struct stop at, struct stop a)
{
    if (g->first) {
        s.drag_start = 0;
        if (!same(s.at, at)) {
            cursor_to(at);
            ui->rev++;
        }
    }
    int steps = g->dx / DRAG_PX;
    if (steps != s.drag_start) {
        knob(ui, a, steps - s.drag_start);
        s.drag_start = steps;
    }
}

/* tap = the cursor there, again = MENU press */
static void tap_at(struct ui_ctx *ui, struct stop a)
{
    if (same(s.at, a)) {
        activate(ui);
        return;
    }
    cursor_to(a);
    ui->rev++;
}

/* a pill: the item bound to it now */
static void on_pill(struct ui_ctx *ui, const struct gesture *g)
{
    int i = s.bound[g->tag % POOL], trig = i < s.ntrigs;
    if (i < 0 || i >= s.ntrigs + s.nlinks) {
        on_strip(ui, g);
        return;
    }
    struct stop a = item_stop(i);
    if (g->kind == GESTURE_TAP) {
        tap_at(ui, a);
    } else if (g->kind == GESTURE_LONG) {
        s.at = a;
        remove_at(ui);
    } else if (trig && turns_when(ui, a.id) && !g->vertical) {
        if (g->kind == GESTURE_DRAG)
            drag_knob(ui, g, a, a);
    } else {
        on_strip(ui, g);
    }
}

static void on_add(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP) {                   /* at once */
        cursor_to(stop_of(g->tag ? K_ADD_LINK : K_ADD_TRIG, 0));
        activate(ui);
        ui->rev++;
    } else {
        on_strip(ui, g);
    }
}

/* a settings card of row `row`, column i: tap = the cursor on the dock with that row, again = the card's next
   value; drag sideways = its knob; swipe up / down = the next / previous row */
static void card_touch(struct ui_ctx *ui, const struct gesture *g, int row, int i)
{
    if (row < 0 || row >= s.nrows)
        return;
    int f = s.fields[row][i], live = f >= 0 && !quiet_field(the_mod(ui), f);
    struct stop dock = stop_of(K_ROW, row);
    if (g->kind == GESTURE_DRAG || g->kind == GESTURE_DRAG_END) {
        if (g->vertical) {
            int d = gesture_swipe_y(g);
            if (d)
                to_row(ui, s.row + (d < 0 ? 1 : -1));
            return;
        }
        if (g->kind == GESTURE_DRAG && live)
            drag_knob(ui, g, dock, stop_of(K_SET, f));
        return;
    }
    if (g->kind != GESTURE_TAP)
        return;
    if (!same(s.at, dock)) {
        cursor_to(dock);
        ui->rev++;
    } else if (live) {
        knob(ui, stop_of(K_SET, f), 1);
    }
}

static void on_dock(struct ui_ctx *ui, const struct gesture *g)
{
    card_touch(ui, g, s.row, g->tag);
}

static void on_next(struct ui_ctx *ui, const struct gesture *g)
{
    card_touch(ui, g, s.nrows ? (s.row + 1) % s.nrows : 0, g->tag);
}

static void on_page(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP && s.nrows > 1)
        to_row(ui, (s.row + 1) % s.nrows);
}

/* ---------------------------------------------------------------- creating */

static lv_obj_t *view_box(lv_obj_t *root)
{
    lv_obj_t *v = theme_box(root, 0, 0, UI_W, UI_H, C_BG);
    lv_obj_set_style_bg_opa(v, LV_OPA_TRANSP, 0);
    return v;
}

/* a box with the cursor's ring as its border (in its ground's colour when off) */
static lv_obj_t *ringed_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg, int radius)
{
    lv_obj_t *o = theme_box(parent, x, y, w, h, bg);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_border_width(o, RING, 0);
    lv_obj_set_style_border_color(o, rgb(bg), 0);
    return o;
}

static void create_overview(struct ui_ctx *ui)
{
    for (int i = 0; i < MOD_COUNT; i++) {
        struct card *c = &s.card[i];
        c->box = ringed_box(s.ov, UI_GUTTER + (i & 1) * (OV_W + OV_GAP), OV_Y + (i >> 1) * (OV_H + OV_GAP), OV_W,
                            OV_H, C_SURFACE, R_CARD);
        gesture_bind(c->box, on_card, i);
        c->num = theme_label(c->box, &font_value_20, C_ACCENT, 0);
        lv_obj_set_pos(c->num, OV_PAD - RING, OV_BASE - (LH_20 - 5) - RING);
        c->type = theme_label(c->box, &font_body_16, C_PRIMARY, 0);
        lv_obj_set_y(c->type, OV_BASE - (LH_14 - 3) - RING);
        c->sum = theme_label(c->box, &font_label_14, C_SECOND, 0);
        theme_one_line(c->sum, 40);
        lv_obj_set_y(c->sum, OV_BASE - (LH_12 - 2) - RING);
        mod_graph_create(&c->graph, c->box, 6 - RING, OV_GRAPH_Y - RING, OV_W - 12, OV_GRAPH_H, ui, i, 4, 1);
        mod_graph_insets(&c->graph, 4, 4, 4);
        c->moves = theme_label(c->box, &font_label_14, C_PRIMARY, 0);
        theme_one_line(c->moves, OV_W - 2 * OV_PAD);
        lv_obj_set_pos(c->moves, OV_PAD - RING, OV_MOVES_Y - RING);
    }
}

static void create_strip(void)
{
    s.strip = theme_box(s.det, UI_GUTTER, STRIP_Y, AVAIL, STRIP_H, C_BG);
    lv_obj_set_style_bg_opa(s.strip, LV_OPA_TRANSP, 0);
    gesture_bind(s.strip, on_strip, 0);
    s.line = theme_box(s.strip, 0, 0, AVAIL, STRIP_H, C_BG);
    lv_obj_set_style_bg_opa(s.line, LV_OPA_TRANSP, 0);
    s.starts = theme_label(s.line, &font_label_14, C_SECOND, 0);
    lv_label_set_text(s.starts, T(MSG_MODS_STARTS));
    lv_obj_set_y(s.starts, (STRIP_H - LH_12) / 2);
    s.moves = theme_label(s.line, &font_label_14, C_SECOND, 0);
    lv_label_set_text(s.moves, T(MSG_MODS_MOVES));
    lv_obj_set_y(s.moves, (STRIP_H - LH_12) / 2);
    for (int i = 0; i < POOL; i++) {
        struct pill *p = &s.pill[i];
        s.bound[i] = -1;
        p->box = ringed_box(s.line, 0, 0, 2 * PILL_PAD, STRIP_H, C_RAISED, R_ROUND);
        /* the hold bar inside the rounded ends */
        p->track = theme_box(p->box, TRACK_IN - RING, STRIP_H - 2 * RING - 3 - 3, 1, 3, C_RAISED);
        lv_obj_set_style_bg_opa(p->track, LV_OPA_TRANSP, 0);
        gesture_bind_hold(p->box, on_pill, i, p->track);
        p->name = theme_label(p->box, &font_body_16, C_PRIMARY, 0);
        theme_one_line(p->name, 10);
        lv_obj_set_pos(p->name, PILL_PAD - RING, (STRIP_H - LH_14) / 2 - RING);
        p->rest = theme_label(p->box, &font_body_16, C_SECOND, 0);
        theme_one_line(p->rest, 10);
        lv_obj_set_y(p->rest, (STRIP_H - LH_14) / 2 - RING);
        lv_obj_add_flag(p->box, LV_OBJ_FLAG_HIDDEN);
    }
    for (int k = 0; k < 2; k++) {
        s.add[k] = ringed_box(s.line, 0, 0, STRIP_H, STRIP_H, C_RAISED, R_ROUND);
        lv_obj_center(theme_icon(s.add[k], icons_15[ICON_PLUS], C_ACCENT));
        gesture_bind(s.add[k], on_add, k);
    }
    s.wait = ringed_box(s.line, 0, 0, STRIP_H, STRIP_H, C_ACCENT_BG, R_ROUND);
    s.wait_text = theme_label(s.wait, &font_body_16, C_ACCENT, 0);
    lv_label_set_text(s.wait_text, T(MSG_MODS_WAITING));
    lv_obj_set_pos(s.wait_text, PILL_PAD - RING, (STRIP_H - LH_14) / 2 - RING);
    lv_obj_set_width(s.wait, 2 * PILL_PAD + text_w(T(MSG_MODS_WAITING), &font_body_16));
    gesture_bind(s.wait, on_add, 0);
    lv_obj_add_flag(s.wait, LV_OBJ_FLAG_HIDDEN);
}

static void create(struct ui_ctx *ui, lv_obj_t *root)
{
    s.ov = view_box(root);
    s.det = view_box(root);
    create_overview(ui);

    segs_create(&s.types, s.det, SEG_Y, SEG_H, &font_label_14, on_type);
    segs_ringed(&s.types);
    s.panel = ringed_box(s.det, UI_GUTTER, PANEL_Y, AVAIL, PANEL_H, C_SUNK, R_CARD);
    gesture_bind(s.panel, on_panel, 0);
    mod_graph_create(&s.graph, s.panel, -RING, -RING, AVAIL, PANEL_H, ui, s.mod, 26, 0);
    mod_graph_insets(&s.graph, IN_PAD, 26, 8);
    s.caption = theme_label(s.panel, &font_label_14, C_SECOND, 0);
    theme_one_line(s.caption, AVAIL - 2 * IN_PAD - NOW_W);
    lv_obj_set_pos(s.caption, IN_PAD - RING, CAP_Y - RING);
    s.now = theme_label(s.panel, &font_label_14, C_PRIMARY, 0);
    lv_obj_set_y(s.now, CAP_Y - RING);
    s.hint = theme_label(s.panel, &font_body_16, C_QUIET, 0);
    lv_obj_set_y(s.hint, (PANEL_H - LH_14) / 2 - RING);
    create_strip();
    block_pills_create(&s.page, s.det, STRIP_Y - (PILLS_H - STRIP_H) / 2);
    block_pills_show(&s.page, 0, 0);
    gesture_bind(s.page.page, on_page, 0);
    card_row_create(&s.next, s.det, NEXT_Y, on_next);
    card_row_show(&s.next, 0);
    dock_create(&s.dock, s.det);
    dock_ringed(&s.dock);
    for (int i = 0; i < DOCK_CELLS; i++)
        gesture_bind(s.dock.cell[i].box, on_dock, i);
    lv_obj_add_flag(s.det, LV_OBJ_FLAG_HIDDEN);
}

/* opened on ui_mods' overview, or its modulator and link; back from the destination screen as it was */
static void enter(struct ui_ctx *ui)
{
    if (ui->mods_mod >= MOD_COUNT) {
        s.view = V_OVERVIEW;
        s.from_ov = 0;
    } else if (ui->mods_mod >= 0) {
        open_mod(ui, ui->mods_mod & 3, 0);
        for (int k = 0; k < s.ntrigs; k++)
            if (s.trigs[k] == ui->mods_link)
                cursor_to(stop_of(K_TRIG, s.trigs[k]));
        for (int k = 0; k < s.nlinks; k++)
            if (s.links[k] == ui->mods_link)
                cursor_to(stop_of(K_LINK, s.links[k]));
    }
    ui->mods_mod = -1;
    ui->mods_link = -1;
}

/* ---------------------------------------------------------------- refreshing */

static void refresh_card(struct ui_ctx *ui, int i)
{
    struct card *c = &s.card[i];
    const struct preset_mod *m = mod_of(ui, i);
    const struct preset_controls *t = table(ui);
    int off = m->type == MOD_OFF;
    char text[112], rate[16];
    lv_snprintf(text, sizeof text, "%d", i + 1);
    theme_set_text(c->num, text);
    theme_set_color(c->num, off ? C_QUIET : C_ACCENT);
    const char *type = T(kind_names[m->type % MOD_TYPES]);
    theme_set_text(c->type, type);
    theme_set_color(c->type, off ? C_QUIET : C_PRIMARY);
    int tx = OV_PAD + text_w(text, &font_value_20) + 6;
    lv_obj_set_x(c->type, tx - RING);

    rate_text(m, rate, sizeof rate);
    text[0] = 0;
    if (m->type == MOD_LFO) {
        lv_snprintf(text, sizeof text, "%s \xC2\xB7 %s", T(form_names[m->shape % MS_SHAPES]), rate);
    } else if (m->type == MOD_ENV) {
        lv_snprintf(text, sizeof text, "%s", T(MSG_MODS_SUM_ENV));
    } else if (m->type == MOD_SEQ) {
        lv_snprintf(text, sizeof text, T(MSG_MODS_SUM_SEQ), m->steps, rate);
    } else if (m->type == MOD_ADSR) {               /* what starts it, else its mode */
        int first = -1, n = 0;
        for (int k = 0; k < t->count; k++)
            if (t->c[k].action == CA_MOD && t->c[k].arg == i && !CK_IS_MOD(t->c[k].key) && n++ == 0)
                first = k;
        if (m->trig == MT_PICK) {                   /* the picks first: they are what plays it */
            lv_snprintf(text, sizeof text, T(MSG_MODS_SUM_ADSR), T(MSG_MODS_PICKS));
        } else if (first >= 0) {
            char name[48], more[64];
            trig_name(&t->c[first], name, sizeof name);
            if (n > 1)
                lv_snprintf(more, sizeof more, "%s +%d", name, n - 1);
            else
                lv_snprintf(more, sizeof more, "%s", name);
            lv_snprintf(text, sizeof text, T(MSG_MODS_SUM_ADSR), more);
        } else {
            lv_snprintf(text, sizeof text, "%s", T(mode_names[m->trig % MT_COUNT]));
        }
    }
    int right = OV_W - OV_PAD, room = right - (tx + text_w(type, &font_body_16) + 8);
    int sw = mini(text_w(text, &font_label_14), room > 0 ? room : 0);
    theme_set_text(c->sum, text);
    lv_obj_set_width(c->sum, sw);
    lv_obj_set_x(c->sum, right - sw - RING);

    moves_text(ui, i, text, sizeof text);
    theme_set_text(c->moves, text[0] ? text : "\xE2\x80\x93");
    theme_set_color(c->moves, text[0] ? C_PRIMARY : C_QUIET);
    theme_set_border(c->box, i == s.ov_cur ? C_PRIMARY : C_SURFACE);
    mod_graph_sync(&c->graph);
}

static void refresh_overview(struct ui_ctx *ui)
{
    top_bar_sub_note(T(MSG_MODS_OVERVIEW), T(MSG_MODS_OVERVIEW_NOTE));
    for (int i = 0; i < MOD_COUNT; i++)
        refresh_card(ui, i);
}

/* the caption, the value now, the hint of a modulator that is off (also every tick) */
static void panel_texts(struct ui_ctx *ui)
{
    const struct preset_mod *m = the_mod(ui);
    char text[112];
    text[0] = 0;
    if (m->type == MOD_LFO) {
        lv_snprintf(text, sizeof text, T(MSG_MODS_CAP_LFO), T(form_names[m->shape % MS_SHAPES]));
    } else if (m->type == MOD_ENV) {
        lv_snprintf(text, sizeof text, "%s", T(MSG_MODS_CAP_ENV));
    } else if (m->type == MOD_SEQ && s.at.kind == K_STEP) {
        lv_snprintf(text, sizeof text, T(MSG_MODS_CAP_STEP), s.at.id + 1, m->step[s.at.id % MOD_STEPS]);
    } else if (m->type == MOD_SEQ) {
        int n = m->steps ? m->steps : 1;
        lv_snprintf(text, sizeof text, T(MSG_MODS_CAP_SEQ), (int)(mods_cycle(s.mod) % (uint32_t)n) + 1, m->steps);
    }
    theme_set_text(s.caption, text);
    show(s.caption, text[0] != 0);
    int shows = m->type == MOD_LFO || m->type == MOD_ENV || m->type == MOD_SEQ;
    show(s.now, shows);
    if (shows) {
        lv_snprintf(text, sizeof text, "%d%%", (int)(mods_value(s.mod) * 100.0f + 0.5f));
        theme_set_text(s.now, text);
        lv_obj_set_x(s.now, AVAIL - IN_PAD - text_w(text, &font_label_14) - RING);
    }
    show(s.hint, m->type == MOD_OFF);
}

/* the settings on the dock, knobs 1-3: the row chosen, every card ringed when the cursor is on the dock; an ADSR's
   next row as small cards; a sequence's page pill */
static void refresh_dock(struct ui_ctx *ui)
{
    const struct preset_mod *m = the_mod(ui);
    char value[40], label[48];
    for (int i = 0; i < DOCK_CELLS; i++) {
        int f = s.nrows ? s.fields[s.row][i] : -1;
        if (f < 0) {
            dock_empty(&s.dock, i);
            dock_ring(&s.dock, i, 0);
            continue;
        }
        field_value(m, f, value, sizeof value);
        dock_set(&s.dock, i, field_label(f, label, sizeof label), "", value, field_frac(m, f), C_ACCENT,
                 quiet_field(m, f));
        dock_ring(&s.dock, i, s.at.kind == K_ROW);  /* the cursor on the dock: its cards ringed, the row's */
    }
    int adsr = m->type == MOD_ADSR;
    card_row_show(&s.next, adsr);
    for (int i = 0; adsr && i < 3; i++) {
        int f = s.fields[(s.row + 1) % s.nrows][i];
        if (f < 0) {
            card_row_set(&s.next, i, 0, "", "");
            continue;
        }
        field_value(m, f, value, sizeof value);
        card_row_set(&s.next, i, field_label(f, label, sizeof label), "", value);
    }
    int right = block_pills_page(&s.page, s.row, m->type == MOD_SEQ ? s.nrows : 1, UI_W - UI_GUTTER);
    s.strip_w = right - UI_GUTTER;
    lv_obj_set_width(s.strip, s.strip_w);
}

/* item i's texts: a trigger's key and when, a link's block and the rest */
static void item_texts(struct ui_ctx *ui, int i, char *name, unsigned ns, char *rest, unsigned rs)
{
    const struct control *l = &table(ui)->c[i < s.ntrigs ? s.trigs[i] : s.links[i - s.ntrigs]];
    if (i < s.ntrigs) {
        trig_name(l, name, ns);
        trig_rest(l, rest, rs);
    } else {
        link_parts(ui, l, name, ns, rest, rs);
    }
}

/* item i laid out at x: its pill's width and its texts' (no object: a pill shows it when in the window) */
static int lay_item(struct ui_ctx *ui, int i, int x)
{
    char name[48], rest[112];
    item_texts(ui, i, name, sizeof name, rest, sizeof rest);
    int nw = mini(text_w(name, &font_body_16), NAME_MAX), rw = rest[0] ? mini(text_w(rest, &font_body_16), REST_MAX) : 0;
    int w = 2 * PILL_PAD + nw + (rw ? PILL_IN + rw : 0);
    s.pill_x[i] = (int16_t)x;
    s.pill_w[i] = (int16_t)(w > PILL_MIN ? w : PILL_MIN);
    s.name_w[i] = (int16_t)nw;
    s.rest_w[i] = (int16_t)rw;
    return x + s.pill_w[i] + ITEM_GAP;
}

/* pill i % POOL shows item i: its texts, place and ring */
static void bind_pill(struct ui_ctx *ui, int i)
{
    struct pill *p = &s.pill[i % POOL];
    char name[48], rest[112];
    int nw = s.name_w[i], rw = s.rest_w[i], w = s.pill_w[i];
    item_texts(ui, i, name, sizeof name, rest, sizeof rest);
    s.bound[i % POOL] = (int8_t)i;
    show(p->box, 1);
    lv_obj_set_x(p->box, s.pill_x[i]);
    lv_obj_set_width(p->box, w);
    theme_set_border(p->box, same(s.at, item_stop(i)) ? C_PRIMARY : C_RAISED);
    theme_set_text(p->name, name);
    lv_obj_set_width(p->name, nw);
    show(p->rest, rw > 0);
    if (rw) {
        theme_set_text(p->rest, rest);
        lv_obj_set_x(p->rest, PILL_PAD - RING + nw + PILL_IN);
        lv_obj_set_width(p->rest, rw);
    }
    lv_obj_set_width(p->track, w - 2 * TRACK_IN);
}

/* the pills on the items in the line's window, whole or cut (item i on pill i % POOL: consecutive items never
   share one); all = those already there too (a refresh), else only a pill whose item changed (a scroll) */
static void bind_window(struct ui_ctx *ui, int all)
{
    int8_t want[POOL];
    memset(want, -1, sizeof want);
    for (int i = 0; i < s.ntrigs + s.nlinks; i++)
        if (s.pill_x[i] + s.pill_w[i] > s.scroll && s.pill_x[i] < s.scroll + s.strip_w)
            want[i % POOL] = (int8_t)i;
    for (int k = 0; k < POOL; k++) {
        if (want[k] < 0) {
            show(s.pill[k].box, 0);
            s.bound[k] = -1;
        } else if (all || s.bound[k] != want[k]) {
            bind_pill(ui, want[k]);
        }
    }
}

/* a + (or the trigger's "Waiting...") of group k at x */
static int place_add(int k, lv_obj_t *o, int x, int ring, uint32_t bg)
{
    int w = (int)lv_obj_get_style_width(o, 0);
    lv_obj_set_x(o, x);
    theme_set_border(o, ring ? C_PRIMARY : bg);
    s.add_x[k] = (int16_t)x;
    s.add_w[k] = (int16_t)w;
    return x + w;
}

/* "Starts with" the triggers +, "Moves" the links +: every item laid out, scrolled to keep the cursor in view when
   it moved, the pills bound to the items in view */
static void refresh_strip(struct ui_ctx *ui)
{
    int adsr = the_mod(ui)->type == MOD_ADSR, learning = ui->learned == learned, x = STRIP_X0;
    show(s.starts, adsr);
    show(s.add[0], adsr && !learning);
    show(s.wait, adsr && learning);
    lv_obj_set_y(s.strip, adsr ? STRIP_Y_ADSR : STRIP_Y);
    if (adsr) {
        s.label_x[0] = (int16_t)x;
        lv_obj_set_x(s.starts, x);
        x += text_w(T(MSG_MODS_STARTS), &font_label_14) + ITEM_GAP;
        for (int k = 0; k < s.ntrigs; k++)
            x = lay_item(ui, k, x);
        x = place_add(0, learning ? s.wait : s.add[0], x, s.at.kind == K_ADD_TRIG, learning ? C_ACCENT_BG : C_RAISED) +
            GROUP_GAP;
    }
    s.label_x[1] = (int16_t)x;
    lv_obj_set_x(s.moves, x);
    x += text_w(T(MSG_MODS_MOVES), &font_label_14) + ITEM_GAP;
    for (int k = 0; k < s.nlinks; k++)
        x = lay_item(ui, s.ntrigs + k, x);
    x = place_add(1, s.add[1], x, s.at.kind == K_ADD_LINK, C_RAISED);
    s.strip_total = x + STRIP_X0;
    lv_obj_set_width(s.line, s.strip_total > s.strip_w ? s.strip_total : s.strip_w);

    /* the cursor's item, left and right: a group's first shows with its label, a + alone too */
    int scroll = s.scroll, lo = -1, hi = -1;
    for (int i = 0; s.follow && i < s.ntrigs + s.nlinks; i++)
        if (same(s.at, item_stop(i))) {
            lo = i == 0 || i == s.ntrigs ? s.label_x[i >= s.ntrigs] : s.pill_x[i];
            hi = s.pill_x[i] + s.pill_w[i];
        }
    if (s.follow && (s.at.kind == K_ADD_TRIG || s.at.kind == K_ADD_LINK)) {
        int k = s.at.kind == K_ADD_LINK, alone = k ? !s.nlinks : !s.ntrigs;
        lo = alone ? s.label_x[k] : s.add_x[k];
        hi = s.add_x[k] + s.add_w[k];
    }
    if (lo >= 0) {
        if (lo - STRIP_X0 < scroll)
            scroll = lo - STRIP_X0;
        if (hi + STRIP_X0 > scroll + s.strip_w)
            scroll = hi + STRIP_X0 - s.strip_w;
    }
    int max = s.strip_total - s.strip_w;
    s.scroll = clampi(scroll, 0, max > 0 ? max : 0);
    lv_obj_set_x(s.line, -s.scroll);
    bind_window(ui, 1);
}

static void refresh_mod(struct ui_ctx *ui)
{
    const struct preset_mod *m = the_mod(ui);
    char title[32], note[112];
    unsigned quiet = 0;
    lv_snprintf(title, sizeof title, T(MSG_MODS_MODULATOR), s.mod + 1);
    if (s.at.kind == K_ROW && s.nrows > 1)          /* the cursor on the dock: what MENU press does there */
        lv_snprintf(note, sizeof note, "%s", T(MSG_EDIT_NEXT_ROW));
    else
        moves_text(ui, s.mod, note, sizeof note);
    top_bar_sub_note(title, note);
    for (int i = 0; i < MOD_COUNT; i++)
        if (mod_of(ui, i)->type == MOD_OFF)
            quiet |= 1u << i;
    top_bar_numbers(MOD_COUNT, s.mod, quiet, pick);

    const char *types[MOD_TYPES];
    for (int t = 0; t < MOD_TYPES; t++)
        types[t] = T(kind_names[t]);
    segs_fill(&s.types, types, MOD_TYPES, 1u << (m->type % MOD_TYPES), 0, UI_GUTTER, AVAIL);
    segs_show(&s.types, 1);
    segs_ring(&s.types, s.at.kind == K_TYPE);

    /* the panel: an ADSR's is low (its settings take a row more); the drawing's insets by type */
    int adsr = m->type == MOD_ADSR, ph = adsr ? PANEL_H_ADSR : PANEL_H;
    int top = adsr ? 8 : 26, bottom = m->type == MOD_SEQ ? 6 : 8;
    if ((int)lv_obj_get_style_height(s.panel, 0) != ph) {
        lv_obj_set_height(s.panel, ph);
        lv_obj_set_height(s.graph.box, ph);
    }
    if (s.graph.top != top || s.graph.bottom != bottom)
        mod_graph_insets(&s.graph, IN_PAD, top, bottom);
    theme_set_border(s.panel, s.at.kind == K_SHAPE ? C_PRIMARY : C_SUNK);
    const char *hint = T(MSG_MODS_CAP_OFF);
    theme_set_text(s.hint, hint);
    lv_obj_set_x(s.hint, (AVAIL - text_w(hint, &font_body_16)) / 2 - RING);
    panel_texts(ui);

    refresh_dock(ui);
    refresh_strip(ui);
    lv_obj_update_layout(s.panel);                  /* the drawing's place for its point */
    int step_card = s.nrows && (s.fields[s.row][1] == MF_STEP_AT);   /* the step on the dock: ringed there too */
    s.graph.outline_step = s.at.kind == K_STEP ? s.at.id : step_card ? s.step_at : -1;
    mod_graph_sync(&s.graph);
}

static void refresh(struct ui_ctx *ui)
{
    collect(ui);
    show(s.ov, s.view == V_OVERVIEW);
    show(s.det, s.view == V_MOD);
    if (s.view == V_OVERVIEW) {
        lv_obj_update_layout(s.ov);
        refresh_overview(ui);
    } else {
        refresh_mod(ui);
    }
    s.follow = 0;
}

/* ---------------------------------------------------------------- controls */

static int input_overview(struct ui_ctx *ui, const struct input_event *ev)
{
    int d = ui_turned(ev, ENC_MENU);
    if (d) {
        s.ov_cur = clampi(s.ov_cur + d, 0, MOD_COUNT - 1);
        ui->rev++;
        return 1;
    }
    if (ui_pressed(ev, BTN_EFX)) {
        s.ov_cur = (s.ov_cur + 1) % MOD_COUNT;
        ui->rev++;
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {                 /* opens on release: the release must not reach the modulator */
        ui_menu_down();
        return 1;
    }
    if (ui_menu_click(ev)) {
        open_mod(ui, s.ov_cur, 1);
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT) || ui_pressed(ev, BTN_CTRL)) {
        ui_back();
        return 1;
    }
    return 0;
}

static int input(struct ui_ctx *ui, const struct input_event *ev)
{
    if (s.view == V_OVERVIEW)
        return input_overview(ui, ev);
    int d = ui_turned(ev, ENC_MENU);
    if (d) {
        step_cursor(d);
        ui->rev++;
        return 1;
    }
    for (int i = 0; i < DOCK_CELLS; i++)            /* knobs 1-3: the dock's cards, whatever the cursor is on */
        if (ev->type == IN_TURN && ev->id == ENC_KNOB1 + i) {
            d = ui_turned(ev, ENC_KNOB1 + i);
            int f = s.nrows ? s.fields[s.row][i] : -1;
            if (d && f >= 0 && !quiet_field(the_mod(ui), f))
                knob(ui, stop_of(K_SET, f), d);
            return 1;
        }
    if (ui_pressed(ev, BTN_MENU)) {                 /* acts on release: held = remove */
        ui_menu_down();
        return 1;
    }
    if (ui_menu_held(ev)) {
        remove_at(ui);
        return 1;
    }
    if (ui_menu_click(ev)) {
        activate(ui);
        return 1;
    }
    if (ui_pressed(ev, BTN_EFX)) {
        choose(ui, s.mod + 1);
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT) || ui_pressed(ev, BTN_CTRL)) {   /* back where it was opened from */
        if (s.from_ov)
            to_overview(ui);
        else
            ui_back();                              /* (leaving the screen stops a learn) */
        return 1;
    }
    return 0;
}

/* 25 times a second: the drawings move (only what moved is redrawn), the value and a sequence's step */
static void tick(struct ui_ctx *ui)
{
    if (time_ms() - s.last_tick < MOD_GRAPH_TICK_MS)
        return;
    s.last_tick = time_ms();
    if (s.view == V_OVERVIEW) {
        for (int i = 0; i < MOD_COUNT; i++)
            mod_graph_tick(&s.card[i].graph);
        return;
    }
    if (the_mod(ui)->type == MOD_OFF)
        return;
    mod_graph_tick(&s.graph);
    panel_texts(ui);
}

const struct screen screen_mods = { create, enter, refresh, input, 0, tick };
