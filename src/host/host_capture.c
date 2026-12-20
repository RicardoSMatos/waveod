/* Simulator: no capture analysis (capture/capture.c keeps addresses in 32-bit words: the firmware and
   tools/capture_host.c, a 32-bit PC build, run it). Every call says there is no memory for it. */
#include "capture/capture.h"

int capture_begin(const struct capture_region *areas, int n)
{
    (void)areas;
    (void)n;
    return CAPTURE_NO_MEMORY;
}

float *capture_buffer(uint32_t frames)
{
    (void)frames;
    return 0;
}

void capture_signal(float *dst, uint32_t n, float level, int type)
{
    (void)level;
    (void)type;
    for (uint32_t k = 0; k < n; k++)
        dst[k] = 0.0f;
}

int capture_fit(const float *sent, const float *ret, uint32_t n, uint32_t latency, int cab, uint8_t *out)
{
    (void)sent;
    (void)ret;
    (void)n;
    (void)latency;
    (void)cab;
    (void)out;
    return CAPTURE_NO_MEMORY;
}

void capture_get_stats(struct capture_stats *s)
{
    *s = (struct capture_stats){ 0 };
}
