/*
 * Clone Fast: the Clone's model (blocks/clone/clone.c, the original's ToneCloneProcess in readable C) played the
 * cheap way, for every Clone capture that is not a NAM one: the original's own ("HTSI", "VTSI") and waveod's
 * ("WVCL", clone_long.h). The same chain, knobs and ramps:
 *
 *   gain -> IIR 1 -> IR 1 -> saturation (4x oversampled) -> IIR 2 -> IR 2 -> Bass, Middle, Treble (x Volume)
 *
 * clone.c stays the reference. Against the model in double precision this one is closer than clone.c: -113 to
 * -128 dB with the tone knobs at 50 (clone.c: -80 to -88, the float noise of its tone bands, which run at 0 dB),
 * about 2 dB closer with them elsewhere (tests/test_clone.c holds the two within -78 dB of each other). What
 * differs:
 *  - the convolutions on half spectra: a real 128-point FFT (a 64-point complex one, clone_fft.h's, read in its
 *    digit-reversed order, and the split), 65 bins (bin 0 holds DC and Nyquist), the inverse the same way; the
 *    scalings folded into the IR's spectra. The spectra are stored by groups of four bins, each group's partitions
 *    side by side, so the products run down memory with the sums in registers (cf_mac);
 *  - the IIRs: state variable filters in float, not direct form II in double (svf_set);
 *  - the exponential of the saturation: a polynomial, four samples at a time, not armcc's expf;
 *  - the all-pass chains of the up / down sampling run as wavefronts: section j on sample n - j beside section
 *    j + 1 on sample n - j - 1, the two branches side by side, each section as s = (1 - c^2) x - c s;
 *  - the tone bands in transposed direct form II, not run at 0 dB; the bypass mix not run once settled.
 * The partitions of both IRs share one room (ROOM): the original's captures take up to 16 + 16 (IR 2 cut at 1024
 * taps, as the original), waveod's up to 4 + 30 (IR 2 up to 1920).
 */
#include "clone_fast.h"
#include "clone_fft.h"
#include "clone_long.h"

#ifndef SDRAM_FUNC                                  /* the firmware's set-up code goes to SDRAM (platform/sdram.h) */
#define SDRAM_FUNC
#endif

#define BLOCK   64
#define SPEC    128                     /* floats of a half spectrum: 64 complex, bin 0 = (DC, Nyquist) */
#define GROUPS  16                      /* of four bins */
#define ROOM    34                      /* partitions of IR 1 and IR 2 together */
#define ORIG_PARTS 16                   /* the original's room for each IR */
#define ORIG_IR2   1024
#define LONG_PARTS1 4
#define LONG_IR2   1920

/* e^(+2 pi i k / 128), k = 0..63: the split's */
static const float TW[128] = {
    1.000000000e+00f, 0.000000000e+00f, 9.987954562e-01f, 4.906767433e-02f,
    9.951847267e-01f, 9.801714033e-02f, 9.891765100e-01f, 1.467304745e-01f,
    9.807852804e-01f, 1.950903220e-01f, 9.700312532e-01f, 2.429801799e-01f,
    9.569403357e-01f, 2.902846773e-01f, 9.415440652e-01f, 3.368898534e-01f,
    9.238795325e-01f, 3.826834324e-01f, 9.039892931e-01f, 4.275550934e-01f,
    8.819212643e-01f, 4.713967368e-01f, 8.577286100e-01f, 5.141027442e-01f,
    8.314696123e-01f, 5.555702330e-01f, 8.032075315e-01f, 5.956993045e-01f,
    7.730104534e-01f, 6.343932842e-01f, 7.409511254e-01f, 6.715589548e-01f,
    7.071067812e-01f, 7.071067812e-01f, 6.715589548e-01f, 7.409511254e-01f,
    6.343932842e-01f, 7.730104534e-01f, 5.956993045e-01f, 8.032075315e-01f,
    5.555702330e-01f, 8.314696123e-01f, 5.141027442e-01f, 8.577286100e-01f,
    4.713967368e-01f, 8.819212643e-01f, 4.275550934e-01f, 9.039892931e-01f,
    3.826834324e-01f, 9.238795325e-01f, 3.368898534e-01f, 9.415440652e-01f,
    2.902846773e-01f, 9.569403357e-01f, 2.429801799e-01f, 9.700312532e-01f,
    1.950903220e-01f, 9.807852804e-01f, 1.467304745e-01f, 9.891765100e-01f,
    9.801714033e-02f, 9.951847267e-01f, 4.906767433e-02f, 9.987954562e-01f,
    6.123233996e-17f, 1.000000000e+00f, -4.906767433e-02f, 9.987954562e-01f,
    -9.801714033e-02f, 9.951847267e-01f, -1.467304745e-01f, 9.891765100e-01f,
    -1.950903220e-01f, 9.807852804e-01f, -2.429801799e-01f, 9.700312532e-01f,
    -2.902846773e-01f, 9.569403357e-01f, -3.368898534e-01f, 9.415440652e-01f,
    -3.826834324e-01f, 9.238795325e-01f, -4.275550934e-01f, 9.039892931e-01f,
    -4.713967368e-01f, 8.819212643e-01f, -5.141027442e-01f, 8.577286100e-01f,
    -5.555702330e-01f, 8.314696123e-01f, -5.956993045e-01f, 8.032075315e-01f,
    -6.343932842e-01f, 7.730104534e-01f, -6.715589548e-01f, 7.409511254e-01f,
    -7.071067812e-01f, 7.071067812e-01f, -7.409511254e-01f, 6.715589548e-01f,
    -7.730104534e-01f, 6.343932842e-01f, -8.032075315e-01f, 5.956993045e-01f,
    -8.314696123e-01f, 5.555702330e-01f, -8.577286100e-01f, 5.141027442e-01f,
    -8.819212643e-01f, 4.713967368e-01f, -9.039892931e-01f, 4.275550934e-01f,
    -9.238795325e-01f, 3.826834324e-01f, -9.415440652e-01f, 3.368898534e-01f,
    -9.569403357e-01f, 2.902846773e-01f, -9.700312532e-01f, 2.429801799e-01f,
    -9.807852804e-01f, 1.950903220e-01f, -9.891765100e-01f, 1.467304745e-01f,
    -9.951847267e-01f, 9.801714033e-02f, -9.987954562e-01f, 4.906767433e-02f
};

