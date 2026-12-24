/*
 * A capture on the pedal (app/capture_job.h).
 */
#include "app/capture_job.h"
#include "app/app.h"
#include "app/recovery.h"
#include "capture/capture_run.h"
#include "capture/fit_math.h"
#include "engine/audio_engine.h"
#include "engine/capture_monitor.h"
#include "engine/latency.h"
#include "engine/looper.h"
#include "engine/pools.h"
#include "editor/editor.h"
#include "fw/ir_fs.h"
#include "fw/ir_store.h"
#include "input/input.h"
#include "model/rig.h"
#include "model/sysmon.h"
#include "platform/controls.h"
#include "platform/safety.h"
#include "platform/time.h"
#include <string.h>
#if !defined(__arm__) || defined(WAVEOD_HOST)
#include <stdlib.h>
#endif
#include "platform/sdram.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

#define BUSY_MS     (15u * 60u * 1000u)     /* the watchdogs wait this long at most */
#define DRAW_MS     200u
#define REC_WAIT_MS 70000u                  /* the recording: 51 s and the settling */
#define CONV_FULL   2147483648.0f

/* the stages' share of the time on the pedal (ms): the bar moves at about the same pace throughout */
#define T_REC       52000u
#define T_FIT       80000u                  /* 70 .. 82 s */
#define T_TUNE      145000u                 /* 200 scores: 134 s without a cabinet, 147 s with one */
#define T_TOTAL     (T_REC + T_FIT + T_TUNE)

static struct {
    volatile int cancel;
    uint8_t booked, running;
    struct cj_status st;
    uint32_t t0, drawn;
    void (*draw)(void);
    uint8_t dev[CAPTURE_SLOT];
    uint32_t dev_size, dev_latency;
} job SDRAM_BSS;

static struct capture_run run SDRAM_BSS;

/* ---------------------------------------------------------------- the booking */

int capture_job_start(int slot, int cab, const char *name, const uint8_t *dev, uint32_t dev_size,
                      uint32_t dev_latency)
{
    if (job.booked || job.running || slot < 0 || slot >= IR_CLONE_SLOTS)
        return -1;
    uint32_t seq = job.st.seq;
    memset(&job.st, 0, sizeof job.st);
    job.st.seq = seq + 1;
    job.st.stage = CJ_BOOKED;
    job.st.slot = (uint8_t)slot;
    job.st.cab = (uint8_t)(cab != 0);
    job.st.latency = -1;
    job.st.tuned = -1;
    for (int i = 0; i < CJ_NAME_LEN && name && name[i]; i++)
        job.st.name[i] = name[i];
    job.dev_size = 0;
    if (dev && dev_size) {
        job.dev_size = dev_size < sizeof job.dev ? dev_size : sizeof job.dev;
        memcpy(job.dev, dev, job.dev_size);
        job.dev_latency = dev_latency;
    }
    job.cancel = 0;
    job.booked = 1;
    return 0;
}

void capture_job_cancel(void)
{
    if (job.booked && !job.running) {
        job.booked = 0;
        job.st.stage = CJ_CANCELLED;
        job.st.seq++;
    } else if (job.running) {
        job.cancel = 1;
    }
}

int capture_job_busy(void) { return job.booked || job.running; }

void capture_job_get(struct cj_status *out)
{
    *out = job.st;
}

void capture_job_on_draw(void (*fn)(void))
{
    job.draw = fn;
}

static void (*on_start)(void);

void capture_job_on_start(void (*fn)(void))
{
    on_start = fn;
}

int capture_job_running(void) { return job.running; }

/* ---------------------------------------------------------------- while it runs */

/* where it is: a stage, done of total in it; the screen redrawn now and then; EXIT read. Nonzero: stop. */
static int pump(int stage, int done, int total)
{
    struct input_event ev[8];
    int n = input_poll(ev, 8);              /* only EXIT counts: nothing else may reach the rig meanwhile */
    for (int i = 0; i < n; i++)
        if (ev[i].type == IN_PRESS && (1u << ev[i].id) == BTN_EXIT)
            job.cancel = 1;
    sysmon_poll();
    recovery_thermal(app_settings());       /* the overclock off when too hot: minutes at full load */
    editor_capture_poll();                  /* the editor asks how it goes (or stops it): nothing else */

    uint32_t base = stage == CJ_RECORDING ? 0u : stage == CJ_ANALYSING ? T_REC : stage == CJ_TUNING ? T_REC + T_FIT
                                                                                                       : T_TOTAL;
    uint32_t span = stage == CJ_RECORDING ? T_REC : stage == CJ_ANALYSING ? T_FIT : stage == CJ_TUNING ? T_TUNE : 0u;
    float f = total > 0 && done > 0 ? (float)done / (float)total : 0.0f;
    f = f > 1.0f ? 1.0f : f;
    uint32_t at = base + (uint32_t)((float)span * f);
    uint32_t now = time_ms();
    job.st.ms = now - job.t0;
    job.st.permille = (uint16_t)(at * 1000ull / T_TOTAL);
    job.st.left_ms = at > 5000u && job.st.ms > 5000u ? (uint32_t)((uint64_t)job.st.ms * (T_TOTAL - at) / at) : 0u;
    if (job.st.stage != (uint8_t)stage) {
        job.st.stage = (uint8_t)stage;
        job.drawn = 0;                      /* a new stage shows at once */
    }
    if (!job.drawn || now - job.drawn >= DRAW_MS) {
        job.drawn = now ? now : 1u;
        job.st.seq++;
        if (job.draw)
            job.draw();
    }
    return job.cancel;
}

