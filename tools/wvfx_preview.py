"""A block's preview, the same effect as a WebAssembly module for a web page (docs/wvfx_package.md): built, and held
against the block's module bit for bit. tools/wvfx.py pack and check use it.

    build(source, 'effect.wasm', desc=None, define=(), abi=1)
    check(elf, wasm)            the sound both gave, as {'level': dBFS, 'seconds': of audio}; PreviewError when they differ

build: the block's source with src/sdk/wvfx_preview.c in the place of src/sdk/wvfx_module.c, by the host compiler
(tools/wvbuild.py: WAVEOD_HOST_CC), which must know wasm32 and link it: zig cc does.
check: the module in the ARM emulator (tools/wvfx_emu.py, the package unicorn), the preview in Node.
"""
import array
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'studio'))
from waveod_studio import wvfxpkg, wvlib                            # noqa: E402
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wvbuild                                                      # noqa: E402

SRC = os.path.join(ROOT, 'src')
RUNNER = os.path.join(ROOT, 'tools', 'wvfx_preview.mjs')
CFLAGS = ['--target=wasm32-freestanding', '-O2', '-g0', '-ffreestanding', '-fno-builtin', '-ffp-contract=off',
          '-nostdlib', '-Wall', '-I' + SRC, '-DWVFX_MODULE=1']
# the firmware's maths, its fused multiply-add aside: that is an instruction here and sdk/wvfx_preview.c's there
LIBM_FLAGS = ['-fno-math-errno', '-fno-strict-aliasing', '-Dfmaf=arm_fmaf']
LDFLAGS = ['-Wl,--no-entry', '-Wl,--gc-sections', '-Wl,--strip-all', '-Wl,-z,stack-size=65536',
           '-Wl,--max-memory=%d' % (wvfxpkg.PREVIEW_PAGES << 16)]
DATA_MENUS = (5, 6, 11)                         # CAB, IR, CLONE: their items' data is what they play
FRAMES, BLOCKS = 64, 1024                       # what check() plays
MOVE, BACK, BYPASS, BEAT = 150, 350, (450, 500), 500
NODE_SECONDS = 60


class PreviewError(Exception):
    pass


def _run(cmd, **kw):
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8', errors='replace', **kw)
    except OSError as e:
        raise PreviewError('%s: %s' % (cmd[0], e)) from None
    if r.returncode:
        raise PreviewError('%s\n%s%s' % (' '.join(cmd), r.stdout, r.stderr))
    return r.stdout


def build(source, out, desc=None, define=(), abi=1):
    stem = os.path.splitext(os.path.basename(source))[0]
    cc = wvbuild.host_cc()
    own = ['-D' + d for d in define]
    every = (['-DWVFX_ABI=%d' % abi] if abi > 1 else []) + os.environ.get('WVFX_CFLAGS', '').split()
    with tempfile.TemporaryDirectory() as tmp:
        objs = []
        for n, (src, flags) in enumerate((
                (source, own), (os.path.join(SRC, 'sdk', 'wvfx_preview.c'), ['-DWVFX_DESC=' + (desc or stem + '_block')]),
                (os.path.join(SRC, 'sdk', 'wvfx_rt.c'), []),
                (os.path.join(SRC, 'board', 'qme200', 'libm.c'), LIBM_FLAGS))):
            o = os.path.join(tmp, '%d.o' % n)
            _run([cc, '-c', src, '-o', o] + CFLAGS + every + flags)
            objs.append(o)
        _run([cc, '-o', out] + CFLAGS + LDFLAGS + objs)
    return out


# ---------------------------------------------------------------- the same as the module

def signal():
    """what check() plays, stereo with both sides the same: plucked strings (noise in a loop with a two-point average),
    a rest, and a loud chord. Sums and products only, so every computer makes the same samples."""
    seed = [1]

    def noise():
        seed[0] = (seed[0] * 1103515245 + 12345) & 0x7fffffff
        return seed[0] / 0x40000000 - 1.0
    x = [0.0] * (FRAMES * BLOCKS)

    def pluck(at, to, period, level):
        loop, last = [noise() for _ in range(period)], 0.0
        for n in range(at, to):
            k = (n - at) % period
            v = loop[k]
            loop[k], last = 0.4985 * (v + last), v
            x[n] += level * v
    pluck(0, 22400, 535, 0.25)                  # 82 Hz
    pluck(9000, 32000, 200, 0.3)                # 220 Hz, over it; the knobs move under these
    pluck(24000, 44000, 134, 0.4)               # 329 Hz
    # 44000 .. 50000: a rest
    for period in (535, 357, 267, 212):         # E B E G#, loud
        pluck(50000, len(x), period, 0.24)
    return array.array('f', [v for s in x for v in (s, s)])


