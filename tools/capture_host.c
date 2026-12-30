/*
 * The capture analysis (src/capture) on a PC: the same source the firmware links, so a run here gives the pedal's
 * capture bit for bit (tools/capture_rw.py checks it against reference records; tools/capture_test.py against the
 * pedal). Build (32- or 64-bit; -ffp-contract=off matters: no fused multiply-adds, as on the pedal):
 *
 *   zig cc -target x86-windows-gnu -O2 -DWAVEOD_HOST -ffp-contract=off -msse2 -mfpmath=sse -fno-strict-aliasing
 *          -I src tools/capture_host.c src/blocks/clone/clone_fast.c -o out/capture_host.exe
 *
 * (clone_fast.c apart: the tuning plays the clone with its code, and its names clash with clone.c's, included here)
 *
 *   capture_host signal TYPE LEVEL OUT.f32               the test signal (CAPTURE_FRAMES samples)
 *   capture_host device CAPTURE IN.f32 LATENCY OUT.f32   IN played through a Clone capture, LATENCY samples late
 *   capture_host fit SENT.f32 RET.f32 LATENCY CAB OUT.tone [--pedal] [--tune BUDGET]   (--tune: then fit_tune)
 *   capture_host seq ...                                 several runs in one process (see below)
 *   capture_host latency SENT.f32 RET.f32               capture_latency: the lag and the match
 *   capture_host slot CAPTURE OUT                        capture_slot: the Clone slot for an analysis' capture
 *   capture_host run DEVICE LATENCY CAB BUDGET OUT.slot [--pedal]   capture_run with a Clone capture as the device
 *
 * --pedal: the heap is the pedal's areas at their sizes (the looper buffer, the module buffer pool and the SDRAM
 * after it); without, one area of 64 MB. Prints the result, the fit's status, the heap's peak and the time.
 */#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define CAPTURE_NO_MEMORY_TRAP() (fprintf(stderr, "capture heap: out of memory for %u bytes (live %u)\n", n, st.heap_live), dump_heap(), exit(5), 0)
static void dump_heap(void);
#define CAPTURE_GUARD_REPORT(i, n, k) fprintf(stderr, "overrun: allocation %u of %u bytes, written %u past its end\n", (i), (n), (k))
#include "capture/capture.c"
#include "capture/fit.c"
#include "capture/fit_dsp.c"
#include "capture/fit_fft.c"
#include "capture/fit_match.c"
#include "capture/fit_math.c"
#include "capture/fit_model.c"
#include "capture/fit_ramp.c"
#include "capture/fit_refine.c"
#include "capture/fit_signal.c"
#include "capture/fit_smooth.c"
#include "capture/fit_spectrum.c"
#include "capture/fit_tune.c"
#include "capture/capture_run.c"
#include "blocks/clone/clone.c"

/* the pedal's areas (board/qme200/qme200.ld, engine/pools.c): the looper buffer (.looper, 15.1 MB in the firmware's map), the module buffer pool 0x81321000 and the
   unused SDRAM after it to the room of a module's editor at 0x81EF8000 (POOL_BUFFER_FREE_END) */
#define PEDAL_LOOPER  0x00F14000u
#define PEDAL_POOL    (0x81EF8000u - 0x81321000u)
#define PEDAL_STATE   0x00044000u

static uint32_t host_ms(void) { return (uint32_t)((double)clock() * 1000.0 / CLOCKS_PER_SEC); }

