# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""The level's ambient-sound tables: the tail 0x4305ca..0x430c89 of the level loader
0x42ec60(track folder, level name), which fills what the per-frame routine 0x442130
(tools/sound.py, layout in its docstring) reads.

Order in the original level load: everything else first (LVL with the road points,
textures, objects, #TANK / #TUNN, the general sound list 0x46e040 at 0x430022 and the
three samples of every car at 0x4304e3: motor.wav, motor2.wav, hupe.wav), then this
part as the very last step. Inputs: the track folder (the menu options 0x4d3e14), the
level name as the loader gets it ('R' + name[1:] for a reversed track), "sound on"
0x46f5dc, option bit 0x8000 (0x4d3e3c), the road points 0x4b2fb0 / 0x4b2e70 and the
sound library's sample counter 0x4e2df8 / output mode 0x52ae00.

1. 0x4b2d94 (loading-stage text) = 0x46da9c, 0x52aee0 = "<track>\\Sounds.txt"; the
   three counts 0x4c16fc / 0x4c3104 / 0x4c16f0 = 0. Sound off or bit 0x8000 clear: done.
2. <track>\\Sounds.txt (the engine's text reader: lines end at CR, '"' dropped, empty
   and ';' lines skipped, the last line needs its CR; tokens split at ','): one table
   entry per line, defaults from 0x46e0c0 (0x30 bytes), then the file name (+0x14,
   copied whole), its sample "<track>\\Sounds\\<name>" (+0x2c, i16) and up to eight
   integers a, b, c, d, e, f, g, h -> +0, +2, +8 (f32 c x 0.01), +4, +0x10, +0x12, +0xc,
   +0xe. The loader gives up (returns 0, the level load fails) on a line without a
   file name, on a line with only a file name, or when a sample does not load; the
   .SND is then not read and both other counts stay 0. No Sounds.txt: no table.
3. <track>\\<level>.snd: header u16 point count, u16 zone count (both capped at 64),
   4 bytes unused; point records of 0x14 bytes (f32 x, y, z, i16 volume x 0.01, i16
   distance scale x 0.1, i16 -> +0x16, i16 sound-table index -> +0x18; +0x14 = the
   entry's sample, +0x1a channel = -1), then zone records of 8 bytes (i16 first and
   last road point, sound-table index, unused; +6 = the entry's sample or -1 for a
   negative index, channels +0x10 / +0x12 = -1, flag +0x14 = 0; the timers +8 / +0xc
   keep what they had). No .snd file: both counts 0, the load still succeeds. The
   sample of an index is read from the table without a range check (whatever is in
   memory there).
4. Every point sound gets its road range: the nearest road point n (squared distance,
   first minimum), the radius (volume x distance scale / 0.1) x 10, then from n
   backwards and forwards (wrapping around the lap, at most one lap each way) to the
   first road point farther away than the radius: +0x1c = that point before n,
   +0x1e = that point after n (so the range includes one point outside on each side).

Sample handles (0x452460(path, 1), the sound library): with sound on, the handle is
the running sample count 0x4e2df8 (zeroed when the sound system starts, 0x4521c6),
incremented by every successful load in the order the game loads them, so it follows
from which files exist: in the recorded runs (mode 3) the 31 general sounds + 2 per car
(no car has a motor2.wav) give 39 for the first ambient sample. The load itself (and
so whether -1 comes back) depends on the output mode i16 0x52ae00: 3 = the game's own
mixer reads the WAV (0x454a10: fails only for a missing / bad file), 0..2 = a
DirectSound buffer (0x454900: device dependent), any other mode = no load at all, the
count still advances. The game logic only ever tests the sign of a handle (a zone with
a negative sample is a "no ambience" zone, sound.py), and a failed Sounds.txt sample
aborts the whole table, so with a complete level only the zones with a negative index
are such zones; the values themselves only go to the sound library's start calls.
With sound off (0x46f5dc = 0) nothing is loaded: all counts 0, the per-frame routine
returns at once, no random draws.

