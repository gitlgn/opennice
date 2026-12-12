# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Race logic and driver AI between two physics steps (race function 0x41e710).

Per frame, after every car's physics step (after_physics):
    road point 0x4169d0 -> car +0xec, offset across the road 0x4167f0 -> +0x414,
    laps and timers 0x426ee0(car), ranking and catch-up 0x427520(), then the pit
    stop logic 0x4290f0 per car (not in mode 4);
then at the start of the next frame (before_physics; frame time dt in 0x4d404c and
0x4d4650, race time 0x4d4048 += dt):
    start countdown / finish clock (0x422bd9, 0x422d0e), item power timers 0x41f9e7,
    slipstream 0x43a060, road-relative extents 0x428ee0, the mode-4 rivalry every
    0.5 s, then per car: clear start flag 0x40000, the driver AI 0x429570 (speed plan
    0x42ba30, brake distance 0x429490, pit lane states 1-5, traffic, overtaking,
    lane choice and steering, pedals) or, for the player, nothing yet (0x428340).

Before the first frame: race_setup (0x423080 up to the level load: the menu's options
block 0x4d3e14 into the race globals) and session_start (0x41e710..0x41edc1, offline
game).

Not ported: the loop's keys, pause, replay, network (with it the other physics step
0x438700, flag 0x80000: remote cars from received state packets), HUD and camera, the
player's controls 0x428340 and the item fire routine 0x442b50 (item_fire raises
when a slot would fire; with items off every slot is empty). The computer drivers'
item use 0x42c0f0 is ported (ai_items). Items (option 0x40): item_frame 0x443fa0, item_use
0x443ef0 and effect_spawn 0x447050 are ported; the object pools they feed are not
(frame_tail raises when one is in use). The frame's tail also ages the physics step's
dust particles and sparks (dust_frame 0x411460, spark_frame 0x411020).

Each routine works on engine memory (physics.Mem) like the original.
"""
import decimal
import math
import struct

import numpy as np

import physics as ph

f = ph.f
CARS, CAR_SIZE, CAR_COUNT = ph.CARS, ph.CAR_SIZE, ph.CAR_COUNT
ROAD_BASE, ROAD_COUNT, ROAD_SIZE = ph.ROAD_BASE, ph.ROAD_COUNT, ph.ROAD_SIZE


def _car(c):
    return CARS + CAR_SIZE * c


def road_offset(m, x, y, z, idx):
    """0x4167f0: signed distance across the road of point (x, y, z) on segment idx:
    the lateral coordinates against road points idx and idx + 1, blended by where the
    point lies between the two points' cross-road lines."""
    n = m.i32(ROAD_COUNT)
    j = idx + 1
    if j >= n:
        j -= n
    base = m.u32(ROAD_BASE)
    a, b = base + ROAD_SIZE * idx, base + ROAD_SIZE * j
    P = [m.f32(a + 4 * k) for k in range(3)]
    A = [m.f32(a + 0xc), m.f32(a + 0x18), m.f32(a + 0x24)]      # lateral axis of point idx
    d0 = f(((x - P[0]) * A[0] + (y - P[1]) * A[1]) + (z - P[2]) * A[2])
    Ax, Ay, Az = f(d0 * A[0] + P[0]), f(d0 * A[1] + P[1]), f(d0 * A[2] + P[2])
    Q = [m.f32(b + 4 * k) for k in range(3)]
    B = [m.f32(b + 0xc), m.f32(b + 0x18), m.f32(b + 0x24)]
    d1 = f(((x - Q[0]) * B[0] + (y - Q[1]) * B[1]) + (z - Q[2]) * B[2])
    Dx = f((d1 * B[0] + Q[0]) - Ax)
    Dy = f((d1 * B[1] + Q[1]) - Ay)
    Dz = f((d1 * B[2] + Q[2]) - Az)
    t = f(ph._div(((z - Az) * Dz + (x - Ax) * Dx) + (y - Ay) * Dy, (Dx * Dx + Dy * Dy) + Dz * Dz))
    return f((1.0 - t) * d0 + t * d1)


def slipstream(m):
    """0x43a060: car +0x250 = 1 minus the slipstream of the best car ahead (in front
    within 100 units scaled by its speed / 5, and not too far to the side)."""
    n = m.i32(CAR_COUNT)
    for c in range(n):
        a = _car(c)
        px, py, pz = m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4)
        m.put_f32(a + 0x250, 1.0)
        R = [m.f32(a + 0xf0 + 4 * k) for k in range(9)]
        for o in range(n):
            if o == c:
                continue
            b = _car(o)
            dy = f(m.f32(b + 0xb0) - py)
            dz = f(m.f32(b + 0xb4) - pz)
            dx = f(m.f32(b + 0xac) - px)
            side = R[0] * dx
            fwd = f((R[8] * dz + R[5] * dy) + R[2] * dx)
            side = f((side + R[6] * dz) + R[3] * dy)
            if fwd < 0.0:
                continue
            fwd = f(ph._div(fwd, m.f32(b + 0x238) / 5.0))
            if fwd > 100.0:
                continue
            if side < 0.0:
                side = f(-side)
            side = f(ph._div(side * 20.0, fwd + 20.0))
            if side > 2.0:
                continue
            side = f(2.0 - side * 0.1)
            if side > 1.0:
                side = 1.0
            k = f((1.0 - fwd / 100.0) * side)
            k = f(k + k)
            if k > 1.0:
                k = 1.0
            k = f(1.0 - k)
            if k < m.f32(a + 0x250):
                m.put_f32(a + 0x250, k)


def road_extents(m):
    """0x428ee0: the car body's corners (x, z of the box at +0x378) in road axes:
    +0x418 widest |lateral|, +0x41c / +0x420 front / rear along the road (+10 / -3),
    +0x424 half the lateral speed."""
    base = m.u32(ROAD_BASE)
    for c in range(m.i32(CAR_COUNT)):
        a = _car(c)
        rp = base + ROAD_SIZE * m.i32(a + 0xec)
        M0, M2, M3, M5, M6, M8 = (m.f32(rp + o) for o in (0xc, 0x14, 0x18, 0x20, 0x24, 0x2c))
        R0, R2, R3, R5, R6, R8 = (m.f32(a + o) for o in (0xf0, 0xf8, 0xfc, 0x104, 0x108, 0x110))
        wide = hi = lo = 0.0
        for e in range(8):
            cx, cz = m.f32(a + 0x378 + 12 * e), m.f32(a + 0x380 + 12 * e)
            p = f(cx * R3 + cz * R5)
            q = f(cz * R2 + cx * R0)
            r = f(cx * R6 + cz * R8)
            v = f(abs((p * M3 + r * M6) + q * M0))
            if e == 0 or v > wide:
                wide = v
            v = f((r * M8 + p * M5) + q * M2)
            if e == 0:
                hi = lo = v
            else:
                if v > hi:
                    hi = v
                if v < lo:
                    lo = v
        vx, vy, vz = m.f32(a + 0x114), m.f32(a + 0x118), m.f32(a + 0x11c)
        lat = f((vx * M0 + vy * M3) + vz * M6)
        m.put_f32(a + 0x418, wide)
        m.put_f32(a + 0x41c, f(hi + 10.0))
        m.put_f32(a + 0x420, f(lo - 3.0))
        m.put_f32(a + 0x424, f(lat * 0.5))


def _road_param(m, x, y, z, a, b):
    """Shared part of 0x4167f0 / 0x416420: lateral coordinates d0, d1 of the point
    against road points a and b (addresses) and the blend t between their lines."""
    P = [m.f32(a + 4 * k) for k in range(3)]
    A = [m.f32(a + 0xc), m.f32(a + 0x18), m.f32(a + 0x24)]
    d0 = f(((x - P[0]) * A[0] + (y - P[1]) * A[1]) + (z - P[2]) * A[2])
    Ax, Ay, Az = f(d0 * A[0] + P[0]), f(d0 * A[1] + P[1]), f(d0 * A[2] + P[2])
    Q = [m.f32(b + 4 * k) for k in range(3)]
    B = [m.f32(b + 0xc), m.f32(b + 0x18), m.f32(b + 0x24)]
    d1 = f(((x - Q[0]) * B[0] + (y - Q[1]) * B[1]) + (z - Q[2]) * B[2])
    Dx = f((d1 * B[0] + Q[0]) - Ax)
    Dy = f((d1 * B[1] + Q[1]) - Ay)
    Dz = f((d1 * B[2] + Q[2]) - Az)
    t = f(ph._div(((z - Az) * Dz + (x - Ax) * Dx) + (y - Ay) * Dy, (Dx * Dx + Dy * Dy) + Dz * Dz))
    return d0, d1, t


def road_distance(m, x, y, z, idx):
    """0x416420: distance along the lap of point (x, y, z) on segment idx (road point
    +0x30 interpolated; the next point is idx + 1 without wrap-around)."""
    a = m.u32(ROAD_BASE) + ROAD_SIZE * idx
    _, _, t = _road_param(m, x, y, z, a, a + ROAD_SIZE)
    s0 = m.f32(a + 0x30)
    return (m.f32(a + ROAD_SIZE + 0x30) - s0) * t + s0


G_DT, G_DT2, G_TIME = 0x4d404c, 0x4d4650, 0x4d4048     # physics dt, frame dt, race time
G_PLAYER, G_MODE, G_LAPS = 0x4ab8c0, 0x4ab894, 0x4ab818
G_FINISHED, G_WRECKED, G_END = 0x4ab86c, 0x4ab8b8, 0x4ab814   # finished cars, wrecked cars (flag 0x20000), countdown / end clock
G_LAP_LEN = 0x4af530
DRIVERS, DRIVER_SIZE = 0x4c5b2c, 372
FL = 0xa8                                               # car state flags (u32)


def lap_update(m, c):
    """0x426ee0: timers, lap time, ground-contact road point, lap counting on crossing
    the start line (lap +0x8, best lap +0xc, finish order), distance along the lap
    +0x30 and race distance +0x28."""
    a = _car(c)
    D = DRIVERS + DRIVER_SIZE * c
    dt, dt2 = m.f32(G_DT), m.f32(G_DT2)
    n = m.i32(CAR_COUNT)
    if c == m.i32(G_PLAYER) and not m.u32(a + FL) & 0x41000 and m.i32(G_MODE) == 0:
        pos = m.i32(a + 0x14)
        if pos >= n - m.i32(G_WRECKED):
            gap = 0.0
            for o in range(n):
                if m.i32(_car(o) + 0x14) == pos - 1:
                    gap = f(m.f32(_car(o) + 0x28) - m.f32(a + 0x28))
            if gap > 200.0:
                m.put_f32(a + 0x54, f(dt + m.f32(a + 0x54)))
        if pos < 4 and m.f32(G_TIME) > 20.0:
            k = f(float(pos - 1))
            k = f(k / 2.0 + 1.0)
            m.put_f32(a + 0x58, f(dt / k + m.f32(a + 0x58)))
    if m.f32(a + 0x2c) > 0.0:
        v = f(m.f32(a + 0x2c) - dt2)
        m.put_f32(a + 0x2c, v)
        if not v > 0.0:
            m.put_u32(a + 0x2c, 0x3dcccccd if m.u32(a + FL) & 0x4000 else 0)
    for o in (0x38, 0x40):
        if m.f32(a + o) > 0.0:
            v = f(m.f32(a + o) - dt)
            m.put_f32(a + o, 0.0 if v < 0.0 else v)
    mode = m.i32(G_MODE)
    if mode == 4 and not m.u32(a + FL) & 0x20000:
        m.put_u32(a + 0x4c, m.u32(G_TIME))
    if c == m.i32(0x4ab88c):
        if m.i32(a + 0x14) == 1:
            m.put_u32(a + 0x48, 0)
        elif not m.u32(a + FL) & 0x1000:
            v = f(dt + m.f32(a + 0x48))
            m.put_f32(a + 0x48, v)
            if not v < 30.0:
                m.put_f32(a + 0x48, 30.0)
                m.put_u32(a + FL, m.u32(a + FL) | 0x1000)
                m.put_u32(G_PLAYER, 0xffffffff)
                if c == m.i32(0x4af498):
                    m.put_u32(0x4990c0, 1)
                m.put_f32(G_END, f(m.f32(G_END) + dt2))
    if (m.u32(0x4ab868) != 0 and m.i32(a + 0xc) > 0 and not m.u32(a + FL) & 0x1000
            and not m.f32(a + 0x3ec) > 0.0):
        m.put_f32(a + 0x44, f(m.f32(a + 0x44) - dt2))
    fl = m.u32(a + FL)
    if mode == 5:
        add = not (fl & 0x40000 and m.f32(G_END) < 0.0)
    else:
        add = not fl & 0x40000
    if add:
        m.put_f32(a + 0x20, f(dt2 + m.f32(a + 0x20)))
    w = m.u32(a + FL) & 0xf
    if w == 0xf:
        if m.f32(a + 0x440) > 0.8:
            m.put_u32(a + 0x43c, m.u32(a + 0xec))
        else:
            m.put_f32(a + 0x440, f(dt + m.f32(a + 0x440)))
    elif w == 0:
        m.put_u32(a + 0x440, 0)

    # start line: road index jumped by more than half the road
    idx = m.i32(a + 0xec)
    delta = ph._i32(m.i32(a + 0x10) - idx)
    m.put_u32(a + 0x10, idx & 0xffffffff)
    half = int(m.i32(ROAD_COUNT) / 2)
    if delta < 0:
        if delta < -half and m.i32(a + 8) == m.i32(a + 0xc):
            m.put_u32(a + 8, (m.i32(a + 8) - 1) & 0xffffffff)
    elif delta > half:
        m.put_u32(a + 0x43c, idx & 0xffffffff)
        lap = m.i32(a + 8) + 1
        m.put_u32(a + 8, lap & 0xffffffff)
        if lap > m.i32(a + 0xc):
            m.put_u32(a + 0xc, lap & 0xffffffff)
            _new_lap(m, c, a, D, lap, n, dt2)
    m.put_f32(a + 0x30, f(road_distance(m, m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4), idx)))
    m.put_f32(a + 0x28, f(f(float(m.i32(a + 8))) * m.f32(G_LAP_LEN) + m.f32(a + 0x30)))


def _new_lap(m, c, a, D, lap, n, dt2):
    """0x427262..0x4274bc: first crossing into a new lap."""
    tb = m.f32(0x4ab874)                    # time bonus per lap (arcade)
    if lap <= m.i32(G_LAPS) and m.u32(0x4ab84c) == 0:
        if lap == 1:
            v = tb + 2.0
        elif m.f32(a + 0x44) < 0.0:
            v = tb + m.f32(a + 0x44)
        elif lap == 2:
            v = (f(tb + 2.0) - m.f32(a + 0x20)) + tb
        else:
            v = (tb - m.f32(a + 0x20)) + tb
        m.put_f32(a + 0x44, f(v))
    if lap > 1:
        lt = m.f32(a + 0x20)
        if m.f32(D + 0x158) == 0.0 or lt < m.f32(D + 0x158):
            m.put_u32(D + 0x158, m.u32(a + 0x20))
        best = m.f32(D + 0x158)
        if m.f32(0x4d3e48) > 0.0 and best < m.f32(0x4d3e48):
            m.put_u32(0x4d3e48, m.u32(D + 0x158))
            m.put_u32(0x4d3e4c, m.u32(D + 0x158))
            # network games also send the record (0x44c910); not modelled
        pts = (m.i16(D + 0x160) + (n - m.i32(a + 0x14)) + 1) & 0xffff
        m.write(D + 0x160, pts.to_bytes(2, 'little'))
        m.put_u32(a + 0x24, m.u32(a + 0x20))
        m.put_f32(a + 0x40, 5.0)
        m.put_f32(a + 0x38, 5.0)
        m.put_f32(a + 0x34, f(ph._div(f(m.f64(a + 0xa0) - m.f32(a + 0x3c)), lt)))
    m.put_f32(a + 0x3c, f(m.f64(a + 0xa0)))
    m.put_f32(D + 0x15c, f(m.f32(D + 0x15c) + m.f32(a + 0x20)))
    m.put_u32(a + 0x20, 0)
    # replay recording (0x4ba188 == 2) logs the lap through 0x43bf40; not modelled
    if m.i32(a + 0xc) > m.i32(G_LAPS) or m.u32(0x4ab84c) != 0:
        if m.u32(0x4ab89c) == 0:
            if c == m.i32(0x4af498):
                m.put_u32(0x4990c0, 1)
            fl = m.u32(a + FL)
            if not fl & 0x1000:
                m.put_u32(a + FL, fl | 0x1000)
                k = m.i32(G_FINISHED)
                m.write(a + 0x50, (k & 0xffff).to_bytes(2, 'little'))
                m.put_u32(G_FINISHED, (k + 1) & 0xffffffff)
            if c == m.i32(G_PLAYER):
                m.put_u32(G_PLAYER, 0xffffffff)
                m.put_f32(G_END, f(m.f32(G_END) + dt2))
            if m.f32(G_END) == 0.0 and m.i32(G_FINISHED) >= n:
                m.put_f32(G_END, f(m.f32(G_END) + dt2))


