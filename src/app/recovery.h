/*
 * Start-up after a crash (platform/safety.h): which preset not to load, and what to tell the user.
 *
 * The power-up preset is skipped (safe mode: an empty chain at its place) when one of its modules crashed soon
 * after the start-up, when the pedal crashed twice in a row with it loaded, or when EXIT is held at power-up.
 * A crash with the CPU overclocked turns the overclock off.
 *
 * And the CPU's temperature while the pedal runs (recovery_thermal), in two lines:
 *   - at 85 C for 3 s with an overclock on, it is turned off (600 MHz, stored so) and the screen says why;
 *   - the sensor's hardware panic at 95 C (plat_temp_panic): the chip resets itself, even with the firmware stuck.
 *     Armed once the die reads under 80 C, so a pedal that restarted hot (the panic, or a crash) does not reset
 *     again and again; the next start-up reports it and runs at 600 MHz (recovery_clock).
 */
#pragma once

#include "model/rig.h"

/* RIG_AVOID_x or a preset index, for rig_init */
int recovery_avoid(void);

/* Before the settings are applied: the overclock (settings.cpu_clock) off, and stored so, when the previous run
   crashed with it on or the chip's watchdog or temperature panic reset the pedal while it was chosen; the core
   stays at 600 MHz. */
struct settings;
void recovery_clock(struct settings *s);

/* A crash in the editor a module carries (ui/block_ui.c): that editor off, stored; the preset is not to blame and loads. */
void recovery_editor(struct settings *s);

/* After the UI is up: explain a crash reset or the safe mode (`started_safe` = rig_init returned 1). */
void recovery_report(const struct rig *r, int started_safe);

/* Main loop, after sysmon_poll: the temperature's two lines above (a second apart). */
void recovery_thermal(struct settings *s);
