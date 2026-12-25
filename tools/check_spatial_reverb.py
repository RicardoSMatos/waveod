"""Spatial Reverb (src/blocks/spatial_reverb.c) as an ARM module against its PC build, and what it does measured.

    python tools/check_spatial_reverb.py [--count 40] [--only 1,2,...]

1. the module in the ARM emulator = the PC build, sample for sample: rooms held, and a room changed while it plays
2. the early reflections: an impulse's echoes against the times and levels the geometry gives (worked out here
   again, from the room alone)
3. the decay: the time an impulse takes to fall 60 dB (below 500 Hz) against Sabine's, and no room's tail grows
4. a room changed while it plays: the largest step between two samples against the same sound in a room at rest
5. instructions a block in the ARM emulator: at rest, with the taps sliding, with a knob moved every block, and the
   Reverb at Quality High beside it
"""
import argparse
import math
import os
import subprocess
import sys

import numpy as np
from scipy import signal

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import wvbuild  # noqa: E402

OUT = os.path.join(ROOT, 'out', 'spatial_reverb')
FS, FRAMES = 44100, 64
NAMES = ['width', 'depth', 'walls', 'mix', 'sx', 'sy', 'lx', 'ly', 'points', 'p1x', 'p1y', 'p2x', 'p2y', 'p3x', 'p3y']
DEF = dict(width=12, depth=8, walls=25, mix=30, sx=20, sy=50, lx=70, ly=50, points=50, p1x=45, p1y=12, p2x=35,
           p2y=88, p3x=93, p3y=60)


def room(**kw):
    d = dict(DEF)
    d.update(kw)
    return d


def knobs(d):
    return [str(float(d[n])) for n in NAMES]


def moves(plan):
    """{block: {name: value}} as WVFX_KNOBS_AT"""
    return ';'.join('%d:%s' % (b, ','.join('%d=%g' % (NAMES.index(n), v) for n, v in sorted(s.items())))
                    for b, s in sorted(plan.items()))


def run(exe, x, d, env=None, tag='t', arm=False, count=0):
    """mono x into both channels: left and right out (and the emulator's report)"""
    a, b = os.path.join(OUT, tag + '_in.f32'), os.path.join(OUT, tag + ('_arm.f32' if arm else '_out.f32'))
    np.repeat(np.asarray(x, dtype='<f4'), 2).tofile(a)
    e = dict(os.environ)
    e.update(env or {})
    cmd = [exe, a, b] + knobs(d)
    if arm:
        cmd = [sys.executable, os.path.join(HERE, 'wvfx_emu.py')] + cmd + (
            ['--count', str(count), '--profile'] if count else [])
    r = subprocess.run(cmd, check=True, env=e, capture_output=True, text=True)
    y = np.fromfile(b, dtype='<f4')
    return y[0::2], y[1::2], r.stdout


def blocks(seconds):
    return int(seconds * FS) // FRAMES


def notes(seconds, db=-12.0):
    """two notes a fifth apart, plucked again every 0.4 s"""
    n = blocks(seconds) * FRAMES
    t = np.arange(n) / FS
    since = np.mod(t, 0.4)
    env = np.exp(-3.0 * since) * (1 - np.exp(-since / 0.003)) * np.minimum(1.0, (0.4 - since) / 0.003)
    return 10 ** (db / 20) * env * 0.5 * (np.sin(2 * np.pi * 220.0 * t) + np.sin(2 * np.pi * 330.0 * t))


def noise(seconds, db=-12.0, seed=1):
    n = blocks(seconds) * FRAMES
    return 10 ** (db / 20) * np.random.default_rng(seed).uniform(-1, 1, n)


# ---------------------------------------------------------------- the room, worked out again

