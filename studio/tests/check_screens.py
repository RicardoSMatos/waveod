"""Blocks' pedal editors in the Studio, in a real window: the ones that run in the page against the same ones in a worker,
and ones written to do harm (tests/screens/hostile.c).

    python tests/check_screens.py [--gui GUI] [--make DIR | --from DIR]

The Studio runs its own pedal editors in its page (ui/src/lib/wvuiPage.ts) and anybody else's in a worker
(ui/src/lib/wvuiApart.ts), with the same code drawing both. Here every editor the Studio carries is opened both ways, the
same things are done to the two, and the pictures, the dock and the parameters are compared. Then the harmful ones run,
all at once: the page must go on at its pace, and one that does not come back must be ended.

Needs Node, the Studio's packages (npm ci in studio/ui) and zig cc (tools/wvbuild.py). --make: only builds the page into
DIR; --from: runs one built before (another system's window, without the tools). Run it on the system you want to know
about. Exit 0: everything held.
"""
import argparse
import base64
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
UI = os.path.join(ROOT, 'studio', 'ui')
failed = 0
ALIKE = 0.005                   # the share of a picture's points that may differ: the edges of what is drawn, which the two canvases
                                # do not smooth alike


def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what), flush=True)
    failed += not cond


HOWS = ['FINE', 'SPIN_LIVE', 'SPIN_CREATE', 'SPIN_DRAW', 'TRAP', 'BOXES', 'POINTS', 'COLUMNS', 'NOT_A_NUMBER', 'SETS',
        'REFRESHES', 'NOT_ENDED', 'OTHER_BLOCK']


def make(out):
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    import wvui_wasm
    r = subprocess.run([shutil.which('node'), os.path.join(UI, 'node_modules', 'vite', 'bin', 'vite.js'), 'build',
                        os.path.join(HERE, 'screens'), '--outDir', os.path.abspath(out), '--emptyOutDir', '--base', './',
                        '--logLevel', 'warn'], cwd=UI, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode:
        sys.exit(r.stdout + r.stderr)
    # (what the parameters are is the block's; here they are enough for an editor to draw something)
    params = [dict(name='P%d' % i, value=round(0.1 + i * 0.29 % 0.8, 2), min=0, max=1, step=0.01, text='%d %%' % i, options=[])
              for i in range(32)]
    params[2]['options'] = ['Off', 'On']
    cases = []
    for _, _, file in wvui_wasm.CARRIED:
        shutil.copy(os.path.join(wvui_wasm.STUDIO, file), out)
        cases.append(dict(name=file, file=file, ids=[1], params=params, kind='same'))
    for n, how in enumerate(HOWS):
        file = 'bad_%s.wasm' % how.lower()
        wvui_wasm.build(os.path.join(HERE, 'screens', 'hostile.c'), os.path.join(out, file), entry=True, define=['HOW=%d' % n])
        cases.append(dict(name=how, file=file, ids=[0x5701ffff], params=params[:4], kind='hostile'))
    with open(os.path.join(out, 'cases.json'), 'w', encoding='utf-8') as f:
        json.dump(cases, f)


def run(folder, gui, only):
    import webview
    got = []
    if only:
        path = os.path.join(folder, 'cases.json')
        with open(path, encoding='utf-8') as f:
            cases = json.load(f)
        with open(path, 'w', encoding='utf-8') as f:
            json.dump([c for c in cases if c['name'] in only], f)

    class Api:
        def done(self, s):
            got.append(json.loads(s))
            threading.Timer(0.2, win.destroy).start()
    win = webview.create_window('pedal editors', os.path.join(folder, 'index.html'), js_api=Api(), width=700, height=700)
    late = threading.Timer(100, lambda: (print('FAIL  the window did not finish', flush=True), os._exit(1)))
    late.daemon = True
    late.start()
    webview.start(gui=gui, http_server=True)
    late.cancel()
    return got[0] if got else []


def judge(rows, only):
    by = {r['name']: r for r in rows}
    for r in rows:
        if 'steps' not in r:
            continue
        for n, url in enumerate(r.pop('pictures', ())):         # the first two that differ, to look at
            path = os.path.join(tempfile.gettempdir(), '%s.%s.png' % (r['name'], ('page', 'apart')[n]))
            with open(path, 'wb') as f:
                f.write(base64.b64decode(url.split(',')[1]))
            print('      %s' % path)
        bad = [s for s in r['steps'] if s['off'] > ALIKE or not (s['cells'] and s['values'] and s['drawn'])]
        check('error' not in r and not bad and not r['odd'] and not r['failed'] and not any(r['held']) and len(r['steps']) == 9,
              '%s: the same in the page and apart, over %d steps%s%s' % (
                  r['name'], len(r['steps']), '' if any(r.get('sets', ())) else ' (nothing set)',
                  ': %s' % (bad or r) if bad or 'error' in r or r['failed'] or r['odd'] else ''))
    check(only or sum('steps' in r and any(r.get('sets', ())) for r in rows) >= 4, 'parameters were set in most of them')
    say = lambda r: '%s, the page waited %d ms at most, ended after %d ms, %d sets' % (     # noqa: E731
        r['error'] or 'goes on', r['gap'], r['ended'], r['sets'])
    for name in only or HOWS:
        if name not in HOWS:
            continue
        r = by.get(name)
        if r is None:
            check(False, '%s: did not run' % name)
            continue
        want = {'FINE': '', 'SPIN_LIVE': 'HUNG', 'SPIN_CREATE': 'HUNG', 'SPIN_DRAW': 'HUNG', 'TRAP': 'unreachable',
                'BOXES': 'things', 'POINTS': 'points', 'COLUMNS': 'columns', 'NOT_A_NUMBER': '', 'NOT_ENDED': '',
                'OTHER_BLOCK': '', 'REFRESHES': 'HUNG', 'SETS': ''}[name]
        good = want in r['error'] if want else not r['error']
        good = good and r['gap'] < 400 and not r['odd'] and not r['holding'] and (
            name == 'REFRESHES' or r['shown'] == (name not in ('SPIN_CREATE', 'BOXES', 'OTHER_BLOCK')))
        if name == 'NOT_A_NUMBER':
            good = good and not r['sets']
        if name == 'SETS':                              # 20000 a turn, 20 times a second: what comes out is one a turn
            good = good and r['sets'] <= 130
        check(good, '%s: %s' % (name, say(r)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--gui')
    ap.add_argument('--only', nargs='+', metavar='NAME', help='these alone (a file of the Studio, a name in hostile.c)')
    ap.add_argument('--make', metavar='DIR')
    ap.add_argument('--from', dest='built', metavar='DIR')
    a = ap.parse_args()
    if a.make:
        make(a.make)
        return 0
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        if not a.built:
            make(tmp)
        rows = run(os.path.abspath(a.built or tmp), a.gui, a.only)
        judge(rows, a.only)
    print('\n%d failed' % failed)
    return 1 if failed else 0


if __name__ == '__main__':
    code = main()
    sys.stdout.flush()
    os._exit(code)
