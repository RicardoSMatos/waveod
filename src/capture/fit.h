/*
 * The capture analysis: the test signal the pedal sends to a target (an amp, a pedal, a speaker emulation) and the
 * fit of a Clone capture to what came back (docs/capture.md). The clone is a Wiener-Hammerstein model (blocks/clone/
 * clone.c plays it):
 *
 *     x -> IIR in -> FIR A -> 4x up -> saturator -> 4x down -> IIR out -> FIR B -> y
 *
 * The test signal (fit_signal.c) has five parts: a 300 Hz ramp from -60 to 0 dB, a latency marker, noise, a sine
 * sweep and a train of chirps. The analysis (fit.c) fits the saturator to the ramp's static curve (fit_ramp.c),
 * measures the linear response with the noise and the sweep (fit_model.c, fit_spectrum.c, fit_match.c), and splits it
 * between FIR A and FIR B over three refinements (fit_refine.c), each scoring the whole clone against the recording
 * on a mel grid.
 *
 * Everything is in float and double C with a fixed order of operations, its own math library (fit_math.c) and FFT
 * (fit_fft.c): the same input gives the same bits on the pedal and on a PC (build with -ffp-contract=off).
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* the capture record (CAPTURE_BLOB bytes) as the analysis writes it: the record the Clone module plays (blocks/clone/
   clone.c, clone_long.h). The head (the magic, the size, the checksum) is the caller's and is left as it is. */
struct fit_iir {
    double b0, b1, b2, a1, a2;          /* a biquad: y = b0 w + b1 w1 + b2 w2, w = x - a1 w1 - a2 w2 */
};

struct fit_record {
    uint8_t head[18];                   /* the caller's */
    uint8_t zero[2];                    /* 0: a Clone refuses a capture without */
    uint32_t data_bytes;                /* 0x2200: the data area's size */
    struct fit_iir iir_in, iir_out;     /* the two IIRs */
    float sat[4];                       /* the saturation: A+, A-, k+, k- */
    int32_t fir_a_off, fir_a_len;       /* IR 1 (FIR A): its offset in data (floats) and its length */
    int32_t fir_b_off, fir_b_len;       /* IR 2 (FIR B) */
    float data[0x2200 / 4];             /* the IRs: FIR A then FIR B, the rest 0 */
};
_Static_assert(offsetof(struct fit_record, data_bytes) == 20, "record: data_bytes");
_Static_assert(offsetof(struct fit_record, iir_in) == 24, "record: iir_in");
_Static_assert(offsetof(struct fit_record, iir_out) == 64, "record: iir_out");
_Static_assert(offsetof(struct fit_record, sat) == 104, "record: sat");
_Static_assert(offsetof(struct fit_record, fir_a_off) == 120, "record: fir_a_off");
_Static_assert(offsetof(struct fit_record, data) == 136, "record: data");
_Static_assert(sizeof(struct fit_record) == 0x2288, "record: size");

#define FIT_RATE_MIN 8000       /* the sample rates the analysis takes (it is made for 44.1 kHz; above it the FFTs */
#define FIT_RATE_MAX 44100      /* and the record would need more room) */

enum fit_status {
    FIT_OK,
    FIT_NOT_FINITE,         /* the record has a NaN or an infinity (a silent or broken recording) */
    FIT_BAD_RATE,           /* fs outside FIT_RATE_MIN .. FIT_RATE_MAX: nothing done, the record untouched */
    FIT_TOO_SHORT,          /* fewer than 50 s of signal after the latency: nothing done, the record untouched */
    FIT_STOPPED,            /* the progress hook asked to end (fit_progress): the record unfinished */
};

/* the test signal's first n samples at the rate fs, times level, into dst (51 s: 50 s and 1 s of silence); type 0 or
   1 (1: quieter ramp, noise and sweep, for a target that drives harder). The signal is made from its first sample:
   one call for the whole signal. */
void fit_test_signal(float *dst, uint32_t n, int type, int fs, float level);

