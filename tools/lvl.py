# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Parser for N.I.C.E. 2 track geometry (.LVL inside <Track>.SYN).

All little endian. See docs/formats.md for the field list.
"""
import struct
from dataclasses import dataclass, field

import numpy as np


VERT = np.dtype([('light', '<i2'), ('pad', '<u2'), ('pos', '<f4', 3)])            # 16 bytes
# corners are interleaved (vertex index, u, v) x 4
FACE = np.dtype([('flags', '<u2'), ('tex', '<u2'), ('unk4', '<u2'),
                 ('a', 'u1'), ('b', 'u1'),
                 ('normal', '<f4', 3),
                 ('nverts', '<u2'), ('unk22', '<u2'),
                 ('corner', [('v', '<u2'), ('u', '<i2'), ('t', '<i2')], 4)])         # 48 bytes
ROAD = np.dtype([('pos', '<f4', 3), ('f3', '<f4'), ('f4', '<f4'),
                 ('mat', '<f4', 9),
                 ('s38', '<u2', 5), ('s42', '<i2'), ('s44', '<u2'), ('s46', '<u2'),
                 ('f48', '<f4')])                                                    # 76 bytes
OBJ = np.dtype([('pos', '<f4', 3), ('f', '<f4', 10), ('kind', '<u2'), ('u36', '<u2')])  # 56 bytes

assert VERT.itemsize == 16 and FACE.itemsize == 48 and ROAD.itemsize == 76 and OBJ.itemsize == 56


@dataclass
class Level:
    verts: np.ndarray
    faces: np.ndarray
    road: np.ndarray
    objects: np.ndarray
    shadow: np.ndarray
    road_shadow: np.ndarray | None
    header: tuple = field(default=())

    def uv(self):
        """Texture coordinates as the engine computes them: (s + 8) / 4096."""
        c = self.faces['corner']
        return (c['u'] + 8.0) / 4096.0, (c['t'] + 8.0) / 4096.0


def parse(buf):
    hdr = struct.unpack_from('<6H', buf, 0)
    nv, nf, nr, no, ns, has_rs = hdr
    off = 12

    def take(dtype, n):
        nonlocal off
        a = np.frombuffer(buf, dtype, n, off)
        off += dtype.itemsize * n
        return a

    verts = take(VERT, nv)
    faces = take(FACE, nf)
    road = take(ROAD, nr)
    objs = take(OBJ, no)
    shadow = take(np.dtype('<i2'), ns)
    road_shadow = take(np.dtype('<u2'), nr) if has_rs else None
    if off != len(buf):
        raise ValueError(f'{len(buf) - off} trailing bytes')
    return Level(verts, faces, road, objs, shadow, road_shadow, hdr)


def parse_names(buf, width=32):
    """TXI / OBI: NUL-padded names in 32-byte slots, terminated by an empty slot."""
    names = []
    for i in range(0, len(buf) - width + 1, width):
        s = buf[i:i + width].split(b'\0', 1)[0]
        if not s:
            break
        names.append(s.decode('latin-1'))
    return names
