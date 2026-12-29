# Firmware update from the running application

waveod writes a firmware update itself, in seconds, instead of handing the pedal to its bootloader for two minutes.
The bootloader is not touched and stays what it always was: the way to install any firmware, and the way back from
anything that goes wrong here.

|                                          | bootloader's update | waveod's own |
| ---------------------------------------- | ------------------- | ------------ |
| a new version (the application changed)  | 113 s               | 19 s         |
| two sectors changed (presets, IRs)       | 113 s               | 1.4 s        |
| the same file again                      | 113 s               | under 1 s, nothing written |
| the pedal leaves the application first   | yes                 | no           |

(Measured on a pedal over USB from waveod Studio, until the writing is done; the pedal then restarts, as after the
bootloader's update, and is back on USB in the new firmware 26 s after the click. A 5 MB update file whose effect
library, IRs and factory presets the flash already held: the application's 2.3 MB sent in 2.6 s and written in
15.1 s, with 35 block erases, 559 sectors programmed and no retry; the rest is finding the pedal. With a sector of
the factory presets and one of the IRs changed as well: 20 s. A file whose four sections all differ is estimated
at 35 to 40 s, not measured.)

## Why the bootloader's is slow, and what is different here

The original update sends the file in 28 000 packets of 180 bytes, each one acknowledged, and erases and writes all
four sections whatever they hold: the application, the effect library, the cabinet IRs and the factory presets, 5 MB
in 4 KB sectors. Measured on the pedal's flash chip (W25Q64JV):

| operation                  | time     |
| -------------------------- | -------- |
| erase a 4 KB sector        | 62 ms    |
| erase a 64 KB block        | 270 ms (17 ms per 4 KB) |
| program 64 KB              | 106 ms   |
| compare 1 MB with the flash | 70 ms   |
| receive 1 MB over USB MIDI | under 1 s |

So the time is the erasing, and most of it is spent on data that did not change. The application runs from RAM (the
bootloader copies it there at start-up), so it can write its own image while it runs, and do it better:

- **A section the flash already holds is not sent at all.** The computer announces each section's size and CRC-32,
  the pedal answers which ones it has. The effect library, the IRs and the factory presets are the same from one
  waveod version to the next, almost always.
- **The others are sent into RAM first** (the looper's memory, 15 MB) and checked there: each section's CRC-32, and
  the application's header and vector table. Nothing is written before the whole file is known to be good.
- **Only the sectors that differ are written**, compared with the flash one by one.
- **A 64 KB block erase** where six or more of a block's sixteen sectors need erasing, **no erase at all** where the
  flash is blank.

## What can never happen

**The bootloader is never written.** Three things each make sure of it on their own:

1. the update only knows four parts of the flash (`fwu_part`, `src/fw/fw_update.c`), and none reaches below
   `0x020000`;
2. the platform's update calls (`flash_update_erase`, `flash_update_program`, `src/platform/flash.h`) refuse every
   address outside the firmware's own areas, whatever the caller asks;
3. the same calls, and the update itself, refuse everything unless the flash chip has the bootloader locked
   (`Startup protection` in GLOBAL › SYSTEM: on at every start-up). With that lock the chip ignores an erase or a
   write below `0x020000`, even from code that got the address wrong.

There is no chip erase in the firmware, and the 64 KB erase is only used on whole blocks of a section's own part:
the factory IRs' part ends in the middle of a block (at `0x73F000`, the original's 0x3F000 bytes: waveod's Clone
slots 25..33 begin one sector after it), and its last fifteen sectors are erased one by one.

