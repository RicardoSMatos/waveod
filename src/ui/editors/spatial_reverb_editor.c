/*
 * Spatial Reverb's own editor (sdk/wvui.h): the room, seen from above. The edit screen's pills stay on top, "Room"
 * lit; under them two drawings side by side:
 *
 *   the room     its floor to scale, the amplifier (a square), the listener (a head, turned to the amplifier) and
 *                the three points (numbered), each where its knobs put it; the sound's ways from the amplifier to
 *                the listener: straight, by each wall and by each point
 *   the echoes   what the listener gets and when, after the direct sound (the line at the left): a stick per
 *                reflection, as high as it is loud, the walls' grey, the points' white, the chosen point's in the
 *                block's colour as in the room; then the reverb's decay.
 *                Over it the time the room takes to fall 60 dB, under it the room's size with the height it comes to
 *
 * One of six things is chosen, and the dock has its knobs:
 *   the room      Width, Depth, Walls
 *   the source    Source X, Source Y, Mix
 *   the listener  Listener X, Listener Y, Mix
 *   a point       its X, its Y, Points (how much the three throw back)
 *
 * Controls: MENU turns = the thing chosen, knobs 1-3 = the dock's. Touch: a tap on a thing chooses it (elsewhere:
 * the room), a drag moves it; the cards of the dock as on the edit screen.
 *
 * All of it is the block's own sums (blocks/spatial_room.h) on the knobs as they are: the block gives no status.
 */
#include "dsp/fmath.h"
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#include "blocks/spatial_room.h"     /* ... and the block's sums this one draws (after it, then) */

_Static_assert(SPR_PARAMS == SPATIAL_REVERB_EDITOR_PARAMS, "the editor's block: every knob of spatial_room.h");

enum { SEL_ROOM, SEL_SOURCE, SEL_LISTENER, SEL_POINT, SELS = SEL_POINT + SPR_NPOINTS };
#define THINGS (SELS - 1)                       /* what has a place in the room: all but the room */

#define CARD_H   128
#define MAP_CARD 262
#define MAP_IN   6
#define MAP_W    (MAP_CARD - 2 * MAP_IN)
#define MAP_H    (CARD_H - 2 * MAP_IN)
#define EC_X     (WVUI_GUTTER + MAP_CARD + WVUI_GAP)
#define EC_CARD  (WVUI_W - WVUI_GUTTER - EC_X)
#define EC_IN    8
#define EC_W     (EC_CARD - 2 * EC_IN)
#define EC_H     MAP_H
#define PL_Y     22                             /* the echoes' drawing, in the card */
#define PL_H     72
#define TAIL_N   16                             /* the decay's points */
#define TAIL_TOP 0.45f                          /* where it starts, of the drawing's height */
#define GRAB_R   18                             /* a finger this near a thing has it */
#define POINT_R  7
#define FIRST_MS 26.6f                          /* the reverb's first line in the reference room (1277 / 48 kHz) */

struct room_ui {
    wvui_obj *map, *echo;
    int8_t sel;
    int8_t grab;                                /* the thing a drag moves (its SEL_), 0 = none */
    uint8_t drawn;
    uint8_t points_on;
    int16_t off_x, off_y;                       /* from the finger to the thing's middle */
    float key[SPR_PARAMS];                      /* what all of this was computed for */
    float scale, w, d;                          /* pixels a metre; the room */
    int16_t rx, ry, rw, rh;                     /* the floor on the drawing */
    int16_t x[THINGS], y[THINGS];               /* source, listener, the points */
    int16_t wx[4], wy[4];                       /* where each wall throws it back */
    int8_t nose_x, nose_y, ear_x, ear_y;        /* the listener: to the source, and to its right */
    uint8_t stick_x[SPR_TAPS], stick_h[SPR_TAPS];
    int16_t tail[TAIL_N];
    int16_t tail_x;                             /* < 0: the decay starts past the drawing */
    uint16_t span;                              /* the echoes' drawing, ms */
    uint16_t rt;                                /* hundredths of a second */
    uint16_t w_dm, d_dm, h_dm;                  /* tenths of a metre */
};

/* the words, each a constant with a name: a text written where it is used goes to the firmware's own memory, not
   with the rest of this file */
