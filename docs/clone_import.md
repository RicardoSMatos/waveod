# Clone capture files in the Clone slots

waveod Studio's NAM screen also takes a Clone capture file (`.tone`, `.clo`): a capture of the original Clone's
own format, the Wiener-Hammerstein model `blocks/clone/clone.c` plays (a filter, a 4x oversampled saturation, a
filter; docs/stock_port.md "The Clone"). The same format comes from two places:

- **"VTSI"**: the original's PC editor and `tools/clonefit` (docs/clone_fit.md), at the pedal's levels;
- **"HTSI"**: the capture of another unit that uses the same model and file, made at that unit's levels.

The original keeps IR 2, the filter after the saturation, to 1024 taps (23 ms). A capture that includes a
cabinet has 2048. Its taps past 1024 hold -24 to -32 dB of the filter's energy, and the original drops them. So
the Studio stores the file marked for waveod's long IR 2 Clone, which keeps them.

## The long IR 2 Clone (`blocks/clone/clone.c` clone_long_block, `blocks/clone/clone_long.h`)

The long Clone is the same code as the port of the original's Clone. It differs only in room:

| | IR 1 | IR 2 |
|---|---|---|
| original's Clone | 16 partitions (1024 taps) | 1024 taps |
| long Clone | 4 partitions (256 taps) | 30 partitions (1920 taps) |

Partitions are 64 taps. A capture that fits both plays the same samples on both (`tests/test_clone.c`).

- **Selection:** the long Clone is an engine block, like the NAM one (docs/nam.md). `fw/catalog.c` picks it for a
  Clone item whose data starts with "WVCL".
- **Knobs:** the Clone entry's five knobs, as the original's: Gain, Volume, Bass, Middle, Treble.
- **On the original firmware:** it never reads the first 4 bytes, so such a slot plays there as one of its own
  captures, with IR 2 cut at 1024.

**Memory.** The state is 70 KB, in the state pool (OCRAM). The spectra of its partitions follow the state, so
each block takes only its own room.

**Code.** About 20 KB, which the ITCM does not have. The firmware links `clone_fw.c`, which puts the code and its
FFT tables in the SDRAM (cached). Built as a module (`tools/check_stock.py`) or on the PC, `clone.c` is compiled
alone.

**Cost.** On the pedal (`tools/bench.py CLN:#18`, a capture with IR 1 128 and IR 2 1886, 600 MHz): a median of
182060 cycles per 64-frame block (20.9 %), 190665 with `--cold` (21.9 %).

**Protocol 27.** `0x1F000010` reports such a slot as kind 5, "Clone capture, long IR".

## The slot (`studio/waveod_studio/clonecap.py`)

A slot keeps 0x2000 bytes: the 0x88-byte header and 2014 floats.

- **IRs:** IR 1 is written at 0 and IR 2 after it. IR 2 keeps `2014 - IR 1` taps: 1886 after the usual 128.
  - When that cuts it, its last 16 taps fade out over half a cosine. A longer fade only takes more of the tail
    away: 64 taps cost 3 dB more against the full capture.
  - On the four captures at hand, the taps cut hold -43 to -50 dB of IR 2's energy.
- **Header:** the model, the two IIRs and the saturation, is kept as it was. "WVCL" goes at 0, and the CRC-16
  (Modbus, 0x0c..0x2288, big-endian at 8) is made again.
- **Levels (HTSI only).** The HTSI unit's samples have a full scale of 5.031. At Gain 50 its Clone block drives
  the model x 1.8393 and takes x 0.5437 out. The pedal's chain has a full scale of 2.19 (`engine/nam_block.c`
  ADC_TO_NAM), and its Clone drives x 1 at Gain 50.
  - **The assumption:** both units' inputs reach full scale at the same voltage.
  - **What it gives:** the model has to see the chain's samples x 4.2254 and give back x 0.2367.
  - **Where they go:** IR 1, before the saturation, takes the first; IR 2, after it, takes the second. Both IRs are
    linear, so this is exact.
  - **The result:** the two together are 1.0, so a clean signal keeps its level and only the saturation's drive
    moves, by +12.5 dB. Gain 50 plays the capture as its unit did, if the assumption holds.
  - **Not measured:** the assumption has not been checked on the units themselves. Gain can make up for it.

## Checked

On the PC, with `clone.c` against a C translation of the other unit's model, the four capture files at hand
played on its full test signal (51 s: rising tone, noise, sweep, chirps):

| | without a cabinet (IR 2 512) | with a cabinet (IR 2 2048) |
|---|---|---|
| raw file on the original's Clone | -76.5, -78.5 dB | -19.9, -29.2 dB (IR 2 cut at 1024) |
| slot (`slot_data`) on the long Clone, against the other unit at the mapped levels | -76.8, -79.1 dB | -37.8, -44.6 dB |
| the same slot bytes on both | -76.8, -79.1 dB | -81.1, -81.1 dB |

The level was the same in every case. The error left with the same bytes on both is the float FFTs' and the sums'
order. So the with-cabinet error of the slot is all the slot's cut, which the long Clone itself does not add to.

Tests:

- `tests/test_clone.c`: which captures the long Clone takes; bit for bit with the original's port when IR 2 fits
  1024; a delta at tap 1500 comes out 1500 samples later, and the original's Clone drops it; tap 1919 plays and tap
  1920 is past its room.
- `studio/tests/test_clonecap.py`: the slot's layout, the level gains, the fade, the CRC, the files refused.
- `tools/check_clone_long.py FW.bin CAPTURE`: the whole firmware in the emulator.
  - The capture is written over USB as the Studio does. The slot reads back as kind 5.
  - A preset plays it on the long Clone, and the PC build replays the recorded calls bit for bit.
  - The same bytes marked as the original's stay on the original's module. The script also prints both costs.
- `tools/check_stock.py STOCK.bin clone --data CAPTURE`: the port of the original's Clone stays bit for bit with
  its module.

## Use

In waveod Studio, NAM screen:
1. Pick a slot.
2. Click "Write a capture…" and choose a `.tone` or `.clo` file.
3. The sheet shows the two filters' taps, how many the slot keeps and whether the levels are brought over.
4. Write it. The slot then reads "Clone capture, long IR".

A preset plays it with the Clone block, as any Clone slot.