G_CATCHUP = 0x4ab878                                    # catch-up speed for the AI (m/s)
G_OPTIONS = 0x4d3e3c


def _sort_desc(e):
    """0x413a70: insertion sort of [key, car] entries, largest key first (a key moves
    in front of equal keys once it has to move at all)."""
    for i in range(1, len(e)):
        k = e[i]
        if e[i - 1][0] >= k[0]:
            continue
        j = i
        while j > 0 and e[j - 1][0] <= k[0]:
            e[j] = e[j - 1]
            j -= 1
        e[j] = k


def ranking(m):
    """0x427520: race positions +0x14 by race distance +0x28 (finished cars keep theirs),
    then the catch-up speed 0x4ab878 when the player is last and far behind."""
    if m.u32(0x4ba188):                                 # replay: 1 or 2 cars
        count = 1 if m.u32(0x4c01d8) else 2
    else:
        count = m.i32(CAR_COUNT)
    if count == 1:
        m.put_u32(CARS + 0x14, 1)
        return
    taken = [0] * 8
    e = []
    for c in range(count):
        a = _car(c)
        if m.u32(a + FL) & 0x1000:
            p = m.i32(a + 0x14) - 1
            if 0 <= p < 8:
                taken[p] = 1
        else:
            e.append([ph._ftol(m.f32(a + 0x28) * 10.0), c])
    if not e:
        return
    _sort_desc(e)
    p = 0
    for key, c in e:                                    # next free place after the last one given
        while p < 8 and taken[p]:
            p += 1
        p += 1
        m.put_u32(_car(c) + 0x14, p)
    m.put_u32(G_CATCHUP, 0)
    pl, n = m.i32(G_PLAYER), m.i32(CAR_COUNT)
    if pl < 0 or n <= 1 or not m.u32(G_OPTIONS) & 0x2000 or m.i32(G_MODE) in (4, 5):
        return
    if m.i32(_car(pl) + 0x14) != n:
        return
    own = m.f32(_car(pl) + 0x28)
    gap = 1e6
    for c in range(n):
        if c != pl:
            d = f(m.f32(_car(c) + 0x28) - own)
            if not d >= gap:                        # x87: NaN replaces the minimum
                gap = d
    if not gap > 600.0:
        return
    t = f(f(gap - 600.0) / 900.0)
    if t > 1.0:
        t = 1.0
    m.put_f32(G_CATCHUP, f(f(200.0 - t * 160.0) / 3.6))


G_PIT_FROM, G_PIT_TO = 0x4b2d5c, 0x4b2d60               # repair area: distances along the lap
G_PIT_RIGHT, G_PIT_LEFT = 0x4b2da4, 0x4b2d9c            # and its edges across the road
G_MSG_TIME, G_MSG = 0x4ab880, 0x4ab808                  # HUD message (0x422f20)


def _track_delta(m, a, x):
    """0x424be0 on engine memory: x minus the car's lap distance +0x30, wrapped."""
    lap = m.f32(G_LAP_LEN)
    d = f(x - m.f32(a + 0x30))
    if -lap * 0.5 > d:
        d = f(d + lap)
    if not lap * 0.5 >= d:
        d = f(d - lap)
    return d


def pit_stop(m, c):
    """0x4290f0: a car standing (|forward speed| < 0.3) in the pit lane counts a pit
    stop (+0x18, +0x1c), clears the damage flags after 2 s (+0x3ec) and moves the
    wear values +0x514.. back towards 0.3 (into +0x544..); elsewhere the pit timer resets."""
    a = _car(c)
    R = [m.f32(a + o) for o in (0xf8, 0x104, 0x110)]
    V = [m.f32(a + o) for o in (0x114, 0x118, 0x11c)]
    speed = f(abs((R[0] * V[0] + R[1] * V[1]) + R[2] * V[2]))
    r1 = _track_delta(m, a, m.f32(G_PIT_FROM))
    r2 = _track_delta(m, a, m.f32(G_PIT_TO))
    side = m.f32(a + 0x414)
    if (r1 > 0.0 or not r2 >= 0.0 or side >= m.f32(G_PIT_RIGHT) or not side > m.f32(G_PIT_LEFT)
            or speed >= 0.3):
        m.put_u32(a + 0x3ec, 0)
        m.put_u32(a + 0x1c, 0)
        return
    if m.u32(a + 0x1c) == 0:
        m.put_u32(a + 0x1c, 1)
        m.put_u32(a + 0x18, (m.u32(a + 0x18) + 1) & 0xffffffff)
    t = f(m.f32(G_DT) + m.f32(a + 0x3ec))
    m.put_f32(a + 0x3ec, t)
    fl = m.u32(a + FL)
    if t > 2.0 and fl & 0x18000:
        m.put_u32(a + FL, fl & 0xfffe7fff)
        if m.u32(a) == m.u32(0x4af498):
            m.put_f32(G_MSG_TIME, 4.0)
            m.put_u32(G_MSG, 0x46d950)
    for src, dst, k in ((0x514, 0x544, 0.1), (0x530, 0x560, 0.1), (0x51c, 0x54c, 0.1),
                        (0x518, 0x548, 0.1), (0x534, 0x564, 0.1), (0x524, 0x554, 0.08)):
        x = f(m.f32(a + src) - 0.3)
        if not x > 0.0:
            if src == 0x524:
                return
            continue
        x = f((x * m.f32(G_DT)) * k)
        m.put_f32(a + src, f(m.f32(a + src) - x))
        m.put_f32(a + dst, f(x + m.f32(a + dst)))


# ---------------------------------------------------------------- driver AI helpers
G_GRIP = 0x4af528                                       # track grip factor
SEED = 0x46e384


def _rand(m):
    """0x4481a0 on the seed in memory (same generator as the car set-up)."""
    s = (m.u32(SEED) * 0xcba9) & 0xffffffff
    m.put_u32(SEED, s)
    return (ph._i32(s) >> 8) & 0x7fff


def _sqrt(x):
    """x87 fsqrt: a negative operand gives the indefinite NaN."""
    return math.sqrt(x) if x >= 0.0 else (x if x != x else -math.nan)


def _irem(a, b):
    """idiv remainder (sign of the dividend)."""
    r = abs(a) % abs(b)
    return -r if a < 0 else r


def brake_distance(m, a, v):
    """0x429490: distance the car at a needs to slow from its speed +0x238 to v."""
    k = f(m.f32(a + 0x51c) - 0.5)
    g = f(m.f32(a + 0x264) * m.f32(a + 0x1b0))
    if not k >= 0.0:
        k = 0.0
    if k > 0.5:
        k = 0.5
    k = f((1.0 - k * 1.95) * g)
    dec = f(k - (m.f32(a + 0x24c) * m.f32(a + 0x238)) * -0.5)
    t = f(ph._div(m.f32(a + 0x238) - v, dec) - -0.1)
    return f(((v + m.f32(a + 0x238)) * t) * 0.5)


def speed_plan(m, a):
    """0x42ba30: target speed +0x3fc from the road ahead: each road point's speed
    limit (+0x44 curve factor, +0x48 cap) against the braking distance to it; +0x3e8
    clear when the car should not accelerate; +0x4a8..+0x4b0 a random driver mood
    picked on fast straights."""
    grip = m.f32(G_GRIP)
    sq = f(_sqrt(m.f32(a + 0x1b0) * grip))
    m.put_u32(a + 0x3fc, m.u32(a + 0x238))
    n, base = m.i32(ROAD_COUNT), m.u32(ROAD_BASE)
    i = m.i32(a + 0xec) + 1
    if not i < n:
        i -= n
    p = base + ROAD_SIZE * i
    s0 = m.f32(p + 0x30)
    if m.u32(a + 0x430):
        w = f(m.f32(p + 0x34) - m.f32(a + 0x414))
        if not w >= 0.0:
            w = f(-w)
        k = m.f32(p + 0x44)
        if not k >= 1.0:
            k = 1000.0
        k = f(ph._div(1.5, k) * w)
        w = f(ph._div(20.0, k - -10.0))
        if w > 1.0:
            w = 1.0
        if not w >= 0.5:
            w = 0.5
    else:
        w = 1.0
    cnt = ph._ftol(f(brake_distance(m, a, 0.0)) / 3.0)
    if cnt < 16:
        cnt = 16
    braking = False
    m.put_u32(a + 0x3e8, 1)
    for it in range(cnt):
        v = f((m.f32(p + 0x44) * sq) * m.f32(a + 0x404))
        dist = f((m.f32(p + 0x30) - s0) * 0.1)
        if not v >= 0.0:
            v = 1000.0
        if v > 1000.0:
            v = 1000.0
        if it == 0:
            if v > 900.0 and m.u32(a + 0x4a8) == 0:
                g = f(1.0 - grip)
                if not g >= 0.0:
                    g = 0.0
                g = f(g * 10.0)
                if g > 1.0:
                    g = 1.0
                m.put_u32(a + 0x4a8, 1)
                for o, r, lo in ((0x4ac, 0xb4, 0.9), (0x4b0, 100, 0.3)):
                    x = f(float(_rand(m) % r))
                    x = f(f(f(x * 0.01) - lo) * g)
                    m.put_f32(a + o, f(x - -1.0))
            if not v >= 100.0:
                m.put_u32(a + 0x4a8, 0)
        v = f(v * m.f32(a + 0x4b0))
        if not m.f32(p + 0x48) >= v:
            v = m.f32(p + 0x48)
        v = f(w * v)
        if v - m.f32(a + 0x238) >= 0.0:
            if v > m.f32(a + 0x3fc) and not braking:
                m.put_f32(a + 0x3fc, v)
        else:
            bd = f(brake_distance(m, a, v))
            bd = f(ph._div(bd, grip) * m.f32(a + 0x4ac))
            if bd >= dist:
                if not v >= m.f32(a + 0x3fc):
                    m.put_f32(a + 0x3fc, v)
                braking = True
        t = m.f32(a + 0x534)
        if t > 0.8:
            m.put_u32(a + 0x3e8, 0)
        elif m.u32(a + 0x444) == 0:
            q = f(f(t + t) - -1.4)
            if not v - q * m.f32(a + 0x238) >= 0.0:
                m.put_u32(a + 0x3e8, 0)
        i += 1
        p += ROAD_SIZE
        if not i < n:
            i -= n
            p -= n * ROAD_SIZE
            s0 = f(m.f32(G_LAP_LEN) - s0)


G_PIT_IN, G_PIT_STOP, G_PIT_OUT, G_PIT_EXIT = 0x4b2d50, 0x4b2d58, 0x4b2d64, 0x4b2d68   # pit entry start/end, exit start/end
G_PIT_SIDE = 0x4b2da0                                   # pit lane side (lateral target), 0 = no pit lane
G_PIT_LAST = 0x4ab800                                   # race distance after which no car pits
G_VIEW = 0x4af498                                       # car the camera follows
KMH40 = 11.111111                                       # 0x4131c71c: 40 km/h in m/s


def _snd_loop(m, c, a, sid, ch_off, fx):
    """Looping item sound: louder for the camera car (0x452540), range 60 otherwise;
    the channel goes to car +ch_off."""
    if c == m.i32(G_VIEW):
        ch = fx('sound_play', sid, 1, 0, 1.0)
    else:
        ch = fx('sound_play', sid, 1, 2, 1.0)
        if ch >= 0:
            fx('sound_volume', ch, 60.0)
    m.put_u32(a + ch_off, ch & 0xffffffff)
    return ch


def _net_obj(m, a, sid, flag, off):
    """0x44bf30: a network object for the item (0 offline) at car +off."""
    if m.u32(G_NET_HOST):
        raise NotImplementedError('network item object (0x44bf30) is not ported')
    m.put_u32(a + off, 0)


def _fail_sound(m, c, fx):
    """0x442f37: the item cannot be used: a buzz for the camera car."""
    if c == m.i32(G_VIEW):
        fx('sound_play', 0x14, 0, 0, 1.0)


# timed items: slot -> (sound, channel field, network field, timer field, count down)
_ITEM_TIMED = {0: (7, 0x740, 0x75c, 0x4ec, False), 3: (7, 0x744, 0x760, 0x4ec, False),
               4: (0xb, 0x748, 0x764, 0x4f0, True), 9: (0x13, 0x754, 0x770, 0x4fc, True),
               10: (0x12, 0x750, 0x76c, 0x4f8, True), 11: (0x11, 0x74c, 0x768, 0x4f4, True)}
# items on the target car: slot -> (timer field of the target, seconds)
_ITEM_ON_TARGET = {13: (0x98, 15.0), 16: (0x500, 7.0), 17: (0x50c, 10.0), 18: (0x508, 15.0), 19: (0x504, 5.0)}
G_FX_TARGET = 0x4c3190                                  # the player's locked-on car


def _item_hit_target(m, a, c, t):
    """Shared by the target items: two effect objects on the target (0x413690), grudges
    me -> target +10, target -> me -7."""
    import items_fxpool as P
    ta = _car(t)
    P.spawn_fx(m, ta)
    P.spawn_fx(m, ta)
    _w16(m, a + 0x4b4 + 2 * t, m.i16(a + 0x4b4 + 2 * t) + 10)
    _w16(m, ta + 0x4b4 + 2 * c, m.i16(ta + 0x4b4 + 2 * c) - 7)
    if m.u32(G_NET_HOST):
        raise NotImplementedError('network item message (0x44c910) is not ported')


