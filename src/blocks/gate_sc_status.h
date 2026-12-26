/*
 * Gate SC (blocks/gate_sc.c): what the block shares with its editor (ui/editors/gate_sc_editor.c). The order of its
 * parameters, the two numbers of the gate that are not knobs, and the block's status (sdk/wvfx.h, WVFX_STATUS):
 * the last moments of its key's level, of whether it was open and of how far it turned the signal down.
 *
 * Depends on nothing.
 */
#pragma once

#include <stdint.h>

/* the block's parameters, in its descriptor's order (rows of three on the edit screen) */
enum { GSC_THRESHOLD, GSC_RANGE, GSC_ATTACK, GSC_HOLD, GSC_RELEASE, GSC_KEY, GSC_PARAMS };

#define GSC_HYSTERESIS_DB 6.0f                  /* open at the Threshold, it closes this far under it */
#define GSC_DETECT_MS     10.0f                 /* the detector: the key's peak, falling with this time constant */
#define GSC_RANGE_ALL     89.5f                 /* a Range from here on: silence */

/*
 * The status. The block cuts time into points of GSC_POINT_FRAMES frames (11.6 ms) and keeps of each the highest
 * level its detector had (the level that is held against the Threshold: over the line, the gate opens), whether
 * the gate was open in it, and the most it turned the signal down; `count` is how many points it has made since
 * it started (it wraps), and the arrays are the last GSC_POINTS of them, the newest last. An editor that remembers
 * the count it last saw knows how many of them are new, however often it looks.
 */
#define GATE_SC_STATUS   1
#define GSC_POINTS       32                     /* 371 ms: a main loop that stalls that long misses points */
#define GSC_POINT_FRAMES 512
#define GSC_LEVEL        0x7f                   /* level[]: dB under full scale (0 = full scale or over, 127 = that or less) */
#define GSC_OPEN         0x80                   /* level[]: the gate was open in the point */
#define GSC_REDUCE_STEP  0.5f                   /* reduce[]: this many dB each, 255 = that or more (silence) */

struct gate_sc_status {
    uint8_t version;                            /* GATE_SC_STATUS */
    uint8_t points;                             /* GSC_POINTS */
    uint16_t frames;                            /* GSC_POINT_FRAMES */
    uint32_t count;
    uint8_t level[GSC_POINTS];
    uint8_t reduce[GSC_POINTS];
};
