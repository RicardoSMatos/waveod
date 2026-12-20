"""The long IR 2 Clone (blocks/clone/clone.c clone_long_block, docs/clone_import.md) in the ARM emulator, against the
same code built for the PC.

    python tools/check_clone_long.py FW.bin CAPTURE [--elf build/fw/waveod.elf]

CAPTURE is a Clone capture file (.tone, .clo). The whole firmware runs in tools/emu.py, reached through its USB MIDI
port like waveod Studio:
  1. the capture goes into Clone slot 1 as the Studio's import writes it (waveod_studio/clonecap.py: marked WVCL),
     and into slot 2 as the same bytes marked as the original's own capture; the slots read back with protocol 6;
  2. a preset with just the Clone block plays slot 1: a tone that changes pitch and level, Gain and Treble moved
     halfway through; every call of the long Clone's process is recorded (input, knobs, output);
  3. tools/clone_host.c (the same sources for the PC) replays the calls: the outputs must be the same bits;
  4. the cost in instructions per audio block, against the same preset without the block and against slot 2 on the
     original's Clone module (which is not the long Clone: that one is not loaded for it).
Needs unicorn and the host clang (tools/wvbuild.py).
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, 'studio'))
import check_blocks as cb                                   # noqa: E402
import check_editor as ce                                   # noqa: E402
import check_nam as cn                                      # noqa: E402
import wvbuild                                              # noqa: E402
from waveod_studio import clonecap, protocol                # noqa: E402
from waveod_studio.protocol import Pedal                    # noqa: E402

PRESET = 22
failures = 0


def check(cond, what):
    global failures
    print('%-5s %s' % ('ok' if cond else 'FAIL', what))
    failures += 0 if cond else 1


class Recorder(cn.Recorder):
    """check_nam's, on the long Clone's descriptor"""

    def __init__(self, b):
        from unicorn import UC_HOOK_CODE
        self.b, uc = b, b.uc
        desc = b.sym('clone_long_block')
        self.init_at, self.process_at = (struct.unpack('<I', uc.mem_read(desc + o, 4))[0] & ~1 for o in (36, 40))
        self.inits, self.calls, self.pending, self.ret_hook = 0, [], None, None
        uc.hook_add(UC_HOOK_CODE, self.on_init, begin=self.init_at, end=self.init_at)
        uc.hook_add(UC_HOOK_CODE, self.on_process, begin=self.process_at, end=self.process_at)


def replay(exe, cap, calls, init_knobs, tmp):
    cp, cl, out = (os.path.join(tmp, 'long' + s) for s in ('.cap', '.calls', '.out'))
    open(cp, 'wb').write(cap)
    with open(cl, 'wb') as f:
        f.write(struct.pack('<I15f', len(calls), *init_knobs))
        for c in calls:
            f.write(struct.pack('<HBB15f', c['frames'], c['enabled'], 0, *c['knobs']))
            f.write(struct.pack('<%df' % len(c['input']), *c['input']))
    r = subprocess.run([exe, cp, cl, out], capture_output=True, text=True)
    if r.returncode:
        sys.exit('clone_host: ' + r.stderr)
    d = open(out, 'rb').read()
    return list(struct.unpack('<%df' % (len(d) // 4), d))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('fw')
    ap.add_argument('capture')
    ap.add_argument('--elf', default=os.path.join(ROOT, 'build', 'fw', 'waveod.elf'))
    a = ap.parse_args()
    src = clonecap.load(a.capture)
    cap = clonecap.slot_data(src)
    orig = b'VTSI' + cap[4:]
    info = clonecap.info(src)
    print('%s: IR 1 %d taps, IR 2 %d (the slot keeps %d), levels brought over: %s' %
          (os.path.basename(a.capture), info['ir1'], info['ir2'], info['kept'], info['levels']))
    ids = cn.clone_ids(a.fw)
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, 'clone_host.exe')
        src_dir = os.path.join(ROOT, 'src')
        wvbuild.host_compile(exe, [os.path.join(HERE, 'clone_host.c'), os.path.join(src_dir, 'blocks', 'clone', 'clone.c')],
                             ['-I', src_dir, '-I', os.path.join(src_dir, 'sdk')], cwd=tmp)
        w = ce.Waveod(a.fw, a.elf)
        pedal = Pedal(transport=cb.Transport(w), timeout=60)
        rec = Recorder(w.b)
        pedal.write_clone(0, 'Long IR', cap)
        pedal.write_clone(1, 'Original', orig)
        slots = pedal.clones()
        kinds = [(s['kind'], s['name']) for s in slots[:2]]
        check(kinds == [(protocol.CLONE_LONG, 'Long IR'), (protocol.CLONE_ORIGINAL, 'Original')],
              'the slots as the Studio reads them (protocol 6): %s' % [protocol.CLONE_KINDS[k] for k, _ in kinds])
        _, data = pedal.get(0)
        base = cb.empty(data)
        pedal.put(cb.EMPTY, base)
        knobs = {cn.K_GAIN: 50, cn.K_VOLUME: 50, cn.K_BASS: 50, cn.K_MIDDLE: 50, cn.K_TREBLE: 50}
        plain = cn.play(w, pedal, rec, cb.EMPTY, count=6)
        pedal.put(PRESET, cn.with_clone(base, ids[0], knobs))
        inits = rec.inits
        cost = cn.play(w, pedal, rec, PRESET, {cn.K_GAIN: 72, cn.K_TREBLE: 35}, count=6)
        calls = rec.calls
        check(rec.inits == inits + 1 and len(calls) >= cn.BLOCKS - 10,
              'slot 1: the long Clone loaded once, %d calls recorded' % len(calls))
        out = replay(exe, cap, calls, [float(knobs.get(i, 0)) for i in range(15)], tmp)
        arm = [v for c in calls for v in c['output']]
        peak = max(abs(v) for v in arm) if arm else 0.0
        moved = any(c['knobs'][cn.K_GAIN] == 72 for c in calls)
        same = out == arm
        diff = '' if same else ', first difference at sample %d' % next(
            (i for i, (p, q) in enumerate(zip(out, arm)) if p != q), min(len(out), len(arm)))
        check(same and peak > 0.01 and moved, 'slot 1: the PC build gives the emulator\'s bits (%d samples, peak %.3f, '
              'knobs moved: %s)%s' % (len(arm), peak, moved, diff))
        pedal.put(PRESET + 1, cn.with_clone(base, ids[1], knobs))
        inits = rec.inits
        cost_orig = cn.play(w, pedal, rec, PRESET + 1, count=6)
        check(rec.inits == inits, 'slot 2 (the original\'s format): the original\'s Clone module, not the long one')
        print('      instructions per audio block: long Clone %+d, the original\'s module %+d (against no block)' %
              (cost - plain, cost_orig - plain))
    print('%d failed' % failures)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
