# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Rename an imported DLL in a PE file (new name must not be longer).

usage: patch_import.py <exe> <old dll name> <new dll name>
  e.g. patch_import.py n2_arc.exe DINPUT.dll OPEN2H.dll

Only the name string in the import directory is changed. Work on a copy of
the game, never on the original install.
"""
import sys

import pefile


def main(argv):
    if len(argv) != 3:
        print(__doc__)
        return 2
    path, old, new = argv
    if len(new) > len(old):
        print('new name is longer than the old one')
        return 1
    pe = pefile.PE(path)
    hit = None
    for e in pe.DIRECTORY_ENTRY_IMPORT:
        if e.dll.decode('latin-1').lower() == old.lower():
            hit = e
        elif e.dll.decode('latin-1').lower() == new.lower():
            print(f'{path} already imports {new}')
            return 0
    if hit is None:
        print(f'{path} does not import {old}')
        return 1
    off = pe.get_offset_from_rva(hit.struct.Name)
    pe.close()
    with open(path, 'r+b') as f:
        f.seek(off)
        cur = f.read(len(old) + 1)
        if cur[:-1].decode('latin-1').lower() != old.lower() or cur[-1] != 0:
            print('unexpected bytes at the name offset, nothing changed')
            return 1
        f.seek(off)
        f.write(new.encode('latin-1') + b'\0' * (len(old) + 1 - len(new)))
    print(f'{path}: {old} -> {new} at file offset {off:#x}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
