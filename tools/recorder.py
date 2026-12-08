# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Replay recorder: the frame recorder 0x43a260 and the two sound event writers
0x43b610 / 0x43b6b0 (the streams that end up in an .rpy, see rpy.py).

Recording state (opened by 0x43b9c0 when a race starts; all zero when not recording)
-------------------------------------------------------------------------------------
Five output streams, each a FILE * (0 = stream off), a heap buffer, a write pointer:

| stream (.rpy chunk) | FILE *   | buffer base | write pointer | flushed at |
| ------------------- | -------- | ----------- | ------------- | ---------- |
| frames (NIAM)       | 0x4b3340 | 0x4b335c    | 0x4bbd80      | 0x8000     |
| skid quads (RUPS)   | 0x4c15d8 | 0x4bb5ac    | 0x4c01d4      | 0x2000     |
| clouds (KLOW)       | 0x4c01cc | 0x4b3360    | 0x4b3358      | 0x2000     |
| TATS                | 0x4c01c8 | 0x4c15d0    | 0x4bb5a4      | 0x2000     |
| sounds (!DNS)       | 0x4b3354 | 0x4c15cc    | 0x4c146c      | 0x2000     |

The frame stream's write pointer is 0 after a flush ("start again at the base").
Other words: 0x4bbd7c frame count (index of the next frame), 0x4bb5a8 size of the last
frame, f64 0x4b3378 recording clock (sum of the frame times 0x4d404c), 0x4bbd94 which of
the two snapshot sets is the current one (toggled once per call), 0x4b334c sound event
count, 0x4c15d4 / 0x4b3370 bytes of the frame / sound stream written to file so far
(the opener sets both to -4), 0x4c1468 frame bytes held in memory in replay mode 2.
0x4ba188 is the replay mode: 0 normal race, 2 keeps the frame stream in memory (no
file write; the recorder stops once it holds more than 0x75300 bytes); any non-zero
mode records the cars only.

Snapshots: every call copies the cars and the object pools into the "current" set
and (frame count 0) also into the "previous" one; the sets swap at the end of the
call, so "previous" is always the state of the last call. Frames are written at a
fixed 15 per second: while the clock passes the next tick n / 15, a frame is written
whose values are previous * (1 - w) + current * w, w = (tick - old clock) / (frame
time) (the first frame: current only). The first frame ends the call's loop.

| set (prev / cur when 0x4bbd94 = 0) | source                               | record |
| ---------------------------------- | ------------------------------------ | ------ |
| 0x4bb678 / 0x4bb9f8                 | cars 0x4ab8d8 + 0x778 i (count 0x4ab8d0) | 0x70 |
| 0x4c01e8 / 0x4c0728                 | shells 0x4c42b0 (16, kind < 0 free)    | 0x54 |
| 0x4bab98 / 0x4ba198                 | pool 8 shots 0x4c50f8 (32)              | 0x50 |
| 0x4b9b88 / 0x4b9e88                 | explosions 0x49c788 (32)                | 0x18 |
| 0x4c1520 / 0x4c14a8                 | markers 0x49c710 (6)                    | 0x14 |
| 0x4c0f28 / 0x4c0d68                 | spinning effects 0x49ca90 (8)           | 0x38 |
| 0x4b6788 / 0x4b3388                 | sparks 0x499310 (256, kind 0 free)      | 0x34 |
| 0x4c1470 / 0x4c1598                 | camera: view mode 0x4990c0, position 0x485778, matrix 0x485784 | 0x34 |

(when 0x4bbd94 = 1 the two addresses swap roles; the pools and the camera only in mode 0)

Car snapshot (0x70 bytes) <- car record: +0 position (+0xac..), +0xc +0x90, +0x10
throttle +0x278, +0x14 rpm +0x224, +0x18 +0x17c, +0x1c +0x1a8, +0x20 +0x22c,
+0x24 4 x +0x154.., +0x34 4 x +0x190.., +0x44 u16 lap +0x8, +0x48 flags +0xa8,
+0x4c orientation +0xf0 (9 f32).

