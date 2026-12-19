# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Parser for the car description files Autos\\<car>\\<car>.txt.

A file is a '!' line (code, display name) followed by '#SECTION' lines, each
followed by one comma-separated line of values. Some files quote every field,
some quote groups ("3.312,1,-18.6","4.5,..."); quotes are dropped.

Field names follow the engine's loader (n2_arc 0x42dd70) and the places where
the physics (0x431a80) and the per-race setup (0x424c50, 0x4253c0) use them.
Names marked '?' are guesses from the value ranges, not traced.
See docs/formats.md, section "Car data".

usage: car.py <Autos folder>   prints a table of all cars
"""
import math
import os
import sys
from dataclasses import dataclass, field


def read_sections(path):
    out, key = {}, None
    with open(path, encoding='latin-1') as f:
        for line in f:
            line = line.strip().replace('"', '')
            if not line:
                continue
            if line.startswith('!'):
                out['!'] = [v.strip() for v in line[1:].split(',')]
            elif line.startswith('#'):
                key = line[1:].upper()
            elif key:
                out[key] = [v.strip() for v in line.split(',')]
                key = None
    return out


def _f(vals, n, default=0.0):
    v = [float(x) for x in vals if x != '']
    return v[:n] + [default] * (n - len(v[:n]))


@dataclass
class Car:
    code: str
    name: str
    # #REIF: wheels
    track_front: float          # half track width, front axle
    track_rear: float
    z_front: float              # axle position along the car
    z_rear: float
    wheel_radius: float         # rpm = wheel speed / (radius * 0.1) * 60
    wheel_mesh: str
    reif_rest: list             # 4 values, not decoded (first: wheel centre height?)
    paints: list                # #TEXT: paint texture names, at most 10
    torque: list                # #NMKU: 16 values, torque at 0, 1000, ... 15000 rpm (zero-filled)
    max_rpm: float              # #GETR[0]
    gears: int                  # #GETR[1], at most 6
    ratio_reverse: float        # #GETR[2]
    ratio_neutral: float        # #GETR[3], always 0
    ratios: list                # #GETR[4:4+gears]
    grip: float                 # #GRIP[0] tyre grip (lateral part of the friction ellipse)
    slip: float                 # #GRIP[1] used in the tyre slip term
    traction: float             # #GRIP[2] longitudinal force limit before wheelspin
    grip3: float                # #GRIP[3] not traced (large, scales like traction)
    drag: float                 # #GRIP[4] velocity damping per second
    mass: float                 # #GRIP[5] forces are divided by it
    lights: list                # #LITS: 6 floats read (two points?); extra values are ignored
    brake_grip: float           # #BREM[0] longitudinal part of the friction ellipse
    brake: float                # #BREM[1] brake strength (times brake pedal)
    sound: float                # #SOUN engine sound value (2000..4400)
    vcam: list                  # #VCAM 6 floats, cockpit / chase camera
    klass: int                  # #KLAS car class
    refu: tuple = (100, 10, 10)  # #REFU percentages, see docs (defaults if missing)
    extra: dict = field(default_factory=dict)  # unknown sections

    @property
    def peak_torque(self):
        return max(self.torque)

    @property
    def top_speed(self):
        """Speed at max rpm in the top gear, in world units per second.

        Wheel surface speed = rpm * 2*pi/60 * radius / ratio. Fast cars in the
        shipped replays reach 0.9..1.1 times this; slow ones stay below (drag).
        """
        top = [r for r in self.ratios if r > 0]
        return self.max_rpm * 2 * math.pi / 60 * self.wheel_radius / top[-1] if top else 0.0


def parse(path):
    s = read_sections(path)
    bang = s.get('!', ['', ''])
    reif = s['REIF']
    getr = s['GETR']
    gears = int(float(getr[1]))
    if gears > 6:
        raise ValueError(f'{path}: {gears} gears, the engine allows 6')
    r = _f(getr[2:], gears + 2)
    grip = _f(s['GRIP'], 6)
    refu = tuple(int(float(x)) for x in s['REFU'][:3]) if 'REFU' in s else (100, 10, 10)
    known = {'!', 'REIF', 'TEXT', 'NMKU', 'GETR', 'GRIP', 'LITS', 'BREM', 'SOUN', 'VCAM', 'KLAS', 'REFU'}
    return Car(
        code=bang[0], name=bang[-1],
        track_front=float(reif[0]), track_rear=float(reif[1]),
        z_front=float(reif[2]), z_rear=float(reif[3]), wheel_radius=float(reif[4]),
        wheel_mesh=reif[5], reif_rest=_f(reif[6:], 4),
        paints=[p for p in s.get('TEXT', []) if p][:10],
        torque=_f(s.get('NMKU', []), 16),
        max_rpm=float(getr[0]), gears=gears, ratio_reverse=r[0], ratio_neutral=r[1], ratios=r[2:],
        grip=grip[0], slip=grip[1], traction=grip[2], grip3=grip[3], drag=grip[4], mass=grip[5],
        lights=_f(s.get('LITS', []), 6),
        brake_grip=_f(s['BREM'], 2)[0], brake=_f(s['BREM'], 2)[1],
        sound=_f(s.get('SOUN', []), 1)[0], vcam=_f(s.get('VCAM', []), 6),
        klass=int(_f(s.get('KLAS', []), 1)[0]), refu=refu,
        extra={k: v for k, v in s.items() if k not in known},
    )


def find_car_files(autos):
    for d in sorted(os.listdir(autos)):
        p = os.path.join(autos, d)
        if not os.path.isdir(p):
            continue
        for fn in os.listdir(p):
            if fn.lower() == d.lower() + '.txt':
                yield d, os.path.join(p, fn)


def main(argv):
    if len(argv) != 1:
        print(__doc__)
        return 2
    print(f'{"dir":7} {"name":22} {"kg":>6} {"Nm":>5} {"rpm":>6} g  {"grip":>4} {"tract":>7} {"drag":>6} {"brake":>5} kl {"vtop":>5}')
    bad = 0
    for d, p in find_car_files(argv[0]):
        try:
            c = parse(p)
        except (KeyError, ValueError) as e:
            print(f'{d:7} ERROR {e}')
            bad += 1
            continue
        print(f'{d:7} {c.name[:22]:22} {c.mass:6.0f} {c.peak_torque:5.0f} {c.max_rpm:6.0f} {c.gears}  '
              f'{c.grip:4.0f} {c.traction:7.0f} {c.drag:6.4f} {c.brake:5.0f} {c.klass:2} {c.top_speed:5.0f}'
              + (f'  extra {sorted(c.extra)}' if c.extra else ''))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
