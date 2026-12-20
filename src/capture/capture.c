/*
 * Capture analysis (capture/capture.h, docs/capture.md): the translated generator and fit (capture/fit_gen.inc,
 * made by the research tree's tc_fw.py) on the capture heap, which this file keeps.
 *
 * The heap: the caller's areas, each a run of blocks with a 16-byte header (size, in use); an allocation takes the
 * smallest free block it fits in, over all areas (best fit), and is zeroed as the original's allocator does; a free
 * block merges with the free ones beside it. 16-byte alignment keeps every address what the translation needs (its
 * paired loads take the address mod 8). The analysis frees all but what it returns; at most 3.7 MB of its own are in
 * use at once (tools/capture_host.c prints the figure for a run).
 *
 * The translation's writable data (seg<k>, 0.6 MB, nearly all zeros) is set up from its non-zero runs before each
 * call, so the fit starts from the state the original's did, whatever the signal's generation left.
 *
 * Built for the firmware (code and constants in SDRAM: main-loop code, run once in a while) and for a 32-bit PC
 * (tools/capture_host.c): the translation keeps addresses in 32-bit words.
 */
#include <stdint.h>
#include "capture/capture.h"
#include "platform/sdram_code.h"

static uint32_t uncovered;
#define ICALL_FAIL(pc) (uncovered = (pc))
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include "capture/xlat.h"
#include "capture/xlat_math.h"
#pragma clang diagnostic pop

/* the math the translation calls: the original's own library is not translated */
float n_expf(float a) { return m_exp(a); }
float n_powf(float a, float b) { return m_pow(a, b); }
float n_sinf(float a) { return m_sin(a); }
float n_cosf(float a) { return m_cos(a); }
float n_tanf(float a) { return m_tan(a); }
float n_log10f(float a) { return m_log10(a); }
float n_atan2f(float a, float b) { return m_atan2(a, b); }

struct xlat_seg {
    u32 **p;
    u32 bytes;
    const u32 *vals, *runs;     /* the initial image: values of runs (offset, count in words) */
    u32 nruns;
};
static void n_free(u32 p);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"     /* generated code: registers set and never read, and so on */
#ifdef CAPTURE_GEN_INC                  /* the rewrite's harness (tools/capture_rw.py): the translation less what fit_rw.h has */
#include CAPTURE_GEN_INC
#else
#include "capture/fit_gen.inc"
#endif
#pragma clang diagnostic pop

/* ------------------------------------------------------------------ the heap */

struct blk {
    uint32_t size;              /* with this header */
    uint32_t used;
    uint32_t pad[2];
};

static struct capture_region area[CAPTURE_REGIONS];
static int areas;
static struct capture_stats st;

#ifndef CAPTURE_NO_MEMORY_TRAP
#define CAPTURE_NO_MEMORY_TRAP() __builtin_trap()
#endif

static struct blk *next_blk(struct blk *b) { return (struct blk *)((uint8_t *)b + b->size); }

#ifdef CAPTURE_GUARD                    /* tools/capture_host.c: bytes after each allocation, checked at its free */
#define GUARD CAPTURE_GUARD
#else
#define GUARD 0
#endif

static void *heap_alloc(uint32_t n)
{
    n += GUARD;
    uint32_t need = ((n + 15u) & ~15u) + (uint32_t)sizeof(struct blk);
    struct blk *best = 0;
    for (int a = 0; a < areas; a++) {
        uint8_t *end = (uint8_t *)area[a].base + area[a].size;
        for (struct blk *b = area[a].base; (uint8_t *)b < end; b = next_blk(b))
            if (!b->used && b->size >= need && (!best || b->size < best->size))
                best = b;
    }
    if (!best)
        return 0;
    if (best->size - need >= 2 * sizeof(struct blk)) {
        struct blk *rest = (struct blk *)((uint8_t *)best + need);
        rest->size = best->size - need;
        rest->used = 0;
        best->size = need;
    }
    best->used = 1;
    st.heap_live += best->size;
    if (st.heap_live > st.heap_peak)
        st.heap_peak = st.heap_live;
    st.allocs++;
    uint8_t *p = (uint8_t *)(best + 1);
    for (uint32_t k = 0; k < n; k++)
        p[k] = 0;
#if GUARD
    best->pad[0] = n - GUARD;
    best->pad[1] = st.allocs;
    for (uint32_t k = n - GUARD; k < n; k++)
        p[k] = 0xA5;
#endif
    return p;
}

static void heap_free(void *p)
{
    if (!p)
        return;
    struct blk *f = (struct blk *)p - 1;
#if GUARD
    for (uint32_t k = 0; k < GUARD; k++)
        if (((uint8_t *)p)[f->pad[0] + k] != 0xA5) {
            CAPTURE_GUARD_REPORT(f->pad[1], f->pad[0], k);
            break;
        }
#endif
    f->used = 0;
    st.heap_live -= f->size;
    st.frees++;
    for (int a = 0; a < areas; a++) {
        uint8_t *end = (uint8_t *)area[a].base + area[a].size;
        if ((uint8_t *)f < (uint8_t *)area[a].base || (uint8_t *)f >= end)
            continue;
        for (struct blk *b = area[a].base; (uint8_t *)b < end; b = next_blk(b))
            while (!b->used && (uint8_t *)next_blk(b) < end && !next_blk(b)->used)
                b->size += next_blk(b)->size;
    }
}

u32 n_malloc(u32 n)
{
    void *p = heap_alloc(n);
    if (!p)
        CAPTURE_NO_MEMORY_TRAP();          /* never on the areas the pedal gives (tools/capture_host.c --pedal) */
    return (u32)(uintptr_t)p;
}

