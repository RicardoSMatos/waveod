/*
 * clone_fast.c as the firmware links it (clone_fast_block, the engine of the Clone captures that are not NAM ones):
 * its spectra may go to the module code pool (CLONE_FAST_POOLS); its set-up (init, the spectra's placement) in
 * SDRAM (SDRAM_FUNC), the per-block code where the app's code goes (the ITCM). Built as a module (tools/bench.py)
 * clone_fast.c is compiled alone, with its spectra after its state.
 */
#include "platform/sdram.h"
#define CLONE_FAST_POOLS 1
#include "clone_fast.c"