# FM-1 hardware run, 2026-12-23: `copex` against its formulas

**Unit:** M-VAVE FM-1 (AC791N), CPU0 at 96 MHz as the boot loader leaves it (the timer counts 24 MHz). RAM applications
(`m-flasher run-ram`) built with clang of the pi32v2 LLVM fork and picolibc; nothing was written to flash.

jumkey's [run on a Xiaodu board](../xiaodu-2026-12-10-copex/README.md) established the modes. This one checks the
formulas on more inputs, looks for where they stop, and measures the time. [docs/COPEX.md](../../docs/COPEX.md) has the
result of both.

| File | What |
| --- | --- |
| [capture.c](capture.c), [capture.txt](capture.txt) | 110 inputs for each mode 0..30 except 15: the edges, then pseudo-random numbers |
| [verify.py](verify.py) | compares them with the formulas; exits 1 on a miss |
| [range.c](range.c), [range.txt](range.txt), [range.py](range.py) | the float modes on two inputs of each of the 256 exponents, and the cost of a `copex` |
| [shared.c](shared.c), [shared.txt](shared.txt) | `copex` in an interrupt handler, on both cores, and both |

## What it adds

- **All modes follow the formulas** within about 2.5e-7 (`python3 verify.py`; 6e-7 for products of integers).
- **A difference of 32 or more between the exponents** makes modes 11, 12, 17, 18, 20, 21, 27 and 28 wrong. Shifting the
  smaller operand by the difference modulo 32 gives the captured values exactly for 11 and 12.
- **Ranges** (`python3 range.py`): `ln` (23) is right for 2^-65 <= x < 2^63 only; below and above it is 128 ln 2 off.
  Square root, length and angle are right for every normal number tried except lengths near the top of the range.
- **Mode 20 gives 0, 0 for y = 0**, where 21 gives H abs(x) and about 0. Otherwise the two agree.
- **Mode 4 gives 0, 0 for every y = 0**, mode 1 only for x = y = 0 (its other zero angles are 5 units, with 29).
- **Only the low byte of the odd result is the scale** of modes 2, 5, 6, 8, 9 and 10.
- **18 cycles** each (18.5 with the loop around four of them), dependent on each other or not, and 5 for the float
  additions and conversions (11 to 14 and 27 to 30).
- **Interrupts and cores** (`shared.txt`): 3,840,000 results (30 modes, 128 inputs) in each case, none wrong: alone, with
  70,581 timer interrupts whose handler uses `copex` too, with CPU1 doing the same work, and with both. 4096 `copex`
  take 19,202 ticks alone, and 19,202 and 19,201 on the two cores at once.
