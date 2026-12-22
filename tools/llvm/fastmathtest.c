// SPDX-FileCopyrightText: 2026 Julius Vitkauskas
// SPDX-License-Identifier: MIT-0
// The runtime's __copex_* functions (compiler-rt/lib/builtins/pi32v2/fastmath.c of the LLVM fork, what sinf and the
// others are with -ffast-math). The same file is built twice: for the chip (-mcpu=ac791n -O2), where it writes the
// 1250 results of each function and what a call costs to stdout, in binary; and for a PC (cc -O1 -lm), where
// `fastmathtest FILE` makes the same arguments and compares. -DSEED=n for other arguments, on both.
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef SEED
#define SEED 1
#endif
#define FN(M)                                                                                                          \
  M(sinf, 1)                                                                                                           \
  M(cosf, 1) M(tanf, 1) M(expf, 1) M(exp2f, 1) M(exp10f, 1) M(logf, 1) M(log2f, 1) M(log10f, 1) M(powf, 2) M(tanhf, 1) \
      M(sqrtf, 1) M(hypotf, 2) M(atan2f, 2)
enum {
#define E1(n, a) K_##n,
  FN(E1) KN
};
static unsigned seed;
static unsigned rnd(void) {
  seed ^= seed << 13;
  seed ^= seed >> 17;
  return seed ^= seed << 5;
}
static float F(unsigned u) {
  float f;
  memcpy(&f, &u, 4);
  return f;
}
static const uint32_t sp[] = {0,          0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0x3f800000,
                              0xbf800000, 1,          0x80000001, 0x007fffff, 0x807fffff, 0x00800000,
                              0x7f7fffff, 0xff7fffff, 0x40000000, 0xc0400000, 0x3f000000, 0xbf000000,
                              0x00400000, 0x7f000000, 0x4b800000, 0xcb7fffff};
enum { NS = sizeof sp / 4, N = 1250 };
static float near(float a, float w) { return a + w * ((int)(rnd() >> 8) - (1 << 23)) / (1 << 23); }
static void arg(int f, int two, int i, float *x, float *y) {
  *y = 0;
  if (two) {
    if (i < NS * NS) {
      *x = F(sp[i / NS]), *y = F(sp[i % NS]);
      return;
    }
  } else if (i < NS) {
    *x = F(sp[i]);
    return;
  }
  unsigned a = rnd(), b = rnd();
  *x = F(a), *y = F(b);
  if (i & 1)
    switch (f) {
    case K_sinf:
    case K_cosf:
    case K_tanf:
      *x = near(0, i & 2 ? 7 : .5f);
      break;
    case K_expf:
      *x = near(i & 2 ? 0 : i & 4 ? 88 : -87, i & 2 ? 90 : 1);
      break;
    case K_exp2f:
      *x = near(i & 2 ? 0 : i & 4 ? 128 : -126, i & 2 ? 128 : 1);
      break;
    case K_exp10f:
      *x = near(i & 2 ? 0 : i & 4 ? 38.5f : -37.9f, i & 2 ? 38 : .1f);
      break;
    case K_logf:
    case K_log2f:
    case K_log10f:
      *x = i & 2 ? near(1, .4f) : near(1, .001f);
      break;
    case K_powf:
      *x = i & 2 ? near(1, .3f) : near(5, 5), *y = i & 4 ? near(0, 20) : near(0, 2);
      if (i & 8)
        *x = -*x, *y = (int)*y;
      break;
    case K_tanhf:
      *x = near(0, i & 2 ? 5 : .3f);
      break;
    case K_hypotf:
    case K_atan2f:
      *y = F((b & 0x807fffff) | ((a >> 23 & 255) + (i & 2 ? (int)(b >> 23 & 63) - 32 : 0) & 255) << 23);
      if (i & 4)
        *x = near(0, 1), *y = near(0, i & 8 ? 1 : .05f);
      break;
    }
  else if (f == K_powf)
    *x = F(a & 0x7fffffff), *y = near(0, i & 2 ? 40 : 2);
}
#ifdef __PI32V2__
#define DECL(n, a) float __copex_##n();
float __copex_sinf(float), __copex_cosf(float), __copex_tanf(float), __copex_expf(float), __copex_exp2f(float),
    __copex_exp10f(float), __copex_logf(float), __copex_log2f(float), __copex_log10f(float), __copex_powf(float, float),
    __copex_tanhf(float), __copex_sqrtf(float), __copex_hypotf(float, float), __copex_atan2f(float, float);
