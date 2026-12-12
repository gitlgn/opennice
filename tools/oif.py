# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Parser for N.I.C.E. 2 object meshes (.OIF).

IFF-like; the FORM size is little endian, chunk sizes are big endian, data big endian:
  'FORM' u32le (file size - 8)  '3DOB'
  'HEAD' u32be 8      : u16 version (3), u16 nVerts, u16 nPolys, u16 nTex
  'VRTX' u32be n*16   : u32 (the engine keeps the upper 16 bits: vertex light?), f32be x, y, z
  'POLY' u32be n*96   : the size field says 96 per polygon, but each record is
                        88 bytes and the next chunk follows after n*88 bytes
  'TXPG' u32be n*32   : texture names, 32-byte NUL-padded slots (absent if nTex == 0;
                        bytes after the first NUL are leftover garbage)

Polygon record (88 bytes), field meanings from the loader (n2_arc 0x42cfe0):
  +0  u16be flags (0x0201 cleared on load; 0x0100 and 0x0800 change shading, see docs)
  +2  u16be corner count (3..12, usually 3/4; quads are split by the engine)
  +4  u16be flat colour (RGB565, same meaning as in .LVL faces)
  +6  u16be texture index into TXPG
  +8  i16be a = light offset, +10 i16be b = light scale, engine divides by 255
      (in .LVL faces a is the scale and b the offset)
  +12 4 bytes unused
  +16 corner[12]: u16be vertex index, i16be u, i16be v; uv = (value + 8) / 4096 in the
      engine (the +8 half-texel offset is left out here)

Layout confirmed on all 656 OIF files of the game and cross-checked with
Krom's MBTR OIF->LWO converter (github.com/Kromster80/wr_toolkit).
Mercedes-Benz Truck Racing uses the same record layout.
"""
import struct
from dataclasses import dataclass

import numpy as np

VRTX = np.dtype([('light', '>u2'), ('unk', '>u2'), ('pos', '>f4', 3)])
POLY = np.dtype([('flags', '>u2'), ('nverts', '>u2'),
                 ('color', '>u2'), ('tex', '>u2'),
                 ('a', '>i2'), ('b', '>i2'), ('pad', '>u2', 2),
                 ('corner', [('v', '>u2'), ('u', '>i2'), ('t', '>i2')], 12)])
assert VRTX.itemsize == 16 and POLY.itemsize == 88


@dataclass
class Mesh:
    version: int
    verts: np.ndarray
    polys: np.ndarray
    textures: list

    def uv(self):
        c = self.polys['corner']
        return c['u'] / 4096.0, c['t'] / 4096.0


def _chunk(buf, off, want):
    cid = buf[off:off + 4]
    if cid != want:
        raise ValueError(f'expected {want!r} at {off}, got {cid!r}')
    return off + 8, struct.unpack_from('>I', buf, off + 4)[0]


def parse(buf):
    if buf[:4] != b'FORM' or buf[8:12] != b'3DOB':
        raise ValueError('not an OIF (FORM 3DOB) file')
    h0, _ = _chunk(buf, 12, b'HEAD')
    version, nv, npoly, ntex = struct.unpack_from('>4H', buf, h0)
    v0, vs = _chunk(buf, h0 + 8, b'VRTX')
    if vs != nv * 16:
        raise ValueError('VRTX size does not match HEAD')
    p0, _ = _chunk(buf, v0 + vs, b'POLY')
    verts = np.frombuffer(buf, VRTX, nv, v0)
    polys = np.frombuffer(buf, POLY, npoly, p0)
    names = []
    off = p0 + npoly * 88
    if ntex:
        t0, _ = _chunk(buf, off, b'TXPG')
        for i in range(ntex):
            s = buf[t0 + 32 * i: t0 + 32 * i + 32]
            names.append(s.split(b'\0', 1)[0].decode('latin-1'))
    return Mesh(version, verts, polys, names)
