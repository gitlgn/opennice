# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""'!SSM' compression used by every entry of a Synetic .SYN container.

Header: char[4] '!SSM', u32 unpacked size. Then an LZSS stream:
  - a flag byte supplies 8 flags, most significant bit first
  - flag 1: copy one literal byte
  - flag 0: two bytes b0 b1; length = (b0 & 0x0F) + 3,
            distance = ((b0 & 0xF0) << 4) | b1  (1..4095 bytes back
            in the output). Overlapping copies are byte-by-byte.
  - stop once the unpacked size is reached.
"""
import struct


def unpack(buf):
    if buf[:4] != b'!SSM':
        raise ValueError('not an !SSM block')
    size = struct.unpack_from('<I', buf, 4)[0]
    out = bytearray()
    src = 8
    mask = 0
    flags = 0
    n = len(buf)
    while len(out) < size:
        if mask == 0:
            if src >= n:
                break
            flags = buf[src]
            src += 1
            mask = 0x80
        if flags & mask:
            out.append(buf[src])
            src += 1
        else:
            b0, b1 = buf[src], buf[src + 1]
            src += 2
            length = (b0 & 0x0F) + 3
            dist = ((b0 & 0xF0) << 4) | b1
            start = len(out) - dist
            if dist == 0 or start < 0:
                raise ValueError(f'bad back reference at input {src - 2}')
            if dist >= length:
                out += out[start:start + length]
            else:
                for i in range(length):
                    out.append(out[start + i])
        mask >>= 1
    # the original decoder can overshoot by up to 17 bytes; trim like the size field says
    return bytes(out[:size])


def maybe_unpack(buf):
    return unpack(buf) if buf[:4] == b'!SSM' else buf
