/*
 * Crash protection.
 *
 * A fault (HardFault, MemManage, BusFault, UsageFault, NMI or an interrupt nobody handles) or a main loop that
 * stops running silences the outputs, writes a short record of what happened where a warm reset keeps it, and
 * restarts the pedal. The next start-up reads the record (safety_last_crash) and can avoid the preset that
 * crashed.
 *
 * Two watchdogs, both armed at the end of the start-up (safety_arm):
 *   - a software one in the 1 ms tick: the main loop must call safety_feed at least every SAFETY_FEED_MS; it
 *     records the code that was running (the audio interrupt, a module...) before it resets;
 *   - the chip's RTWDOG as a backstop (SAFETY_HW_MS), for when interrupts no longer run at all.
 * Long operations of the main loop (flash erases, a chain rebuild) feed it on the way.
 */
#pragma once

#include <stdint.h>

#define SAFETY_FEED_MS 1500
#define SAFETY_HW_MS   3000
#define SAFETY_NONE    0xff         /* no preset / slot known */

enum crash_cause {
    CRASH_NONE,
    CRASH_HARDFAULT,
    CRASH_MEMMANAGE,
    CRASH_BUSFAULT,
    CRASH_USAGEFAULT,
    CRASH_NMI,
    CRASH_IRQ,                      /* an interrupt without a handler */
    CRASH_WATCHDOG,                 /* the main loop stopped (software watchdog) */
    CRASH_HW_WATCHDOG,              /* the RTWDOG reset the chip (seen at start-up, nothing recorded) */
    CRASH_CLOCK,                    /* a core clock change did not finish: pc = its stage, detail = the MHz */
    CRASH_TEMPERATURE,              /* the die's temperature panic reset the chip (plat_temp_panic; seen at start-up,
                                       nothing recorded) */
};

struct crash_info {
    uint8_t cause;                  /* enum crash_cause */
    uint8_t count;                  /* crashes in a row, each soon after the start-up before it */
    uint8_t preset;                 /* preset loaded then (0..239), SAFETY_NONE */
    uint8_t slot;                   /* chain slot running then (0..11), SAFETY_NONE */
    uint8_t in_audio;               /* the audio interrupt was running */
    uint32_t pc;                    /* code address, 0 when unknown */
    uint32_t detail;                /* CFSR for faults, the interrupt number for CRASH_IRQ */
    uint32_t uptime_s;              /* seconds since that start-up */
    uint8_t clock;                  /* the core clock choice then (safety_note_clock; 0 = 600 MHz) */
    uint32_t editor;                /* the block whose module's editor was running (safety_editor), 0 = none */
};

/* Read the record left by the previous run and clear it; 1 when that run ended in a crash. */
int safety_last_crash(struct crash_info *out);

/* Start the watchdogs (end of the start-up). */
void safety_arm(void);

/* The main loop is alive. */
void safety_feed(void);

/* One long computation of the main loop that cannot feed on the way (a capture's analysis, capture/capture.h):
   for at most `ms` the 1 ms tick feeds both watchdogs itself, so a main loop stuck past that still resets the
   pedal. 0 = done, back to the main loop's feeding (and fed now). */
void safety_busy(uint32_t ms);

/* Before a deliberate reset into the bootloader: the watchdogs off. */
void safety_disarm(void);

/* Context the record keeps: the loaded preset, and the slot whose module code runs (main loop: Init; audio
   interrupt: Process). SAFETY_NONE when none. */
void safety_note_preset(int index);

/* The core clock in use (the settings' choice, 0 = 600 MHz, 1..7 an overclock): a crash record keeps it, so the
   next start-up can leave the overclock off. */
void safety_note_clock(int choice);

/* A core clock change in progress: the record holds CRASH_CLOCK with its stage (1..), so a reset in the middle of
   it (a hang with interrupts off ends in the RTWDOG) says where; stage 0 clears the record once the core runs. */
void safety_clock_stage(int stage, uint32_t mhz);

/* SRC_SRSR as this start-up found it (the reset's cause), for the diagnostics. */
uint32_t safety_reset_status(void);

/* Where this start-up found the record (bit 0 SNVS, 1 OCRAM, 2 SDRAM) and, bit 7, whether the SNVS registers keep
   a write at all: which copy survives a reset on the pedal, for the diagnostics. */
unsigned safety_record_places(void);
extern volatile uint8_t safety_slot_main, safety_slot_audio;

/* ... and the id of the block whose editor runs, code of its module (ui/block_ui.c); 0 = none. */
extern volatile uint32_t safety_editor;

/* Watchdog state for the diagnostics: 0 = off, else the RTWDOG clock measured at start-up in Hz. */
uint32_t safety_watchdog_hz(void);
/* The RTWDOG clock measured at start-up in Hz, also when the watchdog stayed off (0 = it did not count). */
uint32_t safety_watchdog_measured_hz(void);

/* Deliberate failures, to check the protection on the pedal: */
enum safety_test {
    SAFETY_TEST_FAULT,              /* an undefined instruction in the main loop */
    SAFETY_TEST_HANG,               /* the main loop stops, interrupts keep running */
    SAFETY_TEST_HANG_IRQ_OFF,       /* the main loop stops with interrupts off: only the RTWDOG helps */
};
void safety_test(enum safety_test kind);
