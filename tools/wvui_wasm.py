"""A block's editor (src/sdk/wvui.h) as a WebAssembly module, for waveod Studio to show it (docs/blocks.md).

    python tools/wvui_wasm.py build src/ui/editors/delay_editor.c [-o OUT.wasm] [--editor NAME | --entry] [-I DIR] [-D X=Y]
    python tools/wvui_wasm.py show FILE.wasm
    python tools/wvui_wasm.py studio                      the editors waveod Studio carries, into its sources

build: the editor's source as it is, with src/sdk/wvui_wasm.c in the firmware's place (the table of functions,
whose functions are the page's: the module's imports "wvui"), src/sdk/wvfx_rt.c and the firmware's own maths
(src/board/qme200/libm.c), like a block's module (tools/wvfx.py). --editor is the name of the editor's
struct wvui_editor in the source (default: the file's name); --entry is for a source written as one more editor of
the firmware's (CMakeLists.txt WAVEOD_EDITORS: it defines a struct wvui_entry named WVUI_ENTRY), whose module then
says its block's id and its button's word itself. The compiler is the host one (tools/wvbuild.py:
WAVEOD_HOST_CC), which must know wasm32 and link it: zig cc does.

show: what a module imports and exports, and its size.
"""
import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wvbuild                                                      # noqa: E402

SRC = os.path.join(ROOT, 'src')
SHIM = os.path.join(SRC, 'sdk', 'wvui_wasm.c')
RT = os.path.join(SRC, 'sdk', 'wvfx_rt.c')
LIBM = os.path.join(SRC, 'board', 'qme200', 'libm.c')
LIBM_FLAGS = ['-fno-math-errno', '-fno-strict-aliasing', '-Dfmaf=arm_fmaf']       # (sdk/wasm_fmaf.h)
CFLAGS = ['--target=wasm32-freestanding', '-O2', '-g0', '-ffreestanding', '-fno-builtin', '-ffp-contract=off',
          '-nostdlib', '-Wall', '-Wextra', '-I' + SRC]
RUNNER = os.path.join(ROOT, 'tools', 'wvui_screen.mjs')
NODE_SECONDS = 20
LDFLAGS = ['-Wl,--no-entry', '-Wl,--gc-sections', '-Wl,--strip-all', '-Wl,-z,stack-size=65536']

# the editors waveod Studio carries: (source, the editor's name, the file in studio/ui/src/assets/editors)
STUDIO = os.path.join(ROOT, 'studio', 'ui', 'src', 'assets', 'editors')
CARRIED = [
    ('src/ui/editors/delay_editor.c', 'delay_editor', 'delay.wasm'),
    ('src/ui/editors/spatial_reverb_editor.c', 'spatial_reverb_editor', 'spatial_reverb.wasm'),
    ('src/ui/editors/poly_synth_editor.c', 'poly_synth_editor', 'poly_synth.wasm'),
    ('src/ui/editors/studio_comp_editor.c', 'studio_comp_editor', 'studio_comp.wasm'),
    ('src/ui/editors/gate_sc_editor.c', 'gate_sc_editor', 'gate_sc.wasm'),
    ('src/ui/editors/graphic_eq_editor.c', 'graphic_eq_editor', 'graphic_eq.wasm'),
    ('src/ui/editors/pattern_tremolo_editor.c', 'pattern_tremolo_editor', 'pattern_tremolo.wasm'),
]


def run(cmd):
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, encoding='utf-8', errors='replace')
    except OSError as e:
        sys.exit('%s: %s' % (cmd[0], e))
    if r.returncode:
        sys.exit('%s\n%s%s' % (' '.join(cmd), r.stdout, r.stderr))
    return r.stdout + r.stderr


def build(source, out, editor=None, include=(), define=(), entry=False, most=0):
    """`most`: the most memory it may ask for, in bytes (0: what the page gives)"""
    editor = editor or os.path.splitext(os.path.basename(source))[0]
    extra = ['-I' + d for d in include] + ['-D' + d for d in define]
    which = '-DWVUI_WASM_EDITOR=' + editor
    if entry:
        extra.append('-DWVUI_ENTRY=wvui_wasm_entry')
        which = '-DWVUI_WASM_ENTRY=wvui_wasm_entry'
    cc = wvbuild.host_cc()
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        objs = []
        for src, flags in ((source, extra), (SHIM, [which]), (RT, []), (LIBM, LIBM_FLAGS)):
            o = os.path.join(tmp, os.path.splitext(os.path.basename(src))[0] + '.o')
            warn = run([cc, '-c', src, '-o', o] + CFLAGS + flags)
            if warn.strip():
                sys.stderr.write(warn)
            objs.append(o)
        run([cc, '-o', out] + CFLAGS + LDFLAGS + (['-Wl,--max-memory=%d' % most] if most else []) + objs)
    return out