def item_fire(m, c, fx=None):
    """0x442b50: car c fires item slot +0x3da (state 0 = ready, count > 0). Each slot
    has its own action; at the end the slot may go in use (state 1) and/or its count
    down. With items off every slot is empty and nothing happens (driver_ai calls it
    with +0x3da = 9, the repair). Target: the player's lock-on 0x4c3190, else +0x4c8."""
    fx = fx or no_fx
    a = _car(c)
    t = m.i32(G_FX_TARGET) if c == m.i32(G_PLAYER) else m.i16(a + 0x4c8)
    j = m.i16(a + 0x3da)
    if j < 0:
        return
    s = DRV_SLOTS + 372 * c + 8 * j
    if m.i16(s) != 0 or m.i16(s + 2) <= 0:
        return
    in_use = count = False
    if j in _ITEM_TIMED:
        sid, ch_off, net_off, timer, count = _ITEM_TIMED[j]
        if j == 9 and not (m.u32(a + FL) & 0x18000 and m.f32(a + 0x518) < 1.0):
            _fail_sound(m, c, fx)
            return
        ch = _snd_loop(m, c, a, sid, ch_off, fx)
        _net_obj(m, a, sid, 1, net_off)
        if j == 4:
            m.put_u32(a + timer, 0)
        if ch >= 0:
            fx('replay_stop', sid, ch, c)
        m.put_u32(a + timer, 0)
        in_use = True
    elif j in _ITEM_ON_TARGET:
        off, secs = _ITEM_ON_TARGET[j]
        if t < 0 or (m.f32(_car(t) + off) != 0.0 and not m.u32(G_NET_HOST)):
            _fail_sound(m, c, fx)
            return
        m.put_f32(_car(t) + off, secs)
        _item_hit_target(m, a, c, t)
        count = True
    elif j == 15:                                       # kick: the target is thrown
        if t < 0:
            _fail_sound(m, c, fx)
            return
        ta = _car(t)
        vy = f(m.f32(ta + 0x104) * -10.0 - m.f32(a + 0x118) * 0.3)
        vz = f(m.f32(ta + 0x110) * -10.0 - m.f32(a + 0x11c) * 0.3)
        vx = f(m.f32(ta + 0xf8) * -10.0 - m.f32(a + 0x114) * 0.3)
        m.put_f32(ta + 0x118, vy)
        m.put_f32(ta + 0x11c, vz)
        m.put_f32(ta + 0x114, vx)
        _item_hit_target(m, a, c, t)
        count = True
    elif j == 20:                                       # recall the own dropped object
        if m.i16(a + 0x578) == 0:
            _fail_sound(m, c, fx)
            return
        for i in range(16):
            o = G_PICKUP + PICKUP_SIZE * i
            if m.i16(o) >= 0 and m.i16(o + 6) == c:
                break
        else:
            i = None
        count = True
        if i is not None:
            prev = m.i16(o + 2)
            _w16(m, o + 2, c)
            _w16(m, o + 6, prev)
            dx = f(m.f32(o + 0x10) - m.f32(a + 0xac))
            dy = f(m.f32(o + 0x14) - m.f32(a + 0xb0))
            dz = f(m.f32(o + 0x18) - m.f32(a + 0xb4))
            d = f(_sqrt(dx * dx + dy * dy + dz * dz) / 16.0)
            m.put_f32(o + 0x1c, f(dx / d + m.f32(o + 0x1c)))
            m.put_f32(o + 0x20, f(dy / d + m.f32(o + 0x20)))
            m.put_f32(o + 0x24, f(dz / d + m.f32(o + 0x24)))
            if m.u32(G_NET_HOST):
                raise NotImplementedError('network item message (0x44c910) is not ported')
    elif j in (6, 7):
        import items_pickups as P
        x = f(m.f32(a + 0xac) - m.f32(a + 0xf4) * -6.0)
        y = f(m.f32(a + 0xb0) - m.f32(a + 0x100) * -6.0)
        z = f(m.f32(a + 0xb4) - m.f32(a + 0x10c) * -6.0)
        count = True
        if not P.pickup_spawn(m, x, y, z, m.f32(a + 0x114), m.f32(a + 0x118), m.f32(a + 0x11c),
                              1 if j == 7 else 0, c, m.u32(a + 0xec), a + 0xf0, t):
            return
        _snd_once(m, c, 0xa, x, y, z, 60.0, fx)
    elif j == 8:
        import items_pool8 as P
        x = f(m.f32(a + 0xac) - m.f32(a + 0xf4) * -6.0)
        y = f(m.f32(a + 0xb0) - m.f32(a + 0x100) * -6.0)
        z = f(m.f32(a + 0xb4) - m.f32(a + 0x10c) * -6.0)
        count = True
        if not P.pool8_spawn(m, a):
            return
        _snd_once(m, c, 0xf, x, y, z, 40.0, fx)
    elif j == 5:
        import items_pool5 as P
        count = True
        if not P.pool5_spawn(m, a, fx):
            return
        _snd_once(m, c, 5, m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4), 40.0, fx)
    elif j in (1, 2):
        import items_proj as P
        r = P.proj_fire(m, c, fx)
        if r is None:
            return
        in_use, count = r
    if in_use:
        _w16(m, s, 1)
    if count:
        _w16(m, s + 2, m.i16(s + 2) - 1)


def _snd_once(m, c, sid, x, y, z, rng, fx):
    """One-shot item sound at x, y, z (camera car: plain), network object, replay event."""
    if c == m.i32(G_VIEW):
        fx('sound_play', sid, 0, 0, 1.0)
    else:
        ch = fx('sound_play', sid, 0, 2, 1.0)
        if ch >= 0:
            fx('sound_volume', ch, rng)
            fx('sound_pos', ch, x, y, z)
    if m.u32(G_NET_HOST):
        raise NotImplementedError('network item object (0x44bf30) is not ported')
    fx('replay_sound', sid, x, y, z, 40.0, 1.0)


G_ITEM_PICK, G_ITEM_LIST = 0x4af4a0, 0x4af4a8          # i16 count, i16 [] slot candidates
G_ITEM_CAR = 0x4af52c                                   # -1, else the one car items aim at


def _item_ready(m, c, j):
    return m.i16(DRV_SLOTS + 372 * c + 8 * j) == 0


def _item_add(m, j, c, n):
    """0x42beb0: slot j of car c, if ready, n times into the candidate list."""
    if not _item_ready(m, c, j):
        return
    k = m.i16(G_ITEM_PICK)
    for _ in range(n):
        _w16(m, G_ITEM_LIST + 2 * k, j)
        k += 1
    _w16(m, G_ITEM_PICK, k)


def _item_aim(m, a, b):
    """0x42bf00: car b ahead of car a along a's forward axis (+0xf8/+0x104/+0x110):
    2 = within 0.8 of b's size +0x2b4 off the line, 1 = near the line, else -1 when a
    sharp bend (radius +0x44 in (0, 24)) lies in the next 15 road points, 0 if not."""
    o = _car(b)
    fx, fy, fz = m.f32(a + 0xf8), m.f32(a + 0x104), m.f32(a + 0x110)
    s = f((m.f32(o + 0xb0) - m.f32(a + 0xb0)) * fy + (m.f32(o + 0xac) - m.f32(a + 0xac)) * fx
          + (m.f32(o + 0xb4) - m.f32(a + 0xb4)) * fz)
    if s > 0.0 and s < 1000.0:
        dx = f(s * fx + m.f32(a + 0xac) - m.f32(o + 0xac))
        dy = f(s * fy + m.f32(a + 0xb0) - m.f32(o + 0xb0))
        dz = f(s * fz + m.f32(a + 0xb4) - m.f32(o + 0xb4))
        d = f(_sqrt(dx * dx + dy * dy + dz * dz))
        if d / s < 0.2:
            return 2 if m.f32(o + 0x2b4) * 0.8 > d else 1
    idx, n, road = m.i32(a + 0xec), m.i32(ph.ROAD_COUNT), m.u32(ph.ROAD_BASE)
    for _ in range(15):
        r = m.f32(road + 0x68 * idx + 0x44)
        if r < 24.0 and r > 0.0:
            return -1
        idx += 1
        if idx >= n:
            idx -= n
    return 0


def ai_items(m, a, fx=None):
    """0x42c0f0: a computer driver's item use (option 0x40, two cars or more, after
    8 s in mode 4 or 15 s). Picks a target among the other cars (random keys, the
    player first), then from its gap and aim a list of ready slots to draw from;
    +0x4c4 chosen slot, +0x4c6 shots left, +0x4c8 target, +0x4cc wait, +0x4d0 shot
    timer, +0x4d4 shot interval, +0x4dc repair timer, +0x4b4 i16 [cars] grudge."""
    if not m.u32(G_OPTIONS) & 0x40 or m.i32(CAR_COUNT) < 2:
        return
    if m.f32(G_TIME) < (8.0 if m.i32(G_MODE) == 4 else 15.0):
        return
    me = m.i32(a)
    n = m.i32(CAR_COUNT)
    I16 = lambda o: m.i16(a + o)
    W16 = lambda o, v: _w16(m, a + o, v)
    dt = m.f32(G_DT)
    if I16(0x3da) == 20:
        if I16(0x578) != 0:
            t = f(m.f32(a + 0x4dc) - dt)
            m.put_f32(a + 0x4dc, t)
            if t >= 0.0:
                return
            m.put_f32(a + 0x4dc, 1.0)
            item_fire(m, me, fx)
        else:
            m.put_f32(a + 0x4dc, f(0.5 - f(float(_irem(_rand(m), 15))) * -0.1))
    if m.i32(a + 0x3f4) > 0:
        if I16(0x4c4) in (0, 3):
            item_use(m, me)
        m.put_f32(a + 0x4cc, 1.0)
        W16(0x4c4, -1)
        return
    for i in range(n):
        v = I16(0x4b4 + 2 * i)
        W16(0x4b4 + 2 * i, min(max(v, -20), 50))
    if m.u32(a + FL) & 0x21000 and I16(0x4c4) < 0:
        return
    t = f(m.f32(a + 0x4cc) - dt)
    m.put_f32(a + 0x4cc, t)
    go = t <= 0.0 or (I16(0x4c4) < 0 and t < 4.5 and m.i32(G_MODE) == 4 and m.i32(G_ITEM_CAR) < 0)
    if go:
        _ai_items_pick(m, a, me, n, fx)
    _ai_items_shoot(m, a, me, fx)


def _ai_items_pick(m, a, me, n, fx=None):
    """0x42c2d2..0x42cbcb: choose a slot (and target) or set the next wait."""
    I16 = lambda o: m.i16(a + o)
    W16 = lambda o, v: _w16(m, a + o, v)
    m.put_f32(a + 0x4d0, 0.0)
    if I16(0x4c4) in (0, 3):
        item_use(m, me)
    if I16(0x4c4) >= 0:
        W16(0x4c4, -1)
        if m.i32(G_ITEM_CAR) >= 0:
            m.put_f32(a + 0x4cc, 0.5)
            return
        m.put_f32(a + 0x4cc, 5.0)
        if I16(0x3da) == 20:
            return
        if _irem(_rand(m), 3) != 1 or not _item_ready(m, me, 20):
            return
        W16(0x3da, 20)
        m.put_f32(a + 0x4dc, 1.0)
        return
    if I16(0x3da) == 20 and not m.f32(a + 0x4cc) > 0.0:
        W16(0x3da, 9)
    e = []
    tgt = m.i32(G_ITEM_CAR)
    for b in range(n):
        ob = _car(b)
        if b == me or m.u32(ob + FL) & 0x21000:
            continue
        if m.f32(a + 0x4cc) > 0.0 and b != m.i32(a + 0x4a4):
            continue
        if tgt >= 0 and tgt != b:
            continue
        aim = m.i32(a + 0x4a4)
        if aim >= 0 and m.i32(ob + 0x4a4) == aim:
            continue
        key = (_rand(m) & 0x1ff) + (m.i16(ob + 0x4b4 + 2 * b) << 8)   # the other car's own entry
        if b == m.i32(G_PLAYER):
            key += 0xa00
        e.append([key, b])
    _sort_desc(e)
    for k, (_, b) in enumerate(e):
        ob = _car(b)
        _w16(m, G_ITEM_PICK, 0)
        gap = _gap(m, ob, a)
        lo = f(m.f32(a + 0x420) - m.f32(ob + 0x41c))
        hi = f(m.f32(a + 0x41c) - m.f32(ob + 0x420))
        grudge = I16(0x4b4 + 2 * b)
        if gap > lo and gap < hi:                       # alongside
            fl = m.u32(ob + FL)
            if fl & (0x10000 if m.f32(a + 0x414) < m.f32(ob + 0x414) else 0x8000):
                continue
            p = f((m.f32(a + 0x414) - m.f32(ob + 0x414)) * (m.f32(a + 0x424) - m.f32(ob + 0x424)))
            if k >= 3 or not p < 0.0:
                continue
            dv = f(m.f32(a + 0x238) - m.f32(ob + 0x238))
            if not abs(dv) < 8.3 or dv * gap < 0.0 or not m.f32(a + 0x238) > 15.0:
                continue
            if grudge <= 16 and (_rand(m) & 7) != 1:
                continue
            if not _item_ready(m, me, 4):
                continue
            W16(0x4c4, 4)
            W16(0x3da, 4)
            W16(0x4c8, b)
            item_fire(m, me, fx)
            m.put_f32(a + 0x4cc, 1.0 if m.i32(G_ITEM_CAR) >= 0 else 3.0)
            break
        if gap > 0.0:                                   # ahead
            if gap > 500.0:
                continue
            res = _item_aim(m, a, b)
            if res < 0:
                continue
            if grudge <= 25 and _irem(_rand(m), b + 1) != 1 and m.i32(G_ITEM_CAR) < 0:
                if m.i32(a + 0x4a4) != b or res != 2:
                    continue
            if grudge < 10 and (_rand(m) & 7) != 2:
                if (_rand(m) & 1) != 1:
                    continue
                for j in (13, 15, 16, 17, 18, 19):
                    _item_add(m, j, me, 1)
                if m.i16(G_ITEM_PICK) == 0:
                    continue
                j = m.i16(G_ITEM_LIST + 2 * _irem(_rand(m), m.i16(G_ITEM_PICK)))
                W16(0x4c4, j)
                W16(0x3da, j)
                W16(0x4c8, b)
                item_fire(m, me, fx)
                m.put_f32(a + 0x4cc, 5.0)
                break
            if res == 0:
                if 2.0 * (hi - lo) < gap and k < 4 and m.f32(a + 0x238) > 15.0:
                    _item_add(m, 8, me, 6)
            else:
                if res == 2:
                    _item_add(m, 0, me, 4)
                    if m.i16(G_ITEM_PICK) == 0 or not m.u32(ob + FL) & 0x18000:
                        _item_add(m, 3, me, 4)
                    _item_add(m, 8, me, 8)
                if grudge >= 10:
                    _item_add(m, 6, me, 3)
                _item_add(m, 7, me, 2)
            if m.i16(G_ITEM_PICK) == 0:
                continue
            j = m.i16(G_ITEM_LIST + 2 * _irem(_rand(m), m.i16(G_ITEM_PICK)))
            W16(0x4c4, j)
            W16(0x3da, j)
            if j == 8:
                if res == 2:
                    W16(0x4c6, 5 if grudge < 20 else int(grudge / 20) + 5)
                else:
                    W16(0x4c6, 3)
            else:
                W16(0x4c6, 1)
            m.put_u32(a + 0x4d4, 0x3e4ccccd)            # 0.2
            W16(0x4c8, b)
            m.put_f32(a + 0x4cc, 3.0)
            break
        # behind
        if gap < -300.0 or m.f32(a + 0x238) < 3.0:
            continue
        if grudge <= 25 and (_rand(m) & 0xf) != 3:
            if m.i32(a + 0x4a4) != b or gap <= -100.0:
                continue
        if not m.f32(ob + 0x418) > abs(m.f32(a + 0x414) - m.f32(ob + 0x414)):
            continue
        _item_add(m, 1, me, 1)
        _item_add(m, 2, me, 1)
        _item_add(m, 5, me, 2)
        if m.i16(G_ITEM_PICK) == 0:
            continue
        j = m.i16(G_ITEM_LIST + 2 * _irem(_rand(m), m.i16(G_ITEM_PICK)))
        W16(0x4c4, j)
        W16(0x3da, j)
        W16(0x4c6, 1)
        m.put_f32(a + 0x4d4, 0.5)
        W16(0x4c8, -1)
        m.put_f32(a + 0x4cc, 1.0 if m.i32(G_ITEM_CAR) >= 0 else 3.0)
        break
    if I16(0x4c4) >= 0:
        return
    if (m.i32(a + 0x430) == 0 and m.i32(G_ITEM_CAR) < 0 and not m.f32(a + 0x4cc) > 0.0
            and (_rand(m) >> 4) & 0x1f == 13 and m.f32(a + 0x238) > 5.5):
        if m.i32(a + 0x14) == m.i32(CAR_COUNT):
            j = 5
        else:
            r = _rand(m) & 0xff
            r = r - 0x100 if r >= 0x80 else r
            j = ((r & 0x10) | 4) >> 2
        if _item_ready(m, me, j):
            W16(0x4c4, j)
            W16(0x3da, j)
            W16(0x4c6, 1)
            m.put_f32(a + 0x4d4, 0.0)
            W16(0x4c8, -1)
            m.put_f32(a + 0x4cc, 5.0)
    if I16(0x4c4) < 0 and m.i32(G_MODE) != 4:
        m.put_f32(a + 0x4cc, 1.0)


