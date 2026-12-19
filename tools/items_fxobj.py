# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Effect objects (item slots 0 and 3) of n2_arc.exe: the per-frame mover 0x447210.

Pool (race.G_FX, 32 x 0x48, number in use race.G_FX_COUNT), filled by race.effect_spawn:
  +0x00 i16 kind (-1 free; 0 = slot 0 shot, 1 = slot 3 shot)
  +0x02 i16 owner car (never hit by its own object)
  +0x04 i16 road point (re-found from the old position every frame)
  +0x08 f32 x, y, z   position
  +0x14 f32 vx, vy, vz velocity (units of 0.1 per s)
  +0x20 f32 life (s); set to 0 on any hit, the object is freed once life - dt <= 0
  +0x24 f32 3x3 matrix of the owner (not used here)
"""
import math
import physics as ph
import race as R
from items_fxpool import mesh_ray

f = ph.f
OBJ_TYPES = ph.OBJ_TYPES             # 0x4af550, 28 bytes per object type, +0 bounding radius
MESH = 0x4af548                      # same table seen from -8: +0 vertex count, +4 polygon count,
                                     # +0x10 vertex array (36 bytes), +0x14 polygon array (0x4c)
SOLVE = (0x4a72f0, 0x4a72f8, 0x4a7300)   # t, u, v of the 3x4 system solved by ph.solve3
HUD_HIT_TEXT = 0x46d7a0              # message pointer shown when the camera car is hit by kind 1
SIDE_BIT = 0x8000                    # car +0xa8: 0x8000 << (side & 1) once hit on that side
DAMAGE = 0x4b4                       # car +0x4b4: i16 per other car (hit bookkeeping)


def _sqrt(x):
    return R._sqrt(x)


def _dist(p, o):
    dx, dy, dz = f(p[0] - o[0]), f(p[1] - o[1]), f(p[2] - o[2])
    return f(_sqrt(((dx * dx) + (dy * dy)) + (dz * dz)))


def fxobj_frame(m, fx=R.no_fx):
    """0x447210: move every effect object by velocity * dt * 10 and look for the first
    thing its path (old -> new position) hits:
      - the track and the meshes in the contact list (0x414c80, mode 0),
      - every other car whose bounding sphere (type car+0x60, centre lifted along the
        car's up axis by car+0x18c) reaches the path's midpoint: its mesh (0x415c50);
        kind 1 also probes 4 side meshes (type car+0x66) at the car's corner points
        (+0x138/+0x140 front pair, +0x144/+0x14c rear pair, x mirrored for even sides,
        height +0x154 + +0x13c + +0x18c); a side hit on the car already hit wins even
        when it is farther away.
    The nearest hit counts. Car hit, direct: the car's velocity +0x114.. loses 15 %;
    kind 0 also adds 0.01 to +0x524 and 1.5 to +0x124 (max 3.0); sounds 8 (shooter is
    the camera car) / 9 (hit car is), replay event 8, hit car's +0x4b4[shooter] += 4,
    shooter's +0x4b4[hit car] -= 1. Side hit (kind 1): once per side parity the car's
    flag 0x8000 << (side & 1) is set, sound 6 (panned +-0.8 and a HUD message for the
    camera car), replay event 6, +10 / -15 in the same tables. Any hit: life = 0 and a
    green particle (0x411350) at the hit point. Then life -= dt; at <= 0 it is freed
    and the pool count drops."""
    if m.u32(R.G_NET_HOST):
        net = True
    else:
        net = False
    left = m.u32(R.G_FX_COUNT)
    if left == 0:
        return
    dt = m.f32(R.G_DT)
    for i in range(32):
        e = R.G_FX + R.FX_SIZE * i
        if m.i16(e) < 0:
            continue
        kind, owner = m.i16(e), m.i16(e + 2)
        old = (m.f32(e + 8), m.f32(e + 0xc), m.f32(e + 0x10))
        new = (f(old[0] - (m.f32(e + 0x14) * dt) * -10.0),
               f(old[1] - (dt * m.f32(e + 0x18)) * -10.0),
               f(old[2] - (m.f32(e + 0x1c) * dt) * -10.0))
        m.put_f32(e + 8, new[0])
        m.put_f32(e + 0xc, new[1])
        m.put_f32(e + 0x10, new[2])
        env = ph.Env(mem=m)
        road = ph.road_segment(env, old[0], old[1], old[2], m.i16(e + 4))
        R._w16(m, e + 4, road)
        road = m.i16(e + 4)
        hit = [0.0, 0.0, 0.0]
        rhit = ph.terrain_ray(env, old, new, hit, road, 0)
        best = _dist(hit, old) if rhit >= 0 else 100000.0
        dd = (f(new[0] - old[0]), f(new[1] - old[1]), f(new[2] - old[2]))
        half = f(_sqrt(((dd[0] * dd[0]) + (dd[1] * dd[1])) + (dd[2] * dd[2])) * 0.5)
        mid = (f(old[0] - dd[0] * -0.5), f(old[1] - dd[1] * -0.5), f(old[2] - dd[2] * -0.5))
        hcar, side = -1, -1
        for c in range(m.i32(ph.CAR_COUNT)):
            if c == owner:
                continue
            a = R._car(c)
            F = lambda o: m.f32(a + o)
            u = F(0x18c)
            cen = (f(u * F(0xf4) + F(0xac)), f(u * F(0x100) + F(0xb0)), f(u * F(0x10c) + F(0xb4)))
            typ = m.i16(a + 0x60)
            rad = f(m.f32(OBJ_TYPES + 28 * typ) + half)
            if _dist(cen, mid) >= rad:
                continue
            out = [0.0, 0.0, 0.0]
            if mesh_ray(m, old, new, out, typ, cen, a + 0xf0, F(0x90)) >= 0:
                dist = _dist(out, old)
                if not dist >= best:
                    best, hcar, side, rhit = dist, c, -1, -1
                    hit = out
            if kind != 1:
                continue
            styp = m.i16(a + 0x66)
            for k in range(4):
                sx, sz = (F(0x138), F(0x140)) if not k & 2 else (F(0x144), F(0x14c))
                sy = f((F(0x154) + F(0x13c)) + F(0x18c))
                if not k & 1:
                    sx = f(-sx)
                pz = (((sz * F(0x110)) + (sy * F(0x10c))) + (sx * F(0x108))) + F(0xb4)
                py = (((sy * F(0x100)) + (sz * F(0x104))) + (sx * F(0xfc))) + F(0xb0)
                px = (((sy * F(0xf4)) + (sz * F(0xf8))) + (F(0xf0) * sx)) + F(0xac)
                out = [0.0, 0.0, 0.0]
                if mesh_ray(m, old, new, out, styp, (px, py, pz), a + 0xf0, F(0x90)) < 0:
                    continue
                dist = _dist(out, old)
                if not dist >= best or hcar == c:
                    best, hcar, side, rhit = dist, c, k, -1
                    hit = out
        if rhit >= 0 or hcar >= 0:
            if hcar >= 0:
                _car_hit(m, e, kind, owner, hcar, side, net, fx)
            m.put_u32(e + 0x20, 0)
            ph.spawn_particle(R._MemEnv(m, fx), hit[0], hit[1], hit[2], 0.0, 0.0, 0.0, 2.0, 1.0, 0xff00)
        t = f(m.f32(e + 0x20) - dt)
        m.put_f32(e + 0x20, t)
        if not t > 0.0:
            R._w16(m, e, -1)
            m.put_u32(R.G_FX_COUNT, (m.u32(R.G_FX_COUNT) - 1) & 0xffffffff)
        left = (left - 1) & 0xffffffff
        if left == 0:
            return


def _sound(fx, *args):
    ch = fx('sound_play', *args)
    return -1 if ch is None else ch


def _bump(m, c, other, add):
    o = R._car(c) + DAMAGE + 2 * other
    R._w16(m, o, m.i16(o) + add)


def _car_hit(m, e, kind, owner, c, side, net, fx):
    a = R._car(c)
    if side >= 0:
        bit = SIDE_BIT << (side & 1)
        fl = m.u32(a + 0xa8)
        if fl & bit:
            return
        m.put_u32(a + 0xa8, fl | bit)
        if m.u32(a) == m.u32(R.G_VIEW):
            ch = _sound(fx, 6, 0, 1, 1.0)
            if ch >= 0:
                fx('sound_pan', ch, 0.8 if side & 1 else -0.8)
            R.hud_message(m, HUD_HIT_TEXT)
        else:
            _sound(fx, 6, 0, 1, 1.0)
        if net:
            raise NotImplementedError('network hit message (0x44c910 / 0x44bf30) is not ported')
        fx('replay_sound', 6, m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4), 30.0, 1.0)
        _bump(m, c, owner, 10)
        _bump(m, owner, c, -15)
        return
    for o in (0x114, 0x118, 0x11c):
        v = m.f32(a + o)
        m.put_f32(a + o, f(v - v * 0.15))
    if kind == 0:
        m.put_f32(a + 0x524, f(m.f32(a + 0x524) - -0.01))
        t = f(m.f32(a + 0x124) - -1.5)
        m.put_f32(a + 0x124, 3.0 if t > 3.0 else t)
    if owner == m.i32(R.G_VIEW):
        _sound(fx, 8, 0, 0, 1.0)
    if c == m.i32(R.G_VIEW):
        _sound(fx, 9, 0, 0, 1.0)
    if net:
        raise NotImplementedError('network hit message (0x44c910 / 0x44bf30) is not ported')
    fx('replay_sound', 8, m.f32(a + 0xac), m.f32(a + 0xb0), m.f32(a + 0xb4), 30.0, 1.0)
    _bump(m, c, owner, 4)
    _bump(m, owner, c, -1)
