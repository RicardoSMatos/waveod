/* The capture analysis (capture/capture.h, capture/fit.h): the test signal, a fit against a made-up target and its
   tuning, all bit for bit as recorded (the hashes below, the same on 32- and 64-bit PC builds and, for the fit, from
   the analysis' first version: they give the same bits on every build without fused multiply-adds, the pedal's
   included; the tuning's player has its own, written out and rounded once everywhere: blocks/amps/stock.h st_fma),
   and the fit's refusals. */
#include "test.h"
#include "capture/capture.h"
#include "capture/fit.h"
#include "capture/fit_internal.h"
#include "blocks/clone/clone_fast.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* FNV-1a, 64 bits */
static uint64_t hash(const void *p, uint32_t n)
{
    const uint8_t *b = p;
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint32_t k = 0; k < n; k++)
        h = (h ^ b[k]) * 0x100000001b3ull;
    return h;
}

/* the made-up target, `latency` samples late: a one-pole low-pass, a soft clipper x / (1 + |x|), a one-pole
   high-pass and a 2-tap comb, all in float with + - * / only (the same bits on any build without fused
   multiply-adds) */
static void target(const float *x, float *y, uint32_t n, uint32_t latency)
{
    float lp = 0.0f, hp_x = 0.0f, hp_y = 0.0f, last = 0.0f;
    memset(y, 0, (size_t)n * 4u);
    for (uint32_t t = 0; t + latency < n; t++) {
        lp = lp + 0.35f * (x[t] - lp);
        float d = lp * 6.0f;
        float s = d / (1.0f + (d < 0.0f ? -d : d)) * 0.4f;
        hp_y = 0.995f * (hp_y + s - hp_x);
        hp_x = s;
        y[t + latency] = hp_y + 0.3f * last;
        last = hp_y;
    }
}

