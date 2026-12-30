/*
 * fmaf for what is built to WebAssembly (sdk/wvfx_preview.c, sdk/wvui_wasm.c): a definition, so one file of a module
 * includes it. libm.c's own is the FPU's instruction and is left out there (-Dfmaf=arm_fmaf).
 */
#pragma once

#include <stdint.h>

/* The Cortex-M7's fused multiply-add, which WebAssembly does not have (the compiler's own would call this one). The
   product is exact in double; the sum is rounded to odd there, so the rounding to float is the only one. */
float fmaf(float a, float b, float c)
{
    double p = (double)a * b, s = p + c, t = s - p, err = (p - (s - t)) + ((double)c - t);
    if (err != 0.0) {
        union { double d; uint64_t u; } v = { s };
        if (!(v.u & 1))
            v.u += (err > 0.0) == (s > 0.0) ? 1 : (uint64_t)-1;
        s = v.d;
    }
    return (float)s;
}