Frame (NIAM) = u32 index, u16 size of the previous frame, u16 size of this frame,
per car the 56-byte rpy.CAR, then (mode 0) the counts u8 0x4c42a4, 0x4c42a8,
0x49930c, 0x49ca8c, 0x4a3a80, 0x4a3a78, 1, 0 and one record per live object: shells /
pool 8 28 bytes (u16 index, u16 kind, 6 x i16 matrix columns 0 and 1 * 16384, 3 f32
position), explosions 20 (index, kind, i16 +4 * 1024, i16 +8, 3 raw dwords), markers
20 (index, i16 +2, 4 f32), spinning effects 20 (index, i16 +2, 6 x i16 matrix, f32
+4), sparks 40 (index, kind, raw +0x30, f32 +0x2c, raw +0x28, 6 f32 +4..), the camera
28 (u16 view mode, 0, 6 x i16 matrix, 3 f32 position); in other modes 8 zero bytes.
Where the object's kind is the same in both snapshots the values are interpolated
(matrices through 0x414900: blend, then re-orthonormalise), else the current ones.
No bound is checked while writing; the buffers are flushed (fwrite 0x45c270) after
the loop once they hold the threshold above.

Sound events (!DNS, see rpy.parse_sounds) carry the time clock + dt / 2.

The file writes are I/O: fx('fwrite', buffer, 1, size, file) with the original's
arguments, the bytes to write are in memory at that moment. Arithmetic like the
original: x87 doubles, f() where it stores a float, physics._ftol for 0x45c030.
"""
import math
import struct

import physics as ph

f = ph.f
_ftol = ph._ftol
_div = ph._div

# recorder globals
REC_FILE, SND_FILE = 0x4b3340, 0x4b3354
SND_COUNT, SND_PTR, SND_BASE, SND_DONE = 0x4b334c, 0x4c146c, 0x4c15cc, 0x4b3370
FRAME_BASE, FRAME_PTR, FRAME_COUNT, FRAME_LAST = 0x4b335c, 0x4bbd80, 0x4bbd7c, 0x4bb5a8
FRAME_DONE, FRAME_HELD = 0x4c15d4, 0x4c1468
REC_CLOCK, REC_FLIP = 0x4b3378, 0x4bbd94
REPLAY_MODE = 0x4ba188
G_DT = 0x4d404c
# (FILE *, base pointer, write pointer, bytes-written counter or None)
_SIDE_STREAMS = ((0x4c15d8, 0x4bb5ac, 0x4c01d4, None),      # skid quads
                 (0x4c01cc, 0x4b3360, 0x4b3358, None),      # clouds
                 (0x4c01c8, 0x4c15d0, 0x4bb5a4, None),      # TATS
                 (SND_FILE, SND_BASE, SND_PTR, SND_DONE))   # sounds

TICK = 15.0                       # frames per second (0x4690b0)
STEP = 1.0 / 15.0                 # 0x4690e8 (the negative one at 0x4690f0)
HELD_MAX = 0x75300
FLUSH_MAIN, FLUSH_SIDE = 0x8000, 0x2000

# snapshot sets: (prev, cur) when 0x4bbd94 = 0
CAR_SETS = (0x4bb678, 0x4bb9f8)
# (source, count, size, sets, free test: 'neg' kind < 0, 'zero' kind == 0)
POOLS = ((0x4c42b0, 16, 0x54, (0x4c01e8, 0x4c0728), 'neg'),     # shells
         (0x4c50f8, 32, 0x50, (0x4bab98, 0x4ba198), 'neg'),     # pool 8
         (0x49c788, 32, 0x18, (0x4b9b88, 0x4b9e88), 'neg'),     # explosions
         (0x49c710, 6, 0x14, (0x4c1520, 0x4c14a8), 'neg'),      # markers
         (0x49ca90, 8, 0x38, (0x4c0f28, 0x4c0d68), 'neg'),      # spinning effects
         (ph.SPARKS, 256, 0x34, (0x4b6788, 0x4b3388), 'zero'))  # sparks
CAM_SETS = (0x4c1470, 0x4c1598)
CAM_POS, CAM_ROT, VIEW_MODE = 0x485778, 0x485784, 0x4990c0
POOL_COUNTS = (0x4c42a4, 0x4c42a8, 0x49930c, 0x49ca8c, 0x4a3a80, 0x4a3a78)

# car record -> snapshot: (snapshot offset, car offset) for single dwords
_CAR_SNAP = ((0x0, 0xac), (0x4, 0xb0), (0x8, 0xb4), (0x18, 0x17c), (0x14, 0x224), (0x10, 0x278),
             (0x1c, 0x1a8), (0x20, 0x22c), (0x48, 0xa8), (0xc, 0x90))


def _sets(m, pair):
    """(previous, current) snapshot address of a set pair."""
    return (pair[1], pair[0]) if m.u32(REC_FLIP) else pair


def _w16(m, a, v):
    m.write(a, struct.pack('<H', v & 0xffff))


def _wf(m, a, v):
    m.write(a, struct.pack('<f', v))


def _orthonormalize(M):
    """physics.orthonormalize (0x4145e0) with x87 division (zero length: inf / NaN)."""
    def unit_neg(x, y, z):
        inv = _div(1.0, math.sqrt(((x * x) + (y * y)) + (z * z)))
        return f(-(inv * x)), f(-(inv * y)), f(-(inv * z))
    n = unit_neg(M[6] * M[4] - M[3] * M[7], M[0] * M[7] - M[6] * M[1], M[3] * M[1] - M[0] * M[4])
    M[2], M[5], M[8] = n
    p = unit_neg(n[2] * M[3] - n[1] * M[6], n[0] * M[6] - n[2] * M[0], n[1] * M[0] - n[0] * M[3])
    M[1], M[4], M[7] = p
    q = unit_neg(p[2] * n[1] - p[1] * n[2], p[0] * n[2] - p[2] * n[0], p[1] * n[0] - p[0] * n[1])
    M[0], M[3], M[6] = q
    return M


def _blend_rot(m, a, b, t):
    """0x414900: a * (1 - t) + b * t per element (t a double), stored as floats, then
    re-orthonormalised."""
    s = 1.0 - t
    return _orthonormalize([f(m.f32(a + 4 * k) * s + m.f32(b + 4 * k) * t) for k in range(9)])


def _put_rot(m, p, M):
    """Columns 0 and 1 of a row-major matrix as 6 x i16 * 16384."""
    for k in (0, 3, 6, 1, 4, 7):
        _w16(m, p, _ftol(M[k] * 16384.0))
        p += 2
    return p


def _put_raw_rot(m, p, a):
    return _put_rot(m, p, [m.f32(a + 4 * k) for k in range(9)])


def _copy(m, dst, src, n):
    m.write(dst, bytes(m.read(src, n)))


def _snapshot(m, n):
    """Cars always; pools and camera in mode 0. Returns the replay mode."""
    prev, cur = _sets(m, CAR_SETS)
    for i in range(m.i32(ph.CAR_COUNT)):
        a, c = ph.CARS + ph.CAR_SIZE * i, cur + 0x70 * i
        _copy(m, c + 0x4c, a + 0xf0, 36)
        for so, co in _CAR_SNAP:
            _copy(m, c + so, a + co, 4)
        _copy(m, c + 0x44, a + 8, 2)
        for k in range(4):
            _copy(m, c + 0x34 + 4 * k, a + 0x190 + 4 * k, 4)
            _copy(m, c + 0x24 + 4 * k, a + 0x154 + 4 * k, 4)
        if n == 0:
            _copy(m, prev + 0x70 * i, c, 0x70)
    mode = m.u32(REPLAY_MODE)
    return mode


def _snapshot_pools(m, n):
    for src, count, size, pair, free in POOLS:
        prev, cur = _sets(m, pair)
        for i in range(count):
            s, c = src + size * i, cur + size * i
            k = m.i16(s)
            if (k < 0) if free == 'neg' else (k == 0):
                _w16(m, c, -1 if free == 'neg' else 0)
            else:
                _copy(m, c, s, size)
            if n == 0:
                _copy(m, prev + size * i, c, size)
    prev, cur = _sets(m, CAM_SETS)
    _copy(m, cur + 4, CAM_POS, 12)
    _copy(m, cur + 0x10, CAM_ROT, 36)
    _copy(m, cur, VIEW_MODE, 4)
    if n == 0:
        _copy(m, prev, cur, 0x34)


def _frame(m, p, n, w, v):
    """One frame at p (index n), blend weights w (current) and v = 1 - w (previous).
    Returns the end of the frame."""
    lerp = lambda a, b: m.f32(a) * v + m.f32(b) * w          # previous a, current b
    _w16(m, p + 4, m.u32(FRAME_LAST))
    m.put_u32(p, n)
    _w16(m, p + 6, 0)
    q = p + 8
    prev, cur = _sets(m, CAR_SETS)
    for i in range(m.i32(ph.CAR_COUNT)):
        a, b = prev + 0x70 * i, cur + 0x70 * i
        q = _put_rot(m, q, _blend_rot(m, a + 0x4c, b + 0x4c, w))
        _w16(m, q, _ftol(lerp(a + 0x18, b + 0x18) * 1024.0))
        _w16(m, q + 2, _ftol(lerp(a + 0x14, b + 0x14)))
        _w16(m, q + 4, _ftol(lerp(a + 0x10, b + 0x10) * 1024.0))
        y = f(lerp(a + 0x1c, b + 0x1c) * 32.0)
        if y > 32767.0:
            y = 32767.0
        _w16(m, q + 6, _ftol(y))
        _w16(m, q + 8, _ftol(m.f32(b + 0x20) * 16384.0))
        _w16(m, q + 10, _ftol(lerp(a + 0xc, b + 0xc) * 16384.0))
        _w16(m, q + 12, m.read(b + 0x48, 1)[0] & 0xf)
        _copy(m, q + 14, b + 0x44, 2)
        q += 16
        for k in range(4):
            _w16(m, q, _ftol(lerp(a + 0x34 + 4 * k, b + 0x34 + 4 * k) * 1024.0))
            _w16(m, q + 2, _ftol(lerp(a + 0x24 + 4 * k, b + 0x24 + 4 * k) * 1024.0))
            q += 4
        for k in range(3):
            _wf(m, q + 4 * k, f(lerp(a + 4 * k, b + 4 * k)))
        q += 12
    if m.u32(REPLAY_MODE):
        m.write(q, bytes(8))
        return q + 8
    m.write(q, bytes(m.read(c, 1)[0] for c in POOL_COUNTS) + b'\x01\x00')
    q += 8
    (shells, pool8, booms, marks, spins, sparks) = [(_sets(m, P[3]), P[1], P[2]) for P in POOLS]

    # shells (matrix +0x30, position +0x10) and pool 8 shots (matrix +0x2c, position +0x10)
    for ((pv, cu), count, size), mo in ((shells, 0x30), (pool8, 0x2c)):
        for i in range(count):
            a, b = pv + size * i, cu + size * i
            k = m.i16(b)
            if k < 0:
                continue
            _w16(m, q, i)
            _w16(m, q + 2, k)
            if k == m.i16(a):
                q = _put_rot(m, q + 4, _blend_rot(m, a + mo, b + mo, w))
                for j in range(3):
                    _wf(m, q + 4 * j, f(lerp(a + 0x10 + 4 * j, b + 0x10 + 4 * j)))
            else:
                q = _put_raw_rot(m, q + 4, b + mo)
                _copy(m, q, b + 0x10, 12)
            q += 12

    (pv, cu), count, size = booms
    for i in range(count):
        a, b = pv + size * i, cu + size * i
        k = m.i16(b)
        if k < 0:
            continue
        _w16(m, q, i)
        _w16(m, q + 2, k)
        s = lerp(a + 4, b + 4) if k == m.i16(a) else m.f32(b + 4)
        _w16(m, q + 4, _ftol(s * 1024.0))
        _w16(m, q + 6, _ftol(m.f32(b + 8)))
        _copy(m, q + 8, b + 0xc, 12)
        q += 20

    (pv, cu), count, size = marks
    for i in range(count):
        a, b = pv + size * i, cu + size * i
        k = m.i16(b)
        if k < 0:
            continue
        _w16(m, q, i)
        _copy(m, q + 2, b + 2, 2)
        if k == m.i16(a):
            for j in range(4):
                _wf(m, q + 4 + 4 * j, f(lerp(a + 4 + 4 * j, b + 4 + 4 * j)))
        else:
            _copy(m, q + 4, b + 4, 16)
        q += 20

    (pv, cu), count, size = spins
    for i in range(count):
        a, b = pv + size * i, cu + size * i
        k = m.i16(b)
        if k < 0:
            continue
        _w16(m, q, i)
        _copy(m, q + 2, b + 2, 2)
        if k == m.i16(a):
            q = _put_rot(m, q + 4, _blend_rot(m, a + 8, b + 8, w))
            _wf(m, q, f(lerp(a + 4, b + 4)))
        else:
            q = _put_raw_rot(m, q + 4, b + 8)
            _copy(m, q, b + 4, 4)
        q += 4

    (pv, cu), count, size = sparks
    for i in range(count):
        a, b = pv + size * i, cu + size * i
        k = m.i16(b)
        if k == 0:
            continue
        _w16(m, q, i)
        _w16(m, q + 2, k)
        _copy(m, q + 4, b + 0x30, 4)
        _copy(m, q + 12, b + 0x28, 4)
        if k == m.i16(a):
            _wf(m, q + 8, f(lerp(a + 0x2c, b + 0x2c)))
            for j in range(6):
                _wf(m, q + 16 + 4 * j, f(lerp(a + 4 + 4 * j, b + 4 + 4 * j)))
        else:
            _copy(m, q + 8, b + 0x2c, 4)
            _copy(m, q + 16, b + 4, 24)
        q += 40

    pv, cu = _sets(m, CAM_SETS)
    _copy(m, q, cu, 2)
    _w16(m, q + 2, 0)
    q = _put_rot(m, q + 4, _blend_rot(m, pv + 0x10, cu + 0x10, w))
    for j in range(3):
        _wf(m, q + 4 * j, f(lerp(pv + 4 + 4 * j, cu + 4 + 4 * j)))
    return q + 12


def _flush(m, fx, fp, base, ptr, done):
    """fwrite the stream's buffer once it holds FLUSH_SIDE bytes, back to its base."""
    if not m.u32(fp):
        return
    b = m.u32(base)
    n = (m.u32(ptr) - b) & 0xffffffff
    if n < FLUSH_SIDE:
        return
    fx('fwrite', b, 1, n, m.u32(fp))                         # 0x45c270
    m.put_u32(ptr, m.u32(base))
    if done is not None:
        m.put_u32(done, (m.u32(done) + n) & 0xffffffff)


