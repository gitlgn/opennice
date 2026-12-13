# SPDX-License-Identifier: GPL-3.0-or-later
"""The sine and cosine of the native program (engine/nmath.c): the same formulas give the same bits."""
import math

H = float.fromhex
SIN = [H('-0x1.5555555555555p-3'), H('0x1.1111111111111p-7'), H('-0x1.a01a01a01a01ap-13'), H('0x1.71de3a556c734p-19'),
       H('-0x1.ae64567f544e4p-26'), H('0x1.6124613a86d09p-33'), H('-0x1.ae7f3e733b81fp-41'), H('0x1.952c77030ad4ap-49')]
COS = [H('0x1.5555555555555p-5'), H('-0x1.6c16c16c16c17p-10'), H('0x1.a01a01a01a01ap-16'), H('-0x1.27e4fb7789f5cp-22'),
       H('0x1.1eed8eff8d898p-29'), H('-0x1.93974a8c07c9dp-37'), H('0x1.ae7f3e733b81fp-45'), H('-0x1.6827863b97d97p-53')]


def _sin(r):
    z, p = r * r, SIN[7]
    for k in range(6, -1, -1):
        p = p * z + SIN[k]
    return r + r * z * p


def _cos(r):
    z, p = r * r, COS[7]
    h = 0.5 * z
    w = 1.0 - h
    for k in range(6, -1, -1):
        p = p * z + COS[k]
    return w + (((1.0 - w) - h) + z * z * p)


def _turn(x, quarter):
    if not -1e15 < x < 1e15:
        return math.nan
    n = float(math.floor(x * H('0x1.45f306dc9c883p-1') + 0.5))
    r = ((x - n * H('0x1.921fb54400000p+0')) - n * H('0x1.0b4611a600000p-34')) - n * H('0x1.3198a2e037073p-69')
    quarter += int(n - 4.0 * math.floor(n * 0.25))
    x = _cos(r) if quarter & 1 else _sin(r)
    return -x if quarter & 2 else x


class Math:
    """Stands in for the module math in the Python port when it is compared with the native program."""

    def __getattr__(self, name):
        return getattr(math, name)

    @staticmethod
    def sin(x):
        return _turn(x, 0)

    @staticmethod
    def cos(x):
        return _turn(x, 1)
