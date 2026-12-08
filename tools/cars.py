# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Race start: a car's 0x778-byte record built from its car type, driver record and
the track (engine routines 0x424c50, 0x4253c0, 0x425a80).

    add_car(w, root, driver)   -> car index; record at CARS + CAR_SIZE * index

Needs a world with the track (world.build_track) and the car types
(world.load_car_types). The driver record (372 bytes at DRIVERS + 372 * driver) and
the random seed are race set-up inputs.
"""
import math
import struct

import numpy as np

import physics as ph
import world

DRIVERS, DRIVER_SIZE = 0x4c5b2c, 372      # physics.py's driver base 0x4c5b88 is +0x5c of this
G_NEXT_TYPE = world.G_NEXT_TYPE
G_ROLL = 0x4ab848
G_CAR_PAINT = 0x499170
G_OPTIONS = 0x4d3e3c
G_CAM_MODE, G_GAME_MODE = 0x4c5b04, 0x4ab894
G_PRECIP = 0x485724            # precipitation: 0 none, 1 rain, 2 snow (wet grip)
SEED = 0x46e384
OPT_HIGH_DETAIL, OPT_REFU_ALT = 0x20, 0x80000
TUNE = tuple(float(np.float32(x)) for x in             # f32 table 0x46d8d0
             (1.0, 1.08, 1.12, 1.16, 1.18, 1.2, 1.0, 1.2, 1.3, 1.4, 1.45, 1.5))

f = world.f32


DRIVER_NAMES = 0x46e428          # 8 pointers to the default display names (exe data)


def startup_drivers(m, user=b''):
    """WinMain's driver set-up (0x449e04..0x449e5e, 0x449e72, 0x449fc7, 0x44a022):
    0x4c5b10..0x4d4048 cleared, then per driver 22 empty item slots (+0x96 state and
    +0x9c kind = -1), display name +0x38 from the table at DRIVER_NAMES, driver 0's
    display name = the Windows user name (GetUserNameA; `user`), driver 0's +0xc and
    +0x10 = 0, grid position +0x92 = driver + 1; also the options block's grip 100 %
    (0x4d3e50) and lap-record threshold 120.0 s (0x4d3e48)."""
    m.m.write(0x4c5b10, bytes(4 * 0x394e))
    for c in range(8):
        D = DRIVERS + DRIVER_SIZE * c
        for j in range(22):
            m.m.write(D + 0x96 + 8 * j, (0xffff).to_bytes(2, 'little'))
            m.m.write(D + 0x9c + 8 * j, (0xffff).to_bytes(2, 'little'))
        p = m.u32(DRIVER_NAMES + 4 * c)
        name = bytes(m.m.read(p, 64)).split(b'\0')[0]
        m.m.write(D + 0x38, name + b'\0')
    m.m.write(DRIVERS + 0x38, user[:16] + b'\0')       # GetUserNameA, buffer 0x11
    m.write(0x4d3e50, (100).to_bytes(2, 'little'))
    m.put_u32(0x4d3e38, 0)
    m.put_u32(0x4d3e48, 0x42f00000)
    m.put_u32(DRIVERS + 0x10, 0)
    m.put_u32(DRIVERS + 0xc, 0)
    for c in range(8):
        m.write(DRIVERS + DRIVER_SIZE * c + 0x92, (c + 1).to_bytes(2, 'little'))


def _ft(x):
    return float(np.float32(x))


def car_type_index(w, name):
    """0x4480d0: index of the car type whose code equals name (case-blind), else 0."""
    key = name.upper()
    for t in range(w.m.i32(world.G_NCARTYPES)):
        code = bytes(w.mem.read(world.CAR_TYPES + world.CAR_TYPE_SIZE * t, 12)).split(b'\0')[0]
        if code.decode('latin1').upper() == key:
            return t
    return 0


def _rand(m):
    """0x4481a0 on the seed in memory."""
    s = (m.u32(SEED) * 0xcba9) & 0xffffffff
    m.put_u32(SEED, s)
    v = s - (1 << 32) if s & 0x80000000 else s
    return (v >> 8) & 0x7fff


def _mesh(w, root, code, name, t, sub, paint):
    """0x42cfe0 with path Autos\\<code>: name '%X' -> flags, file <sub>\\X.OIF (or X.OIF
    without sub); paint replaces the texture named like the mesh. False when missing."""
    base = name[1:] if name[:1] in '%&' else name
    parts = ('Autos', code, 'Objects') + ((sub,) if sub else ()) + (base + '.OIF',)
    buf = world.game_file(root, *parts)
    if buf is None:
        return False
    world.load_mesh(w, buf, name, t, paint=(base, paint) if paint else None)
    return True


def _opt(m, bit):
    return bool(m.u32(G_OPTIONS) & bit)


def add_car(w, root, driver):
    """0x424c50(driver): next car record from the driver's car, paint and tuning."""
    m = w.m
    D = DRIVERS + DRIVER_SIZE * driver
    dname = bytes(w.mem.read(D, 12)).split(b'\0')[0].decode('latin1')
    ti = car_type_index(w, dname)
    T = world.CAR_TYPES + world.CAR_TYPE_SIZE * ti
    paint_k = m.i32(D + 0xc)
    ntex = m.i32(T + 0x13c)
    if paint_k >= ntex:
        paint_k = ntex - 1
    car = m.i32(ph.CAR_COUNT)
    m.put_u32(ph.CAR_COUNT, car + 1)
    rec = CarRecord()
    r = rec
    r.i32[0x0] = car
    r.i16[0x5c] = ti
    r.i32[0x3f8] = driver
    r.i32[0x734] = -1
    for o in range(0x738, 0x754 + 1, 4):
        r.i32[o] = -1
    m.put_u32(D + 0x158, 0)
    m.put_u32(D + 0x15c, 0)
    w.mem.write(D + 0x160, b'\0\0')
    r.u32[0x4dc] = 0x3f800000
    for k in range(8):
        r.i16[0x4b4 + 2 * k] = (_rand(m) & 7) - 3
    r.i32[0x4a4] = -1
    r.i16[0x4c4] = -1
    v = _rand(m) & 0x1f
    r.f32[0x4cc] = f(f(float(v)) * 0.1)

    # meshes: body (hidt or norm), body ldt1, ldt2, collision box, tyre hidt / norm / ldt1
    code = bytes(w.mem.read(T, 12)).split(b'\0')[0].decode('latin1')
    paint = bytes(w.mem.read(T + 0x140 + 12 * paint_k, 12)).split(b'\0')[0].decode('latin1')
    tyre = bytes(w.mem.read(T + 0xb0, 12)).split(b'\0')[0].decode('latin1')
    nt = m.i32(G_NEXT_TYPE)
    r.i16[0x5e] = nt
    if _opt(m, OPT_HIGH_DETAIL):
        m.put_u32(G_CAR_PAINT, 1)
        ok = _mesh(w, root, code, '%' + code, nt, 'hidt', paint)
        m.put_u32(G_CAR_PAINT, 0)
    else:
        ok = _mesh(w, root, code, '%' + code, nt, 'norm', paint)
    if not ok:
        raise FileNotFoundError(f'no body mesh for car {code}')
    m.put_u32(G_NEXT_TYPE, nt + 1)
    h = world.texture_handle(w, paint)
    world.mark_paint(w, r.i16[0x5e], h)
    r.i16[0x60] = r.i16[0x62] = r.i16[0x5e]
    nt = m.i32(G_NEXT_TYPE)
    if _mesh(w, root, code, '%' + code, nt, 'ldt1', paint):
        r.i16[0x60] = nt
        world.mark_paint(w, nt, world.texture_handle(w, paint))
        r.i16[0x62] = nt
        nt += 1
        m.put_u32(G_NEXT_TYPE, nt)
        if _mesh(w, root, code, code, nt, 'ldt2', paint):
            r.i16[0x62] = nt
            m.put_u32(G_NEXT_TYPE, nt + 1)
    r.i16[0x6a] = r.i16[0x62]
    nt = m.i32(G_NEXT_TYPE)
    if _mesh(w, root, code, 'colli', nt, None, None):
        r.i16[0x6a] = nt
        m.put_u32(G_NEXT_TYPE, nt + 1)
    nt = m.i32(G_NEXT_TYPE)
    r.i16[0x64] = nt
    if not _mesh(w, root, code, tyre, nt, 'hidt', None):
        raise FileNotFoundError(f'no tyre mesh {tyre}')
    nt += 1
    m.put_u32(G_NEXT_TYPE, nt)
    r.i16[0x66] = nt
    if not _mesh(w, root, code, tyre, nt, 'norm', None):
        raise FileNotFoundError(f'no tyre mesh {tyre}')
    nt += 1
    m.put_u32(G_NEXT_TYPE, nt)
    r.i16[0x68] = r.i16[0x64]
    if _mesh(w, root, code, tyre, nt, 'ldt1', None):
        r.i16[0x68] = nt
        m.put_u32(G_NEXT_TYPE, nt + 1)

    # orientation, flags, tuning (0x4251be..0x425390)
    r.f32[0xf0:0xf0 + 36] = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
    r.u32[0xa8] = 0x40000
    r.i16[0x270] = m.i16(D + 0x56)
    r.u32[0x24c] = m.u32(T + 0x134)
    r.f32[0x188] = f((m.f32(T + 0x128) * m.f32(G_ROLL)) / TUNE[6 + m.i16(D + 0x50)])
    k = TUNE[m.i16(D + 0x4c)]
    r.f32[0x264] = f(m.f32(T + 0x1d0) * k)
    r.f32[0x254] = f(m.f32(T + 0x12c) * k)
    r.f32[0x258] = f(m.f32(T + 0x130) * k)
    r.f32[0x268] = f(TUNE[m.i16(D + 0x4e)] * m.f32(T + 0x1d4))
    r.i16[0x222] = m.i16(T + 0x120)
    r.u32[0x23c] = m.u32(T + 0x11c)
    r.f32[0x224] = 1000.0
    r.u32[0x1a8] = 0x3f800000
    for j in range(12):
        r.f32[0x514 + 4 * j] = f(f(float(m.i16(D + 0x62 + 2 * j))) * 0.01)
    r.u32[0x90] = r.u32[0x94] = 0x3f800000
    w.mem.write(ph.CARS + ph.CAR_SIZE * car, rec.b.tobytes())
    _car_constants(w, car)
    s = np.frombuffer(bytes(w.mem.read(ph.CARS + ph.CAR_SIZE * car, ph.CAR_SIZE)), '<f4').copy()
    ph.grid_place(s, m.i32(ph.ROAD_COUNT) - 4, ph.Env(mem=m))
    w.mem.write(ph.CARS + ph.CAR_SIZE * car, s.tobytes())
    return car


