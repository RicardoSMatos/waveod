/*
 * The Delay's echoes as sums (blocks/delay_echoes.h, what the Delay's editor draws) against the block itself
 * (blocks/delay.c), on the PC: the header has its own copy of how each type routes its lines, and this is what
 * keeps the two the same.
 *
 * A short tone on both sides alike, Mix 100 %, Feedback 50 %, the modulation off; the first four repeats of each
 * of the 24 types:
 *   - when: each side's repeat where the sums say (the middle of its energy), on the sides they say;
 *   - the side: where the sums say a side is silent it is, where they say both sides the same they are (but on
 *     the types whose pans move, and past the first repeat of those with a diffuser);
 *   - how loud: on the types with nothing in the loop but its cuts, each repeat as loud as the sums say;
 * and the sums' own: the mix law's ends, a synced Time and its limit, the nearest division.
 *
 * The tone is on both sides alike, as the sums take the note to be: what tells a type with one line from one with
 * a line a side on the same times (a note on one side only) is not held here, and the editor does not draw it.
 */
#include "test.h"
#include "sdk/wvfx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "blocks/delay_echoes.h"

extern const struct wvfx_desc delay_block;

#define FRAMES 64
#define FS     44100.0f
#define AT     22050                            /* the tone starts here: the block's input has faded in */
#define TONE   441                              /* 10 ms */
#define REPEATS 4
#define NB     1240                             /* 1.8 s */

/* what of a type the sums leave out, so what of it is not held against them */
enum {
    PANS = 1,                                   /* its pans move: not the sides */
    LOOP = 2,                                   /* something in its loop changes the repeats' sizes: not how loud */
    SMEAR = 4,                                  /* a diffuser spreads its repeats: when, less closely */
};

static const uint8_t leaves[DLE_TYPES] = {
    0, 0, LOOP, LOOP, LOOP, 0, 0, LOOP | SMEAR, LOOP, LOOP, LOOP, LOOP | SMEAR,
    LOOP, LOOP, LOOP, LOOP, LOOP, LOOP, LOOP | SMEAR, LOOP | SMEAR, LOOP | PANS, LOOP, PANS, 0,
};

static float tone(long n)
{
    if (n < AT || n >= AT + TONE)
        return 0.0f;
    const float p = (float)(n - AT) / (float)TONE;
    return 0.05f * (0.5f - 0.5f * cosf(6.2831853f * p)) * sinf(6.2831853f * 1000.0f * (float)(n - AT) / FS);
}

static void play(int type, float fb, float *out)
{
    const struct wvfx_desc *d = &delay_block;
    void *state = calloc(1, d->state_size), *buffer = calloc(1, d->buffer_size);
    float knobs[WVFX_KNOBS] = { 0 };
    for (int i = 0; i < d->nparams; i++)
        knobs[d->params[i].knob] = d->params[i].def;
    knobs[DLE_TYPE] = (float)type;
    knobs[DLE_TIME] = 200.0f;
    knobs[DLE_FB] = fb;
    knobs[DLE_MIX] = 100.0f;
    knobs[DLE_MODDEPTH] = 0.0f;
    struct wvfx_env env = { WVFX_ABI, FS, FRAMES, 0, 0, 0, 0 };
    d->init(state, buffer, &env, knobs);
    for (int b = 0; b < NB; b++) {
        float in[2 * FRAMES], ret[2 * FRAMES] = { 0 }, send[2 * FRAMES], *io = &out[2 * b * FRAMES];
        for (int f = 0; f < FRAMES; f++)
            io[2 * f] = io[2 * f + 1] = in[2 * f] = in[2 * f + 1] = tone((long)b * FRAMES + f);
        struct wvfx_io w = { io, in, send, ret, knobs, 500, FRAMES, 1, 0 };
        d->process(state, &w);
    }
    free(state);
    free(buffer);
}

/* the energy of a side from `from` over `n` frames, and its middle (frames from `from`) */
static double energy(const float *out, int ch, long from, long n, double *middle)
{
    double e = 0, m = 0;
    for (long i = 0; i < n; i++) {
        const long k = from + i;
        const double v = k >= 0 && k < (long)NB * FRAMES ? out[2 * k + ch] : 0.0;
        e += v * v;
        m += v * v * (double)i;
    }
    if (middle)
        *middle = e > 0 ? m / e : 0;
    return e;
}

