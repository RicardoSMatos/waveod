/*
 * Pro EQ's own editor (sdk/wvui.h): the curve the block's eight stages make together, a handle on each stage. The
 * block is the global EQ in the chain, and this is the global EQ's screen (ui/screens/scr_eq.c) for it, drawn with
 * the editors' table. The edit screen's pills stay on top, "Curve" lit.
 *
 *   the curve     what the block does to the sound from 20 Hz to 20 kHz, +-24 dB: every stage and the level, the
 *                 global EQ's own sum (dsp/global_eq.h) for the block's knobs (blocks/pro_eq_view.h)
 *   the handles   LC, LS, 1-4, HS, HC: a shelf or a band at its frequency and gain, a cut on the curve at its
 *                 frequency. One that does nothing (a gain of 0 dB, a cut at Off) is grey; the selected one has
 *                 the ring, and its name and values are written at the top. Handles that would cover each other
 *                 show side by side (as on the global EQ's screen): only where they show moves
 *
 * The dock is the selected stage's: its frequency, its gain (a cut has none) and, always, the level. Not the edit
 * screen's rows of three, which split a band's frequency and gain over two rows.
 *
 * Controls: MENU turns = the next stage, knobs 1-3 = the dock's. Touch: a tap on a handle selects it; a drag on a
 * handle moves its stage from where it stands, sideways the frequency and up / down the gain (a cut: sideways
 * only, its far end is Off). A tap sets nothing; the cards of the dock as on the edit screen.
 */
#include "dsp/fmath.h"
#include "dsp/global_eq.h"
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include "ui/i18n.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#include "blocks/pro_eq_view.h"      /* ... and the block's knobs as the global EQ's (after it, then) */

_Static_assert(PEV_PARAMS == PRO_EQ_EDITOR_PARAMS, "the editor's block: every knob of pro_eq_view.h");

#define CARD_H    128
#define PLOT_X    6                             /* the drawing in its card */
#define PLOT_Y    4
#define PLOT_W    (WVUI_W - 2 * WVUI_GUTTER - 2 * PLOT_X)
#define PLOT_H    (CARD_H - 2 * PLOT_Y)
#define POINTS    112                           /* the curve's, from edge to edge */
#define DB_RANGE  24.0f                         /* the curve: +-24 dB, so a handle at +-20 shows whole */
#define HANDLE    22                            /* a handle's diameter */
#define MARGIN    (HANDLE / 2 + 5)              /* 20 Hz and 20 kHz this far inside, so their handles show whole */
#define AXIS_W    (PLOT_W - 2 * MARGIN)
#define HIT_PX    28                            /* a finger this close to a handle is on it */
#define STEP      (HANDLE + 2)                  /* handles side by side */
#define HX_LO     (HANDLE / 2 + 1)
#define HX_HI     (PLOT_W - 1 - HX_LO)
#define TEXT_Y    3
#define NAMES_Y   (PLOT_H - 16)
#define HZ_LO     10.0f                         /* the curve past the axis' ends: not under this, */
#define HZ_HI     21000.0f                      /* nor over this (half the rate is 22050) */

struct curve_ui {
    wvui_obj *plot;
    int8_t sel;                                 /* the selected stage */
    int8_t grab;                                /* the stage under the finger + 1, 0 = none */
    uint8_t drawn;                              /* the curve is computed */
    uint8_t moved;                              /* this drag went sideways (1), up or down (2) */
    int16_t drag_x;                             /* where the stage under the finger was when it came down, */
    float start_hz, start_db;                   /* and what it was set to */
    float value[PEV_PARAMS];
    float key[PEV_PARAMS];                      /* what the curve was computed for */
    int16_t y[POINTS];
    int16_t rx[PEV_STAGES], ry[PEV_STAGES];     /* where the stages are (frequency, gain) */
    int16_t hx[PEV_STAGES], hy[PEV_STAGES];     /* where their handles show: apart, inside the card */
    char ftext[24], gtext[24];                  /* the selected stage's values, as the pedal writes them */
};

/* the words, each a constant with a name: a text written where it is used goes to the firmware's own memory, not
   with the rest of this file */
/* (the handles' marks and the frequencies are the global EQ's screen's own words. Written as that screen writes
   them they would be the same constants as its texts, and the build then keeps those apart from the firmware's
   other texts, 20 bytes more of the fast memory: so each of these has a length of its own) */
static const char W_LC[4] = "LC";
static const char W_LS[4] = "LS";
static const char W_1[4] = "1";
static const char W_2[4] = "2";
static const char W_3[4] = "3";
static const char W_4[4] = "4";
static const char W_HS[4] = "HS";
static const char W_HC[4] = "HC";
static const char W_100[8] = "100 Hz";
static const char W_1K[8] = "1 kHz";
static const char W_10K[8] = "10 kHz";
static const char F_TWO[] = "%s  %s";
static const char F_THREE[] = "%s  %s  %s";

