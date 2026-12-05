# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Unpack Synetic .SYN containers.

usage:
  synunpack.py list  <file.syn>
  synunpack.py x     <file.syn> <outdir>
  synunpack.py tree  <gamedir> <outdir>     # every .SYN below gamedir, mirrored paths

Extracted files are original game data: keep them out of the repository.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from synlib import SynFile  # noqa: E402
from ssm import maybe_unpack  # noqa: E402


def extract(path, outdir):
    s = SynFile(path)
    os.makedirs(outdir, exist_ok=True)
    for e in s.entries:
        data = maybe_unpack(s.raw(e))
        with open(os.path.join(outdir, e.name), 'wb') as f:
            f.write(data)
    return len(s.entries)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    cmd = argv[0]
    if cmd == 'list':
        s = SynFile(argv[1])
        for e in s.entries:
            raw = s.raw(e)
            usize = int.from_bytes(raw[4:8], 'little') if raw[:4] == b'!SSM' else e.size
            print(f'{e.name:24} {e.offset:10} {e.size:9} -> {usize:9}')
    elif cmd == 'x':
        print(extract(argv[1], argv[2]), 'entries')
    elif cmd == 'tree':
        root, out = argv[1], argv[2]
        total = 0
        for dp, _, files in os.walk(root):
            for fn in files:
                if fn.lower().endswith('.syn'):
                    rel = os.path.relpath(dp, root)
                    total += extract(os.path.join(dp, fn), os.path.join(out, rel))
        print(total, 'entries')
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
