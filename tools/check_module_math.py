"""The maths a block's module is given (tools/wvfx.py build: sinf, cosf, expf, logf from the firmware's own source,
src/board/qme200/libm.c) against the firmware's own functions, bit for bit, both in the ARM emulator.

    python tools/check_module_math.py [--elf build/fw/waveod.elf]

A probe module that calls the four is built and run as engine/module_loader.c would place it (tools/wvfx_emu.py);
the firmware's are called straight from its ELF. The inputs: the special values, the multiples of pi / 4 where the
sine and the cosine change their sums, the ends of expf's range, the small and the large of logf, and random ones
between. Every result must be the same 32 bits (two NaNs are the same). A module built with other sums than the
firmware's would draw what the firmware does not, a pixel off.
"""
import argparse
import math
import os
import random
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wvbuild                                                      # noqa: E402
import wvfx_emu                                                     # noqa: E402
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB                  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_S0, UC_ARM_REG_C1_C0_2, \
    UC_ARM_REG_FPEXC, UC_CPU_ARM_MAX                                # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FRAMES = wvfx_emu.FRAMES
N = 320 * FRAMES                                # values of each function

PROBE = r'''
#include "sdk/wvfx.h"
#include "dsp/fmath.h"
static const struct wvfx_param params[] = { { "Fn", 0.0f, 1.0f, 1.0f, 0.0f, 0, 0, 0, 0, 0, "%.0f" } };
struct state { float unused; };
static int init(void *state, void *buffer, const struct wvfx_env *env, const float *knobs)
{
    (void)state; (void)buffer; (void)env; (void)knobs;
    return 0;
}
static void process(void *state, const struct wvfx_io *io)
{
    (void)state;
    float *x = io->io;
    const int fn = io->knobs[0] > 0.5f;
    for (int f = 0; f < io->frames; f++, x += 2) {
        x[0] = fn ? expf(x[0]) : sinf(x[0]);
        x[1] = fn ? logf(x[1]) : cosf(x[1]);
    }
}
const struct wvfx_desc math_probe_block = {
    .magic = WVFX_MAGIC, .abi = WVFX_ABI, .id = WVFX_ID(WVFX_FX, 0xDE6C), .menu = WVFX_FX, .nparams = 1, .flags = 0,
    .name = "Math Probe", .category = "User", .params = params, .state_size = sizeof(struct state),
    .buffer_size = 0, .init = init, .process = process, .poll = 0,
};
'''


def bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


def inputs():
    r = random.Random(20261228)
    trig = [0.0, -0.0, 1e-30, -1e-30, 0.5, 1.0, 1e4, -1e4, 1e6, 3e7, 4.1e8]
    for k in range(1, 400):
        trig += [k * math.pi / 4, -k * math.pi / 4, k * math.pi / 4 * (1 + 1e-6)]
    while len(trig) < N:
        trig.append(r.choice((-1, 1)) * 10 ** r.uniform(-12, 7.5))
    exp = [0.0, -0.0, 1.0, -1.0, 88.0, 88.7, 88.8, 89.0, -87.0, -103.0, -104.0, -110.0, 1e-10, -1e-10,
           0.34657359, 0.69314718, 1.0397208]
    while len(exp) < N:
        exp.append(r.uniform(-110, 92) if r.random() < 0.7 else r.choice((-1, 1)) * 10 ** r.uniform(-9, 1))
    log = [1.0, 0.5, 2.0, 1e-38, 1e-40, 1e-45, 3e38, 0.99999994, 1.0000001, 0.70710678, 1.41421356, 0.0, -1.0]
    while len(log) < N:
        log.append(10 ** r.uniform(-44, 38) if r.random() < 0.6 else 1.0 + r.uniform(-0.5, 1.0))
    return {'sinf': [bits(v) for v in trig[:N]], 'cosf': [bits(v) for v in trig[:N]],
            'expf': [bits(v) for v in exp[:N]], 'logf': [bits(v) for v in log[:N]]}