static void test_against_block(void)
{
    static float out[2 * NB * FRAMES];
    double e_tone = 0;
    for (long n = AT; n < AT + TONE; n++)
        e_tone += (double)tone(n) * tone(n);
    float worst_ms = 0, worst_db = 0, worst_side = 0;
    int bad_when = 0, bad_side = 0, bad_loud = 0, at_when = -1, at_side = -1, at_loud = -1;
    for (int type = 0; type < DLE_TYPES; type++) {
        for (int sign = 0; sign < 2; sign++) {
            const float fb = sign ? -50.0f : 50.0f;
            float k[DLE_PARAMS] = { (float)type, 200.0f, fb, 100.0f, 0, 20, 20000, 1, 0, 0 };
            struct dle e;
            dle_design(k, 500, &e);
            play(type, fb, out);
            const long before = (long)(0.050f * FS), span = (long)(0.150f * FS);
            for (int n = 1; n <= REPEATS; n++, dle_next(&e)) {
                float heard[2];
                double got[2];
                dle_heard(&e, &heard[0], &heard[1]);
                for (int ch = 0; ch < 2; ch++) {
                    const double t = AT + (double)n * e.time[ch] * FS;
                    double mid;
                    got[ch] = energy(out, ch, (long)t - before, span, &mid);
                    if (heard[ch] < 0.02f)
                        continue;
                    /* when: the middle of the repeat's energy against the tone's own middle */
                    const float ms = (float)(((double)((long)t - before) + mid - (t + 0.5 * TONE)) * 1000.0 / FS);
                    /* (a loop with cuts in it is that much later each time round) */
                    const float tol = leaves[type] & SMEAR ? 40.0f : leaves[type] & LOOP ? 1.0f * (float)n : 0.3f;
                    if (fabsf(ms) > fabsf(worst_ms) && !(leaves[type] & (SMEAR | LOOP)))
                        worst_ms = ms;
                    if (!(got[ch] > 1e-9) || fabsf(ms) > tol) {
                        bad_when++;
                        at_when = type;
                    }
                    if (!(leaves[type] & (LOOP | PANS))) {
                        const float db = (float)(10.0 * log10(got[ch] / (e_tone * heard[ch] * heard[ch] * e.wet * e.wet)));
                        if (fabsf(db) > fabsf(worst_db))
                            worst_db = db;
                        if (!(fabsf(db) < 0.5f)) {
                            bad_loud++;
                            at_loud = type;
                        }
                    }
                }
                /* (a diffuser's tail of the repeats before fills the quieter side's later ones) */
                if (leaves[type] & PANS || (leaves[type] & SMEAR && n > 1))
                    continue;
                /* the sides: one against the other, as the sums have them (a silent side: 30 dB under) */
                const float want = 20.0f * log10f((heard[1] + 1e-3f) / (heard[0] + 1e-3f));
                const float is = (float)(10.0 * log10((got[1] + 1e-12 * e_tone) / (got[0] + 1e-12 * e_tone)));
                const int ok = want > 30.0f ? is > 30.0f : want < -30.0f ? is < -30.0f :
                               fabsf(is - want) < (leaves[type] & LOOP ? 4.0f : 1.5f);
                if (fabsf(want) < 30.0f && fabsf(is - want) > fabsf(worst_side) && !(leaves[type] & LOOP))
                    worst_side = is - want;
                if (!ok) {
                    bad_side++;
                    at_side = type;
                }
            }
        }
    }
    CHECK(!bad_when, "Delay's echoes: four repeats of the 24 types, Feedback +-50 %%, come when the sums say "
          "(%d not, last: type %d; furthest %.2f ms)", bad_when, at_when, worst_ms);
    CHECK(!bad_side, "Delay's echoes: on the sides the sums say (%d not, last: type %d; furthest %.2f dB)", bad_side,
          at_side, worst_side);
    CHECK(!bad_loud, "Delay's echoes: as loud as the sums say on the types with a plain loop (%d not, last: type "
          "%d; furthest %.2f dB)", bad_loud, at_loud, worst_db);
}

