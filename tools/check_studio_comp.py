"""Studio Comp (src/blocks/studio_comp.c) as an ARM module against its PC build, and what it does measured.

    python tools/check_studio_comp.py [--di FILE.wav] [--count 200]

1. the module in the ARM emulator = the PC build, sample for sample (a guitar DI when given, else tone bursts)
2. the static curve: a steady tone's reduction against the formula, Peak and RMS
3. attack and release: the times a step up and a step down take, against the knobs
4. a low note: the distortion the release's ripple adds
5. bypass and a knob moved while it plays: the largest step between two samples
6. instructions a block in the ARM emulator
"""
import argparse
import os
import struct
import subprocess
import sys
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import wvbuild  # noqa: E402

OUT = os.path.join(ROOT, 'out', 'studio_comp')
FS, FRAMES = 44100, 64
NAMES = ['thr', 'ratio', 'knee', 'attack', 'release', 'auto_rel', 'makeup', 'auto_gain', 'mix', 'hpf', 'det', 'key']
DEF = dict(thr=-24, ratio=4, knee=6, attack=10, release=150, auto_rel=0, makeup=0, auto_gain=0, mix=100, hpf=20,
           det=0, key=1)


def knobs(**kw):
    d = dict(DEF)
    d.update(kw)
    return [str(float(d[n])) for n in NAMES]


def reduction(db, thr, ratio, knee):
    over, slope = db - thr, 1 - 1 / ratio
    if knee > 0 and -knee / 2 < over < knee / 2:
        return slope * (over + knee / 2) ** 2 / (2 * knee)
    return slope * over if over > 0 else 0.0


def write(path, mono):
    x = np.repeat(np.asarray(mono, dtype='<f4'), 2)
    x.tofile(path)


def run(exe, x, k, env=None, tag='t'):
    """the PC build over mono x (both channels): the left channel out"""
    a, b = os.path.join(OUT, tag + '_in.f32'), os.path.join(OUT, tag + '_out.f32')
    write(a, x)
    e = dict(os.environ)
    e.update(env or {})
    subprocess.run([exe, a, b] + k, check=True, env=e, capture_output=True)
    return np.fromfile(b, dtype='<f4')[0::2]


def run_arm(elf, x, k, env=None, count=0, tag='a'):
    a, b = os.path.join(OUT, tag + '_in.f32'), os.path.join(OUT, tag + '_arm.f32')
    write(a, x)
    e = dict(os.environ)
    e.update(env or {})
    cmd = ([sys.executable, os.path.join(HERE, 'wvfx_emu.py'), elf, a, b] + k +
           (['--count', str(count), '--profile'] if count else []))
    r = subprocess.run(cmd, check=True, env=e, capture_output=True, text=True)
    return np.fromfile(b, dtype='<f4')[0::2], r.stdout


def tone(hz, db, seconds):
    n = int(seconds * FS) // FRAMES * FRAMES
    return 10 ** (db / 20) * np.sin(2 * np.pi * hz * np.arange(n) / FS)


def gain_db(x, y, amp=None):
    """the gain applied, where the input is large enough to tell (amp: the tone's amplitude at each sample)"""
    ok = np.abs(x) > 0.3 * (np.max(np.abs(x)) if amp is None else amp)
    g = np.full(len(x), np.nan)
    g[ok] = 20 * np.log10(np.abs(y[ok] / x[ok]) + 1e-12)
    return g