struct fconv {
    float prev[BLOCK];
    int32_t parts, head;                /* head: the partition slot of the newest block's spectrum */
    float *fdl, *ir;                    /* the delay line's spectra and the IR's: after the state, or in the ITCM */
};

struct fsvf {                           /* an IIR of the capture (svf_set below) */
    float g, gk, d, hp, bp, lp, s1, s2;     /* gk = g + k, d = 1 / (1 + g (g + k)); hp, bp, lp: the outputs' mix */
};

struct fbiquad {
    float b0, b1, b2, a1, a2, s1, s2;
};

struct fstate {
    float gain_t, gain, vol_t, vol;
    float bass_t, bass, mid_t, mid, treble_t, treble;
    float on, mix;
    int32_t asleep;                     /* off and faded out: the model not run, its states cleared once */
    struct fbiquad tone[3];
    int32_t valid;
    int32_t iir_on[2];                  /* 0: the IIR is 1, 0, 0, 0, 0 (most captures' IIR 1): not run */
    struct fsvf iir[2];
    float pa, na, pk, nk;               /* the saturation: A+, A-, k+, k- (clone.c's p50, -p54, -p58, p5c) */
    float up1[7], up2[5], dn6[6], dn4[4];
    float last6, last4;
    struct fconv c1, c2;
} __attribute__((aligned(32)));

#define STATE_SIZE (sizeof(struct fstate) + 2u * ROOM * SPEC * sizeof(float))

static float *spectra(struct fstate *s)
{
    return (float *)(s + 1);
}

/* ---------------------------------------------------------------- the capture */

static uint32_t rd32(const uint8_t *d, uint32_t size, uint32_t at)
{
    uint32_t v = 0;
    if (at + 4 <= size)
        __builtin_memcpy(&v, d + at, 4);
    return v;
}

static float ir_at(const uint8_t *d, uint32_t size, int32_t off, uint32_t i)
{
    int64_t at = 0x88 + 4 * ((int64_t)off + i);
    float v = 0.0f;
    if (at >= 0 && at + 4 <= size)
        __builtin_memcpy(&v, d + at, 4);
    return v;
}

/* ---------------------------------------------------------------- the real FFT */

/* where clone_r8_64 leaves point k (natural order in, digit-reversed out: 64 = 8 x 8, the two octal digits swapped);
   the splits read through it instead of a bit reversal pass */
#define RV(k) ((((k) & 7) << 3) | ((k) >> 3))

/* x: 128 reals (overwritten) -> X: twice the half spectrum (the 1 / 2 of the split is the IR's), X[0] = DC, X[1] =
   Nyquist, then bins 1..63. Z = the 64-point FFT of z[n] = x[2n] + i x[2n + 1]; bin k = E + W^k O, bin 64 - k =
   conj(E - W^k O), E = Z[k] + conj Z[64-k], O = -i (Z[k] - conj Z[64-k]), W = e^(-2 pi i / 128) */
static void rfft(float *x, float *X)
{
    clone_r8_64(x, CLONE_TW64, 1);
    X[0] = 2.0f * (x[0] + x[1]);
    X[1] = 2.0f * (x[0] - x[1]);
    for (int k = 1; k <= 32; k++) {
        int a = 2 * RV(k), b = 2 * RV(64 - k);
        float zr = x[a], zi = x[a + 1], cr = x[b], ci = -x[b + 1];
        float er = zr + cr, ei = zi + ci;
        float or_ = zi - ci, oi = cr - zr;
        float wr = TW[2 * k], wi = -TW[2 * k + 1];      /* e^(-2 pi i k / 128) */
        float pr = or_ * wr - oi * wi, pi = or_ * wi + oi * wr;
        X[2 * k] = er + pr;
        X[2 * k + 1] = ei + pi;
        if (k < 32) {
            X[128 - 2 * k] = er - pr;
            X[129 - 2 * k] = -(ei - pi);
        }
    }
}

/* Y: a half spectrum (overwritten) -> the second half of its real inverse x 128 (out: 64 reals; x 128: the 1 / 128
   is the IR's). The inverse as the forward FFT of the conjugate: z = conj(E + i O) at k, E - i O at 64 - k,
   E = Y[k] + conj Y[64-k], O = (Y[k] - conj Y[64-k]) e^(+2 pi i k / 128); only z's second half is read. */
static void irfft_tail(float *Y, float *out)
{
    float z[SPEC];
    z[0] = Y[0] + Y[1];                                 /* Z[0] = E + i O: E = DC + Ny, O = DC - Ny (x 2) */
    z[1] = -(Y[0] - Y[1]);
    for (int k = 1; k <= 32; k++) {
        float yr = Y[2 * k], yi = Y[2 * k + 1], cr = Y[128 - 2 * k], ci = -Y[129 - 2 * k];
        float er = yr + cr, ei = yi + ci;               /* 2 E */
        float dr = yr - cr, di = yi - ci;
        float wr = TW[2 * k], wi = TW[2 * k + 1];
        float or_ = dr * wr - di * wi, oi = dr * wi + di * wr;
        z[2 * k] = er - oi;
        z[2 * k + 1] = -(ei + or_);
        if (k < 32) {
            z[128 - 2 * k] = er + oi;
            z[129 - 2 * k] = ei - or_;
        }
    }
    clone_r8_64(z, CLONE_TW64, 1);
    for (int n = 32; n < 64; n++) {                     /* x[2n] = Re z, x[2n + 1] = -Im (the conjugate back) */
        out[2 * n - 64] = z[2 * RV(n)];
        out[2 * n - 63] = -z[2 * RV(n) + 1];
    }
}