def _ai_items_shoot(m, a, me, fx=None):
    """0x42cbcb..: the chosen slot fires (once for slots 0 and 3, every +0x4d4 s for
    1, 2, 5..8 while shots +0x4c6 last)."""
    j = m.i16(a + 0x4c4)
    if j < 0:
        return
    t = f(m.f32(a + 0x4d0) - m.f32(G_DT))
    m.put_f32(a + 0x4d0, t)
    if j > 8 or j == 4:
        return
    if j in (0, 3):
        if m.i16(a + 0x4c6) == 0:
            return
        _w16(m, a + 0x4c6, 0)
        item_fire(m, me, fx)
        return
    if t > 0.0:
        return
    m.put_f32(a + 0x4d0, f(t + m.f32(a + 0x4d4)))
    item_fire(m, me, fx)
    _w16(m, a + 0x4c6, m.i16(a + 0x4c6) - 1)
    if m.i16(a + 0x4c6) <= 0 or m.i16(DRV_SLOTS + 372 * me + 8 * m.i16(a + 0x4c4)) < 0:
        m.put_f32(a + 0x4cc, 0.0)
    else:
        m.put_f32(a + 0x4cc, f(m.f32(a + 0x4d4) - -1.0))


def _gap(m, other, me):
    """Race distance of car other ahead of car me, wrapped into half a lap."""
    lap = m.f32(G_LAP_LEN)
    d = f(math.fmod(m.f32(other + 0x28), lap) - math.fmod(m.f32(me + 0x28), lap))
    if not lap * 0.5 >= d:
        d = f(d - lap)
    if -lap * 0.5 > d:
        d = f(d + lap)
    return d


def _grid_place(m, a, idx):
    """0x425a80 on the record at a."""
    import numpy as np
    s = np.frombuffer(bytes(m.read(a, CAR_SIZE)), '<f4').copy()
    ph.grid_place(s, idx, ph.Env(mem=m))
    m.write(a, s.tobytes())


_PI = decimal.Decimal('3.14159265358979323846264338327950288419716939937510582097494459')
_DEC = decimal.Context(prec=90)            # exact for 64-bit mantissas and their differences


def _atan_dec(z):
    """atan(z) for z >= 0 to ~58 digits (halving the angle, then the series)."""
    c, k = _DEC, 0
    while z > decimal.Decimal('0.1'):
        z = c.divide(z, c.add(1, c.sqrt(c.add(1, c.multiply(z, z)))))
        k += 1
    s, t, n, z2 = decimal.Decimal(0), z, 1, c.multiply(z, z)
    eps = decimal.Decimal('1e-58')
    while True:
        term = c.divide(t, n)
        if abs(term) < eps:
            break
        s = c.add(s, term) if n % 4 == 1 else c.subtract(s, term)
        t = c.multiply(t, z2)
        n += 2
    return c.multiply(s, 2 ** k)


def _acos(x):
    """CRT acos (0x45c894) for 0 <= x < 1: fpatan(sqrt((1 + x)(1 - x)), x). The
    additions, product and fsqrt round to 53 bits (precision control), fpatan does
    not: its result stays in the x87 register with a 64-bit mantissa. Returned as
    an exact Decimal of that 64-bit value; the caller rounds its next operation."""
    y = _sqrt((1.0 + x) * (1.0 - x))
    X, Y = decimal.Decimal(x), decimal.Decimal(y)
    th = _DEC.subtract(_PI / 2, _atan_dec(_DEC.divide(X, Y))) if X <= Y else _atan_dec(_DEC.divide(Y, X))
    e = math.frexp(float(th))[1]
    q = decimal.Decimal(2) ** (64 - e)
    return _DEC.divide(_DEC.multiply(th, q).to_integral_value(rounding=decimal.ROUND_HALF_EVEN), q)


def _isnz(x):
    """x87 'not equal' test (fcomp + test ah,0x40 / je): NaN compares equal."""
    return x != 0.0 and x == x


def driver_ai(m, c):
    """0x429570: one frame of the computer driver of car c. Writes the INPUTS fields
    the physics step reads: throttle +0x228, brake +0x22c, steering +0x174 (rate
    limited towards the wanted angle +0x400), plus the target speed +0x3fc, the pit
    stop state machine +0x3f4 and the lane choice (+0x428 wanted / +0x42c current
    offset across the road, +0x430 lane-change state, +0x444 / +0x448 car being
    overtaken)."""
    a = _car(c)
    me = m.i32(a)
    D = DRIVERS + DRIVER_SIZE * me
    F = lambda o: m.f32(a + o)
    def P(o, v):
        m.put_f32(a + o, v)
    I = lambda o: m.i32(a + o)
    def PI(o, v):
        m.put_u32(a + o, v & 0xffffffff)
    def PB(o, bits):
        m.put_u32(a + o, bits)
    dt, lap = m.f32(G_DT), m.f32(G_LAP_LEN)
    n = m.i32(CAR_COUNT)

    # stuck watch: little progress along the lap for 3 s -> +0x2bc
    if F(0x4a0) > 0.0:
        P(0x4a0, f(F(0x4a0) - dt))
    elif _isnz(F(0x510)):
        pass
    elif not F(0x3fc) > 5.0:
        PI(0x498, 0)
    else:
        L = f(F(0x30) - F(0x49c))
        if L * dt > 2.8 or -lap * 0.5 > L:
            PI(0x498, 0)
            PB(0x49c, m.u32(a + 0x30))
        else:
            x = f(F(0x498) - dt * -0.5 if F(0x238) >= 2.0 else dt + F(0x498))
            P(0x498, x)
            if x > 3.0:
                P(0x2bc, 2.0)

    # before the start: rev the engine between random limits
    if m.u32(a + FL) & 0x40000:
        if _isnz(F(0x3e0)):
            PI(0x228, 0)
            if not F(0x224) >= F(0x3e0):
                PI(0x3e0, 0)
        else:
            if not _isnz(F(0x3e4)):
                r = _rand(m)
                P(0x3e4, f(f(float(_irem(r, ph._ftol(F(0x23c) - F(0x224))))) + F(0x224)))
            P(0x228, 1.0)
            if F(0x224) > F(0x3e4):
                r = _rand(m)
                x = f(float(_irem(r, ph._ftol(F(0x3e4) - 1800.0))))
                P(0x3e0, f(x - -1800.0))
                PI(0x3e4, 0)
        P(0x22c, 0.5)
        return

    # pit stop wanted? (damage flags 0x18000 or worn parts)
    if not m.u32(a + FL) & 0x1000:
        if not _isnz(F(0x4d8)) and m.i16(D + 0xde) == 0 and I(0x3f4) < 1:
            side = m.f32(G_PIT_SIDE)
            if not _isnz(side) or m.i32(G_MODE) == 4:
                L = 100000.0
            else:
                L = _track_delta(m, a, m.f32(G_PIT_IN))
            if F(0x28) > m.f32(G_PIT_LAST):
                L = 100000.0
            if m.u32(a + FL) & 0x18000 and (L > 4000.0 or not L >= 0.0):
                if I(0x3f4) >= 0:
                    PI(0x3f4, -1)
                P(0x4d8, 5.0)
        if F(0x4d8) > 0.0:
            t = f(F(0x4d8) - dt)
            P(0x4d8, t)
            if not t > 0.0:
                PI(0x4d8, 0)
                old = m.i16(a + 0x3da)
                keep = old if m.i16(D + 0x96 + 8 * old) == 1 else 9
                m.write(a + 0x3da, (9).to_bytes(2, 'little'))
                item_fire(m, me)
                m.write(a + 0x3da, (keep & 0xffff).to_bytes(2, 'little'))
    if I(0x3f4) == -1:
        if (_isnz(m.f32(G_PIT_SIDE)) and not _isnz(F(0x4d8)) and m.i16(D + 0xde) != 1
                and m.i32(G_MODE) != 4):
            worn = m.u32(a + FL) & 0x18000 or any(F(o) > 0.6 for o in (0x514, 0x530, 0x534, 0x518, 0x51c, 0x524))
            if worn and not F(0x28) >= m.f32(G_PIT_LAST):
                PI(0x3f4, 0)
    if I(0x3f4) == 0:
        if F(0x28) > m.f32(G_PIT_LAST):
            PI(0x3f4, -1)
        else:
            L = _track_delta(m, a, m.f32(G_PIT_IN))
            bd = brake_distance(m, a, f(11.1))
            q = f(ph._div(f(L * 0.1), f(bd - -15.0)))
            if not q >= 1.0 and q > 0.7:
                PI(0x3f4, 1)
                PI(0x3f0, 0)

    st = I(0x3f4)
    if st > 0:
        _pit_drive(m, a, st, dt)
        _pit_follow(m, a, me, n)
    else:
        if m.u32(a + FL) & 0x1000:
            PI(0x3fc, 0)
        else:
            speed_plan(m, a)
            cu = m.f32(G_CATCHUP)
            if cu > 0.0 and F(0x3fc) > cu:
                PB(0x3fc, m.u32(G_CATCHUP))
            if m.i32(G_MODE) == 4:
                _hunt(m, a, me, n)
        _traffic(m, a, me, n, D)
    ai_items(m, a)
    _lane_and_steer(m, a, dt)
    _pedals(m, a, dt)


def _pit_drive(m, a, st, dt):
    """0x429ae7..0x429ee2: pit stop states 1 (towards the lane) .. 5 (back on track)."""
    F = lambda o: m.f32(a + o)
    def PI(o, v):
        m.put_u32(a + o, v & 0xffffffff)
    if st == 1:
        PI(0x430, 1)
        PI(0x3fc, 0x4131c71c)
        m.put_f32(a + 0x428, 20.0 if m.f32(G_PIT_SIDE) > 0.0 else -20.0)
        if not _track_delta(m, a, m.f32(G_PIT_IN)) > 0.0:
            PI(0x3f4, 2)
            PI(0x428, m.u32(G_PIT_SIDE))
            PI(0x3fc, 0x4131c71c)
    elif st == 2:
        L = _track_delta(m, a, m.f32(G_PIT_TO))
        if not L >= 0.0:
            PI(0x3f4, 4)
        x = f((L - F(0x41c)) * 0.1)
        if not x > 0.0:
            q = 1.0
        else:
            q = f(ph._div(f(brake_distance(m, a, 0.0) * 1.2), x))
        if q >= 1.0:
            PI(0x3fc, 0)
        else:
            L2 = _track_delta(m, a, m.f32(G_PIT_STOP))
            PI(0x3fc, 0x42055555 if L >= 200.0 and not L2 > -100.0 else 0x4131c71c)
        if F(0x3ec) > 15.0:
            PI(0x3f4, 4)
        if not _track_delta(m, a, m.f32(G_PIT_FROM)) >= 0.0 and not F(0x238) >= 1.0:
            t = f(dt + F(0x3f0))
            m.put_f32(a + 0x3f0, t)
            if t > 2.0 and not _isnz(F(0x3ec)):
                PI(0x3f4, 4)
            if not m.u32(a + FL) & 0x18000 and not any(F(o) >= 0.4 for o in (0x514, 0x530, 0x534, 0x518, 0x51c, 0x524)):
                PI(0x3f4, 4)
    elif st == 3:
        PI(0x3fc, 0)
    elif st == 4:
        PI(0x3fc, 0x4131c71c)
        x = f(_track_delta(m, a, m.f32(G_PIT_OUT)) * 0.1)
        if not x >= 0.0:
            m.put_f32(a + 0x428, 20.0 if m.f32(G_PIT_SIDE) > 0.0 else -20.0)
            PI(0x3f4, 5)
        elif x > 20.0:
            if not f(brake_distance(m, a, 0.0) * 1.2) >= x:
                PI(0x3fc, 0x42055555)
    elif st == 5:
        PI(0x3fc, 0x4131c71c)
        L = _track_delta(m, a, m.f32(G_PIT_EXIT))
        d = f(abs(F(0x428) - F(0x414)))
        if not L >= 0.0 and not d >= 5.0:
            PI(0x430, 2)
            PI(0x3f4, -1)


def _pit_follow(m, a, me, n):
    """0x429ee2..0x42a06c: in the pit lane, slow down behind the nearest car ahead."""
    F = lambda o: m.f32(a + o)
    best, bestd = -1, 0.0
    for o in range(n):
        if o == me:
            continue
        b = _car(o)
        r = _track_delta(m, a, m.f32(b + 0x30))
        if not r >= 0.0:
            continue
        if f(abs(F(0x414) - m.f32(b + 0x414))) >= f((F(0x418) + m.f32(b + 0x418)) - -5.0):
            continue
        if best < 0 or not r >= bestd:
            best, bestd = o, r
    if best < 0:
        return
    b = _car(best)
    bestd = f(bestd - (F(0x41c) - m.f32(b + 0x420)))
    if not bestd >= 0.0:
        bestd = 0.0
    q = f(brake_distance(m, a, m.f32(b + 0x238)) * 12.0)
    if q >= bestd or not bestd >= 5.0:
        if not bestd >= 5.0:
            m.put_u32(a + 0x3fc, 0)
        elif F(0x3fc) > m.f32(b + 0x238):
            m.put_u32(a + 0x3fc, m.u32(b + 0x238))


def _hunt(m, a, me, n):
    """0x42a0c8..0x42a4e1, game mode 4: pick the rival (+0x4a4) by the mood values
    +0x4b4, hold back when far ahead of it, and put the car back near the player
    when the gap grows over 2000."""
    F = lambda o: m.f32(a + o)
    pl = m.i32(G_PLAYER)
    found, best, bestw = 0, -1, 0
    for o in range(n):
        if o == me:
            continue
        b = _car(o)
        if m.u32(b + FL) & 0x20000:
            continue
        if o == pl:
            d = _gap(m, b, a)
            if d > -800.0 and not d >= 800.0:
                found = 1
        w = m.i16(a + 0x4b4 + 2 * o)
        if w == pl:                                     # (compares the value, as the original)
            w += 10
        if best < 0 or w > bestw:
            best, bestw = o, w
    m.put_u32(a + 0x4a4, best & 0xffffffff)
    if best >= 0 and not found:
        b = _car(best)
        d = _gap(m, b, a)
        if not d >= -300.0:
            x = f(f(-d - 300.0) / 700.0)
            if x > 1.0:
                x = 1.0
            y = f(f(1.0 - x) * F(0x3fc))
            if not y >= 16.666666666666668:
                m.put_u32(a + 0x3fc, 0x41855555)
            else:
                m.put_f32(a + 0x3fc, y)
        if not d >= 200.0 and d > 0.0:
            q = f(m.f32(b + 0x238) * 0.8)
            if F(0x3fc) > q:
                if not q >= 16.666666666666668:
                    m.put_u32(a + 0x3fc, 0x41855555)
                else:
                    m.put_f32(a + 0x3fc, q)
    if best == pl:
        b = _car(best)
        d = _gap(m, b, a)
        if d > 2000.0 or not d >= -2000.0:
            idx = ph._i32(m.i32(b + 0xec) - me - 0x18)
            if idx < 0:
                idx += m.i32(ROAD_COUNT)
            m.put_u32(a + 0x43c, idx & 0xffffffff)
            _grid_place(m, a, idx)


