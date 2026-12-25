/*
 * Spatial Reverb (RVB › Reverb): a room the player builds. Its width and depth, how much its walls absorb, where the
 * amplifier stands and where the listener, and three points put anywhere in it that throw the sound back. The
 * reverb is the Reverb's engine (blocks/reverb.c, included here for all but that block's knobs and descriptor);
 * what the Reverb takes from one of its 50 types, this block computes from the room (blocks/spatial_room.h, the
 * sums the editor draws with too):
 *
 *   the early reflections   the engine's 8 + 8 taps: the four walls, the floor and the three points, each at the
 *                           time and the level its path gives it at the left and at the right microphone
 *   the reverb's lines      the type "Room Medium"'s 16 delays, scaled by the room's mean free path
 *   the decay time          Sabine's, from the volume and the walls; the walls set the highs' share of it too, and
 *                           the High Cut
 *   the level               more reverb the farther the listener is from the amplifier
 *
 * A change while it plays:
 *   source, listener, a point   the taps slide to their new times, 2 frames per 16 at most (the reflection's pitch
 *                               bends as it would off something that moves), their gains follow in 4 ms
 *   width, depth                every line's length jumps, and what a line holds would come back as a click at each
 *                               turn of it. So the room is taken once the knobs rest for 0.1 s (or, moved without
 *                               rest, every 0.5 s if they are 5 % away), the reverb faded out over a block and in
 *                               over the next, and each line stays shut until it holds only what came after, then
 *                               opens over 12 ms: the old room's tail ends there and the new room's builds
 *   walls (and what the size    the decay time, the highs' share of it and the High Cut go to their new values
 *   does to the decay), mix     1.5 % a block (a room four times as long to decay: 0.13 s), designed again each
 *                               block on the way: a jump (a scene, a preset's knob) would be a step in every line
 *
 *   Width 2..40 m   Depth 2..30 m   Walls 0..100 %   Mix %   Source X Y   Listener X Y   Points %   Point 1..3 X Y
 */
#include "sdk/wvfx.h"
#include "spatial_room.h"

struct rt_type;
struct state;
static const struct rt_type *room_type(const struct state *s);
#define RT_TYPE(s, k) room_type(s)
#define REVERB_ENGINE_ONLY
#include "reverb.c"

static const struct wvfx_param params[] = {
    { "Width", 2.0f, 40.0f, 0.1f, 12.0f, SPR_WIDTH, 0, 0, 0, 0, "%.1f m" },
    { "Depth", 2.0f, 30.0f, 0.1f, 8.0f, SPR_DEPTH, 0, 0, 0, 0, "%.1f m" },
    { "Walls", 0.0f, 100.0f, 1.0f, 25.0f, SPR_WALLS, 0, 0, 0, 0, "%.0f%%" },
    { "Mix", 0.0f, 100.0f, 1.0f, 30.0f, SPR_MIX, 0, 0, 0, 0, "%.0f%%" },
    { "Source X", 0.0f, 100.0f, 1.0f, 20.0f, SPR_SRC_X, 0, 0, 0, 0, "%.0f%%" },
    { "Source Y", 0.0f, 100.0f, 1.0f, 50.0f, SPR_SRC_Y, 0, 0, 0, 0, "%.0f%%" },
    { "Listener X", 0.0f, 100.0f, 1.0f, 70.0f, SPR_LIS_X, 0, 0, 0, 0, "%.0f%%" },
    { "Listener Y", 0.0f, 100.0f, 1.0f, 50.0f, SPR_LIS_Y, 0, 0, 0, 0, "%.0f%%" },
    { "Points", 0.0f, 100.0f, 1.0f, 50.0f, SPR_POINTS, 0, 0, 0, 0, "%.0f%%" },
    { "Point 1 X", 0.0f, 100.0f, 1.0f, 45.0f, SPR_P1_X, 0, 0, 0, 0, "%.0f%%" },
    { "Point 1 Y", 0.0f, 100.0f, 1.0f, 12.0f, SPR_P1_Y, 0, 0, 0, 0, "%.0f%%" },
    { "Point 2 X", 0.0f, 100.0f, 1.0f, 35.0f, SPR_P2_X, 0, 0, 0, 0, "%.0f%%" },
    { "Point 2 Y", 0.0f, 100.0f, 1.0f, 88.0f, SPR_P2_Y, 0, 0, 0, 0, "%.0f%%" },
    { "Point 3 X", 0.0f, 100.0f, 1.0f, 93.0f, SPR_P3_X, 0, 0, 0, 0, "%.0f%%" },
    { "Point 3 Y", 0.0f, 100.0f, 1.0f, 60.0f, SPR_P3_Y, 0, 0, 0, 0, "%.0f%%" },
};