/* ---------------------------------------------------------------- the convolutions */

/* the IR's taps from a slot's bytes (d, size, off) or from floats (taps) */
SDRAM_FUNC static void conv_init(struct fconv *c, float *at, const uint8_t *d, uint32_t size, int32_t off,
                                 const float *taps, uint32_t len, int room)
{
    int parts = (int)((len + 63u) / 64u);
    c->parts = parts > room ? room : parts;
    c->head = 0;
    c->fdl = at;
    c->ir = at + c->parts * SPEC;
    float *h = c->ir;
    for (int p = 0; p < c->parts; p++) {
        float x[2 * BLOCK], X[SPEC];
        uint32_t n = len - 64u * (uint32_t)p;
        for (int j = 0; j < 2 * BLOCK; j++) {
            uint32_t i = (uint32_t)(64 * p + j);
            x[j] = j < BLOCK && (uint32_t)j < n ? (taps ? taps[i] : ir_at(d, size, off, i)) * (1.0f / 512.0f) : 0.0f;
        }
        rfft(x, X);
        for (int g = 0; g < GROUPS; g++)
            __builtin_memcpy(h + (g * c->parts + p) * 8, X + 8 * g, 8 * sizeof(float));
    }
}

/* the products summed over the partitions, for the 16 groups of four bins: in each group (P partitions, `stride`
   floats) the delay line's run from `head` against the IR's first partitions, then its run from 0 against the
   rest; the eight sums of group g to Y[8 g]. The pedal's is cf_mac below (the same operations in the same order:
   the same bits) */
#if defined(__arm__)
void cf_mac(const float *fdl, const float *ir, int parts, int head, float *Y);
__asm__(
    ".syntax unified\n"
    ".arch armv7e-m\n"                            /* module-level assembly does not get the target's features (LTO) */
    ".fpu fpv5-d16\n"
    ".thumb\n"
    ".section .text.cf_mac,\"ax\",%progbits\n"
    ".global cf_mac\n"
    ".type cf_mac,%function\n"
    ".thumb_func\n"
    ".p2align 2\n"
    "cf_mac:\n"                                   /* r0 fdl, r1 ir, r2 parts, r3 head, [sp] Y */
    "    push     {r4-r8, lr}\n"
    "    vpush    {s16-s23}\n"
    "    ldr      r12, [sp, #56]\n"               /* Y */
    "    lsls     r6, r2, #5\n"                   /* a group: parts x 32 bytes */
    "    lsls     r7, r3, #5\n"                   /* head's offset */
    "    subs     r8, r2, r3\n"                   /* the first run: parts - head (at least 1) */
    "    mov      r2, r3\n"                       /* the second run: head */
    "    mov      lr, #16\n"
    "1:\n"
    "    movs     r3, #0\n"
    "    vmov     d0, r3, r3\n"
    "    vmov     d1, r3, r3\n"
    "    vmov     d2, r3, r3\n"
    "    vmov     d3, r3, r3\n"
    "    adds     r4, r0, r7\n"
    "    mov      r5, r1\n"
    "    mov      r3, r8\n"
    "2:\n"
    "    vldmia   r4!, {s8-s15}\n"
    "    vldmia   r5!, {s16-s23}\n"
    "    vfma.f32 s0, s8, s16\n"
    "    vfma.f32 s1, s8, s17\n"
    "    vfma.f32 s2, s10, s18\n"
    "    vfma.f32 s3, s10, s19\n"
    "    vfma.f32 s4, s12, s20\n"
    "    vfma.f32 s5, s12, s21\n"
    "    vfma.f32 s6, s14, s22\n"
    "    vfma.f32 s7, s14, s23\n"
    "    vfms.f32 s0, s9, s17\n"
    "    vfma.f32 s1, s9, s16\n"
    "    vfms.f32 s2, s11, s19\n"
    "    vfma.f32 s3, s11, s18\n"
    "    vfms.f32 s4, s13, s21\n"
    "    vfma.f32 s5, s13, s20\n"
    "    vfms.f32 s6, s15, s23\n"
    "    vfma.f32 s7, s15, s22\n"
    "    subs     r3, r3, #1\n"
    "    bne      2b\n"
    "    movs     r3, r2\n"
    "    beq      4f\n"
    "    mov      r4, r0\n"
    "3:\n"
    "    vldmia   r4!, {s8-s15}\n"
    "    vldmia   r5!, {s16-s23}\n"
    "    vfma.f32 s0, s8, s16\n"
    "    vfma.f32 s1, s8, s17\n"
    "    vfma.f32 s2, s10, s18\n"
    "    vfma.f32 s3, s10, s19\n"
    "    vfma.f32 s4, s12, s20\n"
    "    vfma.f32 s5, s12, s21\n"
    "    vfma.f32 s6, s14, s22\n"
    "    vfma.f32 s7, s14, s23\n"
    "    vfms.f32 s0, s9, s17\n"
    "    vfma.f32 s1, s9, s16\n"
    "    vfms.f32 s2, s11, s19\n"
    "    vfma.f32 s3, s11, s18\n"
    "    vfms.f32 s4, s13, s21\n"
    "    vfma.f32 s5, s13, s20\n"
    "    vfms.f32 s6, s15, s23\n"
    "    vfma.f32 s7, s15, s22\n"
    "    subs     r3, r3, #1\n"
    "    bne      3b\n"
    "4:\n"
    "    vstmia   r12!, {s0-s7}\n"
    "    add      r0, r0, r6\n"
    "    add      r1, r1, r6\n"
    "    subs     lr, lr, #1\n"
    "    bne      1b\n"
    "    vpop     {s16-s23}\n"
    "    pop      {r4-r8, pc}\n"
    ".size cf_mac, .-cf_mac\n"
    ".text\n");
