# Effect packages (.wvfx)

**Draft of version 1.** A `.wvfx` file carries one effect block and what comes with it: the module the pedal runs,
its editors for waveod Studio, and a preview, the same effect built for a web page so that it can be tried without a
pedal. Only the module is required. One command, [`tools/wvfx.py pack`](#making-one), builds all of it.

This page is for who writes effects and for who writes a program that reads them (waveod Studio, the community's
library, another site). [What is built](#what-is-built) says how much of it exists, and
[Decided, and still open](#decided-and-still-open) what may still change.

| Part | Runs on | Required |
|---|---|---|
| module (`module.elf`), with the block's own screen in it when it has one | the pedal | yes |
| that screen as WebAssembly (`editors/pedal.wasm`) | the computer, in waveod Studio | no |
| editor made for the Studio (`editors/studio.js`) | the computer, in waveod Studio; it is never stored in the pedal | no |
| preview (`preview/effect.wasm`) | a web page | no |

## The file

A zip, with these paths by convention (the manifest names each one):

```
pattern-tremolo.wvfx
├─ manifest.json
├─ module.elf
├─ editors/studio.js
├─ editors/pedal.wasm
└─ preview/effect.wasm
```

- **Members** are stored or deflated. No encryption, no zip64, no links.
- **A path** is parts of `A-Z a-z 0-9 . _ -` joined by `/`, each part starting with a letter or a digit, 100
  characters at most. No two paths may differ only in case.
- **A reader** opens `manifest.json` and then only the members it names. It never unpacks the whole file to disk.
- **A member** is refused when it is larger than its limit or when the zip's CRC-32 does not match. The size is
  checked while it is read, not only in the zip's directory.

| Member | At most |
|---|---|
| `manifest.json` | 64 KB |
| the module | 512 KB |
| an editor | 2 MB |
| the preview | 1 MB |
| the whole file | 8 MB, 64 members |

## The manifest

UTF-8 JSON:

```json
{
  "format": "waveod-effect",
  "version": 1,
  "uid": "waveod.pattern-tremolo",
  "release": "1.2.0",
  "author": "waveod",
  "license": "MIT",
  "description": {
    "en": "A tremolo with a pattern of up to eight steps.",
    "pt-BR": "Um tremolo com um padrão de até oito passos."
  },
  "module": "module.elf",
  "editors": [
    { "kind": "web", "abi": 1, "entry": "editors/studio.js",
      "name": { "en": "Steps", "pt-BR": "Passos" } },
    { "kind": "wvui", "abi": 1, "entry": "editors/pedal.wasm",
      "name": { "en": "Steps" } }
  ],
  "preview": { "abi": 1, "entry": "preview/effect.wasm" }
}
```

| Field | | |
|---|---|---|
| `format` | required | `waveod-effect` |
| `version` | required | this format's version, 1. A reader refuses a later one |
| `uid` | required | which effect this is, for ever: [below](#uid-and-release) |
| `release` | required | which release of it: three numbers, `1.2.0` |
| `module` | required | the module's path |
| `author` | | the author's name as it is shown, up to 80 characters |
| `license` | | an SPDX identifier, or a short text |
| `description` | | a text, or one per language with `en` among them, up to 600 characters each |
| `homepage`, `source` | | `https://` addresses |
| `editors` | | the editors, at most one of each `kind` |
| `preview` | | the preview |
| `requires` | | names of features a reader must know to use the package. Version 1 has none |

- **What the module says is not repeated.** The id, name, menu, category, parameters and module ABI come from the
  module's descriptor. A manifest has no place for them, so the two cannot disagree.
- **Unknown fields are ignored,** so a later writer may add some without a new `version`.
- **An unknown name in `requires`** makes a reader refuse the package and say which one it was.
- **Texts are plain text.** A page shows them as text, never as HTML.

## Four versions

Each part changes on its own:

| Version | Where | Who checks it |
|---|---|---|
| the package, 1 | `version` | any reader |
| the module's interface, 1 or 2 | the module (`WVFX_ABI`) | the firmware, and the Studio before it installs |
| each editor's interface, 1 | `editors[].abi`, counted apart for each `kind` | the Studio |
| the preview's interface, 1 | `preview.abi` | the page that plays it |

A package may hold a module of either ABI. An editor for the Studio, or a preview, does not make a module ABI 2:
[blocks.md](blocks.md#which-version-a-module-is) has that rule. When only the editor or the preview is too new for a
reader, the rest of the package is still good: the block shows its knobs, or has no preview.

## `uid` and `release`

A block's id (`0x57MMnnnn`) has 16 bits of its own, and `tools/wvfx.py new` draws them from 32,768 values. With 100
effects in one menu, the chance that two of them share an id is about 14 %. So the id says which block a preset uses,
and the `uid` says whose block it is.

- **`uid`** is `author.effect`: two parts of `a-z 0-9 -`, each starting with a letter or a digit, joined by one dot,
  64 characters at most. The Studio uses it as a folder's name, so the first part cannot be one that Windows keeps for
  itself (`con`, `prn`, `aux`, `nul`, `com0`-`com9`, `lpt0`-`lpt9`).
- **`release`** is three numbers of up to four digits, compared as numbers: `1.10.0` is later than `1.9.0`.
- **From one release to the next** the `uid`, the id and the menu stay. So do the parameters a preset stored: their
  order, their knob words and what their values mean. New parameters go at the end. A block that breaks this is
  another effect, with another `uid` and another id.
- **Nobody vouches for a `uid` in a file.** A library that has accounts should accept only the author's own first
  part. A file from elsewhere can claim any.

### In the module

The pedal keeps the module and not the package, so the module carries both as well, in an ELF section:

| | |
|---|---|
| name | `.wvfx.release` |
| type, flags | `SHT_PROGBITS`, 0: not loaded, so it takes no memory while the block runs |
| contents | the `uid`, a zero byte, the `release`, a zero byte (ASCII) |

The packing tool writes it. In a package, both must equal the manifest's. A module without the section still works;
its origin is just unknown.

### Installing over another block

| In the pedal, with the same id | What the Studio does |
|---|---|
| nothing | installs |
| the same `uid`, an earlier release | updates |
| the same `uid` and release | says it is installed; if the bytes differ, asks |
| the same `uid`, a later release | asks: this goes back |
| another `uid` | says whose block it would replace, and that presets using it would play this one. Asks |
| a module with no `uid` | says that its origin is unknown. Asks |

A loose `.elf` is compared the same way. One with no `uid` over a module that has one asks too; when neither has one, it
replaces the module, as before. Modules that differ only in the section above count as the same: nothing is asked. The
package's then adds the section to the module in the pedal, and an `.elf` without it does not take it away.

To ask, the Studio leaves the file out of what it installs until **Install anyway** is ticked on it. When the pedal
already has all the modules chosen, its flash is not written, and the packages' editors are still kept on the computer.

The Studio never changes a block's id to avoid a clash, because presets find the block by it.

## The module

What `tools/wvfx.py build` makes ([blocks.md](blocks.md#making-a-module)), with the section above. A reader checks:

- its descriptor reads, its id is `0x57MMnnnn` and `MM` is its menu;
- its ABI is one the pedal's firmware runs: editor protocol 5 for ABI 1, 31 for ABI 2. With an older firmware the
  Studio does not install it and asks for the firmware's update.

The module out of a package is an ordinary `.elf`, which any Studio that takes its ABI can install. A library that
receives a `.wvfx` can keep serving that `.elf` to the Studios that do not know packages.

The block's own screen on the pedal is inside the module and not beside it, because the pedal is what runs it
([blocks.md](blocks.md#a-module-with-its-own-editor)). It needs a firmware of editor protocol 33; an older one plays
the block and shows its knobs. The Studio installs it there all the same and says that the firmware is too old for the
screen: before installing, in the import of a preset pack and on the effect's page.

## The editors

An entry of `editors` has the fields of an `editor.json`
([blocks.md](blocks.md#editors-for-the-studio)), except the block and its number of parameters, which come from the
module:

| Field | |
|---|---|
| `kind` | `web`: one ES module made with the editor kit. `wvui`: the block's own screen on the pedal, as WebAssembly |
| `abi` | the version of the editor's interface |
| `entry` | its path in the package |
| `name` | the word on its button: a text, or one per language with `en` among them |

- **Installed**, it goes to the Studio's data folder, as `editors/<uid>/` for `web` and `editors/<uid>.pedal/` for
  `wvui`, with an `editor.json` made from the entry
  plus `block`, `params`, `uid` and `release`. The Studio of today finds an editor there already.
  The `editor.json` also has the `crc` of the editor's file, and in `package` the fields of the manifest that say whose it is
  (author, licence, description), so that a preset pack can give the editor on with them. The Studio writes over that folder, or removes it, only while the
  file is still the one a package brought, and only for the same block. An editor somebody wrote or changed there stays, and the Studio says so.
- **It goes with its module:** removing the module, installing over it one of another `uid` or of none, or a release
  that has no editor of that kind removes it from this computer.
- **A package with both** opens the `web` one, and the sheet's **Studio / Pedal** switch shows the other.
- **It is offered** for a block with that id and number of parameters, unless the module in the pedal names another
  `uid`. The Studio knows the module's `uid` once it has read the pedal's library (the Effects tab does); before
  that, it offers the editor. An editor put in the data folder by hand comes first, then a package's, then the one the
  Studio carries for that block.
- **On another computer** the block has its knobs. The Studio can say that an editor exists, by the `uid` in the
  module, and offer to get it.
- **`web`** runs in a sandboxed frame, **`wvui`** in a worker that the page ends when it stops answering
  ([blocks.md](blocks.md#editors-for-the-studio)). Both were measured on Windows and Linux and not on macOS, so until
  they are, a Studio on macOS does not run an editor that came in a package.

### The pedal's screen as WebAssembly

It is the same C source as the screen in the module. `pack` builds both, so the author writes nothing for it. A reader
checks the file before it runs any of it:

- it imports functions of `wvui` only, by the names of `src/sdk/wvui.h`'s table, and nothing else;
- it exports what the Studio calls (the end of `src/sdk/wvui_wasm.c`) and a memory of its own, which declares a maximum
  of 4 MB or less.

Once started, it must say the package's block id, or the Studio does not show it.

`abi` is 1. It goes up when `wvui.h`'s table gets a function, because a Studio from before then does not have it.

`check` says so when only one of the two has the screen: the module, or the package for the Studio. It cannot tell
whether they are the same screen. The two are different builds, and nothing compares their drawings.

## The preview

The same source as the module, built for a web page: one WebAssembly file that plays exactly what the module plays.
The page brings everything else (the sound, the controls, the output).

**No preview is possible** for a block that needs an item's data (`wvfx_env.data`: Cab, User IR, Clone). One that uses
the FX loop can have one, but its return is silent.

### The file

- WebAssembly for `wasm32`, **with no imports**. It reaches nothing but its own memory.
- No threads, no shared memory, no relaxed SIMD (its results depend on the machine).
- It exports its memory as `memory`, which declares a maximum of 64 MB or less.

### Interface, version 1

One instance of the file is one instance of the effect. For another, or to start again, make a new instance.

| Export | |
|---|---|
| `fx_abi() → i32` | 1; the same as `preview.abi` |
| `fx_desc() → pointer` | the block's descriptor, below |
| `fx_knobs() → pointer` | 32 floats, the knob words. The page writes them |
| `fx_io() → pointer` | 128 floats: 64 frames, left and right interleaved, full scale 1.0. Input and output |
| `fx_start(rate: f32) → i32` | sets the effect up with the knobs as they are. 0 = ready; any other value: it does not play |
| `fx_block(beat_ms: i32, enabled: i32)` | plays 64 frames in place |
| `fx_status_at() → pointer` | 4096 bytes, where `fx_status` writes |
| `fx_status(size: i32) → i32` | the block's status for its editor (`WVFX_STATUS`): how many bytes it wrote, 0 when it has none |

In order:

1. Make the instance and read the descriptor.
2. Write every parameter's default at its knob word, and 0 in the other words.
3. Call `fx_start(44100)`, once. The rate is always 44100, as in the pedal.
4. Take the views of the memory **after** `fx_start`: it may grow the memory, and that detaches the earlier ones.
5. For each 64 frames: write the input to `fx_io`, call `fx_block`, read the output from the same place. A guitar goes
   to both channels.

Knob words may change between blocks. `beat_ms` is `60000 / BPM` without the fraction. `enabled` 0 is the block
bypassed: keep calling it, because it may let a tail ring.

Inside, the block gets what the pedal would give it alone in a chain: the side chain (`aux`) is the input, the FX
return is silence, the FX send goes nowhere, there is no item data, and `poll` runs after each block.

### The descriptor

Little-endian, at the offsets the C structs have (`struct wvfx_desc` and `struct wvfx_param`, `src/sdk/wvfx.h`).
Pointers are 32-bit addresses in `memory`, 0 when there is none; texts end in a zero byte.

| Offset | Descriptor | | Offset | Parameter (32 bytes each) |
|---|---|---|---|---|
| 0 | u32 magic, `0x58465657` | | 0 | name, pointer |
| 4 | u32 ABI | | 4 | f32 minimum |
| 8 | u32 id | | 8 | f32 maximum |
| 12 | u8 menu | | 12 | f32 step |
| 13 | u8 number of parameters | | 16 | f32 default |
| 14 | u8 flags | | 20 | u8 knob word |
| 16 | name, pointer | | 21 | u8 display format |
| 20 | category, pointer | | 22 | u8 tempo sync |
| 24 | parameters, pointer | | 24 | options, pointer: `Off\0On\0\0` |
| | | | 28 | unit, pointer: a template such as `%.1f dB` |

**Tempo sync,** which the page applies as the pedal does. In what follows, *N* is a parameter's place in the list:

- `0x1N`: a value that parameter N switches to the tempo. While that switch is 1 or more, this parameter's range is
  0 to 10 in steps of 1, and it means a note: 1/1, 1/2, 1/2D, 1/2T, 1/4, 1/4D, 1/4T, 1/8, 1/8D, 1/8T, 1/16.
- `0x2N`: the switch itself. Turned on, it sets parameter N to 4 (1/4); turned off, to its default.

**A value's text** is the option it names, else the unit's template, else the display format. The formats are the
firmware's (`src/model/param_format.c`), which also builds to WebAssembly: a page needs one copy of it, not one per
effect.

### The same as the module

A preview is only worth having if it is the effect. The rule is strict: **for the same input, knobs, tempo and bypass,
its output equals the module's bit for bit.** The packing tool checks that before it writes the package:

1. The descriptors of the two say the same: id, ABI, menu, flags, name, category and every parameter.
2. Both play the same 65,536 frames, the module in the emulator (`tools/wvfx_emu.py`): defaults; from block 150 every
   parameter at 70 % of its range (a time tied to the tempo at 1/4); from block 350 the defaults again; bypassed from block 450 to 499.
3. The outputs are compared as bytes. One different bit and there is no package.

The input is a signal the tool generates, with notes, a rest and a loud passage, so that anyone can repeat the check
without a recording.

This shows that the two agree on that input, on the author's computer. It does not show a site that an uploaded
preview is honest: for that, the site runs the check itself.

To get there the source is built without contraction of multiply and add (`-ffp-contract=off`) and with the firmware's
own math functions. WebAssembly has no fused multiply-add, so `fmaf` is computed in double precision with its
rounding corrected.

The page's side of the interface is `src/sdk/wvfx_preview.c`; `tools/wvfx_preview.mjs` is a small program that uses it.

## Making one

[The tutorial](tutorial_effect.md) goes through it step by step, from the effect's source on.

```
python tools/wvfx.py pack my_block.c             -> out/fx/my_block.wvfx
python tools/wvfx.py check my_block.wvfx         read whole, and its preview played against its module again
```

`pack` builds everything and writes the package only when all of it is good:

1. the module, with the block's screen in it when it has one;
2. the editor for the Studio, when it is given as a project (`npm run build`);
3. the screen again, as WebAssembly, which it opens, turns and touches once;
4. the preview, which it compares with the module.

What the block does not say itself is in a file beside the source, `my_block.wvfx.json`:

```json
{
  "uid": "your-name.my-block",
  "release": "1.0.0",
  "author": "Your Name",
  "license": "MIT",
  "description": { "en": "What it does, in a sentence or two." },
  "pedal_editor": "my_block_editor.c",
  "editor": "editor"
}
```

- **The fields** are the manifest's (`uid`, `release`, `author`, `license`, `description`, `homepage`, `source`) and
  two paths, from where this file is, both optional:
  - `pedal_editor`: the C source of the block's screen on the pedal
    ([blocks.md](blocks.md#a-module-with-its-own-editor)).
  - `editor`: the folder of the editor for the Studio. A project of the editor kit (it has a `package.json`) is built
    here, and its `dist` is taken; run `npm install` in it once before. Any other folder must have the built
    `editor.json` and its file. The editor's block and number of parameters must be this one's.
- **Options:** `--release 1.0.1`, `--pedal-editor FILE` and `--editor DIR` in the place of the file's, `--info FILE` for
  another file, `--no-preview` for a package without one, and `build`'s `--desc` and `-D`.
- **It needs** what `build` does (the Arm toolchain); zig (`WAVEOD_HOST_CC`) and Node for the block's screen and for the
  preview; Python's `unicorn` for the preview; Node and npm for an editor's project.
- **The same contents give the same bytes,** so two packages can be compared by their checksum.

## Playing a preview on a page

The effect's code may be anyone's. Without imports it cannot reach the page or the network, but it can still loop for
ever, ask for memory, or be very loud. A page that plays previews:

- **checks the file before it runs:** no imports, the exports above, the memory's maximum;
- **plays at 44.1 kHz** in an `AudioWorklet` of a context made with that rate. One turn of 128 frames is two blocks;
- **uses one `AudioContext` for every effect.** An instance reserves a large range of addresses. In the trial, a
  context per effect ran out of them at about the 130th; one context played all 207;
- **looks at the output:** a value that is not a finite number takes the effect out. A limiter comes last;
- **expects an effect that never returns.** It holds the audio thread, and in the trial `stop()`, `disconnect()` and
  `close()` then waited for it and froze the page. So the page watches for the worklet's messages, and when they stop
  it touches nothing of the audio graph and says that the page must be opened again;
- **is better off with the player in a frame of another origin,** so that a frozen player does not take the site with
  it (not tried);
- **levels the effects.** At their defaults they differ by more than 30 dB. The page can measure each one: 1.5 s of
  sound is computed in far less than that;
- **puts a cabinet after an amp or a drive,** with a switch for it. Alone they sound harsh.

A library that takes uploads should run each preview before it publishes it, with a time limit, in a process it can end.

## Trust

- **The module is native code,** with the whole pedal in its hands. A package does not make it safer. The Studio
  installs one only when the user asks, as it does with an `.elf`.
- **An editor** has what its frame or worker gives it: one block's parameters and status.
- **The preview** has its own memory and nothing else.
- **Nothing is signed** in version 1. The zip's CRC finds a damaged file, not a changed one.

## Preset packs

A `.wvpack` ([preset_pack.md](preset_pack.md)) carries the modules a preset uses, as `modules/XXXXXXXX.elf`. To carry
their editors too, the entry of a module that has one gets one more field, `package`, with the path of a `.wvfx` in the pack
(`modules/XXXXXXXX.wvfx`), written without its preview. The `.elf` stays, so today's readers, which ignore the
field, still read the pack.

## What is built

| | |
|---|---|
| modules, and the Studio installing an `.elf` | in use |
| `web` editors and the data folder's `editors/` | in use |
| the block's screen in the module, and as WebAssembly in the package | built; the module's was tried on the pedal, the Studio's on the emulated one |
| `tools/wvfx.py pack` and `check`, the `.wvfx.release` section, the preview | built |
| reading and writing the file (`studio/waveod_studio/wvfxpkg.py`) | built |
| a page that plays previews | a trial outside the tree, with 207 of the tree's effects |
| the Studio's Effects tab opening a `.wvfx`: `uid` and release shown, clashes asked about, the editor kept | built; checked on the emulated pedal |
| the Studio telling that an editor exists for a module it finds without one | not built |
| `package` in a `.wvpack` | built ([preset_pack.md](preset_pack.md#the-modules-editors)) |
| the community's library taking and serving `.wvfx` | not built; to be agreed with who runs it |

What was measured:

- **All the tree's effects** (`tools/check_pack.py`): 208 packed, each preview the module's output bit for bit over the
  generated signal. The other two, Clone's engines, need a capture and have no preview. A package has 13 KB on
  average and 67 KB at most.

And in the trial page:

- **Equality:** the 207 gave the module's output bit for bit, with the changes of the check above, in Node and in an
  `AudioWorklet` (Edge on Windows). Its input was a recorded guitar, not the generated signal.
- **Size:** a preview has 21 KB on average, 60 KB at most, before compression. This page's example, made by hand, has
  5 KB with the module alone, 34 KB with the editor and 38 KB with the preview too.
- **Not tried:** Chrome, Firefox, Safari, a phone, a live guitar.

## Decided, and still open

Decided:

1. The Studio's editors stay on the computer, not in the pedal. The pedal's own screen is in the module.
2. The package is for any module, not only for those of ABI 2.
3. A `uid` is `author.effect`, and the module carries it and its release, in `.wvfx.release`.
4. A clash of ids is told and asked about, never solved by changing the id.
5. The preview is bit for bit the module's, and a package whose preview is not is not written.
6. A library checks an uploaded preview again.
7. A loose `.elf` stays welcome everywhere it is today.

Open, to be agreed with who runs the community's library: that an author's account name is the first part of the
`uid`, how the library serves the package beside the `.elf`, and how it runs the check of point 6.
