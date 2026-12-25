/*
 * Graphic EQ (EQ menu, waveod's): seven sliders an octave apart, 100 Hz to 6.4 kHz, +-15 dB each, and a level of
 * +-15 dB. Stereo. What the sliders do together is in blocks/graphic_eq.h, which the block's editor draws from too
 * (ui/editors/graphic_eq_editor.c: the sliders themselves, and the curve they make).
 *
 * The bands are not one filter after another but hang on one sum, as on an analog graphic equaliser: the boosts
 * forward, the cuts in the feedback,
 *
 *     x' = x - sum of m U(x')              the cuts: a loop with no delay in it, solved each sample (every U is a
 *     y  = x' + sum of n U(x')             filter whose output is its input times a number plus what it holds)
 *
 * U is a state-variable band-pass (the top band: a one-pole high-pass), by the bilinear transform with each band
 * at its own frequency.
 *
 * Nothing clicks: a slider glides in dB, a quarter of the way per block (about 6 ms), and while it moves its
 * band's coefficients go from one block's to the next's a sample at a time; a band at 0 dB that does not move is
 * not computed, and starts from rest when its slider leaves 0. The level glides the same way and the bypass fades
 * over one block. While both channels carry the same signal only one is computed. With
 * every slider at 0 the signal passes untouched, to the bit.
 */
#include "sdk/wvfx.h"

#define GEQ_EXP2 wvfx_exp2
#include "blocks/graphic_eq.h"

#define GLIDE 0.25f                             /* of the way to the slider per block */
#define SNAP  0.02f                             /* dB: there */
#define TINY  1e-18f                            /* what a filter holds, under this: nothing */

static const struct wvfx_param params[] = {
    { "100Hz", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_100, 0, 0, 0, 0, "%.1f dB" },
    { "200Hz", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_200, 0, 0, 0, 0, "%.1f dB" },
    { "400Hz", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_400, 0, 0, 0, 0, "%.1f dB" },
    { "800Hz", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_800, 0, 0, 0, 0, "%.1f dB" },
    { "1.6kHz", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_1K6, 0, 0, 0, 0, "%.1f dB" },
    { "3.2kHz", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_3K2, 0, 0, 0, 0, "%.1f dB" },
    { "6.4kHz", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_6K4, 0, 0, 0, 0, "%.1f dB" },
    { "Level", -GEQ_RANGE, GEQ_RANGE, GEQ_STEP, 0.0f, GEQ_LEVEL, 0, 0, 0, 0, "%.1f dB" },
};

_Static_assert(sizeof params / sizeof params[0] == GEQ_PARAMS, "blocks/graphic_eq.h: the parameters");

/* a band's filter as set: a1 its denominator's inverse (a bell: 1 / (1 + g (g + k)); the shelf: 1 / (1 + g c)), and
   its two weights, on what the filter gives before it is scaled to 1 at its frequency (a bell: times k) */
struct coef {
    float a1, n, m;
};

struct state {
    float g[GEQ_BANDS];             /* tan(pi f / rate) of each band */
    float db[GEQ_BANDS];            /* the sliders as they glide */
    struct coef c[GEQ_BANDS];       /* the filters at db */
    float ic[2][GEQ_BANDS][2];      /* what they hold, a channel each (the shelf: [0] only) */
    float level_db, level;          /* the level as it glides, and as a gain, ramped per block */
    float on;                       /* 0..1: dry .. processed, ramped per block (bypass) */
    uint8_t live[GEQ_BANDS];        /* the band is computed */
    uint8_t rest;                   /* bypassed and faded out: the filters hold nothing */
};

static struct coef coef_at(const struct state *s, int i, float db)
{
    struct geq_band b;
    geq_set(db, i == GEQ_SHELF, &b);
    if (i == GEQ_SHELF)
        return (struct coef){ 1.0f / (1.0f + s->g[i] * b.c), b.n, b.m };
    return (struct coef){ 1.0f / (1.0f + s->g[i] * (s->g[i] + b.c)), b.n * b.c, b.m * b.c };
}

/* a slider on its way: a part of what is left per block, then there */
static float glide(float was, float want)
{
    const float now = was + (want - was) * GLIDE;
    return now - want < SNAP && want - now < SNAP ? want : now;
}

static float level_of(float db)
{
    db = geq_db(db);
    return db == 0.0f ? 1.0f : wvfx_db(db);
}

