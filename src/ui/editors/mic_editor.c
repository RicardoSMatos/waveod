/*
 * Microphone: the editor (sdk/wvui.h) of a Cab or User IR block on waveod's engine, opened from its edit screen:
 * where the virtual mic stands in front of the speaker (engine/cabmic.h). The block's own parameters are the
 * engine's (engine/cabir.h): mic A's four, then mic B's.
 *
 *   left:   "Front", the speaker from the front (surround, cone, dust cap) and the mics on it as lettered discs: the
 *           distance from the centre is POSITION (the dust cap's centre .. the edge of the cone);
 *   middle: "Side", the cone behind the grille and the mic at its DISTANCE from the grille, at the height of its
 *           position, tilted by its ANGLE, drawn as its type;
 *   right:  A | B (B "off" when MIC B is off), the type's card ("Original" = the mic the IR was captured with) with
 *           the change in the response (+-12 dB, 50 Hz .. 16 kHz) against the IR as captured, which is where the
 *           mic stands at 0 / 0 / 0 (the dust cap's edge, close, on axis) with the type Original; "Put it back";
 *   dock:   the three values.
 *
 * Two mics (engine/cabir.h): the screen sets one, A or B; the other is drawn dimmed beside it (B starts on the left
 * of the cone, A on the right). MIC B's cab, the A/B mix, B's delay and phase are on the edit screen. Opened from a
 * row of mic B's settings it sets B.
 *
 * Controls: knobs 1-3 = position / distance / angle, MENU turns = mic type (the ringed card), EFX = the mic back to
 * where the IR was captured (the type stays), MENU press = the other mic, EXIT = back.
 * Touch: a mic moves only when the finger goes down on it, so a tap that misses a button moves nothing. Drag the
 * mic on the front view = position (it follows the finger round the cone); drag it in the side view = distance
 * (sideways) and position (up / down: past the axis it carries on to the other half, the front view's mic with
 * it); drag the back of its body = angle; tap the dimmed mic or A / B = that mic; tap the type = the next one;
 * hold the mic or tap "Put it back" = back to where the IR was captured; ‹ = back.
 * The views are drawn again only when what they show changes.
 */
#include "dsp/fmath.h"
#include "engine/cabir.h"
#include "engine/cabmic.h"
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include "ui/i18n.h"
#include <string.h>
#include "ui/sdram_code.h"           /* last: the editors run from SDRAM, like the screens */

#define VIEW_Y      2
#define VIEW_H      (WVUI_H - 8 - VIEW_Y)       /* down to the dock */
#define FRONT_X     WVUI_GUTTER
#define FRONT_W     150
#define RIGHT_W     118
#define RIGHT_X     (WVUI_W - WVUI_GUTTER - RIGHT_W)
#define SIDE_X      (FRONT_X + FRONT_W + WVUI_GAP)
#define SIDE_W      (RIGHT_X - WVUI_GAP - SIDE_X)
#define AXIS_Y      85                          /* the speaker's centre (and the side view's axis) in the views */
#define SEG_H       30                          /* A | B */
#define SEG_A_W     36                          /* A's part when B's text needs more than half */
#define PUT_H       36
#define TYPE_Y      (VIEW_Y + SEG_H + WVUI_GAP)
#define TYPE_H      (VIEW_H - SEG_H - PUT_H - 2 * WVUI_GAP)
#define RING        2
#define CURVE_X     8                           /* in the type card, inside its ring */
#define CURVE_Y     40
#define CURVE_W     (RIGHT_W - 2 * RING - 2 * CURVE_X)
#define CURVE_H     (TYPE_H - 2 * RING - CURVE_Y - 6)
#define R_SURROUND  56
#define R_CONE      50
#define R_CAP       13
#define R_MARK      10                          /* a mic on the front view */
#define GRILLE_DX   36                          /* the grille's x in the side view */
#define MIC_LEN     44
#define DIST_PX0    8                           /* mic tip from the grille at the first distance step */
#define DIST_PX     (SIDE_W - GRILLE_DX - MIC_LEN - 24)   /* ... and the extra at the last */
#define POINTS      64
#define DB_RANGE    12.0f
#define PI_F        3.14159265f
#define GRAB_R      22                          /* px around a mic (front) or its body (side) that pick it up */
#define TAIL_R      14                          /* px around the back of its body that take the angle */
#define C_STROKE    WVUI_C_EDGE                 /* the speaker's lines */
#define C_CAP       WVUI_C_DEEP
#define C_OTHER     WVUI_C_PICKED               /* the other mic */

