"""The firmware update the application writes itself (src/fw/fw_update.c, src/editor/wv_fw_msgs.c), end to end in
the emulator: waveod Studio's sender (studio/waveod_studio/usb/fastupdate.py) talks to the firmware over the
emulated USB, the firmware drives the emulated flash chip, and the flash is compared with the file afterwards.

  python tools/check_fwupdate.py FW.bin [--full]

FW.bin runs in the emulator and is what its flash holds (tools/buildfw.py writes the ELF beside it). The updates
are variations of it: the same file (nothing is written), a byte of the factory presets (two sectors), half a
block of them and a byte of the IRs (a block erase), and with --full a different application (2 MB sent; slow).
Every run checks the flash against the new file, the bootloader's mark, that the pedal asked for a restart, and
that nothing outside the four sections' parts was written.
"""
import os, struct, sys, time as real_time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sys.path.insert(0, os.path.join(ROOT, 'studio'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_editor as ce, emu, mkfw  # noqa: E402
from waveod_studio import emulated  # noqa: E402
from waveod_studio.usb import fastupdate as F, htmidi, qmeupdate as U  # noqa: E402

ce.htmidi = htmidi
BASE = (0x20000, 0x480000, 0x700000, 0x440000)          # the sections in the file's order
PARTS = ((0x20000, 0x2A0000), (0x440000, 0x73F000))     # all they may touch (the IRs end at 0x73F000)
MARK = b'\x5a\x5a\x5a\x5a\xff\xff\xff\xff'


class Port(emulated.EmuTransport):
    def __init__(self, fw, elf, flash):
        self.ce = ce
        self.w = ce.Waveod(fw, elf, flash)
        self.stream = bytearray()


class Clock:
    """the emulated pedal's time for the sender's timeouts and waits"""

    def __init__(self, port):
        self.b = port.w.b
        self.alone = 0.0                            # s the sender waited on a pedal that had restarted

    def time(self):
        return self.b.emu_ms / 1000.0 + self.alone

    def sleep(self, s):
        if self.b.reset_req:                        # the chip stopped: only the sender's time goes on
            self.alone += s
        else:
            self.b.run_ms(max(s * 1000.0, 1.0))


def variant(data, edits):
    """the file with bytes changed: edits = [(section, offset, xor)]"""
    header, secs = mkfw.read_frmw(data)
    secs = [bytearray(s) for s in secs]
    for s, off, x in edits:
        secs[s][off] ^= x
    return mkfw.pack_frmw(bytearray(header), [bytes(s) for s in secs])


def run(name, fw, elf, new, expect):
    t0 = real_time.time()
    _, old = mkfw.read_frmw(open(fw, 'rb').read())
    port = Port(fw, elf, {0x20000: MARK + old[0][8:]})          # as the bootloader's update left it
    b = port.w.b
    htmidi.time = F.time = Clock(port)
    before = bytes(b.uc.mem_read(emu.FLASH, 0x800000))
    b.flash_log.clear()
    img = U.Image(new)
    log = []
    r = F.update(port, img, log=log.append)
    st = r['status']
    for _ in range(400):                                        # the restart comes 1.5 s after the end
        if b.reset_req or not r['written']:
            break
        b.run_ms(10)
    after = bytes(b.uc.mem_read(emu.FLASH, 0x800000))
    _, secs = mkfw.read_frmw(new)
    bad = []
    for s, base in enumerate(BASE):
        want = (MARK + secs[s][8:]) if s == 0 else secs[s]
        if after[base:base + len(want)] != want:
            bad.append('section %d is not the file\'s' % s)
    outside = [i for i in range(0, 0x800000, 0x1000)
               if not any(lo <= i < hi for lo, hi in PARTS) and after[i:i + 0x1000] != before[i:i + 0x1000]]
    if outside:
        bad.append('written outside the sections: %s' % ', '.join('%#x' % i for i in outside[:8]))
    low = min((e[1] if e[0] != 'refused' else e[2] for e in b.flash_log), default=0x20000)
    if low < 0x20000:
        bad.append('a flash command at %#x' % low)
    if any(e[0] == 'refused' for e in b.flash_log):
        bad.append('the chip refused a command: %r' % [e for e in b.flash_log if e[0] == 'refused'][:3])
    if b.faults:
        bad.append('faults: %s' % '; '.join(b.faults[:4]))
    ops = {k: sum(1 for e in b.flash_log if e[0] == k) for k in ('erase', 'erase64', 'program')}
    got = dict(written=r['written'], sectors=r['sectors'], erase=ops['erase'], erase64=ops['erase64'])
    for k, v in expect.items():
        if got[k] != v:
            bad.append('%s is %r, expected %r' % (k, got[k], v))
    if r['written'] and b.reset_req != 'AIRCR':
        bad.append('no restart asked for (%r)' % b.reset_req)
    if not r['written'] and (ops['erase'] or ops['erase64'] or ops['program']):
        bad.append('flash commands with nothing to write: %r' % ops)
    print('%-28s %s  sent %d bytes, %d sectors, %d sector + %d block erases, %d programs; pedal time %.1f s send, '
          '%.1f s write (%.0f s here)' % (name, 'FAIL' if bad else 'ok', r['sent'], r['sectors'], ops['erase'],
                                          ops['erase64'], ops['program'], r['seconds_send'], r['seconds_write'],
                                          real_time.time() - t0))
    for line in bad:
        print('    ' + line)
    if bad:
        print('    status: %r' % st)
        print('    ' + '\n    '.join(log))
    return not bad


def main():
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('fw')
    ap.add_argument('--full', action='store_true', help='also a different application (2 MB sent; slow)')
    a = ap.parse_args()
    elf = emulated.firmware_elf(a.fw)
    data = open(a.fw, 'rb').read()
    _, secs = mkfw.read_frmw(data)
    tests = [
        ('the same file', data, dict(written=False, sectors=0, erase=0, erase64=0)),
        ('a byte of the presets', variant(data, [(3, 0x5123, 0x10)]), dict(written=True, sectors=1, erase=2, erase64=0)),
        ('half a block and an IR', variant(data, [(3, 0x10000 + 0x2000 * i + 9, 0x80) for i in range(8)] +
                                           [(2, 0x3e000 + 5, 0x01)]),
         dict(written=True, sectors=9, erase=2, erase64=1)),
    ]
    if a.full:
        # the drum machine's sounds at the end of the SDRAM image: every byte of 600 KB changed
        n = len(secs[0])
        tests.append(('another application', variant(data, [(0, n - 0x90000 + i, 0x01) for i in range(0, 0x80000, 1)]),
                      dict(written=True)))
    ok = True
    for name, new, expect in tests:
        ok &= run(name, a.fw, elf, new, expect)
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
