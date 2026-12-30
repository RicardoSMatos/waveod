"""A module with the note of its origin (.wvfx.release, docs/wvfx_package.md) in the ARM emulator: installed over USB as
the Studio does, the firmware lists it, runs it from the flash library and gives the output of the same module without
the note, bit for bit; and it is heard in a preset.

    python tools/check_origin.py out/FW.bin --elf FW.elf [block.c ...]      (Stereo Util when none is given)

Blocks that need ABI 2 need a firmware of protocol 31. Any firmware with the library's bench (protocol 11) will do."""
import argparse
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'studio'))
import check_blocks as cb                                   # noqa: E402
import check_editor as ce                                   # noqa: E402
from waveod_studio import bench, wvfxpkg, wvlib, wvpreset as WP     # noqa: E402
from waveod_studio.protocol import Pedal                    # noqa: E402

ROOT = os.path.dirname(HERE)
check = cb.check


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('fw')
    ap.add_argument('--elf', required=True)
    ap.add_argument('blocks', nargs='*', default=[os.path.join(ROOT, 'src', 'blocks', 'stereo_util.c')])
    a = ap.parse_args()
    plain = []
    with tempfile.TemporaryDirectory() as tmp:
        for k, src in enumerate(a.blocks):
            out = os.path.join(tmp, '%d.elf' % k)
            r = subprocess.run([sys.executable, os.path.join(HERE, 'wvfx.py'), 'build', src, '-o', out],
                               capture_output=True, text=True)
            if r.returncode:
                sys.exit(r.stdout + r.stderr)
            with open(out, 'rb') as f:
                plain.append(f.read())
    w = ce.Waveod(a.fw, a.elf)
    p = Pedal(transport=cb.Transport(w), timeout=60)
    play = cb.Player(w)
    info = p.info()
    print('     %s, protocol %d' % (info.get('version'), info['protocol']))
    base = cb.empty(p.get(0)[1])
    p.put(cb.EMPTY, base)
    ref = play.run(p, cb.EMPTY)[:2]

    def measure(elfs):
        lib = wvlib.Library()
        for e in elfs:
            wvlib.check_protocol(lib.add(e), info['protocol'])
        p.write_library(lib.pack())
        got = []
        for m in lib:
            at = next((i['index'] for i in p.catalog(m.menu) if i['id'] == m.id), None)
            if at is None:
                got.append(None)
                continue
            r = bench.measure(p, bench.SOURCE_CATALOG, m.menu, at, blocks=200, skip=0, timeout=600)
            got.append((r['status'], r['crc']))
        return lib, got

    _, without = measure(plain)
    lib, noted = measure([wvfxpkg.with_origin(e, 'waveod.block-%d' % k, '1.2.3') for k, e in enumerate(plain)])
    back = p.library()
    for k, m in enumerate(lib):
        check(wvfxpkg.origin(back.find(m.id).elf) == ('waveod.block-%d' % k, '1.2.3'), '%s: the pedal keeps its origin' % m.name)
        check(noted[k] is not None and noted[k][0] == 0 and noted[k] == without[k],
              '%s (ABI %d): runs from the library, the output of the one without the note (%s, %s)' % (
                  m.name, m.abi, noted[k], without[k]))
        # in a preset: a gain of -12 dB heard, or just that something is
        words = [0.0] * (1 + max(q['knob'] for q in m.params))
        for q in m.params:
            words[q['knob']] = -12.0 if q['name'] == 'Gain' and q['min'] <= -12 else q['default']
        pr = WP.Preset.decode(base)
        pr.chunks.append((WP.SLOT, struct.pack('<BBbhIB%df' % len(words), 0, 1, m.menu, 0, m.id, len(words), *words)))
        main_ = bytearray(pr.chunk(WP.MAIN))
        main_[6], main_[7] = 1, 0
        pr.set_chunk(WP.MAIN, main_)
        p.put(21 + k, pr.encode())
        l, r, _ = play.run(p, 21 + k)
        gain = max(map(abs, l)) / max(map(abs, ref[0]))
        check(abs(gain - 10 ** (-12 / 20)) < 0.002 if -12.0 in words else gain > 0.05 and list(l) != list(ref[0]),
              '%s: heard in a preset (peak %.3f of the input)' % (m.name, gain))
    if w.b.faults:
        check(False, 'FAULT: ' + '; '.join(w.b.faults))
    print('%d failed' % cb.failures)
    return 1 if cb.failures else 0


if __name__ == '__main__':
    sys.exit(main())