/*
 * Pattern Tremolo (MOD › Tremolo, waveod's): a step sequencer on the volume. A pattern of 1 to 16 steps, each with
 * its own level, played in a loop: a rhythm drawn instead of an LFO's wave (blocks/pattern_tremolo.h has the sums,
 * the editor ui/editors/pattern_tremolo_editor.c draws them).
 *
 *   Rate       steps a second, 0.5..40; with Sync on a step is a division of the beat (1/1 .. 1/16)
 *   Swing      the off-beat steps start late: 0 = straight, 67 % = triplets, 100 % = half a step
 *   Depth      how far a step's level turns the sound down: at 100 % a step at 0 is silence
 *   Smooth     how a step's gain is reached from the one before: 0 = a cut (1.5 ms, so that it does not click),
 *              100 % = a fade as long as the step
 *   Output     the block's level
 *   Steps      how many of the sixteen are played
 *   Ping Pong  the steps turn down one side at a time: the 1st, 3rd... the left, the 2nd, 4th... the right; the
 *              other side passes
 *   Retrigger  a pick sends the pattern back to its first step: Accent = one harder than the playing before it, or
 *              the first after a pause; All = each pick
 *   Step 1-16  the levels
 *
 * The gains are computed for every frame: a step starts on its frame, whatever the block's size. A knob that
 * changes the gain of the step that plays, and a retrigger, get the 1.5 ms fade.
 *
 * Retrigger listens to the input (the louder side): a peak follower that falls in 30 ms against the same thing
 * smoothed over 25 ms. A pick is a peak RETRIG_RATIO over what was there, above RETRIG_FLOOR; it lasts
 * RETRIG_HOLD_MS, and the next one counts after that, once the two have met again: the strings of a strum come one
 * after the other, each a pick of its own, and a strum is to be one (so two picks less than 200 ms apart are one
 * too). On a public set of labelled DI takes that finds 98-99 % of the notes of single lines with under one false
 * pick a minute, and about a third of the note starts of dense playing over ringing strings.
 *
 * All restarts on each of those picks, at once: the pattern follows the picking, and with long steps it never
 * leaves its start. Accent asks for a hard one. The block keeps the level of the playing (`ref`): a pick's peak
 * over its 200 ms, taken at once from a harder pick and half the way from a softer one (not from one RETRIG_GHOST
 * under it: a noise), and falling away over RETRIG_MEMORY_MS. A pick restarts the pattern when its peak passes
 * RETRIG_ACCENT times what that was as it began, at the frame it does (a strum, at the string that takes it
 * there). And a pause forgets it: once the input has stayed RETRIG_QUIET under that level for RETRIG_PAUSE_MS,
 * the next pick restarts the pattern at once, whatever its strength. Even picking leaves the pattern running; a
 * harder pick restarts it, and so does the first one after the sound has died away for a second. (The fall is
 * 1 - 1/frames a frame: wvfx_exp2 is too coarse for seconds.)
 *
 * Bypassed, the output is the input bit for bit (the change takes one block) and the pattern waits at its first
 * step. On, with nothing to turn down (Depth 0, or every step at 100 %) and Output at 0 dB, it is bit for bit too.
 * No latency.
 *
 * More than 15 parameters: ABI 2 (sdk/wvfx.h), a waveod of editor protocol 31 or later.
 */
#include "sdk/wvfx.h"
#include "blocks/pattern_tremolo.h"

#define RETRIG_RATIO   2.0f                     /* the peak over the smoothed one: 6 dB */
#define RETRIG_FLOOR   0.01f                    /* -40 dBFS: under it nothing is a pick */
#define RETRIG_REARM   1.25f                    /* armed again once the peak is this near the smoothed one */
#define RETRIG_FAST_MS 30.0f
#define RETRIG_SLOW_MS 25.0f
#ifndef RETRIG_HOLD_MS
#define RETRIG_HOLD_MS 200.0f                  /* after a restart, the time no other one comes: a strum is one */
#endif
#ifndef RETRIG_ACCENT
#define RETRIG_ACCENT  1.8f                     /* Accent: the peak over what the playing left, 5 dB */
#endif
#ifndef RETRIG_MEMORY_MS
#define RETRIG_MEMORY_MS 8000.0f                /* the level of the playing falls away in this */
#endif
#ifndef RETRIG_PAUSE_MS
#define RETRIG_PAUSE_MS 1000.0f                 /* a pause: the input RETRIG_QUIET under that level for this long */
#endif
#ifndef RETRIG_QUIET
#define RETRIG_QUIET   0.125f                   /* 18 dB */
#endif
#ifndef RETRIG_SOFTER
#define RETRIG_SOFTER  0.5f                     /* a softer pick takes what the playing left this far to itself */
#endif
#define RETRIG_GHOST   0.25f                    /* one this far under it is no playing */
enum { RETRIG_OFF, RETRIG_HARD, RETRIG_ALL };