def module(elf, ins):
    """the probe module's results: a block's samples go in and come out as their bits"""
    out = {}
    run = wvfx_emu.Runner(elf)
    for knob, left, right in ((0.0, 'sinf', 'cosf'), (1.0, 'expf', 'logf')):
        run.start([knob])
        out[left], out[right] = [], []
        for at in range(0, N, FRAMES):
            io = b''.join(struct.pack('<II', ins[left][at + f], ins[right][at + f]) for f in range(FRAMES))
            run.uc.mem_write(run.knobs, struct.pack('<%df' % wvfx_emu.KNOBS, knob, *([0.0] * (wvfx_emu.KNOBS - 1))))
            run.uc.mem_write(run.io, io)
            run.uc.mem_write(run.iostruct, struct.pack('<6IHBB', run.io, run.aux, run.send, run.ret, run.knobs, 500,
                                                       FRAMES, 1, 0))
            run.call(run.process, wvfx_emu.STATE, run.iostruct)
            got = struct.unpack('<%dI' % (2 * FRAMES), run.uc.mem_read(run.io, 8 * FRAMES))
            out[left] += got[0::2]
            out[right] += got[1::2]
    return out


def firmware(elf, ins):
    """the firmware's own functions, called from its ELF"""
    b = open(elf, 'rb').read()
    phoff, = struct.unpack_from('<I', b, 28)
    phentsize, phnum = struct.unpack_from('<HH', b, 42)
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    uc.ctl_set_cpu_model(UC_CPU_ARM_MAX)
    uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | (0xf << 20))
    uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
    pages = set()

    def need(at, size):
        for p in range(at & ~0xfff, (at + size + 0xfff) & ~0xfff, 0x1000):
            if p not in pages:
                uc.mem_map(p, 0x1000)
                pages.add(p)
    for i in range(phnum):
        kind, off, va, _, fsz, msz, _, _ = struct.unpack_from('<8I', b, phoff + i * phentsize)
        if kind == 1 and msz:
            need(va, msz)
            uc.mem_write(va, b[off:off + fsz])
    stack, stub = 0x30010000, 0x30020000
    need(0x30000000, 0x10000)
    need(stub, 16)
    uc.mem_write(stub, b'\xfe\xe7')
    at = {}
    for line in subprocess.run([wvbuild.atfe('llvm-nm'), elf], capture_output=True, text=True, check=True).stdout.splitlines():
        p = line.split()
        if len(p) == 3 and p[2] in ins:
            at[p[2]] = int(p[0], 16)
    missing = [f for f in ins if f not in at]
    if missing:
        sys.exit('%s has no %s' % (elf, ', '.join(missing)))
    out = {}
    for fn, values in ins.items():
        out[fn] = []
        for v in values:
            uc.reg_write(UC_ARM_REG_S0, v)
            uc.reg_write(UC_ARM_REG_SP, stack)
            uc.reg_write(UC_ARM_REG_LR, stub | 1)
            uc.emu_start(at[fn] | 1, stub, count=100000)
            out[fn].append(uc.reg_read(UC_ARM_REG_S0) & 0xffffffff)
    return out


def nan(v):
    return (v & 0x7fffffff) > 0x7f800000


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--elf', default=os.path.join(ROOT, 'build', 'fw', 'waveod.elf'))
    a = ap.parse_args()
    ins = inputs()
    with tempfile.TemporaryDirectory() as tmp:
        src, elf = os.path.join(tmp, 'math_probe.c'), os.path.join(tmp, 'math_probe.elf')
        open(src, 'w').write(PROBE)
        subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'wvfx.py'), 'build', src, '-o', elf], check=True,
                       stdout=subprocess.DEVNULL)
        size = os.path.getsize(elf)
        mod = module(elf, ins)
    fw = firmware(a.elf, ins)
    bad = 0
    for fn in ins:
        wrong = [i for i in range(N) if mod[fn][i] != fw[fn][i] and not (nan(mod[fn][i]) and nan(fw[fn][i]))]
        print('%s: %d values, %d differ' % (fn, N, len(wrong)))
        for i in wrong[:4]:
            print('    %s(%08x): the module %08x, the firmware %08x' % (fn, ins[fn][i], mod[fn][i], fw[fn][i]))
        bad += len(wrong)
    print('the probe module with the four: %d bytes' % size)
    print('FAILED' if bad else 'OK: a module\'s maths is the firmware\'s, bit for bit')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
