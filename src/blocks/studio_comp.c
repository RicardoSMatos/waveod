/*
 * Studio Comp (DYN menu, waveod's): a feed-forward compressor that works in decibels from end to end, stereo-linked,
 * with what a studio compressor has on its panel and a status its editor draws (blocks/studio_comp_status.h).
 *
 *   key          the signal at the block (Chain) or the clean guitar at the chain's input (Input), through a
 *                12 dB/octave low cut (Key Low Cut) so that the low strings do not drive it more than the rest
 *   detector     Peak: the larger channel's sample; RMS: its mean square over RMS_MS, read 3 dB up so that a steady
 *                tone measures the same on both
 *   gain computer  the static curve in dB: nothing under the knee, 1 - 1 / ratio of what is over the threshold, a
 *                parabola across the knee
 *   ballistics   on the reduction it asks for, not on the level: a follower that rises at once and falls with the
 *                release time, then a one-pole of the attack time over it. The release is then the same number
 *                of dB a second wherever the threshold is, and nothing in the path has a corner. Auto Release adds
 *                a second, slow follower: a short peak is let go at the release time, a long loud passage at
 *                SLOW_FALL times it, so the level does not pump
 *   gain         2^(-reduction): makeup (plus Auto Gain: half of what a full-scale level is turned down by) on the
 *                compressed signal, mixed with the dry one (parallel compression); both ramp over a block
 *
 * No look-ahead: the block adds no latency. Bypassed it fades to the dry signal over one block (and back).
 *
 * The status costs the audio two comparisons a sample and, every STC_POINT_FRAMES, two bytes written: the highest
 * detector level and the most reduction of each point, in a ring the main loop copies from (status).
 */
#include "sdk/wvfx.h"
#include "blocks/studio_comp_status.h"

#define RMS_MS    10.0f
#define SLOW_RISE 3.0f                          /* Auto Release: the slow follower's times, in release times */
#define SLOW_FALL 10.0f
#define RING      64                            /* points kept (a power of two): the status copies the last STC_POINTS */
#define SVF_K     1.41421356f                   /* the low cut's damping: Butterworth */

_Static_assert(RING >= 2 * STC_POINTS && !(RING & (RING - 1)), "the ring: a power of two, with room behind the copy");

static const struct wvfx_param params[] = {
    { "Threshold", -60.0f, 0.0f, 0.5f, -24.0f, STC_THRESHOLD, 0, 0, 0, 0, "%.1f dB" },
    { "Ratio", 1.0f, 20.0f, 0.1f, 4.0f, STC_RATIO, 0, 0, 0, 0, "%.1f:1" },
    { "Knee", 0.0f, 24.0f, 0.5f, 6.0f, STC_KNEE, 0, 0, 0, 0, "%.1f dB" },
    { "Attack", 0.1f, 100.0f, 0.1f, 10.0f, STC_ATTACK, 0, 0, 0, 0, "%.1f ms" },
    { "Release", 20.0f, 2000.0f, 5.0f, 150.0f, STC_RELEASE, 0, 0, 0, 0, "%.0f ms" },
    { "Auto Release", 0.0f, 1.0f, 1.0f, 0.0f, STC_AUTO_REL, 0, 0, 0, "Off\0On\0", 0 },
    { "Makeup", -12.0f, 24.0f, 0.5f, 0.0f, STC_MAKEUP, 0, 0, 0, 0, "%.1f dB" },
    { "Auto Gain", 0.0f, 1.0f, 1.0f, 0.0f, STC_AUTO_GAIN, 0, 0, 0, "Off\0On\0", 0 },
    { "Mix", 0.0f, 100.0f, 1.0f, 100.0f, STC_MIX, 0, 0, 0, 0, "%.0f%%" },
    { "Key Low Cut", STC_HPF_OFF, 500.0f, 5.0f, STC_HPF_OFF, STC_HPF, WVFX_FMT_OFF_AT_MIN, 0, 0, 0, 0 },
    { "Detector", 0.0f, 1.0f, 1.0f, 0.0f, STC_DETECTOR, 0, 0, 0, "Peak\0RMS\0", 0 },
    { "Key", 0.0f, 1.0f, 1.0f, 1.0f, STC_KEY, 0, 0, 0, "Input\0Chain\0", 0 },
};

_Static_assert(sizeof params / sizeof params[0] == STC_PARAMS, "blocks/studio_comp_status.h: the parameters");