#define STEP(n, def) { "Step " #n, 0.0f, 100.0f, 1.0f, def, PTR_STEP1 + (n) - 1, 0, 0, 0, 0, "%.0f%%" }

static const struct wvfx_param params[] = {
    { "Rate", PTR_RATE_MIN, PTR_RATE_MAX, 0.01f, 8.0f, PTR_RATE, 0, 0x10 | PTR_SYNC, 0, 0, "%.2f Hz" },
    { "Sync", 0.0f, 1.0f, 1.0f, 0.0f, PTR_SYNC, 0, 0x20 | PTR_RATE, 0, "Off\0On\0", 0 },
    { "Swing", 0.0f, 100.0f, 1.0f, 0.0f, PTR_SWING, 0, 0, 0, 0, "%.0f%%" },
    { "Depth", 0.0f, 100.0f, 1.0f, 100.0f, PTR_DEPTH, 0, 0, 0, 0, "%.0f%%" },
    { "Smooth", 0.0f, 100.0f, 1.0f, 15.0f, PTR_SMOOTH, 0, 0, 0, 0, "%.0f%%" },
    { "Output", -24.0f, 12.0f, 0.5f, 0.0f, PTR_OUTPUT, 0, 0, 0, 0, "%.1f dB" },
    { "Steps", 1.0f, 16.0f, 1.0f, 8.0f, PTR_STEPS, 0, 0, 0, 0, "%.0f" },
    { "Ping Pong", 0.0f, 1.0f, 1.0f, 0.0f, PTR_PINGPONG, 0, 0, 0, "Off\0On\0", 0 },
    { "Retrigger", 0.0f, 2.0f, 1.0f, 0.0f, PTR_RETRIGGER, 0, 0, 0, "Off\0Accent\0All\0", 0 },
    STEP(1, 100.0f), STEP(2, 0.0f), STEP(3, 60.0f), STEP(4, 0.0f),
    STEP(5, 100.0f), STEP(6, 0.0f), STEP(7, 60.0f), STEP(8, 30.0f),
    STEP(9, 100.0f), STEP(10, 0.0f), STEP(11, 60.0f), STEP(12, 0.0f),
    STEP(13, 100.0f), STEP(14, 30.0f), STEP(15, 60.0f), STEP(16, 30.0f),
};

_Static_assert(sizeof params / sizeof params[0] == PTR_PARAMS, "blocks/pattern_tremolo.h: the parameters");

/* a gain on its way: from `from` to `to` by ptr_shape, u the part of the way done (1 = there) */
struct fade {
    float from, to, now, u, du;
};

struct state {
    float knobs[PTR_PARAMS];
    uint32_t beat;
    uint8_t designed;
    /* what the knobs come to */
    uint8_t steps, pingpong, retrigger;
    uint32_t inc;                               /* a frame, 2^32 a step */
    uint32_t swing;                             /* how late the off-beat steps start, 2^32 a step */
    float gain[PTR_MAX_STEPS];
    float out;
    float fade_du, cut_du;                      /* 1 / frames: the fade between two steps, the shortest one */
    float rate;
    float fast_c, slow_c;                       /* the retrigger's followers, a frame */
    float memory_c;                             /* the level of the playing, a frame */
    uint32_t quiet, pause_frames;               /* frames the input has been under it, and those of a pause */
    /* the pattern */
    uint32_t ph;                                /* inside the step of the straight grid */
    uint8_t k;                                  /* that step */
    uint8_t step;                               /* the one that plays (the one before k, while a late one waits) */
    uint8_t armed, running;
    uint32_t hold, hold_frames;                 /* frames left of a pick's time, and that time */
    float gate, top;                            /* what a pick's peak has to pass, and its peak so far */
    struct fade g[2];                           /* left, right */
    float og, ot;                               /* where the last block's level and its dry part ended */
    float fast, slow, ref;
    uint32_t restarts;
};

