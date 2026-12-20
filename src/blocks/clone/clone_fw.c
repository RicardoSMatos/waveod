/*
 * clone.c as the firmware links it (clone_long_block, the engine of the long IR 2 Clone captures): its code, its
 * FFTs and tables (clone_fft.h, clone_tables.h) in SDRAM (cached), not in the ITCM, which has no room for its
 * 20 KB. The pragma comes before the includes on purpose, so the header's static functions and tables go there
 * too; they are this file's own copies. Built as a module (tools/check_stock.py, tools/portfw.py) or on the PC,
 * clone.c is compiled alone, where it lands as usual.
 */
#include "platform/sdram_code.h"
#include "clone.c"
