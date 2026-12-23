<!-- SPDX-FileCopyrightText: 2026 Salvador Fandiño -->
<!-- SPDX-License-Identifier: CC0-1.0 -->

# The FM-1 AC791N data MMU (HMEM)

The FM-1 can present scattered blocks of SRAM as a contiguous array. A program can also change the
storage under a pointer without copying the data. Use a pointer in the **virtual window** for this:
a pointer into ordinary SRAM continues to name the same bytes.

This is a property of the WL82 memory system, not a feature to assume on every pi32v2 target.
The scope is CPU0 and CPU1 data accesses and DCP copy payloads on one M-VAVE FM-1
[fm1-mmu]. Register names follow the WL82 headers [ac79-sdk]. See
[fm1-mmu](https://github.com/salva/fm1-mmu) for the full reference, measurements, sources and probes.

## Address calculation

| Region | First byte | Last byte | Size |
| --- | --- | --- | --- |
| Main SRAM | `0x01C00000` | `0x01C7FFFF` | 512 KiB |
| Table for the largest window, within main SRAM | `0x01C00000` | `0x01C03FFF` | 16 KiB |
| Virtual data addresses | `0x01D00000` | `0x01DFFFFF` | 1 MiB |

Both a virtual page and an SRAM frame hold 128 bytes. More than one virtual page can name a frame.
The larger address range therefore adds no storage. A full table takes 128 frames, leaving at most
496 KiB before accounting for the program, stacks and other reservations.

For an address `v` in the virtual window, the following describes a lookup on a translation cache miss:

1. Subtract `0x01D00000`. Bits 19:7 of the result give the page number `n`; bits 6:0 give the offset.
2. Translation must be on and `n` must be at most `PAGE_END`. Otherwise a CPU0 load reports an
   invalid bus read, not a missing page.
3. Read the little-endian 16-bit entry at `0x01C00000 + 2*n`. Bit 12 (`0x1000`) marks a valid SRAM
   mapping. Use zero for an absent page. Leave bits 15:13 clear; their function is unknown.
4. For a valid entry, multiply its low 12 bits by 128 and add `0x01C00000` and the offset.

For example, to map page 1640 to frame `0x01C52000`, the frame number is
`(0x01C52000 - 0x01C00000) / 128 = 0xA40`. Write `0x1A40` at `0x01C00CD0`.
The word at `0x01D33404` then aliases `0x01C52004`. The last aligned word in this page starts at
`0x01D3347C`. The next word uses the entry at `0x01C00CD2`, **not** necessarily the next SRAM frame.

## Setup and table ownership

`HMEM.PAGE_END` (`0x01EE0304`) and `HMEM.CON` (`0x01EE0300`) are 32-bit registers.
`PAGE_END` retains bits 12:0. For `N` pages reserve `2*N` bytes at the start of SRAM and set
`PAGE_END` to `N - 1`. A limit of zero admits page 0; `0x0FFF` covers 512 KiB and `0x1FFF`
covers 1 MiB. No table base selector is known.

In the WL82 linker scripts, defining `CONFIG_MMU_ENABLE`, even to zero, reserves `TLB_SIZE` bytes:
8 KiB for the SFC layout or 16 KiB for the SDRAM layout. This only moves the start of allocations.
Check the actual link map before writing low SRAM. The 16 KiB table does not require SDRAM.

The 1 MiB span is an addressing limit. In the [full-window read sweep](https://github.com/salva/fm1-mmu/blob/47f6b274dde0f9edcb2e7dbe0724fb2e6ab59bee/mapping.md#full-window-read-sweep-and-a-reproducible-discrepancy),
the compact build reported 32 mismatches in each of eight runs, while the diagnostic build reported
none in eight runs. The cause is unresolved. Verify full-window reads with the target build before
relying on them.

Both cores consult one table. `CON` bit 0 enables translation. Bits 4 and 5 grant CPU0 and CPU1,
respectively, permission to modify entries while translation is on. The readback mask is `0x31`.

| `CON` | Translation | Writers allowed inside the active table |
| --- | --- | --- |
| `0` | Off | Ordinary SRAM |
| `0x01` | On | Neither CPU |
| `0x11` | On | CPU0 |
| `0x21` | On | CPU1 |
| `0x31` | On | Both CPUs |

The protection ends at the last byte of entry `PAGE_END`. The writer bits do not restrict writes
through virtual addresses. No per-core table, address-space identifier or task isolation is known.

## Changing a translation

**Disabling HMEM does not reliably invalidate translations.** After changing a table entry from A
to B with HMEM off, a load can still return freshly written data from A. Furthermore, a load can
already use B while a store through the very same pointer still goes to A.

For CPU0, with [CPU1](CPU1.md) held, interrupts masked and the copy engine idle:

1. With HMEM off, initialize the reserved entries. Execute `csync`, set the inclusive limit,
   execute `csync`, set `CON` to `0x01` and execute `csync` again.
2. Before relying on the mapping, set `CON` to `0x11` and execute `csync`.
3. Issue a halfword store to an entry **within** the active table, then `csync`. Store the new
   mapping to remap a page, or write the current value back to refresh it. Make the access volatile
   in C so the compiler cannot elide it.
4. Restore `CON` to `0x01` and execute `csync`. For subsequent live changes repeat steps 2–4.

An active table store refreshes both read and write translations and can affect unrelated pages.
An authorized edit by one core can refresh the other core's translation; CPU0 can also refresh
DCP's endpoints. A table read or a write beyond the limit does not have this effect. There is no
known guarantee for racing edits. Finish outstanding accesses before reassigning a frame.

### Translation caches and DCP

CPU0, CPU1 and DCP can each retain their own old mappings. For all three, accesses to four other
distinct virtual pages in the read direction displaced a read translation; two in the write direction
displaced a write translation. The other pages can all alias one frame. Traffic in one direction does
not reliably evict the other. Revisits matter: for CPU0 reads of pages A B C D A E, C drops out,
unlike either FIFO or strict LRU. Do not use the distances as an invalidation algorithm.

DCP accepts direct or virtual addresses independently for the source and destination. One copy can
cross a page boundary at a different byte on each side. Keep the descriptor itself in direct SRAM.
Translations can survive between descriptors. A completion indication does not guarantee a write
to the active table: even with `CON=0x31`, a word overlapping its end can remain entirely unchanged.
Do not infer the same translation support for USB or audio DMA.

## Access checks and fault reports

With bit 12 set, all combinations of bits 15:13 allow CPU0 loads and stores. There is no known
read-only, accessed or dirty bit. With `CON=1`, CPU0 instruction fetch fails for all eight patterns.
Keep instructions, exception state and stacks in directly addressed memory.

`DBG_MSG` at `0x01EEE244` latches causes. Read it before clearing it. The MMU subset is `0x3CA`:
peripheral read/write bits 1/3, CPU1 bits 6/8 and CPU0 bits 7/9. This is not a value to write to
`DBG_EN` (`0x01EEE340`). Peripheral write and read IDs are at `0x01EEE378` and `0x01EEE37C`.

| `DBG_MSG` mask | Event on the FM-1 |
| --- | --- |
| `0x10` | AXI invalid read |
| `0x80` | CPU0 load from an absent page: result zero |
| `0x200` | CPU0 store to an absent page: target unchanged |
| `0x1000` | CPU0 PC outside its permitted range |
| `0x2000` | CPU0 write-limit notification: the store can already be visible |
| `0x40000` | CPU1 invalid write, including a disallowed active table edit |
| `0x80000` | CPU0 invalid instruction fetch, including a call into the virtual window |
| `0x100000` | CPU0 invalid read, including a disabled window or a page above the limit |
| `0x200000` | CPU0 invalid write, including a disallowed active table edit |

The eight write-limit ranges have separate enables for the CPUs and peripherals. A CPU0 store can
match either the virtual range or the backing frame. This gives a dirty notification, not reliable
write prevention.

The separate ETM watchpoint (one per core) sees the address issued by CPU0, even on a failed
lookup. Watching the backing frame does not catch that virtual access. On CPU0:

- Enable bit 8 in `EMU_CON` (`0x01EEF0D0`). A match sets bit 8 in `EMU_MSG` (`0x01EEF0D4`),
  which can accompany an MMU cause in `DBG_MSG`.
- Clear `ETM_CON` (`0x01EEF1C0`) bits 11:9 while programming. Bit 0 enables branch tracing.
  Set address high/low at `0x01EEF1D4`/`0x01EEF1D8` and data high/low at `0x01EEF1DC`/`0x01EEF1E0`.
- Bit 8 of `ETM_CON` selects values inside (0) or outside (1) the data bounds for matching addresses.
  Finally set bits 11:9 to 2 for loads, 3 for stores or 4 for both.

The match identifies the selected range, not the exact address within it. `WP0_PC` (`0x01EEF1E4`)
does not reliably identify the instruction in these modes. The four instruction breakpoints per
core are separate from ETM.

## Exception return and paging

CPU0 takes these faults through vector 1 (`0x01C7FE04` in the SRAM vector table).
[`rti`](ISA.md#7-interrupts-exceptions-and-modes) resumes at `reti`. Mapping the page and returning
does **not** reissue the access. The saved PC can be well past the instruction. A later instruction
can overwrite the pointer, use the zero result or commit an unrelated store before handler entry.
`csync` does not prevent this. Neither a fixed subtraction from `reti`, the branch trace, `rete`
nor `retx` gives a general restart site.

To rearm delivery on CPU0, save the cause and service it. With the debug lock initially closed:

1. Unlock by writing `0xE7` to `DBG_WR_EN` (`0x01EEE240`).
2. Set bit 18 of `DBG_CON` (`0x01EEE344`) preserving other bits, then `csync`.
3. Write the saved mask to `DBG_MSG_CLR` (`0x01EEE248`), then `csync`.
4. Write `0xE7` to `DBG_WR_EN` to lock again, then `csync` before restoring context.

Clearing the cause alone can leave bit 21 of `DBG_CON` set and suppress the next handler entry.

A one-frame pager is possible with controlled accessors. Keep the address and store value live,
provide a known retry label and leave room for delayed delivery without side effects. On a miss:

1. **Disarm the old page's write range before eviction**, even for a clean page. If the range
   covers the physical frame, copying in the next page could itself trigger `0x2000` in the handler.
2. Invalidate the old entry and save the frame if dirty. With the range still off, copy in the
   requested page and install its entry with an active table store.
3. For a load miss, arm a write range on the new clean page. For a store miss, mark the page
   dirty and leave the range off. In either case point saved `reti` at the access label to retry.

A first-write notification is different: check the committed word, mark the resident page dirty
and disarm its range **without retrying**.

This supports explicit data accessors with private backing storage. It does not provide transparent
paging for arbitrary compiled code: changing the return PC cannot undo later side effects.