static int fit_hook(int stage, int done, int total)
{
#if !defined(__arm__)
    /* the simulator: its clock stands still while the PC computes; it moves as the pedal's would, so that the
       screen shows the analysis and the tuning and EXIT can come in them */
    static int last = -1;
    if (done != last && done > 0 && total > 0) {
        last = done;
        time_delay_ms((stage ? T_TUNE : T_FIT) / (uint32_t)total);
    }
#endif
    return pump(stage ? CJ_TUNING : CJ_ANALYSING, done, total);
}

static int record(void *ctx, const float *sent, float *ret, uint32_t n, uint32_t *peak)
{
    (void)ctx;
    if (!latency_record_start(sent, ret, n))
        return RUN_RECORD_FAILED;
    uint32_t limit = time_ms() + REC_WAIT_MS;
    while (!latency_record_done(peak)) {
        uint32_t pk, pos = latency_record_pos(&pk);
        if (pk >= RUN_CLIP_WORD) {          /* no need to wait for the end */
            latency_record_cancel();
            *peak = pk;
            return RUN_CLIPPED;
        }
        if (pump(CJ_RECORDING, (int)pos, (int)n)) {
            latency_record_cancel();
            return RUN_CANCELLED;
        }
        if ((int32_t)(time_ms() - limit) > 0) {
            latency_record_cancel();
            return RUN_RECORD_FAILED;
        }
        time_delay_ms(10);
    }
    return 0;
}

/* ---------------------------------------------------------------- the run */

static void finish(int stage, int result)
{
    job.st.stage = (uint8_t)stage;
    job.st.result = (uint8_t)result;
    job.st.ms = time_ms() - job.t0;
    job.st.left_ms = 0;
    if (stage == CJ_DONE)
        job.st.permille = 1000;
    job.st.seq++;
}

void capture_job_step(void)
{
    if (!job.booked)
        return;
    if (!job.draw && on_start)              /* booked from the editor: its screen shown, which hooks the redraw */
        on_start();
    job.booked = 0;
    job.running = 1;
    job.t0 = time_ms();
    job.drawn = 0;
    struct rig *rig = app_rig();

    capmon_set(CAPMON_OFF);                 /* the A/B out of the way (the screen sets it again) */
    time_delay_ms(10);
    engine_suspend();
    uint32_t room;
    void *lb = looper_borrow(&room);
    time_delay_ms(5);                       /* the audio block that was running when the looper lent it */
    struct capture_region area[3] = { { lb, room }, { pools[POOL_BUFFER].mem, pools[POOL_BUFFER].size }, { 0, 0 } };
    int areas = 2;
#if defined(__arm__) && !defined(WAVEOD_HOST)
    area[1].size = POOL_BUFFER_FREE_END - pools[POOL_BUFFER].addr;    /* and the SDRAM after the pool, unused */
#else
    static void *more;                      /* the simulator's pool is the pool alone: what the pedal has after it */
    if (!more)
        more = malloc(16u << 20);
    if (more) {
        area[2].base = more;
        area[2].size = 16u << 20;
        areas = 3;
    }
#endif
    safety_busy(BUSY_MS);
    pump(CJ_RECORDING, 0, 1);

    int e = capture_begin(area, areas) ? RUN_NO_MEMORY : RUN_OK;
    if (!e) {
        struct capture_region fast = { pools[POOL_STATE].mem, pools[POOL_STATE].size };
        capture_fast(&fast);
        memset(&run, 0, sizeof run);
        run.cab = job.st.cab;
        run.budget = CAPTURE_TUNE_BUDGET;
        run.rec = record;
        run.cancel = &job.cancel;
        if (job.dev_size) {
            run.dev = job.dev;
            run.dev_size = job.dev_size;
            run.dev_latency = job.dev_latency;
        }
        fit_progress = fit_hook;
        fit_clock = time_ms;
        e = capture_run(&run);
        fit_progress = 0;
        if (!e && job.cancel)
            e = RUN_CANCELLED;
        job.st.latency = run.latency;
        job.st.match = run.match;
        job.st.peak_db = run.peak ? (float)(20.0 * cm_log10((double)run.peak / CONV_FULL)) : 0.0f;
        job.st.tuned = run.tuned;
        job.st.check_before = (float)run.tune.check_before;
        job.st.check_after = (float)run.tune.check_after;
        memcpy(job.st.hash, run.hash, sizeof job.st.hash);
    }

    safety_busy(0);
    looper_return();
    rig_rebuild(rig);                       /* the module buffers were the heap: everything loaded again */
    engine_resume();

    if (e) {
        finish(e == RUN_CANCELLED ? CJ_CANCELLED : CJ_FAILED, e);
    } else {
        job.st.stage = CJ_SAVING;
        job.st.seq++;
        if (job.draw)
            job.draw();
        char name[IR_FS_NAME_LEN + 1];
        memset(name, 0, sizeof name);
        memcpy(name, job.st.name, CJ_NAME_LEN);
        int flash = engine_flash_begin();   /* the audio plays on: nothing in it reads the flash */
        int w = irfs_write(IRFS_CLONE, job.st.slot, name, run.slot, CAPTURE_SLOT);
        engine_flash_end(flash);
        rig_rebuild(rig);                   /* a preset with this slot plays the new capture */
        finish(w ? CJ_FAILED : CJ_DONE, w ? CJ_WRITE_FAILED : RUN_OK);
    }
    job.running = 0;
    if (job.draw)
        job.draw();
}
