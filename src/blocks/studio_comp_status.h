/*
 * Studio Comp (blocks/studio_comp.c): what the block shares with its editor (ui/editors/studio_comp_editor.c). The
 * order of its parameters, the static curve both compute, and the block's status (sdk/wvfx.h, WVFX_STATUS): the
 * last moments of what it measured and of how much it turned the signal down.
 *
 * Depends on nothing: the block is built as a module, the editor into the firmware.
 */
#pragma once

#include <stdint.h>

/* the block's parameters, in its descriptor's order (rows of three on the edit screen) */
enum {
    STC_THRESHOLD, STC_RATIO, STC_KNEE,
    STC_ATTACK, STC_RELEASE, STC_AUTO_REL,
    STC_MAKEUP, STC_AUTO_GAIN, STC_MIX,
    STC_HPF, STC_DETECTOR, STC_KEY,
    STC_PARAMS
};

#define STC_HPF_OFF 20.0f                       /* the key's low cut at its lowest: off */

/* the static curve: dB of reduction (>= 0) for a level of `db` at the detector; the knee is a parabola `knee` dB
   wide around the threshold */
static inline __attribute__((always_inline)) float stc_reduction(float db, float thr, float ratio, float knee)
{
    const float over = db - thr, slope = 1.0f - 1.0f / ratio;
    if (knee > 0.0f && over > -0.5f * knee && over < 0.5f * knee) {
        const float t = over + 0.5f * knee;
        return slope * t * t / (2.0f * knee);
    }
    return over > 0.0f ? slope * over : 0.0f;
}

/* Auto Gain: half of what a full-scale level is turned down by, given back */
static inline __attribute__((always_inline)) float stc_auto_gain(float thr, float ratio, float knee)
{
    return 0.5f * stc_reduction(0.0f, thr, ratio, knee);
}

/*
 * The status. The block cuts time into points of STC_POINT_FRAMES frames (11.6 ms) and keeps of each the highest
 * level its detector saw and the most it reduced; `count` is how many points it has made since it started (it
 * wraps), and the arrays are the last STC_POINTS of them, the newest last. An editor that remembers the count it
 * last saw knows how many of them are new, however often it looks.
 */
#define STUDIO_COMP_STATUS 1
#define STC_POINTS       32                     /* 371 ms: a main loop that stalls that long misses points */
#define STC_POINT_FRAMES 512
#define STC_LEVEL_STEP   0.5f                   /* level[]: this many dB under full scale each, 0 = full scale or over */
#define STC_REDUCE_STEP  0.25f                  /* reduce[]: this many dB each */

struct studio_comp_status {
    uint8_t version;                            /* STUDIO_COMP_STATUS */
    uint8_t points;                             /* STC_POINTS */
    uint16_t frames;                            /* STC_POINT_FRAMES */
    uint32_t count;
    uint8_t level[STC_POINTS];
    uint8_t reduce[STC_POINTS];
};