#define mac_all cf_mac
#else
static inline void mac_run(const float *x, const float *h, int n, float *a)
{
    float r0 = a[0], i0 = a[1], r1 = a[2], i1 = a[3], r2 = a[4], i2 = a[5], r3 = a[6], i3 = a[7];
    for (int p = 0; p < n; p++, x += 8, h += 8) {
        r0 = st_fma(x[0], h[0], r0);
        i0 = st_fma(x[0], h[1], i0);
        r1 = st_fma(x[2], h[2], r1);
        i1 = st_fma(x[2], h[3], i1);
        r2 = st_fma(x[4], h[4], r2);
        i2 = st_fma(x[4], h[5], i2);
        r3 = st_fma(x[6], h[6], r3);
        i3 = st_fma(x[6], h[7], i3);
        r0 = st_fma(-x[1], h[1], r0);
        i0 = st_fma(x[1], h[0], i0);
        r1 = st_fma(-x[3], h[3], r1);
        i1 = st_fma(x[3], h[2], i1);
        r2 = st_fma(-x[5], h[5], r2);
        i2 = st_fma(x[5], h[4], i2);
        r3 = st_fma(-x[7], h[7], r3);
        i3 = st_fma(x[7], h[6], i3);
    }
    a[0] = r0, a[1] = i0, a[2] = r1, a[3] = i1, a[4] = r2, a[5] = i2, a[6] = r3, a[7] = i3;
}

static void mac_all(const float *fdl, const float *ir, int P, int head, float *Y)
{
    int n1 = P - head;
    for (int g = 0; g < GROUPS; g++) {
        const float *xg = fdl + g * P * 8, *hg = ir + g * P * 8;
        float a[8] = { 0 };
        mac_run(xg + head * 8, hg, n1, a);
        mac_run(xg, hg + n1 * 8, head, a);
        __builtin_memcpy(Y + 8 * g, a, sizeof a);
    }
}
#endif

/* noinline: one copy, which the capture's player (clone_fast_play) calls too */
static __attribute__((noinline)) void conv_run(struct fconv *c, float *w)
{
    int P = c->parts;
    if (P == 0) {
        __builtin_memset(w, 0, BLOCK * sizeof(float));
        return;
    }
    float *fdl = c->fdl;
    const float *ir = c->ir;
    float x[2 * BLOCK], X[SPEC], Y[SPEC];
    __builtin_memcpy(x, c->prev, sizeof c->prev);
    __builtin_memcpy(x + BLOCK, w, BLOCK * sizeof(float));
    __builtin_memcpy(c->prev, w, BLOCK * sizeof(float));
    rfft(x, X);
    int head = c->head;                                 /* the newest first, then older (clone.c's order) */
    for (int g = 0; g < GROUPS; g++)
        __builtin_memcpy(fdl + (g * P + head) * 8, X + 8 * g, 8 * sizeof(float));
    mac_all(fdl, ir, P, head, Y);
    float dc = 0.0f, ny = 0.0f;                         /* bin 0: DC and Nyquist are real, not one complex bin */
    for (int p = 0; p < P; p++) {
        int slot = head + p < P ? head + p : head + p - P;
        dc = st_fma(fdl[slot * 8], ir[p * 8], dc);
        ny = st_fma(fdl[slot * 8 + 1], ir[p * 8 + 1], ny);
    }
    Y[0] = dc;
    Y[1] = ny;
    c->head = head < 1 ? head + P - 1 : head - 1;
    irfft_tail(Y, w);
}

/* ---------------------------------------------------------------- the saturation */

/* two all-pass cascades side by side (A: na sections, B: nb), each as a wavefront: at step t section j works on
   sample t - j. y = s + c x, s = x - y c (clone.c's allpass), here s = (1 - c^2) x - c s: c s first, then y in
   s's register and the new s in c s's (no copies between registers: a fused multiply-add overwrites its sum).
   Inlined with constant na, nb, n: the filling and the emptying steps unroll, so the states and the values between
   sections stay in registers. */
#define AP(c, d, s, x, y) do { float cs_ = (c) * (s); y = st_fma((c), (x), (s)); s = st_fma((d), (x), -cs_); } while (0)

static inline __attribute__((always_inline)) void wave_step(int t, int full, const float *c, const float *d, float *s,
                                                           float *v, int ns, const float *in, int si, float *out, int so,
                                                           int n)
{
    for (int j = ns - 1; j >= 0; j--) {
        int m = t - j;
        if (!full && (m < 0 || m >= n))
            continue;
        float x = j ? v[j - 1] : in[m * si], y;
        AP(c[j], d[j], s[j], x, y);
        v[j] = y;
        if (j == ns - 1)
            out[m * so] = y;
    }
}

