"""Clone capture files into a Clone slot for the long IR 2 Clone (waveod_studio/clonecap.py, docs/clone_import.md).

    python tests/test_clonecap.py
"""
import math
import os
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))

from waveod_studio import clonecap as C   # noqa: E402

failed = 0


def check(cond, what):
    global failed
    print(('ok    ' if cond else 'FAIL  ') + what)
    failed += not cond


def capture(magic, len1, len2, off1=0, off2=None):
    """a capture of the original Clone's format: IR 1 tap i = i + 1, IR 2 tap i = 1000 + i"""
    off2 = len1 if off2 is None else off2
    b = bytearray(C.SIZE)
    b[:4] = magic
    struct.pack_into('<I', b, 4, C.SIZE)
    struct.pack_into('<10d', b, 0x18, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0)
    struct.pack_into('<4f', b, 0x68, 0.5, 0.4, 3.0, 4.0)
    struct.pack_into('<iIiI', b, 0x78, off1, len1, off2, len2)
    for i in range(len1):
        struct.pack_into('<f', b, C.DATA + 4 * (off1 + i), i + 1.0)
    for i in range(len2):
        if C.DATA + 4 * (off2 + i) < C.SIZE:        # a capture that claims more than the file holds: what fits
            struct.pack_into('<f', b, C.DATA + 4 * (off2 + i), 1000.0 + i)
    return bytes(b)


def floats(d, at, n):
    return struct.unpack_from('<%df' % n, d, C.DATA + 4 * at)


def main():
    # what is a capture
    check(C.is_capture(capture(b'HTSI', 128, 512)), 'HTSI with both IRs is a capture')
    check(C.is_capture(capture(b'VTSI', 128, 2048)), 'VTSI too')
    check(not C.is_capture(capture(b'RIFF', 128, 512)), 'another magic is not')
    check(not C.is_capture(capture(b'HTSI', 128, 0)), 'no IR 2: not a capture')
    bad = bytearray(capture(b'HTSI', 128, 512))
    bad[0x12] = 1
    check(not C.is_capture(bytes(bad)), '+0x12 not 0: not a capture (the original refuses it)')
    check(not C.is_capture(capture(b'HTSI', 128, 512, off2=2100)), 'IR 2 past the data: not a capture')

    # a capture without a cabinet: the whole IR 2 fits; HTSI's levels brought to the pedal's
    src = capture(b'HTSI', 128, 512)
    d = C.slot_data(src)
    check(len(d) == C.STORED and d[:4] == b'WVCL', 'the slot gets 0x2000 bytes marked WVCL')
    check(d[0x18:0x78] == src[0x18:0x78], 'the model (IIRs, saturation) as it was')
    check(struct.unpack_from('<iIiI', d, 0x78) == (0, 128, 128, 512), 'IR 1 at 0, IR 2 after it, both whole')
    ir1, ir2 = floats(d, 0, 128), floats(d, 128, 512)
    check(all(abs(ir1[i] - (i + 1) * C.IN_GAIN) <= 1e-5 * (i + 1) * C.IN_GAIN for i in range(128)),
          'IR 1 x IN_GAIN (%.4f)' % C.IN_GAIN)
    check(all(abs(ir2[i] - (1000 + i) * C.OUT_GAIN) <= 1e-4 * (1000 + i) for i in range(512)),
          'IR 2 x OUT_GAIN (%.4f)' % C.OUT_GAIN)
    check(abs(C.IN_GAIN * C.OUT_GAIN - 1) < 1e-3, 'the two gains together: the same level clean')
    full = bytearray(d).ljust(C.SIZE, b'\0')
    c = C.crc16(full[0x0c:])
    check(d[8:10] == bytes((c >> 8, c & 0xff)), 'the CRC-16 of 0x0c..end at 8, big-endian')
    info = C.info(src)
    check(info == dict(ir1=128, ir2=512, kept=512, levels=True, cab=False), 'info: %r' % info)

    # a VTSI capture (the original's editor, the pedal's own levels): IRs as they are
    d = C.slot_data(capture(b'VTSI', 128, 512))
    check(floats(d, 0, 2) == (1.0, 2.0) and floats(d, 128, 1) == (1000.0,), 'VTSI: IRs untouched')

    # with a cabinet: IR 2 of 2048, a slot keeps 1886, the last FADE faded out
    src = capture(b'VTSI', 128, 2048)
    d = C.slot_data(src)
    kept = (C.STORED - C.DATA) // 4 - 128
    check(struct.unpack_from('<iIiI', d, 0x78) == (0, 128, 128, kept) and kept == 1886, 'IR 2 cut to %d taps' % kept)
    ir2 = floats(d, 128, kept)
    check(ir2[:kept - C.FADE] == tuple(1000.0 + i for i in range(kept - C.FADE)), 'untouched before the fade')
    fade = [ir2[kept - C.FADE + i] / (1000.0 + kept - C.FADE + i) for i in range(C.FADE)]
    check(all(1 > a > b > 0 for a, b in zip(fade, fade[1:])) and fade[-1] < 0.01, 'then faded out to ~0')

    # IR 1 at an offset, IR 2 before it in the file: rewritten in order
    d = C.slot_data(capture(b'VTSI', 128, 300, off1=400, off2=10))
    check(floats(d, 0, 1) == (1.0,) and floats(d, 128, 1) == (1000.0,), 'IRs rewritten IR 1 then IR 2')

    # files
    tmp = tempfile.mkdtemp()
    p = os.path.join(tmp, 'Some Amp.tone')
    open(p, 'wb').write(capture(b'HTSI', 128, 512))
    check(C.load(p)[:4] == b'HTSI' and C.default_name(p) == 'Some Amp', 'a .tone loads; its name')
    open(p, 'wb').write(capture(b'HTSI', 300, 512))
    try:
        C.load(p)
        check(False, 'IR 1 longer than 256 is refused')
    except RuntimeError:
        check(True, 'IR 1 longer than 256 is refused')
    open(p, 'wb').write(b'not a capture' * 100)
    try:
        C.load(p)
        check(False, 'other bytes are refused')
    except RuntimeError:
        check(True, 'other bytes are refused')

    web(tmp)
    print('%d failed' % failed)
    return 1 if failed else 0


