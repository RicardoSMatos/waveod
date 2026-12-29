/*
 * Pattern Tremolo (MOD › Tremolo, waveod's): a step sequencer on the volume. A pattern of 1 to 8 steps, each with
 * its own level and its own pattern of pulses, played in a loop: a rhythm drawn instead of an LFO's wave
 * (blocks/pattern_tremolo.h has the sums, the editor ui/editors/pattern_tremolo_editor.c draws them).
 *
 *   Rate         steps a second, 0.1..10; with Sync on a step is a division of the beat (1/1 .. 1/16)
 *   Swing        the off-beat steps start late: 0 = straight, 67 % = triplets, 100 % = half a step
 *   Depth        how far down the sound goes: the floor is 1 - Depth, silence at 100 %
 *   Smooth       how a gain is reached from the one before: 0 = a cut (1.5 ms, so that it does not click),
 *                100 % = a fade as long as the stretch between two changes (pulses then come out rounded)
 *   Output       the block's level
 *   Steps        how many of the eight are played
 *   Ping Pong    what turns down does it on one side at a time, the other side passes: a Hold step by its number
 *                (the 1st, 3rd... the left), a pulse by its number in its step
 *   Retrigger    a pick sends the pattern back to its first step: Accent = one harder than the playing before it,
 *                or the first after a pause; All = each pick
 *   Duty         the part of a pulse that sounds, 10..90 %
 *   Order        Loop = the steps in their order; Bounce = there and back (1 2 3 4 3 2 ...); Random = any step
 *   Level 1-8    a step's volume: at 100 % untouched, at 0 down at the floor
 *   Pattern 1-8  what the step does with it: Hold = stays at its volume; 1x .. 16x = that many pulses fill the
 *                step, each at the step's volume for Duty of its length and at the floor after
 *
 * The gains are computed for every frame: a step and a pulse start on their frame, whatever the block's size. The
 * pattern's time is one 32-bit phase, a step each time it wraps; where a pulse starts comes from that phase, so
 * the pulses of a step fill it to the frame, a long step of a swung pattern too. A knob that changes the gain that
 * plays, and a retrigger, get the 1.5 ms fade.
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
 * 1 - 1/frames a frame: wvfx_exp2 is too coarse for seconds.) A restart plays the first step, with Random too.
 *
 * Bypassed, the output is the input bit for bit (the change takes one block) and the pattern waits at its first
 * step. On, with nothing to turn down (Depth 0, or every step on Hold at 100 %) and Output at 0 dB, it is bit for
 * bit too. No latency.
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

#define PATTERNS "Hold\0" "1x\0" "2x\0" "3x\0" "4x\0" "6x\0" "8x\0" "12x\0" "16x\0"
#define LEVEL(n, def)   { "Level " #n, 0.0f, 100.0f, 1.0f, def, PTR_LEVEL1 + (n) - 1, 0, 0, 0, 0, "%.0f%%" }
#define PATTERN(n, def) { "Pattern " #n, 0.0f, PTR_PATTERNS - 1, 1.0f, def, PTR_PATTERN1 + (n) - 1, 0, 0, 0, PATTERNS, 0 }

static const struct wvfx_param params[] = {
    { "Rate", PTR_RATE_MIN, PTR_RATE_MAX, 0.01f, 2.0f, PTR_RATE, 0, 0x10 | PTR_SYNC, 0, 0, "%.2f Hz" },
    { "Sync", 0.0f, 1.0f, 1.0f, 0.0f, PTR_SYNC, 0, 0x20 | PTR_RATE, 0, "Off\0On\0", 0 },
    { "Swing", 0.0f, 100.0f, 1.0f, 0.0f, PTR_SWING, 0, 0, 0, 0, "%.0f%%" },
    { "Depth", 0.0f, 100.0f, 1.0f, 100.0f, PTR_DEPTH, 0, 0, 0, 0, "%.0f%%" },
    { "Smooth", 0.0f, 100.0f, 1.0f, 15.0f, PTR_SMOOTH, 0, 0, 0, 0, "%.0f%%" },
    { "Output", -24.0f, 12.0f, 0.5f, 0.0f, PTR_OUTPUT, 0, 0, 0, 0, "%.1f dB" },
    { "Steps", 1.0f, PTR_MAX_STEPS, 1.0f, 8.0f, PTR_STEPS, 0, 0, 0, 0, "%.0f" },
    { "Ping Pong", 0.0f, 1.0f, 1.0f, 0.0f, PTR_PINGPONG, 0, 0, 0, "Off\0On\0", 0 },
    { "Retrigger", 0.0f, 2.0f, 1.0f, 0.0f, PTR_RETRIGGER, 0, 0, 0, "Off\0Accent\0All\0", 0 },
    { "Duty", PTR_DUTY_MIN, PTR_DUTY_MAX, 1.0f, 50.0f, PTR_DUTY, 0, 0, 0, 0, "%.0f%%" },
    { "Order", 0.0f, PTR_ORDERS - 1, 1.0f, 0.0f, PTR_ORDER, 0, 0, 0, "Loop\0Bounce\0Random\0", 0 },
    LEVEL(1, 100.0f), LEVEL(2, 70.0f), LEVEL(3, 100.0f), LEVEL(4, 70.0f),
    LEVEL(5, 100.0f), LEVEL(6, 70.0f), LEVEL(7, 100.0f), LEVEL(8, 85.0f),
    PATTERN(1, 2.0f), PATTERN(2, 2.0f), PATTERN(3, 4.0f), PATTERN(4, 2.0f),
    PATTERN(5, 2.0f), PATTERN(6, 2.0f), PATTERN(7, 4.0f), PATTERN(8, 6.0f),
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
    uint8_t steps, slots, order, pingpong, retrigger;
    uint8_t pulses[PTR_MAX_STEPS];
    uint32_t inc;                               /* a frame, 2^32 a step */
    uint32_t swing;                             /* how late the off-beat slots start, 2^32 a step */
    float swing_steps;                          /* ... in steps */
    float top[PTR_MAX_STEPS];                   /* a step's volume */
    float floor;
    float duty, smooth;
    float frames;                               /* a step's */
    float out;
    float cut_du;                               /* 1 / frames: the shortest fade */
    float rate;
    float fast_c, slow_c;                       /* the retrigger's followers, a frame */
    float memory_c;                             /* the level of the playing, a frame */
    uint32_t quiet, pause_frames;               /* frames the input has been under it, and those of a pause */
    /* the pattern */
    uint32_t ph;                                /* inside the slot of the straight grid */
    uint8_t k;                                  /* that slot */
    uint8_t slot;                               /* the one that plays (the one before k, while a late one waits) */
    uint8_t step;                               /* the step it plays */
    uint8_t n;                                  /* that step's pulses (0: Hold) */
    uint8_t pulse, on;                          /* the pulse that plays, and whether it is at its top */
    uint8_t armed, running;
    float mul;                                  /* pulses a step of time, in the slot that plays */
    float fade_du;                              /* 1 / frames: the fade between two gains there */
    uint32_t rnd;
    uint32_t hold, hold_frames;                 /* frames left of a pick's time, and that time */
    float gate, peak;                           /* what a pick's peak has to pass, and its peak so far */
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
    s->steps = (uint8_t)steps;
    s->order = (uint8_t)ptr_option(k[PTR_ORDER], PTR_ORDERS);
    s->slots = (uint8_t)ptr_slots(steps, s->order);
    s->pingpong = k[PTR_PINGPONG] >= 0.5f;
    s->retrigger = (uint8_t)(k[PTR_RETRIGGER] >= 1.5f ? RETRIG_ALL : k[PTR_RETRIGGER] >= 0.5f ? RETRIG_HARD : RETRIG_OFF);
    s->inc = frames > 2.0f ? (uint32_t)(4294967296.0f / frames) : 0x7fffffffu;
    s->swing = (uint32_t)(swing * 4294967296.0f);
    s->swing_steps = swing;
    s->frames = frames;
    s->floor = 1.0f - depth;
    s->duty = ptr_duty(k[PTR_DUTY]);
    s->smooth = k[PTR_SMOOTH];
    for (int i = 0; i < PTR_MAX_STEPS; i++) {
        s->top[i] = ptr_gain(k[PTR_LEVEL1 + i], depth);
        s->pulses[i] = (uint8_t)ptr_pulses(k[PTR_PATTERN1 + i]);
    }
    const float db = ptr_clamp(k[PTR_OUTPUT], -24.0f, 12.0f);
    s->out = db == 0.0f ? 1.0f : wvfx_db(db);
    s->cut_du = 1.0f / (PTR_DECLICK < frames ? PTR_DECLICK : frames > 1.0f ? frames : 1.0f);
    if (s->k >= s->slots)                       /* fewer slots than where it was: around */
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