static const char W_ROOM[] = "Room";
static const char W_SOURCE[] = "Source";
static const char W_LISTENER[] = "Listener";
static const char W_POINT1[] = "Point 1";
static const char W_POINT2[] = "Point 2";
static const char W_POINT3[] = "Point 3";
static const char W_1[] = "1";
static const char W_2[] = "2";
static const char W_3[] = "3";
static const char F_SECONDS[] = "%d.%d%d s";
static const char F_MS[] = "%d ms";
static const char F_SIZE[] = "%d.%d x %d.%d x %d.%d m";

static const char *const NAME[SELS] = { W_ROOM, W_SOURCE, W_LISTENER, W_POINT1, W_POINT2, W_POINT3 };
static const char *const DIGIT[SPR_NPOINTS] = { W_1, W_2, W_3 };
static const int8_t KNOB[SELS][WVUI_KNOBS] = {
    { SPR_WIDTH, SPR_DEPTH, SPR_WALLS },
    { SPR_SRC_X, SPR_SRC_Y, SPR_MIX },
    { SPR_LIS_X, SPR_LIS_Y, SPR_MIX },
    { SPR_P1_X, SPR_P1_Y, SPR_POINTS },
    { SPR_P2_X, SPR_P2_Y, SPR_POINTS },
    { SPR_P3_X, SPR_P3_Y, SPR_POINTS },
};
/* the row the edit screen was on -> the thing whose knobs it has */
static const int8_t OF_ROW[SPR_PARAMS / WVUI_KNOBS] = { SEL_ROOM, SEL_SOURCE, SEL_LISTENER, SEL_POINT, SEL_POINT + 2 };

/* ---------------------------------------------------------------- the sums */

static int rnd(float v)
{
    return (int)(v < 0.0f ? v - 0.5f : v + 0.5f);
}

/* Everything the two drawings show, when a knob changed. 1 = computed again, 0 = as it was, -1 = not this block's
   list. */
