# 13. Capture

The pedal can copy the sound of an amp, a preamp or a drive pedal of yours. You connect the device to the FX loop
jacks, the pedal plays a test signal through it for about a minute, works out how the device answers, and stores the
result in a `Clone` slot. After that, a `Clone` block plays it in any preset, without the device.

A capture is the device as it is set at that moment: its knobs, its channel, its volume. To have two settings, make
two captures. It copies tone and distortion; effects that move or ring out in the device (tremolo, delay, reverb) are
not part of it, so turn them off first.

## The capture screen

![The capture screen, on an empty slot](images/13_capture.png)

Open it from the [menu screen](01-getting-around.md#the-menu-screen): `Utilities`, then `Capture`. While it is open
the preset does not play: you hear what `Listen to` says. The preset comes back as it was when you leave.

From the top:

- **The slot**: its number (`Clone 33`), its name or `Empty`, and what it holds (`Capture` or `NAM`). There are 33
  slots, shared with the NAM captures waveod Studio writes. At the right, the list of slots, **‹** and **›**.
- `Listen to`: `Device` plays your guitar through the device, as an effects loop; `Clone` plays it through the
  capture in the slot. Going from one to the other is how you compare them. `Clone` is dimmed when the slot is empty
  or holds a NAM capture, which plays only in a preset.
- `Device type`: `Amp` for anything without a speaker in its sound (an amp's or preamp's line output, a drive pedal);
  `Amp + cab` when what comes back has a speaker or a cabinet simulation in it. With `Amp`, put a `Cabinet` block
  after the `Clone` block, as after any amp.
- What to connect, or how the last capture went, and the `Capture` button.

| Control | What it does |
|---|---|
| **MENU knob**: turn, or **Knob 1** | The previous or next slot. |
| **Knob 2** | `Listen to`. |
| **Knob 3** | `Device type`. |
| **MENU knob**: push, or tap `Capture` | Start the capture. On a slot in use the button asks `Replace?` first: do it again to replace what is there. |
| Tap **‹** or **›** | The previous or next slot. |
| Tap the list button | Every slot in a list ([below](#the-list-of-slots)). |
| Tap the slot's name | Rename it, on the name keyboard. |
| Tap a side of `Listen to` or `Device type` | Choose it. |
| **EXIT** or **‹** in the top bar | Back. |
| **EFX**, **CTRL** | Nothing. |
| Other buttons, footswitches | As on every screen ([What the buttons do on each screen](01-getting-around.md#what-the-buttons-do-on-each-screen)). |

### The list of slots

![The list of slots, with a capture in the first](images/13_capture_slots.png)

`Choose a slot` shows every slot with its number, its name and what it holds; the slot chosen is amber.

| Control | What it does |
|---|---|
| **MENU knob**: turn, or **Knob 1** | Move the white ring. |
| **MENU knob**: push | Choose the slot in the ring. |
| Tap a slot | Choose it. |
| Drag | Scroll the list. |
| **EXIT**, `Close`, or tap above the list | Close without changing. |

## How to capture a device

**Never connect an amplifier's speaker output to the pedal**: it can damage both. Use the amp's effects send, line
output or headphone output, or a load box with a line output, and keep the amp's speaker or load connected as its
manual says.

1. Connect **FX SEND** to the device's input, and the device's output to **FX RETURN**.
2. Open the capture screen and choose a slot. An empty one saves a question.
3. Leave `Listen to` on `Device` and play: you should hear the device. Set it as you want it captured.
4. Choose the `Device type`.
5. Push the **MENU knob**, or tap `Capture`. Nothing you play is recorded: the pedal plays its own signal.

The pedal is silent and busy for about 5 minutes. The screen shows the step it is on (`Recording the device`,
`Analysing`, `Fine-tuning`, `Saving`), a bar, and the time left (`about 3 min left`). You can turn the device off
after `Recording the device`. Only **EXIT** works meanwhile: it cancels, and the slot stays as it was. A loop in the
looper is lost.

![A capture just made](images/13_capture_done.png)

When it ends, the screen says `Saved`, with the slot and the name it was given (`CAPTURE 01`, the next free number),
and `Listen to` goes to `Clone`. Switch it between `Device` and `Clone` to compare them, and tap the name to give the
capture a better one.

### When it does not work

| The screen says | What to do |
|---|---|
| `The FX RETURN clipped: turn the device's output down and capture again.` | The device is too loud for the pedal: lower its output volume (not its gain, which is part of the sound). |
| `Nothing came back: check the cables and that the device is on and not muted.` | Check that you hear the device with `Listen to` on `Device`. |
| `The analysis did not work out`, and a number | What came back was too quiet or too different from an amp's answer: turn the device up a little and turn its effects off. |
| `The capture could not be saved in the slot.` | Try another slot. |

In all of these the slot stays as it was.

## How to use a capture in a preset

1. On the [chain](04-chain.md#the-chain-screen), tap an empty place, or replace the amp.
2. Choose the `Clone` category, then `Captures`, then your capture by its name.
3. If you captured with `Amp`, have a `Cabinet` block after it.

With `Gain` and `Volume` at 50 the capture is as loud as the device was. See
[NAM captures in the Clone slots](../nam.md) for the slots in detail.
