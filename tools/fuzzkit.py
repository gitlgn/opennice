# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Reusable fuzz harness: original code (tools/x86emu.py) against a port, on fuzzed states.

A harness is a short config script that builds one or more `Spec`s and calls `main`:

    import fuzzkit as K
    spec = K.Spec(
        'camera',
        target=K.Inline(0x421164, 0x421982, frame=0x110,          # race-loop block,
                        regs={'ebx': lambda c: c.car}),           # entry registers
        cover=[(0x421164, 0x421982), (0x4492c0, 0x44939f)],       # coverage report
        stubs=[K.Stub('mouse_state', args='ppp', stdcall=True, ret=[...], ...)],
        mutate=[K.U32(0x4990c0, [0, 1, 2]), K.F(lambda c: c.car + 0x78, K.fl(-30, 30)), ...],
        port=lambda m, c, fx: camera.camera_frame(m, c.loc, fx),
        negs={'clamp': lambda: setattr(camera, 'G_SCREEN_W', camera.G_SCREEN_H)})
    if __name__ == '__main__':
        K.main(spec)

    python harness.py --seeds 11-14 --n 300 --jobs 4 --neg all

Target: `Func(addr, args=lambda c: [...], conv='cdecl'|'stdcall', ret='eax'|'st0'|None)` (the
port's return value is compared with eax / ST0) or `Inline(start, stop, frame=size, regs=...,
out_regs=(...))`: a code range of a bigger function, run on a fabricated stack frame; the
stack locals 0..frame (raw u32, random unless mutated with `Loc`) are passed to the port as
the dict `c.loc` (esp offset -> u32) and compared afterwards; `out_regs` names registers the
port returns in a dict. Entry registers not given are random; esp balance and an empty x87
stack (one value for ret='st0') are checked.

State: a snapshot (`Spec(snapshot=path)`: an open2h_mem_*.bin over the exe image, the
default; `run_dir=...`: all snapshots of a run as merged by step_check.Run) or built memory
(`snapshot=None` + `setup`). `setup(m, kit)` runs once on the base memory (kit.alloc(n) gives
scratch memory, kit.addr(name) a stub's address). Every trial works on copy-on-write pages:
state = base + `mutate`; the original and the port then run on two copies of that state.
`frames=lambda c: n` runs the target n times on the same two memories (compared after each
frame); `per_frame(c, k)` runs before frame k (c.both writes to both memories).

Mutations (applied in order; addresses: int, list/range, or a callable(c) giving either):
    F / U32 / I32 / I16 / U16 / U8 (addr, gen)   value from a generator
    Bits(addr, mask, size=4)                      random subset of `mask` set / cleared
    Loc(off, gen), Reg(name, gen)                 stack local / entry register
    Do(fn)                                        fn(c): anything (set c.car, write c.m, ...)
    If(p, *mutations)                             applied with probability p
Generators: a constant, a list (random choice, entries may be generators again) or a
callable(c) (c.r is the trial's random.Random). fl(lo, hi), wild(gen, p, pool), ri(lo, hi),
bits(n), EDGE / EDGE_FINITE (NaN, -NaN, +-inf, +-0, +-1e30, +-FLT_MAX, denormal, +-1).

Stubs (presentation / sound / CRT calls replaced by address, or a fake address from
kit.addr(name) for COM vtables): `Stub(name, addr=None, args='iif', stdcall=False,
ret=gen, emu=None, py=None, cmp=None)`. args letters per stack slot: i/p = u32, f = f32,
d = f64 (two slots). Each call is logged as (name, raw args) on both sides and the two
sequences are compared (NaN == NaN). `ret` draws the n-th call's value once per frame for
both sides; emu(cpu, args, v) -> eax (default v & 0xffffffff; may write memory),
py(v) -> what the port's fx returns (default v). cmp(raw args) -> logged tuple (default:
all args). The port calls fx(key, *args) with key = name or address; floats as float.

x87 fixes applied everywhere the emulator runs (no config): fdiv / fdivr / fidiv with 0/0,
inf/inf or a NaN dividend give the x87 results (default NaN etc., x86emu gives +inf);
fistp and the CRT _ftol (0x45c030) give the integer indefinite for NaN / out of range; the
CRT sin / cos give the default NaN for non-finite input (Python's math raises: keep
infinities away from angles the port feeds to math.sin, see camera.py).

Compared: every byte of every page either side wrote (stack area excluded, locals
compared separately), the locals, the return value / out registers, the call log. With
nan_equal=True (opt-in, off by default: an integer field can look like a NaN) a
differing dword that is a NaN on both sides is tolerated and counted ('nan_tol'): the
x87 picks between two NaN operands by significand, Python does not. Exceptions on either
side count as mismatches ('emu_exc' / 'port_exc').

Coverage: every instruction and both outcomes of every conditional jump in `cover`;
`expect_missed` lists outcomes known to be unreachable (reported apart).

Negative controls: `negs` = {name: fn} with fn monkeypatching the port (runs in its own
process); `--neg all` runs the main seeds and every control and reports whether each was
caught. Seeds run as parallel child processes (`--jobs`), coverage is merged.
"""
import argparse
import json
import math
import os
import random
import struct
import subprocess
import sys
import tempfile
import time
import traceback
import warnings

import capstone
from capstone import x86 as X

import physics as ph
import x86emu as E

# the test copy of the game (folder with n2_arc.exe and the run folders): env N2_TEST_DIR
GAME = os.environ.get('N2_TEST_DIR', '.')
EXE = os.path.join(GAME, 'n2_arc.exe')
SNAPSHOT = os.path.join(GAME, '_run25', 'open2h_mem_300.bin')
STACK = 0x7f000000                 # fabricated stack: STACK - 0x10000 .. STACK + 0x10000
SCRATCH = 0x7e000000               # stub addresses + kit.alloc(), 64 KB
RET = SCRATCH                      # return address of Func targets
_W = 0xffffffff

NAN = float('nan')
NNAN = struct.unpack('<d', struct.pack('<Q', 0xfff8000000000000))[0]    # x87 default NaN
INF = float('inf')
FLT_MAX = 3.4028234663852886e38
EDGE = [NAN, NNAN, INF, -INF, 0.0, -0.0, 1e30, -1e30, FLT_MAX, -FLT_MAX, 1.401298464324817e-45, 1.0, -1.0]
EDGE_FINITE = [NAN, 1e30, -1e30, 0.0, -0.0]


def f32(v):
    try:
        return struct.unpack('<f', struct.pack('<f', v))[0]
    except OverflowError:
        return math.copysign(INF, v)


def raw32(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


def isnan32(u):
    return (u & 0x7f800000) == 0x7f800000 and bool(u & 0x7fffff)


# ---------------------------------------------------------------- generators
def gen(g, c):
    """Resolve a generator: callable(c), list (random choice) or constant."""
    while True:
        if callable(g):
            return g(c)
        if isinstance(g, (list, tuple)):
            g = c.r.choice(g)
            continue
        return g


def fl(lo, hi):
    """Uniform float32 in [lo, hi]."""
    return lambda c: f32(c.r.uniform(lo, hi))


def wild(g, p=0.01, pool=None):
    """g, or with probability p an edge value from pool (default EDGE)."""
    pool = EDGE if pool is None else pool
    return lambda c: c.r.choice(pool) if c.r.random() < p else gen(g, c)


def ri(lo, hi):
    return lambda c: c.r.randint(lo, hi)


def bits(n=32):
    return lambda c: c.r.getrandbits(n)


# ---------------------------------------------------------------- mutations
def _addrs(a, c):
    a = a(c) if callable(a) else a
    return list(a) if isinstance(a, (list, tuple, range)) else [a]


class Put:
    def __init__(self, fmt, addr, g):
        self.fmt, self.addr, self.g = fmt, addr, g

    def apply(self, c):
        for a in _addrs(self.addr, c):
            v = gen(self.g, c)
            if self.fmt == 'f':
                b = struct.pack('<f', f32(v))
            else:
                n = struct.calcsize(self.fmt)
                b = (int(v) & ((1 << 8 * n) - 1)).to_bytes(n, 'little')
            c.m.write(a & _W, b)


def F(addr, g): return Put('f', addr, g)
def U32(addr, g): return Put('I', addr, g)
def I32(addr, g): return Put('i', addr, g)
def I16(addr, g): return Put('h', addr, g)
def U16(addr, g): return Put('H', addr, g)
def U8(addr, g): return Put('B', addr, g)


class Bits:
    """Each bit of `mask` set or cleared at random (other bits kept)."""
    def __init__(self, addr, mask, size=4):
        self.addr, self.mask, self.size = addr, mask, size

    def apply(self, c):
        for a in _addrs(self.addr, c):
            v = int.from_bytes(c.m.read(a, self.size), 'little')
            r = c.r.getrandbits(8 * self.size)
            c.m.write(a, ((v & ~self.mask) | (r & self.mask)).to_bytes(self.size, 'little'))


class Loc:
    def __init__(self, off, g):
        self.off, self.g = off, g

    def apply(self, c):
        c.loc[self.off] = gen(self.g, c) & _W


class Reg:
    def __init__(self, name, g):
        self.name, self.g = name, g

    def apply(self, c):
        c.regs[self.name] = gen(self.g, c) & _W


class Do:
    def __init__(self, fn):
        self.fn = fn

    def apply(self, c):
        self.fn(c)


class If:
    def __init__(self, p, *muts):
        self.p, self.muts = p, muts

    def apply(self, c):
        if c.r.random() < self.p:
            for mu in self.muts:
                mu.apply(c)


# ---------------------------------------------------------------- targets / stubs
class Func:
    def __init__(self, addr, args=lambda c: [], conv='cdecl', ret=None):
        self.addr, self.args, self.conv, self.ret = addr, args, conv, ret


class Inline:
    def __init__(self, start, stop, frame=0, regs=None, out_regs=()):
        self.start, self.stop, self.frame = start, stop, frame
        self.regs, self.out_regs = regs or {}, tuple(out_regs)


class Stub:
    def __init__(self, name, addr=None, args='', stdcall=False, ret=0, emu=None, py=None, cmp=None):
        self.name, self.addr, self.args, self.stdcall = name, addr, args, stdcall
        self.ret, self.emu, self.py, self.cmp = ret, emu, py, cmp
        self.slots = sum(2 if a == 'd' else 1 for a in args)


class Spec:
    def __init__(self, name, target, port, mutate=(), stubs=(), cover=(), negs=None, setup=None,
                 snapshot=SNAPSHOT, run_dir=None, exe=EXE, frames=None, per_frame=None,
                 tag=None, stats=None, expect_missed=(), nan_equal=False, max_steps=5_000_000, label=None):
        self.name, self.target, self.port = name, target, port
        self.mutate, self.stubs, self.cover = list(mutate), list(stubs), list(cover)
        self.negs, self.setup = negs or {}, setup
        self.snapshot, self.run_dir, self.exe = snapshot, run_dir, exe
        self.frames, self.per_frame, self.tag, self.stats = frames, per_frame, tag, stats
        self.expect_missed = {(a, bool(b)) for a, b in expect_missed}
        self.nan_equal, self.max_steps, self.label = nan_equal, max_steps, label


# ---------------------------------------------------------------- x87 fixes
def _x87_div(a, b):
    if a != a:
        return a
    if b != b:
        return b
    if b == 0.0:
        return NNAN if a == 0.0 else math.copysign(INF, a) * math.copysign(1.0, b)
    if math.isinf(a) and math.isinf(b):
        return NNAN
    return a / b


def _is_div(m):
    return m in ('fdiv', 'fdivr', 'fdivp', 'fdivrp', 'fidiv', 'fidivr')


class _Fixes:
    """Stubs on x87 instructions whose x86emu result differs from the real FPU."""
    def __init__(self):
        self.div00 = 0

    def div(self, cpu):
        i = cpu.insn(cpu.eip)
        m, ops, st = i.mnemonic, i.operands, cpu.st
        pop = m in ('fdivp', 'fdivrp')
        rev = 'divr' in m
        if m.startswith('fi'):
            raw = cpu.mem.read(cpu.ea(ops[0].mem), ops[0].size)
            di, src = 0, float(int.from_bytes(raw, 'little', signed=True))
        elif len(ops) == 2:
            di, src = ops[0].reg - X.X86_REG_ST0, st[ops[1].reg - X.X86_REG_ST0]
        elif len(ops) == 1 and ops[0].type == X.X86_OP_REG:
            di, src = (ops[0].reg - X.X86_REG_ST0, st[0]) if pop else (0, st[ops[0].reg - X.X86_REG_ST0])
        elif len(ops) == 1:
            di, src = 0, cpu.fload(ops[0])
        else:
            di, src = 1, st[0]
        a, b = (src, st[di]) if rev else (st[di], src)
        if (a == 0.0 and b == 0.0) or (math.isinf(a) and math.isinf(b)):
            self.div00 += 1
        st[di] = _x87_div(a, b)
        if pop:
            cpu.fpop()
        cpu.eip = (cpu.eip + i.size) & _W

    def fistp(self, cpu):
        i = cpu.insn(cpu.eip)
        op = i.operands[0]
        v, n = cpu.st[0], op.size
        lim = 1 << (8 * n - 1)
        iv = int(round(v)) if v == v and not math.isinf(v) else None
        if iv is None or not -lim <= iv < lim:
            iv = lim                                   # integer indefinite
        cpu.mem.write(cpu.ea(op.mem), (iv & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
        cpu.fpop()
        cpu.eip = (cpu.eip + i.size) & _W


def _ftol(cpu):
    x = cpu.fpop()
    if x != x or not -9.2233720368547758e18 <= x < 9.2233720368547758e18:
        v = 1 << 63
    else:
        v = int(x) & 0xFFFFFFFFFFFFFFFF
    cpu.r['eax'], cpu.r['edx'] = v & _W, v >> 32
    cpu.eip = cpu.pop()


def _trig(fn):
    def stub(cpu):
        x = cpu.arg_f64(0)
        cpu.fpush(fn(x) if x == x and not math.isinf(x) else NNAN)
        cpu.eip = cpu.pop()
    return stub


CRT_FIXES = {0x45c030: _ftol, 0x45c644: _trig(math.cos), 0x45c6f4: _trig(math.sin)}


# ---------------------------------------------------------------- memory
def _cow(pages):
    mem = E.Memory()
    mem.pages = dict(pages)
    written = set()

    def w(a, d):
        for b in {(a + i) & ~0xfff for i in range(len(d))}:
            if b not in written:
                if b not in mem.pages:
                    raise E.EmuError(f'write to unmapped memory {a:#x}')
                mem.pages[b] = bytearray(mem.pages[b])
                written.add(b)
        E.Memory.map_fast(mem, a, d)
    mem.write = w
    return mem, written


class Both:
    """Writes to the emulator's and the port's memory alike (per_frame)."""
    def __init__(self, a, b):
        self.a, self.b = ph.Mem(a), ph.Mem(b)

    def __getattr__(self, k):
        if k.startswith('put') or k == 'write':
            return lambda *x: (getattr(self.a, k)(*x), getattr(self.b, k)(*x))
        return getattr(self.a, k)


class Case:
    def __init__(self, t, r):
        self.t, self.r = t, r
        self.loc, self.regs, self.args = {}, {}, []
        self.counts = {}

    def count(self, key, n=1):
        self.counts[key] = self.counts.get(key, 0) + n


class _RetCtx:
    """Generator context of a stub's return value: own Random, else the case."""
    def __init__(self, case, r):
        self._c, self.r = case, r

    def __getattr__(self, k):
        return getattr(self._c, k)


# ---------------------------------------------------------------- the kit
class Kit:
    def __init__(self, spec, seed):
        self.spec, self.seed = spec, seed
        img, self.text = E.load_exe(spec.exe)
        pages = dict(img.pages)
        if spec.run_dir:
            import step_check
            pages.update(step_check.Run(spec.exe, spec.run_dir).pages)
        elif spec.snapshot:
            d = open(spec.snapshot, 'rb').read()
            p = 0
            while p < len(d):
                b, n = struct.unpack_from('<II', d, p)
                p += 8
                tmp = E.Memory()
                tmp.map_fast(b, d[p:p + n])
                pages.update(tmp.pages)
                p += n
        m0 = E.Memory()
        m0.pages = pages
        m0.map_fast(STACK - 0x10000, bytes(0x20000))
        m0.map_fast(SCRATCH, bytes(0x10000))
        self._next = SCRATCH + 0x100
        self.stub_at = {}
        self.by_key = {}
        for s in spec.stubs:
            if s.addr is None:
                s.addr = self.alloc(16)
            self.stub_at[s.addr] = s
            self.by_key[s.name] = self.by_key[s.addr] = s
        self.base = m0.pages
        if spec.setup:
            spec.setup(ph.Mem(m0), self)
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.insns, self.jcc = set(), {}
        for lo, hi in spec.cover:
            for i in md.disasm(bytes(m0.read(lo, hi - lo)), lo):
                if i.address >= hi:
                    break
                if i.mnemonic != 'nop':
                    self.insns.add(i.address)
                    if i.mnemonic.startswith('j') and i.mnemonic != 'jmp':
                        self.jcc[i.address] = int(i.op_str, 16)
        self.seen, self.jseen = set(), set()
        self.fix = _Fixes()
        self.fixed = {}                      # addr -> fix stub (filled lazily)
        self.known = set()
        self.res = {'bad': {}, 'stats': {}, 'nan_tol': 0, 'trials': 0, 'frames': 0, 'calls': {}, 'examples': []}

    def alloc(self, n):
        a = self._next
        self._next += (n + 15) & ~15
        return a

    def addr(self, name):
        return self.by_key[name].addr

    # ---- emulator side ----
    def _stub_fn(self, s, case):
        def fn(cpu):
            esp = cpu.r['esp'] + 4
            raw, k = [], 0
            for a in s.args:
                if a == 'd':
                    raw.append(int.from_bytes(cpu.mem.read(esp + 4 * k, 8), 'little'))
                    k += 2
                else:
                    raw.append(int.from_bytes(cpu.mem.read(esp + 4 * k, 4), 'little'))
                    k += 1
            raw = tuple(raw)
            self.elog.append((s.name, tuple(s.cmp(raw)) if s.cmp else raw))
            v = self._ret(s, 'e', case)
            eax = s.emu(cpu, raw, v) if s.emu else v
            cpu.r['eax'] = (eax or 0) & _W
            cpu.eip = cpu.pop()
            if s.stdcall:
                cpu.r['esp'] = (cpu.r['esp'] + 4 * s.slots) & _W
        return fn

    def _ret(self, s, side, case):
        k = self.ncall[side].get(s.name, 0)
        self.ncall[side][s.name] = k + 1
        key = (s.name, k)
        if key not in self.rets:
            r = random.Random('%d:%d:%d:%s:%d' % (self.seed, case.t, case.frame, s.name, k))
            self.rets[key] = gen(s.ret, _RetCtx(case, r))
        return self.rets[key]

    def _run_emu(self, mem, case):
        sp = self.spec
        tg = sp.target
        cpu = E.CPU(mem, self.text)
        cpu.stubs = dict(E.N2_ARC_STUBS)
        cpu.stubs.update(CRT_FIXES)
        cpu.stubs.update(self.fixed)
        for a, s in self.stub_at.items():
            cpu.stubs[a] = self._stub_fn(s, case)
        for r in ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp'):
            cpu.r[r] = case.r.getrandbits(32)
        cpu.st = []
        cpu.r['esp'] = STACK
        if isinstance(tg, Func):
            args = case.args
            for a in reversed(args):
                cpu.push(a & _W)
            cpu.push(RET)
            stop, start = RET, tg.addr
        else:
            for name, g in tg.regs.items():
                cpu.r[name] = gen(g, case) & _W
            stop, start = tg.stop, tg.start
        cpu.r.update(case.regs)
        cpu.eip = start
        insns, jcc, seen, jseen, known = self.insns, self.jcc, self.seen, self.jseen, self.known
        prev = None
        lim = cpu.steps + sp.max_steps
        while cpu.eip != stop:
            e = cpu.eip
            if prev is not None:
                jseen.add((prev, e == jcc[prev]))
                prev = None
            if e in insns:
                seen.add(e)
                if e in jcc:
                    prev = e
            if e not in known:
                known.add(e)
                if e not in cpu.stubs and self.text[0] <= e < self.text[0] + len(self.text[1]):
                    mn = cpu.insn(e).mnemonic
                    fx = self.fix.div if _is_div(mn) else self.fix.fistp if mn == 'fistp' else None
                    if fx:
                        self.fixed[e] = cpu.stubs[e] = fx
            if cpu.steps > lim:
                raise E.EmuError('step limit at %#x' % e)
            cpu.step()
        if prev is not None:
            jseen.add((prev, cpu.eip == jcc[prev]))
        if isinstance(tg, Func):
            want = STACK if tg.conv == 'stdcall' else STACK - 4 * len(case.args)
            nst = 1 if tg.ret == 'st0' else 0
            assert cpu.r['esp'] == want and len(cpu.st) == nst, ('esp/x87 after return', hex(cpu.r['esp']), cpu.st)
            if tg.ret == 'eax':
                return cpu.r['eax']
            if tg.ret == 'st0':
                return struct.unpack('<Q', struct.pack('<d', cpu.st[0]))[0]
            return None
        assert cpu.r['esp'] == STACK and not cpu.st, ('esp/x87 at stop', hex(cpu.r['esp']), cpu.st)
        return {r: cpu.r[r] for r in tg.out_regs} or None

    # ---- port side ----
    def _fx(self, case):
        def fx(key, *args):
            s = self.by_key.get(key)
            if s is None:
                raise KeyError('port called an unknown stub %r' % (key,))
            raw = []
            typed = len(args) == len(s.args)
            for k, v in enumerate(args):
                t = s.args[k] if typed else ('f' if isinstance(v, float) else 'i')
                if t in 'fd' and not isinstance(v, float) or t in 'ip' and not isinstance(v, int):
                    raw.append(('type', t, v))
                elif t == 'f':
                    raw.append(raw32(v))
                elif t == 'd':
                    raw.append(struct.unpack('<Q', struct.pack('<d', v))[0])
                else:
                    raw.append(v & _W)
            self.plog.append((s.name, tuple(raw)))
            v = self._ret(s, 'p', case)
            return s.py(v) if s.py else v
        return fx

    # ---- one trial ----
    def trial(self, t):
        sp = self.spec
        tg = sp.target
        case = Case(t, random.Random('%d:%d' % (self.seed, t)))
        case.frame = 0
        st, _ = _cow(self.base)
        case.m = ph.Mem(st)
        if isinstance(tg, Inline):
            case.loc = {o: case.r.getrandbits(32) for o in range(0, tg.frame, 4)}
        for mu in sp.mutate:
            mu.apply(case)
        me, we = _cow(st.pages)
        mp, wp = _cow(st.pages)
        for o, v in case.loc.items():
            me.write(STACK + o, struct.pack('<I', v & _W))
        ploc = dict(case.loc)
        nfr = sp.frames(case) if sp.frames else 1
        if sp.stats:
            for k, v in sp.stats(case).items():
                if v is not False and v is not None:
                    key = k if v is True else '%s=%s' % (k, v)
                    self.res['stats'][key] = self.res['stats'].get(key, 0) + 1
        tag = sp.tag(case) if sp.tag else sp.name
        self.res['trials'] += 1
        for fr in range(nfr):
            case.frame = fr
            case.both = Both(me, mp)
            if sp.per_frame:
                sp.per_frame(case, fr)
            if isinstance(tg, Func):
                case.args = [a & _W for a in tg.args(case)]
            self.elog, self.plog, self.rets = [], [], {}
            self.ncall = {'e': {}, 'p': {}}
            try:
                eout = self._run_emu(me, case)
            except Exception:
                return self._bad('emu_exc', t, fr, traceback.format_exc(limit=4))
            case.loc = ploc
            try:
                pout = sp.port(ph.Mem(mp), case, self._fx(case))
            except Exception:
                return self._bad('port_exc', t, fr, traceback.format_exc(limit=4))
            self.res['frames'] += 1
            for name, _ in self.elog:
                self.res['calls'][name] = self.res['calls'].get(name, 0) + 1
            why = self._compare(me, we, mp, wp, eout, pout, ploc)
            if why:
                return self._bad(tag, t, fr, why)
        for k, v in case.counts.items():
            self.res['stats'][k] = self.res['stats'].get(k, 0) + v

    def _label(self, a):
        if self.spec.label:
            s = self.spec.label(a)
            if s:
                return s
        if ph.CARS <= a < ph.CARS + 8 * ph.CAR_SIZE:
            return 'car%d+%#x' % divmod(a - ph.CARS, ph.CAR_SIZE)
        if STACK <= a < STACK + 0x10000:
            return 'L%#x' % (a - STACK)
        return '%#x' % a

    def _compare(self, me, we, mp, wp, eout, pout, ploc):
        sp = self.spec
        tg = sp.target
        diffs, tol = [], 0
        for pg in sorted(we | wp):
            if STACK - 0x10000 <= pg < STACK + 0x10000:
                continue
            a, b = me.pages[pg], mp.pages[pg]
            if a == b:
                continue
            for i in range(0, 0x1000, 4):
                if a[i:i + 4] != b[i:i + 4]:
                    x, y = int.from_bytes(a[i:i + 4], 'little'), int.from_bytes(b[i:i + 4], 'little')
                    if sp.nan_equal and isnan32(x) and isnan32(y):
                        tol += 1
                    else:
                        diffs.append((pg + i, x, y))
        if isinstance(tg, Inline):
            for o in range(0, tg.frame, 4):
                x = int.from_bytes(me.read(STACK + o, 4), 'little')
                y = ploc.get(o, 0) & _W
                if x != y:
                    if sp.nan_equal and isnan32(x) and isnan32(y):
                        tol += 1
                    else:
                        diffs.append((STACK + o, x, y))
            extra = sorted(o for o in ploc if not 0 <= o < tg.frame)
            if extra:
                diffs.append(('locals outside the frame', extra, None))
        out = []
        if eout is not None:
            if isinstance(eout, dict):
                pv = {k: (pout or {}).get(k, 0) & _W for k in eout}
                if pv != eout:
                    out.append('out regs emu %s port %s' % ({k: hex(v) for k, v in eout.items()},
                                                             {k: hex(v) for k, v in pv.items()}))
            elif tg.ret == 'st0':
                pr = struct.unpack('<Q', struct.pack('<d', float(pout)))[0]
                if pr != eout and not (sp.nan_equal and pout != pout and
                                       struct.unpack('<d', struct.pack('<Q', eout))[0] != pout):
                    out.append('st0 emu %#x port %#x' % (eout, pr))
            elif eout != (pout or 0) & _W:
                out.append('eax emu %#x port %#x' % (eout, (pout or 0) & _W))
        calls = self._calls_equal()
        if calls is True and not diffs and not out:
            if tol:
                self.res['nan_tol'] += 1
            return None
        lines = out
        for a, x, y in diffs[:10]:
            if isinstance(a, str):
                lines.append('%s %s' % (a, x))
            else:
                lines.append('%-14s emu %08x (%r) port %08x (%r)' % (
                    self._label(a), x, struct.unpack('<f', struct.pack('<I', x))[0],
                    y, struct.unpack('<f', struct.pack('<I', y))[0]))
        if len(diffs) > 10:
            lines.append('... %d differing dwords' % len(diffs))
        if calls is not True:
            lines.append(calls)
        return '\n    '.join(lines)

    def _calls_equal(self):
        def same(x, y):
            if x[0] != y[0] or len(x[1]) != len(y[1]):
                return False
            return all(a == b or (self.spec.nan_equal and isinstance(a, int) and isinstance(b, int)
                                  and isnan32(a) and isnan32(b)) for a, b in zip(x[1], y[1]))
        E_, P_ = self.elog, self.plog
        for k in range(max(len(E_), len(P_))):
            x = E_[k] if k < len(E_) else None
            y = P_[k] if k < len(P_) else None
            if x is None or y is None or not same(x, y):
                fmt = lambda c: c and '%s(%s)' % (c[0], ', '.join(hex(v) if isinstance(v, int) else repr(v) for v in c[1]))
                return 'call %d of %d/%d: emu %s port %s' % (k, len(E_), len(P_), fmt(x), fmt(y))
        return True

    def _bad(self, tag, t, fr, why):
        b = self.res['bad']
        b[tag] = b.get(tag, 0) + 1
        if len(self.res['examples']) < SHOW[0]:
            self.res['examples'].append('%s trial %d frame %d:\n    %s' % (tag, t, fr, why.rstrip()))
        if STOP[0]:
            raise SystemExit(self.report())

    def run(self, n):
        t0 = time.time()
        for t in range(n):
            self.trial(t)
        r = self.res
        r.update(seed=self.seed, div00=self.fix.div00, secs=round(time.time() - t0, 1),
                 seen=sorted(self.seen), jseen=sorted([a, int(b)] for a, b in self.jseen))
        return r

    def report(self):
        return json.dumps(self.res)


SHOW, STOP = [3], [False]


# ---------------------------------------------------------------- command line
def _seeds(s):
    out = []
    for part in s.split(','):
        if '-' in part:
            a, b = part.split('-')
            out += range(int(a), int(b) + 1)
        elif part:
            out.append(int(part))
    return out


def _coverage(spec, results):
    kit_insns, kit_jcc = _static_cover(spec)
    seen = set().union(*(set(r['seen']) for r in results))
    jseen = set().union(*({(a, bool(b)) for a, b in r['jseen']} for r in results))
    miss = sorted(kit_insns - seen)
    jall = {(j, b) for j in kit_jcc for b in (False, True)}
    jmiss = sorted(jall - jseen - spec.expect_missed)
    exp = sorted((jall - jseen) & spec.expect_missed)
    s = 'coverage: insns %d/%d, jcc outcomes %d/%d' % (len(kit_insns & seen), len(kit_insns), len(jall & jseen), len(jall))
    if miss:
        s += '\n  missed insns %s' % [hex(a) for a in miss[:40]]
    if jmiss:
        s += '\n  missed outcomes %s' % [(hex(a), b) for a, b in jmiss[:40]]
    if exp:
        s += '\n  expected unreachable %s' % [(hex(a), b) for a, b in exp]
    return s, not miss and not jmiss


def _static_cover(spec):
    img, _ = E.load_exe(spec.exe)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    insns, jcc = set(), {}
    for lo, hi in spec.cover:
        for i in md.disasm(bytes(img.read(lo, hi - lo)), lo):
            if i.address >= hi:
                break
            if i.mnemonic != 'nop':
                insns.add(i.address)
                if i.mnemonic.startswith('j') and i.mnemonic != 'jmp':
                    jcc[i.address] = int(i.op_str, 16)
    return insns, jcc


def _line(r):
    s = 'seed %d: trials %d frames %d mismatches %s nan_tol %d x87 0/0 %d (%.0fs)' % (
        r['seed'], r['trials'], r['frames'], r['bad'] or 0, r['nan_tol'], r['div00'], r['secs'])
    return s


def main(*specs, argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--spec', default=specs[0].name, choices=[s.name for s in specs])
    ap.add_argument('--seeds', default='1')
    ap.add_argument('--n', type=int, default=200)
    ap.add_argument('--jobs', type=int, default=max(1, min(8, (os.cpu_count() or 2) // 2)))
    ap.add_argument('--neg', default=None, help='a control name, or "all": main run + every control')
    ap.add_argument('--neg-n', type=int, default=None, help='trials per control (default --n)')
    ap.add_argument('--show', type=int, default=3)
    ap.add_argument('--stop', action='store_true', help='stop at the first mismatch')
    ap.add_argument('--snap', default=None, help='other snapshot (open2h_mem_*.bin)')
    ap.add_argument('--child', default=None, help=argparse.SUPPRESS)
    a = ap.parse_args(argv)
    spec = next(s for s in specs if s.name == a.spec)
    if a.snap:
        spec.snapshot, spec.run_dir = a.snap, None
    SHOW[0], STOP[0] = a.show, a.stop
    warnings.filterwarnings('ignore', 'overflow encountered', RuntimeWarning)   # f32() of huge edge values
    seeds = _seeds(a.seeds)
    if a.child is not None or (len(seeds) == 1 and a.neg in (None, '') or a.stop):
        if a.neg and a.neg != 'none':
            spec.negs[a.neg]()
        res = []
        for sd in seeds:
            r = Kit(spec, sd).run(a.n)
            r['neg'] = a.neg
            res.append(r)
        if a.child is not None:
            json.dump(res, open(a.child, 'w'))
            return 0
        return _summary(spec, res, [])
    # parallel: one child per (control, seed)
    jobs = [(None, sd, a.n) for sd in seeds]
    if a.neg == 'all':
        jobs += [(nm, sd, a.neg_n or a.n) for nm in spec.negs for sd in seeds[:1]]
    elif a.neg:
        jobs = [(a.neg, sd, a.neg_n or a.n) for sd in seeds]
    tmp = tempfile.mkdtemp(prefix='fuzzkit_')
    procs, done = [], []
    script = os.path.abspath(sys.argv[0])
    pending = list(jobs)
    while pending or procs:
        while pending and len(procs) < a.jobs:
            nm, sd, n = pending.pop(0)
            out = os.path.join(tmp, '%s_%d.json' % (nm or 'main', sd))
            cmd = [sys.executable, script, '--spec', spec.name, '--seeds', str(sd), '--n', str(n),
                   '--show', str(a.show), '--child', out, '--neg', nm or 'none']
            if a.snap:
                cmd += ['--snap', a.snap]
            procs.append((subprocess.Popen(cmd), nm, sd, out))
        time.sleep(0.2)
        for p in list(procs):
            if p[0].poll() is not None:
                procs.remove(p)
                if p[0].returncode != 0 or not os.path.exists(p[3]):
                    done.append({'neg': p[1], 'seed': p[2], 'failed': p[0].returncode})
                else:
                    done += json.load(open(p[3]))
    for f in os.listdir(tmp):
        os.remove(os.path.join(tmp, f))
    os.rmdir(tmp)
    main_res = [r for r in done if r.get('neg') in (None, 'none')]
    neg_res = [r for r in done if r.get('neg') not in (None, 'none')]
    return _summary(spec, main_res, neg_res)


def _summary(spec, res, negs):
    ok = True
    print('== %s' % spec.name)
    for r in sorted(res, key=lambda r: r['seed']):
        if 'failed' in r:
            print('seed %d: child process failed (%s)' % (r['seed'], r['failed']))
            ok = False
            continue
        print(_line(r))
        if r['stats']:
            print('  stats', dict(sorted(r['stats'].items())))
        print('  stub calls', r['calls'])
        for ex in r['examples']:
            print('  ' + ex)
        ok &= not r['bad']
    good = [r for r in res if 'failed' not in r]
    if good:
        tot = sum(r['trials'] for r in good)
        nbad = sum(sum(r['bad'].values()) for r in good)
        cov, full = _coverage(spec, good)
        print('total: %d trials, %d mismatches; %s' % (tot, nbad, cov))
    for r in sorted(negs, key=lambda r: (r['neg'], r['seed'])):
        if 'failed' in r:
            print('neg %-12s child process failed (%s)' % (r['neg'], r['failed']))
            ok = False
            continue
        nb = sum(r['bad'].values())
        print('neg %-12s %s %d/%d trials %s' % (r['neg'], 'CAUGHT' if nb else 'NOT CAUGHT', nb, r['trials'], r['bad']))
        if nb and r['examples']:
            print('  ' + r['examples'][0].split('\n')[0] + ' | ' + r['examples'][0].split('\n')[1].strip()[:150])
        ok &= nb > 0
    return 0 if ok else 1
