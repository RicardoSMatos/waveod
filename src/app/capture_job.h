/*
 * A capture on the pedal (capture/capture_run.h), from the capture screen (ui/screens/scr_capture.c) or the editor's
 * development command: the test signal out of FX SEND, the device's answer recorded from FX RETURN, the analysis and
 * the tuning, the Clone slot written.
 *
 * It owns the pedal for about five minutes, the audio silent: capture_job_start only books it, capture_job_step (the
 * main loop's) runs it to its end. Meanwhile the looper's buffer (its loop is lost) and the module buffer pool are the
 * capture heap and the module state pool its fast area; the watchdogs are fed by the tick (safety_busy), the CPU's
 * temperature still watched, and the screen redrawn every 200 ms by the caller's hook, which shows capture_job_get.
 * EXIT stops it (any time; the slot is left as it was). After it the chain is loaded again (rig_rebuild, the edits
 * kept), and then the slot written.
 */
#pragma once
#include <stdint.h>

enum cj_stage {
    CJ_IDLE,
    CJ_BOOKED,              /* capture_job_start: the main loop runs it next */
    CJ_RECORDING,           /* 51 s: the signal out, the return in */
    CJ_ANALYSING,           /* about 1.5 minutes */
    CJ_TUNING,              /* about 5 minutes */
    CJ_SAVING,
    CJ_DONE,                /* the slot written */
    CJ_FAILED,              /* result: why */
    CJ_CANCELLED,
};

#define CJ_WRITE_FAILED 100     /* result: the slot could not be written (after an enum capture_run_status) */
#define CJ_NAME_LEN     16

struct cj_status {
    uint32_t seq;               /* bumped on every change */
    uint8_t stage;              /* enum cj_stage */
    uint8_t result;             /* CJ_FAILED: enum capture_run_status or CJ_WRITE_FAILED */
    uint8_t slot;               /* the Clone slot, 0..19 */
    uint8_t cab;
    uint16_t permille;          /* how far, the whole capture */
    uint32_t ms;                /* since it started */
    uint32_t left_ms;           /* an estimate of what is left, 0 when unknown */
    int latency;                /* the loop's, samples (-1: none found) */
    float match;                /* 0..1 */
    float peak_db;              /* the return's peak, dBFS (0 when not recorded) */
    float check_before, check_after;    /* the tuning's check (dB): the analysis' clone and the tuned one */
    int tuned;                  /* enum fit_tune_status, -1 = not run */
    uint32_t hash[5];           /* capture_run's */
    char name[CJ_NAME_LEN + 1];
};

/* book a capture into Clone slot `slot` (from 0, fw/ir_store.h IR_CLONE_SLOTS) named `name`; cab: the device includes a cabinet. dev: a Clone
   capture to play as the device instead of FX SEND / RETURN (dev_size bytes, copied; dev_latency samples late), or 0.
   0, or -1 when one is running. */
int capture_job_start(int slot, int cab, const char *name, const uint8_t *dev, uint32_t dev_size,
                      uint32_t dev_latency);
void capture_job_cancel(void);
int capture_job_busy(void);                     /* booked or running */
void capture_job_get(struct cj_status *out);

/* the main loop: runs a booked capture to its end (minutes) */
void capture_job_step(void);

/* the screen's redraw while one runs (0: none) */
void capture_job_on_draw(void (*fn)(void));

/* a capture starting with no redraw hooked (booked from the editor): fn opens the screen that shows it, which hooks
   its redraw (the UI's, set once) */
void capture_job_on_start(void (*fn)(void));

/* running: while it does the editor is served by capture_job_step's turns, for what editor_capture_allows lets in */
int capture_job_running(void);