static float *readf(const char *fn, uint32_t *n)
{
    FILE *f = fopen(fn, "rb");
    if (!f) {
        perror(fn);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    *n = (uint32_t)(ftell(f) / 4);
    fseek(f, 0, SEEK_SET);
    float *p = malloc(*n * 4u + 16);
    if (fread(p, 4, *n, f) != *n)
        exit(1);
    fclose(f);
    return p;
}

int main(int argc, char **argv)
{
    int pedal = 0, tune = 0;
    for (int a = 7; a < argc; a++) {
        if (!strcmp(argv[a], "--pedal"))
            pedal = 1;
        else if (!strcmp(argv[a], "--tune") && a + 1 < argc)
            tune = atoi(argv[++a]);
    }
    struct capture_region r[2];
    int nr;
    if (pedal) {
        r[0].size = PEDAL_LOOPER;
        r[1].size = PEDAL_POOL;
        nr = 2;
    } else {
        r[0].size = 64u << 20;
        nr = 1;
    }
    for (int k = 0; k < nr; k++)
        if (!(r[k].base = malloc(r[k].size))) {
            fprintf(stderr, "no memory\n");
            return 1;
        }
    if (capture_begin(r, nr) != CAPTURE_OK) {
        fprintf(stderr, "capture_begin: no memory\n");
        return 1;
    }
    if (pedal) {                        /* the module state pool (engine/pools.c), the fast area on the pedal */
        static uint8_t state_pool[PEDAL_STATE];
        struct capture_region fr = { state_pool, PEDAL_STATE };
        capture_fast(&fr);
    }
    if (argc > 3 && !strcmp(argv[1], "latency")) {
        uint32_t ns, nr2;
        float *s = readf(argv[2], &ns), *rt = readf(argv[3], &nr2), m;
        int lag = capture_latency(s, rt, ns < nr2 ? ns : nr2, &m);
        printf("latency %d match %.4f\n", lag, (double)m);
        return 0;
    }
    if (argc > 3 && !strcmp(argv[1], "slot")) {
        static uint8_t blob[CAPTURE_BLOB], slot[CAPTURE_SLOT];
        FILE *f = fopen(argv[2], "rb");
        if (!f) {
            perror(argv[2]);
            return 1;
        }
        size_t got = fread(blob, 1, sizeof blob, f);
        fclose(f);
        if (got < 0x88 || capture_slot(blob, slot)) {
            fprintf(stderr, "not a capture\n");
            return 2;
        }
        FILE *o = fopen(argv[3], "wb");
        fwrite(slot, 1, sizeof slot, o);
        fclose(o);
        return 0;
    }
    if (argc > 6 && !strcmp(argv[1], "run")) {
        static uint8_t dev[0x4000];
        FILE *f = fopen(argv[2], "rb");
        if (!f) {
            perror(argv[2]);
            return 1;
        }
        static struct capture_run cr;
        cr.dev = dev;
        cr.dev_size = (uint32_t)fread(dev, 1, sizeof dev, f);
        fclose(f);
        cr.dev_latency = (uint32_t)atoi(argv[3]);
        cr.cab = atoi(argv[4]);
        cr.budget = atoi(argv[5]);
        clock_t c0 = clock();
        int e = capture_run(&cr);
        printf("run: result %d, latency %d match %.4f, tuned %d (%d scores, %.2f -> %.2f dB, delay %d), %.1f s\n", e,
               cr.latency, (double)cr.match, cr.tuned, cr.tune.evals, cr.tune.start, cr.tune.end, cr.tune.delay,
               (double)(clock() - c0) / CLOCKS_PER_SEC);
        printf("hashes: sent %08x ret %08x analysis %08x tuned %08x slot %08x\n", cr.hash[0], cr.hash[1], cr.hash[2],
               cr.hash[3], cr.hash[4]);
        if (!e) {
            FILE *o = fopen(argv[6], "wb");
            fwrite(cr.slot, 1, sizeof cr.slot, o);
            fclose(o);
        }
        return e;
    }
    if (argc > 4 && !strcmp(argv[1], "signal")) {
        float *s = capture_buffer(CAPTURE_FRAMES);
        capture_signal(s, CAPTURE_FRAMES, (float)atof(argv[3]), atoi(argv[2]));
        FILE *o = fopen(argv[4], "wb");
        fwrite(s, 4, CAPTURE_FRAMES, o);
        fclose(o);
        return 0;
    }
    if (argc > 5 && !strcmp(argv[1], "device")) {     /* device CAPTURE IN.f32 LATENCY OUT.f32: as the pedal's test */
        static uint8_t dev[0x4000];
        FILE *f = fopen(argv[2], "rb");
        if (!f) {
            perror(argv[2]);
            return 1;
        }
        uint32_t size = (uint32_t)fread(dev, 1, sizeof dev, f);
        fclose(f);
        uint32_t n;
        float *x = readf(argv[3], &n), *y = calloc(n + 64, 4);
        uint32_t lat = (uint32_t)atoi(argv[4]);
        void *st = calloc(1, clone_long_block.state_size + 16);
        struct wvfx_env env;
        memset(&env, 0, sizeof env);
        env.data = dev;
        env.data_size = size;
        float knobs[16], io[128];
        for (int k = 0; k < 16; k++)
            knobs[k] = 50.0f;
        clone_long_block.init(st, 0, &env, knobs);
        for (uint32_t t = 0; t < n; t += 64) {
            for (int k = 0; k < 64; k++)
                io[2 * k] = io[2 * k + 1] = t + k < n ? x[t + k] : 0.0f;
            struct wvfx_io w;
            memset(&w, 0, sizeof w);
            w.frames = 64;
            w.io = io;
            w.knobs = knobs;
            w.enabled = 1;
            clone_long_block.process(st, &w);
            for (int k = 0; k < 64; k++)
                if (t + k + lat < n)
                    y[t + k + lat] = io[2 * k];
        }
        FILE *o = fopen(argv[5], "wb");
        fwrite(y, 4, n, o);
        fclose(o);
        return 0;
    }
    if (argc > 8 && !strcmp(argv[1], "seq")) {
        /* seq RET1.f32 LAT1 CAB1 RET2.f32 LAT2 CAB2 OUTDIR: several runs on one heap, as the pedal may make them: the
           signal (type 0, level 3.75) made in place and fitted against RET1, a second fit against RET2 with that
           signal copied to new buffers, then the signals of type 1 and 0 at level 1 again. Writes OUTDIR/seq_sent0.f32,
           seq_fit1.tone, seq_fit2.tone, seq_sig1.f32, seq_sig0.f32 */
        char fn[1024];
        static uint8_t out[CAPTURE_BLOB];
        uint32_t n = CAPTURE_FRAMES, n1, n2;
        float *r1 = readf(argv[2], &n1), *r2 = readf(argv[5], &n2);
        float *sent = capture_buffer(n), *ret = capture_buffer(n);
        capture_signal(sent, n, 3.75f, 0);
        snprintf(fn, sizeof fn, "%s/seq_sent0.f32", argv[8]);
        FILE *o = fopen(fn, "wb");
        fwrite(sent, 4, n, o);
        fclose(o);
        memcpy(ret, r1, (n1 < n ? n1 : n) * 4u);
        int e1 = capture_fit(sent, ret, n1 < n ? n1 : n, (uint32_t)atoi(argv[3]), atoi(argv[4]), out);
        snprintf(fn, sizeof fn, "%s/seq_fit1.tone", argv[8]);
        o = fopen(fn, "wb");
        fwrite(out, 1, CAPTURE_BLOB, o);
        fclose(o);
        float *sent2 = capture_buffer(n), *ret2 = capture_buffer(n);
        capture_signal(sent2, n, 3.75f, 0);
        memcpy(ret2, r2, (n2 < n ? n2 : n) * 4u);
        memset(out, 0, sizeof out);
        int e2 = capture_fit(sent2, ret2, n2 < n ? n2 : n, (uint32_t)atoi(argv[6]), atoi(argv[7]), out);
        snprintf(fn, sizeof fn, "%s/seq_fit2.tone", argv[8]);
        o = fopen(fn, "wb");
        fwrite(out, 1, CAPTURE_BLOB, o);
        fclose(o);
        for (int type = 1; type >= 0; type--) {
            capture_signal(sent, n, 1.0f, type);
            snprintf(fn, sizeof fn, "%s/seq_sig%d.f32", argv[8], type);
            o = fopen(fn, "wb");
            fwrite(sent, 4, n, o);
            fclose(o);
        }
        fprintf(stderr, "seq -> %d %d\n", e1, e2);
        return 0;
    }
    if (argc > 6 && !strcmp(argv[1], "fit")) {
        uint32_t ns, nr2;
        float *s0 = readf(argv[2], &ns), *r0 = readf(argv[3], &nr2);
        uint32_t n = ns < nr2 ? ns : nr2;
        float *s = capture_buffer(n), *rt = capture_buffer(n);
        if (!s || !rt) {
            fprintf(stderr, "no room for the signals\n");
            return 1;
        }
        memcpy(s, s0, n * 4u);
        memcpy(rt, r0, n * 4u);
        static uint8_t out[CAPTURE_BLOB];
        clock_t c0 = clock();
        int e = capture_fit(s, rt, n, (uint32_t)atoi(argv[4]), atoi(argv[5]), out);
        struct capture_stats t;
        capture_get_stats(&t);
        fprintf(stderr, "fit -> %d (status %u); %.1f s; heap %u bytes in %s, peak %u, live %u, "
                "%u allocations, %u frees\n", e, t.status, (double)(clock() - c0) / CLOCKS_PER_SEC,
                t.heap_size, pedal ? "the pedal's areas" : "one area", t.heap_peak, t.heap_live, t.allocs, t.frees);
        fprintf(stderr, "hashes: sent %08x, ret after the fit %08x, analysis %08x; fast area peak %u of %u\n",
                capture_hash(s, n * 4u), capture_hash(rt, n * 4u), capture_hash(out, CAPTURE_BLOB), t.fast_peak, t.fast_size);
        if (tune > 0 && e == CAPTURE_OK) {
            struct fit_tune_info ti;
            fit_clock = host_ms;
            c0 = clock();
            int s2 = capture_tune(s, rt, n, (uint32_t)atoi(argv[4]), atoi(argv[5]), tune, out, &ti);
            capture_get_stats(&t);
            fprintf(stderr, "tune -> %d; %.1f s; %d scores, delay %d, score %.2f -> %.2f dB, check %.2f -> %.2f dB; "
                    "low-pass %.0f Hz Q %.2f, gain %.3f; heap peak %u, live %u\n", s2, (double)(clock() - c0) / CLOCKS_PER_SEC,
                    ti.evals, ti.delay, ti.start, ti.end, ti.check_before, ti.check_after, (double)ti.lowpass_hz,
                    (double)ti.lowpass_q, (double)ti.gain, t.heap_peak, t.heap_live);
            fprintf(stderr, "  tuning: delay %d, start %.9g, end %.9g, tuned %08x; fast area peak %u\n", ti.delay, ti.start,
                    ti.end, capture_hash(out, CAPTURE_BLOB), t.fast_peak);
            fprintf(stderr, "  bands:");
            for (int b = 0; b < 14; b++)
                fprintf(stderr, " %.1f", (double)ti.gain_db[b]);
            fprintf(stderr, "\n  ms: delay search %u, clones %u, playing %u, correlations %u, Levinson %u, check %u; FIR A %u, saturator %u\n", ti.ms_delay,
                    ti.ms_model, ti.ms_play, ti.ms_corr, ti.ms_solve, ti.ms_check, ti.ms_fir, ti.ms_nl);
        }
        FILE *o = fopen(argv[6], "wb");
        fwrite(out, 1, CAPTURE_BLOB, o);
        fclose(o);
        return e;
    }
    fprintf(stderr, "usage: see the header\n");
    return 2;
}

static void dump_heap(void)
{
    for (int a = 0; a < areas; a++) {
        uint8_t *end = (uint8_t *)area[a].base + area[a].size;
        unsigned nfree = 0, big = 0, used = 0;
        for (struct blk *b = area[a].base; (uint8_t *)b < end; b = next_blk(b)) {
            if (b->used) used += b->size; else { nfree++; if (b->size > big) big = b->size; }
            if (b->size >= 1u << 20) fprintf(stderr, "  area %d +%08x %s %u\n", a, (unsigned)((uint8_t *)b - (uint8_t *)area[a].base), b->used ? "used" : "free", b->size);
        }
        fprintf(stderr, "area %d: %u bytes, used %u, %u free blocks, largest %u\n", a, area[a].size, used, nfree, big);
    }
}