enum { GRAB_NONE, GRAB_MIC, GRAB_TAIL };

/* what the views show: drawn again when it changes */
struct look {
    float mic[2][CABMIC_PARAMS];                /* A and B: position, distance, angle, type */
    float dir[2];                               /* where on the cone each mic is drawn (only the look) */
    int up[2];                                  /* the side view's half for each mic: 1 above the axis, -1 below */
    int b;                                      /* the mic the screen sets: 0 = A, 1 = B */
    int b_on;                                   /* MIC B not off */
};

struct mic_ui {
    wvui_obj *front, *side, *curve, *type_name;
    wvui_obj *ab[2], *ab_text[2];
    struct look v, drawn;
    int b;                                      /* the mic to set (v.b follows it on the next refresh) */
    int drawn_ok;                               /* drawn holds what was drawn last */
    int grab;                                   /* what the finger holds (GRAB_*) */
    int16_t y[POINTS];
};

static const uint16_t names[3] = { MSG_MIC_POSITION, MSG_MIC_DISTANCE, MSG_MIC_ANGLE };

/* the block's parameter of setting i (0..3) of mic b */
static int param_of(int b, int i)
{
    return b ? CABIR_P_B_MIC + i : i;
}

static int type_of(const struct mic_ui *s, int b)
{
    return cabmic_type_of(s->v.mic[b][3]);
}

/* radius on the front view (and height on the side view) of a position step: the cap's edge at step 1 */
static float step_radius(float st)
{
    return st <= 1.0f ? st * R_CAP : R_CAP + (st - 1.0f) * 0.5f * (R_CONE - R_CAP);
}

static float radius_step(float r)
{
    float st = r <= R_CAP ? r / R_CAP : 1.0f + (r - R_CAP) / (0.5f * (R_CONE - R_CAP));
    return st < 0 ? 0 : st > CABMIC_POSITIONS - 1 ? (float)(CABMIC_POSITIONS - 1) : st;
}

static float dist_px(float sd)
{
    return DIST_PX0 + sd / (CABMIC_DISTANCES - 1) * DIST_PX;
}

static int rnd(float v)
{
    return (int)(v + (v < 0 ? -0.5f : 0.5f));
}

/* atan2 to about 0.004 rad (0.25 degrees): enough for a drawing and a whole-degree angle (no libm here) */
static float angle_of(float y, float x)
{
    float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax == 0 && ay == 0)
        return 0.0f;
    float z = ax > ay ? ay / ax : ax / ay;
    float a = z * (PI_F / 4) + 0.273f * z * (1.0f - z);
    if (ay > ax)
        a = PI_F / 2 - a;
    if (x < 0)
        a = PI_F - a;
    return y < 0 ? -a : a;
}

/* the other mic is drawn (and can be tapped): A always plays, B when it is on */
static int other_shown(const struct mic_ui *s)
{
    return s->v.b || s->v.b_on;
}

/* where mic b stands on the front view, the cone's centre at (cx, cy) */
static void front_pos(const struct mic_ui *s, int b, int cx, int cy, int *x, int *y)
{
    float r = step_radius(cabmic_step(s->v.mic[b][0], CABMIC_POSITIONS));
    *x = cx + rnd(r * cosf(s->v.dir[b]));
    *y = cy + rnd(r * sinf(s->v.dir[b]));
}

/* mic b in the side view, the grille at gx and the axis at cy: its tip at (distance, height), the body away from
   the speaker, tilted away from the axis; its length and width are those of its type */
struct side_mic_at {
    int tx, ty, ex, ey, w, t;
    float ux, uy;
};

