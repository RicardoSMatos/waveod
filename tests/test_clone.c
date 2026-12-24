/* The long IR 2 Clone (blocks/clone/clone.c clone_long_block, blocks/clone/clone_long.h): which captures it takes,
   the same output as the original's Clone where both have room, and IR 2 past the original's 1024 taps. And the
   engine the captures play on (blocks/clone/clone_fast.c): the reference's output within float noise, the same
   with its spectra in the module code pool or in its state. */
#include "test.h"
#include "blocks/clone/clone_long.h"
#include "engine/blocks.h"
#include "engine/pools.h"
#include "sdk/wvfx.h"
#include "blocks/amps/stock.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern const struct wvfx_desc clone_block, clone_long_block, clone_fast_block;

#define CAP_SIZE 0x2288
#define N (64 * 160)

/* a block's state with no more than the pools' 8-byte alignment (calloc's 16 would hide a block that needs more) */
static void *state_alloc(uint32_t size, void **raw)
{
    *raw = calloc(1, size + 9);
    return (uint8_t *)*raw + 8;                     /* only 8-byte aligned, like the pools: the blocks align up */
}

static void put32(uint8_t *b, uint32_t at, uint32_t v) { memcpy(b + at, &v, 4); }
static void putf(uint8_t *b, uint32_t at, float v) { memcpy(b + at, &v, 4); }

/* a capture: identity IIRs, a mild saturation, IR 1 (128 taps, a decaying tone) at 0, IR 2 (len2 taps) after it,
   from tap2(i) */
static void make_capture(uint8_t *b, uint32_t magic, uint32_t len2, float (*tap2)(int))
{
    memset(b, 0, CAP_SIZE);
    put32(b, 0, magic);
    double iir[2][5] = {{1, 0, 0, 0, 0}, {1, 0, 0, 0, 0}};
    memcpy(b + 0x18, iir, sizeof iir);
    putf(b, 0x68, 0.6f);                          /* A+, A-, k+, k- */
    putf(b, 0x6c, 0.5f);
    putf(b, 0x70, 2.5f);
    putf(b, 0x74, 3.0f);
    put32(b, 0x78, 0);
    put32(b, 0x7c, 128);
    put32(b, 0x80, 128);
    put32(b, 0x84, len2);
    for (int i = 0; i < 128; i++)
        putf(b, 0x88 + 4 * i, (float)(exp(-i / 20.0) * cos(i * 0.3)) * 0.2f);
    for (uint32_t i = 0; i < len2 && 128 + i < (CAP_SIZE - 0x88) / 4; i++)
        putf(b, 0x88 + 4 * (128 + i), tap2((int)i));
}

static int delta_at;
static float tap_delta(int i) { return i == delta_at ? 1.0f : 0.0f; }
static float tap_room(int i) { return (float)(exp(-i / 600.0) * sin(i * 0.11)) * 0.3f; }

/* the block's left output for a test signal (a rising, gliding tone and a burst), one channel */
static void render_in(const struct wvfx_desc *d, const uint8_t *cap, uint32_t size, float *out, int n,
                      uint16_t frames)
{
    void *raw, *state = state_alloc(d->state_size, &raw);
    float knobs[WVFX_KNOBS] = {50, 50, 50, 50, 50};
    struct wvfx_env env = {WVFX_ABI, 44100.0f, frames, 0, 0, cap, size};
    d->init(state, 0, &env, knobs);
    static float io[128];
    for (int t = 0; t < n; t += 64) {
        for (int i = 0; i < 64; i++) {
            int k = t + i;
            float x = (float)(sin(k * (0.02 + k * 1e-6)) * (k / (double)n) * 1.5);
            if (k > n / 2 && k < n / 2 + 400)
                x += (float)((k * 7919 % 2003) / 2003.0 - 0.5);
            io[2 * i] = io[2 * i + 1] = x;
        }
        struct wvfx_io b = {io, io, 0, 0, knobs, 500, 64, 1, 0};
        d->process(state, &b);
        for (int i = 0; i < 64; i++)
            out[t + i] = io[2 * i];
    }
    free(raw);
}

static void render(const struct wvfx_desc *d, const uint8_t *cap, uint32_t size, float *out, int n)
{
    render_in(d, cap, size, out, n, 64);
}

#define NL (64 * 700)                   /* 1 s */

