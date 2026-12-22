# `copex`: the CORDIC unit

One instruction, `r1_r0 = copex(r1_r0) (n)` (table entry `copex.ppi`), computes sines, angles, exponentials,
logarithms, square roots and more, in 18 cycles. It is the AC791N's (`-mcpu=ac791n`, and `r3`); the generic CPU does
not have it. JieLi does not document it: this page is from running it, on a Xiaodu board by jumkey
([hw/xiaodu-2026-12-10-copex](../hw/xiaodu-2026-12-10-copex/README.md)) and on an FM-1
([hw/fm1-2026-12-23-copex](../hw/fm1-2026-12-23-copex/README.md)).

From C, include `pi32v2_copex.h` (LLVM toolchain, from `pi32v2-23.1.8-5`):

```c
#include <pi32v2_copex.h>
float s = copex_sinf(x);                    /* 20 cycles; sinf takes 276 */
copex_sincosf(x, &s, &c);                   /* both with one copex */
unsigned long long r = __builtin_pi32v2_copex(pair, COPEX_FIX_LOG);     /* any mode */
```

Or let the compiler do it: with `-ffast-math`, or `-fapprox-func -fno-math-errno` for this alone, `sinf`, `cosf`, `tanf`,
`expf`, `exp2f`, `exp10f`, `logf`, `log2f`, `log10f`, `powf`, `tanhf`, `sqrtf`, `hypotf` and `atan2f` themselves become
`copex` functions of the toolchain's runtime ([TOOLCHAIN.md](TOOLCHAIN.md#fast-math)). Those take every argument; the
header's are inline and about twice as fast, but only for the arguments that they name.

The header says for which arguments each function is good, and how good. They are for signal processing: no NaN, no
infinity, about 22 good bits. `sqrtf` of the toolchain's `libm.a` uses `copex` too and is exact.

## Modes

The mode is `n & 31`; the other bits of `n` do nothing. `x` is the even word of the source pair, `y` the odd one. The
result is a pair too. K = 1.646760 and H = 0.828159 are the gains of the circular and the hyperbolic CORDIC: multiply
by 0.6072529 or 1.2074971 to be rid of them.

| Integers | Floats | Computes | Good for |
| --- | --- | --- | --- |
| 0 | 16 | cos(πx), sin(πx) | integers: every x; floats: tried to 2^7, they lose digits as x grows |
| 1 | 17, 18 (odd word) | atan2(y, x) / π, all four quadrants | |
| 2 | 17, 18 (even word) | K √(x² + y²) | |
| 3 | 19 | cosh(x), sinh(x) | \|x\| up to 1.11 |
| 4 | 21 (odd word) | atanh(y / x) (the integer mode uses \|x\|) | \|y / x\| up to 0.8 |
| 5 | 21 (even word) | H √(x² − y²) | \|y / x\| up to 0.8 |
| 6 | 22 | exp(x) | −32 ≤ x < 32 |
| 7 | 23 | ln(x · 2^−y); floats: ln(x) | integers: 0 ≤ y < 64 tried; floats: 2^−65 ≤ x < 2^63 |
| 8 | 24 | H √(x · 2^−y); floats: H √x | x ≥ 0; integers: 0 ≤ y < 64 tried |
| 9 | 25 | x · y | |
| 10 | 26 | y / x | x ≠ 0 |

Mode 20 is 21, except that it gives 0 and 0 when y is 0. 17 and 18 are the same.

Modes 11 to 14 have one result, in the even word, and copy y to the odd word. 27 to 30 are the same four.

| Mode | Computes |
| --- | --- |
| 11, 27 | float x + y |
| 12, 28 | float y − x |
| 13, 29 | float to integer: floor(x + 0.5), saturated (2.5 gives 3, −1.5 gives −1) |
| 14, 30 | integer to float, towards zero |

**15 and 31 are no operation of any use**: their result depends on the `copex` before. The assembler warns about them.

## Number formats of the integer modes

- Angles and exponents (x of 0, 3 and 6) have 24 fraction bits: 1.0 is `0x01000000`.
- The results of 0, 1, 3 and 4 have 29: 1.0 is `0x20000000`. 1 and 4 put 29 in the odd word, or 0 with a result of 0
  (mode 1 for x = y = 0, mode 4 for y = 0). The result of 7 has 24, and 24 in the odd word.
- 2, 5, 6, 8, 9 and 10 give a mantissa in the even word and the number of its fraction bits in the **low byte** of the
  odd word, a signed number: the value is `even / 2^(int8_t)odd`. The bytes above it are not a sign extension (exp(−1)
  gives `0x178b564b`, `0xffffff1e`: 30 fraction bits).
- x and y of 1, 2, 4, 5, 9 and 10 are plain integers. x = −2³¹ gives wrong results in modes 1, 2 and 5.

## Accuracy

Against the formulas, on about 85 inputs in the domain of each mode: the float results are within 2.5·10⁻⁷ of the value,
relative; those that go through zero (sine and cosine, angles, sinh, atanh, logarithms near 1) are within 2.5·10⁻⁷ or
so absolute, so small ones have fewer good digits. The integer results are good to 2.5·10⁻⁷ too, products to 6·10⁻⁷ and
logarithms to 4·10⁻⁷. The conversions are exact.

## Not IEEE 754

- Infinities, NaNs and subnormals are taken as ordinary numbers of their bit patterns; −0 is one too (√(−0) gives
  1.3·10⁻¹⁹), +0 is 0.
- A result past either end of the range of a float wraps to the other: a product too small to represent is huge.
- **Modes 11, 12, 17, 18, 20, 21, 27 and 28 are wrong when the exponents of x and y differ by 32 or more.** The smaller number
  is shifted by the difference modulo 32: 2³² + 1 gives about 2³³. `add.f` and `sub.f` of the FPU do not have this, and are faster.
- `ln` of a float below 2^−65 or from 2^63 up is off by 128 ln 2, with the wrong sign. ln(+0) is −infinity.

## Time, cores and interrupts

- 18 cycles for modes 0 to 10 and 16 to 26, 5 for 11 to 14 and 27 to 30; no less when the next instruction does not need the
  result. So the unit is of no use for a sum or a product, and mode 26 is not a faster division.
- The defined modes keep no state that an interrupt handler would have to save: with a timer interrupt using `copex` in
  its handler at 40 kHz, 3.8 million results outside it were right, and so were the handler's. (15 and 31 were not in
  that test: their results do depend on what ran before.)
- Each core has its own unit: both cores ran `copex` at the same time at full speed, every result right.
- `copex.ppi.p`, the form for a parallel pair, was not run.