static void side_at(const struct mic_ui *s, int b, int gx, int cy, struct side_mic_at *m)
{
    float st = cabmic_step(s->v.mic[b][0], CABMIC_POSITIONS), sd = cabmic_step(s->v.mic[b][1], CABMIC_DISTANCES);
    float an = s->v.mic[b][2] * PI_F / 180.0f;
    int t = type_of(s, b);
    int len = t == 1 ? MIC_LEN + 8 : t == 3 || t == 4 ? MIC_LEN - 12 : t == 5 ? MIC_LEN + 4 : MIC_LEN;
    m->t = t;
    m->w = t == 1 ? 9 : t == 2 ? 13 : t == 3 || t == 4 ? 15 : t == 5 ? 16 : 11;
    m->ux = cosf(an);
    m->uy = -(float)s->v.up[b] * sinf(an);
    m->tx = gx + rnd(dist_px(sd));
    m->ty = cy - s->v.up[b] * rnd(step_radius(st));
    m->ex = m->tx + rnd(len * m->ux);
    m->ey = m->ty + rnd(len * m->uy);
}

static int near(int x, int y, int px, int py, int r)
{
    int dx = x - px, dy = y - py;
    return dx * dx + dy * dy <= r * r;
}

/* (x, y) on the side view's mic: within GRAB_R of its body */
static int side_hit(const struct side_mic_at *m, int x, int y)
{
    float vx = (float)(m->ex - m->tx), vy = (float)(m->ey - m->ty), l2 = vx * vx + vy * vy;
    float u = l2 > 0 ? ((float)(x - m->tx) * vx + (float)(y - m->ty) * vy) / l2 : 0.0f;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    return near(x, y, rnd((float)m->tx + u * vx), rnd((float)m->ty + u * vy), GRAB_R);
}

/* setting i (0..3) of the mic the screen sets */
static void set_param(const struct mic_ui *s, const struct wvui *ui, int i, float v)
{
    ui->set(param_of(s->v.b, i), v);
}

/* the mic back to where the IR was captured; its type stays */
static void neutral(const struct mic_ui *s, const struct wvui *ui)
{
    for (int i = 0; i < 3; i++)
        set_param(s, ui, i, 0.0f);
}

static void on_type(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    const struct mic_ui *s = state;
    if (t->kind == WVUI_TAP)
        set_param(s, ui, 3, (float)((type_of(s, s->v.b) + 1) % (CABMIC_TYPES + 1)));
}

static void on_put(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    if (t->kind == WVUI_TAP)
        neutral(state, ui);
}

static void other_mic(struct mic_ui *s, const struct wvui *ui)
{
    s->b = !s->b;
    ui->changed();
}

static void on_ab(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct mic_ui *s = state;
    if (t->kind == WVUI_TAP && t->tag != s->b)
        other_mic(s, ui);
}

/* ---------------------------------------------------------------- touch: a mic moves only from a press on it */

static void on_front(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct mic_ui *s = state;
    int cx = FRONT_W / 2, cy = AXIS_Y, x0 = t->x - t->dx, y0 = t->y - t->dy, mx, my;
    int b = s->v.b;
    front_pos(s, b, cx, cy, &mx, &my);
    if (t->kind == WVUI_TAP || t->kind == WVUI_HOLD) {
        if (near(x0, y0, mx, my, GRAB_R)) {
            if (t->kind == WVUI_HOLD)
                neutral(s, ui);
        } else if (t->kind == WVUI_TAP && other_shown(s)) {
            front_pos(s, !b, cx, cy, &mx, &my);
            if (near(x0, y0, mx, my, GRAB_R))
                other_mic(s, ui);
        }
        return;
    }
    if (t->kind == WVUI_DRAG_END) {
        s->grab = GRAB_NONE;
        return;
    }
    if (t->first)
        s->grab = near(x0, y0, mx, my, GRAB_R) ? GRAB_MIC : GRAB_NONE;
    if (s->grab != GRAB_MIC)
        return;
    float dx = (float)(t->x - cx), dy = (float)(t->y - cy), r = (float)sqrt((double)(dx * dx + dy * dy));
    if (r >= 2.0f)
        s->v.dir[b] = angle_of(dy, dx);
    if (dy > 1.0f || dy < -1.0f)
        s->v.up[b] = dy < 0 ? 1 : -1;
    set_param(s, ui, 0, cabmic_knob(radius_step(r), CABMIC_POSITIONS));
}

