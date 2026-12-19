# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Item slot 8 projectile pool of n2_arc.exe (offline game).

Pool: 32 records of 0x50 bytes at POOL8 (0x4c50f8), live count at POOL8_COUNT (0x4c42a8).
Record layout:
  +0x00 i16  -1 = free, 0 = in use
  +0x02 i16  car that fired it
  +0x04 i16  road point (kept up to date with 0x4169d0)
  +0x08 u32  remote object (network); 0 for local ones: only these collide with cars
  +0x0c u32  network id (only set in a network game)
  +0x10 f32  position x, y, z
  +0x1c f32  velocity x, y, z
  +0x28 f32  age in s; 1000 marks "explode now", > 10 frees the record
  +0x2c f32  3x3 orientation (9 floats)

pool8_spawn (0x445300) is called by the item fire routine for slot 8, pool8_frame (0x4454d0)
by the race frame while the count is non-zero. Hits make an explosion in the pool 0x49c788
(explosion_spawn, 0x4134e0). The segment test against a car's mesh (0x415c50) is car_mesh_ray.
"""
import math
import struct

import numpy as np

import physics as ph
import race as R
from items_fxpool import mesh_ray as car_mesh_ray, spawn_boom as explosion_spawn

f = R.f
POOL8, POOL8_SIZE, POOL8_MAX, POOL8_COUNT = 0x4c50f8, 0x50, 32, 0x4c42a8
BOOM, BOOM_SIZE, BOOM_MAX, BOOM_COUNT = 0x49c788, 0x18, 32, 0x49930c
G_PITCH = 0x4c3188               # f32 sound pitch factor
G_OPTIONS = 0x4d3e3c             # option bits (0x800000: visual damage)
G_FRAME = 0x4d4048               # only used in network packets


def _fx(fx):
    return fx if fx is not None else R.no_fx


def pool8_spawn(m, car_ptr):
    """0x445300: a new projectile from the car record at car_ptr: 4 units along the car's
    up axis (rotation column 1), velocity = car velocity + 30 * column 2 + 3 * column 1,
    the car's orientation and road point. Returns 1, or 0 when the pool is full."""
    if m.i32(POOL8_COUNT) >= POOL8_MAX:
        return 0
    for i in range(POOL8_MAX):
        e = POOL8 + POOL8_SIZE * i
        if m.i16(e) < 0:
            break
    else:
        return 0
    m.put_u32(POOL8_COUNT, (m.u32(POOL8_COUNT) + 1) & 0xffffffff)
    R._w16(m, e, 0)
    Rm = [m.f32(car_ptr + 0xf0 + 4 * k) for k in range(9)]
    R._w16(m, e + 2, m.i16(car_ptr))
    for k in range(3):
        v = f((m.f32(car_ptr + 0x114 + 4 * k) - Rm[3 * k + 2] * -30.0) - Rm[3 * k + 1] * -3.0)
        m.put_f32(e + 0x1c + 4 * k, v)
    for k in range(3):
        m.put_f32(e + 0x10 + 4 * k, f(m.f32(car_ptr + 0xac + 4 * k) - Rm[3 * k + 1] * -4.0))
    m.write(e + 0x2c, bytes(m.read(car_ptr + 0xf0, 36)))
    m.put_u32(e + 0x28, 0)
    R._w16(m, e + 4, m.i16(car_ptr + 0xec))
    m.put_u32(e + 8, 0)
    if m.u32(R.G_NET_HOST):
        raise NotImplementedError('network spawn packet (0x44c410) is not ported')
    return 1