struct state {
    float rate;
    float ic[2][2];                 /* the key's low cut, a state-variable filter a channel */
    float ms;                       /* RMS: the key's mean square */
    float fast, slow;               /* the reduction asked for, as it falls: with the release, and Auto Release's */
    float reduce;                   /* the reduction applied, dB >= 0 */
    float on;                       /* 0..1: dry .. processed, ramped per block (bypass) */
    float wet, dry;                 /* the compressed signal's gain and the dry one's, ramped per block */
    /* the status: the point being made, and those made */
    float top, most;                /* its highest level at the detector (dB) and its most reduction (dB) */
    uint32_t frames;
    uint32_t count;
    uint8_t level[RING], red[RING];
};

/* A one-pole's coefficient for a time constant of `ms`: e^-y, y = 1000 / (ms rate), by its series (y is 0.23 at
   most, the attack at its shortest). wvfx_coef goes through 2^x, whose error of 1e-5 is a large part of 1 - c at
   long times: a release of 500 ms came out as 200. */
static float coef(float ms, float rate)
{
    const float y = 1000.0f / (ms * rate);
    return 1.0f - y * (1.0f - 0.5f * y * (1.0f - 0.33333333f * y * (1.0f - 0.25f * y * (1.0f - 0.2f * y))));
}

/* the gains the knobs ask for: makeup (and Auto Gain) times the mix, and the rest dry */
static void gains(const float *k, float *wet, float *dry)
{
    const float thr = wvfx_clamp(k[STC_THRESHOLD], -60.0f, 0.0f), ratio = wvfx_clamp(k[STC_RATIO], 1.0f, 20.0f);
    const float knee = wvfx_clamp(k[STC_KNEE], 0.0f, 24.0f), mix = wvfx_clamp(k[STC_MIX], 0.0f, 100.0f) * 0.01f;
    const float makeup = wvfx_clamp(k[STC_MAKEUP], -12.0f, 24.0f) +
                         (k[STC_AUTO_GAIN] >= 0.5f ? stc_auto_gain(thr, ratio, knee) : 0.0f);
    *wet = wvfx_db(makeup) * mix;
    *dry = 1.0f - mix;
}

static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    (void)buffer;
    struct state *s = state;
    for (unsigned i = 0; i < sizeof *s; i++)
        ((uint8_t *)s)[i] = 0;
    for (int i = 0; i < RING; i++)
        s->level[i] = 255;          /* silence */
    s->rate = env->rate;
    s->on = 1.0f;
    s->top = -200.0f;
    gains(knobs, &s->wet, &s->dry);
    return 0;
}

static uint8_t byte(float steps)
{
    return (uint8_t)(steps <= 0.0f ? 0 : steps >= 255.0f ? 255 : (int)(steps + 0.5f));
}

