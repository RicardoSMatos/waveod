# Cab / IR engine and the virtual mic

waveod runs the Cab (menu 5) and User IR (menu 6) blocks on its own engine (`engine/cabir.c`) instead of the
original's module (library entries 5.0 / 6.0, `CabIrInit` / `CabIrProcess`). The original's is still there:
GLOBAL › PRESETS › CAB / IR ENGINE = ORIGINAL switches back (the preset reloads), for A / B listening.

## What the original does

Read from its code (`tools/check_block.py` extracts it; disassembly with matribox-studio's `effdis.py`):

- the IR: 1024 int32 (24-bit, scale 2⁻²³) straight from the flash (factory cabs at 0x700000 + block, user IRs in
  their file system at 0x753000), mono: the left input only, the result on both outputs;
- convolution by FFT, 16 partitions of 64 (CMSIS `arm_cfft_sR_f32_len128`), so only blocks of 64 frames;
- level 0.27 × VOLUME / 100, moving towards the knob 0.002 per block (plus 2.27e-4 of the distance);
- limited to ±2.75441, then HIGH CUT and LOW CUT (Cookbook low / high pass, w = f × 1.4247585e-4, alpha = sin w
  × 0.70721358, direct form I, that order); a changed cut is recomputed with LOW CUT < 20 → 19 and HIGH CUT >
  20000 → 20001.

## waveod's engine

Uniformly partitioned overlap-save with partitions of the block size (16, 32 or 64; `dsp/rfft.c`, a real FFT
of 2 × block), the same level ramp, limit and filters. `tools/check_cab.py` runs every factory cab and a User IR
through both engines on the same blocks with the knobs moving: 82 to 88 dB under the signal above 30 Hz (float
rounding: the FFTs add in another order, and the 19 Hz low cut turns that into a slow drift under 30 Hz). On the
whole firmware in the emulator (preset 01A) the two engines give the same output and waveod's saves about 10% of
the preset's CPU (286.7 k → 257.6 k instructions per block). It also takes blocks of 32, which the original
cannot (docs/latency.md).

## The virtual mic

Four knobs, in knob positions the original's entries do not use (8-11), shown after VOLUME / LOW CUT / HIGH CUT:

| Knob | Range | 0 |
|---|---|---|
| Mic Position | −100 (centre of the dust cap) … +100 (edge of the cone) | the IR as captured |
| Mic Distance | −100 (on the grille) … +100 (far) | the IR as captured |
| Mic Angle | 0 … 45° | on axis |
| Mic Type | Original, 57 Dynamic, 421 Dynamic, 121 Ribbon, 160 Ribbon, 414 Cond | Original: the mic the IR was captured with |

At 0 / 0 / 0 / Original (older presets have zeros there) the IR is the flash data as it is: the sound is exactly
the engine's without a mic. A second mic (B) follows, below.

**Where the curves come from.** A factory cab is one IR, captured at one place, so moving the mic is modelled as
how the response changes when a mic moves, measured on real captures: a set of cab IR banks (analysed outside
this repository) holds, per cab, 12 mics × 2 angles × 6 distances × 4 positions (read from their
responses: along the 4 the highs fall towards the edge and the arrival comes earlier; along the 6 the low end falls,
the proximity effect; the 2 repeat that with less highs). A factory IR is taken to be captured at the second
position (the dust cap's edge) and the second distance, on axis. A move is two parts (`cabmic_tables.c`,
`tools/gen_cabmic.py`):

- **the trend**, what every cab does: the median change over the 46 cabs (the mics on axis; for the angle, at the
  same place), at 1/24 octave smoothed to 1/6 octave, 57 bands from 25 Hz to 16 kHz;
- **the IR's own detail**: the fine structure of a capture (its 1/24-octave response against its 1-octave one: the
  peaks and dips of that cone at that place) belongs to the place it was captured at. On the captures, when the
  mic moves, part of it goes: the change of every capture minus the trend, regressed on the detail of its
  reference IR, gives how much stays (beta, per third-octave region). The pedal computes the detail of the IR it
  has (`cabmic_apply_into`: its dB per bin on the 2048-point FFT, the mean over 1/24 octave minus the mean over 1
  octave, as the analysis did) and scales it by beta.

