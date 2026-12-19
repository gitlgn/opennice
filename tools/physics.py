# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Reimplementation of the car physics step (n2_arc 0x431a80), piece by piece.

The car state is the engine's 0x778-byte record, handled here as a float32
array `s` indexed like the decompiled code (s[0x45] = byte offset 0x114).
Integer fields are read through `s.view('<u4')` / `'<i2'`. Every piece is
checked against probe recordings from the running game (tools/probe.py,
docs/hook.md); the check script lives in tools/physics_check.py.

Precision: the engine runs the x87 at 53-bit precision (control word 0x27F),
so intermediate values are float64 here and every store to a 32-bit field is
rounded to float32.
"""
import math
import struct
from types import SimpleNamespace

import numpy as np

f32 = np.float32

# state indices (float32 slots)
FLAGS = 0x2a            # u32 state flags; bits 0..3 ground contact per wheel?, 0x40<<i: corner i cached
POS = 0x2b              # 3: position
POS_PREV = 0x2e         # 3: position at the start of the step
ROT_PREV = 0x31         # 9: orientation at the start of the step
ROT = 0x3c              # 9: orientation matrix, row-major
VEL = 0x45              # 3: velocity (1/10 world units per second)
HALF_TRACK = 0x4e       # corner x offset (#REIF half track)
Z_FRONT = 0x50          # corner z, front
Z_REAR = 0x53           # corner z, rear
WHEEL_RADIUS = 0x63
DRAG_FACTOR = 0x94      # multiplies DRAG (1.0 in the recordings)
DRAG = 0x93             # #GRIP[4]
CORNER = 0xb1           # 4 x 3: world position of the 4 body corners (cached per step)
POINTS = 0x115          # 6 x 3: car-local contact points (index of y; x at -1, z at +1)


def rot_apply(s, p):
    """World position of car-local point p = R p + pos, rows of R summed like the engine."""
    R = s[ROT:ROT + 9].astype(np.float64)
    x, y, z = p
    return (f32(R[0] * x + R[1] * y + R[2] * z + s[POS]),
            f32(R[3] * x + R[4] * y + R[5] * z + s[POS + 1]),
            f32(R[6] * x + R[7] * y + R[8] * z + s[POS + 2]))


def step_begin(s, dt):
    """Section A: 0x431a80..0x431e07, everything before the drivetrain sub-steps.

    Returns (substep dt, 6 world contact points, 4 world corner points); the
    last two live on the engine's stack.
    """
    u = s.view('<u4')
    dt = float(f32(dt))         # double arithmetic (an np.float32 would compute in float32)
    s[ROT_PREV:ROT_PREV + 9] = s[ROT:ROT + 9]
    s[POS_PREV:POS_PREV + 3] = s[POS:POS + 3]
    s[0x90] = s[0x8e]

    # linear drag: v -= k * v * dt
    k = f32(float(s[DRAG_FACTOR]) * float(s[DRAG]))
    if u[FLAGS] & 0x8000:
        k = f32(k - float(s[DRAG]) * -2.0)
    if u[FLAGS] & 0x10000:
        k = f32(k - float(s[DRAG]) * -2.0)
    t = f32(float(s[0x149]) - 0.5)
    if t > 0.0:
        k = f32((1.0 - float(t) * -3.0) * float(k))
    k = f32(float(k) * dt)
    for i in range(3):
        s[VEL + i] = f32(float(s[VEL + i]) - float(k) * float(s[VEL + i]))

    # 6 contact points, raised by the wheel radius, to world space
    pts = []
    for i in range(6):
        b = POINTS + 3 * i
        y = f32(float(s[b]) + float(s[WHEEL_RADIUS]) - -1.0)
        pts.append(rot_apply(s, (float(s[b - 1]), float(y), float(s[b + 1]))))

    # 4 body corners (+-half track, front/rear z); cached in the state once per step
    corners = []
    for i in range(4):
        x = float(s[HALF_TRACK])
        if not (i & 1):
            x = -x
        z = float(s[Z_FRONT] if i < 2 else s[Z_REAR])
        w = rot_apply(s, (x, 0.0, z))
        corners.append(w)
        bit = 0x40 << i
        if not (u[FLAGS] & bit):
            s[CORNER + 3 * i:CORNER + 3 * i + 3] = w
            u[FLAGS] |= bit

    # a decaying value (0xa0), rate 0.1 + s[0x8e]/1000 per second
    s[0xa0] = f32(float(s[0xa0]) - float(f32(dt)) * float(s[0xa0]) * (0.1 - float(s[0x8e]) / -1000.0))
    return f32(dt * 0.1), pts, corners


# ---------------------------------------------------------------------------
# Drivetrain sub-step: loop body 0x431e07..0x432e82, run 10 times per step
# with dt_sub = dt / 10.
# ---------------------------------------------------------------------------
GEAR = 0x88             # i16 at byte 0x220: current gear (0 = neutral)
GEAR_MAX = 0x88         # i16 at byte 0x222: highest gear
RPM = 0x89              # engine rpm
AUTO_RPM = 0x8a         # throttle used by the automatic (min. 1.0 when braking/reversing)
RPM_MAX = 0x8f          # #MOTO max rpm
CLUTCH = 0x91           # clutch engagement 0..1
TORQUE_OUT = 0x92       # torque passed to the wheels (last sub-step)
SHIFT_SLIP = 0x9d       # 0.5 right after a gear change, decays
THROTTLE = 0x9e         # effective throttle of the last sub-step
SHIFT_TIMER = 0x9f      # +1 after upshift, -1 after downshift, moves to 0 by dt
TORQUE = 0x70           # 15 torque values, one per 1000 rpm
RATIO = 0x81            # gear ratios, index = gear (0 = reverse/neutral slot)
WHEEL = 0x69            # driven-wheel surface speed
SPIN = 0xc1             # wheel-spin hold timer


def f(x):
    """Round to float32 and back (a store to a 32-bit field)."""
    return float(f32(x))


def _torque(s, x):
    """Torque table lookup at x = rpm/1000 (already float32, <= 14): float64 result."""
    i = int(x)                                   # _ftol, x >= 0
    t0 = float(s[TORQUE + i])
    return t0 + (float(s[TORQUE + i + 1]) - t0) * math.fmod(x, 1.0)


def _clamp14(x):
    return 14.0 if x > 14.0 else x


class Env:
    """Engine globals the sub-step reads (values from open2h_globals.bin or defaults)."""
    def __init__(self, scale=1.0, options=0, player=-1, drv_auto=0, drv_double=0, g485724=0, seed=0, mem=None):
        self.mem = mem                  # Mem: engine memory for track data and globals (section C)
        self.scale = scale              # f32 at 0x4c5afc, world scale
        self.options = options          # u32 at 0x4d3e3c, option bits
        self.player = player            # i32 at 0x4ab8c0, index of the human car (-1 = none)
        self.drv_auto = drv_auto        # i16 at 0x4c5b88 + car*372
        self.drv_double = drv_double    # i16 at 0x4c5c1a + car*372: 1 doubles the traction limit
        self.g485724 = g485724
        self.seed = seed                # u32 at 0x46e384

    def fx(self, kind, *args):
        """Hook for sound, particles and render buffers (no physics state)."""

    def rand(self):
        """0x4481a0: LCG, seed *= 52137, returns (seed >> 8) & 0x7fff (arithmetic shift)."""
        self.seed = (self.seed * 0xcba9) & 0xffffffff
        v = self.seed - (1 << 32) if self.seed & 0x80000000 else self.seed
        return (v >> 8) & 0x7fff


def substep(s, dt, acc, env):
    """One drivetrain sub-step.

    s: car state (float32 array, modified in place), dt: sub-step dt (float32),
    acc: the per-step accumulator on the engine stack ([esp+0x94], zeroed in
    section A); returns the new acc. The rotation matrix is the car's own
    (s[ROT..]); only its third column (forward axis) is used.
    """
    u = s.view('<u4')
    g = s.view('<i2')
    dt = float(dt)
    sc = float(f32(env.scale))
    M2, M5, M8 = (float(s[ROT + 2]), float(s[ROT + 5]), float(s[ROT + 8]))

    def gear():
        return int(g[2 * GEAR])

    def wheel_rpm(gr):
        w = f(float(s[WHEEL]) / (float(s[WHEEL_RADIUS]) * 0.1 * sc))
        return f(f(float(s[RATIO + gr]) * w) * 60.0)

    # automatic throttle request: full when braking (0xae < 0) or 0x141 timer runs
    if s[0xae] < 0 or s[0x141] > 0:
        s[AUTO_RPM] = 1.0
    t = f((1200.0 - float(s[RPM])) / 2400.0)
    if t > 1.0:
        t = 1.0
    if t < 0.0:
        t = 0.0
    if s[AUTO_RPM] < t:
        s[AUTO_RPM] = t

    rw = wheel_rpm(gear())              # engine rpm the wheels demand, [esp+0x68]

    # automatic gear change (not for the human player unless option 0x100)
    if s[0x14d] < 0.9 and gear() > 0 and ((env.options & 0x100) or int(u[0]) != env.player & 0xffffffff):
        if s[SHIFT_TIMER] > 0.0:
            s[SHIFT_TIMER] = f(float(s[SHIFT_TIMER]) - dt)
            if s[SHIFT_TIMER] < 0.0:
                s[SHIFT_TIMER] = 0.0
        if s[SHIFT_TIMER] < 0.0:
            s[SHIFT_TIMER] = f(dt + float(s[SHIFT_TIMER]))
            if s[SHIFT_TIMER] > 0.0:
                s[SHIFT_TIMER] = 0.0
        gr = gear()
        if gr > 1 and s[SHIFT_TIMER] <= 0.0:
            x = _clamp14(f(wheel_rpm(gr - 1) / 1000.0))
            a = f(float(s[RATIO + gr - 1]) * f(_torque(s, x)) * 0.9)
            x = _clamp14(f(rw / 1000.0))
            b = f(float(s[RATIO + gr]) * f(_torque(s, x)))
            if a > b:
                s[SHIFT_TIMER] = -1.0
                g[2 * GEAR] -= 1
                s[CLUTCH] = 0.0
                s[SHIFT_SLIP] = 0.5
        gr = gear()
        fl = int(u[FLAGS])
        if (fl & 0xc) and not (fl & 0x400) and gr < int(g[2 * GEAR_MAX + 1]) \
                and s[CLUTCH] == 1.0 and s[SHIFT_TIMER] >= 0.0:
            x = _clamp14(f(wheel_rpm(gr + 1) / 1000.0))
            a = f(float(s[RATIO + gr + 1]) * f(_torque(s, x)))
            x = _clamp14(f(rw / 1000.0))
            b = f(float(s[RATIO + gr]) * f(_torque(s, x)))
            if a > b:
                s[SHIFT_TIMER] = 1.0
                g[2 * GEAR] += 1
                s[CLUTCH] = 0.0
                s[SHIFT_SLIP] = 0.5

    # clutch target c: 0 below idle (700 rpm, engine held at idle), 1 when the
    # engine is not faster than the wheels, else grows with both rpms
    if (u[FLAGS] & 0x40000) or gear() == 0:
        s[CLUTCH] = 0.0
    else:
        if s[RPM] < 700.0:
            c = 0.0
            s[CLUTCH] = 0.0
            s[RPM] = 700.0
        else:
            e = float(s[RPM])
            r = rw if gear() > 0 else f(-rw)
            if e <= r:
                c = 1.0
            else:
                c = f((e - 1500.0) / 3500.0)
                if c < 0.0:
                    c = 0.0
                d = f((r - 700.0) / 3700.0)
                if d > 0.0:
                    c = f(c + d)
                if c > 1.0:
                    c = 1.0
        if s[CLUTCH] < c:
            s[CLUTCH] = f(float(s[CLUTCH]) - dt * -6.0)
            if s[CLUTCH] > c:
                s[CLUTCH] = c
        else:
            s[CLUTCH] = f(float(s[CLUTCH]) - dt * 6.0)
            if s[CLUTCH] < c:
                s[CLUTCH] = c

    # over-rev right after a gear change raises 0x14d
    if s[SHIFT_SLIP] == 0.5 and gear() != 0:
        e = f(wheel_rpm(gear()) / float(s[RPM_MAX]))
        if e < 0.0:
            e = f(e * -3.0)
        e = f(e - 1.0)
        if e > 0.0:
            s[0x14d] = f(float(s[0x14d]) - e * -0.03)

    # throttle; a shift above 3000 rpm with the clutch still slipping cuts it
    if gear() > 1 and s[CLUTCH] < 0.6 and s[RPM] > 3000.0:
        if s[SHIFT_SLIP] > 0.0:
            s[CLUTCH] = 0.0
            t = f(float(s[0x14d]) - 0.5)
            if t < 0.0:
                t = 0.0
            q = f(1.0 - t * -8.0)
            s[SHIFT_SLIP] = f(float(s[SHIFT_SLIP]) - dt * 4.0 / q)
        thr = 0.0
    else:
        thr = float(s[AUTO_RPM])
        s[SHIFT_SLIP] = 0.0
    if s[0x145] > 0.8:                  # engine damage: random misfires
        n = int((float(s[0x145]) - 0.8) * 100.0)
        r = env.rand()
        if r % 25 < n:
            thr = f(thr * 0.2)
    s[THROTTLE] = thr

    # engine torque at the current rpm
    x = _clamp14(f(float(s[RPM]) / 1000.0))
    tq = f(_torque(s, x))
    if s[0xae] < 0.0 or s[0x141] > 0.0:      # braking: engine brake, 0xa0 grows
        a0 = float(s[0xa0]) - dt * float(s[RPM]) * -0.3 / float(s[RPM_MAX])
        tq = f(tq * 3.0)
        s[0xa0] = f(a0)
    if s[0x141] > 0.0:
        s[0x141] = f(float(s[0x141]) - dt)
        if s[0x141] < 0.0:
            s[0x141] = 0.0
    if s[0x143] > 0.0:
        s[0x143] = f(float(s[0x143]) - dt)
        if s[0x143] < 0.0:
            s[0x143] = 0.0
        thr = f(thr * 0.1)
    if s[0x144] > 0.0:
        s[0x144] = f(float(s[0x144]) - dt)
        if s[0x144] < 0.0:
            s[0x144] = 0.0
        tq = 0.0
    p = f(float(s[0x145]) - 0.5)
    y = f(thr * tq)
    if p > 0.0:
        y = f((1.0 - p) * y)
    # engine braking (1 - throttle) and rev limiter above RPM_MAX
    z = (1.0 - thr) * float(s[RPM]) / float(s[0x98])
    p = f(float(s[RPM]) / float(s[RPM_MAX]) - 1.0)
    y = f(y - z)
    if p > 0.0:
        y = f(y - float(s[0x97]) * p)
    env.y_last = y                      # [esp+0x64], read by section C

    # torque through the clutch: what would sync engine and wheels this
    # sub-step, limited by the clutch capacity 0x97 * clutch (x3 when braking)
    w = f((float(s[RPM]) - rw) / float(s[0x98]) / dt + y)
    s[TORQUE_OUT] = w
    k = float(s[0x97]) * float(s[CLUTCH])
    if s[0xae] < 0.0:
        k = k * 3.0
    k = f(k)
    if w < 0.0:
        k = -k
    if abs(w) > abs(k):
        w = k
    zz = f(y - w)
    s[RPM] = f(zz * dt * float(s[0x98]) + float(s[RPM]))

    # drive force at the wheels
    fl = int(u[FLAGS])
    gr = gear()
    F = f(f(float(s[RATIO + gr]) * w) / (float(s[WHEEL_RADIUS]) * 0.1))
    G = f(F / float(s[0x5c]))
    if not (fl & 0xc):                  # driven wheels in the air: spin up freely
        s[WHEEL] = f(F * dt / (float(s[WHEEL_RADIUS]) * 50.0) + float(s[WHEEL]))
        return acc
    if gr == 0:
        fl &= ~0x400
        u[FLAGS] = fl
    fl = int(u[FLAGS])
    if fl & 0x400:
        e6 = zz
    else:
        if gr < 2 and not (fl & 0x800):
            s[SPIN] = f(float(s[SPIN]) - dt)
            if s[SPIN] < 0.0:
                s[SPIN] = 0.0
        else:
            s[SPIN] = 0.5
        lim = f(float(s[0x6c]) * float(s[0x96]))      # traction limit
        if env.drv_double == 1:
            lim = f(lim + lim)
        if lim < abs(F) and s[SPIN] == 0.0:
            u[FLAGS] = int(u[FLAGS]) | 0x400
        e6 = 0.0
    if not (u[FLAGS] & 0x400):
        # grip: the whole force goes into the car along its forward axis
        s[0x6b] = 0.0
        s[0x6e] = 0.0
        h = f(G * dt)
        s[VEL] = f(h * M2 + float(s[VEL]))
        acc = f(acc - h / dt * 0.05)
        s[VEL + 1] = f(h * M5 + float(s[VEL + 1]))
        s[VEL + 2] = f(h * M8 + float(s[VEL + 2]))
        s[WHEEL] = f(float(s[VEL + 2]) * M8 + float(s[VEL]) * M2 + float(s[VEL + 1]) * M5)
        return acc
    # wheel spin: the wheel runs ahead, the car gets the sliding force
    s[0x6b] = 0.9
    s[0x6e] = e6
    s[WHEEL] = f(F * dt / (float(s[WHEEL_RADIUS]) * 20.0) + float(s[WHEEL]))
    sv = f(float(s[WHEEL]) - (float(s[VEL + 2]) * M8 + float(s[VEL]) * M2 + float(s[VEL + 1]) * M5))
    kk = -0.01 if (env.g485724 == 0 and env.drv_auto != 0) else -0.002
    s[0x146] = f(float(s[0x146]) - abs(sv) * dt * float(s[0x6c]) * kk)
    fr = f(float(s[0x96]) * float(s[0x6c]) / (1.0 - abs(sv) * -0.05))
    if sv < 0.0:
        fr = -fr
    if abs(fr) > abs(F) and float(s[0x96]) * float(s[0x6c]) / abs(fr) < 1.5:
        u[FLAGS] = int(u[FLAGS]) & ~0x400
        s[SPIN] = 0.5
    else:
        F = fr
    s[WHEEL] = f(float(s[WHEEL]) - fr * dt / (float(s[WHEEL_RADIUS]) * 20.0))
    d = f(F * dt / float(s[0x5c]))
    s[VEL] = f(float(s[VEL]) + d * M2)
    s[VEL + 1] = f(d * M5 + float(s[VEL + 1]))
    acc = f(acc - d / dt * 0.25)
    s[VEL + 2] = f(d * M8 + float(s[VEL + 2]))
    return acc


# ---------------------------------------------------------------------------
# Matrix helpers (0x414350, 0x414220)
# ---------------------------------------------------------------------------
def rot_euler(a, b, c):
    """0x414350: rotation matrix from angles a (pitch), b (yaw), c (roll), float32 out."""
    sa, ca = math.sin(a), math.cos(a)
    sb, cb = math.sin(b), math.cos(b)
    sc, cc = math.sin(c), math.cos(c)
    return [f(cb * cc - sa * (sb * sc)),
            f(cb * sc + cc * (sa * sb)),
            f(ca * sb),
            f(-(ca * sc)),
            f(ca * cc),
            f(-sa),
            f(-(cc * sb) - cb * (sa * sc)),
            f(cb * (cc * sa) - sb * sc),
            f(ca * cb)]


def mat_mul(A, B):
    """0x414220: A x B (row-major 3x3), each sum in the engine's order."""
    A = [float(x) for x in A]
    B = [float(x) for x in B]
    return [f((A[1] * B[3] + A[2] * B[6]) + A[0] * B[0]),
            f((A[0] * B[1] + A[1] * B[4]) + A[2] * B[7]),
            f((A[0] * B[2] + A[2] * B[8]) + A[1] * B[5]),
            f((A[3] * B[0] + A[5] * B[6]) + A[4] * B[3]),
            f((A[3] * B[1] + A[5] * B[7]) + A[4] * B[4]),
            f((A[5] * B[8] + A[4] * B[5]) + A[3] * B[2]),
            f((A[6] * B[0] + A[7] * B[3]) + A[8] * B[6]),
            f((A[8] * B[7] + A[7] * B[4]) + A[6] * B[1]),
            f((A[6] * B[2] + A[7] * B[5]) + A[8] * B[8])]


