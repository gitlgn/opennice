# SPDX-License-Identifier: GPL-3.0-or-later
"""opeNice2 - the player's target lock 0x447d00 (last routine of the frame tail).

Replaces race.target_lock, including the lock-on search over the other cars
(0x447d9c..0x447ffb) that race.py did not port. Arithmetic like the original:
x87 doubles, f() where the original stores a float.
"""
import math

import race as R

f = R.f
G_LOCK, G_CROSSHAIR = R.G_LOCK, R.G_CROSSHAIR        # locked car index (-1 none), crosshair kind
G_AIM = 0x4c4298                                      # 3 f32: the point the lock aims at
LOCK_RANGE = 1000.0                                   # ahead distance limit (0x4693a0)
LOCK_CONE = 0.2                                       # side offset / ahead distance limit (0x4693a8)

# item slot -> car field (f32) that must be 0 (or NaN) for that car to be a target
# (the item's effect is not already running on it); slot 19 also needs i16 +0x270 != 0
_BUSY = {7: 0x510, 13: 0x98, 16: 0x500, 17: 0x50c, 18: 0x508, 19: 0x504}


def _zero(v):
    """fcomp against 0.0 with the C3 test: equal, or unordered (NaN)."""
    return v == 0.0 or v != v


def target_lock(m, fx=None):
    """0x447d00: the player's current item (slot +0x3da, not empty) sets the crosshair
    kind (1 plain, 2 / 3 lock-on). For lock-on kinds with 2+ cars every other car is
    tested (offline: the item's own effect must not already run on it): its distance
    ahead along the player's forward axis (+0xf8/+0x104/+0x110) must lie in (0, 1000),
    its side offset / ahead distance below 0.2; the nearest side offset wins. The locked
    car goes to 0x4c3190 and its point half the player's +0x490 along its own axis
    (+0xf4/+0x100/+0x10c) to 0x4c4298. No presentation calls (fx unused)."""
    m.put_u32(G_LOCK, 0xffffffff)
    m.put_u32(G_CROSSHAIR, 0)
    p = m.i32(R.G_PLAYER)
    if p < 0:
        return
    pc = R._car(p)
    j = m.i16(pc + 0x3da)
    if j < 0 or m.i16(R.DRV_SLOTS + 372 * p + 8 * j) < 0 or j > 21 or j not in R._CROSSHAIR:
        return
    k = R._CROSSHAIR[j]
    m.put_u32(G_CROSSHAIR, k)
    if not k & 2 or m.i32(R.CAR_COUNT) < 2:
        return
    ax, ay, az = m.f32(pc + 0xf8), m.f32(pc + 0x104), m.f32(pc + 0x110)
    best = 100000.0
    i = 0
    while i < m.i32(R.CAR_COUNT):
        c = R._car(i)
        if i == p:
            i += 1
            continue
        if not m.u32(R.G_NET_HOST) and j in _BUSY:
            if not _zero(m.f32(c + _BUSY[j])) or (j == 19 and m.i16(c + 0x270) == 0):
                i += 1
                continue
        x, y, z = m.f32(c + 0xac), m.f32(c + 0xb0), m.f32(c + 0xb4)
        px, py, pz = m.f32(pc + 0xac), m.f32(pc + 0xb0), m.f32(pc + 0xb4)
        d = f((x - px) * ax + (y - py) * ay + (z - pz) * az)
        if d > 0.0 and d < LOCK_RANGE:
            u = f(d * ax + px - x)
            v = f(d * ay + py - y)
            w = f(d * az + pz - z)
            dist = f(math.sqrt(u * u + v * v + w * w))
            # fcomp + C0 test: below, or unordered
            if not (dist >= best) and not (dist / d >= LOCK_CONE):
                m.put_u32(G_LOCK, i)
                half = f(m.f32(pc + 0x490) * 0.5)
                best = dist
                m.put_f32(G_AIM, f(m.f32(c + 0xf4) * half + x))
                m.put_f32(G_AIM + 4, f(m.f32(c + 0x100) * half + y))
                m.put_f32(G_AIM + 8, f(m.f32(c + 0x10c) * half + z))
        i += 1