static int compute(struct room_ui *s, const struct wvui *ui)
{
    float k[SPR_PARAMS];
    struct wvui_param p;
    int same = s->drawn;
    for (int i = 0; i < SPR_PARAMS; i++) {
        if (ui->param(i, &p) != 0)
            return -1;
        k[i] = p.value;
        if (k[i] != s->key[i])
            same = 0;
    }
    if (same)
        return 0;
    for (int i = 0; i < SPR_PARAMS; i++)
        s->key[i] = k[i];
    s->drawn = 1;
    struct spr_room room;
    struct spr_geo g;
    spr_room(&room, k);
    spr_geo(&room, &g);
    /* the floor, as large as the drawing takes it */
    const float sw = (float)MAP_W / room.w, sd = (float)MAP_H / room.d, sc = sw < sd ? sw : sd;
    s->scale = sc;
    s->w = room.w;
    s->d = room.d;
    s->rw = (int16_t)rnd(room.w * sc);
    s->rh = (int16_t)rnd(room.d * sc);
    s->rx = (int16_t)((MAP_W - s->rw) / 2);
    s->ry = (int16_t)((MAP_H - s->rh) / 2);
    const float ox = (float)s->rx, oy = (float)s->ry;
    s->x[0] = (int16_t)rnd(ox + room.sx * sc);
    s->y[0] = (int16_t)rnd(oy + room.sy * sc);
    s->x[1] = (int16_t)rnd(ox + room.lx * sc);
    s->y[1] = (int16_t)rnd(oy + room.ly * sc);
    for (int i = 0; i < SPR_NPOINTS; i++) {
        s->x[2 + i] = (int16_t)rnd(ox + room.px[i] * sc);
        s->y[2 + i] = (int16_t)rnd(oy + room.py[i] * sc);
    }
    for (int i = 0; i < 4; i++) {
        s->wx[i] = (int16_t)rnd(ox + g.tap[i].x * sc);
        s->wy[i] = (int16_t)rnd(oy + g.tap[i].y * sc);
    }
    s->points_on = room.level > 0.0f;
    {                                           /* the listener faces the source (as the block has it) */
        float fx = room.sx - room.lx, fy = room.sy - room.ly;
        const float l = spr_sqrt(fx * fx + fy * fy);
        if (l > 0.05f)
            fx /= l, fy /= l;
        else
            fx = 0.0f, fy = -1.0f;
        s->nose_x = (int8_t)rnd(9.0f * fx);
        s->nose_y = (int8_t)rnd(9.0f * fy);
        s->ear_x = (int8_t)rnd(-6.0f * fy);
        s->ear_y = (int8_t)rnd(6.0f * fx);
    }
    /* the echoes: the drawing as long as the last one that is heard asks */
    float last = 0.0f;
    for (int t = 0; t < SPR_TAPS; t++) {
        const float gain = g.tap[t].gain[0] > g.tap[t].gain[1] ? g.tap[t].gain[0] : g.tap[t].gain[1];
        const float ms = 0.5f * (g.tap[t].ms[0] + g.tap[t].ms[1]);
        if (gain > 0.02f && ms > last)
            last = ms;
    }
    s->span = (uint16_t)(last <= 45.0f ? 50 : last <= 90.0f ? 100 : 200);
    for (int t = 0; t < SPR_TAPS; t++) {
        float gain = g.tap[t].gain[0] > g.tap[t].gain[1] ? g.tap[t].gain[0] : g.tap[t].gain[1];
        const float ms = 0.5f * (g.tap[t].ms[0] + g.tap[t].ms[1]), at = ms / (float)s->span * (float)(EC_W - 3);
        gain = gain > 1.0f ? 1.0f : gain;
        s->stick_x[t] = (uint8_t)(at > (float)(EC_W - 3) ? EC_W - 3 : rnd(at));
        s->stick_h[t] = (uint8_t)(ms > (float)s->span ? 0 : rnd(gain * (float)PL_H));
    }
    {                                           /* the decay: from the reverb's first line on, 60 dB in the room's time */
        const float t0 = FIRST_MS * g.size, span = (float)s->span;
        s->tail_x = (int16_t)(t0 < span ? rnd(t0 / span * (float)EC_W) : -1);
        for (int i = 0; i < TAIL_N && s->tail_x >= 0; i++) {
            const float t = (span - t0) * (float)i / (float)(TAIL_N - 1) * 0.001f;
            const float a = TAIL_TOP * expf(-6.907755f * t / g.rt);            /* 10^(-3 t / rt) */
            s->tail[i] = (int16_t)(PL_Y + PL_H - rnd(a * (float)PL_H));
        }
    }
    s->rt = (uint16_t)rnd(g.rt * 100.0f);
    s->w_dm = (uint16_t)rnd(room.w * 10.0f);
    s->d_dm = (uint16_t)rnd(room.d * 10.0f);
    s->h_dm = (uint16_t)rnd(g.h * 10.0f);
    return 1;
}

/* a place in the room, metres from a wall, as the knob's 0..100 % */
static float percent(float m, float size)
{
    const float v = (m / size - SPR_MARGIN) / (1.0f - 2.0f * SPR_MARGIN) * 100.0f;
    return (float)rnd(v < 0.0f ? 0.0f : v > 100.0f ? 100.0f : v);
}

/* the thing at (x, y) of the room's drawing: its SEL_, or 0 */
static int thing_at(const struct room_ui *s, int x, int y)
{
    int best = 0, near = GRAB_R * GRAB_R + 1;
    for (int i = 0; i < THINGS; i++) {
        const int dx = x - s->x[i], dy = y - s->y[i], d2 = dx * dx + dy * dy;
        if (d2 < near) {
            near = d2;
            best = i + 1;
        }
    }
    return best;
}

/* ---------------------------------------------------------------- drawing */

static void way(const struct wvui *ui, wvui_gfx *g, const struct room_ui *s, int x, int y, uint32_t colour)
{
    ui->line(g, s->x[0], s->y[0], x, y, 1, colour);
    ui->line(g, x, y, s->x[1], s->y[1], 1, colour);
}

