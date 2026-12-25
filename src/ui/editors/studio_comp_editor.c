/*
 * Studio Comp's own editor (sdk/wvui.h): what the compressor is set to do, and what it is doing. The edit screen's
 * pills stay on top, "Comp" lit; under them four tabs that sort the block's knobs, and two drawings side by side:
 *
 *   the curve    level in against level out, from -60 to 0 dB: the static curve the Threshold, the Ratio and the
 *                Knee make (the block's own sum, blocks/studio_comp_status.h), the line of no compression under
 *                it, and a dot where the signal is on it now
 *   the trace    the last 3.5 seconds, the newest at the right, in two lanes: on top how much the block turned the
 *                signal down (hanging from the top, the lane's depth 15, 30 or 60 dB as the trace needs), under it
 *                the level at its detector with the threshold's line across, what is over the line lit. At its
 *                right the most reduction and the highest level of the last half second
 *
 *   Curve     Threshold, Ratio, Knee
 *   Time      Attack, Release, Auto Release
 *   Output    Makeup, Auto Gain, Mix
 *   Key       Key Low Cut, Detector, Key
 *
 * Controls: MENU turns = the tab, knobs 1-3 = the dock's. Touch: a tab; the cards of the dock as on the edit screen.
 *
 * The trace and the dot are the block's status (twenty times a second, live): each time, the points the block made
 * since the last one, counted by the block and not by the calls, so a call that comes late draws them all. A block
 * that gives no status (the simulator's, which runs no module; a slot that does not run) leaves the curve alone.
 */
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#include "blocks/studio_comp_status.h"  /* ... and the block's sums this one draws (after it, then) */

_Static_assert(STC_PARAMS == STUDIO_COMP_EDITOR_PARAMS, "the editor's block: every knob of studio_comp_status.h");

enum { PG_CURVE, PG_TIME, PG_OUTPUT, PG_KEY, PAGES };

#define TAB_W    109
#define TAB_H    24
#define TAB_GAP  ((WVUI_W - 2 * WVUI_GUTTER - PAGES * TAB_W) / (PAGES - 1))
#define TAB_RING 2
#define CARD_Y   (TAB_H + WVUI_GAP)
#define CARD_H   98
#define CV_CARD  CARD_H                         /* the curve's card: a square */
#define CV       88                             /* the curve's drawing */
#define CV_IN    ((CV_CARD - CV) / 2)
#define CV_N     45                             /* its points */
#define DB_LO    (-60.0f)                       /* both drawings: from here to 0 dB */
#define TR_X     (WVUI_GUTTER + CV_CARD + WVUI_GAP)
#define TR_CARD  (WVUI_W - WVUI_GUTTER - TR_X)
#define TR_N     300                            /* the trace's points, a pixel each */
#define TR_H     84
#define TR_IN_X  8
#define TR_IN_Y  ((CARD_H - TR_H) / 2)
#define SIDE_X   (TR_N + 4)                     /* the numbers at the trace's right */
#define SIDE_W   (TR_CARD - 2 * TR_IN_X - SIDE_X)
#define GR_H     30                             /* the reduction's lane, from the top */
#define LV_H     50                             /* the level's lane, on the bottom */
#define READ_N   43                             /* the numbers: over this many points (half a second) */

struct comp_ui {
    wvui_obj *tab[PAGES], *tab_text[PAGES], *curve, *trace;
    int8_t page;
    uint8_t live;                               /* the block gives its status */
    uint8_t drawn;                              /* the curve is computed */
    uint8_t dot;                                /* the dot is there */
    uint32_t seen;                              /* the block's count of points when last looked at */
    float key[3];                               /* what the curve was computed for */
    int16_t y[CV_N];
    int16_t mark_x, mark_y;                     /* the threshold on the curve */
    int16_t dot_x, dot_y;
    uint8_t thr_h;                              /* the threshold's height in the level's lane */
    uint8_t depth;                              /* the reduction's lane: dB from its top to its bottom */
    uint16_t most;                              /* the numbers: reduction in tenths of a dB, level in dB under 0 */
    uint8_t high;
    /* the trace: the block's points, the newest last, and their heights as drawn */
    uint8_t level[TR_N], reduce[TR_N];
    uint8_t lv[TR_N], over[TR_N], gr[TR_N];
};

/* the words, each a constant with a name: a text written where it is used goes to the firmware's own memory, not
   with the rest of this file */
