"""Graphic EQ (src/blocks/graphic_eq.c) as an ARM module against its PC build, and what it does measured.

    python tools/check_graphic_eq.py [--count 200]

1. the module in the ARM emulator = the PC build, sample for sample: sliders held, and moved while it plays
2. every slider at 0: the signal untouched, to the bit
3. the response (an impulse's spectrum) against the formula of blocks/graphic_eq.h, 20 Hz .. 20 kHz
4. what the sliders give together: a band alone, neighbours, all of them up
5. a boost and then the same cut: nothing
6. sliders moved while a low tone plays: the largest step between two samples, and what is heard over the tone
7. instructions a block in the ARM emulator
"""
import argparse
import os
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import wvbuild  # noqa: E402

OUT = os.path.join(ROOT, 'out', 'graphic_eq')
FS, FRAMES = 44100, 64
HZ = [100, 200, 400, 800, 1600, 3200, 6400]
Q = 0.9


def knobs(bands=(0,) * 7, level=0.0):
    return [str(float(v)) for v in list(bands) + [level]]


def formula(bands, f, warped=True):
    """the gain in dB at the frequencies f; warped: as the block's filters have it, else the analog one"""
    def t(hz):
        return np.tan(np.pi * np.asarray(hz, dtype=float) / FS) if warped else np.asarray(hz, dtype=float)
    n = np.zeros(len(f), complex)
    m = np.zeros(len(f), complex)
    for i, db in enumerate(bands):
        if db == 0:
            continue
        g = 10 ** (abs(db) / 20)
        s = 1j * t(f) / t(HZ[i])
        if i == 6:
            u = s / (s + np.sqrt(g))
        else:
            k = 1 / (Q * np.sqrt(g))
            u = s * k / (1 + s * s + s * k)
        if db > 0:
            n += (g - 1) * u
        else:
            m += (g - 1) * u
    return 20 * np.log10(np.abs((1 + n) / (1 + m)))


def write(path, left, right=None):
    x = np.empty(2 * len(left), dtype='<f4')
    x[0::2] = left
    x[1::2] = left if right is None else right
    x.tofile(path)


def run(exe, x, k, env=None, tag='t', right=None, both=False):
    """the PC build over x (both channels, or x and `right`): the left channel out (both: the two)"""
    a, b = os.path.join(OUT, tag + '_in.f32'), os.path.join(OUT, tag + '_out.f32')
    write(a, x, right)
    e = dict(os.environ)
    e.update(env or {})
    subprocess.run([exe, a, b] + k, check=True, env=e, capture_output=True)
    y = np.fromfile(b, dtype='<f4')
    return (y[0::2], y[1::2]) if both else y[0::2]


def run_arm(elf, x, k, env=None, count=0, tag='a', right=None):
    a, b = os.path.join(OUT, tag + '_in.f32'), os.path.join(OUT, tag + '_arm.f32')
    write(a, x, right)
    e = dict(os.environ)
    e.update(env or {})
    cmd = ([sys.executable, os.path.join(HERE, 'wvfx_emu.py'), elf, a, b] + k +
           (['--count', str(count), '--profile'] if count else []))
    r = subprocess.run(cmd, check=True, env=e, capture_output=True, text=True)
    y = np.fromfile(b, dtype='<f4')
    return y, r.stdout


def tone(hz, db, seconds):
    n = int(seconds * FS) // FRAMES * FRAMES
    return 10 ** (db / 20) * np.sin(2 * np.pi * hz * np.arange(n) / FS)


