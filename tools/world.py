# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Build the engine memory the physics step reads, from the game files.

The physics port (physics.py) reads engine memory through addresses of the original
n2_arc.exe. This module fills a memory image the same way the loader does, so the step
can run without the game: the exe sections give the static data, the track SYN gives
the level tables. Each function names the engine routine it follows.

The mirror flag 0x4b2d98 negates X and flips the faces.
"""
import math
import struct

import numpy as np

import lvl
import physics as ph
import synlib
import x86emu as E

# globals written by the level loader 0x42ec60
G_NVERTS, G_NFACES, G_NROAD, G_NOBJ = 0x4b2db8, 0x4b2de0, 0x4b2e70, 0x4b2f9c
G_VERTS, G_FACES, G_ROAD, G_OBJS = 0x4b2dd0, 0x4b2d90, 0x4b2fb0, 0x4b2e6c
G_LANES, G_LANES_LEN = 0x4b2da8, 0x4b2dd8
G_LAP = 0x4af530                # lap length (closing point's distance)
G_SURF = 0x4d4050               # surface table, 24 bytes per texture handle, 64 entries
TEX_NAMES, TEX_COUNT = 0x4e1e38, 0x533c28   # texture registry: 32-byte names
ROAD_SIZE, FACE_SIZE, VERT_SIZE, OBJ_SIZE = 0x68, 0x4c, 20, 0x38
HEAP = 0x20000000               # where this builder puts its allocations


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


class World:
    """Exe image plus a bump allocator for the heap tables."""

    def __init__(self, exe):
        self.mem, _ = E.load_exe(exe)
        self.m = ph.Mem(self.mem)
        self.top = HEAP

    def alloc(self, n):
        a = self.top
        self.mem.map_fast(a, bytes((n + 0xfff) & ~0xfff))
        self.top = (a + n + 0x1000 + 0xfff) & ~0xfff    # keep a guard gap
        return a


def _mirror_flags(m):
    """(mirrored, mirrored xor reversed)"""
    a, b = m.u32(0x4b2d98) != 0, m.u32(0x4b2dcc) != 0
    return a, a != b


def load_level(w, syn, level):
    """0x42ec60 (LVL part) + 0x430cc0 (vertex road cells, lane lists)."""
    L = lvl.parse(syn.get(level + '.LVL'))
    m = w.m
    mirror, swapped = _mirror_flags(m)
    nv, nf, nr, no = (int(x) for x in L.header[:4])
    for g, v in ((G_NVERTS, nv), (G_NFACES, nf), (G_NROAD, nr), (G_NOBJ, no)):
        m.put_u32(g, v)

    # vertices: x, y, z, light / 256, u16 road point, u16 lane (filled below)
    va = w.alloc(VERT_SIZE * nv)
    vb = np.zeros(nv, [('pos', '<f4', 3), ('light', '<f4'), ('seg', '<u2'), ('lane', '<u2')])
    vb['pos'] = L.verts['pos']
    if mirror:
        vb['pos'][:, 0] = -vb['pos'][:, 0]
    vb['light'] = (L.verts['light'].astype(np.float64) / 256.0).astype(np.float32)
    m.put_u32(G_VERTS, va)

    # faces 0x42f09c: flags & ~3, tex, nverts, colour, a / 255, b / 255, normal,
    # 4 corners (u32 vertex, f32 (u + 8) / 4096, f32 (v + 8) / 4096)
    fa = w.alloc(FACE_SIZE * nf)
    fb = np.zeros(nf, [('flags', '<u2'), ('tex', '<u2'), ('nverts', '<u2'), ('color', '<u2'),
                       ('a', '<f4'), ('b', '<f4'), ('normal', '<f4', 3),
                       ('corner', [('v', '<u4'), ('u', '<f4'), ('t', '<f4')], 4)])
    F = L.faces
    fb['flags'] = F['flags'] & 0xfffc
    fb['tex'] = F['tex']
    fb['nverts'] = F['nverts']
    fb['color'] = F['color']
    fb['a'] = (F['a'].astype(np.float64) / 255.0).astype(np.float32)
    fb['b'] = (F['b'].astype(np.float64) / 255.0).astype(np.float32)
    fb['normal'] = F['normal']
    c = F['corner']
    fb['corner']['v'] = c['v']
    fb['corner']['u'] = ((c['u'].astype(np.float64) + 8.0) / 4096.0).astype(np.float32)
    fb['corner']['t'] = ((c['t'].astype(np.float64) + 8.0) / 4096.0).astype(np.float32)
    if mirror:                              # 0x42f126, 0x42f1a0: normal, corners in reverse order
        fb['normal'][:, 0] = -fb['normal'][:, 0]
        cs = fb['corner'].copy()
        four = fb['nverts'] == 4
        fb['corner'][four] = cs[four][:, ::-1]
        fb['corner'][~four, :3] = cs[~four][:, 2::-1]
        fb['corner'][~four, 3] = 0
    w.mem.write(fa, fb.tobytes())
    m.put_u32(G_FACES, fa)

    # road points 0x42f2ec; one extra point closes the loop
    ra = w.alloc(ROAD_SIZE * (nr + 1))
    rb = np.zeros(nr + 1, [('pos', '<f4', 3), ('mat', '<f4', 9), ('dist', '<f4'), ('line', '<f4'),
                           ('vis', '<u2', 5), ('pad', '<u2'), ('radius', '<f4'), ('speed', '<f4'),
                           ('curve', '<i2'), ('pad2', '<u2'), ('lanes', '<u4', 5),
                           ('shadow', '<u2'), ('pad3', '<u2')])
    assert rb.dtype.itemsize == ROAD_SIZE
    R = L.road
    rb['pos'][:nr] = R['pos']
    rb['mat'][:nr] = R['mat']
    rb['dist'][:nr] = R['dist']
    rb['line'][:nr] = R['line']
    if mirror:                              # 0x42f303, 0x42eb80: forward is mirrored, right stays right
        rb['pos'][:nr, 0] = -rb['pos'][:nr, 0]
        a = np.array(R['mat'], np.float64)
        t = rb['mat'][:nr]
        for k in (2, 3, 6):
            t[:, k] = -t[:, k]
        t[:, 1] = (a[:, 3] * a[:, 8] - a[:, 5] * a[:, 6]).astype(np.float32)
        t[:, 4] = (a[:, 0] * a[:, 8] - a[:, 2] * a[:, 6]).astype(np.float32)
        t[:, 7] = (a[:, 2] * a[:, 3] - a[:, 0] * a[:, 5]).astype(np.float32)
    if swapped:
        rb['line'][:nr] = -rb['line'][:nr]
    rb['vis'][:nr] = R['vis']
    sp = R['speed_max'].astype(np.float32)
    rb['speed'][:nr] = np.where(sp == 0.0, np.float32(1000.0), sp)
    rb['curve'][:nr] = R['curve']
    rb[nr] = rb[0]
    p0, pl = rb['pos'][0], rb['pos'][nr - 1]
    d = [f32(float(pl[k]) - float(p0[k])) for k in range(3)]
    lap = f32(float(np.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])) + float(rb['dist'][nr - 1]))
    rb['dist'][nr] = lap
    m.put_f32(G_LAP, lap)
    if L.road_shadow is not None:           # 0x42f788
        rb['shadow'][:nr] = L.road_shadow
        rb['shadow'][nr] = rb['shadow'][0]
    w.mem.write(ra, rb.tobytes())
    m.put_u32(G_ROAD, ra)

    # objects 0x42f5f6: the two u16 fields swap (runtime +0x34 = OBI index)
    oa = w.alloc(OBJ_SIZE * no)
    ob = np.array(L.objects).copy()
    raw = ob.view('<u2').reshape(no, 28)
    raw[:, [26, 27]] = raw[:, [27, 26]]
    if mirror:                              # only the place, not the rotation (0x42f60d)
        raw[:, 1] ^= 0x8000
    w.mem.write(oa, ob.tobytes())
    m.put_u32(G_OBJS, oa)

    road_radius(w)
    _road_cells(w, vb, va, nv)
    _lane_lists(w, ra, nr, fb, vb)
    return L


def road_radius(w):
    """0x430f50: per road point the curve value +0x44 the driver AI's speed limit uses:
    the racing line (+0x34 along the point's lateral axis, in x/z) through the points
    2 back (A), here (B) and 2 ahead (C); the normals of AB and BC, each 1/10 of the
    segment length long, set off at A and C, intersect at distances t1, t2 (in normal
    lengths); +0x44 = sqrt(clamp((t1 + t2) / 4 - 3, 1, 60000)), -1 when the normals
    are parallel. Points 0 and n - 1 get -1."""
    m = w.m
    n, base = m.i32(G_NROAD), m.u32(G_ROAD)
    F = m.f32

    def line(i):
        r = base + ROAD_SIZE * i
        k = F(r + 0x34)
        return f32(F(r + 0xc) * k + F(r)), f32(F(r + 0x24) * k + F(r + 8))
    for j in range(n):
        a, c = j - 2, j + 2
        if a < 0:
            a += n
        if c >= n:
            c -= n
        Ax, Az = line(a)
        Bx, Bz = line(j)
        Cx, Cz = line(c)
        U, V = f32(Bz - Az), f32(-(Bx - Ax))
        ln = f32(math.sqrt(U * U + V * V) / 10.0)
        P, Q = f32(ph._div(U, ln)), f32(ph._div(V, ln))
        U2, V2 = f32(Cz - Bz), f32(-(Cx - Bx))
        ln2 = f32(math.sqrt(U2 * U2 + V2 * V2) / 10.0)
        A1x, A1z = f32(P + Ax), f32(Q + Az)
        C1x, C1z = f32(ph._div(U2, ln2) + Cx), f32(ph._div(V2, ln2) + Cz)
        DAx, DAz = f32(A1x - Ax), f32(A1z - Az)
        DCx, DCz = f32(Cx - C1x), f32(Cz - C1z)
        den = f32(DCz * DAx - DCx * DAz)
        if den == 0.0 or den != den:
            r = -1.0
        else:
            EX, EZ = f32(Cx - Ax), f32(Cz - Az)
            t1 = f32(ph._div(EX * DCz - EZ * DCx, den))
            if not t1 >= 0.0:
                t1 = f32(-t1)
            t2 = f32(ph._div(EZ * DAx - EX * DAz, den))
            if not t2 >= 0.0:
                t2 = f32(-t2)
            r = f32(f32((t2 + t1) * 0.25) - 3.0)
            if not r >= 1.0:
                r = 1.0
            if r > 60000.0:
                r = 60000.0
            r = f32(math.sqrt(r))
        m.put_f32(base + ROAD_SIZE * j + 0x44, r)
    m.put_f32(base + 0x44, -1.0)
    m.put_f32(base + ROAD_SIZE * (n - 1) + 0x44, -1.0)


def _road_cells(w, vb, va, nv):
    """0x430cc0 first loop: road point (0x4169d0, hinted by the previous vertex) and lane (0x4165e0)."""
    env = ph.Env(mem=w.m)
    w.mem.write(va, vb.tobytes())          # road_segment reads only the road table
    hint = 0
    for i in range(nv):
        x, y, z = (float(v) for v in vb['pos'][i])
        hint = ph.road_segment(env, x, y, z, hint)
        vb['seg'][i] = hint & 0xffff
        vb['lane'][i] = ph.road_lane(env, x, y, z, hint) & 0xffff
    w.mem.write(va, vb.tobytes())


def _lane_lists(w, ra, nr, fb, vb, skip_tex=None):
    """0x430cc0: per road point and lane (0..4) a list (u16 count, u16 faces) of the faces in
    the point's draw range whose vertices span this point and lane. Faces with the CAUSTIC
    texture are left out (skip_tex = its handle, -1 = none)."""
    if skip_tex is None:
        skip_tex = texture_handle(w, 'CAUSTIC')
    seg = vb['seg'].astype(np.int64)
    lane = vb['lane'].astype(np.int16).astype(np.int64)
    out = bytearray()
    ptrs = np.zeros((nr, 5), np.uint32)
    base = w.alloc(1000000)
    # per face: lane range and road point range (wrapped near the start, see below)
    for i in range(nr):
        rec = ra + ROAD_SIZE * i
        first, last = w.m.u16(rec + 0x3c), w.m.u16(rec + 0x3e)
        for ln in range(5):
            ptrs[i, ln] = base + len(out)
            pos = len(out)
            out += b'\0\0'
            cnt = 0
            for fi in range(first, last + 1):
                if np.int16(fb['tex'][fi]) == skip_tex:
                    continue
                nvf = int(np.int16(fb['nverts'][fi]))
                lo_l, hi_l, lo_s, hi_s = 100000, -100000, 100000, -100000
                for k in range(max(nvf, 0)):
                    v = int(fb['corner']['v'][fi][k]) & 0xffff
                    s, l_ = int(np.int16(seg[v])), int(np.int16(lane[v]))
                    if i > nr - (nr >> 2) and s < (nr >> 2):
                        s += nr
                    hi_l, lo_l = max(hi_l, l_), min(lo_l, l_)
                    hi_s, lo_s = max(hi_s, s), min(lo_s, s)
                if lo_l <= ln <= hi_l and lo_s <= i <= hi_s:
                    cnt += 1
                    out += struct.pack('<H', fi)
            struct.pack_into('<H', out, pos, cnt)
        if len(out) > 500000:
            break
    w.mem.write(base, bytes(out))
    for i in range(nr):
        w.mem.write(ra + ROAD_SIZE * i + 0x50, ptrs[i].tobytes())
    w.m.put_u32(G_LANES, base)
    w.m.put_u32(G_LANES_LEN, len(out) & ~1)


def set_textures(w, names):
    """Texture registry (0x4e1e38, 32-byte names): the track's TXI list first."""
    for i, n in enumerate(names):
        w.mem.write(TEX_NAMES + 32 * i, n.upper().encode('latin1')[:31].ljust(32, b'\0'))
    w.m.put_u32(TEX_COUNT, len(names))


def texture_handle(w, name):
    """0x455ba0: last 8 characters, upper case, matched against the registry; -1 = none."""
    key = name[-8:].upper().encode('latin1') if len(name) > 8 else name.upper().encode('latin1')
    for i in range(w.m.i32(TEX_COUNT)):
        if bytes(w.mem.read(TEX_NAMES + 32 * i, 32)).split(b'\0')[0] == key:
            return i
    return -1


def parse_float(tok):
    """0x42ea30: the engine's own decimal parser (f32 steps, digits and one '.')."""
    neg = tok[:1] == '-'
    v, div = 0.0, 0.0
    for ch in tok[1 if neg else 0:]:
        if ch == '.':
            div = 1.0
        elif '0' <= ch <= '9':
            d = ord(ch) - 48
            if div == 0.0:
                v = f32(f32(v * 10.0) + d)
            else:
                div = f32(div * 10.0)
                v = f32(d / div + v)
    return f32(-v) if neg else v


def text_lines(text):
    """0x42eb20: lines end at CR (a following LF is skipped), '"' is dropped, empty and
    ';' lines are skipped; a last line without CR is never returned."""
    out, cur, i = [], [], 0
    while i < len(text) and text[i] != '\0':
        ch = text[i]
        i += 1
        if ch == '\r':
            if i < len(text) and text[i] == '\n':
                i += 1
            line = ''.join(cur)
            cur = []
            if line and line[0] != ';':
                out.append(line)
        elif ch != '"':
            cur.append(ch)
    return out


def load_surfaces(w, text, wet=False):
    """0x430071: defaults (0, 6, 2.2, 0, 1, 0) for 64 handles, then TXExtra.txt lines
    'name,v0..v5' (';' comments, '"' dropped); a missing value keeps the default.
    With rain or snow (0x485724 set), every entry gets v0 = 0, v1 = 12, v2 = 0."""
    dflt = struct.pack('<6f', 0.0, 6.0, f32(2.2), 0.0, 1.0, 0.0)
    for t in range(64):
        w.mem.write(G_SURF + 24 * t, dflt)
    for line in text_lines(text):
        tok = line.split(',')
        h = texture_handle(w, tok[0])
        if h < 0:
            continue
        for k, t in enumerate(tok[1:7]):
            if t == '' and k == len(tok) - 2:     # 0x42e9a0: empty token at the line end
                break
            w.m.put_f32(G_SURF + 24 * h + 4 * k, parse_float(t))
    if wet:
        for t in range(64):
            w.mem.write(G_SURF + 24 * t, struct.pack('<3f', 0.0, 12.0, 0.0))


TEX_TABLE, TEX_ENTRY = 0x534330, 52   # +8 u16 width, +0xa height, +0xe format, +0x14 texels
PALETTES = 0x52bc20                   # 256 x u16 RGB555 per texture handle (8-bit textures)


def load_textures_8bit(w, syn, names, only=None):
    """8-bit (256col) textures as the step's texel lookup 0x411c30 needs them: format 2,
    rows top-down (the TGAs are stored bottom-up), colour map packed to RGB555."""
    entries = {e.name.upper(): e.name for e in syn.entries}
    for t, n in enumerate(names):
        key = n.upper() + '.TGA'
        if key not in entries or (only is not None and n.upper() not in only):
            continue
        b = syn.get(entries[key])
        idl, _cmt, it, _cmo, cml, cms, _xo, _yo, wd, ht, bpp, _desc = struct.unpack('<BBBHHBHHHHBB', b[:18])
        if it != 1 or bpp != 8 or cms != 24:
            raise ValueError(f'{key}: not an 8-bit colour-mapped TGA')
        cm = np.frombuffer(b, np.uint8, cml * 3, 18 + idl).reshape(cml, 3).astype(np.uint16)
        pal = ((cm[:, 2] >> 3) << 10) | ((cm[:, 1] >> 3) << 5) | (cm[:, 0] >> 3)
        w.mem.write(PALETTES + 512 * t, pal.astype('<u2').tobytes()[:512].ljust(512, b'\0'))
        off = 18 + idl + cml * 3
        data = w.alloc(wd * ht)
        px = np.frombuffer(b, np.uint8, wd * ht, off).reshape(ht, wd)
        w.mem.write(data, px[::-1].tobytes())
        e = TEX_TABLE + TEX_ENTRY * t
        w.mem.write(e + 8, struct.pack('<HHHH', wd, ht, 0, 2))
        w.m.put_u32(e + 0x14, data)


MESHES, MESH_SIZE = 0x4af548, 28   # +0 nverts, +4 npolys, +8 radius, +0xc max x,
                                    # +0x10 verts, +0x14 polys, +0x18 '%' flag, +0x1a '&' flag
MESH_VERT, MESH_POLY = 36, 0x4c     # +0 light, +4 x y z, +0x10 normal, +0x20 1.0 / polygon as faces
G_CHROME_ON, G_CAR_PAINT = 0x4b2dbc, 0x499170


def _fdiv(a, b):
    """x87 division with masked exceptions: x / 0 = +-inf, 0 / 0 = nan."""
    if b == 0.0:
        if a != a:
            return a
        if a == 0.0:
            return -math.nan                # x87 'real indefinite' (sign bit set)
        return math.copysign(math.inf, a) * math.copysign(1.0, b)
    return a / b


def _planar_split(V, c0, c1, c2, c3):
    """0x42cce0: True when corner 2 lies off the plane of corners 0, 1, 3 by more than
    0.002 x the shorter of the edges 0-1 and 0-3 (the quad is then split in two)."""
    p = V[c0]
    e1 = [f32(V[c1][k] - p[k]) for k in range(3)]
    e3 = [f32(V[c3][k] - p[k]) for k in range(3)]
    l1 = f32(np.sqrt((e1[0] * e1[0] + e1[1] * e1[1]) + e1[2] * e1[2]))
    l3 = f32(np.sqrt((e3[0] * e3[0] + e3[1] * e3[1]) + e3[2] * e3[2]))
    eps = f32((l3 if l1 >= l3 else l1) * 0.002)
    nx = f32(e3[2] * e1[1] - e3[1] * e1[2])
    ny = f32(e3[0] * e1[2] - e3[2] * e1[0])
    nz = f32(e3[1] * e1[0] - e3[0] * e1[1])
    ln = f32(np.sqrt((nx * nx + ny * ny) + nz * nz))
    e2 = [f32(V[c2][k] - p[k]) for k in range(3)]
    d = f32((_fdiv(nx, ln) * e2[0] + _fdiv(ny, ln) * e2[1]) + _fdiv(nz, ln) * e2[2])
    return abs(d) > eps


def texture_add(w, name):
    """0x455c20 (registry part): handle of name, appended when new (at most 64)."""
    h = texture_handle(w, name)
    if h >= 0:
        return h
    n = w.m.i32(TEX_COUNT)
    if n == 64:
        return -1
    key = (name[-8:] if len(name) > 8 else name).upper()
    w.mem.write(TEX_NAMES + 32 * n, key.encode('latin1').ljust(32, b'\0'))
    w.m.put_u32(TEX_COUNT, n + 1)
    return n


def load_mesh(w, buf, name, t, flip=False, paint=None):
    """0x42cfe0: OIF mesh of type t. name may start with '%' or '&' (flags +0x18 / +0x1a).
    flip mirrors x for '&' meshes (the engine: reversed xor mirrored track).
    paint = (texture name, replacement) for car paint (arg 5 of the engine routine)."""
    import oif
    mesh = oif.parse(buf)
    e = MESHES + MESH_SIZE * t
    pct, amp = name[:1] == '%', name[:1] == '&'
    flip = flip and amp
    chrome_on = w.m.u32(G_CHROME_ON)
    nv = len(mesh.verts)
    V, r, mx, miny = [], 0.0, 0.0, 0.0
    vb = np.zeros(nv, [('light', '<i2'), ('pad', '<u2'), ('pos', '<f4', 3), ('n', '<f4', 3),
                       ('z0', '<f4'), ('one', '<f4')])
    for i, (lt, _u, pos) in enumerate(mesh.verts.tolist()):
        x, y, z = (float(np.float32(c)) for c in pos)
        if flip:
            x = -x
        miny = min(miny, y)
        if x > mx:
            mx = x
        d = f32(float(np.sqrt((x * x + y * y) + z * z)))
        if d > r:
            r = d
        vb[i] = (np.int16(np.uint16(lt)), 0, (x, y, z), (0, 0, 0), 0.0, 1.0)
        V.append((x, y, z))
    recs = []                             # [flags, nverts, tex, color, a, b, corners]
    for P in mesh.polys:
        fl = int(P['flags'])
        fl = (fl | 0x80) if (pct and not chrome_on and fl & 0x100) else (fl & ~0x80)
        fl &= 0xfdfe
        n = min(int(np.int16(np.uint16(P['nverts']))), 10)
        a = f32(float(P['a']) / 255.0)
        b = f32(float(P['b']) / 255.0)
        if fl & 0x800 and chrome_on:
            a, b = 1.0, 0.0
        elif pct:
            a = 0.0
        cs = [(int(c['v']), f32((float(c['u']) + 8.0) / 4096.0), f32((float(c['t']) + 8.0) / 4096.0))
              for c in P['corner'][:n]]
        if flip:
            cs = cs[::-1]
        base = [fl, n, int(P['tex']), int(P['color']), a, b]
        if n < 4:
            recs.append(base + [cs])
            continue
        # quad from corners 0-3, then a fan of quads / triangles around corner 0
        first = base[:]
        first[1] = 4
        if _planar_split(V, cs[0][0], cs[1][0], cs[2][0], cs[3][0]):
            first[1] = 3
            recs.append(first + [cs[:3]])
            recs.append(first + [[cs[0], cs[2], cs[3]]])
        else:
            recs.append(first + [cs[:4]])
        k, rem = 3, n - 4
        while rem > 0:
            r_ = base[:]
            if rem < 2:
                r_[1] = 3
                recs.append(r_ + [[cs[0], cs[k], cs[k + 1]]])
                k, rem = k + 1, rem - 1
                continue
            q = [cs[0], cs[k], cs[k + 1], cs[k + 2]]
            k, rem = k + 2, rem - 2
            r_[1] = 4
            if _planar_split(V, q[0][0], q[1][0], q[2][0], q[3][0]):
                r_[1] = 3
                recs.append(r_ + [q[:3]])
                recs.append(r_ + [[q[0], q[2], q[3]]])
            else:
                recs.append(r_ + [q])
    # TXPG: texture index -> registry handle; CHROME -> -2
    handles = []
    for tn in mesh.textures:
        u = tn.upper()
        if u == 'CHROME':
            handles.append(-2)
            continue
        if paint and u == paint[0].upper():
            u = paint[1]
        handles.append(texture_add(w, u))
    car_paint = w.m.u32(G_CAR_PAINT)
    pb = bytearray(MESH_POLY * len(recs))
    for i, (fl, n, tex, col, a, b, cs) in enumerate(recs):
        if mesh.textures:
            fl &= 0xffbb
            if fl & 0x30:
                h = handles[int(np.int16(np.uint16(tex)))] if int(np.int16(np.uint16(tex))) < len(handles) else -1
                if h >= 0:
                    tex = h
                elif h == -2:
                    if car_paint:
                        fl, a, b, col, tex = 0x780, f32(0.3), f32(0.2), 0x987, 0xffff
                    else:
                        fl, a, b, col, tex = 0x380, 0.0, 1.0, 0x987, 0xffff
                else:
                    fl &= ~0x30
        o = MESH_POLY * i
        struct.pack_into('<HhHHff', pb, o, fl & 0xffff, n, tex & 0xffff, col & 0xffff, a, b)
        for j, (v, u, tt) in enumerate(cs[:4]):
            struct.pack_into('<HHff', pb, o + 0x1c + 12 * j, v, 0, u, tt)
    va = w.alloc(MESH_VERT * nv)
    pa = w.alloc(len(pb))
    w.mem.write(va, vb.tobytes())
    w.mem.write(pa, bytes(pb))
    w.mem.write(e, struct.pack('<IIffII', nv, len(recs), r, mx, va, pa))
    w.mem.write(e + 0x18, struct.pack('<HH', int(pct), int(amp)))
    ph.mesh_normals(ph.Env(mem=w.m), va, nv, pa, len(recs))


def load_object_types(w, syn, names, first=0, flip=False):
    """OBI list -> mesh types first, first + 1, ... (names with '%' / '&' prefix)."""
    entries = {e.name.upper(): e.name for e in syn.entries}
    for k, n in enumerate(names):
        base = n[1:] if n[:1] in '%&' else n
        key = base.upper() + '.OIF'
        if key in entries:
            load_mesh(w, syn.get(entries[key]), n, first + k, flip)


PIT_EDGES = (0x4b2d9c, 0x4b2da0, 0x4b2da4)        # repair area left edge, AI pit lane (0 = none), right edge
PIT_MARKS = (0x4b2d50, 0x4b2d58, 0x4b2d5c, 0x4b2d60, 0x4b2d64, 0x4b2d68)   # entry start/end, repair start/end, exit start/end


def load_pits(w, text):
    """0x43033b: the level text's #TANK section (pit lane). Line 1: the lane's
    repair area's left edge, the lane computer cars use, the right edge (across the road);
    line 2: six marks along the lap (entry start/end, repair area start/end, exit
    start/end). 0x4b2da0 = 0 (no pit lane) otherwise."""
    w.m.put_f32(PIT_EDGES[1], 0.0)
    lines = text_lines(text)
    if '#TANK' not in lines:
        return
    i = lines.index('#TANK') + 1
    for addrs in (PIT_EDGES, PIT_MARKS):
        tok = lines[i].split(',')
        flip = addrs is PIT_EDGES and _mirror_flags(w.m)[0]         # negated and the other way round
        for a, t in zip(addrs[::-1] if flip else addrs, tok):
            w.m.put_f32(a, parse_float(t))
            if flip:
                w.m.put_u32(a, w.m.u32(a) ^ 0x80000000)
        i += 1


def load_tunnels(w, text):
    """0x4302c9: the level text's #TUNN section, one 'from,to' pair per line, marks road
    points from..to-1 with the word +0x66 = 1 (the renderer's tunnel test, and the driver
    AI does not overtake there). The engine stops at to < from or at the next '#' line."""
    lines = text_lines(text)
    try:
        i = lines.index('#TUNN') + 1
    except ValueError:
        return
    road = w.m.u32(G_ROAD)
    while i < len(lines) and lines[i][:1] != '#':
        tok = lines[i].split(',')
        a, b = ph._ftol(parse_float(tok[0])), ph._ftol(parse_float(tok[1]))
        if b < a:
            return
        for k in range(a, b):
            w.mem.write(road + 104 * k + 0x66, struct.pack('<H', 1))
        i += 1


G_CONDITIONS = 0x4b2fb4         # race conditions (options block +0x1c, copied by the set-up)
G_PRECIP = 0x485724             # 1 rain, 2 snow
G_FOG_DENSITY = 0x4e1790        # f32
# 0x42ec97..0x42ed29, per condition 0 day .. 6 morning: (0x4b2dbc, 0x485724, 0x485688, 0x499158, fog bits)
_CONDITIONS = ((0, 0, 0, 0, None), (1, 0, 0, 0, None), (0, 1, 1, 0, 0x391d4952), (0, 2, 1, 0, 0x39d1b717),
               (0, 0, 1, 0, 0x3a51b717), (0, 0, 0, 1, None), (0, 0, 1, 1, 0x3951b717))


def level_conditions(m):
    """0x42ec83..0x42ed29 of the level load: the night / precipitation / fog / dusk flags
    (0x4b2dbc, 0x485724, 0x485688, 0x499158) cleared, then set for the race conditions
    (0 day, 1 night, 2 rain, 3 snow, 4 fog, 5 evening, 6 morning) with the fog density
    0x4e1790 where the original sets it (out of range: nothing set)."""
    for g in (0x4b2dbc, 0x485688, G_PRECIP, 0x499158):
        m.put_u32(g, 0)
    c = m.u32(G_CONDITIONS)
    if c > 6:
        return
    night, precip, fog, dusk, density = _CONDITIONS[c]
    m.put_u32(0x4b2dbc, night) if night else None
    m.put_u32(G_PRECIP, precip) if precip else None
    m.put_u32(0x485688, fog) if fog else None
    m.put_u32(0x499158, dusk) if dusk else None
    if density is not None:
        m.put_u32(G_FOG_DENSITY, density)


def build_track(exe, root, track, level, w=None):
    """Engine track memory for <root>/<track>/<track>.SYN, level e.g. 'austria1'
    (into w if given, e.g. after the race set-up)."""
    import os
    w = w or World(exe)
    syn = synlib.SynFile(os.path.join(root, track, track + '.SYN'))
    txi = lvl.parse_names(syn.get(level + '.TXI'))
    set_textures(w, txi)
    level_conditions(w.m)
    L = load_level(w, syn, level)
    names = {e.name.upper(): e.name for e in syn.entries}
    if (level + '.TXT').upper() in names:
        text = syn.get(names[(level + '.TXT').upper()]).decode('latin1')
        load_pits(w, text)
        load_tunnels(w, text)
    load_surfaces(w, syn.get('TXExtra.txt').decode('latin1'), wet=w.m.u32(G_PRECIP) != 0)
    shared = {'REIFEN'}                 # loaded from Div, not from the track (see docs/formats.md)
    load_textures_8bit(w, synlib.SynFile(os.path.join(root, track, 'Textures', '256col', '256col.SYN')),
                       txi, {n.upper() for n in txi} - shared)
    load_textures_8bit(w, synlib.SynFile(os.path.join(root, 'Div', 'Textures', '256col', '256col.SYN')),
                       txi, shared)
    obi = lvl.parse_names(syn.get(level + '.OBI'))
    load_object_types(w, synlib.SynFile(os.path.join(root, track, 'Objects', 'Objects.SYN')), obi, flip=_mirror_flags(w.m)[1])
    load_effect_objects(w, root, track, len(obi))
    return w, L


G_NEXT_TYPE = 0x4b2d54          # next free mesh type
G_SMALL_SHADOWS = 0x4e1ca8      # option: carshdw2 instead of car_shdw
# 0x42fa70..0x42ffc9: after the track's objects the level loader adds the sky ball (from
# the track) and the effect / item meshes from Div, each type index kept in a global
EFFECT_OBJECTS = [(0x4b2e68, None), (0x4b2fa0, 'oelfleck'), (0x4b2dc0, 'nagfleck'), (0x4b2dc8, 'shot'),
                  (0x4af534, 'rakete1'), (0x4af540, 'Mine1'), (0x4b2db0, 'Granate1'),
                  (0x4b2e74, 'Brutz'), (0x4b2ddc, 'Flame')]
G_SKYBALL, G_DIGITS, G_BCOLL = 0x4b2f98, 0x4b2fa8, 0x4b2dc4


def mark_paint(w, t, h):
    """0x40efd0: polygons of mesh type t with flag 0x100 that use texture h (or, h = -1,
    have no flag 0x20) get flag 0x200 (car paint / tinted)."""
    m = w.m
    e = MESHES + MESH_SIZE * t
    n, p = m.i32(e + 4), m.u32(e + 0x14)
    for k in range(n):
        a = p + MESH_POLY * k
        fl = m.u16(a)
        if fl & 0x100 and (m.i16(a + 4) == h or (not fl & 0x20 and h == -1)):
            w.mem.write(a, struct.pack('<H', fl | 0x200))


def load_effect_objects(w, root, track, first):
    """Sky ball and Div effect meshes from type `first` on (types and globals as the
    engine sets them); leaves the next free type in G_NEXT_TYPE for the cars."""
    m = w.m

    def one(g, name, *where):
        nonlocal t
        sub = name.lstrip('%&').split('\\')
        buf = game_file(root, *where, 'Objects', *sub[:-1], sub[-1] + '.OIF')
        if buf is None:
            raise FileNotFoundError(f'{where} {name}')
        if g:
            m.put_u32(g, t)
        load_mesh(w, buf, name, t)
        t += 1
    t = first
    one(G_SKYBALL, 'SkyBall', track)
    for g, name in EFFECT_OBJECTS:
        one(g, name or ('carshdw2' if m.u32(G_SMALL_SHADOWS) else 'car_shdw'), 'Div')
    m.put_u32(G_DIGITS, t)
    for i in range(1, 9):
        one(None, f'%Zahlen\\{i}', 'Div')
        mark_paint(w, t - 1, -1)
    one(G_BCOLL, 'bcoll', 'Div')
    m.put_u32(G_NEXT_TYPE, t)


CAR_TYPES, CAR_TYPE_SIZE, G_NCARTYPES = 0x4cbe08, 512, 0x4d3e08
# section -> (offset, kind) list; kind 'f' float, 's' string, 'i' ftol int, 'h' ftol i16
_CAR_SECTIONS = {
    'REIF': [(0x8c, 'f'), (0x90, 'f'), (0x94, 'f'), (0x98, 'f'), (0x9c, 'f'), (0xb0, 's'),
             (0xa0, 'f'), (0xa4, 'f'), (0xa8, 'f'), (0xac, 'f')],
    'GRIP': [(0x124, 'f'), (0x128, 'f'), (0x130, 'f'), (0x12c, 'f'), (0x134, 'f'), (0x138, 'f')],
    'LITS': [(0x1b8 + 4 * k, 'f') for k in range(6)],
    'BREM': [(0x1d0, 'f'), (0x1d4, 'f')],
    'SOUN': [(0x1d8, 'f')],
    'VCAM': [(0x1dc, 'f'), (0x1e0, 'f'), (0x1ec, 'f'), (0x1f0, 'f'), (0x1e4, 'f'), (0x1e8, 'f')],
    'KLAS': [(0x1f4, 'i')],
    'REFU': [(0x1fa, 'h'), (0x1f8, 'h'), (0x1fc, 'h')],
}


_syn_cache = {}


def game_file(root, *parts):
    """A game file as the engine's open (0x41e1c0) finds it: the plain file, else the
    entry of that name in the folder's own SYN (<dir>/<dir>.SYN). Names are case-blind."""
    import os
    d = root
    for p in parts[:-1]:
        hit = [x for x in os.listdir(d) if x.lower() == p.lower()] if os.path.isdir(d) else []
        if not hit:
            return None
        d = os.path.join(d, hit[0])
    name = parts[-1].lower()
    for x in os.listdir(d):
        if x.lower() == name and os.path.isfile(os.path.join(d, x)):
            with open(os.path.join(d, x), 'rb') as f:
                return f.read()
    syn = [x for x in os.listdir(d) if x.lower() == os.path.basename(d).lower() + '.syn']
    if not syn:
        return None
    sp = os.path.join(d, syn[0])
    if sp not in _syn_cache:
        _syn_cache[sp] = synlib.SynFile(sp)
    s = _syn_cache[sp]
    for e in s.entries:
        if e.name.lower() == name:
            return s.get(e.name)
    return None


class _Tokens:
    """0x42e9a0: comma-separated tokens of one line; False at the end."""

    def __init__(self, line):
        self.parts, self.i = line.split(','), 0

    def next(self):
        if self.i >= len(self.parts):
            return None
        t = self.parts[self.i]
        self.i += 1
        if t == '' and self.i == len(self.parts):
            return None
        return t


def _car_type(w, base, text):
    """One Autos/<car>/<car>.txt into the 512-byte car type at base (0x42e295..0x42e88f).
    Returns False where the engine gives up loading (bad line or unknown section)."""
    lines = text_lines(text)
    if not lines or lines[0][0] != '!':
        return False
    tk = _Tokens(lines[0][1:])
    for off in (0, 0xc):
        t = tk.next()
        if t is None:
            return False
        w.mem.write(base + off, t.encode('latin1') + b'\0')
    w.mem.write(base + 0x1f8, struct.pack('<hhh', 100, 10, 10))
    i = 1
    while i < len(lines):
        if lines[i][0] != '#':
            return False
        sec = lines[i][1:]
        if sec not in _CAR_SECTIONS and sec not in ('TEXT', 'NMKU', 'GETR'):
            return False
        if i + 1 >= len(lines):
            return True                      # header without value line: loop ends
        tk = _Tokens(lines[i + 1])
        i += 2
        m = w.m
        if sec == 'TEXT':                    # paint textures, up to 10, 12 bytes each
            n = 0
            m.put_u32(base + 0x13c, 0)
            while True:
                t = tk.next()
                if t is None:
                    break
                w.mem.write(base + 0x140 + 12 * n, t.encode('latin1') + b'\0')
                n += 1
                m.put_u32(base + 0x13c, n)
                if n >= 10:
                    break
            if n == 0:
                return False
        elif sec == 'NMKU':                  # torque curve, 16 values, zero-filled
            w.mem.write(base + 0xbc, bytes(64))
            for k in range(16):
                t = tk.next()
                if t is None:
                    break
                m.put_f32(base + 0xbc + 4 * k, parse_float(t))
        elif sec == 'GETR':                  # max rpm, gears (<= 6), gears + 2 ratios
            t = tk.next()
            if t is None:
                return False
            m.put_f32(base + 0x11c, parse_float(t))
            t = tk.next()
            if t is None:
                return False
            g = ph._ftol(parse_float(t))
            m.put_u32(base + 0x120, g & 0xffffffff)
            if g > 6:
                return False
            for k in range(g + 2):
                t = tk.next()
                if t is None:
                    return False
                m.put_f32(base + 0xfc + 4 * k, parse_float(t))
        else:
            for off, kind in _CAR_SECTIONS[sec]:
                t = tk.next()
                if t is None:
                    return False
                if kind == 'f':
                    m.put_f32(base + off, parse_float(t))
                elif kind == 's':
                    w.mem.write(base + off, t.encode('latin1') + b'\0')
                elif kind == 'i':
                    m.put_u32(base + off, ph._ftol(parse_float(t)) & 0xffffffff)
                else:
                    w.mem.write(base + off, struct.pack('<H', ph._ftol(parse_float(t)) & 0xffff))
    return True


def load_car_types(w, root, folders=None):
    """0x42e1bd: every folder in Autos (FindFirstFile order: '.', '..', then by name),
    at most 64, file Autos/<dir>/<dir>.txt. Returns the folder names by type index."""
    import os
    autos = os.path.join(root, 'Autos')
    if folders is None:
        folders = sorted((d for d in os.listdir(autos) if os.path.isdir(os.path.join(autos, d))),
                         key=lambda s: s.upper())
    names = []
    for d in folders:
        if len(names) >= 64:
            break
        data = game_file(root, 'Autos', d, d + '.txt')
        if data is None:
            continue
        base = CAR_TYPES + CAR_TYPE_SIZE * len(names)
        names.append(d)
        w.m.put_u32(G_NCARTYPES, len(names))
        if not _car_type(w, base, data.decode('latin1')):
            break
    return names
