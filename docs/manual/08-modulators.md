# 8. Modulators

A modulator turns knobs for you. Each preset has four, numbered 1 to 4, and each one can move any number of knobs of
the preset's blocks: a slow sweep on a filter, a tremolo on a volume block, a pattern of steps, or a swell when you
step on a footswitch. For the technical details see [the modulators reference](../modulators.md).

## The four types

| Type | What it does |
|---|---|
| `LFO` | A wave that repeats on its own: sine, triangle, square, saw or random. |
| `Envelope` | Follows how hard you play: up when you dig in, down as the note dies. |
| `Sequence` | Up to 16 steps, one after the other, like a step sequencer. |
| `ADSR` | A shape that plays when you step on a footswitch, send a MIDI CC or pick a note: it rises, falls to a level, stays there while you hold, then fades. |

A modulator that is `Off` moves nothing.

Modulators are part of the preset: a change plays at once, the save button turns amber, and **SAVE** keeps it with
the preset. They start again from the beginning each time the preset loads. A knob that a modulator moves keeps its
own value in the preset, so saving never stores "wherever the modulator happened to be". On the block's screen the
knob's card shows the moving value and names the modulator at its top right (`MOD 1`); see
[What moves a knob](05-editing-blocks.md#what-moves-a-knob).

## Opening the modulators

The modulators are reached from the footswitch map (**CTRL** on a home screen; see
[The footswitch map](07-controls.md#the-footswitch-map)):

- tap the `Modulators` button at the bottom of the map, or swipe the map to the left: the overview of the four opens;
- in the map's list view ([The list view](07-controls.md#the-list-view)), the `Modulators` group has a row for each
  one (`MOD 1` to `MOD 4`, with its type): a row opens that modulator's screen straight away, and **EXIT** there
  goes back to the list.

The footswitch map opened from the settings shows the actions of every preset, which have no modulators.

## The overview

![The modulators' overview: an LFO, an envelope, a sequence and an ADSR](images/08_overview.png)

The top bar says `Modulators` and `Things that move knobs by themselves · this preset`. Each modulator has a card:

- its number (amber when it is on, grey when it is `Off`) and its type;
- at the right, in short, how it is set: the shape and speed of an LFO (`Sine · 1.00 Hz`), `Follows your playing` for
  an envelope, the steps and speed of a sequence (`8 steps · 1.00 Hz`), and for an ADSR what starts it
  (`Starts with Switch A`, `+1` and so on for more) or, when nothing does, its mode;
- a small drawing of it playing;
- at the bottom, the first knob it moves (`Moves Room Mix`, `+1` and so on for more), or `–` when it moves none.

| Control | What it does |
|---|---|
| **MENU knob**: turn | Move the white ring to a card. |
| **MENU knob**: push | Open that modulator. |
| **EFX** | Move the white ring to the next card. |
| Tap a card | Open that modulator. |
| **EXIT**, **‹** or **CTRL** | Back to the footswitch map. |
| **Knobs 1, 2, 3** | Nothing. |
| Other buttons, footswitches | As on every screen ([What the buttons do on each screen](01-getting-around.md#what-the-buttons-do-on-each-screen)). |

## A modulator's screen

![Modulator 1 as an LFO, moving the reverb's Mix](images/08_lfo.png)

One modulator at a time, from top to bottom:

- the top bar: `Modulator 1` and, under it, the first knob it moves (`Moves Room Mix`). The numbers `1` to `4` at
  the right show the other modulators (grey when they are `Off`); tap one to see it;
- the types, `Off`, `LFO`, `Envelope`, `Sequence` and `ADSR`, the one in use highlighted. Tap one to change the type;
- the drawing of what the modulator is doing, with a line of text above it and, at the right, its value now in %
  (not on an ADSR). A modulator that is `Off` says `Off · choose a type above`;
- the line of what it moves: `Moves`, a pill for each knob (the block, the knob and its two values, such as
  `Room Mix 10 » 50`), and **+** to add one. An ADSR also has `Starts with` and a pill for each thing that starts
  it, before them. When the line is longer than the screen, drag it sideways;
- the settings on the knob cards, three at a time: **Knobs 1, 2, 3** turn them. A type with more settings has more
  rows of cards: the sequence a second row behind the `1/2` button at the right of the line, the ADSR its next row as
  small cards over the knob cards.

A new modulator is `Off`: choose a type to start it. It starts with that type's usual settings, and choosing `Off`
again and then a type starts it afresh.

The **MENU knob** moves the white ring through everything in order: the types, the drawing (LFO), each row of
settings, the steps (sequence), the pills and the two **+**. What a push does depends on where the ring is:

| Control | What it does |
|---|---|
| **MENU knob**: turn | Move the white ring. |
| **MENU knob**: push | On the types: the next type (after `ADSR` comes `Off`). On the LFO's drawing: the next shape. On a row of settings of a sequence or an ADSR: the next row (the line under the title says `Next row · push MENU`). On a step: that step 5 % higher. On a pill: open it on its own screen ([below](#making-a-modulator-move-a-knob), or [What an action does](07-controls.md#what-an-action-does) for a footswitch's action). On **+** after `Moves`: make it move a knob. On **+** after `Starts with`: wait for a footswitch or a MIDI CC to start it (push again to stop waiting). |
| **MENU knob**: hold | On a pill: remove it ([Removing a knob or a trigger](#removing-a-knob-or-a-trigger)). |
| **Knobs 1, 2, 3** | The settings on the three cards above them, wherever the white ring is. A grey card does nothing (`Rate` while `Follows the tempo` is not `No`). |
| **EFX** | The next modulator. |
| Tap a type | Change to that type. |
| Tap `1` to `4` in the top bar | That modulator. |
| Tap the drawing | LFO: the next shape. Sequence: set the step under your finger to that height (drag along to draw several). ADSR: play it once, as a tap of a footswitch would ([ADSR](#adsr)). |
| Tap a pill | Put the white ring on it. Tap it again: the same as pushing the **MENU knob**. |
| Hold a pill | Remove it: a bar grows along its bottom, and when it is full the pill goes. Lift your finger earlier to keep it. |
| Drag a pill sideways | A footswitch that starts an ADSR: change how ([Starting an ADSR](#starting-an-adsr)). Any other pill: scroll the line. |
| Tap **+** | At once, as pushing the **MENU knob** on it. |
| Tap a knob card | Put the white ring on that row of settings. Tap it again: the card's next value. |
| Drag a knob card sideways | Change its value, as its knob does. |
| Swipe a knob card up or down | The next or the previous row of settings. |
| Tap `1/2` (sequence) or a small card (ADSR) | Show that row on the knob cards. |
| **EXIT**, **‹** or **CTRL** | Back to the overview, or to the footswitch map's list if you came from there. |
| Other buttons, footswitches | As on every screen ([What the buttons do on each screen](01-getting-around.md#what-the-buttons-do-on-each-screen)). While the screen waits for a trigger, the next footswitch you step on is taken for that and does nothing else. |

### LFO

The LFO is shown above. The drawing shows two cycles of its wave with a dot running along it, and a small mark where
it starts when `Starts at` is not `0%`. The random shapes show what the LFO did over the last seconds instead. The
text above the drawing names the shape and says `tap the wave for another shape`.

| Setting | What it does |
|---|---|
| Shape (tap the drawing) | `Sine`, `Triangle`, `Square`, `Saw up`, `Saw down`, `Random` (a new value each cycle), `Smooth random` (glides to a new value each cycle). |
| `Rate` | The speed: `0.05 Hz` to `20.00 Hz`. Grey, showing the note value, while `Follows the tempo` is not `No`. |
| `Follows the tempo` | `No`, or one cycle per note value of the preset's tempo: `1/1` to `1/16` (`D` = dotted, `T` = triplet). |
| `Starts at` | Where in its cycle the wave starts when the preset loads: `0%` to `95%`. |

### Envelope

![Modulator 1 as an envelope, after three notes](images/08_env.png)

The envelope follows your guitar's level where it comes into the chain. The drawing shows its last few seconds, and
the text above it says `Rises when you play harder`. With no guitar playing it rests at `0%`.

| Setting | What it does |
|---|---|
| `Sensitivity` | More makes it reach the top with softer playing: `-20 dB` to `+40 dB`. |
| `Attack` | How fast it rises: `1 ms` to `2.00 s`. |
| `Release` | How fast it falls back: `10 ms` to `5.00 s`. |

### Sequence

![Modulator 1 as a sequence of 8 steps, with some glide](images/08_seq.png)

The sequence plays its steps one after the other and starts again. The drawing has a bar per step: the step playing
is amber, and thin lines show the glide into each step. The text above it says which step is playing
(`Step 3 of 8 · drag to draw`). Tap or drag on the drawing to set the steps with your finger.

With the white ring on a step, the step has a white ring in the drawing, the text above it gives its value
(`Step 3 · 28%`), and the second row of settings shows that step on its middle card.

| Setting | What it does |
|---|---|
| `Rate` | Steps per second: `0.05 Hz` to `20.00 Hz`. Grey while `Follows the tempo` is not `No`. |
| `Steps` | How many steps: `1` to `16`. |
| `Glide` | `0%` jumps from step to step; more slides into each step, up to `100%`. |
| `Follows the tempo` (second row) | `No`, or one step per note value of the preset's tempo, as on the LFO. |
| `Step 1`, `Step 2`... (second row) | The value of the step last chosen with the white ring: `0%` to `100%`. |

### ADSR

![Modulator 1 as an ADSR in Latch mode, started by A and held at its sustain](images/08_adsr.png)

The ADSR rests at 0 until something starts it. Then it rises to the top (`Attack`), falls to the `Sustain` level
(`Decay`), stays there, and falls back to 0 (`Release`). The drawing shows the shape, each part as wide as its time,
and a dot where it is now. Tap the drawing to try it without a footswitch.

Its settings take four rows (the fourth only in `One shot` and `Pick` modes): **Knobs 1, 2, 3** turn the row on the knob cards,
and the next row shows over them in small cards.

| Setting | What it does |
|---|---|
| `Attack`, `Decay`, `Release` | The times of the three slopes: `0 ms` to `10.00 s`. |
| `Sustain` | The level it stays at: `0%` to `100%`. |
| `Mode` | `While held`: it stays at the sustain while the trigger holds it (a footswitch held down, a MIDI CC at 64 or more) and fades when you let go; a tap plays the whole shape once. `Latch`: one press starts it and it stays at the sustain; the next press lets it fade. `One shot`: each press plays the whole shape, however long you hold. `Pick`: like `One shot`, but every note you pick on the guitar plays it (footswitches and MIDI CCs still play it too). |
| `Pressed again` | When it is started again while it plays: `From here` (it rises from where it is, with no jump) or `From 0`. |
| `Attack curve`, `Decay curve`, `Release curve` | `Straight`, or `-100` (starts slow) to `+100` (starts fast). |
| `Hold time` | `One shot` and `Pick`: how long it stays at the sustain, `0 ms` to `10.00 s`. |
| `Pick level` | `Pick` mode only: how hard a pick must be to play it, `-60 dB` to `0 dB`. Set it over the noise and under your softest note. |

A tap is a press that does not hold the ADSR: a tap on the drawing, a footswitch set to `press` or `long press`, the
toe switch, an external footswitch. In `While held` mode a tap plays the whole shape once, staying at the sustain
for the `Hold time` of `One shot` mode; in `Latch` mode it starts the ADSR or lets it fade.

## Starting an ADSR

![Waiting for a footswitch to start the ADSR](images/08_learn.png)

What starts an ADSR is its **trigger**: the pills after `Starts with`. One ADSR can have several. Each pill names
what starts it and how:

- `Switch A while held · Stomp`: footswitch **A** in Stomp mode, holding the ADSR while your foot is down. A trigger
  on **A**–**D**, **BANK −** or **BANK +** works in the footswitch mode the pedal was in when you made it. Drag the
  pill sideways for `press` or `long press` (a tap, when you step on it or when you hold it), then `while held`
  again.
- `Toe switch`, and `External 1` or `External 2`, the external footswitches (Settings › `Pedals` › `Pedal 2 jack`, see
  [External footswitches](07-controls.md#external-footswitches)): a tap, in every mode;
- `MIDI CC 80`: a MIDI control change, in every mode. It holds the ADSR from value 64 up.

An expression pedal cannot start an ADSR (`A pedal can't start an ADSR`). A trigger that is already there is not
made twice (`It starts it already`).

A trigger is a `Press` action of the footswitch (or of the toe switch, an external footswitch, a MIDI CC), added the
way **+** adds one on the footswitch's screen
([Adding and removing actions](07-controls.md#adding-and-removing-actions)): without asking, next to what the
footswitch already does in that mode. In Stomp mode **A** still turns its block on and off, and now also starts the
ADSR. When that press played the actions of every preset (in Presets mode **A** loads preset A; the toe switch flips
pedal 1), they are copied into the preset first, so the footswitch's screen shows its `Press` row as `This preset`
from then on, also after you remove the trigger. A footswitch that holds an ADSR (`while held`) has no Hold actions
in that mode. A trigger set to `long press` moves to the footswitch's `Hold` row, and in this preset it takes the
place of what holding the footswitch does in every preset (in Presets mode, loading preset A).

In Presets mode, the footswitch of the preset that is playing starts the ADSR, loads nothing, and still does what
the map's `Preset key` does (see [Pairs and the preset key](07-controls.md#pairs-and-the-preset-key)). The other
footswitches load their presets, and a new preset brings its own modulators: the trigger stays behind with the
preset you left.

### How to start an ADSR from a footswitch

1. Choose the footswitch mode you will play in: a trigger on **A**–**D**, **BANK −** or **BANK +** works only in
   the mode it was made in.
2. Open the modulator and choose `ADSR`.
3. Turn the **MENU knob** to the **+** after `Starts with` and push it, or tap the **+**. The **+** becomes
   `Waiting...` and a message says `Step on a footswitch or send a MIDI CC`.
4. Step on a footswitch, press the toe switch, or send a MIDI CC. A pill appears after `Starts with`. (Push the
   **MENU knob** or tap `Waiting...` again to stop waiting.)
5. Choose the `Mode`: `While held`, `Latch` or `One shot`.
6. Make the ADSR move a knob ([below](#making-a-modulator-move-a-knob)), and save the preset.

A footswitch's action can also start an ADSR: on the footswitch's screen, add an action and choose `Modulators`,
then `MOD 1` to `MOD 4` (see [Modulators](07-controls.md#modulators)). A modulator that is `Off` becomes an
ADSR (`Modulator 1 is now an ADSR`). One of another type does not change, and the pedal warns you
(`Modulator 1 is not an ADSR: it won't trigger`): change its type to `ADSR`. The footswitch map marks such a trigger
`Not an ADSR`, and so it marks the triggers of an ADSR whose type you changed. Only a preset's actions can start a
modulator.

## Making a modulator move a knob

![What modulator 1 moves: the reverb's Mix, from 10 to 50](images/08_link.png)

The **+** after `Moves` opens the screen of what an action does
([What an action does](07-controls.md#what-an-action-does) describes it), for the modulator: the top bar says
`Modulator 1`, and only the blocks of the chain are offered, as a row of tiles. Tap a block, tap `Knob`, and choose
the knob in the sheet `Choose a knob`. The knob cards then show:

- `MOD 0 %`: the knob's value when the modulator is at its bottom;
- `MOD 100 %`: its value when the modulator is at its top;
- `Curve`: how it moves between the two, `Linear`, `Slow` (little near the bottom, more near the top) or `Fast` (the
  other way round).

For example, `MOD 0 %` = 0 and `MOD 100 %` = 100 on a volume block's volume make a deep tremolo; 60 and 100 make a
gentle one. A knob with only a few positions (a switch, a list of choices) jumps between them.

| Control | What it does |
|---|---|
| **MENU knob**: turn | Move the white ring to the `Knob` row of the next or the previous block. |
| **MENU knob**: push | Open `Choose a knob`. In the sheet: take the knob the ring is on. |
| **MENU knob**: hold | Stop moving this knob (`Knob removed`), and go back. |
| **Knob 1** | `MOD 0 %`. |
| **Knob 2** | `MOD 100 %`. |
| **Knob 3** | `Curve`. |
| Tap a block's tile | Show that block's card. An amber dot marks the block the modulator moves. |
| Tap `Knob` | Open `Choose a knob`. |
| Drag a knob card sideways | Change its value. Tap `Curve`: the next curve. |
| **EXIT** or **‹** | Back to the modulator. A new one with no knob chosen is dropped. |
| **CTRL** | Nothing. |
| Other buttons, footswitches | As on every screen ([What the buttons do on each screen](01-getting-around.md#what-the-buttons-do-on-each-screen)). |

The knob then shows as a pill after `Moves` on the modulator's screen, such as `Room Mix 10 » 50` (with `slow` or
`fast` after it when the curve is not linear). One modulator can move many knobs, and several modulators can move
different knobs of the same preset. A modulator is set to move a knob only from its own screen: the screen that
assigns a pedal or a footswitch to a knob does not offer the modulators.

A knob that a modulator moves follows the modulator only: a pedal or a footswitch that moves the same knob is not
heard. Give each knob to one modulator, and not to a pedal as well.

### How to make a modulator move a knob

1. Open the modulator and choose its type.
2. Turn the **MENU knob** to the **+** after `Moves` and push it, or tap the **+**.
3. Tap the block, then `Knob`, and choose the knob.
4. Set `MOD 0 %` and `MOD 100 %` with **Knob 1** and **Knob 2**, and the `Curve` with **Knob 3**.
5. Press **EXIT**, and save the preset.

### Removing a knob or a trigger

On the modulator's screen, put the white ring on the pill and hold the **MENU knob**, or hold the pill with your
finger. On the screen a pill opens, holding the **MENU knob** does the same and goes back (the line under the title
says `Hold MENU to remove it`). The message says `Knob removed` for a knob and `Trigger removed` for a trigger.