def geometry(d):
    """the room's reflections (ms after the direct sound and gain, per microphone), its decay time and its size"""
    w, dp = d['width'], d['depth']
    absorb = 0.03 + 0.0057 * d['walls']
    at = lambda v, size: (0.05 + 0.9 * v / 100.0) * size
    sx, sy, lx, ly = at(d['sx'], w), at(d['sy'], dp), at(d['lx'], w), at(d['ly'], dp)
    h = min(max(0.45 * math.sqrt(w * dp), 2.4), 9.0)
    vol, area = w * dp * h, 2 * (w * dp + w * h + dp * h)
    rt = min(max(0.161 * vol / (absorb * area), 0.1), 20.0)
    direct = math.hypot(sx - lx, sy - ly)
    fx, fy = ((sx - lx) / direct, (sy - ly) / direct) if direct > 0.05 else (0.0, -1.0)
    direct = max(direct, 0.5)
    px, py = -fy, fx
    ref, wall = 0.4 * math.hypot(w, dp), math.sqrt(1 - absorb)
    images = [(-sx, sy, 0, 0, wall), (2 * w - sx, sy, 0, 0, wall), (sx, -sy, 0, 0, wall), (sx, 2 * dp - sy, 0, 0, wall),
              (sx, sy, 0, 2.4, 0.7)]
    for i in range(3):
        qx, qy = at(d['p%dx' % (i + 1)], w), at(d['p%dy' % (i + 1)], dp)
        images.append((qx, qy, math.hypot(sx - qx, sy - qy), 0, wall * 2 * d['points'] / 100.0))
    taps = []
    for ix, iy, more, lift, refl in images:
        ears = []
        for side in (-0.085, 0.085):
            ex, ey = lx + side * px, ly + side * py
            leg = math.hypot(ix - ex, iy - ey)
            ux, uy = ((ix - ex) / leg, (iy - ey) / leg) if leg > 0.01 else (fx, fy)
            path = math.hypot(leg, lift) + more
            turn = 0.81915204 if side > 0 else -0.81915204
            ax, ay = 0.57357644 * fx + turn * px, 0.57357644 * fy + turn * py
            gain = min(ref / max(path, 0.5), 1.5) * refl * 0.5 * (1 + ux * ax + uy * ay)
            ears.append((max(path - direct, 0.0) * 1000.0 / 343.0, gain))
        taps.append(ears)
    size = (4 * vol / area) / (4 * 12 * 8 * 0.45 * math.sqrt(96) / (2 * (96 + 20 * 0.45 * math.sqrt(96))))
    return taps, rt, size, min(max(direct / ref, 0.3), 1.5)


# ---------------------------------------------------------------- the checks

def same(exe, elf):
    bad = 0
    x = noise(0.25) * (np.arange(blocks(0.25) * FRAMES) < 6000)
    cases = [('default', room(), None),
             ('small, hard walls', room(width=2, depth=2, walls=0, mix=100, sx=0, sy=0, lx=100, ly=100), None),
             ('large, soft walls', room(width=40, depth=30, walls=100, mix=60, p1x=0, p1y=0, p3x=100, p3y=100), None),
             ('points off', room(points=0, mix=100), None),
             ('changed while it plays', room(mix=100), {
                 20: dict(p1x=60, p1y=10), 40: dict(sx=80), 60: dict(width=14), 64: dict(depth=20), 90: dict(walls=70),
                 110: dict(lx=10, ly=30, mix=40), 150: dict(width=3, depth=4)})]
    for name, d, plan in cases:
        env = {'WVFX_KNOBS_AT': moves(plan)} if plan else None
        xx = x if not plan else np.concatenate([x, x, x])[:blocks(0.6) * FRAMES]
        pl, pr, _ = run(exe, xx, d, env, 'same')
        al, ar, _ = run(elf, xx, d, env, 'same', arm=True)
        diff = max(np.max(np.abs(pl - al)), np.max(np.abs(pr - ar)))
        peak = max(np.max(np.abs(pl)), np.max(np.abs(pr)))
        ok = diff == 0.0 and peak > 1e-3
        bad += not ok
        print('  %-24s largest difference %g (output peak %.3f)  %s' % (name, diff, peak, 'ok' if ok else 'FAIL'))
    return bad


def early(exe):
    bad = 0
    t0 = blocks(0.5) * FRAMES
    x = np.zeros(blocks(1.0) * FRAMES)
    x[t0] = 0.5
    for name, d in [('default', room(mix=100, walls=100)),
                    ('corner to corner', room(mix=100, walls=100, sx=10, sy=10, lx=85, ly=90, points=100)),
                    ('points near', room(mix=100, walls=100, width=14, depth=9, p1x=40, p1y=40, p2x=62, p2y=30,
                                         p3x=50, p3y=60, sx=30, lx=70, sy=50, ly=50))]:
        taps, _, size, _ = geometry(d)
        tail = t0 + 16 + int(1277 * size * 0.91875) - 8          # the first line's return: the reverb starts
        out = run(exe, x, d, None, 'early')
        worst_t, ratios, seen = 0, [], 0
        for e in range(2):
            y = np.abs(out[e])
            times = [int(tp[e][0] * FS / 1000.0 + 0.5) for tp in taps]
            for i, tp in enumerate(taps):
                at = t0 + 16 + times[i] + 1                 # the High Cut's one-pole peaks a frame late
                alone = all(abs(times[i] - times[j]) > 6 for j in range(len(taps)) if j != i)
                if not alone or at + 3 >= tail or tp[e][1] < 0.2:
                    continue
                got = at - 3 + int(np.argmax(y[at - 3:at + 4]))
                worst_t = max(worst_t, abs(got - at))
                ratios.append(y[got] / tp[e][1])
                seen += 1
        r = np.array(ratios)
        spread = 20 * math.log10(r.max() / r.min()) if len(r) else 99.0
        ok = seen >= 4 and worst_t == 0 and spread < 2.0
        bad += not ok
        print('  %-18s %2d echoes before the reverb: time off by %d frames, levels within %.2f dB of the '
              "geometry's  %s" % (name, seen, worst_t, spread, 'ok' if ok else 'FAIL'))
    return bad