def _no_fx(name, *args):
    return None


def record_frame(m, fx=None):
    """0x43a260 (no arguments; called once a frame at 0x421ced in the race loop, except in
    replay mode 2 while car 0's lap (+0x8) is 0: then the loop sets the clock 0x4b3378
    to 0 instead). Takes the snapshots, advances the clock by the frame time and writes
    the frames whose 1/15 s ticks the clock has passed, then flushes full buffers."""
    fx = fx or _no_fx
    if not m.u32(REC_FILE):
        return
    n = m.u32(FRAME_COUNT)
    mode = _snapshot(m, n)
    if mode == 2 and m.u32(FRAME_HELD) > HELD_MAX:
        return
    told = m.f64(REC_CLOCK)
    m.put_f64(REC_CLOCK, m.f32(G_DT) + told)
    if mode == 0:
        _snapshot_pools(m, n)
    if n:
        tick = n / TICK                                     # exact u32 -> double, / 15
        rem = m.f64(REC_CLOCK) - tick                       # clock past the tick
        d = tick - told                                     # tick after the old clock
    else:
        rem = d = 0.0
    p = None
    while rem >= 0.0:
        p = m.u32(FRAME_PTR) or m.u32(FRAME_BASE)
        if m.u32(FRAME_COUNT):
            w = f(_div(d, m.f64(REC_CLOCK) - told))
            v = f(1.0 - w)
        else:
            w, v = 1.0, 0.0
        end = _frame(m, p, n, w, v)
        size = (end - p) & 0xffffffff
        m.put_u32(FRAME_PTR, end)
        m.put_u32(FRAME_LAST, size)
        _w16(m, p + 6, size)
        n = (m.u32(FRAME_COUNT) + 1) & 0xffffffff
        m.put_u32(FRAME_COUNT, n)
        if n == 1:
            break
        rem -= STEP
        d += STEP
    q = m.u32(FRAME_PTR)
    if q:
        b = m.u32(FRAME_BASE)
        size = (q - b) & 0xffffffff
        if m.u32(REPLAY_MODE) == 2:
            m.put_u32(FRAME_HELD, size)
        elif size >= FLUSH_MAIN:
            fx('fwrite', b, 1, size, m.u32(REC_FILE))        # 0x45c270
            m.put_u32(FRAME_DONE, (m.u32(FRAME_DONE) + size) & 0xffffffff)
            m.put_u32(FRAME_PTR, 0)
    for fp, base, ptr, done in _SIDE_STREAMS:
        _flush(m, fx, fp, base, ptr, done)
    m.put_u32(REC_FLIP, m.u32(REC_FLIP) ^ 1)


