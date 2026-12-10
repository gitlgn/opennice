# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""The in-race camera: the block 0x421164..0x421982 of the race loop 0x41e710.

The race loop computes the camera inline, once a frame after the cars' physics and
the camera car's sounds (0x4201a4..0x42041f, not here). With the network flags 0x4d465c,
0x4da410 and 0x4c5b00 all set it runs the network / attract camera 0x420443..0x42115f
instead (random car switching by timer); that branch is not ported (camera_frame raises).

Camera state (written here)
---------------------------
    f32 0x485770      field-of-view value: screen width 0x4e1a94 (mode 2) or width / 10
    f32 0x485774      0.5 (mode 2) or 5.0 (modes 0 and 1)
    f32 0x485778..    camera position (3)
    f32 0x485784..    camera matrix (3x3, row-major, columns right / up / forward)
    f32 0x485698..    rear-view mirror camera (option bit 0x10): position 9.25 along the
    f32 0x4856a4..    camera car's up column, matrix = the car's with the forward column
                      negated (0x485698..0x4856c4)

View modes (u32 0x4990c0, switched by the player's key 0x80, see controls.py; the test
races run in mode 0):
    0  fixed to the car: the car's matrix (+0xf0) as is, position = car + matrix x
       (a, b, 0) with a = +0x88, b = +0x8c; 0x485770 = width / 10, 0x485774 = 5
    1  chase ("tow rope"): the point +0x408 / +0x410 is pulled to the distance +0x78
       (doubled with car flag 0x20000) from the car position + 0.1 x +0x14c along the
       car's forward column, in x / z; +0x40c = the car's y. Matrix: forward = towards
       the car, up = the road's vector +0x10 / +0x1c / +0x28 interpolated between the
       road points +0xec and +0xec + 1 by the distance +0x30, re-orthonormalised;
       position = point + up x (+0x7c - m[5] x +0x78) (doubled with 0x20000). For
       +0x78 <= 0 (or NaN) the point's x / z enter negated and up = (0, 1, 0).
    2  fixed to the car, swaying: car matrix x rot_euler(+0x120 / 20, 0, +0x128 / 20)
       at car + matrix x (+0x80, +0x84, 0); 0x485770 = width, 0x485774 = 0.5
    other values: only the steps below.
Mouse look (stack local [esp+0x5c] != 0, toggled by the race loop at 0x41f611): the
mouse deltas x 0.025 are added to the mode's two angles (mode 0 +0x88 / +0x8c, mode 1
+0x78 / +0x7c, mode 2 +0x80 / +0x84), which are also kept in the driver's profile
(0x4cbfe4 + 0x200 x i16 +0x5c: +0 / +4 mode 1, +8 / +0xc mode 2, +0x10 / +0x14 mode 0).
Free look (0x4d82c0 set and option bit 0x2000000 clear): the matrix is turned by
rot_euler(-1.2 * 0x4d5188, 1.8 * 0x4d5184, 0).

Mouse (0x4492c0): DirectInput GetDeviceState of the mouse 0x4d4acc, a presentation
call: fx('mouse_state') -> (dx, dy, dz, buttons) with buttons the 4 button bytes as a
little-endian u32, or None for DIERR_INPUTLOST (0x8007001e), after which the routine
re-acquires the device (fx('mouse_acquire')) and returns without touching its globals.
Otherwise: i16 0x4d4ad8 = dy, i16 0x4d4adc = dx, i16 0x4d4f58 += dx clamped to
[0, 0x4e1a94 - 1], i16 0x4d4f54 += dy clamped to [0, 0x4e1ca4 - 1] (upper bound first),
u16 0x4d4f5c = button bits (bit i = byte i & 0x80), u16 0x4d82b4 = the bits that changed.

Stack locals of the race function (`loc`, keyed by esp offset, raw u32): read 0x5c
(mouse look on); written (temporaries, dead after 0x421982): 0x14, 0x18, 0x1c, 0x20,
0x24, 0x28, 0x2c, 0x34, 0x38, the 3x3 matrices 0x68..0x88 (0x414350 output) and
0xe4..0x104 (free-look product). Nothing carries over to the next frame.

Other code that writes the camera globals (not ported here): the reset 0x40ece0 (race
set-up 0x41e7eb, replay start 0x43d60f), the race loop's mouse-orbit block
0x41f7cf..0x41f9e2 (taken when 0x4493a0 returns 0 and [esp+0x94] is 0; it jumps past the
frame to 0x421daa), the network camera 0x420443..0x42115f and the replay playback
0x43d570. Readers: drawing 0x40bef0 (copies 0x485770.. to 0x4990d8, 0x413920 derives
0x4857c0..), rain / snow 0x412a70, the recorder 0x43a260, the sound listener 0x442130.

