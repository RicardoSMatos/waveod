"""The capture analysis on the pedal against the same run on the PC (src/editor/wv_capture_msgs.c, docs/capture.md).

    python tools/capture_test.py CAPTURE [--latency 148] [--cab] [--level 3.75] [--type 0] [--tune N] [--port NAME]
                                 [--out DIR]

CAPTURE (a Clone capture file, .tone / .clo) is the device: the pedal sends its test signal through it (the long
IR 2 Clone's engine), takes it back --latency samples later and fits a capture to the pair; the answer (a minute or
more later) has the times, the capture heap's figures and the capture; --tune N: then the tuning (at most N scores). out/capture_host.exe (tools/capture_host.c)
does the same on the PC; the two captures are compared: header fields and IRs (error energy against the
PC's, dB). The pedal's audio stops meanwhile and its looper's loop is lost; nothing is written to its flash.
"""
import argparse
import os
import struct
import re
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, 'studio'))
from waveod_studio.protocol import Pedal                    # noqa: E402

CMD = 0x1F00002C
BLOB = 0x2288
HOST = os.path.join(ROOT, 'out', 'capture_host.exe')
STATUS = {0: 'ok', 1: 'no memory', 3: 'failed', 0xFFFFFFFF: 'refused'}
FIT_STATUS = {0: 'ok', 1: 'not finite', 2: 'bad rate', 3: 'too short'}    # src/capture/fit.h
TUNE_STATUS = {-1: 'not run', 0: 'kept the analysis', 1: 'tuned', 2: 'skipped'}


def header(b):
    d = struct.unpack_from('<10d', b, 0x18)
    sat = struct.unpack_from('<4f', b, 0x68)
    ir = struct.unpack_from('<4I', b, 0x78)
    return d, sat, ir


def irs(b):
    _, _, (o1, n1, o2, n2) = header(b)
    f = lambda o, n: struct.unpack_from('<%df' % n, b, 0x88 + 4 * o) if n and 0x88 + 4 * (o + n) <= len(b) else ()
    return f(o1, n1), f(o2, n2)


def db(a, b):
    e = sum((x - y) ** 2 for x, y in zip(a, b))
    s = sum(x * x for x in a)
    import math
    return 10 * math.log10(e / s) if e > 0 and s > 0 else float('-inf')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('capture')
    ap.add_argument('--latency', type=int, default=148)
    ap.add_argument('--cab', action='store_true')
    ap.add_argument('--level', type=float, default=3.75)
    ap.add_argument('--type', type=int, default=0)
    ap.add_argument('--tune', type=int, default=0, help='the tuning after the fit, at most N scores')
    ap.add_argument('--port')
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'capture_test'))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    dev = open(a.capture, 'rb').read()

    # the PC
    tmp = tempfile.mkdtemp(prefix='capture_')
    sent, ret, pc = (os.path.join(tmp, n) for n in ('sent.f32', 'ret.f32', 'pc.tone'))
    t0 = time.time()
    subprocess.run([HOST, 'signal', str(a.type), repr(a.level), sent], check=True)
    subprocess.run([HOST, 'device', a.capture, sent, str(a.latency), ret], check=True)
    r = subprocess.run([HOST, 'fit', sent, ret, str(a.latency), '1' if a.cab else '0', pc, '--pedal']
                       + (['--tune', str(a.tune)] if a.tune else []), capture_output=True, text=True)
    print('PC:    %s (%.1f s)' % (r.stderr.strip(), time.time() - t0))
    pcb = open(pc, 'rb').read()

    # the pedal
    payload = struct.pack('<IIfII', a.latency, 1 if a.cab else 0, a.level, a.type, len(dev)) + dev
    if a.tune:
        payload += struct.pack('<I', a.tune)
    t0 = time.time()
    with Pedal(a.port, timeout=4.0) as p:
        info = p.info()
        print('pedal: %s, protocol %d' % (info['version'], info['protocol']))
        ans = p.request(CMD, payload, timeout=1200.0)
    took = time.time() - t0
    w = struct.unpack_from('<13I', ans, 0)
    if w[0] not in (0x31545043, 0x32545043):                    # CPT1 (no tuning), CPT2
        print('pedal: not a capture answer (%d bytes)' % len(ans))
        return 1
    words = 13 if w[0] == 0x31545043 else 32
    print('pedal: %s in %.1f s: signal %d ms, device %d ms, fit %d ms; heap %d bytes, peak %d, live %d, %d allocations, '
          '%d frees; fit status %s'
          % (STATUS.get(w[1], w[1]), took, w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9],
             FIT_STATUS.get(w[10], w[10])))
    if words == 32:
        tw = struct.unpack_from('<iII6I', ans, 13 * 4)
        print('pedal: tuning %s, %d scores, %d ms: delay search %d, clones %d, playing %d, correlations %d, '
              'Levinson %d, check %d' % ((TUNE_STATUS.get(tw[0], tw[0]),) + tw[1:3] + tw[3:]))
        fz, fp, hs, hr, ha, dl, s0, s1 = struct.unpack_from('<5Iiff', ans, 22 * 4)
        print('pedal: fast area peak %d of %d; hashes: sent %08x, ret after the fit %08x, analysis %08x; '
              'tuning delay %d, start %.9g, end %.9g' % (fp, fz, hs, hr, ha, dl, s0, s1))
        print('pedal: in all playing, FIR A %d ms, saturator %d ms' % struct.unpack_from('<2I', ans, 30 * 4))
        m = re.search(r'hashes: sent (\w+), ret after the fit (\w+), analysis (\w+)', r.stderr)
        if m:
            same = ['%s %s' % (n, 'same' if int(v, 16) == x else 'DIFFERS')
                    for n, v, x in zip(('sent', 'ret', 'analysis'), m.groups(), (hs, hr, ha))]
            print('pedal vs PC: ' + ', '.join(same))
        m = re.search(r'tuning: delay (-?\d+), start ([-+.\deE]+), end ([-+.\deE]+)', r.stderr)
        if m and a.tune:
            print('pedal vs PC: delay %s, start %s, end %s' % (
                'same' if int(m.group(1)) == dl else 'DIFFERS',
                'same' if struct.pack('<f', float(m.group(2))) == struct.pack('<f', s0) else 'DIFFERS',
                'same' if struct.pack('<f', float(m.group(3))) == struct.pack('<f', s1) else 'DIFFERS'))
    pb = ans[words * 4:words * 4 + w[12]]
    open(os.path.join(a.out, 'pedal.tone'), 'wb').write(pb)
    open(os.path.join(a.out, 'pc.tone'), 'wb').write(pcb)
    if w[1] != 0 or len(pb) != BLOB:
        return 1
    hp, hc = header(pb), header(pcb)
    print('bytes that differ: %d of %d' % (sum(1 for x, y in zip(pb, pcb) if x != y), BLOB))
    print('IIRs:   pedal %s\n        PC    %s' % (' '.join('%.6g' % v for v in hp[0]), ' '.join('%.6g' % v for v in hc[0])))
    print('sat:    pedal %s\n        PC    %s' % (' '.join('%.6g' % v for v in hp[1]), ' '.join('%.6g' % v for v in hc[1])))
    print('IR lengths: pedal %s, PC %s' % (hp[2], hc[2]))
    (a1, a2), (b1, b2) = irs(pb), irs(pcb)
    print('IR 1 against the PC\'s: %.1f dB; IR 2: %.1f dB' % (db(b1, a1), db(b2, a2)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
