# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Compare the native program's race (engine/world.c, engine/session.c, game/race.c) with
the Python version it was ported from: both build a race of computer drivers from the game
files and run it, then the whole engine memory must be equal, byte for byte.

    native_check.py <opennice2.exe> <game dir> [--track Austria --level austria1]
                    [--cars MARK5,YASH] [--steps 600] [--reverse] [--mirror]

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
import nativemath
import physics as ph
import race as R
import sim
import sound
import sound_load
import world

DT = 1 / 60
REGIONS = {'drivers': (0x4c5b2c, 8 * 372), 'cars': (ph.CARS, 8 * ph.CAR_SIZE), 'car types': (world.CAR_TYPES, 64 * 512),
           'meshes': (world.MESHES, 28 * 512), 'options': (0x4d3e14, 0x4c), 'textures': (world.TEX_NAMES, 2048),
           'palettes': (world.PALETTES, 32768), 'surfaces': (world.G_SURF, 1536), 'heap': (world.HEAP, 0x10000000)}


def python_race(root, track, level, cars, seed, word=0, reverse=0, mirror=0):
    """word: the options word; with 0x8000 the sound logic runs too (no voice ever starts)."""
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
                      opts=sim.options_block(track, level, 3, 0, 100, 180, 100, word, mirror=mirror, reversed_=reverse))
    race = sim.Race(exe, root, track, level, [(None, None) for _ in cars], setup)
    m = race.w.m
    m.put_u32(0x46f5dc, int(word & 0x8000 != 0))
    if word & 0x8000:
        m.put_u32(0x4e2df8, 31 + sum(os.path.exists(os.path.join(root, 'Autos', c, w)) for c in cars for w in ('motor.wav', 'hupe.wav')))
        if not sound_load.load_ambient(m, root, level, track=track):
            raise SystemExit('the ambient sounds cannot be loaded')
        loc = {0xac: 0}
        R.camera_hook = lambda m, fx=None: sound.car_sounds(m, loc)
        frame = race.frame

        def with_sound(dt):
            frame(dt)
            sound.ambient_frame(m, sim.ambient_road(m))
        race.frame = with_sound
    m.put_u32(R.G_REC_FLAG, 1)
    R.session_start(m)
    R.before_physics(m, 0.0)
    R.after_physics(m)
    if word & 0x8000:
        sound.ambient_frame(m, sim.ambient_road(m))
    return race


# with the sound logic: text buffers, pointers and the sample count of the original's loader, which the C version does not keep
SOUND_ONLY = [(0x4b2d94, 4), (0x4b2db4, 4), (0x4b2dd4, 4), (0x4b2de8, 0x90 + 0x134), (0x4b2fac, 4), (0x4e2df8, 4), (0x5299a0, 0x1400), (0x52aeb0, 0x130)]


def compare(mem, path, skip=()):
    """(number of differing bytes, text) between the Python memory and a dump; skip: (address, size) not compared."""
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
                if any(s <= x < s + l for s, l in skip):
                    total -= 1
                    continue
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
    ap.add_argument('--word', type=lambda s: int(s, 16), default=0, help='options word in hex; 20000 = damage, 8000 = sound logic')
    ap.add_argument('--reverse', action='store_true')
    ap.add_argument('--mirror', action='store_true')
    a = ap.parse_args()
    cars = a.cars.split(',')
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, 'mem')
        r = subprocess.run([os.path.abspath(a.exe), a.root, '--check-race', a.track, '!' * a.reverse + a.level + '-m' * a.mirror, a.cars, str(a.steps), out, f'{a.word:x}'],
                           capture_output=True, text=True)
        print(r.stdout + r.stderr, end='')
        ph.math = nativemath.Math()                          # the native program's own sine and cosine
        port = sim.C_PORT = cport.CPort()
        for p in (port.patch_race, port.patch_items, port.patch_tail, port.patch_controls):
            p(R)
        race = python_race(a.root, a.track, a.level, cars, 0x12345, a.word, int(a.reverse), int(a.mirror))
        bad = []
        skip = SOUND_ONLY + [(ph.CARS + ph.CAR_SIZE * c + 0x71c, 0x14) for c in range(8)] if a.word & 0x8000 else ()
        for k, steps in enumerate((0, a.steps)):
            for _ in range(steps):
                race.frame(DT)
            n, text = compare(race.w.mem, f'{out}.{k}', skip)
            print(f'after {steps} steps: {n} bytes differ' + (f' ({text})' if n else ''))
            bad.append(n)
        if a.word & 0x20000:
            m = race.w.m
            for c in range(len(cars)):
                o = ph.CARS + ph.CAR_SIZE * c
                print(f'car {c}: flags {m.u32(o + 0xa8):x}, damage', *(f'{m.f32(o + 0x514 + 4 * k):.2f}' for k in range(12)))
    raise SystemExit(any(bad))


if __name__ == '__main__':
    main()
