# SMK-37 hardware run, 2026-12-10: the parallel twins run 3 skipped, and the cost of `madd.f`

**Unit:** M-VAVE SMK-37 (AC791N, flash chip 0xEB6014), m-bootloader 2.4, firmware "SMK-37 Elite 901". Everything
ran from RAM in the chip's download mode (`m-flasher run-ram`); nothing was written to flash. The runner's self-test
passed first (38 of 38 cases).

## 1. 50 parallel twins

[Run 3](../fm1-2026-10-24-v3/README.md) tested 282 twins. `gen.py` silently left out those whose fields have other
names than the plain form's (`d, a, b` against `r, s, t`), among them every floating-point one, though the LLVM
target emits them. `check.plain_fields` now maps the fields by their bits.

- `add.f`, `sub.f`, `mul.f`, `madd.f`, `msub.f`: 16 cases each. The other 45: 8 cases each. As in run 3, `A #` is
  followed by a 16-bit `[rb+n] = rd` or `rd = [rb+n]`, rd being A's destination.
- All follow run 3's rule: B reads the registers as they were before A, and where both write rd, A's result stays.
- **Partial writes are by halves.** `li.byte` (`r3.b1 = 138  #`) with a load into the same register gives the byte,
  **the other byte of its half as it was before**, and the other half from the load. `popcnt.r_pair`, which this
  chip runs as `mov.half`, keeps the load's high half.
- Not run: `fcmp.rr.p` (writes no register) and `popcnt.rr.p` (does nothing on this chip).

`results.jsonl` and `patterns.json` are as in run 3 (batches `batch-pair-*`: the five arithmetic forms;
`batch-rest-*`: the others). `python3 tools/hwtest/check.py hw/smk37-2026-12-10-fp-pairs/results.jsonl`: all match.

## 2. Cycle costs of `madd.f` and `msub.f`

[bench.py](bench.py) runs 64 copies of each pattern between two reads of C0_TL_CKCNTL, as
[excprobe](../fm1-2026-11-15-excprobe/README.md) group 7 does. Eight passes gave the same count each, as did a second
run from the other RAM slot. [bench.txt](bench.txt) has every pattern, `bench.bin` the raw counts.

| Pattern | Cycles |
| --- | --- |
| `add.f`, `mul.f` | 2 |
| `madd.f`, `msub.f` | **4**, with a dependent or an independent accumulator |
| `mul.f` then `add.f` | 4 |
| load, load, `madd.f` | 8 |
| load, load, `mul.f`, `add.f` | 8 |
| `mul.f #` load | 2 |
| `madd.f #` load | 4 |

So `madd.f` is no faster than the two instructions it replaces: it saves one 4-byte instruction. Where loads or stores
are near it is slower, as it can pair with one of them and `mul.f` and `add.f` with one each.
