/*
 * Gate SC's own editor (sdk/wvui.h): what the gate hears and what it does with it, as it happens. The edit screen's
 * pills stay on top, "Gate" lit; under them two tabs that sort the block's knobs, and one drawing, the last 4.5
 * seconds with the newest at the right, in two lanes:
 *
 *   on top       how far the block turned the signal down, hanging from the top: the whole lane is the Range (60 dB
 *                when it is more), so a full lane is a closed gate
 *   under it     the level of the key at the block's detector, from -90 to 0 dB, lit while the gate was open and
 *                grey while it was closed, with two lines across: the Threshold, where it opens, and the level 6 dB
 *                under it, where it starts to close. At its right whether it is open now and the key's highest
 *                level of the last half second: the number to set the Threshold over, with nothing played
 *
 *   Level     Threshold, Range, Key
 *   Time      Attack, Hold, Release
 *
 * Controls: MENU turns = the tab, knobs 1-3 = the dock's. Touch: a tab; a drag up or down on the drawing moves the
 * Threshold with the finger, from where it is (a tap sets nothing); the cards of the dock as on the edit screen.
 *
 * No time is drawn from the knobs: what the Attack, the Hold and the Release do is what the lanes show of them
 * (a point is 11.6 ms: an Attack shorter than that is one column).
 *
 * The drawing is the block's status (twenty times a second, live): each time, the points the block made since the
 * last one, counted by the block and not by the calls, so a call that comes late draws them all. A block that
 * gives no status (a slot that does not run) leaves the lines alone.
 */
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#include "blocks/gate_sc_status.h"   /* ... and what this one reads of its block (after it, then) */

_Static_assert(GSC_PARAMS == GATE_SC_EDITOR_PARAMS, "the editor's block: every knob of gate_sc_status.h");

enum { PG_LEVEL, PG_TIME, PAGES };

#define TAB_H    24
#define TAB_GAP  WVUI_GAP
#define TAB_W    ((WVUI_W - 2 * WVUI_GUTTER - (PAGES - 1) * TAB_GAP) / PAGES)
#define TAB_RING 2
#define CARD_Y   (TAB_H + WVUI_GAP)
#define CARD_W   (WVUI_W - 2 * WVUI_GUTTER)
#define CARD_H   98
#define TR_N     384                            /* the trace's points, a pixel each */
#define TR_H     84
#define TR_IN_X  8
#define TR_IN_Y  ((CARD_H - TR_H) / 2)
#define TR_W     (CARD_W - 2 * TR_IN_X)
#define SIDE_X   (TR_N + 4)                     /* the words at the trace's right */
#define SIDE_W   (TR_W - SIDE_X)
#define GR_H     22                             /* the reduction's lane, from the top */
#define LV_H     58                             /* the level's lane, on the bottom */
#define DB_SPAN  90                             /* ... which is this many dB, up to full scale */
#define DEPTH_LO 6                              /* the reduction's lane: the Range, between these */
#define DEPTH_HI 60
#define READ_N   43                             /* the number: over this many points (half a second) */

struct gate_ui {
    wvui_obj *tab[PAGES], *tab_text[PAGES], *trace;
    int8_t page;
    uint8_t live;                               /* the block gives its status */
    uint8_t drawn;                              /* the lines are computed */
    uint8_t grab;                               /* a drag has the Threshold */
    uint8_t now_open;                           /* the newest point: the gate open */
    uint8_t high;                               /* the key's highest of the last half second, dB under 0 */
    uint8_t thr_h, close_h;                     /* the two lines' heights in the level's lane */
    uint8_t depth;                              /* the reduction's lane: dB from its top to its bottom */
    uint32_t seen;                              /* the block's count of points when last looked at */
    float key[2];                               /* what the lines were computed for */
    float start_thr;                            /* a drag: the Threshold when it began */
    /* the trace: the block's points, the newest last, and their heights as drawn */
    uint8_t level[TR_N], reduce[TR_N];
    uint8_t lit[TR_N], shut[TR_N], gr[TR_N];
};

/* the words, each a constant with a name and a length of its own: a text written where it is used, or one that is
   the same as a text of another file, goes to the firmware's own memory, not with the rest of this file */
