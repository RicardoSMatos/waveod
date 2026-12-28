/*
 * Graphic EQ's own editor (sdk/wvui.h): the block's eight sliders side by side, as on the front of a graphic
 * equaliser, and behind them the curve they make together. The edit screen's pills stay on top, "Sliders" lit.
 *
 *   the sliders   seven bands an octave apart and, apart at the right, the level: each a track of +-15 dB with its
 *                 value over it and its frequency under it, filled from the middle (0 dB) to where it stands
 *   the curve     what the seven bands do to the sound from 70 Hz to 9 kHz, on the sliders' own scale: an octave
 *                 is a slider wide, so the curve passes each slider at the band's frequency. It is the block's own
 *                 sum (blocks/graphic_eq.h): where two neighbours add, or a slider alone does less than it says
 *                 beside one that cuts, it shows (past +-18 dB it is cut off at the card's edge). Not the level
 *
 * The dock has three sliders at a time, in the edit screen's own rows: 100 / 200 / 400 Hz, 800 Hz / 1.6 / 3.2 kHz,
 * 6.4 kHz / Level; their columns are lit.
 *
 * Controls: MENU turns = the next three, knobs 1-3 = the dock's. Touch: a drag up or down on a slider moves it,
 * from where it stands (never to where the finger landed: a slider is a gain of up to 30 dB); a tap on a slider
 * brings its three to the dock; the cards of the dock as on the edit screen.
 */
#include "dsp/fmath.h"
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#define GEQ_EXP2(x) expf((x) * 0.69314718f)
#include "blocks/graphic_eq.h"       /* ... and the block's sums this one draws (after it, then) */

_Static_assert(GEQ_PARAMS == GRAPHIC_EQ_EDITOR_PARAMS, "the editor's block: every slider of graphic_eq.h");

#define PAGES    ((GEQ_PARAMS + WVUI_KNOBS - 1) / WVUI_KNOBS)
#define CARD_H   128
#define PLOT_X   6                              /* the drawing in its card */
#define PLOT_Y   4
#define PLOT_W   (WVUI_W - 2 * WVUI_GUTTER - 2 * PLOT_X)
#define PLOT_H   (CARD_H - 2 * PLOT_Y)
#define COL_W    52                             /* a slider's column: an octave of the curve */
#define BANDS_X  4                              /* the first band's column */
#define LEVEL_X  (PLOT_W - BANDS_X - COL_W)     /* the level's */
#define TRACK_Y  20
#define TRACK_H  78
#define ZERO_Y   (TRACK_Y + TRACK_H / 2)
#define PX_DB    ((float)TRACK_H / (2.0f * GEQ_RANGE))
#define TRACK_W  4
#define KNOB_W   24
#define KNOB_H   10
#define NAME_Y   (TRACK_Y + TRACK_H + 5)
#define CV_STEP  6                              /* the curve's points an octave */
#define CV_N     (GEQ_BANDS * CV_STEP + 1)
#define CV_OVER  8                              /* how far past the track's ends it is drawn */

struct eq_ui {
    wvui_obj *plot;
    int8_t page;
    int8_t grab;                                /* the slider under the finger + 1, 0 = none */
    uint8_t ready;                              /* the frequencies' sums are made */
    uint8_t drawn;                              /* the curve is computed */
    float start;                                /* the slider under the finger, when the finger came down */
    float value[GEQ_PARAMS];
    float key[GEQ_BANDS];                       /* what the curve was computed for */
    float t[CV_N], inv_t[GEQ_BANDS];            /* tan(pi f / rate) of the curve's points; one over the bands' */
    int16_t y[CV_N];
};

/* the words, each a constant with a name: a text written where it is used goes to the firmware's own memory, not
   with the rest of this file */
static const char W_100[] = "100";
static const char W_200[] = "200";
static const char W_400[] = "400";
static const char W_800[] = "800";
static const char W_1K6[] = "1.6k";
static const char W_3K2[] = "3.2k";
static const char W_6K4[] = "6.4k";
static const char W_LEVEL[] = "Level";
static const char W_ZERO[] = "0";
static const char F_TENTHS[] = "%c%d.%d";

static const char *const NAME[GEQ_PARAMS] = { W_100, W_200, W_400, W_800, W_1K6, W_3K2, W_6K4, W_LEVEL };