static inline __attribute__((always_inline)) void cascades(const float *ca, float *sa, int na, const float *ia, int sia,
                                                          float *oa, int soa, const float *cb, float *sb, int nb,
                                                          const float *ib, int sib, float *ob, int sob, int n)
{
    float s_a[4], s_b[4], v_a[4], v_b[4], c_a[4], c_b[4], d_a[4], d_b[4];
#pragma clang loop unroll(full)
    for (int j = 0; j < 4; j++) {
        s_a[j] = j < na ? sa[j] : 0.0f, v_a[j] = 0.0f, c_a[j] = j < na ? ca[j] : 0.0f;
        s_b[j] = j < nb ? sb[j] : 0.0f, v_b[j] = 0.0f, c_b[j] = j < nb ? cb[j] : 0.0f;
        d_a[j] = st_fma(-c_a[j], c_a[j], 1.0f);
        d_b[j] = st_fma(-c_b[j], c_b[j], 1.0f);
    }
    const int lag = na > nb ? na : nb;
#pragma clang loop unroll(full)
    for (int t = 0; t < lag - 1; t++) {
        wave_step(t, 0, c_a, d_a, s_a, v_a, na, ia, sia, oa, soa, n);
        wave_step(t, 0, c_b, d_b, s_b, v_b, nb, ib, sib, ob, sob, n);
    }
    int t0 = lag - 1;
    if ((n - t0) & 1) {
        wave_step(t0, 1, c_a, d_a, s_a, v_a, na, ia, sia, oa, soa, n);
        wave_step(t0, 1, c_b, d_b, s_b, v_b, nb, ib, sib, ob, sob, n);
        t0++;
    }
#pragma clang loop unroll(disable)
    for (int t = t0; t < n; t += 2) {               /* two steps: the states swap registers back */
        wave_step(t, 1, c_a, d_a, s_a, v_a, na, ia, sia, oa, soa, n);
        wave_step(t, 1, c_b, d_b, s_b, v_b, nb, ib, sib, ob, sob, n);
        wave_step(t + 1, 1, c_a, d_a, s_a, v_a, na, ia, sia, oa, soa, n);
        wave_step(t + 1, 1, c_b, d_b, s_b, v_b, nb, ib, sib, ob, sob, n);
    }
#pragma clang loop unroll(full)
    for (int t = n; t < n + lag - 1; t++) {
        wave_step(t, 0, c_a, d_a, s_a, v_a, na, ia, sia, oa, soa, n);
        wave_step(t, 0, c_b, d_b, s_b, v_b, nb, ib, sib, ob, sob, n);
    }
#pragma clang loop unroll(full)
    for (int j = 0; j < 4; j++) {
        if (j < na)
            sa[j] = s_a[j];
        if (j < nb)
            sb[j] = s_b[j];
    }
}
/* 2^z = 2^n 2^f, n = z rounded, f in [-0.5, 0.5], a degree 6 polynomial; z held to -126..127 (with a capture's
   own constants it is never positive). 2^n: (n + 127) << 23 is its bits, which VCVT to fixed point with 23
   fraction bits makes in the FPU's register. */
static inline float fast_exp2(float z)
{
    z = __builtin_fminf(__builtin_fmaxf(z, -126.0f), 127.0f);     /* VMAXNM, VMINNM: no flags */
#if defined(__arm__)
    float n = __builtin_roundevenf(z), f = z - n;                  /* VRINTN */
#else
    float n = (z + 12582912.0f) - 12582912.0f, f = z - n;          /* the same: to nearest, ties to even (a PC without
                                                                      SSE4.1 has no roundevenf) */
#endif
    float p = 1.5403530393381606e-4f;
    p = st_fma(p, f, 1.3333558146428443e-3f);
    p = st_fma(p, f, 9.6181291076284772e-3f);
    p = st_fma(p, f, 5.5504108664821580e-2f);
    p = st_fma(p, f, 2.4022650695910071e-1f);
    p = st_fma(p, f, 6.9314718055994531e-1f);
    p = st_fma(p, f, 1.0f);
    float e = n + 127.0f;
#if defined(__arm__)
    __asm__("vcvt.u32.f32 %0, %0, #23" : "+t"(e));
#else
    union { float f; uint32_t i; } u = { .i = (uint32_t)(int32_t)e << 23 };
    e = u.f;
#endif
    return p * e;
}

static __attribute__((noinline)) void saturate(struct fstate *s, float *w)
{
    float u[2 * BLOCK], os[4 * BLOCK], v[2 * BLOCK], va[2 * BLOCK], vb[2 * BLOCK], wa[BLOCK], wb[BLOCK];
    const float *cu = CLONE_UP_IIR, *cd = CLONE_DOWN_IIR;
    /* up: 7 sections (A 4, B 3) on each sample -> two; then 5 (A 3, B 2) on each of those -> two */
    cascades(cu, s->up1, 4, w, 1, u, 2, cu + 4, s->up1 + 4, 3, w, 1, u + 1, 2, BLOCK);
    cascades(cu + 7, s->up2, 3, u, 1, os, 2, cu + 10, s->up2 + 3, 2, u, 1, os + 1, 2, 2 * BLOCK);
    const float L2E = 1.44269504088896341f;              /* e^(k x) = 2^(k log2(e) x) */
    float pa = s->pa, na = s->na, pk = s->pk * L2E, nk = s->nk * L2E;
#ifdef CF_REF_EXP
    for (int i = 0; i < 4 * BLOCK; i++) {
        float x = os[i], a = x > 0.0f ? pa : na, k = x > 0.0f ? pk : nk;
        os[i] = st_fma(-st_expf(k * x * (1.0f / L2E)), a, a);
    }
#else
    for (int i = 0; i < 4 * BLOCK; i += 4) {            /* four at a time: the polynomials' chains side by side */
        float x0 = os[i], x1 = os[i + 1], x2 = os[i + 2], x3 = os[i + 3];
        int32_t b[4];                                   /* x > 0 as its bits > 0: an integer compare, no VMRS */
        __builtin_memcpy(b, os + i, sizeof b);
        int p0 = b[0] > 0, p1 = b[1] > 0, p2 = b[2] > 0, p3 = b[3] > 0;
        float e0 = fast_exp2((p0 ? pk : nk) * x0), e1 = fast_exp2((p1 ? pk : nk) * x1);
        float e2 = fast_exp2((p2 ? pk : nk) * x2), e3 = fast_exp2((p3 ? pk : nk) * x3);
        float a0 = p0 ? pa : na, a1 = p1 ? pa : na, a2 = p2 ? pa : na, a3 = p3 ? pa : na;
        os[i] = st_fma(-e0, a0, a0);
        os[i + 1] = st_fma(-e1, a1, a1);
        os[i + 2] = st_fma(-e2, a2, a2);
        os[i + 3] = st_fma(-e3, a3, a3);
    }
#endif
    /* down: 4 sections (A 2 on the even samples, B 2 on the odd), out = (B one sample late + A) / 2; then 6 (3, 3) */
    cascades(cd + 6, s->dn4, 2, os, 2, va, 1, cd + 8, s->dn4 + 2, 2, os + 1, 2, vb, 1, 2 * BLOCK);
    float last = s->last4;
    for (int m = 0; m < 2 * BLOCK; m++) {
        v[m] = (last + va[m]) * 0.5f;
        last = vb[m];
    }
    s->last4 = last;
    cascades(cd, s->dn6, 3, v, 2, wa, 1, cd + 3, s->dn6 + 3, 3, v + 1, 2, wb, 1, BLOCK);
    last = s->last6;
    for (int i = 0; i < BLOCK; i++) {
        w[i] = (last + wa[i]) * 0.5f;
        last = wb[i];
    }
    s->last6 = last;
}

