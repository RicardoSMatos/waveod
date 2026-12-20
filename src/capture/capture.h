/*
 * Capture analysis: the test signal sent to a target and the fit of a Clone capture (blocks/clone/clone.c's format)
 * to what came back (capture/fit.h), on a heap made of the caller's free memory. docs/capture.md.
 *
 * Memory: nothing until capture_begin, which takes the caller's free areas (on the pedal the looper buffer and the
 * module buffer pool, the chain emptied) as the capture heap: the two signals (CAPTURE_FRAMES floats each) and the
 * analysis' own allocations (3.7 MB at most) all come from there. Nothing to give back: the caller reuses the areas
 * when it is done.
 *
 * Time: the analysis runs in one call, about two minutes on the pedal: the caller keeps the watchdog quiet meanwhile.
 */
#pragma once
#include <stdint.h>

#define CAPTURE_RATE    44100
#define CAPTURE_FRAMES  (51u * 44100u)          /* the test signal: 50 s and 1 s of silence */
#define CAPTURE_BLOB    0x2288                  /* the capture as the analysis writes it (header from word 5) */
#define CAPTURE_REGIONS 4
#define CAPTURE_TUNE_BUDGET 200                 /* capture_tune's scores for a capture: about 5 minutes on the pedal */
#define CAPTURE_SLOT    0x2000                  /* a Clone slot's bytes (capture_slot) */
#define CAPTURE_LATENCY_MAX 2048                /* capture_latency's longest lag (46 ms) */

/* the analysis' scale against the chain's: it was made for a unit whose samples reach its converters' full scale at
   CAPTURE_SCALE times the chain's (blocks/clone: the original's captures), and for its test signal at CAPTURE_LEVEL
   there. So the device is driven with the signal at CAPTURE_LEVEL / CAPTURE_SCALE of the chain's scale, the analysis
   runs on the signal made again at CAPTURE_LEVEL and the recording times CAPTURE_SCALE, and capture_slot brings the
   capture back to the chain's levels: then a Clone at Gain 50 plays as loud as the device. */
#define CAPTURE_SCALE   4.2254
#define CAPTURE_LEVEL   3.75f

struct capture_region {
    void *base;
    uint32_t size;
};

enum capture_status {
    CAPTURE_OK,
    CAPTURE_NO_MEMORY,      /* the areas given are too small */
    CAPTURE_UNUSED,         /* (no longer returned; the number stays as the editor protocol has it) */
    CAPTURE_FAILED,         /* the analysis gave up: capture_stats.status says why (enum fit_status) */
};

struct capture_stats {
    uint32_t heap_size;     /* the areas given, bytes */
    uint32_t heap_peak;     /* the most in use at once */
    uint32_t heap_live;     /* in use now */
    uint32_t allocs, frees;
    uint32_t status;        /* the last fit's enum fit_status (capture/fit.h) */
    uint32_t unused;        /* 0 (the editor protocol keeps the word) */
    uint32_t fast_size;     /* the fast area (capture_fast), bytes; 0: none */
    uint32_t fast_peak;     /* the most of it in use at once */
    uint32_t fast_live;
};

/* the capture heap over n areas (at most CAPTURE_REGIONS); CAPTURE_NO_MEMORY when none is big enough */
int capture_begin(const struct capture_region *areas, int n);

/* after capture_begin: a fast area (on the pedal on-chip RAM, the module state pool), which only the analysis' hot
   work arrays take from (fit_alloc_fast: an FFT's work arrays and the like, a few hundred KB). Their place changes
   nothing in the result, only the time: in SDRAM those arrays miss the data cache on every pass. */
void capture_fast(const struct capture_region *area);

/* a buffer of `frames` floats from the capture heap, or 0 */
float *capture_buffer(uint32_t frames);

/* the test signal's first n samples times `level` into dst; `type` 0 or 1 (1: quieter ramp and noise, for a target
   that drives harder). Starts the signal from its beginning: call once for the whole signal. */
void capture_signal(float *dst, uint32_t n, float level, int type);

/* the fit: `sent` as it went out, `ret` as it came back `latency` samples later (its trend taken out in place), n
   samples (CAPTURE_FRAMES); `cab`: the target includes a cabinet (then the capture's output IIR is a 20 Hz low cut).
   The capture into out (CAPTURE_BLOB bytes, its first 18 left as they were). */
int capture_fit(const float *sent, float *ret, uint32_t n, uint32_t latency, int cab, uint8_t *out);

/* the tuning after capture_fit, with the same buffers (capture/fit.h fit_tune): at most udget scores; out keeps the
   analysis' capture unless the tuned one is closer to the recording. Returns an enum fit_tune_status; info may be 0. */
struct fit_tune_info;
int capture_tune(const float *sent, const float *ret, uint32_t n, uint32_t latency, int cab, int budget, uint8_t *out,
                 struct fit_tune_info *info);

void capture_get_stats(struct capture_stats *s);

/* the loop's latency in a recording of the test signal: ret's lag behind sent (the same scale or not: the match is
   normalised) in 0 .. CAPTURE_LATENCY_MAX - 1, the largest magnitude of their cross-correlation over 8192 samples of
   the signal's noise (a device that inverts the polarity counts the same). -1 when nothing like the signal came back.
   *match (may be 0): how alike, 0..1. Before capture_fit (which changes ret). */
int capture_latency(const float *sent, const float *ret, uint32_t n, float *match);

/* the Clone slot (CAPTURE_SLOT bytes) for the analysis' capture (CAPTURE_BLOB bytes): the long IR 2 Clone's (magic
   "WVCL", blocks/clone/clone_long.h) at the chain's levels (FIR A times CAPTURE_SCALE, FIR B over it, each in
   double then rounded once; the model is linear up to the saturation and after it, so that is all it takes), FIR A then FIR B in its data, FIR B cut to what the
   slot keeps (2014 floats in all; its last 16 taps faded out when cut), the CRC-16 (Modbus, over 0x0c to the
   record's end, big-endian at 8). Returns 0, or -1 when the capture is not one (its FIRs out of the record, or FIR A
   longer than 256). */
int capture_slot(const uint8_t *blob, uint8_t *slot);

/* FNV-1a over bytes: the pedal's and the PC's runs compared stage by stage (tools/capture_test.py) */
uint32_t capture_hash(const void *p, uint32_t bytes);