static void test_sums(void)
{
    float k[DLE_PARAMS] = { 0, 400, 30, 0, 0, 20, 20000, 1, 0, 0 };
    struct dle e;
    dle_design(k, 500, &e);
    CHECK(e.dry == 1.0f && e.wet < 1e-4f, "Delay's echoes: Mix 0: the note alone (wet %g)", e.wet);
    k[DLE_MIX] = 50;
    dle_design(k, 500, &e);
    CHECK(e.dry == 1.0f && e.wet == 1.0f, "Delay's echoes: Mix 50: both whole");
    k[DLE_MIX] = 100;
    dle_design(k, 500, &e);
    CHECK(e.dry == 0.0f && e.wet == 1.0f, "Delay's echoes: Mix 100: the repeats alone");

    /* a synced Time: the division of the beat, held at the lines' length */
    CHECK(fabsf(dle_seconds(4, 1, 500) - 0.5f) < 1e-6f && fabsf(dle_seconds(8, 1, 500) - 0.375f) < 1e-6f &&
          fabsf(dle_seconds(10, 1, 500) - 0.125f) < 1e-6f, "Delay's echoes: 1/4, 1/8D and 1/16 at 120 BPM");
    CHECK(dle_seconds(0, 1, 1500) == DLE_TMAX && dle_seconds(9999, 0, 500) == 4.0f &&
          dle_seconds(0, 0, 500) == 0.001f, "Delay's echoes: the Time's ends");
    CHECK(dle_beat_ms(120) == 500 && dle_beat_ms(7) == 500 && dle_beat_ms(300) == 200 && dle_beat_ms(40) == 1500,
          "Delay's echoes: the beat of a tempo, as the blocks are told it");

    /* the nearest division: by its time, not by its place in the list (1/2 is shorter than the 1/2D after it) */
    int ok = 1;
    for (int i = 0; i < DLE_DIVISIONS; i++)
        ok &= dle_division(dle_seconds((float)i, 1, 500), 500, 4) == i;
    CHECK(ok, "Delay's echoes: a division's own time finds it");
    CHECK(dle_division(1.2f, 500, 4) == 1 && dle_division(1.3f, 500, 4) == 2 && dle_division(0.01f, 500, 4) == 10 &&
          dle_division(9.0f, 500, 4) == 0, "Delay's echoes: the nearest division by its time");
    /* at 40 BPM 1/1 and 1/2D are both as long as the lines: the one chosen stays */
    CHECK(dle_division(5.0f, 1500, 2) == 2 && dle_division(5.0f, 1500, 0) == 0,
          "Delay's echoes: of two divisions as near, the one chosen");

    /* Ping-Pong: the left, then the right; Rotating: both, turning; a type with a shorter right side */
    k[DLE_TYPE] = 5;
    k[DLE_FB] = 50;
    dle_design(k, 500, &e);
    float l, r;
    dle_heard(&e, &l, &r);
    int pp = fabsf(l - 2.0f * DLE_LOOP) < 1e-6f && r == 0.0f;
    dle_next(&e);
    dle_heard(&e, &l, &r);
    pp &= l == 0.0f && fabsf(r - DLE_LOOP * DLE_LOOP) < 1e-6f;
    dle_next(&e);
    dle_heard(&e, &l, &r);
    pp &= fabsf(l - 0.5f * DLE_LOOP * DLE_LOOP * DLE_LOOP) < 1e-6f && r == 0.0f;
    CHECK(pp, "Delay's echoes: Ping-Pong starts on the left");
    k[DLE_TYPE] = 4;
    dle_design(k, 500, &e);
    CHECK(e.time[1] < e.time[0] && fabsf((e.time[1] - DLE_LAT) / (e.time[0] - DLE_LAT) - 0.95f) < 1e-5f,
          "Delay's echoes: Tape Wide's right side is shorter (%.4f / %.4f s)", e.time[1], e.time[0]);
}

/* Time and Sync name each other (model/rig.c: the switch moves the value it names to 1/4), by their places in the
   block's list: with the wrong one named, Sync on would move another knob */
static void test_sync_pair(void)
{
    const struct wvfx_desc *d = &delay_block;
    CHECK(d->nparams == DLE_PARAMS && d->params[DLE_TIME].sync == (0x10 | DLE_SYNC) &&
          d->params[DLE_SYNC].sync == (0x20 | DLE_TIME), "Delay: Time's switch is Sync (%#x) and Sync's value is Time (%#x)",
          d->params[DLE_TIME].sync, d->params[DLE_SYNC].sync);
    int same = 1;
    for (int i = 0; i < d->nparams; i++)
        same &= d->params[i].knob == i;
    CHECK(same, "Delay: its knobs are numbered as its list (delay_echoes.h reads them so)");
}

void test_delay_echoes(void)
{
    test_sync_pair();
    test_sums();
    test_against_block();
}
