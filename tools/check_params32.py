"""32 knob words per block (docs/blocks.md) in the ARM emulator: a module of ABI 2 with 32 parameters
(tests/wide_block.c), built, installed and edited over USB the way waveod Studio does.

    python tools/check_params32.py out/FW.bin [--elf build/fw/waveod.elf]
    python tools/check_params32.py OLD.bin --elf OLD.elf --old      a firmware from before it: the module is refused
                                                                    without harm, a preset that uses it opens
"""
import argparse
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', 'studio'))
import check_blocks as cb                                   # noqa: E402
import check_editor as ce                                   # noqa: E402
from waveod_studio import bench, controls as C, favorites, wvlib, wvpreset as WP   # noqa: E402
from waveod_studio.protocol import (EDIT_PARAM, EDIT_PLACE, EDIT_SAVE, EDIT_SCENE, EDITED,  # noqa: E402
                                     Pedal)   # noqa: E402

ROOT = os.path.dirname(HERE)
ID, MENU_VOL = 0x570F7F20, 15
NAMES = ['Gain R' if k == 15 else 'Gain L' if k == 31 else 'Wide parameter %d' % k for k in range(32)]
DEFAULTS = [0.25 if k == 15 else 0.5 if k == 31 else float(k % 10) for k in range(32)]
check = cb.check


def build():
    out = os.path.join(ROOT, 'out', 'fx', 'wide_block.elf')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    r = subprocess.run([sys.executable, os.path.join(HERE, 'wvfx.py'), 'build',
                        os.path.join(ROOT, 'tests', 'wide_block.c'), '-o', out], capture_output=True, text=True)
    if r.returncode:
        sys.exit(r.stdout + r.stderr)
    return out


def chain_of(base, slots, more=()):
    """preset `base` (no blocks) with Wide Blocks: slots = [knob words], each stored as given"""
    pr = WP.Preset.decode(base)
    for slot, k in enumerate(slots):
        pr.chunks.append((WP.SLOT, struct.pack('<BBbhIB%df' % len(k), slot, 1, MENU_VOL, 0, ID, len(k), *k)))
    main = bytearray(pr.chunk(WP.MAIN))
    main[6] = len(slots)
    main[7:7 + len(slots)] = bytes(range(len(slots)))
    pr.set_chunk(WP.MAIN, main)
    for tag, body in more:
        pr.set_chunk(tag, body)
    return pr.encode()


def knobs_of(p, index, slot=0):
    return next(s for s in WP.Preset.decode(p.get(index)[1]).slots() if s.slot == slot).knobs


def gains(play, ref):
    """the block's gains as heard: left, right against the reference without blocks"""
    l, r, _ = play.now()
    return tuple(max(map(abs, x)) / max(map(abs, y)) for x, y in zip((l, r), ref))


