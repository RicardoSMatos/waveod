/*
 * Pattern Tremolo's own editor (sdk/wvui.h): the pattern as bars side by side, one a step, drawn with a finger. The
 * edit screen's pills stay on top, "Steps" lit.
 *
 *   the bars     as many as Steps, across the whole card: a bar's height is its step's level, its width the time
 *                the step lasts (with Swing the off-beat ones start late, so they are narrower and the ones before
 *                them wider). The step that plays is lit, as the block says it (its status): the pattern is seen
 *                going around, and going back to its first step when Retrigger hears a pick
 *   the line     the gain the pattern makes over one time around, the block's own sum (blocks/pattern_tremolo.h):
 *                at Depth 100 % and Smooth 0 it runs along the tops of the bars; with less Depth it stays above
 *                them (what is over a bar up to the line is what Depth leaves of the sound), with Smooth it
 *                rounds the steps into each other
 *   under them   the steps' numbers, or with Ping Pong on the side each one turns down (L, R)
 *
 * The dock, four rows: Step (which one, knob 1) / its Level / Steps; Rate / Sync / Swing; Depth / Smooth / Output;
 * Ping Pong / Retrigger.
 *
 * Controls: MENU turns = the next row, knobs 1-3 = the dock's. Touch: a drag over the bars draws the pattern, each
 * bar the finger passes takes the finger's height (a fast one too: the bars between two places of the finger take
 * the heights between them); a tap on a bar picks its step for the dock; the cards of the dock as on the edit
 * screen.
 */
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#include "blocks/pattern_tremolo.h"  /* ... and the block's sums this one draws (after it, then) */

_Static_assert(PTR_PARAMS == PATTERN_TREMOLO_EDITOR_PARAMS, "the editor's block: every parameter of pattern_tremolo.h");

#define PAGES   4
#define CARD_H  128
#define PLOT_X  6                               /* the drawing in its card */
#define PLOT_Y  4
#define PLOT_W  (WVUI_W - 2 * WVUI_GUTTER - 2 * PLOT_X)
#define PLOT_H  (CARD_H - 2 * PLOT_Y)
#define BAR_Y   3
#define BAR_H   96
#define BAR_GAP 2                               /* at each side of a bar */
#define NAME_Y  (BAR_Y + BAR_H + 4)
#define CV_N    112                             /* the line's points */
#define RATE    44100.0f                        /* the pedal's (the cut's length in the line) */

enum { PAGE_STEP, PAGE_TIME, PAGE_SHAPE, PAGE_MORE };

struct pt_ui {
    wvui_obj *plot;
    int8_t page;
    int8_t sel;                                 /* the step in the dock */
    int8_t play;                                /* the step that plays, -1 = none shown */
    uint8_t grab;                               /* a finger draws */
    uint8_t steps, pingpong, drawn;
    uint16_t bpm;
    int16_t last_x, last_y;                     /* where the finger was */
    float k[PTR_PARAMS];
    float swing;
    int16_t y[CV_N];
};

/* the words, each a constant with a name: a text written where it is used goes to the firmware's own memory, not
   with the rest of this file (and each with a length of its own: one that is to the byte a text of another file
   would take that one out of the firmware's pooled texts) */
static const char W_STEP[8] = "Step";
static const char W_LEVEL[8] = "Level";
static const char W_L[4] = "L";
static const char W_R[4] = "R";
static const char F_NUM[4] = "%d";
static const char F_OF[12] = "%d / %d";

/* ---------------------------------------------------------------- the sums */

/* where step i starts, from the drawing's left (i = steps: its right end) */
static int bar_x(const struct pt_ui *s, int i)
{
    return (int)(ptr_start(i, s->steps, s->swing) * (float)PLOT_W / (float)s->steps + 0.5f);
}

/* the step under x */
static int bar_at(const struct pt_ui *s, int x)
{
    if (x < 0)
        return 0;
    if (x >= PLOT_W)
        return s->steps - 1;
    return ptr_step_at((float)x * (float)s->steps / (float)PLOT_W, s->steps, s->swing);
}

/* a gain or a level 0..1 on the bars' scale, from the drawing's top */
static int gain_y(float g)
{
    return BAR_Y + (int)((1.0f - ptr_clamp(g, 0.0f, 1.0f)) * (float)BAR_H + 0.5f);
}

/* the level a finger at y means, % */
static float y_level(int y)
{
    const float v = 100.0f * (float)(BAR_Y + BAR_H - y) / (float)BAR_H;
    return (float)(int)(ptr_clamp(v, 0.0f, 100.0f) + 0.5f);
}

