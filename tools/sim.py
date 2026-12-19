# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Standalone car physics: physics.step on engine memory built from the game files.

No game, no emulator, no memory snapshot: world.py builds the track tables, this module
adds the race set-up globals the step reads and runs the step frame by frame.

The car's start record is built by cars.py (car set-up and start grid, 0x424c50) or
taken from a recording. The race logic and driver AI between two steps are race.py.
What still comes from outside: the race set-up globals (Setup, from a recording) and
the frame times.

`check` takes the start record, the inputs and the frame times from a recorded race
(open2h probe file) and compares every step's result with the original engine, bit
for bit:

    sim.py check <n2_arc.exe> <game dir> <run dir> [--from N] [--steps N]

`drive` runs the same race in a closed loop: race.py computes those inputs itself, and
every frame's whole car record is compared with the recording:

    sim.py drive <n2_arc.exe> <game dir> <run dir> [--steps N]

`start` builds the race from the game files alone and runs it with fixed inputs:

    sim.py start <n2_arc.exe> <game dir> <out.csv> [--car MARK5] [--throttle 0.0]
"""
import argparse
import os
import sys
import time

import numpy as np

import cars as CR
import physics as ph
import probe as P
import race as R
import world

# car record fields (f32 index) written between two steps by the race logic / AI
# (found by diffing step N's result with step N+1's start over a recorded race)
INPUTS = [0x4, 0x8, 0xa, 0xc, 0x5d, 0x8a, 0x8b, 0xff, 0x100, 0x105, 0x106, 0x107, 0x108,
          0x109, 0x10b, 0x10f, 0x110, 0x126, 0x127, 0x12a, 0x12b, 0x12c, 0x1cd, 0x1ce]

SEED = 0x46e384
G_PLAYER, G_SCALE, G_GRAV, G_ROLL = 0x4ab8c0, 0x4c5afc, 0x4ab8a8, 0x4ab848
G_OPTIONS, G_PARTICLES, G_PRECIP, G_OBJ_VBUF = 0x4d3e3c, 0x4e2cf8, 0x485724, 0x485710


class Setup:
    """Race set-up globals the step reads. Defaults: the engine's record-lap mode
    (0x4234e2 sets gravity 1.8 and roll 1.0; otherwise they are the config values at
    0x4d3e58 / 0x4d3e5a times 0.01)."""

    def __init__(self, options=0, particles=1, player=-1, gravity=1.8, roll=1.0, precip=0,
                 drivers=None, seed=0, cam_mode=0, game_mode=0, race=None, opts=None, ndrivers=None):
        self.race = race or {}
        # the menu's race options (R.OPTS_SIZE bytes at R.G_OPTS): when given, race.race_setup
        # decides track, level, gravity, roll and the race globals (ndrivers = its eax)
        self.opts, self.ndrivers = opts, ndrivers              # address -> u32, race.RACE_SETUP values
        self.options, self.particles, self.player = options, particles, player
        self.gravity, self.roll, self.precip, self.seed = gravity, roll, precip, seed
        self.cam_mode, self.game_mode = cam_mode, game_mode
        self.drivers = drivers or {}        # driver -> 372-byte record (at cars.DRIVERS)

    @classmethod
    def from_memory(cls, m, ncars):
        """Values of a recorded race (ph.Mem over a snapshot)."""
        return cls(options=m.u32(G_OPTIONS), particles=m.u32(G_PARTICLES), player=m.i32(G_PLAYER),
                   gravity=m.f32(G_GRAV), roll=m.f32(G_ROLL), precip=m.u32(G_PRECIP),
                   drivers={c: bytes(m.read(CR.DRIVERS + CR.DRIVER_SIZE * c, CR.DRIVER_SIZE))
                            for c in range(ncars)},
                   seed=m.u32(SEED), cam_mode=m.i32(CR.G_CAM_MODE), game_mode=m.i32(CR.G_GAME_MODE),
                   race={g: m.u32(g) for g in R.RACE_SETUP},
                   opts=bytes(m.read(R.G_OPTS, R.OPTS_SIZE)), ndrivers=ncars)


C_PORT = None          # cport.CPort when the physics step runs in the C port (--c)


class Race:
    def __init__(self, exe, root, track, level, cars, setup):
        """cars: list of (car name, start record bytes or None). None builds the record
        from the files (cars.add_car, driver c of the set-up; the name, if given,
        replaces the driver's car)."""
        w = None
        if setup.opts is not None:                        # menu → 0x423080 → level load
            w = world.World(exe)
            w.m.write(R.G_OPTS, setup.opts)
            w.m.put_u32(R.G_NDRIVERS, setup.ndrivers or len(cars))
            got = R.race_setup(w.m, setup.ndrivers or len(cars))
            if got is None:
                raise SystemExit('race set-up gives up (mode 5 without a car on grid position 1)')
            track, level = got
        self.track, self.level_name = track, level
        self.w, self.level = world.build_track(exe, root, track, level, w)
        w, m = self.w, self.w.m
        R.world_reset(m)                                  # the unload 0x431460 before the load
        m.put_u32(G_SCALE, 0x40c90fdb)                    # f32 2 pi, set by 0x42dda5
        if setup.opts is None:
            m.put_f32(G_GRAV, setup.gravity)
            m.put_f32(G_ROLL, setup.roll)
            m.put_u32(G_OPTIONS, setup.options)
        m.put_u32(G_PLAYER, setup.player & 0xffffffff)
        m.put_u32(G_PARTICLES, setup.particles)
        m.put_u32(G_PRECIP, setup.precip)
        m.put_u32(SEED, setup.seed)
        m.put_u32(CR.G_CAM_MODE, setup.cam_mode & 0xffffffff)
        m.put_u32(CR.G_GAME_MODE, setup.game_mode & 0xffffffff)
        m.put_u32(G_OBJ_VBUF, w.alloc(0x46500))           # loader 0x42ed92
        for c, rec in setup.drivers.items():
            w.mem.write(CR.DRIVERS + CR.DRIVER_SIZE * c, rec)
        for g, v in setup.race.items():
            m.put_u32(g, v)
        root_cars = os.path.join(root, 'Autos')
        if any(rec is None for _, rec in cars):
            world.load_car_types(w, root)
        m.put_u32(ph.CAR_COUNT, 0)
        for c, (name, rec) in enumerate(cars):
            if rec is None:
                if name:
                    w.mem.write(CR.DRIVERS + CR.DRIVER_SIZE * c, name.encode('latin1')[:11].ljust(12, bytes(1)))
                CR.add_car(w, root, c)
                continue
            m.put_u32(ph.CAR_COUNT, c + 1)
            s = np.frombuffer(rec, '<f4')
            typ = int(s.view('<i2')[0x32])                # body mesh type of this car
            body = _car_body_syn(root_cars, name)
            world.load_object_types(w, body, ['r_' + name], first=typ)
            w.mem.write(ph.CARS + ph.CAR_SIZE * c, rec)
        self.setup = setup

    def env(self, car):
        m = self.w.m
        return ph.Env(scale=m.f32(G_SCALE), options=m.u32(G_OPTIONS), player=m.i32(G_PLAYER),
                      drv_auto=m.i16(0x4c5b88 + ph.DRIVER * car), drv_double=m.i16(0x4c5c1a + ph.DRIVER * car),
                      g485724=m.u32(G_PRECIP), seed=m.u32(SEED), mem=m)

    def step(self, car, dt, inputs=None):
        """One physics step of car; inputs: {field index: raw u32} written first."""
        m = self.w.m
        base = ph.CARS + ph.CAR_SIZE * car
        s = np.frombuffer(bytes(self.w.mem.read(base, ph.CAR_SIZE)), '<f4').copy()
        if inputs:
            u = s.view('<u4')
            for k, v in inputs.items():
                u[k] = v
        m.put_f32(ph.G_DT, float(np.float32(dt)))         # the frame time
        if C_PORT is not None:                            # --c: the C port (engine/) on the same memory
            self.w.mem.write(base, s.tobytes())
            C_PORT.run(m, 'n2_physics_step', base, float(np.float32(dt)))
            return np.frombuffer(bytes(self.w.mem.read(base, ph.CAR_SIZE)), '<f4').copy()
        env = self.env(car)
        ph.step(s, dt, env)
        m.put_u32(SEED, env.seed)
        self.w.mem.write(base, s.tobytes())
        return s


    def frame(self, dt):
        """One frame of the race loop: drivers, every car's physics step, race logic."""
        m = self.w.m
        R.before_physics(m, float(np.float32(dt)))
        for c in range(m.i32(ph.CAR_COUNT)):
            if m.u32(ph.CARS + ph.CAR_SIZE * c + R.FL) & 0x80000:
                raise NotImplementedError('physics 0x438700 (flag 0x80000, network remote car) is not ported')
            self.step(c, dt)
        R.after_physics(m)


class Ambient:
    """The track's ambient sounds 0x442130 run once a frame after the drawing and draw
    from the race's random generator while the camera (presentation, not replayed) is
    in some zones. The hook (Clock=1) logs the seed around each call in the clock log
    (marker return addresses 0x80442130 camera road point, 0x80442131 seed before,
    0x80442132 seed after, with the step count). apply(m, s) takes the calls logged at
    step count <= s in order: the seed must equal the logged one before the call, then
    it is set to the one after. Logs without the records: nothing to do."""

    def __init__(self, run_dir, keep_step0=False):
        self.recs, self.i, self.calls, self.draws = [], 0, 0, 0
        cpath = os.path.join(run_dir, 'open2h_clock.bin')
        if not os.path.exists(cpath):
            return
        cl = np.fromfile(cpath, '<u4').reshape(-1, 3)
        rows = [(int(st), int(ra), int(v)) for st, ra, v in cl if 0x80442130 <= ra <= 0x80442132]
        for j in range(0, len(rows) - 2, 3):
            (st, a, road), (_, b, before), (_, c, after) = rows[j:j + 3]
            assert (a, b, c) == (0x80442130, 0x80442131, 0x80442132), rows[j:j + 3]
            self.recs.append((st, road, before, after))
        while not keep_step0 and self.i < len(self.recs) and self.recs[self.i][0] == 0:   # before the step-0 snapshot
            self.i += 1

    compute = False    # True (--sound): the call runs (tools/sound.py); the log only checks it

    def apply(self, m, s):
        """-> None, or a description of the first seed that differs from the log (also
        the rain / snow log's first difference, when one is attached as `precip`)."""
        if getattr(self, 'precip', None) is not None and self.precip.err:
            return self.precip.err
        while self.i < len(self.recs) and self.recs[self.i][0] <= s:
            st, road, before, after = self.recs[self.i]
            if m.u32(R.SEED) != before:
                return (f'ambient sound call {self.i} (step count {st}, camera road point {road}): '
                        f'seed {m.u32(R.SEED):08x}, the game had {before:08x}')
            if self.compute:
                mine = ambient_road(m)
                if mine != road:
                    return f'ambient sound call {self.i} (step count {st}): road point {mine}, the game had {road}'
                import sound
                sound.ambient_frame(m, road)
                if m.u32(R.SEED) != after:
                    return (f'ambient sound call {self.i} (step count {st}, road point {road}): seed after '
                            f'{m.u32(R.SEED):08x}, the game had {after:08x}')
            else:
                m.put_u32(R.SEED, after)
            self.calls += 1
            self.draws += before != after
            self.i += 1
        return None


def ambient_road(m):
    """The ambient sounds' argument: the camera car's road point (+0xec), which the race
    loop keeps in a local after the camera block (0x42198c)."""
    return m.u32(R._car(m.i32(R.G_VIEW)) + 0xec)


class PrecipLog:
    """The rain / snow particles 0x412a70 (frame tail, with 0x485724 set) respawn the
    particles that leave a box around the camera with random positions from the race's
    generator, so their draw count follows the camera, which is not replayed. The hook
    (Clock=1) logs the seed around each call (0x80412a70 before, 0x80412a71 after).
    install(R) wraps race.precip_frame: the routine still runs (its particle array is
    presentation), then the seed is set to the logged one after the call, provided the
    seed before it equals the log's; the first call that does not is kept in `err`
    (`reset` before each build; `first` is the seed before the build's first call, which
    the search for the seed before the race uses). Logs without the records: nothing
    changes."""

    def __init__(self, run_dir):
        self.recs, self.i, self.err, self.calls, self.first = [], 0, None, 0, None
        cpath = os.path.join(run_dir, 'open2h_clock.bin')
        if not os.path.exists(cpath):
            return
        cl = np.fromfile(cpath, '<u4').reshape(-1, 3)
        rows = [(int(st), int(ra), int(v)) for st, ra, v in cl if ra in (0x80412a70, 0x80412a71)]
        for j in range(0, len(rows) - 1, 2):
            (st, a, before), (_, b, after) = rows[j:j + 2]
            assert (a, b) == (0x80412a70, 0x80412a71), rows[j:j + 2]
            self.recs.append((st, before, after))

    def reset(self):
        self.i, self.err, self.calls, self.first = 0, None, 0, None

    check = False     # True: the camera is computed (--camera): compare the seed after each call, do not set it

    def install(self, R):
        if not self.recs:
            return
        inner = R.precip_frame

        def precip_frame(m, fx=None):
            before = m.u32(R.SEED)
            if self.first is None:
                self.first = before
            inner(m, fx)
            if self.i >= len(self.recs):
                self.err = self.err or f'rain / snow call {self.i}: past the end of the clock log'
                return
            st, b, a = self.recs[self.i]
            if before == b and self.check:
                if m.u32(R.SEED) == a:
                    self.calls += 1
                else:
                    self.err = self.err or (f'rain / snow call {self.i} (step count {st}): seed after '
                                            f'{m.u32(R.SEED):08x}, the game had {a:08x}')
            elif before == b:
                m.put_u32(R.SEED, a)
                self.calls += 1
            else:
                self.err = self.err or (f'rain / snow call {self.i} (step count {st}): seed {before:08x}, '
                                        f'the game had {b:08x}')
            self.i += 1
        R.precip_frame = precip_frame


class MouseLog:
    """The mouse reads of the camera block (DirectInput state, hook wrapper at 0x4492d2):
    logged with Clock=1 as 0x804492c0 HRESULT, 0x804492c1..c4 dx, dy, dz, buttons.
    fx(name) answers camera.py's presentation calls: 'mouse_state' -> the next logged
    read (None for DIERR_INPUTLOST), (0, 0, 0, 0) when the log has none (runs before the
    wrapper; hidden test races read no movement)."""

    def __init__(self, run_dir):
        self.recs, self.i = [], 0
        cpath = os.path.join(run_dir, 'open2h_clock.bin')
        if not os.path.exists(cpath):
            return
        cl = np.fromfile(cpath, '<u4').reshape(-1, 3)
        rows = [(int(ra), int(v)) for _, ra, v in cl if 0x804492c0 <= ra <= 0x804492c4]
        for j in range(0, len(rows) - 4, 5):
            assert [r[0] for r in rows[j:j + 5]] == list(range(0x804492c0, 0x804492c5)), rows[j:j + 5]
            self.recs.append(tuple(r[1] for r in rows[j:j + 5]))

    def reset(self):
        self.i = 0

    def fx(self, name, *args):
        if name == 'mouse_acquire':
            return 0
        if name != 'mouse_state':
            return None
        if not self.recs:
            return (0, 0, 0, 0)
        if self.i >= len(self.recs):
            raise SystemExit('the mouse log ends before the race does')
        hr, dx, dy, dz, btn = self.recs[self.i]
        self.i += 1
        if hr == 0x8007001e:
            return None
        s32 = lambda v: v - (1 << 32) if v & 0x80000000 else v
        return (s32(dx), s32(dy), s32(dz), btn)


class InputLog:
    """The scripted player of a test race (hook [test] Player=1): each input poll 0x448e30
    is logged with Clock=1 (0x80448e30 key bits | changed bits << 16, 0x80448e31 steering
    axis, 0x80448e32 pedal axis, f32 bits). apply(m) writes the next poll's outputs
    (0x4d8164, 0x4d8166, 0x4d8158, 0x4d815c); the session start polls twice (0x41ed15,
    0x41ed2c), then the controls 0x428340 once a frame."""

    def __init__(self, run_dir):
        self.recs, self.i = [], 0
        cpath = os.path.join(run_dir, 'open2h_clock.bin')
        if not os.path.exists(cpath):
            return
        cl = np.fromfile(cpath, '<u4').reshape(-1, 3)
        rows = [(int(ra), int(v)) for _, ra, v in cl if 0x80448e30 <= ra <= 0x80448e32]
        for j in range(0, len(rows) - 2, 3):
            (a, keys), (b, steer), (c, pedal) = rows[j:j + 3]
            assert (a, b, c) == (0x80448e30, 0x80448e31, 0x80448e32), rows[j:j + 3]
            self.recs.append((keys, steer, pedal))

    def reset(self):
        self.i = 0

    def apply(self, m):
        if self.i >= len(self.recs):
            raise SystemExit(f'input log: poll {self.i} is past its end')
        keys, steer, pedal = self.recs[self.i]
        self.i += 1
        m.write(0x4d8164, keys.to_bytes(4, 'little'))      # u16 bits, u16 changed bits
        m.put_u32(0x4d8158, steer)
        m.put_u32(0x4d815c, pedal)


def _car_body_syn(root_cars, name):
    import synlib
    for d in os.listdir(root_cars):
        if d.lower() == name.lower():
            for sub in ('Objects', 'objects'):
                p = os.path.join(root_cars, d, sub, 'hidt', 'hidt.SYN')
                if os.path.exists(p):
                    return synlib.SynFile(p)
    raise FileNotFoundError(f'no body mesh for car {name}')


def check(exe, root, run_dir, start=None, steps=None, track='Austria', level='austria1', car_name='MARK5'):
    """Replay a recorded race standalone and compare every step with the recording."""
    import physics_check as C
    import step_check as S
    recs, dts = P.load(os.path.join(run_dir, 'open2h_probe.bin'))
    groups = {int(g['entry']['step']): g for g in C.groups(recs, dts)}
    for r in recs:
        if int(r['probe']) == P.AFTER and int(r['step']) in groups:
            groups[int(r['step'])]['after'] = r
    keys = sorted(k for k in groups if 'after' in groups[k])
    start = keys[0] if start is None else start
    keys = [k for k in keys if k >= start][:steps]
    snap = S.Run(exe, run_dir)                       # only for the set-up values below
    sm = ph.Mem(snap.cow())
    first = groups[keys[0]]['entry']
    car = int(first['car'])
    setup = Setup.from_memory(sm, sm.i32(ph.CAR_COUNT))
    race = Race(exe, root, track, level, [(car_name, first['state'].tobytes())], setup)
    ok, t0, prev = 0, time.time(), None
    for k in keys:
        g = groups[k]
        if prev is not None and k != prev + 1:
            print(f'gap before step {k}: restarting from its recorded start')
            race.w.mem.write(ph.CARS + ph.CAR_SIZE * car, g['entry']['state'].tobytes())
        ent = P.state_f32(g['entry']).view('<u4')
        s = race.step(car, g['dt'], {i: int(ent[i]) for i in INPUTS})
        ref = P.state_f32(g['after'])
        d = np.where(s.view('<u4') != ref.view('<u4'))[0]
        if len(d):
            print(f'step {k}: {len(d)} fields differ, first', [hex(int(x)) for x in d[:8]])
            for x in d[:4]:
                print(f'   {int(x):#x}: sim {s[x]!r} engine {ref[x]!r}')
            break
        ok += 1
        prev = k
    print(f'{ok}/{len(keys)} steps identical, standalone chain, {time.time() - t0:.0f}s')
    return ok == len(keys)


def drive(exe, root, run_dir, steps=None, track='Austria', level='austria1', car_name='MARK5'):
    """Closed loop without the recording's inputs: from the first recorded step on, the
    race logic and driver AI (race.py) compute the inputs between the physics steps.
    Every frame the whole car record is compared with the recording (the sound channel
    handles 0x1cd..0x1d5, which depend on the audio device, are copied forward)."""
    import physics_check as C
    import step_check as S
    recs, dts = P.load(os.path.join(run_dir, 'open2h_probe.bin'))
    groups = {int(g['entry']['step']): g for g in C.groups(recs, dts)}
    keys = sorted(groups)[:steps]
    first = groups[keys[0]]['entry']
    car = int(first['car'])
    sm = ph.Mem(S.Run(exe, run_dir).cow())
    race = Race(exe, root, track, level, [(car_name, first['state'].tobytes())],
                Setup.from_memory(sm, sm.i32(ph.CAR_COUNT)))
    m = race.w.m
    base = ph.CARS + ph.CAR_SIZE * car
    sound = slice(0x1cd, 0x1d6)
    m.put_f32(R.G_DT2, float(np.float32(groups[keys[0]]['dt'])))   # frame time of the first frame
    ok, t0 = 0, time.time()
    for k in keys:
        race.step(car, groups[k]['dt'])
        R.after_physics(m)
        if k + 1 not in groups:
            break
        R.before_physics(m, float(np.float32(groups[k + 1]['dt'])))
        ref = P.state_f32(groups[k + 1]['entry']).view('<u4').copy()
        got = np.frombuffer(bytes(race.w.mem.read(base, ph.CAR_SIZE)), '<u4').copy()
        got[sound] = ref[sound]
        race.w.mem.write(base, got.tobytes())
        d = np.where(got != ref)[0]
        if len(d):
            print(f'frame {k + 1}: {len(d)} fields differ, first', [hex(int(x)) for x in d[:8]])
            for x in d[:4]:
                print(f'   {int(x):#x}: sim {got.view("<f4")[x]!r} engine {ref.view("<f4")[x]!r}')
            break
        ok += 1
    print(f'{ok}/{len(keys) - 1} frames identical, physics + race logic + AI standalone, {time.time() - t0:.0f}s')
    return ok == len(keys) - 1


def _lcg_steps(a, b, limit=100000):
    """Number of 0x4481a0 draws that take seed a to seed b."""
    for n in range(limit):
        if a == b:
            return n
        a = (a * 0xcba9) & 0xffffffff
    raise ValueError('seed not reached')


CAMERA = False
SOUND = False


def from_start(exe, root, run_dir, steps=None, track='Austria', level='austria1', rewind=None, menu=False,
               to_end=False):
    """A recorded race from before its start, everything built from the files: car set-up
    (cars.py), the session start (race.session_start), the first frame (dt = 0, no physics
    step), then physics + race logic + AI with the recorded frame times. Each step's car
    record is compared with the recording before the step (sound channel handles masked).
    From the recording: the set-up values the menu decides (Setup), the frame times and
    the random seed before the race, which is recovered by rewinding the step-0 seed
    (`rewind` draws; searched when None)."""
    import step_check as S
    import physics_check as C
    recs, dts = P.load(os.path.join(run_dir, 'open2h_probe.bin'))
    # the hook counts steps after car 0's call: cars 1.. of frame k carry step k + 1
    groups = {(int(g['entry']['step']) - (int(g['entry']['car']) != 0), int(g['entry']['car'])): g
              for g in C.groups(recs, dts)}
    if (0, 0) not in groups:
        raise SystemExit('the recording does not start at step 0')
    ncars_rec = 1 + max(c for _, c in groups)
    # complete frames only (the hook's last labelled step lacks cars 1..)
    keys = sorted(k for k, c in groups if c == 0 and all((k, d) in groups for d in range(ncars_rec)))[:steps]
    sm = ph.Mem(S.Run(exe, run_dir).cow())
    ncars = sm.i32(ph.CAR_COUNT)
    sound = np.zeros(ph.CAR_SIZE // 4, bool)
    sound[0x71c // 4:0x730 // 4] = sound[0x734 // 4:0x758 // 4] = True
    inv = pow(0xcba9, -1, 1 << 32)

    plog = PrecipLog(run_dir)
    plog.install(R)
    ilog = InputLog(run_dir)
    R.input_source = ilog.apply if ilog.recs else None
    mlog = MouseLog(run_dir)
    if CAMERA:
        import camera
        plog.check = True
        loc = {}
        R.camera_hook = lambda m, fx=None: camera.camera_frame(m, loc, mlog.fx)
        print(f'camera computed (tools/camera.py), {len(mlog.recs)} logged mouse reads')

    def build(k):
        plog.reset()
        ilog.reset()
        mlog.reset()
        setup = Setup.from_memory(sm, ncars)
        if menu:                                   # race globals from the options block alone
            setup.race = {}
        s0 = sm.u32(SEED)
        for _ in range(k):
            s0 = (s0 * inv) & 0xffffffff
        setup.seed = s0
        race = Race(exe, root, track, level, [(None, None)] * ncars, setup)
        m = race.w.m
        if SOUND:
            # the level load's last step (0x42ec60): the ambient sound tables
            # (tools/sound_load.py); the sound-on flag is the machine's (registry +
            # DirectSound start), the sample count before it 31 general + 2 per car
            import sound_load
            m.put_u32(0x46f5dc, sm.u32(0x46f5dc))
            m.put_u32(0x4e2df8, 31 + 2 * ncars)
            if not sound_load.load_ambient(m, root, level, track=track):
                raise SystemExit(f'ambient sound tables of {track}/{level}: the level load would fail')
        marks = [('car set-up', s0, m.u32(SEED))]
        m.put_u32(R.G_REC_FLAG, sm.u32(R.G_REC_FLAG))
        m.put_u32(R.G_MUSIC_ON, sm.u32(R.G_MUSIC_ON))
        m.put_u32(R.G_MUSIC_RANDOM, sm.u32(R.G_MUSIC_RANDOM))
        # the CD's track lengths (device input) and the clock when the session picked
        # its track (end time minus that track's length), for the music poll
        m.write(R.G_CD_TOC, bytes(sm.read(R.G_CD_TOC, 20)))
        t0 = (sm.u32(R.G_MUSIC_END) - R.music_length_ms(sm, sm.i32(R.G_MUSIC_TRACK))) & 0xffffffff
        if pick0 is not None:                      # logged: the step-0 end time may already
            t0 = pick0                             # come from a re-pick in the first frame
        race.clock = [t0, 0.0]
        race.reads = iter(clock_log)
        a = m.u32(SEED)
        R.session_start(m, {'now': t0, 'keep_player': bool(ilog.recs)})
        if ilog.recs:                              # its two input polls
            ilog.apply(m)
            ilog.apply(m)
        marks.append(('session start', a, m.u32(SEED)))
        a = m.u32(SEED)
        R.before_physics(m, 0.0)                   # frame 1: dt = 0, no physics step and
        R.after_physics(m)                         # no frame before it to end (no music poll)
        if SOUND:                                  # its end: the ambient sounds (0x422cff)
            import sound
            sound.ambient_frame(m, ambient_road(m))
        marks.append(('first frame', a, m.u32(SEED)))
        a = m.u32(SEED)
        R.music_poll(m, clock(race))               # frame 1's end: the poll (before step 0)
        marks.append(('music poll', a, m.u32(SEED)))
        race.polled = True
        race.draws = [(name, _lcg_steps(x, y)) for name, x, y in marks]
        race.marks = marks
        return race, m

    # the wall clock: GetTickCount as the game read it in the music poll and the pick
    # (open2h_clock.bin, hook option Clock=1), taken in order; without that log the
    # time of the frames before each poll stands in (frame times are smoothed)
    clock_log, pick0 = [], None
    cpath = os.path.join(run_dir, 'open2h_clock.bin')
    if os.path.exists(cpath):
        cl = np.fromfile(cpath, '<u4').reshape(-1, 3)
        clock_log = [('poll' if ra == 0x454cb8 else 'pick', int(v)) for _, ra, v in cl if ra in (0x454cb8, 0x454c32)]
        if clock_log and clock_log[0][0] == 'pick':
            pick0 = clock_log[0][1]                # the session start's pick (t0 in build)
            clock_log = clock_log[1:]
        print(f'wall clock from the recording: {len(clock_log)} music clock reads')

    def clock(race):
        est = race.clock[0] + int(race.clock[1] * 1000.0)
        if not clock_log:
            return est

        def read(kind):
            got = next(race.reads, None)
            if got is None:
                raise SystemExit('the clock log ends before the race does')
            if got[0] != kind:
                raise SystemExit(f'clock log out of step: the game read for {got[0]}, the build for {kind}')
            return got[1]
        return read

    def frame_start(race, m, dt):
        # before_physics polls the music at its start (the previous frame's end); the
        # first frame's poll ran in build()
        now = None if race.polled else clock(race)
        race.polled = False
        race.clock[1] += float(np.float32(dt))
        R.before_physics(m, float(np.float32(dt)), now)

    def compare(race, m, k, c=0):
        ref = P.state_f32(groups[(k, c)]['entry']).view('<u4')
        got = np.frombuffer(bytes(race.w.mem.read(ph.CARS + ph.CAR_SIZE * c, ph.CAR_SIZE)), '<u4')
        return np.where((got != ref) & ~sound)[0], got, ref

    if rewind is None:
        # the seed before the race: the step-0 seed taken back by the number of draws
        # the build itself makes (a fixed point: the music pick's draw count depends on
        # the values drawn)
        rewind = 0
        for _ in range(8):
            race, m = build(rewind)
            n = sum(d for _, d in race.draws)
            if plog.recs and plog.first is not None:
                # rain / snow: the first frame's call respawns particles by the camera,
                # so its draw count is the logged one: the draws up to that call, then
                # the logged seed before it on to the step-0 seed
                n = _lcg_steps(race.marks[0][1], plog.first) + _lcg_steps(plog.recs[0][1], sm.u32(SEED))
            if n == rewind:
                break
            rewind = n
        else:
            raise SystemExit('draw count does not settle')
        # the count can settle on a wrong value: run16 settles on 42 (no draw in the
        # poll) and on 43 (the game's poll re-picked the track: one draw), both ending on
        # the step-0 seed. The ambient sound log (hook Clock=1) has the game's seed at the
        # first frame's end (before the poll): the build must pass it and end on the
        # step-0 seed; without that log the first settled count stands
        pre = [r for r in Ambient(run_dir, keep_step0=True).recs if r[0] == 0]

        def fits(race, m):
            ff = dict((name, y) for name, _, y in race.marks)['first frame']
            return m.u32(SEED) == sm.u32(SEED) and (not pre or ff == pre[0][2]) and plog.err is None
        if not fits(race, m):
            for k in sorted(range(max(0, rewind - 16), rewind + 17), key=lambda k: abs(k - rewind)):
                race, m = build(k)
                if fits(race, m):
                    rewind = k
                    break
            else:
                raise SystemExit('no draw count fits the step-0 seed and the logged first frame')
        print('seed before the race: step-0 seed rewound by', rewind, 'draws:',
              ', '.join(f'{name} {d}' for name, d in race.draws))
    race, m = build(rewind)
    ok, t0, bad = 0, time.time(), False
    amb = Ambient(run_dir)
    amb.compute = SOUND
    amb.precip = plog
    for k in keys:
        frame_start(race, m, groups[(k, 0)]['dt'])
        stepping = m.f32(R.G_DT) > 0.0
        for c in range(ncars):
            if stepping and (k, c) not in groups:
                print(f'step {k}: car {c} has no recorded step (other physics path?)')
                bad = True
                break
            if (k, c) not in groups:
                continue
            d, got, ref = compare(race, m, k, c)
            if len(d):
                print(f'step {k} car {c}: {len(d)} fields differ before the step, first', [hex(4 * int(x)) for x in d[:8]])
                for x in d[:4]:
                    print(f'   +{4 * int(x):#x}: sim {got[x]:#010x} engine {ref[x]:#010x}')
                bad = True
                break
            if stepping:
                race.step(c, groups[(k, c)]['dt'])
        if bad:
            break
        R.after_physics(m)
        err = amb.apply(m, k + 1)
        if err:
            print(f'after step {k}: {err}')
            break
        ok += 1
    print(f'{ok}/{len(keys)} steps identical from the race start ({ncars} cars), all from the files, {time.time() - t0:.0f}s')
    if amb.recs:
        print(f'ambient sounds: {amb.calls} calls', 'computed, equal to the clock log' if amb.compute else 'applied from the clock log', f'{amb.draws} with random draws')
    if getattr(amb, 'precip', None) is not None and amb.precip.calls:
        print(f'rain / snow: {amb.precip.calls} of {len(amb.precip.recs)} logged calls',
              'equal to the computed ones' if amb.precip.check else 'applied')
    if not to_end or bad or ok < len(keys) or steps:
        return ok == len(keys)
    return ok == len(keys) and _to_end(race, m, run_dir, pick0, keys[-1] + 1, ncars, frame_start, amb)


def frame_times(run_dir, pick0):
    """Every frame's dt from the clock log, as the race loop computes it (0x422109..
    0x42234d, offline): ms = GetTickCount - the previous frame's (0 -> 1, at most 100);
    dt = ms / 1000 while dt is 0 (the first frame after the session start, whose
    pick time is the first 'previous'), else dt = (dt + ms / 1000) / 2, stored f32.
    Element k is the dt of physics step k."""
    cl = np.fromfile(os.path.join(run_dir, 'open2h_clock.bin'), '<u4').reshape(-1, 3)
    T = [int(v) for _, ra, v in cl if ra == 0x42210b]
    out, dt, last = [], np.float32(0.0), pick0
    for t in T:
        ms = (t - last) & 0xffffffff
        last = t
        ms = 1 if ms == 0 else min(ms, 100)
        if dt == 0.0:
            dt = np.float32(float(np.float32(ms)) / 1000.0)
        else:
            dt = np.float32((float(dt) - float(np.float32(ms)) / -1000.0) * 0.5)
        out.append(dt)
    return out


def _to_end(race, m, run_dir, pick0, k0, ncars, frame_start, amb=None):
    """Past the per-step records: frame times from the clock log (frame_times), each
    car's position after its step compared with the hook's physics CSV (3 decimals),
    until the race loop's session-end word is set or the log ends."""
    import csv
    dts = frame_times(run_dir, pick0)
    pos = [[] for _ in range(ncars)]
    with open(os.path.join(run_dir, 'open2h_physics.csv'), newline='') as fo:
        for row in csv.DictReader(fo):
            pos[int(row['car'])].append((row['x'], row['y'], row['z']))
    t0, k, bad = time.time(), k0, None
    while k < len(dts) and all(k < len(p) for p in pos):
        if m.i16(R.G_SESSION_END + 2 * m.i16(0x4d3e40)) != 0:
            break
        frame_start(race, m, dts[k])
        if m.f32(R.G_DT) > 0.0:
            for c in range(ncars):
                race.step(c, dts[k])
                a = ph.CARS + ph.CAR_SIZE * c
                got = tuple(f'{m.f32(a + o):.3f}' for o in (0xac, 0xb0, 0xb4))
                if got != pos[c][k]:
                    bad = (k, c, got, pos[c][k])
                    break
        if bad:
            break
        R.after_physics(m)
        err = amb.apply(m, k + 1) if amb else None
        if err:
            bad = (k, -1, err, None)
            break
        k += 1
    end = m.i16(R.G_SESSION_END + 2 * m.i16(0x4d3e40)) != 0
    if bad and bad[1] < 0:
        print(f'after step {bad[0]}: {bad[2]}')
    elif bad:
        print(f'step {bad[0]} car {bad[1]}: position {bad[2]}, recorded {bad[3]}')
    if amb and amb.recs:
        print(f'ambient sounds: {amb.calls} calls', 'computed, equal to the clock log' if amb.compute else 'applied from the clock log', f'{amb.draws} with random draws')
    if getattr(amb, 'precip', None) is not None and amb.precip.calls:
        print(f'rain / snow: {amb.precip.calls} of {len(amb.precip.recs)} logged calls',
              'equal to the computed ones' if amb.precip.check else 'applied')
    print(f'to the end: steps {k0}..{k - 1} with frame times from the clock log, positions equal to the '
          f'physics log{"" if not bad else " up to the first difference"}; session ended: {end}; '
          f'log has {len(dts)} frames, {min(len(p) for p in pos)} steps per car, {time.time() - t0:.0f}s')
    import cars as CR
    for c in range(ncars):
        a, D = ph.CARS + ph.CAR_SIZE * c, CR.DRIVERS + CR.DRIVER_SIZE * c
        fin = m.i16(a + 0x50) if m.u32(a + R.FL) & 0x1000 else None
        print(f'  car {c}: lap {m.i32(a + 8)}, position {m.i32(a + 0x14)}, best lap {m.f32(D + 0x158):.2f} s, '
              f'finished {"#%d" % (fin + 1) if fin is not None else "no"}')
    return bad is None


def run(exe, root, run_dir, out, steps, dt, hold, track='Austria', level='austria1', car_name='MARK5'):
    """Free run from a recorded start: the car record of the first recorded step, the race
    set-up of the recording, then `steps` steps of dt. hold=True keeps the AI inputs at
    their start values (steering and throttle frozen); else they are replayed from the
    recording while it lasts. Writes step, time, position, velocity, speed as CSV."""
    import physics_check as C
    import step_check as S
    recs, dts = P.load(os.path.join(run_dir, 'open2h_probe.bin'))
    groups = {int(g['entry']['step']): g for g in C.groups(recs, dts)}
    keys = sorted(groups)
    first = groups[keys[0]]['entry']
    car = int(first['car'])
    sm = ph.Mem(S.Run(exe, run_dir).cow())
    race = Race(exe, root, track, level, [(car_name, first['state'].tobytes())],
                Setup.from_memory(sm, sm.i32(ph.CAR_COUNT)))
    ent0 = P.state_f32(first).view('<u4')
    held = {i: int(ent0[i]) for i in INPUTS}
    tm = 0.0
    with open(out, 'w', newline='') as f:
        f.write('step,t,x,y,z,vx,vy,vz,speed\n')
        for n in range(steps):
            k = keys[0] + n
            if hold or k not in groups:
                inp = held
            else:
                e = P.state_f32(groups[k]['entry']).view('<u4')
                inp = {i: int(e[i]) for i in INPUTS}
            s = race.step(car, dt, inp)
            tm += dt
            p, v = s[ph.POS:ph.POS + 3], s[ph.VEL:ph.VEL + 3]
            f.write(f'{n},{tm:.4f},{p[0]:.4f},{p[1]:.4f},{p[2]:.4f},{v[0]:.4f},{v[1]:.4f},{v[2]:.4f},'
                    f'{float(np.sqrt(np.dot(v.astype(np.float64), v.astype(np.float64)))):.4f}\n')
            if not np.all(np.isfinite(s[ph.POS:ph.POS + 3])):
                print(f'position not finite at step {n}')
                break
    print('wrote', out)


def options_block(track='Austria', level='austria1', laps=3, mode=0, grip=100, gravity=180, roll=100,
                  options=0, record=120.0, time_limit=0.0, mirror=0, reversed_=0, gearbox=0):
    """A menu options block (R.G_OPTS) for race.race_setup. The lap-record threshold
    120.0 s (+0x34) and grip 100 % are WinMain's defaults (cars.startup_drivers); the
    game then reads options word, laps, grip, gravity and roll from its registry key
    (0x44a620), so those are the user's settings (gravity 180 / roll 100 here are the
    test machine's)."""
    import struct
    b = bytearray(R.OPTS_SIZE)
    b[0:12] = track.encode('latin1')[:11].ljust(12, bytes(1))
    b[12:24] = level.encode('latin1')[:11].ljust(12, bytes(1))
    for k, v in ((0x18, mirror), (0x1a, reversed_), (0x1c, gearbox), (0x1e, mode), (0x20, laps),
                 (0x3c, grip), (0x44, gravity), (0x46, roll)):
        struct.pack_into('<h', b, k, v)
    struct.pack_into('<f', b, 0x24, time_limit)
    struct.pack_into('<I', b, 0x28, options)
    struct.pack_into('<f', b, 0x34, record)
    return bytes(b)


def start(exe, root, out, steps, dt, cars=('MARK5',), throttle=None, track='Austria', level='austria1',
          laps=3, grip=100, gravity=180, roll=100, options=0, seed=0):
    """A whole race from the game files alone, all cars driven by the AI (record-lap
    flag on, no human player): menu options block → race.race_setup → level load → car
    set-up (cars.add_car, one driver per name in `cars`) → race.session_start → first
    frame (dt = 0) → `steps` frames of dt (AI, physics, race logic). throttle (0..1), if
    given, overrides car 0's throttle request (field 0x8a) after the AI. Writes one CSV
    row per car and frame: position, speed, lap, race position, race distance, last lap
    time; prints laps, best lap and finish order."""
    n = len(cars)
    boot = world.World(exe)                       # the driver table as WinMain leaves it
    CR.startup_drivers(boot.m)
    drivers = {}
    for c, name in enumerate(cars):               # car codes as the record-lap mode / hook write them
        rec = bytearray(boot.m.read(CR.DRIVERS + CR.DRIVER_SIZE * c, CR.DRIVER_SIZE))
        rec[0:12] = name.encode('latin1')[:11].ljust(12, bytes(1))
        drivers[c] = bytes(rec)
    setup = Setup(drivers=drivers, seed=seed, opts=options_block(track, level, laps, 0, grip, gravity, roll, options),
                  ndrivers=n)
    race = Race(exe, root, track, level, [(name, None) for name in cars], setup)
    m = race.w.m
    m.put_u32(R.G_REC_FLAG, 1)
    R.session_start(m)
    R.before_physics(m, 0.0)                       # frame 1: dt = 0, no physics step
    R.after_physics(m)
    inp = {0x8a: int(np.float32(throttle).view('<u4'))} if throttle is not None else None
    tm, dt = 0.0, float(np.float32(dt))
    car = lambda c: ph.CARS + ph.CAR_SIZE * c
    with open(out, 'w', newline='') as fo:
        fo.write('step,t,car,x,y,z,speed,lap,pos,dist,last_lap\n')
        for k in range(steps):
            R.before_physics(m, dt)
            if m.f32(R.G_DT) > 0.0:
                for c in range(n):
                    if m.u32(car(c) + R.FL) & 0x80000:
                        raise NotImplementedError('physics 0x438700 (flag 0x80000, network remote car) is not ported')
                    race.step(c, dt, inp if c == 0 else None)
            R.after_physics(m)
            tm += dt
            for c in range(n):
                s = np.frombuffer(bytes(race.w.mem.read(car(c), ph.CAR_SIZE)), '<f4')
                p, v = s[ph.POS:ph.POS + 3].astype(np.float64), s[ph.VEL:ph.VEL + 3].astype(np.float64)
                if not np.all(np.isfinite(p)):
                    raise SystemExit(f'car {c}: position not finite at step {k}')
                a = car(c)
                fo.write(f'{k},{tm:.4f},{c},{p[0]:.4f},{p[1]:.4f},{p[2]:.4f},{np.sqrt(v @ v):.4f},'
                         f'{m.i32(a + 8)},{m.i32(a + 0x14)},{m.f32(a + 0x28):.3f},{m.f32(a + 0x24):.3f}\n')
            if m.i16(R.G_SESSION_END + 2 * m.i16(R.G_PLAYER_SLOT)):
                print(f'race over at step {k} ({tm:.1f} s)')
                break
    for c in range(n):
        a, D = car(c), CR.DRIVERS + CR.DRIVER_SIZE * c
        fin = m.i16(a + 0x50) if m.u32(a + R.FL) & 0x1000 else None
        print(f'car {c} {cars[c]}: lap {m.i32(a + 8)}, position {m.i32(a + 0x14)}, '
              f'best lap {m.f32(D + 0x158):.2f} s, finished {"#%d" % (fin + 1) if fin is not None else "no"}')
    print('wrote', out)
    return race


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--c', action='store_true', help='physics step, race logic, AI and items in the C port (engine/build/n2test.dll)')
    ap.add_argument('--camera', action='store_true', help='compute the camera (tools/camera.py); the rain / snow log is then a check')
    ap.add_argument('--sound', action='store_true', help='compute the ambient sounds (tools/sound.py); their seed log is then a check')
    sub = ap.add_subparsers(dest='cmd', required=True)
    c = sub.add_parser('check')
    c.add_argument('exe')
    c.add_argument('root')
    c.add_argument('run_dir')
    c.add_argument('--from', dest='start', type=int)
    c.add_argument('--steps', type=int)
    c.add_argument('--track', default='Austria')
    c.add_argument('--level', default='austria1')
    c.add_argument('--car', default='MARK5')
    r = sub.add_parser('run')
    r.add_argument('exe')
    r.add_argument('root')
    r.add_argument('run_dir')
    r.add_argument('out')
    r.add_argument('--steps', type=int, default=600)
    r.add_argument('--dt', type=float, default=1 / 30)
    r.add_argument('--hold', action='store_true')
    r.add_argument('--track', default='Austria')
    r.add_argument('--level', default='austria1')
    r.add_argument('--car', default='MARK5')
    st = sub.add_parser('start')
    st.add_argument('exe')
    st.add_argument('root')
    st.add_argument('out')
    st.add_argument('--steps', type=int, default=300)
    st.add_argument('--dt', type=float, default=1 / 30)
    st.add_argument('--throttle', type=float)
    st.add_argument('--track', default='Austria')
    st.add_argument('--level', default='austria1')
    st.add_argument('--car', default='MARK5', help='car names, comma-separated: one AI driver each')
    st.add_argument('--laps', type=int, default=3)
    st.add_argument('--grip', type=int, default=100, help='%%')
    st.add_argument('--gravity', type=int, default=180, help='%%')
    st.add_argument('--roll', type=int, default=100, help='%%')
    st.add_argument('--seed', type=lambda x: int(x, 0), default=0)
    fs = sub.add_parser('from-start')
    for x in ('exe', 'root', 'run_dir'):
        fs.add_argument(x)
    fs.add_argument('--steps', type=int)
    fs.add_argument('--track', default='Austria')
    fs.add_argument('--level', default='austria1')
    fs.add_argument('--menu', action='store_true', help='race globals from the options block (race.race_setup)')
    fs.add_argument('--to-end', action='store_true', help='then on to the finish: frame times from the clock log, positions vs the physics CSV')
    dr = sub.add_parser('drive')
    dr.add_argument('exe')
    dr.add_argument('root')
    dr.add_argument('run_dir')
    dr.add_argument('--steps', type=int)
    dr.add_argument('--track', default='Austria')
    dr.add_argument('--level', default='austria1')
    dr.add_argument('--car', default='MARK5')
    a = ap.parse_args(argv)
    if a.camera:
        global CAMERA
        CAMERA = True
    if a.sound:
        global SOUND
        SOUND = True
    if a.c:
        global C_PORT
        import cport
        C_PORT = cport.CPort()
        C_PORT.patch_race(R)                    # race logic + AI from the C port too
        C_PORT.patch_items(R)                   # and the items
        C_PORT.patch_tail(R)                    # and the frame tail's effects + target lock
        C_PORT.patch_controls(R)                # and the player's controls
    if a.cmd == 'from-start':
        return 0 if from_start(a.exe, a.root, a.run_dir, a.steps, a.track, a.level, menu=a.menu, to_end=a.to_end) else 1
    if a.cmd == 'drive':
        sys.exit(0 if drive(a.exe, a.root, a.run_dir, a.steps, a.track, a.level, a.car) else 1)
    if a.cmd == 'start':
        start(a.exe, a.root, a.out, a.steps, a.dt, a.car.split(','), a.throttle, a.track, a.level,
              a.laps, a.grip, a.gravity, a.roll, seed=a.seed)
    if a.cmd == 'run':
        run(a.exe, a.root, a.run_dir, a.out, a.steps, a.dt, a.hold, a.track, a.level, a.car)
    if a.cmd == 'check':
        sys.exit(0 if check(a.exe, a.root, a.run_dir, a.start, a.steps, a.track, a.level, a.car) else 1)


if __name__ == '__main__':
    main(sys.argv[1:])