def measured(exe, bands, level=0.0, n=65536):
    x = np.zeros(n)
    x[0] = 0.5
    y = run(exe, x, knobs(bands, level)).astype(np.float64)
    f = np.fft.rfftfreq(n, 1 / FS)
    return f, 20 * np.log10(np.abs(np.fft.rfft(y)) / 0.5 + 1e-30)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--count', type=int, default=200)
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    src = os.path.join(ROOT, 'src', 'blocks', 'graphic_eq.c')
    elf = os.path.join(ROOT, 'out', 'fx', 'graphic_eq.elf')
    os.makedirs(os.path.dirname(elf), exist_ok=True)
    subprocess.run([sys.executable, os.path.join(HERE, 'wvfx.py'), 'build', src, '-o', elf], check=True)
    exe = os.path.join(OUT, 'graphic_eq_host.exe')
    wvbuild.host_compile(exe, [os.path.join(HERE, 'circuits', 'wvfx_host.c')],
                         ['-I', os.path.join(ROOT, 'src'), '-DWVFX_SRC="../../src/blocks/graphic_eq.c"',
                          '-DWVFX_DESC=graphic_eq_block'])
    bad = 0
    rng = np.random.default_rng(7)

    # 1. ARM = PC
    left = np.concatenate([tone(110, -12, 0.3), tone(1870, -9, 0.3), 0.2 * rng.standard_normal(FRAMES * 300),
                           np.zeros(FRAMES * 100)])
    right = np.concatenate([tone(247, -10, 0.3), 0.2 * rng.standard_normal(FRAMES * 300), tone(5200, -14, 0.3),
                            np.zeros(FRAMES * 100)])
    right = right[:len(left)]
    print('1. ARM = PC (tones and noise, the two channels different, %.1f s)' % (len(left) / FS))
    cases = [('every slider at 0', knobs(), None),
             ('a smile, level -3', knobs([9, 4.5, -3, -7.5, -3, 4.5, 9], -3), None),
             ('all up', knobs([15] * 7, 0), None),
             ('all down, level +15', knobs([-15] * 7, 15), None),
             ('one up, one down', knobs([12, -12, 12, -12, 12, -12, 12], 0), None),
             ('sliders moved while it plays', knobs([0, 6, 0, 0, -6, 0, 0], 0),
              {'WVFX_KNOBS_AT': '50:0=15,3=-15;120:0=-15,1=0,6=15;200:3=15,7=6;300:0=0,3=0,4=0,6=0,7=0',
               'WVFX_BYPASS': '380-430'})]
    # the same in both channels (one is computed for both), and the same, then different, then the same again
    third = len(left) // 3 // FRAMES * FRAMES
    mixed = left.copy()
    mixed[third:2 * third] = right[third:2 * third]
    moves = cases[-1][2]
    for name, k, env, r in ([c + (right,) for c in cases] +
                            [('one channel in two: a smile, level -3', cases[1][1], None, left),
                             ('one channel in two: one up, one down', cases[4][1], None, left),
                             ('one channel in two: sliders moved', cases[5][1], moves, left),
                             ('one in two, then two, then one', cases[4][1], None, mixed),
                             ('one in two, then two, then one: moved', cases[5][1], moves, mixed)]):
        pc = run(exe, left, k, env, right=r, both=True)
        arm, _ = run_arm(elf, left, k, env, right=r)
        d = float(max(np.max(np.abs(pc[0] - arm[0::2])), np.max(np.abs(pc[1] - arm[1::2]))))
        bad += d != 0.0
        print('   %-38s max difference %.3g%s' % (name, d, '' if d == 0.0 else '   <-- NOT the same'))
    one = run(exe, left, cases[4][1], None, right=left, both=True)
    two = run(exe, left, cases[4][1], None, right=right, both=True)
    d = float(np.max(np.abs(one[0] - two[0])))
    bad += d > 1e-6 or not np.array_equal(one[0], one[1])
    print('   one channel in two against the same left beside another right: at most %.2g apart; both outputs the same: %s'
          % (d, bool(np.array_equal(one[0], one[1]))))

    # 2. flat
    pc = run(exe, left, knobs(), right=right, both=True)
    same = bool(np.array_equal(pc[0], left.astype('<f4')) and np.array_equal(pc[1], right.astype('<f4')))
    bad += not same
    print('2. every slider at 0: the output is the input to the bit: %s' % same)

    # 3. the response against the formula
    print('3. response against the formula, 20 Hz .. 20 kHz (dB)')
    sets = [('100 Hz +15', [15, 0, 0, 0, 0, 0, 0]), ('800 Hz +15', [0, 0, 0, 15, 0, 0, 0]),
            ('800 Hz -15', [0, 0, 0, -15, 0, 0, 0]), ('3.2 kHz +6', [0, 0, 0, 0, 0, 6, 0]),
            ('6.4 kHz +15', [0, 0, 0, 0, 0, 0, 15]), ('6.4 kHz -15', [0, 0, 0, 0, 0, 0, -15]),
            ('all +15', [15] * 7), ('all -15', [-15] * 7), ('all +6', [6] * 7),
            ('alternate +-12', [12, -12, 12, -12, 12, -12, 12]), ('a smile', [9, 4.5, -3, -7.5, -3, 4.5, 9])]
    sets += [('random %d' % i, list(np.round(rng.uniform(-15, 15, 7) * 2) / 2)) for i in range(6)]
    curves = {}
    worst = 0.0
    for name, bands in sets:
        f, h = measured(exe, bands)
        ok = (f >= 20) & (f <= 20000)
        want = formula(bands, f[ok])
        err = float(np.max(np.abs(h[ok] - want)))
        worst = max(worst, err)
        curves[name] = (f, h)
        print('   %-16s largest error %.4f' % (name, err))
    bad += worst > 0.02
    f, h = measured(exe, [0] * 7, 6.0)
    print('   level +6: %.4f dB' % float(np.mean(h[(f > 100) & (f < 10000)])))
    for name in ('3.2 kHz +6', '6.4 kHz +15'):
        f, h = curves[name]
        ok = (f >= 20) & (f <= 16000)
        an = formula(dict(sets)[name], f[ok], warped=False)
        i = int(np.argmax(np.abs(h[ok] - an)))
        print('   %-16s against the analog curve: at most %.2f dB off up to 16 kHz (at %.0f Hz)' % (
            name, float(np.abs(h[ok] - an)[i]), f[ok][i]))

    # 4. together
    def at(name, hz):
        f, h = curves[name]
        return float(h[int(np.argmin(np.abs(f - hz)))])

    def span(name, lo, hi):
        f, h = curves[name]
        ok = (f >= lo) & (f <= hi)
        return float(h[ok].min()), float(h[ok].max())

    print('4. together (dB)')
    print('   800 Hz +15 alone: at 800 %.2f, at 400 %.2f, at 1.6 k %.2f, at 200 %.2f' % (
        at('800 Hz +15', 800), at('800 Hz +15', 400), at('800 Hz +15', 1600), at('800 Hz +15', 200)))
    print('   6.4 kHz +15 alone: at 3.2 k %.2f, at 6.4 k %.2f, at 12.8 k %.2f, at 20 k %.2f' % (
        at('6.4 kHz +15', 3200), at('6.4 kHz +15', 6400), at('6.4 kHz +15', 12800), at('6.4 kHz +15', 20000)))
    for name in ('all +15', 'all +6', 'alternate +-12'):
        print('   %-16s between 100 Hz and 3.2 kHz: %+.2f .. %+.2f; at the centres %s' % (
            (name,) + span(name, 100, 3200) + (' '.join('%+.1f' % at(name, c) for c in HZ),)))

    # 5. a boost then the same cut
    noise = 0.1 * rng.standard_normal(FRAMES * 600)
    for bands in ([15] * 7, [12, -9, 6, -3, 15, -15, 7.5]):
        y = run(exe, noise, knobs(bands), tag='b1')
        z = run(exe, y, knobs([-v for v in bands]), tag='b2')
        d = float(np.max(np.abs(z[FRAMES:] - noise[FRAMES:].astype('<f4'))))
        bad += d > 2e-4
        print('5. %s then the same cut: at most %.2g from the input (the noise: 0.1 RMS)' % (bands, d))

    # 6. moved while it plays
    t = tone(100, -6, 1.6)
    own = float(np.max(np.abs(np.diff(t))))
    print('6. a 100 Hz tone at -6 dB, the 100 Hz slider moved (its own largest step at rest, as loud as it gets: '
          'x 1 = %.4f at +15 dB)' % (own * 10 ** (15 / 20)))

    def hiss(y, lo, hi):
        """what is over 1 kHz between blocks lo and hi, dB against the tone"""
        seg = y[lo * FRAMES:hi * FRAMES].astype(np.float64)
        sp = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
        fr = np.fft.rfftfreq(len(seg), 1 / FS)
        return 10 * np.log10(np.sum(sp[fr > 1000] ** 2) / np.sum(sp ** 2) + 1e-30)

    drag = ';'.join('%d:0=%g' % (200 + i, 15 - i) for i in range(31))       # 1 dB a block: 30 dB in 44 ms
    back = ';'.join('%d:0=%g' % (300 + i, -15 + 0.5 * i) for i in range(61))  # half a dB a block
    for name, start, env in (('at rest at +15', 15, {}),
                             ('0 -> +15 -> -15 -> 0 at once', 0, {'WVFX_KNOBS_AT': '200:0=15;300:0=-15;400:0=0'}),
                             ('dragged +15 -> -15 in 44 ms, back in 88', 15, {'WVFX_KNOBS_AT': drag + ';' + back}),
                             ('level 0 -> +15 -> -15 -> 0', 0, {'WVFX_KNOBS_AT': '200:7=15;300:7=-15;400:7=0'}),
                             ('bypass in and out at +15', 15, {'WVFX_BYPASS': '200-300'})):
        y = run(exe, t, knobs([start, 0, 0, 0, 0, 0, 0]), env, tag='m')
        step = float(np.max(np.abs(np.diff(y[FRAMES * 50:]))))
        ratio = step / (own * 10 ** (15 / 20))
        bad += ratio > 1.25
        print('   %-42s largest step x %.2f; over 1 kHz %6.1f dB' % (name, ratio, hiss(y, 190, 480)))

    # 7. instructions
    x = tone(220, -12, 0.6)
    drag = ';'.join('%d:%s' % (i, ','.join('%d=%g' % (b, 15 * np.sin(i / 7 + b)) for b in range(7))) for i in range(400))
    other = tone(331, -12, 0.6)
    for name, k, env, right in (('every slider at 0', knobs(), None, None),
                                ('one band', knobs([0, 0, 6, 0, 0, 0, 0]), None, None),
                                ('all the bands', knobs([6, -6, 6, -6, 6, -6, 6]), None, None),
                                ('all the bands, every one moving', knobs([6, -6, 6, -6, 6, -6, 6]),
                                 {'WVFX_KNOBS_AT': drag}, None),
                                ('all the bands, two different channels', knobs([6, -6, 6, -6, 6, -6, 6]), None, other),
                                ('all the bands, two different channels, every one moving',
                                 knobs([6, -6, 6, -6, 6, -6, 6]), {'WVFX_KNOBS_AT': drag}, other)):
        _, out = run_arm(elf, x, k, env, count=a.count, right=right)
        print('7. a block in the ARM emulator, %s:' % name)
        for line in out.strip().splitlines()[:4]:
            print('   ' + line)
    print('FAILED' if bad else 'ok')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
