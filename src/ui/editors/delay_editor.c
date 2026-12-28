/*
 * The Delay's own editor (sdk/wvui.h): its repeats along a line of time, as a note played once would come back.
 * The edit screen's pills stay on top, "Echoes" lit.
 *
 *   the line      time from the note (the grey bar at the left, as loud as the Mix leaves it) to the right; the
 *                 left side's repeats stand on it and the right side's hang from it, so a type heard in the middle
 *                 shows the same both ways, Ping-Pong alternates and a type whose right side is shorter drifts
 *   a repeat      a bar where it comes back, as tall as it is loud: a scale of dB from +6 (a full Ping-Pong
 *                 repeat) down to -54, where it ends. The sums are the block's own (blocks/delay_echoes.h): the
 *                 Time or its division of the tempo, the Feedback through the type's routing, the Mix. Not the
 *                 loop's tone: a type that darkens or squeezes its repeats shows them as a plain one's
 *   the beats     the tempo's beats behind the repeats (every fourth one stronger; too close together, only
 *                 those), so a free Time shows where it falls against them
 *   the scale     the line is as long as shows five to ten repeats; it grows and shrinks in steps as the Time
 *                 changes, and stays as it is while a finger moves the Time
 *
 * The dock has three knobs at a time, in the edit screen's own rows: Type / Time / Feedback, Mix / Level / Low
 * Cut, High Cut / Mod Rate / Mod Depth, Sync.
 *
 * Controls: MENU turns = the next three, knobs 1-3 = the dock's. Touch: a drag sideways moves the Time, as far as
 * the finger moves along the line (with Sync on, to the division nearest to there); a drag up or down the
 * Feedback, a pixel a per cent; both from where they stand, never to where the finger landed. A tap brings Time
 * and Feedback to the dock; the cards of the dock as on the edit screen.
 */
#include "dsp/fmath.h"
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#include "blocks/delay_echoes.h"     /* ... and the block's sums this one draws (after it, then) */

_Static_assert(DLE_PARAMS == DELAY_EDITOR_PARAMS, "the editor's block: every knob of delay_echoes.h");

#define PAGES    ((DLE_PARAMS + WVUI_KNOBS - 1) / WVUI_KNOBS)
#define CARD_H   128
#define PLOT_X   6                              /* the drawing in its card */
#define PLOT_Y   4
#define PLOT_W   (WVUI_W - 2 * WVUI_GUTTER - 2 * PLOT_X)
#define PLOT_H   (CARD_H - 2 * PLOT_Y)
#define X0       18                             /* the note: time 0 */
#define PW       (PLOT_W - X0 - 6)              /* the line's length */
#define CY       60                             /* the line: the left side over it, the right under */
#define BAR_MAX  42                             /* a bar at TOP_DB */
#define TOP_DB   6.0f
#define FLOOR_DB (-54.0f)
#define PX_DB    ((float)BAR_MAX / (TOP_DB - FLOOR_DB))
#define TEXT_Y   104                            /* the texts under the bars (those over them: 0) */
#define WINDOWS  11
#define FIT      5.0f                           /* a line chosen anew: at least this many Times long */
#define GRAB_TIME 1
#define GRAB_FB   2

struct echo_ui {
    wvui_obj *plot;
    int8_t page;
    int8_t grab;                                /* what the finger moves: GRAB_*, 0 = nothing */
    int8_t win;                                 /* the line's length: WIN[win - 1], 0 = not chosen yet */
    uint8_t synced;
    uint16_t bpm;
    int16_t first;                              /* the first repeat of the left side, pixels from the note */
    uint8_t dry;                                /* the note's bar */
    float start;                                /* what the finger moves, when it came down (the Time: s) */
    float beat;                                 /* a beat in pixels */
    float k[DLE_PARAMS];
    char time[32], tempo[12];
    uint8_t up[PW], down[PW];                   /* the bars, a pixel a column: the left side's, the right's */
};

/* the words, each a constant with a name: a text written where it is used goes to the firmware's own memory, not
   with the rest of this file */
