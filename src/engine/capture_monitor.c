/*
 * The capture screen's A/B (engine/capture_monitor.h). The clone's engine (blocks/clone: clone_long_block for a
 * "WVCL" capture, clone_block for one of the original's) runs on its own state here, not in the module pools, so the
 * preset's chain keeps all of its own. Its code, its state and the interrupt's few lines are in SDRAM: while this
 * plays the chain does not run, so the time is there.
 */
#include "engine/capture_monitor.h"
#include "blocks/clone/clone_long.h"
#include "platform/audio.h"
#include "platform/time.h"
#include "sdk/wvfx.h"
#include <string.h>
#include "platform/sdram.h"
#include "platform/sdram_code.h"           /* main-loop code and a side the chain is not running beside: SDRAM */

extern const struct wvfx_desc clone_block, clone_long_block;     /* blocks/clone/clone.c */

#define SLOT_BYTES  0x2000u
#define STATE_BYTES (80u * 1024u)           /* clone_long_block's state, 70 KB; clone_block's 66 KB */
#define CHAIN_WORD  980586112.0f            /* a chain sample of 1.0 in a converter word (audio_engine.c) */

static struct {
    volatile uint8_t target;                /* enum capmon_mode: what the main loop wants */
    volatile uint8_t hold;                  /* the clone being set up: the interrupt keeps off its state */
    volatile uint8_t loaded;
    uint8_t cur;                            /* the interrupt's: the side playing (fading) */
    uint8_t sent;                           /* the interrupt's: mon.send holds this block's FX send */
    float g;                                /* its gain, 0..1 */
    volatile uint32_t blocks;               /* the interrupt's blocks, counted */
    const struct wvfx_desc *engine;
    float knobs[WVFX_KNOBS];
    float send[AUDIO_FRAMES];
} mon;

static uint8_t data[SLOT_BYTES] SDRAM_BSS __attribute__((aligned(8)));
static uint8_t state[STATE_BYTES] SDRAM_BSS __attribute__((aligned(8)));

static inline void barrier(void) { __asm__ volatile("" ::: "memory"); }

/* ---------------------------------------------------------------- main loop */

void capmon_set(int mode)
{
    mon.target = (uint8_t)(mode == CAPMON_DEVICE || mode == CAPMON_CLONE ? mode : CAPMON_OFF);
}

int capmon_get(void) { return mon.target; }
int capmon_loaded(void) { return mon.loaded; }

/* the interrupt past the block it may be in (it runs every 1.45 ms; a stopped one is not waited for long) */
static void settle(void)
{
    if (!capmon_active())                   /* then the interrupt does not come here */
        return;
    uint32_t b = mon.blocks, t0 = time_ms();
    while (mon.blocks - b < 2u && time_ms() - t0 < 20u)
        time_delay_ms(1);
}

void capmon_unload(void)
{
    mon.hold = 1;
    barrier();
    settle();
    mon.loaded = 0;
    mon.engine = 0;
    barrier();
    mon.hold = 0;
}

int capmon_load(const uint8_t *src, uint32_t size)
{
    capmon_unload();
    if (!src || size < 0x88)
        return -1;
    if (size > SLOT_BYTES)
        size = SLOT_BYTES;
    const uint8_t *d = src;
    int original = (d[0] == 'H' || d[0] == 'V') && d[1] == 'T' && d[2] == 'S' && d[3] == 'I';
    const struct wvfx_desc *e = clone_long_is(src, size) ? &clone_long_block : original ? &clone_block : 0;
    if (!e || e->state_size > STATE_BYTES)
        return -1;
    mon.hold = 1;
    barrier();
    memset(data, 0, sizeof data);
    memcpy(data, src, size);
    struct wvfx_env env;
    memset(&env, 0, sizeof env);
    env.data = data;
    env.data_size = size;
    for (int k = 0; k < WVFX_KNOBS; k++)
        mon.knobs[k] = 50.0f;
    if (e->init(state, 0, &env, mon.knobs)) {
        mon.hold = 0;
        return -1;
    }
    mon.engine = e;
    barrier();
    mon.loaded = 1;
    barrier();
    mon.hold = 0;
    return 0;
}

/* ---------------------------------------------------------------- audio interrupt */

int capmon_active(void)
{
    return mon.cur != CAPMON_OFF || mon.target != CAPMON_OFF;
}

void capmon_block(const int32_t *in, const float *dry, float *io, int frames)
{
    mon.blocks++;
    int want = mon.target;
    float g0 = mon.g, g1;
    if (mon.cur != want)
        g1 = 0.0f;                          /* out first, then the other side in */
    else
        g1 = want == CAPMON_OFF ? 0.0f : g0 + 1.0f / CAPMON_FADE > 1.0f ? 1.0f : g0 + 1.0f / CAPMON_FADE;
    float dg = (g1 - g0) / (float)frames, g = g0;
    mon.sent = mon.cur == CAPMON_DEVICE;    /* capmon_io sends this block only: never an old one at a switch */
    if (mon.cur == CAPMON_DEVICE) {
        for (int f = 0; f < frames; f++) {
            g += dg;
            const int32_t *p = in + f * AUDIO_IN_WORDS;     /* FX return: ADC1 R - L (words 4, 1), as recorded */
            float r = (float)(p[4] / 2 - p[1] / 2) * (1.0f / CHAIN_WORD);
            io[2 * f] = io[2 * f + 1] = r * g;
            mon.send[f] = dry[f] * g;
        }
    } else if (mon.cur == CAPMON_CLONE && mon.loaded && !mon.hold) {
        for (int f = 0; f < frames; f++)
            io[2 * f] = io[2 * f + 1] = dry[f];
        struct wvfx_io w;
        memset(&w, 0, sizeof w);
        w.io = io;
        w.knobs = mon.knobs;
        w.frames = (uint16_t)frames;
        w.enabled = 1;
        mon.engine->process(state, &w);
        for (int f = 0; f < frames; f++) {
            g += dg;
            io[2 * f] *= g;
            io[2 * f + 1] *= g;
        }
    } else if (mon.cur != CAPMON_OFF) {     /* off: the caller's block stays (the chain's last, fading out) */
        memset(io, 0, sizeof(float) * 2u * (unsigned)frames);
    }
    mon.g = g1;
    if (mon.cur != want && g1 == 0.0f)
        mon.cur = (uint8_t)want;
}

static inline int32_t word(float v)
{
    float s = v * CHAIN_WORD;
    if (s >= 2147483520.0f)
        s = 2147483520.0f;
    if (s <= -2147483520.0f)
        s = -2147483520.0f;
    return (int32_t)s & ~0xff;              /* 24-bit data, left justified */
}

void capmon_io(int32_t *out, int frames)
{
    if (!mon.sent)
        return;
    mon.sent = 0;
    for (int f = 0; f < frames; f++)
        out[f * AUDIO_OUT_WORDS + 1] = word(mon.send[f]);
}
