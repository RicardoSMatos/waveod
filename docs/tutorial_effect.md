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
10. [Add an editor (optional)](#10-add-an-editor-optional)

[When something goes wrong](#when-something-goes-wrong) lists the errors you are most likely to see.

The commands are written for PowerShell on Windows, and that is where they were run. They were not tried on macOS or
Linux.

## 1. Set up

| You need | For | Where |
|---|---|---|
| this repository | the SDK and the tools | `git clone https://github.com/zxmarcos/waveod` |
| Python 3.10 or later | the tools | [python.org](https://www.python.org) |
| Arm Toolchain for Embedded 23.1.0 | building for the pedal | [its releases](https://github.com/arm/arm-toolchain/releases), the file `ATfE-23.1.0-...` for your system |
| Zig | building the preview for web pages | [ziglang.org](https://ziglang.org/download/) (tried with 0.14.0-dev.1722) |
| Node | playing that preview when it is checked | [nodejs.org](https://nodejs.org) (tried with 24) |
| `unicorn` | an ARM emulator, to run your effect on the computer | `pip install unicorn` |
| ffmpeg | converting sound files, in step 6 only | [ffmpeg.org](https://ffmpeg.org/download.html) |

The first three are enough to build an effect. Zig and Node are only for the package's preview; `unicorn` is for that
and for listening on the computer.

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
the next version. Choose **Install anyway**. An `.elf` put over the package also takes the package's editor (step 10)
away.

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

## 10. Add an editor (optional)

On the pedal and in the Studio your effect already has its knobs. You can also give it a page of its own in the Studio,
made with Svelte or plain JavaScript.

1. Copy the folder `studio/ui/editor-kit/template` to `../my-effects/first-drive-editor`.
2. In its `editor.json`, set your block's id and its number of parameters:

   ```json
   { "waveod-editor": 1, "kind": "web", "abi": 1, "block": "0x5703EC42", "params": 4,
     "name": { "en": "Editor" } }
   ```

3. In that folder, run `npm install` and then `npm run build`. The editor is now in its `dist` folder. As it comes, the
   template shows every parameter as a slider or a list.
4. Add the folder to `first_drive.wvfx.json`, with a comma after the line before it:

   ```json
   "editor": "first-drive-editor/dist"
   ```

5. Run `pack` again. It now lists one more line:

   ```
     editor   web, "Editor", interface 1, 68771 bytes
   ```

waveod Studio does not show editors that come in a package on macOS yet.

The [template's README](../studio/ui/editor-kit/template/README.md) explains how to write the page and how to try it in
the Studio before packing.

## When something goes wrong

| Message | What it means |
|---|---|
| `ER_IRAM has 4 bytes: mutable statics` | A global or `static` variable that is not `const`. Move it into `struct state` |
| `'math.h' file not found` | There is no C library. Use the helpers of `sdk/wvfx.h` or `dsp/fmath.h` |
| `undefined symbol: tanhf` | The same: a function that is not there. Write it, or use another sum |
| `undefined symbol: renamed_block` | The descriptor must be called like the file: `renamed.c` needs `renamed_block` |
| `...clang.exe não encontrado: defina ATFE_ROOT` | The Arm toolchain was not found. Set `ATFE_ROOT` (step 1) |
| `clang não encontrado: ... defina WAVEOD_HOST_CC` | The compiler for the preview was not found. Set `WAVEOD_HOST_CC` (step 1) |
| `No module named 'unicorn'` | `pip install unicorn`, or pack with `--no-preview` |
| `first_drive.wvfx.json is not there` | Write that file (step 8). The message shows an example to copy |
| `the preview does not sound as the module` | The two compilers did a sum differently. One cause: a `float` too large for the `int` it is converted to |
| `the module gives a value that is not a number` | A division by zero or a filter that blew up, at the block the message names |

## Where to go next

- **More effects to read,** all in `src/blocks`: `stereo_util.c` is short, `pattern_tremolo.c` follows the tempo and has an
  editor, `gate_sc.c` listens to the guitar's clean signal.
- **[blocks.md](blocks.md)** is the reference: the whole interface, the memory, tempo sync, more than 15 parameters.
- **[wvfx_package.md](wvfx_package.md)** is the package's format in full.