static const char W_30[] = "30 ms";
static const char W_60[] = "60 ms";
static const char W_125[] = "125 ms";
static const char W_250[] = "250 ms";
static const char W_500[] = "500 ms";
static const char W_1[] = "1 s";
static const char W_2[] = "2 s";
static const char W_4[] = "4 s";
static const char W_8[] = "8 s";
static const char W_16[] = "16 s";
static const char W_32[] = "32 s";
static const char W_ZERO[] = "0";
static const char W_L[] = "L";
static const char W_R[] = "R";
static const char F_TEMPO[] = "%d BPM";
static const char F_DIVISION[] = "%s   ";
static const char D_1[] = "1/1";
static const char D_2[] = "1/2";
static const char D_2D[] = "1/2D";
static const char D_2T[] = "1/2T";
static const char D_4[] = "1/4";
static const char D_4D[] = "1/4D";
static const char D_4T[] = "1/4T";
static const char D_8[] = "1/8";
static const char D_8D[] = "1/8D";
static const char D_8T[] = "1/8T";
static const char D_16[] = "1/16";
static const char F_MS[] = "%d ms";
static const char F_MS2[] = "%d / %d ms";

/* the line's lengths, s */
static const float WIN[WINDOWS] = { 0.03f, 0.06f, 0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f };
static const char *const WIN_NAME[WINDOWS] = { W_30, W_60, W_125, W_250, W_500, W_1, W_2, W_4, W_8, W_16, W_32 };
/* Time's divisions with Sync on (model/param_format.c's), as the block reads the knob: a Time left out of their
   range plays the nearest end, and that is the one named */
static const char *const DIVISION[DLE_DIVISIONS] = { D_1, D_2, D_2D, D_2T, D_4, D_4D, D_4T, D_8, D_8D, D_8T, D_16 };

/* ---------------------------------------------------------------- the sums */

/* a bar for a repeat of this size (the note = 1): none under the scale's floor */
static int height(float a)
{
    if (!(a > 0.002f))
        return 0;
    const float h = (8.6858896f * logf(a) - FLOOR_DB) * PX_DB;
    return h < 2.0f ? 2 : h > (float)BAR_MAX ? BAR_MAX : (int)(h + 0.5f);
}

/* a bar w wide and h high around x: the taller stays where two meet */
static void put(uint8_t *v, float x, int w, int h)
{
    const int x0 = (int)(x + 0.5f) - w / 2;
    for (int i = 0; i < w; i++)
        if (x0 + i >= 0 && x0 + i < PW && v[x0 + i] < h)
            v[x0 + i] = (uint8_t)h;
}

/* the line's length for a Time: the one it has while the Time is a sixteenth to a quarter of it, else the shortest
   of at least FIT Times */
static void fit(struct echo_ui *s, float t)
{
    if (s->win && t * 16.0f >= WIN[s->win - 1] && t * 4.0f <= WIN[s->win - 1])
        return;
    int i = 0;
    while (i < WINDOWS - 1 && t * FIT > WIN[i] * 1.01f)   /* (a Time of a fifth of it and the read's own: still) */
        i++;
    s->win = (int8_t)(i + 1);
}

