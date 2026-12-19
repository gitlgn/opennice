# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Rain and snow particles of the frame tail: 0x412a70 (precip_frame).

The race condition ("Rennbedingungen", arcade.txt texts 127..133: Tag, Nacht, Regen,
Schnee, Nebel, Abends, Morgens) is the menu's options word 0x4d3e30, copied to
0x4b2fb4 when the race is set up (0x42334a). The level load 0x42ec60 clears
0x485724 and sets it from that condition: Regen (2) -> 1 (0x42ecc5, fog density
0.00015), Schnee (3) -> 2 (0x42ecdd, fog 0.0004). The world unload 0x431460 clears it.
So 0x485724 is the precipitation kind: 0 none, 1 rain, 2 snow. (The physics step reads
the same word for the wet-road grip; tools/cars.py: G_PRECIP.)

Every frame with precipitation, 0x412a70 moves 256 particles (0x18 bytes each at
0x49fc50: +0/+4/+8 f32 position, +0xc/+0x10/+0x14 f32 velocity) in a box around the
camera car (0x4af498): x across [-90, 90] (wraps by 180), y up (falls; below -20 it
gets 128 higher and a new random x and z), z ahead [-10, 255] (wraps by 245). The
particles move with their velocity plus minus ten times the camera car's velocity
(+0x114..+0x11c) turned into the box frame: the yaw-only part of the camera matrix
0x485784 (or the whole matrix when it looks straight up/down), which is kept at
0x4a3a50 for the draw routines (0x412f20 rain, 0x413120 snow; skipped in tunnels).
On the first call (count 0x499308 == 0, cleared by session start 0x41e793 and the
replay start 0x43d5e5) the particles are seeded at random and the count set to 256.
Falling speed: rain 350..382 (rand & 0x10), snow 50..176 (rand & 0x3f), units * 10.

Calls: 0x45c584 (CRT sqrt, here _sqrt), 0x4481a0 (game rand, race._rand).
No presentation calls; fx is accepted only for the frame_tail convention.
"""
import struct

import physics as ph
import race as R

f = ph.f

G_PRECIP = 0x485724         # 0 none, 1 rain, 2 snow
G_CAM_MAT = 0x485784        # camera 3x3 f32 matrix (row-major)
G_BOX_MAT = 0x4a3a50        # 3x3 f32: frame of the particle box (written here)
G_PRECIP_COUNT = 0x499308   # 0 = particles not seeded yet; 256 once seeded
PRECIP = 0x49fc50
PRECIP_SIZE, PRECIP_N = 0x18, 256
G_CAM_CAR = 0x4af498
G_DT = R.G_DT               # 0x4d404c


def _seed(m):
    """0x412b4d..0x412c65: random start positions, falling speed by kind."""
    rain = m.u32(G_PRECIP) == 1
    for i in range(PRECIP_N):
        p = PRECIP + PRECIP_SIZE * i
        x = f(f(float(R._irem(R._rand(m), 180))) - 90.0)
        y = f(f(float(R._rand(m) & 0xff)) - 127.0)
        z = f(f(float(R._rand(m) & 0xff)) - 10.0)
        m.put_f32(p, x)
        m.put_f32(p + 4, y)
        m.put_f32(p + 8, z)
        if rain:
            v = f(f(float(R._rand(m) & 0x10)) * 0.2)
            v = f(v - -35.0)
        else:
            v = f(f(float(R._rand(m) & 0x3f)) * 0.2)
            v = f(v - -5.0)
        m.put_u32(p + 0xc, 0)
        m.put_u32(p + 0x14, 0)
        m.put_f32(p + 0x10, f(-v * 10.0))
    m.put_u32(G_PRECIP_COUNT, 0x100)


def precip_frame(m, fx=None):
    """0x412a70: rain / snow particles (see the module doc). Does nothing when
    0x485724 is 0."""
    if m.u32(G_PRECIP) == 0:
        return
    s, c = m.f32(G_CAM_MAT + 8), m.f32(G_CAM_MAT + 0x20)
    ln = f(R._sqrt(s * s + c * c))
    if ln > 0.0:
        s, c = f(s / ln), f(c / ln)
        mat = (c, 0.0, s, 0.0, 1.0, 0.0, f(-s), 0.0, c)
        m.write(G_BOX_MAT, struct.pack('<9f', *mat))
    else:
        m.write(G_BOX_MAT, bytes(m.read(G_CAM_MAT, 36)))
    if m.u32(G_PRECIP_COUNT) == 0:
        _seed(m)
    car = R._car(m.i32(G_CAM_CAR))
    X = f(-m.f32(car + 0x114) * 10.0)
    Y = f(-m.f32(car + 0x118) * 10.0)
    Z = f(-m.f32(car + 0x11c) * 10.0)
    B = [m.f32(G_BOX_MAT + 4 * k) for k in range(9)]
    w0 = f((X * B[0] + Y * B[3]) + Z * B[6])
    w1 = f((X * B[1] + Y * B[4]) + Z * B[7])
    w2 = f((X * B[2] + Y * B[5]) + Z * B[8])
    dt = m.f32(G_DT)
    for i in range(PRECIP_N):
        p = PRECIP + PRECIP_SIZE * i
        x = f(m.f32(p) + (m.f32(p + 0xc) + w0) * dt)
        y = f(m.f32(p + 4) + (w1 + m.f32(p + 0x10)) * dt)
        z = f(m.f32(p + 8) + (m.f32(p + 0x14) + w2) * dt)
        while x < -90.0:
            x = f(x - -180.0)
        while x > 90.0:
            x = f(x - 180.0)
        while z < -10.0:
            z = f(z - -245.0)
        while z > 255.0:
            z = f(z - 245.0)
        while y < -20.0:
            x = f(f(float(R._irem(R._rand(m), 180))) - 90.0)
            r = R._rand(m)
            y = f(y - -128.0)
            z = f(f(float(r & 0xff)) - 10.0)
        m.put_f32(p, x)
        m.put_f32(p + 4, y)
        m.put_f32(p + 8, z)


tail_412a70 = precip_frame
