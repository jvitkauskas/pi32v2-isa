/* SPDX-FileCopyrightText: 2026 Julius Vitkauskas */
/* SPDX-License-Identifier: MIT-0 */
/* The critical section of the atomic operations (sync.c, atomic.c), safe between interrupts and between the two
   cores: this core's interrupts are masked (`cli rN` keeps the previous icfg, `sti rN` puts its mask bit back;
   isa/pi32v2.toml, cli.r and sti.r) and the shared core lock is held (`lockset`/`lockclr`, which excludes the
   other core: hw/fm1-2026-10-24-app4), with csync on both sides of the access, as the AC79 SDK's critical sections
   take it. The lock is never taken twice: its recursion is not known. */

static inline unsigned irq_save(void) {
  unsigned s;
  __asm__ volatile("cli %0\n\tlockset\n\tcsync" : "=r"(s) :: "memory");
  return s;
}

static inline void irq_restore(unsigned s) {
  __asm__ volatile("csync\n\tlockclr\n\tsti %0" :: "r"(s) : "memory");
}
