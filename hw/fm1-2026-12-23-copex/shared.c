/* SPDX-FileCopyrightText: 2026 Julius Vitkauskas */
/* SPDX-License-Identifier: MIT-0 */
/* Is copex's result right when an interrupt handler uses copex too, and when both cores use it at once? Every mode
   but 15 on 128 inputs, compared with what the same core gave alone; and what a copex costs in each case. A RAM
   application on the FM-1. CPU1's start and stop follow docs/CPU1.md. */
#include <stdint.h>
#include <stdio.h>
void app_feed(void);

typedef uint32_t u32;
typedef uint64_t u64;
#define REG(a) (*(volatile u32 *)(a))
#define SYNC() __asm__ volatile("csync" ::: "memory")
#define T4 REG(0x10804)

#define MODES(M) M(0) M(1) M(2) M(3) M(4) M(5) M(6) M(7) M(8) M(9) M(10) M(11) M(12) M(13) M(14) M(16) M(17) M(18) \
  M(19) M(20) M(21) M(22) M(23) M(24) M(25) M(26) M(27) M(28) M(29) M(30)
enum { N = 128, COUNT = 30 };
static u64 input[N], good[COUNT][N];

/* all modes on all inputs: fill good, or count the results that differ */
__attribute__((noinline)) static u32 pass(int fill) {
  u32 bad = 0, m = 0;
#define ONE(n)                                                                                                       \
  for (int i = 0; i < N; i++) {                                                                                      \
    u64 r;                                                                                                           \
    __asm__ volatile("%0 = copex(%1) (" #n ")" : "=r"(r) : "r"(input[i]));                                           \
    if (fill)                                                                                                        \
      good[m][i] = r;                                                                                                \
    else                                                                                                             \
      bad += r != good[m][i];                                                                                        \
  }                                                                                                                  \
  m++;
  MODES(ONE)
  return bad;
}

/* 24 MHz ticks of 4096 copex of mode 16, or 23 */
__attribute__((noinline)) static u32 speed(void) {
  u64 v = 0x3e8000003f000000u, r;
  u32 t = T4;
  for (int i = 0; i < 1024; i++)
    __asm__ volatile("%0 = copex(%1) (16)\n %0 = copex(%1) (23)\n %0 = copex(%1) (16)\n %0 = copex(%1) (23)" : "=&r"(r) : "r"(v));
  return T4 - t;
}

static volatile u32 irqs, irq_bad;
__attribute__((interrupt)) static void timer5(void) {
  REG(0x10900) |= 0x4000;
  static u32 k;
  u32 i = k++ % N;
  u64 a, b, c;
  __asm__ volatile("%0 = copex(%1) (17)" : "=r"(a) : "r"(input[i]));
  __asm__ volatile("%0 = copex(%1) (22)" : "=r"(b) : "r"(input[i]));
  __asm__ volatile("%0 = copex(%1) (3)" : "=r"(c) : "r"(input[i]));
  irq_bad += (a != good[16][i]) + (b != good[21][i]) + (c != good[3][i]);
  irqs++;
}
static void irq(int on) {
  static u32 gates;
  REG(0x10900) = 0x4000;
  if (on) {
    irqs = irq_bad = 0;
    ((volatile u32 *)0x01C7FE00)[63] = (u32)timer5;
    REG(0x10904) = 0;
    REG(0x10908) = 611;                       /* 24 MHz / 611: 39 kHz, no divisor of a pass */
    REG(0x01EEF100 + 4 * 7) = (REG(0x01EEF100 + 4 * 7) & ~0xf0000000u) | 0x30000000;
    __asm__ volatile("%0 = icfg\n icfg = %1\n csync" : "=&r"(gates) : "r"(0x300) : "memory");
    REG(0x10900) = 0x4009;
  } else {
    __asm__ volatile("icfg = %0\n csync" :: "r"(gates) : "memory");
    REG(0x01EEF100 + 4 * 7) &= ~0xf0000000u;
    SYNC();
  }
}

/* CPU1: runs passes, or the speed loop, while job says so */
static volatile u32 alive, job, passes, peer_bad, peer_ticks;
static u32 stack1[1024];
__attribute__((used, noreturn)) static void peer(void) {
  alive = 0x1234;
  SYNC();
  for (;;) {
    SYNC();
    if (job == 1) {
      peer_bad += pass(0);
      passes++;
    } else if (job == 2) {
      peer_ticks = speed();
    }
  }
}
__attribute__((naked, used)) static void peer_entry(void) {
  __asm__("cli\n r0 = 0\n icfg = r0\n r0 = %0\n usp = r0\n r1 = 2048\n r0 = r0 - r1\n sp = r0\n ssp = r0\n reti = peer\n rti" ::"i"(stack1 + 1024));
}
static void open_debug(void) {
  if (!(REG(0x01EEE240) & 1))
    REG(0x01EEE240) = 0xE7;
}
static void peer_stop(void) {
  open_debug();
  u32 en = REG(0x01EEE340);
  REG(0x01EEE340) = en & ~0x003F0030u;
  SYNC();
  REG(0x01EEE004) |= 2;
  REG(0x01EEE004) &= ~8u;
  SYNC();
  for (volatile int i = 0; i < 256; i++)
    ;
  REG(0x01EEE248) = 0x003F0030;
  SYNC();
  REG(0x01EEE340) = en;
}
static int peer_start(void) {
  u32 limits[4], top, div;
  peer_stop();
  for (int i = 0; i < 32; i++)
    REG(0x01EEF300 + 4 * i) = 0;
  REG(0x01EEF3A4) = 0xff;
  for (int i = 0; i < 4; i++)
    limits[i] = REG(0x01EEE380 + 4 * i), REG(0x01EEE380 + 4 * i) = i & 1 ? 0 : 0xffffffff;
  top = REG(0x01EEE348);
  REG(0x01EEE348) = top & ~4u;
  REG(0x01C7FFF8) = (u32)peer_entry;
  div = REG(0x10008);
  REG(0x10008) = div | 8;
  SYNC();
  REG(0x01EEE004) |= 8;
  REG(0x01EEE004) &= ~2u;
  SYNC();
  for (u32 t = T4; alive != 0x1234 && T4 - t < 480000;)
    SYNC();
  REG(0x10008) = div;
  for (int i = 0; i < 4; i++)
    REG(0x01EEE380 + 4 * i) = limits[i];
  REG(0x01EEE348) = top;
  return alive == 0x1234;
}

static void passes_of(const char *what, int n) {
  u32 bad = 0, t = T4;
  for (int i = 0; i < n; i++) {
    bad += pass(0);
    if (!(i & 63))
      app_feed();
  }
  t = T4 - t;
  printf("%s: %d results on CPU0, %u wrong, %u ms", what, n * COUNT * N, (unsigned)bad, (unsigned)(t / 24000));
}

int main(void) {
  REG(0x10800) = 0;
  REG(0x10808) = ~0u;
  T4 = 0;
  REG(0x10800) = 0x4009;
  u32 s = 1;
  for (int i = 0; i < N; i++) {
    u32 w[2];
    for (int j = 0; j < 2; j++) {
      s ^= s << 13, s ^= s >> 17, s ^= s << 5;
      w[j] = i & 1 ? (s & 0x807fffff) | (120 + (s >> 25) % 12) << 23 : (u32)((int)s >> (i % 12));
    }
    input[i] = (u64)w[1] << 32 | w[0];
  }
  pass(1);
  enum { P = 1000 };
  passes_of("alone", P);
  printf("; 4096 copex %u ticks\n", (unsigned)speed());
  irq(1);
  passes_of("with a timer interrupt using it", P);
  irq(0);
  printf("; %u interrupts, %u results wrong in them\n", (unsigned)irqs, (unsigned)irq_bad);
  if (!peer_start())
    printf("CPU1 did not start\n");
  else {
    printf("4096 copex with CPU1 polling %u ticks\n", (unsigned)speed());
    job = 1;
    SYNC();
    passes_of("with CPU1 using it", P);
    printf("; %u results on CPU1, %u wrong\n", (unsigned)passes * COUNT * N, (unsigned)peer_bad);
    irq(1);
    passes_of("with both", P);
    irq(0);
    printf("; CPU1 %u wrong in all; %u interrupts, %u wrong\n", (unsigned)peer_bad, (unsigned)irqs, (unsigned)irq_bad);
    job = 2;
    SYNC();
    for (u32 t = T4; !peer_ticks && T4 - t < 2400000;) /* 100 ms: until CPU1 is at it */
      SYNC();
    u32 mine = speed();
    printf("4096 copex on both at once: CPU0 %u, CPU1 %u ticks\n", (unsigned)mine, (unsigned)peer_ticks);
    job = 0;
    SYNC();
  }
  peer_stop();
  return 0;
}