def _ck(addr, **kw):
    """Checkpoint hook for tools/physics_check.py (no-op in normal use)."""
    if CHECK is not None:
        CHECK(addr, kw)


CHECK = None
DRIVER = 372                    # bytes per driver record (table at 0x4c5b88)


class StepCtx:
    """Values section C takes over from the start of the step and the sub-steps."""
    def __init__(self, dt, y_last, acc, flags0, pos0, vel0, corners, l6c=0.0, lc4=0.0, k0=0.0):
        self.dt = dt            # step dt
        self.y_last = y_last    # engine torque before the clutch, last sub-step
        self.acc = acc          # sub-step accumulator ([esp+0x94])
        self.flags0 = flags0    # state flags at step start
        self.pos0 = pos0        # position at step start
        self.vel0 = vel0        # velocity at step start (before drag)
        self.corners = corners  # 4 world body corners from step_begin
        self.l6c = l6c          # stack temp [esp+0x6c] left by the sub-steps (read if no wheel touches)
        self.k0 = k0            # stack temp [esp+0x84] left by the sub-steps (grip k; read if no wheel touched before)
        self.lc4 = lc4          # [esp+0xc4] at section C entry


K0_LOOP_COUNTER = struct.unpack('<f', struct.pack('<i', 10))[0]   # [esp+0x84] = sub-step counter (10)


def step(s, dt, env):
    """The whole physics step 0x431a80 for one car: section A, 10 drivetrain
    sub-steps, section C. s is modified in place; returns section C's context."""
    u = s.view('<u4')
    dt = f32(dt)
    flags0 = int(u[FLAGS])
    pos0 = (float(s[POS]), float(s[POS + 1]), float(s[POS + 2]))
    vel0 = (float(s[VEL]), float(s[VEL + 1]), float(s[VEL + 2]))
    dts, _pts, corners = step_begin(s, dt)
    corners = [tuple(float(v) for v in cn) for cn in corners]   # np.float32 would compute in float32
    acc = 0.0
    env.y_last = 0.0
    for _ in range(10):
        acc = substep(s, dts, acc, env)
    ctx = StepCtx(float(dt), env.y_last, acc, flags0, pos0, vel0, corners, 0.0, 0.0, K0_LOOP_COUNTER)
    return step_end(s, ctx, env)


def step_end(s, ctx, env):
    """Section C: 0x432e88..0x43851f, everything after the drivetrain sub-steps."""
    u = s.view('<u4')
    g = s.view('<i2')
    dt = float(ctx.dt)
    y = float(ctx.y_last)
    c = SimpleNamespace(acc=float(ctx.acc), inv_r=0.0, fwd=None, k=float(ctx.k0), lbc=0.0, wheel_rot=None, l6c=float(ctx.l6c),
                        lc4=float(ctx.lc4))

    def R(i):
        return float(s[ROT + i])

    # engine wear: over-revving (> 1.2 x max rpm) and engine-brake heat (0xa0 > 0.8)
    t = f(float(s[RPM]) / float(s[RPM_MAX]) - 1.2)
    if t > 0.0:
        q = f(dt * t)
        s[0x145] = f(float(s[0x145]) - q * -0.1)
        if g[2 * GEAR] != 0:
            s[0x14d] = f(float(s[0x14d]) - q * -0.05)
    t = f(float(s[0xa0]) - 0.8)
    if t > 0.0:
        s[0x145] = f(float(s[0x145]) - ((abs(y * 0.5) / float(s[0x97]) - -0.5)
                                        * ((float(s[RPM]) / float(s[RPM_MAX]) * dt) * t)) * -0.2)
    t = f(y / float(s[0x97]))
    if t < -1.0 or t > 1.0:
        if t < 0.0:
            t = f(f(t - -1.0) * -2.0)
        else:
            t = f(t - 1.0)
        s[0x14d] = f(float(s[0x14d]) - ((float(s[RPM]) / float(s[RPM_MAX]) * t) * dt) * -0.015)

    if not (u[FLAGS] & 0xf):
        # no wheel touches the ground
        u[FLAGS] = int(u[FLAGS]) & ~0x400
        s[0x6a] = 0.0
    else:
        _ground(s, c, env, dt, R)
    _ck(0x433f7e, c=c)

    # integrate position (velocity is in 1/10 units per second) and orientation
    for i in range(3):
        s[POS + i] = f(float(s[POS + i]) - (dt * float(s[VEL + i])) * -10.0)
    za = float(s[Z_FRONT])
    front_old = (f(za * R(2)), f(za * R(5)), f(za * R(8)))
    rot = rot_euler(f(dt * float(s[0x48])), f(dt * float(s[0x49])), f(dt * float(s[0x4a])))
    s[ROT:ROT + 9] = mat_mul([s[ROT + i] for i in range(9)], rot)
    if (u[FLAGS] & 0x400) or s[0xb0] < 0.0:
        # spinning or 0xb0 < 0: rotate about the front axle, not the centre
        dy = f(za * R(5) - front_old[1])
        s[POS] = f(float(s[POS]) - (za * R(2) - front_old[0]))
        dz = f(za * R(8) - front_old[2])
        s[POS + 1] = f(float(s[POS + 1]) - dy)
        s[POS + 2] = f(float(s[POS + 2]) - dz)
    _ck(0x4340e2, c=c)
    _contacts(s, c, env)
    _ck(0x434a59, c=c)
    _points(s, c, env, ctx)
    _ck(0x435b8c, c=c)
    _wheels(s, c, env, ctx)
    _ck(0x435fd8, c=c)
    _suspension(s, c, env, ctx)
    _ck(0x43663a, c=c)
    _body_from_wheels(s, c, env, ctx)
    _ck(0x436da4, c=c)
    _spring_lengths(s, c)
    _skids(s, c, env)
    _ck(0x4374a6, c=c)
    _dust(s, c, env, ctx)
    _ck(0x437a60, c=c)
    _wheel_spin(s, c, env, ctx)
    _ck(0x437ca3, c=c)
    _step_tail(s, c, env, ctx)
    return c


ROAD_BASE, ROAD_COUNT, ROAD_SIZE = 0x4b2fb0, 0x4b2e70, 0x68    # road point table (pointer, count)
OBJ_BASE, OBJ_COUNT, OBJ_SIZE = 0x4b2e6c, 0x4b2f9c, 0x38       # placed objects (pointer, count)
OBJ_TYPES, OBJ_TYPE_SIZE = 0x4af550, 28                          # per object type: +0 radius, +0x12 flag
CONTACTS, CONTACT_COUNT, CONTACT_SIZE, CONTACT_MAX = 0x4a3a88, 0x4a7308, 0x38, 256
CONTACT_TEMPLATE, CONTACT_TYPE = 0x46e388, 0x4b2dc4             # 9 dwords + i16 for synthesized entries
CARS, CAR_SIZE, CAR_COUNT = 0x4ab8d8, 0x778, 0x4ab8d0
G_DT = 0x4d404c                                                  # frame dt (global)


def road_segment(env, x, y, z, idx):
    """0x4169d0: walk from road point idx to the one whose plane the point (x, y, z) lies behind."""
    m = env.mem
    base, n = m.u32(ROAD_BASE), m.i32(ROAD_COUNT)
    i, d_prev = idx, 0
    for _ in range(128):
        p = base + ROAD_SIZE * i
        d = f(((z - m.f32(p + 8)) * m.f32(p + 0x2c) + (y - m.f32(p + 4)) * m.f32(p + 0x20))
              + (x - m.f32(p)) * m.f32(p + 0x14))
        if not d >= 0.0:            # x87 compare: NaN counts as below
            i = i - 1 if i > 0 else i - 1 + n
            if d_prev > 0:
                return i
            d_prev = -1
        else:
            if d_prev < 0:
                return i
            i = i + 1 if i + 1 < n else i + 1 - n
            d_prev = 1
    return idx


def point_vel(s, x, y, z):
    """0x439880: world velocity of the car-relative world offset (x, y, z).

    Angular velocity s[0x48..0x4a] acts in car space; the local offset's y
    component is scaled by 0.8 and all by 0.1 (unit conversion)."""
    R = [float(s[ROT + i]) for i in range(9)]
    w0, w1, w2 = float(s[0x48]), float(s[0x49]), float(s[0x4a])
    ly = f(f((((x * R[1]) + (z * R[7])) + (y * R[4])) * 0.8) * 0.1)
    lx = f((((z * R[6]) + (y * R[3])) + (x * R[0])) * 0.1)
    lz = f((((x * R[2]) + (z * R[8])) + (y * R[5])) * 0.1)
    c0 = f(ly * w2 + lz * w1)
    c1 = f(-(lx * w2) - lz * w0)
    c2 = f(ly * w0 - lx * w1)
    t1 = f(((c0 * R[3]) + (c1 * R[4])) + (c2 * R[5]))
    t2 = f(((c0 * R[6]) + (c1 * R[7])) + (c2 * R[8]))
    return (f(float(s[VEL]) - (((c1 * R[1]) + (c2 * R[2])) + (c0 * R[0])) * -0.5),
            f(float(s[VEL + 1]) - t1 * -0.5),
            f(float(s[VEL + 2]) - t2 * -0.5))


G_SURF = 0x4d405c          # surface table, 24 bytes per polygon type: +0 bump, +4 grip add, +8 0x6d add
G_FX_CAR = 0x4af498        # car whose impacts make sounds (camera car)
G_ITEMS, G_ITEM_COUNT = 0x4c39ac, 0x4c47f4