static const char W_CURVE[] = "Curve";
static const char W_TIME[] = "Time";
static const char W_OUTPUT[] = "Output";
static const char W_KEY[] = "Key";
static const char W_GR[] = "GR";
static const char W_DB[] = "dB";
static const char W_DASH[] = "-";
static const char W_ZERO[] = "0";
static const char F_TENTHS[] = "%d.%d";
static const char F_UNDER[] = "-%d";
static const char W_IDLE0[] = "The compression shows here";
static const char W_IDLE1[] = "as the block plays";

static const char *const TAB[PAGES] = { W_CURVE, W_TIME, W_OUTPUT, W_KEY };
static const int8_t KNOB[PAGES][WVUI_KNOBS] = {
    { STC_THRESHOLD, STC_RATIO, STC_KNEE },
    { STC_ATTACK, STC_RELEASE, STC_AUTO_REL },
    { STC_MAKEUP, STC_AUTO_GAIN, STC_MIX },
    { STC_HPF, STC_DETECTOR, STC_KEY },
};
static const uint8_t LOOK[PAGES][WVUI_KNOBS] = {
    { WVUI_VALUE, WVUI_VALUE, WVUI_VALUE },
    { WVUI_VALUE, WVUI_VALUE, WVUI_OPTIONS },
    { WVUI_VALUE, WVUI_OPTIONS, WVUI_VALUE },
    { WVUI_VALUE, WVUI_OPTIONS, WVUI_OPTIONS },
};

/* ---------------------------------------------------------------- the sums */

/* a level in dB on the curve's drawing, from its left or from its bottom */
static int cv_at(float db)
{
    const float v = (db - DB_LO) * ((float)CV / -DB_LO);
    return (int)(v < 0.0f ? 0.0f : v > (float)CV ? (float)CV : v + 0.5f);
}

/* the static curve, when the three knobs that make it changed; 1 = computed again */
static int compute(struct comp_ui *s, float thr, float ratio, float knee)
{
    if (s->drawn && thr == s->key[0] && ratio == s->key[1] && knee == s->key[2])
        return 0;
    s->key[0] = thr, s->key[1] = ratio, s->key[2] = knee;
    s->drawn = 1;
    for (int i = 0; i < CV_N; i++) {
        const float in = DB_LO - DB_LO * (float)i / (float)(CV_N - 1);
        s->y[i] = (int16_t)(CV - cv_at(in - stc_reduction(in, thr, ratio, knee)));
    }
    s->mark_x = (int16_t)cv_at(thr);
    s->mark_y = (int16_t)(CV - cv_at(thr - stc_reduction(thr, thr, ratio, knee)));
    const float h = (thr - DB_LO) * ((float)LV_H / -DB_LO);
    s->thr_h = (uint8_t)(h < 0.0f ? 0.0f : h > (float)LV_H ? (float)LV_H : h + 0.5f);
    return 1;
}

/* the trace's heights from its points, the numbers at its right, the dot */
static void plot(struct comp_ui *s, int fresh)
{
    int deepest = 0, most = 0, high = 255, top = -1;
    for (int i = 0; i < TR_N; i++)
        if (s->reduce[i] > deepest)
            deepest = s->reduce[i];
    /* (a quarter of a dB a step: 60, 120 and 240 steps) */
    s->depth = (uint8_t)(deepest > 120 ? 60 : deepest > 60 ? 30 : 15);
    for (int i = 0; i < TR_N; i++) {
        const int db2 = s->level[i] > 120 ? 120 : s->level[i];         /* half dBs under full scale */
        const int h = (120 - db2) * LV_H / 120, g = s->reduce[i] * GR_H / (4 * s->depth);
        s->lv[i] = (uint8_t)(h > s->thr_h ? s->thr_h : h);
        s->over[i] = (uint8_t)(h > s->thr_h ? h - s->thr_h : 0);
        s->gr[i] = (uint8_t)(g > GR_H ? GR_H : s->reduce[i] && !g ? 1 : g);
    }
    for (int i = TR_N - READ_N; i < TR_N; i++) {
        if (s->reduce[i] > most)
            most = s->reduce[i];
        if (s->level[i] < high)
            high = s->level[i];
    }
    s->most = (uint16_t)((most * 25 + 5) / 10);
    s->high = (uint8_t)((high + 1) / 2);
    /* the dot: the loudest of the points that just came */
    for (int i = TR_N - fresh; i < TR_N; i++)
        if (i >= 0 && (top < 0 || s->level[i] < s->level[top]))
            top = i;
    if (top >= 0) {
        const float in = -STC_LEVEL_STEP * (float)s->level[top];
        s->dot = in > DB_LO;
        s->dot_x = (int16_t)cv_at(in);
        s->dot_y = (int16_t)(CV - cv_at(in - STC_REDUCE_STEP * (float)s->reduce[top]));
    }
}

