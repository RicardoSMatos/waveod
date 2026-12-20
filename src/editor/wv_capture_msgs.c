/*
 * The capture analysis on the pedal without a device (capture/capture.h, docs/capture.md): a development check of
 * its memory, its time and its result against the PC's (tools/capture_test.py).
 *
 *   0x1F00002C capture test {u32 latency, u32 cab, f32 level, u32 type, u32 size, bytes[size] a capture,
 *                            [u32 tuning budget]}
 *       -> {u32 "CPT2", i32 result (enum capture_status, -1 = refused), u32 ms signal, u32 ms device, u32 ms fit,
 *           u32 heap size, peak, live, allocs, frees, status (enum fit_status), 0, u32 CAPTURE_BLOB,
 *           i32 tuning (enum fit_tune_status, -1 = not run), u32 its scores, u32 ms tuning,
 *           u32 ms its delay search, making of clones, playing them, correlations, Levinson, check,
 *           u32 fast area size, its peak, hashes (capture_hash) of the signal sent, of the return after the fit, of
 *           the analysis' capture, i32 the tuning's delay, f32 its first and best scores, u32 ms in FIR A, in the
 *           saturator, bytes[CAPTURE_BLOB]}
 *
 * The test signal (capture_signal, `level`, `type`) goes through the capture sent (a Clone slot's bytes, the long
 * IR 2 Clone's engine, knobs at 50) and comes back `latency` samples later; the fit runs on the two, then the tuning
 * (capture_tune) if a budget came. The answer comes after the whole run, minutes: the editor waits. Meanwhile the
 * audio is suspended, the looper's buffer (its loop is lost) and the module buffer pool with the SDRAM after it are
 * the capture heap, the module state pool (on-chip RAM) its fast area, the watchdogs are fed by the tick (safety_busy), and the rest of the pedal waits; then the chain
 * is loaded again (rig_rebuild, the edits kept).
 */
#include "app/capture_job.h"
#include "capture/capture.h"
#include "capture/fit.h"
#include "editor/server.h"
#include "engine/audio_engine.h"
#include "engine/latency.h"
#include "engine/looper.h"
#include "engine/pools.h"
#include "model/rig.h"
#include "platform/safety.h"
#include "platform/sdram.h"
#include "platform/time.h"
#include "sdk/wvfx.h"
#include <string.h>
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

#define MAGIC       0x32545043u             /* "CPT2" */
#define WORDS       32u
#define BUSY_MS     (15u * 60u * 1000u)     /* the watchdogs wait this long at most */

extern const struct wvfx_desc clone_long_block;

/* the capture `dev` (size bytes) played over in[0..n) into out, `latency` samples late */
static int device(const uint8_t *dev, uint32_t size, const float *in, float *out, uint32_t n, uint32_t latency)
{
    float *state = capture_buffer((clone_long_block.state_size + 3u) / 4u + 2u);
    if (!state)
        return -1;
    void *st = (void *)(((uintptr_t)state + 7u) & ~(uintptr_t)7u);
    struct wvfx_env env;
    memset(&env, 0, sizeof env);
    env.data = dev;
    env.data_size = size;
    float knobs[16];
    for (int k = 0; k < 16; k++)
        knobs[k] = 50.0f;
    clone_long_block.init(st, 0, &env, knobs);
    static float io[2 * 64] SDRAM_BSS;
    for (uint32_t k = 0; k < latency && k < n; k++)
        out[k] = 0.0f;
    for (uint32_t t = 0; t < n; t += 64) {
        for (int k = 0; k < 64; k++)
            io[2 * k] = io[2 * k + 1] = t + k < n ? in[t + k] : 0.0f;
        struct wvfx_io w;
        memset(&w, 0, sizeof w);
        w.frames = 64;
        w.io = io;
        w.knobs = knobs;
        w.enabled = 1;
        clone_long_block.process(st, &w);
        for (int k = 0; k < 64; k++)
            if (t + k + latency < n)
                out[t + k + latency] = io[2 * k];
    }
    return 0;
}