def check(wasm, m):
    """the editor of module `m` (wvlib.Module) opened in Node, its parameters at their defaults and at their ends, its
    knobs turned and its boxes touched: how many things it has. ValueError when it is another block's or stops."""
    node = shutil.which('node')
    if not node:
        raise ValueError('Node is needed to open the pedal editor (https://nodejs.org)')
    given = [dict(value=p['default'], min=p['min'], max=p['max'], step=p['step']) for p in m.params]
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, 'screen.wasm')
        with open(path, 'wb') as f:
            f.write(wasm)
        try:
            r = subprocess.run([node, RUNNER, path, json.dumps(given)], capture_output=True, text=True, encoding='utf-8',
                               errors='replace', timeout=NODE_SECONDS)
        except subprocess.TimeoutExpired:
            raise ValueError('the pedal editor did not come back in %d seconds' % NODE_SECONDS) from None
    if r.returncode:
        lines = [s.strip() for s in r.stderr.splitlines() if s.strip()]
        raise ValueError('the pedal editor stops: %s' % next((s for s in lines if 'Error: ' in s), lines[0] if lines else '?'))
    said = json.loads(r.stdout)
    if said['id'] != m.id:
        raise ValueError('the pedal editor is for block %#010x; this one is %#010x' % (said['id'], m.id))
    return said['things']


def leb(b, at):
    v = shift = 0
    while True:
        c = b[at]
        at += 1
        v |= (c & 0x7f) << shift
        shift += 7
        if not c & 0x80:
            return v, at


def name(b, at):
    n, at = leb(b, at)
    return b[at:at + n].decode(), at + n


def describe(path):
    """(imports, exports, {section id: bytes}) of a module"""
    b = open(path, 'rb').read()
    if b[:8] != b'\0asm\1\0\0\0':
        sys.exit('%s: not a WebAssembly module' % path)
    imports, exports, sizes = [], [], {}
    at = 8
    while at < len(b):
        sec = b[at]
        size, at = leb(b, at + 1)
        end = at + size
        sizes[sec] = sizes.get(sec, 0) + size
        if sec == 2:                            # imports
            n, at = leb(b, at)
            for _ in range(n):
                mod, at = name(b, at)
                field, at = name(b, at)
                kind = b[at]
                at += 1
                if kind == 0:                   # a function: its type
                    _, at = leb(b, at)
                elif kind == 1:                 # a table
                    at += 1
                    flags, at = leb(b, at)
                    _, at = leb(b, at)
                    if flags & 1:
                        _, at = leb(b, at)
                elif kind == 2:                 # a memory
                    flags, at = leb(b, at)
                    _, at = leb(b, at)
                    if flags & 1:
                        _, at = leb(b, at)
                else:                           # a global
                    at += 2
                imports.append('%s.%s' % (mod, field))
        elif sec == 7:                          # exports
            n, at = leb(b, at)
            for _ in range(n):
                field, at = name(b, at)
                at += 1
                _, at = leb(b, at)
                exports.append(field)
        at = end
    return imports, exports, sizes


def show(path):
    imports, exports, sizes = describe(path)
    print('%s: %d bytes (code %d, data %d)' % (path, os.path.getsize(path), sizes.get(10, 0), sizes.get(11, 0)))
    print('  calls   %s' % ' '.join(i.split('.', 1)[1] if i.startswith('wvui.') else i for i in imports))
    print('  gives   %s' % ' '.join(exports))
    other = [i for i in imports if not i.startswith('wvui.')]
    if other:
        print('  NOT the page\'s: %s' % ' '.join(other))
    return not other


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    b = sub.add_parser('build')
    b.add_argument('source')
    b.add_argument('-o', '--out')
    b.add_argument('--editor')
    b.add_argument('--entry', action='store_true')
    b.add_argument('-I', dest='include', action='append', default=[])
    b.add_argument('-D', dest='define', action='append', default=[])
    s = sub.add_parser('show')
    s.add_argument('file')
    sub.add_parser('studio')
    a = ap.parse_args()
    if a.cmd == 'build':
        out = a.out or os.path.join(ROOT, 'out', 'wvui', os.path.splitext(os.path.basename(a.source))[0] + '.wasm')
        build(a.source, out, a.editor, a.include, a.define, a.entry)
        sys.exit(0 if show(out) else 1)
    if a.cmd == 'show':
        sys.exit(0 if show(a.file) else 1)
    ok = True
    for source, editor, file in CARRIED:
        out = build(os.path.join(ROOT, source), os.path.join(STUDIO, file), editor)
        ok = show(out) and ok
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