def _traffic(m, a, me, n, D):
    """0x42a4e9..0x42ae7b: free road left/right of the cars alongside (+0x428 lane
    target), choose a car to overtake (+0x444, +0x44c) or to follow at its speed."""
    F = lambda o: m.f32(a + o)
    def PI(o, v):
        m.put_u32(a + o, v & 0xffffffff)
    pl = m.i32(G_PLAYER)
    L24 = L14 = L18 = -1
    L38, L34, L10, Lc = 100.0, -100.0, 65.0, -65.0
    L40 = 0.0
    for o in range(n):
        if o == me:
            continue
        b = _car(o)
        d = _gap(m, b, a)
        L30 = f(F(0x41c) - m.f32(b + 0x420))
        L48 = f(F(0x420) - m.f32(b + 0x41c))
        L2c = f((F(0x418) + m.f32(b + 0x418)) - -5.0)
        if o == pl:
            L2c = f(L2c - -3.0)
        b414, b424 = m.f32(b + 0x414), m.f32(b + 0x424)
        if d > L48 and not d >= L30:                    # alongside
            if not b414 >= F(0x414):
                L44 = f(((b424 + L2c) + b414) - F(0x424))
                if L44 > L34 or L14 < 0:
                    L14, L34 = o, L44
            else:
                L44 = f(((b414 - L2c) + b424) - F(0x424))
                if not L44 >= L38 or L18 < 0:
                    L18, L38 = o, L44
            continue
        L44 = f(F(0x238) - m.f32(b + 0x238))
        if not d > 0.0 or d >= 700.0 or not L44 > 0.0:
            continue
        L44 = f(((L30 - L48) + L44 * 15.0) - -20.0)
        if m.i32(a + 0x444) == o:
            L44 = f(L44 * 1.1)
        if not L44 > d:
            continue
        hit = False
        if not b414 >= F(0x414):
            L44 = f(((b424 + L2c) + b414) - F(0x424))
            if L44 > Lc:
                Lc, hit = L44, True
        else:
            L44 = f(((b414 - L2c) + b424) - F(0x424))
            if not L44 >= L10:
                L10, hit = L44, True
        if hit and (L24 < 0 or not d >= L40):
            L40, L24 = d, o

    if m.i32(a + 0x430) == 1:
        PI(0x430, 2)
    L48 = f(f(f(F(0x414) + F(0x42c)) / 2.0) + F(0x424))
    lane = 0
    if L14 >= 0 and L18 >= 0 and L34 > L38:
        tgt, lane = L48, 1
        L34 = L38 = f((L38 + L34) * 0.5)
    else:
        if L14 >= 0 and not L48 >= L34:
            tgt = L48 = L34
            if L34 > 40.0:
                tgt = L48 = 40.0
            lane = 1
        else:
            tgt = L48
        if L18 >= 0 and L48 > L38:
            tgt = L38 if L38 >= -40.0 else -40.0
            lane = 1
    w = m.i16(a + 0x4c8)
    if m.i16(D + 0xb6) == 1 and w >= 0:
        lane, tgt = 1, m.f32(_car(w) + 0x414)
    if me == m.i32(G_VIEW):
        m.put_f32(0x4ab81c, L34)
        m.put_f32(0x4ab8ac, L38)
    if lane:
        m.put_f32(a + 0x428, tgt)
        PI(0x430, 1)

    if L24 < 0:
        PI(0x444, -1)
    else:
        b = _car(L24)
        o238 = m.f32(b + 0x238)
        L2c = f((m.f32(b + 0x418) + F(0x418)) - -10.0)
        if m.i32(a + 0x444) == L24 and ((F(0x3fc) > o238 and not ph._div(F(0x238), F(0x3fc)) >= 0.92)
                                        or m.u32(a + FL) & 0x1000):
            L44 = f(m.f32(b + 0x424) + m.f32(b + 0x414))
            if F(0x44c) - m.f32(b + 0x414) >= 0.0:
                L48 = f(L44 - L2c * -2.0)
                if L18 >= 0 and L48 > L38:
                    PI(0x444, -1)
                if L48 > 33.0:
                    PI(0x444, -1)
            else:
                L48 = f(L44 - (L2c + L2c))
                if L14 >= 0 and not L48 >= L34:
                    PI(0x444, -1)
                if not L48 >= -33.0:
                    PI(0x444, -1)
            if m.i32(a + 0x444) >= 0:
                PI(0x430, 1)
                m.put_f32(a + 0x428, L48)
        else:
            PI(0x444, -1)
        if m.i32(a + 0x444) < 0:
            _overtake(m, a, b, L24, L2c, L14, L18, L34, L38, L10, Lc, L40, lane)

    s112 = m.i32(a + 0x448)
    if s112 >= 0 and m.i32(_car(s112) + 0x448) == me:
        PI(0x448, -1)
    s112 = m.i32(a + 0x448)
    if s112 >= 0 and not ((s112 == L14 or s112 == L18) and ph._div(F(0x238), F(0x3fc)) >= 0.6):
        PI(0x448, -1)


def _overtake(m, a, b, L24, L2c, L14, L18, L34, L38, L10, Lc, L40, lane):
    """0x42ab33..0x42ae0f: start overtaking car L24 (at b) on the freer side, else
    follow it at a speed depending on the gap."""
    F = lambda o: m.f32(a + o)
    fl = m.u32(a + FL)
    o238 = m.f32(b + 0x238)
    m.put_u32(a + 0x444, 0xffffffff)
    s112 = m.i32(a + 0x448)
    try_pass = True
    if (s112 >= 0 or not F(0x3fc) > o238) and not fl & 0x1000:
        try_pass = False
    elif not fl & 0x1000 and ph._div(F(0x238), F(0x3fc)) >= 0.7:
        try_pass = False
    else:
        rp = m.u32(ROAD_BASE) + ROAD_SIZE * m.i32(a + 0xec)
        if m.i16(rp + 0x66) != 0 and o238 + o238 >= F(0x3fc) and o238 >= 16.0:
            try_pass = False
        elif not ((L10 > L34 and not Lc >= L38) or L40 > 60.0):
            try_pass = False
    if try_pass:
        L44 = f(m.f32(b + 0x414) + m.f32(b + 0x424))
        L30 = f(L44 - 5.0 if F(0x414) > 0.0 else L44 - -5.0)
        k = 2
        while True:
            x0 = L2c + L2c if L30 >= 0.0 else L2c * -2.0
            L48 = f(L44 - x0)
            L30 = f(-L30)
            if L18 >= 0 and L48 > L38:
                L48 = L38
            if L14 >= 0 and not L48 >= L34:
                L48 = L34
            if L48 > L10:
                L48 = L10
            if not L48 >= Lc:
                L48 = Lc
            if not ((L48 > 30.0 and L30 > 0.0) or (not L48 >= -30.0 and not L30 >= 0.0)):
                break
            k -= 1
            if k == 0:
                break
        if k > 0:
            m.put_f32(a + 0x44c, L48)
            m.put_u32(a + 0x444, L24 & 0xffffffff)
            if not lane:
                m.put_f32(a + 0x428, L48)
                m.put_u32(a + 0x430, 1)
    if m.i32(a + 0x444) < 0:
        q = f((F(0x41c) - m.f32(b + 0x420)) - -30.0)
        L30 = f(ph._div(L40, q))
        if L30 > 1.0:
            L30 = 1.0
        L30 = f(f(L30 * 0.5) - -0.5)
        v = f(o238 * L30)
        if F(0x3fc) > v:
            m.put_f32(a + 0x3fc, v)
            if not v >= 10.0:
                m.put_f32(a + 0x3fc, 10.0)


def _lane_and_steer(m, a, dt):
    """0x42ae86..0x42b4f4: move the lane offset +0x42c towards +0x428 (50 units/s),
    aim at the road 6 points ahead (or along the road / the velocity) and turn the
    steering +0x174 towards the wanted angle +0x400."""
    F = lambda o: m.f32(a + o)
    def P(o, v):
        m.put_f32(a + o, v)
    def PI(o, v):
        m.put_u32(a + o, v & 0xffffffff)
    if m.i32(a + 0x430) == 2:
        PI(0x430, -1)
        P(0x434, 1.0)
        m.put_u32(a + 0x428, m.u32(a + 0x42c))
    if m.i32(a + 0x430) == 1:
        d = f(F(0x428) - F(0x42c))
        step = f(dt * 50.0)
        if not d >= 0.0:
            step = f(-step)
        if abs(step) > abs(d):
            step = d
        P(0x42c, f(step + F(0x42c)))
    if m.i32(a + 0x430) == -1:
        t = f(F(0x434) - dt)
        P(0x434, t)
        if not t >= 0.0:
            PI(0x430, 0)

    fl = m.u32(a + FL)
    base = m.u32(ROAD_BASE)
    if fl & 0x1000 and m.i32(a + 0x430) != 1:
        rp = base + ROAD_SIZE * m.i32(a + 0xec)
        L48, L40, L3c = (f(m.f32(rp + o) * 15.0) for o in (0x14, 0x20, 0x2c))
    elif not fl & 0xf:                                  # airborne: along the velocity
        vx, vy, vz = F(0x114), F(0x118), F(0x11c)
        k = f(ph._div(_sqrt((vx * vx + vy * vy) + vz * vz), 15.0))
        L48, L40, L3c = f(ph._div(vx, k)), f(ph._div(vy, k)), f(ph._div(vz, k))
    elif m.i32(a + 0x3f4) >= 2 or not F(0x238) > 7.0:
        rp = base + ROAD_SIZE * m.i32(a + 0xec)
        k = f(F(0x140) - -30.0)
        L48, L40 = f(m.f32(rp + 0x14) * k), f(m.f32(rp + 0x20) * k)
        v = m.f32(rp + 0x2c) * k
        k = f(F(0x428) - F(0x414))
        L3c = f(v)
        L48, L40, L3c = (f(m.f32(rp + 0xc) * k + L48), f(m.f32(rp + 0x18) * k + L40),
                         f(m.f32(rp + 0x24) * k + L3c))
    else:
        j = m.i32(a + 0xec) + 6
        if not j < m.i32(ROAD_COUNT):
            j -= m.i32(ROAD_COUNT)
        rp = base + ROAD_SIZE * j
        st = m.i32(a + 0x430)
        if st == 0:
            k = m.f32(rp + 0x34)
            m.put_u32(a + 0x42c, m.u32(rp + 0x34))
        elif st == 1:
            k = F(0x42c)
        elif st == -1:
            t = F(0x434)
            k = f(m.f32(rp + 0x34) * (1.0 - t) + F(0x428) * t)
            P(0x42c, k)
        else:
            raise AssertionError('lane state %d' % st)
        L48 = f((m.f32(rp + 0xc) * k + m.f32(rp)) - F(0xac))
        L40 = f((m.f32(rp + 0x18) * k + m.f32(rp + 4)) - F(0xb0))
        L3c = f((m.f32(rp + 0x24) * k + m.f32(rp + 8)) - F(0xb4))

    R0, R2, R3, R5, R6, R8 = (F(o) for o in (0xf0, 0xf8, 0xfc, 0x104, 0x108, 0x110))
    fwd = f(((R2 * L48 + R8 * L3c) + R5 * L40) - F(0x14c))
    lat = f((L48 * R0 + R6 * L3c) + R3 * L40)
    if fwd >= 0.0 and fwd > abs(lat):
        h = f(F(0x140) - F(0x14c))
        if not _isnz(lat):
            PI(0x400, 0)
        else:
            neg = not lat > 0.0
            if neg:
                lat = f(-lat)
            r = f((ph._div(fwd * fwd, lat) + lat) * 0.5)
            h = f(ph._div(h, r))
            if h > 0.84:
                h = f(0.84)
            if not h >= 0.0:
                h = 0.0
            x = float(_DEC.subtract(decimal.Decimal(1.570796326795), _acos(h)))   # fsubr qword: 53 bits
            P(0x400, f(-x if neg else x))
            if m.i32(a + 0x3f4) > 1:
                P(0x400, f(F(0x400) + F(0x400)))
    else:
        k = 1.0 if lat > 0.0 else -1.0
        if F(0x500) > 0.0:
            k = -k
        P(0x400, k)

    d = f(F(0x400) - F(0x174))
    k = f(0.3) if d >= 0.0 else f(-0.3)
    k = f(k - d * -4.0)
    k = f(k - F(0x174) * 3.0)
    k = f(k * dt)
    if not d >= 0.0:
        if not k >= d:
            k = d
    elif k > d:
        k = d
    P(0x174, f(k + F(0x174)))


def _pedals(m, a, dt):
    """0x42b4fa..0x42ba0e: throttle +0x228 and brake +0x22c from the speed error
    against the target speed +0x3fc; launch control +0x2b8."""
    F = lambda o: m.f32(a + o)
    def P(o, v):
        m.put_f32(a + o, v)
    def PI(o, v):
        m.put_u32(a + o, v & 0xffffffff)
    if m.i32(a + 0x14) < 2 and m.i32(G_MODE) != 5:
        PI(0x3e8, 0)
    if m.u32(a + FL) & 0x1000:
        PI(0x3fc, 0)
    fl = m.u32(a + FL)
    sff = F(0x3fc)
    if not _isnz(sff):
        if fl & 0x1000:
            P(0x22c, f(0.3 - f(float(m.i16(a + 0x50))) * -0.1))
        elif F(0x238) > 0.1 or m.i32(a + 0x3f4) == 2:
            P(0x22c, 1.0)
        else:
            PI(0x22c, 0x3dcccccd)
        PI(0x228, 0)
        PI(0x244, 0)
        PI(0x2b8, 0)
    else:
        spd = F(0x238)
        pct = f(ph._div(spd * 100.0, sff))
        acc = f(ph._div(spd - F(0x240), dt))
        e = ph._i32(ph._ftol(pct) - 100)
        ok = 0
        PI(0x22c, 0)
        if e < -10:
            P(0x228, 1.0)
            if e < -30:
                ok = m.i32(a + 0x3e8)
        elif e > 2:
            k = f(float(e - 2))
            v = f(k * 0.5)
            P(0x22c, v)
            if v > 1.0:
                P(0x22c, 1.0)
            if e > 5:
                PI(0x228, 0)
            else:
                v = f(F(0x228) - (k * dt) * 5.0)
                P(0x228, v)
                if not v >= 0.0:
                    PI(0x228, 0)
        else:
            k = f(abs(f(float(e))))
            if e < 0:
                v = f(F(0x228) - ((k - acc) * dt) * -0.5)
                P(0x228, v)
                if v > 1.0:
                    P(0x228, 1.0)
            else:
                v = f(F(0x228) - ((acc + k) * dt) * 0.5)
                P(0x228, v)
                if not v >= 0.0:
                    PI(0x228, 0)
        fl = m.u32(a + FL)
        wheels = bin(fl & 0xf).count('1')
        if wheels == 3 and ph._div(F(0x238), F(0x3fc)) > 0.7:
            wheels = 2
        if (not ((F(0x1b0) * F(0x184)) * m.f32(G_GRIP)) * 3.0 > F(0x1a8)
                or fl & 0x400 or wheels < 3):
            ok = 0
            PI(0x228, 0)
        if m.i32(a + 0x448) >= 0:
            ok = 0
            PI(0x228, 0)
            if not F(0x22c) >= 0.4:
                PI(0x22c, 0x3ecccccd)
        if not F(0x2b8) >= 0.0:
            if F(0x280) > 0.8:
                ok = 0
        elif F(0x280) > (0.2 if m.i32(a + 0x444) != 0 else 0.5):
            ok = 0
        gear = m.i16(a + 0x220)
        if gear < 2:
            ok = 0
        if not ok:
            P(0x2b8, 0.5)
        elif F(0x2b8) >= 0.0 and m.u32(a + 0x270) != 0:
            P(0x2b8, f(F(0x2b8) - m.f32(G_DT2)))
        if m.i32(G_MODE) == 4 and gear > 2:
            pl = m.i32(G_PLAYER)
            if (pl < 0 or m.i32(_car(pl) + 0x14) > 1) and F(0x228) > 0.5:
                P(0x228, 0.5)
    k = F(0x268)
    w = f(F(0x51c) - 0.5)
    if not w >= 0.0:
        w = 0.0
    if w > 0.5:
        w = 0.5
    k = f((1.0 - w * 1.95) * k)
    k = f(ph._div(F(0x264) * F(0x1b0), k))
    if m.u32(a + FL) & 0x2000:
        k = f(k * 0.4)
    v = f(k * F(0x22c))
    P(0x22c, v)
    if v > 1.0:
        P(0x22c, 1.0)
    if F(0x228) > 1.0:
        P(0x228, 1.0)


# ---------------------------------------------------------------- frame order
camera_hook = None    # set to f(m, fx) to run the camera (tools/camera.py) before the frame's tail