static void on_side(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct mic_ui *s = state;
    int gx = GRILLE_DX, cy = AXIS_Y, x0 = t->x - t->dx, y0 = t->y - t->dy, b = s->v.b;
    struct side_mic_at m;
    side_at(s, b, gx, cy, &m);
    if (t->kind == WVUI_TAP || t->kind == WVUI_HOLD) {
        if (side_hit(&m, x0, y0)) {
            if (t->kind == WVUI_HOLD)
                neutral(s, ui);
        } else if (t->kind == WVUI_TAP && other_shown(s)) {
            struct side_mic_at o;
            side_at(s, !b, gx, cy, &o);
            if (side_hit(&o, x0, y0))
                other_mic(s, ui);
        }
        return;
    }
    if (t->kind == WVUI_DRAG_END) {
        s->grab = GRAB_NONE;
        return;
    }
    if (t->first)
        s->grab = near(x0, y0, m.ex, m.ey, TAIL_R) ? GRAB_TAIL : side_hit(&m, x0, y0) ? GRAB_MIC : GRAB_NONE;
    if (s->grab == GRAB_TAIL) {                             /* the back of the body: the angle */
        float deg = angle_of(-(float)s->v.up[b] * (float)(t->y - m.ty), (float)(t->x - m.tx)) * 180.0f / PI_F;
        set_param(s, ui, 2, (float)rnd(deg < 0 ? 0 : deg > 45 ? 45 : deg));
        return;
    }
    if (s->grab != GRAB_MIC)
        return;
    float sd = ((float)(t->x - gx) - DIST_PX0) / DIST_PX * (CABMIC_DISTANCES - 1);
    sd = sd < 0 ? 0 : sd > CABMIC_DISTANCES - 1 ? (float)(CABMIC_DISTANCES - 1) : sd;
    int dy = t->y - cy;
    if ((dy > 1 || dy < -1) && (dy < 0 ? 1 : -1) != s->v.up[b]) {
        s->v.up[b] = -s->v.up[b];                           /* past the axis: on to the other half, */
        s->v.dir[b] = -s->v.dir[b];                         /* the front view's mic with it */
    }
    set_param(s, ui, 1, cabmic_knob(sd, CABMIC_DISTANCES));
    set_param(s, ui, 0, cabmic_knob(radius_step((float)(dy < 0 ? -dy : dy)), CABMIC_POSITIONS));
}

/* ---------------------------------------------------------------- drawing */

/* the front view's mic b: a disc with its letter; the one set in amber (grey while B is off) */
static void front_mic(const struct mic_ui *s, const struct wvui *ui, wvui_gfx *g, int cx, int cy, int b)
{
    int x, y, set = b == s->v.b, off = b && !s->v.b_on;
    front_pos(s, b, cx, cy, &x, &y);
    ui->disc(g, x, y, R_MARK, set && !off ? WVUI_C_ACCENT : C_OTHER, WVUI_C_SUNK, 2);
    int lh = ui->line_height(WVUI_F_TAG);
    ui->word(g, x - R_MARK, y - lh / 2, 2 * R_MARK + 1, b ? "B" : "A", WVUI_F_TAG,
             set && !off ? WVUI_C_SUNK : set ? WVUI_C_PRIMARY : WVUI_C_SECOND);
}

static void front_draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct mic_ui *s = state;
    int cx = FRONT_W / 2, cy = AXIS_Y;
    (void)w, (void)h;
    ui->disc(g, cx, cy, R_SURROUND, WVUI_C_NONE, C_STROKE, 1);
    ui->disc(g, cx, cy, R_CONE, WVUI_C_NONE, C_STROKE, 1);
    ui->disc(g, cx, cy, (R_CONE + R_CAP) / 2, WVUI_C_NONE, C_STROKE, 1);    /* a ring of the cone */
    ui->disc(g, cx, cy, R_CAP, C_CAP, C_STROKE, 1);
    if (other_shown(s))                                     /* the other mic under the one set */
        front_mic(s, ui, g, cx, cy, !s->v.b);
    front_mic(s, ui, g, cx, cy, s->v.b);
}

/* the side view's mic b (side_at), drawn as its type (the 57 slim, the 421 thick, the ribbons short and wide, the
   414 a large body) */
