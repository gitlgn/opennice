# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Item slot 5 objects (mines lying on the ground) of n2_arc.exe, ported from
0x444c30 (spawn) and 0x444ef0 (per-frame routine), plus the two helpers they need
that were not ported yet: 0x415c50 (segment against one transformed mesh) and
0x4134e0 (explosion object spawn).

Pool: 32 records of 0x40 bytes at POOL5, live count (u32) at POOL5_COUNT.
  +0    i16 state (-1 free, 1 lying)
  +2    i16 owner car
  +4    u32 0 (while 0 the age at +0x18 runs)
  +8    u32 network object id (network game only)
  +0xc  f32 x, y, z: position on the ground
  +0x18 f32 age (s)
  +0x1c f32 3x3 matrix, row-major: the owner's orientation with column 1 replaced by
        the ground normal, then re-orthonormalised (0x4145e0)
Explosion pool: 32 records of 0x18 at BOOM, count at BOOM_COUNT
  (+0 i16 0, +4 u32 0, +8 f32 size, +0xc x, y, z).
"""
import math
import struct

import numpy as np
import physics as ph
import race as R
from items_fxpool import mesh_ray as mesh_segment, spawn_boom as explosion_spawn

f = ph.f
POOL5, POOL5_COUNT, POOL5_SIZE, POOL5_MAX = 0x4c3198, 0x4c3194, 0x40, 32
BOOM, BOOM_COUNT, BOOM_SIZE, BOOM_MAX = 0x49c788, 0x49930c, 0x18, 32
G_BOOM_PITCH = 0x4c3188                      # f32; the explosion sound plays at twice this pitch
G_SOLVE = 0x4a7290                           # 3x4 doubles for physics.solve3
no_fx = R.no_fx


def _w16(m, a, v):
    R._w16(m, a, v)


def pool5_spawn(m, car_ptr, fx=no_fx):
    """0x444c30: car (record at car_ptr) drops a mine. Needs a free record (and fewer
    than 32 in use). A ray along the car's up axis (matrix column 1) from
    2.5 - s[0x168] above the centre down to (s[0x16c] + that + 2.5) below it finds
    the ground (physics.terrain_ray, mode 0, from the car's road point); no ground:
    nothing, returns 0. Else the record lies at the hit point with the car's matrix
    whose column 1 becomes the ground normal (column 0 made orthogonal to it, then
    0x4145e0), owner = the car's index, age 0; returns 1."""
    if m.i32(POOL5_COUNT) == POOL5_MAX:
        return 0
    for idx in range(POOL5_MAX):
        e = POOL5 + POOL5_SIZE * idx
        if m.i16(e) < 0:
            break
    else:
        return 0
    F = lambda o: m.f32(car_ptr + o)
    h = f(2.5 - F(0x168))
    h2 = f((F(0x16c) + h) - -2.5)
    ux, uy, uz = F(0xf4), F(0x100), F(0x10c)
    ax = f(h * ux + F(0xac))
    ay = f(h * uy + F(0xb0))
    az = f(h * uz + F(0xb4))
    b = (ax - h2 * ux, ay - h2 * uy, az - h2 * uz)
    out = [0.0, 0.0, 0.0]
    env = ph.Env(mem=m)
    if ph.terrain_ray(env, (ax, ay, az), b, out, m.u32(car_ptr + 0xec), 0) < 0:
        return 0
    m.put_u32(POOL5_COUNT, (m.i32(POOL5_COUNT) + 1) & 0xffffffff)
    for k in range(3):
        m.put_f32(e + 0xc + 4 * k, out[k])
    _w16(m, e, 1)
    m.write(e + 0x1c, bytes(m.read(car_ptr + 0xf0, 36)))
    nx, nz, ny = m.f32(ph.G_HIT_N[0]), m.f32(ph.G_HIT_N[2]), m.f32(ph.G_HIT_N[1])
    m.put_f32(e + 0x20, nx)
    m.put_f32(e + 0x2c, ny)
    m.put_f32(e + 0x38, nz)
    r0, r3, r6 = m.f32(e + 0x1c), m.f32(e + 0x28), m.f32(e + 0x34)
    k = f(((nz * r6) + (nx * r0)) + (ny * r3))
    m.put_f32(e + 0x1c, f(r0 - k * nx))
    m.put_f32(e + 0x28, f(r3 - k * ny))
    m.put_f32(e + 0x34, f(r6 - k * nz))
    mat = ph.orthonormalize([m.f32(e + 0x1c + 4 * i) for i in range(9)])
    for i in range(9):
        m.put_f32(e + 0x1c + 4 * i, mat[i])
    m.put_u32(e + 0x18, 0)
    m.put_u32(e + 4, 0)
    m.write(e + 2, bytes(m.read(car_ptr, 2)))
    fx('replay_object', 3, idx, m.u32(e + 0xc), m.u32(e + 0x10), m.u32(e + 0x14), e + 0x1c)   # 0x43b720
    if m.u32(R.G_NET_HOST):
        raise NotImplementedError('network mine object (0x44c060) is not ported')
    return 1


def _car_call(m, a, fn, env, *args):
    s = np.frombuffer(bytes(m.read(a, ph.CAR_SIZE)), '<f4').copy()
    fn(env, s, *args)
    m.write(a, s.tobytes())


def pool5_frame(m, fx=no_fx):
    """0x444ef0 (frame tail, when POOL5_COUNT != 0): for every lying mine the age
    runs by the physics dt (while +4 == 0); a segment from the mine 12 units along
    its ground normal is tested against each car (not the owner while age <= 1.5,
    not flag 0x80000) whose mesh sphere (centre lifted by s[0x18c] along up, radius
    mesh +8 + 4) contains the mine, via mesh_segment. The first car hit gets
    +0x524 += 0.1, an impulse of 20 * normal at the hit point (0x439a30) and visual
    damage (0x427b80); an explosion of size 50 spawns there; the hit car's
    +0x4b4[owner] += 25, the owner's +0x4b4[hit car] -= 5; the mine is freed."""
    left = m.u32(POOL5_COUNT)
    if left == 0:
        return
    F = m.f32
    for idx in range(POOL5_MAX):
        e = POOL5 + POOL5_SIZE * idx
        if m.i16(e) < 0:
            continue
        if m.u32(e + 4) == 0:
            m.put_f32(e + 0x18, f(m.f32(R.G_DT) + F(e + 0x18)))
        x, y, z = F(e + 0xc), F(e + 0x10), F(e + 0x14)
        nx, ny, nz = F(e + 0x20), F(e + 0x2c), F(e + 0x38)
        p2 = (f(x - nx * -12.0), f(y - ny * -12.0), f(z - nz * -12.0))
        owner = m.i16(e + 2)
        hit = -1
        hp = [0.0, 0.0, 0.0]
        for c in range(m.i32(R.CAR_COUNT)):
            a = R._car(c)
            if c == owner and not F(e + 0x18) > 1.5:
                continue
            if m.u32(a + R.FL) & 0x80000:
                continue
            s = F(a + 0x18c)
            cx = f(s * F(a + 0xf4) + F(a + 0xac))
            cy = f(F(a + 0x100) * s + F(a + 0xb0))
            cz = f(F(a + 0x10c) * s + F(a + 0xb4))
            dx, dy, dz = f(cx - x), f(cy - y), f(cz - z)
            typ = m.i16(a + 0x60)
            d2 = ((dx * dx) + (dy * dy)) + (dz * dz)
            r = f(m.f32(ph.MESHES + 28 * typ + 8) - -4.0)
            dist = f(R._sqrt(d2))
            if dist >= r:
                continue
            if mesh_segment(m, (x, y, z), p2, hp, typ, (cx, cy, cz), a + 0xf0, F(a + 0x90)) >= 0:
                hit = c
                break
        if hit >= 0:
            a = R._car(hit)
            wx, wy, wz = f(hp[0] - F(a + 0xac)), f(hp[1] - F(a + 0xb0)), f(hp[2] - F(a + 0xb4))
            fx_, fy_, fz_ = f(nx * 20.0), f(ny * 20.0), f(nz * 20.0)
            m.put_f32(a + 0x524, f(F(a + 0x524) - -0.1))
            env = R._MemEnv(m, None)
            env.options = m.u32(R.G_OPTIONS)
            _car_call(m, a, ph.car_impulse, env, wx, wy, wz, fx_, fy_, fz_)     # 0x439a30
            _car_call(m, a, ph.car_damage, env, wx, wy, wz, fx_, fy_, fz_)      # 0x427b80
            explosion_spawn(m, hp[0], hp[1], hp[2], 50.0, 1, fx)                # 0x4134e0
            if m.u32(R.G_NET_HOST) and m.u32(e + 8):
                raise NotImplementedError('network object release (0x44c0b0) is not ported')
            fx('replay_object', -3, idx, 0, 0, 0, e + 0x1c)                    # 0x43b720
            o = a + 0x4b4 + 2 * owner
            _w16(m, o, m.i16(o) + 25)
            _w16(m, e, -1)
            o = R._car(owner) + 0x4b4 + 2 * hit
            _w16(m, o, m.i16(o) - 5)
            m.put_u32(POOL5_COUNT, (m.i32(POOL5_COUNT) - 1) & 0xffffffff)
        left = (left - 1) & 0xffffffff
        if left == 0:
            return

