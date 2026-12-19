# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Parser for N.I.C.E. 2 replays (.rpy): race replays, car-shop demo laps, Div\\Bench.rpy.

Layout (little endian), see docs/formats.md for the full table:
  0x00  u32[6]   counts: frames, RUPS, KLOW, TATS, !DNS, STUC entries
  0x18  char[16] track directory      0x28 char[16] level name
  0x38  u16[4]   unknown, unknown, unknown, driver count
  0x40  24 bytes unknown (zero in all shipped replays)
  0x58  driver[n], 48 bytes: char[18] name, char[14] car code, u16, u16, u32, u32, u32
  then chunks: char[4] tag, u32 size; the size counts its own 4 bytes, so the next
  chunk starts at tag_offset + 4 + size. Tags are stored byte-reversed:
  'NIAM' (frames), 'RUPS' (skid marks), 'KLOW' (dust clouds), 'TATS', '!DNS' (sounds),
  'STUC' (camera cuts).

NIAM frame: u32 time (ticks, 15 per second), u16 size of the previous frame,
u16 size of this frame, then one 56-byte car state per driver, then event lists.
"""
import struct
import sys
from dataclasses import dataclass, field

import numpy as np

TICKS_PER_SECOND = 15

# one car state inside a NIAM frame
CAR = np.dtype([
    ('rot', '<i2', 6),      # two orientation matrix columns, /16384; third = cross product
    ('c12', '<i2'),         # /1024 in the engine
    ('c14', '<i2'),         # raw integer (falls while idling on the grid: engine rpm?)
    ('c16', '<i2'),         # /1024
    ('c18', '<i2'),         # /32
    ('c20', '<i2'),         # /16384 (0.5 at rest: steering?)
    ('c22', '<i2'),         # /16384
    ('c24', '<i2'),         # integer
    ('c26', '<u2'),
    ('wheel', '<i2', (4, 2)),  # per wheel: spin angle /1024 (0..2*pi), second value /1024
    ('pos', '<f4', 3),      # world position, same space as the .LVL
])
assert CAR.itemsize == 56

COUNT_TAGS = ('NIAM', 'RUPS', 'KLOW', 'TATS', '!DNS', 'STUC')

# Event chunks. Every event starts with its time in seconds (tick / 15).
# RUPS ('SPUR'): one skid-mark quad, written by n2_arc 0x43b820
SKID = np.dtype([('time', '<f4'), ('v', '<f4', 3),          # v: not decoded (normal?)
                 ('corner', '<f4', (4, 4))])                 # x, y, z, intensity (0..1)
# KLOW ('WOLK'): one dust / smoke cloud, written by 0x43b8d0
CLOUD = np.dtype([('time', '<f4'), ('size', '<f4'), ('pos', '<f4', 3), ('vel', '<f4', 3),
                  ('s', '<i2', 3), ('kind', '<u2')])
# STUC ('CUTS'): a camera shot of the TV director, read by the loader 0x43cd20
CUT = np.dtype([('mode', '<i2'), ('flag', '<i2'), ('pad', '<i2', 2),
                ('rot', '<i2', (2, 6)),                      # start/end orientation, 2 columns /16384
                ('t0', '<f4'), ('t1', '<f4'),                # shot start / end in seconds
                ('p0', '<f4', 3), ('p1', '<f4', 3)])         # camera position at start / end
# TATS ('STAT'): 32-byte records, written by 0x43b720; absent from all shipped replays
assert SKID.itemsize == 80 and CLOUD.itemsize == 40 and CUT.itemsize == 64


def _rot(cols):
    """[..., 6] i16 (column 0, column 1) -> [..., 3, 3] matrix, column 2 = 0 x 1."""
    r = cols.astype(np.float32) / 16384.0
    c0, c1 = r[..., 0:3], r[..., 3:6]
    return np.stack([c0, c1, np.cross(c0, c1)], axis=-1)


def parse_sounds(buf, start, size):
    """!DNS ('SND!') events, written by 0x43b610 (type 0) and 0x43b6b0 (type 1).

    Both start with f32 time, u16 type, u16 sound id.
      type 0 (24 bytes): i16, i16 (volume / pitch?), f32 x, y, z  - positional sound
      type 1 (12 bytes): i16, i16                                  - non-positional sound
    """
    out, p, end = [], start, start + size
    while p < end:
        t, kind, sid = struct.unpack_from('<fHH', buf, p)
        if kind == 0:
            a, b, x, y, z = struct.unpack_from('<hh3f', buf, p + 8)
            out.append({'time': t, 'sound': sid, 'a': a, 'b': b, 'pos': (x, y, z)})
            p += 24
        elif kind == 1:
            a, b = struct.unpack_from('<hh', buf, p + 8)
            out.append({'time': t, 'sound': sid, 'a': a, 'b': b, 'pos': None})
            p += 12
        else:
            raise ValueError(f'unknown sound event type {kind} at {p}')
    if p != end:
        raise ValueError('sound events overrun the chunk')
    return out


@dataclass
class Driver:
    name: str
    car: str
    a: int
    b: int
    c: int
    d: int


@dataclass
class Replay:
    counts: tuple
    track: str
    level: str
    drivers: list
    chunks: dict = field(default_factory=dict)   # tag -> (offset of data, size without the size field)
    times: np.ndarray = None                     # [frames] ticks
    cars: np.ndarray = None                      # [frames, drivers] CAR
    skids: np.ndarray = None                     # SKID
    clouds: np.ndarray = None                    # CLOUD
    cuts: np.ndarray = None                      # CUT
    sounds: list = None                          # dicts, see parse_sounds

    def rotation(self):
        """[frames, drivers, 3, 3] orientation matrices (columns 0 and 1 stored, 2 = 0 x 1)."""
        r = self.cars['rot'].astype(np.float32) / 16384.0
        c0, c1 = r[..., 0:3], r[..., 3:6]
        c2 = np.cross(c0, c1)
        return np.stack([c0, c1, c2], axis=-1)


def _cstr(b):
    return b.split(b'\0', 1)[0].decode('latin-1')


def parse(buf):
    counts = struct.unpack_from('<6I', buf, 0)
    track, level = _cstr(buf[0x18:0x28]), _cstr(buf[0x28:0x38])
    n = struct.unpack_from('<H', buf, 0x3e)[0]
    drivers = []
    for i in range(n):
        o = 0x58 + 48 * i
        drivers.append(Driver(_cstr(buf[o:o + 18]), _cstr(buf[o + 18:o + 32]),
                              *struct.unpack_from('<HHII', buf, o + 32)))
    rp = Replay(counts, track, level, drivers)
    o = 0x58 + 48 * n
    while o + 8 <= len(buf):
        tag = buf[o:o + 4].decode('latin-1')
        size = struct.unpack_from('<I', buf, o + 4)[0]
        rp.chunks[tag] = (o + 8, size - 4)
        o += 4 + size
    if o != len(buf):
        raise ValueError(f'chunk walk ended at {o}, file has {len(buf)} bytes')
    start, size = rp.chunks['NIAM']
    end = start + size
    times, cars = [], []
    p = start
    for _ in range(counts[0]):
        t, _prev, this = struct.unpack_from('<IHH', buf, p)
        times.append(t)
        cars.append(np.frombuffer(buf, CAR, n, p + 8))
        if this == 0:
            break
        p += this
    if p != end:
        raise ValueError(f'frame walk ended at {p}, NIAM ends at {end}')
    rp.times = np.array(times, np.uint32)
    rp.cars = np.stack(cars)

    def arr(tag, dtype, count):
        if tag not in rp.chunks:
            return np.zeros(0, dtype)
        o, n = rp.chunks[tag]
        if n != dtype.itemsize * count:
            raise ValueError(f'{tag}: {n} bytes for {count} entries')
        return np.frombuffer(buf, dtype, count, o)
    rp.skids = arr('RUPS', SKID, counts[1])
    rp.clouds = arr('KLOW', CLOUD, counts[2])
    rp.cuts = arr('STUC', CUT, counts[5])
    rp.sounds = parse_sounds(buf, *rp.chunks['!DNS']) if '!DNS' in rp.chunks else []
    if len(rp.sounds) != counts[4]:
        raise ValueError(f'{len(rp.sounds)} sound events, header says {counts[4]}')
    return rp


def main(argv):
    from ssm import maybe_unpack
    for path in argv:
        with open(path, 'rb') as f:
            rp = parse(maybe_unpack(f.read()))
        dur = len(rp.times) / TICKS_PER_SECOND   # frames are cut together from clips
        print(f'{path}: {rp.track}/{rp.level}, {len(rp.times)} frames, {dur:.1f} s of footage, '
              f'drivers: {", ".join(f"{d.name} ({d.car})" for d in rp.drivers)}')
        print('  chunks:', ', '.join(f'{k} {v[1]}' for k, v in rp.chunks.items()))
        print(f'  events: {len(rp.skids)} skid quads, {len(rp.clouds)} clouds, '
              f'{len(rp.sounds)} sounds, {len(rp.cuts)} camera cuts')
    return 0


if __name__ == '__main__':
    import os
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    sys.exit(main(sys.argv[1:]))
