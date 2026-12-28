# Poly Organ (FX › Poly Organ)

A drawbar organ played by the guitar, chords included, on the multi-resolution vocoder of Poly Shift
(`shifter/mrv.h`, docs/poly_shift.md). A module of its own (`src/blocks/poly_organ.c`).

It took the place of an earlier organ built on a filter bank (the Pitch Pedal's former Poly engine, removed
from the repository): "the filter bank's" below is that block, measured in the same runs before it went. It had the same knobs.

## How

- **The drawbars are voices of the vocoder.** The engine analyses the input once (five tiers, each with its
  frames, its peaks and their regions). A drawbar is one more copy of every region into the tier's output
  spectrum, moved to the drawbar's multiple of the partial's frequency (1/2, 3/2, 1, 2, 3, 4, 5, 6 and 8) and
  turned by its own angle (`MV_VOICES` 9). The copies add up in the same spectrum, so the nine drawbars share
  the inverse transform, the overlap and the pyramid on the way up. Every partial of what is played gets the
  series, so a chord comes out as an organ chord.
  - A drawbar at 0 is not made.
  - With the filter bank each band puts out one clean sinusoid per harmonic; here the output is the input's own
    spectrum moved, so a partial keeps its shape (its beats, its vibrato in Hz).
- **A partial's level** (`MV_PGAIN` in the engine: one gain per region, on all its copies):
  - **Attack / Release:** a level per input bin follows the peak's magnitude from frame to frame, up at Attack's
    pace and down at Release's; the region's gain is that level over the magnitude, +12 dB at most. So a partial
    swells in, and is held up for a while when the string stops. Where a tier plays nothing the level falls
    with Release. A partial handed from one tier to the next (docs/poly_shift.md) takes its gain with it.
  - **Tone:** the gain rolls off above 500 Hz .. 8 kHz by the partial's frequency (4th order). Low Tone means only
    the notes' fundamentals and first partials make the organ.
- **Sustain:** a compressor on the input's level (5 ms up, 150 ms down) towards -40 dBFS RMS, up to +24 dB, gated
  under -60 dBFS: 0 % follows the string, 100 % holds the organ flat. It is the voices' level in the engine.
- **The level:** the drawbars' sum is normalised (1 / the root of the sum of their squares); a drawbar step is
  3 dB; a drawbar pulled glides over ~10 ms. The whole is 3 dB up, which is the filter bank's level on recordings
  (there a partial between two bands sounds in both).
- **Output rates** (`MV_MUL4` in the engine). A tier's band ends at bin 50 of its 128, and its output at 0.9 of
  half its rate. So twice a partial's frequency fits the tier's own rate, three and four times need twice the
  rate (an inverse FFT of 512 points), five to eight times four times the rate (1024 points: the engine's
  `mul` 4, built only for this block). The highest tier (above 2.2 kHz) comes out at the full rate for anything
  above the partial itself, and what would land above 19.8 kHz is left out.
  - The block follows the drawbars: the rates go up at once when a drawbar is pulled (one step a block), and
    come down 70 ms after the drawbar that needed them has glided out (its last frames are still going out; a
    tier brought down under them would fold them back).
  - A drawbar pulled or pushed in while a tone plays leaves no step larger than the sound's own.
- **Latency:** the organ comes 6 ms (above 2.2 kHz) to 35 ms (below 270 Hz) after the signal: Poly Shift's Medium
  response. The organ uses all the 15 parameters that a block of ABI 1 has (docs/blocks.md), so the response is fixed. The signal passes without
  delay.

## The block

| Knob | Range | Default | |
|---|---|---|---|
| Dry | 0..100 % | 0 | the signal |
| 16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1' | 0..8 | 8 8 8 0 0 0 0 0 0 | the drawbars |
| Tone | 0..100 % | 50 | 500 Hz .. 8 kHz (2 kHz) |
| Attack | 0..500 ms | 10 | |
| Release | 10..2000 ms | 150 | |
| Sustain | 0..100 % | 50 | |
| Level | -20..+20 dB | 0 | the block's output |

- The input is mono (left and right averaged). The organ goes to both sides; the signal keeps its own stereo.
- Bypassed it passes the signal after a 5 ms fade and the engine rests; switched on, it starts from silence.
- Memory: 73 KB of state (OCRAM: the engine with nine voices' angles, the 1024-point transform's scratch and
  the longer overlaps), no buffer; 33 KB of code.
- Blocks of 64 frames only.

## Against the filter bank's

The same knobs on both, each as the PC build of its block (pitchlab `mb/org2.py`):