static void side_mic(const struct mic_ui *s, const struct wvui *ui, wvui_gfx *g, int gx, int cy, int b, int dim)
{
    struct side_mic_at m;
    side_at(s, b, gx, cy, &m);
    int tx = m.tx, ty = m.ty, t = m.t, w = m.w;
    float ux = m.ux, uy = m.uy;
    uint32_t body = dim ? C_OTHER : WVUI_C_SECOND, head = dim ? C_STROKE : WVUI_C_PRIMARY;
    uint32_t tip = dim ? C_STROKE : WVUI_C_ACCENT;
    ui->line(g, tx, ty, m.ex, m.ey, w, body);
    if (t == 1) {                                           /* the 57's grille, a dark band where it screws on */
        int gx2 = tx + (int)(16 * ux + 0.5f), gy2 = ty + (int)(16 * uy + 0.5f);
        ui->line(g, tx, ty, gx2, gy2, 11, head);
        ui->line(g, gx2, gy2, gx2 + (int)(3 * ux), gy2 + (int)(3 * uy), 9, WVUI_C_SUNK);
        ui->line(g, tx, ty, tx + (int)(4 * ux), ty + (int)(4 * uy), 11, tip);
        return;
    }
    if (t == 3 || t == 4 || t == 5)                         /* ribbons and the condenser: a grille along the head */
        ui->line(g, tx, ty, tx + (int)(14 * ux), ty + (int)(14 * uy), w - 4, head);
    ui->line(g, tx, ty, tx + (int)(5 * ux), ty + (int)(5 * uy), w + 2, tip);
}

static void side_draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct mic_ui *s = state;
    int gx = GRILLE_DX, cy = AXIS_Y;
    (void)h;
    /* the cone behind the grille, the dust cap, the grille */
    ui->line(g, gx - 4, cy - R_SURROUND, gx - 26, cy - R_CAP, 1, C_STROKE);
    ui->line(g, gx - 4, cy + R_SURROUND, gx - 26, cy + R_CAP, 1, C_STROKE);
    ui->line(g, gx - 26, cy - R_CAP, gx - 26, cy + R_CAP, 1, C_STROKE);
    ui->line(g, gx - 26, cy - R_CAP, gx - 19, cy, 1, C_STROKE);
    ui->line(g, gx - 19, cy, gx - 26, cy + R_CAP, 1, C_STROKE);
    for (int y = cy - R_SURROUND - 6; y < cy + R_SURROUND + 6; y += 6)
        ui->line(g, gx, y, gx, y + 2, 1, C_STROKE);
    for (int x = gx + DIST_PX0; x < w - 1 - 8; x += 6)      /* the speaker's axis */
        ui->line(g, x, cy, x + 2, cy, 1, C_STROKE);
    if (other_shown(s))
        side_mic(s, ui, g, gx, cy, !s->v.b, 1);
    side_mic(s, ui, g, gx, cy, s->v.b, s->v.b && !s->v.b_on);
}

static void curve_draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct mic_ui *s = state;
    ui->line(g, 0, (h - 1) / 2, w - 1, (h - 1) / 2, 1, WVUI_C_RAISED);      /* 0 dB */
    for (int dec = 1; dec <= 2; dec++) {                                    /* 500 Hz, 5 kHz */
        int x = (w - 1) * dec * 2 / 5;
        ui->line(g, x, 0, x, h - 1, 1, WVUI_C_RAISED);
    }
    ui->curve(g, 0, s->y, POINTS, w, 2, s->v.b && !s->v.b_on ? WVUI_C_QUIET : WVUI_C_ACCENT);
}

/* the response change of the mic the screen sets on POINTS frequencies, 50 Hz .. 16 kHz (2.5 decades) */
static void curve_update(struct mic_ui *s)
{
    const float *v = s->v.mic[s->v.b];
    struct cabmic_mic m = { v[0], v[1], v[2], v[3] };
    float db[CABMIC_BANDS];
    cabmic_mic_curve(&m, db);
    for (int i = 0; i < POINTS; i++) {
        float hz = 50.0f * fm_pow10(2.5f * (float)i / (float)(POINTS - 1));
        float x = cabmic_db_at(db, hz);
        x = x > DB_RANGE ? DB_RANGE : x < -DB_RANGE ? -DB_RANGE : x;
        s->y[i] = (int16_t)((CURVE_H - 1) * 0.5f * (1.0f - x / DB_RANGE) + 0.5f);
    }
}

static const char *position_word(float st)
{
    return T(st < 0.5f ? MSG_MIC_POS_CENTER : st < 1.5f ? MSG_MIC_POS_CAP : st < 2.5f ? MSG_MIC_POS_CONE
                                                                                      : MSG_MIC_POS_EDGE);
}