static const char W_LEVEL[8] = "Level";
static const char W_TIME[8] = "Time";
static const char W_OPEN[8] = "Open";
static const char W_CLOSED[8] = "Closed";
static const char W_KEY[8] = "Key";
static const char W_DB[4] = "dB";
static const char W_DASH[4] = "-";
static const char W_ZERO[4] = "0";
static const char F_UNDER[8] = "-%d";
static const char W_IDLE0[32] = "The gate shows here";
static const char W_IDLE1[32] = "as the block plays";

static const char *const TAB[PAGES] = { W_LEVEL, W_TIME };
static const int8_t KNOB[PAGES][WVUI_KNOBS] = {
    { GSC_THRESHOLD, GSC_RANGE, GSC_KEY },
    { GSC_ATTACK, GSC_HOLD, GSC_RELEASE },
};
static const uint8_t LOOK[PAGES][WVUI_KNOBS] = {
    { WVUI_VALUE, WVUI_VALUE, WVUI_OPTIONS },
    { WVUI_VALUE, WVUI_VALUE, WVUI_VALUE },
};
/* the tab of each knob (rows of three on the edit screen: Threshold Range Attack, Hold Release Key) */
static const int8_t PAGE_OF[GSC_PARAMS] = { PG_LEVEL, PG_LEVEL, PG_TIME, PG_TIME, PG_TIME, PG_LEVEL };

_Static_assert(GSC_THRESHOLD == 0 && GSC_RANGE == 1 && GSC_ATTACK == 2 && GSC_HOLD == 3 && GSC_RELEASE == 4 &&
               GSC_KEY == 5, "PAGE_OF: the block's knobs in this order");

/* ---------------------------------------------------------------- the sums */

/* a level `db` under full scale in the level's lane, from its bottom */
static int lane_at(float db)
{
    const float h = ((float)DB_SPAN - db) * ((float)LV_H / (float)DB_SPAN);
    return (int)(h < 0.0f ? 0.0f : h > (float)LV_H ? (float)LV_H : h + 0.5f);
}

/* the two lines and the reduction's depth, when the knobs that make them changed; 1 = computed again */
static int compute(struct gate_ui *s, float thr, float range)
{
    if (s->drawn && thr == s->key[0] && range == s->key[1])
        return 0;
    s->key[0] = thr, s->key[1] = range;
    s->drawn = 1;
    s->thr_h = (uint8_t)lane_at(-thr);
    s->close_h = (uint8_t)lane_at(GSC_HYSTERESIS_DB - thr);
    s->depth = (uint8_t)(range > (float)DEPTH_HI ? DEPTH_HI : range < (float)DEPTH_LO ? DEPTH_LO : (int)(range + 0.5f));
    return 1;
}

/* the trace's heights from its points, and what is said at its right */
static void plot(struct gate_ui *s)
{
    int high = GSC_LEVEL;
    for (int i = 0; i < TR_N; i++) {
        const int under = s->level[i] & GSC_LEVEL, open = s->level[i] & GSC_OPEN;
        const int h = under >= DB_SPAN ? 0 : (DB_SPAN - under) * LV_H / DB_SPAN;
        /* (half a dB a step) */
        const int g = s->reduce[i] * GR_H / (2 * s->depth);
        s->lit[i] = (uint8_t)(!open ? 0 : h ? h : 1);              /* open on silence: a line, still lit */
        s->shut[i] = (uint8_t)(open ? 0 : h);
        s->gr[i] = (uint8_t)(g > GR_H ? GR_H : s->reduce[i] && !g ? 1 : g);
    }
    for (int i = TR_N - READ_N; i < TR_N; i++)
        if ((s->level[i] & GSC_LEVEL) < high)
            high = s->level[i] & GSC_LEVEL;
    s->high = (uint8_t)high;
    s->now_open = (s->level[TR_N - 1] & GSC_OPEN) != 0;
}

/* The block's status: the points it made since the last look go into the trace. 1 = the trace is no longer what
   was drawn. No status (the block gives none, or of another version): not live, an empty trace. */
