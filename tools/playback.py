# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Replay playback: the playback frame 0x43f8f0 with its four event players (skid marks
0x4412c0, clouds 0x4413b0, TATS objects 0x441610, sounds 0x4410c0) and the two loaders
that set it up, the replay viewer's 0x43cd20 and the ghost loader 0x43c9c0.

Where playback runs
-------------------
The replay mode u32 0x4ba188 says who drives it:

    0  replay viewer. 0x43cd20(path, kind) reads a whole .rpy into one heap block, sets
       the globals below, loads the level (0x42ec60, the replay's track / level and its
       drivers) and runs the viewer's own loop 0x43d570 until Esc (kind 0: menu replay
       with the mouse bar and the cut editor; kind > 0: attract / benchmark, plays the
       STUC cuts, ends after the last; main runs 0x43cd20("Div\\bench.rpy", 1) for the
       command-line benchmark flag 0x4d4668). The viewer moves the clock (0x43e318..
       0x43e44e: + speed x dt, speeds -5, -1, -0.2, 0, 0.2, 1, 5 on keys 1..7 or the
       mouse bar, dt alone while cuts play, -(-1/192) per frame while saving a video),
       calls 0x43f8f0 (0x43e452), then places the camera itself (shot types, see below).
       All cars, the object pools, the replay's camera and all event streams.
    1  race ghost, 2 lap ghost (time trial). The race set-up (0x41e80a) builds
       "Ghosts\\<track>\\<level>#<laps>#<mode>Race.rpy" (1) or "...#<mode>Lap.rpy" (2)
       and calls 0x43c9c0 (load_ghost), which copies car 0 to car 1 and loads the
       file's cars; the race loop (0x421cf7..0x421d49) advances the clock by the frame
       time and calls 0x43f8f0 once a frame after the recorder. Only car 1 (the ghost)
       is driven, nothing else. In mode 2 the clock restarts at 0 whenever 0x4c01d0 is
       set (the ghost reached its last frame) and stands still until the player's lap
       (car 1 +0x8 copy at 0x4ac058) is under way; mode 2 also records the player's lap
       in memory (recorder.py).
    0x4c01d8 != 0 means "no ghost" (file missing, wrong mode, more than one driver):
    the race loop does not call playback and the race counts one car.

There is no buffer refill: the whole file stays in memory while it plays.

Playback state
--------------
    f64 0x4b3368   clock (seconds); f64 0x4c16e0 the clock of the last call (sounds
                   play when their time lies between the two, in either direction)
    u32 0x4bbd90 / 0x4bbd9c  first / last frame index (u32 at the first / last frame)
    u32 0x4c16e8   pointer to the current frame inside the file block
    u32 0x4bbd84   current frame index; u32 0x4c01d0 1 = end reached (held at last - 1)
    u32 0x4b2fb8 / 0x4ba18c / 0x4bbd8c / 0x4c01e0 / 0x4bbdc0 / 0x4b3380  data of the
                   chunks NIAM / RUPS / KLOW / TATS / !DNS / STUC (0 = absent)
    u32 0x4b3344 / 0x4bbd98 / 0x4b3350 / 0x4bb59c / 0x4b334c / 0x4bbd78  their counts
    u32 0x4b3348 / 0x4c15dc  last skid / cloud index (search start)
    u32 0x4bb670   the file block; 0x4bbd88 the viewer's kind
    0x4bbdc8 + 0x88 i   decoded STUC cuts (max 0x80): +0 f64 start, +8 f64 end,
                   +0x18 i32 shot type, +0x1c i32 zoom, +0x20 i32 camera car (the third
                   i16 of the record), +0x24 / +0x30 f32[3] start / end position,
                   +0x3c / +0x60 f32[9] start / end matrix (re-orthonormalised)
    0x4bb5b0 + 6 i  32 looped sound channels: i16 channel handle, i16 sound, i16 car

Frame decode: two frames, the current one (index n = clock x 15, clamped) into set A and
the next (n + 1, or n itself at the end of the block) into set B, exactly the layout the
recorder snapshots (recorder.py), but cars at 0x4b2fc0 (A) / 0x4c10e8 (B), stride 0x70;
pools and camera in the recorder's two sets (A = 0x4c01e8, 0x4bab98, 0x4b9b88, 0x4c1520,
0x4c0f28, 0x4b6788, 0x4c1470, B = the other one). Matrices come back as two columns
/ 16384 and go through 0x4145e0. Then every car (mode 0) or car 1 (modes 1, 2) gets
A x (1 - w) + B x w, w = clock x 15 - n: position, matrix (0x414900), +0x90 (a change
re-runs 0x4253c0), rpm, throttle, wheels, lap (mode 1 only), flags & 0xf; the velocity
is (B - A) x 1.5 (= 15 / 10), the road point is searched from scratch (nearest point
in x / z, then 0x4169d0), with offset +0x414 (0x4167f0) and lap distance +0x30
(0x416420). In mode 0 the pools follow: an object whose kind is the same in A and B is
interpolated, else A is copied (a spark's raw +0x28 lands in +0x30 when interpolated,
+0x28 keeps its old value: so in the original); the camera (when the frame has one)
goes to 0x46de30 (view mode, position 0x46de34, matrix 0x46de40), which the viewer's
shot type 7 uses (game_camera).

The viewer's camera block 0x43e48b..0x43f593 runs once a viewer frame right after
0x43f8f0: shot type (viewer local, key 'p' cycles, names at 0x46de68: 0 Innenansicht,
1 Vornekamera, 2 Kreiselkamera, 3 Vogelkamera, 4 HintenKamera, 5 Fernsehkamera,
6 FestKamera, 7 GameKamera), zoom a / b / c, camera car 0x4af498 (key 's'); while cuts
play, each cut sets shot type, zoom and camera car at its start time. It writes
0x485770..0x4857a7, 0x4990c0 and 0x4c01dc, using 0x43d420 (look-at matrix), 0x414900,
0x414350 / 0x414220. Only type 7 is ported (game_camera).

