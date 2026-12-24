/*
 * The one reading of what each block does to the level (model/levels.h), for whoever shows it: the pedal's Levels
 * screen and the PC editor (editor/wv_levels_msgs.c). The audio engine's taps (engine/level_taps.h) have one
 * reader and one chain watched, so the frames are read here, in the main loop, and both look at the same columns.
 *
 * The engine measures while someone looks: the screen from when it shows until it leaves (hold / release), the
 * editor for LEVELS_LEASE_MS after each of its requests (an editor that stops asking, or is unplugged, stops the
 * measuring by itself). With no one looking the audio interrupt pays nothing.
 *
 * What is kept follows the preset: another preset or another chain (blocks placed, moved, removed) forgets every
 * reading; anything else that sets a level (a knob, a block on / off, the volume, a scene, wherever it was changed
 * from) empties the window, the readings shown staying until the next played frame replaces them.
 */
#pragma once

#include "model/levels.h"
#include "model/rig.h"

#define LEVELS_LEASE_MS 1500            /* an editor's request keeps the measuring on for this long */

/* The pedal's screen shows / left. */
void levels_live_hold(const struct rig *r, uint32_t now_ms);
void levels_live_release(void);

/* The editor asked for the reading. */
void levels_live_lease(const struct rig *r, uint32_t now_ms);

/* Main loop: start or stop the measuring, follow the preset, take the engine's frames. */
void levels_live_poll(const struct rig *r, uint32_t now_ms);

const struct levels *levels_live(void);
int levels_live_on(void);               /* the engine is measuring */
/* Moves whenever what a reader would show changed: the columns, a reading, live turning held. */
uint32_t levels_live_rev(void);