class FakePedal:
    """the Clone slots of a pedal made of Python: what write_capture writes, what clones() reads back"""

    def __init__(self):
        self.written = {}

    def write_clone(self, slot, name, data):
        self.written[slot] = (name, bytes(data))

    def clones(self):
        from waveod_studio import protocol as P
        return [dict(slot=i, kind=P.CLONE_LONG if i in self.written else P.CLONE_EMPTY, named=i in self.written,
                     name=self.written.get(i, ('Clone %d' % (i + 1),))[0]) for i in range(20)]


def web(tmp):
    """the NAM screen's calls (webapp.py): a .tone picked, previewed, written; no USB (no port search)"""
    from waveod_studio import i18n, webapp
    i18n.set_language('en')
    webapp.Api._watch = lambda self: None
    api = webapp.Api()
    api._pedal = FakePedal()
    p = os.path.join(tmp, 'With Cab.tone')
    open(p, 'wb').write(capture(b'HTSI', 128, 2048))
    api._ask_path = lambda save, types, kind, name='', many=False: p
    f = api.pick_nam()
    check(f['capture'] and f['name'] == 'With Cab' and (f['ir1'], f['ir2'], f['kept'], f['levels']) == (128, 2048, 1886, True)
          and not f['lite'], 'pick_nam: a .tone previewed as a capture (%d + %d taps, keeps %d)' % (f['ir1'], f['ir2'], f['kept']))
    slots = api.write_capture(13, f['path'], 'My Amp')
    name, data = api._pedal.written[13]
    check(name == 'My Amp' and data == C.slot_data(open(p, 'rb').read()), 'write_capture: slot 14 gets the slot bytes')
    check(slots[13]['kind_text'] == 'Clone capture, long IR', 'the slot reads back: %s' % slots[13]['kind_text'])
    bad = os.path.join(tmp, 'broken.clo')
    open(bad, 'wb').write(b'\0' * 100)
    api._ask_path = lambda save, types, kind, name='', many=False: bad
    try:
        api.pick_nam()
        check(False, 'a broken .clo is refused')
    except RuntimeError as e:
        check('not a Clone capture' in str(e), 'a broken .clo is refused: %s' % e)


if __name__ == '__main__':
    sys.exit(main())
