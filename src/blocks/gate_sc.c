/*
 * Gate SC (DYN menu, waveod's): a noise gate whose key is the clean guitar at the chain's input (or, if asked,
 * the signal at the block), so it can sit after a high-gain amp and still open and close on what is played,
 * not on the amp's hiss.
 *
 *   key       Input (the guitar before the chain, io->aux) / Chain (the signal arriving at the block)
 *   threshold the key's level that opens it; it closes 6 dB lower, after `hold`
 *   range     how far it turns the signal down when closed (90 dB = silence)
 *   attack    the time to open, release the time to close (one-pole, per sample)
 *
 * Detector: the key's peak (both channels), decaying with a 10 ms time constant. Bypassed, the gain glides back
 * to unity with the attack time, so switching it never clicks.
 *
 * Its editor draws what it does (blocks/gate_sc_status.h): every GSC_POINT_FRAMES the block writes a point, the
 * highest level its detector had, whether it was open and the lowest gain, in a ring the main loop copies from
 * (status). That costs the audio a comparison a sample and a few sums a block; the sound is what it was
 * (tests/test_gate_sc.c holds it to the sums without the points, sample for sample).
 */
#include "blocks/gate_sc_status.h"
#include "sdk/wvfx.h"

/* The set-up and the status are the main loop's. In the application they go to the SDRAM (the ITCM is the audio's,
   and short); built as a module (tools/wvfx.py, which says so), all of it is the module's code. */
#ifdef WVFX_MODULE
#define SDRAM_FUNC
#else
#include "platform/sdram.h"
#endif

enum { K_THRESHOLD = GSC_THRESHOLD, K_RANGE = GSC_RANGE, K_ATTACK = GSC_ATTACK, K_HOLD = GSC_HOLD,
       K_RELEASE = GSC_RELEASE, K_KEY = GSC_KEY };

#define RING 64                     /* points kept (a power of two): the status copies the last GSC_POINTS */

_Static_assert(RING >= 2 * GSC_POINTS && !(RING & (RING - 1)), "the ring: a power of two, with room behind the copy");

static const struct wvfx_param params[] = {
    { "Threshold", -90.0f, 0.0f, 1.0f, -55.0f, K_THRESHOLD, 0, 0, 0, 0, "%.0f dB" },
    { "Range", 0.0f, 90.0f, 1.0f, 90.0f, K_RANGE, 0, 0, 0, 0, "%.0f dB" },
    { "Attack", 0.1f, 50.0f, 0.1f, 1.0f, K_ATTACK, 0, 0, 0, 0, "%.1f ms" },
    { "Hold", 0.0f, 500.0f, 5.0f, 50.0f, K_HOLD, 0, 0, 0, 0, "%.0f ms" },
    { "Release", 5.0f, 2000.0f, 5.0f, 100.0f, K_RELEASE, 0, 0, 0, 0, "%.0f ms" },
    { "Key", 0.0f, 1.0f, 1.0f, 0.0f, K_KEY, 0, 0, 0, "Input\0Chain\0", 0 },
};

_Static_assert(sizeof params / sizeof params[0] == GSC_PARAMS, "blocks/gate_sc_status.h: the parameters");

struct state {
    float rate;
    float env;                      /* the key's peak, decaying */
    float gain;                     /* applied now, 0..1 */
    uint32_t hold_left;             /* samples to stay open below the threshold */
    uint8_t open;
    /* the status: the point being made, and those made (as the audio has them: the main loop turns them to dB) */
    uint8_t was_open;
    uint16_t frames;
    float top, low;                 /* the detector's highest, the lowest gain */
    uint32_t count;
    float tops[RING], lows[RING];
    uint8_t opens[RING];
};

SDRAM_FUNC static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    (void)buffer;
    (void)knobs;
    struct state *s = state;
    s->rate = env->rate;
    s->env = 0.0f;
    s->gain = 1.0f;                 /* starts open: no dip when the preset loads */
    s->hold_left = 0;
    s->open = 1;
    s->was_open = 1;
    s->frames = 0;
    s->top = 0.0f;
    s->low = 1.0f;
    s->count = 0;
    for (int i = 0; i < RING; i++) {
        s->tops[i] = 0.0f;          /* no point yet: silence, nothing turned down */
        s->lows[i] = 1.0f;
        s->opens[i] = 0;
    }
    return 0;
}

