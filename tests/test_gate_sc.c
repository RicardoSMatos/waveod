/*
 * Gate SC (blocks/gate_sc.c) and what its editor reads of it (blocks/gate_sc_status.h):
 *   - the sound: the block against the gate's sums written out here, sample for sample, over what a gate meets
 *     (a key that is not the signal, silence, notes that die away, a bypass in the middle, knobs out of range);
 *   - the gate itself: closed it turns down by the Range, it opens at the Threshold and closes 6 dB lower, after
 *     the Hold;
 *   - the status: a point every GSC_POINT_FRAMES, counted, the newest last, each with the highest level the
 *     detector had (of the key that is chosen, and of one sample if that is all there was), whether the gate was
 *     open at any time in it, and the most it turned down; a look that comes late finds the points it missed;
 *     bypassed, the points say nothing is turned down; no more bytes than asked for.
 */
#include "blocks/gate_sc_status.h"
#include "sdk/wvfx.h"
#include "test.h"
#include <math.h>
#include <string.h>

#define FRAMES 64

extern const struct wvfx_desc gate_sc_block;    /* (the application's own: built with it, not here) */

enum { K_THRESHOLD, K_RANGE, K_ATTACK, K_HOLD, K_RELEASE, K_KEY };

static union { uint8_t bytes[2048]; uint32_t align; } st;
static float knob[WVFX_KNOBS];

static void start(void)
{
    const struct wvfx_env env = { .abi = WVFX_ABI, .rate = 44100.0f, .max_frames = FRAMES };
    memset(&st, 0xA5, sizeof st);               /* (init is given memory that is not cleared) */
    for (int i = 0; i < gate_sc_block.nparams; i++)
        knob[gate_sc_block.params[i].knob] = gate_sc_block.params[i].def;
    gate_sc_block.init(&st, 0, &env, knob);
}

/* ---------------------------------------------------------------- the gate's sums, as the block had them before
   it kept anything for a picture: what it must still sound like */

struct plain {
    float rate, env, gain;
    uint32_t hold_left;
    uint8_t open;
};

static void plain_start(struct plain *p)
{
    p->rate = 44100.0f;
    p->env = 0.0f;
    p->gain = 1.0f;
    p->hold_left = 0;
    p->open = 1;
}

static void plain_run(struct plain *s, float *x, const float *aux, const float *k, int frames, int enabled)
{
    float open_at = wvfx_db(wvfx_clamp(k[K_THRESHOLD], -90.0f, 0.0f));
    float close_at = open_at * wvfx_db(-6.0f);
    float floor = wvfx_db(-wvfx_clamp(k[K_RANGE], 0.0f, 90.0f));
    if (k[K_RANGE] >= 89.5f)
        floor = 0.0f;
    float att = wvfx_coef(wvfx_clamp(k[K_ATTACK], 0.1f, 50.0f), s->rate);
    float rel = wvfx_coef(wvfx_clamp(k[K_RELEASE], 5.0f, 2000.0f), s->rate);
    float det = wvfx_coef(10.0f, s->rate);
    uint32_t hold = (uint32_t)(wvfx_clamp(k[K_HOLD], 0.0f, 500.0f) * 0.001f * s->rate);
    const float *key = k[K_KEY] >= 0.5f || !aux ? x : aux;
    float env = s->env, g = s->gain;
    for (int f = 0; f < frames; f++) {
        float a = key[2 * f] < 0 ? -key[2 * f] : key[2 * f], b = key[2 * f + 1] < 0 ? -key[2 * f + 1] : key[2 * f + 1];
        float peak = a > b ? a : b;
        env = peak > env ? peak : env * det;
        if (env >= open_at) {
            s->open = 1;
            s->hold_left = hold;
        } else if (s->open && env < close_at) {
            if (s->hold_left)
                s->hold_left--;
            else
                s->open = 0;
        }
        float target = !enabled || s->open ? 1.0f : floor;
        g = target > g ? target + (g - target) * att : target + (g - target) * rel;
        x[2 * f] *= g;
        x[2 * f + 1] *= g;
    }
    s->env = env;
    s->gain = g;
}

/* ---------------------------------------------------------------- what is played */