/* the analysis. sent: the test signal as it went out; ret: as it came back, `latency` samples later (detrended in
   place); n samples each (the whole signal); fs: the sample rate; nocab: 1 if the target has no cabinet (FIR B gets
   512 taps, the output IIR unity), 0 if it has one (FIR B 2048 taps, the output IIR a 20 Hz high-pass). The capture
   into rec (its head left as it is). Returns an enum fit_status. */
int fit_analysis(const float *sent, float *ret, int n, int latency, int fs, int nocab, struct fit_record *rec);

/* the tuning (fit_tune.c), after the analysis: a waveform fit of a 14-band pre-EQ (into FIR A) and an input low-pass,
   with FIR B refitted by least squares, on short parts of the test signal; the tuned clone replaces the analysis' only
   if it is closer to the recording on a part the fit did not see */
enum fit_tune_status {
    FIT_TUNE_KEPT,          /* the analysis' clone kept (the tuned one not better, or a part of the recording silent) */
    FIT_TUNE_DONE,          /* the record now holds the tuned clone */
    FIT_TUNE_SKIPPED,       /* not 44.1 kHz, too short, or a record the stage does not take: nothing done */
};

struct fit_tune_info {
    int evals;                          /* the scores computed */
    int stopped;                        /* the progress hook ended the search (fit_progress): the record unchanged */
    int delay;                          /* the recording's delay against the clone the stage settled on (samples) */
    double start, end;                  /* the search's score (dB) at its start and its best */
    double check_before, check_after;   /* the check (dB): the analysis' clone and the tuned one */
    float gain;                         /* the check's best gain for the tuned clone over the analysis' (information) */
    float gain_db[14];                  /* the pre-EQ's bands (60 Hz .. 12 kHz) */
    float lowpass_hz, lowpass_q;        /* the input low-pass */
    uint32_t ms_delay;                  /* where the time went (ms, by fit_clock): the delay's search, */
    uint32_t ms_model, ms_play;         /* in the scores the clone's making and its playing, the correlations */
    uint32_t ms_corr, ms_solve;         /* and Levinson, */
    uint32_t ms_check;                  /* the check */
    uint32_t ms_fir, ms_nl;             /* in all playing (the check's too): the whole clone (Clone Fast's player, one
                                           piece); ms_nl 0, kept for the reply's layout */
};

/* the clock fit_tune reads for those figures (ms; the caller's: 0 for none) */
extern uint32_t (*fit_clock)(void);

/* the caller's progress hook (0 for none), called every few seconds: in the analysis with stage 0 (done: its steps so
   far out of FIT_STEPS), in the tuning with stage 1 (done: the scores so far out of the budget; 0 in the delay's
   search); between those, from inside the work, about every 100 ms with the same figures (when fit_clock is set). A
   nonzero return ends the analysis at its next step (FIT_STOPPED) and the tuning's search at its next score, its
   check skipped: the record then keeps the analysis' clone and the caller is to drop it. The hook changes nothing
   in the result otherwise; it must not touch the analysis' memory or its buffers. */
#define FIT_STEPS 13
extern int (*fit_progress)(int stage, int done, int total);

/* the tuning of rec (fit_analysis' result) with the same buffers fit_analysis had (after it: ret detrended), at most
   `budget` scores (300: about the gain there is). info may be NULL. Returns an enum fit_tune_status. */
int fit_tune(const float *sent, const float *ret, int n, int latency, int fs, int nocab, int budget,
             struct fit_record *rec, struct fit_tune_info *info);

/* the analysis' memory, the caller's (capture/capture.c: the capture heap): at most 3.7 MB at once, all freed
   before fit_analysis returns. fit_alloc does not return without the memory (the capture heap traps). */
void *fit_alloc(uint32_t bytes);
void fit_free(void *p);
/* as fit_alloc, for a hot work array: from the caller's fast memory when there is room (capture/capture.h) */
void *fit_alloc_fast(uint32_t bytes);