def near(got, want):
    return all(abs(a - b) < 0.002 for a, b in zip(got, want))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('fw')
    ap.add_argument('--elf', default=os.path.join(ROOT, 'build', 'fw', 'waveod.elf'))
    ap.add_argument('--old', action='store_true')
    ap.add_argument('--block', metavar='ELF', help='tests/wide_block.c already built (else it is built here)')
    ap.add_argument('--part', choices=('edit', 'full', 'bench'), help='one of the three parts (they can run at the same '
                    'time); all of them otherwise')
    a = ap.parse_args()
    with open(a.block or build(), 'rb') as f:
        elf = f.read()
    m = wvlib.describe(elf)
    check(m.abi == 2 and [q['name'] for q in m.params] == NAMES, 'built: abi %d, %d parameters' % (m.abi, len(m.params)))
    lib = wvlib.Library()
    lib.add(elf)

    w = ce.Waveod(a.fw, a.elf)
    p = Pedal(transport=cb.Transport(w), timeout=60)
    play = cb.Player(w)
    proto = p.info()['protocol']
    base = cb.empty(p.get(0)[1])
    p.put(cb.EMPTY, base)
    ref = play.run(p, cb.EMPTY)[:2]

    # what a preset can hold past the 15th word: the values, a scene parameter, a link
    table = C.Table(links=[C.Link(C.EXP1A, C.ALL, C.PRESS, C.PARAM, 0, 31, C.LINEAR, 0, 0.0, 1.0),
                           C.Link(C.EXP1A, C.ALL, C.PRESS, C.PARAM, 0, 3, C.LINEAR, 0, 0.0, 9.0)])
    scenes = dict(active=0, scenes=[dict(name='', on={0: True}) for _ in range(4)],
                  params=[dict(slot=0, knob=15, values=[1.0, 0.75, 0.5, 0.0]), dict(slot=0, knob=4, values=[4.0, 1.0, 2.0, 3.0])])
    full = [float(k % 7) for k in range(32)]
    full[15], full[31] = 1.0, 0.75
    pr = WP.Preset.decode(chain_of(base, [full]))
    pr.set_scenes(scenes)
    new_form = pr.encode()
    pr.set_controls(table)
    linked = pr.encode()

    if a.old:
        check(proto < 31, 'the older firmware: protocol %d' % proto)
        p.put(21, linked)
        k = knobs_of(p, 21)
        got = WP.Preset.decode(p.get(21)[1])
        check(k == full[:15], 'a preset with 32 words: its first %d read' % len(k))
        check([(q['slot'], q['knob']) for q in got.scenes()['params']] == [(0, 4)], 'its scene parameter on word 4 kept, '
              'the one on 15 dropped')
        t = p.describe(21)[0]
        check([l.arg for l in t.links if l.action == C.PARAM] == [3], 'its link to word 3 kept, the one to 31 dropped')
        try:
            wvlib.check_protocol(m, proto)
            check(False, 'the Studio refuses the module')
        except wvlib.LibraryError as e:
            check(True, 'the Studio refuses the module: %s' % e)
        p.write_library(lib.pack())                 # put there all the same (a newer firmware's, gone back)
        got = play.run(p, 21)[:2]
        check(list(got[0]) == list(ref[0]) and list(got[1]) == list(ref[1]), 'the module there: it does not run, the '
              'signal passes')
        p.put(22, base)
        q, d = p.block(0), p.describe(21)[1]        # asked about what it has no words for
        check([x['name'] for x in q] == NAMES[:len(q)], 'its parameters told: %d by block, %d by describe' % (
            len(q), len(d[0].params) if d else 0))
        for k in (0, 14, 15, 30, 31):
            p.edit(EDIT_PARAM, 0, k, value=1.0)
        p.edit(EDIT_SAVE, 23)
        k = knobs_of(p, 23)
        same = [n for n in range(15) if k[n] == full[n]]    # (EXP 1, up at the start, is linked to word 3)
        check(len(k) == 15 and k[0] == k[14] == 1.0 and set(range(1, 14)) - {3} <= set(same),
              'its parameters turned, 16 and up too: words 0 and 14 change, no other does (%s)' % k)
        play.run(p, 22)
        check(p.info()['active'] == 22 and len(p.library()) == 1, 'and everything else goes on')
        if w.b.faults:
            check(False, 'FAULT: ' + '; '.join(w.b.faults))
        print('%d failed' % cb.failures)
        return 1 if cb.failures else 0

    check(proto >= 31, 'protocol %d' % proto)
    wvlib.check_protocol(m, proto)
    if a.part in (None, 'edit'):
        old = [5.0] * 15                                # as a firmware of 15 words stored it
        p.put(21, chain_of(base, [old]))
        check(knobs_of(p, 21) == old, 'not installed: the preset keeps its 15 words')
        p.put(22, chain_of(base, [full]))
        check(knobs_of(p, 22) == full, '... and its 32')
        p.write_library(lib.pack())
        check(knobs_of(p, 21) == old + DEFAULTS[15:], 'stored with 15 words: the others at the defaults, not 0')
        check(knobs_of(p, 22) == full, 'stored with 32: as they were')
        play.run(p, 21)
        got = gains(play, ref)
        check(near(got, (0.5, 0.25)), 'heard: words 31 and 15 are the gains (%.3f, %.3f)' % got)

        # the screens' and the Studio's edits
        q = p.block(0)
        check([x['name'] for x in q] == NAMES and [x['knob'] for x in q] == list(range(32)) and
              all(len(x['options']) == 10 for x in q if x['name'].startswith('Wide')), 'block: %d parameters, in parts' % len(q))
        p.edit(EDIT_PARAM, 0, 31, value=0.8)
        p.edit(EDIT_PARAM, 0, 15, value=0.4)
        p.edit(EDIT_PARAM, 0, 30, value=7.0)
        check(near(gains(play, ref), (0.8, 0.4)), 'edited while it plays')
        p.edit(EDIT_SAVE, 23)
        p.load(cb.EMPTY)
        play.run(p, 23)
        k = knobs_of(p, EDITED)
        check(near((k[31], k[15], k[30], k[0]), (0.8, 0.4, 7.0, 5.0)) and near(gains(play, ref), (0.8, 0.4)),
              'saved, another loaded, back: the same')

        p.put(24, new_form)                             # scenes: word 15 goes from 1 to 0.5 in scene 3
        p.load(24)
        check(near(gains(play, ref), (0.75, 1.0)), 'scene 1')
        p.edit(EDIT_SCENE, 2)
        check(near(gains(play, ref), (0.75, 0.5)), 'scene 3: a value per scene on word 15')
        p.put(25, linked)
        t = p.describe(25)[0]
        check(sorted(l.arg for l in t.links if l.action == C.PARAM) == [3, 31], 'a link to word 31 kept')

        rec = favorites.decode(p.favorite_of(0, 'WIDE'))
        check(len(rec['knobs']) == 32 and near((rec['knobs'][31]['value'], rec['knobs'][15]['value']), (0.75, 0.5)),
              'a favorite of it: %d words' % len(rec['knobs']))
        p.load(21)
        p.load(22)                                      # copied and pasted, as the Studio's clipboard does
        slot = p.apply_record(p.favorite_of(0, 'WIDE'), cell=5)
        check(slot != 0 and knobs_of(p, EDITED, slot) == full, 'pasted into an empty cell: the 32 values')
        p.load(21)
        r = p.edit(EDIT_PLACE, 5, MENU_VOL, 0)          # another effect beside it
        check(r['result'] >= 0 and len(knobs_of(p, EDITED, r['result'])) == 15, 'a block of 5 parameters: 15 words stored')
    else:
        p.write_library(lib.pack())

    if a.part in (None, 'full'):
        pr = WP.Preset.decode(chain_of(base, [full]))   # a modulator sweeping word 31, a quick knob on parameter 32
        mods = pr.mods()
        mods[0] = dict(WP.mod_default('lfo'), shape='triangle', rate=12.0)
        pr.set_mods(mods)
        pr.set_controls(C.Table(links=[C.Link(C.MOD1, C.ALL, C.PRESS, C.PARAM, 0, 31, C.LINEAR, 0, 0.0, 1.0)]))
        pr.set_chunk(WP.QK, bytes([0, 0xff, 0xff, 31, 0, 0]))
        p.put(28, pr.encode())
        l, r, _ = play.run(p, 28)
        spans = [[max(map(abs, x[k:k + 400])) for k in range(0, len(x) - 399, 400)] for x in (l, r)]    # 9 ms each
        check(max(spans[0]) > 3 * min(spans[0]) and max(spans[1]) < 1.05 * min(spans[1]),
              'a modulator on word 31: the left goes %.3f..%.3f, the right stays' % (min(spans[0]), max(spans[0])))
        check(WP.Preset.decode(p.get(28)[1]).chunk(WP.QK)[:4:3] == bytes([0, 31]), 'a quick knob on parameter 32 kept')

        p.put(26, chain_of(base, [full] * 12))
        _, blocks = p.describe(26)
        check(len(blocks) == 12 and all([x.name for x in b.params] == NAMES for b in blocks) and
              [b.slot for b in blocks] == list(range(12)), 'describe: 12 blocks of 32 parameters, in parts')
        p.load(26)
        check([len(k) for k in (knobs_of(p, EDITED, s) for s in range(12))] == [32] * 12 and
              knobs_of(p, EDITED, 11) == full, '12 blocks of 32 words loaded')
        p.edit(EDIT_SAVE, 27)
        check(knobs_of(p, 27, 11) == full, '... and saved')

    if a.part in (None, 'bench'):
        # the bench, in both forms
        p.load(cb.EMPTY)
        r = bench.measure(p, bench.SOURCE_ELF, MENU_VOL, 0, elf, DEFAULTS, blocks=20, skip=2, timeout=600)
        check(r['status'] == 0 and r['knobs'] == DEFAULTS and len(r['cycles']) == 20, 'bench: 32 words told')
        index = next(i['index'] for i in p.catalog(MENU_VOL) if i['id'] == ID)
        s = bench.measure(p, bench.SOURCE_CATALOG, MENU_VOL, index, blocks=20, skip=2, timeout=600)
        check(s['status'] == 0 and s['knobs'] == DEFAULTS[:15] and s['crc'] == r['crc'],
              'bench: none told (as an older Studio asks), the same output')
        from waveod_studio import webapp                # the Performance tab's call, with the module's file
        webapp.Api._watch = lambda self: None           # (no search for a pedal on this PC)
        api = webapp.Api()
        api._pedal, api._info = p, p.info()
        s = api.perf_bench(dict(kind='file', path=a.block or build()), dict(blocks=20, skip=2))
        check(s['status'] == 0 and s['name'] == 'Wide Block' and s['crc'] == r['crc'], "the Studio's Performance tab: the same")

    if w.b.faults:
        check(False, 'FAULT: ' + '; '.join(w.b.faults))
    print('%d failed' % cb.failures)
    return 1 if cb.failures else 0


if __name__ == '__main__':
    sys.exit(main())