Infinite rotation angles (+0x120 / +0x128, 0x4d5184 / 0x4d5188) raise in rot_euler
(math.sin) where the game's CRT gives NaN.

Arithmetic like the original: x87 doubles, f() at every float store; rot_euler
(0x414350), mat_mul (0x414220), orthonormalisation (0x4145e0, x87 division), CRT sqrt
(0x45c584, x87 fsqrt result).
"""
import struct

import physics as ph
import race as R
import recorder as REC

f = ph.f
_div = ph._div
_sqrt = R._sqrt

G_VIEW = 0x4af498            # camera car index
G_VIEW_MODE = 0x4990c0
G_NET = (0x4d465c, 0x4da410, 0x4c5b00)
G_OPTIONS = R.G_OPTIONS      # 0x4d3e3c, read by the option test 0x448070(bit, 0)
OPT_MIRROR = 0x10
OPT_NO_FREELOOK = 0x2000000
G_FREELOOK = 0x4d82c0
G_LOOK = (0x4d5184, 0x4d5188)
G_SCREEN_W, G_SCREEN_H = 0x4e1a94, 0x4e1ca4
CAM_FOV, CAM_K, CAM_POS, CAM_ROT = 0x485770, 0x485774, 0x485778, 0x485784
MIRROR_POS, MIRROR_ROT = 0x485698, 0x4856a4
PROFILES = 0x4cbfe4          # driver profile camera angles, 0x200 per driver
# mouse (0x4492c0)
M_DY, M_DX = 0x4d4ad8, 0x4d4adc
M_X, M_Y = 0x4d4f58, 0x4d4f54
M_BTN, M_BTN_CHG = 0x4d4f5c, 0x4d82b4
INPUT_LOST = 0x8007001e

_W = 0xffffffff


def _bits(u):
    return struct.unpack('<f', struct.pack('<I', u & _W))[0]


def _raw(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


def _w16(m, a, v):
    m.write(a, struct.pack('<H', v & 0xffff))


def _s16(v):
    v &= 0xffff
    return v - 0x10000 if v & 0x8000 else v


def mouse_poll(m, fx):
    """0x4492c0."""
    st = fx('mouse_state') if fx else (0, 0, 0, 0)
    if st is None:                                   # DIERR_INPUTLOST: re-acquire
        if fx:
            fx('mouse_acquire')
        return
    dx, dy, _dz, btn = st
    x = (m.u16(M_X) + dx) & 0xffff
    y = (m.u16(M_Y) + dy) & 0xffff
    _w16(m, M_DY, dy)
    _w16(m, M_DX, dx)
    _w16(m, M_X, x)
    _w16(m, M_Y, y)
    w = m.i32(G_SCREEN_W)
    if not _s16(x) < w:
        x = (w - 1) & 0xffff
        _w16(m, M_X, x)
    h = m.i32(G_SCREEN_H)
    if not _s16(y) < h:
        y = (h - 1) & 0xffff
        _w16(m, M_Y, y)
    if _s16(x) < 0:
        _w16(m, M_X, 0)
    if _s16(y) < 0:
        _w16(m, M_Y, 0)
    bits = 0
    for i in (3, 2, 1, 0):
        bits = (bits << 1) | (1 if (btn >> (8 * i)) & 0x80 else 0)
    _w16(m, M_BTN_CHG, bits ^ m.u32(M_BTN))
    _w16(m, M_BTN, bits)


def _look_offset(m, car, a, b, loc):
    """Position = car position + car matrix x (a, b, 0) (modes 0 and 2); the three sums
    go through the locals 0x2c / 0x34 / 0x28 (which hold the car position)."""
    Rm = [m.f32(car + 0xf0 + 4 * k) for k in range(9)]
    loc[0x14], loc[0x1c] = _raw(a), _raw(b)
    x = f((Rm[1] * a + Rm[2] * b) + _bits(loc[0x2c]))
    y = f((Rm[5] * b + Rm[4] * a) + _bits(loc[0x34]))
    z = f((Rm[7] * a + Rm[8] * b) + _bits(loc[0x28]))
    loc[0x2c], loc[0x34], loc[0x28] = _raw(x), _raw(y), _raw(z)
    for k, v in enumerate((x, y, z)):
        m.put_f32(CAM_POS + 4 * k, v)


def _mouse_angles(m, car, o, first, second, loc):
    """Mouse look: +o += first, +o+4 += second, copied into the driver's profile at
    +po / +po+4. `first` / `second` are the local offsets holding the deltas."""
    v = f(_bits(loc[first]) + m.f32(car + o))
    loc[first] = _raw(v)
    m.put_u32(car + o, loc[first])
    m.put_f32(car + o + 4, f(_bits(loc[second]) + m.f32(car + o + 4)))
    po = {0x78: 0, 0x80: 8, 0x88: 0x10}[o]
    m.put_u32((PROFILES + po + (m.i16(car + 0x5c) << 9)) & _W, loc[first])
    m.put_u32((PROFILES + po + 4 + (m.i16(car + 0x5c) << 9)) & _W, m.u32(car + o + 4))


def _put_rot(m, a, M):
    for k in range(9):
        m.put_f32(a + 4 * k, M[k])


def _get_rot(m, a):
    return [m.f32(a + 4 * k) for k in range(9)]


def _loc_rot(loc, o, M):
    for k in range(9):
        loc[o + 4 * k] = _raw(M[k])


def _chase(m, car, loc):
    """View mode 1 after the mouse step (0x42136e..0x421738)."""
    F = lambda o: m.f32(car + o)
    flags = m.u32(car + 0xa8)
    s = f(F(0x14c) * 0.1)
    loc[0x14] = _raw(s)
    px = f(F(0xf8) * s + _bits(loc[0x2c]))
    pz = f(F(0x110) * s + _bits(loc[0x28]))
    loc[0x2c], loc[0x28] = _raw(px), _raw(pz)
    d = F(0x78)
    ahead = d > 0.0                                   # NaN: look-back branch
    x0, x1 = F(0x408), F(0x410)
    if ahead:
        dx, dz = f(x0 - px), f(x1 - pz)
    else:
        dx, dz = f(-x0 - px), f(-x1 - pz)
    dist = d
    if flags & 0x20000:
        dist = f(dist + dist)
    loc[0x20], loc[0x24], loc[0x1c] = _raw(dx), _raw(dz), _raw(dist)
    q = f(_div(_sqrt(dx * dx + dz * dz), dist))
    m.put_u32(car + 0x40c, m.u32(car + 0xb0))         # height = the car's y
    loc[0x14] = _raw(q)
    ux, uz = f(_div(dx, q)), f(_div(dz, q))
    m.put_f32(car + 0x408, f(ux + px))
    m.put_f32(car + 0x410, f(uz + pz))
    sx, sz = f(ux / 50.0), f(uz / 50.0)
    loc[0x20], loc[0x24] = _raw(sx), _raw(sz)
    loc[0x18] = _raw(f(-sz))
    if ahead:
        rec = (m.u32(ph.ROAD_BASE) + ((m.i32(car + 0xec) * ph.ROAD_SIZE) & _W)) & _W
        nxt = (rec + ph.ROAD_SIZE) & _W     # no wrap at the last point
        r10, r1c, r28 = m.f32(rec + 0x10), m.f32(rec + 0x1c), m.f32(rec + 0x28)
        loc[0x34], loc[0x2c], loc[0x28] = m.u32(rec + 0x1c), m.u32(rec + 0x10), m.u32(rec + 0x28)
        r30 = m.f32(rec + 0x30)
        t = f(_div(f(F(0x30) - r30), m.f32(nxt + 0x30) - r30))
        loc[0x14] = _raw(t)
        M = [f(-sz), f((m.f32(nxt + 0x10) - r10) * t + r10), f(-sx),
             0.0, f((m.f32(nxt + 0x1c) - r1c) * t + r1c), 0.0,
             sx, f((m.f32(nxt + 0x28) - r28) * t + r28), f(-sz)]
    else:
        M = [f(-sz), 0.0, f(-sx), 0.0, 1.0, 0.0, sx, 0.0, f(-sz)]
    M = REC._orthonormalize(M)
    _put_rot(m, CAM_ROT, M)
    h = f(F(0x7c) - M[5] * F(0x78))
    if flags & 0x20000:
        h = f(h + h)
    loc[0x14] = _raw(h)
    m.put_f32(CAM_POS, f(h * M[1] + F(0x408)))
    m.put_f32(CAM_POS + 4, f(h * M[4] + F(0x40c)))
    m.put_f32(CAM_POS + 8, f(h * M[7] + F(0x410)))
    m.put_u32(CAM_K, 0x40a00000)
    w = f(float(m.i32(G_SCREEN_W)))
    loc[0x18] = _raw(w)
    m.put_f32(CAM_FOV, f(w / 10.0))


def camera_frame(m, loc, fx=None):
    """The camera block of the race loop (0x421164..0x421982) for the camera car
    0x4af498. `loc`: the race function's stack locals by esp offset (raw u32), updated
    in place. fx: presentation calls ('mouse_state', 'mouse_acquire')."""
    if all(m.u32(a) for a in G_NET):
        raise NotImplementedError('network / attract camera 0x420443 not ported')
    car = (ph.CARS + ph.CAR_SIZE * m.i32(G_VIEW)) & _W
    loc[0x2c], loc[0x34], loc[0x28] = m.u32(car + 0xac), m.u32(car + 0xb0), m.u32(car + 0xb4)
    mouse_poll(m, fx)
    look = loc.get(0x5c, 0)
    loc[0x18] = _raw(f(-f(float(m.i16(M_DY))) * 0.025))
    loc[0x38] = _raw(f(f(float(m.i16(M_DX))) * 0.025))
    mode = m.u32(G_VIEW_MODE)
    if mode == 2:                                    # fixed, swaying
        if look:
            _mouse_angles(m, car, 0x80, 0x18, 0x38, loc)
        _look_offset(m, car, m.f32(car + 0x80), m.f32(car + 0x84), loc)
        a = f(m.f32(car + 0x128) * 0.05)
        b = f(m.f32(car + 0x120) * 0.05)
        loc[0x18] = _raw(b)
        E = ph.rot_euler(b, 0.0, a)
        _loc_rot(loc, 0x68, E)
        _put_rot(m, CAM_ROT, ph.mat_mul(_get_rot(m, car + 0xf0), E))
        m.put_u32(CAM_K, 0x3f000000)
        m.put_f32(CAM_FOV, f(float(m.i32(G_SCREEN_W))))
    elif mode == 1:                                  # chase
        if look:
            _mouse_angles(m, car, 0x78, 0x38, 0x18, loc)
        _chase(m, car, loc)
    elif mode == 0:                                  # fixed to the car
        if look:
            _mouse_angles(m, car, 0x88, 0x18, 0x38, loc)
        w = f(float(m.i32(G_SCREEN_W)))
        a, b = m.f32(car + 0x88), m.f32(car + 0x8c)
        _look_offset(m, car, a, b, loc)
        loc[0x18] = _raw(w)
        m.write(CAM_ROT, bytes(m.read(car + 0xf0, 36)))
        m.put_f32(CAM_FOV, f(w / 10.0))
        m.put_u32(CAM_K, 0x40a00000)
    # free look
    if m.u32(G_FREELOOK) and not m.u32(G_OPTIONS) & OPT_NO_FREELOOK:
        loc[0x2c], loc[0x34] = m.u32(G_LOOK[0]), m.u32(G_LOOK[1])
        yaw = f(_bits(loc[0x2c]) * 1.8)
        pitch = f(-_bits(loc[0x34]) * 1.2)
        loc[0x18] = _raw(pitch)
        E = ph.rot_euler(pitch, yaw, 0.0)
        _loc_rot(loc, 0x68, E)
        P = ph.mat_mul(_get_rot(m, CAM_ROT), E)
        _loc_rot(loc, 0xe4, P)
        _put_rot(m, CAM_ROT, P)
    # rear-view mirror
    if m.u32(G_OPTIONS) & OPT_MIRROR:
        F = lambda o: m.f32(car + o)
        k = _bits(0xc1140000)                        # -9.25
        m.put_f32(MIRROR_POS, f(F(0xac) - F(0xf4) * k))
        m.put_f32(MIRROR_POS + 4, f(F(0xb0) - F(0x100) * k))
        m.put_f32(MIRROR_POS + 8, f(F(0xb4) - F(0x10c) * k))
        for dst, src in ((0x0, 0xf0), (0xc, 0xfc), (0x18, 0x108), (0x4, 0xf4), (0x10, 0x100), (0x1c, 0x10c)):
            m.put_u32(MIRROR_ROT + dst, m.u32(car + src))
        for dst, src in ((0x8, 0xf8), (0x14, 0x104), (0x20, 0x110)):
            m.put_f32(MIRROR_ROT + dst, f(-F(src)))
