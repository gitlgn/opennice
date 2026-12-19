# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Reader for open2h_probe.bin (records written by hook/open2h.c).

Each record: header (probe id, car-0 step, car index, CPU registers, x87
control/status/tag words), the 8 x87 registers (80-bit), 0x400 bytes of stack
from esp, and the 0x778-byte car state. A BEFORE record (id 0xFFFF0000) is
followed by the step's dt (f32); AFTER = 0xFFFF0001.

usage: probe.py <open2h_probe.bin>   prints a summary
"""
import struct
import sys
from collections import Counter

import numpy as np

BEFORE, AFTER = 0xFFFF0000, 0xFFFF0001
CAR_SIZE = 0x778
STACK = 0x400
REC = np.dtype([
    ('magic', '<u4'), ('probe', '<u4'), ('step', '<u4'), ('car', '<u4'),
    ('eip', '<u4'), ('eax', '<u4'), ('ebx', '<u4'), ('ecx', '<u4'), ('edx', '<u4'),
    ('esi', '<u4'), ('edi', '<u4'), ('ebp', '<u4'), ('esp', '<u4'), ('eflags', '<u4'),
    ('fcw', '<u4'), ('fsw', '<u4'), ('ftw', '<u4'),
    ('st', 'u1', 80), ('stack', 'u1', STACK), ('state', 'u1', CAR_SIZE),
])
MAGIC = 0x31425250


def f80(b):
    """x87 80-bit extended -> Python float."""
    mant = int.from_bytes(bytes(b[:8]), 'little')
    se = int.from_bytes(bytes(b[8:10]), 'little')
    sign, exp = se >> 15, se & 0x7FFF
    if exp == 0 and mant == 0:
        return -0.0 if sign else 0.0
    if exp == 0x7FFF:
        return float('nan') if mant << 1 & ((1 << 64) - 1) else (-1) ** sign * float('inf')
    return (-1) ** sign * mant / (1 << 63) * 2.0 ** (exp - 16383)


def fpu_stack(rec):
    """x87 register stack as a list ST(0).. of the valid registers (tag != empty)."""
    top = (int(rec['fsw']) >> 11) & 7
    tag = int(rec['ftw'])
    out = []
    for i in range(8):
        phys = (top + i) & 7
        if (tag >> (2 * phys)) & 3 == 3:   # full tag word: 11 = empty
            continue
        out.append(f80(rec['st'][10 * phys:10 * phys + 10]))
    return out


def load(path):
    """-> (records [n] REC, dts {index of BEFORE record: dt})."""
    data = open(path, 'rb').read()
    recs, dts, p = [], {}, 0
    while p + REC.itemsize <= len(data):
        r = np.frombuffer(data, REC, 1, p)[0]
        if r['magic'] != MAGIC:
            raise ValueError(f'bad magic at {p}')
        recs.append(r)
        p += REC.itemsize
        if r['probe'] == BEFORE:
            dts[len(recs) - 1] = struct.unpack_from('<f', data, p)[0]
            p += 4
    return np.array(recs, REC), dts


def state_f32(rec):
    return np.frombuffer(rec['state'].tobytes(), '<f4')


def stack_f32(rec):
    return np.frombuffer(rec['stack'].tobytes(), '<f4')


def main(argv):
    recs, dts = load(argv[0])
    c = Counter(int(x) for x in recs['probe'])
    print(f'{len(recs)} records, steps {recs["step"].min()}..{recs["step"].max()}')
    for k, n in sorted(c.items()):
        name = {BEFORE: 'before', AFTER: 'after'}.get(k, f'{k:08x}')
        print(f'  {name:10} {n}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