/* The block's status: the points it made since the last look go into the trace. 1 = the trace is no longer what
   was drawn. No status (the block gives none, or of another version): not live, an empty trace. */
static int take_status(struct comp_ui *s, const struct wvui *ui)
{
    struct studio_comp_status st;
    const int got = ui->size > offsetof(struct wvui, status) && ui->status ? ui->status(&st, sizeof st) : 0;
    const int live = got >= (int)sizeof st && st.version == STUDIO_COMP_STATUS && st.points == STC_POINTS;
    if (!live) {
        const int was = s->live;
        s->live = 0;
        s->dot = 0;
        return was;
    }
    uint32_t fresh = s->live ? st.count - s->seen : STC_POINTS;
    if (!s->live)
        for (int i = 0; i < TR_N; i++) {
            s->level[i] = 255;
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
    const int n = (int)fresh, have = n < STC_POINTS ? n : STC_POINTS;
    for (int i = 0; i + n < TR_N; i++) {
        s->level[i] = s->level[i + n];
        s->reduce[i] = s->reduce[i + n];
    }
    for (int i = TR_N - n; i < TR_N - have; i++) {
        s->level[i] = 255;
        s->reduce[i] = 0;
    }
    for (int i = 0; i < have; i++) {
        s->level[TR_N - have + i] = st.level[STC_POINTS - have + i];
        s->reduce[TR_N - have + i] = st.reduce[STC_POINTS - have + i];
    }
    plot(s, have);
    return 1;
}

/* ---------------------------------------------------------------- drawing */

static void draw_curve(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct comp_ui *s = state;
    (void)w; (void)h;
    if (!s->drawn)
        return;
    ui->line(g, 0, CV, CV, 0, 1, WVUI_C_MID);                   /* no compression */
    ui->line(g, s->mark_x, CV, s->mark_x, s->mark_y, 1, WVUI_C_MID);
    ui->curve(g, 0, s->y, CV_N, CV + 1, 2, WVUI_C_BLOCK);
    if (s->live && s->dot)
        ui->disc(g, s->dot_x, s->dot_y, 4, WVUI_C_PRIMARY, WVUI_C_BG, 1);
}

static void draw_trace(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct comp_ui *s = state;
    const int lh = ui->line_height(WVUI_F_LABEL), th = ui->line_height(WVUI_F_TAG), base = TR_H;
    char text[12];
    (void)w; (void)h;
    if (s->live)
        ui->fill(g, 0, GR_H + 1, TR_N, 1, 0, WVUI_C_DEEP);      /* between the lanes */
    if (s->live && ui->size > offsetof(struct wvui, columns) && ui->columns) {
        ui->columns(g, 0, base, s->lv, TR_N, 1, 0, WVUI_C_MID);
        if (s->thr_h < LV_H)
            ui->columns(g, 0, base - s->thr_h, s->over, TR_N, 1, 0, WVUI_C_BLOCK);
        ui->columns(g, 0, 0, s->gr, TR_N, 1, 1, WVUI_C_BLOCK);
    } else if (!s->live) {
        ui->word(g, 0, (TR_H - 2 * lh) / 2, TR_N, W_IDLE0, WVUI_F_LABEL, WVUI_C_QUIET);
        ui->word(g, 0, (TR_H - 2 * lh) / 2 + lh, TR_N, W_IDLE1, WVUI_F_LABEL, WVUI_C_QUIET);
    }
    if (s->live && s->drawn && s->thr_h < LV_H)
        ui->fill(g, 0, base - s->thr_h - 1, TR_N, 1, 0, WVUI_C_SECOND);
    if (s->live) {                                              /* the lane's depth, where the trace seldom is */
        ui->format(text, sizeof text, F_UNDER, s->depth);
        ui->word(g, 2, GR_H - lh, ui->text_width(text, WVUI_F_LABEL), text, WVUI_F_LABEL, WVUI_C_QUIET);
    }
    /* the numbers */
    ui->word(g, SIDE_X, 0, SIDE_W, W_GR, WVUI_F_LABEL, WVUI_C_SECOND);
    if (s->live)
        ui->format(text, sizeof text, F_TENTHS, s->most / 10, s->most % 10);
    ui->word(g, SIDE_X, lh - 1, SIDE_W, s->live ? text : W_DASH, WVUI_F_TAG,
             !s->live ? WVUI_C_QUIET : s->most ? WVUI_C_BLOCK : WVUI_C_SECOND);
    ui->word(g, SIDE_X, GR_H + 6, SIDE_W, W_KEY, WVUI_F_LABEL, WVUI_C_SECOND);
    if (s->live && s->high < 100)
        ui->format(text, sizeof text, s->high ? F_UNDER : W_ZERO, s->high);
    ui->word(g, SIDE_X, GR_H + 5 + lh, SIDE_W, s->live && s->high < 100 ? text : W_DASH, WVUI_F_TAG,
             s->live && s->high < 100 ? WVUI_C_PRIMARY : WVUI_C_QUIET);
    ui->word(g, SIDE_X, GR_H + 5 + lh + th, SIDE_W, W_DB, WVUI_F_LABEL, WVUI_C_QUIET);
}

/* ---------------------------------------------------------------- the screen */

static void on_tab(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct comp_ui *s = state;
    if (t->kind != WVUI_TAP || s->page == t->tag)
        return;
    s->page = (int8_t)t->tag;
    ui->changed();
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct comp_ui *s = state;
    (void)w; (void)h;
    for (int i = 0; i < PAGES; i++) {
        s->tab[i] = ui->box(0, WVUI_GUTTER + i * (TAB_W + TAB_GAP), 0, TAB_W, TAB_H, WVUI_C_SURFACE, WVUI_R_TILE);
        s->tab_text[i] = ui->label(s->tab[i], WVUI_CENTER, WVUI_CENTER, 0, WVUI_F_TAG, WVUI_C_PRIMARY);
        ui->text(s->tab_text[i], TAB[i]);
        ui->on_touch(s->tab[i], on_tab, i);
    }
    wvui_obj *card = ui->box(0, WVUI_GUTTER, CARD_Y, CV_CARD, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->curve = ui->box(card, CV_IN, CV_IN, CV + 1, CV + 1, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->curve, draw_curve);
    card = ui->box(0, TR_X, CARD_Y, TR_CARD, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->trace = ui->box(card, TR_IN_X, TR_IN_Y, TR_CARD - 2 * TR_IN_X, TR_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->trace, draw_trace);
    s->drawn = 0;                               /* (made again: drawn again) */
}

static void open(void *state, const struct wvui *ui, int param)
{
    struct comp_ui *s = state;
    (void)ui;
    if (param >= 0 && param < STC_PARAMS)       /* the tab of the row the edit screen was on */
        s->page = (int8_t)(param / WVUI_KNOBS);
}

static void refresh(void *state, const struct wvui *ui)
{
    struct comp_ui *s = state;
    struct wvui_param thr, ratio, knee;
    if (ui->param(STC_THRESHOLD, &thr) != 0 || ui->param(STC_RATIO, &ratio) != 0 || ui->param(STC_KNEE, &knee) != 0)
        return;                                 /* not this block's list */
    for (int i = 0; i < PAGES; i++) {
        const int on = i == s->page;
        ui->colour(s->tab[i], on ? WVUI_C_BLOCK_DIM : WVUI_C_SURFACE);
        ui->ring(s->tab[i], TAB_RING, on ? WVUI_C_BLOCK : WVUI_C_SURFACE);
        ui->colour(s->tab_text[i], on ? WVUI_C_BLOCK : WVUI_C_PRIMARY);
    }
    for (int c = 0; c < WVUI_KNOBS; c++)
        ui->dock_param(c, KNOB[s->page][c], LOOK[s->page][c], 0);
    const int curve = compute(s, thr.value, ratio.value, knee.value);
    const int trace = take_status(s, ui);
    if (curve && !trace && s->live)
        plot(s, 0);                             /* the threshold moved under the trace */
    if (curve || trace) {
        ui->redraw(s->curve);
        ui->redraw(s->trace);
    }
}

/* the block as it plays: the points it made since the last time, drawn */
static void live(void *state, const struct wvui *ui)
{
    struct comp_ui *s = state;
    const int x = s->dot_x, y = s->dot_y, dot = s->dot;
    if (!take_status(s, ui))
        return;
    ui->redraw(s->trace);
    if (x != s->dot_x || y != s->dot_y || dot != s->dot)
        ui->redraw(s->curve);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct comp_ui *s = state;
    if (in->control != WVUI_MENU || in->kind != WVUI_TURN)
        return 0;                               /* the knobs, EFX and MENU pressed: the firmware's */
    s->page = (int8_t)(((s->page + in->delta) % PAGES + PAGES) % PAGES);
    ui->changed();
    return 1;
}

const struct wvui_editor studio_comp_editor = {
    WVUI_ABI, sizeof(struct comp_ui), WVUI_PILLS, create, open, refresh, input, live,
};
