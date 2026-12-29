/* Pattern Tremolo's pattern as the block's header computes it (src/blocks/pattern_tremolo.h), as JSON: the reference
   the Studio's editor (studio/ui/editors/pattern-tremolo/src/pattern.js) is compared with
   (tools/check_pattern_tremolo_web.py; not part of waveod-tests). For each set of knobs: where the steps are, and
   the gain over one time around, put together as the pedal's editor does (ui/editors/pattern_tremolo_editor.c,
   compute()). Then the header's numbers and a status, byte by byte. */
#include "blocks/pattern_tremolo.h"
#include <stdio.h>
#include <string.h>

#define RATE   44100.0f
#define POINTS 1024

static uint32_t seed = 0x57080007u;
static float rnd(void)                          /* 0..1 */
{
    seed = seed * 1664525u + 1013904223u;
    return (float)(seed >> 8) * (1.0f / 16777216.0f);
}
static float pick(float lo, float hi, float step)
{
    const float v = lo + rnd() * (hi - lo);
    return step > 0.0f ? lo + (float)(int)((v - lo) / step + 0.5f) * step : v;
}

static int cases;
static void run(const float *k, int bpm)
{
    float top[PTR_MAX_STEPS], fade[PTR_MAX_STEPS], len[PTR_MAX_STEPS];
    int n[PTR_MAX_STEPS];
    const int steps = ptr_steps(k[PTR_STEPS]);
    const float swing = ptr_swing(k[PTR_SWING]), duty = ptr_duty(k[PTR_DUTY]);
    const float depth = ptr_clamp(k[PTR_DEPTH], 0.0f, 100.0f) * 0.01f, floor = 1.0f - depth;
    const float frames = ptr_step_seconds(k[PTR_RATE], k[PTR_SYNC] >= 0.5f, (uint32_t)(60000 / (bpm > 0 ? bpm : 120))) * RATE;
    printf("%s{\"bpm\":%d,\"k\":[", cases++ ? ",\n" : "", bpm);
    for (int i = 0; i < PTR_PARAMS; i++)
        printf("%s%.9g", i ? "," : "", (double)k[i]);
    printf("],\"steps\":%d,\"at\":[", steps);
    for (int i = 0; i < steps; i++) {
        n[i] = ptr_pulses(k[PTR_PATTERN1 + i]);
        top[i] = ptr_gain(k[PTR_LEVEL1 + i], depth);
        len[i] = ptr_start(i + 1, steps, swing) - ptr_start(i, steps, swing);
        fade[i] = ptr_fade(k[PTR_SMOOTH], ptr_stretch(n[i], duty, len[i], steps, swing, 1.0f / frames), PTR_DECLICK / frames);
        printf("%s%.9g", i ? "," : "", (double)ptr_start(i, steps, swing));
    }
    printf("],\"n\":[");
    for (int i = 0; i < steps; i++)
        printf("%s%d", i ? "," : "", n[i]);
    printf("],\"top\":[");
    for (int i = 0; i < steps; i++)
        printf("%s%.9g", i ? "," : "", (double)top[i]);
    printf("],\"t\":[");
    static float ts[POINTS];
    for (int j = 0; j < POINTS; j++) {          /* not on the grid of the steps: a point on an edge says little */
        ts[j] = ((float)j + 0.37f) * (float)steps / (float)POINTS;
        printf("%s%.9g", j ? "," : "", (double)ts[j]);
    }
    printf("],\"slot\":[");
    for (int j = 0; j < POINTS; j++)
        printf("%s%d", j ? "," : "", ptr_step_at(ts[j], steps, swing));
    printf("],\"gain\":[");
    for (int j = 0; j < POINTS; j++) {
        const float t = ts[j];
        const int i = ptr_step_at(t, steps, swing), b = i ? i - 1 : steps - 1;
        const float x = (t - ptr_start(i, steps, swing)) / len[i];
        printf("%s%.7f", j ? "," : "", (double)ptr_step_gain(top[i], floor, i, n[i], duty, fade[i] / len[i],
                                                             ptr_step_end(top[b], floor, b, n[b], 0, 0), x, 0, 0));
    }
    printf("]}");
}

static void knobs(float *k, float rate, float sync, float swing, float depth, float smooth, float steps, float duty)
{
    static const float level[PTR_MAX_STEPS] = { 100, 70, 100, 0, 100, 35, 100, 85 };
    static const float pattern[PTR_MAX_STEPS] = { 2, 0, 4, 1, 8, 3, 0, 6 };
    memset(k, 0, PTR_PARAMS * sizeof *k);
    k[PTR_RATE] = rate, k[PTR_SYNC] = sync, k[PTR_SWING] = swing, k[PTR_DEPTH] = depth, k[PTR_SMOOTH] = smooth;
    k[PTR_STEPS] = steps, k[PTR_DUTY] = duty;
    for (int i = 0; i < PTR_MAX_STEPS; i++)
        k[PTR_LEVEL1 + i] = level[i], k[PTR_PATTERN1 + i] = pattern[i];
}

