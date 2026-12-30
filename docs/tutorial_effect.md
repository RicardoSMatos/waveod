# Tutorial: your first effect, from an empty file to a `.wvfx`

You will write a small overdrive in C, hear it on your computer, try it on the pedal, and pack it into one file that
others can install. It has four knobs (Drive, Tone, Level, Shape) and about 100 lines.

You need to know a little C: functions, structs, pointers. You do not need to build the firmware.

1. [Set up](#1-set-up)
2. [Start the block](#2-start-the-block)
3. [Write the effect](#3-write-the-effect)
4. [How it works](#4-how-it-works)
5. [Build it](#5-build-it)
6. [Hear it without the pedal](#6-hear-it-without-the-pedal)
7. [Try it on the pedal](#7-try-it-on-the-pedal)
8. [Pack it](#8-pack-it)
9. [Install and share it](#9-install-and-share-it)
10. [Draw a screen on the pedal (optional)](#10-draw-a-screen-on-the-pedal-optional)
11. [Make a page for the Studio (optional)](#11-make-a-page-for-the-studio-optional)

[When something goes wrong](#when-something-goes-wrong) lists the errors you are most likely to see.

The commands are written for PowerShell on Windows, and that is where they were run. They were not tried on macOS or
Linux.

## 1. Set up

| You need | For | Where |
|---|---|---|
| this repository | the SDK and the tools | `git clone https://github.com/zxmarcos/waveod` |
| Python 3.10 or later | the tools | [python.org](https://www.python.org) |
| Arm Toolchain for Embedded 23.1.0 | building for the pedal | [its releases](https://github.com/arm/arm-toolchain/releases), the file `ATfE-23.1.0-...` for your system |
| Zig | building the preview for web pages, and a screen (step 10) for the Studio | [ziglang.org](https://ziglang.org/download/) (tried with 0.14.0-dev.1722) |
| Node | running those two when they are checked, and building a page for the Studio (step 11) | [nodejs.org](https://nodejs.org) (tried with 24) |
| `unicorn` | an ARM emulator, to run your effect on the computer | `pip install unicorn` |
| ffmpeg | converting sound files, in step 6 only | [ffmpeg.org](https://ffmpeg.org/download.html) |

The first three are enough to build an effect. Zig and Node are for the package (step 8); `unicorn` is for that and for
listening on the computer.

Unzip the toolchain and Zig anywhere, then tell the tools where they are.

The Zig compiler is called as `zig cc`, two words, and the tools want one program, so make a file that joins them.
Save this as `zigcc.cmd`, with your own path:

```bat
@"C:\tools\zig\zig.exe" cc %*
```

Then, in the terminal you will work in:

```powershell
$env:ATFE_ROOT = "C:\tools\ATfE-23.1.0-Windows-x86_64"     # the folder that has bin\clang.exe
$env:WAVEOD_HOST_CC = "C:\tools\zigcc.cmd"
```

These last until you close the terminal.

Run every command below from the repository's folder. Keep your effects outside it, in a folder of their own beside it:

```powershell
mkdir ../my-effects
```

## 2. Start the block

An effect is called a *block*. Ask for the source of a new one:

```powershell
python tools/wvfx.py new "First Drive" --menu DRV -o ../my-effects/first_drive.c
```

```
../my-effects/first_drive.c: "First Drive", DRV, id 0x5703ec42 (first_drive_block)
```

- **The name** is what the pedal shows, up to 23 characters.
- **The menu** is the category it appears in: `DYN FX WAH DRV EQ MOD DLY RVB VOL` are the usual ones.
- **The id** is how presets find your effect. It is worked out from the name, so everyone who follows this tutorial
  gets the same one. Give an effect that you will share a name of its own.

The file already is a working effect, with a level and a tone, and it is a good start for your next one. Here you will
replace it with a drive.

## 3. Write the effect

Replace everything in `first_drive.c` with this:

```c
/*
 * First Drive (DRV > User): the block of docs/tutorial_effect.md. Gain into a clipper, a one-pole tone, a level.
 */
#include "sdk/wvfx.h"

enum { K_DRIVE, K_TONE, K_LEVEL, K_SHAPE };
enum { SOFT, HARD };

static const struct wvfx_param params[] = {
    /* name, min, max, step, default, knob word, format, sync, pad, options, unit */
    { "Drive", 0.0f, 40.0f, 0.5f, 20.0f, K_DRIVE, 0, 0, 0, 0, "%.1f dB" },
    { "Tone", 0.0f, 100.0f, 1.0f, 50.0f, K_TONE, 0, 0, 0, 0, "%.0f%%" },
    { "Level", -30.0f, 6.0f, 0.5f, -9.0f, K_LEVEL, 0, 0, 0, 0, "%.1f dB" },
    { "Shape", 0.0f, 1.0f, 1.0f, SOFT, K_SHAPE, 0, 0, 0, "Soft\0Hard\0", 0 },
};

/* what the knobs ask for, in the units the sums use */
struct target {
    float pre, coef, level, wet;
};

struct state {
    float rate;
    struct target now;              /* where the last block of audio ended */
    float lp[2];                    /* the tone filter, per channel */
};

/* tone 0..100 % -> the low pass's one-pole coefficient, 500 Hz .. 20 kHz */
static float tone_coef(float rate, float tone)
{
    float hz = 500.0f * wvfx_exp2(wvfx_clamp(tone, 0.0f, 100.0f) * 0.0532f);
    return 1.0f - wvfx_exp2(-9.0647202f * hz / rate);     /* 1 - e^(-2 pi f / rate) */
}

static struct target read_knobs(float rate, const float *knobs, int enabled)
{
    struct target t = {
        .pre = wvfx_db(knobs[K_DRIVE]),
        .coef = tone_coef(rate, knobs[K_TONE]),
        .level = wvfx_db(knobs[K_LEVEL]),
        .wet = enabled ? 1.0f : 0.0f,
    };
    return t;
}

static inline float clip(float x, int shape)
{
    if (shape == HARD)
        return wvfx_clamp(x, -1.0f, 1.0f);
    return x / (1.0f + (x < 0.0f ? -x : x));
}

static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    (void)buffer;
    struct state *s = state;
    s->rate = env->rate;
    s->now = read_knobs(s->rate, knobs, 1);
    s->lp[0] = s->lp[1] = 0.0f;
    return 0;
}

static void process(void *state, const struct wvfx_io *io)
{
    struct state *s = state;
    struct target now = s->now, to = read_knobs(s->rate, io->knobs, io->enabled);
    float dpre = wvfx_ramp_step(now.pre, to.pre, io->frames);
    float dcoef = wvfx_ramp_step(now.coef, to.coef, io->frames);
    float dlevel = wvfx_ramp_step(now.level, to.level, io->frames);
    float dwet = wvfx_ramp_step(now.wet, to.wet, io->frames);
    int shape = io->knobs[K_SHAPE] >= 0.5f ? HARD : SOFT;
    float *x = io->io;
    for (int f = 0; f < io->frames; f++, x += 2) {
        now.pre += dpre;
        now.coef += dcoef;
        now.level += dlevel;
        now.wet += dwet;
        for (int c = 0; c < 2; c++) {
            s->lp[c] += now.coef * (clip(now.pre * x[c], shape) - s->lp[c]);
            x[c] += now.wet * (now.level * s->lp[c] - x[c]);
        }
    }
    s->now = to;                    /* exactly there: the steps' rounding does not add up */
}

const struct wvfx_desc first_drive_block = {        /* <file name>_block: the tools look for it by this name */
    .magic = WVFX_MAGIC,
    .abi = WVFX_ABI,
    .id = WVFX_ID(WVFX_DRV, 0xEC42),
    .menu = WVFX_DRV,
    .nparams = sizeof params / sizeof params[0],
    .flags = 0,
    .name = "First Drive",
    .category = "User",
    .params = params,
    .state_size = sizeof(struct state),
    .buffer_size = 0,
    .init = init,
    .process = process,
    .poll = 0,
};
```

## 4. How it works

**The descriptor** (`first_drive_block`, at the end) is all the pedal knows about your effect: its id, name, knobs,
how much memory it wants, and which functions to call.

**The parameters** are the knobs, in the order the pedal shows them. Each has a range, a step, a default and a *knob
word*, the place where a preset keeps its value. `unit` is how the number is written. `options` gives names to the
values 0, 1, 2...: Shape is a knob that reads "Soft" or "Hard".

**`init`** runs once, when the effect is loaded. The memory you get is not cleared, so set everything in it. The
tools that run your effect on the computer start from zeros, so they will not show you that you forgot something.

**`process`** runs for every block of audio, 64 frames at most, at 44.1 kHz. That is one call every 1.45 ms.

- `io->io` is the sound: left, right, left, right... You change it in place. Full scale is 1.0.
- `io->knobs` has the knobs' values now. They may change between any two calls.
- `io->enabled` is 0 when the player turns the block off. **Bypass is your job:** the block is still called and must let
  the sound through. Here `wet` goes to 0, and what comes out is what came in.

**Nothing jumps.** If a gain changed at once, you would hear a click. So each value moves in a straight line from where
the last call ended (`s->now`) to where the knob is (`to`), over one block. `wvfx_ramp_step` gives the size of each
step. Shape is the exception: it switches at once.

Three rules come from how the pedal runs effects:

- **No variables that outlive a call, except in the state.** The same code may be running twice in one preset, so a
  global or `static` variable would be shared by both. The build refuses it. Constant tables are fine.
- **No C library.** There is no `math.h`. `sdk/wvfx.h` has the usual helpers (`wvfx_db`, `wvfx_exp2`, `wvfx_log2`,
  `wvfx_clamp`, `wvfx_coef`), and `dsp/fmath.h` has `sinf`, `cosf`, `expf`, `logf` and `sqrt`.
- **Write `1.0f`, not `1.0`.** Without the `f` the sum is done in double precision, which is slower. With only the soft
  clipper's line written that way, this effect goes from 8,083 cycles to 10,906 on the pedal.

An effect that remembers more sound than a filter does, such as a delay, asks for it in `buffer_size` and gets it as
`buffer`. That memory is larger and slower than the state.

## 5. Build it

```powershell
python tools/wvfx.py build ../my-effects/first_drive.c
```

```
out/fx/first_drive.elf: 2008 bytes, ER_IROM 1124, ER_SROM 251, 14 relocations; First Drive (0x5703ec42, menu 3, 4 parameters, state 28, buffer 0)
```

The `.elf` is the *module*: your effect as the pedal runs it. The path is printed in full; it is shortened here.

## 6. Hear it without the pedal

`tools/wvfx_emu.py` runs the module itself, the ARM code, in an emulator. It reads and writes raw samples, and
ffmpeg converts them. Put a recording of a guitar plugged straight into the computer in your effects' folder, as
`guitar.wav`:

```powershell
ffmpeg -i ../my-effects/guitar.wav -f f32le -ac 2 -ar 44100 ../my-effects/in.f32
python tools/wvfx_emu.py out/fx/first_drive.elf ../my-effects/in.f32 ../my-effects/out.f32 30 60 -9 1
ffmpeg -f f32le -ac 2 -ar 44100 -i ../my-effects/out.f32 ../my-effects/out.wav
```

The numbers at the end are the knobs, in the order of `params`: Drive 30, Tone 60, Level -9, Shape Hard. Leave them out
for the defaults.

A drive on its own sounds harsh and thin, because there is no amp or cabinet after it. Judge it in a preset that has
them.

## 7. Try it on the pedal

You need a pedal that runs waveod.

**Install it:** open waveod Studio, go to **Effects**, choose **Install modules…** and pick
`out/fx/first_drive.elf`. It appears under DRV, after the pedal's own effects. To try a new version, build and install
again: it takes the place of the old one, and your presets keep using it.

**See what it costs:** open the **Performance** tab, choose the **.elf / .c file** source and pick `first_drive.c`.
**Watch** builds and measures it again each time you save. The effect goes only to the pedal's RAM, nothing is
installed, and the sound stops for a few seconds during each measurement. From a terminal:

```powershell
python tools/bench.py ../my-effects/first_drive.c --watch
```

First Drive takes about 8,100 cycles per block of audio, 0.9 % of the processor. A preset shares the processor among
all its blocks, so small numbers matter. [bench.md](bench.md) explains the measurements.

## 8. Pack it

The `.elf` does not say who made the effect or which version it is. An effect package, `.wvfx`, does. It is one file with
the module, those facts, and a *preview*: the same effect built for web pages, so that people can hear it in a browser.

Write the facts beside the source, in `../my-effects/first_drive.wvfx.json`:

```json
{
  "uid": "your-name.first-drive",
  "release": "1.0.0",
  "author": "Your Name",
  "license": "MIT",
  "description": { "en": "A small overdrive with a soft and a hard clipper." }
}
```

- **`uid`** names your effect among everyone's: you, a dot, the effect. Use only `a-z`, `0-9` and `-`. It never
  changes, because it is how the Studio knows that 1.1.0 is a new version of your 1.0.0.
- **`release`** is three numbers. Raise it each time you share a new version.
- **The other fields** are optional, and so are `homepage` and `source` (`https://` addresses). The
  [format's description](wvfx_package.md) has them all.

Then:

```powershell
python tools/wvfx.py pack ../my-effects/first_drive.c
```

```
out/fx/build/first_drive/module.elf: 2008 bytes, ER_IROM 1124, ER_SROM 251, 14 relocations; First Drive (0x5703ec42, menu 3, 4 parameters, state 28, buffer 0)
preview: the same as the module, bit for bit, over 1.5 s of sound
out/fx/first_drive.wvfx: 2951 bytes, your-name.first-drive 1.0.0
  module   First Drive, DRV (0x5703ec42), 4 parameters, abi 1, 2152 bytes
  preview  interface 1, 2485 bytes
```

`pack` plays the same sound through the module and the preview, moving the knobs and switching the bypass on the way.
If one bit of the result differs, it writes no package. So what people hear on a page is what the pedal plays.

**`out/fx/first_drive.wvfx` is your effect, ready to give to others.**

To check a package, yours or someone else's:

```powershell
python tools/wvfx.py check out/fx/first_drive.wvfx
```

Without Zig, Node or `unicorn` you can still make a package that has no preview: add `--no-preview` to `pack`.

## 9. Install and share it

**Install modules…** in the Studio's **Effects** tab takes the `.wvfx` just like the `.elf`, and shows who made it, its
version and its description first.

An `.elf` from `build` does not say whose it is. So when the code has changed between the two, the Studio asks before
one takes the other's place: the package over the `.elf` of step 7, or a new `.elf` over the package while you work on
the next version. Choose **Install anyway**. An `.elf` put over the package also takes the package's editors (steps 10
and 11) away from the Studio.

waveod Studio 0.6.0 and earlier open only the `.elf`. For someone with one of those, send
`out/fx/first_drive.elf` as well.

Once others have your effect, their presets depend on it:

- **Keep the id and the `uid`.** With another id, their presets no longer find the effect.
- **Keep each knob's word, and what its values mean.** Presets store the numbers. Add new parameters at the end, with new
  words.
- **Expect any number in a word you start using later.** In a preset saved before, one of the first 15 words holds 0 or
  what another effect left there, not your new default. Bring it into its range with `wvfx_clamp`, and make 0 sound as
  the effect did before.
- **Keep the options' order,** and add new ones after the last.

A block may have up to 32 parameters. One with more than 15 needs a firmware later than 0.6.0; the build tells you when
that is the case.

## 10. Draw a screen on the pedal (optional)

![First Drive's own screen on the pedal: its curve, with Drive, Tone and Level under it](images/tutorial_editor.png)

A block can also have a screen of its own on the pedal, opened from a button on the edit screen. It is written in C, like
the effect.

It travels in the `.wvfx`, inside the module, and waveod Studio shows the same screen. The pedal and the Studio must both
be later than 0.6.0. On an older pedal your effect plays the same and has its knobs.

### Write it

Save this as `../my-effects/first_drive_editor.c`:

```c
/*
 * First Drive's screen on the pedal (docs/tutorial_effect.md): what comes out for what goes in, from silence at the
 * left to full scale at the right. A drag up or down turns Drive, a tap changes Shape.
 */
#include "sdk/wvfx.h"
#include "sdk/wvui.h"

enum { DRIVE, TONE, LEVEL, SHAPE, PARAMS };     /* the block's parameters, in its descriptor's order */

#define POINTS 61                               /* of the curve */
#define PAD    10                               /* over and under it */
#define DB_PER_PIXEL 0.25f

struct my_ui {
    wvui_obj *plot;
    int page;                                   /* the dock: 0 = Drive, Tone, Level; 1 = Shape */
    float value[PARAMS];
    float start;                                /* Drive when the finger came down */
    int16_t y[POINTS];
};

/* the words on the screen, and the one on its button */
static const char W_SOFT[] = "Soft";
static const char W_HARD[] = "Hard";
static const char W_PILL[] = "Curve";

static void draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct my_ui *s = state;
    ui->line(g, 0, h - PAD, w, PAD, 1, WVUI_C_FAINT);               /* a clean sound, to compare with */
    ui->curve(g, 0, s->y, POINTS, w, 3, WVUI_C_BLOCK);
    ui->word(g, w - 60, h - 30, 50, s->value[SHAPE] >= 0.5f ? W_HARD : W_SOFT, WVUI_F_BODY, WVUI_C_PRIMARY);
}

static void touch(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct my_ui *s = state;
    if (t->kind == WVUI_TAP)
        ui->set(SHAPE, s->value[SHAPE] >= 0.5f ? 0.0f : 1.0f);
    if (t->kind != WVUI_DRAG)
        return;
    if (t->first)
        s->start = s->value[DRIVE];
    ui->set(DRIVE, s->start - (float)t->dy * DB_PER_PIXEL);         /* up is less y */
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct my_ui *s = state;
    s->plot = ui->box(0, WVUI_GUTTER, 0, w - 2 * WVUI_GUTTER, h, WVUI_C_SUNK, WVUI_R_CARD);
    ui->on_draw(s->plot, draw);
    ui->on_touch(s->plot, touch, 0);
}

static void refresh(void *state, const struct wvui *ui)
{
    struct my_ui *s = state;
    struct wvui_param p;
    for (int i = 0; i < PARAMS; i++) {
        if (ui->param(i, &p) != 0)
            return;                             /* not this block's list */
        s->value[i] = p.value;
    }

    /* the block's own clipper, without the tone and the level */
    float pre = wvfx_db(s->value[DRIVE]), height = (float)(WVUI_H - WVUI_PILLS_H - 2 * PAD);
    for (int i = 0; i < POINTS; i++) {
        float x = pre * (float)i / (float)(POINTS - 1);
        float out = s->value[SHAPE] >= 0.5f ? wvfx_clamp(x, 0.0f, 1.0f) : x / (1.0f + x);
        s->y[i] = (int16_t)((float)PAD + (1.0f - out) * height);
    }

    if (s->page == 0) {
        ui->dock_param(0, DRIVE, WVUI_VALUE, 0);
        ui->dock_param(1, TONE, WVUI_VALUE, 0);
        ui->dock_param(2, LEVEL, WVUI_VALUE, 0);
    } else {
        ui->dock_param(0, SHAPE, WVUI_OPTIONS, 0);
        ui->dock_param(1, -1, WVUI_VALUE, 0);                       /* an empty card */
        ui->dock_param(2, -1, WVUI_VALUE, 0);
    }
    ui->redraw(s->plot);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct my_ui *s = state;
    if (in->control != WVUI_MENU || in->kind != WVUI_TURN)
        return 0;                               /* not used: the firmware turns the dock's parameters itself */
    s->page = in->delta > 0;
    ui->changed();
    return 1;
}

static const struct wvui_editor editor = {
    WVUI_EDITOR, .state_size = sizeof(struct my_ui), .flags = WVUI_PILLS,
    .create = create, .refresh = refresh, .input = input,
};

/* the block's id, the word on its button, the editor */
const struct wvui_entry WVUI_ENTRY = { WVFX_ID(WVFX_DRV, 0xEC42), W_PILL, &editor };
```

- **`ui`** is all the editor has of the pedal: a table of functions to make things, draw them, and read and set the
  block's parameters. [`src/sdk/wvui.h`](../src/sdk/wvui.h) lists them all.
- **`create`** makes the things on the screen, here one box. **`refresh`** runs whenever something changed: a knob, a
  scene, the preset. It reads the parameters again and shows them. **`input`** gets the turns and presses of the
  controls first, and returns 1 for those it used.
- **The dock** is the row of three cards at the bottom. After `dock_param`, the firmware shows the parameter there and
  turns it with the knob.
- **Colours are roles** (`WVUI_C_BLOCK`, `WVUI_C_PRIMARY`), so the screen follows the theme the player chose.
- **Parameters go by their place** in the block's list, 0 for the first. The curve repeats the sum of the block's `clip`:
  if you change one, change the other.
- The rules for variables are the block's: what changes lives in the state.

### Pack it with the effect

Add the file to `first_drive.wvfx.json`, with a comma after the line before it:

```json
"pedal_editor": "first_drive_editor.c"
```

Then run the same command as in step 8:

```powershell
python tools/wvfx.py pack ../my-effects/first_drive.c
```

```
out/fx/build/first_drive/module.elf: 3356 bytes, ER_IROM 1124, ER_SROM 251, 14 relocations; First Drive (0x5703ec42, menu 3, 4 parameters, state 28, buffer 0)
its own screen on the pedal ("Curve"): 1240 bytes, state 152; shown by a waveod of editor protocol 33 or later
pedal editor: opens as WebAssembly, for waveod Studio
preview: the same as the module, bit for bit, over 1.5 s of sound
out/fx/first_drive.wvfx: 5781 bytes, your-name.first-drive 1.0.0
  module   First Drive, DRV (0x5703ec42), 4 parameters, abi 1, 3508 bytes
  editor   wvui, "Curve", interface 1, 4212 bytes
  preview  interface 1, 2485 bytes
```

`pack` builds the screen twice from your file: for the pedal, into the module, and for the Studio. It then opens the
Studio's once, turns its knobs and touches it, and writes no package if it stops.

Install the package from the **Effects** tab, as in step 9, and select First Drive in the chain:

- **On the pedal,** open the block's edit screen and tap **Curve**. EXIT goes back to the knobs.
- **In the Studio,** the block's panel has a **Curve** button. The mouse is the finger.

If your screen stops the pedal, it starts again, says whose screen failed and leaves that screen off. Correct it and
install the package again: that turns it on.

### Work on it without the pedal

To see a change without writing to the pedal each time, build the screen alone into the Studio's folder for editors:

```powershell
python tools/wvui_wasm.py build ../my-effects/first_drive_editor.c --entry -o "$env:APPDATA/waveodStudio/editors/first-drive/editor.wasm"
```

Beside that `editor.wasm`, save this as `editor.json`:

```json
{ "waveod-editor": 1, "kind": "wvui", "abi": 1, "block": "0x5703EC42", "params": 4,
  "name": { "en": "Curve" } }
```

Start the Studio again after each build. This folder comes before the package's screen, so delete it when you are done.

[blocks.md](blocks.md#a-blocks-own-editor-srcsdkwvuih) describes the editors waveod has, which are good ones to read:
`src/ui/editors/graphic_eq_editor.c` is a short one. An editor can also show the block as it runs, such as a meter:
see `status` and `live` there.

## 11. Make a page for the Studio (optional)

![First Drive's page in waveod Studio: a large drawing of its curve, with Drive, Tone, Level and Shape beside it](images/tutorial_page.png)

The Studio already shows the screen of step 10, so you may not need this one. Make a page when a computer can do more for
your effect than a small screen with three cards. Here that is a larger drawing with all four knobs beside it.

The page is made with [Svelte](https://svelte.dev) and runs only in waveod Studio, later than 0.6.0. It travels in the
`.wvfx` too. When a package has both, the Studio opens the page, and a **Studio / Pedal** switch changes to the screen.
You can also make the page without step 10.

### Start from the template

```powershell
Copy-Item -Recurse studio/ui/editor-kit/template ../my-effects/first-drive-editor
npm install --prefix ../my-effects/first-drive-editor
```

In the new folder, replace `editor.json` with your block's id, its number of parameters, and the word for the button:

```json
{ "waveod-editor": 1, "kind": "web", "abi": 1, "block": "0x5703EC42", "params": 4,
  "name": { "en": "Curve" } }
```

The template already works: it shows every parameter as a slider or a row of choices.

### Write the page

Replace everything in `../my-effects/first-drive-editor/src/Editor.svelte` with this:

```svelte
<!--
  First Drive's page in the Studio (docs/tutorial_effect.md): what comes out for what goes in, with every knob beside
  it. A drag up or down on the drawing turns Drive.
-->
<script lang="ts">
  import { drag, useBlock } from './kit/block.svelte';

  const DRIVE = 0, SHAPE = 3;                           // places in the block's list of parameters
  const W = 560, H = 340, PAD = 14;                     // the drawing, in its own units
  const POINTS = 560;                                   // of the curve
  const DB_PER_PIXEL = 0.15;

  const block = useBlock();
  const shape = $derived(block.params[SHAPE]);
  const hard = $derived(shape.value >= 0.5);

  /** the block's own clipper, without the tone and the level */
  function clip(x: number): number {
    return hard ? Math.min(1, Math.max(-1, x)) : x / (1 + Math.abs(x));
  }
  const px = (x: number) => (((x + 1) / 2) * W).toFixed(1);
  const py = (y: number) => (PAD + ((1 - y) / 2) * (H - 2 * PAD)).toFixed(1);

  const curve = $derived.by(() => {
    const pre = 10 ** (block.value(DRIVE) / 20);
    const points: string[] = [];
    for (let i = 0; i <= POINTS; i++) {
      const x = (2 * i) / POINTS - 1;
      points.push(`${px(x)},${py(clip(pre * x))}`);
    }
    return points.join(' ');
  });

  let fromY = 0, fromDrive = 0;                         // where the drag began
  const turnDrive = drag((e) => {
    if (e.type === 'pointerdown') {
      fromY = e.clientY;
      fromDrive = block.value(DRIVE);
    }
    block.set(DRIVE, fromDrive + (fromY - e.clientY) * DB_PER_PIXEL);
  });
</script>

<div class="page">
  <div class="plot" use:turnDrive>
    <svg viewBox="0 0 {W} {H}" aria-hidden="true">
      <path class="axis" d="M0 {H / 2}H{W}M{W / 2} 0V{H}" />
      <path class="clean" d="M{px(-1)} {py(-1)}L{px(1)} {py(1)}" />
      <polyline class="curve" points={curve} />
    </svg>
  </div>

  <div class="knobs">
    {#each block.params.slice(0, SHAPE) as p, i (i)}
      <label class="card">
        <span class="name">{p.name}</span>
        <span class="value">{p.text}</span>
        <input type="range" min={p.min} max={p.max} step={p.step} value={p.value}
               onpointerdown={() => block.hold(true)} onpointerup={() => block.hold(false)}
               oninput={(e) => block.set(i, +e.currentTarget.value)} />
      </label>
    {/each}
    <div class="card" role="group" aria-label={shape.name}>
      <span class="name">{shape.name}</span>
      <span class="choices">
        {#each shape.options as option, n (n)}
          <button class={{ on: hard === (n === 1) }} aria-pressed={hard === (n === 1)}
                  onclick={() => block.set(SHAPE, n)}>{option}</button>
        {/each}
      </span>
    </div>
  </div>
</div>

<style>
  .page { display: grid; grid-template-columns: minmax(0, 1fr) 300px; gap: 12px; }
  .plot {
    display: grid; align-items: center; border-radius: 12px; background: var(--sunk); cursor: ns-resize;
    touch-action: none;
  }
  svg { display: block; width: 100%; }
  path, polyline { fill: none; vector-effect: non-scaling-stroke; }
  .axis { stroke: var(--edge); }
  .clean { stroke: var(--faint); stroke-dasharray: 4 6; }
  .curve { stroke: var(--block); stroke-width: 4; stroke-linejoin: round; }

  .knobs { display: grid; gap: 10px; }
  .card {
    display: grid; grid-template-columns: 1fr auto; align-items: center; gap: 8px; padding: 12px 16px;
    border-radius: 12px; background: var(--surface);
  }
  .name { color: var(--second); font-weight: 600; }
  .value { font-size: 20px; font-weight: 600; }
  input, .choices { grid-column: 1 / 3; }
  input { width: 100%; margin: 0; accent-color: var(--block); }
  .choices { display: flex; gap: 2px; padding: 2px; border-radius: 16px; background: var(--sunk); }
  .choices button { flex: 1; height: 28px; border-radius: 14px; color: var(--second); font-weight: 600; }
  .choices button.on { background: var(--block-dim); color: var(--block); }
</style>
```

- **`useBlock()`** gives you the block. `block.params` is the list of its parameters, in the order of your C file. Each
  has its `name`, `value`, `min`, `max`, `step`, `options`, and `text`, the value as the pedal writes it.
- **You read, and the page follows.** What you make with `$derived` is worked out again when a parameter changes, whether
  from this page, a knob on the pedal, a scene or another preset. There is nothing to refresh by hand.
- **`block.set(i, value)`** sets a parameter. The Studio brings the value into its range and step, so a drag may ask for
  more than there is.
- **`block.hold(true)`** tells the Studio that a control is being held, and `hold(false)` that it was let go. In between,
  the Studio does not read the block again and pull the slider from under the mouse. **`drag`** does this for you, and
  calls your function at the press and at every move.
- **Colours** are the Studio's own: `var(--surface)`, `var(--second)`, and `var(--block)` for the colour of your block's
  menu. They follow the light and dark themes.
- **The page is on its own.** It cannot use the network or keep anything: put what it needs in the page, and what it
  should remember in a parameter.
- As on the pedal's screen, `clip` repeats the block's sum: if you change one, change the other.

### Try it in the Studio

Install the effect first (step 7 or 9). Then build the page and copy it to the Studio's folder for editors:

```powershell
npm run build --prefix ../my-effects/first-drive-editor
mkdir "$env:APPDATA/waveodStudio/editors/first-drive-page" -Force
Copy-Item ../my-effects/first-drive-editor/dist/* "$env:APPDATA/waveodStudio/editors/first-drive-page"
```

A recent Svelte warns that `use:` is deprecated. The page works all the same.

Start the Studio again, select First Drive in the chain and press **Curve**. The page is marked **Local**, because it
comes from your folder. Repeat this after each change.

`npm run check --prefix ../my-effects/first-drive-editor` finds mistakes in the types, such as a misspelled name.

### Pack it with the rest

Add the folder to `first_drive.wvfx.json`, with a comma after the line before it:

```json
"editor": "first-drive-editor"
```

Then run `pack` as in step 8. It builds the page as well, and the list at the end has one more line:

```
out/fx/first_drive.wvfx: 26199 bytes, your-name.first-drive 1.0.0
  module   First Drive, DRV (0x5703ec42), 4 parameters, abi 1, 3508 bytes
  editor   web, "Curve", interface 1, 64892 bytes
  editor   wvui, "Curve", interface 1, 4212 bytes
  preview  interface 1, 2485 bytes
```

The `wvui` line is the screen of step 10. Delete your `first-drive-page` folder when you are done: it comes before the
package's page.

The Studio does not show editors that come in a package on macOS yet, neither this page nor the screen of step 10.

The [template's README](../studio/ui/editor-kit/template/README.md) has the rest: every function, the list of colours, and
how to show the block as it runs. `studio/ui/editors/pattern-tremolo` is a larger page to read.

## When something goes wrong

| Message | What it means |
|---|---|
| `ER_IRAM has 4 bytes: mutable statics` | A global or `static` variable that is not `const`. Move it into `struct state` |
| `'math.h' file not found` | There is no C library. Use the helpers of `sdk/wvfx.h` or `dsp/fmath.h` |
| `undefined symbol: tanhf` | The same: a function that is not there. Write it, or use another sum |
| `undefined symbol: renamed_block` | The descriptor must be called like the file: `renamed.c` needs `renamed_block` |
| `...clang.exe não encontrado: defina ATFE_ROOT` | The Arm toolchain was not found. Set `ATFE_ROOT` (step 1) |
| `clang não encontrado: ... defina WAVEOD_HOST_CC` | The compiler for the preview was not found. Set `WAVEOD_HOST_CC` (step 1) |
| `the editor in ... has no packages yet` | Run `npm install` in the page's folder, once (step 11) |
| `the pedal editor is for block ...` | The id in `WVUI_ENTRY` is not the block's (step 10) |
| `No module named 'unicorn'` | `pip install unicorn`, or pack with `--no-preview` |
| `first_drive.wvfx.json is not there` | Write that file (step 8). The message shows an example to copy |
| `the preview does not sound as the module` | The two compilers did a sum differently. One cause: a `float` too large for the `int` it is converted to |
| `the module gives a value that is not a number` | A division by zero or a filter that blew up, at the block the message names |

## Where to go next

- **More effects to read,** all in `src/blocks`: `stereo_util.c` is short, `pattern_tremolo.c` follows the tempo and has an
  editor, `gate_sc.c` listens to the guitar's clean signal.
- **[blocks.md](blocks.md)** is the reference: the whole interface, the memory, tempo sync, more than 15 parameters.
- **[wvfx_package.md](wvfx_package.md)** is the package's format in full.
