#include "engine/level_taps.h"
#include "platform/sdram.h"
#include <string.h>

/* Everything here is SDRAM_FUNC, the interrupt's side too (level_taps.h says why). */

const struct chain *volatile level_taps_chain;
uint8_t level_taps_live;
uint8_t level_taps_counted;

static struct {
    volatile uint8_t clear;                 /* main loop -> interrupt: the sums start afresh */
    uint8_t routed;                         /* this block: an OUT step gave `outs` */
    uint16_t blocks;
    struct level_frame acc;                 /* the interrupt's */
    struct level_frame pub[2];              /* handed over: pub[seq & 1], whole */
    volatile uint32_t seq;
    uint32_t seen;                          /* the main loop's */
} lt;

SDRAM_FUNC void level_taps_watch(const struct chain *c)
{
    if (c == level_taps_chain)
        return;
    level_taps_chain = 0;                   /* the interrupt stops summing before the rest changes */
    lt.clear = 1;
    lt.seen = lt.seq;                       /* what was handed over belongs to the chain before */
    level_taps_chain = c;
}

SDRAM_FUNC void level_taps_restart(void)
{
    const struct chain *c = level_taps_chain;
    if (!c)
        return;
    level_taps_chain = 0;                   /* as level_taps_watch: nothing is summed while the rest changes */
    lt.clear = 1;
    lt.seen = lt.seq;
    level_taps_chain = c;
}

SDRAM_FUNC int level_taps_read(struct level_frame *out)
{
    uint32_t s;
    do {
        s = lt.seq;
        if (s == lt.seen)
            return 0;
        *out = lt.pub[s & 1];
    } while (s != lt.seq);                  /* handed over again meanwhile: take that one */
    lt.seen = s;
    return 1;
}

SDRAM_FUNC float level_energy(const float *x, int n)
{
    float a = 0.0f, b = 0.0f;
    int i = 0;
    for (; i + 1 < n; i += 2) {
        a += x[i] * x[i];
        b += x[i + 1] * x[i + 1];
    }
    if (i < n)
        a += x[i] * x[i];
    return a + b;
}

SDRAM_FUNC void level_taps_begin_(const float *io, int frames)
{
    if (!level_taps_chain)                  /* a chain of 0 asked for: none is watched */
        return;
    if (lt.clear) {
        memset(&lt.acc, 0, sizeof lt.acc);
        lt.blocks = 0;
        lt.clear = 0;
    }
    level_taps_live = 1;
    lt.routed = 0;
    lt.acc.in += level_energy(io, 2 * frames);
}

SDRAM_FUNC void level_taps_slot(int slot, int after, const float *io, int frames)
{
    if (slot < 0 || slot >= PRESET_SLOTS)
        return;
    float e = level_energy(io, 2 * frames);
    if (after)
        lt.acc.slot_out[slot] += e;
    else
        lt.acc.slot_in[slot] += e;
}

SDRAM_FUNC void level_taps_mix(int nth, float before, float after)
{
    if (nth < 0 || nth >= LEVEL_MIXES)
        return;
    lt.acc.mix_in[nth] += before;
    lt.acc.mix_out[nth] += after;
}

SDRAM_FUNC void level_taps_outs(const float *x, int n, int left, int right)
{
    float e = 0.0f;
    for (int i = 0; i + 1 < n; i += 2)
        e += (left ? x[i] * x[i] : 0.0f) + (right ? x[i + 1] * x[i + 1] : 0.0f);
    lt.acc.outs += e;
    lt.routed = 1;
}

SDRAM_FUNC void level_taps_end_(const float *io, int frames)
{
    if (!lt.routed)                         /* in series: the chain's output is what goes out */
        lt.acc.outs += level_energy(io, 2 * frames);
    lt.acc.samples += (uint32_t)frames;
    level_taps_live = 0;
    level_taps_counted = 1;
}

SDRAM_FUNC void level_taps_preset_(const float *io, int frames)
{
    level_taps_counted = 0;
    lt.acc.preset += level_energy(io, 2 * frames);
    if (++lt.blocks < LEVEL_FRAME_BLOCKS)
        return;
    uint32_t s = lt.seq + 1;                /* the side the main loop is not reading */
    lt.pub[s & 1] = lt.acc;
    lt.seq = s;
    memset(&lt.acc, 0, sizeof lt.acc);
    lt.blocks = 0;
}