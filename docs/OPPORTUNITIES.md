# LLVM Backend Improvement Opportunities vs. JieLi's Compiler

Measured comparison of the open PI32V2 LLVM backend (`pi32v2-23.1.8-3`, commit `2b707a3763f8`) against JieLi's
toolchain (`20260730.1`, clang 4.0.1) as of 2026-12-21. All evidence comes from black-box compilation (`-mcpu=r3`)
and disassembly of the resulting object files ([ORACLE.md](ORACLE.md)). Instruction IDs refer to
[`isa/pi32v2.toml`](../isa/pi32v2.toml).

## Baseline Summary

Overall, the LLVM port already beats JieLi on most code-size benchmarks, but loses at `-O2` on `m-apps-c` and on
several specific idioms, passes, and features across all corpora.

| Benchmark set | Level | Common funcs | JieLi (bytes) | LLVM (bytes) | Diff | Functions where LLVM is larger |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| `ctest.c` + `tests/corpus/*.c` | `-Os` | 974 | 15,200 | 14,218 | `-6.5%` | — |
| `ctest.c` + `tests/corpus/*.c` | `-Oz` | 974 | 15,142 | 14,216 | `-6.1%` | — |
| `ctest.c` + `tests/corpus/*.c` | `-O2` | 974 | 16,686 | 15,310 | `-8.2%` | — |
| `m-apps-c` firmware (19 files) | `-Os` | 183 | 41,792 | 39,990 | `-4.3%` | 62 funcs (`+656 B`) |
| `m-apps-c` firmware (19 files) | `-O2` | 142 | 57,702 | 61,088 | **`+5.9%`** | 70 funcs (`+5,278 B`) |
| LOOM-8 DSP (6 files) | `-Os` | — | 132,434 | 110,764 | `-16.4%` | `bass303` helpers (`+236 B` max) |
| LOOM-8 DSP (6 files) | `-O2` | — | 148,862 | 139,630 | `-6.2%` | `d909.c` (`+1.2%`), `drumline_choke` (`+492 B`) |
| Csmith (80 random programs) | `-Os` | 85 | 158,890 | 122,560 | `-22.9%` | 5 funcs (`+28 B`) |
| Csmith (80 random programs) | `-O2` | 79 | 205,996 | 161,642 | `-21.5%` | 1 func (`+2 B`) |

---

## 1. Missing or Under-Matched Instructions

### 1.1 Bitfield insert (`insert.rrii`, `insert.rrii.p`) without an explicit `AND`

- **Measured gap:** `m-apps-c` emits `insert(...)` **74 times** under JieLi vs. **1 time** under LLVM at `-O2`
  (**40 vs. 1** at `-Os`). Csmith emits **29 vs. 8** at `-O2`.
- **Cause:** `PI32V2ISelDAGToDAG.cpp` (`selectInsert`) only matches `X | ((B & mask) << P)` and
  `X | ((B << P) & mask)`. It skips plain `X | (B << P)` when `B` is already narrow (e.g., `zextloadi8`,
  `zextloadi16`, `AssertZext`) or when `P + L == 32` (`(uint32_t)a | ((uint32_t)b << 16)`), where there is no
  `ISD::AND` node in the DAG.
- **Impact:** Byte-packing (`pack4`) takes **4 instructions (4 cycles)** in JieLi (`insert.rrii` x 3 + `rts`) vs.
  **7 instructions (7 cycles)** in LLVM (`shl` + `or` x 3 + `rts`). In memory-packing loops (`pack4_mem`,
  `mp3/decoder.c`, `kit/fat.c`), JieLi also pairs `insert.rrii.p` (`#`) directly with the next 16-bit byte load.
- **Fix:** Add an `ISD::SHL` arm to `selectInsert` using `CurDAG->MaskedValueIsZero(X, ...)` and known-zero bits of
  `B` (or `P + L == 32`).

### 1.2 Modified-immediate subtract (`sub.modimm.rri`)

- **Measured gap:** `digisophie.c:ds_fold_block` (`-Os`) is `+24 B` (`+23.5%`) larger in LLVM; micro-probe
  `x - 0x8000u` is **6 B** in JieLi vs. **8 B** (+1 register) in LLVM.
