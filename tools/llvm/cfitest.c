/* SPDX-FileCopyrightText: 2026 Julius Vitkauskas */
/* SPDX-License-Identifier: MIT-0 */
/* Frames tools/llvm/ctest.c does not have, for tools/llvm/cfitest.py --run frames. */
#define NI __attribute__((noinline))
static volatile int V[8];
static NI int leaf(int x) { return x * 3 + V[0]; }
static NI int fill(int *p, int n) { int s = 0; for (int i = 0; i < n; i++) s += p[i] = leaf(i); return s; }
/* sp moves by an amount known only at run time: r7 is the frame base */
static NI int vla(int n) { int a[n]; int s = fill(a, n); if (n > 3) { int b[n - 2]; s += fill(b, n - 2) + a[1]; } return s; }
static NI int vla8(int n, int a4, int a5, int a6, int a7, int a8) {
  int a[n]; return fill(a, n) + leaf(a4) + a5 * a6 + leaf(a7) + a8; }
/* more than one step of sp */
static NI int big(int n) { int a[3000]; a[n] = 0; return fill(a, n) + a[n]; }
/* returns in the middle, in an if block or not */
static NI int early(int x) { int a[4] = {0}; if (x < 2) return x; if (leaf(x) & 1) return fill(a, 4); return early(x - 1) + a[x & 3] * 0; }
static NI int early2(int x, int y) { if (!x) return 7; V[1] = leaf(y); if (V[1] == 5) return y; V[2] = leaf(x); return V[2]; }
static NI int va(int n, ...) {
  __builtin_va_list l; __builtin_va_start(l, n); int s = 0;
  while (n--) s += leaf(__builtin_va_arg(l, int)); __builtin_va_end(l); return s; }
static NI int va3(int n, int m, int k, ...) {
  __builtin_va_list l; int t[n]; __builtin_va_start(l, k); t[0] = __builtin_va_arg(l, int); __builtin_va_end(l);
  return fill(t, n) + leaf(m) + k; }
static NI int tail(int x) { V[3] = leaf(x); return early(x + 1); }
static NI int (*volatile fp)(int) = leaf;
static NI int many(int a, int b, int c, int d) {
  int e = fp(a), f = fp(b), g = fp(c), h = fp(d), i = fp(a + b), j = fp(c + d), k = fp(a - c), l = fp(b - d);
  return leaf(e ^ f) + g * h + i * j + k * l + leaf(e + f + g + h + i + j + k + l); }
static NI int sw(int x) { switch (x) { case 0: return leaf(4); case 1: return vla(2); case 2: V[4] = 1; return 9;
  case 3: return fp(6); case 4: V[5] = leaf(2); break; case 5: return va(2, 1, 2); case 6: return early(5); } return leaf(x); }
int frames(void) {
  int s = 0;
  for (int i = 0; i < 6; i++) {
    s += vla(i + 1) + vla8(i + 1, 4, 5, 6, 7, i) + early(i) + early2(i, i + 1) + tail(i) + many(i, 2, 3, 4);
    s += va(i, 1, 2, 3, 4, 5, 6) + va3(i + 1, 2, 3, 4);
  }
  for (int i = 0; i < 8; i++) s += sw(i);
  return s + big(20);
}
