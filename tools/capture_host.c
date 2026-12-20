/*
 * The capture analysis (src/capture/capture.c) on a 32-bit PC: the same source the firmware links, so a run here is
 * the pedal's run (the same allocations in the same order) bar float library differences. Build (tools/wvbuild.py
 * has no rule for it: the translation needs 32-bit addresses):
 *
 *   zig cc -target x86-windows-gnu -O2 -DWAVEOD_HOST -ffp-contract=off -msse2 -mfpmath=sse -fno-strict-aliasing
 *          -I src tools/capture_host.c -o out/capture_host.exe
 *
 *   capture_host signal TYPE LEVEL OUT.f32               the test signal (CAPTURE_FRAMES samples)
 *   capture_host fit SENT.f32 RET.f32 LATENCY CAB OUT.tone [--pedal]
 *
 * --pedal: the heap is the pedal's areas at their sizes (the looper buffer, the module buffer pool and the SDRAM
 * after it); without, one area of 64 MB. Prints the status, the heap's peak and the time.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define CAPTURE_NO_MEMORY_TRAP() (fprintf(stderr, "capture heap: out of memory for %u bytes (live %u)\n", n, st.heap_live), dump_heap(), exit(5), 0)
static void dump_heap(void);
#define CAPTURE_GUARD_REPORT(i, n, k) fprintf(stderr, "overrun: allocation %u of %u bytes, written %u past its end\n", (i), (n), (k))
#include "capture/capture.c"
#include "blocks/clone/clone.c"

/* the pedal's areas (board/qme200/qme200.ld, engine/pools.c): the looper buffer (.looper, 15.1 MB in the firmware's map), the module buffer pool 0x81321000 and the
   unused SDRAM after it to the frame buffers at 0x81F00000 */
#define PEDAL_LOOPER  0x00F14000u
#define PEDAL_POOL    (0x81F00000u - 0x81321000u)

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
    int pedal = argc > 7 && !strcmp(argv[7], "--pedal");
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
        fprintf(stderr, "fit -> %d (status %u, uncovered %06x); %.1f s; heap %u bytes in %s, peak %u, live %u, "
                "%u allocations, %u frees\n", e, t.status, t.uncovered, (double)(clock() - c0) / CLOCKS_PER_SEC,
                t.heap_size, pedal ? "the pedal's areas" : "one area", t.heap_peak, t.heap_live, t.allocs, t.frees);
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