class CarRecord:
    """0x778 bytes with typed views indexed by byte offset."""

    def __init__(self, data=None):
        self.b = np.zeros(ph.CAR_SIZE, np.uint8) if data is None else np.frombuffer(data, np.uint8).copy()
        self.i32 = _View(self.b, '<i4')
        self.u32 = _View(self.b, '<u4')
        self.i16 = _View(self.b, '<i2')
        self.f32 = _View(self.b, '<f4')


class _View:
    def __init__(self, b, dt):
        self.b, self.dt = b, np.dtype(dt)

    def _a(self, o):
        n = self.dt.itemsize
        assert o % n == 0
        return self.b.view(self.dt), o // n

    def __getitem__(self, o):
        if isinstance(o, slice):
            a, i = self._a(o.start)
            return a[i:i + (o.stop - o.start) // self.dt.itemsize]
        a, i = self._a(o)
        return a[i].item()

    def __setitem__(self, o, v):
        if isinstance(o, slice):
            a, i = self._a(o.start)
            a[i:i + (o.stop - o.start) // self.dt.itemsize] = v
            return
        a, i = self._a(o)
        a[i] = v


def _car_constants(w, car):
    """0x4253c0: body bounding box, wheel, camera, gearbox, engine and grip constants."""
    m = w.m
    C = ph.CARS + ph.CAR_SIZE * car
    r = CarRecord(bytes(w.mem.read(C, ph.CAR_SIZE)))
    D = DRIVERS + DRIVER_SIZE * car
    T = world.CAR_TYPES + world.CAR_TYPE_SIZE * r.i16[0x5c]
    S = r.f32[0x90]
    e = world.MESHES + world.MESH_SIZE * r.i16[0x5e]
    nv, va = m.i32(e), m.u32(e + 0x10)
    lo, hi = [0.0] * 3, [0.0] * 3
    for i in range(nv):
        p = [f(m.f32(va + world.MESH_VERT * i + 4 + 4 * k) * S) for k in range(3)]
        for k in range(3):
            if i == 0:
                lo[k] = hi[k] = p[k]
            else:
                if p[k] < lo[k]:
                    lo[k] = p[k]
                if p[k] > hi[k]:
                    hi[k] = p[k]
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    r.f32[0x378:0x378 + 96] = (x1, y0, z1, x1, y0, z0, x0, y0, z0, x0, y0, z1,
                               x1, y1, z1, x1, y1, z0, x0, y1, z0, x0, y1, z1)
    r.f32[0x6c], r.f32[0x70], r.f32[0x74] = x1, z0, z1
    r.f32[0x450:0x450 + 36] = (x0, 0.0, z1, x1, 0.0, z1, x0, 0.0, z0)
    r.f32[0x474:0x474 + 36] = (x1, 0.0, z0, x0, y1, -4.0, x1, y1, -4.0)
    r.f32[0x2b4] = f(m.f32(e + 8) * S)
    r.f32[0x26c] = f(m.f32(T + 0x1d8) * S)
    r.f32[0x13c] = 0.0
    r.f32[0x138] = f(m.f32(T + 0x8c) * S)
    r.f32[0x140] = f(m.f32(T + 0x94) * S)
    r.f32[0x148] = 0.0
    r.f32[0x144] = f(m.f32(T + 0x90) * S)
    r.f32[0x14c] = f(m.f32(T + 0x98) * S)
    r.f32[0x168] = f(m.f32(T + 0xa0) * S)
    r.f32[0x16c] = f(m.f32(T + 0xa4) * S)
    k = f(f(f(float(m.i16(D + 0x58))) * 0.4) + 1.0)
    r.f32[0x180] = f(m.f32(T + 0xa8) * k)
    k = f(f(f(float(m.i16(D + 0x58))) * 0.25) + 1.0)
    r.f32[0x150] = f(m.f32(T + 0xac) * k)
    if m.i32(G_CAM_MODE) == 0:
        r.f32[0x78] = f(m.f32(T + 0x1dc) * S)
        r.f32[0x7c] = f(m.f32(T + 0x1e0) * S)
    elif m.i32(G_GAME_MODE) == 6:
        a, b = r.f32[0x70], r.f32[0x74]
        if a < 0.0:
            a = f(-a)
        if b > a:
            a = b
        r.f32[0x7c] = 10.0
        r.f32[0x78] = f(-f(a * 1.25))
    else:
        r.f32[0x78], r.f32[0x7c] = -82.0, 34.0
    r.f32[0x88] = f(m.f32(T + 0x1ec) * S)
    r.f32[0x8c] = f(m.f32(T + 0x1f0) * S)
    r.f32[0x80] = f(m.f32(T + 0x1e4) * S)
    r.f32[0x84] = f(m.f32(T + 0x1e8) * S)
    r.f32[0x18c] = f(m.f32(T + 0x9c) * S)
    r.f32[0x170] = f(m.f32(T + 0x138) * S)
    k = f(f(f(float(m.i16(D + 0x5a))) * 0.125) + 1.0)
    for j in range(8):
        r.f32[0x200 + 4 * j] = f(m.f32(T + 0xfc + 4 * j) / k)
    k = f(TUNE[m.i16(D + 0x4a)] * S)
    refu = m.i16(T + (0x1fa if _opt(m, OPT_REFU_ALT) else 0x1f8))
    q = f(f(float(refu)) * 0.01)
    mx = 0.0
    for j in range(16):
        v = f((q * k) * m.f32(T + 0xbc + 4 * j))
        r.f32[0x1c0 + 4 * j] = v
        if v > mx:
            mx = v
    r.f32[0x25c] = f(mx * 1.5)
    r.f32[0x260] = f(2.0 * (20160.0 / (mx + 50.0)))
    k = f(TUNE[m.i16(D + 0x4c)] * m.f32(G_ROLL))
    if _opt(m, OPT_REFU_ALT):
        k = f(f(f(f(float(m.i16(T + 0x1fc))) * 0.01)) * k)
    k = f(m.f32(T + 0x124) * k)
    r.f32[0x184] = k
    if (m.u32(G_PRECIP) != 0) != (m.i16(D + 0x5c) != 0):
        r.f32[0x184] = f(k * 0.7)
    r.f32[0x404] = f(math.sqrt(r.f32[0x184]))
    w.mem.write(C, r.b.tobytes())
