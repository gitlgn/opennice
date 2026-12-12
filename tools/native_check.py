# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Compare the native program's race (engine/world.c, engine/session.c, game/race.c) with
the Python version it was ported from: both build a race of computer drivers from the game
files and run it, then the whole engine memory must be equal, byte for byte.

    native_check.py <opennice2.exe> <game dir> [--track Austria --level austria1]
                    [--cars MARK5,PORS959] [--steps 600]

The physics step, AI and items run in the C port on both sides (engine/build/n2test.dll);
they are checked against the original elsewhere (docs/hook.md). What is new here is
everything around them.
"""
import argparse
import os
import struct
import subprocess
import tempfile

import numpy as np

import cars as CR
import cport
import physics as ph
import race as R
import sim
import world

DT = 1 / 60
REGIONS = {'drivers': (0x4c5b2c, 8 * 372), 'cars': (ph.CARS, 8 * ph.CAR_SIZE), 'car types': (world.CAR_TYPES, 64 * 512),
           'meshes': (world.MESHES, 28 * 512), 'options': (0x4d3e14, 0x4c), 'textures': (world.TEX_NAMES, 2048),
           'palettes': (world.PALETTES, 32768), 'surfaces': (world.G_SURF, 1536), 'heap': (world.HEAP, 0x10000000)}


def python_race(root, track, level, cars, seed):
    exe = os.path.join(root, 'n2_arc.exe')
    boot = world.World(exe)
    CR.startup_drivers(boot.m)
    drivers = {}
    for c in range(8):
        rec = bytearray(boot.m.read(CR.DRIVERS + CR.DRIVER_SIZE * c, CR.DRIVER_SIZE))
        if c < len(cars):
            rec[0:12] = cars[c].encode().ljust(12, bytes(1))
        drivers[c] = bytes(rec)
    setup = sim.Setup(drivers=drivers, seed=seed, ndrivers=len(cars),
                      opts=sim.options_block(track, level, 3, 0, 100, 180, 100, 0))
    race = sim.Race(exe, root, track, level, [(None, None) for _ in cars], setup)
    m = race.w.m
    m.put_u32(R.G_REC_FLAG, 1)
    R.session_start(m)
    R.before_physics(m, 0.0)
    R.after_physics(m)
    return race


def compare(mem, path):
    """(number of differing bytes, text) between the Python memory and a dump."""
    data = open(path, 'rb').read()
    o, total, where, pages = 0, 0, {}, set()
    while o < len(data):
        base, size = struct.unpack_from('<II', data, o)
        o += 8
        for k in range(0, size, 0x1000):
            a = base + k
            nat = np.frombuffer(data, np.uint8, 0x1000, o + k)
            if 0x401000 <= a < 0x46b000 or a >= 0x7eff8000:      # code, constants and the item code's scratch
                continue
            pg = mem.pages.get(a)
            pages.add(a)
            if pg is None:
                if nat.any():
                    where.setdefault('only native', []).append(a)
                    total += int(np.count_nonzero(nat))
                continue
            d = np.nonzero(nat != np.frombuffer(bytes(pg), np.uint8))[0]
            for i in d:
                x = a + int(i)
                name = next((n for n, (s, l) in REGIONS.items() if s <= x < s + l), 'globals')
                where.setdefault(name, []).append(x)
            total += len(d)
        o += size
    for a, pg in mem.pages.items():
        if a not in pages and world.HEAP <= a < 0x7eff8000 and any(pg):
            where.setdefault('only Python', []).append(a)
            total += 1
    return total, '; '.join(f'{n}: {len(v)} from {", ".join(hex(x) for x in v[:6])}' for n, v in where.items())


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('root')
    ap.add_argument('--track', default='Austria')
    ap.add_argument('--level', default='austria1')
    ap.add_argument('--cars', default='MARK5')
    ap.add_argument('--steps', type=int, default=600)
    a = ap.parse_args()
    cars = a.cars.split(',')
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, 'mem')
        r = subprocess.run([os.path.abspath(a.exe), a.root, '--check-race', a.track, a.level, a.cars, str(a.steps), out],
                           capture_output=True, text=True)
        print(r.stdout + r.stderr, end='')
        port = sim.C_PORT = cport.CPort()
        for p in (port.patch_race, port.patch_items, port.patch_tail, port.patch_controls):
            p(R)
        race = python_race(a.root, a.track, a.level, cars, 0x12345)
        bad = []
        for k, steps in enumerate((0, a.steps)):
            for _ in range(steps):
                race.frame(DT)
            n, text = compare(race.w.mem, f'{out}.{k}')
            print(f'after {steps} steps: {n} bytes differ' + (f' ({text})' if n else ''))
            bad.append(n)
    raise SystemExit(any(bad))


if __name__ == '__main__':
    main()
