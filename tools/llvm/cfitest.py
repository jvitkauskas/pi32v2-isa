#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Julius Vitkauskas
# SPDX-License-Identifier: MIT-0
"""Test the call-frame information of the LLVM PI32V2 target (.debug_frame) in the simulator.

    python3 tools/llvm/cfitest.py LLVM_BIN_DIR [--cases 2] [--source FILE.c --run FUNCTION] [--] [clang flags]

tools/llvm/ctest.c (or FILE.c, whose FUNCTION takes no arguments) is compiled with -g and the flags given, and run.
Before every instruction the tables are asked for the caller's sp, r4-r15 and the return address, for every frame of
the call stack; they must be what they were when the function was called. Not compared: r4-r15 as the caller of an
outlined piece (OUTLINED_FUNCTION_N) sees them, since the piece is part of that caller and may use them itself.
Interrupt handlers cannot be run.
"""
import argparse
import random
import re
import subprocess
import sys
import tempfile
from bisect import bisect_right
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ctest  # noqa: E402
from pi32v2isa import elf  # noqa: E402

RETS_COLUMN = 17
ROW = re.compile(r"^  0x([0-9a-f]+): CFA=(\w+)([+-]\d+)?(?:: (.*))?$")


def rows(bin_dir, obj):
    """[(offset in .text, base register, CFA offset, {register: offset from the CFA, or the rule})], and the ranges."""
    text = subprocess.run([str(bin_dir / "llvm-dwarfdump"), "--debug-frame", str(obj)], capture_output=True,
                          text=True, check=True).stdout.split(".eh_frame contents")[0]
    out, ranges = [], []
    for line in text.splitlines():
        m = re.search(r"Return address column: (\d+)", line)
        if m and int(m[1]) != RETS_COLUMN:
            raise SystemExit(f"the return address is in column {m[1]}, not {RETS_COLUMN} (rets)")
        m = re.search(r"FDE .*pc=([0-9a-f]+)\.\.\.([0-9a-f]+)", line)
        if m:
            ranges.append((int(m[1], 16), int(m[2], 16)))
        m = ROW.match(line)
        if not m and re.match(r"  0x[0-9a-f]+: ", line):
            raise SystemExit(f"a rule this does not know: {line}")
        if m and ranges:
            saved = {}
            for item in (m[4] or "").split(", ") if m[4] else []:
                name, where = item.split("=", 1)
                at = re.fullmatch(r"\[CFA([+-]\d+)?\]", where)
                if where != "same":
                    saved[name.upper()] = int(at[1] or 0) if at else where
            out.append((int(m[1], 16), m[2].upper(), int(m[3] or 0), saved))
    ranges.sort()
    if any(a[1] > b[0] for a, b in zip(ranges, ranges[1:])):
        raise SystemExit("functions in more than one section: their addresses are not known here")
    return sorted(out, key=lambda r: r[0]), ranges