static void design(struct state *s, const float *k, uint32_t beat_ms, float rate)
{
    const int steps = ptr_steps(k[PTR_STEPS]);
    const float depth = ptr_clamp(k[PTR_DEPTH], 0.0f, 100.0f) * 0.01f, swing = ptr_swing(k[PTR_SWING]);
    const float frames = ptr_step_seconds(k[PTR_RATE], k[PTR_SYNC] >= 0.5f, beat_ms) * rate;   /* a step */
    const float fade = ptr_fade(k[PTR_SMOOTH], steps, swing, PTR_DECLICK / frames) * frames;
    s->steps = (uint8_t)steps;
    s->pingpong = k[PTR_PINGPONG] >= 0.5f;
    s->retrigger = (uint8_t)(k[PTR_RETRIGGER] >= 1.5f ? RETRIG_ALL : k[PTR_RETRIGGER] >= 0.5f ? RETRIG_HARD : RETRIG_OFF);
    s->inc = frames > 2.0f ? (uint32_t)(4294967296.0f / frames) : 0x7fffffffu;
    s->swing = (uint32_t)(swing * 4294967296.0f);
    for (int i = 0; i < PTR_MAX_STEPS; i++)
        s->gain[i] = ptr_gain(k[PTR_STEP1 + i], depth);
    const float db = ptr_clamp(k[PTR_OUTPUT], -24.0f, 12.0f);
    s->out = db == 0.0f ? 1.0f : wvfx_db(db);
    s->fade_du = 1.0f / (fade > 1.0f ? fade : 1.0f);
    s->cut_du = 1.0f / (PTR_DECLICK < frames ? PTR_DECLICK : frames > 1.0f ? frames : 1.0f);
    if (s->k >= steps)                          /* fewer steps than where it was: around */
        s->k = 0;
}

static int changed(struct state *s, const float *k, uint32_t beat)
{
    int c = !s->designed || (k[PTR_SYNC] >= 0.5f && beat != s->beat);
    for (int i = 0; i < PTR_PARAMS; i++)
        if (k[i] != s->knobs[i]) {
            c = 1;
            s->knobs[i] = k[i];
        }
    s->beat = beat;
    s->designed = 1;
    return c;
}

/* a side's gain for the step that plays */
static inline float target(const struct state *s, int side)
{
    return ptr_side(s->gain[s->step], s->step, side, s->pingpong);
}

/* both sides set out for the step that plays, if that is not where they are going already */
static inline void head(struct state *s, float du)
{
    for (int c = 0; c < 2; c++) {
        struct fade *f = &s->g[c];
        const float to = target(s, c);
        if (to == f->to)
            continue;
        f->from = f->now;
        f->to = to;
        f->u = 0.0f;
        f->du = du;
    }
}

static inline float fade_run(struct fade *f)
{
    if (f->u < 1.0f) {
        f->u += f->du;
        f->now = f->u < 1.0f ? f->from + (f->to - f->from) * ptr_shape(f->u) : f->to;
    }
    return f->now;
}

/* the pattern at its first step, the gains there */
static void rest(struct state *s)
{
    s->ph = 0;
    s->k = 0;
    s->step = 0;
    for (int c = 0; c < 2; c++) {
        s->g[c].from = s->g[c].to = s->g[c].now = target(s, c);
        s->g[c].u = 1.0f;
    }
    s->fast = s->slow = s->ref = 0.0f;
    s->armed = 1;
    s->hold = 0;
    s->quiet = 0;
    s->running = 0;
}

static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    struct state *s = state;
    (void)buffer;
    for (unsigned i = 0; i < sizeof *s; i++)
        ((uint8_t *)s)[i] = 0;
    const float rate = env->rate > 0.0f ? env->rate : 44100.0f;
    s->rate = rate;
    s->fast_c = wvfx_exp2(-1.44269504f / (0.001f * RETRIG_FAST_MS * rate));
    s->slow_c = 1.0f - wvfx_exp2(-1.44269504f / (0.001f * RETRIG_SLOW_MS * rate));
    s->hold_frames = (uint32_t)(0.001f * RETRIG_HOLD_MS * rate);

    s->memory_c = 1.0f - 1.0f / (0.001f * RETRIG_MEMORY_MS * rate);
    s->pause_frames = (uint32_t)(0.001f * RETRIG_PAUSE_MS * rate);
    changed(s, knobs, 500);
    design(s, knobs, 500, rate);
    rest(s);
    s->ot = 1.0f;
    return 0;
}