| Move | Trend | Detail that goes |
|---|---|---|
| dust cap's edge → centre | +1.5 to +3 dB at 4-6.4 kHz | a third above 6 kHz |
| dust cap's edge → edge of the cone | a break at 1.1 kHz: −3 dB at 1.3 kHz, −5 to −8 dB at 1.6-6 kHz, −3 dB at 16 kHz | half above 3 kHz |
| grille → far | lows −3.6 dB (no more proximity effect), a dip of −3.6 dB at 1.2 kHz (the sound between mic and baffle), +1.3 dB at 3-6 kHz | half at 0.8-1.3 kHz |
| dust cap's edge → on the grille | lows +0.8 dB, −1.5 to −2.6 dB at 1.6-6 kHz | a fifth |
| 0 → 45° | −1 to −1.8 dB in the highs, −1.5 dB near 800 Hz | a third above 10 kHz |

Version 1 (until this one) kept third octaves over every mic and both angles, smoothed over three more bands: the
pedal applied 20 to 60 % of the real change (8 % for the dust cap's centre), the break at 1.1 kHz spread over two
octaves and the dip at 1.2 kHz gone.

(The Ampero II's 6 "positions", `research/ampero/sim/mic_positions.py`, are a gentle synthetic tilt, ±1-2 dB, the
same on every mic, so they were not used.)

**Mic types.** The 12 mics, in the banks' order: 57 Dynamic, 421 Dynamic, 7 Dynamic, 906
Dynamic, 30 Dynamic, 121 Ribbon, 160 Ribbon, 4038 Ribbon, 84 Ribbon, 414 Cond, 47 Cond FET, 67 Cond; their
curves fit the names (the 57's low cut and presence peak, the ribbons' dark top, the 414's air). A type is that
mic's response against the median of the 12, the median over the 46 cabs, and with a type chosen the position /
distance / angle curves are that mic's own. Five are in the pedal: the 57, 421, 121, 160 and 414
(`tools/gen_cabmic.py --mics 0,1,5,6,9`; more are an index list there, `CABMIC_TYPES` and the parameter's list in
`engine/cabir_block.c`). Against the median mic the 57 cuts the lows (−6 to −7.5 dB at 25-50 Hz, −3 dB at 80 Hz)
and has its presence peak (+4 to +6 dB at 5-10 kHz); the 421 cuts the lows less (−3 to −4 dB under 40 Hz) and
peaks lower (+4 to +6 dB at 4-6.4 kHz); the 121 has more lows (+2 to +3.7 dB under 50 Hz) and a dark top (−2 dB from
1 kHz, −4 to −6 dB at 12-16 kHz); the 160 stays near the median (within ±1 dB to 10 kHz); the 414 has more lows
(+2 dB) and its air (+3 to +7 dB at 12-16 kHz).

The mic of a factory IR is not known, so it is taken to be the median one: the factory guitar cabs' mean response
is 1.5 dB (RMS, 63 Hz-12.8 kHz) from the banks' median mic and 3.2 dB from their 57 (the nearest single mic is the 7
Dynamic, 1.3 dB), so choosing the 57 does not double a 57 already in the IR.

**How well it predicts real captures:** every cab of the banks in turn, with the trends and betas made from the
other 45, against the real capture of that cab, every mic on axis (the mic of a factory IR is not known); the
error is the RMS per bin of the 2048-point FFT smoothed to 1/12 octave, 100 Hz-10 kHz, level removed, median over
cabs and mics; "size" is how much the curve changes the response, in the same measure (the real change's own size
first):

| Move | Real | Version 1: error / size | Version 2: error / size |
|---|---|---|---|
| dust cap's centre | 2.61 dB | 2.50 / 0.35 dB | 2.23 / 1.36 dB |
| middle of the cone | 4.41 dB | 3.88 / 1.17 dB | 3.47 / 2.66 dB |
| edge of the cone | 4.62 dB | 4.23 / 1.99 dB | 3.83 / 3.13 dB |
| on the grille | 2.46 dB | 2.32 / 0.46 dB | 2.27 / 1.17 dB |
| distance steps 3 / 4 / 5 / 6 | 1.72 / 2.28 / 2.61 / 3.08 dB | 1.74-2.85 / 0.33-1.00 dB | 1.66 / 2.09 / 2.18 / 2.56 dB, 0.83-1.47 dB |
| 45° | 1.84 dB | 1.81 / 0.22 dB | 1.82 / 0.66 dB |

Version 2 is closer to every real capture than version 1, and its changes are two to four times larger. What is
left is what no curve can know from one IR: the new peaks and dips a cone shows at the new place (a third to a half
of the real change, different on every cab).

The mic types (version 1, third octaves; the same analysis): any of the other 11 mics → the 57 with the mic
unknown, 2.80 / 5.55 dB (median / 90th percentile) not changing, 1.73 / 3.67 dB with the model; with the captured
mic known (a future "captured with" knob), 1.15 / 2.10 dB. The 57's moves with its own curves instead of the
medians: within ±0.04 dB.

**Against Shure's SM57 user guide** (version 1's 57 curve; the guide's version 3.6, 2025-A; the response chart digitized from its image, 1094
columns, in third octaves, both curves relative to 1 kHz):

