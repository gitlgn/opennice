# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Reader for Synetic .SYN containers (magic 'FNYS').

Layout (little endian):
    0x00  char[4]  magic 'FNYS'
    0x04  u32      entry count
    0x08  u32      reserved (0)
    0x0C  u32      reserved (0)
    0x10  entry[count], 32 bytes each:
          char[24] name, NUL terminated (bytes after the NUL are garbage)
          u32      offset (absolute)
          u32      size
"""
import struct
from dataclasses import dataclass


@dataclass
class SynEntry:
    name: str
    offset: int
    size: int


class SynFile:
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.data = f.read()
        magic, count, r0, r1 = struct.unpack_from('<4sIII', self.data, 0)
        if magic != b'FNYS':
            raise ValueError(f'{path}: not a SYN file (magic {magic!r})')
        self.entries = []
        for i in range(count):
            raw, off, size = struct.unpack_from('<24sII', self.data, 16 + 32 * i)
            name = raw.split(b'\0', 1)[0].decode('latin-1')
            self.entries.append(SynEntry(name, off, size))

    def raw(self, entry):
        return self.data[entry.offset:entry.offset + entry.size]

    def find(self, name):
        name = name.lower()
        for e in self.entries:
            if e.name.lower() == name:
                return e
        raise KeyError(name)

    def get(self, name):
        """Entry contents, decompressed if it is an !SSM block."""
        from ssm import maybe_unpack
        return maybe_unpack(self.raw(self.find(name)))