static void process(void *state, const struct wvfx_io *io)
{
    struct state *s = state;
    const int n = io->frames;
    if (changed(s, io->knobs, io->beat_ms)) {
        design(s, io->knobs, io->beat_ms, s->rate);
        if (s->step >= s->steps)
            s->step = s->k;
    }
    const float to = io->enabled ? s->out : 0.0f, tt = io->enabled ? 0.0f : 1.0f;
    if (!io->enabled && s->og == 0.0f && s->ot == 1.0f) {
        rest(s);                                /* waits at its start */
        return;
    }
    s->running = io->enabled;
    head(s, s->cut_du);                         /* a knob moved the step that plays */
    const float dg = wvfx_ramp_step(s->og, to, n), dt = wvfx_ramp_step(s->ot, tt, n);
    const int through = s->ot != 0.0f || tt != 0.0f;
    float og = s->og, ot = s->ot, fast = s->fast, slow = s->slow, ref = s->ref;
    const float accent = s->retrigger == RETRIG_HARD ? RETRIG_ACCENT : 0.0f;
    float *x = io->io;
    for (int i = 0; i < n; i++) {
        const float l = x[2 * i], r = x[2 * i + 1];
        /* the pick */
        const float al = l < 0.0f ? -l : l, ar = r < 0.0f ? -r : r, a = al > ar ? al : ar;
        fast *= s->fast_c;
        if (a > fast)
            fast = a;
        int restart = 0;
        if (s->hold) {                          /* a pick's 200 ms: how hard it is, its strings together */
            if (fast > s->top)
                s->top = fast;
            restart = s->armed && fast > s->gate;
            if (--s->hold == 0) {
                s->armed = 0;
                if (s->top > ref)               /* what the playing leaves: up to a harder pick at once, half */
                    ref = s->top;               /* the way down to a softer one, and a ghost of a pick is none */
                else if (s->top > RETRIG_GHOST * ref)
                    ref += RETRIG_SOFTER * (s->top - ref);
            }
        } else if (s->armed) {
            if (fast > RETRIG_FLOOR && fast > RETRIG_RATIO * slow) {
                s->hold = s->hold_frames;
                s->top = fast;
                s->gate = accent * ref;         /* what the playing left before it is what it has to pass */
                restart = fast > s->gate;
            }
        } else if (fast < RETRIG_REARM * slow) {
            s->armed = 1;
        }
        if (restart) {
            s->armed = 0;                       /* once a pick */
            restart = s->retrigger != RETRIG_OFF;
        }
        slow += s->slow_c * (fast - slow);
        ref *= s->memory_c;
        if (fast >= RETRIG_QUIET * ref)
            s->quiet = 0;
        else if (++s->quiet >= s->pause_frames)
            ref = 0.0f;                         /* a pause: the next pick starts it over */
        /* the pattern */
        int step;
        if (restart) {
            s->ph = 0;
            s->k = 0;
            step = 0;
            s->step = 0;
            s->restarts++;
            head(s, s->cut_du);
        } else {
            s->ph += s->inc;
            if (s->ph < s->inc)
                s->k = (uint8_t)(s->k + 1 >= s->steps ? 0 : s->k + 1);
            step = (s->k & 1) && s->ph < s->swing ? s->k - 1 : s->k;
            if (step != s->step) {
                s->step = (uint8_t)step;
                head(s, s->fade_du);
            }
        }
        og += dg;
        const float gl = fade_run(&s->g[0]) * og, gr = fade_run(&s->g[1]) * og;
        if (through) {
            ot += dt;
            x[2 * i] = l * gl + l * ot;
            x[2 * i + 1] = r * gr + r * ot;
        } else {
            x[2 * i] = l * gl;
            x[2 * i + 1] = r * gr;
        }
    }
    s->og = to;
    s->ot = tt;
    s->fast = fast > 1e-20f ? fast : 0.0f;
    s->slow = slow > 1e-20f ? slow : 0.0f;
    s->ref = ref > 1e-20f ? ref : 0.0f;
}

/* Where the pattern is (blocks/pattern_tremolo.h). Main loop: each number is one the audio writes whole. */
static int status(const void *state, void *out, int size)
{
    const struct state *s = state;
    struct pattern_tremolo_status st;
    st.version = PATTERN_TREMOLO_STATUS;
    st.step = s->step;
    st.steps = s->steps;
    st.running = s->running;
    st.restarts = *(const volatile uint32_t *)&s->restarts;
    if (size > (int)sizeof st)
        size = (int)sizeof st;
    for (int i = 0; i < size; i++)
        ((uint8_t *)out)[i] = ((const uint8_t *)&st)[i];
    return size;
}

const struct wvfx_desc pattern_tremolo_block = {
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_MOD, 7),
    .menu = WVFX_MOD,
    .nparams = sizeof params / sizeof params[0],
    .flags = WVFX_STATUS,
    .name = "Pattern Tremolo",
    .category = "Tremolo",
    .params = params,
    .state_size = sizeof(struct state),
    .buffer_size = 0,
    .init = init,
    .process = process,
    .poll = 0,
    .status = status,
};
