# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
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
       cport.py <n2_arc.exe> <game dir> <run_dir> racecheck [--steps N] [--p P] [--seed S]
       (race logic + AI: during a replay from the files (sim.py from-start --menu),
       before a sampled call of each race routine the memory is copied, the state
       changed at random, and the original (x86emu) and the C port run on copies;
       all written memory and the effect calls are compared)
"""
import argparse
import ctypes

# engine addresses 0x7eff8000..0x7f000000: the test build's stand-in for local arrays
# whose engine address the item code passes on (hit points of 0x415c50 and the like);
# fresh zero pages for every call, never written back
SCRATCH_LO, SCRATCH_HI = 0x7eff8000, 0x7f000000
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


_ACOS = ctypes.CFUNCTYPE(ctypes.c_double, ctypes.c_double)


def _acos_sub(h):
    """pi/2 - acos(h) as 0x42b344 computes it (race._acos: 64-bit x87 result, fsubr qword)."""
    import decimal
    import race
    return float(race._DEC.subtract(decimal.Decimal(1.570796326795), race._acos(h)))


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
        for fn in ('n2_driver_ai', 'n2_lap_update', 'n2_pit_stop'):
            getattr(self.lib, fn).argtypes = [ctypes.c_uint32]
            getattr(self.lib, fn).restype = None
        for fn in ('n2_ranking', 'n2_slipstream', 'n2_road_extents'):
            getattr(self.lib, fn).argtypes = []
            getattr(self.lib, fn).restype = None
        self.lib.n2_road_offset.argtypes = [ctypes.c_double] * 3 + [ctypes.c_int]
        self.lib.n2_road_offset.restype = ctypes.c_double
        self._acos = _ACOS(_acos_sub)
        self.lib.n2t_set_acos(self._acos)
        self._cb = _MISS(self._miss)
        self.lib.n2t_set_miss(self._cb)
        self.mem = None

    def _miss(self, page):
        a = page << 12
        if SCRATCH_LO <= a < SCRATCH_HI:                 # the test build's local buffers
            buf = ctypes.create_string_buffer(0x1000)
            self.scratch[page] = buf
            return ctypes.addressof(buf)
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

    def fx_calls(self):
        """The effect calls (n2_fx) logged since the last n2t_fx_reset: [(fn, args)]."""
        raw = self.lib.n2t_fx_log()
        out = []
        for i in range(self.lib.n2t_fx_count()):
            e = [raw[9 * i + k] for k in range(9)]
            out.append((e[0], tuple(e[2:2 + e[1]])))
        return out

    def patch_race(self, R):
        """Race logic + AI of race.py (module R) from the C port (engine/race_ai.c).
        The computer drivers' item use 0x42c0f0 runs race.ai_items after the C routine
        (with patch_items the C race code runs the C item code in place instead)."""
        car = lambda c: ph.CARS + ph.CAR_SIZE * c
        items = R.ai_items

        def call(m, fn, *a):
            self.lib.n2t_fx_reset(0xffffffff)
            self.run(m, fn, *a)
            for f_, args in self.fx_calls():
                if f_ == 0x42c0f0:
                    items(m, args[0])          # raises when its entry checks pass (not ported)
        R.driver_ai = lambda m, c: call(m, 'n2_driver_ai', car(c))
        R.lap_update = lambda m, c: call(m, 'n2_lap_update', car(c))
        R.pit_stop = lambda m, c: call(m, 'n2_pit_stop', car(c))
        R.ranking = lambda m: call(m, 'n2_ranking')
        R.slipstream = lambda m: call(m, 'n2_slipstream')
        R.road_extents = lambda m: call(m, 'n2_road_extents')

    def patch_controls(self, R):
        """The player's controls 0x428340 (engine/controls.c) for race.py. Its input poll
        is a logged no-op here (race.input_source writes the poll's outputs before the
        call); item fire 0x442b50 runs race.item_fire after the routine unless the items
        are in C too (patch_items)."""
        fire = R.item_fire

        def controls(m, c, fx=None):
            self.lib.n2t_fx_reset(0xffffffff)
            self.run(m, 'n2_player_controls', ph.CARS + ph.CAR_SIZE * c)
            if not getattr(self, 'items_c', False):
                for f_, args in self.fx_calls():
                    if f_ == 0x442b50:
                        fire(m, args[0], fx)
        R.player_controls = controls

    def patch_items(self, R):
        """The items (engine/items_*.c) for race.py (module R) and its item modules: item
        fire, the computer drivers' item use, hand-out, item timers, item use and the
        object pools' frame routines; the C race code calls the C items directly
        (n2t_items_c). Presentation calls return -1 like race.no_fx's sounds, the
        network object 0x44bf30 returns 0 (offline)."""
        import items_fxobj, items_fxpool, items_pickups, items_pool5, items_pool8, items_proj
        self.lib.n2t_items_c(1)
        self.items_c = True

        def c(fn):
            def call(m, *a, **kw):
                self.lib.n2t_fx_reset(0xffffffff)
                self.run(m, fn, *a)
            return call
        fire, ai, use, give = c('n2_item_fire'), c('n2_ai_items'), c('n2_item_use'), c('n2_give_items')
        R.item_fire = lambda m, car, fx=None: fire(m, car)
        R.ai_items = lambda m, a, fx=None: ai(m, a)
        R.item_use = lambda m, car: use(m, car)
        R.give_items = lambda m, d: give(m, d)
        R.item_frame = lambda m, fx=None: c('n2_item_frame')(m)
        for mod, name, fn in ((items_proj, 'proj_frame', 'n2_proj_frame'),
                              (items_fxobj, 'fxobj_frame', 'n2_fxobj_frame'),
                              (items_pickups, 'pickup_frame', 'n2_pickup_frame'),
                              (items_fxpool, 'boom_frame', 'n2_boom_frame'),
                              (items_pool5, 'pool5_frame', 'n2_pool5_frame'),
                              (items_pool8, 'pool8_frame', 'n2_pool8_frame'),
                              (items_fxpool, 'fx_frame', 'n2_fx_frame'),
                              (items_fxpool, 'mark_frame', 'n2_mark_frame')):
            setattr(mod, name, (lambda f: lambda m, fx=None: f(m))(c(fn)))

    def patch_tail(self, R):
        """The frame tail's dust, sparks, target lock (engine/tail_fx.c) and rain / snow
        particles (engine/tail_misc.c) for race.py."""
        def c(fn):
            def call(m, *a, **kw):
                self.lib.n2t_fx_reset(0xffffffff)
                self.run(m, fn)
            return call
        R.dust_frame = c('n2_dust_frame')
        R.spark_frame = c('n2_spark_frame')
        R.target_lock = c('n2_target_lock')
        R.precip_frame = c('n2_precip_frame')

    def run(self, mem, fn, *args):
        """Call C routine `fn` on memory `mem` (physics.Mem); changes are written back."""
        self.mem, self.pages, self.unmapped, self.scratch = mem, {}, set(), {}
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

# race routines: name in race.py -> (original, C export, argument is the car)
RACE = {'driver_ai': (0x429570, 'n2_driver_ai', True), 'lap_update': (0x426ee0, 'n2_lap_update', True),
        'pit_stop': (0x4290f0, 'n2_pit_stop', True), 'ranking': (0x427520, 'n2_ranking', False),
        'slipstream': (0x43a060, 'n2_slipstream', False), 'road_extents': (0x428ee0, 'n2_road_extents', False)}
# callees outside the port, stubbed in x86emu to log (cdecl, argument count)
RACE_FX = {0x442b50: 1, 0x42c0f0: 1, 0x43bf40: 0, 0x44c910: 2}


def _cow(pages):
    import x86emu as E
    mem = E.Memory()
    mem.pages = dict(pages)
    own = set()

    def w(a, d):
        for b in {(a + i) & ~0xfff for i in range(len(d))}:
            if b not in own:
                mem.pages[b] = bytearray(mem.pages[b])
                own.add(b)
        E.Memory.write(mem, a, d)
    mem.write = w
    mem.own = own
    return mem


def _race_mutate(rng, m, a, tags):
    """Random changes of one car (at a) and some race globals for coverage."""
    def maybe(p, name):
        if rng.random() < p:
            tags.append(name)
            return True
        return False
    if maybe(0.25, 'damage'):
        m.put_u32(a + 0xa8, m.u32(a + 0xa8) | rng.choice([0x8000, 0x10000, 0x18000]))
    if maybe(0.2, 'wear'):
        for o in (0x514, 0x530, 0x534, 0x518, 0x51c, 0x524):
            m.put_f32(a + o, rng.uniform(0.0, 1.0))
    if maybe(0.3, 'pitstate'):
        m.put_u32(a + 0x3f4, rng.choice([-1, 0, 1, 2, 3, 4, 5]) & 0xffffffff)
        m.put_f32(a + 0x3ec, rng.choice([0.0, 1.0, 3.0, 16.0]))
        m.put_f32(a + 0x3f0, rng.choice([0.0, 2.5]))
    if maybe(0.3, 'lane'):
        m.put_u32(a + 0x430, rng.choice([-1, 0, 1, 2]) & 0xffffffff)
        m.put_f32(a + 0x428, rng.uniform(-40, 40))
        m.put_f32(a + 0x434, rng.uniform(-0.2, 1.0))
    if maybe(0.25, 'overtake'):
        n = m.i32(ph.CAR_COUNT)
        m.put_u32(a + 0x444, rng.randrange(-1, n) & 0xffffffff)
        m.put_u32(a + 0x448, rng.randrange(-1, n) & 0xffffffff)
        m.put_f32(a + 0x44c, rng.uniform(-40, 40))
    if maybe(0.15, 'finished'):
        m.put_u32(a + 0xa8, m.u32(a + 0xa8) | 0x1000)
    if maybe(0.1, 'start'):
        m.put_u32(a + 0xa8, m.u32(a + 0xa8) | 0x40000)
        m.put_f32(a + 0x3e0, rng.choice([0.0, 5000.0]))
        m.put_f32(a + 0x3e4, rng.choice([0.0, 3000.0]))
    if maybe(0.15, 'air'):
        m.put_u32(a + 0xa8, m.u32(a + 0xa8) & ~0xf)
    if maybe(0.15, 'slow'):
        m.put_f32(a + 0x238, rng.uniform(0.0, 8.0))
    if maybe(0.15, 'timers'):
        m.put_f32(a + 0x4d8, rng.choice([0.0, 0.01, 3.0]))
        m.put_f32(a + 0x4a0, rng.choice([0.0, 0.5]))
        m.put_f32(a + 0x498, rng.choice([0.0, 2.99]))
    if maybe(0.1, 'mode4'):
        m.put_u32(0x4ab894, 4)
    if maybe(0.1, 'catchup'):
        m.put_u32(0x4d3e3c, m.u32(0x4d3e3c) | 0x2000)
    if maybe(0.1, 'mood'):
        m.put_u32(a + 0x4a8, 0)
    if maybe(0.1, 'lapjump'):
        m.put_u32(a + 0x10, (m.i32(a + 0xec) + rng.choice([-1, 1]) * (m.i32(ph.ROAD_COUNT) // 2 + 5)) & 0xffffffff)


def race_check(exe, root, run_dir, steps, p, seed):
    """See the usage: original vs C port per race routine on the replay's states."""
    import collections
    import struct as st
    import race as R
    import sim
    import x86emu as E
    _, text = E.load_exe(exe)
    rng = random.Random(seed)
    c = CPort()
    res = collections.Counter()
    STACK, MAGIC = 0x7e000000, 0xdead0000

    def acos_stub(cpu):
        h = cpu.arg_f64(0)
        ret = cpu.pop()
        if ret not in (0x42b349, 0x42b3c5):
            raise E.EmuError('acos from %#x' % ret)
        cpu.fpush(_acos_sub(h))              # the call and the fsubr qword after it
        cpu.eip = ret + 6

    def check(name, m, args):
        fn, cfn, is_car = RACE[name]
        mut = _cow(m.m.pages)
        tags = []
        if is_car:
            _race_mutate(rng, ph.Mem(mut), args[0], tags)
        em, cm = _cow(mut.pages), _cow(mut.pages)
        em.map_fast(STACK - 0x10000, bytes(0x20000))
        cpu = E.CPU(em, text)
        cpu.stubs = dict(E.N2_ARC_STUBS)
        cpu.stubs[0x45c894] = acos_stub
        log_o = []
        for f_, n in RACE_FX.items():
            def stub(cpu, f_=f_, n=n):
                log_o.append((f_, tuple(st.unpack('<%dI' % n, em.read(cpu.r['esp'] + 4, 4 * n)))))
                cpu.r['eax'] = 0
                cpu.eip = cpu.pop()
            cpu.stubs[f_] = stub
        cpu.r['esp'] = STACK
        for v in args[::-1]:
            cpu.push(v)
        cpu.push(MAGIC)
        cpu.eip = fn
        try:
            cpu.run({MAGIC}, max_steps=cpu.steps + 20_000_000)
        except Exception as e:
            res[name + ' skipped (emu %s)' % type(e).__name__] += 1
            return
        c.lib.n2t_fx_reset(0xffffffff)
        try:
            c.run(ph.Mem(cm), cfn, *args)
        except Exception as e:
            res[name + ' skipped (C %s)' % type(e).__name__] += 1
            return
        log_c = [(f_, a_[:RACE_FX.get(f_, len(a_))]) for f_, a_ in c.fx_calls()]
        diff = []
        for k in sorted(em.own | cm.own):
            if STACK - 0x10000 <= k < STACK + 0x10000:
                continue
            x, y = bytes(em.pages.get(k, mut.pages.get(k))), bytes(cm.pages.get(k, mut.pages.get(k)))
            if x != y:
                i = next(j for j in range(0x1000) if x[j] != y[j])
                diff.append('%#x' % (k + i))
        if log_o != log_c:
            diff.append('fx %s vs %s' % (log_o[:3], log_c[:3]))
        res[name] += 1
        if diff:
            res[name + ' DIFFER'] += 1
            if res[name + ' DIFFER'] <= 4:
                print(name, 'differs', tags, 'first at', diff[:4], flush=True)
        for t in tags:
            res['tag ' + t] += 1

    def wrap(name):
        orig = getattr(R, name)
        is_car = RACE[name][2]

        def w(m, *a):
            if rng.random() < p:
                args = (ph.CARS + ph.CAR_SIZE * a[0],) if is_car else ()
                check(name, m, args)
            return orig(m, *a)
        setattr(R, name, w)
    for name in RACE:
        wrap(name)
    sim.from_start(exe, root, run_dir, steps, menu=True)
    for k, v in sorted(res.items()):
        print('  %-40s %d' % (k, v))
    bad = sum(v for k, v in res.items() if k.endswith('DIFFER'))
    print('race routines: %d checks, %d differ' % (sum(res[n] for n in RACE), bad))
    return bad


