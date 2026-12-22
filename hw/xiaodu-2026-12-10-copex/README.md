# Xiaodu AC791N hardware run, 2026-12-10: `copex.ppi` modes and ISA edge-case probes

Hardware probes of `copex.ppi` (modes 0..31, IEEE-754 edge cases, and fixed-point Q-format/range
sweeps) and several open items from [docs/GAPS.md](../../docs/GAPS.md).

**Unit and access:**
- Xiaodu smart speaker PCB with a JieLi AC791N (WL82) SoC running at 320 MHz.
- Compiled into an open-source application firmware image and triggered interactively over USB CDC
  serial (`run_copex_probe()` and `run_isa_gap_probe()`).
- No vendor firmware or flash dumps are included.

**Files:**
- [probe.cpp](probe.cpp): standalone C++ source of the probe functions (using raw `.short`
  instruction encodings).
- [capture.log](capture.log): raw serial capture from the run (three interleaved background audio
  status lines omitted).

## 1. `copex.ppi` modes 0..31 (`[COPEX]`, `[COPEX-IEEE]`, `[COPEX-FIX]`)

Each mode `m` in `0..31` is executed via `ff e1 <m> 00` (`r1_r0 = copex(r1_r0) (m)`) across five
basis vectors `V0..V4`, followed by:
- Repeatability checks on mode 15 (`Q24(1.0)` after mode 14 vs. after mode 15, and `(0x10000000, 0x08000000)`).
- 34 IEEE-754 edge cases across modes `11..14` and `22..26` (signed zero, subnormals, `Inf`, `qNaN`,
  `f2i` rounding/saturation, `i2f` truncation, `ln`/`sqrt`/`exp` out-of-domain inputs).
- 65 fixed-point Q-format, quadrant, saturation, and exponent-wrap probes across modes `0..10`.

Key observations:
- **Defined modes (0..14, 16..30):** Bit 4 selects fixed-point (`0..10`) vs. single-precision float
  (`16..26`). Modes `11..14` and `27..30` are identical single-result float/conversion ops that copy
  `s_hi` unchanged to `r_hi`.
- **Zero results (modes 1 and 4):** `V0 = (0, 0)` returns `00000000/00000000` (`hi = 0`, not `29`). (The
  [FM-1 run](../fm1-2026-12-23-copex/README.md): mode 4 does so for every `y = 0`, mode 1 for `x = y = 0` only.)
- **Float underflow wrap (modes 20, 21, 25, 26):** When a float result is too small to represent as
  normal binary32, the hardware wraps the exponent to large values rather than flushing to zero
  (also observed in FM-1 captures).
- **Undefined modes 15 and 31:** The outputs depend on prior `copex` instructions, and not only in the last bits, as
  FM-1 captures show (`hw/fm1-2026-10-24/followup-q2.jsonl`). They look like a hyperbolic CORDIC whose angle register
  is not cleared first; no run has established that.

`[COPEX] m23(Q23 1.5)` in the log is not a check of ln(1.5): mode 23 takes a float, the probe gave it a fixed-point
number, and the serial library printed `%f` literally. The FM-1 run has the logarithm's checks.

## 2. ISA gap probes (`[ISA-GAP]`)

1. **`madd.mul2.prhrhi.{ssat,usat}` 32-bit clamping:**
   - `ssat` negative overflow clamps both lanes to `0x80000000`, `psr = 0`.
   - `ssat` positive overflow clamps to `0x7fffffff`, `psr = 0`.
   - `usat` positive overflow clamps to `0xffffffff`, `psr = 0`.
2. **`ld.w.npc.r` alignment (`pc % 4 == 0` and `pc % 4 == 2`):**
   - Both `mod0(off=4)` and `mod2(off=4)` load `0xaaaa1111`, confirming
     `npc = (pc + 4) & ~3` (instruction end rounded down to a word boundary, so `pc + 2` at 2 mod 4).
3. **`push.rmask` vs. `push.rmask.c` timing:**
   - 50,000 push/pop iterations on normal stack RAM: `2943 us` plain vs. `3056 us` `(c)` (one
     measurement each; what `(c)` changes remains open).
4. **Nested blocks:**
   - `rep` containing `if`: `c=0 -> 3`, `c=1 -> 0` (works).
   - `if` containing `if`: `(0,0)->1, (0,1)->1, (1,0)->0, (1,1)->0` (inner predicate ignored).
   - `if` containing `rep`: `c=0 -> 2, c=1 -> 1` (body still runs once when outer `if` is false).
   - `rep` containing `rep` (`2 x 2`): runs `3` times (loop counters do not stack).
5. **Parallel pair `A # / B` with non-load/store `B`:**
   - `par_alu16` (`r1 = r0 + r0 # ; r2 = r1 + r1`, `a=10, b=3`): `r1 = 20, r2 = 0` (`B` silently dropped).
   - `par_alu32` (`r1 = r0 + r0 # ; r2 = r1 + 256`, `a=10, b=3`): `r1 = 20, r2 = 0` (`B` silently dropped).
6. **`rep` with register count 0:**
   - `rep(3) -> iters=3 rem=0`, `rep(1) -> iters=1 rem=0`, `rep(0) -> iters=0 rem=0` (skips body).