| part                | flash               | never touched around it |
| ------------------- | ------------------- | ----------------------- |
| application         | `0x020000–0x2A0000` | the bootloader below; waveod's effect library, its presets and the Clone captures above |
| factory presets     | `0x440000–0x480000` | |
| effect library      | `0x480000–0x700000` | |
| factory IRs         | `0x700000–0x73F000` | Clone slots 25..33 (from `0x740000`), the user IRs and the record store (the original's presets and settings) above |

**A pedal that would start half an application.** The bootloader starts the application only when its section
begins with the mark `5A5A5A5A FFFFFFFF`; otherwise it waits for an update, as if asked to. So the writing goes:

1. the mark's first word is programmed to zero. From here on the bootloader would not start the application;
2. each sector that differs is erased, written and compared with what was sent;
3. every section's CRC-32 is computed again, this time from the flash;
4. the mark is written.

A power cut anywhere between 1 and 4 leaves a pedal that waits in the bootloader's update mode: send the firmware
from waveod Studio (or the original editor) as before waveod had its own update. The mark is taken away before its
sector is erased because an erase that stops half way may leave any of its bytes as they were.

A failure that is not a power cut (an erase or a write the chip did not take: each is tried three times) leaves the
pedal on the update's screen, still running. waveod Studio then restarts it in the bootloader and sends the file
the old way, without asking.

## On the pedal

From the moment an update begins the pedal does nothing else: the sound stops (the audio must not read the flash
while it is written, and the sections wait in the looper's memory, so **a recorded loop is lost**), the controls do
nothing, and the screen shows `FIRMWARE UPDATE` with how far it is and `Do not turn the pedal off.` When the
writing ends the pedal restarts in the new firmware.

If the file is the one the pedal already has, or the pedal refuses it (a file for the original firmware does not
fit the application's part and goes through the bootloader), or the computer goes silent for 15 s before the
writing began, nothing was written and the pedal goes back to playing.

## Protocol

Group `0xF` of the editor protocol, protocol 26 (`src/editor/wv_fw_msgs.c`); waveod Studio does not go by the
number, it asks for the status. Sections are numbered as the update
file orders them: 0 the application, 1 the effect library, 2 the IRs, 3 the factory presets.

| message | request | answer |
| ------- | ------- | ------ |
| `0x1F000030` begin  | `u32 size[4], u32 crc[4]` | status |
| `0x1F000031` data   | `u32 section, u32 offset, bytes` (the section's next bytes, at most `chunk`) | none |
| `0x1F000032` commit | | status: the writing began, or why not |
| `0x1F000033` status | `u32 what` (1: give up, before the writing) | status |

The status is 22 words: `"FWU1"`, the error of this call, the state (0 none, 1 receiving, 2 writing, 3 done,
4 failed), why it failed, whether the mark is there, `have` (bit s: the flash holds section s), the section and
flash offset of a failure, the bytes of each section received so far, the writing's progress (`done`, `total`, in
estimated ms), sectors that differ, block erases, sector erases, sectors programmed, retries, the RAM there is, the
largest `chunk`, and the flash lock's state.

Data messages are not answered one by one: the computer sends 256 KB of them, asks for the status and goes on from
where the pedal says it is (a packet lost on the way makes the pedal ignore what follows, and the sender resumes
there). During an update the pedal answers nothing else of the editor protocol but `info`, and the bootloader
request (`0x0500000E`) when it is not writing.

A pedal that does not answer `0x1F000033` has no such update: waveod Studio uses the bootloader's.

## From the computer

When an update fails: [update_troubleshooting.md](update_troubleshooting.md).

- waveod Studio: `Update firmware` does it by itself. It tries this update on a pedal that runs waveod and falls
  back to the bootloader's when the pedal does not have it, refuses the file or fails.
- Command line: `python -m waveod_studio.usb.fastupdate FW.bin [--dry]` (`--dry` sends and checks, and gives up
  before writing). `python -m waveod_studio.usb.qmeupdate flash FW.bin --jump` is the bootloader's.

## Tests

- `tests/test_fw_update.c` (the PC's flash): what is refused; the plans (nothing for the same file, sectors or a
  block, no erase over blank flash, the IRs' last sectors); the power cut in each operation of an update, one run
  each: no cut may leave a marked application, and the same update sent again must finish the job; each operation
  failing once; and after every run, not a byte changed outside the four parts.
- `tools/check_fwupdate.py FW.bin [--full]` (the emulator): waveod Studio's sender against the real firmware
  image over the emulated USB and flash chip, which accepts the firmware's areas only with the bootloader locked.
- On the pedal: [verification.md](verification.md).
