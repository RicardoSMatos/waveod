# 6. Scenes

A scene is a version of the same preset: the same effects in the same chain, with different blocks on and some
knobs at different values. Each preset has four scenes. Calling one changes the sound at once, with no gap, so you
can go from a clean rhythm sound to a lead with delay in the middle of a song.

## What a scene remembers

- **Which blocks are on.** Each scene has its own on and off for every block.
- **The values of its scene knobs.** A **scene knob** is a knob of a block that has its own value in each scene. A
  preset can have up to 32 of them.

Everything else is shared by the four scenes: which effects are in the chain and where, every other knob, the tempo
and the preset's volume, and what the footswitches, pedals and modulators do. A block you add to the chain starts on
in every scene. A block you change to another effect (`Replace the effect`) keeps its on and off in each scene, but
its knobs stop being scene knobs.

Until you change them, the four scenes are the same. Calling a scene is not a change: the preset does not need saving
for it. When you do save, the pedal also remembers which scene was playing, and the preset starts in that scene the
next time you load it.

## Playing scenes

The easiest way is Scenes mode: **A** to **D** call scenes 1 to 4 (as the pedal comes), and the Scenes home screen
shows them; you can also tap a scene there. [The Scenes home screen](02-playing-live.md#the-scenes-home-screen)
describes that screen.

In every mode you can also call a scene:

- with a footswitch that has an action to call a scene, the next scene or the previous one
  ([Scenes](07-controls.md#scenes));
- by swiping the scene button in the top bar: to the left for the next scene, to the right for the previous one;
- from the scene menu ([below](#the-scene-menu));
- with a MIDI message: control change 30, values 0 to 3 ([Fixed MIDI messages](07-controls.md#fixed-midi-messages)).

When you call a scene from any screen but the Scenes home screen, a message shows its name for a moment (`Scene 2`
while it has no name of its own).

The new scene's knob values slide in over about 30 milliseconds, so that a jump in a level or a tone does not click.
Switches, choices from a list and knobs with only a few steps change at once, and so do the knobs of a block that the
new scene turns on and the knobs a modulator is moving.

## Where scenes are edited

You make scenes where you hear them: on the chain and on a block's screen. What you change there goes to all four
scenes or only to the scene that is playing, and the scene button tells you which.

### The scene button

The **scene button** in the top bar shows the scene that is playing, `C1` to `C4`. Tap it for the scene menu; swipe
it sideways for the next or previous scene ([Getting around](01-getting-around.md#the-top-bar)). It is always on the
chain, at the right end of the bar on a block's screen and on the microphone screen, and on the Presets and Stomp
home screens and the tuner while the scenes are in play. The Scenes home screen does not have it: it shows the scenes
itself.

- **Grey:** the scenes are not in play. Turning a block on or off changes it in all four scenes, and knobs are just
  knobs.
- **Amber:** the scenes are in play. Turning a block on or off changes it in the scene that is playing only, and (as
  the pedal comes) a knob you turn becomes a scene knob ([Knobs in scenes](#knobs-in-scenes)). The block's `On` /
  `Off` button on the chain and on its screen also names the scene (`C2`).

The scenes are in play:

- in Scenes mode;
- once you choose a scene to edit: in the scene menu, by swiping the scene button, or by holding a scene on the
  Scenes home screen. This lasts until you load another preset;
- while the preset's scenes are already different: a scene has a name, the preset has scene knobs, a block is on in
  one scene and off in another, or a scene other than scene 1 is playing.

![Scene 2 on the chain: the delay on in this scene, its Mix a scene knob](images/06_chain.png)

On the chain and on a block's screen, a scene knob says `Scene` in amber on its card. On a block's screen, a scene
knob that a pedal or a footswitch also moves shows that one's name and a plus instead (`EXP 1A +`, for example).

![A block's screen in scene 2: the scene button at the right of the bar, Mix a scene knob](images/06_edit.png)

### What else changes a scene

While the scenes are in play, a block switched by a footswitch (in Stomp mode, for example) or by the toe switch
changes in the scene that is playing, as if you had switched it on the screen. So do the MIDI messages that switch a
block or turn a home screen knob without being set up as an action (control changes 43 to 54 and 16 to 21,
[Fixed MIDI messages](07-controls.md#fixed-midi-messages)).

Some moves only play: an expression pedal and a MIDI CC set up as an action
([What a CC does to its actions](07-controls.md#what-a-cc-does-to-its-actions)) switch blocks and turn knobs, and the
modulators turn knobs, without changing the scene. The next scene you call puts back what the scene has.

## The scene menu

![The scene menu, before a scene is chosen](images/06_scene_menu.png)

Tap the scene button to open the scene menu, a sheet ([Getting around](01-getting-around.md#sheets)) titled
`Scenes`. It shows the four scenes, each with its number, its name and a mark for each block of the chain (in the
block's colour when it is on in that scene). Under them are three buttons, and at the bottom a line that tells you
what will happen to your changes.

While the scenes are not in play, the line says `Choose a scene to edit: the blocks and knobs you change stay in it.`

![The scene menu while scene 2 is edited](images/06_scene_menu_editing.png)

While they are in play, the scene that is playing is amber and the line says where your changes go:
`What you switch and turn from now on stays in Scene 2.` (with `Manual` set, the line of
[Knobs in scenes](#knobs-in-scenes)).

| Control | What it does |
|---|---|
| Tap a scene | Play it and close the menu. From now on your changes go to it. |
| Tap `Copy to...` | Copy the scene that is playing onto another one ([below](#how-to-copy-a-scene)). |
| Tap `Rename` | Name the scene that is playing ([below](#how-to-name-a-scene)). |
| Tap `Back to saved` | Put the scene that is playing back as the saved preset has it ([below](#how-to-undo-your-changes-to-a-scene)). |
| **MENU knob**: turn | Move the white ring over the scenes and the three buttons. |
| **MENU knob**: push | Take what the ring is on. |
| **EXIT**, `Close`, or tap above the sheet | Close the menu. |
| Footswitches | As always. When one calls a scene (in Scenes mode, for example), the menu shows the new one. |
| **EFX** | Nothing. |
| Other buttons, **Knobs 1, 2, 3** | As on the screen under the menu. |

`Copy to...`, `Rename` and `Back to saved` always act on the scene that is playing, not on the one with the white
ring.

### How to copy a scene

![Choosing where to copy scene 2](images/06_copy.png)

Copying is a quick start for a scene that is almost like another one.

1. Play the scene you want to copy (tap it in the scene menu).
2. Tap the scene button, then `Copy to...`. The title becomes `Copy Scene 2 to...`, the buttons go away, and the
   scene being copied is faded.
3. Tap the scene to copy it onto. Its blocks and scene knobs become the same as the scene you copied, the menu closes
   and a message says `Scene 2 copied to Scene 3`. Its name stays.

| Control | What it does |
|---|---|
| Tap a scene | Copy onto it, and close the menu. |
| **MENU knob**: turn | Move the white ring over the other scenes and `Cancel`. |
| **MENU knob**: push | Take what the ring is on. |
| **EXIT**, `Cancel`, tap the faded scene, or tap above the sheet | Back to the scene menu without copying. |
| **EFX** | Nothing. |
| Other buttons, footswitches | As on the screen under the menu. |

### How to name a scene

1. Play the scene.
2. Tap the scene button, then `Rename`. The name keyboard opens, titled `Scene 2 name`, with the scene's name in it
   (`Scene 2` while it has none of its own).
3. Type the name, up to 10 characters, and tap `Done` (or press **SAVE**). **EXIT** goes back without changing it.

[The name keyboard](03-saving.md#the-name-keyboard) explains the keyboard. The name shows in the scene menu, on the
Scenes home screen, on the footswitches that call the scene and in the message when you call it. An empty name gives
the scene back its number.

### How to undo your changes to a scene

1. Play the scene.
2. Tap the scene button, then `Back to saved`. The scene goes back to how it is in the saved preset: its blocks on and
   off, its scene knobs' values and its name. A message says `Scene 2 as saved`. The other scenes keep your changes.

Blocks you added, or changed to another effect, since the last save keep what they have. When nothing is saved at the
preset's place, the message is `Preset not saved` and nothing changes.

## How to set up scenes for a preset

1. In Presets mode, load the preset and open the chain (push the **MENU knob**, or press **EFX**). If the scene
   button is grey, set up the sound the scenes share first: what you change now goes into all four scenes.
2. Tap the scene button and tap scene 2. Change only what is different in this scene: for example, select the delay,
   press **EFX** to turn it on, and turn its mix up.
3. Do the same for the other scenes you need. Scene 1 keeps the shared sound unless you change it too.
4. To name a scene, play it, tap the scene button, tap `Rename`, type the name and tap `Done`.
5. Play the scene the preset should start in, and press **SAVE** twice to save the preset with its scenes
   ([The save screen](03-saving.md#the-save-screen)).

In Scenes mode you can also hold a scene on the Scenes home screen: that scene plays and the chain opens on it.

Once the preset has scenes of its own, the scene button stays amber: a knob you turn then becomes a scene knob (with
`Auto`). To change a shared knob for all four scenes, set `Knobs in scenes` to `Manual` for a moment, or turn the knob
and then make it a normal knob again: it keeps its new value in every scene
([below](#how-to-make-a-knob-a-scene-knob-or-a-normal-knob-again)).

## Knobs in scenes

How knobs become scene knobs depends on Settings › `Presets` › `Knobs in scenes`, on the settings' second page
([`Presets`](12-global.md#presets)):

- `Auto` (as the pedal comes): while the scene button is amber, any knob you turn becomes a scene knob: on the chain,
  on a block's screen, with the home screen knobs (on the Scenes home screen too) or with the MIDI messages that turn
  them. The scene that is playing gets the new value, and the other scenes keep the value the knob had before. The
  line in the scene menu says `What you switch and turn from now on stays in Scene 2.`
- `Manual`: only the blocks follow the scenes by themselves. A knob is a scene knob only when you make it one
  ([below](#how-to-make-a-knob-a-scene-knob-or-a-normal-knob-again)). The line in the scene menu says
  `Blocks you switch stay in Scene 2; knobs only when set to a value per scene.`

![The scene menu with Knobs in scenes set to Manual](images/06_scene_menu_manual.png)

Either way, turning a knob that is already a scene knob changes it in the scene that is playing only.

A knob moved by an expression pedal, a footswitch, a modulator or a MIDI CC set up as an action never becomes a scene
knob, and neither do the knobs set by choosing a favorite. A preset has
room for 32 scene knobs. When they are all taken (in `Auto`), a new one takes the place of a scene knob that has the
same value in the four scenes; that one becomes a normal knob again, and the sound does not change. If there is none, the
message `Limit of 32 scene parameters` appears and the knob you turn stays a normal knob: it changes in every scene.

### How to make a knob a scene knob, or a normal knob again

![The screen a knob's card opens: Different in each scene](images/06_per_scene.png)

1. On the block's screen, hold the knob's card (or turn the knob, then press **EXP**). The screen that sets what moves
   the knob opens, `Move a pedal or step on a switch`
   ([Assigning a footswitch to a knob](07-controls.md#assigning-a-footswitch-to-a-knob)).
2. Tap `Different in each scene`, or press **EFX**. `Yes` makes the knob a scene knob, every scene starting at its
   value now. `No` makes it a normal knob again: it keeps the value it has now, in every scene.
3. Press **EXIT** (or **EXP**).

Careful: while that screen is open, the next pedal you move or MIDI CC the pedal receives is set to move that knob,
and so is the next footswitch you step on (one that already does something in every preset asks first).
