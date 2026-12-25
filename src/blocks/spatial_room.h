/*
 * Spatial Reverb (blocks/spatial_reverb.c): the room, as the block and its editor (ui/editors/spatial_reverb_editor.c)
 * both compute it. A rectangular room seen from above (x across the screen, y down it), a source (the amplifier) and a listener in it, and three
 * points the player puts where a surface throws the sound back.
 *
 *   the listener   a pair of microphones 17 cm apart, turned 55 degrees out to each side, facing the source
 *   a reflection   the path from the source to the listener by one bounce: off each of the four walls (the mirror
 *                  image of the source behind the wall), off the floor, and by each of the three points. For each
 *                  microphone: how much later than the direct sound it comes (the longer path, at 343 m/s), and
 *                  how loud (a reference distance over the path, the wall's reflection, how far off the
 *                  microphone's axis it comes from)
 *   the room       its height from its floor (a room is seldom taller than it is wide), its decay time from its
 *                  volume and how much its walls absorb (Sabine), its size against a room of 12 x 8 m, which
 *                  scales the reverb's lines
 *   the distance   between source and listener against the room's diagonal: far from the amplifier there is more
 *                  room in what is heard
 *
 * Depends on nothing (the root is the processor's): the block is built as a module, the editor into the firmware.
 */
#pragma once

#include <stdint.h>

/* the block's parameters, in its descriptor's order (rows of three on the edit screen) */
enum {
    SPR_WIDTH, SPR_DEPTH, SPR_WALLS,
    SPR_MIX, SPR_SRC_X, SPR_SRC_Y,
    SPR_LIS_X, SPR_LIS_Y, SPR_POINTS,
    SPR_P1_X, SPR_P1_Y, SPR_P2_X,
    SPR_P2_Y, SPR_P3_X, SPR_P3_Y,
    SPR_PARAMS
};

#define SPR_NPOINTS 3
#define SPR_TAPS    8                           /* four walls, the floor, the three points */
enum { SPR_WALL_L, SPR_WALL_R, SPR_WALL_F, SPR_WALL_B, SPR_FLOOR, SPR_POINT };  /* a tap's kind: SPR_POINT + n */

#define SPR_SOUND   343.0f                      /* m/s */
#define SPR_MARGIN  0.05f                       /* a position's 0..100 % stays this far (of the room) from the walls */
#define SPR_EARS    0.085f                      /* half the microphones' distance, m */
#define SPR_AXIS_C  0.57357644f                 /* cos and sin of 55 degrees: the microphones' axes */
#define SPR_AXIS_S  0.81915204f
#define SPR_STAND   1.2f                        /* source and listener: this high over the floor, m */
#define SPR_FLOOR_R 0.7f                        /* the floor's reflection */
#define SPR_REF_W   12.0f                       /* the room the reverb's lines are as they are in */
#define SPR_REF_D   8.0f

struct spr_room {
    float w, d;                                 /* m */
    float absorb;                               /* the walls: 0.03 (stone) .. 0.6 */
    float level;                                /* the points' reflections, 0..1: at 0.5 what a wall gives */
    float sx, sy, lx, ly;                       /* m from the left wall and from the top one */
    float px[SPR_NPOINTS], py[SPR_NPOINTS];
};

struct spr_tap {
    float ms[2], gain[2];                       /* left and right: after the direct sound, and how loud */
    float x, y;                                 /* where it leaves the wall or the point (the floor: half way) */
};

struct spr_geo {
    float h;                                    /* the room's height, m */
    float rt;                                   /* its decay time, s */
    float size;                                 /* its mean free path over the reference room's */
    float direct;                               /* source to listener, m */
    float wet;                                  /* what the distance does to the reverb's level */
    struct spr_tap tap[SPR_TAPS];
};

/* the processor's own root on the pedal (no library call, no errno) */
static inline __attribute__((always_inline)) float spr_sqrt(float x)
{
#if defined(__arm__)
    __asm__("vsqrt.f32 %0, %1" : "=t"(x) : "t"(x));
    return x;
#else
    return __builtin_sqrtf(x);
#endif
}

static inline __attribute__((always_inline)) float spr_clamp(float x, float lo, float hi)
{
    return !(x >= lo) ? lo : x > hi ? hi : x;           /* (what is not a number: lo) */
}

static inline __attribute__((always_inline)) float spr_height(float w, float d)
{
    return spr_clamp(0.45f * spr_sqrt(w * d), 2.4f, 9.0f);
}

/* 4 V / S */
static inline __attribute__((always_inline)) float spr_free_path(float w, float d, float h)
{
    return 4.0f * w * d * h / (2.0f * (w * d + w * h + d * h));
}

/* the knobs (a slot's knob words, in the parameters' order) as a room */
static inline __attribute__((always_inline)) void spr_room(struct spr_room *r, const float *k)
{
    r->w = spr_clamp(k[SPR_WIDTH], 2.0f, 40.0f);
    r->d = spr_clamp(k[SPR_DEPTH], 2.0f, 30.0f);
    r->absorb = 0.03f + 0.0057f * spr_clamp(k[SPR_WALLS], 0.0f, 100.0f);
    r->level = spr_clamp(k[SPR_POINTS], 0.0f, 100.0f) * 0.01f;
#define SPR_AT(v, size) ((SPR_MARGIN + (1.0f - 2.0f * SPR_MARGIN) * spr_clamp(v, 0.0f, 100.0f) * 0.01f) * (size))
    r->sx = SPR_AT(k[SPR_SRC_X], r->w);
    r->sy = SPR_AT(k[SPR_SRC_Y], r->d);
    r->lx = SPR_AT(k[SPR_LIS_X], r->w);
    r->ly = SPR_AT(k[SPR_LIS_Y], r->d);
    for (int i = 0; i < SPR_NPOINTS; i++) {
        r->px[i] = SPR_AT(k[SPR_P1_X + 2 * i], r->w);
        r->py[i] = SPR_AT(k[SPR_P1_Y + 2 * i], r->d);
    }
#undef SPR_AT
}

