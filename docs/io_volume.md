# Jack volumes and the MASTER knob's output

Settings › `Audio` › `Volumes` (`src/ui/screens/scr_volumes.c`) shows the level of each of the pedal's six
jacks and chooses what the **MASTER** knob turns. The model is `src/model/io_volume.c`; the gains are applied in
`src/engine/audio_engine.c`.

## The levels

| Card | What it sets | Where it is scaled |
|---|---|---|
| `Input` | the global `Input level`, −20..+20 dB (record 0, shared with the original) | the guitar where the converter's words are read, as on the original (so the tuner, the pick detector, the dry USB recording and the chain all see it) |
| `FX return` | its own volume | the return where it is read: an FX Loop block's return, or a row that starts from it |
| `Aux in` | the global `Aux in level`, 0..100 (record 0) | AUX IN straight to the outputs, as on the original; a row that starts from the aux in takes the jack as it comes |
| `Out L`, `Out R` | their own volumes | after MASTER, with the output fade, on the way to the converters |
| `FX send` | its own volume | the same for the send (an FX Loop block's, or rows that end in it) |

`Input` and `Aux in` are the very settings of `Audio` (and of waveod Studio's In / Out): one control per
input, so the screen edits those and adds no gain of its own.

A volume v (0..100) is a gain of (v / 100)², the curve the original gives MASTER: 100 is unity, 50 is −12 dB, 0 is
silence. Every change ramps over one audio block (64 frames). At 100, the default, the gain is exactly 1.0 and the
words on the converters are the original's: the products are written so that multiplying by 1 leaves them as they
were (`IN_SCALE * 1`, `m² · fade · K · 1`).

The volumes are global (`struct settings`): stored in waveod's settings record as 100 − v, so an older record (zeros
there) reads as 100. The record keeps a byte for the input and one for the aux in, from the first builds of this
screen, which gave them a volume of their own: they are written 0 and not read, so the fields after them stay where
they were.

## Normal and expanded I/O

The volumes act whatever the routing. With the plain modes the FX loop jacks belong to an FX Loop block. With rows
of their own ([lanes](manual/04-chain.md#rows-with-their-own-input-and-output)) a row may start at the FX return or
the aux in, or end in the FX send: the pedal's expanded I/O. The screen says which (`Normal I/O` / `Expanded I/O`) and
tags the jack a row uses (`Row 2`).

## What MASTER turns

`settings.master_out`:

| Value | MASTER scales | The others |
|---|---|---|
| `MASTER_LR_SAME` (4, `L = R`, as the pedal comes) | Out L and Out R, both at the knob's level only (their volumes are kept for `L + R`) | FX send at its volume |
| `MASTER_LR` (0, `L + R`) | Out L and Out R, each also at its volume | FX send at its volume |
| `MASTER_L` / `MASTER_R` / `MASTER_SEND` | that output alone (its volume is the knob's) | at their volume only |

The settings record stores `MASTER_LR` and `MASTER_LR_SAME` swapped, so a record from before `L = R` existed (0) reads
as `L = R`, the pedal's own MASTER, and the other values keep their meaning.

The audio engine takes the knob's level (`engine_set_master`, from the main loop) and, in one
`struct engine_jacks`, the knob's level with the volumes and the mask of the outputs it scales (`engine_set_jacks`).
Both write the copy the audio interrupt is not reading and then flip which one it reads, the way `cabir_poll` hands
over new spectra; the interrupt takes one copy at the start of each block. A change of what MASTER turns (volumes,
mask and the held level together) so never reaches a block half done: a block cannot meet the new mask with the old
knob level, which could play an output at the wrong, loud gain.

### No jumps

`io_volume_target` changes it so that no output's level moves. With m the knob's level and v an output's volume
(0..1), an output's level is m·v (L + R), m (alone) or v (not on the knob). Then:

- an output leaving the knob gets its level as its volume;
- for the outputs coming under it, h = the louder of their levels; with L + R each gets level / h as its volume. The
  knob is held at h: the engine keeps getting h, whatever the knob says, until the knob is within 2 % of h or is turned
  past it (soft takeover). Meanwhile the screen says so in amber: `MASTER held at 65` under its title and `Turn MASTER to 65 to take over.`
  under the cards (the title bar has no room for the whole sentence in every language).
- `L = R` gives L and R one level, so they cannot both keep theirs: h is the quieter of the two (the louder comes down
  to it, nothing gets louder). Their volumes stay as they were. Back from `L = R` to `L + R`, those volumes come back:
  the louder at the knob's level, the other at its ratio to it.

The hold is stored: ``settings.master_hold`` is the held level + 1 in whole percents (0 = not held, so level 0 is a
hold too), the last byte of waveod's settings record (an older record has none there: no hold). The level is rounded
down when it is taken, so the hold is never louder than the level it keeps. At power on ``settings_apply`` sends the
held level to the engine before the knob is first read, and before the first audio block the FX send starts at its
level instead of ramping down from full scale (it has no fade in), so no output is louder than the stored state at any
moment of the start. The knob's first reading (``app_init``, before ``audio_start``) says from which side it has to
reach the hold; if it already stands there (within 2 %) it takes over at once. When the knob takes over,
``io_volume_knob`` clears the hold and returns 1, once: the main loop calls ``settings_touch`` and the record is
written 2 s later; while the knob is free, its noise writes nothing. Without this, the knob at 90, the FX send at 20
and MASTER moved to ``Send`` came back from a power cycle with the send at 90, about +26 dB.

Volumes are whole percents, so a level may move by up to half a percent of full scale (ramped). `tests/test_io_volume.c`
goes through the changes and checks the levels. `tests/test_engine_io.c` (`build/host/waveod-engine-tests`) plays them
through the real `engine_audio`, converter words in and out: every volume at its default gives the same words as the
engine never told of the volumes; the FX return, Out L, Out R and FX send at 50 give a quarter of the gain; MASTER
scales what each of its five targets says; and the hold comes back from a power cycle.

## Editor protocol

Protocol 9 (`src/editor/wv_settings_msgs.c`): setting 44 is `master_out` (0..4, a change goes through
`io_volume_target`), settings 97 (`FX return`) and 99..101 (`Out L`, `Out R`, `FX send`) the volumes (0..100);
96 and 98 are not used (the input and the aux in are settings 2 and 3, their levels). An output at the knob's level only (alone, or L and R with
`L = R`) reads as the knob's level and refuses a change (-11). waveod Studio shows them in Global › `Volumes` when the pedal reports them
(an older pedal: no `Volumes` section); an output MASTER alone sets is shown grey at the knob's level, with
`MASTER sets it`, and takes no change from there.