def pool8_move(m, e, dt):
    """0x445ee0: one record's motion over dt: spins (2dt, dt, 1.5dt about its own axes),
    drag 2 %/s, gravity 9.81 on y, position += 10 * velocity * dt; the road point is
    updated from the position before the move."""
    rot = ph.rot_euler(f(dt * 2.0), dt, f(dt * 1.5))
    new = ph.mat_mul([m.f32(e + 0x2c + 4 * k) for k in range(9)], rot)
    x0, y0, z0 = m.f32(e + 0x10), m.f32(e + 0x14), m.f32(e + 0x18)
    vx = f(m.f32(e + 0x1c) - (dt * m.f32(e + 0x1c)) * 0.02)
    vy = f(m.f32(e + 0x20) - ((dt * 9.81) - (dt * m.f32(e + 0x20)) * -0.02))
    for k in range(9):
        m.put_f32(e + 0x2c + 4 * k, new[k])
    m.put_f32(e + 0x1c, vx)
    m.put_f32(e + 0x20, vy)
    vz = f(m.f32(e + 0x24) - (dt * m.f32(e + 0x24)) * 0.02)
    m.put_f32(e + 0x24, vz)
    m.put_f32(e + 0x10, f(x0 - (dt * vx) * -10.0))
    m.put_f32(e + 0x14, f(y0 - (dt * vy) * -10.0))
    m.put_f32(e + 0x18, f(z0 - (dt * vz) * -10.0))
    r = ph.road_segment(ph.Env(mem=m), x0, y0, z0, m.i16(e + 4))
    R._w16(m, e + 4, r)


def _dist(p, q):
    d = [f(p[k] - q[k]) for k in range(3)]
    return f(R._sqrt(((d[0] * d[0]) + (d[1] * d[1])) + (d[2] * d[2]))), d