static uint32_t seed;

static float noise(void)
{
    seed = seed * 1664525u + 1013904223u;
    return (float)(int32_t)seed * (1.0f / 2147483648.0f);
}

/* Block `b` of a take: the key (a guitar's notes: bursts that die away, hiss under them, a different level on each
   side) and the signal (an amp's: hiss always, the notes louder). `kind` picks what the notes do. */
static void take(int kind, int b, float *key, float *sig)
{
    for (int f = 0; f < FRAMES; f++) {
        const int n = b * FRAMES + f;
        const float t = (float)(n % 22050) / 44100.0f;            /* a note every half second */
        float note = expf(-t * (kind == 1 ? 40.0f : 9.0f)) * sinf(6.2831853f * 196.0f * (float)n / 44100.0f);
        if (kind == 2 && (n / 22050) % 3 == 1)
            note = 0.0f;                                          /* a rest */
        if (kind == 3)
            note *= 0.004f;                                       /* notes around the threshold's default */
        const float hiss = 0.0004f * noise();
        key[2 * f] = 0.5f * note + hiss;
        key[2 * f + 1] = 0.35f * note - hiss;
        sig[2 * f] = 0.9f * note + 0.02f * noise();
        sig[2 * f + 1] = 0.8f * note + 0.02f * noise();
    }
}

struct setting {
    int kind, aux;
    float thr, range, attack, hold, release, key;
    const char *what;
};

static void set_knobs(const struct setting *set)
{
    knob[K_THRESHOLD] = set->thr, knob[K_RANGE] = set->range, knob[K_ATTACK] = set->attack;
    knob[K_HOLD] = set->hold, knob[K_RELEASE] = set->release, knob[K_KEY] = set->key;
}

/* a take of 3.5 s through the block and through the sums, bypassed in its middle if asked: how many samples
   differ, and the largest sample out */
static int compare(const struct setting *set, int bypass, float *loudest)
{
    struct plain p;
    float key[2 * FRAMES], a[2 * FRAMES], c[2 * FRAMES];
    int differ = 0;
    start();
    set_knobs(set);
    plain_start(&p);
    seed = 12345u + (uint32_t)set->kind;
    *loudest = 0.0f;
    for (int b = 0; b < 2400; b++) {
        const int enabled = !(bypass && b >= 700 && b < 1100);
        take(set->kind, b, key, a);
        memcpy(c, a, sizeof c);
        const struct wvfx_io w = { .io = a, .aux = set->aux ? key : 0, .knobs = knob, .frames = FRAMES,
                                   .enabled = (uint8_t)enabled };
        gate_sc_block.process(&st, &w);
        plain_run(&p, c, set->aux ? key : 0, knob, FRAMES, enabled);
        for (int i = 0; i < 2 * FRAMES; i++) {
            differ += memcmp(&a[i], &c[i], sizeof a[i]) != 0;
            *loudest = fabsf(a[i]) > *loudest ? fabsf(a[i]) : *loudest;
        }
    }
    return differ;
}

/* `blocks` blocks of a 1 kHz tone at `db` on the key and at -20 dB on the signal; the last block's largest output
   sample over its largest input sample, dB */
static float play(float db, int blocks, int enabled, int *phase)
{
    float key[2 * FRAMES], io[2 * FRAMES], in = 0.0f, out = 0.0f;
    const float amp = powf(10.0f, db / 20.0f);
    for (int b = 0; b < blocks; b++) {
        for (int f = 0; f < FRAMES; f++, (*phase)++) {
            const float w = sinf(6.2831853f * 1000.0f * (float)*phase / 44100.0f);
            key[2 * f] = key[2 * f + 1] = amp * w;
            io[2 * f] = io[2 * f + 1] = 0.1f * w;
        }
        in = out = 0.0f;
        for (int f = 0; f < FRAMES; f++)
            in = fabsf(io[2 * f]) > in ? fabsf(io[2 * f]) : in;
        const struct wvfx_io w = { .io = io, .aux = key, .knobs = knob, .frames = FRAMES, .enabled = (uint8_t)enabled };
        gate_sc_block.process(&st, &w);
        for (int f = 0; f < FRAMES; f++)
            out = fabsf(io[2 * f]) > out ? fabsf(io[2 * f]) : out;
    }
    return out > 0.0f ? 20.0f * log10f(out / in) : -200.0f;
}