/* ---------------------------------------------------------------- the sums */

/* a slider's column, from the drawing's left */
static int col_x(int i)
{
    return i == GEQ_LEVEL ? LEVEL_X : BANDS_X + i * COL_W;
}

/* the slider at x, -1 = between them */
static int col_at(int x)
{
    if (x >= LEVEL_X && x < LEVEL_X + COL_W)
        return GEQ_LEVEL;
    if (x < BANDS_X || x >= BANDS_X + GEQ_BANDS * COL_W)
        return -1;
    return (x - BANDS_X) / COL_W;
}

/* dB on the sliders' scale, from the drawing's top */
static int db_y(float db, int over)
{
    const float y = (float)ZERO_Y - db * PX_DB, lo = (float)(TRACK_Y - over), hi = (float)(TRACK_Y + TRACK_H + over);
    return (int)((y < lo ? lo : y > hi ? hi : y) + 0.5f);
}

/* the curve's frequencies, once: from half an octave under the first band, CV_STEP points an octave */
static void frequencies(struct eq_ui *s)
{
    for (int i = 0; i < CV_N; i++) {
        const float f = GEQ_HZ[0] * GEQ_EXP2((float)(i - CV_STEP / 2) / (float)CV_STEP);
        const float w = GEQ_PI * f / GEQ_RATE;
        s->t[i] = sinf(w) / cosf(w);
    }
    for (int i = 0; i < GEQ_BANDS; i++) {
        const float w = GEQ_PI * GEQ_HZ[i] / GEQ_RATE;
        s->inv_t[i] = cosf(w) / sinf(w);
    }
    s->ready = 1;
}

/* the curve, when a band's slider moved */
static void compute(struct eq_ui *s)
{
    struct geq_band b[GEQ_BANDS];
    int same = s->drawn;
    for (int i = 0; i < GEQ_BANDS; i++) {
        same = same && s->key[i] == s->value[i];
        s->key[i] = s->value[i];
    }
    if (same)
        return;
    if (!s->ready)
        frequencies(s);
    for (int i = 0; i < GEQ_BANDS; i++)
        geq_set(geq_db(s->value[i]), i == GEQ_SHELF, &b[i]);
    for (int i = 0; i < CV_N; i++)              /* 10 log10 of the power */
        s->y[i] = (int16_t)db_y(4.3429448f * logf(geq_power(b, s->t[i], s->inv_t)), CV_OVER);
    s->drawn = 1;
}

/* ---------------------------------------------------------------- drawing */

static void draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct eq_ui *s = state;
    char text[12];
    (void)w; (void)h;
    for (int i = 0; i < GEQ_PARAMS; i++)        /* the dock's three */
        if (i / WVUI_KNOBS == s->page)
            ui->fill(g, col_x(i) + 2, TRACK_Y - 6, COL_W - 4, TRACK_H + 12, 8, WVUI_C_SURFACE);
    ui->fill(g, BANDS_X, ZERO_Y, GEQ_BANDS * COL_W, 1, 0, WVUI_C_MID);
    ui->fill(g, LEVEL_X + 6, ZERO_Y, COL_W - 12, 1, 0, WVUI_C_MID);
    for (int i = 0; i < GEQ_PARAMS; i++)
        ui->fill(g, col_x(i) + (COL_W - TRACK_W) / 2, TRACK_Y, TRACK_W, TRACK_H, TRACK_W / 2, WVUI_C_MID);
    if (s->drawn)
        ui->curve(g, BANDS_X, s->y, CV_N, GEQ_BANDS * COL_W + 1, 2, WVUI_C_SECOND);
    for (int i = 0; i < GEQ_PARAMS; i++) {
        const int x = col_x(i), y = db_y(s->value[i], 0), lit = i / WVUI_KNOBS == s->page, held = s->grab == i + 1;
        const int tenths = (int)((s->value[i] < 0.0f ? -s->value[i] : s->value[i]) * 10.0f + 0.5f);
        if (y < ZERO_Y)
            ui->fill(g, x + (COL_W - TRACK_W) / 2, y, TRACK_W, ZERO_Y - y, 0, WVUI_C_BLOCK);
        else if (y > ZERO_Y)
            ui->fill(g, x + (COL_W - TRACK_W) / 2, ZERO_Y, TRACK_W, y - ZERO_Y, 0, WVUI_C_BLOCK);
        ui->fill(g, x + (COL_W - KNOB_W) / 2 - 1, y - KNOB_H / 2 - 1, KNOB_W + 2, KNOB_H + 2, 4, WVUI_C_BG);
        ui->fill(g, x + (COL_W - KNOB_W) / 2, y - KNOB_H / 2, KNOB_W, KNOB_H, 3, held ? WVUI_C_BLOCK : WVUI_C_PRIMARY);
        ui->fill(g, x + (COL_W - KNOB_W) / 2 + 4, y, KNOB_W - 8, 1, 0, WVUI_C_BG);
        if (tenths)
            ui->format(text, sizeof text, F_TENTHS, s->value[i] < 0.0f ? '-' : '+', tenths / 10, tenths % 10);
        ui->word(g, x, 0, COL_W, tenths ? text : W_ZERO, WVUI_F_LABEL,
                 !tenths ? WVUI_C_QUIET : held ? WVUI_C_BLOCK : WVUI_C_PRIMARY);
        ui->word(g, x, NAME_Y, COL_W, NAME[i], WVUI_F_LABEL, lit ? WVUI_C_PRIMARY : WVUI_C_SECOND);
    }
}