def pool8_frame(m, fx=None):
    """0x4454d0: per frame, every record in use (until `count` of them were seen):
    move it (pool8_move), then find what the step p0 -> p1 hit first: the terrain/objects
    (terrain_ray) or, for local records, a car whose bounding sphere (mesh radius + half
    the step, around the car centre 'up offset' +0x18c) the step's midpoint reaches and
    whose mesh the step enters (car_mesh_ray, nearest hit wins; the firing car only after
    0.3 s); local records also age by dt.
    Car hit: impulse 15000 / (500 + car[0x170] / 2) against the polygon normal at the hit
    (car_impulse, car_damage), car[0x524] += 0.025, sounds 8/9 for the camera car being
    the shooter / the victim, explosion, the victim's grudge towards the shooter +3 and the
    shooter's towards the victim -4, the record is freed (age 1000).
    Terrain hit: 1 in 16 (random & 0x78 == 8) explodes; otherwise it bounces off the
    surface (velocity mirrored, * 0.9, placed at the hit point + the new step) with
    sound 0x10. Records older than 10 s are freed."""
    fx = _fx(fx)
    left = m.i32(POOL8_COUNT)
    if left == 0:
        return
    env = R._MemEnv(m, fx)
    env.options = m.u32(G_OPTIONS)
    for i in range(POOL8_MAX):
        e = POOL8 + POOL8_SIZE * i
        if m.i16(e) < 0:
            continue
        dt = m.f32(ph.G_DT)
        p0 = (m.f32(e + 0x10), m.f32(e + 0x14), m.f32(e + 0x18))
        pool8_move(m, e, dt)
        p1 = (m.f32(e + 0x10), m.f32(e + 0x14), m.f32(e + 0x18))
        H = [0.0, 0.0, 0.0]
        res = ph.terrain_ray(env, p0, p1, H, m.i16(e + 4), 0)
        if res >= 0:
            best, _ = _dist(H, p0)
            N = (m.f32(0x4a7310), m.f32(0x4a7318), m.f32(0x4a7314))
        else:
            best, N = 100000.0, None
        seg_len, ed = _dist(p1, p0)
        half = f(seg_len * 0.5)
        mid = [f(p0[k] - ed[k] * -0.5) for k in range(3)]
        hit = -1
        if m.u32(e + 8) == 0:
            owner = m.i16(e + 2)
            for c in range(m.i32(ph.CAR_COUNT)):
                a = R._car(c)
                if c == owner and not m.f32(e + 0x28) > 0.3:
                    continue
                k = m.f32(a + 0x18c)
                C = (f(k * m.f32(a + 0xf4) + m.f32(a + 0xac)),
                     f(m.f32(a + 0x100) * k + m.f32(a + 0xb0)),
                     f(m.f32(a + 0x10c) * k + m.f32(a + 0xb4)))
                typ = m.i16(a + 0x60)
                r = f(m.f32(ph.OBJ_TYPES + ph.OBJ_TYPE_SIZE * typ) + half)
                dc, _ = _dist(C, mid)
                if dc >= r:
                    continue
                out = [0.0, 0.0, 0.0]
                if car_mesh_ray(m, p0, p1, out, typ, C, a + 0xf0, m.f32(a + 0x90)) < 0:
                    continue
                dd, _ = _dist(out, p0)
                if dd >= best:
                    continue
                hit, best, H, res = c, dd, out, -1
                N = (m.f32(0x4a7310), m.f32(0x4a7318), m.f32(0x4a7314))
            m.put_f32(e + 0x28, f(m.f32(ph.G_DT) + m.f32(e + 0x28)))
        if hit >= 0:
            a = R._car(hit)
            rel = [f(H[k] - m.f32(a + 0xac + 4 * k)) for k in range(3)]
            K = f(15000.0 / (500.0 - m.f32(a + 0x170) * -0.5))
            m.put_f32(a + 0x524, f(m.f32(a + 0x524) - -0.025))
            F = [f(-(N[k] * K)) for k in range(3)]
            if m.u32(R.G_NET_HOST):
                raise NotImplementedError('network hit packet (0x44c910) is not ported')
            s = np.frombuffer(bytes(m.read(a, ph.CAR_SIZE)), '<f4').copy()
            ph.car_impulse(env, s, rel[0], rel[1], rel[2], F[0], F[1], F[2])
            m.write(a, s.tobytes())
            s = np.frombuffer(bytes(m.read(a, ph.CAR_SIZE)), '<f4').copy()
            ph.car_damage(env, s, rel[0], rel[1], rel[2], F[0], F[1], F[2])
            m.write(a, s.tobytes())
            owner = m.i16(e + 2)
            if owner == m.i32(R.G_VIEW):
                fx('sound_play', 8, 0, 0, 1.0)
            if hit == m.i32(R.G_VIEW):
                fx('sound_play', 9, 0, 0, 1.0)
            m.put_f32(e + 0x28, 1000.0)
            explosion_spawn(m, H[0], H[1], H[2], 50.0, 1, fx)
            fx('replay_sound', 8, rel[0], rel[1], rel[2], 30.0, 1.0)
            g = a + 0x4b4 + 2 * owner
            R._w16(m, g, m.i16(g) + 3)
            g = R._car(owner) + 0x4b4 + 2 * hit
            R._w16(m, g, m.i16(g) - 4)
        elif res >= 0:
            if R._rand(m) & 0x78 == 8:
                m.put_f32(e + 0x28, 1000.0)
                explosion_spawn(m, H[0], H[1], H[2], 50.0, 1, fx)
            else:
                v = [m.f32(e + 0x1c + 4 * k) for k in range(3)]
                dot = ((N[0] * v[0]) + (N[1] * v[1])) + (N[2] * v[2])
                t = f(-dot + -dot)
                for k in range(3):
                    v[k] = f(((N[k] * t) + v[k]) * 0.9)
                    m.put_f32(e + 0x1c + 4 * k, v[k])
                for k in range(3):
                    m.put_f32(e + 0x10 + 4 * k, f(H[k] - ((v[k] * m.f32(ph.G_DT)) * -10.0)))
                ch = fx('sound_start', 0x10, 0, 2)
                if ch is not None and ch >= 0:
                    fx('sound_pos', ch, H[0], H[1], H[2])
                    fx('sound_volume', ch, 20.0)
                    fx('sound_pitch', ch, m.f32(G_PITCH))
                    fx('replay_sound', 0x10, H[0], H[1], H[2], 20.0, m.f32(G_PITCH))
                if m.u32(R.G_NET_HOST) and m.u32(e + 8) == 0:
                    raise NotImplementedError('network bounce packet (0x44c460) is not ported')
        if m.f32(e + 0x28) > 10.0:
            R._w16(m, e, -1)
            m.put_u32(POOL8_COUNT, (m.u32(POOL8_COUNT) - 1) & 0xffffffff)
        left -= 1
        if left == 0:
            return
