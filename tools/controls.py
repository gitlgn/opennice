# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""The player's controls 0x428340 (called by the driver loop at 0x41fc5d for the car
G_PLAYER 0x4ab8c0 instead of the driver AI 0x429570).

Input (written by the poll 0x448e30, DirectInput, presentation: fx('input_poll')):
    u16 0x4d8164  held key bits; bit i = key binding i of the table 0x4d5000
                  (10 entries of 0x26 bytes: i16 key code (< 0 = unbound), i16 device
                  (0 = keyboard, else a joystick button), u8 key)
    u16 0x4d8166  bits that changed since the previous poll
    f32 0x4d8158  steering axis
    f32 0x4d815c  pedal axis (negative = throttle, positive = brake)
"pressed" below = held and changed, "released" = not held and changed.

    bit 0x001  released: gear up; held, with key 3 unbound: launch hold (+0x2b8 counts down)
    bit 0x002  released: gear down
    bit 0x004  held: +0x2c0 = -0.5 (else 0.5)
    bit 0x008  held (key 3 bound): launch hold +0x2b8 = -0.5 (else 0.5)
    bit 0x010  pressed: fire the item (0x442b50); released: stop a timed item 0 / 3 (0x443ef0)
               (both only after 8 s of race time in mode 4, else 15 s)
    bit 0x020  pressed: next item slot (0x443ef0 on the old one)
    bit 0x040  pressed: previous item slot
    bit 0x080  pressed: next view mode 0x4990c0 (0, 1, 2)
    bit 0x100  back onto the road (0x425a80 at road point +0x43c): keyboard key on
               press, joystick button after 0.5 s held (+0x4 is the hold timer)
    bit 0x200  pressed: horn (sound +0x71c, network 0x44bf30, replay 0x43b610)