- **Cause:** `PI32V2InstrInfo.td` selects `add.modimm.rri` and `rsub.modimm.rri`, but has no pattern for
  `(add GPR:$a, neg_modimm:$n)` -> `SUB_MODIMM_RRI`. Because LLVM canonicalizes `sub x, 0x8000` to `add x, -0x8000`
  (`0xFFFF8000`, which is not a `modimm`), it materializes `-32768` into a register and emits a register add.
- **Fix:** Add a `neg_modimm` leaf predicate (matching `-n` where `n` is a `modimm` and not already `simm14`) and
  select `SUB_MODIMM_RRI`.

### 1.3 Modified-immediate relational/equality compares (`if.*.ri.modimm`, `b*.ri.l.modimm`)

- **Measured gap:** Micro-probes `x >= 65536u` and `x == 0x10000u` are **12 B vs. 14 B** and burn an extra
  register. Combined with §1.2 in `ds_fold_block`, materializing `0x10000` and `-32768` pushes the loop into
  `r8..r9`, widening the prologue push and forcing 32-bit encodings inside the hot loop.
- **Cause:** `PI32V2InstrInfo.td` only uses `modimm` for bit-test branches (`beq.and.modimm.ri.l`,
  `bne.and.modimm.ri.l`), not for `if.eq.ri.modimm` / `if.ge.ri.modimm` / `bge.ri.l.modimm` etc.
- **Fix:** Add `modimm` compare patterns for branches, selects, and `if` blocks.

### 1.4 64-bit pair loads and stores (`ld.d.l`, `st.d.l`, `ld.d.sp.l`, `st.d.sp.l`, `ld.d.pin.l`)

- **Measured gap:**
  - `m-apps-c`: **87 vs. 0** at `-O2` (**37 vs. 0** at `-Os`).
  - Csmith (80 progs): **10,370 vs. 0** at `-O2` (**6,532 vs. 0** at `-Os`), contributing to **+8,921** more
    `[sp+...]` instructions in LLVM.
  - LOOM-8 `efx.c:efx_send_reset` (`-O2`): **150 B vs. 316 B** (`+110.7%`), where JieLi pairs adjacent zero stores
    into `d[r4+off] = r7_r6`.
  - `tests/corpus/e_loop.c:sum64` (`-Os`): **30 B vs. 40 B** (`+33%`), where JieLi uses `r5_r4 = d[r3++=8]`.
