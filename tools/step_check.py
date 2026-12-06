# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Check physics.step_end (section C, 0x432e88..0x43851f) against the original code.

The original runs in tools/x86emu.py on the game memory saved by the hook
(open2h_mem_<step>.bin snapshots, docs/hook.md) with the recorded registers
and stack of each step; physics.step_end runs on a copy of the same memory.

check: every recorded step, compared at checkpoints (car state, stack
       temporaries, random seed, contact list, particles) and at the end.
fuzz:  random changes to the recorded input (position, attitude, speed, spin,
       flags, a second car, objects, items, options, ...), compared at the end:
       car states of all cars, random seed, odometer, contact list, particles,
       sparks, skid marks, items, hit globals and the car meshes (dents).

usage: step_check.py <n2_arc.exe> <run_dir> check [--only STEP] [--n N] [--stop]
       step_check.py <n2_arc.exe> <run_dir> fuzz [--cases N] [--seed S] [--debug CASE] [--port c]
"""
import argparse
import collections
import glob
import os
import random
import re
import struct
import traceback

import numpy as np

import physics as ph
import physics_check as C
import probe as P
import x86emu as E

CARS, CS = ph.CARS, ph.CAR_SIZE
SEED = 0x46e384

# c-field -> stack offsets (relative to the step's body esp) per checkpoint
FIELDS = {
    0x433f7e: dict(acc=0x94, inv_r=0xa4, fwd=(0x88, 0x68, 0x54), k=0x84, lbc=0xbc,
                   wheel_rot=tuple(0x114 + 4 * i for i in range(9))),
    0x4340e2: dict(acc=0x94, lbc=0xbc),
    0x434a59: dict(acc=0x94, lbc=0xbc),
    0x435b8c: dict(pt_world=tuple(0x288 + 4 * i for i in range(18)), pt_corr=tuple(0x168 + 4 * i for i in range(18)),
                   pt_fric=tuple(0x1f8 + 4 * i for i in range(18)), n_contacts=0x54, corr_sum=(0xb0, 0xac, 0x70),
                   n_abs=(0xd4, 0xd8, 0xdc), car_hits=tuple(0xe4 + 4 * i for i in range(8)),
                   car_hit_sum=tuple(0x300 + 4 * i for i in range(24))),
    0x435fd8: dict(wheel_hit=tuple(0x1b0 + 4 * i for i in range(12)), n_surf=0x64),
    0x43663a: dict(susp_rate=tuple(0x1e0 + 4 * i for i in range(4)), wheel_base=tuple(0xe4 + 4 * i for i in range(12)),
                   wheel_force=tuple(0x168 + 4 * i for i in range(12))),
    0x436da4: dict(lbc=0xbc, lc4=0xc4),
    0x4374a6: dict(),
    0x437a60: dict(),
    0x437ca3: dict(),
}
GLOB = {0x433f7e: (0x4ab82c, 0x4ab820)}
GMEM = {0x434a59: ((0x4a7308, 4), (0x4a3a88, 0x38 * 256)),
        0x437a60: ((0x49cc50, 0x3000), (0x4a3a7c, 4), (0x4ab870, 4))}
# global buffers compared after a fuzz case (besides the car meshes)
FUZZ_MEM = [(0x4ab8a0, 8), (0x4a7308, 4), (0x4a3a88, 0x38 * 256), (0x49cc50, 0x3000), (0x4a1450, 76 * 128),
            (0x499310, 0x34 * 256), (0x4a3a78, 4), (0x4ab884, 16), (0x4c3998, 0x48 * 32), (0x4ab880, 4), (0x4ab808, 4)]


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def f32b(x):
    return struct.pack('<f', float(x))


def flat(v):
    if isinstance(v, (tuple, list)):
        r = []
        for x in v:
            r.extend(flat(x))
        return r
    return [v]


class Run:
    """Probe records + merged memory snapshots of one recorded race."""

    def __init__(self, exe, run_dir):
        _, self.text = E.load_exe(exe)
        snaps = sorted(int(m.group(1)) for p in glob.glob(os.path.join(run_dir, 'open2h_mem_*.bin'))
                       if (m := re.search(r'open2h_mem_(\d+)\.bin$', p)))
        if not snaps:
            raise SystemExit('no open2h_mem_*.bin in ' + run_dir)
        self.pages = {}
        for sn in snaps:                          # first snapshot wins, later ones fill gaps
            for k, v in self._load_snap(os.path.join(run_dir, f'open2h_mem_{sn}.bin')).pages.items():
                self.pages.setdefault(k, v)
        recs, dts = P.load(os.path.join(run_dir, 'open2h_probe.bin'))
        self.steps = {int(g['entry']['step']): g for g in C.groups(recs, dts)}
        for r in recs:
            if int(r['probe']) == P.AFTER and int(r['step']) in self.steps:
                self.steps[int(r['step'])]['after'] = r

    @staticmethod
    def _load_snap(path):
        m = E.Memory()
        d = open(path, 'rb').read()
        p = 0
        while p < len(d):
            b, n = struct.unpack_from('<II', d, p)
            p += 8
            m.map_fast(b, d[p:p + n])
            p += n
        return m

    def cow(self, pages=None):
        """Copy-on-write memory over the snapshot pages."""
        mem = E.Memory()
        mem.pages = dict(self.pages if pages is None else pages)
        written = set()

        def w(a, d):
            for b in {(a + i) & ~0xfff for i in range(len(d))}:
                if b not in written:
                    mem.pages[b] = bytearray(mem.pages[b])
                    written.add(b)
            E.Memory.write(mem, a, d)
        mem.write = w
        return mem

    def cpu_at(self, mem, rec):
        mem.write(int(rec['esp']), rec['stack'].tobytes())
        cpu = E.CPU(mem, self.text)
        cpu.stubs = dict(E.N2_ARC_STUBS)
        for k in ('eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp', 'esp'):
            cpu.r[k] = int(rec[k])
        cpu.eip = int(rec['eip'])
        cpu.st = P.fpu_stack(rec)
        return cpu


def make_env(M, car):
    return ph.Env(scale=M.f32(0x4c5afc), options=M.u32(0x4d3e3c), player=M.i32(0x4ab8c0),
                  drv_auto=M.i16(0x4c5b88 + ph.DRIVER * car), drv_double=M.i16(0x4c5c1a + ph.DRIVER * car),
                  g485724=M.u32(0x485724), seed=M.u32(SEED), mem=M)


def make_ctx(rec):
    sk = rec['stack'].tobytes()

    def L(o):
        return struct.unpack_from('<f', sk, o)[0]
    return ph.StepCtx(L(0x60), L(0x64), L(0x94), struct.unpack_from('<I', sk, 0x74)[0],
                      (L(0xd0), L(0xe0), L(0xc0)), (L(0x164), L(0x160), L(0x15c)),
                      [(L(0x2d0 + 12 * i), L(0x2d4 + 12 * i), L(0x2d8 + 12 * i)) for i in range(4)],
                      L(0x6c), L(0xc4), L(0x84))


def field_diffs(addr, c, stk):
    out = []
    for name, off in FIELDS[addr].items():
        v = getattr(c, name)
        if v is None:
            continue
        offs = off if isinstance(off, tuple) else (off,)
        for o, x in zip(offs, flat(v)):
            raw = struct.pack('<i', x) if isinstance(x, int) else f32b(x)
            if raw != stk[o:o + 4]:
                out.append((name, o, struct.unpack('<f', stk[o:o + 4])[0], x))
    return out


def check(run, only=None, n=None, stop=False):
    res, firsts = collections.Counter(), {}
    keys = [only] if only is not None else sorted(run.steps)[:n]
    for stp in keys:
        g = run.steps[stp]
        rec = g['exit']
        esp = int(rec['esp'])
        car = int(P.state_f32(rec).view('<i4')[0])
        base = CARS + CS * car
        em = run.cow()
        em.write(base, rec['state'].tobytes())
        cpu = run.cpu_at(em, rec)
        ret = struct.unpack('<I', em.read(int(g['entry']['esp']), 4))[0]
        snaps = collections.defaultdict(list)
        while cpu.eip != ret:
            if cpu.eip in FIELDS:
                snaps[cpu.eip].append((em.read(base, CS), em.read(esp, 0x400), em.read(SEED, 4),
                                       {a: em.read(a, 4) for a in GLOB.get(cpu.eip, ())},
                                       {a: em.read(a, k) for a, k in GMEM.get(cpu.eip, ())}))
            cpu.step()
        pm = run.cow()
        pm.write(base, rec['state'].tobytes())
        env = make_env(ph.Mem(pm), car)
        s = P.state_f32(rec).copy()
        hit, bad = collections.Counter(), []

        def chk(addr, kw):
            i = hit[addr]
            hit[addr] += 1
            st, stk, seed, gl, gm = snaps[addr][i]
            if struct.pack('<I', env.seed) != seed:
                bad.append('%x:seed' % addr)
            for x in np.where(np.frombuffer(st, '<u4') != s.view('<u4'))[0]:
                bad.append('%x:s[%#x]' % (addr, x))
            for name, o, ev, pv in field_diffs(addr, kw['c'], stk):
                bad.append('%x:%s@%#x' % (addr, name, o))
                if only is not None:
                    print('  ', name, 'emu', ev, 'py', pv)
            for ga, raw in gl.items():
                if pm.read(ga, 4) != raw:
                    bad.append('%x:G%x' % (addr, ga))
            for ga, raw in gm.items():
                mine = pm.read(ga, len(raw))
                if mine != raw:
                    k = next(j for j in range(len(raw)) if mine[j] != raw[j])
                    bad.append('%x:M%x+%#x' % (addr, ga, k - k % 4))
        ph.CHECK = chk
        try:
            ph.step_end(s, make_ctx(rec), env)
        except Exception as e:
            bad.append('EXC ' + type(e).__name__ + ' ' + str(e)[:60])
        finally:
            ph.CHECK = None
        for x in np.where(np.frombuffer(em.read(base, CS), '<u4') != s.view('<u4'))[0]:
            bad.append('end:s[%#x]' % x)
        if struct.pack('<I', env.seed) != em.read(SEED, 4):
            bad.append('end:seed')
        if pm.read(0x4ab8a0, 8) != em.read(0x4ab8a0, 8):
            bad.append('end:G4ab8a0')
        if not bad:
            res['ok'] += 1
        for b in set(bad):
            res[b] += 1
            firsts.setdefault(b, stp)
        if stop and bad:
            print(stp, bad[:10])
            break
    print('steps', len(keys), dict(res.most_common(30)))
    if firsts:
        print('first step per mismatch', dict(list(firsts.items())[:15]))
    return 0 if res['ok'] == len(keys) else 1


def mutate(rng, s, mem, tags):
    u, i4 = s.view('<u4'), s.view('<i4')

    def maybe(p, name):
        if rng.random() < p:
            tags.append(name)
            return True
        return False

    def put(a, fmt, *v):
        mem.write(a, struct.pack(fmt, *v))

    def get(a, fmt):
        return struct.unpack(fmt, mem.read(a, struct.calcsize(fmt)))

    def second_car(spread, closing):
        me = int(i4[0])
        j = 1 if me == 0 else 0
        o = s.copy()
        o.view('<i4')[0] = j
        for k in range(3):
            o[ph.POS + k] = f32(float(s[ph.POS + k]) + rng.uniform(-spread, spread))
            if closing:
                o[ph.VEL + k] = f32(-float(s[ph.VEL + k]) + rng.uniform(-40, 40))
        if closing:
            o[0xb] = s[0xb] = 0.0
        else:
            o[0xb] = rng.choice([0.0, 0.0, 1.0])
        mem.write(CARS + CS * j, o.tobytes())
        put(ph.CAR_COUNT, '<i', max(2, j + 1, me + 1))

    if maybe(.35, 'lower'):
        s[ph.POS + 1] = f32(float(s[ph.POS + 1]) - rng.uniform(2, 40))
    if maybe(.25, 'tilt'):
        a, b, c = (rng.uniform(-.6, .6) for _ in range(3))
        s[ph.ROT:ph.ROT + 9] = ph.mat_mul([float(v) for v in s[ph.ROT:ph.ROT + 9]], ph.rot_euler(f32(a), f32(b), f32(c)))
    if maybe(.2, 'spin'):
        for k in (0x48, 0x49, 0x4a):
            s[k] = f32(rng.uniform(-8, 8))
    if maybe(.25, 'vel'):
        for k in range(3):
            s[ph.VEL + k] = f32(rng.uniform(-60, 60))
    if maybe(.3, 'slip'):
        s[0x6a] = f32(rng.uniform(0, 3) * float(s[0x61]) * 12)
    if maybe(.3, 'skidstate'):
        g = s.view('<i2')
        for w in range(4):
            o = (ph.SKID + ph.SKID_SIZE * w) // 2
            g[o] = rng.choice([0, 1, 2])
            g[o + 1] = int(i4[0xc2 + 4 * w])
    if maybe(.25, 'flags'):
        u[ph.FLAGS] ^= rng.choice([0x400, 0x800, 0x8000, 0x10000, 0x4000, 0x1, 0x2, 0x4, 0x8, 0xf, 0x20000])
    if maybe(.1, 'ghost'):
        s[0xb] = 1.0
    if maybe(.15, 'stuck'):
        s[0xaf] = f32(rng.uniform(1.9, 2.1))
    if maybe(.2, 'wear'):
        s[0x14c] = f32(rng.uniform(0, 1))
        s[0x146] = f32(rng.uniform(0, 1))
    if maybe(.2, 'crash'):
        s[ph.POS + 1] = f32(float(s[ph.POS + 1]) - rng.uniform(2, 20))
        s[ph.VEL + 1] = f32(-rng.uniform(100, 500))
    if maybe(.2, 'section'):
        lo, hi = get(0x4b2d9c, '<ff')
        lap = get(0x4af530, '<f')[0]
        u[ph.FLAGS] |= 0x20000
        s[0x105] = f32(rng.uniform(lo, hi) if hi > lo else lo)
        s[0xc] = f32(rng.uniform(-lap, 2 * lap))
        for a in (0x4b2d50, 0x4b2d68):
            put(a, '<f', rng.uniform(-lap, 2 * lap))
    if maybe(.15, 'car2near'):
        second_car(5, True)
    if maybe(.2, 'car2'):
        second_car(25, False)
    if maybe(.15, 'object'):
        n = get(ph.OBJ_COUNT, '<i')[0]
        if n > 0:
            o = get(ph.OBJ_BASE, '<I')[0] + ph.OBJ_SIZE * rng.randrange(n)
            for k in range(3):
                s[ph.POS + k] = f32(get(o + 4 * k, '<f')[0] + rng.uniform(-10, 10))
    if maybe(.15, 'opt2'):
        put(0x4d3e3c, '<I', get(0x4d3e3c, '<I')[0] ^ 2)
    if maybe(.3, 'dmgopt'):
        o = get(0x4d3e3c, '<I')[0]
        put(0x4d3e3c, '<I', o | 0x800000 if rng.random() < .7 else o & ~0x800000)
    if maybe(.3, 'items'):
        put(0x4c5b00, '<I', 0)                        # no force-feedback device
        n = rng.randint(1, 4)
        slots = rng.sample(range(ph.ITEM_SLOTS), n)
        for k in range(ph.ITEM_SLOTS):
            it = ph.ITEMS + ph.ITEM_SIZE * k
            if k not in slots:
                put(it, '<h', -1)
                continue
            p = [float(s[ph.POS + j]) + rng.uniform(-12, 12) for j in range(3)]
            p[1] = float(s[ph.POS + 1]) + rng.uniform(-8, 4)
            put(it, '<hhh', rng.choice([0, 0, 1, 2]), rng.randint(0, 3), rng.choice([0, 1, 2]))
            put(it + 8, '<II', rng.choice([0, 0, 1]), 0x1234)
            put(it + 0x14, '<4f', p[0], p[1], p[2], rng.uniform(0, 2))
        put(ph.G_ITEM_COUNT, '<i', n)
        if rng.random() < .5:
            s[0x6f] = 0.0
        if rng.random() < .5:
            put(ph.G_FX_CAR, '<i', int(i4[0]))
    if maybe(.1, 'ff'):
        put(0x4d4ae0, '<I', 1)
        put(0x4ab8c0, '<i', int(i4[0]))
        s[0xab] = f32(rng.uniform(-2, 2))
        s[0xac] = f32(rng.uniform(-2, 2))


_CP = None


def mesh_ranges(mem):
    out = []
    for j in range(8):
        for off in (0x5e, 0x60):
            ty = struct.unpack('<h', mem.read(CARS + CS * j + off, 2))[0]
            rec = ph.MESHES + 28 * ty
            nv, npo = struct.unpack('<ii', mem.read(rec, 8))
            vp, pp = struct.unpack('<II', mem.read(rec + 0x10, 8))
            if 0 < nv < 5000 and 0 < npo < 5000:
                out += [(vp, 36 * nv), (pp, 76 * npo)]
    return out


def fuzz(run, cases, seed, debug=None, port='py'):
    rng = random.Random(seed)
    keys = sorted(run.steps)
    res, cov = collections.Counter(), collections.Counter()
    for name in ('_body_contact', 'car_hit', 'car_impulse', 'car_damage', 'mesh_normals', 'spawn_spark',
                 '_stuck_reset', 'track_delta', '_items', '_hit_count'):
        fn = getattr(ph, name)

        def w(*a, _fn=fn, _n=name, **k):
            cov[_n] += 1
            return _fn(*a, **k)
        setattr(ph, name, w)
    for case in range(cases):
        stp = rng.choice(keys)
        g = run.steps[stp]
        rec = g['exit']
        esp = int(rec['esp'])
        tags = []
        s = P.state_f32(rec).copy()
        base = run.cow()
        mutate(rng, s, base, tags)
        if debug is not None and case != debug:
            continue
        me = int(s.view('<i4')[0])
        em = run.cow(base.pages)
        em.write(CARS + CS * me, s.tobytes())
        cpu = run.cpu_at(em, rec)
        ret = struct.unpack('<I', em.read(int(g['entry']['esp']), 4))[0]
        snaps = collections.defaultdict(list)
        emu_err = None
        try:
            while cpu.eip != ret:
                if debug is not None and cpu.eip in FIELDS:
                    snaps[cpu.eip].append((em.read(CARS + CS * me, CS), em.read(esp, 0x400)))
                cpu.step()
                if cpu.steps > 40_000_000:
                    raise RuntimeError('emulator runaway')
        except Exception as e:
            emu_err = 'EMU %s %s @%x' % (type(e).__name__, str(e)[:50], cpu.eip)
        pm = run.cow(base.pages)
        pm.write(CARS + CS * me, s.tobytes())
        env = make_env(ph.Mem(pm), me)
        bad = []
        if debug is not None:
            hit = collections.Counter()

            def chk(addr, kw):
                i = hit[addr]
                hit[addr] += 1
                st, stk = snaps[addr][i]
                d = ['s[%#x] emu %r py %r' % (x, np.frombuffer(st, '<f4')[x], s[x])
                     for x in np.where(np.frombuffer(st, '<u4') != s.view('<u4'))[0]]
                d += ['%s@%#x emu %r py %r' % t for t in field_diffs(addr, kw['c'], stk)]
                print('checkpoint %x:' % addr, 'OK' if not d else d[:8])
            ph.CHECK = chk
        try:
            if port == 'c':                 # the C port (engine/) on the same memory
                import ctypes
                import cport
                global _CP
                if _CP is None:
                    _CP = cport.CPort()
                _CP.run(ph.Mem(pm), 'n2_step_end', CARS + CS * me, ctypes.byref(cport.Ctx.of(make_ctx(rec))))
                s[:] = np.frombuffer(pm.read(CARS + CS * me, CS), '<f4')
                env.seed = struct.unpack('<I', pm.read(SEED, 4))[0]
            else:
                ph.step_end(s, make_ctx(rec), env)
        except Exception as e:
            bad.append('PYEXC %s %s %s' % (type(e).__name__, str(e)[:60], traceback.extract_tb(e.__traceback__)[-1].name))
        finally:
            ph.CHECK = None
        if emu_err:
            bad.append(emu_err)
        if not bad:
            for x in np.where(np.frombuffer(em.read(CARS + CS * me, CS), '<u4') != s.view('<u4'))[0][:3]:
                bad.append('s[%#x]' % x)
            for j in range(8):
                if j != me and em.read(CARS + CS * j, CS) != pm.read(CARS + CS * j, CS):
                    bad.append('car%d' % j)
            if struct.pack('<I', env.seed) != em.read(SEED, 4):
                bad.append('seed')
            for ga, nb in dict.fromkeys(FUZZ_MEM + mesh_ranges(em)):
                if pm.read(ga, nb) != em.read(ga, nb):
                    bad.append('G%x' % ga)
        res['cases'] += 1
        if not bad:
            res['ok'] += 1
        for b in bad:
            res[b] += 1
            print('case', case, b, 'step', stp, tags, flush=True)
        if debug is not None:
            break
    print(dict(res.most_common(40)))
    print('coverage', dict(cov))
    return 0 if res['ok'] == res['cases'] else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('exe')
    ap.add_argument('run_dir')
    sub = ap.add_subparsers(dest='cmd', required=True)
    a = sub.add_parser('check')
    a.add_argument('--only', type=int)
    a.add_argument('--n', type=int)
    a.add_argument('--stop', action='store_true')
    a = sub.add_parser('fuzz')
    a.add_argument('--cases', type=int, default=200)
    a.add_argument('--seed', type=int, default=1)
    a.add_argument('--debug', type=int, help='run only this case, with per-checkpoint differences')
    a.add_argument('--port', choices=['py', 'c'], default='py', help='c: the C port (engine/build/n2test.dll)')
    args = ap.parse_args()
    run = Run(args.exe, args.run_dir)
    if args.cmd == 'check':
        return check(run, args.only, args.n, args.stop)
    return fuzz(run, args.cases, args.seed, args.debug, args.port)


if __name__ == '__main__':
    raise SystemExit(main())
