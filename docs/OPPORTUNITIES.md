# Where the LLVM backend trails JieLi's compiler

What JieLi's compiler (`20260730.1`, clang 4.0.1) still does better than the open LLVM backend, and what was
tried and is not worth doing. Both are used as black boxes ([ORACLE.md](ORACLE.md)): C in, object files out.
Instruction ids refer to [`isa/pi32v2.toml`](../isa/pi32v2.toml).

Measured on 2026-12-22 with the backend after the `pi32v2-codegen-wins`, `pi32v2-speed` and `pi32v2-inline`
branches (LLVM 23.1.8), `-mcpu=r3 -ffp-contract=off`.

## Where things stand

609 C files of public FM-1 firmware that every compiler builds:

| Level | JieLi (bytes) | `23.1.8-3` | Now | Now against JieLi |
| --- | ---: | ---: | ---: | ---: |
| `-Os` | 816,124 | 750,402 | 743,336 | -8.9 % |
| `-O2` | 1,133,914 | 1,140,586 | 986,104 | -13.0 % |

The code is smaller but not made of fewer instructions: at `-Os` it has about 8 % more than JieLi's, more of them
16 bits wide.

On an FM-1, 36 small loops and two ciphers, in cycles per item (lower is better). Most of the 36 are within one
cycle of JieLi's or faster; these are the ones where it was ahead of `23.1.8-3`:

| Kernel | Level | JieLi | `23.1.8-3` | Now |
| --- | --- | ---: | ---: | ---: |
| insertion sort | `-O2` | 215 | 242 | 216 |
| insertion sort | `-Os` | 200 | 220 | 220 |
| 64-bit minimum search | `-Os` | 23.9 | 28.9 | 24.0 |
| binary search | `-O2` | 180 | 208 | 199 |
| ring buffer | `-Os` | 19.1 | 22.0 | 22.0 |
| pack 4 bytes to a word | `-O2` | 18.0 | 21.0 | 19.0 |
| SHAKE permutation | `-Os` | 20,965 | 26,518 | 21,323 |
| SHAKE permutation | `-O2` | 20,968 | 22,930 | 17,447 |

The same loop at another address can differ by 6 % (a 16-tap filter: 248 or 263 cycles), so compare the code before
believing a small difference.

## Open gaps, most useful first

### Too many pointers in a loop

Loop strength reduction keeps a stepped pointer for each access where JieLi's compiler keeps one index and uses
`[base+index<<2]`: at `-Os` 5,563 register-indexed accesses against our 2,418. The extra pointers cost registers, and
in a full loop they are spilled. `sort` at `-Os` is the small case; in the firmware `chord_change` (460 against 548
bytes) and `long_term_synthesis` (1,206 against 1,564) lose the most. Asking for no post-increment at all makes the
code larger overall (+0.26 %) and `sort` slower, so this needs a better cost per loop.

### `if` with an `else` part

For a loop such as a binary search, the two assignments become two `if` blocks on opposite conditions. One block with
an `else` part does both: 11 % of that loop.

### Extending a byte that is already extended

A byte load clears the upper bits, but an extension follows it when the value crosses a block or a `phi`: 209 times
directly after the load at `-O2`, against 9.

### Loops that end in two jumps

`if (x == 0) goto out; goto top` at the bottom of a loop, instead of `if (x != 0) goto top`, which `dbnz` could then
replace. Rare (9 places at `-Os`), but the ring buffer above is one of them.

### Smaller ones

| Probe | JieLi | LLVM | What is missing |
| --- | ---: | ---: | --- |
| `tests/corpus/e_ldm.c:step`, `-Oz` | 26 B | 38 B | `r = [p++=r1]`, a step in a register (`ld.w.pi.l`) |
| `tools/llvm/ctest.c:f_tail`, `-Os` | 14 B | 24 B | one tail call for both arms of a condition |
| `tests/corpus/f_frames.c:manylive`, `-O2` | 96 B | 114 B | work done before a call, so less is saved across it |
| `tests/corpus/e_loop.c:sum64`, `-Os` | 30 B | 40 B | `d[r++=8]`, a 64-bit load with a step |

### Features

- `-fPIC`: accepted, but the code has absolute `R_PI32V2_MOV_ABS32` addresses; JieLi's compiler goes through `r15`
  (`R_PI32V2_GOT16`). The assembler does not parse the `@` relocation modifiers either.
- C++ exceptions: the unwind tables now say where registers were saved ([LLVM.md](LLVM.md#testing-compiled-code)),
  but there is no unwinder for the target, and nobody has tried one.
- 64-bit atomics are library calls ([LLVM.md](LLVM.md#status)).

## Tried or measured, and not worth it

- **`d[sp+n]` for spills** (`ld.d.sp.l`, `st.d.sp.l`). JieLi's compiler uses it a lot. Merging neighbouring stack
  accesses would save at most 0.11 % at `-Os` and 0.03 % at `-O2`, and one takes as long as two word accesses
  ([LLVM.md](LLVM.md#speed)). The slow 64-bit code came from the instruction order, which is fixed.
- **More jump tables.** The backend already makes more of them than JieLi's compiler (125 against 94 at `-Os`).
  Lowering the density limit at `-O2` adds code.
- **`bass303.c`.** `run_decim` and `run_post` are much larger than JieLi's because the source asks clang for
  `unroll_count(2)`, which JieLi's compiler does not follow at `-Os`. Without the pragma they are 252 against 252 and
  176 against 212 bytes.
- **Merging neighbouring `if` blocks** on one condition: no function changed. Merging selects is worth it, for 64-bit
  values.
- **Setting `sp` through two registers** for frames over 12 KB: 8 bytes in one function, and unsafe in an interrupt
  function with arguments.
- **Less unrolling at `-O2`.** The backend stops at five sixths of LLVM's limit. Two thirds makes the corpus another
  1.9 % smaller, but three drum bus settings, a 303 waveform and two reverbs of LOOM-8 then take 1.7-2.9 % longer than
  with `23.1.8-3` on an FM-1. At five sixths its 28 measured routines are fastest together: 2.0 % less time than with
  `23.1.8-3`, against 1.4 % at two thirds.
- **A lower inline limit for every call at `-O2`.** The backend uses a third of LLVM's limit (75) only where a call
  costs little: outside loops, or for a function with a loop of its own. That is 11 % of the corpus, and the 28 LOOM-8
  routines on an FM-1 take at most 0.7 % longer for it. A limit of 100 everywhere saves 11.4 %, but one Ripple drum
  voice then takes 8.5 % longer and another voice 3.6 % (simulated).
- **Shorter forms for fields far into a structure.** The accesses near each other already share a stepped base, and
  since `pi32v2-inline` so do `[r+n] += r` and its like, which had an add each. What is left is 0.2 % at most:
  of the 10,787 32-bit loads and stores at `-Os` with `23.1.8-3`, 4,656 have a small offset and are wide only because
  a register is above `r7`. JieLi's compiler has 13,440, of which 9,601 for that reason.

## Differences that are meant

- `__builtin_pi32v2_popcount` is computed in software: on AC791N `popcnt.rr` does nothing
  ([LLVM.md](LLVM.md#code-size)).