/* ---------------------------------------------------------------- the screen */

/* A finger on the sliders. A tap brings a slider's three to the dock; a drag moves the slider the finger came down
   on, by as much as the finger moved along the track. */
static void on_plot(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct eq_ui *s = state;
    if (t->kind == WVUI_HOLD)
        return;
    if (t->kind == WVUI_TAP) {
        const int i = col_at(t->x);
        if (i >= 0 && s->page != i / WVUI_KNOBS) {
            s->page = (int8_t)(i / WVUI_KNOBS);
            ui->changed();
        }
        return;
    }
    if (t->kind == WVUI_DRAG_END) {
        if (s->grab) {
            s->grab = 0;
            ui->changed();
        }
        return;
    }
    if (t->first) {
        const int i = col_at(t->x - t->dx);
        struct wvui_param p;
        s->grab = 0;
        if (i >= 0 && ui->param(i, &p) == 0) {
            s->grab = (int8_t)(i + 1);
            s->start = p.value;
            s->page = (int8_t)(i / WVUI_KNOBS);
            ui->changed();
        }
    }
    if (s->grab)
        ui->set(s->grab - 1, geq_db(s->start - (float)t->dy / PX_DB));
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct eq_ui *s = state;
    (void)w; (void)h;
    wvui_obj *card = ui->box(0, WVUI_GUTTER, 0, WVUI_W - 2 * WVUI_GUTTER, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->plot = ui->box(card, PLOT_X, PLOT_Y, PLOT_W, PLOT_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->plot, draw);
    ui->on_touch(s->plot, on_plot, 0);
    s->grab = 0;                                /* (made again: no finger on it) */
}

static void open(void *state, const struct wvui *ui, int param)
{
    struct eq_ui *s = state;
    (void)ui;
    if (param >= 0 && param < GEQ_PARAMS)       /* the three of the row the edit screen was on */
        s->page = (int8_t)(param / WVUI_KNOBS);
}

static void refresh(void *state, const struct wvui *ui)
{
    struct eq_ui *s = state;
    struct wvui_param p;
    for (int i = 0; i < GEQ_PARAMS; i++) {
        if (ui->param(i, &p) != 0)
            return;                             /* not this block's list */
        s->value[i] = p.value;
    }
    for (int c = 0; c < WVUI_KNOBS; c++) {
        const int i = s->page * WVUI_KNOBS + c;
        ui->dock_param(c, i < GEQ_PARAMS ? i : -1, WVUI_VALUE, 0);
    }
    compute(s);
    ui->redraw(s->plot);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct eq_ui *s = state;
    if (in->control != WVUI_MENU || in->kind != WVUI_TURN)
        return 0;                               /* the knobs, EFX and MENU pressed: the firmware's */
    s->page = (int8_t)(((s->page + in->delta) % PAGES + PAGES) % PAGES);
    ui->changed();
    return 1;
}

const struct wvui_editor graphic_eq_editor = {
    WVUI_EDITOR, .state_size = sizeof(struct eq_ui), .flags = WVUI_PILLS,
    .create = create, .open = open, .refresh = refresh, .input = input,
};