static void compute(struct echo_ui *s, const struct wvui *ui)
{
    struct dle e;
    const uint32_t beat = dle_beat_ms(s->bpm);
    dle_design(s->k, beat, &e);
    if (!s->grab)
        fit(s, e.time[0]);
    const float px = (float)PW / WIN[s->win - 1];
    const float gap = (e.time[0] < e.time[1] ? e.time[0] : e.time[1]) * px;
    const int w = gap >= 6.0f ? 3 : gap >= 3.0f ? 2 : 1;
    for (int i = 0; i < PW; i++)
        s->up[i] = s->down[i] = 0;
    s->first = (int16_t)(e.time[0] * px > (float)PW ? PW : (int)(e.time[0] * px + 0.5f));
    for (int n = 1; n <= PW; n++) {
        const float xl = (float)n * e.time[0] * px, xr = (float)n * e.time[1] * px;
        float l, r;
        if (xl >= (float)PW && xr >= (float)PW)
            break;
        dle_heard(&e, &l, &r);
        put(s->up, xl, w, height(l * e.wet));
        put(s->down, xr, w, height(r * e.wet));
        dle_next(&e);
    }
    s->dry = (uint8_t)height(e.dry);
    s->beat = (float)beat * 0.001f * px;

    /* the Time as its knob has it (a read adds half a ms of its own), the right side's by the type's ratio */
    const float sec = dle_seconds(s->k[DLE_TIME], s->synced, beat);
    const int ms_l = (int)(sec * 1000.0f + 0.5f);
    const int ms_r = (int)(sec * 1000.0f * (e.time[1] - DLE_LAT) / (e.time[0] - DLE_LAT) + 0.5f);
    int at = 0;
    if (s->synced)
        at = ui->format(s->time, sizeof s->time, F_DIVISION, DIVISION[dle_option(s->k[DLE_TIME], DLE_DIVISIONS)]);
    if (at < 0 || at > (int)sizeof s->time - 1)
        at = 0;
    if (ms_l == ms_r)
        ui->format(s->time + at, sizeof s->time - (unsigned)at, F_MS, ms_l);
    else
        ui->format(s->time + at, sizeof s->time - (unsigned)at, F_MS2, ms_l, ms_r);
    ui->format(s->tempo, sizeof s->tempo, F_TEMPO, (int)s->bpm);
}

/* ---------------------------------------------------------------- drawing */

static void draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct echo_ui *s = state;
    (void)w; (void)h;
    if (!s->win)
        return;
    /* the beats: each one when they are apart enough, else every fourth */
    {
        const int every = s->beat >= 10.0f ? 1 : s->beat >= 2.5f ? 4 : 0;
        for (int b = every; every && (float)b * s->beat < (float)PW; b += every)
            ui->fill(g, X0 + (int)((float)b * s->beat + 0.5f), CY - BAR_MAX, 1, 2 * BAR_MAX + 1, 0,
                     b % 4 == 0 && every == 1 ? WVUI_C_MID : WVUI_C_SURFACE);
    }
    ui->fill(g, X0 - 4, CY, PW + 8, 1, 0, WVUI_C_MID);
    ui->word(g, 0, CY - 19, 12, W_L, WVUI_F_LABEL, WVUI_C_QUIET);
    ui->word(g, 0, CY + 4, 12, W_R, WVUI_F_LABEL, WVUI_C_QUIET);
    if (s->dry)
        ui->fill(g, X0 - 1, CY - s->dry, 3, 2 * s->dry + 1, 0, WVUI_C_SECOND);
    ui->columns(g, X0, CY, s->up, PW, 1, 0, WVUI_C_BLOCK);
    ui->columns(g, X0, CY + 1, s->down, PW, 1, 1, WVUI_C_BLOCK);
    /* the first repeat: what a finger moves */
    ui->disc(g, X0 + s->first, CY, 5, s->grab == GRAB_TIME ? WVUI_C_BLOCK : WVUI_C_PRIMARY, WVUI_C_BG, 2);

    ui->word(g, X0, 0, ui->text_width(s->tempo, WVUI_F_LABEL), s->tempo, WVUI_F_LABEL, WVUI_C_QUIET);
    {
        const int tw = ui->text_width(s->time, WVUI_F_LABEL);
        ui->word(g, PLOT_W - 2 - tw, 0, tw, s->time, WVUI_F_LABEL,
                 s->grab == GRAB_TIME ? WVUI_C_BLOCK : WVUI_C_PRIMARY);
    }
    ui->word(g, X0 - 6, TEXT_Y, 12, W_ZERO, WVUI_F_LABEL, WVUI_C_QUIET);
    {
        const char *name = WIN_NAME[s->win - 1];
        const int tw = ui->text_width(name, WVUI_F_LABEL);
        ui->word(g, PLOT_W - 2 - tw, TEXT_Y, tw, name, WVUI_F_LABEL, WVUI_C_QUIET);
    }
}

/* ---------------------------------------------------------------- the screen */

/* A finger on the line. A tap brings Time and Feedback to the dock; a drag moves the one its first move chose:
   sideways the Time, by as much time as the finger moved along the line, up or down the Feedback. */
