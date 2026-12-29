"""The fast update (usb/fastupdate.py) on a port that another program uses too, as CoreMIDI allows on macOS: its
requests arrive between the packets of the update's messages. The pedal is simulated with the reassembly of
src/editor/link.c, which has one buffer for whatever arrives. Nothing is written (a dry run). No pedal and no firmware
file needed.

    python tests/test_fastupdate.py
"""
import os
import random
import struct
import sys
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

from waveod_studio.usb import fastupdate as F       # noqa: E402
from waveod_studio.usb import htmidi                # noqa: E402
from waveod_studio.usb import qmeupdate as U        # noqa: E402

FOREIGN = htmidi.packets(htmidi.message(0x1F000028), htmidi.FLAG_REQ)[0]   # what a running Studio asks all the time


class Img:
    def __init__(self):
        rnd = random.Random(1)
        self.sections = {loc: rnd.randbytes(600_000 if loc == F.SECTIONS[0] else 16) for loc in F.SECTIONS}


class Pedal:
    """the port and the pedal behind it; `every`: another program's request after so many of our packets"""
    def __init__(self, every=0):
        self.every, self.count = every, 0
        self.rx, self.total, self.got = bytearray(), 0, 0
        self.section, self.state = bytearray(), F.IDLE
        self.naks, self.out, self.nak_count, self.longest = [], [], 0, 0

    def send(self, p):
        self.packet(p)
        self.count += 1
        if self.every and self.count % self.every == 0:
            self.packet(FOREIGN)

    def receive(self):
        out, self.out = self.out, []
        return out

    def packet(self, p):
        """link.c's packet()"""
        total, off = p[9] | p[10] << 7, p[11] | p[12] << 7
        data = bytes(p[i] << 4 | p[i + 1] for i in range(13, len(p) - 1, 2))
        if off != self.got:
            self.got = self.total = 0
            self.nak(total, off)
            if off:
                return
        if off == 0:
            self.total, self.got, self.rx = total, 0, bytearray()
        self.rx += data
        self.got += len(data)
        if self.got == self.total:
            self.got = self.total = 0
            cmd, n = struct.unpack_from('<II', self.rx, 0)
            self.message(cmd, htmidi.lzo1x_decompress(self.rx[8:8 + n]) if n else b'')

    def nak(self, total, off):
        self.nak_count += 1
        self.naks.append(bytes([0xF0]) + htmidi.HDR + bytes([0, htmidi.FLAG_NAK, total & 0x7F, total >> 7,
                                                             off & 0x7F, off >> 7, 0xF7]))

    def message(self, cmd, payload):
        if cmd == F.DATA:
            s, off = struct.unpack_from('<II', payload, 0)
            self.longest = max(self.longest, len(payload) - 8)
            if self.state == F.RECEIVING and s == 0 and off == len(self.section):
                self.section += payload[8:]
        elif cmd in (F.BEGIN, F.STATUS):
            if cmd == F.BEGIN:
                self.state, self.section = F.RECEIVING, bytearray()
            elif struct.unpack_from('<I', payload, 0)[0] == 1:
                self.state = F.IDLE
            st = struct.pack('<22I', F.MAGIC, 0, self.state, 0, 1, 0b1110, 0, 0, len(self.section), 16, 16, 16,
                             0, 0, 0, 0, 0, 0, 0, 1 << 23, 0x2000, 0)
            # a NAK of the data sent before is still on its way when the status is asked for: it arrives first
            self.out += self.naks + htmidi.packets(htmidi.message(cmd, st))
            self.naks = []


failed = 0


def check(cond, what):
    global failed
    print('%s  %s' % ('ok  ' if cond else 'FAIL', what))
    failed += not cond


def run(every):
    pedal, img, lines = Pedal(every), Img(), []
    try:
        F.update(pedal, img, log=lines.append, dry=True)
    except F.Unsupported as e:
        lines.append(str(e))
    return pedal, pedal.section == img.sections[F.SECTIONS[0]], lines


pedal, whole, lines = run(0)
check(whole and not pedal.nak_count, 'alone on the port: the whole section arrives, no NAK')
check(pedal.longest == 0x2000, 'alone on the port: long messages (%d bytes)' % pedal.longest)
check(len(htmidi.packets(htmidi.message(F.DATA, bytes(8 + F.ONE_PACKET)))) == 1, 'a one-packet message is one')



class Paced(Pedal):
    """a port with a pause between messages, like macOS's; `lose`: a packet sent without the pause goes missing"""
    def __init__(self, lose=0):
        super().__init__()
        self.gap, self.lose, self.data_gaps = 0.002, lose, []

    def send(self, p):
        if p[8] == htmidi.FLAG_DATA:
            self.data_gaps.append(self.gap)
            if not self.gap and len(self.data_gaps) == self.lose:
                return
        super().send(p)


for lose in (0, 100):
    pedal, img = Paced(lose), Img()
    F.update(pedal, img, dry=True)
    check(pedal.section == img.sections[F.SECTIONS[0]] and pedal.gap == 0.002,
          'a paced port%s: the whole section arrives, the pause restored' % (', one packet lost' if lose else ''))
    check(pedal.data_gaps[0] == 0 and (pedal.data_gaps[-1] == 0.002) == bool(lose),
          'a paced port%s' % (': after the loss the data is paced again' if lose else ': the data goes with no pause'))

for every in (40, 7):                               # a request in the middle of every message of 45 packets
    pedal, whole, lines = run(every)
    check(pedal.nak_count and whole, 'another program asks every %d packets: the whole section arrives%s' %
          (every, '' if whole else ' (%s)' % lines[-1]))

sys.exit(1 if failed else 0)