static void test_sound(void)
{
    static const struct setting set[] = {
        { 0, 1, -55.0f, 90.0f, 1.0f, 50.0f, 100.0f, 0.0f, "as it comes" },
        { 0, 1, -30.0f, 20.0f, 1.0f, 50.0f, 100.0f, 0.0f, "a range of 20 dB" },
        { 1, 1, -24.0f, 90.0f, 0.1f, 0.0f, 5.0f, 0.0f, "short notes, no hold, the fastest" },
        { 2, 1, -40.0f, 60.0f, 50.0f, 500.0f, 2000.0f, 0.0f, "rests, the slowest" },
        { 3, 1, -55.0f, 90.0f, 1.0f, 50.0f, 100.0f, 0.0f, "notes around the threshold" },
        { 0, 1, -20.0f, 40.0f, 5.0f, 20.0f, 60.0f, 1.0f, "keyed by the chain" },
        { 0, 0, -20.0f, 40.0f, 5.0f, 20.0f, 60.0f, 0.0f, "no input to key from" },
        { 2, 1, 12.0f, 120.0f, 0.0f, -5.0f, 9000.0f, 0.0f, "knobs out of range" },
        { 0, 1, 0.0f, 0.0f, 1.0f, 50.0f, 100.0f, 0.0f, "never open, no range" },
    };
    for (int i = 0; i < (int)(sizeof set / sizeof set[0]); i++)
        for (int bypass = 0; bypass < 2; bypass++) {
            float loudest;
            const int differ = compare(&set[i], bypass, &loudest);
            CHECK(differ == 0, "%s%s: the block is the gate's sums, sample for sample (%d differ)", set[i].what,
                  bypass ? ", bypassed in the middle" : "", differ);
            CHECK(loudest > 0.01f, "%s: and something was played (%.4f)", set[i].what, (double)loudest);
        }
}

static struct gate_sc_status look(void)
{
    struct gate_sc_status s;
    memset(&s, 0xEE, sizeof s);
    gate_sc_block.status(&st, &s, sizeof s);
    return s;
}

