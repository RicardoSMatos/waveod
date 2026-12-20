/*
 * Capture analysis (capture/capture.h, docs/capture.md): the capture heap, on which the test signal and the fit
 * (capture/fit.h) run.
 *
 * The heap: the caller's areas, each a run of blocks with a 16-byte header (size, in use); an allocation takes the
 * smallest free block it fits in, over all areas (best fit), and is zeroed; a free block merges with the free ones
 * beside it. Blocks are 16-byte aligned. The analysis frees all it takes; at most 3.7 MB are in use at once
 * (tools/capture_host.c prints the figure for a run).
 *
 * Built for the firmware (code and constants in SDRAM: main-loop code, run once in a while) and for a PC
 * (tools/capture_host.c, 32- or 64-bit).
 */
#include <stdint.h>
#include <string.h>
#include "capture/capture.h"
#include "capture/fit.h"
#include "capture/fit_math.h"
#include "platform/sdram_code.h"

/* ------------------------------------------------------------------ the heap */

struct blk {
    uint32_t size;              /* with this header */
    uint32_t used;
    uint32_t pad[2];
};

/* the caller's areas, then (at index CAPTURE_REGIONS) the fast one, which only fit_alloc_fast takes from */
static struct capture_region area[CAPTURE_REGIONS + 1];
static int areas, fast;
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

/* tools/capture_rw.py's check that the analysis reads no memory it did not write: 1 fills the areas and every freed
   block with a NaN pattern (an allocation still zeroed), 2 also gives allocations the pattern instead of zeros */
#ifndef CAPTURE_POISON
#define CAPTURE_POISON 0
#endif
#if CAPTURE_POISON
static void poison(void *p, uint32_t bytes)
{
    uint32_t *w = p;
    for (uint32_t k = 0; k < bytes / 4u; k++)
        w[k] = 0x7FF8A5A5u;             /* a NaN as a float and as a double's either word */
}
#endif