Not modelled (presentation / heap): the file handle 0x52aeb0, the text-reader
pointers 0x4b2db4 / 0x4b2fac / 0x4b2dd4 and the heap buffers, the device's own part of
a sample load (the sample data, the DirectSound buffer and its 3D interface). The
engine's line buffer 0x4b2e78 and token buffer 0x4b2de8 are written as the game
leaves them. Lines longer than 0x133 bytes overrun the reader's own pointer in the
game and are not modelled.
"""
import struct

import physics as ph
import world

f = ph.f
_W = 0xffffffff

G_SOUND_ON = 0x46f5dc
G_OPTIONS = 0x4d3e3c
OPT_AMBIENT = 0x8000
G_TRACK = 0x4d3e14                # menu options +0: track folder
G_STAGE = 0x4b2d94                # loading-stage text pointer
G_PATH = 0x52aee0                 # "<track>\Sounds.txt"
G_NROAD, G_ROAD, ROAD_SIZE = 0x4b2e70, 0x4b2fb0, 0x68
LINE_BUF, TOKEN_BUF = 0x4b2e78, 0x4b2de8
TEXT_MAX = 0x9c3f                 # the text reader's buffer (0x9c40 bytes, NUL at the end)
# ambient tables (see sound.py)
ZONE_N, ZONES, ZONE_SIZE = 0x4c16f0, 0x4c1f00, 0x18
POINT_N, POINTS, POINT_SIZE = 0x4c3104, 0x4c1700, 0x20
TABLE_N, TABLE, TABLE_SIZE = 0x4c16fc, 0x4c2500, 0x30
TABLE_DEFAULTS = 0x46e0c0
MAX_RECORDS = 64
# sound library: sample loader 0x452460
SAMPLE_LOAD = 0x452460
G_SND_MODE = 0x52ae00             # i16 output mode
G_SAMPLES = 0x4e2df8              # running sample count = next handle
SLOTS, SLOT_SIZE = 0x5299a0, 0x14 # +0 3D interface, +4 buffer, +8 data, +0xc length, +0x10 rate
STAGE_TEXT = 0x46da9c             # "Extra Sounds..."


def _w16(m, a, v):
    m.write(a & _W, struct.pack('<H', v & 0xffff))


def _s16(v):
    v &= 0xffff
    return v - 0x10000 if v & 0x8000 else v


def _cstr(m, a, n=256):
    return bytes(m.read(a, n)).split(b'\0')[0]


def _below(a, b):
    """x87 compare, C0: a < b or unordered."""
    return not (a >= b)


def sample_load(m, root, path, flag, fx=None):
    """0x452460(path, flag): load one sample, -> handle (the running count 0x4e2df8)
    or -1. fx(SAMPLE_LOAD, path, flag) -> True / False decides whether the device part
    succeeds (modes 0..3); None or no fx: the file exists (as the game's open finds it)."""
    if m.u32(G_SOUND_ON) == 0:
        return -1
    mode = m.i16(G_SND_MODE)
    n = m.u32(G_SAMPLES)
    if 0 <= mode <= 3:
        ok = fx(SAMPLE_LOAD, path.decode('latin1'), flag) if fx else None
        if ok is None:
            ok = world.game_file(root, *path.decode('latin1').split('\\')) is not None
        if not ok:
            return -1
        slot = (SLOTS + SLOT_SIZE * n) & _W
        if mode != 3 and not flag:
            m.put_u32(slot, 0)                   # no 3D interface
        m.put_u32(slot + 0x10, 0x5622)           # 22050 Hz
    m.put_u32(G_SAMPLES, (n + 1) & _W)
    return n


class _Text:
    """The engine's text reader 0x42e920 / 0x42eb20 / 0x42e9a0 / 0x42e9e0 over one file,
    writing its line and token buffers as the game does."""

    def __init__(self, m, data):
        data = data[:TEXT_MAX]
        self.d = data.split(b'\0')[0] + b'\0'
        self.i = 0
        self.m = m
        self.line = b'\0'
        self.j = 0
        self.tok = b''

    def next_line(self):
        """0x42eb20 -> False at the end of the text."""
        d = self.d
        while True:
            cur = bytearray()
            while True:
                c = d[self.i]
                if c == 0:
                    if cur:
                        self.m.write(LINE_BUF, bytes(cur))
                    return False
                self.i += 1
                if c == 0x0d:
                    break
                if c != 0x22:
                    cur.append(c)
            if d[self.i] == 0x0a:
                self.i += 1
            self.m.write(LINE_BUF, bytes(cur) + b'\0')
            if cur and cur[0] != 0x3b:
                self.line, self.j = bytes(cur) + b'\0', 0
                return True

    def token(self):
        """0x42e9a0 -> False when the line has no more tokens."""
        ln, j = self.line, self.j
        out = bytearray()
        c = ln[j]
        while c != 0:
            j += 1
            if c == 0x2c:
                break
            out.append(c)
            c = ln[j]
        self.j = j
        self.tok = bytes(out)
        self.m.write(TOKEN_BUF, self.tok + b'\0')
        return bool(out) or c != 0

    def integer(self):
        """0x42e9e0: optional '-', then every character but ' ' counts as a digit."""
        t, sign = self.tok, 1
        if t[:1] == b'-':
            t, sign = t[1:], -1
        v = 0
        for c in t:
            if c == 0x2c:
                break
            if c == 0x20:
                continue
            c = c - 0x100 if c & 0x80 else c
            v = (c + v * 10 - 0x30) & _W
        return (sign * v) & _W


def _dist2(m, r, x, y, z):
    """Squared distance road point r - (x, y, z) as the loader computes it (the three
    differences rounded to f32, the sum in the x87 register)."""
    dx = f(m.f32(r) - x)
    dy = f(m.f32(r + 4) - y)
    dz = f(m.f32(r + 8) - z)
    return dx * dx + dy * dy + dz * dz


def _road_range(m, p, nroad, near):
    """0x430999..0x430b94 for one point record p; near = the nearest index the previous
    point left (the original's register, only used without road points)."""
    x, y, z = m.f32(p), m.f32(p + 4), m.f32(p + 8)
    road = m.u32(G_ROAD)
    best = None
    for j in range(nroad):
        d = f(_dist2(m, (road + ROAD_SIZE * j) & _W, x, y, z))
        if j == 0 or _below(d, best):
            best, near = d, j
    if nroad <= 0:
        raise NotImplementedError('point sounds without road points (the original loops ~2^32 times)')
    r = f(m.f32(p + 0xc) * m.f32(p + 0x10) / 0.1)
    r = f(r * 10.0)
    r2 = f(r * r)
    i, cnt = near, nroad
    while True:
        i -= 1
        if i < 0:
            i += nroad
        if _dist2(m, (road + ROAD_SIZE * i) & _W, x, y, z) > r2:
            break
        cnt -= 1
        if cnt == 0:
            break
    k, cnt = near, nroad
    while True:
        k += 1
        if k >= nroad:
            k -= nroad
        if _dist2(m, (road + ROAD_SIZE * k) & _W, x, y, z) > r2:
            break
        cnt -= 1
        if cnt == 0:
            break
    _w16(m, p + 0x1c, i)
    _w16(m, p + 0x1e, k)
    return near


def load_ambient(m, root, level, fx=None, track=None):
    """0x4305ca..0x430c89: the ambient-sound tables of `level` (the loader's level name,
    'R...' for a reversed track) of `track` (default: the menu options' folder
    0x4d3e14) under the game folder `root`. -> 1, or 0 where the original level load
    fails. fx: see sample_load (only the sample loads go through it)."""
    if track is None:
        track = _cstr(m, G_TRACK, 12)
    if isinstance(track, str):
        track = track.encode('latin1')
    if isinstance(level, str):
        level = level.encode('latin1')
    m.put_u32(G_STAGE, STAGE_TEXT)
    m.write(G_PATH, track + b'\\Sounds.txt\0')
    for g in (TABLE_N, POINT_N, ZONE_N):
        m.put_u32(g, 0)
    if m.u32(G_SOUND_ON) == 0 or not m.u32(G_OPTIONS) & OPT_AMBIENT:
        return 1
    tr = track.decode('latin1')

    # Sounds.txt
    data = world.game_file(root, *(tr + '\\Sounds.txt').split('\\'))
    if data is not None:
        t = _Text(m, data)
        ok = t.next_line()
        while ok:
            idx = m.u32(TABLE_N)
            m.put_u32(TABLE_N, (idx + 1) & _W)
            e = (TABLE + TABLE_SIZE * idx) & _W
            m.write(e, bytes(m.read(TABLE_DEFAULTS, TABLE_SIZE)))
            if not t.token():
                return 0
            m.write(e + 0x14, t.tok + b'\0')
            h = sample_load(m, root, track + b'\\Sounds\\' + t.tok, 1, fx)
            _w16(m, e + 0x2c, h)
            if _s16(h) < 0:
                return 0
            if not t.token():
                return 0
            _w16(m, e, t.integer())
            for o in (2, 8, 4, 0x10, 0x12, 0xc, 0xe):
                if not t.token():
                    break
                v = t.integer()
                if o == 8:
                    m.put_f32(e + 8, f(f(float(struct.unpack('<i', struct.pack('<I', v))[0])) * 0.01))
                else:
                    _w16(m, e + o, v)
            ok = t.next_line()

    # <level>.snd
    data = world.game_file(root, tr, level.decode('latin1') + '.snd')
    if data is None:
        m.put_u32(POINT_N, 0)
        m.put_u32(ZONE_N, 0)
        return 1
    if len(data) < 8:
        return 0
    npt, nzn = struct.unpack_from('<HH', data, 0)
    npt, nzn = min(npt, MAX_RECORDS), min(nzn, MAX_RECORDS)
    m.put_u32(POINT_N, npt)
    m.put_u32(ZONE_N, nzn)
    pos = 8
    if npt > 0:
        buf = data[pos:pos + 20 * npt].ljust(20 * npt, b'\0')   # a short file: heap garbage in the game
        pos += 20 * npt
        for k in range(npt):
            x, y, z, vol, scale, w16, idx = struct.unpack_from('<3I3hh', buf, 20 * k)
            p = POINTS + POINT_SIZE * k
            m.write(p, struct.pack('<3I', x, y, z))
            m.put_f32(p + 0xc, f(float(vol) * 0.01))
            m.put_f32(p + 0x10, f(float(scale) * 0.1))
            _w16(m, p + 0x16, w16)
            _w16(m, p + 0x18, idx)
            _w16(m, p + 0x1a, -1)
            m.write(p + 0x14, bytes(m.read((TABLE + 0x2c + TABLE_SIZE * idx) & _W, 2)))
        nroad = m.i32(G_NROAD)
        near = npt
        for k in range(npt):
            near = _road_range(m, POINTS + POINT_SIZE * k, nroad, near)
    if nzn > 0:
        buf = data[pos:pos + 8 * nzn].ljust(8 * nzn, b'\0')
        for k in range(nzn):
            a, b, idx = struct.unpack_from('<3h', buf, 8 * k)
            z = ZONES + ZONE_SIZE * k
            _w16(m, z, a)
            _w16(m, z + 2, b)
            _w16(m, z + 4, idx)
            if idx >= 0:
                m.write(z + 6, bytes(m.read((TABLE + 0x2c + TABLE_SIZE * idx) & _W, 2)))
            else:
                _w16(m, z + 6, -1)
            _w16(m, z + 0x10, -1)
            _w16(m, z + 0x12, -1)
            _w16(m, z + 0x14, 0)
    return 1