static void process(void *state, const struct wvfx_io *io)
{
    struct state *s = state;
    const float *k = io->knobs;
    float open_at = wvfx_db(wvfx_clamp(k[K_THRESHOLD], -90.0f, 0.0f));
    float close_at = open_at * wvfx_db(-GSC_HYSTERESIS_DB);
    float floor = wvfx_db(-wvfx_clamp(k[K_RANGE], 0.0f, 90.0f));
    if (k[K_RANGE] >= GSC_RANGE_ALL)
        floor = 0.0f;
    float att = wvfx_coef(wvfx_clamp(k[K_ATTACK], 0.1f, 50.0f), s->rate);
    float rel = wvfx_coef(wvfx_clamp(k[K_RELEASE], 5.0f, 2000.0f), s->rate);
    float det = wvfx_coef(GSC_DETECT_MS, s->rate);
    uint32_t hold = (uint32_t)(wvfx_clamp(k[K_HOLD], 0.0f, 500.0f) * 0.001f * s->rate);
    const float *key = k[K_KEY] >= 0.5f || !io->aux ? io->io : io->aux;
    float *x = io->io;
    float env = s->env, g = s->gain, top = s->top;
    for (int f = 0; f < io->frames; f++) {
        float a = key[2 * f] < 0 ? -key[2 * f] : key[2 * f], b = key[2 * f + 1] < 0 ? -key[2 * f + 1] : key[2 * f + 1];
        float peak = a > b ? a : b;
        env = peak > env ? peak : env * det;
        top = env > top ? env : top;
        if (env >= open_at) {
            s->open = 1;
            s->hold_left = hold;
        } else if (s->open && env < close_at) {
            if (s->hold_left)
                s->hold_left--;
            else
                s->open = 0;
        }
        float target = !io->enabled || s->open ? 1.0f : floor;
        g = target > g ? target + (g - target) * att : target + (g - target) * rel;
        x[2 * f] *= g;
        x[2 * f + 1] *= g;
    }
    s->env = env;
    s->gain = g;
    /* the status's point: the gain and the gate as the block leaves them, the lowest and any of its blocks */
    if (g < s->low)
        s->low = g;
    s->was_open |= s->open;
    s->frames = (uint16_t)(s->frames + io->frames);
    if (s->frames >= GSC_POINT_FRAMES) {            /* a point: written whole before it is counted */
        const uint32_t c = s->count, at = c & (RING - 1);
        s->tops[at] = top;
        s->lows[at] = s->low;
        s->opens[at] = s->was_open;
        s->count = c + 1;
        s->frames = 0;
        s->low = g;
        s->was_open = s->open;
        top = 0.0f;
    }
    s->top = top;
}

/* a point's numbers as the status gives them: a level 0..1 in whole dB under full scale, a gain in half dBs down
   (a function of its own, so that the status is not the logarithm written out for each of its points) */
SDRAM_FUNC static uint8_t under(float x, float step, int most)
{
    const float v = -wvfx_to_db(x) / step + 0.5f;
    return (uint8_t)(v <= 0.0f ? 0 : v >= (float)most ? most : (int)v);
}

/* The last GSC_POINTS points, the newest last (blocks/gate_sc_status.h). Main loop: the audio may make a point
   while this copies, which the ring's room hides unless more than RING - GSC_POINTS are made; copied again then. */
SDRAM_FUNC static int status(const void *state, void *out, int size)
{
    const struct state *s = state;
    const volatile uint32_t *count = &s->count;
    struct gate_sc_status st;
    st.version = GATE_SC_STATUS;
    st.points = GSC_POINTS;
    st.frames = GSC_POINT_FRAMES;
    for (int tries = 0; tries < 3; tries++) {
        const uint32_t c = *count;
        st.count = c;
        for (uint32_t i = 0; i < GSC_POINTS; i++) {
            const uint32_t at = (c - GSC_POINTS + i) & (RING - 1);
            st.level[i] = (uint8_t)(under(s->tops[at], 1.0f, GSC_LEVEL) | (s->opens[at] ? GSC_OPEN : 0));
            st.reduce[i] = under(s->lows[at], GSC_REDUCE_STEP, 255);
        }
        if (*count - c < RING - GSC_POINTS)
            break;
    }
    if (size > (int)sizeof st)
        size = (int)sizeof st;
    for (int i = 0; i < size; i++)
        ((uint8_t *)out)[i] = ((const uint8_t *)&st)[i];
    return size;
}

const struct wvfx_desc gate_sc_block = {
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_DYN, 1),
    .menu = WVFX_DYN,
    .nparams = sizeof params / sizeof params[0],
    .flags = WVFX_STATUS,
    .name = "Gate SC",
    .category = "Sidechain",
    .params = params,
    .state_size = sizeof(struct state),
    .buffer_size = 0,
    .init = init,
    .process = process,
    .poll = 0,
    .status = status,
};