def after_physics(m, fx=None):
    """0x41ffc2..0x42019f and 0x421990..0x421cc5: after every car's physics step: wrecked-car
    count, road point +0xec, offset across the road +0x414, laps and timers, positions, the
    frame's tail (frame_tail: items, object pools, target lock; fx as for item_frame), pit stops,
    consequences of the damage."""
    env = ph.Env(mem=m)
    n = m.i32(CAR_COUNT)
    m.put_u32(G_WRECKED, sum(1 for c in range(n) if m.u32(_car(c) + FL) & 0x20000))   # 0x41ffc2
    for c in range(n):
        a = _car(c)
        x, y, z = m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4)
        r = ph.road_segment(env, x, y, z, m.i32(a + 0xec))
        m.put_u32(a + 0xec, r & 0xffffffff)
        m.put_f32(a + 0x414, f(road_offset(m, x, y, z, r)))
        lap_update(m, c)
    ranking(m)
    if camera_hook is not None:      # 0x4201a4..0x421982: the camera car's sounds and the camera
        camera_hook(m, fx)
    frame_tail(m, fx)
    if m.i32(G_MODE) != 4:
        for c in range(n):
            pit_stop(m, c)
    car_damage(m, fx)


def car_damage(m, fx=None):
    """0x421a03..0x421cc5: the cars' 12 damage values +0x514.. (1 = 100 %). Value 1 at
    100 % bursts a tyre (flags 0x18000), values 0, 4 and 8 put the car out of the race
    (0x20000); every value is limited to 1. Without the damage option (0x20000), in mode 1,
    in a replay and for a car taken over by the network they are cleared instead. With the
    announcer (option 0x400000): sound 0x18 out of the race, 0x17 / 0x19 above 95 / 80 %
    (+0x4e0 = the level announced). fx(address, *args) gets the sound calls."""
    call = fx or (lambda *a: -1)
    cam, mode, word = m.i32(G_VIEW), m.i32(G_MODE), m.u32(G_OPTIONS)
    for c in range(m.i32(CAR_COUNT)):
        a = _car(c)
        fl = was = m.u32(a + FL)
        worst = 0.0
        for k in range(12):
            d = a + 0x514 + 4 * k
            v = m.f32(d)
            if fl & 0x80000 or m.u32(0x4d465c) or not word & 0x20000 or m.u32(0x4ba188) or mode == 1:
                m.put_u32(d, 0)
                continue
            if k in (0, 4, 8) and v > worst:
                worst = v
            if not v >= 1.0:
                continue
            if k == 1 and fl & 0x18000 != 0x18000:
                fl |= 0x18000
                m.put_u32(a + FL, fl)
                call(0x452540, 6, 0, 1, 1.0 if c == cam else 0.5)
                if c == cam:
                    hud_message(m, 0x46d7a0)
                call(0x43b610, 6, m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4), 40.0, 1.0)
            elif k in (0, 4, 8):
                fl |= 0x20000
                m.put_u32(a + FL, fl)
                if c == cam:
                    m.put_u32(0x4990c0, 1)
            m.put_f32(d, 1.0)
        worst = min(worst, 1.0)
        if not word & 0x400000:
            continue
        alone = m.f32(G_TIME) > 1.0 and c == cam and mode == 0
        if (was ^ fl) & 0x20000 and c == cam and mode != 4:
            call(0x452540, 0x18, 0, 3, 1.0)
            m.put_f32(a + 0x4e0, 1.0)
        elif not alone:
            m.put_f32(a + 0x4e0, worst)
        elif worst >= 0.8:
            level = 0.95 if worst >= 0.95 else 0.8
            if m.f32(a + 0x4e0) < level and call(0x452540, 0x17 if level > 0.9 else 0x19, 0, 3, 1.0) >= 0:
                m.put_f32(a + 0x4e0, worst)


G_SESSION_END = 0x4ab838     # i16 per player slot: != 0 ends the race loop


def race_clock(m):
    """0x422bd9 and 0x422d0e (frame end, after the next frame time is set): the start
    countdown G_END (< 0) runs up to 0; once the race is over (G_END > 0, set by the lap
    logic) it keeps counting, and 10 s later the player slot's end word is set."""
    if m.f32(G_END) < 0.0:
        m.put_f32(G_END, f(m.f32(G_DT2) + m.f32(G_END)))
        if not m.f32(G_END) < 0.0:
            m.put_f32(G_END, 0.0)
    if m.f32(G_END) > 0.0:
        m.put_f32(G_END, f(m.f32(G_DT2) + m.f32(G_END)))
        if m.f32(G_END) > 10.0:
            o = G_SESSION_END + 2 * m.i16(0x4d3e40)
            if m.i16(o) == 0:
                m.write(o, (0xffff).to_bytes(2, 'little'))


class _World:                 # what cars._car_constants needs (typed + raw memory)
    def __init__(self, m):
        self.m, self.mem = m, m.m


def power_timers(m):
    """0x41f9e7..0x41fac0, per car: the item timer +0x98 (seconds, counts down to 0)
    sets the power factor +0x90: 0.5 while it runs, ramping back to 1.0 over its first
    and last second; 1.0 without it. A changed factor (+0x94 = last) recomputes the
    car's constants (0x4253c0, cars.py)."""
    import cars
    dt = m.f32(G_DT)
    for c in range(m.i32(CAR_COUNT)):
        a = _car(c)
        t = m.f32(a + 0x98)
        if t > 0.0:
            t = f(t - dt)
            if t < 0.0:
                t = 0.0
            m.put_f32(a + 0x98, t)
            k = 0.5
            if t > 14.0:
                k = f(1.0 - (15.0 - t) * 0.5)
            if t < 1.0:
                k = f(1.0 - t * 0.5)
            m.put_f32(a + 0x90, k)
        else:
            m.put_u32(a + 0x90, 0x3f800000)
        x, y = m.f32(a + 0x90), m.f32(a + 0x94)
        if x == x and y == y and x != y:                 # fcomp: C3 on equal or NaN
            m.put_u32(a + 0x94, m.u32(a + 0x90))
            cars._car_constants(_World(m), c)


def before_physics(m, dt, now=None, fx=None):
    """Start of a frame: frame time dt, race clock, start countdown and finish clock
    (race_clock), the CD music poll when `now` (GetTickCount, ms) is given, item power timers (power_timers), slipstream 0x43a060, road extents
    0x428ee0, game mode 4 rivalry (0x41fad8), the start flag 0x40000 and each
    computer car's driver 0x429570 (0x41fbe5..0x41ff53). The player's car (0x4ab8c0)
    keeps the inputs set from outside."""
    m.put_f32(G_DT, dt)
    m.put_f32(G_DT2, dt)
    m.put_f32(G_TIME, f(m.f32(G_TIME) + dt))
    race_clock(m)
    if now is not None:
        music_poll(m, now)
    power_timers(m)
    slipstream(m)
    road_extents(m)
    n, pl = m.i32(CAR_COUNT), m.i32(G_PLAYER)
    if m.i32(G_MODE) == 4 and m.u32(0x4c5b00) == 0:
        t = f(m.f32(0x4ab8b0) + m.f32(G_DT))
        m.put_f32(0x4ab8b0, t)
        if t >= 0.5:
            m.put_f32(0x4ab8b0, f(t - 0.5))
            low, k = 0, 2.0
            for c in range(n):
                v = m.f32(_car(c) + 0x524)
                if c == pl:
                    v = v - 0.2
                    if k > v:
                        low, k = c, f(v)
                elif not v >= k:
                    low, k = c, v
            for c in range(n):
                if not m.u32(_car(c) + FL) & 0x20000 and c != pl:
                    o = _car(c) + 0x4b4 + 2 * low
                    m.write(o, ((m.i16(o) + 1) & 0xffff).to_bytes(2, 'little'))
    driver_loop(m, fx=fx)


class _MemEnv(ph.Env):
    """physics.Env whose random numbers come from the game seed in memory."""
    def __init__(self, m, fx=None):
        super().__init__(mem=m)
        self._fx = fx

    def rand(self):
        return _rand(self.mem)

    def fx(self, kind, *args):
        if self._fx:
            self._fx(kind, *args)


def wreck_smoke(m, c, fx=None):
    """0x41fc89..0x41ff33, a wrecked car (flag 0x20000) instead of a driver: throttle
    +0x228 = 0, brake +0x22c = 0.5, +0x2b8 = 0, then the smoke timer +0x574 runs down
    by dt and every 0.1 s spawns a smoke particle at a random point of the car's box
    (5 random numbers, plus spawn_particle's own 2)."""
    a = _car(c)
    m.put_u32(a + 0x228, 0)
    m.put_f32(a + 0x22c, 0.5)
    m.put_u32(a + 0x2b8, 0)
    t = f(m.f32(a + 0x574) - m.f32(G_DT))
    m.put_f32(a + 0x574, t)
    if t >= 0.0:
        return
    env = _MemEnv(m, fx)
    F = lambda o: m.f32(a + o)
    while True:
        m.put_f32(a + 0x574, f(F(0x574) - -0.1))
        l20 = f((float(f(float(_rand(m) % 1000))) * F(0x6c)) * 0.002 - F(0x6c))
        l24 = f(F(0x70) - (float(f(float(_rand(m) % 1000))) * (F(0x74) - F(0x70))) * -0.001)
        l30 = F(0x18c)
        x = f(((l24 * F(0xf8) + l30 * F(0xf4)) + l20 * F(0xf0)) + F(0xac))
        y = f(((l30 * F(0x100) + l20 * F(0xfc)) + l24 * F(0x104)) + F(0xb0))
        z = f(((l24 * F(0x110) + l30 * F(0x10c)) + l20 * F(0x108)) + F(0xb4))
        sa = f(float(_rand(m) & 0xff) / 128.0 - 1.0)
        sb = f(float(_rand(m) & 0x1f) / 15.0)
        sc = float(_rand(m) & 0xf)
        vx = f(F(0x114) * 10.0 - (x - F(0xac)) * -0.05)
        vy = f(f(sc - -7.0) - F(0x118) * -10.0)
        vz = f(F(0x11c) * 10.0 - (z - F(0xb4)) * -0.05)
        ph.spawn_particle(env, x, y, z, vx, vy, vz, f(sa - -4.5), f(sb - -3.0), 0)
        if F(0x574) >= 0.0:                  # loops on less or NaN (C0)
            break


input_source = None    # f(m): the player's input poll 0x448e30 (key bits, axes); None = keep them


def player_controls(m, c, fx=None):
    """0x428340, the player's car c: tools/controls.py."""
    import controls
    controls.player_controls(m, c, fx)


def driver_loop(m, ai=None, fx=None):
    """0x41fbe5..0x41ff53, per car: the start flag 0x40000 goes off once the countdown
    is over (mode 5: only for the 0x4ab88c car, or after 15 s), then a wrecked car (flag
    0x20000) gets wreck_smoke instead of a driver, else the driver (computer
    cars: driver_ai, or `ai` if given; the player's car: player_controls
    0x428340, after `input_source(m)` if set, which stands for the routine's input poll
    0x448e30 and writes its outputs), then the car-contact flag 0x4000 goes off."""
    ai = ai or driver_ai
    n, pl = m.i32(CAR_COUNT), m.i32(G_PLAYER)
    for c in range(n):
        a = _car(c)
        fl = m.u32(a + FL)
        if fl & 0x40000 and m.f32(G_END) >= 0.0:
            if m.i32(G_MODE) != 5 or c == m.i32(0x4ab88c) or m.f32(G_TIME) > 15.0:
                m.put_u32(a + FL, fl & 0xfffbffff)
        fl = m.u32(a + FL)
        if fl & 0x20000:
            wreck_smoke(m, c, fx)
        elif c == pl:
            if input_source:
                input_source(m)
            player_controls(m, c, fx)
        elif not fl & 0x80000:
            ai(m, c)
        m.put_u32(a + FL, m.u32(a + FL) & 0xffffbfff)    # 0x41ff3f: car contact flag 0x4000 off


G_NET, G_NET_HOST, G_DEMO = 0x4ba188, 0x4c5b00, 0x4c5b04  # network mode, network game, demo / attract
G_PLAYER_SLOT, G_REC_FLAG = 0x4d3e40, 0x4d8338            # i16 local player's driver, record-lap mode (autopilot)
G_MUSIC_ON, G_MUSIC_RANDOM, G_MUSIC_TRACK = 0x46f5e0, 0x46f5cc, 0x46f5c8


G_OPTS = 0x4d3e14            # menu race options: +0 track folder (12 B), +0xc level (12 B), i16 fields below
G_NDRIVERS = 0x4c66cc
OPTS_SIZE = 0x4c                 # options block 0x4d3e14..0x4d3e60
G_GRAV, G_ROLL = 0x4ab8a8, 0x4ab848


def _cstr(m, a, n=32):
    return bytes(m.m.read(a, n)).split(b'\0')[0].decode('latin1')


def race_setup(m, ndrivers=None):
    """0x423080 up to the level load: the menu's race options (0x4d3e14..) into the race
    globals. Returns (track folder, level name), or None where the original gives up
    (mode 5 without a driver on grid position 1). i16 options: +0x18 mirror, +0x1a
    reversed track ('R' level, other grid layout), +0x1c race conditions (0 day, 1 night,
    2 rain, 3 snow, 4 fog, 5 evening, 6 morning; 2 / 3 give every driver wet tyres, driver
    i16 +0x5c), +0x1e game mode, +0x20 laps, f32 +0x24 time limit (0 = none), +0x3e
    start view mode 0x4990c0, +0x3c opponent strength % (0x46d254 and the AI factor
    G_GRIP 0x4af528; mode 0 only, else 100), +0x44 gravity %,
    +0x46 roll %. Modes: 1 and 4 set 0x4ab89c = 1 / 2, 5 makes the grid-position-1 car
    0x4ab88c, 2 / 3 are network games (gravity 1.8, roll 1.0, driver 0 tuning cleared),
    6 / 7 the demo (2 / 1 laps). Screen and debug-overlay calls are left out."""
    import cars
    o = lambda k: m.i16(G_OPTS + k)
    if ndrivers is not None:
        if ndrivers > 8:
            ndrivers = 8
            m.put_u32(G_NDRIVERS, 8)
        if ndrivers > 0:
            for c in range(m.i32(G_NDRIVERS)):
                auto = 1 if o(0x1c) in (2, 3) else 0    # wet tyres for rain / snow
                m.write(0x4c5b88 + cars.DRIVER_SIZE * c, struct.pack('<h', auto))
    if o(0x1e) == 0 and m.u32(G_OPTIONS) & 0x1000000 and not m.u32(G_NET_HOST):
        raise NotImplementedError('the single-driver race path 0x42311a is not ported')
    if m.m.read(0x4d4658, 1)[0] & 2:                      # debug: the player's driver gets the name at 0x46d8c4
        name = bytes(m.m.read(0x46d8c4, 64)).split(b'\0')[0] + b'\0'
        m.m.write(cars.DRIVERS + cars.DRIVER_SIZE * o(0x2c), name)
    nd = m.i32(G_NDRIVERS)
    m.put_u32(0x4d3e4c, 0)
    m.write(0x4d3e54, bytes(2))
    mode = o(0x1e)
    m.put_u32(0x4b2d98, o(0x18) & 0xffffffff)
    m.put_u32(0x4b2fb4, o(0x1c) & 0xffffffff)
    m.put_u32(0x4990c0, o(0x3e) & 0xffffffff)
    m.put_u32(0x4b2dcc, o(0x1a) & 0xffffffff)
    m.put_u32(G_MODE, mode & 0xffffffff)
    t = m.f32(G_OPTS + 0x24)
    if t == 0.0 or t != t:                      # fcomp: C3 on equal or NaN
        m.put_u32(0x4ab868, 0)
    else:
        m.put_u32(0x4ab868, 1)
        m.put_u32(0x4ab874, m.u32(G_OPTS + 0x24))
    if mode == 0:
        m.put_u32(0x46d254, o(0x3c) & 0xffffffff)
        m.put_f32(G_GRIP, f(f(float(o(0x3c))) * 0.01))
    else:
        m.put_u32(G_GRIP, 0x3f800000)
        m.put_u32(0x46d254, 100)
    m.put_u32(0x4ab89c, 0)
    m.put_f32(G_GRAV, f(f(float(o(0x44))) * 0.01))
    m.put_u32(0x4ab88c, 0xffffffff)
    m.put_u32(G_DEMO, 0)
    m.put_u32(G_LAPS, o(0x20) & 0xffffffff)
    m.put_f32(G_ROLL, f(f(float(o(0x46))) * 0.01))
    m.put_u32(G_NET, 0)
    net = 0
    if mode == 1:
        m.put_u32(0x4ab89c, 1)
    elif mode == 2:
        net = 1
        m.put_u32(G_NET, 1)
    elif mode == 3:
        net = 2
        m.put_u32(0x4ab89c, 1)
        m.put_u32(G_NET, 2)
    elif mode == 4:
        m.put_u32(0x4ab89c, 2)
    elif mode == 5:
        for c in range(nd):
            if m.i16(cars.DRIVERS + 0x92 + cars.DRIVER_SIZE * c) == 1:
                m.put_u32(0x4ab88c, c)
                break
        else:
            return None
    elif mode == 6:
        m.put_u32(G_DEMO, 1)
        m.put_u32(G_LAPS, 2)
    elif mode == 7:
        m.put_u32(G_DEMO, 1)
        m.put_u32(G_LAPS, 1)
    if net:
        m.put_u32(G_GRAV, 0x3fe66666)
        m.put_u32(G_ROLL, 0x3f800000)
        m.m.write(0x4c5b76, bytes(14))          # driver 0's tuning
    level = _cstr(m, G_OPTS + 0xc)
    if o(0x1a):
        level = 'R' + level[1:]
    return _cstr(m, G_OPTS), level