def _event_head(m, kind):
    """Common start of a sound event: f32 time (clock + dt / 2), u16 kind; counts it.
    Returns the write pointer after the head."""
    t = m.f64(REC_CLOCK) - m.f32(G_DT) * -0.5
    m.put_u32(SND_COUNT, (m.u32(SND_COUNT) + 1) & 0xffffffff)
    p = m.u32(SND_PTR)
    _wf(m, p, f(t))
    _w16(m, p + 4, kind)
    return p + 6


def _on(m):
    return m.u32(REC_FILE) and m.u32(SND_FILE)


def record_sound(m, sid, x, y, z, vol, pitch):
    """0x43b610: positional one-shot sound (type 0, 24 bytes): u16 sound id,
    i16 _ftol(vol), i16 _ftol(pitch * 4096), f32 x, y, z (copied as given)."""
    if not _on(m):
        return
    p = _event_head(m, 0)
    _w16(m, p, sid)
    _w16(m, p + 2, _ftol(f(vol)))
    _w16(m, p + 4, _ftol(f(pitch) * 4096.0))
    m.write(p + 6, struct.pack('<3f', x, y, z))
    m.put_u32(SND_PTR, (p + 18) & 0xffffffff)


def record_channel(m, sid, ch, car):
    """0x43b6b0: a looping sound on a channel (type 1, 12 bytes): u16 sound id (-1:
    the channel stops), u16 channel, u16 car index."""
    if not _on(m):
        return
    p = _event_head(m, 1)
    _w16(m, p, sid)
    _w16(m, p + 2, ch)
    _w16(m, p + 4, car)
    m.put_u32(SND_PTR, (p + 6) & 0xffffffff)
