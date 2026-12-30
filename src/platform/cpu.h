/* What a measurement needs from the CPU (engine/bench.c), and code copied to run (ui/block_ui.c). */
#pragma once

#include <stdint.h>

/* Interrupts off (PRIMASK set); returns what cpu_irq_restore takes. */
uint32_t cpu_irq_disable(void);
void cpu_irq_restore(uint32_t state);

/* The whole data cache cleaned and invalidated: the next accesses miss (nothing without a cache). */
void cpu_dcache_flush(void);

/* `n` bytes written at `p` are code about to run: out of the data cache, and nothing older in the instruction cache. */
void cpu_code_written(const void *p, uint32_t n);