static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    (void)buffer;
    struct state *s = state;
    for (unsigned i = 0; i < sizeof *s; i++)
        ((uint8_t *)s)[i] = 0;
    for (int i = 0; i < GEQ_BANDS; i++) {
        s->g[i] = geq_tan(GEQ_PI * GEQ_HZ[i] / env->rate);
        s->db[i] = geq_db(knobs[GEQ_100 + i]);
        s->c[i] = coef_at(s, i, s->db[i]);
        s->live[i] = s->db[i] != 0.0f;
    }
    s->level_db = geq_db(knobs[GEQ_LEVEL]);
    s->level = level_of(s->level_db);
    s->on = 1.0f;
    return 0;
}

#define SH (GEQ_BANDS - 1)                      /* the shelf's place in a block's lists, after the bells */

/* A block's bands over `chans` channels (1: both carry the same and the filters hold the same, the left is
   computed and written to both). c, d: the nb bells' filters and by how much they change a sample, and at SH the
   shelf's when it is computed; st: what they hold. */
static inline __attribute__((always_inline)) void run(float *x, int frames, const int chans, int nb, int shelf,
                                                      int moving, struct coef *c, const struct coef *d,
                                                      const float *g, float st[2][GEQ_BANDS][2], float on,
                                                      float d_on, float level, float d_level)
{
    float a2[GEQ_BANDS], a3[GEQ_BANDS], inv = 1.0f;
    for (int first = 1, f = 0; f < frames; f++) {
        if (moving || first) {                  /* the filters' numbers: once, or each sample while one moves */
            float sum = 1.0f;
            for (int j = 0; j < nb; j++) {
                if (moving) {
                    c[j].a1 += d[j].a1;
                    c[j].n += d[j].n;
                    c[j].m += d[j].m;
                }
                a2[j] = g[j] * c[j].a1;
                a3[j] = g[j] * a2[j];
                sum += c[j].m * a2[j];
            }
            if (shelf) {
                if (moving) {
                    c[SH].a1 += d[SH].a1;
                    c[SH].n += d[SH].n;
                    c[SH].m += d[SH].m;
                }
                sum += c[SH].m * c[SH].a1;
            }
            inv = 1.0f / sum;
            first = 0;
        }
        on += d_on;
        level += d_level;
        for (int ch = 0; ch < chans; ch++) {
            float (*ic)[2] = st[ch];
            const float in = x[2 * f + ch];
            float p[GEQ_BANDS], acc = in;
            for (int j = 0; j < nb; j++) {
                p[j] = c[j].a1 * ic[j][0] - a2[j] * ic[j][1];
                acc -= c[j].m * p[j];
            }
            if (shelf) {
                p[SH] = -c[SH].a1 * ic[SH][0];
                acc -= c[SH].m * p[SH];
            }
            const float xp = acc * inv;         /* x': the loop solved */
            float y = xp;
            for (int j = 0; j < nb; j++) {
                const float v1 = a2[j] * xp + p[j], v2 = ic[j][1] + a2[j] * ic[j][0] + a3[j] * (xp - ic[j][1]);
                ic[j][0] = 2.0f * v1 - ic[j][0];
                ic[j][1] = 2.0f * v2 - ic[j][1];
                y += c[j].n * v1;
            }
            if (shelf) {
                const float hp = c[SH].a1 * xp + p[SH], lp = xp - hp;
                ic[SH][0] = 2.0f * lp - ic[SH][0];
                y += c[SH].n * hp;
            }
            const float out = in + on * (y * level - in);
            x[2 * f + ch] = out;
            if (chans == 1)
                x[2 * f + 1] = out;
        }
    }
}