def _points(s, c, env, ctx):
    """0x434a59..0x435b8c: the 6 body contact points against objects, cars and the road."""
    u = s.view('<u4')
    m = env.mem
    b8 = s.view(np.uint8)
    dt = float(ctx.dt)
    R = [float(s[ROT + i]) for i in range(9)]
    c.pt_world = [None] * 6         # L288: world position of each point
    c.pt_hit = [None] * 6           # L240: hit point
    c.pt_corr = [None] * 6          # L168: push-out vector
    c.pt_fric = [None] * 6          # L1f8: contact friction impulse
    c.car_hits = [0] * 8            # Le4: points touching car j
    c.car_hit_sum = [[0.0, 0.0, 0.0] for _ in range(8)]   # L300: sum of those hit points
    c.n_abs = [0.0, 0.0, 0.0]       # Ld4: |local contact normal| of the last ground hit
    c.corr_sum = [0.0, 0.0, 0.0]    # Lb0, Lac, L70
    c.n_contacts = 0                # L54
    me = int(s.view('<i4')[0])
    for i in range(6):
        px, py, pz = (float(s[POINTS - 1 + 3 * i + k]) for k in range(3))
        py = f((py + float(s[WHEEL_RADIUS])) - -1.0)
        wx = f(((py * R[1]) + (pz * R[2])) + (px * R[0]))
        wy = f(((px * R[3]) + (pz * R[5])) + (py * R[4]))
        wz = f(((px * R[6]) + (py * R[7])) + (pz * R[8]))
        W = (f(wx + float(s[POS])), f(wy + float(s[POS + 1])), f(wz + float(s[POS + 2])))
        c.pt_world[i] = W
        pv = point_vel(s, wx, wy, wz)
        rp = f(float(s[WHEEL_RADIUS]) - -1.0)
        a = (rp * R[1] + ctx.pos0[0], rp * R[4] + ctx.pos0[1], rp * R[7] + ctx.pos0[2])
        bpt = (wx + float(s[POS]), wy + float(s[POS + 1]), wz + float(s[POS + 2]))
        out = [None, None, None]
        r = terrain_ray(env, a, bpt, out, int(s.view('<i4')[0x3b]), 0)
        c.pt_hit[i] = out
        if r < 0:
            c.pt_corr[i] = c.pt_fric[i] = (0.0, 0.0, 0.0)
            b8[0x284 + i] = 0
            continue
        nx, nz, ny = m.f32(G_HIT_N[0]), m.f32(G_HIT_N[2]), m.f32(G_HIT_N[1])
        depth = f(((out[0] - W[0]) * nx + (out[2] - W[2]) * nz) + (out[1] - W[1]) * ny)
        cx, cy, cz = f(nx * depth), f(ny * depth), f(nz * depth)
        j = m.i32(G_HIT_OBJ)
        if j >= 0:
            # a point touches car j
            u[FLAGS] = int(u[FLAGS]) | 0x4000
            q = CARS + CAR_SIZE * j
            m.put_u32(q + 4 * FLAGS, m.u32(q + 4 * FLAGS) | 0x4000)
            if s[0xb] != 0.0 or m.f32(q + 4 * 0xb) != 0.0:
                c.pt_corr[i] = c.pt_fric[i] = (0.0, 0.0, 0.0)
                continue
            c.n_contacts += 1
            c.corr_sum = [f(c.corr_sum[0] + cx), f(c.corr_sum[1] + cy), f(c.corr_sum[2] + cz)]
            c.pt_corr[i] = (cx, cy, cz)
            c.pt_fric[i] = (0.0, 0.0, 0.0)
            c.car_hits[j] += 1
            c.car_hit_sum[j] = [f(out[k] + c.car_hit_sum[j][k]) for k in range(3)]
            continue
        c.n_contacts += 1
        c.pt_corr[i] = (cx, cy, cz)
        c.corr_sum = [f(c.corr_sum[0] + cx), f(c.corr_sum[1] + cy), f(c.corr_sum[2] + cz)]
        vn = f(((pv[1] * ny) + (pv[0] * nx)) + (pv[2] * nz))
        nvx, nvy, nvz = f(nx * vn), f(ny * vn), f(nz * vn)
        tx, ty, tz = f(pv[0] - nvx), f(pv[1] - nvy), f(pv[2] - nvz)
        tan = f(math.sqrt(((tx * tx) + (ty * ty)) + (tz * tz)))
        if vn >= 0.0:
            c.pt_fric[i] = (0.0, 0.0, 0.0)
            b8[0x284 + i] = 1
            continue
        imp = f(-vn)
        if tan > 7.0:
            _sparks(env, out, tx, ty, tz, tan, (nx, ny, nz))
        rx, ry, rz = f(out[0] - float(s[POS])), f(out[1] - float(s[POS + 1])), f(out[2] - float(s[POS + 2]))
        l0 = f(((ry * R[3]) + (rz * R[6])) + (rx * R[0]))
        l1 = f(((rz * R[7]) + (rx * R[1])) + (ry * R[4]))
        l2 = f(((rx * R[2]) + (ry * R[5])) + (rz * R[8]))
        inv = f(1.0 / math.sqrt(((l0 * l0) + (l1 * l1)) + (l2 * l2)))
        c.n_abs = [f(abs(inv * l0)), f(abs(inv * l1)), f(abs(inv * l2))]
        lim = f((imp * dt) * 20.0)
        fx = fy = fz = 0.0
        if i < 4:
            # wheel points: friction up to the tangential speed, 70 % of the normal part
            if tan > 0.0:
                dx, dy, dz = f(tx / tan), f(ty / tan), f(tz / tan)
                if lim > tan:
                    lim = tan
                fx, fy, fz = f(-(lim * dx)), f(-(lim * dy)), f(-(lim * dz))
            fx, fy, fz = f(fx - nvx * 0.7), f(fy - nvy * 0.7), f(fz - nvz * 0.7)
        else:
            # body points: full stop of the sliding when the limit is well above it
            if tan > 0.0:
                dx, dy, dz = f(tx / tan), f(ty / tan), f(tz / tan)
                if tan / lim < 0.8 or lim > tan:
                    lim = tan
                fx, fy, fz = f(-(lim * dx)), f(-(lim * dy)), f(-(lim * dz))
            fx, fy, fz = f(fx - nvx), f(fy - nvy), f(fz - nvz)
        mag = f(math.sqrt(((fx * fx) + (fy * fy)) + (fz * fz)))
        if me == m.i32(G_FX_CAR) and b8[0x284 + i] == 0 and mag > 4.0:
            _impact_sound(env, out, min(f(f(mag - 4.5) / 10.0), 1.0))
        c.pt_fric[i] = (fx, fy, fz)
        b8[0x284 + i] = 1
    if c.n_contacts > 0:
        _body_contact(s, c, env, ctx)
    else:
        u[FLAGS] = int(u[FLAGS]) & ~0x800


def _sparks(env, hit, tx, ty, tz, tan, n):
    """0x434eaf..0x43512e: 12 sparks (0x410f70) at the hit point, thrown against
    the sliding direction and kept off the surface with normal n."""
    bx, by, bz = -tx * 0.1, -ty * 0.1, -tz * 0.1
    nx, ny, nz = n
    for _ in range(12):
        sx = f(bx - (f(float(env.rand() % 20 - 10)) * tan) * -0.01)
        sy = f(by - (f(float(env.rand() % 20 - 10)) * tan) * -0.01)
        sz = f(bz - (f(float(env.rand() % 20 - 10)) * tan) * -0.01)
        d = f(((sx * nx) + (sy * ny)) + (sz * nz))
        if d < 0.0:
            sx, sy, sz = f(sx - d * nx), f(sy - d * ny), f(sz - d * nz)
        sx = f(sx - (tan * nx) * -0.05)
        sy = f(sy - (tan * ny) * -0.05)
        sz = f(sz - (tan * nz) * -0.05)
        a = f(f(f(float(env.rand() & 0x3f)) * 0.015) - -0.3)
        b = f(f(f(float(env.rand() & 0x20)) * 0.01) - -0.2)
        if b > 0.5:
            b = 0.5
        spawn_spark(env, hit[0], hit[1], hit[2], sx, sy, sz, a, b)


def _impact_sound(env, pos, vol):
    """0x435527..0x4355ba: impact sound (0x452580..) and effect 0x43b610; no physics state."""


def _div(a, b):
    """x87 division: no exception on a zero divisor."""
    try:
        return a / b
    except ZeroDivisionError:
        if a != a:
            return a
        if a == 0.0:
            return -math.nan                # x87 'real indefinite' (sign bit set)
        return math.copysign(math.inf, a) * math.copysign(1.0, b)


F32_08 = f(0.8)
F32_02 = f(0.2)
G_FF_ON = 0x4d4ae0          # force feedback active
G_CAR_HIT = 0x4ab884        # last car-car hit point: x at +0, z at +4, y at +0xc
SPARKS, SPARK_SIZE, SPARK_COUNT, SPARK_MAX = 0x499310, 0x34, 0x4a3a78, 256
G_PARTICLES_ON = 0x4e2cf8
MESHES = 0x4af548          # object/car mesh per type, 28 bytes: +0 vertex count, +4 polygon count, +0x10 vertices, +0x14 polygons


def car_impulse(env, s, wx, wy, wz, fx, fy, fz):
    """0x439a30: impulse (fx, fy, fz) at world offset (wx, wy, wz) from the car centre.

    Hard hits (|F| > 4) wear the car (damage fields, random share); the
    impulse is split into a part through the centre (velocity) and a part
    turning the car (angular velocity); the player's car feeds the force
    feedback peaks s[0xab] / s[0xac]."""
    m = env.mem
    car = int(s.view('<i4')[0])
    mag = f(math.sqrt(((fx * fx) + (fy * fy)) + (fz * fz)))
    if mag > 4.0:
        armour = m.i16(0x4c5b7e + car * DRIVER)
        v = f((mag * mag) / 100.0)
        h = f(float(armour) * 0.2)
        dmg = f(v * 0.003)
        h = f(h - -1.0)
        dmg = f(dmg / h)
        s[0x149] = f(dmg + float(s[0x149]))
        for idx, mod in ((0x145, 30), (0x14c, 50), (0x147, 10), (0x146, 10), (0x14d, 40)):
            r = f(float(env.rand() % mod) * 0.01)
            s[idx] = f((dmg * r) + float(s[idx]))
    R = [float(s[ROT + i]) for i in range(9)]
    k = f((((wz * R[7]) + (wy * R[4])) + (wx * R[1])) * 0.8)
    wx, wy, wz = f(wx - k * R[1]), f(wy - k * R[4]), f(wz - k * R[7])
    n2 = f(((wx * wx) + (wy * wy)) + (wz * wz))
    ln = f(math.sqrt(n2))
    t = f(_div(((fy * wy) + (fx * wx)) + (fz * wz), n2))
    px, py, pz = f(fx - t * wx), f(fy - t * wy), f(fz - t * wz)
    wx, wy, wz = f(wx * 0.1), f(wy * 0.1), f(wz * 0.1)
    px, py, pz = f(px * F32_02), f(py * F32_02), f(pz * F32_02)
    fx, fy, fz = f(fx - px), f(fy - py), f(fz - pz)
    s[VEL] = f(fx + float(s[VEL]))
    s[VEL + 1] = f(fy + float(s[VEL + 1]))
    s[VEL + 2] = f(fz + float(s[VEL + 2]))
    if m.u32(G_FF_ON) and car == m.i32(0x4ab8c0):
        a = f((((fx * R[0]) + (R[3] * fy)) + (R[6] * fz)) / -30.0)
        b = f((((R[8] * fz) + (R[2] * fx)) + (R[5] * fy)) / 30.0)
        for val, idx in ((a, 0xab), (b, 0xac)):
            val = min(max(val, -1.0), 1.0)
            old = float(s[idx])
            if (val > 0.0 and val > old) or (not val > 0.0 and val < old):
                s[idx] = val
    tx = f(pz * wy - py * wz)
    ty = f(px * wz - pz * wx)
    tz = f(py * wx - px * wy)
    a = f(((tx * R[1]) + (ty * R[4])) + (tz * R[7]))
    b = f(((R[8] * tz) + (R[2] * tx)) + R[5] * ty)
    ln = f(ln * 0.1)
    s[0x49] = f(_div(a, ln) + float(s[0x49]))
    s[0x4a] = f(float(s[0x4a]) - _div(b, ln))
    s[0x48] = f(_div(((tx * R[0]) + (R[6] * tz)) + (R[3] * ty), ln) + float(s[0x48]))


def mesh_normals(env, verts, nverts, polys, npolys):
    """0x42da80: polygon normals from the first three vertices, then vertex
    normals as the normalised sum over the polygons with flag 0x100."""
    m = env.mem
    if npolys == 0:
        return
    V = lambda i: verts + 36 * i
    for p in range(npolys):
        q = polys + 76 * p
        a, b, c = (V(m.u16(q + 0x1c + 12 * k)) for k in range(3))
        ax, ay, az = m.f32(a + 4), m.f32(a + 8), m.f32(a + 0xc)
        bx, by, bz = m.f32(b + 4), m.f32(b + 8), m.f32(b + 0xc)
        cx, cy, cz = m.f32(c + 4), m.f32(c + 8), m.f32(c + 0xc)
        ex, ey, ez = f(cx - bx), f(cy - by), f(cz - bz)
        dx, dy, dz = f(bx - ax), f(by - ay), f(bz - az)
        nx = f(dy * ez - dz * ey)
        ny = f(dz * ex - dx * ez)
        nz = f(dx * ey - dy * ex)
        ln = f(math.sqrt(((nx * nx) + (ny * ny)) + (nz * nz)))
        m.put_f32(q + 0x10, f(_div(nx, ln)))
        m.put_f32(q + 0x14, f(_div(ny, ln)))
        m.put_f32(q + 0x18, f(_div(nz, ln)))
    for i in range(nverts):
        m.write(V(i), b'\0\0')
        m.write(V(i) + 0x10, bytes(12))
    for p in range(npolys):
        q = polys + 76 * p
        if not m.u16(q) & 0x100:
            continue
        n = (m.f32(q + 0x10), m.f32(q + 0x14), m.f32(q + 0x18))
        for k in range(m.i16(q + 2)):
            v = V(m.u16(q + 0x1c + 12 * k))
            m.write(v, b'\1\0')
            for j in range(3):
                m.put_f32(v + 0x10 + 4 * j, f(n[j] + m.f32(v + 0x10 + 4 * j)))
    for i in range(nverts):
        v = V(i)
        if m.u16(v) == 0:
            continue
        n = [m.f32(v + 0x10 + 4 * j) for j in range(3)]
        ln = f(math.sqrt(((n[0] * n[0]) + (n[1] * n[1])) + (n[2] * n[2])))
        if ln == 0.0 or ln != ln:          # fcomp sets C3 for equal and for unordered (NaN)
            n = [0.0, -1.0, 0.0]
        else:
            n = [f(x / ln) for x in n]
        for j in range(3):
            m.put_f32(v + 0x10 + 4 * j, n[j])


def _dent(d, cut, fdir, behind):
    """Dent weight of a point at offset d (distance dist) from the hit."""
    dist, dd = d
    a = f(1.0 - dist / cut)
    if a < 0.0:
        a = 0.0
    elif dd > 0.0:
        a = f(math.sqrt(a) * 0.3 - dd * -0.7)
    else:
        a = 1.0
    if behind > 0.0:
        a = f(a * 0.25)
    return a