static void test_points(void)
{
    const int point = GSC_POINT_FRAMES / FRAMES;                  /* blocks to a point */
    const int last = GSC_POINTS - 1;
    struct gate_sc_status s, late;
    int phase = 0;

    CHECK(_Alignof(struct gate_sc_status) <= 4 && sizeof(struct gate_sc_status) == 8 + 2 * GSC_POINTS,
          "the status: nothing between its fields");
    CHECK((gate_sc_block.flags & WVFX_STATUS) && gate_sc_block.status, "the block says it has a status");
    if (!(gate_sc_block.flags & WVFX_STATUS) || !gate_sc_block.status)
        return;

    /* nothing yet, then a point every 8 blocks */
    start();
    knob[K_THRESHOLD] = -40.0f, knob[K_RANGE] = 30.0f;
    CHECK(gate_sc_block.status(&st, &s, sizeof s) == (int)sizeof s, "all of it");
    CHECK(s.version == GATE_SC_STATUS && s.points == GSC_POINTS && s.frames == GSC_POINT_FRAMES && s.count == 0,
          "a block that has not played: no point");
    CHECK(s.level[last] == GSC_LEVEL && s.reduce[last] == 0 && s.level[0] == GSC_LEVEL && s.reduce[0] == 0,
          "... and silence, closed, nothing turned down in their place");
    play(-30.0f, point - 1, 1, &phase);
    CHECK(look().count == 0, "not a point before its time");
    play(-30.0f, 1, 1, &phase);
    s = look();
    CHECK(s.count == 1, "a point every %d frames", GSC_POINT_FRAMES);
    CHECK(s.level[last] == (30 | GSC_OPEN) && s.reduce[last] == 0,
          "a key at -30 dB over the threshold: 30 under full scale, open, nothing turned down (%d, %d)",
          s.level[last], s.reduce[last]);
    CHECK(s.level[last - 1] == GSC_LEVEL, "the one before it: none yet");

    /* under the threshold: closed, down by the Range */
    play(-60.0f, point * 80, 1, &phase);
    s = look();
    CHECK(s.count == 81, "80 more points (%u)", (unsigned)s.count);
    CHECK(s.level[last] == 60, "a key at -60 dB: 60 under, closed (%d)", s.level[last]);
    CHECK(s.reduce[last] == 60, "down by the Range of 30 dB: 60 halves (%d)", s.reduce[last]);
    CHECK(s.level[0] == 60 && s.reduce[0] >= 56 && s.reduce[0] <= s.reduce[last],
          "the oldest of the %d is of the closed gate too, the last of its release (%d, %d)", GSC_POINTS,
          s.level[0], s.reduce[0]);

    /* a look that comes late: what it missed is there, in order */
    play(-30.0f, point * 5, 1, &phase);
    late = look();
    CHECK(late.count - s.count == 5, "5 points later");
    CHECK(late.level[last] == (30 | GSC_OPEN) && late.level[last - 4] == (30 | GSC_OPEN) && late.level[last - 5] == 60,
          "the 5 new ones last and open, the closed gate before them (%d %d %d)", late.level[last],
          late.level[last - 4], late.level[last - 5]);
    CHECK(memcmp(late.level, s.level + 5, GSC_POINTS - 5) == 0 && memcmp(late.reduce, s.reduce + 5, GSC_POINTS - 5) == 0,
          "the rest moved 5 to the left");
    CHECK(late.reduce[last - 4] == 60 && late.reduce[last] == 0,
          "the point it opened in: still down as it began (%d), the newest: not (%d)", late.reduce[last - 4],
          late.reduce[last]);

    /* the Hold: open, with a key far under the line */
    start();
    knob[K_THRESHOLD] = -40.0f, knob[K_RANGE] = 30.0f, knob[K_HOLD] = 300.0f, knob[K_RELEASE] = 5.0f;
    play(-30.0f, point * 2, 1, &phase);
    play(-80.0f, point * 10, 1, &phase);                          /* 116 ms on */
    s = look();
    CHECK(s.level[last] == (80 | GSC_OPEN) && s.reduce[last] == 0, "inside the Hold: a key at -80 dB, open (%d, %d)",
          s.level[last], s.reduce[last]);
    play(-80.0f, point * 30, 1, &phase);                          /* 464 ms on */
    s = look();
    CHECK(s.level[last] == 80 && s.reduce[last] == 60, "after it: closed, down (%d, %d)", s.level[last], s.reduce[last]);

    /* open for a moment inside a point, closed at both its ends: the point says open */
    start();
    knob[K_THRESHOLD] = -25.0f, knob[K_RANGE] = 30.0f, knob[K_HOLD] = 0.0f, knob[K_RELEASE] = 5.0f;
    play(-80.0f, point * 40, 1, &phase);
    CHECK(!(look().level[last] & GSC_OPEN), "closed");
    play(-24.0f, 1, 1, &phase);
    play(-80.0f, point - 1, 1, &phase);
    s = look();
    play(-80.0f, point, 1, &phase);
    late = look();
    CHECK((s.level[last] & GSC_OPEN) && (s.level[last] & GSC_LEVEL) == 24, "a note of one block: its point is open, at -24 dB (%d)",
          s.level[last]);
    CHECK(!(late.level[last] & GSC_OPEN), "... and the next one closed: it closed inside the first");

    /* the level is the detector's highest: one sample is enough */
    start();
    knob[K_THRESHOLD] = 0.0f;
    play(-60.0f, point * 3 + 2, 1, &phase);
    {
        float key[2 * FRAMES] = { 0 }, io[2 * FRAMES] = { 0 };
        key[2 * 10] = -0.5f;                                      /* (one side, negative) */
        const struct wvfx_io w = { .io = io, .aux = key, .knobs = knob, .frames = FRAMES, .enabled = 1 };
        gate_sc_block.process(&st, &w);
    }
    play(-60.0f, point - 3, 1, &phase);
    s = look();
    CHECK(s.count == 4 && s.level[last] == 6, "a click of one sample at -6 dB: the point's level (%d)", s.level[last]);

    /* the key that is chosen: the chain's signal (the tone at -20 dB), not the input */
    start();
    knob[K_KEY] = 1.0f;
    play(-70.0f, point * 4, 1, &phase);
    CHECK(look().level[last] == (20 | GSC_OPEN), "keyed by the chain: its level (%d)", look().level[last]);

    /* the Range at its top: more than the bytes count */
    start();
    knob[K_THRESHOLD] = -40.0f;
    play(-60.0f, 1400, 1, &phase);
    CHECK(look().reduce[last] == 255, "the Range at 90: silence (%d)", look().reduce[last]);

    /* bypassed: nothing turned down, whatever the gate would do */
    start();
    knob[K_THRESHOLD] = -40.0f, knob[K_RANGE] = 30.0f;
    play(-60.0f, point * 60, 1, &phase);
    CHECK(look().reduce[last] == 60, "closed (%d)", look().reduce[last]);
    play(-60.0f, point * 20, 0, &phase);
    s = look();
    CHECK(s.reduce[last] == 0 && s.level[last] == 60, "bypassed: nothing turned down, the key's level still (%d, %d)",
          s.reduce[last], s.level[last]);

    /* no more bytes than asked for */
    memset(&s, 0xEE, sizeof s);
    CHECK(gate_sc_block.status(&st, &s, 8) == 8 && s.level[0] == 0xEE, "8 bytes asked: 8 given");
    CHECK(gate_sc_block.status(&st, &s, 1000) == (int)sizeof s, "more asked than there is: all of it");
}

