# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Export a N.I.C.E. 2 track from the unpacked game data.

usage:
  track_export.py <unpacked_root> <TrackDir> <level> <outdir> [--png-size N]

  unpacked_root  folder written by `synunpack.py tree`
  TrackDir       e.g. Austria   (folder that held <TrackDir>.SYN)
  level          e.g. austria1  (entry name without extension)

Writes into outdir (keep it outside the repository, it is game data):
  <level>.obj / <level>.mtl / tex/*.png   textured mesh (Y up, as in the game), baked light as vertex colours
  <level>_top.png                         top-down render
  <level>_road.json                       road centre line + object placements
"""
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lvl  # noqa: E402
import oif  # noqa: E402

SHARED_DIR = 'Div'   # engine falls back to Div\Textures for REIFEN etc.


def load_rgba(path):
    """Texture as RGBA with the DirectX colour key applied: pure black = transparent."""
    im = Image.open(path).convert('RGBA')
    a = np.array(im)
    key = (a[..., 0] == 0) & (a[..., 1] == 0) & (a[..., 2] == 0)
    if key.any() and (a[..., 3] == 255).all():
        a[key, 3] = 0
    return Image.fromarray(a)


def find_texture(root, track, name):
    for d in (track, SHARED_DIR):
        tdir = os.path.join(root, d, 'Textures')
        if not os.path.isdir(tdir):
            continue
        for fn in os.listdir(tdir):
            if os.path.splitext(fn)[0].lower() == name.lower() and fn.lower().endswith('.tga'):
                return os.path.join(tdir, fn)
    return None


def load_level(root, track, level):
    def rd(ext):
        p = os.path.join(root, track, f'{level}.{ext}')
        if not os.path.exists(p):   # SYN entry names are not consistently cased
            for fn in os.listdir(os.path.join(root, track)):
                if fn.lower() == f'{level}.{ext}'.lower():
                    p = os.path.join(root, track, fn)
        with open(p, 'rb') as f:
            return f.read()
    L = lvl.parse(rd('LVL'))
    tex = lvl.parse_names(rd('TXI'))
    obi = lvl.parse_names(rd('OBI'))
    return L, tex, obi


def face_corner_light(L):
    """Brightness per face corner, as far as the engine's lighting is known.

    Faces with flag 0x0100 use the baked vertex light: a * light/256 + b (exact).
    Other faces get flat sun lighting in the game, from constants that are only set at
    run time; here they get a + b (an approximation).
    """
    f = L.faces
    a = f['a'].astype(np.float32)[:, None] / 255.0
    b = f['b'].astype(np.float32)[:, None] / 255.0
    vl = L.verts['light'].astype(np.float32)[f['corner']['v'].astype(np.int64)] / 256.0
    smooth = (f['flags'] & 0x0100) != 0
    out = np.where(smooth[:, None], a * vl + b, a + b)
    return np.clip(out, 0.0, 1.0)   # the D3D path saturates at 1.0 (0x409860)


def export_obj(L, texnames, root, track, level, out):
    os.makedirs(os.path.join(out, 'tex'), exist_ok=True)
    mean_rgb = {}
    with open(os.path.join(out, f'{level}.mtl'), 'w') as m:
        for i, n in enumerate(texnames):
            p = find_texture(root, track, n)
            m.write(f'newmtl t{i}_{n}\nKd 1 1 1\n')
            if p:
                im = load_rgba(p)
                im.save(os.path.join(out, 'tex', f'{n}.png'))
                a = np.asarray(im, dtype=np.float32)
                w = a[..., 3:4] / 255.0
                mean_rgb[i] = tuple((a[..., :3] * w).sum((0, 1)) / max(w.sum(), 1))
                m.write(f'map_Kd tex/{n}.png\n')
                if (a[..., 3] < 255).any():
                    m.write(f'map_d tex/{n}.png\n')
            else:
                mean_rgb[i] = (255, 0, 255)
            m.write('\n')

    v = np.nan_to_num(L.verts['pos'])
    u, t = L.uv()
    f = L.faces
    light = face_corner_light(L)
    with open(os.path.join(out, f'{level}.obj'), 'w') as o:
        o.write(f'# N.I.C.E. 2 track {level} (exported by opennice)\nmtllib {level}.mtl\n')
        # one OBJ vertex per face corner, so every corner can carry its own light
        # (written as an OBJ vertex colour, grey = brightness)
        order = np.argsort(f['tex'], kind='stable')
        cur = None
        vi = 1
        for i in order:
            n = int(f['nverts'][i])
            ti = int(f['tex'][i])
            if ti != cur:
                cur = ti
                name = texnames[ti] if ti < len(texnames) else 'missing'
                o.write(f'usemtl t{ti}_{name}\n')
            for k in range(n):
                x, y, z = v[int(f['corner'][i, k]['v'])]
                c = light[i, k]
                # game is left-handed (x right, y up, z forward); mirror z for right-handed OBJ
                o.write(f'v {x:.3f} {y:.3f} {-z:.3f} {c:.3f} {c:.3f} {c:.3f}\n')
                o.write(f'vt {u[i, k]:.5f} {1 - t[i, k]:.5f}\n')
            idx = [f'{vi + k}/{vi + k}' for k in range(n)]
            vi += n
            o.write('f ' + ' '.join(reversed(idx)) + '\n')   # z mirrored -> flip winding
    return mean_rgb


def find_object(root, track, name):
    d = os.path.join(root, track, 'Objects')
    want = name.lstrip('&').lower() + '.oif'
    for fn in os.listdir(d) if os.path.isdir(d) else []:
        if fn.lower() == want:
            return os.path.join(d, fn)
    return None


def export_objects(L, obi, root, track, level, out):
    """Place the OIF meshes named in the OBI list at the LVL object positions.

    Placement: world = pos + scale * local @ R (row-vector convention, as Direct3D);
    the engine multiplies every mesh vertex by the scale before rotating.
    """
    meshes = {}
    for i, n in enumerate(obi):
        p = find_object(root, track, n)
        if p:
            with open(p, 'rb') as fh:
                meshes[i] = oif.parse(fh.read())
    texs = sorted({t for m in meshes.values() for t in m.textures})
    with open(os.path.join(out, f'{level}_objects.mtl'), 'w') as m:
        for n in texs:
            m.write(f'newmtl o_{n}\nKd 1 1 1\n')
            p = find_texture(root, track, n)
            if p:
                im = load_rgba(p)
                im.save(os.path.join(out, 'tex', f'{n}.png'))
                m.write(f'map_Kd tex/{n}.png\n')
                if (np.asarray(im)[..., 3] < 255).any():
                    m.write(f'map_d tex/{n}.png\n')
            m.write('\n')
    placed = missing = 0
    vbase = vtbase = 1
    with open(os.path.join(out, f'{level}_objects.obj'), 'w') as o:
        o.write(f'# N.I.C.E. 2 track objects {level} (opennice)\nmtllib {level}_objects.mtl\n')
        for rec in L.objects:
            mesh = meshes.get(int(rec['obi']))
            if mesh is None:
                missing += 1
                continue
            R = rec['rot'].astype(np.float64).reshape(3, 3)
            w = float(rec['scale']) * mesh.verts['pos'].astype(np.float64) @ R + rec['pos']
            # per-vertex shadow from the level's shadow table (engine: value / 256)
            s0 = int(rec['shadow'])
            sh = L.shadow[s0:s0 + len(w)].astype(np.float64) / 256.0
            if len(sh) != len(w):
                sh = np.ones(len(w))
            for (x, y, z), c in zip(w, np.clip(sh, 0.0, 1.0)):
                o.write(f'v {x:.3f} {y:.3f} {-z:.3f} {c:.3f} {c:.3f} {c:.3f}\n')
            u, t = mesh.uv()
            cur = None
            for pi, pl in enumerate(mesh.polys):
                n = int(pl['nverts'])
                tn = mesh.textures[pl['tex']] if mesh.textures else None
                if tn != cur:
                    cur = tn
                    o.write(f'usemtl o_{tn}\n' if tn else 'usemtl none\n')
                for k in range(n):
                    o.write(f'vt {u[pi, k]:.5f} {1 - t[pi, k]:.5f}\n')
                idx = [f"{vbase + int(pl['corner'][k]['v'])}/{vtbase + k}" for k in range(n)]
                vtbase += n
                o.write('f ' + ' '.join(reversed(idx)) + '\n')
            vbase += len(w)
            placed += 1
    return placed, missing, len(meshes), len(obi)


def render_top(L, mean_rgb, out_png, size=2048):
    v = L.verts['pos']
    f = L.faces
    used = np.unique(np.concatenate([f['corner'][i]['v'][:f['nverts'][i]] for i in range(len(f))]))
    pv = v[used]
    pv = pv[~np.isnan(pv).any(1)]
    # a few tracks carry stray far-away polygons; frame the bulk of the geometry
    lo, hi = np.percentile(pv, 0.2, axis=0), np.percentile(pv, 99.8, axis=0)
    span = max(hi[0] - lo[0], hi[2] - lo[2])
    s = (size - 20) / span
    w = int((hi[0] - lo[0]) * s) + 20
    h = int((hi[2] - lo[2]) * s) + 20
    img = Image.new('RGB', (w, h), (20, 24, 32))
    size = h
    d = ImageDraw.Draw(img)
    light = np.array([0.4, 0.8, -0.3])
    light /= np.linalg.norm(light)
    # painter's order: lowest faces first
    cy = np.array([np.nanmean(v[f['corner'][i]['v'][:f['nverts'][i]], 1]) for i in range(len(f))])
    for i in np.argsort(cy):
        n = int(f['nverts'][i])
        idx = f['corner'][i]['v'][:n]
        p = v[idx]
        if np.isnan(p).any():
            continue
        nrm = np.cross(p[1] - p[0], p[2] - p[0])
        ln = np.linalg.norm(nrm)
        shade = 0.55 + 0.45 * abs(float(nrm @ light) / ln) if ln > 0 else 0.8
        c = mean_rgb.get(int(f['tex'][i]), (255, 0, 255))
        col = tuple(int(min(255, ch * shade)) for ch in c)
        pts = [(10 + (x - lo[0]) * s, size - 10 - (z - lo[2]) * s) for x, _, z in p]
        d.polygon(pts, fill=col)
    r = L.road['pos']
    pts = [(10 + (x - lo[0]) * s, size - 10 - (z - lo[2]) * s) for x, _, z in r]
    d.line(pts + pts[:1], fill=(255, 60, 40), width=max(2, size // 700))
    x, _, z = r[0]
    d.ellipse([10 + (x - lo[0]) * s - 8, size - 10 - (z - lo[2]) * s - 8,
               10 + (x - lo[0]) * s + 8, size - 10 - (z - lo[2]) * s + 8], outline=(255, 255, 255), width=3)
    img.save(out_png)


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    root, track, level, out = argv[:4]
    size = int(argv[argv.index('--png-size') + 1]) if '--png-size' in argv else 2048
    os.makedirs(out, exist_ok=True)
    L, texnames, obi = load_level(root, track, level)
    mean_rgb = export_obj(L, texnames, root, track, level, out)
    placed, missing, nmesh, nobi = export_objects(L, obi, root, track, level, out)
    print(f'objects: {placed} placed, {missing} without mesh, {nmesh}/{nobi} OBI meshes found')
    render_top(L, mean_rgb, os.path.join(out, f'{level}_top.png'), size)
    with open(os.path.join(out, f'{level}_road.json'), 'w') as j:
        json.dump({
            'road': L.road['pos'].tolist(),
            'objects': [{'pos': o['pos'].tolist(), 'obi': int(o['obi'])} for o in L.objects],
            'obi': obi, 'textures': texnames, 'header': list(L.header),
        }, j)
    print(f'{level}: {len(L.verts)} verts, {len(L.faces)} faces, {len(L.road)} road points, '
          f'{len(L.objects)} objects, {len(texnames)} textures -> {out}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