static const char *const MARK[PEV_STAGES] = { W_LC, W_LS, W_1, W_2, W_3, W_4, W_HS, W_HC };
static const uint16_t NAME[PEV_STAGES] = {
    MSG_EQ_LOW_CUT, MSG_EQ_LOW_SHELF, MSG_EQ_BAND_1, MSG_EQ_BAND_2, MSG_EQ_BAND_3, MSG_EQ_BAND_4, MSG_EQ_HIGH_SHELF,
    MSG_EQ_HIGH_CUT,
};
static const uint16_t GRID_HZ[3] = { 100, 1000, 10000 };
static const char *const GRID_NAME[3] = { W_100, W_1K, W_10K };

/* ---------------------------------------------------------------- the drawing's scale (20 Hz .. 20 kHz) */

static int x_of_hz(float hz)
{
    float f = logf(hz * 0.05f) * (1.0f / 6.9077553f);          /* log(hz / 20) / log(1000) */
    f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
    return MARGIN + (int)((float)(AXIS_W - 1) * f + 0.5f);
}

static float hz_of_x(int x)
{
    return 20.0f * fm_pow10(3.0f * (float)(x - MARGIN) / (float)(AXIS_W - 1));
}

static int y_of_db(float db)
{
    db = db > DB_RANGE ? DB_RANGE : db < -DB_RANGE ? -DB_RANGE : db;
    return (int)((float)(PLOT_H - 1) * 0.5f * (1.0f - db / DB_RANGE) + 0.5f);
}

/* ---------------------------------------------------------------- the handles */

static int touching(const struct curve_ui *s, int a, int b)
{
    const int dx = s->hx[a] - s->hx[b], dy = s->hy[a] - s->hy[b];
    return dx <= STEP && dx >= -STEP && dy < HANDLE && dy > -HANDLE;   /* side by side counts: a group stays one */
}

/* Where the handles show (display only: what a stage is set to, and what a drag sets, is rx / ry). Handles whose
   circles would touch make a group, laid side by side in the order of their frequencies, centred on where they
   are, inside the card; groups that then touch merge and are laid again. Up / down they stay. */
static void spread(struct curve_ui *s)
{
    int order[PEV_STAGES];
    for (int i = 0; i < PEV_STAGES; i++) {      /* by frequency, the stages' own order on a tie */
        int k = i;
        while (k > 0 && s->rx[order[k - 1]] > s->rx[i]) {
            order[k] = order[k - 1];
            k--;
        }
        order[k] = i;
    }
    for (int b = 0; b < PEV_STAGES; b++) {
        const int y = s->ry[b];
        s->hx[b] = s->rx[b];
        s->hy[b] = (int16_t)(y < HX_LO ? HX_LO : y > PLOT_H - 1 - HX_LO ? PLOT_H - 1 - HX_LO : y);
    }
    for (int pass = 0; pass < PEV_STAGES; pass++) {
        int moved = 0;
        for (int i = 0; i < PEV_STAGES;) {
            int j = i + 1;                      /* the group order[i .. j-1] */
            for (int in = 1; in && j < PEV_STAGES;) {
                in = 0;
                for (int k = i; k < j && !in; k++)
                    in = touching(s, order[j], order[k]);
                j += in;
            }
            if (j - i > 1) {
                int sum = 0;
                for (int k = i; k < j; k++)
                    sum += s->rx[order[k]];
                const int w = (j - i - 1) * STEP;
                int left = sum / (j - i) - w / 2;
                left = left < HX_LO ? HX_LO : left + w > HX_HI ? HX_HI - w : left;
                for (int k = i; k < j; k++) {
                    const int x = left + (k - i) * STEP;
                    moved |= s->hx[order[k]] != x;
                    s->hx[order[k]] = (int16_t)x;
                }
            }
            i = j;
        }
        if (!moved)
            break;
    }
}

/* the handle nearest to (x, y), -1 = none close enough */
static int handle_at(const struct curve_ui *s, int x, int y)
{
    int best = -1, best_d = HIT_PX * HIT_PX;
    for (int b = 0; b < PEV_STAGES; b++) {
        const int dx = x - s->hx[b], dy = y - s->hy[b], d2 = dx * dx + dy * dy;
        if (d2 < best_d || (d2 == best_d && b == s->sel)) {
            best = b;
            best_d = d2;
        }
    }
    return best;
}