class Checked(ctest.StubCPU):
    def __init__(self, stubs, table, ranges, base):
        super().__init__(stubs)
        self.table, self.starts, self.ranges, self.base = table, [r[0] for r in table], ranges, base
        self.range_starts = [r[0] for r in ranges]
        self.frames, self.checked, self.bad, self.deepest = [], 0, {}, 0
        self.outlined = []

    def row(self, pc):
        at = pc - self.base
        k = bisect_right(self.range_starts, at) - 1
        if k < 0 or at >= self.ranges[k][1]:
            return None
        i = bisect_right(self.starts, at) - 1
        return self.table[i] if i >= 0 and self.starts[i] >= self.ranges[k][0] else None

    def unwind(self):
        """Every frame, from the innermost out."""
        pc, sp, regs, rets = self.pc, self.sp, list(self.R), self.rets
        for depth, (want_sp, want_ra, want) in enumerate(reversed(self.frames)):
            # (a return address is just past its call)
            row = self.row(pc if depth == 0 else pc - 1)
            if row is None:
                return f"no table for {pc:#x}"
            _, base, off, saved = row
            if base != "SP" and not re.fullmatch(r"R\d+", base):
                return f"frame {depth}: the CFA is {base}"
            cfa = (sp if base == "SP" else regs[int(base[1:])]) + off
            for name, at in saved.items():
                if not isinstance(at, int):
                    return f"frame {depth}: {name} is {at}"
                if name != "RETS" and not (re.fullmatch(r"R\d+", name) and int(name[1:]) >= 4):
                    return f"frame {depth}: a rule for {name}, which no function keeps"
                if cfa + at < sp:                               # an interrupt may have overwritten it
                    return f"frame {depth}: {name} is saved below sp"
                if at > -4:
                    return f"frame {depth}: {name} is saved above its frame"
                v = self.mem_word(cfa + at)
                if name == "RETS":
                    rets = v
                else:
                    regs[int(name[1:])] = v
            pc, sp = rets & ~1, cfa
            if sp != want_sp:
                return f"frame {depth}: sp {sp:#x}, not {want_sp:#x}"
            if pc != want_ra & ~1:
                return f"frame {depth}: return address {pc:#x}, not {want_ra:#x}"
            for r in range(4, 16) if want else ():
                if regs[r] != want[r]:
                    return f"frame {depth}: r{r} {regs[r]:#x}, not {want[r]:#x}"
            rets = None if depth + 1 == len(self.frames) else 0
        return None

    def step(self):
        if self.pc in self.stubs:
            super().step()
            self.returned()
            return
        self.checked += 1
        self.deepest = max(self.deepest, len(self.frames))
        at = self.pc
        wrong = self.unwind()
        call = self.decode(at)[0].id.startswith("call")
        super().step()
        if wrong:
            self.bad.setdefault(at, wrong)
        if call and self.pc not in self.stubs and self.rets == self.seq:
            self.frames.append((self.sp, self.rets, None if self.piece() else list(self.R)))
        else:                                                   # (the callee can start at the return address)
            self.returned()
        # (a piece can end in a goto to a function: that one has to keep what it finds)
        if self.frames and self.frames[-1][2] is None and self.pc not in self.stubs and not self.piece():
            self.frames[-1] = (*self.frames[-1][:2], list(self.R))

    def piece(self):
        """Whether pc is in an outlined function."""
        return any(a <= self.pc < b for a, b in self.outlined)

    def returned(self):
        while self.frames and self.frames[-1][:2] == (self.sp, self.pc):
            self.frames.pop()

    def call(self, address, args, limit=2_000_000):
        # (a rule for a register that was not saved must not be right by chance)
        self.R[4:] = [0x5A000000 + r * 0x010101 for r in range(4, 16)]
        self.frames = [(self.sp, ctest.sim.RETURN, list(self.R))]
        return super().call(address, args, limit)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("bin", type=Path)
    p.add_argument("--cases", type=int, default=2)
    p.add_argument("--source", type=Path, default=HERE / "ctest.c")
    p.add_argument("--run")
    p.add_argument("flags", nargs="*")
    a = p.parse_intermixed_args()
    ctest.BIN = a.bin
    rng = random.Random(1)
    if a.run:
        tests = [(a.run, [], False)]
    else:
        tests = [(n, args, w) for n, k, w in ctest.functions() for args in rng.sample(ctest.inputs(k, 8, rng), a.cases)]
    with tempfile.TemporaryDirectory() as d:
        obj = Path(d) / "x.o"
        subprocess.run([str(a.bin / "clang"), "--target=pi32v2", "-mcpu=r3", "-g", "-w", "-c", *a.flags,
                        "-fno-function-sections", str(a.source), "-o", str(obj)], check=True)
        image, stubs = ctest.link(obj, d)
        table, ranges = rows(a.bin, obj)
        o = elf.read(obj.read_bytes())
        offsets = {s.name: s.value for s in o.symbols if s.name}
        cpu = Checked(stubs, table, ranges, 0)
        syms = cpu.load_elf(image)
        for at in range(ctest.sim.STACK_TOP - 0x10000, ctest.sim.STACK_TOP, 4):
            cpu.mem.write(at, (0xA5000001 + at).to_bytes(4, "little"))
        cpu.outlined = [(syms[s.name], syms[s.name] + s.size) for s in o.symbols
                        if s.name.startswith("OUTLINED_FUNCTION_")]
        cpu.base = syms[tests[0][0]] - offsets[tests[0][0]]
        stopped = 0
        for name, args, _ in tests:
            try:
                cpu.call(syms[name], args)
            except RuntimeError as e:
                stopped += 1
                cpu.__dict__.update(sp=ctest.sim.STACK_TOP, after_then=None)
                print(f"{name}: stopped: {e}")
    names = sorted((v + cpu.base, n) for n, v in offsets.items() if n in syms)
    for pc, why in sorted(cpu.bad.items())[:10]:
        at = [n for n in names if n[0] <= pc]
        print(f"{at[-1][1] if at else '?'}+{pc - at[-1][0]:#x}" if at else hex(pc), why)
    print(f"{' '.join(a.flags)}: {cpu.checked} instructions, {len(tests)} calls, {cpu.deepest} frames deep; "
          f"{len(cpu.bad)} addresses wrong, {stopped} calls stopped")
    return 1 if cpu.bad or stopped or not cpu.checked else 0


if __name__ == "__main__":
    sys.exit(main())