/* what the slot that plays makes of its step: how its pulses run in its time, and its fade */
static void enter(struct state *s)
{
    const int n = s->pulses[s->step];
    const float len = ptr_start(s->slot + 1, s->slots, s->swing_steps) - ptr_start(s->slot, s->slots, s->swing_steps);
    const float stretch = ptr_stretch(n, s->duty, len, s->slots, s->swing_steps, 1.0f / s->frames);
    const float fade = ptr_fade(s->smooth, stretch, PTR_DECLICK / s->frames) * s->frames;
    s->n = (uint8_t)n;
    s->mul = (float)n / len;
    s->fade_du = 1.0f / (fade > 1.0f ? fade : 1.0f);
}

/* a side's gain for the step and the pulse that play */
static inline float target(const struct state *s, int side)
{
    if (!ptr_own(s->n ? s->pulse : s->step, side, s->pingpong))
        return 1.0f;
    return s->on ? s->top[s->step] : s->floor;
}

/* both sides set out for what plays, if that is not where they are going already */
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

/* the pattern at the start of its first step */
static inline void first(struct state *s)
{
    s->ph = 0;
    s->k = 0;
    s->slot = 0;
    s->step = 0;
    s->pulse = 0;
    s->on = 1;
    enter(s);
}

/* ... and the gains there */
static void rest(struct state *s)
{
    first(s);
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
    s->rnd = 0x2545f491u;                       /* Random: the same run each time the block starts */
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
        if (s->slot >= s->slots)
            s->slot = s->k;
        if (s->step >= s->steps)
            s->step = (uint8_t)(s->order == PTR_RANDOM ? 0 : ptr_slot_step(s->slot, s->steps));
        enter(s);
        if (!s->n) {                            /* (a step turned to Hold while its pulse was down) */
            s->pulse = 0;
            s->on = 1;
        }
    }
    const float to = io->enabled ? s->out : 0.0f, tt = io->enabled ? 0.0f : 1.0f;
    if (!io->enabled && s->og == 0.0f && s->ot == 1.0f) {
        rest(s);                                /* waits at its start */
        return;
    }
    s->running = io->enabled;
    head(s, s->cut_du);                         /* a knob moved the gain that plays */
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
            if (fast > s->peak)
                s->peak = fast;
            restart = s->armed && fast > s->gate;
            if (--s->hold == 0) {
                s->armed = 0;
                if (s->peak > ref)              /* what the playing leaves: up to a harder pick at once, half */
                    ref = s->peak;              /* the way down to a softer one, and a ghost of a pick is none */
                else if (s->peak > RETRIG_GHOST * ref)
                    ref += RETRIG_SOFTER * (s->peak - ref);
            }
        } else if (s->armed) {
            if (fast > RETRIG_FLOOR && fast > RETRIG_RATIO * slow) {
                s->hold = s->hold_frames;
                s->peak = fast;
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
        if (restart) {
            first(s);
            s->restarts++;
            head(s, s->cut_du);
        } else {
            int moved = 0;
            s->ph += s->inc;
            if (s->ph < s->inc)
                s->k = (uint8_t)(s->k + 1 >= s->slots ? 0 : s->k + 1);
            const int slot = (s->k & 1) && s->ph < s->swing ? s->k - 1 : s->k;
            if (slot != s->slot) {
                s->slot = (uint8_t)slot;
                if (s->order == PTR_RANDOM) {
                    s->rnd = s->rnd * 1664525u + 1013904223u;
                    s->step = (uint8_t)(((s->rnd >> 16) * (uint32_t)s->steps) >> 16);
                } else {
                    s->step = (uint8_t)ptr_slot_step(slot, s->steps);
                }
                enter(s);
                s->pulse = 0;
                s->on = 1;
                moved = 1;
            }
            if (s->n) {                         /* where in the slot: its start is late if it is an off-beat one */
                float at = ((float)s->ph * 2.3283064e-10f + (s->k != s->slot ? 1.0f : 0.0f) -
                            (s->slot & 1 ? s->swing_steps : 0.0f)) * s->mul;
                if (at < 0.0f)
                    at = 0.0f;
                int p = (int)at;
                if (p >= s->n)
                    p = s->n - 1;
                const int on = at - (float)p < s->duty;
                if (p != s->pulse || on != s->on) {
                    s->pulse = (uint8_t)p;
                    s->on = (uint8_t)on;
                    moved = 1;
                }
            }
            if (moved)
                head(s, s->fade_du);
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
    st.pulse = s->pulse;
    st.pulses = s->n;
    st.pad[0] = st.pad[1] = 0;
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
