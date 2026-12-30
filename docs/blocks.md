# Effect blocks of waveod's own

The original firmware runs only the effects of its library (firmware section 1): ELF modules with a fixed
call, whose names, knobs and display formats live in the library entry. waveod keeps that library as it is and
adds effects of its own, written against one interface (`src/sdk/wvfx.h`) and shipped in two ways:

| | built-in | module |
|---|---|---|
| where the code is | the firmware image (compiled in) | an ELF in waveod's library in the flash |
| loaded | nothing to load: its state is allocated in the pools | into the pools like the original's modules, per slot |
| installed | with a firmware update | from waveod Studio (Effects tab), no firmware update |
| suits | what needs the firmware (the Cab / IR engine with its IR data and main-loop work), small utilities | DSP of any size (drives, delays, reverbs...); its code runs from the module pool in ITCM |

A block's source is the same either way: a descriptor (`struct wvfx_desc`) with its name, menu, parameters,
memory and three functions. The simulator and the host tests compile the built-ins for the PC, so (unlike the
original's modules) they run there too; a module from the library stays silent in the simulator, like the
original's.

## The interface (`src/sdk/wvfx.h`)

```c
struct wvfx_desc {
    uint32_t magic, abi;                  /* WVFX_MAGIC, WVFX_ABI */
    uint32_t id;                          /* WVFX_ID(menu, n) = 0x57MMnnnn */
    uint8_t menu, nparams, flags;
    const char *name, *category;          /* category = the type column of the models screen */
    const struct wvfx_param *params;
    uint32_t state_size, buffer_size;     /* per instance: OCRAM state pool / SDRAM buffer pool */
    int  (*init)(void *state, void *buffer, const struct wvfx_env *env, const float *knobs);
    void (*process)(void *state, const struct wvfx_io *io);     /* audio interrupt */
    int  (*poll)(void *state, const float *knobs);              /* main loop, may be 0 */
    int  (*status)(const void *state, void *out, int size);     /* main loop, WVFX_STATUS only, may be 0 */
};
```

- **Parameters** (`struct wvfx_param`):
  - name, min, max, step, default, and the knob word it lives in (0..31, as in a preset slot; more than 15 below);
  - a display format: 0 = the number; 0x01..0xC3 = the original's codes, e.g. 0x75 for "Center / R30 / L30";
    0xF0 / 0xF1 = signed / degrees; 0xF2 / 0xF3 = "Off" at the maximum / minimum, Hz otherwise (a high / low cut);
  - the original's tempo-sync flag (`f2`; it has four bits for the parameter it points at, so that one is among the
    first 16);
  - and what the original's records cannot say: `options` (named values, `"Off\0On\0"`) and `unit` (a template,
    `"%.1f dB"`).
- **Memory**: for every instance the host allocates `state_size` bytes in the state pool (fast OCRAM) and
  `buffer_size` in the buffer pool (SDRAM). It passes both to each call, through the same pools as the
  original's modules and on the same side, so the spillover works for blocks too.
  - A block keeps nothing in mutable statics: the same code may run in two slots, and in the spillover's tail
    while the next preset loads.
  - Constant tables are fine.
  - `tools/wvfx.py build` refuses a module with writable sections.
- **Calls**:
  - `init` gets the knobs and `env`: sample rate, largest block, the slot, the item's data (the IR of a Cab / User IR item).
  - `process` gets `io`: the interleaved stereo buffer, in place; `aux`, the chain's input (guitar + FX return,
    for side chains); `send` / `ret` of the FX loop; the knobs; `enabled` (bypass is the block's job, as with
    the original's modules); the frames; ms per beat.
  - `poll` runs in the main loop (`chain_poll`), for work too slow for the interrupt.
  - `status` (a block with the flag `WVFX_STATUS`) runs in the main loop when the block's editor asks
    (`chain_status`, `engine/chain_status.h`): what the block shows of itself as it runs, up to `size` bytes, in a
    form the block and its editor share in a header. It copies what `process` keeps anyway, so the block pays
    nothing for it while it plays. It does not make a module ABI 2 (below): a module built before has no flag and
    its descriptor is not read past `poll`; a firmware of before reads neither the flag nor the field, and plays the
    block all the same.
- **Ids**: `0x57MMnnnn` never collides with the original's or the research builds' ids. A preset keeps the id;
  the original firmware falls back to the menu's first effect for it, as for any unknown id.
- **Engine blocks** (`WVFX_ENGINE`): a built-in that runs the items of a menu of the original's (Cab, User IR)
  instead of that menu's library entry, its parameters after the entry's (`WVFX_INHERIT`), so a preset keeps
  every knob. Two so far:
  - the Cab / IR engine and its virtual mic (docs/cab.md, `engine/cabir_block.c`): moved onto the interface
    without a sample changing (below);
  - NAM in the Clone slots (docs/nam.md, `engine/nam_block.c`): picked per item, for the Clone items whose data
    is a NAM capture; the others stay on the original's Clone module.
- **Replacement blocks** (`WVFX_REPLACE`, built-ins only): a built-in that runs a menu's library entry in place of
  the original's module, its own parameters after the entry's (`WVFX_INHERIT`). The slot keeps the entry's id,
  name and knobs, so a preset plays on either firmware; the block is not listed again (`blocks_replacement`).
  FX Loop, SND and RTN so far (below).

## More than 15 parameters

A slot of the original's has 15 knob words. waveod's have 32 (`PRESET_KNOBS`), and a block may use them all:

- **Two versions of the interface** (`WVFX_ABI`), the structures the same: 1 = up to 15 parameters, on words 0..14,
  which every waveod runs; 2 = up to 32, on words 0..31, which needs a firmware of editor protocol 31. `tools/wvfx.py
  build` picks it: 1 when that is enough, else it builds the block as 2 and says so. A block has nothing to
  declare (`WVFX_KNOBS` is the number of words it may read); only a built-in, which that tool does not build, defines
  `WVFX_ABI` 2 before the include when it needs it.
- **In a preset** (`fw/wv_preset.c`) each block is stored with the number of words it has: 15 as ever, more only for
  an effect with a parameter past them, so the presets without one are the same bytes as before.
- **A preset stored with fewer words than the effect has parameters** (by an older firmware, or before the effect got
  them) starts the others at their defaults, not at 0. So a block may grow past 15 parameters in a new version.
- **On an older firmware** the module is refused when it loads (the block passes the signal) and a preset that uses it
  opens with the first 15 words of each block; scene parameters and links to the others are dropped. Saved there, it
  loses them. waveod Studio does not install such a module there: it says that the firmware needs an update.
- **The original's own editor protocol and record** keep the 15 words they have: the others are not in them.

The most a preset takes, twelve blocks of 32 words and everything else full, is 3888 bytes (`WVP_MAX`), within one
record of the store (4048). `tests/wide_block.c` is a block of 32 parameters for `tools/check_params32.py FW.bin`, which
installs and plays it in the emulator.

## Which version a module is

The parameters alone decide it:

| The module | ABI | On the pedal |
|---|---|---|
| up to 15 parameters | 1 | the edit screen |
| more than 15 parameters | 2 | the edit screen, with more pages |

- **Not a reason for 2:** a status (`WVFX_STATUS`), an editor in the firmware (`ui/editors/`, below), or an editor in the
  module itself (below). An older firmware plays such a module, without its editor, and waveod Studio says so when it
  installs one there.

## A module with its own editor

A module can carry its block's editor (`struct wvui_entry`, "An editor from outside the tree", below), for a firmware of editor
protocol 33 or later. It is in a section of the ELF that is not loaded, `.wvui` (`sdk/wvui_image.h`), which every
other firmware and the module loader pass over: the block sounds the same, bit for bit, with and without it.

- **Building it:** `tools/wvfx.py build BLOCK.c --pedal-editor EDITOR.c`, or `"pedal_editor": "EDITOR.c"` in the
  `BLOCK.wvfx.json` that `pack` reads. The source is the one a build of the firmware takes (`-DWAVEOD_EDITORS`), with no
  variable outside its state, and is for this block's id. Up to 32 KB with its constants, and 64 KB of state.
- **Running it:** when its screen opens, `ui/editor_image.c` checks the editor (bounds, CRC) and copies it from the flash
  to 32 KB of the SDRAM kept for that (`EDITOR_CODE`, `engine/pools.h`), one at a time.
- **In waveod Studio:** `pack` also builds it as WebAssembly, and the Studio that installs the package shows the same
  screen ("Editors for the Studio", below). The module by itself, an `.elf`, does not bring that to the Studio.
- **While the library is written** there are no modules, so the screen goes back to the edit screen's rows; it opens
  again after that. (A library of one sector is written before the next refresh: the screen stays.)
- **Two for the same block:** the module's is shown, not the firmware's.
- **One that crashes:** the pedal starts again and says whose screen failed. The preset is not to blame and loads as
  ever; that editor is off, also after the next start, until the library is written again. The block plays and its
  knobs are on the edit screen. (`safety_editor`, `settings_editor_off`; the crash record keeps it in its copies in RAM.)
- **What is checked:** `tests/test_editor_image.c` (damaged and hostile ones) and `tools/check_module_editor.py`
  (the whole of it in the emulator).

## Where the effects come from (`fw/catalog.c`)

The models screen, the editor's describe, waveod Studio and the presets see one list per menu, in this order:
1. the original's entries, at the indices they always had;
2. waveod's built-ins (`engine/blocks.c`);
3. the modules in waveod's library.

A slot stores (menu, id) as before; resolving by id finds an effect wherever it is.

The update file brings waveod's own effects with it (`tools/portfw.py`): every block of `src/blocks/*.c` that is
not a built-in nor a port of an original's effect (the circuit drives, the light modulations, the Delay, the
Reverb, Plate and Spring, the Synth) is built as a module and added at the end of its menu in the effect library (section 1),
so they are in list 1 above on any pedal updated with it, without the Effects tab. Their entries name options and
units like waveod's library does: `fw/library.c` reads them for any entry with a waveod id (0x57MMnnnn; the
original's ids never start so). A module installed in waveod's library with an id the firmware already has (the
Effects tab put it there before) is not listed twice: the firmware's copy plays (`fw/catalog.c`).
`tools/check_ownfw.py FW.bin` checks it in the emulator.