int main(void)
{
    float k[PTR_PARAMS];
    printf("{\"numbers\":{\"MAX_STEPS\":%d,\"RATE\":%d,\"SYNC\":%d,\"SWING\":%d,\"DEPTH\":%d,\"SMOOTH\":%d,\"OUTPUT\":%d,"
           "\"STEPS\":%d,\"PINGPONG\":%d,\"RETRIGGER\":%d,\"DUTY\":%d,\"ORDER\":%d,\"LEVEL1\":%d,\"PATTERN1\":%d,\"COUNT\":%d},\n",
           PTR_MAX_STEPS, PTR_RATE, PTR_SYNC, PTR_SWING, PTR_DEPTH, PTR_SMOOTH, PTR_OUTPUT, PTR_STEPS, PTR_PINGPONG,
           PTR_RETRIGGER, PTR_DUTY, PTR_ORDER, PTR_LEVEL1, PTR_PATTERN1, PTR_PARAMS);
    printf("\"pulses\":[");
    for (int i = 0; i < PTR_PATTERNS; i++)
        printf("%s%d", i ? "," : "", PTR_PULSES[i]);

    /* a status, as the pedal sends it */
    struct pattern_tremolo_status st = { .version = PATTERN_TREMOLO_STATUS, .step = 5, .steps = 7, .running = 1,
                                         .restarts = 0x89ABCDEFu, .pulse = 11, .pulses = 16 };
    const uint8_t *b = (const uint8_t *)&st;
    printf("],\n\"status\":{\"bytes\":[");
    for (unsigned i = 0; i < sizeof st; i++)
        printf("%s%u", i ? "," : "", b[i]);
    printf("],\"step\":%u,\"steps\":%u,\"running\":%u,\"restarts\":%u,\"pulse\":%u,\"pulses\":%u},\n\"cases\":[\n",
           st.step, st.steps, st.running, (unsigned)st.restarts, st.pulse, st.pulses);

    /* the corners */
    knobs(k, 2, 0, 0, 100, 15, 8, 50), run(k, 120);
    knobs(k, 2, 0, 0, 100, 0, 8, 50), run(k, 120);              /* Smooth 0: the cut that does not click */
    knobs(k, 2, 0, 0, 100, 100, 8, 50), run(k, 120);            /* Smooth 100: the whole stretch */
    knobs(k, 2, 0, 100, 100, 15, 8, 50), run(k, 120);           /* Swing all the way */
    knobs(k, 2, 0, 67, 60, 40, 7, 30), run(k, 120);             /* the triplet feel, an odd number of steps */
    knobs(k, 0.1f, 0, 30, 100, 100, 8, 10), run(k, 120);        /* the slowest, the narrowest pulse */
    knobs(k, 10, 0, 30, 100, 0, 8, 90), run(k, 120);            /* the fastest, the widest: fades as long as a part */
    knobs(k, 10, 0, 100, 100, 100, 8, 90), run(k, 120);
    knobs(k, 2, 0, 50, 0, 50, 8, 50), run(k, 120);              /* Depth 0: nothing moves */
    knobs(k, 2, 0, 50, 100, 50, 1, 50), run(k, 120);            /* one step */
    knobs(k, 2, 0, 50, 100, 50, 2, 50), run(k, 120);
    knobs(k, 4, 1, 25, 80, 20, 8, 50), run(k, 120);             /* Sync: the Rate is a division, 1/4 */
    knobs(k, 0, 1, 25, 80, 20, 8, 50), run(k, 40);              /* 1/1 at the slowest tempo */
    knobs(k, 10, 1, 25, 80, 20, 8, 50), run(k, 300);            /* 1/16 at the fastest */
    knobs(k, 7, 1, 0, 100, 0, 6, 50), run(k, 0);                /* no tempo: 120 */
    knobs(k, 99, 0, 250, 250, 250, 99, 250), run(k, 120);       /* knobs out of their ranges */
    knobs(k, -5, 0, -5, -5, -5, -5, -5), run(k, 120);
    for (int i = 0; i < PTR_MAX_STEPS; i++)                     /* Hold everywhere */
        k[PTR_PATTERN1 + i] = 0;
    k[PTR_STEPS] = 8, k[PTR_DEPTH] = 100, k[PTR_SMOOTH] = 100, k[PTR_SWING] = 40, k[PTR_RATE] = 3, run(k, 120);

    /* and anything */
    for (int c = 0; c < 400; c++) {
        k[PTR_RATE] = rnd() < 0.5f ? pick(PTR_RATE_MIN, PTR_RATE_MAX, 0.01f) : pick(0, PTR_DIVISIONS - 1, 1);
        k[PTR_SYNC] = k[PTR_RATE] == (float)(int)k[PTR_RATE] && rnd() < 0.5f ? 1.0f : 0.0f;
        k[PTR_SWING] = rnd() < 0.3f ? 0.0f : pick(0, 100, 1);
        k[PTR_DEPTH] = rnd() < 0.3f ? 100.0f : pick(0, 100, 1);
        k[PTR_SMOOTH] = pick(0, 100, 1);
        k[PTR_OUTPUT] = pick(-24, 12, 0.5f);
        k[PTR_STEPS] = pick(1, PTR_MAX_STEPS, 1);
        k[PTR_PINGPONG] = pick(0, 1, 1), k[PTR_RETRIGGER] = pick(0, 2, 1), k[PTR_ORDER] = pick(0, PTR_ORDERS - 1, 1);
        k[PTR_DUTY] = pick(PTR_DUTY_MIN, PTR_DUTY_MAX, 1);
        for (int i = 0; i < PTR_MAX_STEPS; i++) {
            k[PTR_LEVEL1 + i] = rnd() < 0.25f ? 100.0f : pick(0, 100, 1);
            k[PTR_PATTERN1 + i] = pick(0, PTR_PATTERNS - 1, 1);
        }
        run(k, 40 + (int)(rnd() * 260.0f));
    }
    printf("\n]}\n");
    return 0;
}