static void n_free(u32 p) { heap_free((void *)(uintptr_t)p); }

/* ------------------------------------------------------------------ the translation's state */

#define STACK_BYTES 0x40000u            /* the original's stack, as the PC host gives it */
static u32 stack_top;

static void segs_reset(void)
{
    for (unsigned k = 0; k < sizeof xlat_segs / sizeof xlat_segs[0]; k++) {
        const struct xlat_seg *s = &xlat_segs[k];
        u32 *w = *s->p;
        for (u32 i = 0; i < s->bytes / 4; i++)
            w[i] = 0;
        const u32 *v = s->vals;
        for (u32 r = 0; r < s->nruns; r++)
            for (u32 i = 0; i < s->runs[2 * r + 1]; i++)
                w[s->runs[2 * r] + i] = *v++;
    }
}

int capture_begin(const struct capture_region *in, int n)
{
    st = (struct capture_stats){ 0 };
    uncovered = 0;
    areas = 0;
    for (int a = 0; a < n && areas < CAPTURE_REGIONS; a++) {
        uintptr_t lo = ((uintptr_t)in[a].base + 15u) & ~(uintptr_t)15u;
        uintptr_t hi = ((uintptr_t)in[a].base + in[a].size) & ~(uintptr_t)15u;
        if (hi <= lo + 2 * sizeof(struct blk))
            continue;
        area[areas].base = (void *)lo;
        area[areas].size = (uint32_t)(hi - lo);
        struct blk *b = area[areas].base;
        b->size = area[areas].size;
        b->used = 0;
        st.heap_size += area[areas].size;
        areas++;
    }
    for (unsigned k = 0; k < sizeof xlat_segs / sizeof xlat_segs[0]; k++)
        if (!(*xlat_segs[k].p = heap_alloc(xlat_segs[k].bytes)))
            return CAPTURE_NO_MEMORY;
    uint8_t *stack = heap_alloc(STACK_BYTES);
    double *fft = heap_alloc(2 * XLAT_FFT_MAX * sizeof(double));
    double *tw = heap_alloc(XLAT_FFT_MAX * sizeof(double));
    if (!stack || !fft || !tw)
        return CAPTURE_NO_MEMORY;
    stack_top = (u32)((uintptr_t)(stack + STACK_BYTES - 64) & ~(uintptr_t)15u);    /* the arguments go above it */
    xlat_fft_re = fft;
    xlat_fft_im = fft + XLAT_FFT_MAX;
    xlat_twiddles(tw, tw + XLAT_FFT_MAX / 2);
    xlat_tw_c = tw;
    xlat_tw_s = tw + XLAT_FFT_MAX / 2;
    segs_reset();
    return CAPTURE_OK;
}

float *capture_buffer(uint32_t frames)
{
    return heap_alloc(frames * (uint32_t)sizeof(float));
}

void capture_signal(float *dst, uint32_t n, float level, int type)
{
    segs_reset();
    for (uint32_t t = 0; t < n; t++)
        dst[t] = level * U2F(XLAT_GEN(type ? 1u : 0u, F2U((float)t), F2U((float)CAPTURE_RATE), stack_top));
}

static uint32_t word_at(const uint8_t *b, uint32_t o)
{
    return (uint32_t)b[o] | (uint32_t)b[o + 1] << 8 | (uint32_t)b[o + 2] << 16 | (uint32_t)b[o + 3] << 24;
}

/* the capture's numbers all finite: the two IIRs' 10 doubles at 0x18, then floats (the saturation, the IRs; the
   lengths at 0x78 are small integers, which read as finite floats) */
static int finite_all(const uint8_t *b)
{
    for (uint32_t o = 0x18; o < 0x68; o += 8)
        if ((word_at(b, o + 4) & 0x7ff00000u) == 0x7ff00000u)
            return 0;
    for (uint32_t o = 0x68; o + 4 <= CAPTURE_BLOB; o += 4)
        if ((word_at(b, o) & 0x7f800000u) == 0x7f800000u)
            return 0;
    return 1;
}

int capture_fit(const float *sent, const float *ret, uint32_t n, uint32_t latency, int cab, uint8_t *out)
{
    uint8_t *blob = heap_alloc(CAPTURE_BLOB + 64);
    uint8_t *en = heap_alloc(16), *status = heap_alloc(16);
    if (!blob || !en || !status)
        return CAPTURE_NO_MEMORY;
    segs_reset();
    uncovered = 0;
    for (uint32_t k = 0; k < CAPTURE_BLOB; k++)
        blob[k] = out[k];
    *en = 1;
    u32 *args = (u32 *)(uintptr_t)stack_top;
    args[1] = latency;
    args[2] = CAPTURE_RATE;
    args[3] = cab ? 0u : 1u;
    args[4] = (u32)(uintptr_t)blob;
    args[5] = (u32)(uintptr_t)en;
    args[6] = (u32)(uintptr_t)status;
    XLAT_FIT((u32)(uintptr_t)sent, (u32)(uintptr_t)ret, n, stack_top);
    st.status = ld4((u32)(uintptr_t)status);
    st.uncovered = uncovered;
    for (uint32_t k = 0; k < CAPTURE_BLOB; k++)
        out[k] = blob[k];
    heap_free(status);
    heap_free(en);
    heap_free(blob);
    if (uncovered)
        return CAPTURE_UNCOVERED;
    if (st.status || !finite_all(out))
        return CAPTURE_FAILED;
    return CAPTURE_OK;
}

void capture_get_stats(struct capture_stats *s)
{
    *s = st;
}

#ifdef CAPTURE_GEN_INC
#include "capture/fit_rw.h"            /* the functions rewritten so far, in place of their translation */
#endif