"""The Studio's Pattern Tremolo editor (studio/ui/editors/pattern-tremolo/src/pattern.js) against the block's header
(src/blocks/pattern_tremolo.h).

    python tools/check_pattern_tremolo_web.py [--cc CC]

The editor made for the Studio draws the pattern with the header's sums written again in JavaScript, and reads the
block's status by its bytes. tests/pattern_tremolo_ref.c prints, from the header itself, the parameters' places,
a status as the pedal sends it, and for some hundreds of sets of knobs (the corners, then anything) where the steps
are and the gain at 1024 points of one time around; tests/pattern_tremolo_web.mjs computes the same with pattern.js
under Node and compares. The header sums in 32 bits and JavaScript in 64: the limit on a gain is 2e-4.
CC: the host C compiler (default: the one build/host was configured with, else `cc`); Node 18 or later.
"""
import argparse
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_adsr_ts import ROOT, host_cc  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--cc', default=None)
    a = ap.parse_args()
    cc = a.cc or host_cc()
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, 'ptr_ref.exe' if os.name == 'nt' else 'ptr_ref')
        subprocess.run([cc, '-O2', '-std=gnu11', '-ffp-contract=off', '-I' + os.path.join(ROOT, 'src'),
                        '-o', exe, os.path.join(ROOT, 'tests', 'pattern_tremolo_ref.c')], check=True,
                       shell=cc.lower().endswith(('.cmd', '.bat')))
        ref = os.path.join(tmp, 'ref.json')
        with open(ref, 'wb') as f:
            f.write(subprocess.run([exe], check=True, capture_output=True).stdout)
        r = subprocess.run(['node', os.path.join(ROOT, 'tests', 'pattern_tremolo_web.mjs'),
                            os.path.join(ROOT, 'studio', 'ui', 'editors', 'pattern-tremolo', 'src', 'pattern.js'), ref])
        return r.returncode


if __name__ == '__main__':
    sys.exit(main())