G_CD_TOC, G_MUSIC_END = 0x52adc0, 0x5258c8   # u32 per CD track (minutes | seconds << 8), end time (ms)


def music_track(m, track=1, now=None):
    """0x454bb0 without the CD playback: with CD music on and option 0x4000, a random
    track 1..4 other than the last one (one or more draws from the race generator),
    else `track`. With `now` (the GetTickCount value, ms) also the track's end time
    G_MUSIC_END = now + (length from the CD's track table G_CD_TOC - 0.5 s); `now` may
    be a function of the call ('pick' here, 'poll' in music_poll) returning that value,
    called only where the game reads the clock. Returns the track, or None when no
    music starts."""
    if not m.u32(G_MUSIC_ON) or not m.u32(G_OPTIONS) & 0x4000:
        return None
    if m.u32(G_MUSIC_RANDOM):
        while True:
            track = ((_rand(m) >> 4) & 3) + 1
            if track != m.i32(G_MUSIC_TRACK):
                break
    m.put_u32(0x46f5c4, track)
    m.put_u32(G_MUSIC_TRACK, track)
    if now is not None:
        if callable(now):
            now = now('pick')                              # GetTickCount at 0x454c2c
        toc = m.u32(G_CD_TOC + 4 * track)
        secs = f(float((toc & 0xff) * 60 + (toc >> 8)))
        m.put_u32(G_MUSIC_END, (now + ph._ftol(secs - 0.5) * 1000) & 0xffffffff)
    return track


def music_length_ms(m, track):
    """The part of G_MUSIC_END that music_track adds to `now` for `track`."""
    toc = m.u32(G_CD_TOC + 4 * track)
    return ph._ftol(f(float((toc & 0xff) * 60 + (toc >> 8))) - 0.5) * 1000


def music_poll(m, now):
    """0x454c90 (frame end, 0x422d07): once GetTickCount `now` is past the track's end
    time, the next track (music_track: a random one draws from the race generator, so
    the CD's track lengths and the wall clock reach the race)."""
    if not m.u32(G_MUSIC_ON) or not m.u32(G_OPTIONS) & 0x4000 or m.i32(0x46f5c4) < 0:
        return
    t = now('poll') if callable(now) else now              # GetTickCount at 0x454cb2
    if m.u32(G_MUSIC_END) < (t & 0xffffffff):
        music_track(m, m.i32(0x46f5c4), now)


def item_slots(m):
    """0x444b80: per car the number of the driver's 22 item slots in use (+0x3dc) and
    the first of them (+0x3da, -1 none); for the player, the slot holding each of the 8
    item kinds (0x4ab850.., -1 none)."""
    import cars
    for c in range(m.i32(CAR_COUNT)):
        D = cars.DRIVERS + 0x96 + cars.DRIVER_SIZE * c
        used = [j for j in range(22) if m.i16(D + 8 * j) >= 0]
        m.write(_car(c) + 0x3da, struct.pack('<hh', used[0] if used else -1, len(used)))
    D = cars.DRIVERS + 0x96 + cars.DRIVER_SIZE * m.i32(G_PLAYER)
    for k in range(8):
        v = -1
        for j in range(22):
            if m.i16(D + 8 * j) == 0 and m.i16(D + 8 * j + 6) == k:
                v = j
                break
        m.write(0x4ab850 + 2 * k, struct.pack('<h', v))


# ---- Items (option 0x40) ------------------------------------------------------------
# Each driver has 22 item slots of 8 bytes at driver +0x96 (DRV_SLOTS + 372 * car):
# i16 state (-1 empty, 0 ready, 1 in use, -2 used up, -3 none left), i16 count,
# i16 'uses' (>= 100 ends the item), i16 kind. 0x44a1d0 fills them when the items
# option 0x40 is on. Only slots 0, 3, 4, 9, 10 and 11 do anything while in use:
#   0, 3   every 1/6 s an effect object (0x447050, kind 0 / 1) from 8 units ahead
#   4      for 5 s: hits cars within 10 units (box test), flag 0x10000 / 0x8000
#   9      7 s, then clears the car's flags 0x18000 (+ HUD message for the camera car)
#   10     5 s timer only
#   11     5 s: velocity += forward (+0xf4/+0x100/+0x10c) * dt * -19.62
DRV_SLOTS = 0x4c5bc2                                    # cars.DRIVERS + 0x96
G_FX_COUNT, G_FX, FX_SIZE = 0x4c47f0, 0x4c47f8, 0x48   # effect objects (max 32), moved by 0x447210
G_PICKUPS, G_PICKUP, PICKUP_SIZE = 0x4c42a4, 0x4c42b0, 0x54   # 16 track objects; +6 i16 car
G_DEBUG = 0x4d4658                                      # debug bits (bit 0: endless items)
ITEM_COUNTS = 0x46e358                                  # i16 [22]: each slot's full count (exe data)
# per active slot: (sound channel field, network object field)
_ITEM_CH = {0: (0x740, 0x75c), 3: (0x744, 0x760), 4: (0x748, 0x764),
            11: (0x74c, 0x768), 10: (0x750, 0x76c), 9: (0x754, 0x770)}


_ITEM_READY = (8, 0, 6, 5, 13, 20, 1, 9, 2, 7, 3, 4, 11, 10, 16, 19, 18, 17, 15)
_ITEM_KIND = ((8, 0), (0, 1), (6, 2), (5, 3), (13, 4), (20, 5), (1, 6), (9, 7))


def give_items(m, d):
    """0x44a1d0 (front end, before the race): driver d's 22 slots emptied (state and
    kind -1), +0x56 = the 0x4000000 option bit; with items on 19 slots ready (12, 14
    and 21 stay empty) with their full counts and 8 kinds set. Then +0x62..+0x79 of
    all 8 drivers cleared."""
    D = DRV_SLOTS + 372 * d
    for j in range(22):
        _w16(m, D + 8 * j, -1)
        _w16(m, D + 8 * j + 6, -1)
    _w16(m, D - 0x96 + 0x56, 1 if m.u32(G_OPTIONS) & 0x4000000 else 0)
    if m.u32(G_OPTIONS) & 0x40:
        for j in _ITEM_READY:
            _w16(m, D + 8 * j, 0)
        for j, k in _ITEM_KIND:
            _w16(m, D + 8 * j + 6, k)
        for j in range(22):
            m.write(D + 8 * j + 2, m.read(ITEM_COUNTS + 2 * j, 2))
    for e in range(8):
        m.write(DRV_SLOTS - 0x96 + 0x62 + 372 * e, bytes(24))


def no_fx(name, *args):
    """Default for the presentation calls of the item code (sound 0x452xxx, replay
    events 0x43b610 / 0x43b6b0): nothing happens, no sound channel is free."""
    return -1 if name in ('sound_start', 'sound_play') else None


def hud_message(m, text):
    """0x422f20: show the text (pointer) for 4 s."""
    m.put_u32(G_MSG_TIME, 0x40800000)
    m.put_u32(G_MSG, text)


def _w16(m, a, v):
    m.write(a, struct.pack('<h', (v + 0x8000) % 0x10000 - 0x8000))


def effect_spawn(m, x, y, z, dx, dy, dz, kind, car, road, mat):
    """0x447050: a new effect object (first free one of 32; none when 32 are in use):
    i16 kind, i16 car, i16 road point, position +8, velocity +0x14 = direction * 300,
    +0x20 = 0.4, the car's 3x3 matrix (9 floats from mat) at +0x24. Kind 1 scatters
    the direction by up to +-0.032 per axis (3 random draws) and normalises it."""
    if m.i32(G_FX_COUNT) >= 32:
        return
    for i in range(32):
        e = G_FX + FX_SIZE * i
        if m.i16(e) < 0:
            break
    else:
        return
    if kind == 1:
        dx = f(((_rand(m) & 0xff) - 0x80) * 0.00025 + dx)
        dy = f(((_rand(m) & 0xff) - 0x80) * 0.00025 + dy)
        dz = f(((_rand(m) & 0xff) - 0x80) * 0.00025 + dz)
        n = f(_sqrt(dx * dx + dy * dy + dz * dz))
        dx, dy, dz = f(ph._div(dx, n)), f(ph._div(dy, n)), f(ph._div(dz, n))
    m.put_u32(G_FX_COUNT, (m.i32(G_FX_COUNT) + 1) & 0xffffffff)
    _w16(m, e, kind)
    _w16(m, e + 2, car)
    m.put_f32(e + 0x14, f(dx * 300.0))
    m.put_f32(e + 0x18, f(dy * 300.0))
    m.put_f32(e + 0x1c, f(dz * 300.0))
    m.put_f32(e + 8, x)
    m.put_f32(e + 0xc, y)
    m.put_f32(e + 0x10, z)
    m.write(e + 0x24, m.read(mat, 36))
    _w16(m, e + 4, ph._i32(road))
    m.put_f32(e + 0x20, f(120.0 / 300.0))


def item_use(m, c):
    """0x443ef0: car c fires its current item (+0x3da): an in-use slot 0 or 3 stops."""
    j = m.i16(_car(c) + 0x3da)
    if j < 0:
        return
    s = DRV_SLOTS + 372 * c + 8 * j
    if m.i16(s) == 1 and j <= 21 and j in (0, 3):
        _w16(m, s, 0)


def _item_hits(m, c, a, s, fx):
    """0x4444bc..0x44488f (slot 4): every other car whose box (4 bottom corners at the
    height of its +0x13c + +0x154, all grown by +0x18c) reaches into this car's box
    within 100 units gets flag 0x10000 (hit from the front half) or 0x8000; a new
    hit plays sound 0xc, logs a replay event and ends the item (state 0)."""
    n = m.i32(CAR_COUNT)
    F = m.f32
    for o_i in range(n):
        if o_i == c:
            continue
        o = _car(o_i)
        dx, dy, dz = f(F(o + 0xac) - F(a + 0xac)), f(F(o + 0xb0) - F(a + 0xb0)), f(F(o + 0xb4) - F(a + 0xb4))
        if dx * dx + dy * dy + dz * dz >= 10000.0:
            continue
        g = F(o + 0x18c)
        L30, L20 = f(F(a + 0x6c) + g), f(F(a + 0x74) + g)
        L1c, L24 = f(F(a + 0x70) - g), f(F(a + 0x18c) + g)
        h = f(F(o + 0x13c) + F(o + 0x154) + g)
        for k in range(4):
            if k & 2:
                u, w = F(o + 0x144), F(o + 0x14c)
            else:
                u, w = F(o + 0x138), F(o + 0x140)
            if not k & 1:
                u = -u
            px = f(h * F(o + 0xf4) + w * F(o + 0xf8) + F(o + 0xf0) * u + F(o + 0xac))
            py = f(u * F(o + 0xfc) + h * F(o + 0x100) + w * F(o + 0x104) + F(o + 0xb0))
            pz = f(w * F(o + 0x110) + u * F(o + 0x108) + h * F(o + 0x10c) + F(o + 0xb4))
            rx, ry, rz = f(px - F(a + 0xac)), f(py - F(a + 0xb0)), f(pz - F(a + 0xb4))
            lx = f(rz * F(a + 0x108) + ry * F(a + 0xfc) + F(a + 0xf0) * rx)
            lz = f(rz * F(a + 0x10c) + ry * F(a + 0x100) + rx * F(a + 0xf4))
            ly = f(rx * F(a + 0xf8) + rz * F(a + 0x110) + ry * F(a + 0x104))
            if not lz >= 0.0 or lz >= L24 or lx >= L30 or not lx > -L30 or ly >= L20 or not ly > L1c:
                continue
            side = ((F(a + 0xac) - F(o + 0xac)) * F(o + 0xf0) + (F(a + 0xb0) - F(o + 0xb0)) * F(o + 0xfc)
                    + (F(a + 0xb4) - F(o + 0xb4)) * F(o + 0x108))
            bit = 0x10000 if f(side) >= 0.0 else 0x8000
            fl = m.u32(o + FL)
            if fl & bit == bit:
                break
            m.put_u32(o + FL, fl | bit)
            if m.u32(G_NET_HOST):
                raise NotImplementedError('network item hit (0x44c910, 0x44bf30) is not ported')
            ch = fx('sound_start', 0xc, 0, 2)                    # 0x452580
            if ch >= 0:
                fx('sound_pos', ch, px, py, pz)                  # 0x452b70
                fx('sound_volume', ch, 40.0)                     # 0x4527b0
                fx('sound_pitch', ch, 1.0)                       # 0x452800
            fx('replay_sound', 0xc, px, py, pz, 40.0, 1.0)       # 0x43b610
            _w16(m, s, 0)
            break


def item_frame(m, fx=None):
    """0x443fa0 (render part of the frame, after the ranking): per car with items
    (+0x3dc > 0, not flag 0x80000): +0x578 = 1 if the first item slot is 20 and a
    track object (pickup pool) belongs to the car; then the 22 slots: those in use
    run their effect (see above); any slot not in use with 'uses' >= 100 is used up
    (-2), with no count left it is -3, and its sound channel / network object are
    released. Debug bit 0 refills the counts. fx: presentation calls (no_fx)."""
    fx = fx or no_fx
    dt = m.f32(G_DT)
    dbg = m.m.read(G_DEBUG, 1)[0] & 1
    for c in range(m.i32(CAR_COUNT)):
        a = _car(c)
        if m.u32(a + FL) & 0x80000 or m.i16(a + 0x3dc) <= 0:
            continue
        _w16(m, a + 0x578, 0)
        if m.i16(a + 0x3da) == 0x14 and m.i32(G_PICKUPS) > 0:
            for i in range(16):
                e = G_PICKUP + PICKUP_SIZE * i
                if m.i16(e) >= 0 and m.i16(e + 6) == c:
                    _w16(m, a + 0x578, 1)
                    break
        for j in range(22):
            s = DRV_SLOTS + 372 * c + 8 * j
            st = m.i16(s)
            if st < 0:
                if dbg and st == -3:
                    _w16(m, s, 0)
                continue
            if st == 1 and j in _ITEM_CH:
                ch = m.i32(a + _ITEM_CH[j][0])
                if ch >= 0:
                    fx('sound_pos', ch, m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4))
                if j in (0, 3):
                    t = f(m.f32(a + 0x4ec) - dt)
                    m.put_f32(a + 0x4ec, t)
                    if not t > 0.0:
                        while True:
                            m.put_f32(a + 0x4ec, f(m.f32(a + 0x4ec) - -0.16666666666666666))
                            x = f(m.f32(a + 0xac) - m.f32(a + 0xf4) * -8.0)
                            y = f(m.f32(a + 0xb0) - m.f32(a + 0x100) * -8.0)
                            z = f(m.f32(a + 0xb4) - m.f32(a + 0x10c) * -8.0)
                            effect_spawn(m, x, y, z, m.f32(a + 0xf8), m.f32(a + 0x104), m.f32(a + 0x110),
                                         0 if j == 0 else 1, c, m.u32(a + 0xec), a + 0xf0)
                            _w16(m, s + 2, m.i16(s + 2) - 1)
                            if m.i16(s + 2) <= 0:
                                _w16(m, s, 0)
                            if m.u32(a + FL) & 0x21000:
                                _w16(m, s, 0)
                            if m.f32(a + 0x4ec) > 0.0:
                                break
                else:
                    o, lim = {10: (0x4f8, 5.0), 9: (0x4fc, 7.0), 11: (0x4f4, 5.0), 4: (0x4f0, 5.0)}[j]
                    t = f(dt + m.f32(a + o))
                    m.put_f32(a + o, t)
                    if t >= lim:                                  # fcomp, C0 clear (NaN counts as less)
                        _w16(m, s, 0)
                        if j == 9:
                            m.put_u32(a + FL, m.u32(a + FL) & 0xfffe7fff)
                            if c == m.i32(G_VIEW):
                                hud_message(m, 0x46d950)
                    elif j == 11:
                        k = f(dt * -19.62)
                        for v, d in ((0x114, 0xf4), (0x118, 0x100), (0x11c, 0x10c)):
                            m.put_f32(a + v, f(m.f32(a + d) * k + m.f32(a + v)))
                    elif j == 4:
                        _item_hits(m, c, a, s, fx)
            if m.i16(s + 4) >= 100:
                _w16(m, s, -2)
            if m.i16(s) == 1:
                continue
            if dbg:
                _w16(m, s + 2, m.i16(ITEM_COUNTS + 2 * j))
            if m.i16(s + 2) <= 0:
                _w16(m, s, -3)
            if j in _ITEM_CH:
                cf, nf = _ITEM_CH[j]
                ch = m.i32(a + cf)
                if ch >= 0:
                    fx('sound_stop', ch)                               # 0x452760
                    fx('replay_stop', -1, ch, m.u32(a))                # 0x43b6b0
                    m.put_u32(a + cf, 0xffffffff)
                if m.u32(a + nf):
                    raise NotImplementedError('network item release (0x44bfb0) is not ported')


