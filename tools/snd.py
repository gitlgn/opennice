# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Parser for N.I.C.E. 2 track ambience sounds (<level>.SND), read by the level loader.

Layout (little endian):
  0x00  u16 point sound count (engine limit 64)
  0x02  u16 range sound count (engine limit 64)
  0x04  4 bytes unused
  point[n], 20 bytes: f32 x, y, z; i16 volume (x0.01); i16 radius (x0.1);
                      u16 unknown; i16 sound index (line in Sounds.txt)
  range[m],  8 bytes: i16 first road point, i16 last road point, i16 sound index
                      (-1 = none), 2 bytes padding

The engine attaches each point sound to its nearest road point and plays a range
sound while the car is between the two road points.
"""
import sys

import numpy as np

POINT = np.dtype([('pos', '<f4', 3), ('volume', '<i2'), ('radius', '<i2'),
                  ('unk16', '<u2'), ('sound', '<i2')])
RANGE = np.dtype([('start', '<i2'), ('end', '<i2'), ('sound', '<i2'), ('pad', '<i2')])
assert POINT.itemsize == 20 and RANGE.itemsize == 8


def parse(buf):
    n_point, n_range = np.frombuffer(buf, '<u2', 2, 0)
    points = np.frombuffer(buf, POINT, int(n_point), 8)
    ranges = np.frombuffer(buf, RANGE, int(n_range), 8 + 20 * int(n_point))
    if 8 + 20 * int(n_point) + 8 * int(n_range) != len(buf):
        raise ValueError(f'size mismatch: {len(buf)} bytes for {n_point} points, {n_range} ranges')
    return points, ranges


def main(argv):
    for path in argv:
        with open(path, 'rb') as f:
            pts, rng = parse(f.read())
        print(f'{path}: {len(pts)} point sounds, {len(rng)} road ranges')
        for p in pts:
            print(f'  point {p["pos"].round(1).tolist()} vol {p["volume"] / 100:.2f} '
                  f'radius {p["radius"] / 10:.1f} sound {p["sound"]} unk {p["unk16"]}')
        for r in rng:
            print(f'  range road {r["start"]}..{r["end"]} sound {r["sound"]}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