/* ---- 0x1F00002D a device through FX SEND -> FX RETURN (development: the PC fetches the recording)
 *   {u32 0, f32 level, u32 type} record: the test signal (the chain's scale) out of FX SEND, the return recorded
 *       -> {u32 "CPR1", i32 result (0, -1 refused, enum capture_status), u32 return peak (word), u32 ms, u32 frames}
 *   {u32 1, u32 first, u32 count <= REC_CHUNK} -> the recording's floats [first, first + count)
 *   {u32 2} the looper's buffer back -> {u32 "CPR1", 0}
 *   {u32 3, u32 first, u32 count <= REC_CHUNK, f32[count]} audio of the PC's (the chain's scale) to send instead
 *       -> {u32 "CPR1", 0 or -1}
 *   {u32 4, u32 frames} that audio out of FX SEND, the return recorded -> as op 0
 * A recording stays in the looper's buffer (lent until op 2); op 0's test signal is made in the module buffer pool,
 * so the chain is loaded again after it. Op 3's audio takes the buffer's second half.
 *   {u32 5, u32 slot, u32 cab, u32 device latency, u32 device size, name[20], bytes[size] a Clone capture or none}
 *       a whole capture into Clone slot slot (app/capture_job.h; size 0: the device in the FX loop, else the
 *       capture as a virtual device): booked, run by the main loop after the answer -> {u32 "CPR1", 0 or -1}
 *   {u32 6} -> {u32 "CPR1", stage, result, slot, permille, ms, latency, f32 match, peak dB, check before, after,
 *       i32 tuned, u32 hashes[5] (capture_run's)}
 *   {u32 7} cancel -> {u32 "CPR1", 0} */
#define REC_MAGIC   0x31525043u             /* "CPR1" */
#define REC_CHUNK   2048u                   /* 8 KB, WV_CHUNK */
#define REC_WAIT_MS 200000u

static struct { float *base; uint32_t half; float *ret; uint32_t n; int held; } rec_state;

static void put_words(uint8_t *o, const uint32_t *w, int n)
{
    for (int k = 0; k < n; k++)
        for (int b = 0; b < 4; b++)
            o[4 * k + b] = (uint8_t)(w[k] >> (8 * b));
}

static void rec_borrow(void)
{
    if (rec_state.held)
        return;
    uint32_t room;
    rec_state.base = (float *)looper_borrow(&room);
    rec_state.half = room / 8u;
    rec_state.ret = rec_state.base;
    rec_state.n = 0;
    rec_state.held = 1;
    time_delay_ms(5);                       /* the audio block that was running when the looper lent it */
}

/* sent[0..n) out of FX SEND, the return into rec_state.ret; the peak into *peak */
static int rec_run(const float *sent, uint32_t n, uint32_t *peak)
{
    memset(rec_state.ret, 0, n * 4u);
    if (!latency_record_start(sent, rec_state.ret, n))
        return CAPTURE_FAILED;
    uint32_t limit = time_ms() + REC_WAIT_MS;
    while (!latency_record_done(peak)) {
        if ((int32_t)(time_ms() - limit) > 0) {
            latency_record_cancel();
            return CAPTURE_FAILED;
        }
        time_delay_ms(10);
    }
    rec_state.n = n;
    return 0;
}