def car_damage(env, s, wx, wy, wz, fx, fy, fz):
    """0x427b80: visual damage (option 0x800000): dents the two car meshes
    around the hit and knocks the wheel camber values s[0xa3..0xa6]."""
    m = env.mem
    if not env.options & 0x800000:
        return
    mag = f(math.sqrt(((fx * fx) + (fy * fy)) + (fz * fz)))
    if mag <= 11.0:
        return
    fx, fy, fz = f(fx / mag), f(fy / mag), f(fz / mag)
    k = f(math.sqrt(mag))
    if k > 10.0:
        k = 10.0
    R = [float(s[ROT + i]) for i in range(9)]
    # hit point and direction in car space
    ly = f(((wx * R[1]) + (wy * R[4])) + (wz * R[7]))
    lz = f(((wz * R[8]) + (wx * R[2])) + (wy * R[5]))
    lx = f(((wz * R[6]) + (wy * R[3])) + (R[0] * wx))
    gy = f(((fz * R[7]) + (fx * R[1])) + (fy * R[4]))
    gz = f(((fz * R[8]) + (fx * R[2])) + (fy * R[5]))
    gx = f(((fz * R[6]) + (fy * R[3])) + (R[0] * fx))
    cut = 5.0 - k * -0.7
    i2 = s.view('<i2')
    for t in (int(i2[0x2f]), int(i2[0x30])):
        rec = MESHES + 28 * t
        n, verts = m.i32(rec), m.u32(rec + 0x10)
        for i in range(n):
            v = verts + 36 * i + 4
            vx, vy, vz = m.f32(v), m.f32(v + 4), m.f32(v + 8)
            dx, dy, dz = f(vx - lx), f(vy - ly), f(vz - lz)
            dist = f(math.sqrt(((dx * dx) + (dy * dy)) + (dz * dz)))
            dd = f(((dx * gx) + (dy * gy)) + (dz * gz))
            a = _dent((dist, dd), cut, None, ((vy * gy) + (vx * gx)) + (vz * gz))
            if not a > 0.0:
                continue
            ux = f(_div(dx, dist) + gx)
            uy = f(_div(dy, dist) + gy)
            uz = f(_div(dz, dist) + gz)
            ux = f(ux - (f(float(env.rand() & 0x1f)) - 16.0) * -0.01)
            uy = f(uy - (f(float(env.rand() & 0x1f)) - 16.0) * -0.01)
            r = f(float(env.rand() & 0x1f))
            d = f((k * a) * 0.03)
            acc = f(d + m.f32(v + 0x18))
            uz = f(uz - (r - 16.0) * -0.01)
            if acc > 1.5:
                acc = f(acc - 1.5)
                d = f(d - acc)
            acc = f(d + m.f32(v + 0x18))
            m.put_f32(v + 0x18, acc)
            acc = f(acc / 1.5)
            m.put_f32(v, f(d * ux + vx))
            m.put_f32(v + 4, f(d * uy + vy))
            m.put_f32(v + 8, f(d * uz + vz))
            r = f(float(env.rand() & 0x55))
            m.put_f32(v + 0x1c, f(1.0 - f((r * acc) * 0.01)))
        mesh_normals(env, verts, n, m.u32(rec + 0x14), m.i32(rec + 4))
    nly = f(-ly)
    ly2 = f(nly * nly)
    nly = f(nly * gy)
    for w in range(4):
        px = float(s[HALF_TRACK])
        pz = float(s[Z_FRONT] if w < 2 else s[Z_REAR])
        if not w & 1:
            px = f(-px)
        dx, dz = f(px - lx), f(pz - lz)
        dist = f(math.sqrt(((dx * dx) + (dz * dz)) + ly2))
        dd = f(((dx * gx) + (dz * gz)) + nly)
        a = _dent((dist, dd), cut, None, (px * gx) + (pz * gz))
        if not a > 0.0:
            continue
        d = f((k * a) * 0.03)
        if d > 1.0:
            d = 1.0
        r = f(float(env.rand() % 400 - 200))
        d = f((r * d) * 0.001)
        v = f(d + float(s[0xa3 + w]))
        if v > 0.2:
            v = F32_02
        if v < -0.2:
            v = -F32_02
        s[0xa3 + w] = v


def spawn_spark(env, x, y, z, vx, vy, vz, a, b):
    """0x410f70: spark into the first free slot of the 256-entry spark list."""
    m = env.mem
    if not m.u32(G_PARTICLES_ON) or m.i32(SPARK_COUNT) == SPARK_MAX:
        return
    for i in range(SPARK_MAX):
        p = SPARKS + SPARK_SIZE * i
        if m.u16(p) == 0:
            break
    else:
        return
    m.put_u32(SPARK_COUNT, m.u32(SPARK_COUNT) + 1)
    m.write(p, struct.pack('<H', 1))
    m.write(p + 4, struct.pack('<6f', x, y, z, x, y, z))
    m.write(p + 0x1c, struct.pack('<6f', vx, vy, vz, a, b, b))


def _car_state(env, j):
    q = CARS + CAR_SIZE * j
    return q, np.frombuffer(bytearray(env.mem.read(q, CAR_SIZE)), '<f4').copy()


def car_hit(env, s, q, o, H):
    """0x4391c0: car-car collision at world point H: exchange of momentum along
    the relative velocity, damage, 12 sparks on hard hits (sound/camera
    effect 0x452580.. / 0x43b610 not modelled)."""
    m = env.mem
    d = [f(float(s[VEL + k]) - float(o[VEL + k])) for k in range(3)]
    ln = f(math.sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])))
    if ln == 0.0:
        n = [float(s[ROT + 2]), float(s[ROT + 5]), float(s[ROT + 8])]
    else:
        n = [f(x / ln) for x in d]
    hx, hy, hz = H
    m.put_f32(G_CAR_HIT, hx)
    m.put_f32(G_CAR_HIT + 4, hz)
    m.put_f32(G_CAR_HIT + 0xc, hy)
    rel = lambda c: (f(hx - float(c[POS])), f(hy - float(c[POS + 1])), f(hz - float(c[POS + 2])))
    pv = point_vel(s, *rel(s))
    v1 = f(((pv[1] * n[1]) + (pv[0] * n[0])) + (pv[2] * n[2]))
    pv = point_vel(o, *rel(o))
    m1, m2 = float(s[0x5c]), float(o[0x5c])
    v2 = f(((pv[1] * n[1]) + (pv[0] * n[0])) + (pv[2] * n[2]))
    if v1 <= v2:
        return
    T = f(m2 * v2)
    D = f((v1 - v2) * F32_08)
    MS = f(m2 + m1)
    dv1 = f((((m1 * v1) + T) - m2 * D) / MS - v1)
    dv2 = f((((v1 + D) * m1) + T) / MS - v2)
    i1 = (f(dv1 * n[0]), f(dv1 * n[1]), f(dv1 * n[2]))
    i2 = (f(dv2 * n[0]), f(dv2 * n[1]), f(dv2 * n[2]))
    car_impulse(env, s, *rel(s), *i1)
    car_impulse(env, o, *rel(o), *i2)
    car_damage(env, s, *rel(s), *i1)
    car_damage(env, o, *rel(o), *i2)
    mag = f(abs(dv1 - dv2))
    if mag <= 7.0:
        return
    S = f(((dv2 + dv1) + v2) + v1)
    A, B, C = f((n[0] * S) * 0.5), f((n[1] * S) * 0.5), f((n[2] * S) * 0.5)
    bx, by, bz = -A * 0.1, -B * 0.1, -C * 0.1
    for _ in range(12):
        sx = f(bx - (f(float(env.rand() % 20 - 10)) * mag) * -0.01)
        sy = f(by - (f(float(env.rand() % 20 - 10)) * mag) * -0.01)
        sz = f(bz - (f(float(env.rand() % 20 - 10)) * mag) * -0.01)
        a = f(f(f(float(env.rand() & 0x3f)) * 0.015) - -0.3)
        b = f(f(f(float(env.rand() & 0x20)) * 0.01) - -0.2)
        if b > 0.5:
            b = 0.5
        spawn_spark(env, hx, hy, hz, sx, sy, sz, a, b)


def _body_contact(s, c, env, ctx):
    """0x4357be..0x435b85: push-out and collision response when body points touch."""
    u = s.view('<u4')
    u[FLAGS] = int(u[FLAGS]) | 0x800
    cs = c.corr_sum
    ln = f(math.sqrt(((cs[0] * cs[0]) + (cs[1] * cs[1])) + (cs[2] * cs[2])))
    if ln > 0.0:
        n = c.corr_sum = [f(x / ln) for x in cs]          # normalised in place like the engine
        best = 0.0
        for i in range(5):              # the engine checks only the first 5 points
            pc = c.pt_corr[i]
            dpt = f(((pc[0] * n[0]) + (pc[1] * n[1])) + (pc[2] * n[2]))
            if dpt > best:
                best = dpt
        for k in range(3):
            s[POS + k] = f(n[k] * best + float(s[POS + k]))
    k = f(1.0 / f(float(c.n_contacts)))
    for i in range(6):
        R = [float(s[ROT + j]) for j in range(9)]
        px, py, pz = (float(s[POINTS - 1 + 3 * i + j]) for j in range(3))
        py = f((py + float(s[WHEEL_RADIUS])) - -1.0)
        wx = f(((py * R[1]) + (pz * R[2])) + (px * R[0]))
        wy = f(((px * R[3]) + (pz * R[5])) + (py * R[4]))
        wz = f(((px * R[6]) + (py * R[7])) + (pz * R[8]))
        fr = c.pt_fric[i]
        F = (f(fr[0] * k), f(k * fr[1]), f(fr[2] * k))
        car_impulse(env, s, wx, wy, wz, *F)
        car_damage(env, s, wx, wy, wz, *F)
    if c.n_contacts == 1:
        dt = float(ctx.dt)
        for j in range(3):
            v = float(s[0x48 + j])
            s[0x48 + j] = f(v - (((c.n_abs[j] * v) * dt) + ((c.n_abs[j] * v) * dt)))
    for j in range(8):
        cnt = c.car_hits[j]
        if cnt <= 0:
            continue
        cf = f(float(cnt))
        if cf > 1.0:
            c.car_hit_sum[j] = [f(x / cf) for x in c.car_hit_sum[j]]
        q, o = _car_state(env, j)
        car_hit(env, s, q, o, c.car_hit_sum[j])
        env.mem.write(q, o.tobytes())


def _wheels(s, c, env, ctx):
    """0x435b8c..0x435fd8: suspension rays of the 4 wheels and the surface under them."""
    u = s.view('<u4')
    i4 = s.view('<i4')
    m = env.mem
    dt = float(ctx.dt)
    R = [float(s[ROT + i]) for i in range(9)]
    s[0x6d] = 0.0
    s[0x6c] = 0.0
    c.n_surf = 0                    # L64
    c.wheel_hit = [None] * 4        # L1b0
    c.wheel_mount = [None] * 4
    for w in range(4):
        base = HALF_TRACK if not (w & 2) else HALF_TRACK + 3
        x, y, z = float(s[base]), float(s[base + 1]), float(s[base + 2])
        side = w & 1
        if not side:
            x = f(-x)
        mx = f((((y * R[1]) + (z * R[2])) + (x * R[0])) + float(s[POS]))
        my = f((((x * R[3]) + (z * R[5])) + (y * R[4])) + float(s[POS + 1]))
        mz = f((((x * R[6]) + (y * R[7])) + (z * R[8])) + float(s[POS + 2]))
        c.wheel_mount[w] = (mx, my, mz)
        cn = ctx.corners[w]
        h = f((((cn[1] - my) * R[4]) + ((cn[2] - mz) * R[7])) + (cn[0] - mx) * R[1])
        if h < 0.0:
            h = 0.0
        h = f(h - -15.0)
        ext = f(float(s[0x5a]) - 0.5)
        a = (f(h * R[1]) + mx, f(h * R[4]) + my, f(h * R[7]) + mz)
        b = (f(ext * R[1]) + mx, f(ext * R[4]) + my, f(ext * R[7]) + mz)
        out = [None, None, None]
        mode = 2 if s[0xb] > 0.0 else 1
        r = terrain_ray(env, a, b, out, int(i4[0x3b]), mode)
        c.wheel_hit[w] = out
        if r >= 0 and m.i32(G_HIT_OBJ) >= 0:
            u[FLAGS] = int(u[FLAGS]) | 0x4000
        if r < 0:
            # wheel in the air: fully extended
            L = float(s[0x5a])
            c.wheel_hit[w] = [f(L * R[1] + mx), f(L * R[4] + my), f(L * R[7] + mz)]
            s[0x55 + w] = s[0x5a]
            u[FLAGS] = int(u[FLAGS]) & ~(1 << w)
            continue
        _wheel_ground(s, c, env, w, side, r, out, R)
    if s[0x6f] > 0.0:
        t = f(float(s[0x6f]) - dt)
        s[0x6f] = t if t >= 0.0 else 0.0
        s[0x6c] = f(0.1)
        s[0x6d] = 0.0
    else:
        if c.n_surf == 0:
            s[0x6c] = 1.0
        else:
            s[0x6c] = f(float(s[0x6c]) / f(float(c.n_surf)))
            s[0x6d] = f(float(s[0x6d]) * 0.25)
        if u[FLAGS] & 0x8000:
            s[0x6c] = f(float(s[0x6c]) * 0.7)
        if u[FLAGS] & 0x10000:
            s[0x6c] = f(float(s[0x6c]) * 0.7)
    t = f(float(s[0x146]) - 0.5)
    if t > 0.0:
        s[0x6c] = f((1.0 - t) * float(s[0x6c]))