def decay_time(y, lo_db=-5.0, hi_db=-35.0):
    """the time to fall 60 dB, from the fall between lo_db and hi_db of what is left of the energy"""
    e = signal.sosfilt(signal.butter(4, 500.0, fs=FS, output='sos'), y) ** 2
    left = np.cumsum(e[::-1])[::-1]
    db = 10 * np.log10(left / left[0] + 1e-30)
    a, b = int(np.argmax(db < lo_db)), int(np.argmax(db < hi_db))
    return (b - a) / FS * 60.0 / (lo_db - hi_db)


def decay(exe):
    bad = 0
    for name, d in [('default 12 x 8 m', room(mix=100)),
                    ('4 x 5 m, soft', room(mix=100, width=4, depth=5, walls=60)),
                    ('15 x 20 m, hard', room(mix=100, width=15, depth=20, walls=10)),
                    ('40 x 30 m', room(mix=100, width=40, depth=30, walls=30)),
                    ('2 x 2 m, hard', room(mix=100, width=2, depth=2, walls=0)),
                    ('2 x 2 m, soft', room(mix=100, width=2, depth=2, walls=100)),
                    ('40 x 30 m, hard', room(mix=100, width=40, depth=30, walls=0))]:
        _, rt, _, _ = geometry(d)
        n = blocks(0.5 + max(2.5 * rt, 1.5)) * FRAMES
        x = np.zeros(n)
        t0 = blocks(0.4) * FRAMES
        x[t0] = 0.5
        yl, yr, _ = run(exe, x, d, None, 'decay')
        got = decay_time(yl[t0:].astype(np.float64))
        # no window of 0.25 s louder than the one before it, once the early reflections are over
        win = int(0.25 * FS)
        e = [float(np.sum(yl[i:i + win].astype(np.float64) ** 2) + np.sum(yr[i:i + win].astype(np.float64) ** 2))
             for i in range(t0 + win, n - win, win)]
        grows = max((10 * math.log10((e[i + 1] + 1e-30) / (e[i] + 1e-30)) for i in range(len(e) - 1)), default=0.0)
        ok = abs(got / rt - 1) < (0.15 if rt > 0.2 else 0.3) and grows < 0.1 and np.all(np.isfinite(yl))
        bad += not ok
        print('  %-18s Sabine %6.2f s, measured %6.2f s (%+.0f %%); a window against the one before: at most '
              '%+.2f dB  %s' % (name, rt, got, 100 * (got / rt - 1), grows, 'ok' if ok else 'FAIL'))
    return bad


def sweep(name, a, b, first, last, every=2):
    """the knob from a to b between two blocks, a step every `every` blocks"""
    n = (last - first) // every
    return {first + i * every: {name: round(a + (b - a) * (i + 1) / n, 2)} for i in range(n)}