Writes of the car: steering +0x174, gear +0x220, shift timer +0x274 = 0.5 and +0x244 = 0
on a shift, launch +0x2b8, +0x2c0, throttle +0x228, brake +0x22c (0.5 while the start
flag 0x40000 is set), reverse state +0x3d8 (option bit 0x10000), item slot +0x3da,
reset timer +0x4; global view mode 0x4990c0; plus whatever the item routines and the
grid place write.
"""
import fractions
import math
import struct

import physics as ph
import race as R

f = ph.f
_div, _sqrt = ph._div, R._sqrt

G_KEYS = 0x4d8164            # u16 held, u16 changed (read as one u32)
G_STEER = 0x4d8158           # f32 steering axis
G_PEDAL = 0x4d815c           # f32 pedal axis
G_ASSIST = 0x4d4f60          # steering mode: 0 road assist, 1 progressive, 2 direct, else none
G_KEY3_CODE = 0x4d5072       # i16 key code of binding 3 (< 0: unbound)
G_KEY8_DEV = 0x4d5132        # i16 device of binding 8 (0 = keyboard)
G_VIEW_MODE = 0x4990c0       # 0..2
OPT_REVERSE = 0x10000        # option bit (0x4d3e3c): braking at a stand engages reverse
START = 0x40000              # car flag: start countdown


def _bits(u):
    return struct.unpack('<f', struct.pack('<I', u))[0]


_M005, _P005 = _bits(0xbba3d70a), _bits(0x3ba3d70a)    # -0.005, 0.005 as floats
_P08, _M08 = _bits(0x3f4ccccd), _bits(0xbf4ccccd)


def _f32_exact(d):
    """Round an exact Decimal (positive, normal range) to the nearest float32 (ties to
    even), without going through a double first."""
    q = fractions.Fraction(d)
    c = f(float(q))
    u = struct.unpack('<I', struct.pack('<f', c))[0]
    best = None
    for v in (u - 1, u, u + 1):
        x = _bits(v)
        e = abs(fractions.Fraction(x) - q)
        if best is None or e < best[0] or (e == best[0] and not v & 1):
            best = (e, v, x)
    return best[2]


def acos_f32(x):
    """The CRT acos 0x45c894 with its result stored straight to a float (fstp dword
    at 0x4288aa): the 64-bit x87 result rounded once. 1.0 gives 0, values above 1,
    infinity and NaN the domain error / NaN result."""
    if x == 1.0:
        return 0.0
    if not 0.0 <= x < 1.0:
        return math.nan
    return _f32_exact(R._acos(x))


def _road_xyz(m, base, i):
    p = (base + ph.ROAD_SIZE * i) & 0xffffffff
    return m.f32(p), m.f32(p + 4), m.f32(p + 8)


def _steer_road(m, a, lc, axis):
    """Mode 0 (0x428551..0x428914): speed-dependent steering plus a pull along the
    road direction (road points +0xec - 1, +0xec, +0xec + 1)."""
    F = lambda o: m.f32(a + o)
    vx, vy, vz = F(0x114), F(0x118), F(0x11c)
    k = f(_sqrt((vx * vx + vy * vy) + vz * vz) / 20.0)
    k = f(1.0 / (k - -1.0))
    k = f(k * 0.6)
    idx, n, base = m.i32(a + 0xec), m.i32(ph.ROAD_COUNT), m.u32(ph.ROAD_BASE)
    i1 = idx + 1
    if not i1 < n:
        i1 -= n
    im = idx - 1
    if im < 0:
        im += n
    x1, y1, z1 = _road_xyz(m, base, i1)
    x0, y0, z0 = _road_xyz(m, base, idx)
    xm, ym, zm = _road_xyz(m, base, im)
    d1 = [f(x1 - x0), f(y1 - y0), f(z1 - z0)]
    d0 = [f(x0 - xm), f(y0 - ym), f(z0 - zm)]
    n0 = f(_sqrt((d0[0] * d0[0] + d0[1] * d0[1]) + d0[2] * d0[2]))
    d0 = [f(_div(v, n0)) for v in d0]
    n1 = f(_sqrt((d1[0] * d1[0] + d1[1] * d1[1]) + d1[2] * d1[2]))
    d1 = [f(_div(v, n1)) for v in d1]
    bend = f(abs((d1[1] * d0[1] + d1[0] * d0[0]) + d1[2] * d0[2]))
    slow = f(1.0 - F(0x238) / 14.0)
    k = f(k + f((1.0 - bend) * 12.0))
    if slow > 0.0:
        slow = f(slow + slow)
        if slow > 1.0:
            slow = 1.0
        k = f(slow + k)
    m.put_f32(a + 0x174, f((k * axis) / (3.0 - lc)))
    t = f((d1[0] * F(0xf8) + d1[2] * F(0x110)) + d1[1] * F(0x104))
    if not t >= 0.0:
        t, d1 = -t, [-v for v in d1]
    ang = acos_f32(t)
    if not (F(0xf0) * d1[0] + F(0xfc) * d1[1]) + F(0x108) * d1[2] >= 0.0:
        ang = -ang
    ang = f(ang * 0.1)
    if not ang >= -0.005:
        ang = _M005
    if ang > 0.005:
        ang = _P005
    return f(ang + F(0x174))


def _steering(m, a):
    """0x428350..0x428980: +0x174 from the steering axis by the assist mode, then
    scaled by (+0x140 - +0x14c) / 25.775 and clamped to +-0.8."""
    F = lambda o: m.f32(a + o)
    vx, vy, vz = F(0x114), F(0x118), F(0x11c)
    lc = f((((F(0x110) * vz) + (F(0x104) * vy)) + (F(0xf8) * vx) - -1.0) / -10.0)
    if not lc >= 0.0:
        lc = 0.0
    if lc > 2.0:
        lc = 2.0
    mode = m.i32(G_ASSIST)
    axis = m.f32(G_STEER)
    if mode == 2:
        k = f(_sqrt((vx * vx + vy * vy) + vz * vz) / 50.0)
        k = f(1.0 / (k * k - -1.0))
        m.put_f32(a + 0x174, f((k * axis) / (3.0 - lc)))
    elif mode == 1:
        k = f(_sqrt((vx * vx + vy * vy) + vz * vz) / 30.0)
        k = f(1.0 / (k * k - -1.0))
        sq = f(axis * axis)
        if not axis >= 0.0:
            sq = -sq
        u = f(axis * 0.3 - sq * -0.6)
        m.put_f32(a + 0x174, f((u * k) / (3.0 - lc)))
    elif mode == 0:
        m.put_f32(a + 0x174, _steer_road(m, a, lc, axis))
    r = f((F(0x140) - F(0x14c)) / 25.775)
    v = f(r * F(0x174))
    m.put_f32(a + 0x174, v)
    if v > 0.8:
        m.put_f32(a + 0x174, _P08)
    if not F(0x174) >= -0.8:
        m.put_f32(a + 0x174, _M08)


def _shift(m, a, gear):
    m.put_u32(a + 0x274, 0x3f000000)
    R._w16(m, a + 0x220, gear)
    m.put_u32(a + 0x244, 0)


def _next_slot(m, a, cid, step):
    """0x428dde / 0x428e51: the next (step 1) or previous (-1) item slot of the driver
    whose state is >= 0, at most 22 tries; item_use on the old slot first. None found:
    +0x3da = -1."""
    j = m.i16(a + 0x3da)
    if j < 0:
        j = 0
    for _ in range(22):
        j += step
        if step > 0 and j >= 22:
            j -= 22
        if step < 0 and j < 0:
            j += 22
        if m.i16((R.DRV_SLOTS + 372 * cid + 8 * j) & 0xffffffff) >= 0:
            R.item_use(m, cid)
            R._w16(m, a + 0x3da, j)
            return
    R._w16(m, a + 0x3da, -1)


def player_controls(m, c, fx=None):
    """0x428340 for car c (the record at race._car(c)); fx(name, *args) gets the
    presentation calls: 'input_poll', and for the horn 'sound_play' (0x452540),
    'net_object' (0x44bf30, 0 offline) and 'replay_sound' (0x43b610); the item fire
    routine passes fx on to its own sounds."""
    fx = fx or R.no_fx
    a = R._car(c)
    F = lambda o: m.f32(a + o)
    fx('input_poll')                                               # 0x448e30
    keys = m.u32(G_KEYS)
    held = keys & 0xffff
    changed = keys >> 16
    pressed = held & changed
    released = ~held & changed & 0xffff
    _steering(m, a)
    cid = m.i32(a)
    if pressed & 0x200 and m.i32(a + 0x71c) >= 0:                  # horn
        sid = m.i32(a + 0x71c)
        fx('sound_play', sid, 0, 0, 1.0)
        fx('net_object', sid, 1.0, cid, 0)
        fx('replay_sound', sid, F(0xac), F(0xb0), F(0xb4), 60.0, 1.0)
    if m.u32(a + R.FL) & START:
        pedal = f(-m.f32(G_PEDAL))
    else:
        if released & 1 and (F(0x2b8) >= 0.0 or m.i16(G_KEY3_CODE) >= 0):
            g = m.i16(a + 0x220)
            if g < m.i16(a + 0x222) and not F(0x534) >= 0.9 or g == 0:
                _shift(m, a, g + 1)
        if released & 2:
            g = m.i16(a + 0x220)
            if g > -1 and not F(0x534) >= 0.9:
                _shift(m, a, g - 1)
        if m.i16(G_KEY3_CODE) < 0:
            if held & 1:
                if F(0x2b8) >= 0.0 and m.i16(a + 0x270) != 0:
                    m.put_f32(a + 0x2b8, f(F(0x2b8) - m.f32(R.G_DT2)))
            else:
                m.put_u32(a + 0x2b8, 0x3f000000)
        elif held & 8 and m.i16(a + 0x270) != 0:
            m.put_u32(a + 0x2b8, 0xbf000000)
        else:
            m.put_u32(a + 0x2b8, 0x3f000000)
        m.put_u32(a + 0x2c0, 0xbf000000 if held & 4 else 0x3f000000)
        if m.f32(R.G_TIME) > (8.0 if m.i32(R.G_MODE) == 4 else 15.0):
            if pressed & 0x10:
                R.item_fire(m, cid, fx)                            # 0x442b50
            if released & 0x10 and m.i16(a + 0x3da) in (0, 3):
                R.item_use(m, cid)                                 # 0x443ef0
        if m.i16(G_KEY8_DEV) == 0:
            if pressed & 0x100:
                R._grid_place(m, a, m.i32(a + 0x43c))              # 0x425a80
        elif held & 0x100:
            t = f(m.f32(ph.G_DT) + F(4))
            m.put_f32(a + 4, t)
            if t > 0.5:
                R._grid_place(m, a, m.i32(a + 0x43c))
        else:
            m.put_u32(a + 4, 0)
        pedal = f(-m.f32(G_PEDAL))
        if m.u32(R.G_OPTIONS) & OPT_REVERSE:                       # 0x448070(0x10000, 0)
            if not pedal >= 0.0:
                if m.i16(a + 0x3d8) == -1 and m.i16(a + 0x220) != -1 and not F(0x534) >= 0.9:
                    R._w16(m, a + 0x3d8, 1)
                    R._w16(m, a + 0x220, -1)
            if (pedal == 0.0 or pedal != pedal) and not F(0x238) >= 0.5:   # zero (or NaN) and slow
                if m.i16(a + 0x3d8) == 1:
                    R._w16(m, a + 0x220, 1)
                R._w16(m, a + 0x3d8, -1)
            elif m.i16(a + 0x3d8) == -1:
                R._w16(m, a + 0x3d8, 0)
            if m.i16(a + 0x3d8) == 1:
                pedal = -pedal
    if pedal > 0.0:                                                # throttle
        x = f(pedal - 0.1)
        if not x >= 0.0:
            x = 0.0
        x = f(x * 1.2)
        if x > 1.0:
            x = 1.0
        m.put_u32(a + 0x22c, 0)
        m.put_f32(a + 0x228, f(x * x))
    else:                                                          # brake
        x = f(-pedal - 0.1)
        if not x >= 0.0:
            x = 0.0
        x = f(x * 1.5)
        if x > 1.0:
            x = 1.0
        m.put_u32(a + 0x228, 0)
        m.put_f32(a + 0x22c, f(x * x))
    if m.u32(a + R.FL) & START:
        m.put_u32(a + 0x22c, 0x3f000000)
    if pressed & 0x20 and m.i16(a + 0x3dc) > 1:
        _next_slot(m, a, cid, 1)
    if pressed & 0x40 and m.i16(a + 0x3dc) > 1:
        _next_slot(m, a, cid, -1)
    if pressed & 0x80:
        v = (m.i32(G_VIEW_MODE) + 1) & 0xffffffff
        m.put_u32(G_VIEW_MODE, 0 if ph._i32(v) > 2 else v)