_Static_assert(sizeof params / sizeof params[0] == SPR_PARAMS, "blocks/spatial_room.h: the parameters");

/* the Reverb's type "Room Medium": its lines and all-passes, at 48 kHz */
static const uint16_t base_delay[NL] = { 6173, 4111, 3433, 3089, 2543, 2473, 2351, 2161,
                                         2053, 1973, 1753, 1721, 1601, 1549, 1423, 1277 };
static const uint16_t base_apd[4] = { 577, 953, 1511, 2441 }, base_erapd[4] = { 97, 107, 127, 137 };

#define ER_GAIN    0.0393f                      /* the early reflections' level: that type's */
#define ER_MAX     ((uint32_t)((float)RT_MAX_EARLY * (44100.0f / 48000.0f)))   /* a tap, frames */
#define TAP_SLIDE  2                            /* frames per 16 a tap moves */
#define TAP_GAIN   0.25f                        /* its gain's step per 16 frames */
#define REST       4410                         /* frames the size knobs rest before the room takes them */
#define REST_MOST  22050                        /* ... or since they first moved, when they are REST_FAR away */
#define REST_FAR   0.05f
#define LINE_OPENS (1.0f / 32.0f)               /* a shut line's way back, per 16 frames */
#define GLIDE_TIME 1.015f                       /* a block's step of the decay time: a ratio */
#define GLIDE_CUT  1.02f                        /* ... of the High Cut */
#define GLIDE_HIGH 0.005f                       /* ... of the highs' share of the decay time */

struct room_state {
    struct state rv;                            /* the engine (first: its type is found from it) */
    struct rt_type type;                        /* the room, as the engine reads it */
    float knobs[SPR_PARAMS];
    float ek[NKNOBS];                           /* the engine's knobs */
    float w, d;                                 /* the size the room has (the knobs' may be waiting) */
    uint32_t tap_to[2 * SPR_TAPS];              /* where the taps go, frames: left 0..7, right 8..15 */
    float gain_to[2 * SPR_TAPS];
    float wet;                                  /* the distance's share of the reverb's level */
    float rt, high, cut;                        /* the decay time, the highs' share of it, the High Cut: now */
    float rt_to, high_to, cut_to;               /* ... and where they go */
    float full[NL], open[NL];                   /* a line's decay gain as designed, and how far it is open */
    uint32_t shut[NL];                          /* frames until it holds only the room it is in */
    int sliding, gliding, opening, rest, waited, duck;
};

static const struct rt_type *room_type(const struct state *s)
{
    return &((const struct room_state *)s)->type;
}

/* the room of the knobs (at the size it has), as what the engine wants */
static void aim(struct room_state *r)
{
    float k[SPR_PARAMS];
    for (int i = 0; i < SPR_PARAMS; i++)
        k[i] = r->knobs[i];
    k[SPR_WIDTH] = r->w;
    k[SPR_DEPTH] = r->d;
    struct spr_room room;
    struct spr_geo g;
    spr_room(&room, k);
    spr_geo(&room, &g);
    for (int t = 0; t < SPR_TAPS; t++)
        for (int e = 0; e < 2; e++) {
            const float f = g.tap[t].ms[e] * (MODFX_FS * 0.001f);
            const uint32_t n = f > 0.0f ? (uint32_t)(f + 0.5f) : 0u;
            r->tap_to[8 * e + t] = n > ER_MAX ? ER_MAX : n;
            r->gain_to[8 * e + t] = g.tap[t].gain[e];
        }
    const float walls = spr_clamp(r->knobs[SPR_WALLS], 0.0f, 100.0f) * 0.01f;
    r->rt_to = g.rt;
    r->high_to = 0.55f - 0.35f * walls;
    r->cut_to = 9000.0f - 5000.0f * walls;
    r->wet = g.wet;
    for (int i = 0; i < NL; i++) {
        const float dl = (float)base_delay[i] * g.size;
        r->type.delay[i] = (uint16_t)wvfx_clamp(dl, 128.0f, (float)RT_MAX_LINE);
    }
    r->ek[K_TYPE] = 0.0f;
    r->ek[K_PREDELAY] = 0.0f;
    r->ek[K_MIX] = spr_clamp(r->knobs[SPR_MIX], 0.0f, 100.0f);
    r->ek[K_LEVEL] = 0.0f;
    r->ek[K_LOWCUT] = 70.0f;
    r->ek[K_QUALITY] = 2.0f;
    r->ek[K_SPILL] = 1.0f;
}

/* the decay at once what the room asks (nothing of it sounds, or every line is shut) */
static void arrive(struct room_state *r)
{
    r->rt = r->rt_to;
    r->high = r->high_to;
    r->cut = r->cut_to;
    r->gliding = 0;
}