/* a plucked tone, for the longer renders */
static float render_input(int k, int n)
{
    (void)n;
    double env = exp(-(k % 11025) / 4000.0);
    return (float)(sin(k * 0.031) * 0.6 * env + sin(k * 0.0137) * 0.3 * env);
}

/* the block's left output with Bass, Middle, Treble at tone[]; toggle: on, off from n / 4 to n / 2, on again */
static void render_knobs(const struct wvfx_desc *d, const uint8_t *cap, float *out, int n, const float *tone, int toggle)
{
    void *raw, *state = state_alloc(d->state_size, &raw);
    float knobs[WVFX_KNOBS] = {50, 50, tone[0], tone[1], tone[2]};
    struct wvfx_env env = {WVFX_ABI, 44100.0f, 64, 0, 0, cap, 0x2000};
    d->init(state, 0, &env, knobs);
    static float io[128];
    for (int t = 0; t < n; t += 64) {
        for (int i = 0; i < 64; i++)
            io[2 * i] = io[2 * i + 1] = render_input(t + i, n);
        uint8_t on = !(toggle && t >= n / 4 && t < n / 2);
        struct wvfx_io b = {io, io, 0, 0, knobs, 500, 64, on, 0};
        d->process(state, &b);
        for (int i = 0; i < 64; i++)
            out[t + i] = io[2 * i];
    }
    free(raw);
}

/* the error's energy over the reference's, in dB */
static double err_db(const float *ref, const float *x, int n)
{
    double d = 0, e = 0;
    for (int i = 0; i < n; i++) {
        d += (double)(ref[i] - x[i]) * (ref[i] - x[i]);
        e += (double)ref[i] * ref[i];
    }
    return 10.0 * log10((d + 1e-30) / (e + 1e-30));
}

static double peak(const float *x, int n)
{
    double m = 0;
    for (int i = 0; i < n; i++)
        m = fabs(x[i]) > m ? fabs(x[i]) : m;
    return m;
}