G_LOCK, G_CROSSHAIR = 0x4c3190, 0x4c42ac              # player's locked target car, crosshair kind
_CROSSHAIR = {0: 1, 3: 1, 8: 1, 6: 3, 7: 3, 13: 2, 14: 2, 15: 2, 16: 2, 17: 2, 18: 2, 19: 2, 21: 2}


def precip_frame(m, fx=None):
    """0x412a70: the rain / snow particles around the camera car (tools/tail_412a70.py)."""
    import tail_412a70
    tail_412a70.precip_frame(m, fx)


def target_lock(m, fx=None):
    """0x447d00: the player's crosshair and lock-on search (tools/tail_lock.py)."""
    import tail_lock
    tail_lock.target_lock(m, fx)


DUST, DUST_SIZE, G_DUST_COUNT = 0x49cc50, 0x30, 0x4a3a7c        # 256 particles (physics.spawn_particle)
G_SPARK_COUNT = 0x4a3a78                                        # 256 sparks of 0x34 at physics.SPARKS
G_PARTICLES_ON = 0x4e2cf8


def _fmod(a, b):
    """CRT fmod (0x45c3c0) on doubles: NaN for a zero divisor or an infinite dividend."""
    if b == 0.0 or a != a or b != b or math.isinf(a):
        return math.nan
    return math.fmod(a, b)


def dust_frame(m):
    """0x411460: every live dust / smoke particle (u16 +0 != 0; the first count ones):
    velocity +0x10 damped by dt and lifted (+3 dt upward on y), position += v dt,
    spin angle +0x28 += +0x2c dt (mod 2 pi, 0x4c5afc), life +0x20 -= dt; a particle
    whose life drops below 0 is freed (count 0x4a3a7c - 1). A full pool (256) makes
    spawn_particle skip, and with it its 2 random draws."""
    if not m.u32(G_PARTICLES_ON) or not m.u32(G_DUST_COUNT):
        return
    dt = m.f32(G_DT)
    left = m.u32(G_DUST_COUNT)
    for i in range(256):
        p = DUST + DUST_SIZE * i
        if m.u16(p) == 0:
            continue
        vx, vy, vz = m.f32(p + 0x10), m.f32(p + 0x14), m.f32(p + 0x18)
        vx = f(vx - vx * dt)
        vz = f(vz - vz * dt)
        vy = f(vy - vy * dt - dt * -3.0)
        m.put_f32(p + 4, f(vx * dt + m.f32(p + 4)))
        m.put_f32(p + 8, f(vy * dt + m.f32(p + 8)))
        m.put_f32(p + 0x10, vx)
        m.put_f32(p + 0xc, f(vz * dt + m.f32(p + 0xc)))
        m.put_f32(p + 0x14, vy)
        m.put_f32(p + 0x18, vz)
        m.put_f32(p + 0x28, f(_fmod(m.f32(p + 0x2c) * dt + m.f32(p + 0x28), m.f32(0x4c5afc))))
        life = f(m.f32(p + 0x20) - dt)
        m.put_f32(p + 0x20, life)
        if not life >= 0.0:
            m.write(p, bytes(2))
            m.put_u32(G_DUST_COUNT, (m.u32(G_DUST_COUNT) - 1) & 0xffffffff)
        left = (left - 1) & 0xffffffff
        if left == 0:
            return


def spark_frame(m):
    """0x411020: every live spark (u16 +0 != 0; the first count ones): velocity +0x1c
    damped by 1 % per second and falling (y -= dt), the old position kept at +0x10,
    position += v dt * 10, life +0x2c -= dt; dead sparks are freed (count 0x4a3a78,
    written back at the end)."""
    if not m.u32(G_PARTICLES_ON) or not m.u32(G_SPARK_COUNT):
        return
    dt = m.f32(G_DT)
    n = m.u32(G_SPARK_COUNT)
    left = n
    for i in range(256):
        s = ph.SPARKS + ph.SPARK_SIZE * i
        if m.u16(s) == 0:
            continue
        vx, vy, vz = m.f32(s + 0x1c), m.f32(s + 0x20), m.f32(s + 0x24)
        vy = f(vy - vy * dt * 0.01)
        vx = f(vx - vx * dt * 0.01)
        vz = f(vz - vz * dt * 0.01)
        m.put_f32(s + 0x24, vz)
        vy = f(vy - dt)
        m.put_f32(s + 0x1c, vx)
        m.write(s + 0x10, m.read(s + 4, 12))
        m.put_f32(s + 4, f(m.f32(s + 4) - vx * dt * -10.0))
        m.put_f32(s + 8, f(m.f32(s + 8) - vy * dt * -10.0))
        life = f(m.f32(s + 0x2c) - dt)
        m.put_f32(s + 0x20, vy)
        m.put_f32(s + 0x2c, life)
        m.put_f32(s + 0xc, f(m.f32(s + 0xc) - vz * dt * -10.0))
        if not life >= 0.0:
            m.write(s, bytes(2))
            n = (n - 1) & 0xffffffff
        left = (left - 1) & 0xffffffff
        if left == 0:
            break
    m.put_u32(G_SPARK_COUNT, n)


G_PRECIP = 0x485724            # rain 1 / snow 2 (level load); when set, 0x412a70 runs too


def frame_tail(m, fx=None):
    """0x421990..0x4219cc (after the ranking, before the pit stops), in the original's
    order: dust (dust_frame), sparks (spark_frame), the item timers (item_frame), the
    object pools of the items (items_proj, items_fxobj, items_pickups, items_fxpool's
    boom/spinning/marker pools, items_pool5, items_pool8; each routine does nothing
    while its pool is empty), the player's target lock (target_lock). 0x412a70 is not
    0x412a70 (rain / snow particles) runs only when 0x485724 is set."""
    import items_fxobj, items_fxpool, items_pickups, items_pool5, items_pool8, items_proj
    fx = fx or no_fx
    dust_frame(m)
    spark_frame(m)
    item_frame(m, fx)
    items_proj.proj_frame(m, fx)            # 0x413240
    items_fxobj.fxobj_frame(m, fx)          # 0x447210
    items_pickups.pickup_frame(m, fx)       # 0x4461e0
    items_fxpool.boom_frame(m)              # 0x413620
    items_pool5.pool5_frame(m, fx)          # 0x444ef0
    items_pool8.pool8_frame(m, fx)          # 0x4454d0
    items_fxpool.fx_frame(m, fx)            # 0x413840
    items_fxpool.mark_frame(m)              # 0x413350
    if m.u32(G_PRECIP):
        precip_frame(m)                     # 0x412a70
    target_lock(m)


# object pools that the world unload 0x431460 marks free (i16 kind -1), with their counts
_POOLS_FREED = ((0x4c3998, 0x48, 32), (0x4c47f8, 0x48, 32), (0x4c42b0, 0x54, 16), (0x49c788, 0x18, 32),
                (0x4c3198, 0x40, 32), (0x4c50f8, 0x50, 32), (0x49ca90, 0x38, 8), (0x49c710, 0x14, 6))
_POOL_COUNTS = (0x4c47f4, 0x4c47f0, 0x4c42a4, 0x4c42a8, 0x4a3a80, 0x49930c, 0x4c3194, 0x49ca8c)


def world_reset(m):
    """The race-state part of the world unload 0x431460 (0x43168a..0x43178a), which the
    game runs before every level load, so a race starts with it done: the item and effect
    pools all free (kind -1, counts 0), the 256 dust particles' kind 0 and their counts,
    the lock-on target 0x4c3190 and 0x499154 / 0x485000 to -1. The asset frees and the
    sound handles before it are not modelled."""
    for a in (0x4a3a74, 0x49ca88, G_DUST_COUNT, 0x48d510, 0x48d50c) + _POOL_COUNTS:
        m.put_u32(a, 0)
    for a in (0x499154, 0x485000, G_FX_TARGET):
        m.put_u32(a, 0xffffffff)
    for i in range(256):
        _w16(m, DUST + DUST_SIZE * i, 0)
    for base, size, n in _POOLS_FREED:
        for i in range(n):
            _w16(m, base + size * i, -1)


def session_start(m, hooks=None):
    """0x41e710..0x41edc1, the race session's set-up before the first frame (offline
    game; network and demo raise): clocks and counters, the pit-stop limit G_PIT_LAST
    (laps + 0.5 - 0..0.24 laps, random), the start countdown, the grid (cars by grid
    position in two rows from road point 0, each placed on road point count - 4 first),
    item slots, player and camera car, the CD music track, the cars' road offset and the
    start message. The first frame then runs with dt = 0 (no physics step).
    Presentation and devices are skipped: camera / screen set-up 0x40ece0, input reset
    0x449a40, replay recorder 0x43b9c0, texture loads, keyboard, timer, process priority.
    hooks: optional {'music': fn(track), 'now': GetTickCount in ms (sets the track's end time)}."""
    import cars
    hooks = hooks or {}
    if m.u32(G_NET) or m.u32(G_NET_HOST) or m.u32(G_DEMO):
        raise NotImplementedError('network / demo session start (0x41e810, 0x41ea77, 0x41eb9d) is not ported')
    mode = m.i32(G_MODE)
    if m.i32(0x4d82ac) < 0:
        m.put_u32(0x4d5180, 0)
    laps = f(float(m.i32(G_LAPS)))
    r = _rand(m) % 25
    for g in (0x4ab870, 0x4ab810, G_FINISHED, 0x4ab84c, 0x499308, 0x4c01dc, 0x4ab898, G_WRECKED, 0x4ab8b0):
        m.put_u32(g, 0)
    m.put_f32(G_PIT_LAST, f(((laps - f(float(r)) * -0.01) - -0.5) * m.f32(G_LAP_LEN)))
    m.put_u32(G_END, 0 if mode == 7 else 0xc09fae14)                 # -4.99 s
    m.put_u32(G_CATCHUP, 0)
    # grid 0x41e893
    road, n = m.u32(ROAD_BASE), m.i32(CAR_COUNT)
    rev = m.u32(0x4b2dcc)
    zl, zr = (85.0, 95.0) if rev else (-30.0, -40.0)
    bx, by, bz = m.f32(road), m.f32(road + 4), m.f32(road + 8)
    env = ph.Env(mem=m)
    for slot in range(n):
        for c in range(n):
            if m.i16(cars.DRIVERS + 0x92 + cars.DRIVER_SIZE * c) - 1 == slot:
                break
        else:
            continue
        a = _car(c)
        s = np.frombuffer(bytes(m.m.read(a, CAR_SIZE)), '<f4').copy()
        ph.grid_place(s, m.i32(ROAD_COUNT) - 4, env)
        m.m.write(a, s.tobytes())
        odd = (m.i16(cars.DRIVERS + 0x92 + cars.DRIVER_SIZE * c) - 1) & 1
        dx, off = (25.0, zr) if odd else (-25.0, zl)
        x, z = f(dx + bx), f(off + bz)
        m.put_f32(a + 0xac, x)
        m.put_f32(a + 0xb0, by)
        m.put_f32(a + 0xb4, z)
        k = m.f32(a + 0x78)
        m.put_f32(a + 0x408, f(x - m.f32(a + 0xf8) * k))
        m.put_f32(a + 0x40c, f(by - m.f32(a + 0x104) * k))
        m.put_u32(a + 0x2c, 0)
        m.put_f32(a + 0x410, f(z - m.f32(a + 0x110) * k))
        ln = m.f32(a + 0x74) - m.f32(a + 0x70)                  # car length
        if rev:
            if odd:
                zr = f((ln + zr) - -15.0)
            else:
                zl = f((ln + zl) - -15.0)
        elif odd:
            zr = f(zr - (ln - -15.0))
        else:
            zl = f(zl - (ln - -15.0))
    item_slots(m)
    pl = m.i16(G_PLAYER_SLOT)
    m.put_u32(G_PLAYER, pl & 0xffffffff)
    m.put_u32(G_VIEW, pl & 0xffffffff)
    m.put_u32(0x4af52c, 0xffffffff)
    m.write(_car(pl) + 0x4b4, bytes(16))                       # the player's rivalry counters
    for g in (0x4a3a74, 0x49ca88, 0x4ab828, 0x4ab830, 0x4ab860, 0x484d70):
        m.put_u32(g, 0)
    m.write(0x4c3108, (0xffff).to_bytes(2, 'little'))
    if mode != 7:
        t = music_track(m, now=hooks.get('now'))
        if t is not None and 'music' in hooks:
            hooks['music'](t)
    m.write(G_SESSION_END + 2 * pl, bytes(2))
    m.put_u32(0x4c16f4, 0xffffffff)
    for g in (G_DT, G_DT2, G_TIME, 0x4db4c8, 0x4ab80c, 0x4ab824, 0x484d80, G_MSG_TIME):
        m.put_u32(g, 0)
    for c in range(n):
        a = _car(c)
        m.put_f32(a + 0x414, f(road_offset(m, m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4), m.i32(a + 0xec))))
    m.put_u32(G_MSG, m.u32(0x46d258 + 4 * m.i32(0x4d5180)))     # 0x422f20: start message, 4 s
    m.put_f32(G_MSG_TIME, 4.0)
    m.put_u32(0x4990d4, m.u32(0x4e1ca0))
    m.write(0x4d3e42, bytes(2))
    if m.u32(G_REC_FLAG) and not hooks.get('keep_player'):    # hook [test] Player=1 keeps it
        m.put_u32(G_PLAYER, 0xffffffff)


# Race set-up values the routines above read, as race_setup / session_start / the
# track loader leave them; `sim.py drive` and `check` take them from a recording.
RACE_SETUP = [G_LAPS, 0x4ab88c, 0x4d3e48, 0x4d3e4c, G_LAP_LEN, G_GRIP, G_PIT_LAST, G_TIME, G_END,
              G_PIT_IN, G_PIT_STOP, G_PIT_FROM, G_PIT_TO, G_PIT_OUT, G_PIT_EXIT,
              G_PIT_LEFT, G_PIT_SIDE, G_PIT_RIGHT, 0x4ab874, 0x4ab868, 0x4ab84c, 0x4ab89c,
              G_MODE, G_VIEW, G_CATCHUP, G_FINISHED, G_WRECKED, 0x4ab8b0]
