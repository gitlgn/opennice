# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Projectile / mine items (item slots 1 and 2) of n2_arc.exe.

Pool: 32 objects of 0x48 bytes at 0x4c3998, number in use u32 0x4c47f4.
Object layout (as used here and by the physics step's wheel test, physics._items):
  +0x00 i16 kind (-1 = free; 0 = slot 1 object, 1 = slot 2 object)
  +0x02 i16 hit counter (kind 0: wheels that ran over it)
  +0x04 i16 owner car
  +0x08 u32 network-owned flag (0 offline)
  +0x0c u32 network handle
  +0x10 i16 road point of the owner when placed
  +0x14 f32 x, y, z  position (on the ground below the car, lifted 0.3 along the normal)
  +0x20 f32 age in seconds
  +0x24 f32 3x3 matrix (car's matrix, up column replaced by the ground normal)
"""
import struct
import physics as ph
import race as R

POOL, POOL_SIZE, POOL_SLOTS, POOL_COUNT = 0x4c3998, 0x48, 32, 0x4c47f4
G_REPLAY_VOL = 0x4c3188                                 # last argument of the replay sound event
f = ph.f


def _obj(i):
    return POOL + POOL_SIZE * i


def proj_fire(m, c, fx=None):
    """Item-fire case for slots 1 and 2 (0x44361d..0x443a35) for car c.

    Returns None when nothing happens (pool full, no free object, no ground below
    the car): the caller then skips the slot bookkeeping entirely. Otherwise the
    object is placed and the tail flags (in_use, count) = (False, True) are
    returned: the slot is not marked in use, its count goes down by one."""
    fx = fx or R.no_fx
    a = R._car(c)
    if m.u32(POOL_COUNT) == POOL_SLOTS:
        return None
    for i in range(POOL_SLOTS):
        if m.i16(_obj(i)) < 0:
            break
    else:
        return None
    o = _obj(i)
    # segment along the car's up axis: from above the body down past the ground
    up = (m.f32(a + 0xf4), m.f32(a + 0x100), m.f32(a + 0x10c))
    top = f(2.5 - m.f32(a + 0x168))
    span = f((m.f32(a + 0x16c) + top) - (-2.5))
    p = (f(top * up[0] + m.f32(a + 0xac)), f(top * up[1] + m.f32(a + 0xb0)), f(top * up[2] + m.f32(a + 0xb4)))
    q = (p[0] - span * up[0], p[1] - span * up[1], p[2] - span * up[2])
    hit = [0.0, 0.0, 0.0]
    env = ph.Env(mem=m)
    env.options = m.u32(0x4d3e3c)
    if ph.terrain_ray(env, p, q, hit, m.i32(a + 0xec), 0) < 0:
        return None
    nx, ny, nz = (m.f32(g) for g in ph.G_HIT_N)
    x = f(hit[0] - nx * -0.3)
    y = f(hit[1] - ny * -0.3)
    z = f(hit[2] - nz * -0.3)
    m.put_f32(o + 0x14, x)
    m.put_f32(o + 0x18, y)
    m.put_f32(o + 0x1c, z)
    m.put_u32(POOL_COUNT, m.u32(POOL_COUNT) + 1)
    slot = m.i16(a + 0x3da)
    sid, kind = (4, 0) if slot == 1 else (5, 1)
    if c == m.i32(R.G_VIEW):
        fx('sound_play', sid, 0, 0, 1.0)                    # 0x452540
    else:
        ch = fx('sound_play', sid, 0, 2, 1.0)
        if ch >= 0:
            fx('sound_volume', ch, 40.0)                    # 0x4527b0
            fx('sound_pos', ch, x, y, z)                    # 0x452b70
    R._w16(m, o, kind)
    if m.u32(R.G_NET_HOST):
        raise NotImplementedError('network item object (0x44bf30) is not ported')
    fx('replay_sound', sid, x, y, z, 40.0, m.f32(G_REPLAY_VOL))   # 0x43b610
    R._w16(m, o + 0x10, m.i16(a + 0xec))
    # orientation: the car's matrix with its up column set to the ground normal and
    # the right column made perpendicular to it, then re-orthonormalized
    mt = [m.f32(a + 0xf0 + 4 * k) for k in range(9)]
    mt[1], mt[4], mt[7] = nx, ny, nz
    d = f(((nx * mt[0]) + (nz * mt[6])) + (ny * mt[3]))
    mt[0] = f(mt[0] - d * nx)
    mt[3] = f(mt[3] - d * ny)
    mt[6] = f(mt[6] - d * nz)
    mt = ph.orthonormalize(mt)
    for k in range(9):
        m.put_f32(o + 0x24 + 4 * k, mt[k])
    R._w16(m, o + 4, c)
    m.put_u32(o + 0x20, 0)
    R._w16(m, o + 2, 0)
    m.put_u32(o + 8, 0)
    fx('replay_object', kind + 1, i, x, y, z, o + 0x24)    # 0x43b720
    if m.u32(R.G_NET_HOST):
        raise NotImplementedError('network item object (0x44c060) is not ported')
    return False, True


def proj_frame(m, fx=None):
    """0x413240: age the pool's objects by the frame dt 0x4d404c and remove expired
    ones: kind 0 after 90 s or once 5 wheels ran over it, other kinds after 30 s.
    Network-owned objects (+8 != 0) stop ageing at 2 s. Only the first
    'count' objects in use are visited."""
    fx = fx or R.no_fx
    left = m.u32(POOL_COUNT)
    if left == 0:
        return
    for i in range(POOL_SLOTS):
        o = _obj(i)
        kind = m.i16(o)
        if kind < 0:
            continue
        if m.u32(o + 8) == 0 or not m.f32(o + 0x20) >= 2.0:
            age = f(m.f32(ph.G_DT) + m.f32(o + 0x20))
            m.put_f32(o + 0x20, age)
            if kind == 0:
                done = not (not age >= 90.0 and m.i16(o + 2) < 5)
            else:
                done = age >= 30.0
            if done:
                fx('replay_object', -1 - kind, i, 0, 0, 0, o + 0x24)   # 0x43b720
                m.put_u32(POOL_COUNT, (m.u32(POOL_COUNT) - 1) & 0xffffffff)
                R._w16(m, o, -1)
                if m.u32(R.G_NET_HOST) and m.u32(o + 0xc):
                    raise NotImplementedError('network item release (0x44c0b0) is not ported')
        left = (left - 1) & 0xffffffff
        if left == 0:
            return
