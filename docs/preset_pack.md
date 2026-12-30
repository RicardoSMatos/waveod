# Preset packs (.wvpack)

A preset pack carries one preset together with everything it needs to sound the same on another pedal: the NAM
and Clone captures of its Clone blocks, the user IRs of its User IR blocks and of their MIC B, and the effect
modules of waveod's library it uses. waveod Studio writes one from **Presets › Export…** (the save dialog offers
`.wvpack` first, `.wvp` for the preset alone) and reads one from **Import…**, which then shows where each thing
goes before anything is written. The command line does the same:

```sh
python -m waveod_studio pack-export 12B lead.wvpack
python -m waveod_studio pack-import lead.wvpack 03A --dry-run          # where everything would go
python -m waveod_studio pack-import lead.wvpack 03A [--install-modules]
```

The code is `studio/waveod_studio/pack.py`; `studio/tests/test_pack.py` checks it against a pedal made of Python
and, with `--emu FW.bin`, between two emulated pedals.

## The file

A zip:

| Path | Contents |
|---|---|
| `manifest.json` | format `waveod-preset-pack`, version 1, when, the firmware it came from, its factory cab count, the preset (name, the place it came from) and one entry per Clone slot, user IR and waveod effect the preset uses |
| `preset.wvp` | the preset in waveod's format (`src/fw/wv_preset.h`), as the pedal gave it |
| `clone/NN.bin` | a Clone slot's bytes: a NAM capture (`src/nam/capture.h`, 7620 bytes) or the original's capture (8192 bytes) |
| `ir/NN.bin` | a user IR slot's 4096 bytes |
| `modules/XXXXXXXX.elf` | a module of waveod's library (`tools/wvfx.py build`), named by its id |
| `modules/XXXXXXXX.wvfx` | the same module as an [effect package](wvfx_package.md) with its editors for waveod Studio, when there are any |

Each entry has its slot (or id), name, kind, the preset slots that use it, and the file's size and CRC-32. Factory
Clone captures, empty slots and effects the firmware has (`kind` `factory`, `empty`, `firmware`) are named, never
packed; an effect neither the pedal nor its library had is `missing`, and so is a module this Studio cannot read
(made for another version of the module format). Reading a pack checks the format, every
file's size and CRC, the preset's format and each module's descriptor and id; only the files the manifest names
are read.

## The modules' editors

The pedal does not keep a module's editors for waveod Studio (the one made for the Studio, and the pedal's own screen as
WebAssembly), so the pack takes them from the computer that writes it:

- **Written:** when the module says its `uid` and release, and the data folder has an editor that came in that same
  package (`editors/<uid>/`, `editors/<uid>.pedal/`), unchanged. The module's entry then has `package`, the path of a
  `.wvfx` made of the module and those editors, with the author, licence and description the package had, and without its preview. An editor
  somebody wrote or changed in the folder is not taken.
- **The `.elf` stays** beside it, and the pack's version is still 1: waveod Studio 0.6.0 ignores the field and reads the
  pack as before.
- **Read:** the package is checked as any `.wvfx`, and it must hold the same module as the `.elf`. One that is no good
  is left out, with the reason shown, and the module can still be installed.
- **The command line** writes packs without editors and keeps none.

## What a preset refers to

- A Clone or User IR block stores its item's id (`fw/catalog.h`): Clone slot n is `0x0F000000 + n`, user IR n
  the IR directory's id. The pack resolves both through the pedal's catalog, not by number.
- MIC B of a Cab or User IR block is knob 12 (`engine/cabir.h`): 0 Off, 1 Same Cab, then the factory cabs, then
  the user IRs. A value past the cabs names a user IR, which the pack takes too. Scene values of that knob count
  as well; the values a control link or a modulator gives it are not followed (they keep their numbers).
- A block of waveod's (`0x57......`) is packed when the pedal's catalog lists it as a module of the flash library
  (`kind` `module`); a built-in one or one the update file brings is `firmware`.

## Import

The plan (`pack.plan`, nothing written) puts each capture and IR:

1. where the same bytes already are (`reuse`): a NAM capture by its weights' CRC, flags, rate and loudness, an
   original capture or IR byte for byte;
2. else in a free slot (`write`), the one it had when that is free;
3. else nowhere until the user picks a slot (`pick`, which blocks the import). A slot the user picks that holds
   something else is `replace`; one picked for two things, or written while another thing reuses it, is
   `conflict`. `skip` leaves it out: the preset keeps its reference.

A factory capture is `factory` when the receiving pedal still has it in that slot (no file system entry), else
`changed`: the preset will play what the slot holds now. A module is installed only when the user ticks it
(`install`: it is native code from whoever made the pack); one with the same id and other code stays (`keep`)
unless the user asks for the pack's (`replace`); `no_room` when the library would not fit. A `keep` or `replace` item
says what the pack's would do (`fate`: [Installing over another block](wvfx_package.md#installing-over-another-block)),
so another author's effect with the same id is named instead of being called another version. Modules that differ only
in the note of their origin count as the same (`installed`).

A module that is installed brings its editor along, to this computer's data folder. When the pedal has the module
already, the editor is kept only if the user ticks **Keep its editor here**, and never over one of the same `uid` that is
there: whoever made the pack need not be who made the effect. A pack without the editor leaves the one that is there,
since its maker may just not have had it. An editor of the same `uid` made for another block is not written over
either. On macOS no editor is kept.

`pack.apply` makes the plan again against what the pedal holds at that moment and writes nothing when it blocks.
Otherwise it writes the library once (the modules asked for), then the captures and IRs that need a slot, then the
preset at the chosen place with its Clone and User IR ids, and MIC B values (scene values too), changed to the
slots the plan chose. Every other chunk of the preset is kept as it was.