def _suspension(s, c, env, ctx):
    """0x435fd8..0x43663a: spring and damper force of each wheel along the car's up axis."""
    u = s.view('<u4')
    m = env.mem
    dt = float(ctx.dt)
    R = [float(s[ROT + i]) for i in range(9)]
    up = (R[1], R[4], R[7])
    grav = f(dt * -9.81)
    c.susp_rate = [0.0] * 4         # L1e0: compression speed / travel
    c.wheel_base = [None] * 4       # Le4: contact point minus the spring length along up
    c.wheel_force = [None] * 4      # L168: force on the body at each wheel
    span = lambda: float(s[0x5b]) - float(s[0x5a])
    for w in range(4):
        base = HALF_TRACK if not (w & 2) else HALF_TRACK + 3
        x, y, z = float(s[base]), float(s[base + 1]), float(s[base + 2])
        if not (w & 1):
            x = f(-x)
        F = [0.0, grav, 0.0]
        a98 = f((-((z * float(s[0x48])) + (x * float(s[0x4a])))) * 0.1)
        vup = f((((float(s[VEL + 1]) * R[4]) + (float(s[VEL]) * R[1])) + (R[7] * float(s[VEL + 2]))) + a98)
        hit = c.wheel_hit[w]
        dx = f((hit[0] - (((y * R[1]) + (z * R[2])) + (x * R[0]))) - float(s[POS]))
        dy = f((hit[1] - (((x * R[3]) + (z * R[5])) + (y * R[4]))) - float(s[POS + 1]))
        dz = f((hit[2] - (((x * R[6]) + (y * R[7])) + (z * R[8]))) - float(s[POS + 2]))
        ln = f(((R[4] * dy) + (R[1] * dx)) + (R[7] * dz))
        if ln < s[0x5a]:
            ln = float(s[0x5a])
            u[FLAGS] = int(u[FLAGS]) & ~(1 << w)
        bottom = ln > s[0x5b]
        if bottom:
            ln = float(s[0x5b])
        if u[FLAGS] & (1 << w):
            if not bottom:
                k = f((ln - float(s[0x55 + w])) / dt)
                c.susp_rate[w] = f(k / span())
                k = f(1.0 - math.sqrt(1.0 - k) if k < 0.0 else math.sqrt(k - -1.0) - 1.0)
                t = f((float(s[0x14c]) - 0.5) * 1.8)
                if t < 0.0:
                    t = 0.0
                if t > 0.9:
                    t = f(0.9)
                t = f((1.0 - t) * float(s[0x60]))
                k = f(((dt * t) * k) * 1.5)
                if abs(k) > abs(vup * 0.9):
                    k = f((-vup) * 0.9)
                if not (ctx.flags0 & (1 << w)) and s[0xb] == 0.0:
                    # landing: hard hits wear the suspension (0x14c)
                    hv = f(vup * float(s[0x60]))
                    if hv < 0.0:
                        hv = f(-hv)
                    if hv > 7.0:
                        hv = f(hv - 2.0)
                        s[0x14c] = f(float(s[0x14c]) - (hv / span()) * -5e-05)
            else:
                k = f(-vup)
                c.susp_rate[w] = f(k / span())
                if k < 0.0:
                    k = 0.0
            t = f(ln - float(s[0x5a]))
            t2 = t * t
            ramp = f(dt - 0.05)
            F = [f(up[0] * k + F[0]), f(up[1] * k + F[1]), f(up[2] * k + F[2])]
            k = f((t2 * float(s[0x54])) * dt)
            if ramp > 0.0:
                ramp = f(ramp * 20.0)
                if ramp > 1.0:
                    ramp = 1.0
                k = f((1.0 - ramp * 0.5) * k)
            F = [f(up[0] * k + F[0]), f(up[1] * k + F[1]), f(up[2] * k + F[2])]
        else:
            F = [0.0, f(grav * m.f32(0x4ab8a8)), 0.0]
        c.wheel_force[w] = F
        c.wheel_base[w] = [f(hit[i] - ln * up[i]) for i in range(3)]
        s[0x55 + w] = ln
    if not (u[FLAGS] & 0xf):
        s[0x48] = f(float(s[0x48]) - c.acc)
        s[0x4a] = f(float(s[0x4a]) - c.l6c)


def orthonormalize(M):
    """0x4145e0: re-orthonormalize a row-major 3x3 matrix (columns 0, 1, 2 = right, up, forward)."""
    M = [float(v) for v in M]

    def unit_neg(x, y, z):
        inv = 1.0 / math.sqrt(((x * x) + (y * y)) + (z * z))
        return f(-(inv * x)), f(-(inv * y)), f(-(inv * z))
    # forward = -(right x up) ... computed from columns 0 and 1
    n = unit_neg(M[6] * M[4] - M[3] * M[7], M[0] * M[7] - M[6] * M[1], M[3] * M[1] - M[0] * M[4])
    M[2], M[5], M[8] = n
    p = unit_neg(n[2] * M[3] - n[1] * M[6], n[0] * M[6] - n[2] * M[0], n[1] * M[0] - n[0] * M[3])
    M[1], M[4], M[7] = p
    q = unit_neg(p[2] * n[1] - p[1] * n[2], p[0] * n[2] - p[2] * n[0], p[1] * n[0] - p[0] * n[1])
    M[0], M[3], M[6] = q
    return M


def _body_from_wheels(s, c, env, ctx):
    """0x43663a..0x436da4: apply the wheel forces, then rebuild orientation and position
    from the four wheel base points."""
    u = s.view('<u4')
    m = env.mem
    dt = float(ctx.dt)
    R = [float(s[ROT + i]) for i in range(9)]
    up = (R[1], R[4], R[7])
    avg = [0.0, 0.0, 0.0]
    for w in range(4):
        avg = [f(c.wheel_force[w][0] + avg[0]), f(avg[1] + c.wheel_force[w][1]), f(c.wheel_force[w][2] + avg[2])]
    avg = [f(v * 0.25) for v in avg]
    nv = [f(avg[0] + float(s[VEL])), f(avg[1] + float(s[VEL + 1])), f(avg[2] + float(s[VEL + 2]))]
    if dt > 0.05:
        # long frames: damp a sign change of the vertical speed
        v0 = f(((up[0] * float(s[VEL])) + (up[1] * float(s[VEL + 1]))) + (up[2] * float(s[VEL + 2])))
        v1 = f(((up[0] * nv[0]) + (up[1] * nv[1])) + (up[2] * nv[2]))
        if not v0 * v1 >= 0.0:
            k = f(f(dt - 0.05) * 10.0)
            if k > 0.5:
                k = 0.5
            v1 = f(k * v1)
            nv = [f(nv[i] - up[i] * v1) for i in range(3)]
    s[VEL:VEL + 3] = nv
    gain = 1.0 if m.i32(0x4d8168) == 1 else f(0.2)
    flags = int(u[FLAGS])
    for w in range(4):
        base = HALF_TRACK if not (w & 2) else HALF_TRACK + 3
        x, z = float(s[base]), float(s[base + 2])
        if not (w & 1):
            x = f(-x)
        F = c.wheel_force[w]
        d = f(f((((F[0] - avg[0]) * up[0]) + ((F[1] - avg[1]) * up[1])) + ((F[2] - avg[2]) * up[2])) * 0.9)
        pitch = f(d / z)
        roll = f(d / x)
        s[0x48] = p48 = f(float(s[0x48]) - pitch)
        s[0x4a] = p4a = f(float(s[0x4a]) - roll)
        if flags & 3:
            t = f(c.lbc - (((roll / dt) * gain) * 0.1))
            c.lbc = f(t - (((c.k * gain) * p4a) * float(s[0x6c])))
        if flags & 0xf:
            t = f(c.lc4 - ((pitch / dt) * 0.1))
            c.lc4 = f(t - p48)
    B = c.wheel_base

    def half(a, b, i):
        return f((B[a][i] + B[b][i]) * 0.5)
    X = [f(half(1, 3, i) - half(0, 2, i)) for i in range(3)]
    n = f(math.sqrt(((X[0] * X[0]) + (X[1] * X[1])) + (X[2] * X[2])))
    X = [f(v / n) for v in X]
    front = [half(0, 1, i) for i in range(3)]
    Z = [f(front[i] - half(2, 3, i)) for i in range(3)]
    n = f(math.sqrt(((Z[0] * Z[0]) + (Z[1] * Z[1])) + (Z[2] * Z[2])))
    Z = [f(v / n) for v in Z]
    Y = [f((Z[1] * X[2]) - (Z[2] * X[1])), f((Z[2] * X[0]) - (Z[0] * X[2])), f((Z[0] * X[1]) - (Z[1] * X[0]))]
    M = orthonormalize([X[0], Y[0], Z[0], X[1], Y[1], Z[1], X[2], Y[2], Z[2]])
    s[ROT:ROT + 9] = M
    zf = float(s[Z_FRONT])
    for i in range(3):
        d = f((front[i] - Z[i] * zf) - float(s[POS + i]))
        s[POS + i] = f(d + float(s[POS + i]))


def _spring_lengths(s, c):
    """0x436da4..0x436f33: store the wheel base points (s[0xd2..]) and the spring lengths
    measured with the new orientation."""
    R = [float(s[ROT + i]) for i in range(9)]
    for w in range(4):
        s[0xd2 + 3 * w:0xd5 + 3 * w] = c.wheel_base[w]
        base = HALF_TRACK if not (w & 2) else HALF_TRACK + 3
        x, y, z = float(s[base]), float(s[base + 1]), float(s[base + 2])
        if not (w & 1):
            x = f(-x)
        hit = c.wheel_hit[w]
        dx = f(hit[0] - ((((y * R[1]) + (z * R[2])) + (x * R[0])) + float(s[POS])))
        dy = f(hit[1] - ((((x * R[3]) + (z * R[5])) + (y * R[4])) + float(s[POS + 1])))
        dz = f(hit[2] - ((((x * R[6]) + (y * R[7])) + (z * R[8])) + float(s[POS + 2])))
        ln = f(((R[4] * dy) + (R[1] * dx)) + (R[7] * dz))
        if ln < s[0x5a]:
            ln = float(s[0x5a])
        elif ln > s[0x5b]:
            ln = float(s[0x5b])
        s[0x55 + w] = ln


SKID = 0x57c                    # byte offset of 4 x 0x68 skid-mark records in the car
SKID_SIZE = 0x68