| Band | 40 | 63 | 100 | 200 | 400 | 1 k | 2 k | 3.2 k | 4 k | 5 k | 6.4 k | 8 k | 10 k | 12.8 k | 16 k Hz |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Shure | −11.5 | −8.5 | −4.9 | −1.0 | −1.8 | 0 | +0.3 | +2.0 | +3.2 | +5.0 | +5.7 | +2.8 | +2.3 | +0.1 | −6.7 |
| waveod 57 | −7.9 | −5.7 | −2.8 | −0.9 | −0.9 | 0 | +0.3 | +0.9 | +1.7 | +3.1 | +4.1 | +4.2 | +3.4 | +1.7 | −0.3 |

200 Hz-12.8 kHz: 0.95 dB RMS, at most 1.9 dB (the presence peak at the same place, 1.5-1.9 dB lower and wider:
the 3-band smoothing, and the median mic has some presence of its own). Under 160 Hz waveod cuts 2-3.6 dB less:
Shure's chart is the mic away from the source, the banks' captures are close up, where the guide's own proximity
effect adds 6-10 dB under 100 Hz. Above 12.8 kHz the cab IRs hold almost nothing (the factory cabs are 30-36 dB
down there). The rest of the guide: the polar charts at 45° give −0.3 to −1.3 dB at 125-1000 Hz and −0.6 to −2.3 dB
at 2-8 kHz, the 57's angle curve −0.7 to −0.9 dB at 0.5-8 kHz (the banks' second angle is perhaps less than 45°);
"work close for extra bass" and "2 to 3 ft back: reduced bass" agree with the distance curves (grille → far: −3.9
dB at 40 Hz). Its placement table calls the cone's edge "higher frequency sound" and the centre "emphasized bass",
the opposite of the position curves (highs −8 dB at 4 kHz from the dust cap to the edge, lows unchanged); the
captures have the arrival ~4 samples (~3 cm, the depth of a cone) earlier at the step with fewer highs, which is where the
cone comes closest to the mic: its edge.

The model always gets closer to the real capture than leaving the IR as it is. What is left (about 1-2 dB) is
what one curve for every cab cannot know: how each cab's response changes, and the phase.

**How it is applied.** The knobs give a trend in dB per band and a beta per band (interpolated between the
measured steps, relative to the captured place; the moves add up, beta held to −1 .. +0.5). In the main loop
(`cabir_poll`, from `chain_poll`) the IR's detail is computed per bin, trend + beta × detail becomes a
minimum-phase filter (real cepstrum on a 2048-point FFT, `engine/cabmic.c`), the IR goes through it (the last 64
samples faded), and the new partitions go to the spare set of spectra; the audio interrupt crossfades to them over one
block. Playing costs nothing more; a change costs one recomputation (a few ms of the main loop).

## Two mics

A second mic, B, on the same cab or on another one, as two mics are put on a speaker in a studio:

| Knob | Range | 0 |
|---|---|---|
| Mic B | Off, Same Cab, each factory cab, each user IR (`IR: ` and its name) | Off: mic A alone, as before |
| A/B Mix | −100 (A only) … 0 (both at half) … +100 (B only) | both at half |
| Mic B Position / Distance / Angle / Type | as mic A's | the IR as captured |
| Mic B Delay | 0 … 1.00 ms | none |
| Mic B Phase | Normal, Invert | Normal |

**One IR.** Convolution is linear, so the two mics are added into one IR in the main loop (`cabir_poll`): mic A
through its curve, times the mix's A gain, plus mic B's IR through its curve, later by its delay (a phase ramp on
the 2048-point spectrum the mic filter already uses, so the delay may be a fraction of a sample) and times the B
gain (negative when inverted). The interrupt plays one convolution, as with one mic, and crossfades to the new IR
over one block. On the pedal (`tools/bench.py`, Supero 1x6, blocks of 64): 42.15 k cycles a block (4.8 %) with mic A
alone, with a moved 57, with mic B on the same cab, and with both mics moved, B a 121 on another cab 0.3 ms later:
the same. A change costs one recomputation in the main loop: 3.4 ms of it for one moved mic, 5.6 ms for two.

