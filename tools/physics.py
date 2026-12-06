# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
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
    def __init__(self, scale=1.0, options=0, player=-1, drv_auto=0, drv_double=0, g485724=0, seed=0):
        self.scale = scale              # f32 at 0x4c5afc, world scale
        self.options = options          # u32 at 0x4d3e3c, option bits
        self.player = player            # i32 at 0x4ab8c0, index of the human car (-1 = none)
        self.drv_auto = drv_auto        # i16 at 0x4c5b88 + car*372
        self.drv_double = drv_double    # i16 at 0x4c5c1a + car*372: 1 doubles the traction limit
        self.g485724 = g485724
        self.seed = seed                # u32 at 0x46e384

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