static void draw_map(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct room_ui *s = state;
    (void)w; (void)h;
    if (!s->drawn)
        return;
    const int x0 = s->rx, y0 = s->ry, x1 = s->rx + s->rw, y1 = s->ry + s->rh, lh = ui->line_height(WVUI_F_LABEL);
    const uint32_t wall = s->sel == SEL_ROOM ? WVUI_C_BLOCK : WVUI_C_SECOND;
    ui->fill(g, x0, y0, s->rw, s->rh, 0, WVUI_C_DEEP);
    for (int i = 0; i < 4; i++)                                 /* by the walls */
        way(ui, g, s, s->wx[i], s->wy[i], WVUI_C_MID);
    for (int i = 0; i < SPR_NPOINTS; i++)                       /* by the points; the chosen one's over the others */
        if (s->points_on && s->sel != SEL_POINT + i)
            way(ui, g, s, s->x[2 + i], s->y[2 + i], WVUI_C_QUIET);
    if (s->sel >= SEL_POINT)
        way(ui, g, s, s->x[s->sel - 1], s->y[s->sel - 1], s->points_on ? WVUI_C_BLOCK : WVUI_C_QUIET);
    ui->line(g, s->x[0], s->y[0], s->x[1], s->y[1], 1,
             s->sel == SEL_SOURCE || s->sel == SEL_LISTENER ? WVUI_C_BLOCK : WVUI_C_SECOND);
    ui->line(g, x0, y0, x1, y0, 2, wall);
    ui->line(g, x1, y0, x1, y1, 2, wall);
    ui->line(g, x1, y1, x0, y1, 2, wall);
    ui->line(g, x0, y1, x0, y0, 2, wall);
    for (int i = 0; i < SPR_NPOINTS; i++) {
        const uint32_t c = s->sel == SEL_POINT + i ? WVUI_C_BLOCK : s->points_on ? WVUI_C_PRIMARY : WVUI_C_QUIET;
        ui->disc(g, s->x[2 + i], s->y[2 + i], POINT_R, WVUI_C_DEEP, c, 2);
        ui->word(g, s->x[2 + i] - POINT_R, s->y[2 + i] - lh / 2, 2 * POINT_R + 1, DIGIT[i], WVUI_F_LABEL, c);
    }
    {
        const uint32_t c = s->sel == SEL_SOURCE ? WVUI_C_BLOCK : WVUI_C_PRIMARY;
        ui->fill(g, s->x[0] - 7, s->y[0] - 7, 15, 15, 3, c);
        ui->disc(g, s->x[0], s->y[0], 4, WVUI_C_DEEP, WVUI_C_NONE, 0);
    }
    {
        const uint32_t c = s->sel == SEL_LISTENER ? WVUI_C_BLOCK : WVUI_C_PRIMARY;
        const int x = s->x[1], y = s->y[1];
        ui->line(g, x, y, x + s->nose_x, y + s->nose_y, 3, c);
        ui->disc(g, x + s->ear_x, y + s->ear_y, 2, c, WVUI_C_NONE, 0);
        ui->disc(g, x - s->ear_x, y - s->ear_y, 2, c, WVUI_C_NONE, 0);
        ui->disc(g, x, y, 5, c, WVUI_C_DEEP, 1);
    }
}

static void draw_echo(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct room_ui *s = state;
    const int lh = ui->line_height(WVUI_F_LABEL), base = PL_Y + PL_H;
    char text[28];
    (void)w; (void)h;
    if (!s->drawn)
        return;
    ui->word(g, 0, 0, ui->text_width(NAME[s->sel], WVUI_F_TAG), NAME[s->sel], WVUI_F_TAG, WVUI_C_BLOCK);
    ui->format(text, sizeof text, F_SECONDS, s->rt / 100, s->rt / 10 % 10, s->rt % 10);
    int tw = ui->text_width(text, WVUI_F_TAG);
    ui->word(g, EC_W - tw, 0, tw, text, WVUI_F_TAG, WVUI_C_PRIMARY);
    ui->format(text, sizeof text, F_MS, s->span);
    tw = ui->text_width(text, WVUI_F_LABEL);
    ui->word(g, EC_W - tw, PL_Y, tw, text, WVUI_F_LABEL, WVUI_C_QUIET);
    ui->fill(g, 0, base, EC_W, 1, 0, WVUI_C_MID);
    if (s->tail_x >= 0)
        ui->curve(g, s->tail_x, s->tail, TAIL_N, EC_W - s->tail_x, 2, WVUI_C_SECOND);
    ui->fill(g, 0, PL_Y, 2, PL_H, 0, WVUI_C_PRIMARY);            /* the direct sound */
    for (int t = 0; t < SPR_TAPS; t++) {
        const int point = t >= SPR_POINT, chosen = point && s->sel == SEL_POINT + t - SPR_POINT;
        if (s->stick_h[t] && !chosen)
            ui->fill(g, 3 + s->stick_x[t] - 1, base - s->stick_h[t], 3, s->stick_h[t], 0,
                     point ? WVUI_C_PRIMARY : WVUI_C_MID);
    }
    if (s->sel >= SEL_POINT) {                                  /* the chosen point's, over the others */
        const int t = SPR_POINT + s->sel - SEL_POINT;
        if (s->stick_h[t])
            ui->fill(g, 3 + s->stick_x[t] - 1, base - s->stick_h[t], 3, s->stick_h[t], 0, WVUI_C_BLOCK);
    }
    ui->format(text, sizeof text, F_SIZE, s->w_dm / 10, s->w_dm % 10, s->d_dm / 10, s->d_dm % 10, s->h_dm / 10,
               s->h_dm % 10);
    ui->word(g, 0, EC_H - lh, EC_W, text, WVUI_F_LABEL, WVUI_C_SECOND);
}

