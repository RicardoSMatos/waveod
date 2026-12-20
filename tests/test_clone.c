/* The long IR 2 Clone (blocks/clone/clone.c clone_long_block, blocks/clone/clone_long.h): which captures it takes,
   the same output as the original's Clone where both have room, and IR 2 past the original's 1024 taps. */
#include "test.h"
#include "blocks/clone/clone_long.h"
#include "engine/blocks.h"
#include "sdk/wvfx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern const struct wvfx_desc clone_block, clone_long_block;

#define CAP_SIZE 0x2288
#define N (64 * 160)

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
static void render(const struct wvfx_desc *d, const uint8_t *cap, uint32_t size, float *out, int n)
{
    void *state = calloc(1, d->state_size);
    float knobs[WVFX_KNOBS] = {50, 50, 50, 50, 50};
    struct wvfx_env env = {WVFX_ABI, 44100.0f, 64, 0, 0, cap, size};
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
    free(state);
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
    static float a[N], b[N], c[N];

    /* which captures it takes */
    make_capture(cap, 0x49535456u /* "VTSI" */, 512, tap_room);
    CHECK(!blocks_clone_engine(cap, 0x2000), "the original's own capture stays on its module");
    put32(cap, 0, CLONE_LONG_MAGIC);
    CHECK(blocks_clone_engine(cap, 0x2000) == &clone_long_block, "a WVCL capture runs on the long Clone");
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
}
