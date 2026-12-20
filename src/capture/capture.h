/*
 * Capture analysis: the test signal sent to a device and the fit of a Clone capture (blocks/clone/clone.c's format)
 * to what came back, as translated code (capture/fit_gen.inc, capture/xlat.h). docs/capture.md.
 *
 * Memory: nothing until capture_begin, which takes the caller's free areas (on the pedal the looper buffer and the
 * module buffer pool, the chain emptied) as the capture heap: the translation's writable data (0.6 MB), its stack,
 * the FFT tables, the two signals (CAPTURE_FRAMES floats each) and the analysis' own allocations (3.7 MB at most) all
 * come from there. capture_end gives the areas back (nothing to free: the caller reuses them).
 *
 * Time: the analysis runs in one call, about a minute or more on the pedal (unmeasured): the caller keeps the
 * watchdog quiet meanwhile.
 */
#pragma once
#include <stdint.h>

#define CAPTURE_RATE    44100
#define CAPTURE_FRAMES  (51u * 44100u)          /* the test signal: 50 s and 1 s of silence */
#define CAPTURE_BLOB    0x2288                  /* the capture as the analysis writes it (header from word 5) */
#define CAPTURE_REGIONS 4

struct capture_region {
    void *base;
    uint32_t size;
};

enum capture_status {
    CAPTURE_OK,
    CAPTURE_NO_MEMORY,      /* the areas given are too small */
    CAPTURE_UNCOVERED,      /* the analysis took a path the translation does not have */
    CAPTURE_FAILED,         /* the analysis gave up (its status) or its result is not finite (a silent return) */
};

struct capture_stats {
    uint32_t heap_size;     /* the areas given, bytes */
    uint32_t heap_peak;     /* the most in use at once */
    uint32_t heap_live;     /* in use now */
    uint32_t allocs, frees;
    uint32_t status;        /* the analysis' own status word */
    uint32_t uncovered;     /* the call it could not make (an address of the original), 0 = none */
};

/* the capture heap over n areas (at most CAPTURE_REGIONS); CAPTURE_NO_MEMORY when its fixed part does not fit */
int capture_begin(const struct capture_region *areas, int n);

/* a buffer of `frames` floats from the capture heap, or 0 */
float *capture_buffer(uint32_t frames);

/* the test signal's first n samples times `level` into dst; `type` 0 or 1 (1: quieter ramp and noise, for a target
   that drives harder). Starts the signal from its beginning: call once for the whole signal. */
void capture_signal(float *dst, uint32_t n, float level, int type);

/* the fit: `sent` as it went out, `ret` as it came back `latency` samples later, n samples (CAPTURE_FRAMES); `cab`:
   the target includes a cabinet (else IR 2 gets the analysis' low cut). The capture into out (CAPTURE_BLOB bytes,
   words 0..4 left as they were). */
int capture_fit(const float *sent, const float *ret, uint32_t n, uint32_t latency, int cab, uint8_t *out);

void capture_get_stats(struct capture_stats *s);
