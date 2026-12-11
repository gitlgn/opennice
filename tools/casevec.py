# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Case vectors: check a C port against its (already verified) Python port without
the emulator.

    record  generate states (memory snapshot of a test run + random changes from the
            port's spec), run the Python port on each and store a case: the input
            (changed bytes), the arguments / stack locals, every effect call with the
            value it returned, and the output (bytes that changed). The snapshot
            pages the cases use go into the file once, so it is self-contained.
    replay  run the C routine of engine/build/n2test.dll (tools/cport.py, pages of
            the engine address space mapped on demand) on every case with the same
            effect-call returns, and compare memory, locals and the effect calls.
    check   record into a temporary file and replay (the usual fuzz run).

usage: casevec.py record <spec> <file.cv> [--n N] [--seed S] [--run DIR]
       casevec.py replay <file.cv> [--dll DLL] [--show K]
       casevec.py check <spec> [--n N] [--seed S] [--run DIR] [--dll DLL] [--show K]
       (specs: see SPECS at the end; the DLL is copied before loading, so the test build
       can be rebuilt while a replay runs)

A spec (Spec below) is the per-port config:
    py(m, args, loc, fx)  runs the Python port; m a physics.Mem, loc the stack locals
                          {esp offset: u32} (inline blocks) or None, fx the effect calls
    c_fn, sig             C export and its parameters: 'loc' (an n2_cam_loc *, the 68
                          dwords of loc), 'u32', 'i32', 'f32'
    gen(r, m)             changes the state (fill() helps) and returns
                          (args, loc list of 68 u32 or None, fx oracle)
    cover                 Python functions whose line coverage is reported
The fx oracle answers the Python port's effect calls: oracle(key, args) ->
(value for Python, expected C log entry (addr, args, n_args_c), value for C).
queue_fx() is the oracle of ports whose effect calls are n2_fx(addr, n, args) in C
and fx(addr, *args) in Python (floats as float32 bits, ints as u32): the k-th call
returns the k-th drawn value on both sides (n2t_fx_queue). A C value
('mouse', state16, hresult) goes to n2t_set_mouse instead.

Compared exactly: all memory (every page either side wrote), the 68 locals, the
effect-call sequence (address, arguments; C arguments beyond the expected ones only
where the spec says how many the C side passes). Differences that are only the sign
/ payload of a NaN are counted apart and do not fail (--strict-nan: they do): with
two NaN operands, or a NaN operand and a freshly made default NaN, Python (SSE: the
first operand wins), the C build and the x87 (larger significand) can pick different
ones; the emulator-based fuzzers counted them apart the same way. Exceptions of
the Python port (e.g. math.sin of an infinite angle) skip the case and are counted.
"""
import argparse
import atexit
import collections
import ctypes
import glob
import lzma
import os
import pickle
import random
import re
import shutil
import struct
import sys
import tempfile
import time

import numpy as np

import physics as ph

W = 0xffffffff
PAGE = 0x1000
HERE = os.path.dirname(os.path.abspath(__file__))
DLL = os.path.join(HERE, '..', 'engine', 'build', 'n2test.dll')
RUN = os.path.join(os.environ.get('N2_TEST_DIR', '.'), '_run4')   # env N2_TEST_DIR = test copy
NAN, INF = float('nan'), float('inf')
NANS = (NAN, -NAN, INF, -INF)
_f32 = lambda v: struct.unpack('<f', struct.pack('<f', v))[0]


# ----------------------------------------------------------------- memory

class Mem32:
    """Engine memory as pages: own writes over a layer over the snapshot. `used`
    collects the snapshot pages touched (they go into the case file)."""

    def __init__(self, base, layer=None, used=None):
        self.base, self.layer, self.used, self.own = base, layer or {}, used, {}

    def _pg(self, b, w):
        p = self.own.get(b)
        if p is not None:
            return p
        src = self.layer.get(b)
        if src is None:
            src = self.base.get(b)
            if src is None:
                raise MemoryError('unmapped engine memory %#x' % b)
            if self.used is not None:
                self.used.add(b)
        if not w:
            return src
        p = self.own[b] = bytearray(src)
        return p

    def read(self, a, n):
        a &= W
        o = a & (PAGE - 1)
        if o + n <= PAGE:
            return bytes(self._pg(a - o, False)[o:o + n])
        out = bytearray()
        while n:
            o = a & (PAGE - 1)
            k = min(PAGE - o, n)
            out += self._pg(a - o, False)[o:o + k]
            a, n = a + k, n - k
        return bytes(out)

    def write(self, a, d):
        a &= W
        i = 0
        while i < len(d):
            o = (a + i) & (PAGE - 1)
            k = min(PAGE - o, len(d) - i)
            self._pg((a + i) - o, True)[o:o + k] = d[i:i + k]
            i += k


def snapshot(run_dir=RUN):
    """Pages of the open2h_mem_*.bin snapshots of a test run (first snapshot wins)."""
    snaps = sorted((int(m.group(1)), p) for p in glob.glob(os.path.join(run_dir, 'open2h_mem_*.bin'))
                   if (m := re.search(r'open2h_mem_(\d+)\.bin$', p)))
    if not snaps:
        raise SystemExit('no open2h_mem_*.bin in ' + run_dir)
    pages = {}
    for _, path in snaps:
        d = open(path, 'rb').read()
        p, tmp = 0, {}
        while p < len(d):
            a, n = struct.unpack_from('<II', d, p)
            p += 8
            off = 0
            while off < n:
                x = a + off
                b = x & ~(PAGE - 1)
                pg = tmp.setdefault(b, bytearray(PAGE))
                k = min(PAGE - (x - b), n - off)
                pg[x - b:x - b + k] = d[p + off:p + off + k]
                off += k
            p += n
        for b, pg in tmp.items():
            pages.setdefault(b, bytes(pg))
    return pages


def _runs(new, old, b):
    """Changed bytes of page b as [(addr, bytes)], gaps under 8 bytes merged."""
    x = np.frombuffer(bytes(new), np.uint8)
    y = np.frombuffer(bytes(old), np.uint8)
    idx = np.flatnonzero(x != y)
    if not idx.size:
        return []
    cut = np.flatnonzero(np.diff(idx) > 8)
    lo = np.concatenate(([idx[0]], idx[cut + 1]))
    hi = np.concatenate((idx[cut], [idx[-1]])) + 1
    return [(b + int(s), bytes(new[s:e])) for s, e in zip(lo, hi)]


def _delta(mem, under):
    """Runs of every page mem wrote, against `under` (a Mem32 view or page dict)."""
    out = []
    for b in sorted(mem.own):
        out += _runs(mem.own[b], under(b), b)
    return out


def _apply(base, runs):
    """Page dict (bytes) of base + runs, only the pages the runs touch."""
    pages = {}
    for a, d in runs:
        b = a & ~(PAGE - 1)
        if b not in pages:
            pages[b] = bytearray(base(b))
        pages[b][a - b:a - b + len(d)] = d
    return {b: bytes(v) for b, v in pages.items()}


# ----------------------------------------------------------------- state generation

def R(lo, hi):
    """float32 uniform in [lo, hi]"""
    return lambda r, m: _f32(r.uniform(lo, hi))


def I(lo, hi):
    """int in range(lo, hi)"""
    return lambda r, m: r.randrange(lo, hi)


BITS = lambda r, m: r.getrandbits(32)
S32 = lambda r, m: r.getrandbits(32) - (1 << 31)


def MASK(*masks):
    """random bits & one of the masks"""
    return lambda r, m: r.getrandbits(32) & r.choice(masks)


def ROT(*noise):
    """a rotation matrix (9 floats, row-major) from random Euler angles, plus noise"""
    def g(r, m):
        q = r.choice(noise or (0.0,))
        M = ph.rot_euler(_f32(r.uniform(-3.2, 3.2)), _f32(r.uniform(-1.5, 1.5)), _f32(r.uniform(-3.2, 3.2)))
        return [_f32(v + (r.uniform(-q, q) if q else 0.0)) for v in M]
    return g


def at(bases, *offs):
    """[base + off for every base and offset]"""
    return [b + o for b in bases for o in offs]


_PACK = {'u32': '<I', 'i32': '<i', 'f32': '<f', 'i16': '<h', 'u16': '<H', 'u8': '<B'}


def fill(r, m, fields):
    """Random values into memory. fields: (kind, addr or [addrs], choices[, p[, nans]]):
    kind u32 / i32 / f32 / i16 / u16 / u8; choices a list (repeat an entry to weight it)
    of constants or callables (r, m) -> value; a list value is written to consecutive
    addresses; a float for an integer kind is stored as its float32 bits. f32 only: with probability p the value becomes one of `nans` (default
    NaN, -NaN, +inf, -inf; pass (NAN,) for angles). Integer values are masked."""
    for fd in fields:
        kind, addrs, choices = fd[:3]
        p = fd[3] if len(fd) > 3 else 0.0
        nans = fd[4] if len(fd) > 4 else NANS
        fmt = _PACK[kind]
        size = struct.calcsize(fmt)
        for a in (addrs if isinstance(addrs, (list, tuple, range)) else [addrs]):
            v = r.choice(choices)
            v = v(r, m) if callable(v) else v
            vals = v if isinstance(v, (list, tuple)) else [v]
            for k, x in enumerate(vals):
                if kind == 'f32':
                    if p and r.random() < p:
                        x = r.choice(nans)
                    d = struct.pack('<f', x)
                else:
                    x = struct.unpack('<I', struct.pack('<f', x))[0] if isinstance(x, float) else x
                    d = (x & ((1 << 8 * size) - 1)).to_bytes(size, 'little')
                m.write(a + size * k, d)


def _u32(v):
    if isinstance(v, float):
        return struct.unpack('<I', struct.pack('<f', v))[0]
    return int(v) & W


def queue_fx(r, draw, n_args=None):
    """Oracle of n2_fx-style ports (see the module doc): every call returns draw(r)
    (u32) on both sides; n_args: {addr: C argument count} where C passes more."""
    n_args = n_args or {}

    def oracle(key, args):
        v = draw(r) & W
        a = tuple(_u32(x) for x in args)
        return v, (key, a, n_args.get(key, len(a))), v
    return oracle


class Spec:
    def __init__(self, name, py, c_fn, sig, gen, cover=(), doc=''):
        self.name, self.py, self.c_fn, self.sig, self.gen, self.cover, self.doc = name, py, c_fn, sig, gen, cover, doc


# ----------------------------------------------------------------- coverage

class _Cover:
    """Line coverage of the spec's Python functions (sys.monitoring)."""
    TOOL = 4

    def __init__(self, funcs):
        self.codes, self.lines, self.hit = set(), set(), set()
        todo = [getattr(f, '__code__', f) for f in funcs]
        while todo:
            co = todo.pop()
            if co in self.codes:
                continue
            self.codes.add(co)
            self.lines |= {(co.co_filename, ln) for _, _, ln in co.co_lines()     # (def line: no event)
                           if ln is not None and ln != co.co_firstlineno}
            todo += [c for c in co.co_consts if hasattr(c, 'co_lines')]
        mon = getattr(sys, 'monitoring', None)
        self.mon = mon
        if mon is None or not self.codes:
            return
        try:
            mon.use_tool_id(self.TOOL, 'casevec')
        except ValueError:
            self.mon = None
            return
        hit = self.hit

        def line(code, ln):
            hit.add((code.co_filename, ln))
            return mon.DISABLE
        mon.register_callback(self.TOOL, mon.events.LINE, line)
        for co in self.codes:
            mon.set_local_events(self.TOOL, co, mon.events.LINE)

    def close(self):
        if self.mon:
            for co in self.codes:
                self.mon.set_local_events(self.TOOL, co, 0)
            self.mon.register_callback(self.TOOL, self.mon.events.LINE, None)
            self.mon.free_tool_id(self.TOOL)
            self.mon = None
        miss = sorted(self.lines - self.hit)
        return len(self.lines & self.hit), len(self.lines), ['%s:%d' % (os.path.basename(f), n) for f, n in miss]


# ----------------------------------------------------------------- record

def record(spec, n, seed=1, run_dir=RUN, path=None, base=None):
    """Run the Python port on n generated cases; returns the case-vector dict (and
    writes it to path)."""
    base = base if base is not None else snapshot(run_dir)
    used = set()
    r = random.Random(seed)
    cov = _Cover(spec.cover)
    cases, stats = [], collections.Counter()
    t0 = time.perf_counter()
    for k in range(n):
        gm = Mem32(base, used=used)
        args, loc, oracle = spec.gen(r, ph.Mem(gm))
        layer = {b: bytes(p) for b, p in gm.own.items()}
        inp = _delta(gm, lambda b: base[b])
        pm = Mem32(base, layer, used)
        calls = []

        def fx(key, *a):
            pv, ce, cv = oracle(key, a)
            calls.append((ce, cv))
            return pv
        ploc = {4 * i: v for i, v in enumerate(loc)} if loc is not None else None
        try:
            spec.py(ph.Mem(pm), args, ploc, fx)
        except Exception as e:
            stats['skipped: Python %s' % type(e).__name__] += 1
            continue
        if ploc is not None and set(ploc) != {4 * i for i in range(len(loc))}:
            raise RuntimeError('Python port wrote locals outside 0..%#x: %s' % (4 * len(loc), sorted(set(ploc))))
        out = _delta(pm, lambda b: layer[b] if b in layer else base[b])
        for ce, _ in calls:
            stats['call %s' % (('%#x' % ce[0]) if isinstance(ce[0], int) else ce[0])] += 1
        cases.append({'args': tuple(args), 'loc': None if loc is None else tuple(v & W for v in loc),
                      'loc_out': None if loc is None else tuple(ploc[4 * i] & W for i in range(len(loc))),
                      'inp': inp, 'out': out, 'calls': calls})
    dt = time.perf_counter() - t0
    hit, tot, miss = cov.close()
    cv = {'spec': spec.name, 'c_fn': spec.c_fn, 'sig': spec.sig, 'seed': seed, 'n': n,
          'base': {b: base[b] for b in sorted(used)}, 'cases': cases, 'stats': dict(stats),
          'cover': (hit, tot, miss), 'time': dt}
    print('%s: recorded %d cases of %d in %.1f s (%.2f ms/case), %d snapshot pages; Python lines %d of %d%s'
          % (spec.name, len(cases), n, dt, 1000 * dt / max(n, 1), len(used), hit, tot,
             (', not: ' + ' '.join(miss[:12])) if miss else ''))
    sk = {k: v for k, v in stats.items() if k.startswith('skipped')}
    if sk:
        print('  ', sk)
    if path:
        with lzma.open(path, 'wb', preset=6) as fh:
            pickle.dump(cv, fh, protocol=5)
        print('   wrote %s (%d KiB)' % (path, os.path.getsize(path) // 1024))
    return cv


# ----------------------------------------------------------------- replay

class _Loc(ctypes.Structure):
    _fields_ = [('s', ctypes.c_uint32 * 68)]


_CT = {'u32': ctypes.c_uint32, 'i32': ctypes.c_int32, 'f32': ctypes.c_float, 'loc': ctypes.POINTER(_Loc)}


def load_dll(dll=DLL):
    """cport.CPort on a temporary copy of the DLL (the build output stays unlocked)."""
    import cport
    fd, tmp = tempfile.mkstemp(suffix='.dll', prefix='casevec_')
    os.close(fd)
    shutil.copyfile(dll, tmp)
    cp = cport.CPort(tmp)

    def gone():
        try:
            ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(cp.lib._handle))
            os.remove(tmp)
        except Exception:
            pass
    atexit.register(gone)
    L = cp.lib
    L.n2t_fx_queue.argtypes = [ctypes.POINTER(ctypes.c_uint32), ctypes.c_int]
    L.n2t_fx_queue.restype = None
    L.n2t_set_mouse.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
    L.n2t_set_mouse.restype = None
    L.n2t_fx_reset.argtypes = [ctypes.c_uint32]
    return cp


def _isnan(u):
    return (u & 0x7fffffff) > 0x7f800000


def _nan_only(xs, ys):
    """Equal-length dword sequences that differ only in NaN bits."""
    return len(xs) == len(ys) and all(x == y or (_isnan(x) and _isnan(y)) for x, y in zip(xs, ys))


def replay(cv, dll=DLL, show=3, cp=None, show_nan=0, strict_nan=False):
    """Run the C routine on every case of cv (dict or path); returns the number of
    mismatching cases (NaN-bits-only cases count only with strict_nan)."""
    if isinstance(cv, str):
        with lzma.open(cv, 'rb') as fh:
            cv = pickle.load(fh)
    cp = cp or load_dll(dll)
    L = cp.lib
    fn = getattr(L, cv['c_fn'])
    fn.argtypes = [_CT[s] for s in cv['sig']]
    fn.restype = None
    base = cv['base']
    res, kinds = collections.Counter(), collections.Counter()
    empty = (ctypes.c_uint32 * 1)()
    t0 = time.perf_counter()
    for k, c in enumerate(cv['cases']):
        layer = _apply(base.__getitem__, c['inp'])
        mem = Mem32(base, layer)
        rets = [v for _, v in c['calls']]
        mouse = [v for v in rets if isinstance(v, tuple)]
        if mouse:
            L.n2t_set_mouse(mouse[0][1], mouse[0][2])
            L.n2t_fx_queue(empty, 0)
        else:
            q = [v if isinstance(v, int) else 0 for v in rets]
            L.n2t_fx_queue((ctypes.c_uint32 * max(1, len(q)))(*q), len(q))
        L.n2t_fx_reset(0)
        loc = None
        args = []
        ai = iter(c['args'])
        for s in cv['sig']:
            if s == 'loc':
                loc = _Loc()
                loc.s[:] = list(c['loc'])
                args.append(ctypes.byref(loc))
            else:
                args.append(next(ai))
        why = []
        try:
            cp.run(mem, cv['c_fn'], *args)
        except Exception as e:
            why.append('C run: %s' % e)
        # memory
        want_pages = _apply(lambda b: layer[b] if b in layer else base[b], c['out'])
        under = lambda b: layer[b] if b in layer else base[b]
        nan_only = True
        for b in sorted(set(want_pages) | set(mem.own)):
            want = want_pages.get(b) or under(b)
            got = bytes(mem.own[b]) if b in mem.own else under(b)
            if want != got:
                x, y = np.frombuffer(want, '<u4'), np.frombuffer(got, '<u4')
                d = np.flatnonzero(x != y)
                nan_only &= _nan_only([int(v) for v in x[d]], [int(v) for v in y[d]])
                why.append('mem ' + ' '.join('%#x C %08x Py %08x' % (b + 4 * i, y[i], x[i]) for i in d[:4])
                           + (' (+%d)' % (len(d) - 4) if len(d) > 4 else ''))
        # locals
        if loc is not None and tuple(loc.s) != c['loc_out']:
            d = [i for i in range(68) if loc.s[i] != c['loc_out'][i]]
            nan_only &= _nan_only([loc.s[i] for i in d], [c['loc_out'][i] for i in d])
            why.append('locals ' + ' '.join('%#x C %08x Py %08x' % (4 * i, loc.s[i], c['loc_out'][i]) for i in d[:4]))
        # effect calls
        got = cp.fx_calls()
        want = [ce for ce, _ in c['calls']]
        for f_, _ in got:
            kinds[f_] += 1
        ok = len(got) == len(want)
        fxnan = ok
        if ok:
            for (gf, ga), (wf, wa, wn) in zip(got, want):
                if gf != wf or len(ga) != wn or ga[:len(wa)] != wa:
                    ok = False
                    fxnan = fxnan and gf == wf and len(ga) == wn and _nan_only(ga[:len(wa)], wa)
        if not ok:
            nan_only &= fxnan
            i = next((i for i in range(min(len(got), len(want)))
                      if (got[i][0], got[i][1][:len(want[i][1])]) != want[i][:2]), min(len(got), len(want)))
            fmt = lambda e: '%s(%s)' % (('%#x' % e[0]) if isinstance(e[0], int) else e[0], ','.join('%x' % v for v in e[1]))
            why.append('fx call %d of %d/%d: C %s Py %s' % (i, len(got), len(want), fmt(got[i]) if i < len(got) else '-',
                                                           fmt(want[i]) if i < len(want) else '-'))
        if not why:
            res['equal'] += 1
        elif nan_only and not any(w.startswith('C run') for w in why):
            res['NaN bits only'] += 1
            if res['NaN bits only'] <= show_nan:
                print('  case %d (NaN bits only)' % k, *why, sep='\n    ')
        else:
            res['DIFFER'] += 1
            if res['DIFFER'] <= show:
                print('  case %d' % k, *why, sep='\n    ')
    dt = time.perf_counter() - t0
    n = len(cv['cases'])
    print('%s: C %s on %d cases in %.2f s (%.3f ms/case): %s' % (cv['spec'], cv['c_fn'], n, dt, 1000 * dt / max(n, 1),
                                                                 dict(res)))
    print('   C effect calls:', ' '.join('%s x%d' % ((('%#x' % f) if isinstance(f, int) else f), v)
                                       for f, v in sorted(kinds.items())))
    return res['DIFFER'] + (res['NaN bits only'] if strict_nan else 0)


# ----------------------------------------------------------------- specs

CARS8 = [ph.CARS + ph.CAR_SIZE * i for i in range(8)]


def _camera_gen(r, m):
    """camera.camera_frame vs n2_camera_frame: view modes, chase geometry, mouse look,
    free look, mirror; the camera car's road point and its successor changed too."""
    nroad = m.i32(ph.ROAD_COUNT)
    fill(r, m, [
        ('u32', 0x4af498, [I(0, 8)]),
        ('u32', 0x4990c0, [0, 0, 1, 1, 1, 1, 2, 2, 3, BITS]),
        ('u32', at(CARS8, 0xa8), [BITS, MASK(~0x20000), MASK(0x20000)]),
        ('f32', at(CARS8, 0xac, 0xb0, 0xb4, 0x408, 0x40c, 0x410), [R(-3000, 3000)], 0.003),
        ('f32', at(CARS8, 0xf0), [ROT(0, 0, 0.02, 0.3)], 0.003),
        ('u32', at(CARS8, 0xec), [I(0, nroad - 1), 0, nroad - 2]),
        ('f32', at(CARS8, 0x120, 0x128), [R(-1, 1), R(-30, 30), 0.0], 0.01, (NAN,)),
        ('f32', at(CARS8, 0x14c), [R(-100, 100), R(0, 90), 0.0], 0.01),
        ('i16', at(CARS8, 0x5c), [I(0, 24), -1, I(-3, 40)]),
        ('f32', at(CARS8, 0x78), [R(1, 40), R(5, 15), R(-10, 0), 0.0, -0.0, R(0, 100)], 0.005),
        ('f32', at(CARS8, 0x7c), [R(0, 10), R(-10, 10)], 0.005),
        ('f32', at(CARS8, 0x80, 0x84, 0x88, 0x8c), [R(-5, 5), R(-100, 100), 0.0], 0.005),
        ('f32', at(CARS8, 0x30), [R(-1000, 30000), R(0, 3000)], 0.005),
        ('i16', 0x4d4f58, [I(0, 1024), I(-32768, 32768)]), ('i16', 0x4d4f54, [I(0, 768), I(-32768, 32768)]),
        ('u32', [0x4e1a94, 0x4e1ca4], [640, 800, 1024, I(-5, 40000)]),
        ('u32', [0x4d4f5c, 0x4d4ad8, 0x4d4adc, 0x4d82b4], [BITS]),
        ('u32', 0x4d82c0, [0, 0, 1, BITS]),
        ('f32', [0x4d5184, 0x4d5188], [R(-1, 1), R(-3, 3), 0.0], 0.01, (NAN,)),
        ('u32', 0x4d3e3c, [MASK(0, 0x10, 0x2000000, 0x2000010, W)]),
        ('u32', range(0x485698, 0x4857a8, 4), [0, 0, BITS]),
        ('u32', [0x4d465c, 0x4da410, 0x4c5b00], [0, 0, 1]),
    ])
    if all(m.u32(a) for a in (0x4d465c, 0x4da410, 0x4c5b00)):
        m.put_u32(0x4c5b00, 0)                     # network camera: not ported
    car = ph.CARS + ph.CAR_SIZE * m.i32(0x4af498)
    p = m.u32(ph.ROAD_BASE) + ph.ROAD_SIZE * m.i32(car + 0xec)
    fill(r, m, [('f32', at([p, p + ph.ROAD_SIZE], 0x10, 0x1c, 0x28), [R(-1, 1)], 0.01),
                ('f32', at([p, p + ph.ROAD_SIZE], 0x30), [R(-1000, 30000)], 0.01)] if r.random() < 0.3 else [])
    fill(r, m, [('f32', car + 0x30, [lambda r, m: m.f32(p + 0x30), lambda r, m: m.f32(p + 0x98)])] if r.random() < 0.1 else [])
    st = [r.choice([0, I(-20, 21)(r, m), I(-400, 400)(r, m), S32(r, m)]) for _ in range(3)]
    st.append(int.from_bytes(bytes(r.choice([0, 0x80, r.getrandbits(8)]) for _ in range(4)), 'little'))
    hr = r.choice([0] * 16 + [0x8007001e] * 3 + [0x8007000c, 1])
    loc = [r.getrandbits(32) for _ in range(68)]
    loc[0x5c // 4] = r.choice([0, 0, 1, r.getrandbits(32)])

    def oracle(key, args):
        if key == 'mouse_state':                   # C: GetDeviceState(16, buf) -> HRESULT
            return (None if hr == 0x8007001e else tuple(st)), (0x4492d2, (16,), 2), \
                ('mouse', struct.pack('<iiiI', *st), hr)
        return None, (0x4492e4, (), 0), None       # mouse_acquire
    return (), loc, oracle


def _camera_py(m, args, loc, fx):
    import camera
    camera.camera_frame(m, loc, fx)


def _ambient_gen(r, m):
    """sound.ambient_frame vs n2_ambient_frame: cars' engine / squeal / wind channels,
    zones and point sounds around the road point, random channel answers."""
    rp = r.choice([r.randrange(0, 600), r.randrange(-5, 5), r.randrange(-40000, 40000)])
    near = lambda r, m: max(-32768, min(32767, rp + r.randrange(-30, 30)))
    big = r.random() < 0.05
    ndef = r.randrange(1, 12)
    zones = [0x4c1f00 + 0x18 * k for k in range(64)]
    points = [0x4c1700 + 0x20 * k for k in range(64)]
    chan = [-1, -1, I(0, 16), I(0, 16), BITS, 0x1ffff]
    vol = [R(0, 1), 1.0, 0.0, R(0, 2)]
    fill(r, m, [
        ('u32', 0x46e384, [BITS]),
        ('f32', 0x4d404c, [R(0, 0.1), R(0, 0.05), 0.0, R(0, 2), R(-0.1, 0.1)], 0.01),
        ('u32', 0x46f5dc, [0] + [1] * 19),
        ('u32', 0x4ab8d0, [1, 2, 4, 4, 8, I(0, 9)]),
        ('u32', 0x4af498, [I(0, 8)]),
        ('u32', 0x4c01dc, [0, 0, 0, 1, 2]), ('u32', 0x4d4664, [0, 0, 1]), ('u32', 0x4c5b00, [0] * 9 + [1]),
        ('u32', 0x4c16f4, chan),
        ('f32', [0x4c16f8, 0x4c3100, 0x4c3188], vol, 0.005),
        ('u32', range(0x485778, 0x4857a8, 4), [BITS]),
        ('u32', at(CARS8, 0xac, 0xb0, 0xb4, 0x114, 0x118, 0x11c), [BITS]),
        ('i16', at(CARS8, 0x578), [0, 0, 1, I(-32768, 32768)]),
        ('u32', at(CARS8, 0x724, 0x72c, 0x734, 0x738, 0x73c), chan),
        ('f32', at(CARS8, 0x224), [R(0, 8000), R(2000, 6000), 0.0, R(3000, 9000)], 0.01),
        ('f32', at(CARS8, 0x23c), [R(5000, 8000), R(0, 8000), 0.0], 0.01),
        ('f32', at(CARS8, 0x26c), [R(500, 2000), R(0, 9000), 0.0], 0.01),
        ('f32', at(CARS8, 0x278), [R(0, 1), 1.0, 0.0, R(-1, 2)], 0.01),
        ('f32', at(CARS8, 0x248), [R(-50, 50), R(-50, 0), 0.0, -0.0], 0.01),
        ('f32', at(CARS8, 0x25c), [R(1, 100), R(-10, 100), 0.0], 0.01),
        ('f32', at(CARS8, 0x228), [R(-1, 2)], 0.01),
        ('u32', at(CARS8, 0xa8), [MASK(0, 0x400, W, 0xfffffbff)]),
        ('f32', at(CARS8, 0x1a8), [R(0, 100), R(0, 30), 0.0], 0.01),
        ('f32', at(CARS8, 0x184), [R(1, 30), R(-5, 30), 0.0], 0.01),
        ('i16', at([0x4c2500 + 0x30 * d for d in range(ndef + 1)], 2), [0, 0, 1, I(-32768, 32768)]),
        ('f32', at([0x4c2500 + 0x30 * d for d in range(ndef + 1)], 8), [R(0, 1), R(0, 3)], 0.005),
        ('i16', at([0x4c2500 + 0x30 * d for d in range(ndef + 1)], 0xc, 0xe, 0x10, 0x12),
         [I(0, 100), I(-50, 300), 0, I(0, 200)]),
        ('u32', [0x4c24d0, 0x4c24d4], [BITS]),
        ('u32', 0x4c16f0, [0, 1, 2, 4, 8, I(0, 65), 64]),
        ('i16', at(zones, 0, 2) + at(points, 0x1c, 0x1e), [near] if not big else [rp - 5, rp + 5]),
        ('i16', at(zones, 4), [I(0, ndef + 1), I(0, ndef + 1), -1]),
        ('i16', at(zones, 6), [I(0, 40), I(0, 40), I(0, 40), -1]),
        ('f32', at(zones, 8), [R(-1, 5), 0.0, R(0, 0.05), R(-0.01, 0.01)], 0.01),
        ('f32', at(zones, 0xc), [R(0, 1), 0.0, R(0, 0.05), R(-0.5, 1.5), 1.0], 0.01),
        ('i16', at(zones, 0x10, 0x12) + at(points, 0x1a), [-1, I(0, 16), I(-32768, 32768)]),
        ('i16', at(zones, 0x14), [0, 0, 1, I(-32768, 32768)]),
        ('u32', 0x4c3104, [0, 1, 2, 4, 8, I(0, 65), 64]),
        ('u32', at(points, 0, 4, 8), [BITS, R(0, 3)]),
        ('f32', at(points, 0xc, 0x10), [R(0, 3)], 0.005),
        ('i16', at(points, 0x14), [I(0, 40), -1]), ('i16', at(points, 0x16), [I(-32768, 32768)]),
        ('i16', at(points, 0x18), [I(0, ndef + 1)]),
    ])
    for c in CARS8:                                # +0x228 == +0x278 half the time (squeal)
        if r.random() < 0.5:
            m.write(c + 0x228, m.read(c + 0x278, 4))
    fail = r.random() < 0.15
    draw = (lambda r: W) if fail else \
        (lambda r: r.choice([W] * 3 + [r.randrange(16)] * 6 + [r.getrandbits(32), 0x1ffff, 0xffff0003]))
    return (rp & W,), None, queue_fx(r, draw)


def _ambient_py(m, args, loc, fx):
    import sound
    sound.ambient_frame(m, args[0], fx)


def _funcs(mod, *names):
    import importlib
    m = importlib.import_module(mod)
    return [getattr(m, n) for n in (names or [k for k, v in vars(m).items()
                                               if callable(v) and getattr(v, '__module__', '') == mod])]


SPECS = {
    'camera': lambda: Spec('camera', _camera_py, 'n2_camera_frame', ('loc',), _camera_gen,
                           _funcs('camera', 'camera_frame', 'mouse_poll', '_look_offset', '_mouse_angles',
                                  '_chase', '_put_rot', '_get_rot', '_loc_rot')),
    'ambient': lambda: Spec('ambient', _ambient_py, 'n2_ambient_frame', ('u32',), _ambient_gen,
                            _funcs('sound', 'ambient_frame', '_car_engine', '_zone', '_point', '_start',
                                   '_interval')),
}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=['record', 'replay', 'check'])
    ap.add_argument('what', help='spec name (record, check) or case file (replay)')
    ap.add_argument('file', nargs='?')
    ap.add_argument('--n', type=int, default=1000)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--run', default=RUN)
    ap.add_argument('--dll', default=DLL)
    ap.add_argument('--show', type=int, default=3)
    ap.add_argument('--strict-nan', action='store_true', help='NaN-bits-only cases fail too')
    ap.add_argument('--show-nan', type=int, default=0, help='also show this many NaN-bits-only cases')
    a = ap.parse_args(argv)
    if a.cmd == 'replay':
        return 1 if replay(a.what, a.dll, a.show, show_nan=a.show_nan, strict_nan=a.strict_nan) else 0
    spec = SPECS[a.what]()
    cv = record(spec, a.n, a.seed, a.run, a.file if a.cmd == 'record' else None)
    if a.cmd == 'check':
        return 1 if replay(cv, a.dll, a.show, show_nan=a.show_nan, strict_nan=a.strict_nan) else 0
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