Retired ids: 0x57010003, 0x57010004, 0x57010006 and 0x57010007 (FX 3, 4, 6 and 7) were the blocks on the filter
bank, removed. They are never given to another effect: a preset saved with one would then load a different
effect with that one's knobs. Such a preset shows the slot as missing (below).

A preset whose waveod effect is not installed (a module removed, a preset from another pedal) does not fall
back to the menu's first effect like the original's:
- the slot keeps its id and knobs (`RESOLVE_MISSING`, index `CATALOG_MISSING`);
- it shows as MISSING and passes the signal;
- installing the module brings it back, even in the preset being edited.

## waveod's library in the flash (`fw/wv_library.h`)

- **Place:** `FLASH_WV_LIBRARY` = 0x2A0000, up to waveod's preset store at 0x3A3000 (1036 KB).
  - It is inside the application partition, past the end of waveod's image (0x1D1000 today).
  - `tools/mkfw.py` refuses an image that reaches it, so firmware updates keep the library.
  - The original firmware's image (up to 0x3A0004) does overwrite it: going back to the original loses the
    library, but nothing else.
- **Format:** the container of the original's library (`fw/library.h`: menus, entries, parameter records,
  strings, then the ELF), so `fw/library.c` reads both, plus:
  - "WVLB" with a CRC-32 of the whole (checked at start-up);
  - in a parameter record, the first field (the original's -1) is an offset into the strings: the options
    (`LIB_P_OPTIONS` in f1) or the unit (`LIB_P_UNIT`).
- **The modules:** ELF files like the original's: four regions, SHT_REL relocations, loaded by
  `engine/module_loader.c`. The code region starts with `struct wvfx_module_header`: the original's header with
  "WVFX" and the descriptor in words the original leaves free, and Init / Process 0, so the original's app
  never calls one.
- **Writing** (group 0xF of the editor protocol, protocol 5: `editor/wv_msgs.c`):
  - **library:** where it is, its size and CRC. The PC reads it with the flash read.
  - **write:** 4 KB at a time from offset 0, each sector erased then programmed, with the audio suspended
    around each sector. The catalog stops reading the library at the first one. The 24-byte header is held back.
  - **commit:** the header is programmed and the whole image checked. Then the catalog reads it again, the
    edited preset's effects are found again by id and the chain rebuilt (its edits kept).
  - Until the commit the flash holds no valid library; a failed write leaves an empty one, never a broken one.

## Making a module

Making your first one? [The tutorial](tutorial_effect.md) goes from an empty file to a package others can install. This
section is the reference.

```
python tools/wvfx.py build src/blocks/stereo_util.c           -> out/fx/stereo_util.elf
python tools/wvfx.py lib out/wvlib.bin out/fx/a.elf out/fx/b.elf
python tools/wvfx.py show out/wvlib.bin
```

- **`build`:**
  - Compiles the block with `src/sdk/wvfx_module.c` (the header, `-DWVFX_DESC=<file name>_block`) and
    `src/sdk/wvfx_rt.c` (memset / memcpy).
  - A module has no library. `sinf`, `cosf`, `expf`, `logf`, `sqrt` and `fmaf` (declared by `dsp/fmath.h`) are the
    firmware's own source, `src/board/qme200/libm.c`, built into the module with what the firmware builds it
    with: a module's sums come out as the firmware's, bit for bit (81,920 values of the four against the
    firmware's own functions in the ARM emulator). Only what a module calls stays in it, so a module that calls
    none is byte for byte what it was; all four are 2 KB.
  - Uses the Arm Toolchain for Embedded's clang for the Cortex-M7 with its FPU, without movw / movt (addresses come
    from literal pools).
  - Links with the toolchain's ld.lld and `src/sdk/wvfx.ld`, keeping the relocations, then rewrites the result into the form the loader
    takes.
- **`new`:** `python tools/wvfx.py new "My Block" --menu DRV` writes a block's source to start from: a level and
  a one-pole tone moving over one block, the bypass, the state, its descriptor named after the file
  (`my_block_block`), an id from the name in the users' range `0x8000..0xFFFF` (`--id` to choose), and in its
  header how to measure it.
- **Measuring while working on it** (docs/bench.md): the Studio's Performance tab takes the `.c` itself (built by
  `build` at every run, the compiler's errors shown) and with **Watch** measures it again whenever it is saved,
  each run against a reference: the cycles per block on the pedal, and the output's CRC (the same means the same
  output, bit for bit: an optimisation that keeps it changed nothing audible). From a terminal:
  `python tools/bench.py my_block.c --watch`. Nothing is written to the flash; the module runs from RAM.
- **The Studio:** the Effects tab installs `.elf` files and effect packages (`.wvfx`), and removes modules. It reads the pedal's library,
  changes it and writes it whole (`studio/waveod_studio/wvlib.py`, also used by `tools/wvfx.py`).
  It installs modules of the `WVFX_ABI`s it knows (1 and 2), and those of 2 only on a firmware that runs them. A module
  already on the pedal that it cannot read (another ABI, a damaged one) is listed with the reason and can be removed;
  its library entry is written back byte for byte when other modules change. waveod Studio 0.6.0 and earlier know ABI 1
  only and refuse the whole library when it holds another.