def _f32(v):
    return struct.unpack('<f', struct.pack('<f', v))[0]


def moved(params):
    """[(knob word, value)] of every parameter at 70 % of its range; a time that its switch ties to the tempo at 1/4"""
    out = []
    for p in params:
        v = p['min'] + 0.7 * (p['max'] - p['min'])
        if p['step'] > 0:
            v = p['min'] + math.floor((v - p['min']) / p['step'] + 0.5) * p['step']
        out.append(min(p['max'], max(p['min'], v)))
    for i, p in enumerate(params):
        if p['sync'] & 0xf0 == 0x10 and (p['sync'] & 15) < len(params) and out[p['sync'] & 15] >= 1:
            out[i] = 4.0
    return [(p['knob'], _f32(v)) for p, v in zip(params, out)]


def _same_block(m, d):
    if d.get('preview') != wvfxpkg.PREVIEW_ABI:
        raise PreviewError('the preview is of interface %s' % d.get('preview'))
    mine = dict(magic=wvlib.WVFX_MAGIC, abi=m.abi, id=m.id, menu=m.menu, flags=m.flags, name=m.name, category=m.category)
    for k, v in mine.items():
        if d[k] != v:
            raise PreviewError('the preview is of another block: its %s is %r, the module\'s %r' % (k, d[k], v))
    if len(d['params']) != len(m.params):
        raise PreviewError('the preview has %d parameters, the module %d' % (len(d['params']), len(m.params)))
    for a, b in zip(m.params, d['params']):
        for k in a:
            if a[k] != b[k]:
                raise PreviewError('parameter %s: the preview\'s %s is %r, the module\'s %r' % (a['name'], k, b[k], a[k]))


def check(elf, wasm):
    import wvfx_emu
    wvfxpkg.check_preview(wasm)
    node = shutil.which('node')
    if not node:
        raise PreviewError('Node is needed to play the preview (https://nodejs.org)')
    m = wvlib.describe(elf)
    knobs = [0.0] * 32
    for p in m.params:
        knobs[p['knob']] = p['default']
    moves = {MOVE: moved(m.params), BACK: [(p['knob'], p['default']) for p in m.params]}
    x = signal()
    with tempfile.TemporaryDirectory() as tmp:
        f = {n: os.path.join(tmp, n) for n in ('module.elf', 'effect.wasm', 'in.f32', 'out.f32')}
        for n, b in (('module.elf', elf), ('effect.wasm', wasm), ('in.f32', x.tobytes())):
            with open(f[n], 'wb') as o:
                o.write(b)
        plan = json.dumps(dict(knobs=knobs, moves=moves, bypass=BYPASS, beat=BEAT))
        try:
            said = _run([node, RUNNER, f['effect.wasm'], f['in.f32'], f['out.f32'], plan], timeout=NODE_SECONDS)
        except subprocess.TimeoutExpired:
            raise PreviewError('the preview did not come back in %d seconds' % NODE_SECONDS) from None
        _same_block(m, json.loads(said))
        theirs = open(f['out.f32'], 'rb').read()
        r = wvfx_emu.Runner(f['module.elf'])
        now = list(knobs)
        if r.start(now):
            raise PreviewError('the module\'s init failed')
        ours = bytearray()
        for n in range(BLOCKS):
            for w, v in moves.get(n, ()):
                now[w] = v
            at = 2 * FRAMES * n
            y, _, _ = r.block(x[at:at + 2 * FRAMES], now, enabled=not BYPASS[0] <= n < BYPASS[1])
            ours += struct.pack('<128f', *y)
    a = array.array('f', bytes(ours))
    bad = next((i for i, v in enumerate(a) if not math.isfinite(v)), None)
    if bad is not None:
        raise PreviewError('the module gives a value that is not a number (block %d)' % (bad // (2 * FRAMES)))
    if theirs != bytes(ours):
        b = array.array('f', theirs)
        i = next(i for i in range(len(a)) if a[i] != b[i] or ours[4 * i:4 * i + 4] != theirs[4 * i:4 * i + 4])
        raise PreviewError('the preview does not sound as the module: from block %d on, %r for %r (a sum the two '
                           'compilers do not make alike?)' % (i // (2 * FRAMES), b[i], a[i]))
    power = sum(v * v for v in a) / len(a)
    return dict(level=10 * math.log10(power) if power > 0 else -math.inf, seconds=BLOCKS * FRAMES / 44100)