void test_gate_sc(void)
{
    int phase = 0;

    CHECK(gate_sc_block.nparams == 6 && gate_sc_block.state_size <= sizeof st, "the block: 6 knobs, a state of %u",
          (unsigned)gate_sc_block.state_size);
    test_sound();

    /* the gate: open over the threshold, closed by the Range under it */
    start();
    knob[K_THRESHOLD] = -40.0f, knob[K_RANGE] = 30.0f;
    float g = play(-30.0f, 200, 1, &phase);
    CHECK(fabsf(g) < 0.01f, "a key over the threshold: open (%.3f dB)", (double)g);
    g = play(-60.0f, 700, 1, &phase);
    CHECK(fabsf(g + 30.0f) < 0.05f, "a key under it: down by the Range (%.3f dB)", (double)g);
    g = play(-43.0f, 700, 1, &phase);
    CHECK(fabsf(g + 30.0f) < 0.05f, "3 dB under the threshold does not open it (%.3f dB)", (double)g);
    g = play(-39.0f, 200, 1, &phase);
    CHECK(fabsf(g) < 0.01f, "over it again: open (%.3f dB)", (double)g);
    g = play(-43.0f, 700, 1, &phase);
    CHECK(fabsf(g) < 0.01f, "... and 3 dB under it keeps it open: it closes 6 dB lower (%.3f dB)", (double)g);
    g = play(-47.0f, 700, 1, &phase);
    CHECK(fabsf(g + 30.0f) < 0.05f, "7 dB under: closed (%.3f dB)", (double)g);

    /* the Range at its top is silence */
    start();
    knob[K_THRESHOLD] = -40.0f;
    g = play(-60.0f, 1400, 1, &phase);
    CHECK(g < -150.0f, "the Range at 90: nothing left (%.1f dB)", (double)g);

    /* the Hold: open that long under the closing level */
    start();
    knob[K_THRESHOLD] = -40.0f, knob[K_RANGE] = 30.0f, knob[K_HOLD] = 300.0f, knob[K_RELEASE] = 5.0f;
    play(-30.0f, 100, 1, &phase);
    g = play(-80.0f, 150, 1, &phase);                             /* 218 ms on */
    CHECK(fabsf(g) < 0.01f, "inside the Hold: still open (%.3f dB)", (double)g);
    g = play(-80.0f, 150, 1, &phase);                             /* 435 ms on */
    CHECK(fabsf(g + 30.0f) < 0.05f, "after it: closed (%.3f dB)", (double)g);

    test_points();
}