/* the best fit for n bytes in areas a0 .. a1 - 1 */
static void *heap_alloc_in(int a0, int a1, uint32_t n)
{
    n += GUARD;
    uint32_t need = ((n + 15u) & ~15u) + (uint32_t)sizeof(struct blk);
    struct blk *best = 0;
    for (int a = a0; a < a1; a++) {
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
    if (a0 < CAPTURE_REGIONS) {             /* the fast area's figures apart: the heap's stay the caller's areas' */
        st.heap_live += best->size;
        if (st.heap_live > st.heap_peak)
            st.heap_peak = st.heap_live;
    } else {
        st.fast_live += best->size;
        if (st.fast_live > st.fast_peak)
            st.fast_peak = st.fast_live;
    }
    st.allocs++;
    uint8_t *p = (uint8_t *)(best + 1);
#if CAPTURE_POISON == 2
    poison(p, best->size - (uint32_t)sizeof(struct blk));
#else
    for (uint32_t k = 0; k < n; k++)
        p[k] = 0;
#endif
#if GUARD
    best->pad[0] = n - GUARD;
    best->pad[1] = st.allocs;
    for (uint32_t k = n - GUARD; k < n; k++)
        p[k] = 0xA5;
#endif
    return p;
}

static void *heap_alloc(uint32_t n) { return heap_alloc_in(0, areas, n); }

/* the area that holds p: the caller's (0 .. areas - 1) or the fast one; -1 if none */
static int area_of(const void *p)
{
    for (int a = 0; a <= CAPTURE_REGIONS; a++) {
        if (a >= areas && a < CAPTURE_REGIONS)
            continue;
        if (a == CAPTURE_REGIONS && !fast)
            break;
        if ((const uint8_t *)p >= (uint8_t *)area[a].base && (const uint8_t *)p < (uint8_t *)area[a].base + area[a].size)
            return a;
    }
    return -1;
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
#if CAPTURE_POISON
    poison(p, f->size - (uint32_t)sizeof(struct blk));
#endif
    f->used = 0;
    st.frees++;
    int a = area_of(f);
    if (a < 0)
        return;
    if (a < CAPTURE_REGIONS)
        st.heap_live -= f->size;
    else
        st.fast_live -= f->size;
    uint8_t *end = (uint8_t *)area[a].base + area[a].size;
    for (struct blk *b = area[a].base; (uint8_t *)b < end; b = next_blk(b))
        while (!b->used && (uint8_t *)next_blk(b) < end && !next_blk(b)->used)
            b->size += next_blk(b)->size;
}

/* allocations up to this size try the fast area first: the analysis' spectra, windows and vectors, gone over again
   and again (the signals, megabytes, stay in the caller's areas) */
#define FAST_SMALL (16u << 10)

/* the analysis' memory (capture/fit.h): it does not cope with an allocation failing, so none may */
void *fit_alloc(uint32_t n)
{
    void *p = fast && n <= FAST_SMALL ? heap_alloc_in(CAPTURE_REGIONS, CAPTURE_REGIONS + 1, n) : 0;
    if (p)
        return p;
    p = heap_alloc(n);
    if (!p)
        CAPTURE_NO_MEMORY_TRAP();          /* never on the areas the pedal gives (tools/capture_host.c --pedal) */
    return p;
}

/* the hot work arrays: from the fast area when it has room, else as fit_alloc (the result is the same either way) */
void *fit_alloc_fast(uint32_t n)
{
    void *p = fast ? heap_alloc_in(CAPTURE_REGIONS, CAPTURE_REGIONS + 1, n) : 0;
    return p ? p : fit_alloc(n);
}

void fit_free(void *p) { heap_free(p); }

/* one area of the caller's into area[i] as a single free block; 0 if too small */
static int area_set(int i, const struct capture_region *in)
{
    uintptr_t lo = ((uintptr_t)in->base + 15u) & ~(uintptr_t)15u;
    uintptr_t hi = ((uintptr_t)in->base + in->size) & ~(uintptr_t)15u;
    if (hi <= lo + 2 * sizeof(struct blk))
        return 0;
    area[i].base = (void *)lo;
    area[i].size = (uint32_t)(hi - lo);
    struct blk *b = area[i].base;
    b->size = area[i].size;
    b->used = 0;
#if CAPTURE_POISON
    poison(b + 1, b->size - (uint32_t)sizeof(struct blk));
#endif
    return 1;
}

int capture_begin(const struct capture_region *in, int n)
{
    st = (struct capture_stats){ 0 };
    areas = 0;
    fast = 0;
    for (int a = 0; a < n && areas < CAPTURE_REGIONS; a++)
        if (area_set(areas, &in[a])) {
            st.heap_size += area[areas].size;
            areas++;
        }
    return areas ? CAPTURE_OK : CAPTURE_NO_MEMORY;
}

void capture_fast(const struct capture_region *in)
{
    fast = area_set(CAPTURE_REGIONS, in);
    st.fast_size = fast ? area[CAPTURE_REGIONS].size : 0;
}

float *capture_buffer(uint32_t frames)
{
    return heap_alloc(frames * (uint32_t)sizeof(float));
}

void capture_signal(float *dst, uint32_t n, float level, int type)
{
    fit_test_signal(dst, n, type, CAPTURE_RATE, level);
}

/* the record through an aligned copy on the heap (out may lie at any address; the record has doubles) */
int capture_fit(const float *sent, float *ret, uint32_t n, uint32_t latency, int cab, uint8_t *out)
{
    uint8_t *blob = heap_alloc(CAPTURE_BLOB);
    if (!blob)
        return CAPTURE_NO_MEMORY;
    memcpy(blob, out, CAPTURE_BLOB);
    st.status = (uint32_t)fit_analysis(sent, ret, (int)n, (int)latency, CAPTURE_RATE, cab ? 0 : 1,
                                       (struct fit_record *)(void *)blob);
    memcpy(out, blob, CAPTURE_BLOB);
    heap_free(blob);
    return st.status == FIT_OK ? CAPTURE_OK : CAPTURE_FAILED;
}
int capture_tune(const float *sent, const float *ret, uint32_t n, uint32_t latency, int cab, int budget, uint8_t *out,
                 struct fit_tune_info *info)
{
    uint8_t *blob = heap_alloc(CAPTURE_BLOB);
    if (!blob)
        return FIT_TUNE_SKIPPED;
    memcpy(blob, out, CAPTURE_BLOB);
    int s = fit_tune(sent, ret, (int)n, (int)latency, CAPTURE_RATE, cab ? 0 : 1, budget, (struct fit_record *)(void *)blob,
                     info);
    memcpy(out, blob, CAPTURE_BLOB);
    heap_free(blob);
    return s;
}

uint32_t capture_hash(const void *p, uint32_t bytes)
{
    const uint8_t *b = p;
    uint32_t h = 2166136261u;
    for (uint32_t k = 0; k < bytes; k++)
        h = (h ^ b[k]) * 16777619u;
    return h;
}

void capture_get_stats(struct capture_stats *s)
{
    *s = st;
}

/* ------------------------------------------------------------------ the latency, the slot */

#define LAT_FROM    (8u * CAPTURE_RATE)     /* in the noise (6 .. 21 s) */
#define LAT_LEN     8192u

int capture_latency(const float *sent, const float *ret, uint32_t n, float *match)
{
    if (match)
        *match = 0.0f;
    if (n < LAT_FROM + LAT_LEN + CAPTURE_LATENCY_MAX)
        return -1;
    const float *s = sent + LAT_FROM, *r = ret + LAT_FROM;
    double ss = 0.0, rr = 0.0;
    for (uint32_t i = 0; i < LAT_LEN; i++) {
        ss += (double)s[i] * (double)s[i];
        rr += (double)r[i] * (double)r[i];
    }
    double best = 0.0;
    int lag = -1;
    for (uint32_t k = 0; k < CAPTURE_LATENCY_MAX; k++) {
        if (k) {                            /* the window's energy moved one sample on */
            rr += (double)r[k + LAT_LEN - 1] * (double)r[k + LAT_LEN - 1] - (double)r[k - 1] * (double)r[k - 1];
            if (rr < 0.0)
                rr = 0.0;
        }
        if (!(rr > 1e-20))
            continue;
        double c = 0.0;
        for (uint32_t i = 0; i < LAT_LEN; i++)
            c += (double)s[i] * (double)r[i + k];
        c = c * c / rr;
        if (c > best) {
            best = c;
            lag = (int)k;
        }
    }
    if (!(ss > 1e-20) || lag < 0)
        return -1;
    double m = best / ss;                   /* the correlation coefficient, squared */
    float rho = (float)cm_sqrt(m > 1.0 ? 1.0 : m > 0.0 ? m : 0.0);
    if (match)
        *match = rho;
    return rho >= 0.05f ? lag : -1;
}

#define SLOT_DATA   0x88u
#define SLOT_FLOATS ((CAPTURE_SLOT - SLOT_DATA) / 4u)
#define SLOT_FADE   16

static uint32_t slot_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void slot_wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static float slot_rdf(const uint8_t *p) { union { uint32_t u; float f; } x = { slot_rd32(p) }; return x.f; }
static void slot_wrf(uint8_t *p, float v) { union { float f; uint32_t u; } x = { v }; slot_wr32(p, x.u); }

int capture_slot(const uint8_t *blob, uint8_t *slot)
{
    int32_t off_a = (int32_t)slot_rd32(blob + 0x78), len_a = (int32_t)slot_rd32(blob + 0x7c);
    int32_t off_b = (int32_t)slot_rd32(blob + 0x80), len_b = (int32_t)slot_rd32(blob + 0x84);
    const int32_t room = (CAPTURE_BLOB - (int32_t)SLOT_DATA) / 4;
    if (len_a < 1 || len_a > 256 || len_b < 1 || off_a < 0 || off_b < 0 || off_a > room - len_a ||
        off_b > room - len_b)
        return -1;
    int32_t keep = (int32_t)SLOT_FLOATS - len_a;
    keep = len_b < keep ? len_b : keep;
    static uint8_t out[CAPTURE_BLOB];       /* the whole record: the CRC runs to its end */
    memset(out, 0, sizeof out);
    memcpy(out, "WVCL", 4);
    memcpy(out + 0x14, blob + 0x14, 0x68 - 0x14);   /* the data's size, the IIRs */
    memcpy(out + 0x68, blob + 0x68, 16);    /* the saturation as it is: FIR A and FIR B carry the scale */
    slot_wr32(out + 0x78, 0);
    slot_wr32(out + 0x7c, (uint32_t)len_a);
    slot_wr32(out + 0x80, (uint32_t)len_a);
    slot_wr32(out + 0x84, (uint32_t)keep);
    for (int32_t i = 0; i < len_a; i++)
        slot_wrf(out + SLOT_DATA + 4u * (uint32_t)i,
            (float)((double)slot_rdf(blob + SLOT_DATA + 4u * (uint32_t)(off_a + i)) * CAPTURE_SCALE));
    for (int32_t i = 0; i < keep; i++) {
        double v = (double)slot_rdf(blob + SLOT_DATA + 4u * (uint32_t)(off_b + i)) / CAPTURE_SCALE;
        int n = keep < SLOT_FADE ? keep : SLOT_FADE;
        if (keep < len_b && i >= keep - n)  /* cut: half a cosine over the last taps (studio clonecap.py) */
            v *= 0.5 * (1.0 + cm_cos(3.141592653589793 * (double)(i - (keep - n) + 1) / (double)(n + 1)));
        slot_wrf(out + SLOT_DATA + 4u * (uint32_t)(len_a + i), (float)v);
    }
    uint32_t c = 0xFFFFu;
    for (uint32_t i = 0x0c; i < CAPTURE_BLOB; i++) {
        c ^= out[i];
        for (int b = 0; b < 8; b++)
            c = c & 1u ? (c >> 1) ^ 0xA001u : c >> 1;
    }
    out[8] = (uint8_t)(c >> 8);
    out[9] = (uint8_t)c;
    memcpy(slot, out, CAPTURE_SLOT);
    return 0;
}