static int take_status(struct gate_ui *s, const struct wvui *ui)
{
    struct gate_sc_status st;
    const int got = ui->size > offsetof(struct wvui, status) && ui->status ? ui->status(&st, sizeof st) : 0;
    const int live = got >= (int)sizeof st && st.version == GATE_SC_STATUS && st.points == GSC_POINTS;
    if (!live) {
        const int was = s->live;
        s->live = 0;
        return was;
    }
    uint32_t fresh = s->live ? st.count - s->seen : GSC_POINTS;
    if (!s->live)
        for (int i = 0; i < TR_N; i++) {
            s->level[i] = GSC_LEVEL;
            s->reduce[i] = 0;
        }
    const int was = s->live;
    s->live = 1;
    s->seen = st.count;
    if (!fresh)
        return !was;
    if (fresh > TR_N)
        fresh = TR_N;
    /* the points move left; those the block made and no longer has (a long stall) are a gap */
    const int n = (int)fresh, have = n < GSC_POINTS ? n : GSC_POINTS;
    for (int i = 0; i + n < TR_N; i++) {
        s->level[i] = s->level[i + n];
        s->reduce[i] = s->reduce[i + n];
    }
    for (int i = TR_N - n; i < TR_N - have; i++) {
        s->level[i] = GSC_LEVEL;
        s->reduce[i] = 0;
    }
    for (int i = 0; i < have; i++) {
        s->level[TR_N - have + i] = st.level[GSC_POINTS - have + i];
        s->reduce[TR_N - have + i] = st.reduce[GSC_POINTS - have + i];
    }
    plot(s);
    return 1;
}

/* ---------------------------------------------------------------- drawing */

static void draw_trace(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct gate_ui *s = state;
    const int lh = ui->line_height(WVUI_F_LABEL), th = ui->line_height(WVUI_F_TAG), base = TR_H;
    const int numbered = s->live && s->high < DB_SPAN;
    char text[12];
    (void)w; (void)h;
    if (s->live) {
        ui->fill(g, 0, GR_H + 1, TR_N, 1, 0, WVUI_C_DEEP);      /* between the lanes */
        if (ui->size > offsetof(struct wvui, columns) && ui->columns) {
            ui->columns(g, 0, base, s->shut, TR_N, 1, 0, WVUI_C_MID);
            ui->columns(g, 0, base, s->lit, TR_N, 1, 0, WVUI_C_BLOCK);
            ui->columns(g, 0, 0, s->gr, TR_N, 1, 1, WVUI_C_BLOCK);
        }
    } else {
        ui->word(g, 0, GR_H + 2 + (LV_H - 2 * lh) / 2, TR_N, W_IDLE0, WVUI_F_LABEL, WVUI_C_QUIET);
        ui->word(g, 0, GR_H + 2 + (LV_H - 2 * lh) / 2 + lh, TR_N, W_IDLE1, WVUI_F_LABEL, WVUI_C_QUIET);
    }
    if (s->drawn) {                                             /* where it starts to close, where it opens */
        if (s->close_h > 0)
            ui->fill(g, 0, base - s->close_h - 1, TR_N, 1, 0, WVUI_C_QUIET);
        ui->fill(g, 0, base - s->thr_h - 1, TR_N, 1, 0, WVUI_C_PRIMARY);
    }
    /* at the right: open or closed, and the key's level */
    ui->word(g, SIDE_X, 0, SIDE_W, !s->live ? W_DASH : s->now_open ? W_OPEN : W_CLOSED, WVUI_F_TAG,
             !s->live ? WVUI_C_QUIET : s->now_open ? WVUI_C_BLOCK : WVUI_C_SECOND);
    ui->word(g, SIDE_X, GR_H + 6, SIDE_W, W_KEY, WVUI_F_LABEL, WVUI_C_SECOND);
    if (numbered)
        ui->format(text, sizeof text, s->high ? F_UNDER : W_ZERO, s->high);
    ui->word(g, SIDE_X, GR_H + 5 + lh, SIDE_W, numbered ? text : W_DASH, WVUI_F_TAG,
             numbered ? WVUI_C_PRIMARY : WVUI_C_QUIET);
    ui->word(g, SIDE_X, GR_H + 5 + lh + th, SIDE_W, W_DB, WVUI_F_LABEL, WVUI_C_QUIET);
}

/* ---------------------------------------------------------------- the screen */

