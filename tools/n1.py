# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Readers for the data of N.I.C.E. 1 ("Have a N.I.C.E. day!", Synetic 1997).

Only for looking at the files; nothing of N.I.C.E. 1 is used by the game yet.
The formats are described in docs/formats.md, section "N.I.C.E. 1".

usage:
  n1.py check <nice1 folder>           read every .rda (LvlMaps, and Lvlmaps2 of the German TRACK PACK) and .TBO
                                       and check that each ends exactly
  n1.py obj <file.rda|file.TBO> <out.obj>  write the mesh as OBJ (keep it outside the repository)
"""
import glob
import os
import struct
import sys
from dataclasses import dataclass, field

CELL = 4096          # size of a grid cell of a track, in N1 units


@dataclass
class Mesh:
    verts: list                                  # (x, y, z)
    faces: list = field(default_factory=list)    # (flags, word2, normal, [(vertex, u, v), ...])


def read_mesh(d, o, cell_header):
    """A mesh as in .TBO (8-byte header) or a cell of an .rda (24-byte header)."""
    nv, nf = struct.unpack_from('<HH', d, o)
    vo = o + (24 if cell_header else 8)
    m = Mesh([struct.unpack_from('<3f', d, vo + 12 * i) for i in range(nv)])
    e = vo + 12 * nv
    for _ in range(nf):
        n, w2, flags = struct.unpack_from('<HHI', d, e)
        nrm = struct.unpack_from('<3f', d, e + 8)
        cs = [struct.unpack_from('<HHH', d, e + 20 + 8 * k) for k in range(n)]
        m.faces.append((flags, w2, nrm, cs))
        e += 20 + 8 * n
    return m, e


def read_tbo(path):
    d = open(path, 'rb').read()
    m, end = read_mesh(d, 0, False)
    return m, end == len(d)


@dataclass
class Track:
    road: list        # (x, y, z, flags) per road point
    pvs: list         # (cell x, cell z, [(dx, dz), ...]) per road point: cells to draw
    cells: dict       # (cell x, cell z) -> Mesh, vertices already in track space
    exact: bool


def read_rda(path):
    d = open(path, 'rb').read()
    n, nb = struct.unpack_from('<II', d, 0)
    road, pvs = [], []
    s = 8 + 16 * n
    for i in range(n):
        x, y, z, w = struct.unpack_from('<iiiI', d, 8 + 16 * i)
        road.append((x, y, z, w & 0xff))
        o = s + (w >> 8)
        c, cx, cz = struct.unpack_from('<Hhh', d, o)
        pvs.append((cx, cz, [struct.unpack_from('<bb', d, o + 6 + 2 * k) for k in range(c)]))
    p = s + nb                                   # hash table of the cells
    base = p + 4 * struct.unpack_from('<I', d, p)[0]
    cells, ends, exact = {}, {}, True
    for h in range(256):
        e = p + 8 * h
        for _ in range(struct.unpack_from('<I', d, p + 8 * h + 4)[0]):
            e += (struct.unpack_from('<I', d, e + 8)[0] + 2) * 4
            cx, cz, off = struct.unpack_from('<hhI', d, e)
            exact &= (cx + cz * 0x13d) & 0xff == h
            m, end = read_mesh(d, base + 2 * off, True)
            exact &= struct.unpack_from('<hh', d, base + 2 * off + 4) == (cx, cz)
            m.verts = [(x + cx * CELL, y, z + cz * CELL) for x, y, z in m.verts]
            cells[(cx, cz)] = m
            ends[base + 2 * off] = end
    starts = sorted(ends) + [len(d)]
    exact &= all(ends[a] == b for a, b in zip(starts, starts[1:]))
    exact &= all(0 <= c[0] < len(m.verts) for m in cells.values() for f in m.faces for c in f[3])
    return Track(road, pvs, cells, exact)


def write_obj(meshes, out):
    with open(out, 'w') as f:
        k = 1
        for m in meshes:
            for v in m.verts:
                f.write('v %.3f %.3f %.3f\n' % v)
            for fl, w2, nrm, cs in m.faces:
                f.write('f ' + ' '.join(str(k + c[0]) for c in cs) + '\n')
            k += len(m.verts)


def main(argv):
    if len(argv) == 2 and argv[0] == 'check':
        for sub in ('LvlMaps', 'Lvlmaps2'):                 # glob ignores case on Windows only: list the folder
            d = next((os.path.join(argv[1], e) for e in os.listdir(argv[1]) if e.lower() == sub.lower()), None)
            for p in sorted(glob.glob(os.path.join(d, '*.[rR][dD][aA]')) if d else [], key=lambda s: int(''.join(c for c in os.path.basename(s) if c.isdigit()) or 0)):
                t = read_rda(p)
                nf = sum(len(m.faces) for m in t.cells.values())
                print(f'{sub:8s} {os.path.basename(p):12s} road points {len(t.road):4d}  cells {len(t.cells):5d}  faces {nf:6d}  exact {t.exact}')
        for p in sorted(glob.glob(os.path.join(argv[1], 'Objects', '*.TBO'))):
            m, ok = read_tbo(p)
            print(f'{os.path.basename(p):20s} vertices {len(m.verts):4d}  faces {len(m.faces):4d}  exact {ok}')
    elif len(argv) == 3 and argv[0] == 'obj':
        if argv[1].lower().endswith('.rda'):
            write_obj(read_rda(argv[1]).cells.values(), argv[2])
        else:
            write_obj([read_tbo(argv[1])[0]], argv[2])
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
