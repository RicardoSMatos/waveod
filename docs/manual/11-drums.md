# 11. Drum machine

The drum machine plays a drum rhythm to practise or jam with: 100 built-in rhythms in eight styles, and up to 20 of
your own. It can keep its own tempo or follow the tempo of your effects.

## The drum machine

![The drum machine, playing](images/11_drums.png)

Press **DRUM** to open it, or tap `Drums` in the menu's [`Utilities`](01-getting-around.md#utilities). The top bar shows **‹**, `Drums` and
`They keep playing when you leave`, and at the right a switch, `Follow the preset tempo` with `Off` or `On`
([below](#following-the-effects-tempo)).

On the left, two lists: the styles (`Rock`, `Blues`, `Funk`, `Jazz`, `Pop`, `Electronic`, `World`, `Metronome` and
`My rhythms`) and the rhythms of the style shown. The style and the rhythm chosen are amber; the rhythm turns green
while it plays. On the right, the start / stop button (amber with ▶ when stopped, green with ■ while playing) with
`Stopped` or `Playing` under it, and four dots that light up with the beats of the bar, the first one green.

The knob cards: `Style` (with the rhythm's number among the 100 in its corner, `Rhythm 1`), `Tempo` (40 to 300 `BPM`)
and `Volume` (0 to 100).

The drums keep playing when you leave the screen, and they come out of both outputs. The pedal remembers the rhythm,
the tempo, the volume and whether the drums follow the effects' tempo, also after it restarts. Its card in
`Utilities` says `Playing` or `Stopped`.

| Control | What it does |
|---|---|
| **MENU knob**: turn | The next or previous rhythm (at the end of a style it goes on into the next one). |
| **MENU knob**: push, **DRUM** | Start or stop the drums. |
| **Knob 1** | The style. |
| **Knob 2** | The tempo, 40 to 300 BPM. While the drums follow the effects' tempo, it changes that tempo instead ([below](#following-the-effects-tempo)). |
| **Knob 3** | The volume, 0 to 100. |
| **CTRL** | Follow the effects' tempo on or off. |
| **EFX** | The chain ([The chain](04-chain.md#the-chain-screen)); the drums keep playing. **EXIT** from there goes to the home screen. |
| **EXIT** or **‹** | Back. The drums keep playing. |
| Tap a style or a rhythm | Choose it. |
| Drag a list up or down | Scroll it. |
| Tap the round button | Start or stop the drums. |
| Tap the switch in the top bar, or the `Tempo` card | Follow the effects' tempo on or off. |
| Drag `Style`, `Tempo` or `Volume` sideways | Change it. |
| Other buttons, footswitches | As on every screen ([What the buttons do on each screen](01-getting-around.md#what-the-buttons-do-on-each-screen)). |

### Following the effects' tempo

![The drums following the preset's tempo](images/11_drums_follow.png)

With the switch on (`Follow the preset tempo` `On`), the drums play at the same tempo as your delays and other tempo
effects: the preset's `BPM`, any tap tempo or MIDI clock, or the global tempo when it is on (Settings › `Presets` ›
`Global tempo`, see [`Presets`](12-global.md#presets)); the switch then reads `Follow the global tempo`. Change presets
and the drums follow the new tempo. The `Tempo` card shows `Preset` (or `Global`) in its corner, and **Knob 2**
changes the preset's tempo (or the global tempo), so everything stays together. A change to the preset's tempo is a
change to the preset: save it to keep it ([The save screen](03-saving.md#the-save-screen)).

With the switch off, the drums keep their own tempo, set with **Knob 2**.

The looper can close its loops on the drums' beat: see [Sync](10-looper.md#sync).

### My rhythms

![My rhythms, with nothing imported yet](images/11_drums_my_rhythms.png)

`My rhythms`, the last style, holds 20 places for your own rhythms. You make them from MIDI drum files with the
waveod Studio app on your computer, which loads them into the pedal. Each place shows its number and the rhythm's
name, or `(empty)`. The line under the title reads `Your own rhythms`, and a line under the lists reminds you that
`Empty places are skipped. Add rhythms from MIDI files with waveod Studio.`

- Choose one of your rhythms and it plays instead of the built-in one. The `Style` card then shows its place in its
  corner (`M3`).
- If the MIDI file had a tempo, the drums take it (unless they follow the effects' tempo).
- A rhythm marked `Once` plays one time and stops, instead of repeating.
- Turning the **MENU knob** skips the empty places, and tapping one does nothing.
- With no rhythm imported yet, the built-in rhythm you had keeps playing.

### Drums from the footswitches

Three footswitch actions work on any screen ([Functions](07-controls.md#functions) explains how to set one on a
footswitch):

- `Drums`: start or stop the drums (the message says `Drums on` or `Drums stopped`).
- `Rhythm +` and `Rhythm −`: the next or previous rhythm; a message shows its name. In `My rhythms` they step through
  your own rhythms.

### How to play along with the drums

1. Press **DRUM**.
2. Turn **Knob 1** to pick a style, and the **MENU knob** to pick a rhythm.
3. Push the **MENU knob** to start.
4. Set the tempo with **Knob 2** (or press **CTRL** to follow your preset's tempo) and the volume with **Knob 3**.
5. Press **EXIT** and play. To stop, press **DRUM** twice (the first press opens the drum machine).
