# SPDX-FileCopyrightText: 2026 Julius Vitkauskas
# SPDX-License-Identifier: MIT-0
"""Compare capture.txt with the formulas of README.md: per mode the inputs in the domain and the largest error.
A fixed-point result's error is in units of its last bits (relative to 2^30), a float's relative. Exits 1 on a miss."""
import collections
import math
import struct
import sys
from pathlib import Path

KC = math.prod(math.sqrt(1 + 4.0 ** -i) for i in range(40))
# hyperbolic: steps 1, 2, 3, 4, 4, 5, ... 13, 13, ...
KH = math.prod(math.sqrt(1 - 4.0 ** -i) for i in [*range(1, 40), 4, 13])
PI = math.pi


def f(u):
    return struct.unpack("<f", struct.pack("<I", u))[0]


def s(u, bits=32):
    u &= (1 << bits) - 1
    return u - (1 << bits) if u >> bits - 1 else u


def scaled(lo, hi):
    """the fixed-point results' pair: a mantissa and, in the low byte, the number of its fraction bits"""
    return s(lo) * 2.0 ** -s(hi, 8)


def normal(*us):
    """0, or 2^-107 to 2^107 with either sign: near the ends of the range of a float the exponent wraps"""
    return all(u == 0 or 20 <= u >> 23 & 255 < 234 for u in us)


def apart(x, y):
    """by how much two floats' exponents differ, 0 if one is 0"""
    return abs((x >> 23 & 255) - (y >> 23 & 255)) if x and y else 0


def expect(mode, x, y):
    """the even and the odd result as numbers (None: not said), or None outside the domain"""
    X, Y, a, b = s(x), s(y), f(x), f(y)
    if mode < 11 and 0x80000000 in (x, y):
        return None
    if mode & 15 in (11, 12) and apart(x, y) > 31 or mode in (17, 18, 20, 21) and apart(x, y) > 31:  # shifted by it modulo 32
        return None
    if mode in (0, 16):
        t = X / 2 ** 24 if mode == 0 else a
        return (math.cos(PI * t), math.sin(PI * t)) if mode == 0 or normal(x) and abs(t) < 2 ** 7 else None
    if mode == 1:
        return (math.atan2(Y, X) / PI, None) if x or y else None
    if mode == 2:
        return math.hypot(X, Y) * KC, None
    if mode in (3, 19):
        t = X / 2 ** 24 if mode == 3 else a
        return (math.cosh(t), math.sinh(t)) if (mode == 3 or normal(x)) and abs(t) <= 1.11 else None
    if mode in (4, 5):
        if X <= 0 or abs(Y) > .8 * X:
            return None
        return (math.atanh(Y / X), None) if mode == 4 else (math.sqrt(X * X - Y * Y) * KH, None)
    if mode in (6, 22):
        t = X / 2 ** 24 if mode == 6 else a
        return (math.exp(t), None) if (mode == 6 or normal(x)) and abs(t) < 31.99 else None
    if mode == 7:
        return (math.log(X) - Y * math.log(2), None) if X > 0 and 0 <= Y < 100 else None
    if mode == 8:
        return (math.sqrt(X * 2.0 ** -Y) * KH, None) if X >= 0 and 0 <= Y < 100 else None
    if mode == 9:
        return X * Y, None
    if mode == 10:
        return (Y / X, None) if X else None
    if mode in (13, 29):
        return (max(-2.0 ** 31, min(2.0 ** 31 - 1, math.floor(a + .5))), y) if normal(x) else None
    if mode in (14, 30):
        return math.trunc(X / 2 ** max(0, abs(X).bit_length() - 24)) * 2.0 ** max(0, abs(X).bit_length() - 24), y
    if not normal(x) or mode in (11, 12, 17, 18, 20, 21, 25, 26, 27, 28) and not normal(y):
        return None
    if mode in (11, 27):
        return a + b, y
    if mode in (12, 28):
        return b - a, y
    if mode in (17, 18):
        return (math.hypot(a, b) * KC, math.atan2(b, a) / PI) if x or y else None
    if mode in (20, 21):
        if mode == 20 and not y:  # 0, 0
            return 0, 0
        return (math.sqrt(a * a - b * b) * KH, math.atanh(b / a)) if a > 0 and abs(b) <= .8 * a else None
    if mode == 23:
        return (math.log(a), None) if a > 0 else None
    if mode == 24:
        return (math.sqrt(a) * KH, None) if a >= 0 else None
    if mode == 25:
        return a * b, None
    if mode == 26:
        return (b / a, None) if a else None


def results(mode, lo, hi):
    if mode in (0, 3):
        return s(lo) / 2 ** 29, s(hi) / 2 ** 29
    if mode in (1, 4):
        assert hi & 0xff == 29 or lo == 0
        return s(lo) / 2 ** 29, None
    if mode == 7:
        assert hi & 0xff == 24
        return s(lo) / 2 ** 24, None
    if mode < 11:
        return scaled(lo, hi), None
    if mode in (13, 29):
        return s(lo), hi
    return f(lo), hi if mode & 15 in (11, 12, 14) else f(hi)


ABSOLUTE = {0, 1, 3, 4, 7, 16}  # modes whose error is of the value; of the others, relative to it
LIMIT = {9: 6e-7, 7: 4e-7, 23: 4e-7}


def main():
    worst, count, total = collections.Counter(), collections.Counter(), collections.Counter()
    where, failed = {}, 0
    for line in (Path(__file__).parent / "capture.txt").read_text().splitlines():
        if line.startswith("#"):
            continue
        mode, *w = line.split()
        mode, (x, y, lo, hi, other) = int(mode), (int(v, 16) for v in w)
        total[mode] += 1
        want = expect(mode, x, y)
        if want is None:
            continue
        count[mode] += 1
        for i, (got, e) in enumerate(zip(results(mode, lo, hi), want)):
            if e is None:
                continue
            err = abs(got - e)
            if not math.isfinite(err) or i and mode & 15 in (11, 12, 13, 14) or mode & 15 in (13, 14):  # exact
                err = 0 if got == e else math.inf
            if mode == 23:
                err = min(err, err / max(abs(e), 1e-30))
            elif mode not in ABSOLUTE and not (i and 17 <= mode <= 21) and e:  # (the odd word: an angle, a sinh)
                err /= abs(e)
            if err > worst[mode]:
                worst[mode], where[mode] = err, line
    for mode in sorted(total):
        bad = worst[mode] > LIMIT.get(mode, 2.5e-7)
        failed |= bad
        print(f"mode {mode:2}: {count[mode]:3} of {total[mode]} in the domain, error {worst[mode]:.1e}" + (f"  <-- {where[mode]}" if bad else ""))
    return failed


if __name__ == "__main__":
    sys.exit(main())