static void on_plot(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct echo_ui *s = state;
    if (t->kind == WVUI_HOLD || !s->win)
        return;
    if (t->kind == WVUI_TAP) {
        if (s->page) {
            s->page = 0;
            ui->changed();
        }
        return;
    }
    if (t->kind == WVUI_DRAG_END) {
        if (s->grab) {
            s->grab = 0;                        /* (the line's length fits the Time again) */
            ui->changed();
        }
        return;
    }
    const uint32_t beat = dle_beat_ms(s->bpm);
    if (t->first) {
        const int ax = t->dx < 0 ? -t->dx : t->dx, ay = t->dy < 0 ? -t->dy : t->dy;
        s->grab = ax >= ay ? GRAB_TIME : GRAB_FB;
        s->start = s->grab == GRAB_TIME ? dle_seconds(s->k[DLE_TIME], s->synced, beat) : s->k[DLE_FB];
        s->page = 0;
        ui->changed();
    }
    if (s->grab == GRAB_TIME) {
        const float sec = s->start + (float)t->dx * WIN[s->win - 1] / (float)PW;
        if (s->synced) {
            const int now = dle_option(s->k[DLE_TIME], DLE_DIVISIONS), to = dle_division(sec, beat, now);
            if (to != now)
                ui->set(DLE_TIME, (float)to);
        } else {
            ui->set(DLE_TIME, dle_clamp(sec * 1000.0f, 1.0f, 4000.0f));
        }
    } else if (s->grab == GRAB_FB) {
        ui->set(DLE_FB, dle_clamp(s->start - (float)t->dy, -100.0f, 100.0f));
    }
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct echo_ui *s = state;
    (void)w; (void)h;
    wvui_obj *card = ui->box(0, WVUI_GUTTER, 0, WVUI_W - 2 * WVUI_GUTTER, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->plot = ui->box(card, PLOT_X, PLOT_Y, PLOT_W, PLOT_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->plot, draw);
    ui->on_touch(s->plot, on_plot, 0);
    s->grab = 0;                                /* (made again: no finger on it) */
}

static void open(void *state, const struct wvui *ui, int param)
{
    struct echo_ui *s = state;
    (void)ui;
    if (param >= 0 && param < DLE_PARAMS)       /* the three of the row the edit screen was on */
        s->page = (int8_t)(param / WVUI_KNOBS);
}

static void refresh(void *state, const struct wvui *ui)
{
    struct echo_ui *s = state;
    struct wvui_param p;
    for (int i = 0; i < DLE_PARAMS; i++) {
        if (ui->param(i, &p) != 0)
            return;                             /* not this block's list */
        s->k[i] = p.value;
    }
    s->synced = s->k[DLE_SYNC] >= 0.5f;
    s->bpm = (uint16_t)ui->tempo();
    for (int c = 0; c < WVUI_KNOBS; c++) {
        const int i = s->page * WVUI_KNOBS + c;
        ui->dock_param(c, i < DLE_PARAMS ? i : -1, i == DLE_SYNC ? WVUI_OPTIONS : WVUI_VALUE, 0);
    }
    compute(s, ui);
    ui->redraw(s->plot);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct echo_ui *s = state;
    if (in->control != WVUI_MENU || in->kind != WVUI_TURN)
        return 0;                               /* the knobs, EFX and MENU pressed: the firmware's */
    s->page = (int8_t)(((s->page + in->delta) % PAGES + PAGES) % PAGES);
    ui->changed();
    return 1;
}

/* the tempo is not the block's: a tap, a clock or the preset's BPM changes it with nothing told to this screen */
static void live(void *state, const struct wvui *ui)
{
    const struct echo_ui *s = state;
    if (s->win && ui->tempo() != (int)s->bpm)
        ui->changed();
}

const struct wvui_editor delay_editor = {
    WVUI_EDITOR, .state_size = sizeof(struct echo_ui), .flags = WVUI_PILLS,
    .create = create, .open = open, .refresh = refresh, .input = input, .live = live,
};