/* the curve and the handles' places, when a knob moved */
static void compute(struct curve_ui *s)
{
    float eq[EQ_PARAMS];
    int same = s->drawn;
    for (int i = 0; i < PEV_PARAMS; i++) {
        same = same && s->key[i] == s->value[i];
        s->key[i] = s->value[i];
    }
    if (same)
        return;
    pev_global(s->value, eq);
    for (int i = 0; i < POINTS; i++) {
        float hz = hz_of_x((PLOT_W - 1) * i / (POINTS - 1));
        hz = hz < HZ_LO ? HZ_LO : hz > HZ_HI ? HZ_HI : hz;
        s->y[i] = (int16_t)y_of_db(global_eq_response_db(eq, hz));
    }
    for (int b = 0; b < PEV_STAGES; b++) {
        const struct pev_stage *st = &PEV_STAGE[b];
        const float hz = s->value[st->f];
        s->rx[b] = (int16_t)x_of_hz(hz);
        /* a stage with a gain sits at its gain; a cut on the curve, where its slope is */
        s->ry[b] = (int16_t)y_of_db(st->g >= 0 ? s->value[st->g]
                                               : global_eq_response_db(eq, hz < 20.0f ? 20.0f : hz));
    }
    spread(s);
    s->drawn = 1;
}

/* ---------------------------------------------------------------- drawing */

static void handle(const struct curve_ui *s, const struct wvui *ui, wvui_gfx *g, int b)
{
    const int cur = b == s->sel, live = pev_live(s->value, b);
    const uint32_t fill = cur && live ? WVUI_C_BLOCK : live ? WVUI_C_PICKED : WVUI_C_SURFACE;
    ui->disc(g, s->hx[b], s->hy[b], HANDLE / 2, fill, cur ? WVUI_C_PRIMARY : WVUI_C_NONE, 2);
    ui->word(g, s->hx[b] - HANDLE / 2, s->hy[b] - ui->line_height(WVUI_F_LABEL) / 2, HANDLE, MARK[b], WVUI_F_LABEL,
             cur && live ? WVUI_C_BG : live ? WVUI_C_PRIMARY : WVUI_C_QUIET);
}

static void draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct curve_ui *s = state;
    const struct pev_stage *st = &PEV_STAGE[s->sel];
    char text[72];
    (void)w; (void)h;
    for (int i = 0; i < 3; i++) {
        const int x = x_of_hz((float)GRID_HZ[i]);
        ui->fill(g, x, 0, 1, PLOT_H, 0, WVUI_C_SURFACE);
        ui->word(g, x - 30, NAMES_Y, 60, GRID_NAME[i], WVUI_F_LABEL, WVUI_C_QUIET);
    }
    ui->fill(g, 0, y_of_db(0.0f), PLOT_W, 1, 0, WVUI_C_MID);
    if (!s->drawn)
        return;
    ui->curve(g, 0, s->y, POINTS, PLOT_W, 2, WVUI_C_BLOCK);
    for (int b = 0; b < PEV_STAGES; b++)
        if (b != s->sel)
            handle(s, ui, g, b);
    handle(s, ui, g, s->sel);                   /* the selected one last, on top */

    /* its name and values, at the side its handle is not */
    if (st->g >= 0)
        ui->format(text, sizeof text, F_THREE, T(NAME[s->sel]), s->ftext, s->gtext);
    else
        ui->format(text, sizeof text, F_TWO, T(NAME[s->sel]), s->ftext);
    const int tw = ui->text_width(text, WVUI_F_LABEL);
    ui->word(g, s->hx[s->sel] < PLOT_W / 2 ? PLOT_W - 6 - tw : 6, TEXT_Y, tw, text, WVUI_F_LABEL,
             s->grab ? WVUI_C_BLOCK : WVUI_C_SECOND);
}

/* ---------------------------------------------------------------- the screen */

/* A finger on the curve. A tap on a handle selects its stage; a drag moves the stage whose handle the finger came
   down on, from what the stage is set to (a handle shown aside moves no setting, and neither does where the
   finger landed on it): the frequency by the octaves the finger went sideways, the gain by the dB it went up or
   down. A drag that never went sideways leaves the frequency as it is, to the hertz, and one that never went up
   or down the gain. */