static void on_tab(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct gate_ui *s = state;
    if (t->kind != WVUI_TAP || s->page == t->tag)
        return;
    s->page = (int8_t)t->tag;
    ui->changed();
}

/* A finger on the drawing: up and down, the Threshold goes with it, from what it is set to. A tap and a hold set
   nothing. */
static void on_trace(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct gate_ui *s = state;
    if (t->kind == WVUI_DRAG_END) {
        s->grab = 0;
        return;
    }
    if (t->kind != WVUI_DRAG)
        return;
    if (t->first) {
        struct wvui_param p;
        s->grab = ui->param(GSC_THRESHOLD, &p) == 0;
        s->start_thr = s->grab ? p.value : 0.0f;
        if (s->grab && s->page != PG_LEVEL) {                   /* the knob being moved: on the dock */
            s->page = PG_LEVEL;
            ui->changed();
        }
    }
    if (s->grab && t->dy)
        ui->set(GSC_THRESHOLD, s->start_thr - (float)t->dy * ((float)DB_SPAN / (float)LV_H));
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct gate_ui *s = state;
    (void)w; (void)h;
    for (int i = 0; i < PAGES; i++) {
        s->tab[i] = ui->box(0, WVUI_GUTTER + i * (TAB_W + TAB_GAP), 0, TAB_W, TAB_H, WVUI_C_SURFACE, WVUI_R_TILE);
        s->tab_text[i] = ui->label(s->tab[i], WVUI_CENTER, WVUI_CENTER, 0, WVUI_F_TAG, WVUI_C_PRIMARY);
        ui->text(s->tab_text[i], TAB[i]);
        ui->on_touch(s->tab[i], on_tab, i);
    }
    wvui_obj *card = ui->box(0, WVUI_GUTTER, CARD_Y, CARD_W, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->trace = ui->box(card, TR_IN_X, TR_IN_Y, TR_W, TR_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->trace, draw_trace);
    ui->on_touch(s->trace, on_trace, 0);
    s->drawn = 0;                               /* (made again: drawn again) */
    s->grab = 0;
}

static void open(void *state, const struct wvui *ui, int param)
{
    struct gate_ui *s = state;
    (void)ui;
    if (param >= 0 && param < GSC_PARAMS)       /* the tab of the knob the edit screen was on */
        s->page = PAGE_OF[param];
}

static void refresh(void *state, const struct wvui *ui)
{
    struct gate_ui *s = state;
    struct wvui_param thr, range;
    if (ui->param(GSC_THRESHOLD, &thr) != 0 || ui->param(GSC_RANGE, &range) != 0)
        return;                                 /* not this block's list */
    for (int i = 0; i < PAGES; i++) {
        const int on = i == s->page;
        ui->colour(s->tab[i], on ? WVUI_C_BLOCK_DIM : WVUI_C_SURFACE);
        ui->ring(s->tab[i], TAB_RING, on ? WVUI_C_BLOCK : WVUI_C_SURFACE);
        ui->colour(s->tab_text[i], on ? WVUI_C_BLOCK : WVUI_C_PRIMARY);
    }
    for (int c = 0; c < WVUI_KNOBS; c++)
        ui->dock_param(c, KNOB[s->page][c], LOOK[s->page][c], 0);
    const int lines = compute(s, thr.value, range.value);
    const int trace = take_status(s, ui);
    if (lines && !trace && s->live)
        plot(s);                                /* the Range changed under the trace */
    if (lines || trace)
        ui->redraw(s->trace);
}

/* the block as it plays: the points it made since the last time, drawn */
static void live(void *state, const struct wvui *ui)
{
    struct gate_ui *s = state;
    if (take_status(s, ui))
        ui->redraw(s->trace);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct gate_ui *s = state;
    if (in->control != WVUI_MENU || in->kind != WVUI_TURN)
        return 0;                               /* the knobs, EFX and MENU pressed: the firmware's */
    s->page = (int8_t)(((s->page + in->delta) % PAGES + PAGES) % PAGES);
    ui->changed();
    return 1;
}

const struct wvui_editor gate_sc_editor = {
    WVUI_ABI, sizeof(struct gate_ui), WVUI_PILLS, create, open, refresh, input, live,
};