static const char *distance_word(float sd)
{
    return T(sd < 0.5f ? MSG_MIC_DIST_TOUCHING : sd < 1.5f ? MSG_MIC_DIST_CLOSE : sd < 3.0f ? MSG_MIC_DIST_MID
                                                                                          : MSG_MIC_DIST_FAR);
}

/* a view: a sunk card with its name at the top left */
static wvui_obj *view(const struct wvui *ui, int x, int w, uint16_t name, wvui_draw_fn draw)
{
    wvui_obj *o = ui->box(0, x, VIEW_Y, w, VIEW_H, WVUI_C_SUNK, WVUI_R_CARD);
    ui->on_draw(o, draw);
    ui->text(ui->label(o, 8, 6, 0, WVUI_F_LABEL, WVUI_C_SECOND), T(name));
    return o;
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct mic_ui *s = state;
    s->front = view(ui, FRONT_X, FRONT_W, MSG_MIC_FRONT, front_draw);
    ui->on_touch(s->front, on_front, 0);
    s->side = view(ui, SIDE_X, SIDE_W, MSG_MIC_SIDE, side_draw);
    ui->on_touch(s->side, on_side, 0);

    /* A | B */
    wvui_obj *seg = ui->box(0, RIGHT_X, VIEW_Y, RIGHT_W, SEG_H, WVUI_C_SURFACE, WVUI_R_CARD);
    for (int b = 0; b < 2; b++) {
        int bw = (RIGHT_W - 4) / 2;
        s->ab[b] = ui->box(seg, 2 + b * bw, 2, bw, SEG_H - 4, WVUI_C_SURFACE, WVUI_R_TILE);
        ui->on_touch(s->ab[b], on_ab, b);
        /* "B · off": one line, centred, cut if it must */
        s->ab_text[b] = ui->label(s->ab[b], WVUI_CENTER, WVUI_CENTER, b ? bw - 8 : 0, WVUI_F_BODY, WVUI_C_SECOND);
        ui->text(s->ab_text[b], b ? "B" : "A");
    }

    /* the type: the MENU knob's (ringed), its response change inside */
    wvui_obj *type = ui->box(0, RIGHT_X, TYPE_Y, RIGHT_W, TYPE_H, WVUI_C_SURFACE, WVUI_R_CARD);
    ui->ring(type, RING, WVUI_C_PRIMARY);
    ui->on_touch(type, on_type, 0);
    ui->text(ui->label(type, CURVE_X, 4, 0, WVUI_F_LABEL, WVUI_C_SECOND), T(MSG_MIC_TYPE));
    s->type_name = ui->label(type, CURVE_X, 18, CURVE_W, WVUI_F_BODY, WVUI_C_PRIMARY);
    s->curve = ui->box(type, CURVE_X, CURVE_Y, CURVE_W, CURVE_H, WVUI_C_SURFACE, WVUI_R_NONE);
    ui->on_draw(s->curve, curve_draw);                      /* the card takes the taps */

    wvui_obj *put = ui->box(0, RIGHT_X, TYPE_Y + TYPE_H + WVUI_GAP, RIGHT_W, PUT_H, WVUI_C_SURFACE, WVUI_R_CARD);
    ui->on_touch(put, on_put, 0);
    ui->text(ui->label(put, WVUI_CENTER, WVUI_CENTER, 0, WVUI_F_BODY, WVUI_C_PRIMARY), T(MSG_MIC_PUT_BACK));

    s->v.dir[0] = 0.0f, s->v.dir[1] = PI_F;                 /* A on the right of the centre, B on the left */
    s->v.up[0] = s->v.up[1] = 1;
    s->grab = GRAB_NONE;
    s->drawn_ok = 0;
}

/* from a row of mic B's settings: mic B */
static void open(void *state, const struct wvui *ui, int param)
{
    struct mic_ui *s = state;
    (void)ui;
    s->b = param >= CABIR_P_B_MIC;
}

