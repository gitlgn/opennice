# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Fuzz physics.substep against the original code run in tools/x86emu.py.

Takes recorded sub-step states (probe 0x431e07), changes random fields and
engine globals (brake, timers, damage, gear, rpm, clutch, flags, options,
player car, random seed), runs the original loop body in the emulator and
physics.substep on the same input and compares state, stack accumulator and
random seed bit for bit. Also reports which loop instructions were never
executed.

usage: physics_fuzz.py <n2_arc.exe> <open2h_probe.bin> <open2h_globals.bin> [cases] [seed]
"""
import random
import struct
import sys

import numpy as np

import physics as ph
import physics_check as C
import probe as P
import x86emu as E

CARS, CAR_SIZE = 0x4ab8d8, 0x778
LOOP_TOP, LOOP_EXIT = 0x431e07, 0x432e88
G_SCALE, G_OPTIONS, G_PLAYER, G_485724, G_SEED = 0x4c5afc, 0x4d3e3c, 0x4ab8c0, 0x485724, 0x46e384
DRV_AUTO, DRV_DOUBLE = 0x4c5b88, 0x4c5c1a


def perturb(rng, s, tags):
    u, g = s.view('<u4'), s.view('<i2')

    def maybe(p, name):
        if rng.random() < p:
            tags.append(name)
            return True
        return False
    if maybe(.3, 'brake'):
        s[0xae] = -rng.random()
    for k in (0x141, 0x143, 0x144):
        if maybe(.2, f'timer{k:x}'):
            s[k] = rng.random() * 0.01
    if maybe(.2, 'damage'):
        s[0x145] = rng.uniform(0.5, 1.0)
    if maybe(.3, 'shift-slip'):
        s[0x9d] = rng.choice([0.5, rng.uniform(-0.2, 0.6)])
    if maybe(.3, 'gear'):
        g[2 * ph.GEAR] = rng.randint(-1, int(g[2 * ph.GEAR_MAX + 1]))
    if maybe(.4, 'rpm'):
        s[ph.RPM] = rng.choice([rng.uniform(0, 16000), -rng.uniform(1300, 3000)])
    if maybe(.3, 'clutch'):
        s[ph.CLUTCH] = rng.choice([0.0, 1.0, rng.random()])
    if maybe(.3, 'shift-timer'):
        s[ph.SHIFT_TIMER] = rng.choice([rng.uniform(-1.2, 1.2), rng.uniform(1e-6, 1e-4), -rng.uniform(1e-6, 1e-4)])
    if maybe(.3, '0x14d'):
        s[0x14d] = rng.random()
    if maybe(.3, 'wheel'):
        s[ph.WHEEL] = rng.uniform(-200, 1500)
    if maybe(.3, 'flags'):
        u[ph.FLAGS] ^= rng.choice([0x400, 0x800, 0x40000, 0x4, 0x8, 0xc])
    if maybe(.2, 'spin-timer'):
        s[ph.SPIN] = rng.choice([0.0, 0.3, 0.5])
    if maybe(.2, 'auto-throttle'):
        s[ph.AUTO_RPM] = rng.random()


def main(argv):
    exe, probe_path, globals_path = argv[:3]
    n = int(argv[3]) if len(argv) > 3 else 1000
    rng = random.Random(int(argv[4]) if len(argv) > 4 else 1)
    blob = open(globals_path, 'rb').read()
    base, text = E.load_exe(exe)
    base.map_fast(C.GLOBALS_BASE, blob)
    recs, _ = P.load(probe_path)
    recs = [r for r in recs if int(r['probe']) == LOOP_TOP]
    ok, bad, covered = 0, {}, set()
    for i in range(n):
        rec = rng.choice(recs)
        car = int(rec['car'])
        s = P.state_f32(rec).copy()
        tags = []
        perturb(rng, s, tags)
        env = C.env_from_globals(blob, car)
        if rng.random() < .3:
            env.options ^= 0x100
        if rng.random() < .3:
            env.player = int(s.view('<i4')[0])
        if rng.random() < .3:
            env.drv_auto = rng.choice([0, 1])
        if rng.random() < .3:
            env.drv_double = rng.choice([0, 1])
        if rng.random() < .2:
            env.g485724 = 1
        env.seed = rng.getrandbits(32)

        mem = E.Memory()
        mem.pages = {k: bytearray(v) for k, v in base.pages.items()}
        esp = int(rec['esp'])
        mem.map_fast(esp - 0x2000, bytes(0x2000))
        mem.map_fast(esp, rec['stack'].tobytes())
        mem.map_fast(CARS + CAR_SIZE * car, s.tobytes())
        mem.write(G_OPTIONS, struct.pack('<I', env.options))
        mem.write(G_PLAYER, struct.pack('<i', env.player))
        mem.write(DRV_AUTO + car * C.DRIVER_STRIDE, struct.pack('<h', env.drv_auto))
        mem.write(DRV_DOUBLE + car * C.DRIVER_STRIDE, struct.pack('<h', env.drv_double))
        mem.write(G_485724, struct.pack('<I', env.g485724))
        mem.write(G_SEED, struct.pack('<I', env.seed))
        cpu = E.CPU(mem, text)
        cpu.stubs = dict(E.N2_ARC_STUBS)
        for k in ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp', 'esp'):
            cpu.r[k] = int(rec[k])
        cpu.eip = int(rec['eip'])
        cpu.st = P.fpu_stack(rec)
        cpu.run({LOOP_TOP, LOOP_EXIT}, hits=2)
        covered |= set(cpu.cache)
        ref = np.frombuffer(mem.read(CARS + CAR_SIZE * car, CAR_SIZE), '<u4')
        ref_acc = struct.unpack('<I', mem.read(esp + 0x94, 4))[0]
        ref_seed = struct.unpack('<I', mem.read(G_SEED, 4))[0]

        out = s.copy()
        acc = ph.substep(out, C.stack_word(rec, 0x36c), C.stack_word(rec, 0x94), env)
        diff = [hex(j) for j in np.where(out.view('<u4') != ref)[0]]
        if C.f32bits(acc) != ref_acc:
            diff.append('acc')
        if env.seed != ref_seed:
            diff.append('seed')
        if diff:
            key = ' '.join(diff)
            if key not in bad:
                print('mismatch', key, 'perturbed:', tags)
            bad[key] = bad.get(key, 0) + 1
        else:
            ok += 1
    print(f'{ok}/{n} sub-steps bit-identical')
    if bad:
        print('mismatches:', bad)
    # loop-body instructions never executed (x87 status reads excluded)
    loop = [a for a in covered if LOOP_TOP <= a < LOOP_EXIT]
    cpu = E.CPU(E.Memory(), text)
    addr, missed = LOOP_TOP, []
    while addr < LOOP_EXIT:
        ins = cpu.insn(addr)
        if addr not in covered and ins.mnemonic not in ('fnstsw', 'wait'):
            missed.append(f'{addr:08x} {ins.mnemonic} {ins.op_str}')
        addr += ins.size
    print(f'loop instructions never executed: {len(missed)} (of those seen: {len(loop)})')
    for m in missed:
        print('  ' + m)
    return 0 if not bad else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
