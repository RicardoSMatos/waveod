#!/usr/bin/env python3
"""Record a device through FX SEND -> FX RETURN on the pedal (development, 0x1F00002D in wv_capture_msgs.c).

The pedal plays the capture's test signal out of FX SEND (51 s, the outputs silent) and records the FX return; this
fetches the recording into OUT (float32, the chain's scale) and gives the looper's buffer back.

    python tools/capture_rec.py OUT.f32 [--level 0.8875] [--type 0]
    python tools/capture_rec.py --probe SENT.f32      (SENT's ramp and sweep only: the return's peak, nothing kept)

A recording whose return reached the converter's full scale is refused (exit 2): lower the device's output.
"""
import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'studio'))
from waveod_studio.protocol import Pedal                    # noqa: E402

CMD = 0x1F00002D
CHUNK = 2048
RAW = 2147483648.0
CLIP = int(0.95 * RAW)                          # -0.45 dBFS: the converter's limit


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out', nargs='?')
    ap.add_argument('--probe', metavar='SENT')
    ap.add_argument('--level', type=float, default=3.75 / 4.2254)
    ap.add_argument('--type', type=int, default=0)
    ap.add_argument('--port')
    a = ap.parse_args()
    with Pedal(a.port, timeout=4.0) as p:
        info = p.info()
        print('pedal: %s, protocol %d' % (info['version'], info['protocol']))
        t = time.time()
        if a.probe:
            s = open(a.probe, 'rb').read()             # the ramp and the sweep, the loudest parts
            x = s[:4 * int(5.5 * 44100)] + s[4 * 23 * 44100:4 * int(28.3 * 44100)]
            n = len(x) // 4
            try:
                for first in range(0, n, CHUNK):
                    c = min(CHUNK, n - first)
                    p.request(CMD, struct.pack('<III', 3, first, c) + x[4 * first:4 * (first + c)], timeout=10)
                r = p.request(CMD, struct.pack('<II', 4, n), timeout=60)
            finally:
                p.request(CMD, struct.pack('<I', 2), timeout=10)
            magic, res, peak, ms, n = struct.unpack_from('<IiIII', r)
            db = 20 * __import__('math').log10(max(peak, 1) / RAW)
            print('probe: result %d, return peak %.1f dBFS%s' % (res, db, '  CLIPPED' if peak >= CLIP else ''))
            sys.exit(2 if peak >= CLIP else 0)
        r = p.request(CMD, struct.pack('<IfI', 0, a.level, a.type), timeout=300)
        magic, res, peak, ms, n = struct.unpack_from('<IiIII', r)
        print('record: result %d, return peak %.1f dBFS, %.1f s, %d frames' %
              (res, 20 * __import__('math').log10(max(peak, 1) / RAW), ms / 1000, n))
        if res:
            sys.exit(1)
        if peak >= CLIP:
            p.request(CMD, struct.pack('<I', 2), timeout=10)
            print('the return clipped: lower the device\'s output and record again')
            sys.exit(2)
        data = bytearray()
        try:
            for first in range(0, n, CHUNK):
                c = min(CHUNK, n - first)
                b = p.request(CMD, struct.pack('<III', 1, first, c), timeout=10)
                if len(b) != 4 * c:
                    raise RuntimeError('read at %d: %d bytes' % (first, len(b)))
                data += b
        finally:
            p.request(CMD, struct.pack('<I', 2), timeout=10)
        open(a.out, 'wb').write(data)
        print('fetched %d frames in %.1f s -> %s' % (n, time.time() - t, a.out))


if __name__ == '__main__':
    main()
