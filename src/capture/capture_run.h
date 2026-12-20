/*
 * A whole capture, from the test signal to the Clone slot (capture/capture.h has the parts): the same steps on the
 * pedal (app/capture_job.c), in the simulator and on a PC (tools/capture_host.c `run`), so a run gives the same slot
 * byte for byte wherever the recording is the same.
 *
 *   1. the test signal (capture_signal, type 0) at CAPTURE_LEVEL / CAPTURE_SCALE of the chain's scale;
 *   2. the device: the caller's recording (rec: out of FX SEND, the FX return back), or a Clone capture played over
 *      it `dev_latency` samples late (a virtual device: the simulator, the checks);
 *   3. the return's peak (a recording that reached the converters' full scale is refused) and the loop's latency
 *      (capture_latency: nothing like the signal back is refused);
 *   4. the signal made again at CAPTURE_LEVEL and the return times CAPTURE_SCALE: the analysis' scale;
 *   5. the analysis (capture_fit), the tuning (capture_tune, `budget` scores), the slot (capture_slot).
 *
 * The caller has begun the capture heap (capture_begin, capture_fast): the two signals and the analysis come from it.
 * The progress hook (fit_progress's, see capture/fit.h) is the caller's for steps 5; rec calls its own.
 */
#pragma once
#include <stdint.h>
#include "capture/capture.h"
#include "capture/fit.h"

enum capture_run_status {
    RUN_OK,
    RUN_NO_MEMORY,
    RUN_RECORD_FAILED,      /* rec gave up (no audio, timed out) */
    RUN_CLIPPED,            /* the return reached the converters' full scale: the device's output too high */
    RUN_NO_SIGNAL,          /* nothing like the signal came back (no cable, the device off) */
    RUN_FAILED,             /* the analysis gave up (capture_stats.status says why) */
    RUN_CANCELLED,          /* rec or the progress hook asked to stop */
    RUN_BAD_CAPTURE,        /* the analysis' capture does not make a slot (capture_slot) */
};

#define RUN_CLIP_WORD   2040109465u     /* 0.95 of the converters' full scale (-0.45 dBFS) */
#define RUN_QUIET_WORD  2147484u        /* -60 dBFS: nothing came back */

struct capture_run {
    /* in */
    int cab;                            /* the device includes a cabinet (capture_fit) */
    int budget;                         /* capture_tune's scores, 0 = no tuning */
    /* the recording: sent[0..n) out of FX SEND, the return into ret[0..n) (the chain's scale, from sent's first
       frame); *peak the return's largest converter word (magnitude). 0, or a RUN_ status. */
    int (*rec)(void *ctx, const float *sent, float *ret, uint32_t n, uint32_t *peak);
    void *ctx;
    const uint8_t *dev;                 /* or this Clone capture (its slot's bytes) as the device, rec unused */
    uint32_t dev_size, dev_latency;
    const volatile int *cancel;         /* may be 0: nonzero between the steps ends the run (RUN_CANCELLED) */
    /* out */
    int latency;                        /* samples, -1 = none found */
    float match;                        /* capture_latency's, 0..1 */
    uint32_t peak;                      /* the return's peak word (0 with a virtual device) */
    int tuned;                          /* capture_tune's enum fit_tune_status, -1 = not run */
    struct fit_tune_info tune;
    uint32_t hash[5];                   /* capture_hash: the signal the analysis took, the return after it, the
                                           analysis' capture, the tuned one, the slot */
    uint8_t slot[CAPTURE_SLOT];
};

int capture_run(struct capture_run *r);

/* a Clone capture (the long IR 2 Clone's engine, knobs at 50) played over in[0..n) into out, `latency` samples late
   (the capture heap gives its state); 0, or -1 without memory */
int capture_device(const uint8_t *dev, uint32_t size, const float *in, float *out, uint32_t n, uint32_t latency);