def load_di(path, seconds):
    w = wave.open(path, 'rb')
    n, ch, sw = w.getnframes(), w.getnchannels(), w.getsampwidth()
    raw = w.readframes(min(n, int(seconds * w.getframerate())))
    if sw == 2:
        d = np.frombuffer(raw, dtype='<i2').astype(np.float64) / 32768
    elif sw == 3:
        b = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3)
        d = ((b[:, 0].astype(np.int32) | (b[:, 1].astype(np.int32) << 8) | (b[:, 2].astype(np.int8).astype(np.int32) << 16))
             / 8388608.0)
    else:
        d = np.frombuffer(raw, dtype='<i4').astype(np.float64) / 2147483648
    d = d.reshape(-1, ch)[:, 0]
    return d[:len(d) // FRAMES * FRAMES]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--di')
    ap.add_argument('--seconds', type=float, default=4.0)
    ap.add_argument('--count', type=int, default=200)
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    src = os.path.join(ROOT, 'src', 'blocks', 'studio_comp.c')
    elf = os.path.join(ROOT, 'out', 'fx', 'studio_comp.elf')
    os.makedirs(os.path.dirname(elf), exist_ok=True)
    subprocess.run([sys.executable, os.path.join(HERE, 'wvfx.py'), 'build', src, '-o', elf], check=True)
    exe = os.path.join(OUT, 'studio_comp_host.exe')
    wvbuild.host_compile(exe, [os.path.join(HERE, 'circuits', 'wvfx_host.c')],
                         ['-I', os.path.join(ROOT, 'src'), '-DWVFX_SRC="../../src/blocks/studio_comp.c"',
                          '-DWVFX_DESC=studio_comp_block'])
    bad = 0

    # 1. ARM = PC
    if a.di:
        x = load_di(a.di, a.seconds)
    else:
        x = np.concatenate([tone(110, -30, 0.3), tone(110, -6, 0.5), tone(330, -40, 0.3), tone(82.4, -3, 0.6),
                            np.zeros(FRAMES * 200)])
    print('1. ARM = PC, the knobs held (%s, %.1f s)' % (os.path.basename(a.di) if a.di else 'tone bursts', len(x) / FS))
    cases = [('defaults', knobs(), None),
             ('RMS, auto release, auto gain, low cut 120', knobs(det=1, auto_rel=1, auto_gain=1, hpf=120), None),
             ('fast: attack 0.1, release 20, ratio 20, knee 0', knobs(attack=0.1, release=20, ratio=20, knee=0), None),
             ('mix 50, makeup 6, threshold -40, knee 24', knobs(mix=50, makeup=6, thr=-40, knee=24), None),
             ('auto release, release 500, attack 30, ratio 2', knobs(auto_rel=1, release=500, attack=30, ratio=2), None)]
    for name, k, env in cases:
        pc = run(exe, x, k, env)
        arm, _ = run_arm(elf, x, k, env)
        d = float(np.max(np.abs(pc - arm)))
        bad += d != 0.0
        print('   %-50s max difference %.3g%s' % (name, d, '' if d == 0.0 else '   <-- NOT the same'))

    # 2. the static curve
    print('2. static curve: a 1 kHz tone held, the reduction against the formula (dB)')
    worst = {}
    for det in (0, 1):
        for thr, ratio, knee in ((-24, 4, 6), (-30, 2, 0), (-18, 20, 12), (-40, 8, 24)):
            errs = []
            for db in range(-54, 1, 6):
                t = tone(1000, db, 1.5)
                y = run(exe, t, knobs(thr=thr, ratio=ratio, knee=knee, det=det, release=150, attack=5))
                g = gain_db(t, y)[-FS // 4:]
                got = -float(np.nanmean(g))
                errs.append(got - reduction(db, thr, ratio, knee))
            worst[(det, thr, ratio, knee)] = max(errs, key=abs)
            print('   %-4s thr %4d ratio %4.1f knee %2d: largest error %+.3f dB' % ('RMS' if det else 'Peak', thr, ratio, knee,
                                                                              worst[(det, thr, ratio, knee)]))
    bad += max(abs(v) for v in worst.values()) > 0.25

    # 3. attack and release
    print('3. times: a 1 kHz tone from -40 to -10 dB and back, threshold -30, ratio 4, no knee (15 dB of reduction)')
    for att, rel in ((1, 50), (10, 150), (30, 500)):
        t = np.concatenate([tone(1000, -40, 0.5), tone(1000, -10, 1.0 + rel / 250), tone(1000, -40, 0.5 + rel / 150)])
        y = run(exe, t, knobs(thr=-30, ratio=4, knee=0, attack=att, release=rel))
        up, down = len(tone(1000, -40, 0.5)), len(tone(1000, -40, 0.5)) + len(tone(1000, -10, 1.0 + rel / 250))
        amp = np.full(len(t), 10 ** (-40 / 20))
        amp[up:down] = 10 ** (-10 / 20)
        g = -gain_db(t, y, amp)
        full = float(np.nanmean(g[down - FS // 10:down]))
        i = np.arange(len(g))
        with np.errstate(invalid='ignore'):
            rise = i[(i >= up) & (g >= full * (1 - np.exp(-1)))]
            fall = i[(i >= down) & (g <= full * np.exp(-1))]
        print('   attack %5.1f ms: 63 %% after %6.2f ms    release %4d ms: down to 37 %% after %6.1f ms   (full %.2f dB)'
              % (att, (rise[0] - up) * 1000 / FS, rel, (fall[0] - down) * 1000 / FS, full))

    # 4. a low note
    print('4. the low E (82.4 Hz) at -10 dB, threshold -30, ratio 4, attack 10 ms: distortion added (THD)')
    for det in (0, 1):
        row = []
        for rel in (20, 50, 150, 500):
            t = tone(82.4, -10, 3.0)
            y = run(exe, t, knobs(thr=-30, ratio=4, knee=6, attack=10, release=rel, det=det))
            seg = y[-FS:] * np.hanning(FS)
            sp = np.abs(np.fft.rfft(seg))
            f0 = int(round(82.4))
            fund = np.sqrt(np.sum(sp[f0 - 3:f0 + 4] ** 2))
            harm = np.sqrt(sum(np.sum(sp[int(round(82.4 * h)) - 3:int(round(82.4 * h)) + 4] ** 2) for h in range(2, 20)))
            row.append('release %4d: %6.3f %%' % (rel, 100 * harm / fund))
        print('   %-4s %s' % ('RMS' if det else 'Peak', '   '.join(row)))

    # 5. steps
    print('5. the largest step between two samples (a 220 Hz tone at -12 dB: its own largest is %.4f)'
          % float(np.max(np.abs(np.diff(tone(220, -12, 0.1))))))
    t = tone(220, -12, 1.5)
    for name, env in (('bypass in and out', {'WVFX_BYPASS': '200-400'}),
                      ('makeup 0 -> 12 -> 0 dB', {'WVFX_KNOBS_AT': '200:6=12;400:6=0'}),
                      ('mix 100 -> 0 -> 100', {'WVFX_KNOBS_AT': '200:8=0;400:8=100'}),
                      ('threshold -24 -> -50 -> -24', {'WVFX_KNOBS_AT': '200:0=-50;400:0=-24'})):
        y = run(exe, t, knobs(), env)
        print('   %-32s %.4f' % (name, float(np.max(np.abs(np.diff(y))))))

    # 6. instructions
    x = np.concatenate([tone(110, -6, 0.6)])
    for name, k in (('Peak', knobs()), ('RMS, auto release, low cut', knobs(det=1, auto_rel=1, hpf=120))):
        _, out = run_arm(elf, x, k, count=a.count)
        print('6. a block in the ARM emulator, %s:' % name)
        for line in out.strip().splitlines()[:6]:
            print('   ' + line)
    print('FAILED' if bad else 'ok')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
