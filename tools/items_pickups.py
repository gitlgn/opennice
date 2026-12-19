# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Track-object pool of n2_arc.exe (item slots 6 and 7: the two kinds of fired shells).

16 objects of 0x54 bytes at G_PICKUP (count G_PICKUPS):
  +0 i16 kind (-1 free; 0 = slot 6 shell, 1 = slot 7 shell), +2 i16 car that fired it,
  +4 i16 road point, +6 i16 car it homes in on (-1 = flies straight), +8 u32 remote flag
  (non-zero: no hit test and no ageing), +0xc network handle, +0x10 position,
  +0x1c velocity, +0x28 age (s), +0x2c network send timer, +0x30 3x3 matrix (its third
  column +0x38/+0x44/+0x50 is the flight direction).

pickup_spawn  0x446060  new object
pickup_frame  0x4461e0  per-frame update of all objects
Helpers ported on the way: _steer (0x446c50), mesh_ray (0x415c50), blast_spawn
(0x4134e0, pool 0x49c788), stun_spawn (0x4133c0, pool 0x49c710).
Offline only: every network branch raises NotImplementedError.
"""
import math
import struct

import numpy as np

import physics as ph
import race as R
from items_fxpool import mesh_ray, spawn_boom, spawn_mark

f = ph.f
G_PICKUPS, G_PICKUP, PICKUP_SIZE = R.G_PICKUPS, R.G_PICKUP, R.PICKUP_SIZE
G_NET_HOST = 0x4c5b00
G_DT = 0x4d404c
G_VIEW = 0x4af498
G_PITCH = 0x4c3188            # f32, sound pitch base (doubled for the blast sounds)
G_OPTIONS = 0x4d3e3c
BLASTS, BLAST_SIZE, G_BLASTS = 0x49c788, 0x18, 0x49930c     # 32 entries
STUNS, STUN_SIZE, G_STUNS = 0x49c710, 0x14, 0x49ca8c        # 6 entries
MESHES = 0x4af548             # 28 bytes per mesh type: +0 vertices, +4 polygons, +8 radius, +0x10/+0x14 pointers
OBJ_VBUF = 0x485710
G_HIT_N = (0x4a7310, 0x4a7318, 0x4a7314)


def _net(what):
    raise NotImplementedError('network branch of %s is not ported' % what)


def pickup_spawn(m, x, y, z, vx, vy, vz, kind, car, road, mat, target):
    """0x446060 (cdecl, 11 arguments): takes the first free object unless 16 are in use;
    returns 0 when none is free, else 1. Position (x, y, z) as given, velocity =
    (vx, vy, vz) plus 10 x the third column of the 3x3 matrix at mat (copied to +0x30),
    kind / car / road point / homing target as i16, age, send timer and +8 cleared."""
    if m.i32(G_PICKUPS) >= 16:
        return 0
    for i in range(16):
        e = G_PICKUP + PICKUP_SIZE * i
        if m.i16(e) < 0:
            break
    else:
        return 0
    m.put_u32(G_PICKUPS, (m.i32(G_PICKUPS) + 1) & 0xffffffff)
    R._w16(m, e, kind)
    R._w16(m, e + 2, car)
    R._w16(m, e + 6, target)
    m.put_f32(e + 0x1c, f(vx - m.f32(mat + 8) * -10.0))
    m.put_f32(e + 0x20, f(vy - m.f32(mat + 0x14) * -10.0))
    m.put_f32(e + 0x10, x)
    m.put_f32(e + 0x14, y)
    m.put_f32(e + 0x18, z)
    m.put_f32(e + 0x24, f(vz - m.f32(mat + 0x20) * -10.0))
    m.write(e + 0x30, bytes(m.read(mat, 36)))
    R._w16(m, e + 4, ph._i32(road))
    m.put_u32(e + 0x28, 0)
    m.put_u32(e + 0x2c, 0)
    m.put_u32(e + 8, 0)
    if m.u32(G_NET_HOST):
        _net('pickup_spawn (0x44c410)')
    return 1


def _steer(m, e, dt, env):
    """0x446c50: a homing object (+6 >= 0) turns its matrix so the third column points at
    the target car's centre (its up axis * half its height above the position); then
    the velocity is pulled toward the flight direction (along part damped by 1 % per
    unit dt, across part removed by dt, plus 50 * dt thrust); position += 10 * dt * v;
    the road point is walked from the old position."""
    F = m.f32
    x0, y0, z0 = F(e + 0x10), F(e + 0x14), F(e + 0x18)
    t = m.i16(e + 6)
    if t >= 0:
        a = R._car(t)
        h = f(F(a + 0x490) * 0.5)
        dx = f((F(a + 0xf4) * h + F(a + 0xac)) - x0)
        dy = f((F(a + 0x100) * h + F(a + 0xb0)) - y0)
        dz = f((F(a + 0x10c) * h + F(a + 0xb4)) - z0)
        n = f(R._sqrt((dx * dx + dy * dy) + dz * dz))
        dz, dy, dx = f(ph._div(dz, n)), f(ph._div(dy, n)), f(ph._div(dx, n))
        u0, u1, u2 = F(e + 0x34), F(e + 0x40), F(e + 0x4c)
        m.put_f32(e + 0x38, dx)
        s0 = f(dz * u1 - dy * u2)
        m.put_f32(e + 0x44, dy)
        m.put_f32(e + 0x50, dz)
        m.put_f32(e + 0x30, s0)
        s1 = f(dx * u2 - dz * u0)
        s2 = f(dy * u0 - dx * u1)
        m.put_f32(e + 0x3c, s1)
        m.put_f32(e + 0x48, s2)
        m.put_f32(e + 0x34, f(s2 * dy - s1 * dz))
        m.put_f32(e + 0x40, f(s0 * dz - s2 * dx))
        m.put_f32(e + 0x4c, f(s1 * dx - s0 * dy))
    vx, vy, vz = F(e + 0x1c), F(e + 0x20), F(e + 0x24)
    c2, c5, c8 = F(e + 0x38), F(e + 0x44), F(e + 0x50)
    d = f((vx * c2 + vy * c5) + vz * c8)
    p2, p5, p8 = f(d * c2), f(d * c5), f(d * c8)
    nx = f((f(vx - p2 * dt * 0.01) - (vx - p2) * dt) - dt * F(e + 0x38) * -50.0)
    m.put_f32(e + 0x1c, nx)
    ny = f((f(vy - p5 * dt * 0.01) - (vy - p5) * dt) - dt * F(e + 0x44) * -50.0)
    m.put_f32(e + 0x20, ny)
    nz = f((f(vz - p8 * dt * 0.01) - (vz - p8) * dt) - dt * F(e + 0x50) * -50.0)
    m.put_f32(e + 0x24, nz)
    m.put_f32(e + 0x10, f(x0 - dt * nx * -10.0))
    m.put_f32(e + 0x14, f(y0 - dt * ny * -10.0))
    m.put_f32(e + 0x18, f(z0 - dt * nz * -10.0))
    R._w16(m, e + 4, ph.road_segment(env, x0, y0, z0, m.i16(e + 4)))


def _env(m, fx):
    env = R._MemEnv(m, fx)
    env.options = m.u32(G_OPTIONS)
    return env


def _one(m, e, fx):
    F = m.f32
    dt = F(G_DT)
    env = _env(m, fx)
    x0, y0, z0 = F(e + 0x10), F(e + 0x14), F(e + 0x18)
    _steer(m, e, dt, env)
    x, y, z = F(e + 0x10), F(e + 0x14), F(e + 0x18)
    c2, c5, c8 = F(e + 0x38), F(e + 0x44), F(e + 0x50)
    # smoke trail behind the object (0x411350)
    ph.spawn_particle(env, f(x - c2 * 6.5), f(y - c5 * 6.5), f(z - c8 * 6.5),
                      f(F(e + 0x1c) - c2 * 50.0), f(F(e + 0x20) - c5 * 50.0), f(F(e + 0x24) - c8 * 50.0),
                      0.5, f(0.7), 0xffff)
    tip = (f(x - c2 * -8.0), f(y - c5 * -8.0), f(z - c8 * -8.0))
    if m.u32(e + 8) == 0:
        _hit_test(m, e, (x0, y0, z0), tip, dt, env, fx)
    lim = 7.0 if m.i16(e + 6) < 0 else 20.0
    if F(e + 0x28) > lim:
        # 0x44c490: releases the network handle (nothing offline)
        if m.u32(G_NET_HOST) and m.u32(e + 0xc):
            _net('pickup_frame (0x44c490)')
        R._w16(m, e, -1)
        m.put_u32(G_PICKUPS, (m.i32(G_PICKUPS) - 1) & 0xffffffff)
    elif m.u32(G_NET_HOST) and m.u32(e + 8) == 0:
        _net('pickup_frame (0x44c460)')


def _hit_test(m, e, a0, tip, dt, env, fx):
    """0x446351..0x446ae9: the segment old position -> tip (8 units ahead) against the
    track/objects (0x414c80) and against every car near its midpoint (0x415c50 on the
    car mesh; the firing car only after 0.8 s); the nearest hit wins. A car hit: kind 0
    pushes the car (impulse 0x439a30 + dents 0x427b80, sounds 8/9), kind 1 sets the
    car's +0x510 = 5 s (sound 0x15); both count in the two cars' hit tables. Any hit:
    age = 1000 (expires) and a blast (kind 0, 0x4134e0) or a stun marker (0x4133c0)."""
    F = m.f32
    hit = [0.0, 0.0, 0.0]
    ray = ph.terrain_ray(env, a0, tip, hit, m.i16(e + 4), 0)
    if ray >= 0:
        dx, dy, dz = f(hit[0] - a0[0]), f(hit[1] - a0[1]), f(hit[2] - a0[2])
        best = f(R._sqrt((dx * dx + dy * dy) + dz * dz))
    else:
        best = 100000.0
    dx, dy, dz = f(tip[0] - a0[0]), f(tip[1] - a0[1]), f(tip[2] - a0[2])
    half = f(R._sqrt((dx * dx + dy * dy) + dz * dz) * 0.5)
    mid = (f(a0[0] - dx * -0.5), f(a0[1] - dy * -0.5), f(a0[2] - dz * -0.5))
    owner = m.i16(e + 2)
    hc = -1
    nx = nz = 0.0
    for i in range(m.i32(R.CAR_COUNT)):
        if i == owner and not F(e + 0x28) > 0.8:
            continue
        a = R._car(i)
        h = F(a + 0x18c)
        cx = f(h * F(a + 0xf4) + F(a + 0xac))
        cy = f(F(a + 0x100) * h + F(a + 0xb0))
        cz = f(F(a + 0x10c) * h + F(a + 0xb4))
        rx, ry, rz = f(cx - mid[0]), f(cy - mid[1]), f(cz - mid[2])
        typ = m.i16(a + 0x60)
        rad = f(F(MESHES + 28 * typ + 8) + half)
        dist = f(R._sqrt((rx * rx + ry * ry) + rz * rz))
        if not dist < rad:
            continue
        out = [0.0, 0.0, 0.0]
        if mesh_ray(m, a0, tip, out, typ, (cx, cy, cz), a + 0xf0, F(a + 0x90)) < 0:
            continue
        dx, dy, dz = f(out[0] - a0[0]), f(out[1] - a0[1]), f(out[2] - a0[2])
        dist = f(R._sqrt((dx * dx + dy * dy) + dz * dz))
        if not dist < best:
            continue
        best, hit, hc, ray = dist, out, i, -1
        nx, nz = F(G_HIT_N[0]), F(G_HIT_N[2])
    if ray < 0 and hc < 0:
        m.put_f32(e + 0x28, f(F(G_DT) + F(e + 0x28)))
        return
    kind = m.i16(e)
    if hc >= 0:
        c = R._car(hc)
        if kind == 0:
            rx, ry = f(hit[0] - F(c + 0xac)), f(hit[1] - F(c + 0xb0))
            k = f(15000.0 / (500.0 - F(c + 0x170) * -0.5))
            m.put_f32(c + 0x524, f(F(c + 0x524) - -0.1))
            rz = f(hit[2] - F(c + 0xb4))
            fx_, fz_ = f(-(nx * k)), f(-(nz * k))
            if m.u32(G_NET_HOST):
                _net('pickup_frame (0x44c910)')
            s = np.frombuffer(bytearray(m.read(c, ph.CAR_SIZE)), '<f4').copy()
            ph.car_impulse(env, s, rx, ry, rz, fx_, 10.0, fz_)          # 0x439a30
            m.write(c, s.tobytes())
            s = np.frombuffer(bytearray(m.read(c, ph.CAR_SIZE)), '<f4').copy()
            ph.car_damage(env, s, rx, ry, rz, fx_, 10.0, fz_)           # 0x427b80
            m.write(c, s.tobytes())
            if owner == m.i32(G_VIEW):
                fx('sound_play', 8, 0, 0, 1.0)                           # 0x452540
            if hc == m.i32(G_VIEW):
                fx('sound_play', 9, 0, 0, 1.0)
            fx('replay_sound', 8, rx, ry, rz, 30.0, 1.0)                 # 0x43b610
        else:
            m.put_f32(c + 0x510, 5.0)
            ch = fx('sound_start', 0x15, 0, 2)
            if ch >= 0:
                fx('sound_pos', ch, hit[0], hit[1], hit[2])
                fx('sound_volume', ch, 60.0)
                fx('sound_pitch', ch, f(F(G_PITCH) + F(G_PITCH)))
            # 0x44bf30: network object (0 offline)
            fx('replay_sound', 0x15, hit[0], hit[1], hit[2], 60.0, 1.0)
            if m.u32(G_NET_HOST):
                _net('pickup_frame (0x44bf30/0x44c910)')
        t = c + 0x4b4 + 2 * owner
        R._w16(m, t, m.i16(t) + 10)
        t = R._car(owner) + 0x4b4 + 2 * hc
        R._w16(m, t, m.i16(t) - 20)
    m.put_f32(e + 0x28, 1000.0)
    if kind == 0:
        spawn_boom(m, hit[0], hit[1], hit[2], 50.0, 1, fx)
    else:
        spawn_mark(m, hit[0], hit[1], hit[2], hc, 1)
    m.put_f32(e + 0x28, f(F(G_DT) + F(e + 0x28)))


def pickup_frame(m, fx=None):
    """0x4461e0: every live object (as many as the count says): steer and move
    (_steer), smoke particle behind it, hit test unless +8 is set (_hit_test), and it
    expires (-1, count - 1) once its age is past 7 s (20 s for a homing one)."""
    fx = fx or R.no_fx
    left = m.i32(G_PICKUPS)
    if left == 0:
        return
    for i in range(16):
        e = G_PICKUP + PICKUP_SIZE * i
        if m.i16(e) < 0:
            continue
        _one(m, e, fx)
        left -= 1
        if left == 0:
            return