/* ---------------------------------------------------------------- knobs, tone, IIRs: clone.c's */

static float glide(float v, float t, float step)
{
    if (v == t)
        return t;
    if (t <= v) {
        float n = v + -step;
        return n <= t ? t : n;
    }
    float n = v + step;
    return t <= n ? t : n;
}

static float level_of(float k)
{
    return st_exp2f(st_fma(k, 0.07972627133131027f, -3.986313819885254f));
}

static float db_of(float k)
{
    return st_fma(k, 0.11999999731779099f, -6.0f);
}

static void shelf_set(struct fbiquad *b, float db, float c, float k)
{
    float a = st_exp2f(db * 0.08304820209741592f);
    float q = c / a, m = a * c, d = q + 1.0f;
    b->b0 = (m + 1.0f) / d;
    b->b2 = (1.0f - m) / d;
    b->b1 = k / d;
    b->a1 = b->b1;
    b->a2 = (1.0f - q) / d;
}

static void treble_set(struct fbiquad *b, float db)
{
    float a = st_exp2f(db * 0.08304820209741592f);
    float sq = st_sqrt(a) * 0.3196493685245514f, am = a + -1.0f, ap = a + 1.0f;
    float u = am * 0.9741291403770447f, v = ap * 0.9741291403770447f;
    float e = ap - u, f = u + ap, g = v + am;
    float r = 1.0f / (e + sq), h = r * a;
    b->b0 = h * (f + sq);
    b->b1 = (g * -2.0f) * h;
    b->b2 = h * (f - sq);
    b->a1 = (am - v) * (r + r);
    b->a2 = r * (e - sq);
}

/* a tone band in transposed direct form II (clone.c's is direct form II: the same filter). At 0 dB its states are
   0, so a band at 0 dB is not run and starts again from rest (|dB| < 1e-4: Bass, Middle, Treble at 50 give -1.3e-7). */
#define TONE_FLAT 1e-4f

static void tone_run(struct fbiquad *b, float db, float *w, int n)
{
    if (st_abs(db) < TONE_FLAT) {
        b->s1 = b->s2 = 0.0f;
        return;
    }
    float z1 = b->s1, z2 = b->s2;
    const float b0 = b->b0, b1 = b->b1, b2 = b->b2, a1 = b->a1, a2 = b->a2;
    for (int i = 0; i < n; i++) {
        float x = w[i], y = st_fma(b0, x, z1);
        z1 = st_fma(-a1, y, st_fma(b1, x, z2));
        z2 = st_fma(-a2, y, b2 * x);
        w[i] = y;
    }
    b->s1 = z1;
    b->s2 = z2;
}

/* the capture's two IIRs (clone.c: a biquad in direct form II, in double, x 1000 in and x 0.001 out) as a state
   variable filter in float (Zavalishin's, trapezoidal): the same transfer function, the biquad's bilinear poles as
   g = tan, k = 1 / Q, its zeros as a mix of the high, band and low pass outputs. Its states stay near the signal's
   size where the direct form's grow by 1 / (1 - pole)^2 (the IIR 2 of the captures: a 28 Hz high pass, poles at
   0.996), so float is enough, at a quarter of the double's cost. */
SDRAM_FUNC static int svf_set(struct fsvf *f, const double *c)
{
    double b0 = c[0], b1 = c[1], b2 = c[2], a1 = c[3], a2 = c[4];
    double p = 1.0 + a1 + a2, q = 1.0 - a1 + a2;    /* both > 0 for any stable biquad */
    if (!(p > 0.0 && q > 0.0 && 1.0 - a2 > 0.0))
        return -1;
    double r = p / q, g = (double)st_sqrt((float)r);  /* the float root, then Newton in double (no libm here) */
    g = 0.5 * (g + r / g);
    g = 0.5 * (g + r / g);
    double a0 = 4.0 / q, k = (1.0 - a2) * a0 / (2.0 * g);
    f->g = (float)g;
    f->gk = (float)(g + k);
    f->d = (float)(1.0 / (1.0 + g * (g + k)));
    f->hp = (float)(a0 * (b0 - b1 + b2) * 0.25);
    f->bp = (float)(a0 * (b0 - b2) / (2.0 * g));
    f->lp = (float)(a0 * (b0 + b1 + b2) / (4.0 * g * g));
    f->s1 = f->s2 = 0.0f;
    return 0;
}

static __attribute__((noinline)) void svf_run(struct fsvf *f, float *w)
{
    const float g = f->g, gk = f->gk, d = f->d, ch = f->hp, cb = f->bp, cl = f->lp;
    float s1 = f->s1, s2 = f->s2;
    for (int i = 0; i < BLOCK; i++) {
        float hp = (w[i] - st_fma(gk, s1, s2)) * d;
        float v1 = g * hp, bp = v1 + s1;
        s1 = bp + v1;
        float v2 = g * bp, lp = v2 + s2;
        s2 = lp + v2;
        w[i] = st_fma(cl, lp, st_fma(cb, bp, ch * hp));
    }
    f->s1 = s1;
    f->s2 = s2;
}
/* ---------------------------------------------------------------- the ITCM

   The spectra are read whole every block (the delay line's also written, one partition): from the OCRAM the
   D-cache keeps missing them (the other blocks' state goes through it too), from the ITCM they cost nothing more
   than the products. The IR's go there first, then the delay line's, each while that leaves CODE_POOL_KEEP of
   the module code pool for the modules of the slots after this one and of the next preset, and not when this
   preset is loaded beside a tail (engine/nam_block.c's rule). Otherwise they stay after the state. */
