# Pro EQ (EQ › EQ)

The global EQ as a block, so it can go anywhere in the chain: `src/blocks/pro_eq.c`, built as a module for waveod's
library (id `WVFX_ID(EQ, 1)`, `tools/wvfx.py build src/blocks/pro_eq.c`). `tools/portfw.py` puts it in the update
file with waveod's other effects, so it comes with the firmware and needs no ITCM.

## Signal path

The global EQ's (`dsp/global_eq.c`), stereo: eight biquads in series, then the level.

1. Low Cut: a high-pass;
2. Low Shelf;
3. Band 1..4: peaking;
4. High Shelf;
5. High Cut: a low-pass;
6. Level: x 2 Level / 100 (50 = unity, 100 = +6 dB, 0 = silence).

The designs are the global EQ's (Audio EQ Cookbook, `dsp/biquad.c`: w = Hz 2 pi / 44100, 10^(dB / 40)), and so is
the filter: direct form I, the sum in the same order, divided by a0 per sample. The sine, cosine and exponential
are the stock ports' (`blocks/amps/stock.h`), since a module has no libm; with the knobs still the output is the
global EQ's for the same settings to 1e-4 (`tests/test_pro_eq.c`, every stage on).

## Knobs

The global EQ has 31 parameters (each stage's switch, frequency, Q and gain, and the level) and a preset slot held 15
knob words when this block was made (32 since, docs/blocks.md). It stays within the 15, so every waveod runs it:

- the Q is fixed at the global EQ's default, 0.71, for every stage;
- the switches are the knobs' ends: Low Cut is off at its minimum and High Cut at its maximum (they read `Off`,
  display formats `WVFX_FMT_OFF_AT_MIN` / `WVFX_FMT_OFF_AT_MAX`); a shelf or a band at 0 dB is left out, which is
  what the global EQ's filter gives there (b = a, the identity).

| Knob | Range | Default |
|---|---|---|
| Low Cut | Off (19), 20..20000 Hz | Off |
| Lo Shelf Freq, Lo Shelf Gain | 20..20000 Hz, -20..+20 dB | 80 Hz, 0 dB |
| Band 1..4 Freq, Band 1..4 Gain | 20..20000 Hz, -20..+20 dB | 100, 500, 1000, 5000 Hz, 0 dB |
| Hi Shelf Freq, Hi Shelf Gain | 20..20000 Hz, -20..+20 dB | 8000 Hz, 0 dB |
| High Cut | 20..19999 Hz, Off (20000) | Off |
| Level | 0..100 | 50 |

Steps of 1 Hz and 1 dB, as the global EQ's; the encoders accelerate.

## On the pedal

The edit screen has a `Curve` button: the block's response with a handle on each stage, to drag (sideways the
frequency, up or down the gain) or to select and turn on the dock. It is the block's own editor
(`ui/editors/pro_eq_editor.c`, [blocks.md](blocks.md)).

## No clicks

- A frequency glides in octaves and a gain in dB, a quarter of the way per block (about 6 ms to settle), the stage
  designed again at each block while it moves; once there it takes the knob's value itself.
- A cut switched on or off fades over one block (x + (y - x) m); switched on, its filter starts from rest.
- A band at 0 dB is skipped with its state cleared; that is the identity's own state, so it comes back without a step.
- The level and the bypass move over one block. Bypassed, the input passes as it is; back from bypass, the filters
  start from rest under the fade.

## Cost

616 bytes of state, no buffer, 5.1 KB of code. At its defaults it does nothing (the input bit for bit). With every
stage on: 8 stages x 2 channels x 64 frames of a five-term sum and a division, about the global EQ's own cost. Not
measured on the pedal yet (`python tools/bench.py src/blocks/pro_eq.c@0=90,2=4,4=-6,13=12000 --watch`).

## Verification

`tests/test_pro_eq.c` (host): the descriptor and the cuts' `Off` text; at its defaults the input bit for bit; the
global EQ's output with every stage on (largest difference under 1e-4); bypass bit for bit, one block of fade when
switched off; knobs jumping every block and the bypass toggling, finite and bounded, no step from one sample to the
next above 0.5 on a 0.25 tone. `tools/check_ownfw.py` (emulator): in EQ's catalog once, plays.