static int ratio_to(float *v, float to, float ratio)
{
    if (*v == to)
        return 0;
    *v = *v < to ? (*v * ratio < to ? *v * ratio : to) : (*v > to * ratio ? *v / ratio : to);
    return 1;
}

/* ... and a block's step on its way */
static void glide(struct room_state *r)
{
    int moved = ratio_to(&r->rt, r->rt_to, GLIDE_TIME) | ratio_to(&r->cut, r->cut_to, GLIDE_CUT);
    if (r->high != r->high_to) {
        const float far = r->high_to - r->high;
        r->high = far > GLIDE_HIGH ? r->high + GLIDE_HIGH : far < -GLIDE_HIGH ? r->high - GLIDE_HIGH : r->high_to;
        moved = 1;
    }
    r->gliding = moved;
}

/* the engine's design, with the taps where they are (the design would put them where the type has them) */
static void redesign(struct room_state *r)
{
    struct design *d = &r->rv.d;
    uint32_t tap[2 * SPR_TAPS];
    r->ek[K_TIME] = r->rt;
    r->ek[K_HICUT] = r->cut;
    r->type.r13 = r->high;
    for (int j = 0; j < 8; j++) {
        tap[j] = d->erdl[j];
        tap[8 + j] = d->erdr[j];
    }
    design(&r->rv, r->ek, MODFX_FS);
    for (int j = 0; j < 8; j++) {
        d->erdl[j] = tap[j];
        d->erdr[j] = tap[8 + j];
    }
    for (int i = 0; i < NL; i++) {
        r->full[i] = d->damp_g[i];
        d->damp_g[i] = r->full[i] * r->open[i];
    }
    d->gw *= r->wet;
}

/* every line shut for as long as it is (it reads what the old room wrote, at another place) */
static void shut_lines(struct room_state *r)
{
    struct design *d = &r->rv.d;
    for (int i = 0; i < NL; i++) {
        r->shut[i] = d->delay[i] + 2 * N;
        r->open[i] = 0.0f;
        d->damp_g[i] = 0.0f;
    }
    r->opening = 1;
}

/* ... and their way back, per 16 frames */
static void open_lines(struct room_state *r)
{
    struct design *d = &r->rv.d;
    int more = 0;
    for (int i = 0; i < NL; i++) {
        if (r->shut[i] > N) {
            r->shut[i] -= N;
            more = 1;
        } else if (r->open[i] < 1.0f) {
            r->shut[i] = 0;
            r->open[i] = r->open[i] + LINE_OPENS < 1.0f ? r->open[i] + LINE_OPENS : 1.0f;
            more = 1;
        }
        d->damp_g[i] = r->full[i] * r->open[i];
    }
    r->opening = more;
}

/* the taps at once where they go */
static void jump(struct room_state *r)
{
    struct design *d = &r->rv.d;
    for (int j = 0; j < 8; j++) {
        d->erdl[j] = r->tap_to[j];
        d->erdr[j] = r->tap_to[8 + j];
        r->type.ergl[j] = r->gain_to[j];
        r->type.ergr[j] = r->gain_to[8 + j];
    }
    r->sliding = 0;
}

/* ... and a step on their way, per 16 frames */
static void slide(struct room_state *r)
{
    struct design *d = &r->rv.d;
    int moved = 0;
    for (int j = 0; j < 2 * SPR_TAPS; j++) {
        uint32_t *at = j < 8 ? &d->erdl[j] : &d->erdr[j - 8];
        float *g = j < 8 ? &r->type.ergl[j] : &r->type.ergr[j - 8];
        const int far = (int)r->tap_to[j] - (int)*at;
        if (far) {
            *at = (uint32_t)((int)*at + (far > TAP_SLIDE ? TAP_SLIDE : far < -TAP_SLIDE ? -TAP_SLIDE : far));
            moved = 1;
        }
        const float dg = r->gain_to[j] - *g;
        if (dg > 1e-4f || dg < -1e-4f) {
            *g += TAP_GAIN * dg;
            moved = 1;
        } else {
            *g = r->gain_to[j];
        }
    }
    r->sliding = moved;
}

static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    struct room_state *r = state;
    struct state *s = &r->rv;
    (void)env;
    for (unsigned i = 0; i < sizeof *r / sizeof(float); i++)
        ((float *)r)[i] = 0.0f;
    float *b = buffer;
    for (uint32_t i = 0; i < BUF_FLOATS; i++)
        b[i] = 0.0f;
    set_lines(s, b);
    struct rt_type *t = &r->type;
    t->erg = ER_GAIN;
    t->flags = 2;
    for (int i = 0; i < 4; i++) {
        t->apd[i] = base_apd[i];
        t->erapd[i] = base_erapd[i];
    }
    t->early = 1.0f;
    t->lrate = 0.2f;
    t->erap = 0.33f;
    t->mtx = 0.70f;
    t->p37 = 1.0f;
    t->p38 = 700.0f;
    t->width = 0.95f;
    for (int i = 0; i < SPR_PARAMS; i++)
        r->knobs[i] = knobs[i];
    r->w = knobs[SPR_WIDTH];
    r->d = knobs[SPR_DEPTH];
    for (int i = 0; i < NL; i++)
        r->open[i] = 1.0f;
    aim(r);
    arrive(r);
    redesign(r);
    jump(r);
    s->gt = 1.0f;
    return 0;
}