/* the line: the gain over one time around */
static void compute(struct pt_ui *s, int bpm)
{
    float gain[PTR_MAX_STEPS];
    const float depth = ptr_clamp(s->k[PTR_DEPTH], 0.0f, 100.0f) * 0.01f;
    const float frames = ptr_step_seconds(s->k[PTR_RATE], s->k[PTR_SYNC] >= 0.5f, (uint32_t)(60000 / (bpm > 0 ? bpm : 120))) * RATE;
    const float fade = ptr_fade(s->k[PTR_SMOOTH], s->steps, s->swing, PTR_DECLICK / frames);
    for (int i = 0; i < s->steps; i++)
        gain[i] = ptr_gain(s->k[PTR_STEP1 + i], depth);
    for (int i = 0; i < CV_N; i++)
        s->y[i] = (int16_t)gain_y(ptr_gain_at(gain, s->steps, s->swing, fade, (float)i * (float)s->steps / (float)(CV_N - 1)));
    s->drawn = 1;
}

/* ---------------------------------------------------------------- drawing */

static void draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct pt_ui *s = state;
    const float depth = ptr_clamp(s->k[PTR_DEPTH], 0.0f, 100.0f) * 0.01f;
    char text[8];
    (void)w; (void)h;
    if (!s->steps)
        return;
    for (int i = 0; i < s->steps; i++) {
        const int x = bar_x(s, i) + BAR_GAP, bw = bar_x(s, i + 1) - BAR_GAP - x;
        const int top = gain_y(0.01f * s->k[PTR_STEP1 + i]), left = gain_y(ptr_gain(s->k[PTR_STEP1 + i], depth));
        const int picked = i == s->sel, plays = i == s->play, bottom = BAR_Y + BAR_H;
        if (bw < 2)
            continue;
        ui->fill(g, x, BAR_Y, bw, BAR_H, 3, WVUI_C_SURFACE);
        if (top > left)                         /* what Depth leaves of the sound over the bar */
            ui->fill(g, x, left, bw, bottom - left, 3, WVUI_C_BLOCK_DIM);
        if (bottom > top)
            ui->fill(g, x, top, bw, bottom - top, bottom - top >= 6 ? 3 : 0, plays ? WVUI_C_PRIMARY : WVUI_C_BLOCK);
        else if (plays)                         /* a silent step plays: its place is seen all the same */
            ui->fill(g, x, bottom - 3, bw, 3, 1, WVUI_C_PRIMARY);
        if (picked)                             /* the dock's step: a handle at its level */
            ui->fill(g, x + 2, (top > bottom - 4 ? bottom - 4 : top) + 1, bw - 4, 2, 0, plays ? WVUI_C_BG : WVUI_C_PRIMARY);
        if (s->pingpong)
            ui->word(g, x - BAR_GAP, NAME_Y, bw + 2 * BAR_GAP, i & 1 ? W_R : W_L, WVUI_F_LABEL,
                     picked ? WVUI_C_PRIMARY : WVUI_C_SECOND);
        else {
            ui->format(text, sizeof text, F_NUM, i + 1);
            ui->word(g, x - BAR_GAP, NAME_Y, bw + 2 * BAR_GAP, text, WVUI_F_LABEL, picked ? WVUI_C_PRIMARY : WVUI_C_SECOND);
        }
    }
    if (s->drawn)
        ui->curve(g, 0, s->y, CV_N, PLOT_W, 2, WVUI_C_SECOND);
}

/* ---------------------------------------------------------------- the screen */

/* the finger at (x, y) of the drawing sets the bar under it */
static void put(struct pt_ui *s, const struct wvui *ui, int step, int y)
{
    const float v = y_level(y);
    if (step < 0 || step >= s->steps || s->k[PTR_STEP1 + step] == v)
        return;
    s->k[PTR_STEP1 + step] = v;
    ui->set(PTR_STEP1 + step, v);
}

/* A finger on the bars. A tap picks a step; a drag draws: the bar under the finger takes its height, and those
   the finger went over since it was last seen take the heights on the way. */