fx(addr, *args): CRT, file, sound library and level calls, int arguments as int,
float arguments as their float32 value. Used results are marked.

    0x452580 (sound, 0, 2)                 start a one-shot -> channel or -1  USED
    0x452540 (sound, 1, 2, 1.0)            start a loop at volume 1 -> channel  USED
    0x452b70 (ch, x, y, z, 0, 0, 0)        channel position
    0x452800 (ch, volume)                  volume (the event's second i16 / 4096)
    0x4527b0 (ch, scale)                   distance scale (the first i16; 60 for loops)
    0x452760 (ch)                          stop
    0x41e1c0 (path)                        open through the game's file system -> handle
                                           (its u32 +0xc is the size) or 0  USED
    0x41e590 (buf, size, handle)           read: puts the bytes at buf -> count  USED
    0x41e6d0 (handle)                      close
    0x44a8f0 (size)                        heap allocation -> address or 0  USED
    0x44a910 (ptr)                         free
    0x4680fc (path)                        FindFirstFileA -> (handle, nFileSizeLow) or
                                           None when not found  USED
    0x468104 (handle)                      FindClose
    0x45c250 (path, 'rb')                  fopen -> FILE * or 0  USED
    0x45c0e0 (buf, 1, size, fp)            fread: puts the bytes at buf -> count  USED
    0x45c060 (fp)                          fclose
    0x424c50 (1)                           car record for driver 1 (cars.add_car)

Arithmetic like the original: x87 doubles, f() where it stores a float, physics._ftol
for 0x45c030; log (0x45ca04) and fmod (0x45c3c0) give the x87's negative NaN where
the CRT would (the cloud ages are never negative).
"""
import math
import struct

import physics as ph
import race as R
import recorder as RC

f = ph.f
_ftol = ph._ftol
_W = 0xffffffff

# playback globals
REPLAY_MODE, NO_GHOST, AT_END = 0x4ba188, 0x4c01d8, 0x4c01d0
CLOCK, CLOCK_LAST = 0x4b3368, 0x4c16e0
FIRST, LAST, FRAME_PTR, FRAME_NOW = 0x4bbd90, 0x4bbd9c, 0x4c16e8, 0x4bbd84
FILE_BLOCK, VIEW_KIND, PATH = 0x4bb670, 0x4bbd88, 0x4c15e0
N_FRAMES, N_SKID, N_CLOUD, N_STAT, N_SND, N_CUT = 0x4b3344, 0x4bbd98, 0x4b3350, 0x4bb59c, 0x4b334c, 0x4bbd78
P_MAIN, P_SKID, P_CLOUD, P_STAT, P_SND, P_CUT = 0x4b2fb8, 0x4ba18c, 0x4bbd8c, 0x4c01e0, 0x4bbdc0, 0x4b3380
SKID_AT, CLOUD_AT = 0x4b3348, 0x4c15dc
CUTS, CUT_SIZE, CUT_MAX = 0x4bbdc8, 0x88, 0x80
CHANNELS = 0x4bb5b0                       # 32 x (i16 handle, i16 sound, i16 car)
PI2 = 0x4c5afc                            # f32 2 pi (set at start-up)

# destinations of the event players
SKID_DRAW, SKID_DRAW_N = 0x4a1450, 0x4a3a74     # up to 128 quads, 0x4c bytes
DUST, DUST_N = 0x49cc50, 0x4a3a7c                # up to 256 particles, 0x30 bytes
STAT_A, STAT_A_N = 0x4c3998, 0x4c47f4            # 0x48 bytes (TATS types 1, 2)
STAT_B, STAT_B_N = 0x4c3198, 0x4c3194            # 0x40 bytes (TATS type 3)

CAR_A, CAR_B = 0x4b2fc0, 0x4c10e8
# (A, B, live, count, size) and the live count
SHELLS = (0x4c01e8, 0x4c0728, 0x4c42b0, 16, 0x54)
POOL8 = (0x4bab98, 0x4ba198, 0x4c50f8, 32, 0x50)
BOOMS = (0x4b9b88, 0x4b9e88, 0x49c788, 32, 0x18)
MARKS = (0x4c1520, 0x4c14a8, 0x49c710, 6, 0x14)
SPINS = (0x4c0f28, 0x4c0d68, 0x49ca90, 8, 0x38)
SPARKS = (0x4b6788, 0x4b3388, ph.SPARKS, 256, 0x34)
CAM_A, CAM_B = 0x4c1470, 0x4c1598
REPLAY_CAM = 0x46de30                     # i32 view mode, f32[3] position, f32[9] matrix
LIVE_COUNTS = (0x4c42a4, 0x4c42a8, 0x49930c, 0x49ca8c, 0x4a3a80, 0x4a3a78)

TAG_MAIN, TAG_CUTS, TAG_SKID, TAG_SND, TAG_STAT, TAG_CLOUD = (
    0x4d41494e, 0x43555453, 0x53505552, 0x534e4421, 0x53544154, 0x574f4c4b)

SND_START_VOL, SND_START, SND_STOP = 0x452540, 0x452580, 0x452760
SND_RANGE, SND_VOL, SND_POS = 0x4527b0, 0x452800, 0x452b70
VFS_OPEN, VFS_READ, VFS_CLOSE, MALLOC, FREE = 0x41e1c0, 0x41e590, 0x41e6d0, 0x44a8f0, 0x44a910
FIND_FIRST, FIND_CLOSE, FOPEN, FREAD, FCLOSE = 0x4680fc, 0x468104, 0x45c250, 0x45c0e0, 0x45c060
ADD_CAR = 0x424c50

_NAN = struct.unpack('<d', b'\0\0\0\0\0\0\xf8\xff')[0]   # x87 indefinite (negative)


def _no_fx(addr, *args):
    return -1 if addr in (SND_START, SND_START_VOL) else None


def _s32(v):
    v &= _W
    return v - 0x100000000 if v & 0x80000000 else v


def _w16(m, a, v):
    m.write(a & _W, struct.pack('<H', v & 0xffff))


def _u16(m, a):
    return m.u16(a & _W)


def _i16(m, a):
    return m.i16(a & _W)


def _copy(m, dst, src, n):
    m.write(dst & _W, bytes(m.read(src & _W, n)))


def _le(a, b):
    """x87 compare, C0 or C3: a <= b or unordered."""
    return not (a > b)


def _lt(a, b):
    """x87 compare, C0: a < b or unordered."""
    return not (a >= b)


def _log(x):
    """0x45ca04 (log) as the x87 computes it for the values it gets here."""
    if x != x or x < 0.0:
        return _NAN
    if x == 0.0:
        return -math.inf
    return math.log(x)


def _fmod(x, y):
    """0x45c3c0 (fmod, fprem): invalid operands give the x87's NaN."""
    if x != x or y != y or math.isinf(x) or y == 0.0:
        return _NAN
    if math.isinf(y):
        return x
    return math.fmod(x, y)


def _orth(m, a):
    """0x4145e0 on the 3x3 matrix at a."""
    M = RC._orthonormalize([m.f32(a + 4 * k) for k in range(9)])
    m.write(a, struct.pack('<9f', *M))


def _blend(m, a, b, dst, t):
    """0x414900(a, b, dst, t): dst = a x (1 - t) + b x t, re-orthonormalised."""
    m.write(dst, struct.pack('<9f', *RC._blend_rot(m, a, b, t)))


def _rot(m, q, dst, cols):
    """Six i16 / 16384 from q into the matrix at dst (offsets: column 0 then column 1)."""
    for k, o in enumerate(cols):
        m.put_f32(dst + o, f(_i16(m, q + 2 * k) / 16384.0))


_COLS = (0, 0xc, 0x18, 4, 0x10, 0x1c)     # row-major: column 0 = 0, 3, 6, column 1 = 1, 4, 7


# ---------------------------------------------------------------------------------------
# frame decode

def _decode_cars(m, q, s):
    """One frame's car states at q into the set s (0x70 per car). Returns the end."""
    for _ in range(m.i32(ph.CAR_COUNT)):
        _rot(m, q, s + 0x4c, _COLS)
        _orth(m, s + 0x4c)
        m.put_f32(s + 0x18, f(_i16(m, q + 12) / 1024.0))
        m.put_f32(s + 0x14, float(_i16(m, q + 14)))
        m.put_f32(s + 0x10, f(_i16(m, q + 16) / 1024.0))
        m.put_f32(s + 0x1c, f(_i16(m, q + 18) / 32.0))
        m.put_f32(s + 0x20, f(_i16(m, q + 20) / 16384.0))
        m.put_f32(s + 0xc, f(_i16(m, q + 22) / 16384.0))
        m.put_u32(s + 0x48, _i16(m, q + 24) & _W)
        _copy(m, s + 0x44, q + 26, 2)
        for k in range(4):
            m.put_f32(s + 0x34 + 4 * k, f(_i16(m, q + 28 + 4 * k) / 1024.0))
            m.put_f32(s + 0x24 + 4 * k, f(_i16(m, q + 30 + 4 * k) / 1024.0))
        _copy(m, s, q + 44, 12)
        q = (q + 56) & _W
        s += 0x70
    return q


def _decode_objects(m, q, counts, sets):
    """The object records of one frame (counts = bytes 0..6 of the frame's count block)
    into the pool set sets = (shells, pool 8, explosions, markers, spins, sparks, camera)."""
    shells, pool8, booms, marks, spins, sparks, cam = sets
    for base, size, mo in ((shells, 0x54, 0x30), (pool8, 0x50, 0x2c)):
        for _ in range(counts[0] if base == shells else counts[1]):
            e = base + size * _i16(m, q)
            _copy(m, e, q + 2, 2)
            _rot(m, q + 4, e + mo, _COLS)
            _orth(m, e + mo)
            _copy(m, e + 0x10, q + 16, 12)
            q = (q + 28) & _W
    for _ in range(counts[2]):
        e = booms + 0x18 * _i16(m, q)
        _copy(m, e, q + 2, 2)
        m.put_f32(e + 4, f(_i16(m, q + 4) / 1024.0))
        m.put_f32(e + 8, float(_i16(m, q + 6)))
        _copy(m, e + 0xc, q + 8, 12)
        q = (q + 20) & _W
    for _ in range(counts[3]):
        e = marks + 0x14 * _i16(m, q)
        _w16(m, e, 0)
        _copy(m, e + 2, q + 2, 2)
        _copy(m, e + 4, q + 4, 16)
        q = (q + 20) & _W
    for _ in range(counts[4]):
        e = spins + 0x38 * _i16(m, q)
        _w16(m, e, 1)
        _copy(m, e + 2, q + 2, 2)
        _rot(m, q + 4, e + 8, _COLS)
        _orth(m, e + 8)
        _copy(m, e + 4, q + 16, 4)
        q = (q + 20) & _W
    for _ in range(counts[5]):
        e = sparks + 0x34 * _i16(m, q)
        _copy(m, e, q + 2, 2)
        _copy(m, e + 0x30, q + 4, 4)
        _copy(m, e + 0x2c, q + 8, 4)
        _copy(m, e + 0x28, q + 12, 4)
        _copy(m, e + 4, q + 16, 24)
        q = (q + 40) & _W
    if counts[6]:
        m.put_u32(cam, _i16(m, q) & _W)
        _rot(m, q + 4, cam + 0x10, _COLS)
        _orth(m, cam + 0x10)
        _copy(m, cam + 4, q + 16, 12)
        q = (q + 28) & _W
    return q


def _clear_pools(m):
    """Mode 0: every object in both decode sets and in the live pools freed (kind -1,
    sparks 0), the live counts 0."""
    for (a, b, live, count, size), cnt in zip((SHELLS, POOL8, BOOMS, MARKS, SPINS, SPARKS), LIVE_COUNTS):
        free = 0 if live == ph.SPARKS else -1
        for i in range(count):
            for base in (a, b, live):
                _w16(m, base + size * i, free)
        m.put_u32(cnt, 0)


# ---------------------------------------------------------------------------------------
# interpolation

def _cars(m, w, v):
    mode = m.u32(REPLAY_MODE)
    env = ph.Env(mem=m)
    for i in range(m.i32(ph.CAR_COUNT)):
        A, B = CAR_A + 0x70 * i, CAR_B + 0x70 * i
        c = ph.CARS + ph.CAR_SIZE * (i + 1 if mode else i)
        F = m.f32
        _blend(m, A + 0x4c, B + 0x4c, c + 0xf0, w)
        m.put_f32(c + 0xac, f(w * F(B) + F(A) * v))
        _copy(m, c + 0x22c, A + 0x20, 4)
        m.put_f32(c + 0xb0, f(v * F(A + 4) + w * F(B + 4)))
        m.put_f32(c + 0xb4, f(v * F(A + 8) + w * F(B + 8)))
        m.put_f32(c + 0x17c, f(F(A + 0x18) * v + w * F(B + 0x18)))
        m.put_f32(c + 0x224, f(v * F(A + 0x14) + F(B + 0x14) * w))
        m.put_f32(c + 0x278, f(F(A + 0x10) * v + F(B + 0x10) * w))
        m.put_f32(c + 0x1a8, f(F(A + 0x1c) * v + F(B + 0x1c) * w))
        if mode == 1:
            lap = _i16(m, A + 0x44) & _W
            m.put_u32(c + 8, lap)
            m.put_u32(c + 0xc, lap)
        m.put_f32(c + 0x90, f(F(A + 0xc) * v + F(B + 0xc) * w))
        m.put_u32(c + 0xa8, (m.u32(c + 0xa8) & 0xfffffff0) | m.u32(A + 0x48))
        x, y = F(c + 0x90), F(c + 0x94)
        if x == x and y == y and x != y:
            m.put_u32(c + 0x94, m.u32(c + 0x90))
            import cars
            cars._car_constants(R._World(m), m.i32(c))                    # 0x4253c0
        for k in range(4):
            m.put_f32(c + 0x190 + 4 * k, f(F(A + 0x34 + 4 * k) * v + w * F(B + 0x34 + 4 * k)))
            m.put_f32(c + 0x154 + 4 * k, f(F(B + 0x24 + 4 * k) * w + v * F(A + 0x24 + 4 * k)))
        vx = f((F(B) - F(A)) * 1.5)
        vy = f((F(B + 4) - F(A + 4)) * 1.5)
        vz = f((F(B + 8) - F(A + 8)) * 1.5)
        m.put_f32(c + 0x114, vx)
        m.put_f32(c + 0x118, vy)
        m.put_f32(c + 0x11c, vz)
        m.put_f32(c + 0x238, f(math.sqrt((vx * vx + vy * vy) + vz * vz)))
        x, y, z = F(c + 0xac), F(c + 0xb0), F(c + 0xb4)
        n, base = m.i32(ph.ROAD_COUNT), m.u32(ph.ROAD_BASE)
        best, near = None, 0
        for k in range(n):
            p = base + ph.ROAD_SIZE * k
            dx, dz = f(F(p) - x), f(F(p + 8) - z)
            d = f(dx * dx + dz * dz)
            if k == 0 or _lt(d, best):
                best, near = d, k
        r = ph.road_segment(env, x, y, z, near)                               # 0x4169d0
        m.put_u32(c + 0xec, r & _W)
        m.put_f32(c + 0x414, f(R.road_offset(m, x, y, z, r)))                 # 0x4167f0
        m.put_f32(c + 0x30, f(R.road_distance(m, x, y, z, r)))                # 0x416420


def _objects(m, w, v, cam_on):
    F = m.f32
    for A, B, live, count, size in (SHELLS, POOL8):
        mo = 0x30 if live == SHELLS[2] else 0x2c
        for i in range(count):
            a, b, e = A + size * i, B + size * i, live + size * i
            k = _i16(m, a)
            if k < 0:
                continue
            if k == _i16(m, b):
                _w16(m, e, k)
                for o in (0x10, 0x14, 0x18):
                    m.put_f32(e + o, f(w * F(b + o) + F(a + o) * v))
                _blend(m, a + mo, b + mo, e + mo, w)
            else:
                _copy(m, e, a, size)
    A, B, live, count, size = BOOMS
    for i in range(count):
        a, b, e = A + size * i, B + size * i, live + size * i
        k = _i16(m, a)
        if k < 0:
            continue
        if k == _i16(m, b):
            _w16(m, e, k)
            _copy(m, e + 0xc, a + 0xc, 12)
            m.put_f32(e + 4, f(F(a + 4) * v + w * F(b + 4)))
            _copy(m, e + 8, a + 8, 4)
        else:
            _copy(m, e, a, size)
    A, B, live, count, size = MARKS
    for i in range(count):
        a, b, e = A + size * i, B + size * i, live + size * i
        k = _i16(m, a)
        if k < 0:
            continue
        if k == _i16(m, b):
            _w16(m, e, k)
            _copy(m, e + 2, a + 2, 2)
            for o in (4, 8, 0xc, 0x10):
                m.put_f32(e + o, f(w * F(b + o) + F(a + o) * v))
        else:
            _copy(m, e, a, size)
    A, B, live, count, size = SPINS
    for i in range(count):
        a, b, e = A + size * i, B + size * i, live + size * i
        k = _i16(m, a)
        if k < 0:
            continue
        if k == _i16(m, b):
            _w16(m, e, k)
            _copy(m, e + 2, a + 2, 2)
            m.put_f32(e + 4, f(w * F(b + 4) + F(a + 4) * v))
            _blend(m, a + 8, b + 8, e + 8, w)
        else:
            _copy(m, e, a, size)
    A, B, live, count, size = SPARKS
    for i in range(count):
        a, b, e = A + size * i, B + size * i, live + size * i
        k = _i16(m, a)
        if k == 0:
            continue
        if k == _i16(m, b):
            _w16(m, e, k)
            _copy(m, e + 0x30, a + 0x28, 4)           # (sic: +0x28 goes to +0x30)
            for o in (0x2c, 4, 8, 0xc, 0x10, 0x14, 0x18):
                m.put_f32(e + o, f(w * F(b + o) + F(a + o) * v))
        else:
            _copy(m, e, a, size)
    if cam_on:
        _copy(m, REPLAY_CAM, CAM_A, 4)
        for o in (4, 8, 0xc):
            m.put_f32(REPLAY_CAM + o, f(v * F(CAM_A + o) + w * F(CAM_B + o)))
        _blend(m, CAM_A + 0x10, CAM_B + 0x10, REPLAY_CAM + 0x10, w)


# ---------------------------------------------------------------------------------------
# event players

def _seek(m, n, at, base, size, clamp_first):
    """Shared search of 0x4412c0 / 0x4413b0: from the last index back while the entry's
    time is after the clock, then forward to the first entry not before the clock.
    Returns (index, entry address)."""
    clock = m.f64(CLOCK)
    i = m.u32(at)
    if clamp_first and i >= n:
        i = n - 1
    p = (base + size * i) & _W
    if not _le(m.f32(p), clock):
        while i:
            p = (p - size) & _W
            i = (i - 1) & _W
            if _le(m.f32(p), clock):
                break
    while True:
        p = (p + size) & _W
        i = (i + 1) & _W
        if not _lt(m.f32(p), clock) or i >= n:
            break
    if i >= n:
        i = n - 1
    m.put_u32(at, i)
    return i, p


def skid_frame(m):
    """0x4412c0: the skid quads (RUPS) up to the clock, newest first, at most 128, into
    the draw list 0x4a1450 (record bytes 4..0x50) and its count 0x4a3a74."""
    n = m.u32(N_SKID)
    if not n:
        return
    i, p = _seek(m, n, SKID_AT, m.u32(P_SKID), 0x50, True)
    k = _s32(i)
    if k > 0x80:
        k = 0x80
    m.put_u32(SKID_DRAW_N, k & _W)
    if not k:
        return
    d = SKID_DRAW
    while True:
        p = (p - 0x50) & _W
        _copy(m, d, p + 4, 0x4c)
        d += 0x4c
        k -= 1
        if k <= 0:
            break


def cloud_frame(m):
    """0x4413b0: the clouds (KLOW) started before the clock, newest first, as dust
    particles 0x49cc50 (count 0x4a3a7c, at most 256) aged by the clock; stops at the
    first cloud more than 5 s past its life."""
    n = m.u32(N_CLOUD)
    if not n:
        return
    i, p = _seek(m, n, CLOUD_AT, m.u32(P_CLOUD), 0x28, False)
    m.put_u32(DUST_N, 0)
    k = _s32(i)
    P = DUST
    F = m.f32
    while True:
        p = (p - 0x28) & _W
        age = f(m.f64(CLOCK) - F(p))
        if not _lt(age, 0.0):
            _copy(m, P + 0x24, p + 4, 4)
            rem = f(F(p + 4) - age)
            if _le(rem, 0.0):
                if _lt(rem, -5.0):
                    return
            else:
                m.put_f32(P + 0x20, rem)
                s = f(_log(age - -1.0) * 0.5)
                m.put_f32(P + 4, f(s * F(p + 0x14) + F(p + 8)))
                m.put_f32(P + 0xc, f(s * F(p + 0x1c) + F(p + 0x10)))
                m.put_f32(P + 8, f((F(p + 0x18) - age * -3.0) * s + F(p + 0xc)))
                m.put_f32(P + 0x28, f(_i16(m, p + 0x20) / 4096.0))
                spin = f(_i16(m, p + 0x22) / 4096.0)
                m.put_f32(P + 0x2c, spin)
                m.put_f32(P + 0x28, f(_fmod(age * spin + F(P + 0x28), F(PI2))))
                m.put_f32(P + 0x1c, f(_i16(m, p + 0x24) / 256.0))
                _w16(m, P, 1)
                _copy(m, P + 2, p + 0x26, 2)
                cnt = (m.u32(DUST_N) + 1) & _W
                m.put_u32(DUST_N, cnt)
                if cnt == 0x100:
                    return
                P += 0x30
        k -= 1
        if k <= 0:
            return


def stat_frame(m):
    """0x441610: the TATS events (32 bytes: f32 time, i16 type, i16 index, payload)
    up to the clock, replayed from the start every frame: types 1 / 2 put object
    (type - 1) into 0x4c3998 + 0x48 x index, type 3 into 0x4c3198 + 0x40 x index
    (position, matrix, age); -1 / -2 and -3 free them; the two counts follow."""
    n = m.u32(N_STAT)
    if not n:
        return
    p = m.u32(P_STAT)
    m.put_u32(STAT_A_N, 0)
    m.put_u32(STAT_B_N, 0)
    clock = m.f64(CLOCK)
    if not _le(m.f32(p), clock):
        return
    n = _s32(n)
    while True:
        t = m.f32(p)
        kind, idx = _i16(m, p + 4), _i16(m, p + 6)
        age = f(clock - t)
        if kind in (1, 2):
            m.put_u32(STAT_A_N, (m.u32(STAT_A_N) + 1) & _W)
            e = (STAT_A + 0x48 * idx) & _W
            _w16(m, e, kind - 1)
            m.put_f32(e + 0x20, age)
            _copy(m, e + 0x14, p + 8, 12)
            _rot(m, p + 0x14, e + 0x24, _COLS)
            _orth(m, e + 0x24)
        elif kind == 3:
            m.put_u32(STAT_B_N, (m.u32(STAT_B_N) + 1) & _W)
            e = (STAT_B + 0x40 * idx) & _W
            _w16(m, e, 0)
            m.put_f32(e + 0x18, age)
            _copy(m, e + 0xc, p + 8, 12)
            _rot(m, p + 0x14, e + 0x1c, _COLS)
            _orth(m, e + 0x1c)
        elif kind in (-1, -2):
            _w16(m, (STAT_A + 0x48 * idx) & _W, -1)
            m.put_u32(STAT_A_N, (m.u32(STAT_A_N) - 1) & _W)
        elif kind == -3:
            _w16(m, (STAT_B + 0x40 * idx) & _W, -1)
            m.put_u32(STAT_B_N, (m.u32(STAT_B_N) - 1) & _W)
        p = (p + 0x20) & _W
        n -= 1
        if n <= 0 or not _le(m.f32(p), m.f64(CLOCK)):
            return


def sound_frame(m, fx=None):
    """0x4410c0: the sound events (!DNS). A one-shot (type 0) plays when its time lies
    in (last clock, clock] or [clock, last clock) (rewinding); a channel event (any
    other type) up to the clock sets the channel's sound and car. Then the 32 looped
    channels start, follow their car or stop."""
    fx = fx or _no_fx
    n = m.u32(N_SND)
    if not n:
        return
    for k in range(32):
        _w16(m, CHANNELS + 6 * k + 2, -1)
    p = m.u32(P_SND)
    while True:
        t = m.f32(p)
        clock, last = m.f64(CLOCK), m.f64(CLOCK_LAST)
        if _i16(m, p + 4) == 0:
            play = (_le(t, clock) and not _le(t, last)) or (not _lt(t, clock) and _lt(t, last))
            if play:
                scale = f(float(_i16(m, p + 8)))
                vol = f(f(float(_i16(m, p + 0xa))) / 4096.0)
                ch = _s32(_start(fx, SND_START, _i16(m, p + 6), 0, 2))
                if ch >= 0:
                    fx(SND_POS, ch, m.f32(p + 0xc), m.f32(p + 0x10), m.f32(p + 0x14), 0, 0, 0)
                    fx(SND_VOL, ch, vol)
                    fx(SND_RANGE, ch, scale)
            p = (p + 0x18) & _W
        else:
            if _le(t, clock):
                e = CHANNELS + 6 * _i16(m, p + 8)
                _copy(m, e + 2, p + 6, 2)
                _copy(m, e + 4, p + 0xa, 2)
            p = (p + 0xc) & _W
        n = (n - 1) & _W
        if not n:
            break
    for k in range(32):
        e = CHANNELS + 6 * k
        if _i16(m, e) < 0 and _i16(m, e + 2) >= 0:
            r = _start(fx, SND_START_VOL, _i16(m, e + 2), 1, 2, 1.0)
            _w16(m, e, r)
            if _i16(m, e) >= 0:
                fx(SND_RANGE, _i16(m, e), 60.0)
        h = _i16(m, e)
        if h >= 0:
            if _i16(m, e + 2) >= 0:
                c = ph.CARS + ph.CAR_SIZE * _i16(m, e + 4)
                fx(SND_POS, h, m.f32(c + 0xac), m.f32(c + 0xb0), m.f32(c + 0xb4), 0, 0, 0)
            else:
                fx(SND_STOP, h)
                _w16(m, e, -1)


def _start(fx, addr, *args):
    r = fx(addr, *args)
    return -1 if r is None else r


# ---------------------------------------------------------------------------------------
# the frame

def playback_frame(m, fx=None):
    """0x43f8f0 (no arguments): the clock's frame n = clock x 15 (held inside
    [first, last - 1], at last - 1 0x4c01d0 = 1 and the clock moves there; mode 0 clears
    it otherwise), the frame pointer walked to n, frames n and n + 1 decoded and blended
    into the cars (mode 0: all, else car 1) and, in mode 0, the object pools, the replay
    camera and the four event streams; then the clock is kept as the last clock."""
    fx = fx or _no_fx
    if m.u32(NO_GHOST):
        return
    n = _ftol(m.f64(CLOCK) * 15.0) & _W
    if n < m.u32(FIRST):
        n = m.u32(FIRST)
        m.put_f64(CLOCK, float(n) / 15.0)
    last = m.u32(LAST)
    if n >= last:
        n = (last - 1) & _W
        m.put_u32(AT_END, 1)
        m.put_f64(CLOCK, float(n) / 15.0)
    elif m.u32(REPLAY_MODE) == 0:
        m.put_u32(AT_END, 0)
    p = m.u32(FRAME_PTR)
    if m.u32(p) < n:
        while True:
            s = _u16(m, p + 6)
            p = (p + s) & _W
            if not s or m.u32(p) >= n:
                break
    if m.u32(p) > n:
        while True:
            s = _u16(m, p + 4)
            p = (p - s) & _W
            if not s or m.u32(p) <= n:
                break
    m.put_u32(FRAME_NOW, n)
    m.put_u32(FRAME_PTR, p)
    mode = m.u32(REPLAY_MODE)
    if mode == 0:
        _clear_pools(m)
    q = p + 8
    counts_a = None
    for cars, sets in ((CAR_A, tuple(P[0] for P in (SHELLS, POOL8, BOOMS, MARKS, SPINS, SPARKS)) + (CAM_A,)),
                       (CAR_B, tuple(P[1] for P in (SHELLS, POOL8, BOOMS, MARKS, SPINS, SPARKS)) + (CAM_B,))):
        q = _decode_cars(m, q, cars)
        counts = bytes(m.read(q, 7))
        q = (q + 8) & _W
        if counts_a is None:
            counts_a = counts
        if mode == 0:
            _decode_objects(m, q, counts, sets)
        q = (m.u32(FRAME_PTR) + _u16(m, m.u32(FRAME_PTR) + 6) + 8) & _W
    if mode == 0:
        for a, c in zip(LIVE_COUNTS, counts_a):
            m.put_u32(a, c)
    w = f(m.f64(CLOCK) * 15.0 - float(n))
    v = f(1.0 - w)
    _cars(m, w, v)
    if m.u32(REPLAY_MODE) == 0:
        _objects(m, w, v, counts_a[6])
        skid_frame(m)
        cloud_frame(m)
        stat_frame(m)
        sound_frame(m, fx)
    _copy(m, CLOCK_LAST, CLOCK, 8)


def game_camera(m):
    """Shot type 7 ("GameKamera") of the viewer's camera block, 0x43f526..0x43f58d: the
    replay's own camera (0x46de30, put there by playback_frame) when its view mode is
    not negative: position 0x485778, matrix 0x485784, view mode 0x4990c0, field of view
    0x485770 = screen width 0x4e1a94 / 10, 0x485774 = 5.0, 0x4c01dc = 1. The other seven
    shot types (0 interior, 1 front, 2 orbit, 3 bird, 4 rear, 5 TV / cut, 6 fixed) are
    not ported."""
    mode = m.i32(REPLAY_CAM)
    if mode < 0:
        return
    _copy(m, 0x485778, REPLAY_CAM + 4, 12)
    m.put_u32(0x4990c0, mode & _W)
    _copy(m, 0x485784, REPLAY_CAM + 0x10, 36)
    m.put_u32(0x485774, 0x40a00000)
    m.put_f32(0x485770, f(f(float(m.i32(0x4e1a94))) / 10.0))
    m.put_u32(0x4c01dc, 1)


# ---------------------------------------------------------------------------------------
# loaders

def _strcpy(m, dst, src):
    """Copies the C string at src (with its NUL) to dst; returns the source's length."""
    k = 0
    while True:
        b = m.read((src + k) & _W, 1)[0]
        m.write((dst + k) & _W, bytes([b]))
        if not b:
            return k
        k += 1


def _put_cstr(m, dst, s):
    m.write(dst, s.encode('latin-1') + b'\0')


def _chunks(m, q, end):
    """Chunk walk of 0x43cd20: data pointers of the six tags (0 = absent)."""
    found = {}
    while q < end:
        tag = m.u32(q)
        q = (q + 4) & _W
        found[tag] = (q + 4) & _W
        q = (q + m.u32(q)) & _W
    return found


def _decode_cuts(m, src):
    """The STUC records (64 bytes) at src into the cut table 0x4bbdc8 (0x88 each)."""
    for k in range(_s32(m.u32(N_CUT))):
        s, d = (src + 64 * k) & _W, CUTS + CUT_SIZE * k
        for o, so in ((0x18, 0), (0x1c, 2), (0x20, 4)):
            m.put_u32(d + o, _i16(m, s + so) & _W)
        _rot(m, s + 8, d + 0x3c, _COLS)
        _rot(m, s + 0x14, d + 0x60, _COLS)
        _orth(m, d + 0x3c)
        _orth(m, d + 0x60)
        m.put_f64(d, float(m.f32(s + 0x20)))
        m.put_f64(d + 8, float(m.f32(s + 0x24)))
        _copy(m, d + 0x24, s + 0x28, 24)


def open_replay(m, path, kind, fx=None):
    """0x43cd20 up to the level load: reads the replay through the game's file system
    into one heap block (0x4bb670), sets the replay mode 0, the counts, the drivers
    (0x4c5b2c + 0x174 j: car code, name +0x38, +0xc paint, +0x92, +0x158, +0x15c; kind 2
    keeps driver 0's paint), the chunk pointers, the first / last frame index and the
    cut table. Returns (track, level) for the level load 0x42ec60, or None where the
    original returns 0 (no file, empty, short read). The caller loads the level and
    then calls start_viewer (the rest of 0x43cd20 before the viewer)."""
    fx = fx or _no_fx
    m.put_u32(VIEW_KIND, kind & _W)
    m.put_u32(0x4ab848, 0x3f800000)
    m.put_u32(REPLAY_MODE, 0)
    m.put_u32(NO_GHOST, 0)
    _put_cstr(m, PATH, path)
    h = fx(VFS_OPEN, path) or 0
    if not h:
        return None
    size = m.u32(h + 0xc)
    if not size:
        return None
    buf = fx(MALLOC, size) or 0
    m.put_u32(FILE_BLOCK, buf)
    if not buf:
        fx(VFS_CLOSE, h)
        return None
    got = fx(VFS_READ, buf, size, h)
    fx(VFS_CLOSE, h)
    if got != size:
        fx(FREE, m.u32(FILE_BLOCK))
        return None
    for k, a in enumerate((N_FRAMES, N_SKID, N_CLOUD, N_STAT, N_SND, N_CUT)):
        m.put_u32(a, m.u32(buf + 4 * k))
    for a, o in ((0x4b2d98, 0x38), (0x4b2dcc, 0x3a), (0x4b2fb4, 0x3c), (0x4c66cc, 0x3e)):
        m.put_u32(a, _u16(m, buf + o))
    q = buf + 0x58
    nd = m.u32(0x4c66cc)
    for j in range(nd):
        D = R.DRIVERS + R.DRIVER_SIZE * j
        _strcpy(m, D + 0x38, q)
        _strcpy(m, D, q + 0x12)
        q += 0x20
        if kind != 2 or j:
            m.put_u32(D + 0xc, _u16(m, q))
        _copy(m, D + 0x92, q + 2, 2)
        _copy(m, D + 0x158, q + 4, 8)
        q += 0x10
    ch = _chunks(m, q & _W, (buf + size) & _W)
    for a, tag in ((P_MAIN, TAG_MAIN), (P_SKID, TAG_SKID), (P_CLOUD, TAG_CLOUD),
                   (P_STAT, TAG_STAT), (P_SND, TAG_SND), (P_CUT, TAG_CUTS)):
        m.put_u32(a, ch.get(tag, 0))
    for a, cnt in ((P_SKID, N_SKID), (P_CLOUD, N_CLOUD), (P_STAT, N_STAT), (P_SND, N_SND), (P_CUT, N_CUT)):
        if not m.u32(a):
            m.put_u32(cnt, 0)
    p = m.u32(P_MAIN)
    m.put_u32(FIRST, m.u32(p))
    for _ in range(_s32(m.u32(N_FRAMES) - 1)):
        p = (p + _u16(m, p + 6)) & _W
    m.put_u32(LAST, m.u32(p))
    _decode_cuts(m, m.u32(P_CUT))
    track = bytes(m.read(buf + 0x18, 16)).split(b'\0', 1)[0].decode('latin-1')
    level = bytes(m.read(buf + 0x28, 16)).split(b'\0', 1)[0].decode('latin-1')
    _strcpy(m, 0x4bbda0, buf + 0x28)
    return track, level


def start_viewer(m):
    """0x43d32d..0x43d360, after a successful level load: playback from the first frame
    (frame pointer at the block's first frame, indices and both clocks 0)."""
    m.put_u32(FRAME_PTR, m.u32(P_MAIN))
    for a in (FRAME_NOW, SKID_AT, CLOUD_AT):
        m.put_u32(a, 0)
    m.put_f64(CLOCK, 0.0)
    m.put_f64(CLOCK_LAST, 0.0)


def load_ghost(m, path, fx=None):
    """0x43c9c0(path), called by the race set-up in modes 1 / 2: car 1 and driver 1 become
    copies of car 0 / driver 0 (car index 1, driver +0x92 = 2), the clocks restart, then
    the ghost file is read with fopen / fread into a heap block of max(size, 0x80000)
    bytes. A missing or short file, more than one driver or another game mode (header
    u16 0x42 against 0x4ab894) sets 0x4c01d8 ("no ghost"). Otherwise driver 1 takes the
    file's driver (car code 0x4c5ca0, name 0x4c5cd8, paint +0xc, +0x92, +0x15c; the
    record's first u32 goes to driver 0's +0x158), car record 1 is built (0x424c50(1)),
    driver 0's +0x92 becomes (driver 1's +0x92 & 1) + 1, the car count 1 and playback
    starts at the file's frame 0 (first 0, last = frame count - 1). Returns 1 on
    success, else 0."""
    fx = fx or _no_fx
    for a in (N_FRAMES, N_SKID, N_CLOUD, N_STAT, N_SND, N_CUT, FRAME_NOW, SKID_AT, CLOUD_AT, LAST, FIRST):
        m.put_u32(a, 0)
    _put_cstr(m, 0x4c0c68, path)
    m.put_u32(AT_END, 0)
    _copy(m, ph.CARS + ph.CAR_SIZE, ph.CARS, ph.CAR_SIZE)
    _copy(m, R.DRIVERS + R.DRIVER_SIZE, R.DRIVERS, R.DRIVER_SIZE)
    m.put_u32(ph.CARS + ph.CAR_SIZE, 1)
    _w16(m, 0x4c5d32, 2)
    m.put_u32(0x4ac058, 0)
    m.put_f64(CLOCK, 0.0)
    m.put_f64(CLOCK_LAST, 0.0)
    m.put_u32(NO_GHOST, 0)
    m.put_u32(0x4ba190, 0)
    r = fx(FIND_FIRST, path)
    if r is None:
        size = 0
    else:
        fx(FIND_CLOSE, r[0])
        size = r[1] & _W
    m.put_u32(0x4b3374, size)
    buf = fx(MALLOC, max(size, 0x80000)) or 0
    m.put_u32(FILE_BLOCK, buf)
    if not buf:
        return 0
    if not size:
        m.put_u32(NO_GHOST, 1)
        return 0
    fp = fx(FOPEN, path, 'rb')
    got = fx(FREAD, m.u32(FILE_BLOCK), 1, size, fp)
    fx(FCLOSE, fp)
    if got != size:
        m.put_u32(NO_GHOST, 1)
        return 0
    buf = m.u32(FILE_BLOCK)
    for k, a in enumerate((N_FRAMES, N_SKID, N_CLOUD, N_STAT, N_SND, N_CUT)):
        m.put_u32(a, m.u32(buf + 4 * k))
    nd = _u16(m, buf + 0x3e)
    m.put_u32(0x4c66cc, nd)
    if nd != 1 or _u16(m, buf + 0x42) != m.u32(0x4ab894):
        m.put_u32(NO_GHOST, 1)
        return 0
    q = buf + 0x58
    _strcpy(m, 0x4c5cd8, q)
    _strcpy(m, 0x4c5ca0, q + 0x12)
    m.put_u32(0x4c5cac, _u16(m, q + 0x20))
    _copy(m, 0x4c5d32, q + 0x22, 2)
    _copy(m, 0x4c5c84, q + 0x24, 4)
    _copy(m, 0x4c5dfc, q + 0x28, 4)
    fx(ADD_CAR, 1)                                                             # 0x424c50
    _w16(m, 0x4c5bbe, (m.read(0x4c5d32, 1)[0] & 1) + 1)
    m.put_u32(ph.CAR_COUNT, 1)
    ch = _chunks(m, (q + 0x30) & _W, (m.u32(FILE_BLOCK) + size) & _W)
    p = ch.get(TAG_MAIN, 0)
    m.put_u32(P_MAIN, p)
    for a in (N_SKID, N_CLOUD, N_STAT, N_SND, N_CUT, FRAME_NOW, SKID_AT, CLOUD_AT, FIRST):
        m.put_u32(a, 0)
    m.put_u32(FRAME_PTR, p)
    m.put_u32(LAST, (m.u32(N_FRAMES) - 1) & _W)
    return 1