void test_clone_long(void)
{
    static uint8_t cap[CAP_SIZE];
    static float a[NL], b[NL], c[N];

    /* which captures it takes */
    make_capture(cap, 0x49535456u /* "VTSI" */, 512, tap_room);
    CHECK(blocks_clone_engine(cap, 0x2000) == &clone_fast_block, "the original's own capture runs on Clone Fast");
    put32(cap, 0, 0x49535448u /* "HTSI" */);
    CHECK(blocks_clone_engine(cap, 0x2000) == &clone_fast_block, "HTSI too");
    put32(cap, 0, 0x4953545au);
    CHECK(!blocks_clone_engine(cap, 0x2000), "not a capture: no engine");
    put32(cap, 0, CLONE_LONG_MAGIC);
    CHECK(blocks_clone_engine(cap, 0x2000) == &clone_fast_block, "a WVCL capture runs on Clone Fast");
    CHECK(clone_fast_block.flags & WVFX_ENGINE, "Clone Fast: an engine block, not listed");
    CHECK(!block_is_nam(blocks_clone_engine(cap, 0x2000)) && !block_is_nam(0),
          "a Clone capture, and an empty slot, are listed under Captures, not under NAM");
    CHECK(clone_long_block.flags & WVFX_ENGINE, "an engine block, not listed");
    CHECK(!blocks_clone_engine(cap, 0x80), "not in a slot too small for its header");
    cap[0x12] = 1;
    CHECK(!clone_long_is(cap, 0x2000), "+0x12 not 0: the original's rule");
    cap[0x12] = 0;
    put32(cap, 0x84, 0);
    CHECK(!clone_long_is(cap, 0x2000), "no IR 2: not a capture");

    /* IRs in the original's room: the same samples as the original's Clone */
    make_capture(cap, CLONE_LONG_MAGIC, 512, tap_room);
    render(&clone_block, cap, 0x2000, a, N);
    render(&clone_long_block, cap, 0x2000, b, N);
    CHECK(peak(a, N) > 0.05, "the original's Clone plays it (peak %g)", peak(a, N));
    CHECK(!memcmp(a, b, sizeof a), "IR 2 of 512: bit for bit as the original's Clone");

    /* IR 2 longer than 1024: the long Clone keeps it, the original cuts it */
    make_capture(cap, CLONE_LONG_MAGIC, 1886, tap_room);
    render(&clone_block, cap, 0x2000, a, N);
    render(&clone_long_block, cap, 0x2000, b, N);
    double d = 0, e = 0;
    for (int i = 0; i < N; i++) {
        d += (double)(a[i] - b[i]) * (a[i] - b[i]);
        e += (double)b[i] * b[i];
    }
    CHECK(d > 1e-6 * e, "IR 2 of 1886: the taps past 1024 play (%g of the energy)", d / e);

    /* a delta at tap 1500 of IR 2 = the delta at 0, 1500 samples later; the original's Clone drops it */
    delta_at = 0;
    make_capture(cap, CLONE_LONG_MAGIC, 1886, tap_delta);
    render(&clone_long_block, cap, 0x2000, a, N);
    delta_at = 1500;
    make_capture(cap, CLONE_LONG_MAGIC, 1886, tap_delta);
    render(&clone_long_block, cap, 0x2000, b, N);
    render(&clone_block, cap, 0x2000, c, N);
    double err = 0;
    for (int i = 1500; i < N; i++)
        err = fmax(err, fabs((double)b[i] - a[i - 1500]));
    CHECK(peak(a, N) > 0.05 && err < 1e-3 * peak(a, N),
          "tap 1500: the output 1500 samples later (error %g, peak %g: the float FFTs)", err, peak(a, N));
    CHECK(peak(b, 1500) < 1e-6, "nothing before the tap (%g)", peak(b, 1500));
    CHECK(peak(c, N) < 1e-6, "the original's Clone cuts IR 2 at 1024 (%g)", peak(c, N));

    /* tap 1919 is the last the long Clone has room for, 1920 is past it */
    make_capture(cap, CLONE_LONG_MAGIC, 0, tap_delta);     /* IR 2 written by hand: past what a slot holds */
    put32(cap, 0x84, 1921);
    put32(cap, 0x80, 128);
    for (int i = 0; i < 1921; i++)
        putf(cap, 0x88 + 4 * (128 + i), i == 1919 ? 1.0f : 0.0f);
    render(&clone_long_block, cap, CAP_SIZE, b, N);
    CHECK(peak(b, N) > 0.05, "tap 1919 plays (%g)", peak(b, N));
    putf(cap, 0x88 + 4 * (128 + 1919), 0.0f);
    putf(cap, 0x88 + 4 * (128 + 1920), 1.0f);
    render(&clone_long_block, cap, CAP_SIZE, b, N);
    CHECK(peak(b, N) < 1e-6, "tap 1920 is past its room (%g)", peak(b, N));
    render(&clone_fast_block, cap, CAP_SIZE, c, N);
    CHECK(peak(c, N) < 1e-6, "Clone Fast: tap 1920 is past its room too (%g)", peak(c, N));

    /* Clone Fast against the reference: the long captures, the original's (IR 2 cut at 1024), a delta far in IR 2.
       About -84 dB: each is that far from the model in double precision (float rounding, the saturation's slope
       raising it), so they are that far from each other; -78 dB leaves room for other captures. */
    static const struct { uint32_t magic, len2; } fast_cases[] = {
        {CLONE_LONG_MAGIC, 512}, {CLONE_LONG_MAGIC, 1886}, {0x49535456u, 512}, {0x49535456u, 1886},
    };
    for (unsigned k = 0; k < sizeof fast_cases / sizeof fast_cases[0]; k++) {
        make_capture(cap, fast_cases[k].magic, fast_cases[k].len2, tap_room);
        const struct wvfx_desc *ref = fast_cases[k].magic == CLONE_LONG_MAGIC ? &clone_long_block : &clone_block;
        render(ref, cap, 0x2000, a, N);
        render(&clone_fast_block, cap, 0x2000, b, N);
        double db = err_db(a, b, N);
        CHECK(peak(a, N) > 0.05 && db < -78.0, "Clone Fast case %u: %.1f dB from the reference", k, db);
    }
    delta_at = 1500;
    make_capture(cap, CLONE_LONG_MAGIC, 1886, tap_delta);
    render(&clone_long_block, cap, 0x2000, a, N);
    render(&clone_fast_block, cap, 0x2000, b, N);
    CHECK(err_db(a, b, N) < -78.0, "Clone Fast, tap 1500: %.1f dB from the reference", err_db(a, b, N));

    /* the spectra in the module code pool (a chain's block, with room) or in the state: the same bits */
    make_capture(cap, CLONE_LONG_MAGIC, 1886, tap_room);
    pools_init();
    pools_reset();
    uint32_t before = pool_used(POOL_CODE);
    render_in(&clone_fast_block, cap, 0x2000, a, N, 64);
    CHECK(pool_used(POOL_CODE) == before + 2u * (2u + 30u) * 128u * 4u,
          "in a chain: IR and delay line spectra in the code pool (%u bytes)", (unsigned)(pool_used(POOL_CODE) - before));
    before = pool_used(POOL_CODE);
    render_in(&clone_fast_block, cap, 0x2000, b, N, 0);
    CHECK(pool_used(POOL_CODE) == before, "no block size (the capture screen's A/B): nothing from the pool");
    CHECK(!memcmp(a, b, N * sizeof(float)), "the same output either way");
    pools_reset();

    /* the captures' real IIRs (slot 17's: IIR 1 with poles near -1, IIR 2 a 28 Hz high pass), the tone knobs away
       from 50: Clone Fast's state variable filters and tone bands against the reference */
    static const double iir_real[2][5] = {
        {0.9726358066665539, 1.9452716133331078, 0.9726358066665539, 1.936562277294893, 0.9539809493713225},
        {0.9959782830249138, -1.9919565660498275, 0.9959782830249138, -1.991940391776998, 0.991972740322657},
    };
    make_capture(cap, CLONE_LONG_MAGIC, 1886, tap_room);
    memcpy(cap + 0x18, iir_real, sizeof iir_real);
    static const float tone_cases[2][3] = {{50, 50, 50}, {80, 20, 70}};
    for (int k = 0; k < 2; k++) {
        render_knobs(&clone_long_block, cap, a, NL, tone_cases[k], 0);
        render_knobs(&clone_fast_block, cap, b, NL, tone_cases[k], 0);
        double db = err_db(a + NL / 2, b + NL / 2, NL / 2);
        CHECK(peak(a, NL) > 0.05 && db < -70.0, "Clone Fast, real IIRs, tone %g/%g/%g: %.1f dB from the reference",
              tone_cases[k][0], tone_cases[k][1], tone_cases[k][2], db);
    }

    /* off, faded out: the signal passes and the model rests; on again it starts from rest and meets the reference */
    render_knobs(&clone_long_block, cap, a, NL, tone_cases[1], 1);
    render_knobs(&clone_fast_block, cap, b, NL, tone_cases[1], 1);
    double off_err = 0;
    for (int i = NL / 4 + 256; i < NL / 2; i++)
        off_err = fmax(off_err, fabs((double)b[i] - render_input(i, NL)));
    CHECK(off_err == 0.0, "Clone Fast bypassed: the input as it came (%g)", off_err);
    double back = err_db(a + NL - NL / 4, b + NL - NL / 4, NL / 4);
    CHECK(back < -70.0, "Clone Fast on again: %.1f dB from the reference after 0.25 s", back);

    /* an IIR that is not a stable biquad (a2 = 1.2): Clone Fast plays it silent (the reference would run away) */
    double bad[5] = {1.0, 0.0, 0.0, 0.0, 1.2};
    memcpy(cap + 0x18 + 40, bad, sizeof bad);
    render(&clone_fast_block, cap, 0x2000, b, N);
    CHECK(peak(b, N) < 1e-6, "Clone Fast, an unstable IIR: silent (%g)", peak(b, N));

    /* st_fma on a PC rounds once, as VFMA: a x b + c exactly 2^-70 under half way between two floats, where the
       double's sum lands on the half way point and a second rounding (to even) would go up */
    float fa = 1.0f + 0x1p-23f, fb = 0x1p-24f * (1.0f - 0x1p-23f), fc = 1.0f + 0x1p-23f;
    CHECK(st_fma(fa, fb, fc) == 1.0f + 0x1p-23f, "st_fma: half way less 2^-70 rounds down (%a)", st_fma(fa, fb, fc));
    CHECK(st_fma(-fa, fb, -fc) == -(1.0f + 0x1p-23f), "st_fma: negative too (%a)", st_fma(-fa, fb, -fc));
    CHECK(st_fma(fa, -fb, 1.0f + 0x3p-23f) == 1.0f + 0x3p-23f, "st_fma: half way plus 2^-70 rounds up, to odd (%a)",
          st_fma(fa, -fb, 1.0f + 0x3p-23f));
    CHECK(st_fma(1.5f, 2.0f, 0.25f) == 3.25f, "st_fma: an exact sum");
}