void test_capture(void)
{
    uint32_t size = 40u << 20;
    void *mem = malloc(size);
    struct capture_region r = { mem, size };
    CHECK(mem && capture_begin(&r, 1) == CAPTURE_OK, "the capture heap");
    if (!mem)
        return;
    float *sent = capture_buffer(CAPTURE_FRAMES), *ret = capture_buffer(CAPTURE_FRAMES);
    static union { struct fit_record rec; uint8_t b[CAPTURE_BLOB]; } buf;    /* aligned for the record's doubles */
    uint8_t *out = buf.b;
    struct capture_stats s;

    /* the two test signals */
    capture_signal(sent, CAPTURE_FRAMES, 1.0f, 1);
    uint64_t h1 = hash(sent, CAPTURE_FRAMES * 4u);
    capture_signal(sent, CAPTURE_FRAMES, 1.0f, 0);
    uint64_t h0 = hash(sent, CAPTURE_FRAMES * 4u);
    CHECK(h0 == 0x2dc358f67d3a152full, "test signal 0: hash %016llx", (unsigned long long)h0);
    CHECK(h1 == 0x15eb7255dc9f166cull, "test signal 1: hash %016llx", (unsigned long long)h1);

    /* a fit against the made-up target (the signal at the pedal's level), with a cabinet */
    capture_signal(sent, CAPTURE_FRAMES, 3.75f, 0);
    target(sent, ret, CAPTURE_FRAMES, 100);
    memset(out, 0xEE, CAPTURE_BLOB);
    int e = capture_fit(sent, ret, CAPTURE_FRAMES, 100, 1, out);
    capture_get_stats(&s);
    const struct fit_record *rec = &buf.rec;
    uint64_t hf = hash(out, CAPTURE_BLOB);
    CHECK(e == CAPTURE_OK && s.status == FIT_OK, "the fit: %d, status %u", e, s.status);
    CHECK(out[0] == 0xEE && out[17] == 0xEE, "the record's head is the caller's");
    CHECK(rec->fir_a_len == 128 && rec->fir_b_off == 128 && rec->fir_b_len == 2048, "the IRs' lengths: %d, %d",
          (int)rec->fir_a_len, (int)rec->fir_b_len);
    CHECK(rec->sat[0] > 0.0f && rec->sat[1] > 0.0f && rec->sat[2] > 0.0f && rec->sat[3] > 0.0f,
          "a saturation: %g %g %g %g", rec->sat[0], rec->sat[1], rec->sat[2], rec->sat[3]);
    CHECK(hf == 0x9bb124087e0ce036ull, "the capture: hash %016llx", (unsigned long long)hf);
    CHECK(s.heap_live == 2u * (((CAPTURE_FRAMES * 4u + 15u) & ~15u) + 16u), "everything freed but the signals (%u)",
          s.heap_live);

    /* the tuning's player (Clone Fast's, blocks/clone/clone_fast.h) against the analysis' model in double where it
       can be (IIRs, FIR A) on 2 s of the noise, FIR A whole and cut to 100 taps, n not a multiple of 64 */
    {
        static struct fit fm;
        memcpy(fm.sat, rec->sat, sizeof fm.sat);
        int n = 2 * 44100 + 17, lens[2] = { rec->fir_a_len, 100 };
        const float *x = sent + 6 * 44100 + 22050;
        float *y = malloc((size_t)n * 4u), *z = malloc((size_t)n * 4u), *u = malloc((size_t)n * 4u);
        void *play = malloc(clone_fast_play_size());
        for (int k = 0; k < 2 && y && z && u && play; k++) {
            const float *h = rec->data + rec->fir_a_off;
            fit_iir_run(&rec->iir_in, x, u, n);
            for (int i = 0; i < n; i++) {
                double s = 0.0;
                for (int j = 0; j < lens[k] && j <= i; j++)
                    s += (double)h[j] * (double)u[i - j];
                y[i] = (float)s;
            }
            fit_model_nonlinear(&fm, y, n, y);
            fit_iir_run(&rec->iir_out, y, y, n);
            int bad = clone_fast_play_init(play, &rec->iir_in.b0, h, lens[k], rec->sat, &rec->iir_out.b0);
            clone_fast_play(play, x, z, n);
            double e = 0.0, p = 0.0;
            for (int i = 0; i < n; i++) {
                e += ((double)z[i] - (double)y[i]) * ((double)z[i] - (double)y[i]);
                p += (double)y[i] * (double)y[i];
            }
            double db = 10.0 * log10(e / p + 1e-30);
            CHECK(!bad && p > 1.0 && db < -90.0, "the tuning's player, FIR A of %d taps: %.1f dB from the model", lens[k],
                  db);
        }
        free(y), free(z), free(u), free(play);
    }

    /* the tuning after it (a short search: 25 scores), bit for bit as recorded */
    struct fit_tune_info ti;
    int t = capture_tune(sent, ret, CAPTURE_FRAMES, 100, 1, 25, out, &ti);
    capture_get_stats(&s);
    uint64_t ht = hash(out, CAPTURE_BLOB);
    CHECK(t == FIT_TUNE_DONE && ti.evals == 25, "the tuning: %d, %d scores", t, ti.evals);
    CHECK(ti.end < ti.start && ti.check_after < ti.check_before, "the tuning: score %.2f -> %.2f, check %.2f -> %.2f",
          ti.start, ti.end, ti.check_before, ti.check_after);
    CHECK(rec->fir_a_len == 256 && rec->fir_b_off == 256 && rec->fir_b_len == 1024, "the tuned IRs' lengths: %d, %d",
          (int)rec->fir_a_len, (int)rec->fir_b_len);
    CHECK(out[0] == 0xEE && out[17] == 0xEE, "the tuned record's head is the caller's");
    CHECK(ht == 0xe96646462a5a7d4eull, "the tuned capture: hash %016llx", (unsigned long long)ht);
    CHECK(s.heap_live == 2u * (((CAPTURE_FRAMES * 4u + 15u) & ~15u) + 16u), "the tuning freed everything (%u)",
          s.heap_live);

    /* nothing came back: a record with NaNs, refused */
    memset(ret, 0, CAPTURE_FRAMES * 4u);
    e = capture_fit(sent, ret, CAPTURE_FRAMES, 100, 0, out);
    capture_get_stats(&s);
    CHECK(e == CAPTURE_FAILED && s.status == FIT_NOT_FINITE, "a silent return: %d, status %u", e, s.status);

    /* too short for the latency, a rate the analysis does not take: refused, the record untouched */
    memset(out, 0xEE, CAPTURE_BLOB);
    e = capture_fit(sent, ret, CAPTURE_FRAMES, 44101, 0, out);
    capture_get_stats(&s);
    CHECK(e == CAPTURE_FAILED && s.status == FIT_TOO_SHORT && out[CAPTURE_BLOB - 1] == 0xEE,
          "50 s after a latency of 1 s: %d, status %u", e, s.status);
    CHECK(fit_analysis(sent, ret, CAPTURE_FRAMES, 0, 48000, 0, &buf.rec) == FIT_BAD_RATE &&
              out[CAPTURE_BLOB - 1] == 0xEE,
          "48 kHz: refused");
    free(mem);
}