#ifdef CLONE_FAST_POOLS
#include "engine/pools.h"

#define CODE_POOL_KEEP 0x10000u

SDRAM_FUNC static float *itcm_copy(const float *a, uint32_t na, const float *b, uint32_t nb)
{
    uint32_t bytes = (na + nb) * (uint32_t)sizeof(float);
    if (!bytes || pool_shared(POOL_CODE) || pool_room(POOL_CODE) < bytes + CODE_POOL_KEEP)
        return 0;
    uint32_t at = pool_alloc(POOL_CODE, bytes);
    float *p = at ? (float *)pool_ptr(at, bytes) : 0;
    if (p) {
        __builtin_memcpy(p, a, na * sizeof(float));
        __builtin_memcpy(p + na, b, nb * sizeof(float));
    }
    return p;
}

SDRAM_FUNC static void to_itcm(struct fstate *s)
{
    uint32_t n1 = (uint32_t)s->c1.parts * SPEC, n2 = (uint32_t)s->c2.parts * SPEC;
    float *ir = itcm_copy(s->c1.ir, n1, s->c2.ir, n2);
    if (!ir)
        return;
    s->c1.ir = ir;
    s->c2.ir = ir + n1;
    float *fdl = itcm_copy(s->c1.fdl, n1, s->c2.fdl, n2);
    if (!fdl)
        return;
    s->c1.fdl = fdl;
    s->c2.fdl = fdl + n1;
}
#endif
/* ---------------------------------------------------------------- the block */

/* the pools give 8-byte alignment: the state is aligned up to its 32 bytes (the block's state_size has the room) */
static inline struct fstate *fstate_at(void *p)
{
    return (struct fstate *)(((uintptr_t)p + 31u) & ~(uintptr_t)31u);
}

SDRAM_FUNC static int init(void *state, void *buffer, const struct wvfx_env *env, const float *k)
{
    (void)buffer;
    struct fstate *s = fstate_at(state);
    __builtin_memset(s, 0, STATE_SIZE);
    s->gain = level_of(k[0]);
    s->vol = level_of(k[1]);
    s->bass = db_of(k[2]);
    s->mid = db_of(k[3]);
    s->treble = db_of(k[4]);
    s->mix = 1.0f;
    shelf_set(&s->tone[0], s->bass, 0.012594442814588547f, -1.9996827840805054f);
    shelf_set(&s->tone[1], s->mid, 0.08043426275253296f, -1.9870225191116333f);
    treble_set(&s->tone[2], s->treble);
    const uint8_t *d = env->data;
    uint32_t size = d ? env->data_size : 0;
    uint32_t len1 = rd32(d, size, 0x7c), len2 = rd32(d, size, 0x84);
    if (!len1 || !len2)
        return 0;
    s->valid = 1;
    if (size < 0x88 || d[0x12] || d[0x13])
        return 0;                                       /* the original plays these silent */
    for (int k = 0; k < 2; k++) {
        double c[5];
        __builtin_memcpy(c, d + 0x18 + 40 * k, sizeof c);
        s->iir_on[k] = !(c[0] == 1.0 && c[1] == 0.0 && c[2] == 0.0 && c[3] == 0.0 && c[4] == 0.0);
        if (s->iir_on[k] && svf_set(&s->iir[k], c))
            return 0;                                   /* not a stable biquad: silent */
    }
    float p[4];
    __builtin_memcpy(p, d + 0x18 + 0x50, sizeof p);
    s->pa = p[0];
    s->na = -p[1];
    s->pk = -p[2];
    s->nk = p[3];
    int wvcl = clone_long_is(d, size);
    int room1 = wvcl ? LONG_PARTS1 : ORIG_PARTS;
    uint32_t cap2 = wvcl ? LONG_IR2 : ORIG_IR2;
    conv_init(&s->c1, spectra(s), d, size, (int32_t)rd32(d, size, 0x78), 0, len1, room1);
    conv_init(&s->c2, spectra(s) + 2 * s->c1.parts * SPEC, d, size, (int32_t)rd32(d, size, 0x80), 0,
              len2 > cap2 ? cap2 : len2, ROOM - s->c1.parts);
#ifdef CLONE_FAST_POOLS
    if (env->max_frames)                                /* in a chain (the capture screen's A/B keeps to its state) */
        to_itcm(s);
#endif
    return 0;
}

/* the model's states cleared (the block bypassed and faded out): it starts again from rest */
static void conv_clear(struct fconv *c)
{
    __builtin_memset(c->prev, 0, sizeof c->prev);
    if (c->parts)
        __builtin_memset(c->fdl, 0, (uint32_t)c->parts * SPEC * sizeof(float));
}

