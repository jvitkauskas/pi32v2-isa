# SPDX-FileCopyrightText: 2026 Julius Vitkauskas
# SPDX-License-Identifier: MIT-0
"""Cycle costs of madd.f/msub.f on the AC791N from C0_TL_CKCNTL, as a run-ram plug-in: FC60 runs every pattern
8 times and stores the counts; FD61 reads them. After hw/fm1-2026-11-15-excprobe group 7.

    python3 bench.py OUTDIR          # bench-1c20000.bin and bench-1c28000.bin, and the --read range of each
    m-flasher run-ram OUTDIR/bench-1c20000.bin --addr 0x01C20000 --call FC60 --read RANGE -o bench.out
    python3 bench.py report bench.out
"""
import sys,argparse
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from pi32v2isa import asm,ld
from pi32v2isa.oracle import read_exec
N=64; REP=8
P=[("empty",[]),
("alu",["r4 = r4 + 1"]),
("fadd",["r4 = r5 + r6 (f)"]),
("fmul",["r4 = r5 * r6 (f)"]),
("fadd dep",["r4 = r4 + r6 (f)"]),
("madd indep (4 acc)",["r4 += r5 * r6 (f)","r7 += r5 * r6 (f)","r8 += r5 * r6 (f)","r10 += r5 * r6 (f)"]),
("madd acc chain",["r4 += r5 * r6 (f)"]),
("msub acc chain",["r4 -= r5 * r6 (f)"]),
("madd mul-operand chain",["r4 += r5 * r6 (f)","r5 += r4 * r6 (f)"]),
("mul+add chain",["r7 = r5 * r6 (f)","r4 = r4 + r7 (f)"]),
("madd; alu use",["r4 += r5 * r6 (f)","r7 = r4 + 1"]),
("madd; alu nouse",["r4 += r5 * r6 (f)","r7 = r8 + 1"]),
("fmul; alu nouse",["r4 = r5 * r6 (f)","r7 = r8 + 1"]),
("ld; madd use",["r5 = [r3+0]","r4 += r5 * r6 (f)"]),
("ld; mul use; add",["r5 = [r3+0]","r7 = r5 * r6 (f)","r4 = r4 + r7 (f)"]),
("ld",["r5 = [r3+0]"]),
("madd # ld",["r4 += r5 * r6 (f) #","r7 = [r3+0]"]),
("madd; ld",["r4 += r5 * r6 (f)","r7 = [r3+0]"]),
("fmul # ld",["r4 = r5 * r6 (f) #","r7 = [r3+0]"]),
("fir: ld ld madd",["r5 = [r3+0]","r6 = [r3+4]","r4 += r5 * r6 (f)"]),
("fir: ld ld mul add",["r5 = [r3+0]","r6 = [r3+4]","r7 = r5 * r6 (f)","r4 = r4 + r7 (f)"]),
]
def build(base,out):
    L=["\t.section .entry,\"ax\"","\t.globl hw_entry","hw_entry:","\tr1 = [r0+0]","\tr2 = hw_send","\t[r2+0] = r1","\tr3 = [r0+8]","\tr1 = hw_handler","\tcsync","\t[r3+0] = r1","\tcsync","\tr0 = 0","\trts","\t.text",
    "hw_handler:","\t[--sp] = {rets, r15-r4}","\tr4 = r0","\tr5 = r1","\tr6 = b[r4+15] (u)","\tr7 = b[r4+16] (u)","\tr6 = r6 << 8","\tr6 |= r7","\tr7 = 0xFD61","\tif (r6 == r7) goto do_read","\tr7 = 0xFC60","\tif (r6 == r7) goto known","\tr0 = 0","\t{pc, r15-r4} = [sp++]",
    "known:","\t[--sp] = {r5, r4}","\tr10 = 0x01EEE344","\tr11 = [r10+0]","\tr1 = 7","\tr1 = r11 | r1","\t[r10+0] = r1","\tcsync",
    f"\tr13 = results",f"\tr12 = {REP}","again:"]
    for k in range(len(P)):
        L+=["\tr0 = scratch",f"\tr1 = pat{k}","\tcall r1","\t[r13++=4] = r0"]
    L+=["\tr12 = r12 + -1","\tif (r12 != 0) goto again","\t[r10+0] = r11","\tcsync","\t{r5, r4} = [sp++]"]
    L+=["\tr0 = 0","\t[r5+0] = r0","\t[r5+4] = r0","\t[r5+8] = r0","\t[r5+12] = r0","\tr0 = b[r4+15] (u)","\tb[r5+0] = r0","\tr0 = b[r4+16] (u)","\tb[r5+1] = r0","\tr1 = 16","\tr0 = r5","\tr2 = hw_send","\tr2 = [r2+0]","\tcall r2","\tr0 = 1","\t{pc, r15-r4} = [sp++]",
    "do_read:","\tr6 = b[r4+17] (u)","\tr6 = r6 << 8","\tr7 = b[r4+18] (u)","\tr6 |= r7","\tr6 = r6 << 8","\tr7 = b[r4+19] (u)","\tr6 |= r7","\tr6 = r6 << 8","\tr7 = b[r4+20] (u)","\tr6 |= r7","\tr8 = b[r4+21] (u)","\tr8 = r8 << 8","\tr7 = b[r4+22] (u)","\tr8 |= r7",
    "read_loop:","\tif (r8 == 0) goto read_done","\tr1 = r8","\tr7 = 512","\tif (r1 <= r7) goto read_chunk","\tr1 = r7","read_chunk:","\tr9 = r1","\tr0 = r6","\tr2 = hw_send","\tr2 = [r2+0]","\tcall r2","\tr6 = r6 + r9","\tr8 = r8 - r9","\tgoto read_loop","read_done:","\tr0 = 1","\t{pc, r15-r4} = [sp++]"]
    for k,(n,b) in enumerate(P):
        L+=["\t.p2align 2",f"pat{k}:","\t[--sp] = {rets, r15-r4}","\tr3 = r0","\tr5 = 0x3F800000","\tr6 = 0","\tr4 = r5","\tr7 = r5","\tr8 = r5","\tr10 = r5","\tr12 = 0x01EEE218","\tcsync","\tr13 = [r12+0]"]
        L+=["\t"+x for _ in range(N) for x in b]
        L+=["\tr14 = [r12+0]","\tr0 = r14 - r13","\t{pc, r15-r4} = [sp++]"]
    L+=["\t.data","\t.p2align 3","hw_send:\t.long 0","\t.long 0","scratch:\t.long 1065353216, 0, 0, 0","\t.globl results","results:"]+["\t.long 0"]*(len(P)*REP)
    out=Path(out);t="\n".join(L)+"\n";(out/"bench.s").write_text(t)
    (out/"bench.o").write_bytes(asm.assemble_source(t,"bench.s"))
    (out/"bench.ld").write_text(f"""ENTRY(hw_entry)
MEMORY {{ ram (rwx) : ORIGIN = {base:#x}, LENGTH = 0x8000 }}
SECTIONS {{ .entry : {{ KEEP(*(.entry)) }} > ram .text : {{ *(.text*) }} > ram .data : {{ *(.data*) }} > ram }}
""")
    if ld.main(argparse.Namespace(argv=["-T",str(out/"bench.ld"),str(out/"bench.o"),"-o",str(out/"bench.elf")])):raise SystemExit("link")
    exe=read_exec((out/"bench.elf").read_bytes());img=bytearray()
    for s in exe["sections"]:
        if s["type"]==1 and s["flags"]&2 and s["addr"]:
            o=s["addr"]-base;img[len(img):o]=bytes(max(0,o-len(img)));img[o:o+len(s["data"])]=s["data"]
    (out/f"bench-{base:x}.bin").write_bytes(img)
    r={n:v for n,v,*_ in exe["symbols"] if n}["results"]
    print(f"bench-{base:x}.bin {len(img)} bytes; --read {r:#x}:{len(P)*REP*4}")
def report(f):
    import struct
    d=struct.unpack(f"<{len(P)*REP}I",open(f,'rb').read());e=min(d[0::len(P)])
    for k,(n,b) in enumerate(P):
        r=d[k::len(P)];print(f"{n:24} {min(r):5} {max(r):5}  {(min(r)-e)/N:6.2f} cycles per {'; '.join(b)}")
if __name__=="__main__":
    if sys.argv[1]=="report":report(sys.argv[2])
    else:
        for b in(0x01C20000,0x01C28000):build(b,sys.argv[1])