static void refresh(void *state, const struct wvui *ui)
{
    struct mic_ui *s = state;
    char title[48], text[48];
    struct wvui_param p;
    s->v.b = s->b ? 1 : 0;
    for (int b = 0; b < 2; b++)
        for (int i = 0; i < CABMIC_PARAMS; i++)
            s->v.mic[b][i] = ui->param(param_of(b, i), &p) == 0 ? p.value : 0.0f;
    int source = ui->param(CABIR_P_B_SOURCE, &p) == 0 ? (int)(p.value + 0.5f) : 0;
    s->v.b_on = source != CABIR_B_OFF;
    ui->format(title, sizeof title, T(MSG_MIC_TITLE), s->v.b ? "B" : "A");
    ui->title(title, s->v.b && source >= CABIR_B_FIRST ? p.text : 0);   /* mic B on another cab: its name */

    /* A | B: halves, or "B · off" the room it needs (in 14 px when 16 does not fit) */
    const char *bt = s->v.b_on ? "B" : T(MSG_MIC_B_OFF);
    int room = RIGHT_W - 4, bw = room / 2, tw = ui->text_width(bt, WVUI_F_BODY);
    int bf = WVUI_F_BODY;
    if (tw + 16 > bw) {
        bw = room - SEG_A_W;
        if (tw + 12 > bw)
            bf = WVUI_F_LABEL;
    }
    ui->place(s->ab[0], WVUI_KEEP, WVUI_KEEP, room - bw, WVUI_KEEP);
    ui->place(s->ab[1], 2 + room - bw, WVUI_KEEP, bw, WVUI_KEEP);
    ui->place(s->ab_text[1], WVUI_KEEP, WVUI_KEEP, bw - 8, WVUI_KEEP);
    ui->font(s->ab_text[1], bf);
    for (int b = 0; b < 2; b++) {
        int on = b == s->v.b;
        ui->colour(s->ab[b], on ? WVUI_C_RAISED : WVUI_C_SURFACE);
        ui->text(s->ab_text[b], b ? bt : "A");
        ui->colour(s->ab_text[b], on ? WVUI_C_PRIMARY : WVUI_C_SECOND);
    }
    int t = type_of(s, s->v.b);
    ui->text(s->type_name, t ? cabmic_type_names[t - 1] : T(MSG_MIC_ORIGINAL));

    /* the dock: position, distance, angle of the mic set, as the words of their places */
    const float *m = s->v.mic[s->v.b];
    for (int i = 0; i < 3; i++) {
        float frac = ui->param(param_of(s->v.b, i), &p) == 0 ? p.frac : -1;
        int iv = rnd(m[i]);
        if (i == 0)
            ui->format(text, sizeof text, "%s %s%d", position_word(cabmic_step(m[0], CABMIC_POSITIONS)),
                       iv > 0 ? "+" : "", iv);
        else if (i == 1)
            ui->format(text, sizeof text, "%s %s%d", distance_word(cabmic_step(m[1], CABMIC_DISTANCES)),
                       iv > 0 ? "+" : "", iv);
        else
            ui->format(text, sizeof text, "%d\xC2\xB0", (int)(m[2] + 0.5f));
        ui->dock(i, T(names[i]), text, frac);
    }

    /* the views: drawn again only when what they show changed */
    int views = !s->drawn_ok || memcmp(&s->v, &s->drawn, sizeof s->v) != 0;
    int curve = !s->drawn_ok || s->v.b != s->drawn.b || s->v.b_on != s->drawn.b_on ||
                memcmp(s->v.mic[s->v.b], s->drawn.mic[s->v.b], sizeof s->v.mic[0]) != 0;
    if (curve) {
        curve_update(s);
        ui->redraw(s->curve);
    }
    if (views) {
        ui->redraw(s->front);
        ui->redraw(s->side);
    }
    s->drawn = s->v;
    s->drawn_ok = 1;
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct mic_ui *s = state;
    if (in->kind == WVUI_TURN && in->control <= WVUI_KNOB3) {
        ui->nudge(param_of(s->b, in->control - WVUI_KNOB1), in->fast);
        return 1;
    }
    if (in->kind == WVUI_TURN && in->control == WVUI_MENU) {
        ui->nudge(param_of(s->b, 3), in->delta);
        return 1;
    }
    if (in->kind == WVUI_PRESS && in->control == WVUI_EFX) {
        neutral(s, ui);
        return 1;
    }
    if (in->kind == WVUI_PRESS && in->control == WVUI_MENU) {
        other_mic(s, ui);
        return 1;
    }
    return 0;
}

const struct wvui_editor mic_editor = {
    WVUI_EDITOR, .state_size = sizeof(struct mic_ui),
    .create = create, .open = open, .refresh = refresh, .input = input,
};
