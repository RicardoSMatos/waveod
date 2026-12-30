"""Every effect of src/blocks as a package (tools/wvfx.py pack, docs/wvfx_package.md): built, its preview held against its
module bit for bit, written and read back.

    python tools/check_pack.py [name,name...] [-j 8]

The packages go to a temporary folder. Needs what pack needs: the Arm toolchain, zig cc (WAVEOD_HOST_CC), Node and
unicorn.
"""
import argparse
import glob
import json
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('names', nargs='?')
    ap.add_argument('-j', type=int, default=min(8, os.cpu_count() or 1))
    a = ap.parse_args()
    blocks = {}
    for p in glob.glob(os.path.join(ROOT, 'src', 'blocks', '**', '*.c'), recursive=True) + \
            [os.path.join(ROOT, 'tests', 'wide_block.c')]:
        stem = os.path.splitext(os.path.basename(p))[0]
        with open(p, encoding='utf-8') as f:
            if re.search(r'\b%s_block\b' % re.escape(stem), f.read()):
                blocks[stem] = p
    if a.names:
        blocks = {n: blocks[n] for n in a.names.split(',')}
    with tempfile.TemporaryDirectory() as tmp:
        def one(stem):
            info, out = os.path.join(tmp, stem + '.json'), os.path.join(tmp, stem + '.wvfx')
            with open(info, 'w', encoding='utf-8') as f:
                json.dump(dict(uid='check.' + stem.replace('_', '-'), release='1.0.0'), f)
            r = subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'wvfx.py'), 'pack', blocks[stem], '-o', out,
                                '--info', info], capture_output=True, text=True, encoding='utf-8', errors='replace')
            text = r.stdout + r.stderr
            kind = 'failed' if r.returncode else 'silent' if 'both are silent' in text else \
                'no preview' if 'no preview' in text else 'same'
            return stem, kind, text, os.path.getsize(out) if not r.returncode else 0
        with ThreadPoolExecutor(a.j) as ex:
            got = list(ex.map(one, sorted(blocks)))
    for kind in ('same', 'no preview', 'silent', 'failed'):
        some = [g for g in got if g[1] == kind]
        print('%-10s %d%s' % (kind, len(some), '' if kind == 'same' or not some else ': ' + ' '.join(g[0] for g in some)))
    sizes = [g[3] for g in got if g[1] == 'same']
    if sizes:
        print('a package: %d KB on average, %d KB at most' % (sum(sizes) / len(sizes) / 1024, max(sizes) / 1024))
    for g in got:
        if g[1] == 'failed':
            print('\n%s\n%s' % (g[0], g[2][-700:]))
    sys.exit(any(g[1] == 'failed' for g in got))


if __name__ == '__main__':
    main()