- **Impact:** For offsets outside 16-bit `[r+n]` / `[sp+n]` reach or registers `r8..r15`, one 4-byte `d[...]`
  replaces two 4-byte word accesses (half the code size). Note that hardware timing measurements
  ([LLVM.md](LLVM.md#speed)) show `d[...]` takes the same cycles as two word accesses, so this is primarily a
  code-size and instruction-fetch/decode win.

### 1.5 64-bit pair rotates (`ror.pi`, `ror.pr`)

- **Measured gap:**
  - `tests/corpus/e_rot.c:rr64`: **6 B** (`r1_r0 <>= r2; rts`) vs. **28 B** (`+367%`, pushes `{r5, r4}` and runs two
    pair shifts, `0x40 - r2`, and two ORs).
  - `tests/corpus/e_rot.c:rl64`: **6 B** (`r1_r0 <>= 59; rts`) vs. **16 B** (`+167%`).
- **Fix:** Match `ISD::ROTR` / `ISD::ROTL` (or `ISD::FSHR` / `ISD::FSHL` with equal inputs) on `i64` to
  `ror.pi` / `ror.pr`.

### 1.6 64-bit comparisons via `psr` (`sub.rrr`, `subc.rrr`, `mov.r_sr`)

- **Measured gap:**
  - `tests/corpus/e_c64.c:ubr64`: **22 B vs. 38 B** (`+73%`).
  - `tests/corpus/e_c64.c:br64`: **26 B vs. 38 B** (`+46%`).
  - Csmith (`-Os`): `mov.r_sr` (`= psr`) **42 vs. 0**.
- **Cause:** LLVM expands 64-bit `<` / `>=` into three sequential `if` blocks that build booleans in two
  callee-saved registers (`r4`, `r5`). JieLi computes `sub` + `subc`, reads `psr`, and tests `C` (bit 1, unsigned)
  or `N ^ V` (bits 3 and 0, signed) directly.

### 1.7 2-byte pair moves (`mov.pair`) and 2-byte pair zero (`li.zero_pair`)

- **Measured gap:**
  - `tools/llvm/ctest.c:g_dmix` (`-Os`): `+12 B` from six `r4 = r0; r5 = r1` pairs where JieLi emits 2-byte
    `r5_r4 = r1_r0`.
  - Csmith (`-O2`): `mov.pair` **203 vs. 13**.
  - `m-apps-c`: `li.zero_pair` **22 vs. 0** (`-Os`), **21 vs. 0** (`-O2`).
- **Cause:** Split `i64` and soft-float `double` values are lowered to independent `i32` copies/zeros, missing
  both 2-byte pair forms. A late peephole or pair-copy combiner can fold adjacent aligned-pair moves/zeros.

### 1.8 Register-stride post-increment (`ld.w.pi.l`) and multi-register load/store (`ldm.post1`, `stm.post1`)

- **Measured gap:**
  - `tests/corpus/e_ldm.c:step` (`-Oz`): **26 B vs. 38 B** (`+46%`); `stride_sum`: **24 B vs. 32 B** (`+33%`).
    JieLi emits `r5 = [r0++=r1]`, avoiding explicit pointer increments and post-loop pointer reconstruction.
  - `cond_2stores`: **16 B vs. 20 B** (`[r1+] = {r3, r0}`); `m-apps-c`: **3 vs. 0**.

---

## 2. Optimization Pass & Heuristic Regressions

### 2.1 Spilling single-use 6-byte constants under `-Os`

- **Measured gap:** On LOOM-8 at `-Os`:
  - `bass303.c:run_decim`: **252 B -> 488 B (`+93.7%`)**, stack frame **12 B -> 60 B**.
  - `bass303.c:run_post`: **212 B -> 356 B (`+67.9%`)**.
  - `bass303.c:run_amp`: **122 B -> 206 B (`+68.9%`)**.
- **Cause:** `PI32V2InstrInfo::isReMaterializableImpl` unconditionally returns `false` for `LI_U32` and
  `LI_MODIMM` when `hasOptSize()` is set. MachineLICM hoists loop-invariant float constants out of high-pressure
  DSP loops; register allocation then spills each constant to the stack (`li.u32` 6 B + store 2 B + reload 2 B =
  **10 B** and a 2-cycle load vs. **6 B** and 1 cycle if rematerialized inline). For `LI_MODIMM` (4 B), spilling
  (4 B + 2 B + 2 B = 8 B) is always worse for both size and speed.
- **Fix:** Allow rematerializing `LI_MODIMM` unconditionally, and allow rematerializing `LI_U32` when it has a
  single use (or prevent MachineLICM from hoisting `LI_U32` when register pressure is high).

### 2.2 Excess 6-byte `li.u32` rematerialization and loop unrolling at `-O2`

- **Measured gap:**
  - `m-apps-c` at `-O2`: LLVM emits **+280** more 6-byte instructions than JieLi (`1,154 vs. 874`, including `+68`
    `li.u32` in `kit/fat.c` and `+60` in `apps/mp3/decoder.c`), driving most of the `+5.9%` `-O2` size regression.
  - LOOM-8 `drumline.c:drumline_choke` (`-O2`): **70 B -> 562 B (`+702.9%`)** — LLVM fully unrolls an 8-iteration
    loop and rematerializes 6-byte float constants inside every unrolled copy.
- **Cause:** Default LLVM 23 `-O2` unroll thresholds combined with unconditional `LI_U32` rematerialization at
  `-O2` and weaker file-local global merging (`kit/fat.c:next` uses 4 `li.u32` vs. JieLi's 2).

### 2.3 Inline `memcpy` / `memset` expansion at `-O2`

- **Measured gap:** `tests/corpus/e_mem2.c:m16` (`memset(p, 0, 16)`): **8 B** (`goto memset`) in JieLi vs. **36 B**
  (16 byte stores) in LLVM; `e_ldm.c:cp` (24-byte `memcpy`): **6 B** vs. **26 B**.
- **Note:** Faster when unrolled, but hurts flash budget at `-O2`; JieLi also offers `-mllvm -pi32v2-enable-rep-memop`
  to emit a compact 6-byte `rep` loop for constant sizes up to 32 elements.

### 2.4 Duplicated `if` blocks / speculative execution vs. single `if (...) { ... } else { ... }`

- **Measured gap:**
  - `m-apps-c`: `if` blocks **214 vs. 247** (`-Os`), **324 vs. 370** (`-O2`).
  - `bass303.c:bass303_cutoff_hz` (`-Os`): **46 B -> 64 B (`+39.1%`)** — LLVM speculates *both* `itof`+`mul.f` and
    `utof`+`mul.f` and emits two separate `ifs (r0 <= 63)` blocks, whereas JieLi uses one `ifs ... { ... } else { ... }`
    and runs only one arm.
  - `kit/log.c:app_log` (`-Os` `+52 B`, `-O2` `+282 B`): three separate `if (r0 == 48)` blocks vs. JieLi's single
    `if/else`.
  - `cond_2stores`: two conditional branches on `r0 != 0` + extra `r4` save vs. one `if/else`.
- **Fix:** Tighten speculation cost in `PI32V2TTIImpl` (float converts/multiplies should not be speculated) and
  teach `PI32V2IfBlocks` (or a peephole) to merge adjacent `if` blocks testing the same condition.

### 2.5 Fewer `tbb` / `tbh` jump tables at `-O2`

- **Measured gap:** `m-apps-c` at `-O2` emits **19** `tbb`/`tbh` jump tables in JieLi vs. **5** in LLVM.
  `kit/fat.c:fat_long_name_ok` is **132 B** (`tbb`) in JieLi vs. **340 B** (`+157.6%`, branch tree) in LLVM.
- **Cause:** Generic LLVM jump-table density/entry thresholds do not reflect how compact 1-byte `tbb` tables are on
  PI32V2. Tuning `setMinimumJumpTableEntries` / `JumpTableDensity` for PI32V2 would recover these.

### 2.6 Register pressure across calls (scheduling work after calls)

- **Measured gap:**
  - `tests/corpus/f_frames.c:manylive` (`-O2`): **96 B vs. 114 B** — LLVM loads 12 words into `r4..r15`, pushes
    `{rets, r15-r4}` (12 callee-saved registers), calls `ext`, then adds them. JieLi computes the sum *before*
    `call ext` and saves only `{rets, r4}`.
  - Micro-probe `keep64` (`-O2`): LLVM saves 6 input words in `r4..r9` across `clobber()` instead of summing first.

### 2.7 Missed conditional tail calls

- **Measured gap:** `tools/llvm/ctest.c:f_tail` (`b > 0 ? tailee(a, b) : tailee(b ^ a, a)`): **14 B** leaf function
  in JieLi (`ifs (r1 < 1) { ... }; goto tailee`) vs. **24 B** in LLVM (pushes `rets`, two `call tailee` + two
  `pc = [sp++]`).

### 2.8 Post-increment addressing disabled at `-O2`

- **Measured gap:** `PI32V2TargetTransformInfo.h` returns `AMK_None` outside `hasOptSize()` (to avoid spilling
  per-array pointers in multi-array DSP loops), costing `-28` `postinc_imm` and `-6` `postinc_reg_stride` in
  `m-apps-c` at `-O2`. Single-pointer loops (and `ds_fold_block` even at `-Os`) still miss `[r0++=4]`.

---

## 3. Large Stack Frames (> 4 KB)

Seen in `m-apps-c` `apps/mp3/decoder.c:mp3dec_decode_frame` (16.9 KB frame, `+2,094 B` / `+15.6%` overall at `-O2`):

1. **Prologue / epilogue SP adjustment** (`PI32V2FrameLowering.cpp:adjustSP`): repeats 4-byte `sp += -4096` linearly
   (5 instructions = 18 B each way for 16.9 KB; 8 instructions = 32 B each way for 32 KB). JieLi uses
   `r4 = -16904; r5 = sp; r4 += r5; sp = r4` (14 B constant size up to 32 KB, 16 B beyond).
2. **Far frame-slot addressing** (`PI32V2RegisterInfo.cpp:Address`): when `PSR` is dead, repeats `r = r + 8188`
   linearly (`r4 = sp; r4 += 8188; r4 += 8188; r4 += 544; r4 = [r4+0]` = 18 B, 5 insns). JieLi uses
   `r2 = sp #; ...; r3 = 16956; r0 = [r2+r3]` (12 B, 3 insns, and pairs `r2 = sp #`).

---

## 4. Missing Compiler, Assembler, and Target Features

| Feature | JieLi | LLVM (`23.1.8-3`) |
| --- | --- | --- |
| **`-fPIC` / FDPIC** | Emits `r15`-relative `R_PI32V2_GOT16`, `R_PI32V2_GOTFUNCDESC16`, function descriptors | Silently ignored; emits absolute `R_PI32V2_MOV_ABS32` |
| **Assembler `@` reloc modifiers** | Supports `sym@PI32V2GOT`, etc. | Not parsed ([LLVM.md](LLVM.md#known-differences-from-jielis-assembler)) |
| **`-mllvm -pi32v2-fixed-r15`** | Reserves `r15` | Not implemented |
| **`-mllvm -pi32v2-enable-rep-memop`** | Emits `rep` loops for constant `memcpy`/`memset` | Not implemented |
| **64-bit atomics** | Supported via `__atomic_*` / runtime | `setMaxAtomicSizeInBitsSupported(32)` only ([LLVM.md](LLVM.md#status)) |
| **Chip hazard warnings (`--chip ac791n`)** | — (hardware errata table in `PI32V2HwGen.inc`) | Table generated, assembler diagnostics not wired up yet |

---

## 5. Non-Issues / Intentional Differences

- **`__builtin_pi32v2_popcount`** (`e_b_popcount.c:f`, `+30 B`): LLVM intentionally expands popcount in software
  because AC791N hardware executes `popcnt.rr` as a no-op ([LLVM.md](LLVM.md#code-size)).
- **`e_simd.c:vadd4` / `vaddb`** (`+28 B`): JieLi's clang 4.0.1 truncates `<4 x i16>` returns; LLVM's `sret`
  lowering is larger because it is correct.

---

## 6. Suggested Priority Order

1. **Quick wins (small, localized changes with immediate firmware payoff):**
   - Broaden `selectInsert` (`insert.rrii` / `insert.rrii.p`) to plain `or(x, shl(y, p))`.
   - Add `SUB_MODIMM_RRI` and `modimm` compare/branch/`if`-block patterns.
   - Fix `LI_U32` / `LI_MODIMM` rematerialization under `-Os` (stop spilling single-use float constants in DSP loops).
   - Add `ror.pi` / `ror.pr`, `mov.pair`, and `li.zero_pair` selection/combining.
   - Cap `adjustSP` and far `Address` chains for frames > 8 KB.
2. **Medium effort (bigger codegen improvements):**
   - 64-bit comparisons via `sub; subc; psr`.
   - 64-bit `d[r+off]` / `d[sp+off]` / `d[r++=8]` load/store selection and adjacent-store pairing.
   - Tune `-O2` jump-table density (`tbb`), loop unrolling, `if/else` merging / speculation cost, and pre-call
     scheduling.
   - Register-stride post-increment (`ld.w.pi.l`) and `ldm.post1` / `stm.post1`.
3. **Feature parity (when needed by consumers):**
   - `-fPIC` / FDPIC + `@` relocation syntax + `-pi32v2-fixed-r15`.
   - 64-bit atomics, `-pi32v2-enable-rep-memop`, and `ac791n` hazard diagnostics.