def _skid_emit(env, s, w):
    """0x411dd0: hand a finished skid quad to the renderer (0x4a1450 ring), reset the record."""
    sb = s.view(np.uint8)
    o = SKID + SKID_SIZE * w
    g = s.view('<i2')
    if g[o // 2] == 2:
        m = env.mem
        n = m.i32(0x4a3a74)
        if n < 0x80:
            slot = n
            m.put_u32(0x4a3a74, n + 1)
        else:
            slot = m.i32(0x49ca88)
            m.put_u32(0x49ca88, slot + 1 if slot + 1 < 0x80 else 0)
        m.put_u32(0x4ab810, m.u32(0x4ab810) + 1)
        m.write(0x4a1450 + 76 * slot, bytes(sb[o + 4:o + 4 + 76]))
        env.fx('skid', slot)
    g[o // 2] = 0


def _skids(s, c, env):
    """0x436f33..0x4374a0: skid marks of the 4 wheels (car bytes 0x57c + 0x68 * w).

    Record: +0 i16 state (0 none, 1 started, 2 drawing), +2 i16 road polygon,
    +4 polygon normal, +0x10/+0x20/+0x30/+0x40 quad corners (x, y, z, alpha),
    +0x50 direction, +0x5c last point."""
    u = s.view('<u4')
    g = s.view('<i2')
    i4 = s.view('<i4')
    m = env.mem
    polys = m.u32(ROAD_POLYS)
    for w in range(4):
        o = SKID + SKID_SIZE * w
        k = o // 4                                  # float index of the record
        state = g[o // 2]
        on = (float(s[0x61]) * 1.1 < s[0x6a] and u[FLAGS] & (1 << w)
              and (w >= 2 or (m.i32(0x4990c0) == 1 and not (u[FLAGS] & 0x400))))
        if not on:
            if state != 0:
                s[k + 0xf] = 0.0                     # alpha of the open corners
                s[k + 0x13] = 0.0
                _skid_emit(env, s, w)
            continue
        alpha = f(float(s[0x6a]) / (float(s[0x61]) * (12.0 if w < 2 else 8.0)))
        if alpha > 1.0:
            alpha = 1.0
        poly = int(i4[0xc2 + 4 * w])
        hit = c.wheel_hit[w]
        pn = polys + POLY_SIZE * poly

        def restart():
            g[o // 2 + 1] = poly
            s[k + 1:k + 4] = [m.f32(pn + 0x10), m.f32(pn + 0x14), m.f32(pn + 0x18)]
            s[k + 0x17:k + 0x1a] = hit
        if state == 0:
            g[o // 2] = 1
            restart()
            continue
        last = [float(v) for v in s[k + 0x17:k + 0x1a]]
        d = [f(hit[i] - last[i]) for i in range(3)]
        ln = f(math.sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])))
        n10, n14, n18 = float(s[k + 1]), float(s[k + 2]), float(s[k + 3])
        d = [f(v / ln) for v in d]
        typ = int(s.view('<i2')[0x32])
        wd = f(m.f32(0x4af554 + 28 * typ) * float(s[0x24]))
        side = (f(((n14 * d[2]) - (n18 * d[1])) * wd), f(((n18 * d[0]) - (n10 * d[2])) * wd),
                f(((n10 * d[1]) - (n14 * d[0])) * wd))
        if state == 1:
            g[o // 2] = 2
            s[k + 0x14:k + 0x17] = d
            p = [f(last[0] - n10 * -0.1), f(last[1] - n14 * -0.1), f(last[2] - n18 * -0.1)]
            s[k + 4:k + 8] = [f(p[0] + side[0]), f(p[1] + side[1]), f(p[2] + side[2]), 0.0]
            s[k + 8:k + 0xc] = [f(p[0] - side[0]), f(p[1] - side[1]), f(p[2] - side[2]), 0.0]
            s[k + 0x10:k + 0x14] = s[k + 4:k + 8]
            s[k + 0xc:k + 0x10] = s[k + 8:k + 0xc]
            continue
        p = [f(hit[0] - n10 * -0.1), f(hit[1] - n14 * -0.1), f(hit[2] - n18 * -0.1)]
        s[k + 0xc:k + 0x10] = [f(p[0] - side[0]), f(p[1] - side[1]), f(p[2] - side[2]), alpha]
        s[k + 0x10:k + 0x14] = [f(p[0] + side[0]), f(p[1] + side[1]), f(p[2] + side[2]), alpha]
        if poly == g[o // 2 + 1]:
            same = 1.0
        else:
            same = f(((m.f32(pn + 0x14) * n14) + (m.f32(pn + 0x10) * n10)) + (m.f32(pn + 0x18) * n18))
        dot = f(((float(s[k + 0x14]) * d[0]) + (float(s[k + 0x15]) * d[1])) + (float(s[k + 0x16]) * d[2]))
        if ln > 8.0 or dot < 0.95 or same < 0.98:
            _skid_emit(env, s, w)
            restart()
            g[o // 2] = 2
            s[k + 0x14:k + 0x17] = d
            s[k + 4:k + 8] = s[k + 0x10:k + 0x14]
            s[k + 8:k + 0xc] = s[k + 0xc:k + 0x10]


def _i32(v):
    v &= 0xffffffff
    return v - (1 << 32) if v & 0x80000000 else v


def _ftol(x):
    """0x45c030 MSVC _ftol: fistp qword with truncation, eax = low dword (NaN / overflow -> 0)."""
    if x != x or not -9.2233720368547758e18 <= x < 9.2233720368547758e18:
        return 0
    v = int(x) & 0xffffffff
    return v - (1 << 32) if v & 0x80000000 else v


def tex_color(env, poly, u, v, tri):
    """0x411c30: texel colour (RGB565) of road polygon poly at fan triangle tri, coordinates u, v."""
    m = env.mem
    q = m.u32(ROAD_POLYS) + POLY_SIZE * poly
    typ = m.i16(q + 2)
    if typ < 0:
        return m.u16(q + 6)
    au, av = m.f32(q + 0x20), m.f32(q + 0x24)
    b, cc = (q + 0x2c, q + 0x38) if tri == 0 else (q + 0x38, q + 0x44)
    bu, bv, cu, cv = m.f32(b), m.f32(b + 4), m.f32(cc), m.f32(cc + 4)
    dv = f(cv - av)
    du = f(cu - au)
    tv = f(((bv - av) * u) + av)
    tu = f(((bu - au) * u) + au)
    tv = f(((dv * v) + tv) * 256.0)
    tu = f(((du * v) + tu) * 256.0)
    idx = ((_ftol(tv) & 0xff) << 8) + (_ftol(tu) & 0xff)
    tex = 0x534330 + 52 * typ
    fmt = m.i16(tex + 0xe)
    if fmt == 0:
        col = m.u16(m.u32(tex + 0x14) + 2 * idx)
    elif fmt == 2:
        col = m.u16(0x52bc20 + 2 * ((typ << 8) + m.read(m.u32(tex + 0x14) + idx, 1)[0]))
    else:
        return 0xffff
    return ((col & 0x7fe0) << 1) | (col & 0x1f)


def spawn_particle(env, x, y, z, vx, vy, vz, size, life, color):
    """0x411350: particle into the first free slot of 0x49cc50 (256 x 0x30); uses 2 random numbers."""
    m = env.mem
    if m.u32(0x4e2cf8) == 0 or m.i32(0x4a3a7c) == 0x100:
        return
    for slot in range(256):
        p = 0x49cc50 + 0x30 * slot
        if m.u16(p) == 0:
            break
    else:
        return
    m.put_u32(0x4a3a7c, m.u32(0x4a3a7c) + 1)
    m.put_u32(0x4ab870, m.u32(0x4ab870) + 1)
    m.write(p, struct.pack('<HH', 1, color & 0xffff))
    m.put_f32(p + 0x2c, f(f(float((env.rand() & 0x1f) - 0xf)) * 0.05))
    r = env.rand() & 0x1f
    m.write(p + 4, struct.pack('<8f', x, y, z, vx, vy, vz, size, life))
    m.put_f32(p + 0x24, life)
    m.put_f32(p + 0x28, f(f(float(r)) * 0.1))
    env.fx('particle', p)                           # 0x43b8d0: replay recorder


def _dust(s, c, env, ctx):
    """0x4374a0..0x437a60: dust/smoke particles behind sliding wheels (s[0xb1..]: last emit point)."""
    u = s.view('<u4')
    i4 = s.view('<i4')
    m = env.mem
    dt = float(ctx.dt)
    R = [float(s[ROT + i]) for i in range(9)]
    g724 = m.u32(0x485724)
    for w in range(4):
        rise = f(f(5.0 - abs(float(s[0x8e])) * -1.2) * 0.5)
        if g724:
            rise = f(rise * 0.7)
        life = f(80.0 / abs(float(s[0x8e]) - -50.0))
        if life < 0.35:
            life = f(0.35)
        poly = int(i4[0xc2 + 4 * w])
        typ = max(m.i16(m.u32(ROAD_POLYS) + POLY_SIZE * poly + 2), 0)
        sf = 0x4d4050 + 24 * typ
        ok = not (m.f32(sf) > s[0x6a]) and u[FLAGS] & (1 << w) and             (w >= 2 or (m.i32(0x4990c0) == 1 and not (u[FLAGS] & 0x400)))
        if ok:
            if not (u[FLAGS] & 0x400):
                color = tex_color(env, poly, float(s[0xc4 + 4 * w]), float(s[0xc5 + 4 * w]),
                                  int(i4[0xc3 + 4 * w])) if g724 == 0 else 0x8410
                rate = f(m.f32(sf + 4) + f(math.sqrt(float(s[0x6a])) * m.f32(sf + 8)))
            else:
                color = 0x8410 if g724 else 0xffff
                rate = 100.0
            ok = rate > 1.0
        if not ok:
            u[FLAGS] = int(u[FLAGS]) & ~(0x40 << w)
            continue
        P = [float(v) for v in s[CORNER + 3 * w:CORNER + 3 * w + 3]]
        hit = c.wheel_hit[w]
        d = [f(hit[i] - P[i]) for i in range(3)]
        sp = f(500.0 / rate)
        dist = f(math.sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])))
        if sp > dist:
            if not (u[FLAGS] & 0x400):
                continue
            t = f(dt + float(s[0xbd + w]))
            s[0xbd + w] = t
            if t < 0.2:
                continue
            if dist < 1.0:
                dist = 1.0
            sp = dist
        s[0xbd + w] = 0.0
        k = f(sp / dist)
        d = [f(v * k) for v in d]
        run = sp
        while True:
            P = [f(d[i] + P[i]) for i in range(3)]
            run = f(run + sp)
            size = f(f(f(float(env.rand() & 0xff)) / 128.0) - 1.0)
            size = f(size - -2.5)
            if g724:
                size = f(size + size)
            lt = f(f(f(float(env.rand() & 0xf)) / 150.0) + life)
            if not (u[FLAGS] & 0x400):
                vz = f(float(s[VEL + 2]) * 5.0)
                vy = f(rise - float(s[VEL + 1]) * -5.0)
                vx = f(float(s[VEL]) * 5.0)
            else:
                vz = f((float(s[VEL + 2]) * 5.0) - R[8] * 10.0)
                vy = f((rise - float(s[VEL + 1]) * -5.0) - R[5] * 10.0)
                vx = f((float(s[VEL]) * 5.0) - R[2] * 10.0)
            spawn_particle(env, P[0], f(P[1] - -2.0), P[2], vx, vy, vz, size, lt, color)
            if not run < dist:
                break
        s[CORNER + 3 * w:CORNER + 3 * w + 3] = P


def _wheel_spin(s, c, env, ctx):
    """0x437a60..0x437c9d: wheel rotation angles s[0x64..0x67] from the distance each
    wheel moved along its (steered) forward axis; driven rear wheels use s[0x69]."""
    u = s.view('<u4')
    R = [float(s[ROT + i]) for i in range(9)]
    W = mat_mul(R, rot_euler(0.0, float(s[0x5f]), 0.0))      # front wheels: steered
    sc = env.mem.f32(0x4c5afc)                                 # 2 pi
    for w in range(4):
        if w >= 2 and ((u[FLAGS] & 0x400) or not (u[FLAGS] & 0xc)):
            a = float(s[WHEEL])
        else:
            base = HALF_TRACK if w < 2 else HALF_TRACK + 3
            x, z = float(s[base]), float(s[base + 2])
            if not (w & 1):
                x = f(-x)
            cn = ctx.corners[w]
            dx = f((((z * R[2]) + (x * R[0])) + float(s[POS])) - cn[0])
            dy = f((((x * R[3]) + (z * R[5])) + float(s[POS + 1])) - cn[1])
            dz = f((((x * R[6]) + (z * R[8])) + float(s[POS + 2])) - cn[2])
            fw = (W[2], W[5], W[8]) if w < 2 else (R[2], R[5], R[8])
            a = f(((dz * fw[2]) + (dy * fw[1])) + (dx * fw[0]))
        a = f(a / float(s[WHEEL_RADIUS]))
        a = f(math.fmod(a, sc) if a >= 0.0 else -math.fmod(-a, sc))
        v = f(a + float(s[0x64 + w]))
        s[0x64 + w] = v
        if v < 0.0:
            s[0x64 + w] = f(sc + v)
        if s[0x64 + w] >= sc:
            s[0x64 + w] = f(float(s[0x64 + w]) - sc)


def track_delta(env, s, x):
    """0x424be0: x minus the car's track distance s[0xc], wrapped into half a lap."""
    lap = env.mem.f32(0x4af530)
    d = f(x - float(s[0xc]))
    if d < -lap * 0.5:
        d = f(d + lap)
    if lap * 0.5 < d:
        d = f(d - lap)
    return d


def _step_tail(s, c, env, ctx):
    """0x437c9d..0x43851f: odometers, stuck timer, speed, acceleration, force feedback."""
    u = s.view('<u4')
    m = env.mem
    dt = float(ctx.dt)
    me = int(s.view('<i4')[0])
    d = [f(float(s[POS + i]) - ctx.pos0[i]) for i in range(3)]
    dist = f(math.sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2])) * 0.1)
    if me == m.i32(0x4ab8c0):
        m.put_f64(0x4ab8a0, dist + m.f64(0x4ab8a0))             # player odometer
    od = s.view('<f8')
    od[0x14] = dist + float(od[0x14])                           # car odometer (double at +0xa0)
    t = f(dt + float(s[0xaf]))
    s[0xaf] = t
    if t > 2.0:
        _stuck_reset(s, c, env)
    else:
        ok = True
        if not (u[FLAGS] & 0xf):
            ry = f(m.f32(m.u32(ROAD_BASE) + ROAD_SIZE * int(s.view('<i4')[0x3b]) + 4) - 10.0)
            if not ry <= s[POS + 1]:
                ok = False                                      # below the road
            if u[FLAGS] & 0x800 and s[ROT + 4] < 0.0:
                ok = False                                      # upside down
        if m.i32(0x4ab894) != 4 and u[FLAGS] & 0x20000 and m.f32(0x4b2d9c) < s[0x105] < m.f32(0x4b2da0):
            # inside the section [0x4b2d50, 0x4b2d68] of the track: not stuck
            if track_delta(env, s, m.f32(0x4b2d50)) < 0.0 and track_delta(env, s, m.f32(0x4b2d68)) > 0.0:
                ok = False
        if ok:
            s[0xaf] = 0.0
    v = [float(s[VEL + i]) for i in range(3)]
    s[0x8e] = f(math.sqrt(((v[0] * v[0]) + (v[1] * v[1])) + (v[2] * v[2])))
    a = [f(v[i] - ctx.vel0[i]) for i in range(3)]
    if dt > 0.0:
        a = [f(x / dt) for x in a]
    s[0x4b:0x4e] = a
    if m.u32(0x4d4ae0) != 0 and me == m.i32(0x4ab8c0):
        for k in (0xab, 0xac):
            if s[k] > 1.0:
                s[k] = 1.0
            if s[k] < -1.0:
                s[k] = -1.0
        g = m.f32(G_DT)
        s[0xab] = f(float(s[0xab]) - g * float(s[0xab]))
        x = f(c.lbc + float(s[0xab]))
        y = f(float(s[0xac]) - g * float(s[0xac]))
        s[0xac] = y
        env.fx('force_feedback', x, y if m.i32(0x4d8168) == 1 else f(c.lc4 + y))
    else:
        s[0xab] = 0.0
        s[0xac] = 0.0


def _stuck_reset(s, c, env):
    """0x425a80 for a stuck car: back on its stored road point (int at +0x43c)."""
    grid_place(s, int(s.view('<i4')[0x10f]), env)