static void process(void *state, const struct wvfx_io *io)
{
    struct state *s = state;
    const float *k = io->knobs;
    const float thr = wvfx_clamp(k[STC_THRESHOLD], -60.0f, 0.0f), ratio = wvfx_clamp(k[STC_RATIO], 1.0f, 20.0f);
    const float knee = wvfx_clamp(k[STC_KNEE], 0.0f, 24.0f), rel_ms = wvfx_clamp(k[STC_RELEASE], 20.0f, 2000.0f);
    const float att = coef(wvfx_clamp(k[STC_ATTACK], 0.1f, 100.0f), s->rate), rel = coef(rel_ms, s->rate);
    const float up = coef(SLOW_RISE * rel_ms, s->rate), down = coef(SLOW_FALL * rel_ms, s->rate);
    const float mean = 1.0f - coef(RMS_MS, s->rate);
    const int auto_rel = k[STC_AUTO_REL] >= 0.5f, rms = k[STC_DETECTOR] >= 0.5f;
    const float hz = wvfx_clamp(k[STC_HPF], STC_HPF_OFF, 500.0f);
    const int cut = hz > STC_HPF_OFF + 1.0f;
    /* tan(pi f / rate) of a small angle (0.036 at most): its series */
    const float w = 3.14159265f * hz / s->rate, g = w * (1.0f + w * w * (0.33333333f + 0.13333333f * w * w));
    const float a1 = 1.0f / (1.0f + g * (g + SVF_K)), a2 = g * a1, a3 = g * a2;
    const float *key = k[STC_KEY] >= 0.5f || !io->aux ? io->io : io->aux;
    float wet_to, dry_to;
    gains(k, &wet_to, &dry_to);
    const float to = io->enabled ? 1.0f : 0.0f, d_on = wvfx_ramp_step(s->on, to, io->frames);
    const float d_wet = wvfx_ramp_step(s->wet, wet_to, io->frames), d_dry = wvfx_ramp_step(s->dry, dry_to, io->frames);
    float on = s->on, wet = s->wet, dry = s->dry;
    float ms = s->ms, fast = s->fast, slow = s->slow, r = s->reduce, top = s->top, most = s->most, *x = io->io;
    float l1 = s->ic[0][0], l2 = s->ic[0][1], r1 = s->ic[1][0], r2 = s->ic[1][1];
    if (!cut)
        l1 = l2 = r1 = r2 = 0.0f;
    if (!auto_rel)
        slow = 0.0f;
    for (int f = 0; f < io->frames; f++) {
        float a = key[2 * f], b = key[2 * f + 1];
        if (cut) {
            float v3 = a - l2, v1 = a1 * l1 + a2 * v3, v2 = l2 + a2 * l1 + a3 * v3;
            l1 = 2.0f * v1 - l1;
            l2 = 2.0f * v2 - l2;
            a -= SVF_K * v1 + v2;
            v3 = b - r2, v1 = a1 * r1 + a2 * v3, v2 = r2 + a2 * r1 + a3 * v3;
            r1 = 2.0f * v1 - r1;
            r2 = 2.0f * v2 - r2;
            b -= SVF_K * v1 + v2;
        }
        a = a < 0.0f ? -a : a;
        b = b < 0.0f ? -b : b;
        const float peak = a > b ? a : b;
        float db;
        if (rms) {
            ms += (peak * peak - ms) * mean;
            db = 3.01029996f * wvfx_log2(ms) + 3.01029996f;     /* 10 log10, and a sine's peak over its RMS */
        } else {
            db = wvfx_to_db(peak);
        }
        const float want = stc_reduction(db, thr, ratio, knee);
        fast = want > fast ? want : want + (fast - want) * rel;
        float aim = fast;
        if (auto_rel) {
            slow = want + (slow - want) * (want > slow ? up : down);
            if (slow > aim)
                aim = slow;
        }
        r = aim + (r - aim) * att;
        on += d_on;
        wet += d_wet;
        dry += d_dry;
        const float gain = on * (wvfx_exp2(r * -0.16609640474f) * wet + dry) + (1.0f - on);
        x[2 * f] *= gain;
        x[2 * f + 1] *= gain;
        if (db > top)
            top = db;
        if (r > most)
            most = r;
    }
    /* (what falls towards nothing ends there: no numbers too small to be worth their time) */
    s->ms = ms < 1e-20f ? 0.0f : ms;
    s->fast = fast < 1e-6f ? 0.0f : fast;
    s->slow = slow < 1e-6f ? 0.0f : slow;
    s->reduce = r < 1e-6f ? 0.0f : r;
    s->ic[0][0] = l1, s->ic[0][1] = l2, s->ic[1][0] = r1, s->ic[1][1] = r2;
    s->on = to;
    s->wet = wet_to;
    s->dry = dry_to;

    s->frames += io->frames;
    if (s->frames >= STC_POINT_FRAMES) {        /* a point: written whole before it is counted */
        const uint32_t c = s->count;
        s->level[c & (RING - 1)] = byte(-top * (1.0f / STC_LEVEL_STEP));
        s->red[c & (RING - 1)] = byte(most * to * (1.0f / STC_REDUCE_STEP));   /* bypassed: it reduces nothing */
        s->count = c + 1;
        s->frames = 0;
        top = -200.0f;
        most = 0.0f;
    }
    s->top = top;
    s->most = most;
}

/* The last STC_POINTS points, the newest last (blocks/studio_comp_status.h). Main loop: the audio may make a point
   while this copies, which the ring's room hides unless more than RING - STC_POINTS are made; copied again then. */
static int status(const void *state, void *out, int size)
{
    const struct state *s = state;
    const volatile uint32_t *count = &s->count;
    struct studio_comp_status st;
    st.version = STUDIO_COMP_STATUS;
    st.points = STC_POINTS;
    st.frames = STC_POINT_FRAMES;
    for (int tries = 0; tries < 3; tries++) {
        const uint32_t c = *count;
        st.count = c;
        for (uint32_t i = 0; i < STC_POINTS; i++) {
            st.level[i] = s->level[(c - STC_POINTS + i) & (RING - 1)];
            st.reduce[i] = s->red[(c - STC_POINTS + i) & (RING - 1)];
        }
        if (*count - c < RING - STC_POINTS)
            break;
    }
    if (size > (int)sizeof st)
        size = (int)sizeof st;
    for (int i = 0; i < size; i++)
        ((uint8_t *)out)[i] = ((const uint8_t *)&st)[i];
    return size;
}

const struct wvfx_desc studio_comp_block = {
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_DYN, 4),
    .menu = WVFX_DYN,
    .nparams = sizeof params / sizeof params[0],
    .flags = WVFX_STATUS,
    .name = "Studio Comp",
    .category = "Comp",
    .params = params,
    .state_size = sizeof(struct state),
    .buffer_size = 0,
    .init = init,
    .process = process,
    .poll = 0,
    .status = status,
};