| | The filter bank's | Poly Organ |
|---|---|---|
| Each drawbar alone on a 220 Hz sine | its multiple, exact | its multiple, exact |
| The power off it | -64 .. -72 dB | -48 .. -54 dB |
| A chord of sines (G B D), 16' 8' 4': off the nine partials | -23.4 dB | -23.3 dB |
| Sustain 0 / 100: a tone falling 27 dB falls | 27.2 / 0.5 dB | 26.4 / -0.2 dB |
| A 220 Hz tone starts: half its level after (Attack 0 / 10 / 200) | 23 / 59 / 142 ms | 36 / 38 / 220 ms |
| Level against the input on four recordings, the defaults | +0.4 .. +4.9 dB | -0.5 .. +4.8 dB |

- The same Attack does not give the same time: here it is the level's own time constant; the filter bank's bands
  add their own rise to it at short settings and cut it at long ones.
- On single notes the filter bank smooths more: the picks stand 3.4 dB over the 200 ms level there against 4.5
  here (and in the input), since each band's magnitude is already a slow signal. On chords the two are alike.
- The user's verdict on a phone A/B of both (2026-12-02, eight recordings and registrations of the first six
  drawbars, from a prototype of this block): the vocoder's organ is clearly the better one. The three highest
  drawbars had not been heard then.
- With all nine drawbars on three recordings the level is within 1.1 dB of the filter bank's and the share of the
  power above 3 kHz within 0.5 dB.
- With the tiers at four times their rates (the highest drawbars): a tone gliding through the edges at 269 and
  539 Hz keeps each copy's level within 2.6 dB, but for the copy at eight times its frequency going down
  through 269 Hz (-4.3 dB for a moment); 1', 1 1/3' and 2' pulled and pushed in at each of 12 consecutive blocks
  (the frames' cycle is 6) leave no step above the steady sound's.

## Cost

On the pedal (tools/bench.py, 2000 blocks, the bench's signal), the filter bank's in the same run:

| Registration | Poly Organ: median | largest block | The filter bank's |
|---|---|---|---|
| 00 8000 000 | 88.5k (10.2 %) | 122.2k (14.0 %) | |
| 88 8000 000 (the defaults) | 108.0k (12.4 %) | 151.8k (17.4 %) | 191.1k (21.9 %) |
| 88 8800 000 | 112.0k (12.9 %) | 158.2k (18.2 %) | |
| 88 8888 000 | 131.4k (15.1 %) | 191.9k (22.0 %) | |
| 88 8888 888 | 173.2k (19.9 %) | 258.5k (29.7 %) | 265.9k (30.5 %) |

- With a cold cache: the defaults 115.1k / 157.6k, all nine 179.2k / 262.0k.
- The filter bank's blocks all cost the same; the vocoder's follow the frames. With the three highest drawbars
  the tiers below the highest make an inverse FFT of 1024 points a frame, and the largest block is the one where
  two of them fall together: about the filter bank's cost, while the average is two thirds of it.
- Unicorn's estimate (tools/check_poly_organ.py) is low for this engine: 7.6 % and 13.1 % for the defaults and
  all nine. The pedal is the yardstick.

In a chain on the pedal (the block, an amp and a cab in a preset; 20 s of a guitar DI sent into the chain over
USB; `tools/bench.py --profile`, docs/poly_shift.md), the filter bank's in the same chain beside it:

| Registration | Poly Organ: mean | largest block | The filter bank's: mean | largest block |
|---|---|---|---|---|
| 00 8000 000 | 108.4k (12.4 %) | 143.1k (16.4 %) | | |
| 88 8000 000 (the defaults) | 131.1k (15.1 %) | 170.8k (19.6 %) | 215.4k (24.7 %) | 230.1k (26.4 %) |
| 88 8800 000 | 135.9k (15.6 %) | 177.8k (20.4 %) | | |
| 88 8888 000 | 160.9k (18.5 %) | 215.0k (24.7 %) | 265.2k (30.5 %) | 279.5k (32.1 %) |
| 88 8888 888 | 210.5k (24.2 %) | 279.1k (32.1 %) | 307.8k (35.4 %) | 321.0k (36.9 %) |

`tools/check_poly_organ.py`: the module is the PC build bit for bit (the defaults, all drawbars, drawbars pulled
and pushed in while it plays so that the tiers' rates go up to four times and back, Tone, Attack and Sustain
turned, bypass); each drawbar's pitch and purity, the chord, Sustain, the drawbars switched while a tone plays, a
tone gliding through a tier's edge with a long Attack, and the cost in Unicorn.
