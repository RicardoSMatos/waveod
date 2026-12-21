/*
 * A whole capture (capture/capture_run.h).
 */
#include "capture/capture_run.h"
#include "sdk/wvfx.h"
#include <string.h>
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

extern const struct wvfx_desc clone_long_block;     /* blocks/clone/clone.c */

int capture_device(const uint8_t *dev, uint32_t size, const float *in, float *out, uint32_t n, uint32_t latency)
{
    float *state = capture_buffer((clone_long_block.state_size + 3u) / 4u + 2u);
    uint8_t *copy = (uint8_t *)capture_buffer((size + 3u) / 4u);       /* aligned for the engine's loads */
    if (!state || !copy)
        return -1;
    memcpy(copy, dev, size);
    void *st = (void *)(((uintptr_t)state + 7u) & ~(uintptr_t)7u);
    struct wvfx_env env;
    memset(&env, 0, sizeof env);
    env.data = copy;
    env.data_size = size;
    float knobs[16];
    for (int k = 0; k < 16; k++)
        knobs[k] = 50.0f;
    clone_long_block.init(st, 0, &env, knobs);
    float io[2 * 64];
    for (uint32_t k = 0; k < latency && k < n; k++)
        out[k] = 0.0f;
    for (uint32_t t = 0; t < n; t += 64) {
        for (uint32_t k = 0; k < 64; k++)
            io[2 * k] = io[2 * k + 1] = t + k < n ? in[t + k] : 0.0f;
        struct wvfx_io w;
        memset(&w, 0, sizeof w);
        w.frames = 64;
        w.io = io;
        w.knobs = knobs;
        w.enabled = 1;
        clone_long_block.process(st, &w);
        for (uint32_t k = 0; k < 64; k++)
            if (t + k + latency < n)
                out[t + k + latency] = io[2 * k];
    }
    return 0;
}

int capture_run(struct capture_run *r)
{
    r->latency = -1;
    r->match = 0.0f;
    r->peak = 0;
    r->tuned = -1;
    memset(&r->tune, 0, sizeof r->tune);
    memset(r->hash, 0, sizeof r->hash);
    const uint32_t n = CAPTURE_FRAMES;
    float *sent = capture_buffer(n), *ret = capture_buffer(n);
    uint8_t *blob = (uint8_t *)capture_buffer(CAPTURE_BLOB / 4u);
    if (!sent || !ret || !blob)
        return RUN_NO_MEMORY;

    /* 1, 2: the signal out, the device's answer back (the chain's scale) */
    capture_signal(sent, n, (float)(CAPTURE_LEVEL / CAPTURE_SCALE), 0);
    if (r->dev) {
        if (capture_device(r->dev, r->dev_size, sent, ret, n, r->dev_latency))
            return RUN_NO_MEMORY;
    } else {
        int e = r->rec ? r->rec(r->ctx, sent, ret, n, &r->peak) : RUN_RECORD_FAILED;
        if (e)
            return e;
        if (r->peak >= RUN_CLIP_WORD)
            return RUN_CLIPPED;
        if (r->peak < RUN_QUIET_WORD)
            return RUN_NO_SIGNAL;
    }

    if (r->cancel && *r->cancel)
        return RUN_CANCELLED;

    /* 3: the loop's latency */
    r->latency = capture_latency(sent, ret, n, &r->match);
    if (r->latency < 0)
        return RUN_NO_SIGNAL;

    /* 4: the analysis' scale */
    capture_signal(sent, n, CAPTURE_LEVEL, 0);
    for (uint32_t i = 0; i < n; i++)
        ret[i] = (float)((double)ret[i] * CAPTURE_SCALE);
    r->hash[0] = capture_hash(sent, n * 4u);

    /* 5: the analysis, the tuning, the slot */
    memset(blob, 0, CAPTURE_BLOB);
    int e = capture_fit(sent, ret, n, (uint32_t)r->latency, r->cab, blob);
    r->hash[1] = capture_hash(ret, n * 4u);
    r->hash[2] = capture_hash(blob, CAPTURE_BLOB);
    if (r->cancel && *r->cancel)            /* also an analysis the progress hook stopped */
        return RUN_CANCELLED;
    if (e)
        return e == CAPTURE_NO_MEMORY ? RUN_NO_MEMORY : RUN_FAILED;
    if (r->budget > 0) {
        r->tuned = capture_tune(sent, ret, n, (uint32_t)r->latency, r->cab, r->budget, blob, &r->tune);
        if (r->tune.stopped)                /* the progress hook ended it: dropped */
            return RUN_CANCELLED;
    }
    r->hash[3] = capture_hash(blob, CAPTURE_BLOB);
    if (capture_slot(blob, r->slot))
        return RUN_BAD_CAPTURE;
    r->hash[4] = capture_hash(r->slot, CAPTURE_SLOT);
    return RUN_OK;
}