def grid_place(s, idx, env):
    """0x425a80: put the car on road point idx (clamped), 9 units above the road,
    sideways by the lane value minus id/4, and clear the motion, timers and wheel
    state. Also the start grid (0x424c50 places every car on road point count - 4)."""
    m = env.mem
    base = m.u32(ROAD_BASE)
    if base == 0:
        return
    i4, u, i2, b8 = s.view('<i4'), s.view('<u4'), s.view('<i2'), s.view(np.uint8)
    n = m.i32(ROAD_COUNT)
    if idx >= n:
        idx = n - 1
    if idx < 0:
        idx = 0
    i4[0x4] = i4[0x3b] = i4[0x10f] = idx
    i4[0x110] = 0
    i4[0xfd] = -1
    rp = base + ROAD_SIZE * idx
    u[FLAGS] = int(u[FLAGS]) & ~0x400
    s[0xc1] = 1.0
    lane = m.f32(rp + 0x34)
    cid = f(float(i4[0]))
    off = f(lane - cid * (-0.25 if lane < 0.0 else 0.25))
    i4[0x10c] = 0
    s[0x10a] = s[0x10b] = off
    M = [m.f32(rp + 0xc + 4 * k) for k in range(9)]
    p = [f((M[3 * k] * off + m.f32(rp + 4 * k)) - M[3 * k + 1] * -9.0) for k in range(3)]
    s[POS:POS + 3] = p
    s[POS_PREV:POS_PREV + 3] = p
    i4[0xc] = m.i32(rp + 0x30)
    r = float(s[0x1e])
    for k in range(3):
        s[0x102 + k] = f(p[k] - M[3 * k + 2] * r)
    s[ROT:ROT + 9] = M
    s[ROT_PREV:ROT_PREV + 9] = M
    for k in (0x45, 0x46, 0x47, 0xab, 0xac, 0x8e, 0x90, 0x9d, 0x48, 0x49, 0x4a, 0xb0, 0x91, 0x69, 0x68,
              0x6a, 0xaf, 0x5d, 0x5f, 0x5e, 0x100, 0x10e, 0x1, 0x126, 0x6d, 0xae, 0xfa, 0x6f, 0x9f, 0x12a):
        i4[k] = 0
    i2[0x110] = 1
    s[0x89] = 900.0
    i4[0x111] = i4[0x112] = -1
    i4[0x127] = i4[0xc]
    s[0x6c] = s[0x94] = s[0x12b] = s[0x12c] = 1.0
    s[0xb] = 2.0
    s[0x128] = 8.0
    i2[0x1ec] = 0
    b8[0x284:0x289] = 0
    for w in range(4):
        i2[(0x57c + 0x68 * w) // 2] = 0
        i4[0xbd + w] = i4[0x55 + w] = i4[0x64 + w] = 0


def _wheel_ground(s, c, env, w, side, poly, out, R):
    """0x4380ec..0x43851a: wheel w touches road polygon poly at out."""
    u = s.view('<u4')
    i4 = s.view('<i4')
    m = env.mem
    bit = 0x8000 << side
    if u[FLAGS] & bit:
        bump = f(-0.3)
    else:
        typ = m.i16(m.u32(ROAD_POLYS) + POLY_SIZE * poly + 2)
        if typ >= 0:
            sf = G_SURF + 24 * typ
            bump = m.f32(sf)
            s[0x6c] = f(m.f32(sf + 4) + float(s[0x6c]))
            c.n_surf += 1
            s[0x6d] = f(m.f32(sf + 8) + float(s[0x6d]))
        else:
            bump = 0.0
    if bump != 0.0:
        sc = m.f32(0x4c5afc)
        ax = f(math.fmod(out[0] * 0.5, sc))
        az = f(math.fmod(out[2] * 0.4, sc))
        k = f((math.sin(ax) + math.sin(az)) * 0.5)
        k = f(bump * k)
        k = f(bump + k)
        out[0] = f(k * R[1] + out[0])
        out[1] = f(k * R[4] + out[1])
        out[2] = f(k * R[7] + out[2])
    i4[0xc2 + 4 * w] = poly
    s[0xc4 + 4 * w] = f(m.f64(0x4a72f8))
    s[0xc5 + 4 * w] = f(m.f64(0x4a7300))
    i4[0xc3 + 4 * w] = m.i32(G_TRI)
    u[FLAGS] = int(u[FLAGS]) | (1 << w)
    if m.i32(G_ITEM_COUNT) > 0:
        _items(s, c, env, w, bit, out)


ITEMS, ITEM_SIZE, ITEM_SLOTS = 0x4c3998, 0x48, 32
HIT_COUNTS = 0x4b4      # car byte offset: i16 per other car


def _hit_count(env, s, car, other, add):
    """i16 counter at car+0x4b4+2*other (s if car is this car)."""
    me = int(s.view('<i4')[0])
    if car == me:
        i2 = s.view('<i2')
        i2[(HIT_COUNTS >> 1) + other] = (int(i2[(HIT_COUNTS >> 1) + other]) + add + 0x8000) % 0x10000 - 0x8000
    else:
        a = CARS + CAR_SIZE * car + HIT_COUNTS + 2 * other
        env.mem.write(a, struct.pack('<h', (env.mem.i16(a) + add + 0x8000) % 0x10000 - 0x8000))


def _items(s, c, env, w, bit, out):
    """0x4382c1..0x43851a: track items within 16 units of wheel w's contact point.

    Kind 0 is a pick-up (5 s timer s[0x6f], counted in the item or handed to
    0x44c0b0); other kinds are hit once per wheel (flag bit). Both adjust the
    per-car hit counters. Sounds, force feedback and the camera effect are
    not modelled; the HUD message for the camera car is."""
    m = env.mem
    u = s.view('<u4')
    me = int(s.view('<i4')[0])
    left = m.i32(G_ITEM_COUNT)
    for i in range(ITEM_SLOTS):
        it = ITEMS + ITEM_SIZE * i
        kind = m.i16(it)
        if kind < 0:
            continue
        owner = m.i16(it + 4)
        if not (owner == me and not m.f32(it + 0x20) > 1.0):
            dx = f(m.f32(it + 0x14) - out[0])
            dy = f(m.f32(it + 0x18) - out[1])
            dz = f(m.f32(it + 0x1c) - out[2])
            if ((dx * dx) + (dy * dy)) + (dz * dz) < 256.0:
                if kind == 0:
                    if not s[0x6f] > 0.0:
                        s[0x6f] = 5.0
                        if m.u32(it + 8) == 0:
                            m.write(it + 2, struct.pack('<h', (m.i16(it + 2) + 1 + 0x8000) % 0x10000 - 0x8000))
                        else:
                            env.fx('item_effect', m.u32(it + 0xc))     # 0x44c0b0
                        _hit_count(env, s, me, owner, 5)
                        _hit_count(env, s, owner, me, -5)
                        return
                elif not u[FLAGS] & bit:
                    u[FLAGS] = int(u[FLAGS]) | bit
                    if me == m.i32(G_FX_CAR):
                        m.put_f32(0x4ab880, 4.0)                        # 0x422f20: HUD message
                        m.put_u32(0x4ab808, 0x46d7a0)
                    env.fx('item_hit', kind)
                    _hit_count(env, s, me, owner, 10)
                    _hit_count(env, s, owner, me, -15)
        left -= 1
        if left == 0:
            return


def road_lane(env, x, y, z, idx):
    """0x4165e0: lane 0..4 of a point on road segment idx (60 units per lane, 2 = centre)."""
    m = env.mem
    base, n = m.u32(ROAD_BASE), m.i32(ROAD_COUNT)
    a = base + ROAD_SIZE * idx
    b = base + ROAD_SIZE * (idx + 1 if idx + 1 < n else idx + 1 - n)

    def side(p):
        return m.f32(p + 0xc), m.f32(p + 0x18), m.f32(p + 0x24)
    sa, sb = side(a), side(b)
    la = f(((x - m.f32(a)) * sa[0] + (y - m.f32(a + 4)) * sa[1]) + (z - m.f32(a + 8)) * sa[2])
    qa = [f(la * sa[k] + m.f32(a + 4 * k)) for k in range(3)]
    lb = f(((x - m.f32(b)) * sb[0] + (y - m.f32(b + 4)) * sb[1]) + (z - m.f32(b + 8)) * sb[2])
    d = [f((lb * sb[k] + m.f32(b + 4 * k)) - qa[k]) for k in range(3)]
    t = f((((z - qa[2]) * d[2] + (x - qa[0]) * d[0]) + (y - qa[1]) * d[1])
          / ((d[0] * d[0] + d[1] * d[1]) + d[2] * d[2]))
    v = _ftol((1.0 - t) * la + t * lb)
    v = _i32(v + 30 if v > 0 else v - 30)
    q = abs(v) // 60 * (1 if v >= 0 else -1)
    return min(max(q, -2), 2) + 2


def solve3(m):
    """0x4149f0: Cramer's rule on the 3x4 double matrix at 0x4a7290 -> 0x4a72f0/f8/300. 0 ok, -1 singular."""
    g = [m.f64(0x4a7290 + 8 * k) for k in range(12)]
    m00, m01, m02, r0, m10, m11, m12, r1, m20, m21, m22, r2 = g
    l40, l48, l38 = m00 * m11, m20 * m01, m10 * m21
    l30, l20, l10 = m00 * m12, m10 * m22, m20 * m02
    det = (((((m12 * l48) + (m22 * l40)) + (m02 * l38)) - (m21 * l30)) - (m01 * l20)) - (m11 * l10)
    if det == 0.0:
        return -1
    l28, l18, l8 = m00 * r1, m10 * r2, m20 * r0
    m.put_f64(0x4a72f8, (((((((r0 * m11) * m22) + ((r1 * m21) * m02)) + ((r2 * m01) * m12))
                          - ((r0 * m12) * m21)) - ((r1 * m22) * m01)) - ((r2 * m02) * m11)) / det)
    m.put_f64(0x4a7300, ((((((m12 * l8) + (m22 * l28)) + (m02 * l18)) - (r2 * l30)) - (r0 * l20))
                         - (r1 * l10)) / det)
    m.put_f64(0x4a72f0, ((((((r1 * l48) + (r2 * l40)) + (r0 * l38)) - (m21 * l28)) - (m01 * l18))
                         - (m11 * l8)) / det)
    return 0


G_HIT_N = (0x4a7310, 0x4a7318, 0x4a7314)    # hit surface normal x, y, z (f32)
G_HIT_OBJ = 0x4a730c                         # car index of the hit car, else -1
G_TRI = 0x4a7288                             # fan triangle of the hit (mode 1/2)
OBJ_VBUF, ROAD_VERTS, ROAD_POLYS, POLY_SIZE = 0x485710, 0x4b2dd0, 0x4b2d90, 0x4c


def _edges_pass(nv, vert, rec0, a, d):
    """Polygon edge test of the ray a + t*d (vert(i) -> world vertex of record i)."""
    p = [vert(nv - 1)[k] - a[k] for k in range(3)]
    for i in range(nv):
        c = [vert(i)[k] - a[k] for k in range(3)]
        cross = ((((c[2] * p[1]) - (c[1] * p[2])) * d[0]) + (((c[0] * p[2]) - (c[2] * p[0])) * d[1])) \
            + (((c[1] * p[0]) - (c[0] * p[1])) * d[2])
        if cross > 0.0:
            return False
        p = c
    return True


def _clear_tri(m):
    for a in (0x4a72f8, 0x4a7300, 0x4a72f0):
        m.put_f64(a, 0.0)
    m.put_u32(G_TRI, 0)


def terrain_ray(env, a, b, out, road, mode):
    """0x414c80: first polygon hit by the segment a -> b (doubles).

    Tests the meshes of the nearby objects/cars in the contact list first, then the
    road polygons of the lanes the segment spans. Writes the hit point (f32) to
    out, the surface normal to 0x4a7310.., the hit car to 0x4a730c. Returns the
    road polygon index, 0 for an object hit, -1 for no hit. mode 0: any polygon
    hit counts; 1/2: road hits are refined to a fan triangle (0x4149f0), 2 also
    ignores cars, 1 ignores cars with s[0xb] > 0."""
    m = env.mem
    d = (b[0] - a[0], b[1] - a[1], b[2] - a[2])

    def hit_plane(p, n):
        da = ((a[2] - p[2]) * n[2] + (a[0] - p[0]) * n[0]) + (a[1] - p[1]) * n[1]
        db = ((b[0] - p[0]) * n[0] + (b[1] - p[1]) * n[1]) + (b[2] - p[2]) * n[2]
        if not da >= 0.0 or db >= 0.0:
            return None
        return da / (da - db)

    def put_out(t):
        for k in range(3):
            if isinstance(out, list):
                out[k] = f(t * d[k] + a[k])
            else:
                m.put_f32(out + 4 * k, f(t * d[k] + a[k]))

    vbuf = m.u32(OBJ_VBUF)
    for ci in range(m.i32(CONTACT_COUNT)):
        e = CONTACTS + CONTACT_SIZE * ci
        typ = m.i16(e + 0x34)
        if typ < 0:
            car = m.u16(e + 0x36)
            m.put_u32(G_HIT_OBJ, car)
            typ = -typ
            if mode == 2:
                continue
            if mode != 0 and m.f32(CARS + CAR_SIZE * car + 4 * 0xb) > 0.0:
                continue
        else:
            m.put_u32(G_HIT_OBJ, 0xffffffff)
        P = (float(m.f32(e)), float(m.f32(e + 4)), float(m.f32(e + 8)))
        sc = m.f32(e + 0xc)
        M = [m.f32(e + 0x10 + 4 * k) for k in range(9)]
        tr = 0x4af548 + 28 * typ
        vp = m.u32(tr + 0x10)
        for k in range(m.i32(tr)):
            v = vp + 36 * k
            sy = f(sc * m.f32(v + 8))
            sz = f(m.f32(v + 0xc) * sc)
            sx = f(m.f32(v + 4) * sc)
            o = vbuf + 48 * k
            m.put_f32(o + 8, f((((sz * M[5]) + (sx * M[3])) + (sy * M[4])) + P[1]))
            m.put_f32(o + 4, f((((sy * M[1]) + (sz * M[2])) + (M[0] * sx)) + P[0]))
            m.put_f32(o + 0xc, f((((sy * M[7]) + (sz * M[8])) + (sx * M[6])) + P[2]))

        def vert(rec, i):
            o = vbuf + 48 * m.u16(rec + 12 * i)
            return m.f32(o + 4), m.f32(o + 8), m.f32(o + 0xc)
        pp = m.u32(tr + 0x14)
        for pi in range(m.i32(tr + 4)):
            q = pp + POLY_SIZE * pi
            n10, n14, n18 = m.f32(q + 0x10), m.f32(q + 0x14), m.f32(q + 0x18)
            nx = ((n14 * M[1]) + (n18 * M[2])) + (M[0] * n10)
            ny = ((n18 * M[5]) + (n10 * M[3])) + (n14 * M[4])
            nz = ((n14 * M[7]) + (n18 * M[8])) + (n10 * M[6])
            m.put_f32(G_HIT_N[1], f(ny))
            m.put_f32(G_HIT_N[0], f(nx))
            m.put_f32(G_HIT_N[2], f(nz))
            if ((d[2] * nz) + (d[0] * nx)) + (d[1] * ny) >= 0.0:
                continue
            nv, rec = m.i16(q + 2), q + 0x1c
            t = hit_plane(vert(rec, nv - 1), (nx, ny, nz))
            if t is None:
                continue
            put_out(t)
            if _edges_pass(nv, lambda i: vert(rec, i), rec, a, d):
                _clear_tri(m)
                return 0

    # road polygons
    fa = [f(v) for v in a]
    fb = [f(v) for v in b]
    i0 = road_segment(env, fa[0], fa[1], fa[2], road)
    i1 = road_segment(env, fb[0], fb[1], fb[2], road)
    l0 = road_lane(env, fa[0], fa[1], fa[2], i0)
    l1 = road_lane(env, fb[0], fb[1], fb[2], i1)
    lane_lo, lane_hi = min(l0, l1), max(l0, l1)
    n = m.i32(ROAD_COUNT)
    if abs(i1 - i0) > (n >> 1):
        start, cnt = max(i0, i1), min(i0, i1) - max(i0, i1) + n + 1
    else:
        start, cnt = min(i0, i1), max(i0, i1) - min(i0, i1) + 1
    rv, polys = m.u32(ROAD_VERTS), m.u32(ROAD_POLYS)
    m.put_u32(G_HIT_OBJ, 0xffffffff)

    def rvert(rec, i):
        o = rv + 20 * m.u16(rec + 12 * i)
        return m.f32(o), m.f32(o + 4), m.f32(o + 8)
    seg = start
    while True:
        P = m.u32(ROAD_BASE) + ROAD_SIZE * seg
        for lane in range(lane_lo, lane_hi + 1):
            lst = m.u32(P + 0x50 + 4 * lane)
            for k in range(m.u16(lst)):
                pi = m.u16(lst + 2 + 2 * k)
                q = polys + POLY_SIZE * pi
                nx, ny, nz = m.f32(q + 0x10), m.f32(q + 0x14), m.f32(q + 0x18)
                if ((d[2] * nz) + (d[0] * nx)) + (d[1] * ny) >= 0.0:
                    continue
                nv, rec = m.i16(q + 4), q + 0x1c
                t = hit_plane(rvert(rec, nv - 1), (nx, ny, nz))
                if t is None:
                    continue
                m.put_f32(G_HIT_N[0], nx)
                m.put_f32(G_HIT_N[1], ny)
                m.put_f32(G_HIT_N[2], nz)
                put_out(t)
                if not _edges_pass(nv, lambda i: rvert(rec, i), rec, a, d):
                    continue
                if mode == 0:
                    _clear_tri(m)
                    return pi
                # fan triangles V0, Vk+1, Vk+2: solve a + t*d = V0 + u*e1 + v*e2
                v0 = rvert(rec, 0)
                ra = [a[j] - v0[j] for j in range(3)]
                m.put_u32(G_TRI, 0)
                for tri in range(nv - 2):
                    v1, v2 = rvert(rec, tri + 1), rvert(rec, tri + 2)
                    rows = [(v1[j] - v0[j], v2[j] - v0[j], -d[j], ra[j]) for j in range(3)]
                    for j in range(3):
                        for c4 in range(4):
                            m.put_f64(0x4a7290 + 0x20 * j + 8 * c4, rows[j][c4])
                    if solve3(m) == 0:
                        u, v, tt = m.f64(0x4a72f8), m.f64(0x4a7300), m.f64(0x4a72f0)
                        if u >= 0.0 and v >= 0.0 and not (v + u > 1.0) and tt >= 0.0 and not (tt > 1.0):
                            put_out(tt)
                            return pi
                    m.put_u32(G_TRI, tri + 1)
        seg = seg + 1 if seg + 1 < n else seg + 1 - n
        cnt -= 1
        if cnt <= 0:
            return -1


def _contacts(s, c, env):
    """0x4340e2..0x434a59: nearest road point, road segment and the list of nearby objects and cars."""
    u = s.view('<u4')
    m = env.mem
    base, n = m.u32(ROAD_BASE), m.i32(ROAD_COUNT)
    px, pz = float(s[POS]), float(s[POS + 2])

    def dist(i):
        p = base + ROAD_SIZE * i
        dx, dz = f(m.f32(p) - px), f(m.f32(p + 8) - pz)
        return f(dx * dx + dz * dz)
    idx0 = int(s.view('<i4')[0x3b])
    best, bd = -1, dist(idx0)
    # forward, then backward from idx0; after the first miss only 2 more tries
    i, left = idx0, n
    while True:
        i = i + 1 if i + 1 < n else 0
        d = dist(i)
        if d < bd:
            best, bd = i, d
        elif left > 2:
            left = 2
        left -= 1
        if left == 0:
            break
    i, left = idx0, n
    while True:
        i = i - 1 if i > 0 else n - 1
        d = dist(i)
        if d < bd:
            best, bd = i, d
        elif left > 2:
            left = 2
        left -= 1
        if left == 0:
            break
    if best < 0:
        best = idx0
    s.view('<i4')[0x3a] = m.i32(base + ROAD_SIZE * i + 0x30)
    s.view('<i4')[0x3b] = road_segment(env, px, float(s[POS + 1]), pz, best)
    lo = i - 5 if i - 5 >= 0 else i - 5 + n
    hi = i + 5 if i + 5 < n else i + 5 - n
    lo = m.u16(base + ROAD_SIZE * lo + 0x40)
    hi = m.u16(base + ROAD_SIZE * hi + 0x40)
    opt2 = bool(env.options & 2)          # 0x448070(2, 0): option bit test
    cnt = 0
    m.put_u32(CONTACT_COUNT, 0)
    x, y, z = px, float(s[POS + 1]), pz
    reach = f(float(s[0xad]) * 1.5)
    obase, types = m.u32(OBJ_BASE), OBJ_TYPES

    def entry(k):
        return CONTACTS + CONTACT_SIZE * k

    def try_obj(j, need_opt, limit):
        """Returns True when the list is full."""
        nonlocal cnt
        o = obase + OBJ_SIZE * j
        t = m.i16(o + 0x34)
        if t < 0:
            return False
        ta = types + OBJ_TYPE_SIZE * t
        dx, dy, dz = f(m.f32(o) - x), f(m.f32(o + 4) - y), f(m.f32(o + 8) - z)
        rs = f(m.f32(ta) * m.f32(o + 0xc))
        rr = f(reach + rs)
        d2 = f((dx * dx + dy * dy) + dz * dz)
        if not rr * rr > d2:
            return False
        e = entry(cnt)
        if m.i16(ta + 0x12) == 0:
            m.write(e, m.read(o, CONTACT_SIZE))
        else:
            if need_opt and not (opt2 and rs > limit):
                return False
            m.write(e, m.read(o, 12))
            m.write(e + 0x10, m.read(CONTACT_TEMPLATE, 36))
            m.write(e + 0x34, m.read(CONTACT_TYPE, 2))
            m.put_f32(e + 0xc, f(rs / 320.0))
        cnt += 1
        m.put_u32(CONTACT_COUNT, cnt)
        return cnt == CONTACT_MAX

    full = False
    if hi >= lo:
        for j in range(lo, hi + 1):
            if try_obj(j, True, 50.0):
                full = True
                break
    else:
        for j in range(lo, m.i32(OBJ_COUNT)):
            if try_obj(j, True, 10.0):
                full = True
                break
        if not full:
            for j in range(0, hi + 1):
                if try_obj(j, False, 0.0):
                    full = True
                    break
    if not full:
        me = int(s.view('<i4')[0])
        gdt = m.f32(G_DT)
        for j in range(m.i32(CAR_COUNT)):
            if j == me:
                continue
            q = CARS + CAR_SIZE * j
            dx, dy, dz = f(px - m.f32(q + 4 * POS)), f(y - m.f32(q + 4 * POS + 4)), f(pz - m.f32(q + 4 * POS + 8))
            rr = f(m.f32(q + 4 * 0xad) + float(s[0xad]))
            d2 = f((dx * dx + dy * dy) + dz * dz)
            if rr * rr < d2:
                continue
            rad = m.f32(q + 4 * WHEEL_RADIUS)
            up = [m.f32(q + 4 * (ROT + 1 + 3 * k)) for k in range(3)]
            e = entry(cnt)
            if j < me:
                for k in range(3):
                    m.put_f32(e + 4 * k, f(up[k] * rad + m.f32(q + 4 * (POS + k))))
                m.write(e + 0x10, m.read(q + 4 * ROT, 36))
            else:
                # car not yet moved this frame: predict one frame ahead
                for k in range(3):
                    m.put_f32(e + 4 * k, f((up[k] * rad + m.f32(q + 4 * (POS + k)))
                                           - (m.f32(q + 4 * (VEL + k)) * gdt) * -10.0))
                # the engine uses this car's own matrix and spin here, not the other car's
                rot = rot_euler(f(gdt * float(s[0x48])), f(gdt * float(s[0x49])), f(gdt * float(s[0x4a])))
                own = [float(s[ROT + k]) for k in range(9)]
                for k, v in enumerate(mat_mul(own, rot)):
                    m.put_f32(e + 0x10 + 4 * k, v)
            m.write(e + 0xc, m.read(q + 4 * 0x24, 4))
            m.write(e + 0x34, struct.pack('<hh', -m.i16(q + 0x6a), m.i16(q)))
            cnt += 1
            m.put_u32(CONTACT_COUNT, cnt)
            if cnt == CONTACT_MAX:
                break


class Mem:
    """Typed access to engine memory (an x86emu.Memory or anything with read/write)."""
    def __init__(self, m):
        self.m = m

    def f32(self, a):
        return struct.unpack('<f', self.m.read(a, 4))[0]

    def i16(self, a):
        return struct.unpack('<h', self.m.read(a, 2))[0]

    def i32(self, a):
        return struct.unpack('<i', self.m.read(a, 4))[0]

    def u32(self, a):
        return struct.unpack('<I', self.m.read(a, 4))[0]

    def put_f32(self, a, v):
        self.m.write(a, struct.pack('<f', v))

    def u16(self, a):
        return struct.unpack('<H', self.m.read(a, 2))[0]

    def put_u32(self, a, v):
        self.m.write(a, struct.pack('<I', v))

    def read(self, a, n):
        return self.m.read(a, n)

    def write(self, a, d):
        self.m.write(a, d)

    def f64(self, a):
        return struct.unpack('<d', self.m.read(a, 8))[0]

    def put_f64(self, a, v):
        self.m.write(a, struct.pack('<d', v))


def _ground(s, c, env, dt, R):
    """0x43300e..0x433f6d: at least one wheel on the ground."""
    u = s.view('<u4')
    mem = env.mem
    car = int(u[0])
    drv = 0x4c5b88 + car * DRIVER

    # rolling resistance: damp the velocity part perpendicular to the car's up axis
    vx = float(s[VEL])
    n = f(R(1) * vx + R(4) * float(s[VEL + 1]) + R(7) * float(s[VEL + 2]))
    k = f(float(s[0x6d]) * dt)
    py = f(float(s[VEL + 1]) - n * R(4))
    pz = f(float(s[VEL + 2]) - n * R(7))
    s[VEL] = f(float(s[VEL]) - (vx - n * R(1)) * k)
    s[VEL + 1] = f(float(s[VEL + 1]) - k * py)
    s[VEL + 2] = f(float(s[VEL + 2]) - k * pz)

    # 0x5e: rises while the human player's car has no front-wheel contact (bits 0, 1)
    if not (u[FLAGS] & 3) and car == env.player & 0xffffffff:
        s[0x5e] = c.l6c = f(mem.f32(0x4d404c) + float(s[0x5e]))
        if s[0x5e] > 1.0:
            s[0x5e] = 1.0
    else:
        s[0x5e] = 0.0
    if s[0x144] == 0.0:
        s[0x5f] = s[0x5d]                       # steering angle follows the input
    steer = float(s[0x5f])
    if s[0x140] > 0.0:                          # timer 0x140 reverses the steering
        s[0x140] = c.l6c = f(float(s[0x140]) - dt)
        if s[0x140] < 0.0:
            s[0x140] = 0.0
        steer = f(-steer)
    surf = int(u[FLAGS]) & 0x18000
    if surf:                                    # rough ground: the wheel wobbles
        m = f(math.fmod(mem.f32(0x4d4048) * 6.0, mem.f32(0x4c5afc)))
        w = f((math.sin(m) + math.cos(py + py)) * 0.01)
        if surf == 0x8000:
            steer = f(steer - abs(w))
        elif surf == 0x10000:
            steer = f(abs(w) + steer)
        else:
            steer = f(steer + w)

    # direction the front wheels roll in (world), and 1/turning radius
    if steer != 0.0 and s[0x5e] <= 0.5:
        rr = f(math.cos(steer) * (float(s[Z_FRONT]) - float(s[Z_REAR])) / math.sin(steer))
        rr = f(rr * 0.1)
        zr = f(-float(s[Z_REAR]) * 0.1)
        d = f(math.sqrt(rr * rr + zr * zr))
        if rr < 0.0:
            d = f(-d)
        rr = f(rr / d)
        zr = f(zr / d)
        c.inv_r = f(1.0 / d)
        c.fwd = (f(rr * R(2) + zr * R(0)), f(zr * R(3) + rr * R(5)), f(zr * R(6) + rr * R(8)))
    else:
        c.inv_r = 0.0
        c.fwd = (f32(R(2)), f32(R(5)), f32(R(8)))
    fx, fy, fz = (float(x) for x in c.fwd)

    # brakes
    vx, vy, vz = float(s[VEL]), float(s[VEL + 1]), float(s[VEL + 2])
    if not (u[FLAGS] & 0x20000):
        p = f(float(s[0x147]) - 0.5)
        bk = f(float(s[0x8b]) * float(s[0x9a]) * dt)
        if p < 0.0:
            p = 0.0
        if p > 0.5:
            p = 0.5
        bk = f((1.0 - p * 1.95) * bk)
    else:
        bk = f(float(s[0x99]) * 0.5)
    if s[0x144] > 0.0:
        bk = f(float(s[0x99]) * 0.5)
    if s[0x142] > 0.0:
        s[0x142] = c.l6c = f(float(s[0x142]) - dt)
        if s[0x142] < 0.0:
            s[0x142] = 0.0
        bk = f(bk * 0.1)
    vf = f(R(8) * float(s[VEL + 2]) + R(2) * float(s[VEL]) + R(5) * float(s[VEL + 1]))
    if vf < 0.0:
        bk = f(-bk)
    if not (abs(vf) > abs(bk)):
        bk = vf
    acc = f(c.acc - bk / dt * -0.05)
    vx = f(vx - bk * R(2))
    vy = f(vy - bk * R(5))
    vz = f(vz - bk * R(8))
    if acc > 1.0:
        acc = 1.0
    if acc < -1.0:
        acc = -1.0
    acc = f(acc * dt)
    c.acc = acc
    s[0x48] = f(acc + float(s[0x48]))           # pitch rate from braking / driving
    s[0x147] = f(float(s[0x147]) - bk * vf * -0.00015 / float(s[0x99]))   # brake heat

    # yaw rate the front wheels ask for, minus the lateral slide
    vn = f(fz * vz + fy * vy + fx * vx)
    px, py, pz = f(fx * vn), f(fy * vn), f(fz * vn)
    yaw = f(c.inv_r * vn)
    cx = f(fz * R(4) - fy * R(7))
    cy = f(fx * R(7) - fz * R(1))
    cz = f(fy * R(1) - fx * R(4))
    lat = f(float(s[VEL]) * cx + float(s[VEL + 1]) * cy + float(s[VEL + 2]) * cz)
    lat = f(float(s[0x6b]) * lat)
    if abs(lat) > 0.01:
        yaw = f(f(-lat * 1.5) + yaw)

    # where the velocity would point after turning by yaw*dt: target velocity
    T = mat_mul([s[ROT + i] for i in range(9)], rot_euler(0.0, f(dt * yaw), 0.0))
    ex = f(pz * R(6) + py * R(3) + px * R(0))
    ey = f(py * R(4) + px * R(1) + pz * R(7))
    ez = f(py * R(5) + px * R(2) + pz * R(8))
    nx = f(T[2] * ez + T[1] * ey + T[0] * ex)
    ny = f(T[5] * ez + T[4] * ey + T[3] * ex)
    nz = f(T[8] * ez + T[7] * ey + T[6] * ex)
    c.wheel_rot = mat_mul([s[ROT + i] for i in range(9)], rot_euler(0.0, float(s[0x5f]), 0.0))

    # velocity change needed (without the up component) and the yaw-rate change
    dx = f(nx - float(s[VEL]))
    dz = f(nz - float(s[VEL + 2]))
    dy = f(ny - float(s[VEL + 1]))
    dn = f(R(1) * dx + R(7) * dz + R(4) * dy)
    dx = f(dx - R(1) * dn)
    dy = f(dy - R(4) * dn)
    dz = f(dz - R(7) * dn)
    dyaw = f(yaw - float(s[0x49]))
    dl = f(math.sqrt(dx * dx + dy * dy + dz * dz))
    mem.put_f32(0x4ab82c, f(dl / dt))

    # tyre grip: how much of the change the tyres can deliver this step
    if mem.i16(drv + 0x8a) == 1:
        k = k2 = 1.0
    else:
        if s[0x6b] >= 0.01:
            slip = f((abs(dyaw) * float(s[0x62]) + dl) / dt - -160.0)
        else:
            slip = f((abs(dyaw) * float(s[0x62]) + dl) / dt)
        if dl > 0.0:
            cl = f(dy / dl * R(3) + dz / dl * R(6) + dx / dl * R(0))
            cl = f(cl * cl)                     # share of the change that is sideways
        else:
            cl = 1.0
        gr = f((1.0 - cl) * float(s[0x99]) + float(s[0x61]) * cl)
        gr = f(float(s[0x6c]) * gr)
        if car != env.player & 0xffffffff and u[0x10c] != 0:
            gr = f(gr * 1.5)
        if mem.i16(drv + 0x92) == 1:
            gr = f(gr + gr)
        gr = f((1.0 - (1.0 - 500.0 / (float(s[0x6a]) - -500.0)) * -0.2) * gr)
        k = f(gr / slip) if slip > 1.0 else 1.0
        if k > 1.0:
            k = 1.0
        s[0x6a] = slip
        k2 = k if s[0x6b] < 0.01 else f(k * 0.5)
    c.k = k
    gx, gy, gz = f(dx * k), f(dy * k), f(dz * k)
    ex, ey, ez = f(dx - gx), f(dy - gy), f(dz - gz)
    s[0x49] = f(dyaw * k2 + float(s[0x49]))
    s[VEL] = f(gx + float(s[VEL]))
    s[VEL + 1] = f(gy + float(s[VEL + 1]))
    s[VEL + 2] = f(gz + float(s[VEL + 2]))
    skid = f(math.sqrt(ex * ex + ey * ey + ez * ez) / dt)
    if env.g485724 == 0 and mem.i16(drv) != 0:
        skid = f(skid * 5.0)
    s[0x146] = f(float(s[0x146]) - skid * dt * float(s[0x6c]) * -0.0007 / float(s[0x61]))   # tyre wear
    mem.put_f32(0x4ab820, f(math.sqrt(gx * gx + gy * gy + gz * gz) / dt))
    if s[0x5e] < 0.2:
        q = f(c.wheel_rot[8] * float(s[VEL + 2]) + c.wheel_rot[5] * float(s[VEL + 1])
              + c.wheel_rot[2] * float(s[VEL]))
        if q < 0.0:
            q = f(-q)
        q = f(c.inv_r * q * 6.0)
        q = f(q / math.sqrt(float(s[0x61])))
        c.lbc = f(q * float(s[0x6c]) * k * k)
    side = f(R(3) * gy + R(6) * gz + R(0) * gx)
    roll = c.l6c = f(side / mem.f32(0x4ab848) * -0.04)
    x0 = dt * side
    s[0x49] = f(float(s[0x49]) - x0 * (-1.4 if s[0xb0] < 0.0 else 0.56))
    s[0x4a] = f(roll + float(s[0x4a]))
    if s[0x5e] < 0.2:
        c.lbc = f(c.lbc - (1.0 - k * k) * float(s[0x49]) * float(s[0x6c]) * 0.5)