/* ---------------------------------------------------------------- the screen */

/* the room's drawing: a tap chooses, a thing moves only from a press on it */
static void on_map(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct room_ui *s = state;
    if (!s->drawn || t->kind == WVUI_HOLD)
        return;
    if (t->kind == WVUI_TAP) {
        const int sel = thing_at(s, t->x, t->y);
        if (sel != s->sel) {
            s->sel = (int8_t)sel;
            ui->changed();
        }
        return;
    }
    if (t->kind == WVUI_DRAG_END) {
        s->grab = 0;
        return;
    }
    if (t->first) {
        const int x0 = t->x - t->dx, y0 = t->y - t->dy;
        s->grab = (int8_t)thing_at(s, x0, y0);
        if (s->grab) {
            s->off_x = (int16_t)(s->x[s->grab - 1] - x0);
            s->off_y = (int16_t)(s->y[s->grab - 1] - y0);
            if (s->sel != s->grab) {
                s->sel = s->grab;
                ui->changed();
            }
        }
    }
    if (!s->grab)
        return;
    const float mx = (float)(t->x + s->off_x - s->rx) / s->scale, my = (float)(t->y + s->off_y - s->ry) / s->scale;
    ui->set(KNOB[s->grab][0], percent(mx, s->w));
    ui->set(KNOB[s->grab][1], percent(my, s->d));
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct room_ui *s = state;
    (void)w; (void)h;
    wvui_obj *card = ui->box(0, WVUI_GUTTER, 0, MAP_CARD, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->map = ui->box(card, MAP_IN, MAP_IN, MAP_W, MAP_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->map, draw_map);
    ui->on_touch(s->map, on_map, 0);
    card = ui->box(0, EC_X, 0, EC_CARD, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);
    s->echo = ui->box(card, EC_IN, MAP_IN, EC_W, EC_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->echo, draw_echo);
    s->drawn = 0;                               /* (made again: drawn again) */
    s->grab = 0;
}

static void open(void *state, const struct wvui *ui, int param)
{
    struct room_ui *s = state;
    (void)ui;
    if (param >= 0 && param < SPR_PARAMS)       /* the thing of the row the edit screen was on */
        s->sel = OF_ROW[param / WVUI_KNOBS];
}

static void refresh(void *state, const struct wvui *ui)
{
    struct room_ui *s = state;
    if (compute(s, ui) < 0)
        return;                                 /* not this block's list */
    for (int c = 0; c < WVUI_KNOBS; c++)
        ui->dock_param(c, KNOB[s->sel][c], WVUI_VALUE, 0);
    ui->redraw(s->map);
    ui->redraw(s->echo);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct room_ui *s = state;
    if (in->control != WVUI_MENU || in->kind != WVUI_TURN)
        return 0;                               /* the knobs, EFX and MENU pressed: the firmware's */
    s->sel = (int8_t)(((s->sel + in->delta) % SELS + SELS) % SELS);
    ui->changed();
    return 1;
}

const struct wvui_editor spatial_reverb_editor = {
    WVUI_EDITOR, .state_size = sizeof(struct room_ui), .flags = WVUI_PILLS,
    .create = create, .open = open, .refresh = refresh, .input = input,
};