def _ranges(a, b, base):
    """Pages that either copy-on-write memory (step_check.Run.cow) wrote."""
    pg = {k for m in (a, b) for k, v in m.pages.items() if base.pages.get(k) is not v}
    return [(k, k + 0x1000) for k in sorted(pg)]


if __name__ == '__main__':
    import sys
    if len(sys.argv) > 4 and sys.argv[4] == 'racecheck':
        ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
        ap.add_argument('exe')
        ap.add_argument('root')
        ap.add_argument('run_dir')
        ap.add_argument('cmd')
        ap.add_argument('--steps', type=int)
        ap.add_argument('--p', type=float, default=0.02)
        ap.add_argument('--seed', type=int, default=1)
        a = ap.parse_args()
        raise SystemExit(1 if race_check(a.exe, a.root, a.run_dir, a.steps, a.p, a.seed) else 0)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('run_dir')
    ap.add_argument('cmd', choices=['fuzz', 'step', 'fxcheck'])
    ap.add_argument('--cases', type=int, default=20000)
    ap.add_argument('--seed', type=int, default=1)
    a = ap.parse_args()
    fn = {'fuzz': fuzz_road, 'step': fuzz_step, 'fxcheck': fx_check}[a.cmd]
    raise SystemExit(1 if fn(a.exe, a.run_dir, a.cases, a.seed) else 0)