- **To give to others:** `python tools/wvfx.py pack my_block.c` makes an effect package (`.wvfx`): the module, its editors
  for the Studio and a preview that a web page can play ([wvfx_package.md](wvfx_package.md#making-one)). The Effects
  tab installs it, and asks before it takes the place of another author's block with the same id. waveod Studio 0.6.0
  and earlier take only the `.elf`.
- **Emulator only:** `WAVEOD_EMU_WVLIB=LIB.bin python -m waveod_studio --emu FW.bin` starts the emulated pedal
  with a library in its flash.

## The first block: Stereo Util (VOL › Utility)

Gain (-24..+12 dB), Balance, Width (0..200 %, mid / side), Polarity (Normal / Invert L / Invert R / Invert L+R),
Channels (Stereo / Mono / Left / Right / Swap). All five are one 2 × 2 matrix on (L, R), moving over a block
when a knob or the switch changes; bypassed it is the identity.

## Gate SC and Comp SC (DYN › Sidechain)

Both have a KEY: Input, the clean guitar at the chain's input (`io->aux`), or Chain, the signal at the block.

- **Gate SC:**
  - Threshold, Range (90 dB = silence), Attack, Hold, Release.
  - It opens at the threshold and closes 6 dB lower after the hold.
  - Keyed by the input, it can sit after a high-gain amp and still open and close on what is played, not on the
    amp's hiss.
  - It starts open, and bypassed it glides back to unity.
  - It keeps the points of a picture of what it does, its status (`blocks/gate_sc_status.h`), for its editor:
    every 512 frames the highest level its detector had, whether it was open at any time and the lowest gain. In
    the audio that is a comparison a sample and a few sums a block (96 bytes of the ITCM); its set-up and the
    status itself, which turns the points to dB, are the main loop's and in the SDRAM. A state of 600 bytes.
- **Comp SC:**
  - Threshold, Ratio, Attack, Release, Knee (quadratic), Makeup, Mix (parallel compression).
  - Feed-forward and stereo-linked.
  - The key's peak falls with the release time (a decoupled peak detector, so a steady tone is measured at its
    peak); the reduction rises with the attack.
  - Bypassed it fades to the dry signal over a block.

Both are built in and build as modules too (3.4 / 2.6 KB).

## Auto Swell (DYN › Swell)

Every note fades in from silence, like a volume pedal swept by itself (`blocks/auto_swell.c`, built in).
- **Knobs:**
  - Sensitivity (the key's floor, -30..-70 dB, and the jump that counts as a new note, 12..4 dB);
  - Attack (10..4000 ms, or a division of the tempo with Sync);
  - Curve: Linear, Log (u³, a volume pedal's audio taper) or S-Curve;
  - Depth (where each swell starts; -90 dB = silence);
  - Trigger: Every Note, or After Silence (only a note out of silence swells, the classic way);
  - Key: Input (the clean guitar, `io->aux`) or Chain.
- **Detector:** the key's peak through a fast follower (0.2 ms up, 30 ms down) and a slow one behind it (40 ms).
  - A note starts when the fast one crosses the floor after silence (10 ms below the floor - 6 dB).
  - In Every Note, it also starts when the fast one jumps over the slow one, so a new pick over a ringing note
    swells again.
  - No new note for 60 ms after one.
  - On guitar it sees a pick 0.2-1.5 ms after the string starts.
- **Look-ahead:** the audio goes through a 6 ms line, the key does not.
  - A new note over a raised gain ducks it to the depth along a smoothstep in 4 ms, all before that note comes out
    of the line. Without it (the first version) the new pick passed at full level for up to 3 ms and the ringing
    note was cut in 2 ms: a click on every re-trigger.
  - The swell starts as the note comes out of the line and runs to unity along the curve.
  - The 6 ms are heard only while the block is on, where the swell hides every attack anyway.
- **Gain:**
  - In silence the gain falls to the depth (80 ms), so a note out of silence starts there.
  - It starts at unity, and the detector waits 60 ms after loading, so a note ringing while a preset loads does
    not dip.
  - Bypassed, the output crossfades to the direct signal in 20 ms and is then the input itself, with no delay.
- **Measured on five guitar DIs** (300 re-triggers): the new pick 130-157 dB down in the 3 ms after it comes out of
  the line (0 dB before the look-ahead); the content above 4 kHz around each re-trigger never above the ringing
  note's own (up to +22 dB before).
- **Place in the chain:** before the delays and reverbs, so their tails ring over the next swell instead of being
  cut by it.

## Studio Comp (DYN › Comp)

A studio compressor (`blocks/studio_comp.c`), a module of the library (`tools/wvfx.py build src/blocks/studio_comp.c`:
the firmware's fast memory has no room for one more built-in), with an editor of its own that shows when it
compresses and by how much (below).

- **In decibels from end to end.** The detector's level goes through the static curve (threshold, ratio, a parabolic
  knee up to 24 dB wide) and the attack and the release work on the reduction it asks for, not on the level: a
  follower that rises at once and falls with the release, then a one-pole of the attack time. The release is the
  same number of dB a second wherever the threshold is, and nothing in the gain's path has a corner.
- **Detector:** Peak (the larger channel's sample) or RMS (its mean square over 10 ms, read 3 dB up so that a
  steady tone measures the same on both). RMS adds ten times less distortion to a low note.
- **Key:** the signal at the block (Chain) or the clean guitar at the chain's input (Input), through a 12 dB/octave
  low cut (Key Low Cut, Off to 500 Hz) so that the low strings do not drive it more than the rest.
- **Auto Release:** a second, slow follower beside the first. A short peak is let go at the release time, a long
  loud passage ten times slower, so the level does not pump.
- **Makeup, Auto Gain, Mix:** makeup on the compressed signal (Auto Gain adds half of what a full-scale level is
  turned down by), mixed with the dry one (parallel compression); both gains ramp over a block.
- **No look-ahead:** it adds no latency. Bypassed it fades to the dry signal over one block.
- **Its times are its own sum:** `wvfx_coef` (`sdk/wvfx.h`) goes through `wvfx_exp2`, whose error of 1e-5 is a large
  part of `1 - c` at long times (a release of 500 ms came out as 174), so the block computes e^-y by its series.
- **Its status** (`blocks/studio_comp_status.h`): time cut into points of 512 frames (11.6 ms), of each the highest
  level at the detector and the most reduction, and a count of the points made; the last 32 of them, the newest
  last. An editor that remembers the count knows how many are new however late it looks. It costs the audio two
  comparisons a sample and two bytes written a point.
- **Measured** (`tools/check_studio_comp.py`): the ARM module is the PC build sample for sample (five settings,
  the knobs held); a held tone's reduction is within 0.04 dB of the curve on both detectors; attack 1 / 10 / 30 ms
  reaches 63 % in 1.07 / 10.07 / 30.07 ms, and a release of 50 / 150 / 500 ms is down to 37 % in 50.9 / 160.6 /
  530.9 ms (the attack's pole is over it too); the low E at 4:1, 20 dB over, release 150 ms: 0.05 % of distortion
  on Peak, 0.004 % on RMS (0.33 % and 0.025 % at a release of 20 ms); bypass and a threshold moved while it plays
  add no step between two samples, makeup thrown by 12 dB one of 1.4 times the tone's own. About 10,800 M7 cycles
  a block (16,300 with RMS, Auto Release and the low cut), by the emulator's estimate.
## FX Loop, SND and RTN (the original's routing entries)

`blocks/fx_loop.c` runs the three in place of the original's modules (`WVFX_REPLACE`), with their knobs and
levels: Send Level x the chain onto FX SEND; Return Level x FX RETURN; Mix as the original (dry = min(1,
2 (1 - mix)), return = min(1, 2 mix): 0 the dry signal, 50 both at full level, a parallel loop, 100 the return
alone, a series loop). SND sends and passes the signal; RTN mixes the return and sends nothing. After the
original's knobs waveod adds Return Phase (Normal / Invert, FX Loop and RTN), for a parallel loop through a pedal
that inverts the polarity. What differs from the original:
- every gain moves over one block (knobs and the switch): no clicks;
- the send is added to the FX send, which the engine zeroes every block: two send blocks mix there instead of the
  last one winning, and a bypassed block leaves it alone instead of clearing it;
- the send is the chain's mono sum, (L + R) / 2, where the original took the left channel (the same in a mono
  chain).

The chain screen now offers the three menus (FX Loop, Send, Return) like the others.

## Circuit blocks (DRV › Circuit)

Six modules that run a drive pedal's circuit in real time (`sdk/wvdk.h`, the DK method; `sdk/wvos.h`, the
oversampling): Dark Muff, Dark Muff Lite, Green Drive, Rodent Dist, Round Fuzz, Treble Boost. Their matrices are
built again in `poll` when a knob moves, into a second set the audio switches to at a block. See docs/drives.md.

## Chorus (MOD › Chorus)

A module: a light multi-type chorus, one delay line per channel read by 1..4 voice pairs through a 4-point cubic,
23 types (sweep law, voices, filters, clip). No poll: the knobs' filters are rebuilt in `process` when one moves.
See docs/chorus.md.

## Flanger, Phaser, Rotary, Vibe, Tremolo (MOD)

Modules sharing `blocks/modfx/modfx.h` with the Chorus: a 32-type flanger (feedback loop in passes of 8 frames,
Thru-Zero), a 13-type phaser (2..12 all-pass stages, the stage count a constant of the inner loop) and a
rotating speaker (drum and horn, Doppler and level from a distance table), a lamp-and-photocell vibe (four
stages, each its own coefficient) and a tremolo / panner. See docs/modfx.md.

## Delay (DLY › Delay)

A module: 24 types on one engine (two heads per channel with a crossfade on Time jumps, cubic reads, the
feedback matrix by mode, diffuser, compander, ducker, sweep filter), the stages each type uses and nothing else.
See docs/delay.md.

## Reverb (RVB › Reverb)

A module: 50 types on one 16-line feedback-delay network (early reflections, input / early diffusers, modulated
lines by Quality, damping and low shelf per line, Householder feedback, the early-tap Hadamard matrix from High
on). The type table `blocks/reverb_types.h` is generated. See docs/reverb.md.

## Spatial Reverb (RVB › Reverb)

A room the player builds (`blocks/spatial_reverb.c`), a module of the library, with an editor of its own that shows
the room from above (below). The reverb is the Reverb's engine: `blocks/reverb.c` is included for all but that
block's knobs and descriptor (`REVERB_ENGINE_ONLY`), and where the Reverb takes its geometry from one of its 50
types, this block gives the engine a type it computes from the room (`RT_TYPE`). The Reverb's own module is byte
for byte what it was. The room's sums are `blocks/spatial_room.h`, which the editor draws with too.

- **The room:** Width (2 to 40 m, across the screen) and Depth (2 to 30 m), seen from above. Its height comes from
  its floor (0.45 x the root of its area, 2.4 to 9 m). Walls is how much its surfaces absorb (0 % stone, 100 % a
  treated room).
- **Source, listener, three points:** each has an X and a Y, in percent of the room (5 % of it stays between a
  thing and the wall). The listener is a pair of microphones 17 cm apart, turned 55 degrees out to each side,
  facing the source. A point is a surface the player puts anywhere that throws the sound back; Points is how much
  the three do (50 %: what a wall does).
- **The early reflections** are the engine's 8 + 8 taps: the four walls (the source's mirror image behind each),
  the floor, the three points. Each comes at each microphone as much later than the direct sound as its path is
  longer (343 m/s), and as loud as a reference distance over its path, the surface's reflection, and how far off
  the microphone's axis it arrives.
- **The reverb:** its 16 lines are the type "Room Medium"'s, scaled by the room's mean free path against a room of
  12 x 8 m. The decay time is Sabine's, from the volume and the walls (0.1 to 20 s); the walls set the highs'
  share of it and the High Cut too. The farther the listener from the source, the more of the room in the mix
  (0.3 to 1.5 times, by the distance over the room's diagonal).
- **A change while it plays:**
  - the source, the listener or a point moved: the taps slide to their new times, 2 frames per 16 at most (the
    reflection's pitch bends as it would off something that moves), and their levels follow in 4 ms;
  - Walls: the decay time, the highs' share and the High Cut go to their new values 1.5 % a block, the engine
    designed again each block on the way. A jump (a scene) would be a step in every line;
  - Width, Depth: every line's length changes, and what a line holds would come back as a click at each turn of
    it. So the room takes a new size once the two knobs rest for 0.1 s (moved without rest: every 0.5 s, if 5 %
    away), with the reverb faded out over a block and in over the next, each line shut until it holds only what
    came after and then opened over 12 ms. The old room's tail ends there and the new room's builds. A size under
    a pedal or a modulator is therefore a reverb that starts again twice a second: not what it is for.
- **Measured** (`tools/check_spatial_reverb.py`): the ARM module is the PC build sample for sample, rooms held and
  a room changed while it plays; an impulse's echoes come at the frame the geometry says (worked out again in the
  script) and within 1.5 dB of its levels; the time to fall 60 dB below 500 Hz is within 3 % of Sabine's from
  0.25 to 15.8 s (6 % at 0.25 s; a room of 0.1 s measures 0.08) and no room's tail grows; a thing dragged, the
  walls or everything jumped at once, the size changed: no step between two samples over 1.2 times the same notes
  in a room at rest. About 84,000 M7 cycles a block by the emulator's estimate, what the Reverb costs at Quality
  High (the engine runs at High), 1,400 more while the taps slide or the walls move.
## Plate and Spring (RVB › Plate, RVB › Spring)

Two modules sharing `blocks/modfx/rvb.h`. Plate: 8 types, 16 lines at half the rate, each with a chain of
first-order all-passes (the dispersion), damping and low shelf, Householder feedback, R from short output lines.
Spring: 10 types, mono at a quarter of the rate, an input drive, four-line springs or pair tanks with a
Schroeder all-pass each, a tone filter per type. The type tables `blocks/plate_types.h`, `blocks/spring_types.h`
and the filters `blocks/modfx/rvb_fir.h` are generated. See docs/plate.md.

## Synth (FX › Synth)

A module: the guitar as a monophonic synthesizer.
- **Tracker** (`blocks/synth/track.h`): the clean input's pitch (`io->aux`), from a normalised squared-difference
  function kept in 64-bit integers sample by sample at 11025 Hz, with a window two periods long at each lag.
  That gives about 5 ms of latency on the high strings and 20-30 ms on a low E.
- **Voice:** two PolyBLEP oscillators, glide, Snap to semitones, and a 4-pole ZDF ladder whose cutoff
  follows the note and an envelope.
- **Level:** the guitar's envelope (Follow) or the note's peak (Hold).
- **Size:** 15 parameters, 18 KB of state, no buffer.

See docs/synth.md.

## Pro EQ (EQ › EQ)

A module: the global EQ as a block, for any place in the chain. The same eight stages (low cut, low shelf, four
bands, high shelf, high cut) and level, the same designs and filter; the Q fixed at 0.71 and the switches at the
knobs' ends, to stay within 15 parameters. See docs/pro_eq.md.

## Graphic EQ (EQ › EQ)

A graphic equaliser as a pedal has it (`blocks/graphic_eq.c`), a module of the library, with an editor of its own
that is its front panel (below): seven sliders an octave apart, 100, 200, 400, 800 Hz, 1.6, 3.2 and 6.4 kHz, ±15 dB
each in steps of 0.5, and a Level of ±15 dB. Stereo. The bands' sums are `blocks/graphic_eq.h`, which the editor
draws its curve with.

- **One sum, not seven filters in a row.** On an analog graphic equaliser every band hangs on the same amplifier,
  and so here: the bands that boost add to the forward path and those that cut to the feedback,
  `H = (1 + Σ n U) / (1 + Σ m U)`, n or m = the slider's gain as a ratio − 1. So neighbours add as they do there:
  two sliders up side by side give more between them than either says, a slider up between two that cut gives
  less than it says, and all of them up are a level with a ripple, not seven boosts multiplied.
- **A band alone is exact.** U is 1 at the band's frequency, so a slider alone gives its dB there. The six lower
  bands are bells: U is a band-pass whose Q is 0.9 times the root of the gain, which makes the band alone the
  classic bell of Q 0.9 (about an octave and a half) at every setting. The top band is a shelf: U is a first-order
  high-pass with its corner at the root of the gain times 6.4 kHz, so 6.4 kHz gets half the slider's dB and the
  top of the range all of it. A cut is the mirror of the same boost: a setting and its opposite, one after the
  other, give the signal back.
- **The filters** are state-variable (the shelf a one-pole), by the bilinear transform with each band at its own
  frequency. The cuts are a loop with no delay in it, solved each sample: each filter's output is its input times
  a number plus what the filter holds, so the loop is one division.
- **Nothing to pay at 0.** A band at 0 dB that does not move is not computed, and with every slider at 0 the
  signal passes untouched, to the bit. While both channels carry the same signal (a guitar's chain until an
  effect widens it) one channel is computed for both.
- **A change while it plays:** a slider glides in dB, a quarter of the way per block (about 6 ms), and its band's
  coefficients go from one block's to the next's a sample at a time; a band starts from rest when its slider
  leaves 0. The Level glides the same way and the bypass fades over one block.
- **Measured** (`tools/check_graphic_eq.py`): the ARM module is the PC build sample for sample on one channel in two, on two, and going from one to the other, sliders held and
  moved while it plays; an impulse's spectrum is the header's formula within 0.001 dB from 20 Hz to 20 kHz, for
  bands alone, all together and random settings. All at +15 dB: +12.3 to +16.4 dB between 100 Hz and 3.2 kHz; all
  at +6: +7.1 to +8.0; every other one at +12 and −12: +7.5 to −8.0. 800 Hz alone at +15: +5.7 dB at 400 Hz and at
  1.6 kHz. Against the analog curves the filters' own are 0.3 dB off at most for the 3.2 kHz bell and 1.6 dB for
  the shelf at 16 kHz (the bilinear transform's bend near half the sample rate; no oversampling). A slider thrown
  from end to end or dragged across 0 while a low tone plays: no step between two samples larger than the tone's
  own. By the emulator's estimate about 500 M7 cycles a block at 0, 7,900 with one band and 21,700 with all of
  them on one channel in two, 36,500 while every slider moves; 40,100 with all of them on two different channels, 55,400 while every slider moves there.

## Pattern Tremolo (MOD › Tremolo)

A step sequencer on the volume (`blocks/pattern_tremolo.c`), a module of the library, with an editor of its own
where the pattern is drawn (below): 1 to 8 steps, each with a level and a pattern of pulses of its own, played in
a loop, there and back or at random. A step can last a bar and hold sixteen pulses, so eight of them make long
chains. Stereo, no latency. The pattern's sums are `blocks/pattern_tremolo.h`, which the editor draws its line
with. It has 27 parameters, so it is an ABI 2 module (a waveod of editor protocol 31 or later).

- **Rate, Sync:** the Rate is steps a second (0.1 to 10); with Sync on a step is one of the tempo's divisions, 1/1
  to 1/16. The steps are counted in a 32-bit phase, a frame at a time: a step starts on its frame whatever the
  block's size. The block follows the tempo it is told, not a clock's bar: it does not know where the bar starts
  (Retrigger is how a player puts it there).
- **Level 1-8, Depth:** a step's volume is `1 − Depth (1 − level)`, and the floor is `1 − Depth`: as far down as
  anything goes. At Depth 100 % the floor is silence; at 0 nothing moves.
- **Pattern 1-8:** what a step does with its volume. **Hold** stays there. **1x, 2x, 3x, 4x, 6x, 8x, 12x, 16x**
  are that many pulses filling the step, each at the step's volume for **Duty** of its length (10 to 90 %) and at
  the floor after. Where a pulse starts comes from the same phase as the steps, so the pulses of a step fill it
  to the frame, a long or a short step of a swung pattern too. With Sync at 1/1 a step of 16x is a bar of
  sixteenths, one of 12x a bar of eighth triplets.
- **Order:** **Loop** plays the steps in their order; **Bounce** there and back (1 2 3 4 3 2, the ends once);
  **Random** any of them each time (the same run each time the block starts). The places in time the steps are
  played in are the slots: as many as the steps, or `2 steps − 2` for Bounce.
- **Swing:** the off-beat slots (the 2nd, 4th...) start late, by half a step at 100 % (67 % is the triplet feel),
  and the slot before each lasts that much longer: the pattern stays as long as its slots, with an odd number of
  them too (the last one is then a plain one). A step's pulses fill the slot it plays in.
- **Smooth:** a gain is reached from the one before by a fade without corners that starts with the change: 64
  frames (1.5 ms) at 0, so that a cut does not click, and at 100 % the whole stretch between two changes (a
  pulse's shorter part, less a frame so that it is over when the next one starts; for Hold the shortest slot),
  which makes pulses and alternate steps a rounded wave.
- **Ping Pong:** what turns down does it on one side only, in turn, while the other side passes: a Hold step by
  its number (the 1st, 3rd... the left, the 2nd, 4th... the right), a pulse by its number in its step. A pattern
  of pulses then throws the sound from side to side; one of Hold steps at 100 % does nothing, as without it.
- **Retrigger:** a pick sends the pattern back to its first step: **All** = each pick, **Accent** = a pick
  harder than the playing before it, or the first one after a pause. It listens to the input: its peak, falling
  in 30 ms, against the same smoothed over 25 ms; a pick is a peak twice what was there (6 dB) and over −40 dBFS,
  and the next one counts once the two have met again and 200 ms have passed. The 200 ms are for strums: their
  strings come one after the other, each a pick of its own, and without them a strummed chord restarted the
  pattern two to four times on the way (so two picks less than 200 ms apart are one). With All the pattern
  follows the picking, and with long steps it never leaves its start: that is what Accent is for. The block keeps
  the level of the playing: a pick's peak over its 200 ms, taken at once from a harder pick and half the way from
  a softer one (one 12 dB under it is a noise and changes nothing), falling away over 8 s. A pick restarts the
  pattern when its peak passes 1.8 times (5 dB) what that level was as the pick began, at the frame it does: a
  strum over ringing strings, at the string that takes it there (0.1 to 0.2 s into it on the takes below). And a
  pause forgets the level: once the input has stayed 18 dB under it for a second, the next pick restarts the
  pattern at once, whatever its strength. So even picking leaves the pattern running, a harder pick restarts it,
  one as hard as the others does once the sound has died away for a second, and an accent of 8 dB on every fourth
  pick restarts it each time. On takes of this project's own guitars, restarts with All and with Accent: notes
  picked one a second 79 and 2, 41 and 3, 36 and 3; arpeggios 30 and 3; playing of all kinds 56 and 8; single
  notes five seconds apart 6 and 5; long chords 7 and 7; chords strummed every three seconds, some left to die
  away and some not, 14 and 6, 16 and 6, 16 and 8 (of those twenty, nine after a pause, at once). There is no
  record of which picks of those takes were meant as accents. The picks themselves (All), measured on six
  takes of each kind from a public set of labelled DI takes (another guitar): 99 % of single notes four seconds
  apart and 98 % of the notes of scales, with under one restart a minute that is no note; in dense playing over
  ringing strings 35 % of the note starts (those that stand out) and 4 restarts a minute that match no label. On
  takes of this project's own guitars, far quieter (peaks at −21 to −27 dBFS): one restart for each of 6 single
  notes and of 13 notes played with the bar; 14 strummed chords 14 restarts, 7 long chords 7, 14 chords on
  another guitar 16. A restart plays the first step from its first pulse, with Random too. The restart, and a
  knob that moves the gain that plays, get the 1.5 ms fade.
- **Nothing to pay at rest:** bypassed, the output is the input to the bit and the pattern waits at its first
  step; on, with nothing to turn down (Depth 0, or every step on Hold at 100 %) and Output at 0 dB, to the bit
  too.
- **Scenes:** each level and each pattern is a parameter like any other, so a pattern drawn while the scenes are
  in play takes one scene parameter per level or pattern moved, of the 32 a preset has.
- **Its status** (`WVFX_STATUS`, version 2, 12 bytes) is the step that plays and of its pulses the one that
  plays, whether the block is on, and how many times Retrigger restarted it: the editor's playhead.
- **An older preset:** until 6392b5b the block had 16 steps of a level each (25 parameters) under the same id. A
  preset saved with that one loads and plays, with what its steps held in the places of Duty, Order, the levels
  and the patterns: it has to be set again.
- **Checked** (`tests/test_pattern_tremolo.c`): the three cases that pass to the bit; a Hold step's gain, the
  Depth and a pulse's two levels; blocks of 17 frames against blocks of 64, sample for sample, with pulses, Swing,
  Smooth and Ping Pong; each of 1x to 16x gives that many pulses in a long slot and in a short one, at Swing 0 /
  67 / 100 and Duty 10 / 50 / 90, up for Duty of the time within a hundredth; the header's sum against the block
  over the second time around, for 1, 2, 3, 5 and 8 steps, Swing 0 / 67 / 100, Smooth 0 / 40 / 100, Loop and
  Bounce, the patterns it starts with and a mix of Hold, 1x, 3x, 6x, 12x and 16x, each side with Ping Pong; the
  step the status says against the sum over 20 times around, Loop and Bounce; Random stays in the steps played
  and is the same run again; the pulse the status says; Sync and a tempo that changes; Ping Pong by step and by
  pulse; Retrigger, All, on two picks (Random too), a strum, off, on a low note that beats for four seconds (its
  own pick only), and that a restart from a silent step or from the down part of a pulse does not click;
  Retrigger, Accent: of fourteen picks half a second apart the first, the one three times as hard and the one
  after two seconds of silence restart it, one pick in four 8 dB over the others restarts it each time, and of
  two strums alike the first does; fewer steps and fewer slots than where it is; the Output and the bypass; knobs
  that are no numbers. With every step on Hold the block gives what the 16-step one gave for its first eight
  steps, sample for sample (670 runs: noise, Sync, Retrigger on a guitar take). In the ARM emulator: the module
  alone gives the PC build's output on a guitar take within 1.5e-8, for five settings; in the whole firmware,
  with the module in its library, a preset of the older block loads and the status gives the step and the pulse
  over the editor protocol; and a library with this module written over that protocol while a preset of the
  older one plays leaves the chain with the 27-parameter block, its editor open and its playhead moving, no fault
  (the older values stay as they were stored, a Rate of 12.18 Hz or 16 Steps on their cards, until they are
  touched; the block takes each into its range).

## A block's own editor (`src/sdk/wvui.h`)

A block shows its parameters on the edit screen, three to a row. A block can also have a screen of its own, an
editor: the edit screen then has a pill for it.

- **What an editor is:** four functions (`struct wvui_editor`: `create`, `open`, `refresh`, `input`) and an
  optional fifth (`live`), its flags and the size of its state, after what it was built with (`WVUI_EDITOR`: the
  ABI, its own size, how much of the table). It has no statics that change; the firmware keeps the state and zeroes
  it when the editor is opened on another block.
- **What it draws with:** a table of functions the firmware hands it (`struct wvui`), and nothing else of the
  firmware's UI: boxes and texts (placed, shown or not, ringed), a draw function and a touch function on a box
  (discs, lines, a curve, a word, a filled box), the dock's three cells, the top bar's title, and the block's
  parameters by their place in the block's own list. Colours are roles of the theme, positions are pixels of the
  editor's area.
- **An editor and a firmware built at different times** (the top of `sdk/wvui.h`; `tests/test_wvui.c` holds it in
  place). An editor in a module (above) can be older or newer than the firmware that runs it, so this part cannot
  be put right later. The table has not grown since the first ones, so no real pair of different ages was tried yet:
  - The table only grows, at its end: thirty functions today, none taken out, none moved. An editor says how much
    of the table it was built for and a firmware with a shorter one does not run it (`ui/editors/editors.h`'s
    `editor_runs`, for the firmware's own list and the one from outside the tree alike): the block is then edited
    with its rows, as one without an editor. So an editor calls what it was built for without looking.
  - An editor grows the same way: a function of its own that comes later goes at the end of `struct wvui_editor`
    and is read only from an editor whose size reaches it.
  - The structs the two hand each other (a parameter, an input, a touch) stay as they are. What is new comes as a
    new function, never as a new field.
  - A value one side does not know never reaches it as something else: to the firmware a later colour's role is
    the ground, a font the body's, a corner a card's, a look the value and its bar; an editor is only sent the
    controls and the kinds of input and touch of the header it was built with, so a control or a gesture added
    later goes to the editors built since (the editors of today take any touch that is not a tap, a hold or a
    drag's end for a drag: they are never sent another).
- **What stays for one editor only**, and why it stays: the top bar's `title` is the only way a screen without the
  pills names itself; `dock` is a cell that is not one parameter (the microphones' knobs are mic A's or mic B's)
  and `nudge` is how its editor turns it; `font` and `place` change a thing made in `create` as `colour` and `text`
  do. `dock_param` is `dock_param_as` with nothing of the editor's, and the only one with the options side by side.
- **Two kinds of screen:**
  - *A screen of its own* (the microphones): the whole 480 x 168 between the top bar and the dock, its own title,
    and the dock in the editor's words (`dock`), which the editor turns itself.
  - *One more view of the edit screen* (`WVUI_PILLS`): the edit screen's title and its line of pills stay on top,
    the editor's pill lit, and the area is 40 px lower. A tap on the lit pill or EXIT goes back to the rows;
    Spectrum goes back to the rows with the analyser; EFX and CTRL do what they do on the edit screen.
- **A parameter on the dock (`dock_param`):** the cell shows the parameter as the edit screen does (its name, its
  value, what moves it) and the firmware does the rest: the knob turns it, a drag on the card too, a hold or EXP
  asks what controls it. A parameter with a few named values can show them all side by side (`WVUI_OPTIONS`; a tap
  chooses). One that does nothing as things are is shown in grey with a note saying why.
- **A parameter in the editor's words (`dock_param_as`):** for a block whose parameter is not always what its name
  says. The cell is the parameter's all the same (the knob, the drag, the hold, EXP), under the name and with the
  value the editor gives it; a note of the editor's stands at the right of the name unless a pedal or a scene
  moves the parameter, which is said first; the bar can be a few parts with one lit, for a parameter of a few
  named values.
- **The block as it runs (`status`, `live`):** an editor with a `live` function is called twenty times a second
  while it shows, and asks there for its block's status (the block's `status` of `sdk/wvfx.h`, above). It gets
  nothing from a block that has none or a slot that does not run, and then shows what it shows without. `live` is
  not a refresh: it looks, and draws again only what is no longer as it drew it. (The simulator runs no module, so
  no block of the library gives a status there; its `status:HEX` command gives the bytes in its place.)
- **Where they are:** `ui/block_ui.c` is the one screen that shows them, and has the firmware's two lists:
  - the firmware's own (`ui/editors/`): an editor and the function that says whether a slot holds its block. An
    editor of a part of its block's parameters (the microphones) is opened by MENU on their rows too.
  - those given to the build from outside the tree, each for a block by its id (`struct wvui_entry`). They are
    opened from the pill only.
  Before both comes the one in the block's own module ("A module with its own editor", above).
  What the editors take from outside the table today, by building each as a module's source is built:
  seven of the nine need nothing but what a module is given (the table, `wvfx_rt.c`, the maths above); the
  microphones' and Pro EQ's also take the firmware's texts in the player's language and its own sums
  (`engine/cabmic.h`, `dsp/global_eq.h`), and stay built in.
- **The first one:** the microphones of a Cab / User IR block (`ui/editors/mic_editor.c`, docs/cab.md).
- **Poly Synth's** (`ui/editors/poly_synth_editor.c`), for the block with its models (fifteen parameters: a Poly
  Synth with fewer has no editor). The block has one list of knobs for nine models and each model reads them its
  own way, so the editor sorts them by what they do to the sound (Sound, Osc, Tone, Envelope, Play) and shows each
  under the name and with the value it has in the model playing; a knob the model does not read is grey, "Not in
  Bell". What each model makes of each knob is `ui/editors/poly_synth_read.h`, the block's own reading written
  again for the screen (tests/test_poly_read.c): it has to follow the block when a model changes. Its drawings
  are of the settings, but for Play: with a block that gives its status (`blocks/poly_synth_status.h`: the input's
  level its Gate is compared with, its voices' notes) Play shows the level on the Gate's scale and the six voices'
  notes as they are played; with one that gives none, the Gate's scale alone.
- **Studio Comp's** (`ui/editors/studio_comp_editor.c`), for the library's module by its id: four tabs sort its
  knobs (Curve, Time, Output, Key) and two drawings stay under them. The curve is the block's own static curve
  with a dot where the signal is on it now; the trace is the last 3.5 seconds of the block's status, the reduction
  hanging from the top over the level at the detector with the threshold's line across it. It advances by the
  block's count of points, not by how often it is called. A trace is hundreds of columns drawn twenty times a
  second, which the table had nothing for: `columns` (runs of one height are one box) was added at its end for it.
  How long a redraw takes on the pedal was not measured.
- **Spatial Reverb's** (`ui/editors/spatial_reverb_editor.c`), for the library's module by its id: the room from
  above, to scale, with the source (a square), the listener (a head turned to the source) and the three points
  (numbered) where their knobs put them, and the sound's ways between them: straight, by each wall, by each point.
  Beside it the echoes the listener gets (a stick per reflection, as high as it is loud, at its time after the
  direct sound), the reverb's decay after them, the time the room takes to fall 60 dB and its size with the
  height it comes to. One thing is chosen at a time (the room, the source, the listener, a point) and the dock
  has its knobs; MENU or a tap chooses, a drag moves a thing (two `set` per touch event). It draws the block's own
  sums on the knobs: the block gives no status, and nothing was added to the table for it.
- **Graphic EQ's** (`ui/editors/graphic_eq_editor.c`), for the library's module by its id: the eight sliders side
  by side, each a track of ±15 dB with its value over it and its frequency under it, and behind the seven bands
  the curve they make together, on the sliders' own scale: an octave is a slider wide, so the curve passes each
  slider at its band's frequency and shows where neighbours add or take from one another. The dock has three
  sliders at a time, the edit screen's own rows, their columns lit; MENU turns to the next three. A drag up or
  down moves the slider the finger came down on, by as much as the finger moves and from where the slider stands:
  a tap or a finger landing never sets a value, since a slider is up to 30 dB of gain. A tap brings a slider's
  three to the dock. It is one drawing with one touch function, in boxes, a curve and words: nothing was added to
  the table for it.
- **Pattern Tremolo's** (`ui/editors/pattern_tremolo_editor.c`), for the library's module by its id, the first
  editor of a block with more than 15 parameters: the pattern as bars side by side, as many as Steps and across
  the whole card. A bar's height is its step's level and its width the time the step lasts, so Swing is seen (the
  off-beat bars narrower, the ones before them wider). A step on Hold is one bar; a step of pulses is as many thin
  bars as it has pulses, each as wide as Duty leaves it (16x in an eighth of the card is a hatching of two-pixel
  bars). Over the bars a line is the gain the pattern makes over one time around in the steps' order, the block's
  own sum, which shows what Depth leaves over a low bar and how Smooth rounds the pulses; it is left out over a
  step whose pulses have a part under four pixels, which a line of two pixels a point cannot follow. What plays is
  lit, from the block's status at the editor's `live`: the step, and of a step of pulses the pulse. It is a
  playhead of 20 looks a second, so it skips pulses past some 10 a second. Under the bars a Hold step's number (L
  or R with Ping Pong on) or a step's pattern (4x). A drag draws: each bar the finger passes takes the finger's
  height, the bars between two places of the finger the heights between them (one `set` per bar that changed). A
  tap picks a step for the dock, and a tap under a bar, on its name, gives it the next pattern. The dock's first
  row is the editor's own: Step (knob 1 chooses it, a card of the editor's with `dock`) / its Level / its Pattern
  (both `dock_param_as`, the pattern as a bar of nine parts); the other rows are Rate / Sync / Steps, Swing / Duty
  / Smooth, Depth / Output / Order and Ping Pong / Retrigger. Nothing was added to the table for it.
- **Delay's** (`ui/editors/delay_editor.c`), for the Delay block (docs/delay.md) by its id: its repeats along a
  line of time, as a note played once on both sides would come back. The note is a grey bar at the left, as loud
  as the Mix leaves it; each repeat is a bar where it comes back, as tall as it is loud (dB, from +6 down to -54).
  The left side's repeats stand on the line and the right side's hang from it: a type heard in the middle shows
  the same both ways, Ping-Pong alternates, a type whose right side is shorter drifts, Rotating turns. Behind them
  are the tempo's beats, so a free Time shows where it falls against them. The line is as long as shows five to
  ten repeats (30 ms to 32 s, in steps) and keeps its length while a finger moves the Time.
  - **Its sums** are the block's routing with the loop taken as a wire (`blocks/delay_echoes.h`): the Time or its
    division of the tempo, the Feedback through the type's matrix, the type's pans, the mix law, and the quarter
    of a dB the drive's curve takes of a quiet repeat each time round. Not the loop's tone: a type that darkens,
    squeezes or spreads its repeats shows them as a plain one's, and the modulation, the ducker and the moving
    pans are not drawn. The header has its own copy of how each type routes its lines; `tests/test_delay_echoes.c`
    holds it against the block itself (a short tone through each of the 24 types, four repeats, Feedback ±50 %).
  - **Touch:** a drag sideways moves the Time by as much time as the finger moves along the line (with Sync on,
    to the division nearest to there, by its time: the divisions are not in order of length); a drag up or down
    the Feedback, a pixel a per cent. The first move chooses which, and both go from where they stand. A tap
    brings Time and Feedback to the dock, whose pages are the edit screen's rows.
  - **The table** got `tempo` at its end for it (the tempo the blocks follow). Nothing tells an editor that the
    tempo changed, so this one looks again in its `live`; that path was not exercised in the simulator, which has
    no way to change the tempo with an editor open.
- **Pro EQ's** (`ui/editors/pro_eq_editor.c`), for the Pro EQ block (docs/pro_eq.md) by its id: the curve its
  eight stages and its level make together, 20 Hz to 20 kHz and ±24 dB, with a handle on each stage (LC, LS, 1-4,
  HS, HC). It is the global EQ's screen for the block, which is the global EQ in the chain: a shelf or a band sits
  at its frequency and gain, a cut on the curve at its frequency; a stage that does nothing (0 dB, a cut at Off)
  is grey; handles that would cover each other show side by side.
  - **Its curve** is the firmware's own, `global_eq_response_db` (`dsp/global_eq.c`), for the block's fifteen
    knobs as the global EQ's parameters (`blocks/pro_eq_view.h`: Q 0.71, a cut on unless at its Off end, a shelf
    or a band on unless at 0 dB). `tests/test_pro_eq.c` holds that against the block: tones through it, their
    gains on the curve, each cut at its Off end and one step inside.
  - **The dock** is the selected stage's: its frequency, its gain (a cut has none) and always the level. Unlike
    the other editors' it is not the edit screen's rows of three, which split a band's frequency and gain over two
    rows. MENU turns to the next stage; opened from a row, the stage of that row's first knob is selected.
  - **Touch:** a tap on a handle selects its stage. A drag on a handle moves the stage from where it stands,
    sideways its frequency and up or down its gain; a cut moves sideways only and its far end is Off. A tap sets
    nothing, and a handle shown aside moves no setting.
- **Gate SC's** (`ui/editors/gate_sc_editor.c`), for the application's own Gate SC by its id: two tabs sort its
  knobs (Level: Threshold, Range, Key; Time: Attack, Hold, Release) and one trace stays under them, the last 4.5
  seconds of the block's status.
  - **The trace** has two lanes. On top, how far the block turned the signal down, hanging from the top, the
    whole lane being the Range (60 dB when it is more): a full lane is a closed gate. Under it the key's level at
    the detector, from -90 to 0 dB, lit while the gate was open and grey while it was closed, with two lines
    across: the Threshold, where it opens, and the level 6 dB under it, where it starts to close. At its right
    Open or Closed, and the key's highest level of the last half second: with nothing played, the hiss the
    Threshold has to be over.
  - **Touch:** a drag up or down on the trace moves the Threshold with the finger, from where it is set, and
    brings it to the dock. A tap sets nothing.
  - **No time is drawn from the knobs.** What the Attack, the Hold and the Release do is what the lanes show of
    them; a point is 11.6 ms, so a shorter Attack is one column. The block's times are `wvfx_coef`'s, which for
    long times are shorter than the knob says, and the trace shows the time that is played.
  - **The first editor of a built-in block with a status.** The simulator runs the application's own blocks, so
    there the trace is the real one, from a WAV on the input (`wav=`), with no `status:` bytes given to it.
### An editor from outside the tree

The tutorial makes one, [step by step](tutorial_effect.md#10-draw-a-screen-on-the-pedal-optional), and puts it in the
block's module, which needs no build of the firmware ("A module with its own editor", above).

The same source can also be given to the firmware's and the simulator's build, which link it in. The simulator is the
reason to: it runs no module. The module itself still comes from the library.

```
cmake --preset fw -DWAVEOD_EDITORS="C:/my/block/my_editor.c"
```

- The source includes `sdk/wvui.h` (and whatever it needs of its block's own headers) and defines one entry:
  `const struct wvui_entry WVUI_ENTRY = { MY_BLOCK_ID, "Path", &my_editor };`: the block's id, the word on the
  pill, the editor.
- Its code and constants go to the SDRAM, like every screen's. A text written where it is used does not: give the
  texts names (`static const char W_TITLE[] = "..."`).
- In the firmware it is compiled without LTO, apart from the rest: what it shares with the audio path through a
  header (an amp's tables, say) stays where the audio path has it, and the editor gets a copy of its own in the
  SDRAM. Of a block's source it includes, make what it does not use `static`, or it stays in the image.
- A firmware built this way has the editor's code in it: it is a build of your own, not a release.

### The pedal's editors in waveod Studio

An editor knows nothing of what draws it, so the Studio can run the pedal's own: the editor's source, unchanged, is
built as a WebAssembly module and the Studio's page stands where the firmware does.

```
python tools/wvui_wasm.py build src/ui/editors/delay_editor.c          one editor, into out/wvui
python tools/wvui_wasm.py studio                                       those the Studio carries, into its sources
```

- **The module** is the editor's source with `src/sdk/wvui_wasm.c` in the firmware's place, `sdk/wvfx_rt.c` and the
  firmware's own maths (`board/qme200/libm.c`: the same results, bit for bit), built by the host compiler (zig cc;
  the Arm toolchain has no wasm32). The table's functions are the module's imports, except `format`, which is in
  the module; what the page calls (`wv_start`, `wv_create`, `wv_refresh`, `wv_input`, `wv_draw`, `wv_touch` ...) is
  at the end of `wvui_wasm.c`. `--entry` builds a source written as an editor from outside the tree (its
  `WVUI_ENTRY`): the module then says its block's id and its pill's word itself.
- **The page** (`studio/ui/src/lib/wvui.ts`, and `wvuiPage.ts` for its canvas) is the table: the editor's things and drawings go to a canvas in the
  pedal's pixels scaled to the canvas's width (lines and letters drawn at that size, not a picture stretched), a
  colour's role is the Studio's theme's, a finger is the mouse (a drag from 4 pixels of the pedal's, 8 with a
  finger). The dock's three cards are the page's own (`components/BlockEditorPedal.svelte`): the wheel or a drag
  turns one, the arrows are MENU's turn.
- **Which blocks:** `lib/editors.ts`, by the block's id and its number of parameters as on the pedal. The Delay's,
  the Spatial Reverb's, the Poly Synth's, the Studio Comp's, the Gate SC's, the Pattern Tremolo's and the Graphic
  EQ's; the button with the pedal's word is in the block's panel. The button's word and the sheet's own (On, the
  size, MENU's arrows, what it says when an editor cannot run) are the catalog's `studio.blocked.*`, in the
  Studio's language; what an editor writes itself (the names on its cards, the words in its drawing) is English, as
  on the pedal.
- **The block as it runs** (the table's `status`) comes from the pedal: editor protocol 32, `0x1F00002F`
  (`editor/wv_status_msgs.c`) answers a slot with the bytes its block gives, the block's id and the rig's count of
  loads. The page (`lib/status.ts`) asks only while an editor asks its table (at its `live`, 20 times a second) and
  beside the other calls, like the meters; it hands the editor the bytes last read, none when they are another
  block's or another preset's, or older than a second. Studio Comp and Gate SC keep their last 371 ms with a
  count of the points made, so their traces are whole however the turns fall, a little behind the sound (the turn's
  wait and the USB's). Pattern Tremolo gives the step and the pulse that play at the moment it is asked, so the
  Studio's playhead is a turn behind the sound and shows fewer of the pulses than the pedal's when they are fast. With a
  firmware before protocol 32, or no pedal, such an editor shows the settings alone.
- **Not there:** what moves a parameter (a pedal, a scene) on the dock's cards, and EFX. Mic's and Pro EQ's
  editors take more than the table from the firmware and do not build this way.

### Editors for the Studio

The pedal's editor is made for a 320-pixel screen and three cards. On a computer a block can have more: an editor
written for the Studio as a web page. So an editor for the Studio comes in two kinds, and a block may have either
or both:

| kind | what it is | where it runs |
|---|---|---|
| `wvui` | the pedal's own editor (`sdk/wvui.h`), built to WebAssembly as above | the pedal, and the Studio |
| `web` | one ES module, written with anything that builds to one (Svelte here) | the Studio only |

A block with both gets a **Studio / Pedal** switch in the editor's sheet (kept in the preferences); the pedal
itself shows a `web`-only block's knobs.

- **The manifest** (`editor.json`, beside the editor's one file) says which it is:

  ```json
  { "waveod-editor": 1, "kind": "web", "abi": 1, "block": "0x57080007", "params": 27,
    "name": { "en": "Steps", "pt-BR": "Passos" } }
  ```

  `block` is the block's id (or `blocks`, a list of up to 16), `params` its number of parameters: an editor is
  given to a block only when both are the block's, as on the pedal. `name` is the word on the button, one text or
  one per language with `en` among them. `abi` is the version of the interface the editor was made for. `entry`
  names the file when it is not `editor.js` (`web`) or `editor.wasm` (`wvui`); 2 MB at most.
- **Where the Studio finds them,** the first that fits a block winning:
  1. the data folder, `editors/<name>/` with the manifest and the file (`waveod_studio/editors.py`): Windows
     `%APPDATA%\waveodStudio\editors`, macOS `~/Library/Application Support/waveodStudio/editors`, Linux
     `~/waveodStudio/editors`. Read when the Studio starts; the sheet marks such an editor **Local**. A folder
     whose manifest does not read is skipped, with a line in the page's console;
  2. the `web` editors the Studio is built with (`studio/ui/editors/*`, built by `npm run editors` into the page's
     files; `npm run build` does it first);
  3. the pedal's editors the Studio carries (`lib/editors.ts`).

  Editors of both kinds travel with their module in an effect package, a `.wvfx` file
  ([wvfx_package.md](wvfx_package.md)). The Studio keeps them in the data folder under the package's `uid`, without the
  **Local** mark, and removes them with the module. To work on an editor, use a folder of your own: it comes before a package's.
- **The interface** (`studio/ui/editor-kit/template/src/kit/waveod-editor.d.ts`), version 1. The module's default
  export is `{ abi: 1, mount(target, host) }`; `host` mirrors the pedal's table:

  | `host` | |
  |---|---|
  | `params()`, `on('params', fn)` | the block's parameters in its descriptor's order: value, range, step, default, the pedal's text, options, synced |
  | `set(i, value)` | a parameter set: clamped to its range and step, shown at once, sent to the pedal |
  | `hold(on)` | a gesture holds a control: the Studio leaves the parameters alone meanwhile |
  | `tempo()`, `on('tempo', fn)` | beats a minute |
  | `block()`, `on('block', fn)` | the block's id, name and whether it is on |
  | `status(size, fn)` | the block as it runs (`WVFX_STATUS`), about 20 times a second while listened to; `null` when there is none |
  | `language()` | the Studio's language |

  The Studio's theme comes as CSS custom properties on the frame's root (the Studio's own names, and `--block` /
  `--block-dim`, the block's colours), kept up when the theme changes, and its typeface is loaded in the frame.
  An editor made for a later `abi` than the Studio's is not offered (the block keeps its other editor, or its
  knobs), and the frame refuses one whose module says a later one than its manifest did.
- **Making one:** the tutorial does it [step by step](tutorial_effect.md#11-make-a-page-for-the-studio-optional). In short:
  copy `studio/ui/editor-kit/template` (its `README.md` is the author's guide), set `editor.json`,
  `npm install`, `npm run build`: `dist/editor.js` and `dist/editor.json` are the two files for the data folder.
  `src/kit/block.svelte.ts` is a small reactive client for Svelte (`useBlock()`, `useStatus(size)`, a `drag`
  action); the contract itself needs none of it.

**What a `web` editor's code can do.** It may be anyone's, so it never runs in the Studio's page:

- **A frame of its own** (`lib/webeditor/frame.html`): sandboxed to scripts only, so its origin is its own and it
  reaches no page, no storage, no window; a policy in the frame's document allows no network. The code arrives
  over a message port and what it has of the Studio is `host`.
- **The page's end of the port** (`lib/webeditor/host.ts`) trusts nothing that comes over it: a message is a kind
  and a few numbers, each checked, and all an editor can cause is a parameter set of the block it belongs to
  (the index checked, the value clamped by the store, as a knob's), a status asked (4096 bytes at most), its
  frame's height, Escape. The messages themselves are the Studio's own and may change; the interface above is
  what is kept.
- **Its frame stays where it is.** A frame can always send itself to another address, which would both carry
  out what the editor was given and show another page inside the Studio. The page's policy
  (`index.html`: `frame-src 'none'`) refuses that, and the sheet ends an editor whose frame shows a second
  document ("it left its frame").
- **The calls to Python** (`waveod_studio/door.py`): every method of the Studio's backend is behind a key made at
  each run and handed to the page itself. On Windows and on Linux a frame has no bridge, so a call from one does not
  arrive at all; on systems whose window shows its bridge to every frame, the call arrives without the key and is
  refused.
- **What it is given** is the block's parameters, name and state, the tempo, the language, the theme, and the
  block's status while it asks. Nothing of the computer, the pedal's other blocks or presets.
- **Measured** on Windows (WebView2) and on Linux (Qt WebEngine, the packaged Studio's window) with
  `studio/tests/check_editor_frame.py`, an editor written to do harm in a real window: nothing reached the page,
  the key, the storage, Python or the network. macOS' window was not measured: run the check there before
  trusting an editor that is not yours. Not tried: WebRTC
  and DNS look-ups as ways out, which a policy does not always close. An editor can still send sets as fast as
  it likes; the Studio coalesces them like a knob held.

**What a `wvui` editor's code can do.** The ones the Studio carries are its own and run in the page. One from a package
or from the data folder may be anyone's:

- **It reaches the table and nothing else.** WebAssembly has no way out but its imports, and those are the functions of
  `wvui.h`: draw, read and set the block's parameters, ask its status. The page checks every number.
- **It runs in a worker** (`lib/wvuiApart.ts`, `lib/wvui.worker.ts`), because it could still never return. The worker
  keeps the editor's things and draws them, and sends pictures and what the editor asked for, put together so that a
  flood of calls is one message. The page asks after it every second. After three questions with no answer, about four
  seconds, it ends the worker and says so; the block has its knobs. An editor that hangs while it opens has eight.
- **Why a worker and not a frame:** in the packaged Studio's window on Linux (Qt WebEngine) a frame in an endless loop
  stops the page as well. In WebView2 it does not. A worker stopped neither.
- **Measured** with `studio/tests/check_screens.py`, in a real window on Windows and on Linux: thirteen editors that do
  harm (`tests/screens/hostile.c`) never kept the page waiting more than 22 ms
  (81 ms with other checks running, where one that does none waited 60), and the seven that the Studio carries
  draw the same in the worker as in the page. macOS was not measured, and there an editor from a package is not run.

**Pattern Tremolo's** is the first `web` editor (`studio/ui/editors/pattern-tremolo`): the three rows of a sequencer over the
block's other knobs.

- **Steps:** a click on a number sets how many are played; the others stay, dimmed.
- **Level:** a bar a step, drawn with the pointer (a drag across the bars draws them all; the wheel and the
  arrows step one). A step's pulses show in its bar at their Duty, the bars stand where Swing puts them, what
  Depth leaves of the sound shows behind them, and the line is the gain over one time around. With Ping Pong the
  two sides have two shades. The step and the pulse that play are lit while the pedal says where it is.
- **Pattern:** a step's pattern from a list of the nine (or the wheel over it).
- **The sums** are the block's header's written again in JavaScript (`src/pattern.js`), and the status is read by
  its bytes: `tools/check_pattern_tremolo_web.py` holds the two together.

## Memory

The firmware's ITCM was nearly full (5.6 KB left) when these blocks and the modulators came in. The code the audio
interrupt never runs moved to SDRAM with the screens' pragma (`platform/sdram_code.h`): the editor protocol
(`editor/*.c`), waveod's preset format and control-table conversion, the library writer, the modulator routes.
That left 66 KB of ITCM. The OCRAM's `.bss` was full too (20 bytes left): the buffers only the main loop uses
moved to SDRAM (`SDRAM_BSS`, `platform/sdram.h`), the editor protocol's 96 KB of link and server buffers first, then
the rig, the screens' state, the tuner and the preset store's work buffers. The `.bss` went from 216 KB to 80 KB
(136 KB free); what stays is what the interrupts use.

## Verification

- `tests/test_blocks.c` (host):
  - every built-in's descriptor: ids, knobs not shared, defaults in range, one option per value;
  - Stereo Util's matrix: swap, polarity, gain, width, balance, bypass, the ramp;
  - Gate SC: opens with a loud key, closes with a quiet one, its range, keyed by the chain, bypassed;
    `tests/test_gate_sc.c` has the rest of it: the block against the gate's sums without the status, sample for
    sample, over nine settings (a key that is not the signal, short notes, rests, knobs out of range, no input
    to key from), each also bypassed in its middle; the closing level 6 dB under the Threshold and the Hold; and
    the status (a point every 512 frames, the level of one sample, open inside a point, the key that is chosen,
    a late look, the Range of silence, bypass, no more bytes than asked for);
  - Comp SC: -6 dB at 4:1 over -20 dB gives 10.5 dB of reduction, unity below the knee, mix 0 = dry, keyed by a
    quiet input only the makeup, bypassed;
  - Auto Swell: no dip on loading, the depth in silence, a note out of silence at 0.125 half way along Log,
    unity after the attack, a steady low E never re-triggering, a new pick over a ringing note swelling again
    (Every Note) or not (After Silence), Depth -20 dB with Linear, Sync 1/4 at 120 BPM, bypass; a pick over a
    ringing note: nothing of it in the 3 ms after it leaves the line, the duck no steeper than the ringing sine;
  - FX Loop, SND, RTN: send x level, the Mix curve, Return Phase, bypass (dry, nothing sent), a knob ramping
    over one block;
  - the catalog: the built-ins after the library's entries, resolved by id, their parameters' text, a Cab
    item with its engine block and without it, the FX Loop / SND / RTN entries run by their replacement block;
  - a missing id kept, an unknown id of the original's still falling back;
  - a library image as packed: options, unit, CRC, a changed byte refused;
  - CRC-32 against the standard check value.
- `tools/check_blocks.py FW.bin --wvlib LIB.bin`: the whole firmware in the emulator, presets stored and
  loaded over USB like the Studio. The reference is a preset without blocks (01A's stock modules keep state
  across loads, so 01A never plays the same twice):

  | case | result |
  |---|---|
  | Stereo Util, gain -6 dB, Invert L | -134 dB from the expected output (+1.4 k instructions per block) |
  | two instances: balance R50, then Swap | L bit for bit, R -158 dB |
  | the block off | the reference, bit for bit |
  | installed over USB while its preset is the edited one | read back byte for byte; the preset plays it without a reload |
  | the module against the built-in, both cases | bit for bit (the module: 35.6 k against 35.9 k instructions) |
  | removed (an empty library), or an id nothing has | MISSING, kept in the preset with its knobs, the signal passes |
  | 01A + Stereo Util | +1.3 k instructions per block |

- The Cab / IR engine on the interface: `tools/check_spill.py` (01A, with its cab) gives the same three WAV
  files as before the move, sample for sample.
- The models screen and the edit screen in the simulator (VOL › Utility › Stereo Util, "0.0 dB", "Center",
  "100%", "Normal", "Stereo"); the Studio's Effects tab against the emulated pedal.
- Editors for the Studio:
  - `studio/tests/test_editors.py`: the door (a call with the key, and without it in ten ways; 42 names a frame
    could ask pywebview for, none giving the key or the Api) and the editors' folder (manifests that do not
    read, a file outside the folder, a file too big);
  - `studio/tests/check_editor_frame.py`: an editor written to do harm, in a real window (see above);
  - `studio/tests/check_screens.py`: the pedal's editors in a worker, in a real window (see above);
  - `node tests/webframe.mjs`: the page's end of the port against any message;
  - `tools/check_pattern_tremolo_web.py`: Pattern Tremolo's JavaScript against the block's header, 418 sets of
    knobs at 1024 points each, the parameters' places and a status byte by byte;
  - by hand, in the Studio's window on the emulated pedal: Pattern Tremolo's editor against the pedal's own on
    the same block, the values read back from the pedal, the kit's template from the data folder, a `wvui`
    editor from the data folder, an editor for a later interface (not offered), one that leaves its frame
    (ended).
- Not on the pedal yet: see docs/verification.md, "Effect blocks on the pedal".
