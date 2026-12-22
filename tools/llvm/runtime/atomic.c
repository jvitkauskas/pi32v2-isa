/* SPDX-FileCopyrightText: 2026 Julius Vitkauskas */
/* SPDX-License-Identifier: MIT-0 */
/* The __atomic_* functions the compiler calls for objects it has no __sync_* call for: 64 bits and more, and
   smaller ones not aligned to their size (C's _Atomic structures, C++'s std::atomic<long long>, <double>, ...),
   each in lock.h's critical section, so they are atomic with each other and with the __sync_* ones. Interrupts are
   masked while the object is copied: keep it small. The memory order is ignored: every one is sequentially
   consistent. */

#include "lock.h"

typedef unsigned u32;
typedef unsigned char u8;
typedef unsigned long long u64 __attribute__((aligned(4)));

static inline void copy(volatile void *to, const volatile void *from, u32 n) {
  if (((u32)to | (u32)from | n) & 3)
    for (u32 i = 0; i < n; i++)
      ((volatile u8 *)to)[i] = ((const volatile u8 *)from)[i];
  else
    for (u32 i = 0; i < n / 4; i++)
      ((volatile u32 *)to)[i] = ((const volatile u32 *)from)[i];
}

void atomic_load(u32 n, const volatile void *p, void *result, int order) __asm__("__atomic_load");
void atomic_load(u32 n, const volatile void *p, void *result, int order) {
  u32 s = irq_save();
  copy(result, p, n);
  irq_restore(s);
}

void atomic_store(u32 n, volatile void *p, const void *value, int order) __asm__("__atomic_store");
void atomic_store(u32 n, volatile void *p, const void *value, int order) {
  u32 s = irq_save();
  copy(p, value, n);
  irq_restore(s);
}

/* result may be value itself: the new bytes go out before the old ones come in */
void atomic_exchange(u32 n, volatile void *p, void *value, void *result, int order) __asm__("__atomic_exchange");
void atomic_exchange(u32 n, volatile void *p, void *value, void *result, int order) {
  u32 s = irq_save();
  for (u32 i = 0; i < n; i++) {
    u8 old = ((volatile u8 *)p)[i];
    ((volatile u8 *)p)[i] = ((volatile u8 *)value)[i];
    ((volatile u8 *)result)[i] = old;
  }
  irq_restore(s);
}

_Bool atomic_cas(u32 n, volatile void *p, void *expected, const void *value, int success, int failure)
    __asm__("__atomic_compare_exchange");
_Bool atomic_cas(u32 n, volatile void *p, void *expected, const void *value, int success, int failure) {
  u32 s = irq_save(), i = 0;
  while (i < n && ((volatile u8 *)p)[i] == ((volatile u8 *)expected)[i])
    i++;
  if (i == n)
    copy(p, value, n);
  else
    copy(expected, p, n);
  irq_restore(s);
  return i == n;
}

/* What the compiler answers itself when it knows the size (std::atomic<int>::is_always_lock_free), which this must
   agree with: true where it makes __sync_* calls or plain accesses. Those calls do hold the core lock, for a few
   instructions with interrupts masked, so no interrupt or task can meet it taken. */
_Bool atomic_is_lock_free(u32 n, const volatile void *p) __asm__("__atomic_is_lock_free");
_Bool atomic_is_lock_free(u32 n, const volatile void *p) {
  return (n == 1 || n == 2 || n == 4) && !((u32)p & (n - 1));
}

/* an aligned 64-bit object */
u64 load_8(const volatile u64 *p, int order) __asm__("__atomic_load_8");
u64 load_8(const volatile u64 *p, int order) {
  u32 s = irq_save();
  u64 v = *p;
  irq_restore(s);
  return v;
}

void store_8(volatile u64 *p, u64 v, int order) __asm__("__atomic_store_8");
void store_8(volatile u64 *p, u64 v, int order) {
  u32 s = irq_save();
  *p = v;
  irq_restore(s);
}

_Bool cas_8(volatile u64 *p, u64 *expected, u64 v, int success, int failure) __asm__("__atomic_compare_exchange_8");
_Bool cas_8(volatile u64 *p, u64 *expected, u64 v, int success, int failure) {
  u32 s = irq_save();
  u64 old = *p;
  _Bool same = old == *expected;
  if (same)
    *p = v;
  irq_restore(s);
  if (!same)
    *expected = old;
  return same;
}

#define RMW(NAME, EXPR)                                                                                       \
  u64 NAME##_8(volatile u64 *p, u64 v, int order) __asm__("__atomic_" #NAME "_8");                            \
  u64 NAME##_8(volatile u64 *p, u64 v, int order) {                                                           \
    u32 s = irq_save();                                                                                       \
    u64 old = *p;                                                                                             \
    *p = (EXPR);                                                                                              \
    irq_restore(s);                                                                                           \
    return old;                                                                                               \
  }

RMW(exchange, v)
RMW(fetch_add, old + v)
RMW(fetch_sub, old - v)
RMW(fetch_and, old & v)
RMW(fetch_or, old | v)
RMW(fetch_xor, old ^ v)
RMW(fetch_nand, ~(old & v))
