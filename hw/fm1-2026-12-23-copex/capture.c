/* SPDX-FileCopyrightText: 2026 Julius Vitkauskas */
/* SPDX-License-Identifier: MIT-0 */
/* 110 inputs for each copex mode 0..30 but 15, written to stdout as records of six words: mode, even and odd source
   word, even and odd result word, the result with the odd source word complemented (even word only). A RAM
   application on the FM-1, built with the pi32v2 LLVM toolchain and picolibc. */
#include <stdint.h>
#include <stdio.h>

static uint32_t seed = 1;
static uint32_t rnd(void) {
  seed ^= seed << 13;
  seed ^= seed >> 17;
  return seed ^= seed << 5;
}
/* a float from 2^-20 to 2^20 */
static uint32_t rndf(void) {
  uint32_t m = rnd(), e = 107 + rnd() % 40;
  return (m & 0x807fffff) | e << 23;
}
static uint32_t rndi(void) {
  uint32_t v = rnd(), s = rnd() & 31;
  return (int32_t)v >> s;
}
static const uint32_t special[] = {0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x00800000, 0x3f800000, 0xbf800000,
                                   0x3f000000, 0x40000000, 0x7f7fffff, 0x7f800000, 0xff800000, 0x7fc00000, 0x4effffff, 0x7fffffff};
static const uint32_t whole[] = {0, 1, 0xffffffff, 2, 0x01000000, 0xff000000, 0x00800000, 0x02000000, 0x10000000, 0x20000000,
                                 0x40000000, 0x7fffffff, 0x80000000, 0x80000001, 24, 0x18000000};

#define MODES(M) M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13) M(14) M(16) M(17) M(18) \
  M(19) M(20) M(21) M(22) M(23) M(24) M(25) M(26) M(27) M(28) M(29) M(30)
static uint64_t copex(unsigned mode, uint64_t v) {
  uint64_t r = 0;
  switch (mode) {
#define CASE(n) case n: __asm__("%0 = copex(%1) (" #n ")" : "=r"(r) : "r"(v)); break;
    MODES(CASE)
  }
  return r;
}

int main(void) {
  for (unsigned mode = 0; mode < 31; mode++) {
    if (mode == 15)
      continue;
    int fixed = mode < 11 || mode == 14 || mode == 30;
    for (int i = 0; i < 110; i++) {
      uint32_t x, y;
      if (i < 32) {
        const uint32_t *t = fixed ? whole : special;
        x = t[i & 15], y = i < 16 ? (fixed ? 0 : 0x3f800000) : t[rnd() & 15];
      } else if (fixed) {
        x = rndi(), y = mode >= 6 && mode < 9 ? rnd() % 40 : rndi();
        if (mode == 4 || mode == 5)
          y = (int32_t)x >> (1 + rnd() % 6), x &= 0x7fffffff, y ^= rnd() & 0xff;
      } else {
        x = rndf(), y = rndf();
        if (mode == 16 || mode == 19 || mode == 22)
          x = (x & 0x807fffff) | (110 + rnd() % (mode == 16 ? 20 : mode == 19 ? 17 : 22)) << 23;
        if (mode == 20 || mode == 21)
          y = x - ((1 + rnd() % 8) << 22), x &= 0x7fffffff;
      }
      uint64_t v = (uint64_t)y << 32 | x, r = copex(mode, v), q = copex(mode, v ^ 0xffffffff00000000u);
      uint32_t rec[6] = {mode, x, y, (uint32_t)r, (uint32_t)(r >> 32), (uint32_t)q};
      fwrite(rec, 4, 6, stdout);
    }
  }
  return 0;
}
