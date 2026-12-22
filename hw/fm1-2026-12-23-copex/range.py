# SPDX-FileCopyrightText: 2026 Julius Vitkauskas
# SPDX-License-Identifier: MIT-0
"""From range.txt: for which exponents of the even source word each float mode follows its formula (- : the formula
is not defined there), and the cycles of a copex."""
import sys
from pathlib import Path

import verify

verify.normal = lambda *us: True


def good(mode, x, y, lo, hi):
    """None outside the formula's domain"""
    try:
        want = verify.expect(mode, x, y)
    except OverflowError:
        want = None
    if want is None or x >> 23 & 255 == 255:
        return None
    for k, (got, e) in enumerate(zip(verify.results(mode, lo, hi), want)):
        absolute = mode in (16, 23) or k and mode in (17, 19, 21)
        if e is not None and not abs(got - e) <= 3e-7 * max(abs(e), 1 if absolute else 0):
            return False
    return True


def main():
    seen, costs = {}, []
    for line in (Path(__file__).parent / "range.txt").read_text().splitlines():
        if line.startswith("#"):
            continue
        mode, *w = line.split()
        mode, w = int(mode), [int(v, 16) for v in w]
        if mode >= 1000:
            costs.append((mode - 1000, w[0] * 4 / 1024, w[1] * 4 / 1024))
        else:
            seen.setdefault(mode, {}).setdefault(w[0] >> 23, []).append(good(mode, *w))
    for mode, by in seen.items():
        runs = []
        for e in range(256):
            what = "-" if None in by[e] else "right" if all(by[e]) else "WRONG"
            if runs and runs[-1][2] == what:
                runs[-1][1] = e
            else:
                runs.append([e, e, what])
        name = lambda e: "0" if e == 0 else "inf" if e == 255 else f"2^{e - 127}"
        print(f"mode {mode}: " + ", ".join(f"{name(a)}..{name(b)} {what}" for a, b, what in runs))
    for mode, same, chain in costs:
        print(f"mode {mode:2}: {same:.1f} cycles, {chain:.1f} when it takes the result of the one before")


if __name__ == "__main__":
    sys.exit(main())
