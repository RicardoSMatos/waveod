# Levels

A screen that shows what every block of the chain does to the level, all of them at once, to see which one to turn
when a preset is too loud or too quiet. Opened by the `Levels` pill of the chain screen (with a block selected);
EXIT or the back arrow returns to the chain. waveod Studio shows the same reading under its chain
([In waveod Studio](#in-waveod-studio)). The user's guide to it is [Levels](manual/04-chain.md#levels) in the
manual; this page is how it works.

```
┌ ‹  Levels                                          C1 ┐
│    In −28.0 · Preset −14.3 dB                         │
│ ■ Adds  ■ Takes away              Brit 50JP  +11.8 dB │
│                     ██                            +12 │
│          ▄▄         ██                                │
│ ── ── ── ██ ── ── ──██──▄▄── ── ── ── ── ── ── ──   0 │
│                         ▀▀ ██             ▀▀          │
│                            ██                     −12 │
│ DYN DYN WAH DRV AMP CAB EQ  MOD DLY RVB VOL   OUT     │
├──────────────────┬──────────────────┬─────────────────┤
│ Volume  Brit 50JP│                  │ Preset vol −1.9 │
│ 50               │                  │ 40              │
└──────────────────┴──────────────────┴─────────────────┘
```

## What it shows

- **One column per step of the chain**, in the order the signal passes them: the blocks, `MIX` where two rows meet,
  and `OUT` at the end (what the outputs do: the rows' output levels and pans, and the preset's volume).
- **A bar from the 0 dB line**: up (orange) = the step adds level, down (blue) = it takes level away. The height
  is the change in dB on a scale that holds the largest one: ±12, ±18 or ±24 dB. A bar past 24 dB is cut, with a
  notch; its number is still the true one.
- **A grey dash**: a change under 0.5 dB. **Only the tag, greyed**: the block is off.
- **Top right**: the selected column's name and its change. **Under the title**: the level at the chain's input and
  the preset's, on the PRESET meter's scale (`In −28.0 · Preset −14.3 dB`).
- With two paths, two outputs or rows with ends of their own, the columns of each are side by side with its name
  under them (`Path A`, `Path B`, `Row 2`...).

A block's number is the level at its output against the level at its input: **what the block does there, not what
it does to the final volume**. Before a drive, an amp or a capture a louder signal mostly becomes more drive, so
with such a block selected the title's line says so (`Before Brit 50JP: more drive than volume`). From the last
block that saturates on, a dB is a dB at the output.

## The reading

- The mean over the last 3 s in which something was played (the chain's input over −50 dB on the PRESET meter's
  scale). Silence does not join it: stop playing and the last reading stays, the bars dimmed and `Held` before the
  levels. `No signal` until something is played.
- A step that got less than −90 dB at its input has no reading (a dash).
- Anything that sets a level starts the mean again, wherever it was changed from (this screen, another one, the
  Studio, a footswitch, a scene, an expression pedal): a knob, a block on or off, the routing's levels, the
  preset's volume. The sums the engine was in the middle of are dropped too, so no reading holds the sound of
  before and after. What shows is the new setting's after a moment of playing; until then the last one stays,
  held.
- One exception: a knob no further than 1.5 % of its range from where it was when the mean started is the same
  setting. An expression pedal at rest moves its knob a step up and down with the noise of its reading, and that
  would start the mean again several times a second.
- A merge reads against its two rows together: at `Mix` 50, −6 dB when the rows have nothing in common (or one is
  silent) and −3 dB when they carry the same signal.
- `OUT` reads the preset's level against what the rows bring to the outputs. In series that is the preset's volume
  alone (50 = 0 dB, 40 = −1.9 dB).

## Controls

| | |
|---|---|
| MENU, turned | the column |
| MENU, pressed | edit the selected block |
| EFX | the selected block on / off |
| knob 1 | the selected block's level knob: its first parameter named Volume, Level, Output or Master; a merge's `Mix`. None for a block without one, and for `OUT` |
| knob 3 | the preset's volume, always |
| EXIT | back to the chain |
| touch | tap a column = select it; drag a card = its knob |

## How

- **Taps** (`engine/level_taps.c`): while the screen shows, the audio interrupt sums the squared samples (both
  sides together) at the chain's input, at every block's input and output (`engine/chain.c`), around every merge
  and at every OUT step (`engine/chain_prog.c`), and after the preset's volume and pan (`engine/audio_engine.c`,
  the PRESET meter's point, before the spillover's tails are added). Every 69 blocks (100 ms) the sums are handed
  to the main loop whole (two buffers and a sequence number). Only the rig's own chain is measured: not a
  spillover tail's copy, not a dry run. Nothing is worked out in the interrupt.
- **Where the code runs**: the summing is in the SDRAM (`SDRAM_FUNC`), unlike the rest of the audio path, because
  the ITCM is full and this only runs with the screen open. In the ITCM there is one flag test per block of the
  chain and three per audio block.
- **Model** (`model/levels.c`): the columns from the routing's steps (`model/route.h`), a ring of 30 frames,
  energies averaged and only then turned into dB, so a gate's or a tail's quiet stretches do not weigh more than
  the notes. The scale goes up at once and comes down only when the largest change is well inside the next one
  down.
- **One reading for whoever shows it** (`model/levels_live.c`): the taps have one reader and one chain watched,
  so the frames are read in one place of the main loop and the pedal's screen and the Studio look at the same
  columns. The engine measures while someone looks: the screen from when it shows until it leaves, the Studio for
  1.5 s after each of its requests, so an editor that stops asking, or is unplugged, stops the measuring by
  itself. What is kept follows the preset itself and not the rig's change count: another preset or another chain
  forgets every reading, any other setting that changes empties the window (the knobs are compared with what they
  were when the window started, `levels_knob_moved`).
- **Screen** (`ui/screens/scr_levels.c`): one panel drawn in a draw callback (no canvas, no object per bar).

## In waveod Studio

![waveod Studio: the levels under the chain, the amp selected](images/studio_levels.png)

The `Levels` button of the preset bar (protocol 29 on; hidden on an older firmware) puts the same chart in the
place of the knobs' panel, under the chain:

- the columns, bars, scale, `Held` and `No signal` are the pedal's, with each bar's number at its end;
- a click on a column selects that block in the chain too, and the other way round; pointing at a column gives
  the levels either side of it;
- beside the chart, what sets the level there: the selected block's level knob (the same rule as the pedal's knob
  1; a merge's `Mix`), the block's on / off switch, and the preset's volume.

The Studio draws nothing of its own: it asks the pedal for the columns four times a second while the view is open
and the chain's tab shows (`0x1F00002E`, `editor/wv_levels_msgs.c`: per column its kind, slot, group, on / off,
the change, the level at its input and the block that saturates after it; with the levels at the chain's input
and at the preset, the state and the pedal's scale). Closing the view, changing tab or closing the window stops
the requests and, 1.5 s later, the measuring.

Not there yet: what each block does to the final volume when it stands before a drive or an amp (switching it off
and measuring the output, as the mockups' "At the output" column).

## Cost

- Memory: about 4.5 KB of SDRAM for the window and 0.5 KB of OCRAM for the sums; the looper's buffer gave 8192
  samples (0.19 s in mono) for the screen's code. The Studio's side took about 2.2 KB more of the SDRAM (code, the
  answer's buffer and the knobs as they were; 4.4 KB are left before the looper's buffer) and nothing of the ITCM.
- Processor time: only with the screen open. On factory preset 01A (11 blocks, 7 on) the emulator counts 167,490
  instructions an audio block with the screen open against 159,250 with it closed: +8,240. On the pedal, same
  preset, the slowest block took about 2 points more of the block's time with the screen open (28.4 % against
  26.4 %, the lowest of 20 readings each, twice), read while someone was playing, so not a controlled measurement.

## Checks

`tests/test_levels.c`: the columns of every routing, the changes of known gains, the gate, held and restarted
readings, the scale's steps, the hand-over between the interrupt and the main loop; and the shared reading: who
keeps the engine measuring, the lease running out, what a changed setting, chain or preset does to it, a frame
half summed when a setting changes, a knob a step away from where it was.

`studio/tests/test_emulator.py` `levels()`, on the firmware in the ARM emulator with the real effects: the
columns are the rig's chain, in series the changes add up to the preset's level against the input's and each
step starts at the level the one before left, the PRESET meter reads the same, a volume changed from the PC
shows after the next frame, a knob one step on leaves the reading going and three steps start it again, a block
before the amp names it, the measuring stops when no one asks, and the pedal's own screen and the Studio read
together. It plays 01D, which the tests before it leave as the factory made it.