static void on_plot(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct pt_ui *s = state;
    if (t->kind == WVUI_HOLD || !s->steps)
        return;
    if (t->kind == WVUI_TAP) {
        s->sel = (int8_t)bar_at(s, t->x);
        s->page = PAGE_STEP;
        ui->changed();
        return;
    }
    if (t->kind == WVUI_DRAG_END) {
        s->grab = 0;
        ui->changed();
        return;
    }
    if (t->first || !s->grab) {
        s->grab = 1;
        s->last_x = (int16_t)(t->x - t->dx);
        s->last_y = (int16_t)(t->y - t->dy);
        s->page = PAGE_STEP;
        put(s, ui, bar_at(s, s->last_x), s->last_y);
    }
    const int from = bar_at(s, s->last_x), to = bar_at(s, t->x), dir = to >= from ? 1 : -1;
    for (int i = from; i != to; i += dir) {     /* the bars passed: the height where the finger left each */
        const int edge = bar_x(s, dir > 0 ? i + 1 : i), span = t->x - s->last_x;
        const int y = span ? s->last_y + (t->y - s->last_y) * (edge - s->last_x) / span : t->y;
        if (i != from)
            put(s, ui, i, y);
    }
    put(s, ui, to, t->y);
    s->last_x = t->x;
    s->last_y = t->y;
    s->sel = (int8_t)to;
    ui->changed();
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct pt_ui *s = state;
    (void)w; (void)h;
    wvui_obj *card = ui->box(0, WVUI_GUTTER, 0, WVUI_W - 2 * WVUI_GUTTER, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->plot = ui->box(card, PLOT_X, PLOT_Y, PLOT_W, PLOT_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->plot, draw);
    ui->on_touch(s->plot, on_plot, 0);
    s->grab = 0;                                /* (made again: no finger on it) */
    s->play = -1;
}

static void open(void *state, const struct wvui *ui, int param)
{
    struct pt_ui *s = state;
    (void)ui;
    s->page = PAGE_STEP;
    if (param >= PTR_STEP1 && param < PTR_PARAMS)       /* the step the edit screen was on */
        s->sel = (int8_t)(param - PTR_STEP1);
    else if (param >= PTR_RATE && param <= PTR_SWING)
        s->page = PAGE_TIME;
    else if (param >= PTR_DEPTH && param <= PTR_OUTPUT)
        s->page = PAGE_SHAPE;
    else if (param == PTR_PINGPONG || param == PTR_RETRIGGER)
        s->page = PAGE_MORE;
}

static void refresh(void *state, const struct wvui *ui)
{
    struct pt_ui *s = state;
    struct wvui_param p;
    char text[12];
    for (int i = 0; i < PTR_PARAMS; i++) {
        if (ui->param(i, &p) != 0)
            return;                             /* not this block's list */
        s->k[i] = p.value;
    }
    s->steps = (uint8_t)ptr_steps(s->k[PTR_STEPS]);
    s->pingpong = s->k[PTR_PINGPONG] >= 0.5f;
    s->swing = ptr_swing(s->k[PTR_SWING]);
    s->bpm = (uint16_t)ui->tempo();
    if (s->sel >= s->steps)
        s->sel = (int8_t)(s->steps - 1);
    if (s->sel < 0)
        s->sel = 0;
    switch (s->page) {
    case PAGE_STEP:
        ui->format(text, sizeof text, F_OF, s->sel + 1, s->steps);
        ui->dock(0, W_STEP, text, s->steps > 1 ? (float)s->sel / (float)(s->steps - 1) : 0.0f);
        ui->dock_param_as(1, PTR_STEP1 + s->sel, W_LEVEL, 0, 0, 0, 0, 0);
        ui->dock_param(2, PTR_STEPS, WVUI_VALUE, 0);
        break;
    case PAGE_TIME:
        ui->dock_param(0, PTR_RATE, WVUI_VALUE, 0);
        ui->dock_param(1, PTR_SYNC, WVUI_OPTIONS, 0);
        ui->dock_param(2, PTR_SWING, WVUI_VALUE, 0);
        break;
    case PAGE_SHAPE:
        ui->dock_param(0, PTR_DEPTH, WVUI_VALUE, 0);
        ui->dock_param(1, PTR_SMOOTH, WVUI_VALUE, 0);
        ui->dock_param(2, PTR_OUTPUT, WVUI_VALUE, 0);
        break;
    default:
        ui->dock_param(0, PTR_PINGPONG, WVUI_OPTIONS, 0);
        ui->dock_param(1, PTR_RETRIGGER, WVUI_OPTIONS, 0);
        ui->dock_param(2, -1, WVUI_VALUE, 0);
        break;
    }
    compute(s, s->bpm);
    ui->redraw(s->plot);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct pt_ui *s = state;
    if (in->kind != WVUI_TURN)
        return 0;                               /* EFX and what is pressed: the firmware's */
    if (in->control == WVUI_MENU) {
        s->page = (int8_t)(((s->page + in->delta) % PAGES + PAGES) % PAGES);
        ui->changed();
        return 1;
    }
    if (in->control == WVUI_KNOB1 && s->page == PAGE_STEP && s->steps) {    /* which step */
        const int to = s->sel + in->delta;
        s->sel = (int8_t)(to < 0 ? 0 : to >= s->steps ? s->steps - 1 : to);
        ui->changed();
        return 1;
    }
    return 0;                                   /* the other knobs: the dock's parameters */
}

/* the step that plays, and the tempo (not the block's: a tap or a clock changes it with nothing told here) */
static void live(void *state, const struct wvui *ui)
{
    struct pt_ui *s = state;
    struct pattern_tremolo_status st;
    int play = -1;
    if (!s->plot)
        return;
    if (ui->status(&st, sizeof st) == (int)sizeof st && st.version == PATTERN_TREMOLO_STATUS && st.running &&
        st.step < s->steps)
        play = st.step;
    if (ui->tempo() != (int)s->bpm) {
        ui->changed();
        return;
    }
    if (play != s->play) {
        s->play = (int8_t)play;
        ui->redraw(s->plot);
    }
}

const struct wvui_editor pattern_tremolo_editor = {
    WVUI_EDITOR, .state_size = sizeof(struct pt_ui), .flags = WVUI_PILLS,
    .create = create, .open = open, .refresh = refresh, .input = input, .live = live,
};