static void on_plot(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct curve_ui *s = state;
    if (t->kind == WVUI_HOLD)
        return;
    if (t->kind == WVUI_TAP) {
        const int b = handle_at(s, t->x, t->y);
        if (b >= 0 && b != s->sel) {
            s->sel = (int8_t)b;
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
        const int b = s->drawn ? handle_at(s, t->x - t->dx, t->y - t->dy) : -1;
        struct wvui_param p;
        s->grab = 0;
        if (b >= 0 && ui->param(PEV_STAGE[b].f, &p) == 0) {
            s->grab = (int8_t)(b + 1);
            s->sel = (int8_t)b;
            s->moved = 0;
            s->drag_x = s->rx[b];
            s->start_hz = p.value < 20.0f ? 20.0f : p.value;    /* (a low cut that is off: from 20 Hz) */
            s->start_db = PEV_STAGE[b].g >= 0 && ui->param(PEV_STAGE[b].g, &p) == 0 ? p.value : 0.0f;
            ui->changed();
        }
    }
    if (!s->grab)
        return;
    const struct pev_stage *st = &PEV_STAGE[s->grab - 1];
    s->moved |= (uint8_t)((t->dx ? 1 : 0) | (t->dy ? 2 : 0));
    if (s->moved & 1) {
        const int x = s->drag_x + t->dx;
        float hz = s->start_hz * fm_pow10(3.0f * (float)t->dx / (float)(AXIS_W - 1));
        hz = hz < 20.0f ? 20.0f : hz > 20000.0f ? 20000.0f : hz;
        if (st->f == PEV_LOCUT && x <= MARGIN)
            hz = PEV_LOCUT_OFF;                 /* the far left: the low cut off */
        if (st->f == PEV_HICUT && x >= PLOT_W - 1 - MARGIN)
            hz = PEV_HICUT_OFF;                 /* the far right: the high cut off */
        ui->set(st->f, hz);
    }
    if (st->g >= 0 && (s->moved & 2))
        ui->set(st->g, s->start_db - (float)t->dy * (2.0f * DB_RANGE / (float)(PLOT_H - 1)));
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct curve_ui *s = state;
    (void)w; (void)h;
    wvui_obj *card = ui->box(0, WVUI_GUTTER, 0, WVUI_W - 2 * WVUI_GUTTER, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->plot = ui->box(card, PLOT_X, PLOT_Y, PLOT_W, PLOT_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->plot, draw);
    ui->on_touch(s->plot, on_plot, 0);
    s->grab = 0;                                /* (made again: no finger on it) */
}

/* the stage a knob belongs to, -1 = the level. (A table written here, with this file: a search through PEV_STAGE
   the compiler turns into a table of its own, which it puts in the fast memory.) */
static const int8_t STAGE_OF[PEV_PARAMS] = { 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, -1 };
_Static_assert(PEV_LOCUT == 0 && PEV_LS_F == 1 && PEV_B1_F == 3 && PEV_B4_G == 10 && PEV_HS_G == 12 && PEV_HICUT == 13 &&
               PEV_LEVEL == 14, "STAGE_OF: the knobs in pro_eq_view.h's order");

static void open(void *state, const struct wvui *ui, int param)
{
    struct curve_ui *s = state;
    (void)ui;
    const int b = param >= 0 && param < PEV_PARAMS ? STAGE_OF[param] : -1;
    if (b >= 0)                                 /* the stage of the row the edit screen was on */
        s->sel = (int8_t)b;
}

static void refresh(void *state, const struct wvui *ui)
{
    struct curve_ui *s = state;
    const struct pev_stage *st = &PEV_STAGE[s->sel];
    struct wvui_param p;
    for (int i = 0; i < PEV_PARAMS; i++) {
        if (ui->param(i, &p) != 0)
            return;                             /* not this block's list */
        s->value[i] = p.value;
        if (i == st->f || i == st->g) {
            char *to = i == st->f ? s->ftext : s->gtext;
            int n = 0;
            for (; n < (int)sizeof s->ftext - 1 && p.text[n]; n++)
                to[n] = p.text[n];
            to[n] = 0;
        }
    }
    if (st->g >= 0) {
        ui->dock_param_as(0, st->f, T(MSG_EQ_FREQUENCY), 0, 0, 0, 0, 0);
        ui->dock_param_as(1, st->g, T(MSG_EQ_GAIN), 0, 0, 0, 0, 0);
    } else {
        ui->dock_param(0, st->f, WVUI_VALUE, 0);
        ui->dock_param(1, -1, WVUI_VALUE, 0);
    }
    ui->dock_param(2, PEV_LEVEL, WVUI_VALUE, 0);
    compute(s);
    ui->redraw(s->plot);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct curve_ui *s = state;
    if (in->control != WVUI_MENU || in->kind != WVUI_TURN)
        return 0;                               /* the knobs, EFX and MENU pressed: the firmware's */
    s->sel = (int8_t)(((s->sel + in->delta) % PEV_STAGES + PEV_STAGES) % PEV_STAGES);
    ui->changed();
    return 1;
}

const struct wvui_editor pro_eq_editor = {
    WVUI_EDITOR, .state_size = sizeof(struct curve_ui), .flags = WVUI_PILLS,
    .create = create, .open = open, .refresh = refresh, .input = input,
};
