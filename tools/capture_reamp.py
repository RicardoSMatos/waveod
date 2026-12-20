#!/usr/bin/env python3
"""Send audio of the PC's out of FX SEND and record the FX return (development, 0x1F00002D ops 3/4 in
wv_capture_msgs.c): a device re-amped through the pedal, to compare it with its capture on the same audio.

    python tools/capture_reamp.py IN.f32 OUT.f32        (float32 mono at 44.1 kHz, the chain's scale)
"""
import argparse
import math
import os
import struct
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'studio'))
from waveod_studio.protocol import Pedal                    # noqa: E402

CMD = 0x1F00002D
CHUNK = 2048
RAW = 2147483648.0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('inp')
    ap.add_argument('out')
    ap.add_argument('--port')
    a = ap.parse_args()
    x = open(a.inp, 'rb').read()
    n = len(x) // 4
    with Pedal(a.port, timeout=4.0) as p:
        info = p.info()
        print('pedal: %s, protocol %d' % (info['version'], info['protocol']))
        t = time.time()
        try:
            for first in range(0, n, CHUNK):
                c = min(CHUNK, n - first)
                r = p.request(CMD, struct.pack('<III', 3, first, c) + x[4 * first:4 * (first + c)], timeout=10)
                if struct.unpack_from('<Ii', r)[1]:
                    raise RuntimeError('upload refused at %d' % first)
            print('uploaded %d frames in %.1f s' % (n, time.time() - t))
            r = p.request(CMD, struct.pack('<II', 4, n), timeout=300)
            magic, res, peak, ms, got = struct.unpack_from('<IiIII', r)
            print('record: result %d, return peak %.1f dBFS, %.1f s' % (res, 20 * math.log10(max(peak, 1) / RAW), ms / 1000))
            if res:
                sys.exit(1)
            data = bytearray()
            for first in range(0, n, CHUNK):
                c = min(CHUNK, n - first)
                b = p.request(CMD, struct.pack('<III', 1, first, c), timeout=10)
                if len(b) != 4 * c:
                    raise RuntimeError('read at %d: %d bytes' % (first, len(b)))
                data += b
        finally:
            p.request(CMD, struct.pack('<I', 2), timeout=10)
        open(a.out, 'wb').write(data)
        print('done in %.1f s -> %s' % (time.time() - t, a.out))


if __name__ == '__main__':
    main()
