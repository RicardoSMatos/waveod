"""The USB device in emulation: enumeration, audio class requests, isochronous streaming, MIDI.

    python tools/check_usb.py FIRMWARE.bin [--elf build/fw/waveod.elf]

Boots the firmware in tools/emu.py, whose ChipIdea model runs the real driver (board/qme200/usb_dcd.c), and
plays the host: bus reset, descriptors (checked against the original's identity and layout), address,
configuration, the UAC2 clock / feature unit requests, both streams at 24 bits (recording packet sizes and
contents, playback reaching the converters through the monitor and re-amp paths), and the MIDI endpoints.
Needs the 'unicorn' package (PYTHONPATH).
"""
import argparse
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emu

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEVICE = bytes.fromhex('12010002ef020140ef84820201010102' '0301')


def setup(rtype, req, value=0, index=0, length=0):
    return struct.pack('<BBHHH', rtype, req, value, index, length)


class Checks:
    def __init__(self):
        self.failed = 0

    def __call__(self, ok, what, detail=''):
        print('%s  %s%s' % ('ok  ' if ok else 'FAIL', what, (': ' + detail) if detail and not ok else ''))
        self.failed += not ok


def descriptors(cfg):
    out, i = [], 0
    while i < len(cfg):
        n = cfg[i]
        if n < 2:
            return None
        out.append(cfg[i:i + n])
        i += n
    return out if i == len(cfg) else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('fw')
    ap.add_argument('--elf', default=os.path.join(ROOT, 'build', 'fw', 'waveod.elf'))
    a = ap.parse_args()
    check = Checks()
    b = emu.Board(a.fw, a.elf)
    check(b.run_ms(400), 'boot', '; '.join(b.faults))
    u = b.usb
    check(b.regs.get(emu.USB_USBCMD, 0) & 1 == 1, 'attached (USBCMD.RS)')
    check(emu.USB_IRQ in b.nvic, 'USB interrupt enabled')

    u.bus_reset()
    d = u.control(setup(0x80, 6, 0x0100, 0, 64))
    check(d == DEVICE, 'device descriptor', d.hex() if d else 'stalled')
    check(u.control(setup(0x00, 5, 9)) == b'', 'SET_ADDRESS')
    check(b.regs.get(emu.USB1 + 0x154, 0) == (9 << 25 | 1 << 24), 'address register')
    q = u.control(setup(0x80, 6, 0x0600, 0, 10))
    check(q is not None and len(q) == 10 and q[1] == 6, 'device qualifier')
    head = u.control(setup(0x80, 6, 0x0200, 0, 9))
    check(head is not None and head[:2] == b'\x09\x02', 'configuration header')
    total = struct.unpack_from('<H', head, 2)[0] if head else 0
    cfg = u.control(setup(0x80, 6, 0x0200, 0, 0xffff))
    check(cfg is not None and len(cfg) == total == 0x1b5, 'configuration 6-In 4-Out (437 bytes)',
          '%s bytes' % (len(cfg) if cfg else None))
    ds = descriptors(cfg or b'')
    check(ds is not None, 'configuration parses')
    if ds:
        eps = sorted(d[2] for d in ds if d[1] == 5)
        check(eps == [0x01, 0x01, 0x03, 0x81, 0x81, 0x83], 'endpoints', str([hex(e) for e in eps]))
        ifs = sorted({(d[2], d[3]) for d in ds if d[1] == 4})
        check(ifs == [(0, 0), (1, 0), (1, 1), (1, 2), (2, 0), (2, 1), (2, 2), (3, 0)], 'interfaces')
    names = []
    for i in range(1, 7):
        s = u.control(setup(0x80, 6, 0x0300 | i, 0x409, 255))
        names.append(s[2:].decode('utf-16-le') if s else None)
    check(names[:2] == ['Sonicake', 'Matribox II PRO'] and names[5] == 'Matribox II PRO MIDI', 'strings', str(names))
    check(u.control(setup(0x80, 6, 0x0307, 0x409, 255)) is None, 'no string 7 (stall)')
    check(u.control(setup(0x80, 6, 0x0f00, 0, 5)) is None, 'no BOS descriptor (stall)')

    check(u.control(setup(0x00, 9, 1)) == b'', 'SET_CONFIGURATION 1')
    check(u.control(setup(0x80, 8, 0, 0, 1)) == b'\x01', 'GET_CONFIGURATION')
    check(u.next_td(0x03) is not None, 'MIDI OUT armed')

    # UAC2: clock source 0x11, feature units 0x09 (recording) / 0x0c (playback)
    f = u.control(setup(0xa1, 1, 0x0100, 0x1100, 4))
    check(f == struct.pack('<I', 44100), 'clock: 44.1 kHz', f.hex() if f else 'stalled')
    r = u.control(setup(0xa1, 2, 0x0100, 0x1100, 14))
    check(r == bytes.fromhex('010044ac000044ac000000000000'), 'clock range')
    # the rate the range has is taken; another is refused, and the clock goes on reporting the one it runs at
    check(u.control(setup(0x21, 1, 0x0100, 0x1100, 4), struct.pack('<I', 44100)) == b'', 'clock: SET 44.1 kHz')
    check(u.control(setup(0x21, 1, 0x0100, 0x1100, 4), struct.pack('<I', 48000)) is None, 'clock: SET 48 kHz stalls')
    f = u.control(setup(0xa1, 1, 0x0100, 0x1100, 4))
    check(f == struct.pack('<I', 44100), 'clock: still 44.1 kHz after SET 48 kHz', f.hex() if f else 'stalled')
    v = u.control(setup(0xa1, 1, 0x0201, 0x0900, 2))
    check(v == b'\0\0', 'recording channel 1 volume 0 dB')
    r = u.control(setup(0xa1, 2, 0x0201, 0x0c00, 8))
    check(r == struct.pack('<Hhhh', 1, -60 * 256, 0, 128), 'volume range -60..0 dB', r.hex() if r else 'stalled')
    check(u.control(setup(0x21, 1, 0x0201, 0x0c00, 2), struct.pack('<h', -20 * 256)) == b'',
          'playback channel 1 volume -> -20 dB')
    check(u.control(setup(0xa1, 1, 0x0201, 0x0c00, 2)) == struct.pack('<h', -20 * 256),
          'playback channel 1 volume reads -20 dB')
    check(u.control(setup(0x21, 1, 0x0201, 0x0c00, 2), struct.pack('<h', 100)) == b'', 'volume above the range')
    check(u.control(setup(0xa1, 1, 0x0201, 0x0c00, 2)) == b'\0\0', 'is held at 0 dB')
    check(u.control(setup(0xa1, 1, 0x0208, 0x0900, 2)) is None, 'no recording channel 8 (stall)')

    # recording at 24 bits (alternate setting 2): 6 channels x 4 bytes, 5 or 6 frames per microframe
    check(u.control(setup(0x01, 11, 2, 1)) == b'', 'recording on (interface 1 alt 2)')
    check(u.control(setup(0x01, 11, 2, 2)) == b'', 'playback on (interface 2 alt 2)')
    phase, frames, sizes, bad, rec = 0, 0, [], 0, []
    out_frames, uframes = [], 0.0
    for blk in range(150):
        # 64 frames of playback per block: channel 1 a 500 Hz tone, channel 3 silent
        while sum(out_frames) < 64 * (blk + 1) + 80:
            n = 6 if len(out_frames) % 2 else 5
            pk = b''
            for i in range(n):
                t = sum(out_frames) + i
                pk += struct.pack('<4i', int(0.2 * 2 ** 31 * math.sin(2 * math.pi * 500 * t / 44100)), 0, 0, 0)
            if not u.transfer_out(0x01, pk):
                break
            out_frames.append(n)
        b.audio_block(phase, freq=0.0, level=0.0)
        phase += 1
        uframes += 64 / 44100 * 8000                # the microframes of one block (11.6)
        while uframes >= 1:
            uframes -= 1
            p = u.transfer_in(0x81)
            if p is None:
                break
            if len(p) % 24:
                bad += 1
            sizes.append(len(p) // 24)
            rec.append(p)
    check(b.faults == [], 'no faults while streaming', '; '.join(b.faults))
    check(bad == 0, 'recording packets hold whole frames')
    steady = sizes[100:]
    check(steady and set(steady) <= {5, 6}, 'recording packets of 5 or 6 frames', str(sorted(set(sizes))))
    rate = sum(steady) / len(steady) * 8000 if steady else 0
    check(abs(rate - 44100) < 300, 'recording rate', '%.0f frames/s' % rate)
    # the playback tone reaches the outputs (monitor path) and the final-mix recording channels 5 / 6
    _, dac = b.audio_block(phase, freq=0.0, level=0.0)
    peak = max(abs(x) for x in dac[0::4]) / 2 ** 31
    check(peak > 0.01, 'playback tone at the outputs', 'peak %.4f' % peak)
    mix = [struct.unpack_from('<6i', p, 24 * i)[4] for p in rec[-40:] for i in range(len(p) // 24)]
    check(mix and max(abs(x) for x in mix) > 0.05 * 2 ** 31, 'playback tone in recording channel 5')

    # the computer's volume in dB: the tone at the outputs, master and channel 1 added up, silence, and full again
    def out_peak(master, channel):
        nonlocal phase
        u.control(setup(0x21, 1, 0x0200, 0x0c00, 2), struct.pack('<h', master))
        u.control(setup(0x21, 1, 0x0201, 0x0c00, 2), struct.pack('<h', channel))
        top, start = 0, sum(out_frames)
        for blk in range(24):
            while sum(out_frames) < start + 64 * (blk + 1):
                n = 6 if len(out_frames) % 2 else 5
                pk = b''
                for i in range(n):
                    t = sum(out_frames) + i
                    pk += struct.pack('<4i', int(0.2 * 2 ** 31 * math.sin(2 * math.pi * 500 * t / 44100)), 0, 0, 0)
                if not u.transfer_out(0x01, pk):
                    break
                out_frames.append(n)
            _, dac = b.audio_block(phase, freq=0.0, level=0.0)
            phase += 1
            if blk >= 16:
                top = max(top, max(abs(x) for x in dac[0::4]))
        return top
    ref = out_peak(0, 0)
    for master, channel, want in ((-20 * 256, 0, -20), (0, -20 * 256, -20), (-6 * 256, -6 * 256, -12)):
        got = 20 * math.log10(max(out_peak(master, channel), 1) / max(ref, 1))
        check(abs(got - want) < 0.5, 'playback at master %d dB, channel %d dB' % (master // 256, channel // 256),
              '%.2f dB' % got)
    quiet = out_peak(-32768, 0)
    check(quiet < ref * 1e-3, 'playback volume 0x8000 is silence', '%d of %d' % (quiet, ref))
    check(abs(out_peak(0, 0) / max(ref, 1) - 1) < 0.02, 'back at 0 dB')
    check(u.control(setup(0x01, 11, 0, 1)) == b'' and u.control(setup(0x01, 11, 0, 2)) == b'', 'streams off')

    # a Samsung tablet (Exynos) cuts 44 frames per millisecond in 8 equal packets, 5.5 frames each: the frames are put
    # together again, and the 44000 frames a second are resampled. A 500 Hz tone on playback 1, the others silent:
    # what is not that tone at the output in the last blocks, over it, and the peak of recording 3 (the chain)
    def split_frames(frame, blocks, alt):
        nonlocal phase
        u.control(setup(0x01, 11, alt, 1))
        check(u.control(setup(0x01, 11, alt, 2)) == b'', 'split frames: playback on, %d-byte frames' % frame)
        data, sent, uf, dac, chain = b'', 0, 0.0, [], 0
        for blk in range(blocks):
            uf += 64 / 44100 * 8000
            while uf >= 1:
                uf -= 1
                while len(data) < frame * 11 // 2:
                    v = int(0.2 * 2 ** 31 * math.sin(2 * math.pi * 500 * sent / 44100))
                    data += struct.pack('<%di' % (frame // 4), v, *[0] * (frame // 4 - 1))
                    sent += 1
                u.transfer_out(0x01, data[:frame * 11 // 2])
                data = data[frame * 11 // 2:]
                p = u.transfer_in(0x81)
                if frame == 16 and p and blk > 20:
                    chain = max([chain] + [abs(struct.unpack_from('<6i', p, 24 * i)[2]) for i in range(len(p) // 24)])
            dac += b.audio_block(phase, freq=0.0, level=0.0)[1][0::4]
            phase += 1
        u.control(setup(0x01, 11, 0, 1))
        u.control(setup(0x01, 11, 0, 2))
        x = dac[-882:]                      # ten periods
        s, c = (2 / 882 * sum(v * fn(2 * math.pi * 500 * i / 44100) for i, v in enumerate(x))
                for fn in (math.sin, math.cos))
        rest = [v - s * math.sin(2 * math.pi * 500 * i / 44100) - c * math.cos(2 * math.pi * 500 * i / 44100)
                for i, v in enumerate(x)]
        return math.sqrt(2 * sum(v * v for v in rest) / 882) / max(math.hypot(s, c), 1), chain / 2 ** 31
    rest, chain = split_frames(16, 150, 2)
    check(rest < 0.1, 'split frames, 6-In 4-Out: a clean tone', 'the rest %.3f of it' % rest)
    check(chain < 1e-4, 'split frames, 6-In 4-Out: playback 1 stays out of the chain', 'peak %.5f' % chain)

    # a host that sends whole frames and, once, a packet with half a frame too many: the channels are back in place from
    # the second whole packet on, so the tone on playback 1 does not stay on playback 3 (the chain); read once the
    # preset's delay and reverb have died away
    u.control(setup(0x01, 11, 2, 1))
    u.control(setup(0x01, 11, 2, 2))
    sent, uf, count, before, after = 0, 0.0, 0, 0, 0
    for blk in range(340):
        uf += 64 / 44100 * 8000
        while uf >= 1:
            uf -= 1
            pk = b''
            for i in range(6 if count % 2 else 5):
                pk += struct.pack('<4i', int(0.2 * 2 ** 31 * math.sin(2 * math.pi * 500 * sent / 44100)), 0, 0, 0)
                sent += 1
            u.transfer_out(0x01, pk + bytes(8) if count == 600 else pk)
            count += 1
            p = u.transfer_in(0x81)
            top = max((abs(struct.unpack_from('<6i', p, 24 * i)[2]) for i in range(len(p) // 24)), default=0) if p else 0
            if 300 < count <= 600:
                before = max(before, top)
            elif count > 3600:
                after = max(after, top)
        b.audio_block(phase, freq=0.0, level=0.0)
        phase += 1
    u.control(setup(0x01, 11, 0, 1))
    u.control(setup(0x01, 11, 0, 2))
    check(count > 3800 and before / 2 ** 31 < 1e-4, 'whole frames: playback 1 stays out of the chain',
          'peak %.5f' % (before / 2 ** 31))
    check(after / 2 ** 31 < 1e-4, '... also after one packet with half a frame', 'peak %.5f' % (after / 2 ** 31))

    # re-amping: playback 3 joins the guitar into the chain at unity whatever the computer's playback volume
    # (waveod; the original scales it): the processed recording (channel 3) with a tone on playback 3, the playback
    # master volume at 0 dB and then at -60 dB, the same
    def reamp_peak(volume):
        nonlocal phase
        check(u.control(setup(0x21, 1, 0x0200, 0x0c00, 2), struct.pack('<h', volume * 256)) == b'',
              'playback master volume -> %d dB' % volume)
        u.control(setup(0x01, 11, 2, 1))
        u.control(setup(0x01, 11, 2, 2))
        sent, got, uf = [], [], 0.0
        for blk in range(120):
            while sum(sent) < 64 * (blk + 1) + 80:
                n = 6 if len(sent) % 2 else 5
                pk = b''
                for i in range(n):
                    t = sum(sent) + i
                    pk += struct.pack('<4i', 0, 0, int(0.1 * 2 ** 31 * math.sin(2 * math.pi * 220 * t / 44100)), 0)
                if not u.transfer_out(0x01, pk):
                    break
                sent.append(n)
            b.audio_block(phase, freq=0.0, level=0.0)
            phase += 1
            uf += 64 / 44100 * 8000
            while uf >= 1:
                uf -= 1
                p = u.transfer_in(0x81)
                if p is None:
                    break
                got.append(p)
        u.control(setup(0x01, 11, 0, 1))
        u.control(setup(0x01, 11, 0, 2))
        ch3 = [struct.unpack_from('<6i', p, 24 * i)[2] for p in got[-60:] for i in range(len(p) // 24)]
        return max((abs(x) for x in ch3), default=0) / 2 ** 31
    full, low = reamp_peak(0), reamp_peak(-60)
    check(full > 1e-3, 're-amp tone in the processed recording', 'peak %.5f' % full)
    check(full > 0 and abs(20 * math.log10(max(low, 1e-9) / full)) < 1.0,
          're-amp level the same at playback volume -60 dB', '%.5f vs %.5f' % (low, full))
    u.control(setup(0x21, 1, 0x0200, 0x0c00, 2), struct.pack('<h', 0))

    # "2-In 2-Out": asked for through the editor protocol (global setting 0x0600 = 1, a SysEx on the MIDI port)
    msg = struct.pack('<II', 0x11000001, 12) + bytes([8 + 17]) + struct.pack('<II', 0x0600, 1) + b'\x11\0\0'
    nib = bytes(x for byte in msg for x in (byte >> 4, byte & 15))
    sysex = bytes([0xF0, 0x21, 0x25, 0x4D, 0x50, 0, 0, sum(nib) & 0x7f, 0x12, len(msg) & 0x7f, len(msg) >> 7, 0, 0]) + \
        nib + b'\xf7'
    ev = b''
    for i in range(0, len(sysex), 3):
        part = sysex[i:i + 3]
        cin = 0x4 if len(sysex) - i > 3 else 0x4 + len(part)
        ev += bytes([cin]) + part.ljust(3, b'\0')
    check(u.transfer_out(0x03, ev), 'mode change sent over MIDI')
    b.run_ms(50)
    check(b.regs.get(emu.USB_USBCMD, 0) & 1 == 0, 'the pedal leaves the bus')
    b.run_ms(400)
    check(b.regs.get(emu.USB_USBCMD, 0) & 1 == 1, 'and comes back')
    u.bus_reset()
    u.control(setup(0x00, 5, 3))
    cfg = u.control(setup(0x80, 6, 0x0200, 0, 0xffff))
    ds = descriptors(cfg or b'')
    check(cfg is not None and len(cfg) == 0xf7 and ds is not None, 'configuration 2-In 2-Out (247 bytes)')
    if ds:
        check(sorted({d[2] for d in ds if d[1] == 4}) == [0, 1, 2], 'three interfaces, no MIDI')
    check(u.control(setup(0x00, 9, 1)) == b'' and u.next_td(0x03) is None, 'configured, no MIDI endpoint')
    check(u.control(setup(0x01, 11, 1, 1)) == b'', 'stereo recording on')
    got = []
    for blk in range(30):
        b.audio_block(phase, freq=0.0, level=0.0)
        phase += 1
        for _ in range(11):
            p = u.transfer_in(0x81)
            if p is not None:
                got.append(len(p))
    check(got and all(n % 8 == 0 for n in got) and set(n // 8 for n in got[40:]) <= {5, 6},
          'stereo packets of 5-6 frames x 8 bytes', str(sorted(set(got))))

    u.control(setup(0x01, 11, 0, 1))
    rest, _ = split_frames(8, 700, 1)       # a second: the ring would have run dry
    check(rest < 0.1, 'split frames, 2-In 2-Out: a clean tone', 'the rest %.3f of it' % rest)

    print('%d failed' % check.failed)
    sys.exit(1 if check.failed else 0)


if __name__ == '__main__':
    main()
