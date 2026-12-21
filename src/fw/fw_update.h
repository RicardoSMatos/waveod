/*
 * Firmware update written by waveod itself, several times faster than the bootloader's.
 *
 * The application runs from RAM (the bootloader copies it there), so it can write its own image in the flash
 * while it runs. The bootloader's own update stays as it is and is the way back from anything that goes wrong
 * here: it starts the application only when the application section begins with its mark, 5A5A5A5A FFFFFFFF
 * (its start-up check, 0x60002B86), and waits for an update otherwise. So the mark is taken away before the
 * first byte changes and written back after everything else was written and read back: a power cut in between
 * leaves a pedal that waits for an update, as after the bootloader's own "update" request.
 *
 * What is written, and what never is:
 *   - the four sections of an update file, each inside its own part of the flash (fwu_part): the application
 *     0x020000-0x2A0000 (up to waveod's effect library), the factory presets 0x440000-0x480000, the effect
 *     library 0x480000-0x700000 and the factory IRs 0x700000-0x73F000 (the original's 0x3F000 bytes; waveod's Clone
 *     slots 25..33 begin one sector after it, fw/flash_map.h FLASH_CLONE_EXT);
 *   - never the bootloader (0x000000-0x020000): no part reaches it, platform/flash.h's update calls refuse it,
 *     and nothing starts unless the chip itself has it locked (flash_lock_state);
 *   - never waveod's library and presets, the Clone captures (both areas), the user IRs or the record store.
 *
 * Where the time goes (measured on the pedal): erasing a 4 KB sector takes 62 ms and a 64 KB block 270 ms,
 * programming 64 KB 106 ms, comparing with the flash almost nothing. So:
 *   - fwu_begin: the sections' sizes and CRC-32s. A section the flash already holds (the effects, IRs and factory
 *     presets seldom change) is not sent at all;
 *   - fwu_data: the others, in order, into RAM. Nothing is written yet;
 *   - fwu_commit: each section's CRC-32 and the application's header are checked in RAM, and the writing is
 *     planned: only the sectors that differ from the flash, a block erase where it is faster than its sectors,
 *     no erase where the flash is blank;
 *   - fwu_step: one flash operation at a time (the caller keeps the screen and the USB alive in between): the
 *     mark off, each sector erased, written and compared, every section's CRC-32 read from the flash, the mark.
 */
#pragma once

#include <stdint.h>

#define FWU_SECTIONS        4
enum { FWU_MCU, FWU_DSP, FWU_IR, FWU_BANK };        /* the update file's order */
#define FWU_SECTOR          0x1000u
#define FWU_BLOCK           0x10000u
#define FWU_MARK            0x5a5a5a5au             /* the bootloader's "application valid", then FFFFFFFF */
#define FWU_MAX_SECTORS     1407u                   /* all four parts: 640 + 640 + 63 + 64 */

enum fwu_state { FWU_IDLE, FWU_RECEIVING, FWU_WRITING, FWU_DONE, FWU_FAILED };

enum fwu_error {
    FWU_OK,
    FWU_E_STATE,            /* not the moment for this call */
    FWU_E_LOCK,             /* the bootloader is not locked in the chip */
    FWU_E_SIZE,             /* a section empty or larger than its part of the flash, or than the RAM given */
    FWU_E_RANGE,            /* data that is not the section's next bytes */
    FWU_E_INCOMPLETE,       /* commit before every section came */
    FWU_E_CRC,              /* a section in RAM does not have the CRC-32 announced */
    FWU_E_HEADER,           /* the application's header or vector table is not one the bootloader can start */
    FWU_E_UNMARK,           /* the mark could not be taken away */
    FWU_E_ERASE,
    FWU_E_PROGRAM,
    FWU_E_VERIFY,           /* a section read back from the flash differs */
    FWU_E_MARK,             /* everything is written, the mark could not be */
};

struct fwu_status {
    uint8_t state;          /* enum fwu_state */
    uint8_t error;          /* enum fwu_error: why FWU_FAILED, or the last refused call */
    uint8_t marked;         /* 1 while the application section has its mark (the bootloader would start it) */
    uint8_t have;           /* bit s: the flash already held section s at fwu_begin (nothing to send) */
    uint8_t section;        /* where the error was */
    uint32_t offset;        /* flash offset of the error */
    uint32_t got[FWU_SECTIONS];     /* bytes of each section received (its size where the flash holds it) */
    uint32_t done, total;   /* the writing, in estimated ms */
    uint32_t sectors;       /* sectors that differ */
    uint32_t block_erases, sector_erases, programs, retries;
};

/* The part of the flash section `s` may use: [*base, *limit). */
void fwu_part(int s, uint32_t *base, uint32_t *limit);

/* Start (again, from any state but the writing): `size` and `crc` of each section as in the update file, `ram`
   of `room` bytes where the sections the flash does not hold wait (all four fit in the sum of their sizes).
   0, or an enum fwu_error; fwu_status tells which sections to send. */
int fwu_begin(uint8_t *ram, uint32_t room, const uint32_t size[FWU_SECTIONS], const uint32_t crc[FWU_SECTIONS]);

/* The next `n` bytes of section `s`, which start at `offset` of it. 0, or an enum fwu_error (FWU_E_RANGE: not
   the next ones, see fwu_status's got). */
int fwu_data(int s, uint32_t offset, const uint8_t *data, uint32_t n);

/* Check what came and plan the writing. 0 (then FWU_WRITING, or FWU_DONE when the flash already holds it all),
   or an enum fwu_error with nothing written. */
int fwu_commit(void);

/* One operation of the writing; the state after it. The flash must not be read by anything else meanwhile. */
int fwu_step(void);

void fwu_status(struct fwu_status *out);

/* Forget everything (not while writing: -1). */
int fwu_reset(void);