void msg_waveod_capture_rec(const struct msg *m)
{
    static uint8_t out[REC_CHUNK * 4] SDRAM_BSS;
    uint32_t op = m->len >= 12 ? msg_word(m, 2) : 99u;
    uint32_t w[5] = { REC_MAGIC, (uint32_t)-1 };
    if (op == 6) {
        struct cj_status s;
        capture_job_get(&s);
        union { float f; uint32_t u; } mt = { s.match }, pk = { s.peak_db }, c0 = { s.check_before }, c1 = { s.check_after };
        uint32_t a[17] = { REC_MAGIC, s.stage, s.result, s.slot, s.permille, s.ms, (uint32_t)s.latency, mt.u, pk.u, c0.u,
                           c1.u, (uint32_t)s.tuned, s.hash[0], s.hash[1], s.hash[2], s.hash[3], s.hash[4] };
        put_words(out, a, 17);
        reply(m->cmd, out, 68);
        return;
    }
    if (op == 5 && m->len >= 48) {
        uint32_t size = msg_word(m, 6);
        char name[21];
        for (int i = 0; i < 20; i++)
            name[i] = (char)msg_byte(m, 28u + (uint32_t)i);
        name[20] = 0;
        if (size <= m->len - 48u && !rec_state.held)
            w[1] = (uint32_t)capture_job_start((int)msg_word(m, 3), (int)msg_word(m, 4), name,
                                               size ? m->data + 48 : 0, size, msg_word(m, 5));
    } else if (op == 7) {
        capture_job_cancel();
        w[1] = 0;
    } else if (op == 1) {
        uint32_t first = msg_word(m, 3), count = msg_word(m, 4);
        if (!rec_state.held || m->len < 20 || count > REC_CHUNK || first > rec_state.n || count > rec_state.n - first) {
            reply(m->cmd, 0, 0);
            return;
        }
        memcpy(out, rec_state.ret + first, count * 4u);
        reply(m->cmd, out, count * 4u);
        return;
    }
    if (op == 2) {
        if (rec_state.held)
            looper_return();
        rec_state.held = 0;
        w[1] = 0;
    } else if (op == 3 && m->len >= 20) {
        uint32_t first = msg_word(m, 3), count = msg_word(m, 4);
        rec_borrow();
        if (count <= REC_CHUNK && m->len >= 20 + count * 4u && first <= rec_state.half && count <= rec_state.half - first) {
            memcpy(rec_state.base + rec_state.half + first, m->data + 20, count * 4u);
            w[1] = 0;
        }
    } else if (op == 4 && m->len >= 16 && rec_state.held && msg_word(m, 3) <= rec_state.half) {
        uint32_t n = msg_word(m, 3), t0 = time_ms();
        engine_suspend();
        safety_busy(BUSY_MS);
        w[1] = (uint32_t)rec_run(rec_state.base + rec_state.half, n, &w[2]);
        safety_busy(0);
        engine_resume();
        w[3] = time_ms() - t0;
        w[4] = n;
    } else if (op == 0 && m->len >= 20 && !rec_state.held) {
        union { uint32_t u; float f; } level = { msg_word(m, 3) };
        uint32_t type = msg_word(m, 4);
        if (level.f > 0.0f && level.f < 2.0f) {
            engine_suspend();
            rec_borrow();
            struct capture_region area[1] = { { pools[POOL_BUFFER].mem, pools[POOL_BUFFER].size } };
#if defined(__arm__)
            area[0].size = POOL_BUFFER_FREE_END - pools[POOL_BUFFER].addr;
#endif
            safety_busy(BUSY_MS);
            uint32_t t0 = time_ms();
            int e = rec_state.half * 2u < CAPTURE_FRAMES ? CAPTURE_NO_MEMORY : capture_begin(area, 1);
            float *sent = e ? 0 : capture_buffer(CAPTURE_FRAMES);
            if (!e && !sent)
                e = CAPTURE_NO_MEMORY;
            if (!e) {
                capture_signal(sent, CAPTURE_FRAMES, level.f, (int)type);
                e = rec_run(sent, CAPTURE_FRAMES, &w[2]);
            }
            w[3] = time_ms() - t0;
            w[4] = CAPTURE_FRAMES;
            safety_busy(0);
            rig_rebuild(srv.rig);           /* the test signal was made in the module buffers */
            engine_resume();
            if (e) {
                looper_return();
                rec_state.held = 0;
            }
            w[1] = (uint32_t)e;
        }
    }
    put_words(out, w, 5);
    reply(m->cmd, out, 20);
}
void msg_waveod_capture(const struct msg *m)
{
    static uint8_t out[WORDS * 4 + CAPTURE_BLOB] SDRAM_BSS;
    uint8_t *blob = out + WORDS * 4;
    memset(out, 0, sizeof out);
    uint32_t w[WORDS] = { MAGIC, (uint32_t)-1 };
    w[13] = (uint32_t)-1;
    uint32_t latency = msg_word(m, 2), cab = msg_word(m, 3), type = msg_word(m, 5), size = msg_word(m, 6);
    union { uint32_t u; float f; } level = { msg_word(m, 4) };
    const uint8_t *dev = m->data + 28;
    if (m->len >= 28 && size >= 0x88 && size <= m->len - 28 && latency < 4096 && level.f > 0.0f && level.f < 10.0f) {
        engine_suspend();
        uint32_t room;
        void *lb = looper_borrow(&room);
        time_delay_ms(5);                   /* the audio block that was running when the looper lent it */
        struct capture_region area[2] = { { lb, room }, { pools[POOL_BUFFER].mem, pools[POOL_BUFFER].size } };
#if defined(__arm__)
        area[1].size = POOL_BUFFER_FREE_END - pools[POOL_BUFFER].addr;
#endif
        safety_busy(BUSY_MS);
        uint32_t t0 = time_ms(), t1 = t0, t2 = t0, t3 = t0, t4 = t0;
        uint32_t budget = 0;
        if (m->len >= 28 + size + 4)
            for (int b = 3; b >= 0; b--)
                budget = budget << 8 | dev[size + (uint32_t)b];
        int e = capture_begin(area, 2);
        struct capture_region fast = { pools[POOL_STATE].mem, pools[POOL_STATE].size };
        if (!e)
            capture_fast(&fast);
        float *sent = e ? 0 : capture_buffer(CAPTURE_FRAMES), *ret = e ? 0 : capture_buffer(CAPTURE_FRAMES);
        if (!e && (!sent || !ret))
            e = CAPTURE_NO_MEMORY;
        uint8_t *copy = e ? 0 : (uint8_t *)capture_buffer((size + 3u) / 4u);  /* aligned for the engine's loads */
        if (!e && !copy)
            e = CAPTURE_NO_MEMORY;
        if (!e) {
            memcpy(copy, dev, size);
            capture_signal(sent, CAPTURE_FRAMES, level.f, (int)type);
            t1 = time_ms();
            if (device(copy, size, sent, ret, CAPTURE_FRAMES, latency))
                e = CAPTURE_NO_MEMORY;
            t2 = time_ms();
        }
        if (!e) {
            w[24] = capture_hash(sent, CAPTURE_FRAMES * 4u);
            e = capture_fit(sent, ret, CAPTURE_FRAMES, latency, (int)cab, blob);
            t3 = time_ms();
            w[25] = capture_hash(ret, CAPTURE_FRAMES * 4u);
            w[26] = capture_hash(blob, CAPTURE_BLOB);
            t4 = t3;
            if (!e && budget) {
                struct fit_tune_info ti;
                fit_clock = time_ms;
                w[13] = (uint32_t)capture_tune(sent, ret, CAPTURE_FRAMES, latency, (int)cab, (int)budget, blob, &ti);
                w[14] = (uint32_t)ti.evals;
                w[16] = ti.ms_delay;
                w[17] = ti.ms_model;
                w[18] = ti.ms_play;
                w[19] = ti.ms_corr;
                w[20] = ti.ms_solve;
                w[21] = ti.ms_check;
                w[27] = (uint32_t)ti.delay;
                union { float f; uint32_t u; } sc = { (float)ti.start };
                w[28] = sc.u;
                sc.f = (float)ti.end;
                w[29] = sc.u;
                w[30] = ti.ms_fir;
                w[31] = ti.ms_nl;
                t4 = time_ms();
            }
        }
        struct capture_stats s;
        capture_get_stats(&s);
        safety_busy(0);
        looper_return();
        rig_rebuild(srv.rig);               /* the module buffers were the heap: everything loaded again */
        engine_resume();
        w[1] = (uint32_t)e;
        w[2] = t1 - t0;
        w[3] = t2 - t1;
        w[4] = t3 - t2;
        w[5] = s.heap_size;
        w[6] = s.heap_peak;
        w[7] = s.heap_live;
        w[8] = s.allocs;
        w[9] = s.frees;
        w[10] = s.status;
        w[11] = s.unused;
        w[12] = CAPTURE_BLOB;
        w[22] = s.fast_size;
        w[23] = s.fast_peak;
        w[15] = t4 - t3;
    }
    for (uint32_t k = 0; k < WORDS; k++)
        for (int b = 0; b < 4; b++)
            out[4 * k + b] = (uint8_t)(w[k] >> (8 * b));
    reply(m->cmd, out, sizeof out);
}