static inline __attribute__((always_inline)) float spr_dist(float ax, float ay, float bx, float by)
{
    return spr_sqrt((ax - bx) * (ax - bx) + (ay - by) * (ay - by));
}

/* the room's reflections and what it is as a whole */
static inline __attribute__((always_inline)) void spr_geo(const struct spr_room *r, struct spr_geo *g)
{
    const float h = spr_height(r->w, r->d), vol = r->w * r->d * h, area = 2.0f * (r->w * r->d + r->w * h + r->d * h);
    g->h = h;
    g->rt = spr_clamp(0.161f * vol / (r->absorb * area), 0.1f, 20.0f);
    g->size = spr_free_path(r->w, r->d, h) /
              spr_free_path(SPR_REF_W, SPR_REF_D, spr_height(SPR_REF_W, SPR_REF_D));
    /* the listener faces the source: f, and to its right p */
    float direct = spr_dist(r->sx, r->sy, r->lx, r->ly), fx = 0.0f, fy = -1.0f;
    if (direct > 0.05f) {
        fx = (r->sx - r->lx) / direct;
        fy = (r->sy - r->ly) / direct;
    }
    if (direct < 0.5f)
        direct = 0.5f;
    const float px = -fy, py = fx;              /* (the drawing's y grows towards the back: right of f is this) */
    const float ref = 0.4f * spr_sqrt(r->w * r->w + r->d * r->d), wall = spr_sqrt(1.0f - r->absorb);
    g->direct = direct;
    g->wet = spr_clamp(direct / ref, 0.3f, 1.5f);
    for (int t = 0; t < SPR_TAPS; t++) {
        struct spr_tap *tap = &g->tap[t];
        /* the path's last leg comes from (ix, iy); `more` is what it travelled before that point, `lift` what the
           floor's bounce adds across */
        float ix, iy, more = 0.0f, lift = 0.0f, refl = wall;
        switch (t) {
        case SPR_WALL_L: ix = -r->sx, iy = r->sy; break;
        case SPR_WALL_R: ix = 2.0f * r->w - r->sx, iy = r->sy; break;
        case SPR_WALL_F: ix = r->sx, iy = -r->sy; break;
        case SPR_WALL_B: ix = r->sx, iy = 2.0f * r->d - r->sy; break;
        case SPR_FLOOR:  ix = r->sx, iy = r->sy, lift = 2.0f * SPR_STAND, refl = SPR_FLOOR_R; break;
        default:
            ix = r->px[t - SPR_POINT], iy = r->py[t - SPR_POINT];
            more = spr_dist(r->sx, r->sy, ix, iy);
            refl = wall * 2.0f * r->level;
            break;
        }
        /* where it leaves the wall: on the line from the image to the listener */
        if (t == SPR_WALL_L || t == SPR_WALL_R) {
            const float wx = t == SPR_WALL_L ? 0.0f : r->w, den = r->lx - ix;
            tap->x = wx;
            tap->y = iy + (r->ly - iy) * (den > 1e-6f || den < -1e-6f ? (wx - ix) / den : 0.5f);
        } else if (t == SPR_WALL_F || t == SPR_WALL_B) {
            const float wy = t == SPR_WALL_F ? 0.0f : r->d, den = r->ly - iy;
            tap->y = wy;
            tap->x = ix + (r->lx - ix) * (den > 1e-6f || den < -1e-6f ? (wy - iy) / den : 0.5f);
        } else if (t == SPR_FLOOR) {
            tap->x = 0.5f * (r->sx + r->lx);
            tap->y = 0.5f * (r->sy + r->ly);
        } else {
            tap->x = ix;
            tap->y = iy;
        }
        for (int e = 0; e < 2; e++) {
            const float side = e ? SPR_EARS : -SPR_EARS, ex = r->lx + side * px, ey = r->ly + side * py;
            float leg = spr_dist(ix, iy, ex, ey), ux = fx, uy = fy;
            if (leg > 0.01f) {
                ux = (ix - ex) / leg;
                uy = (iy - ey) / leg;
            }
            const float path = spr_sqrt(leg * leg + lift * lift) + more;
            /* the microphone's axis: f turned 55 degrees to its side; a cardioid */
            const float ax = SPR_AXIS_C * fx + (e ? SPR_AXIS_S : -SPR_AXIS_S) * px;
            const float ay = SPR_AXIS_C * fy + (e ? SPR_AXIS_S : -SPR_AXIS_S) * py;
            const float late = path - direct;
            tap->ms[e] = late > 0.0f ? late * (1000.0f / SPR_SOUND) : 0.0f;
            const float on_axis = spr_clamp(0.5f * (1.0f + ux * ax + uy * ay), 0.0f, 1.0f);
            tap->gain[e] = spr_clamp(ref / (path > 0.5f ? path : 0.5f), 0.0f, 1.5f) * refl * on_axis;
        }
    }
}
