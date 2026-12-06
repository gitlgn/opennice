# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""The C port (engine/*.c) from Python: loads the 64-bit test build
engine/build/n2test.dll and runs its routines on a physics.Mem.

Pages of the engine address space are copied into C buffers when the C code
first touches them; after the call every changed byte is written back to the
Mem, so a C routine can be compared with the Python port and with the original
(x86emu) on the same state. Touching memory the Mem does not have raises
after the call (the C code got zeros there).

usage: cport.py <n2_arc.exe> <run_dir> fuzz [--cases N] [--seed S]
       (road_segment: C port vs physics.road_segment vs 0x4169d0 in x86emu)
       cport.py <n2_arc.exe> <run_dir> step [--cases N] [--seed S]
       (whole physics step: C port vs physics.step on recorded states changed
       like step_check fuzz, random dt; all memory compared)
       cport.py <n2_arc.exe> <run_dir> fxcheck [--cases N] [--seed S]
       (effect calls of the step end - sound, force feedback, replay recorder,
       network, skid marks - C port vs the original in x86emu, where those
       functions are stubbed to log their arguments)
"""
import argparse
import ctypes
import os
import random
import struct

import physics as ph

DLL = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'engine', 'build', 'n2test.dll')
_MISS = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_uint32)


class Ctx(ctypes.Structure):
    """n2_ctx (engine/physics.h) = physics.StepCtx"""
    _fields_ = [('dt', ctypes.c_double), ('y_last', ctypes.c_double), ('acc', ctypes.c_double),
                ('flags0', ctypes.c_uint32), ('pos0', ctypes.c_double * 3), ('vel0', ctypes.c_double * 3),
                ('corners', (ctypes.c_double * 3) * 4), ('l6c', ctypes.c_double), ('lc4', ctypes.c_double),
                ('k0', ctypes.c_double)]

    @classmethod
    def of(cls, ctx):
        c = cls(dt=ctx.dt, y_last=ctx.y_last, acc=ctx.acc, flags0=ctx.flags0 & 0xffffffff,
                l6c=ctx.l6c, lc4=ctx.lc4, k0=ctx.k0)
        for k in range(3):
            c.pos0[k], c.vel0[k] = ctx.pos0[k], ctx.vel0[k]
        for i in range(4):
            for k in range(3):
                c.corners[i][k] = ctx.corners[i][k]
        return c


class CPort:
    def __init__(self, path=DLL):
        self.lib = ctypes.CDLL(os.path.abspath(path))
        self.lib.n2_road_segment.argtypes = [ctypes.c_float] * 3 + [ctypes.c_int]
        self.lib.n2_road_segment.restype = ctypes.c_int
        self.lib.n2_physics_step.argtypes = [ctypes.c_uint32, ctypes.c_float]
        self.lib.n2_physics_step.restype = None
        self.lib.n2_step_end.argtypes = [ctypes.c_uint32, ctypes.POINTER(Ctx)]
        self.lib.n2_step_end.restype = None
        self.lib.n2_grid_place.argtypes = [ctypes.c_uint32, ctypes.c_int]
        self.lib.n2_grid_place.restype = None
        self.lib.n2t_fx_log.restype = ctypes.POINTER(ctypes.c_uint32)
        self._cb = _MISS(self._miss)
        self.lib.n2t_set_miss(self._cb)
        self.mem = None

    def _miss(self, page):
        a = page << 12
        try:
            data = bytes(self.mem.read(a, 0x1000))
        except Exception:
            data = bytearray(0x1000)
            for i in range(0x1000):
                try:
                    data[i] = self.mem.read(a + i, 1)[0]
                except Exception:
                    self.unmapped.add(a + i)
            data = bytes(data)
        buf = ctypes.create_string_buffer(data, 0x1000)
        self.pages[page] = (buf, data)
        return ctypes.addressof(buf)

    def run(self, mem, fn, *args):
        """Call C routine `fn` on memory `mem` (physics.Mem); changes are written back."""
        self.mem, self.pages, self.unmapped = mem, {}, set()
        self.lib.n2t_reset()
        r = getattr(self.lib, fn)(*args)
        for page, (buf, old) in self.pages.items():
            new = buf.raw
            if new == old:
                continue
            i = 0
            while i < 0x1000:                            # changed 64-byte blocks, merged into runs
                if new[i:i + 64] == old[i:i + 64]:
                    i += 64
                    continue
                j = i + 64
                while j < 0x1000 and new[j:j + 64] != old[j:j + 64]:
                    j += 64
                a = i
                while new[a] == old[a]:
                    a += 1
                b = j
                while new[b - 1] == old[b - 1]:
                    b -= 1
                mem.write((page << 12) + a, new[a:b])
                i = j
        if self.unmapped:
            raise RuntimeError(f'C code touched unmapped memory at {min(self.unmapped):#x}')
        return r


def fuzz_road(exe, run_dir, cases, seed):
    import step_check as S
    import x86emu as E
    run = S.Run(exe, run_dir)
    m0 = run.cow()
    mem = ph.Mem(m0)
    env = ph.Env(mem=mem)
    cpu = E.CPU(m0, run.text)
    cpu.stubs = dict(E.N2_ARC_STUBS)
    STACK = 0x7f000000
    m0.map_fast(STACK - 0x10000, bytes(0x20000))
    c = CPort()
    rnd = random.Random(seed)
    f32 = lambda v: struct.unpack('<f', struct.pack('<f', v))[0]
    base, n = mem.u32(ph.ROAD_BASE), mem.i32(ph.ROAD_COUNT)
    bad = 0
    for k in range(cases):
        i = rnd.randrange(n)
        p = base + ph.ROAD_SIZE * rnd.randrange(n)
        px, py, pz = mem.f32(p), mem.f32(p + 4), mem.f32(p + 8)
        sp = rnd.choice([1.0, 20.0, 300.0, 3000.0])
        x, y, z = (f32(v + rnd.uniform(-sp, sp)) for v in (px, py, pz))
        if rnd.random() < 0.02:
            x = float('nan')
        idx = rnd.choice([i, i, i, 0, n - 1])
        want = ph.road_segment(env, x, y, z, idx)
        got = c.run(mem, 'n2_road_segment', x, y, z, idx)
        cpu.r['esp'] = STACK
        cpu.st = []
        for v in (struct.unpack('<I', struct.pack('<f', x))[0], struct.unpack('<I', struct.pack('<f', y))[0],
                  struct.unpack('<I', struct.pack('<f', z))[0], idx & 0xffffffff)[::-1]:
            cpu.push(v)
        cpu.push(0xdead0000)
        cpu.eip = 0x4169d0
        cpu.run({0xdead0000}, max_steps=cpu.steps + 1_000_000)
        orig = ph._i32(cpu.r['eax'])
        if not want == got == orig:
            bad += 1
            if bad <= 5:
                print('differs', k, (x, y, z, idx), 'python', want, 'C', got, 'original', orig)
    print(f'road_segment: {cases} cases, {bad} differ (C port vs Python port vs original)')
    return bad


def fuzz_step(exe, run_dir, cases, seed):
    import numpy as np
    import probe as P
    import step_check as S
    run = S.Run(exe, run_dir)
    keys = sorted(run.steps)
    rng = random.Random(seed)
    c = CPort()
    bad = ok = 0
    for case in range(cases):
        g = run.steps[rng.choice(keys)]
        s = P.state_f32(g['exit']).copy()
        base = run.cow()
        tags = []
        S.mutate(rng, s, base, tags)
        me = int(s.view('<i4')[0])
        car = ph.CARS + ph.CAR_SIZE * me
        dt = float(np.float32(rng.choice([1 / 60, 1 / 30, 0.05, 0.08, rng.uniform(0.001, 0.12)])))
        pm, cm = run.cow(base.pages), run.cow(base.pages)
        for mm in (pm, cm):
            mm.write(car, s.tobytes())
            ph.Mem(mm).put_f32(ph.G_DT, dt)
        Mp = ph.Mem(pm)
        env = S.make_env(Mp, me)
        sp = s.copy()
        try:
            ph.step(sp, dt, env)
            pm.write(car, sp.tobytes())
            Mp.put_u32(S.SEED, env.seed)
            c.run(ph.Mem(cm), 'n2_physics_step', car, dt)
        except Exception as e:
            print('case', case, 'skipped:', type(e).__name__, str(e)[:60])
            continue
        diff = []
        for a0, a1 in _ranges(pm, cm, base):
            if pm.read(a0, a1 - a0) != cm.read(a0, a1 - a0):
                diff.append(hex(a0))
        if diff:
            bad += 1
            if bad <= 5:
                u = np.frombuffer(pm.read(car, ph.CAR_SIZE), '<u4') != np.frombuffer(cm.read(car, ph.CAR_SIZE), '<u4')
                print('case', case, tags, 'dt', dt, 'differs in', diff[:6], 'car fields', [hex(x) for x in np.where(u)[0][:8]])
        else:
            ok += 1
    print(f'physics step: {ok} equal, {bad} differ (C port vs Python port)')
    return bad


# effect functions of the step: address -> (32-bit arguments, callee pops them)
FX = {0x452540: (4, True), 0x452580: (3, True), 0x452b70: (7, True), 0x4527b0: (2, True),
      0x452800: (2, True), 0x452890: (2, True), 0x43b610: (6, False), 0x448c90: (2, False),
      0x44bf30: (4, False), 0x44c0b0: (2, False), 0x44cd60: (2, False), 0x43b820: (1, False),
      0x43b8d0: (1, False)}


def _fmt(e):
    def v(x):
        f = struct.unpack('<f', struct.pack('<I', x))[0]
        return '%d' % x if x < 0x10000 or x >= 0xffff0000 else '%#x' % x if 0x400000 <= x < 0x600000 else '%.6g' % f
    return '%#x(%s)' % (e[0], ', '.join(v(x) for x in e[1]))


def fx_check(exe, run_dir, cases, seed):
    """Effect calls of n2_step_end vs the original step end (0x431a80 from the
    probe's exit record) in x86emu, on recorded states changed like
    step_check fuzz, with the camera car, force feedback mode and the network
    sound flag varied."""
    import collections
    import numpy as np
    import probe as P
    import step_check as S
    run = S.Run(exe, run_dir)
    keys = sorted(run.steps)
    rng = random.Random(seed)
    c = CPort()
    res, kinds = collections.Counter(), collections.Counter()
    for case in range(cases):
        g = run.steps[rng.choice(keys)]
        rec = g['exit']
        s = P.state_f32(rec).copy()
        base = run.cow()
        tags = []
        S.mutate(rng, s, base, tags)
        me = int(s.view('<i4')[0])
        car = ph.CARS + ph.CAR_SIZE * me
        bm = ph.Mem(base)
        if rng.random() < 0.7:
            bm.put_u32(0x4af498, me)
        if rng.random() < 0.5:
            bm.put_u32(0x4d4ae0, 1)
            bm.put_u32(0x4ab8c0, me)
        bm.put_u32(0x4d8168, rng.choice([0, 1, 1, 2]))
        if rng.random() < 0.2:
            base.write(0x52ae00, struct.pack('<h', 3))
        ret = rng.choice([3, 3, 0xffffffff])
        em = run.cow(base.pages)
        em.write(car, s.tobytes())
        cpu = run.cpu_at(em, rec)
        log_o = []

        def stub(cpu, fn=None):
            n, pops = FX[fn]
            esp = cpu.r['esp']
            log_o.append((fn, tuple(struct.unpack('<%dI' % n, em.read(esp + 4, 4 * n)))))
            cpu.r['eax'] = ret
            cpu.eip = cpu.pop()
            if pops:
                cpu.r['esp'] += 4 * n
        for fn in FX:
            cpu.stubs[fn] = lambda cpu, fn=fn: stub(cpu, fn)
        rta = struct.unpack('<I', em.read(int(g['entry']['esp']), 4))[0]
        try:
            while cpu.eip != rta:
                cpu.step()
                if cpu.steps > 40_000_000:
                    raise RuntimeError('emulator runaway')
            pm = run.cow(base.pages)
            pm.write(car, s.tobytes())
            c.lib.n2t_fx_reset(ret)
            c.run(ph.Mem(pm), 'n2_step_end', car, ctypes.byref(Ctx.of(S.make_ctx(rec))))
        except Exception as e:
            res['skipped'] += 1
            continue
        n = c.lib.n2t_fx_count()
        raw = c.lib.n2t_fx_log()
        log_c = []
        for i in range(n):
            e = [raw[9 * i + k] for k in range(9)]
            log_c.append((e[0], tuple(e[2:2 + e[1]])))
        for fn, _ in log_o:
            kinds[fn] += 1
        if log_c == log_o:
            res['equal'] += 1
        else:
            res['differ'] += 1
            if res['differ'] <= 6:
                print('case', case, tags, 'ret', ret)
                for k in range(max(len(log_o), len(log_c))):
                    a = _fmt(log_o[k]) if k < len(log_o) else '-'
                    b = _fmt(log_c[k]) if k < len(log_c) else '-'
                    print('   ', 'ok ' if a == b else 'XX ', 'orig', a, '| C', b)
    print('calls in the original:', ', '.join('%#x x%d' % kv for kv in sorted(kinds.items())))
    print(f"effect calls: {res['equal']} cases equal, {res['differ']} differ, {res['skipped']} skipped")
    return res['differ']


def _ranges(a, b, base):
    """Pages that either copy-on-write memory (step_check.Run.cow) wrote."""
    pg = {k for m in (a, b) for k, v in m.pages.items() if base.pages.get(k) is not v}
    return [(k, k + 0x1000) for k in sorted(pg)]


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('run_dir')
    ap.add_argument('cmd', choices=['fuzz', 'step', 'fxcheck'])
    ap.add_argument('--cases', type=int, default=20000)
    ap.add_argument('--seed', type=int, default=1)
    a = ap.parse_args()
    fn = {'fuzz': fuzz_road, 'step': fuzz_step, 'fxcheck': fx_check}[a.cmd]
    raise SystemExit(1 if fn(a.exe, a.run_dir, a.cases, a.seed) else 0)