**What the mix and the delay do.** Mixed at 0 the two gains are ½: the same mic twice is the IR as it is, the same
mic inverted is silence. B later by τ is the comb of two mics at different distances: notches at 1 / (2τ), 3 / (2τ)
… (0.5 ms: 1 kHz, 3 kHz …), as moving one mic 17 cm back would make. The mix is a sum of amplitudes: for two mics
on one speaker (correlated) that keeps the level.

**Knob words.** Mic B uses the words the original's Cab / User IR entries leave free: 12 (MIC B), 13 (mix), 14 (B
position), 0, 2, 3 (B distance, angle, type), 4 (delay) and 7 (phase). 12-14 are zero in every factory preset; 0 / 2 /
3 / 4 / 7 hold another effect's values in some (left by the original's editor: 50, 2, 10 ...), so the preset loader
(`model/rig.c` `rig_resolve`) clears mic B's words of a Cab / IR slot while MIC B is off: a preset made before mic B
loads with it off and its settings at 0. The original's module ignores all of them (the same output with and
without them in Unicorn, Cab and User IR), so GLOBAL › CAB / IR ENGINE = ORIGINAL plays such a preset as before.

**MIC B's list** is made from the catalog (`engine/cabir_block.c` `cabir_sources`): at start-up, when a user IR is
written (the chain is rebuilt) and when one is renamed. A source is a flash address (`catalog_data`), read only in
the main loop, like mic A's.

## Screens

- The edit screen of a Cab / IR block has the mic parameters on its rows 2-5 (mic A; MIC B and the mix; mic B's
  position, distance, angle; its type, delay and phase) and a MIC pill; MENU on those rows, or the pill, opens
  **MIC** (`ui/editors/mic_editor.c`, the block's own editor: `sdk/wvui.h`) at mic A, or at mic B from its rows: the speaker from the front with the mic on it
  (A starts right of the centre, B left, the other one dimmed), from the side with the mic at its distance and angle
  (drawn as the chosen type, named in the corner; the other mic dimmed), the three values and the response change
  (±12 dB, 50 Hz-16 kHz). Two buttons left of the views choose the mic (A, B; B's reads OFF when MIC B is off).
  Knobs 1-3 = position / distance / angle, MENU turns = type, EFX = the mic back to where the IR was captured (the
  type stays), MENU press = the other mic, EXIT = back. Touch: a mic moves only when the finger goes down on it (a
  tap that misses a button moves nothing); drag it on the front view = position, the mic following the finger round
  the cone; drag it in the side view = distance and position, and past the axis it carries on to the other half (the
  front view's mic with it: the cone is round, the sound is the same); drag the back of its body = angle; tap the
  dimmed mic, or A / B = that mic; tap the type = the next one; hold the mic = back to where the IR was captured.
- waveod Studio gets the parameters through describe (controls, scenes, pedals can move them); its Mic sheet sets
  either mic (Mic A / Mic B), with mic B's cab, the mix, B's delay and phase under the views, and both mics' curves;
  the views and the curve take their height from the window, and the side view's mic carries on past the axis too.

## Verification

- `tests/test_cabir.c`: the real FFT against a DFT; the engine against a direct convolution at blocks of 64, 32
  and 16 (over 100 dB under the signal); the level ramp, bypass, no IR; the mic: a flat curve leaves the IR as it
  is, the IR's response changes by the curve (within 1.5 dB per band), a move while playing ends where an engine
  set up that way is; the 57: its curve at the captured place, its own position curve, its low cut and presence
  peak, out-of-range types as captured, the parameter's names, a type change recomputes the IR. Mic B: off = mic A
  alone bit for bit whatever its other words hold; the same mic twice at 0 = the IR, inverted = silence; mix −100 =
  A bit for bit, +100 = B; 10 samples of delay = the IR 10 samples later; 0.5 ms = a notch at 1 kHz; another cab =
  its IR, one with no data = silence from B; a mix change recomputes. With the firmware's catalog: MIC B's list (Off,
  Same Cab, 61 cabs, 20 user IRs by name), a source = that cab's data, a factory preset's Cab slot with other values
  in mic B's words cleared on load.
- The curves against real captures, one cab left out at a time (above).
- `tools/check_cab.py`: against the original's engine, every factory cab and a User IR.
- The emulator: the whole firmware with each engine, and with the mic moved while playing.
- The pedal: the block's cycles with one and two mics (above); with mic B off its output (CRC) is the one of the
  firmware before mic B.
