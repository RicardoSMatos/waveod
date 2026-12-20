/*
 * The capture screen's A/B (ui/screens/scr_capture.c): while it is open the preset's chain is set aside (it keeps
 * its state, nothing in the rig changes) and the guitar plays either
 *
 *   DEVICE  the device in the FX loop: the guitar out of FX SEND and the FX return to the outputs, both as the
 *           capture's recording takes them (engine/latency.h latency_record_start: the converters' words, unity, no
 *           SEND / RETURN volume, no MASTER on the send), so the device is driven as it was captured;
 *   CLONE   a Clone capture (its slot's bytes, capmon_load), its knobs at 50, as a Clone block in a preset plays it.
 *
 * Both reach the outputs at the chain's scale, then MASTER and the output volumes as the preset would: at Gain and
 * Volume 50 a capture made by capture/ (capture_slot) is as loud as the device. A change of side fades out over a
 * block and in over CAPMON_FADE.
 */
#pragma once

#include <stdint.h>

enum capmon_mode { CAPMON_OFF, CAPMON_DEVICE, CAPMON_CLONE };

#define CAPMON_FADE     4               /* blocks */

/* main loop: the side played (CAPMON_CLONE plays silence until a capture is loaded) */
void capmon_set(int mode);
int capmon_get(void);

/* main loop: the capture CLONE plays (a Clone slot's bytes, up to 0x2000; copied): 0, or -1 when they are not a
   Clone capture this engine plays (a NAM capture, nothing); then CLONE is silent. The side playing is held silent
   while the engine is set up. */
int capmon_load(const uint8_t *data, uint32_t size);
void capmon_unload(void);
int capmon_loaded(void);

/* ---- audio interrupt (engine/audio_engine.c) */

/* 1 while a side plays or fades: the chain is not run */
int capmon_active(void);

/* the block's output (io, stereo interleaved, the chain's scale) from the guitar (dry, mono) and the converters' words
   (in: the FX return's); the send for capmon_io. Its first block (nothing playing yet) leaves io as it is: the
   chain's last one, which the engine fades out */
void capmon_block(const int32_t *in, const float *dry, float *io, int frames);

/* after the outputs are written: FX SEND's words (DEVICE: the guitar at unity; else left to the engine) */
void capmon_io(int32_t *out, int frames);
