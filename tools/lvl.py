# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Parser for N.I.C.E. 2 track geometry (.LVL inside <Track>.SYN).

All little endian. See docs/formats.md for the field list.
"""
import struct
from dataclasses import dataclass, field

import numpy as np


# Field meanings come from the level loader (n2_arc 0x42ec60) and the code that uses
# the loaded data; see docs/formats.md. Names ending in a question mark in the docs
# are hypotheses.
VERT = np.dtype([('light', '<i2'),            # vertex light, engine divides by 256
                 ('pad', '<u2'), ('pos', '<f4', 3)])                                  # 16 bytes
# corners are interleaved (vertex index, u, v) x 4; triangles use the first 3
FACE = np.dtype([('flags', '<u2'),            # see FACE_FLAGS
                 ('tex', '<u2'),              # index into the .TXI list
                 ('color', '<u2'),            # flat colour (RGB565) used when a face has no texture
                 ('a', 'u1'), ('b', 'u1'),    # two material values, engine divides by 255
                 ('normal', '<f4', 3),
                 ('nverts', '<u2'), ('pad', '<u2'),
                 ('corner', [('v', '<u2'), ('u', '<i2'), ('t', '<i2')], 4)])         # 48 bytes
ROAD = np.dtype([('pos', '<f4', 3),           # centre line point
                 ('line', '<f4'),             # racing line: lateral offset along mat row 0
                 ('dist', '<f4'),             # distance from the start line along the road
                 ('mat', '<f4', 9),           # local frame (orthonormalised by the loader)
                 ('vis', '<u2', 5),           # draw ranges: first vertex, last vertex,
                                              # first face, last face, first object
                 ('speed_max', '<i2'),        # speed cap for the driving aid / AI; 0 = none
                 ('curve', '<i2'),            # signed curve hint (sign flips in mirror mode)
                 ('pad', '<u2'), ('pad2', '<f4')])                                   # 76 bytes
OBJ = np.dtype([('pos', '<f4', 3),
                ('scale', '<f4'),             # uniform scale applied to the mesh vertices
                ('rot', '<f4', 9),            # 3x3 rotation, world = pos + scale * local @ rot
                ('shadow', '<u2'),            # first entry of this object in the shadow table
                ('obi', '<u2')])              # index into the .OBI list, 0xFFFF = no mesh  # 56 bytes

FACE_FLAGS = {
    0x0001: 'editor only? (cleared by the loader)',
    0x0010: 'drawn / textured (cleared with 0x20 when the texture index is invalid)',
    0x0020: 'drawn / textured (cleared with 0x10 when the texture index is invalid)',
    0x0100: 'mostly terrain (grass, rock, sand) - not confirmed in code',
    0x2000: 'colour-keyed texture (trees, fences, railings) - from the data',
}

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