static void rest(struct fstate *s)
{
    conv_clear(&s->c1);
    conv_clear(&s->c2);
    for (int k = 0; k < 2; k++)
        s->iir[k].s1 = s->iir[k].s2 = 0.0f;
    __builtin_memset(s->up1, 0, sizeof s->up1);
    __builtin_memset(s->up2, 0, sizeof s->up2);
    __builtin_memset(s->dn6, 0, sizeof s->dn6);
    __builtin_memset(s->dn4, 0, sizeof s->dn4);
    s->last6 = s->last4 = 0.0f;
    for (int k = 0; k < 3; k++)
        s->tone[k].s1 = s->tone[k].s2 = 0.0f;
    s->asleep = 1;
}
static void process(void *state, const struct wvfx_io *io)
{
    struct fstate *s = fstate_at(state);
    const float *k = io->knobs;
    s->gain_t = level_of(k[0]);
    s->vol_t = level_of(k[1]);
    s->bass_t = db_of(k[2]);
    s->mid_t = db_of(k[3]);
    s->treble_t = db_of(k[4]);
    s->on = (float)io->enabled;
    s->gain = glide(s->gain, s->gain_t, 0.05000000074505806f);
    s->vol = glide(s->vol, s->vol_t, 0.05000000074505806f);
    if (st_abs(s->bass_t - s->bass) > 0.009999999776482582f) {
        s->bass = glide(s->bass, s->bass_t, 0.10000000149011612f);
        shelf_set(&s->tone[0], s->bass, 0.012594442814588547f, -1.9996827840805054f);
    }
    if (st_abs(s->mid_t - s->mid) > 0.009999999776482582f) {
        s->mid = glide(s->mid, s->mid_t, 0.10000000149011612f);
        shelf_set(&s->tone[1], s->mid, 0.08043426275253296f, -1.9870225191116333f);
    }
    if (st_abs(s->treble_t - s->treble) > 0.009999999776482582f) {
        s->treble = glide(s->treble, s->treble_t, 0.10000000149011612f);
        treble_set(&s->tone[2], s->treble);
    }
    int n = io->frames < BLOCK ? io->frames : BLOCK;
    float w[BLOCK];
    float *pio = io->io;
    if (s->on == 0.0f && s->mix == 0.0f) {              /* off and faded out: the signal passes, the model rests */
        if (!s->asleep)
            rest(s);
        return;
    }
    s->asleep = 0;                                      /* on again: from rest, faded in by the mix */
    if (!s->valid) {
        __builtin_memset(w, 0, sizeof w);
    } else {
        if (n <= 0)
            return;
        for (int i = 0; i < n; i++)
            w[i] = pio[2 * i] * s->gain;
        if (n == BLOCK) {
            if (s->iir_on[0])
                svf_run(&s->iir[0], w);
            conv_run(&s->c1, w);
            saturate(s, w);
            if (s->iir_on[1])
                svf_run(&s->iir[1], w);
            conv_run(&s->c2, w);
        }
        tone_run(&s->tone[0], s->bass, w, n);
        tone_run(&s->tone[1], s->mid, w, n);
        tone_run(&s->tone[2], s->treble, w, n);
        for (int i = 0; i < n; i++)
            w[i] *= s->vol;
    }
    if (s->mix == s->on) {                              /* settled: on, or off (the signal passes) */
        if (s->on != 0.0f)
            for (int i = 0; i < n; i++, pio += 2)
                pio[0] = pio[1] = w[i];
        return;
    }
    for (int i = 0; i < n; i++, pio += 2) {
        s->mix = glide(s->mix, s->on, 0.009999999776482582f);
        pio[0] = st_fma(w[i] - pio[0], s->mix, pio[0]);
        pio[1] = st_fma(w[i] - pio[1], s->mix, pio[1]);
    }
}

/* ---------------------------------------------------------------- the capture's player (clone_fast.h) */

struct fplay {
    struct fstate s;
    float spectra[2 * (CLONE_FAST_PLAY_TAPS / BLOCK) * SPEC];   /* FIR A's delay line and spectra */
};

/* the caller's memory aligned up to the state's 32 bytes */
static struct fplay *fplay_at(void *p)
{
    return (struct fplay *)(((uintptr_t)p + 31u) & ~(uintptr_t)31u);
}

uint32_t clone_fast_play_size(void)
{
    return (uint32_t)sizeof(struct fplay) + 31u;
}

SDRAM_FUNC int clone_fast_play_init(void *p, const double *iir_in, const float *fir_a, int len_a, const float *sat,
                                    const double *iir_out)
{
    struct fplay *q = fplay_at(p);
    struct fstate *s = &q->s;
    __builtin_memset(q, 0, sizeof *q);
    const double *iir[2] = { iir_in, iir_out };
    for (int k = 0; k < 2; k++) {
        const double *c = iir[k];
        s->iir_on[k] = !(c[0] == 1.0 && c[1] == 0.0 && c[2] == 0.0 && c[3] == 0.0 && c[4] == 0.0);
        if (s->iir_on[k] && svf_set(&s->iir[k], c))
            return -1;
    }
    s->pa = sat[0];                                     /* init's, from the slot's A+, A-, k+, k- */
    s->na = -sat[1];
    s->pk = -sat[2];
    s->nk = sat[3];
    if (len_a > CLONE_FAST_PLAY_TAPS)
        len_a = CLONE_FAST_PLAY_TAPS;
    conv_init(&s->c1, q->spectra, 0, 0, 0, fir_a, len_a > 0 ? (uint32_t)len_a : 0u, CLONE_FAST_PLAY_TAPS / BLOCK);
    return 0;
}

SDRAM_FUNC void clone_fast_play(void *p, const float *x, float *z, int n)
{
    struct fstate *s = &fplay_at(p)->s;
    float w[BLOCK];
    for (int i = 0; i < n; i += BLOCK) {
        int m = n - i < BLOCK ? n - i : BLOCK;
        __builtin_memcpy(w, x + i, (uint32_t)m * sizeof(float));
        if (m < BLOCK)
            __builtin_memset(w + m, 0, (uint32_t)(BLOCK - m) * sizeof(float));
        if (s->iir_on[0])
            svf_run(&s->iir[0], w);
        conv_run(&s->c1, w);
        saturate(s, w);
        if (s->iir_on[1])
            svf_run(&s->iir[1], w);
        __builtin_memcpy(z + i, w, (uint32_t)m * sizeof(float));
    }
}

const struct wvfx_desc clone_fast_block = {
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_CLONE, 2),
    .menu = WVFX_CLONE,
    .nparams = 0,
    .flags = WVFX_ENGINE | WVFX_INHERIT,
    .name = "Clone Fast",
    .category = "",
    .params = 0,
    .state_size = STATE_SIZE + 31u,
    .buffer_size = 0,
    .init = init,
    .process = process,
    .poll = 0,
};