static void process(void *state, const struct wvfx_io *io)
{
    struct state *s = state;
    const float *k = io->knobs;
    const int frames = io->frames;
    const float to = io->enabled ? 1.0f : 0.0f;
    if (!frames)
        return;
    if (!io->enabled && s->on == 0.0f) {        /* bypassed: the sliders are taken as they are, the filters rest */
        if (!s->rest) {
            for (unsigned i = 0; i < sizeof s->ic; i++)
                ((uint8_t *)s->ic)[i] = 0;
            s->rest = 1;
        }
        for (int i = 0; i < GEQ_BANDS; i++) {
            s->db[i] = geq_db(k[GEQ_100 + i]);
            s->c[i] = coef_at(s, i, s->db[i]);
            s->live[i] = s->db[i] != 0.0f;
        }
        s->level_db = geq_db(k[GEQ_LEVEL]);
        s->level = level_of(s->level_db);
        return;
    }
    s->rest = 0;

    /* the sliders glide; the bands this block computes, the bells first: their filters as they are, what they
       hold, and by how much they change a sample */
    int idx[GEQ_BANDS], nb = 0, shelf = 0, moving = 0;
    struct coef c[GEQ_BANDS], d[GEQ_BANDS];
    float g[GEQ_BANDS], st[2][GEQ_BANDS][2];
    for (int i = 0; i < GEQ_BANDS; i++) {
        const float was = s->db[i], now = glide(was, geq_db(k[GEQ_100 + i]));
        if (now == was && !s->live[i])
            continue;                           /* at 0 and still */
        if (!s->live[i]) {                      /* leaves 0: from rest */
            s->ic[0][i][0] = s->ic[0][i][1] = s->ic[1][i][0] = s->ic[1][i][1] = 0.0f;
            s->live[i] = 1;
        }
        const int j = i == GEQ_SHELF ? SH : nb++;
        shelf |= i == GEQ_SHELF;
        idx[j] = i;
        g[j] = s->g[i];
        c[j] = s->c[i];
        d[j] = (struct coef){ 0.0f, 0.0f, 0.0f };
        for (int ch = 0; ch < 2; ch++)
            st[ch][j][0] = s->ic[ch][i][0], st[ch][j][1] = s->ic[ch][i][1];
        if (now != was) {
            const struct coef e = coef_at(s, i, now);
            const float f = 1.0f / (float)frames;
            d[j] = (struct coef){ (e.a1 - c[j].a1) * f, (e.n - c[j].n) * f, (e.m - c[j].m) * f };
            s->c[i] = e;
            s->db[i] = now;
            moving = 1;
        }
    }
    s->level_db = glide(s->level_db, geq_db(k[GEQ_LEVEL]));
    const float level_to = level_of(s->level_db);
    const float d_on = wvfx_ramp_step(s->on, to, frames), d_level = wvfx_ramp_step(s->level, level_to, frames);
    float *x = io->io;
    if (!nb && !shelf) {                        /* every slider at 0 */
        float on = s->on, level = s->level;
        if (on != 1.0f || to != 1.0f || level != 1.0f || level_to != 1.0f)
            for (int f = 0; f < frames; f++) {
                on += d_on;
                level += d_level;
                x[2 * f] += on * (x[2 * f] * level - x[2 * f]);
                x[2 * f + 1] += on * (x[2 * f + 1] * level - x[2 * f + 1]);
            }
        s->on = to;
        s->level = level_to;
        return;
    }

    /* a guitar's chain is one channel in two until an effect widens it: half the work then */
    int one = 1;
    for (int f = 0; f < frames && one; f++)
        one = x[2 * f] == x[2 * f + 1];
    for (int j = 0; j < GEQ_BANDS && one; j++)
        if (j < nb || (shelf && j == SH))
            one = st[0][j][0] == st[1][j][0] && st[0][j][1] == st[1][j][1];
    if (one)
        run(x, frames, 1, nb, shelf, moving, c, d, g, st, s->on, d_on, s->level, d_level);
    else
        run(x, frames, 2, nb, shelf, moving, c, d, g, st, s->on, d_on, s->level, d_level);
    s->on = to;
    s->level = level_to;

    /* what the filters hold goes back (what falls towards nothing ends there); a band back at 0 and still is left
       out from the next block on */
    for (int j = 0; j < GEQ_BANDS; j++) {
        if (j >= nb && !(shelf && j == SH))
            continue;
        const int i = idx[j];
        for (int n = 0; n < 2; n++) {
            const float v = st[0][j][n] < TINY && st[0][j][n] > -TINY ? 0.0f : st[0][j][n];
            const float w = st[1][j][n] < TINY && st[1][j][n] > -TINY ? 0.0f : st[1][j][n];
            s->ic[0][i][n] = v;
            s->ic[1][i][n] = one ? v : w;
        }
        if (s->db[i] == 0.0f && geq_db(k[GEQ_100 + i]) == 0.0f)
            s->live[i] = 0;
    }
}

const struct wvfx_desc graphic_eq_block = {
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_EQ, 2),
    .menu = WVFX_EQ,
    .nparams = sizeof params / sizeof params[0],
    .name = "Graphic EQ",
    .category = "EQ",
    .params = params,
    .state_size = sizeof(struct state),
    .buffer_size = 0,
    .init = init,
    .process = process,
    .poll = 0,
};
