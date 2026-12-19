# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Check tools/physics.py against a probe recording of the original engine.

The recording must have probes at 0x431a80 (step entry), 0x431e07 (sub-step
loop top) and 0x432e88 (loop exit), see docs/hook.md. Every piece is run on the
recorded input state and its output compared bit for bit with the next record.

usage: physics_check.py <open2h_probe.bin> <open2h_globals.bin>
"""
import struct
import sys
from collections import Counter

import numpy as np

import physics as ph
import probe as P

GLOBALS_BASE = 0x46b000
ENTRY, LOOP, EXIT = 0x431a80, 0x431e07, 0x432e88
DRIVER_STRIDE = 372


def env_from_globals(blob, car):
    def rd(addr, fmt):
        return struct.unpack_from(fmt, blob, addr - GLOBALS_BASE)[0]
    return ph.Env(scale=rd(0x4c5afc, '<f'), options=rd(0x4d3e3c, '<I'), player=rd(0x4ab8c0, '<i'),
                  drv_auto=rd(0x4c5b88 + car * DRIVER_STRIDE, '<h'),
                  drv_double=rd(0x4c5c1a + car * DRIVER_STRIDE, '<h'),
                  g485724=rd(0x485724, '<I'), seed=rd(0x46e384, '<I'))


def groups(recs, dts):
    """Split the records into steps: {'dt', 'entry', 'loop': [10], 'exit'}."""
    out, cur = [], None
    for i, r in enumerate(recs):
        p = int(r['probe'])
        if p == P.BEFORE:
            # the hook's BEFORE record equals the entry probe (step, car, state; checked
            # on run10, 35,997 steps); it stands in where 0x431a80 did not run (C step)
            cur = {'dt': dts[i], 'loop': [], 'entry': r}
        elif p == ENTRY:
            cur['entry'] = r
        elif p == LOOP:
            cur['loop'].append(r)
        elif p == EXIT:
            cur['exit'] = r
        elif p == P.AFTER:
            out.append(cur)
    return out


def stack_word(rec, off, fmt='<f'):
    return struct.unpack_from(fmt, rec['stack'].tobytes(), off)[0]


def main(argv):
    recs, dts = P.load(argv[0])
    blob = open(argv[1], 'rb').read()
    steps = groups(recs, dts)
    a_ok = s_ok = s_tot = 0
    bad = Counter()
    for st in steps:
        env = env_from_globals(blob, int(st['entry']['car']))
        s = P.state_f32(st['entry']).copy()
        ph.step_begin(s, np.float32(st['dt']))
        a_ok += s.tobytes() == st['loop'][0]['state'].tobytes()
        seq = st['loop'] + [st['exit']]
        for k in range(10):
            r0, r1 = seq[k], seq[k + 1]
            s = P.state_f32(r0).copy()
            acc = ph.substep(s, stack_word(r0, 0x36c), stack_word(r0, 0x94), env)
            ref = P.state_f32(r1)
            same = s.tobytes() == ref.tobytes() and f32bits(acc) == stack_word(r1, 0x94, '<I')
            s_tot += 1
            s_ok += same
            if not same:
                for i in np.where(s.view('<u4') != ref.view('<u4'))[0]:
                    bad[hex(i)] += 1
                if f32bits(acc) != stack_word(r1, 0x94, '<I'):
                    bad['acc'] += 1
    print(f'section A: {a_ok}/{len(steps)} steps bit-identical')
    print(f'sub-steps: {s_ok}/{s_tot} bit-identical')
    if bad:
        print('differing fields:', dict(bad.most_common(20)))
    return 0 if a_ok == len(steps) and s_ok == s_tot else 1


def f32bits(x):
    return struct.unpack('<I', struct.pack('<f', x))[0]


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
