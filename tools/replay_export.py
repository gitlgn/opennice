# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Export a replay (.rpy) and the cars it uses for the viewer.

usage:
  replay_export.py <unpacked_root> <outdir> <file.rpy> [<file.rpy> ...]

Writes (keep outdir outside the repository, it holds game data):
  <outdir>/<level>/replays/<name>.json   car paths: per frame position + orientation
  <outdir>/<level>/replays/index.json    list of exported replays for that level
  <outdir>/cars/<car>/body.obj, wheel.obj, car.mtl, car.json, tex/*.png

Coordinates are converted like track_export.py does (z negated), so the JSON
can be used in the viewer as is. Orientation is a row-major 3x3 matrix in that
space that maps car-local (z already negated) to world.
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import oif  # noqa: E402
import rpy  # noqa: E402
from ssm import maybe_unpack  # noqa: E402
from track_export import load_rgba  # noqa: E402

S = np.diag([1.0, 1.0, -1.0])


def _ci(path, name):
    """Case-insensitive child lookup."""
    if not os.path.isdir(path):
        return None
    for fn in os.listdir(path):
        if fn.lower() == name.lower():
            return os.path.join(path, fn)
    return None


def read_car_txt(path):
    """Sections '#NAME' followed by one comma-separated line (some files quote every field)."""
    out, key = {}, None
    with open(path, encoding='latin-1') as f:
        for line in f:
            line = line.strip().replace('"', '')
            if not line:
                continue
            if line.startswith('!'):
                out['!'] = line[1:].split(',')
            elif line.startswith('#'):
                key = line[1:].upper()
            elif key:
                out[key] = line.split(',')
                key = None
    return out


def _write_obj(path, mesh, matprefix, mtl):
    u, t = mesh.uv()
    with open(path, 'w') as o:
        o.write(f'# opeNice2 car mesh\nmtllib {mtl}\n')
        for x, y, z in mesh.verts['pos'].astype(np.float64):
            o.write(f'v {x:.4f} {y:.4f} {-z:.4f}\n')
        vt = 1
        cur = None
        for pi, pl in enumerate(mesh.polys):
            n = int(pl['nverts'])
            tn = mesh.textures[pl['tex']] if mesh.textures else 'none'
            if tn != cur:
                cur = tn
                o.write(f'usemtl {matprefix}{tn.lower()}\n')
            for k in range(n):
                o.write(f'vt {u[pi, k]:.5f} {1 - t[pi, k]:.5f}\n')
            idx = [f"{1 + int(pl['corner'][k]['v'])}/{vt + k}" for k in range(n)]
            vt += n
            o.write('f ' + ' '.join(reversed(idx)) + '\n')


def _find_tex(root, cardir, name):
    for d in (os.path.join(cardir, 'Textures'), os.path.join(root, 'Div', 'Textures')):
        for ext in ('.tga',):
            p = _ci(d, name + ext)
            if p:
                return p
    if name.lower() == 'chrome':   # body meshes say 'chrome'; the file is Div\Textures\chrome2.tga
        return _ci(os.path.join(root, 'Div', 'Textures'), 'chrome2.tga')
    return None


def export_car(root, code, outdir):
    autos = os.path.join(root, 'Autos')
    cardir = _ci(autos, code)
    if not cardir:   # e.g. code VAN: no folder, but Autos\mvan lists paints Van1..VAN8
        for d in sorted(os.listdir(autos)):
            t = _ci(os.path.join(autos, d), d + '.txt')
            if t and any(p.strip().lower() == code.lower() + '1' for p in read_car_txt(t).get('TEXT', [])):
                cardir = os.path.join(autos, d)
                break
    if not cardir:
        raise FileNotFoundError(f'no Autos folder for car {code}')
    key = os.path.basename(cardir).lower()
    dst = os.path.join(outdir, 'cars', key)
    if os.path.exists(os.path.join(dst, 'car.json')):
        return key
    os.makedirs(os.path.join(dst, 'tex'), exist_ok=True)
    txt = read_car_txt(_ci(cardir, key + '.txt'))
    norm = os.path.join(cardir, 'Objects', 'norm')
    reif = txt['REIF']
    with open(_ci(norm, key + '.oif'), 'rb') as f:
        body = oif.parse(maybe_unpack(f.read()))
    with open(_ci(norm, reif[5] + '.oif'), 'rb') as f:
        wheel = oif.parse(maybe_unpack(f.read()))
    names = {t.lower() for t in body.textures + wheel.textures}
    paints = [p.strip() for p in txt.get('TEXT', [])]
    with open(os.path.join(dst, 'car.mtl'), 'w') as m:
        for n in sorted(names):
            m.write(f'newmtl c_{n}\nKd 1 1 1\n')
            src = n + '1' if n == key and paints else n   # paint texture: <car>1..8
            p = _find_tex(root, cardir, src)
            if p:
                load_rgba(p).save(os.path.join(dst, 'tex', f'{src.lower()}.png'))
                m.write(f'map_Kd tex/{src.lower()}.png\n')
            m.write('\n')
    for pnt in paints:
        p = _find_tex(root, cardir, pnt)
        if p:
            load_rgba(p).save(os.path.join(dst, 'tex', f'{pnt.lower()}.png'))
    _write_obj(os.path.join(dst, 'body.obj'), body, 'c_', 'car.mtl')
    _write_obj(os.path.join(dst, 'wheel.obj'), wheel, 'c_', 'car.mtl')
    f = [float(x) for x in reif[:5]]
    with open(os.path.join(dst, 'car.json'), 'w') as j:
        json.dump({
            'code': key, 'name': txt['!'][-1].strip(),
            'paints': [p.lower() for p in paints], 'paint_texture': key,
            # #REIF: half track front, half track rear, axle z front, axle z rear, wheel radius,
            # wheel mesh, then 4 values not decoded yet (first one looks like the wheel centre height)
            'wheels': {'track_front': f[0], 'track_rear': f[1], 'z_front': f[2], 'z_rear': f[3],
                       'radius': f[4], 'mesh': reif[5], 'rest': [float(x) for x in reif[6:]]},
        }, j, indent=1)
    return key


def export_replay(root, path, outdir):
    with open(path, 'rb') as f:
        rp = rpy.parse(maybe_unpack(f.read()))
    level = rp.level.lower()
    rdir = os.path.join(outdir, level, 'replays')
    os.makedirs(rdir, exist_ok=True)
    cars = [export_car(root, d.car, outdir) for d in rp.drivers]
    pos = rp.cars['pos'].astype(np.float64) * [1, 1, -1]
    rot = S @ rp.rotation().astype(np.float64) @ S          # [frames, drivers, 3, 3]
    wheel = rp.cars['wheel'].astype(np.float64) / 1024.0    # [frames, drivers, 4, 2]
    name = os.path.splitext(os.path.basename(path))[0]
    out = {
        'name': name, 'track': rp.track, 'level': rp.level,
        'ticks_per_second': rpy.TICKS_PER_SECOND,
        'times': rp.times.tolist(),
        'drivers': [{'name': d.name, 'car': c, 'paint': d.a + 1, 'b': d.b}
                    for d, c in zip(rp.drivers, cars)],
        # per driver: flat lists, one entry per frame
        'pos': [np.round(pos[:, i], 3).ravel().tolist() for i in range(len(cars))],
        'rot': [np.round(rot[:, i], 4).reshape(len(rp.times), 9).ravel().tolist() for i in range(len(cars))],
        'wheel': [np.round(wheel[:, i], 3).reshape(len(rp.times), 8).ravel().tolist() for i in range(len(cars))],
    }
    # skid marks, sorted by time: per quad [time, then 4 x (x, y, z, intensity)]
    sk = rp.skids[np.argsort(rp.skids['time'], kind='stable')]
    c = sk['corner'].astype(np.float64).copy()
    c[..., 2] *= -1
    out['skids'] = np.round(np.concatenate([sk['time'][:, None], c.reshape(len(sk), 16)], 1), 3).ravel().tolist()
    # TV camera shots: [t0, t1, mode, p0 (3), p1 (3), rot0 (9), rot1 (9)], rows of the matrices
    cuts = []
    for cu in rp.cuts:
        r = [S @ m.astype(np.float64) @ S for m in rpy._rot(cu['rot'])]
        cuts.append([float(cu['t0']), float(cu['t1']), int(cu['mode']),
                     *(cu['p0'] * [1, 1, -1]).tolist(), *(cu['p1'] * [1, 1, -1]).tolist(),
                     *np.round(r[0], 4).ravel().tolist(), *np.round(r[1], 4).ravel().tolist()])
    out['cuts'] = sorted(cuts)
    with open(os.path.join(rdir, name + '.json'), 'w') as j:
        json.dump(out, j)
    idx = sorted(fn[:-5] for fn in os.listdir(rdir) if fn.endswith('.json') and fn != 'index.json')
    with open(os.path.join(rdir, 'index.json'), 'w') as j:
        json.dump(idx, j)
    return level, name, len(rp.times), cars


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    root, outdir = argv[0], argv[1]
    for p in argv[2:]:
        level, name, n, cars = export_replay(root, p, outdir)
        print(f'{name}: {level}, {n} frames, cars {", ".join(cars)}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