def changes(exe):
    bad = 0
    x = notes(4.0)
    base = room(mix=100)

    def step_of(d, env=None):
        l, r, _ = run(exe, x, d, env, 'move')
        return max(np.max(np.abs(np.diff(l))), np.max(np.abs(np.diff(r)))), bool(np.all(np.isfinite(l)))

    b0, b1 = blocks(1.0), blocks(2.0)
    two = dict(sweep('p1x', 45, 95, b0, b1))
    for b, s in sweep('p1y', 12, 90, b0, b1).items():
        two[b].update(s)
    cases = [('a point dragged across', {}, two),
             ('the source across', {}, sweep('sx', 20, 100, b0, b1)),
             ('the listener side to side', {}, sweep('ly', 100, 0, b0, b1)),
             ('the listener past the source', {}, sweep('lx', 70, 0, b0, b1)),
             ('the points 0 to 100 %', dict(points=0), sweep('points', 0, 100, b0, b1)),
             ('walls 0 to 100 %', dict(walls=0), sweep('walls', 0, 100, b0, b1)),
             ('walls 10 to 90 % at once', dict(walls=10), {b0: dict(walls=90)}),
             ('walls 90 to 10 % at once', dict(walls=90), {b0: dict(walls=10)}),
             ('mix 100 to 0 %', {}, sweep('mix', 100, 0, b0, b1)),
             ('width 12 to 30 m at once', {}, {b0: dict(width=30)}),
             ('width 20 to 3 m at once', dict(width=20), {b0: dict(width=3)}),
             ('width and depth turned', {}, dict(list(sweep('width', 12, 35, b0, b1, 8).items()) +
                                                 [(b + 3, s) for b, s in sweep('depth', 8, 25, b0, b1, 8).items()])),
             ('points jumped (a preset)', {}, {b0: dict(p1x=95, p1y=5, p2x=5, p3y=10)}),
             ('all of it jumped (a scene)', {}, {b0: dict(sx=90, sy=10, lx=10, ly=90, p1x=5, p2y=5, walls=80)})]
    for name, start, plan in cases:
        d = dict(base)
        d.update(start)
        end = dict(d)
        for b in sorted(plan):
            end.update(plan[b])
        # the same notes in the room it starts as and in the room it ends as, both at rest
        rest = max(step_of(d)[0], step_of(end)[0])
        step, finite = step_of(d, {'WVFX_KNOBS_AT': moves(plan)})
        ok = step <= 1.5 * rest and finite
        bad += not ok
        print('  %-28s largest step %.4f, at rest %.4f (x %.2f)  %s' % (name, step, rest, step / rest,
                                                                         'ok' if ok else 'FAIL'))
    # bypassed and back: the tail rings on, the direct sound is whole
    bl = run(exe, x, room(), {'WVFX_BYPASS': '%d-%d' % (b0, b1)}, 'move')[0]
    il = run(exe, x, room(mix=0), None, 'move')[0]
    step, own = np.max(np.abs(np.diff(bl))), max(np.max(np.abs(np.diff(il))), step_of(room())[0])
    ok = step <= 1.5 * own
    bad += not ok
    print('  %-28s largest step %.4f, on %.4f  %s' % ('bypassed and back', step, own, 'ok' if ok else 'FAIL'))
    return bad

def cost(elf, reverb_elf, count):
    x = noise(count * FRAMES / FS + 0.01)
    line = lambda out: [ln for ln in out.splitlines() if ln.startswith('process:') or 'cycles' in ln]
    plans = [('at rest', None),
             ('the taps sliding', {1: dict(p1x=95, p1y=90, sx=90, ly=10)}),
             ('the walls moved every block', dict(sweep('walls', 0, 100, 1, count, 1))),
             ('a point moved every block', dict(sweep('p2x', 35, 95, 1, count, 1))),
             ('the size taken', {1: dict(width=30, depth=20)})]
    for name, plan in plans:
        _, _, out = run(elf, x, room(), {'WVFX_KNOBS_AT': moves(plan)} if plan else None, 'cost', arm=True, count=count)
        print('  %-26s %s' % (name, ' | '.join(line(out))))
    if reverb_elf:
        e = dict(os.environ)
        a, b = os.path.join(OUT, 'cost_in.f32'), os.path.join(OUT, 'cost_rv.f32')
        r = subprocess.run([sys.executable, os.path.join(HERE, 'wvfx_emu.py'), reverb_elf, a, b, '1', '1.07', '0', '30',
                            '0', '7750', '70', '2', '1', '--count', str(count), '--profile'], check=True, env=e,
                           capture_output=True, text=True)
        print('  %-26s %s' % ('Reverb, Room Medium, High', ' | '.join(line(r.stdout))))
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--count', type=int, default=40)
    ap.add_argument('--only', default='')
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    fx = os.path.join(ROOT, 'out', 'fx')
    elf, reverb_elf = os.path.join(fx, 'spatial_reverb.elf'), os.path.join(fx, 'reverb.elf')
    for src, out in (('spatial_reverb.c', elf), ('reverb.c', reverb_elf)):
        subprocess.run([sys.executable, os.path.join(HERE, 'wvfx.py'), 'build', os.path.join(ROOT, 'src', 'blocks', src),
                        '-o', out], check=True)
    exe = os.path.join(OUT, 'spatial_reverb_host.exe')
    wvbuild.host_compile(exe, [os.path.join(HERE, 'circuits', 'wvfx_host.c')],
                         ['-I', os.path.join(ROOT, 'src'), '-DWVFX_SRC="../../src/blocks/spatial_reverb.c"',
                          '-DWVFX_DESC=spatial_reverb_block'])
    only = set(a.only.split(',')) - {''}
    bad = 0
    for n, title, fn in (('1', 'ARM = PC', lambda: same(exe, elf)),
                         ('2', 'the early reflections', lambda: early(exe)),
                         ('3', 'the decay', lambda: decay(exe)),
                         ('4', 'a room changed while it plays', lambda: changes(exe)),
                         ('5', 'instructions a block', lambda: cost(elf, reverb_elf, a.count))):
        if only and n not in only:
            continue
        print('%s. %s' % (n, title))
        bad += fn()
    print('FAILED: %d' % bad if bad else 'all ok')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
