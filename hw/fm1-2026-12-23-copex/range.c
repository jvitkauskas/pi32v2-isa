/* SPDX-FileCopyrightText: 2026 Julius Vitkauskas */
/* SPDX-License-Identifier: MIT-0 */
/* Two inputs of every float exponent for the float modes, and what a copex costs. Written to stdout as records of
   five words: mode, even and odd source word, even and odd result word; the costs are mode 1000 + mode, the ticks of
   TIMER4 (24 MHz, a quarter of the core's clock) for 1024 copex of the same operand and for 1024 each of the result
   of the one before. A RAM application on the FM-1, built with the pi32v2 LLVM toolchain and picolibc. */
#include <stdint.h>
#include <stdio.h>
#define REG(a) (*(volatile unsigned *)(a))
#define TIMER REG(0x10804)

#define FLOAT_MODES(M) M(16) M(17) M(19) M(21) M(22) M(23) M(24)
#define TIMED_MODES(M) M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13) M(14) M(16) M(17)      \
  M(18) M(19) M(20) M(21) M(22) M(23) M(24) M(25) M(26) M(27) M(28) M(29) M(30)

static void record(uint32_t mode, uint32_t x, uint32_t y, uint32_t lo, uint32_t hi) {
  uint32_t w[5] = {mode, x, y, lo, hi};
  fwrite(w, 4, 5, stdout);
}

static uint64_t copex(unsigned mode, uint64_t v) {
  uint64_t r = 0;
  switch (mode) {
#define CASE(n) case n: __asm__("%0 = copex(%1) (" #n ")" : "=r"(r) : "r"(v)); break;
    FLOAT_MODES(CASE)
  }
  return r;
}

#define FOUR(s) s s s s
#define TIMED(n)                                                                                                       \
  {                                                                                                                    \
    unsigned same = ~0u, chain = ~0u;                                                                                  \
    for (int k = 0; k < 5; k++) {                                                                                      \
      uint64_t v = (uint64_t)0x3e800000 << 32 | 0x3f000000, r;                                                         \
      unsigned t = TIMER;                                                                                              \
      for (int i = 0; i < 256; i++)                                                                                    \
        __asm__ volatile(FOUR("%0 = copex(%1) (" #n ")\n") : "=&r"(r) : "r"(v));                                       \
      t = TIMER - t, same = t < same ? t : same;                                                                       \
      t = TIMER;                                                                                                       \
      for (int i = 0; i < 256; i++)                                                                                    \
        __asm__ volatile(FOUR("%0 = copex(%0) (" #n ")\n") : "+r"(v));                                                 \
      t = TIMER - t, chain = t < chain ? t : chain;                                                                    \
    }                                                                                                                  \
    record(1000 + n, same, chain, 0, 0);                                                                               \
  }

int main(void) {
  static const uint8_t modes[] = {16, 17, 19, 21, 22, 23, 24};
  REG(0x10800) = 0, REG(0x10808) = ~0u, TIMER = 0, REG(0x10800) = 0x4009;
  for (unsigned k = 0; k < sizeof modes; k++)
    for (uint32_t e = 0; e < 256; e++)
      for (int j = 0; j < 2; j++) {
        uint32_t x = e << 23 | (j ? 0x7123ab : 0x2f0000), y = e > 2 ? (e - 2) << 23 | 0x123456 : 0;
        uint64_t r = copex(modes[k], (uint64_t)y << 32 | x);
        record(modes[k], x, y, (uint32_t)r, (uint32_t)(r >> 32));
      }
  TIMED_MODES(TIMED)
  return 0;
}