static void process(void *state, const struct wvfx_io *io)
{
    struct room_state *r = state;
    struct state *s = &r->rv;
    const int n = io->frames;
    const float *k = io->knobs;
    /* the knobs: the size waits until it rests, the others are taken */
    int moved = 0, sized = 0;
    for (int i = 0; i < SPR_PARAMS; i++)
        if (k[i] != r->knobs[i]) {
            r->knobs[i] = k[i];
            moved = 1;
            sized |= i == SPR_WIDTH || i == SPR_DEPTH;
        }
    const int silent = s->idle;                         /* bypassed and rung out: nothing to hide */
    int take = 0;
    if (r->duck == 1) {                                 /* faded out in the last block */
        take = 1;
    } else if (k[SPR_WIDTH] != r->w || k[SPR_DEPTH] != r->d) {
        r->rest = sized ? 0 : r->rest + n;
        r->waited += n;
        const float dw = k[SPR_WIDTH] - r->w, dd = k[SPR_DEPTH] - r->d;
        const int far = dw > REST_FAR * r->w || -dw > REST_FAR * r->w || dd > REST_FAR * r->d || -dd > REST_FAR * r->d;
        if (silent)
            take = 1;
        else if (r->rest >= REST || (r->waited >= REST_MOST && far))
            r->duck = 1;
    } else {
        r->rest = r->waited = 0;
    }
    if (take) {
        r->w = k[SPR_WIDTH];
        r->d = k[SPR_DEPTH];
        r->rest = r->waited = r->duck = 0;
        aim(r);
        arrive(r);
        redesign(r);
        jump(r);
        if (!silent)
            shut_lines(r);
    } else if (moved || r->gliding) {
        if (moved) {
            aim(r);
            r->sliding = r->gliding = 1;
        }
        if (silent)
            arrive(r);
        else
            glide(r);
        redesign(r);
        if (silent)
            jump(r);
    }
    const struct design *d = &s->d;
    float *x = io->io;
    /* on: the mix; bypassed: the tail rings over the input */
    const float tw = r->duck ? 0.0f : d->gw, td = io->enabled ? d->gd : 0.0f, tt = io->enabled ? 0.0f : 1.0f;
    if (!io->enabled && s->idle && s->gd == 0.0f && s->gt == 1.0f)
        return;
    float wet[2 * WVFX_MAX_FRAMES];
    for (int i = 0; i < 2 * n; i++)
        wet[i] = x[i];
    for (int c0 = 0; c0 + N <= n; c0 += N) {
        if (r->sliding)
            slide(r);
        if (r->opening)
            open_lines(r);
        step(s, &wet[2 * c0], io->enabled);
    }
    float peak = 0.0f;
    for (int i = 0; i < 2 * n; i++)
        peak = __builtin_fmaxf(peak, __builtin_fabsf(wet[i]));
    /* once below -140 dB for 0.1 s with the input closed, nothing runs */
    if (io->enabled || peak > 1e-7f || s->in_g > 1e-6f) {
        s->quiet = 0;
        s->idle = 0;
    } else if (++s->quiet > 70) {
        s->idle = 1;
    }
    const float dw = wvfx_ramp_step(s->gw, tw, n), dd = wvfx_ramp_step(s->gd, td, n), dt = wvfx_ramp_step(s->gt, tt, n);
    float gw = s->gw, gd = s->gd, gt = s->gt;
    for (int i = 0; i < n; i++) {
        gw += dw;
        gd += dd;
        gt += dt;
        x[2 * i] = gw * wet[2 * i] + (gd + gt) * x[2 * i];
        x[2 * i + 1] = gw * wet[2 * i + 1] + (gd + gt) * x[2 * i + 1];
    }
    s->gw = tw;
    s->gd = td;
    s->gt = tt;
}

const struct wvfx_desc spatial_reverb_block = {
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_RVB, 4),
    .menu = WVFX_RVB,
    .nparams = sizeof params / sizeof params[0],
    .name = "Spatial Reverb",
    .category = "Reverb",
    .params = params,
    .state_size = sizeof(struct room_state),
    .buffer_size = BUF_FLOATS * sizeof(float),
    .init = init,
    .process = process,
    .poll = 0,
};
