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
"""
import argparse
import ctypes
import os
import random
import struct

import physics as ph

DLL = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'engine', 'build', 'n2test.dll')
_MISS = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_uint32)


class CPort:
    def __init__(self, path=DLL):
        self.lib = ctypes.CDLL(os.path.abspath(path))
        self.lib.n2_road_segment.argtypes = [ctypes.c_float] * 3 + [ctypes.c_int]
        self.lib.n2_road_segment.restype = ctypes.c_int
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
            if new != old:
                i = 0
                while i < 0x1000:
                    if new[i] != old[i]:
                        j = i
                        while j < 0x1000 and new[j] != old[j]:
                            j += 1
                        mem.write((page << 12) + i, new[i:j])
                        i = j
                    else:
                        i += 1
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


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('run_dir')
    ap.add_argument('cmd', choices=['fuzz'])
    ap.add_argument('--cases', type=int, default=20000)
    ap.add_argument('--seed', type=int, default=1)
    a = ap.parse_args()
    raise SystemExit(1 if fuzz_road(a.exe, a.run_dir, a.cases, a.seed) else 0)