#define C1(n) __copex_##n(x)
#define C2(n) __copex_##n(x, y)
#define TIMER (*(volatile unsigned *)0x10804)
int main(void) {
#define RUN(n, a)                                                                                                      \
  seed = SEED * 1000003u + K_##n + 1;                                                                                  \
  for (int i = 0; i < N; i++) {                                                                                        \
    float x, y;                                                                                                        \
    arg(K_##n, a == 2, i, &x, &y);                                                                                     \
    float r = C##a(n);                                                                                                 \
    fwrite(&r, 4, 1, stdout);                                                                                          \
  }
  FN(RUN)(*(volatile unsigned *)0x10800) = 0;
  (*(volatile unsigned *)0x10808) = ~0u;
  TIMER = 0;
  (*(volatile unsigned *)0x10800) = 0x4009;
  static float in[256];
  volatile float out;
  for (int i = 0; i < 256; i++)
    in[i] = 0.3f + i * (1.2f / 256);
#define TIME(n, a)                                                                                                     \
  {                                                                                                                    \
    unsigned best = ~0u;                                                                                               \
    for (int k = 0; k < 5; k++) {                                                                                      \
      unsigned t = TIMER;                                                                                              \
      for (int i = 0; i < 256; i++) {                                                                                  \
        float x = in[i], y = .7f;                                                                                      \
        (void)y;                                                                                                       \
        out = C##a(n);                                                                                                 \
      }                                                                                                                \
      t = TIMER - t;                                                                                                   \
      if (t < best)                                                                                                    \
        best = t;                                                                                                      \
    }                                                                                                                  \
    fwrite(&best, 4, 1, stdout);                                                                                       \
  }
#define base(x) x
  {
    unsigned best = ~0u;
    for (int k = 0; k < 5; k++) {
      unsigned t = TIMER;
      for (int i = 0; i < 256; i++)
        out = in[i];
      t = TIMER - t;
      if (t < best)
        best = t;
    }
    fwrite(&best, 4, 1, stdout);
  }
  FN(TIME)
  return 0;
}
#else
static double exp10_(double x) { return pow(10, x); }
#define exp10 exp10_
#define H1(n) n(x)
static double ref(int f, double x, double y) {
  switch (f) {
  case K_sinf:
    return sin(x);
  case K_cosf:
    return cos(x);
  case K_tanf:
    return tan(x);
  case K_expf:
    return exp(x);
  case K_exp2f:
    return exp2(x);
  case K_exp10f:
    return exp10_(x);
  case K_logf:
    return log(x);
  case K_log2f:
    return log2(x);
  case K_log10f:
    return log10(x);
  case K_powf:
    return pow(x, y);
  case K_tanhf:
    return tanh(x);
  case K_sqrtf:
    return sqrt(x);
  case K_hypotf:
    return hypot(x, y);
  case K_atan2f:
    return atan2(x, y);
  }
  return 0;
}
int main(int c, char **v) {
  static const char *nm[] = {
#define NM(n, a) #n,
      FN(NM)};
  FILE *h = fopen(v[1], "rb");
  static const int two[] = {
#define TW(n, a) a == 2,
      FN(TW)};
  for (int f = 0; f < KN; f++) {
    seed = SEED * 1000003u + f + 1;
    double wr = 0, wa = 0;
    float rx = 0, ry = 0, ax = 0, ay = 0;
    int bad = 0;
    for (int i = 0; i < N; i++) {
      float x, y, r;
      arg(f, two[f], i, &x, &y);
      if (fread(&r, 4, 1, h) != 1)
        return 1;
      double e = ref(f, x, y);
      float ef = (float)e;
      int ok = isnan(ef)                           ? isnan(r)
               : isinf(ef) || isinf(r) || isnan(r) ? r == ef
               : ef == 0 || fabs(e) < FLT_MIN ? fabsf(r) <= 1.2e-38f && (r != 0 || ef != 0 || signbit(r) == signbit(ef))
                                              : 1;
      if (!ok) {
        if (bad++ < 6)
          printf("  %s(%a, %a) = %g, not %g\n", nm[f], x, y, r, ef);
        continue;
      }
      if (!isfinite(ef) || fabs(e) < FLT_MIN)
        continue;
      double d = fabs(r - e), q = d / fabs(e);
      if (f < 3 && fabs(x) > 1.5)
        q = 0;
      if (f < 3 && fabs(x) > 100)
        d = 0;
      if (f == K_powf)
        q /= 1 + fabs(y * log(fabs(x)));
      if (q > wr)
        wr = q, rx = x, ry = y;
      if (d > wa && fabs(e) <= 1.01)
        wa = d, ax = x, ay = y;
    }
    printf("%-7s relative %.1e at %g %g; absolute (to 1) %.1e at %g %g; %d wrong\n", nm[f], wr, rx, ry, wa, ax, ay,
           bad);
  }
  unsigned b, t;
  if (fread(&b, 4, 1, h) == 1)
    for (int f = 0; f < KN && fread(&t, 4, 1, h) == 1; f++)
      printf("%s %.0f  ", nm[f], (t - (double)b) * 4 / 256);
  puts("cycles");
}
#endif
