"""A Clone capture file (.tone, .clo) stored in a Clone slot for the long IR 2 Clone (docs/clone_import.md).

The file is the original Clone's own capture format (blocks/clone/clone.c's header, 0x2288 bytes): "HTSI" (made by
another unit's capture) or "VTSI" (the original's PC editor, tools/clonefit). The slot gets it marked "WVCL"
(blocks/clone/clone_long.h), so waveod plays it on clone_long_block, which keeps IR 2 up to 1920 taps where the
original's Clone module keeps 1024 (on the original firmware such a slot plays as one of its own captures):

- the data rewritten as IR 1 then IR 2; a slot keeps 0x2000 bytes, so IR 2 keeps 2014 - IR 1 taps (1886 after the
  usual 128), its last FADE ones faded out with half a cosine when that cuts it;
- an "HTSI" capture brought to the pedal's levels: its unit's samples have a full scale of 5.031 and its Clone
  block drives the model x 1.8393 and takes x 0.5437 out at Gain 50; the pedal's chain has a full scale of 2.19 and
  its Clone drives x 1 at Gain 50. Assuming both units' inputs reach full scale at the same voltage, the model sees
  x IN_GAIN of the chain's samples and gives back x OUT_GAIN: IR 1 (before the saturation) and IR 2 (after it) take
  them, so Gain 50 plays the capture as its unit does. The two together are 1.0 (the same level clean); what moves
  is the saturation's drive (+12.5 dB);
- the header kept (the model's two IIRs, the saturation), its CRC-16 (Modbus, 0x0c..end, big-endian at 8) made again.
"""
import math
import os
import struct

from waveod_studio.i18n import tr

SIZE = 0x2288                                   # a capture file
STORED = 0x2000                                 # what a Clone slot keeps of it
DATA = 0x88                                     # the floats' start
ROOM1, ROOM2 = 256, 1920                        # what clone_long_block keeps of IR 1 / IR 2
FADE = 16                                       # taps faded out where a slot cuts IR 2 (64 cost 3 dB more)
MAGIC_LONG = b'WVCL'
KNOWN = (b'HTSI', b'VTSI', MAGIC_LONG)

ITS_FS, ITS_IN, ITS_OUT = 5.031, 1.8393, 0.5437  # an "HTSI" capture's unit (module docstring)
CHAIN_FS = 2.19                                  # the pedal's chain (engine/nam_block.c ADC_TO_NAM)
IN_GAIN = ITS_IN * ITS_FS / CHAIN_FS
OUT_GAIN = ITS_OUT * CHAIN_FS / ITS_FS


def crc16(b):
    c = 0xFFFF
    for x in b:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c


def is_capture(data):
    """whether bytes look like a capture of the original Clone's format (its header, both IRs there)"""
    if len(data) < DATA or data[:4] not in KNOWN or data[0x12] or data[0x13]:
        return False
    off1, len1, off2, len2 = struct.unpack_from('<iIiI', data, 0x78)
    n = (max(len(data), SIZE) - DATA) // 4
    return 0 < len1 and 0 < len2 and 0 <= off1 and off1 + len1 <= n and 0 <= off2 and off2 + len2 <= n


def _parts(data):
    raw = bytes(data[:SIZE]).ljust(SIZE, b'\0')
    off1, len1, off2, len2 = struct.unpack_from('<iIiI', raw, 0x78)
    fl = struct.unpack_from('<%df' % ((SIZE - DATA) // 4), raw, DATA)
    return raw, list(fl[off1:off1 + len1]), list(fl[off2:off2 + len2])


def info(data):
    """what a capture holds: dict(ir1, ir2 (taps in the file), kept (IR 2's taps a slot keeps), levels (True: brought
    to the pedal's levels, an "HTSI" capture), cab (IR 2 is a whole cabinet's: longer than 512 taps))"""
    _, ir1, ir2 = _parts(data)
    kept = min(len(ir2), ROOM2, (STORED - DATA) // 4 - len(ir1))
    return dict(ir1=len(ir1), ir2=len(ir2), kept=kept, levels=data[:4] == b'HTSI', cab=len(ir2) > 512)


def slot_data(data):
    """the 0x2000 bytes a Clone slot gets for capture `data` (raises ValueError when it is not one, or its IR 1 is
    longer than clone_long_block keeps)"""
    if not is_capture(data):
        raise ValueError('not a capture')
    raw, ir1, ir2 = _parts(data)
    if len(ir1) > ROOM1:
        raise ValueError('IR 1 of %d taps (at most %d)' % (len(ir1), ROOM1))
    kept, cut = info(data)['kept'], len(ir2)
    if data[:4] == b'HTSI':
        ir1 = [v * IN_GAIN for v in ir1]
        ir2 = [v * OUT_GAIN for v in ir2]
    ir2 = ir2[:kept]
    if kept < cut:
        n = min(FADE, kept)
        for i in range(n):
            ir2[kept - n + i] *= 0.5 * (1.0 + math.cos(math.pi * (i + 1) / (n + 1)))
    out = bytearray(SIZE)
    out[:DATA] = raw[:DATA]
    out[:4] = MAGIC_LONG
    struct.pack_into('<iIiI', out, 0x78, 0, len(ir1), len(ir1), len(ir2))
    struct.pack_into('<%df' % (len(ir1) + len(ir2)), out, DATA, *(ir1 + ir2))
    c = crc16(out[0x0c:])
    out[8:12] = bytes((c >> 8, c & 0xff, 0, 0))
    return bytes(out[:STORED])


def load(path):
    """a capture file's bytes, checked (RuntimeError with a message for the user when it is not one)"""
    try:
        data = open(path, 'rb').read(SIZE + 1)
    except OSError as e:
        raise RuntimeError(tr('py.file_unusable', file=os.path.basename(path), error=e)) from None
    if not is_capture(data):
        raise RuntimeError(tr('py.clonecap_not', file=os.path.basename(path)))
    if info(data)['ir1'] > ROOM1:
        raise RuntimeError(tr('py.clonecap_ir1', file=os.path.basename(path), n=info(data)['ir1']))
    return data


def default_name(path):
    return os.path.splitext(os.path.basename(path))[0][:16]
