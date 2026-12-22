// SPDX-FileCopyrightText: 2026 jumkey
// SPDX-License-Identifier: MIT-0
// Standalone source of the AC791N copex.ppi and ISA gap hardware probes
// run on a Xiaodu smart speaker PCB (JieLi AC791N / WL82 @ 320 MHz).
// Requires a Serial.printf / Serial.println / delay / micros environment.

#include <Arduino.h>
#include <cstdint>

typedef uint64_t (*copex_fn_t)(uint32_t lo, uint32_t hi);

#define DEFINE_COPEX_FN(M) \
static __attribute__((noinline)) uint64_t copex_m##M(uint32_t lo, uint32_t hi) { \
    register uint32_t r0 __asm__("r0") = lo; \
    register uint32_t r1 __asm__("r1") = hi; \
    __asm__ volatile (".short 0xe1ff, " #M "\n\t" : "+r"(r0), "+r"(r1) :: "memory"); \
    return ((uint64_t)r1 << 32) | (uint64_t)r0; \
}

DEFINE_COPEX_FN(0)  DEFINE_COPEX_FN(1)  DEFINE_COPEX_FN(2)  DEFINE_COPEX_FN(3)
DEFINE_COPEX_FN(4)  DEFINE_COPEX_FN(5)  DEFINE_COPEX_FN(6)  DEFINE_COPEX_FN(7)
DEFINE_COPEX_FN(8)  DEFINE_COPEX_FN(9)  DEFINE_COPEX_FN(10) DEFINE_COPEX_FN(11)
DEFINE_COPEX_FN(12) DEFINE_COPEX_FN(13) DEFINE_COPEX_FN(14) DEFINE_COPEX_FN(15)
DEFINE_COPEX_FN(16) DEFINE_COPEX_FN(17) DEFINE_COPEX_FN(18) DEFINE_COPEX_FN(19)
DEFINE_COPEX_FN(20) DEFINE_COPEX_FN(21) DEFINE_COPEX_FN(22) DEFINE_COPEX_FN(23)
DEFINE_COPEX_FN(24) DEFINE_COPEX_FN(25) DEFINE_COPEX_FN(26) DEFINE_COPEX_FN(27)
DEFINE_COPEX_FN(28) DEFINE_COPEX_FN(29) DEFINE_COPEX_FN(30) DEFINE_COPEX_FN(31)

static const copex_fn_t kCopexFns[32] = {
    copex_m0,  copex_m1,  copex_m2,  copex_m3,  copex_m4,  copex_m5,  copex_m6,  copex_m7,
    copex_m8,  copex_m9,  copex_m10, copex_m11, copex_m12, copex_m13, copex_m14, copex_m15,
    copex_m16, copex_m17, copex_m18, copex_m19, copex_m20, copex_m21, copex_m22, copex_m23,
    copex_m24, copex_m25, copex_m26, copex_m27, copex_m28, copex_m29, copex_m30, copex_m31,
};

void run_copex_probe(void)
{
    static const uint32_t kVecLo[5] = {
        0x00000000U, /* V0: zero */
        0x01000000U, /* V1: Q24(1.0) -> exp(1) */
        0x00C00000U, /* V2: Q23(1.5) -> ln(1.5) */
        0x10000000U, /* V3: Q29(0.5) */
        0x3F800000U, /* V4: IEEE-754 1.0f */
    };
    static const uint32_t kVecHi[5] = {
        0x00000000U, /* V0: 0 */
        0x00000001U, /* V1: 1 */
        0x00000001U, /* V2: 1 */
        0x08000000U, /* V3: Q29(0.25) */
        0x3F000000U, /* V4: IEEE-754 0.5f */
    };

    Serial.println("[COPEX] Probing modes 0..31 (encoding ff e1 <m> 00, r1_r0 = copex(r1_r0) (m)):");
    Serial.println("[COPEX] V0=(0,0) V1=(01000000,1) V2=(00C00000,1) V3=(10000000,08000000) V4=(3F800000,3F000000)");
    for (int m = 0; m < 32; m++) {
        Serial.printf("[COPEX] m=%2d", m);
        for (int v = 0; v < 5; v++) {
            uint64_t r = kCopexFns[m](kVecLo[v], kVecHi[v]);
            uint32_t olo = (uint32_t)(r & 0xFFFFFFFFU);
            uint32_t ohi = (uint32_t)(r >> 32);
            Serial.printf(" V%d=%08x/%08x", v, (unsigned)olo, (unsigned)ohi);
        }
        Serial.println();
    }

    /* Mode 15 in-range determinism check (Q24(1.0) after m14 vs after m15) + out-of-range check */
    (void)copex_m14(0x10000000U, 0x08000000U);
    uint64_t e1_a = copex_m15(0x01000000U, 0U);
    uint64_t e1_b = copex_m15(0x01000000U, 0U);
    uint64_t e16_a = copex_m15(0x10000000U, 0x08000000U);
    uint64_t e16_b = copex_m15(0x10000000U, 0x08000000U);
    uint64_t ln15 = copex_m23(0x00C00000U, 1U);
    Serial.printf("[COPEX] m15(Q24 1.0): a=%08x/%08x b=%08x/%08x (same=%d)\n",
                  (unsigned)(e1_a & 0xFFFFFFFFU), (unsigned)(e1_a >> 32),
                  (unsigned)(e1_b & 0xFFFFFFFFU), (unsigned)(e1_b >> 32),
                  (e1_a == e1_b) ? 1 : 0);
    Serial.printf("[COPEX] m15(OOR 16.0): a=%08x/%08x b=%08x/%08x (same=%d)\n",
                  (unsigned)(e16_a & 0xFFFFFFFFU), (unsigned)(e16_a >> 32),
                  (unsigned)(e16_b & 0xFFFFFFFFU), (unsigned)(e16_b >> 32),
                  (e16_a == e16_b) ? 1 : 0);
    Serial.printf("[COPEX] m23(Q23 1.5): lo=0x%08x (Q24=%.6f, expect ln(1.5)=0.405465) hi=0x%08x\n",
                  (unsigned)(ln15 & 0xFFFFFFFFU),
                  (double)((int32_t)(ln15 & 0xFFFFFFFFU)) / 16777216.0,
                  (unsigned)(ln15 >> 32));

    struct EdgeCase {
        const char *tag;
        uint8_t mode;
        uint32_t lo;
        uint32_t hi;
    };
    static const EdgeCase kEdges[] = {
        /* Signed zero & subnormal */
        { "add(-0,+0)",     11, 0x80000000U, 0x00000000U },
        { "add(-0,-0)",     11, 0x80000000U, 0x80000000U },
        { "add(sub,1)",     11, 0x00000001U, 0x3F800000U },
        { "add(sub,sub)",   11, 0x00000001U, 0x00000001U },
        { "add(Inf,-Inf)",  11, 0x7F800000U, 0xFF800000U },
        { "add(qNaN,1)",    11, 0x7FC00000U, 0x3F800000U },
        { "sub(+0,-0)",     12, 0x80000000U, 0x00000000U },
        { "sub(Inf,Inf)",   12, 0x7F800000U, 0x7F800000U },
        /* fptosi rounding & overflow (m13) */
        { "f2i(+1.5)",      13, 0x3FC00000U, 0U },
        { "f2i(+2.5)",      13, 0x40200000U, 0U },
        { "f2i(-1.5)",      13, 0xBFC00000U, 0U },
        { "f2i(-1.7)",      13, 0xBFD9999AU, 0U },
        { "f2i(-2.5)",      13, 0xC0200000U, 0U },
        { "f2i(+1e20)",     13, 0x60AD78ECU, 0U },
        { "f2i(-1e20)",     13, 0xE0AD78ECU, 0U },
        { "f2i(qNaN)",      13, 0x7FC00000U, 0U },
        /* sitofp edge & rounding tie (m14) */
        { "i2f(INT_MIN)",   14, 0x80000000U, 0U },
        { "i2f(INT_MAX)",   14, 0x7FFFFFFFU, 0U },
        { "i2f(-1)",        14, 0xFFFFFFFFU, 0U },
        { "i2f(2^24+1)",    14, 0x01000001U, 0U },
        /* mul / div / ln / sqrt / exp special values */
        { "mul(Inf,0)",     25, 0x7F800000U, 0x00000000U },
        { "mul(qNaN,1)",    25, 0x7FC00000U, 0x3F800000U },
        { "mul(sub,2)",     25, 0x00000001U, 0x40000000U },
        { "div(1/+0)",      26, 0x00000000U, 0x3F800000U },
        { "div(-1/+0)",     26, 0x00000000U, 0xBF800000U },
        { "div(1/-0)",      26, 0x80000000U, 0x3F800000U },
        { "div(Inf/Inf)",   26, 0x7F800000U, 0x7F800000U },
        { "div(qNaN/1)",    26, 0x3F800000U, 0x7FC00000U },
        { "ln(-1)",         23, 0xBF800000U, 0U },
        { "ln(-0)",         23, 0x80000000U, 0U },
        { "sqrt(-1)",       24, 0xBF800000U, 0U },
        { "sqrt(-0)",       24, 0x80000000U, 0U },
        { "exp(+100)",      22, 0x42C80000U, 0U },
        { "exp(-100)",      22, 0xC2C80000U, 0U },
    };
    Serial.println("[COPEX-IEEE] Edge cases (lo/hi):");
    for (size_t i = 0U; i < sizeof(kEdges) / sizeof(kEdges[0]); i++) {
        uint64_t r = kCopexFns[kEdges[i].mode](kEdges[i].lo, kEdges[i].hi);
        Serial.printf("[COPEX-IEEE] %-14s m=%2u -> %08x/%08x\n",
                      kEdges[i].tag,
                      (unsigned)kEdges[i].mode,
                      (unsigned)(r & 0xFFFFFFFFU),
                      (unsigned)(r >> 32));
    }

    static const EdgeCase kFix[] = {
        /* m0: cos/sin Q24*pi wrap & sign */
        { "m0(+0.5)",       0, 0x00800000U, 0U },
        { "m0(-0.5)",       0, 0xFF800000U, 0U },
        { "m0(-1.0)",       0, 0xFF000000U, 0U },
        { "m0(+1.5)",       0, 0x01800000U, 0U },
        { "m0(+2.0)",       0, 0x02000000U, 0U },
        { "m0(+2.5)",       0, 0x02800000U, 0U },
        /* m1: atan2 4 quadrants + INT_MIN */
        { "m1(+,+)",        1, 100U, 100U },
        { "m1(-,+)",        1, (uint32_t)-100, 100U },
        { "m1(-,-)",        1, (uint32_t)-100, (uint32_t)-100 },
        { "m1(+,-)",        1, 100U, (uint32_t)-100 },
        { "m1(MIN,0)",      1, 0x80000000U, 0U },
        /* m2: hypot q-shift & sign */
        { "m2(1,0)",        2, 1U, 0U },
        { "m2(2^30,0)",     2, 0x40000000U, 0U },
        { "m2(MIN,0)",      2, 0x80000000U, 0U },
        { "m2(-100,-100)",  2, (uint32_t)-100, (uint32_t)-100 },
        /* m3: cosh/sinh Q24 range, saturation & wrap */
        { "m3(-1.5)",       3, 0xFE800000U, 0U },
        { "m3(-1.0)",       3, 0xFF000000U, 0U },
        { "m3(-0.5)",       3, 0xFF800000U, 0U },
        { "m3(+1.11)",      3, 0x011C28F6U, 0U },
        { "m3(+1.12)",      3, 0x011EB852U, 0U },
        { "m3(+1.5)",       3, 0x01800000U, 0U },
        { "m3(+8.0)",       3, 0x08000000U, 0U },
        { "m3(+15.5)",      3, 0x0F800000U, 0U },
        { "m3(+16.0)",      3, 0x10000000U, 0U },
        /* m4/m5: atanh & sqrt(x^2-y^2)*Kh signs & limit */
        { "m4(1000,500)",   4, 1000U, 500U },
        { "m4(-1000,500)",  4, (uint32_t)-1000, 500U },
        { "m4(-1000,-500)", 4, (uint32_t)-1000, (uint32_t)-500 },
        { "m4(1000,-500)",  4, 1000U, (uint32_t)-500 },
        { "m4(1000,800)",   4, 1000U, 800U },
        { "m4(1000,810)",   4, 1000U, 810U },
        { "m5(1000,500)",   5, 1000U, 500U },
        { "m5(-1000,-500)", 5, (uint32_t)-1000, (uint32_t)-500 },
        { "m5(1000,800)",   5, 1000U, 800U },
        { "m5(1000,810)",   5, 1000U, 810U },
        /* m6: exp Q24 range & wrap */
        { "m6(-20.0)",      6, 0xEC000000U, 0U },
        { "m6(-16.0)",      6, 0xF0000000U, 0U },
        { "m6(-15.5)",      6, 0xF0800000U, 0U },
        { "m6(-10.0)",      6, 0xF6000000U, 0U },
        { "m6(-1.0)",       6, 0xFF000000U, 0U },
        { "m6(+15.5)",      6, 0x0F800000U, 0U },
        { "m6(+16.0)",      6, 0x10000000U, 0U },
        { "m6(+16.5)",      6, 0x10800000U, 0U },
        { "m6(+20.0)",      6, 0x14000000U, 0U },
        { "m6(+31.5)",      6, 0x1F800000U, 0U },
        /* m7/m8: ln & sqrt input q_in = y bit-width & signedness */
        { "m7(2^24,q=0)",   7, 0x01000000U, 0U },
        { "m7(2^24,q=24)",  7, 0x01000000U, 24U },
        { "m7(2^24,q=31)",  7, 0x01000000U, 31U },
        { "m7(2^24,q=32)",  7, 0x01000000U, 32U },
        { "m7(2^24,q=63)",  7, 0x01000000U, 63U },
        { "m7(2^24,q=64)",  7, 0x01000000U, 64U },
        { "m7(2^24,q=127)", 7, 0x01000000U, 127U },
        { "m7(2^24,q=-1)",  7, 0x01000000U, 0xFFFFFFFFU },
        { "m7(-16,q=0)",    7, (uint32_t)-16, 0U },
        { "m8(2^24,q=0)",   8, 0x01000000U, 0U },
        { "m8(2^24,q=24)",  8, 0x01000000U, 24U },
        { "m8(2^24,q=31)",  8, 0x01000000U, 31U },
        { "m8(2^24,q=32)",  8, 0x01000000U, 32U },
        { "m8(2^24,q=63)",  8, 0x01000000U, 63U },
        { "m8(2^24,q=-1)",  8, 0x01000000U, 0xFFFFFFFFU },
        { "m8(-16,q=0)",    8, (uint32_t)-16, 0U },
        /* m9/m10: mul & div signs */
        { "m9(-1000,500)",  9, (uint32_t)-1000, 500U },
        { "m9(-1000,-500)", 9, (uint32_t)-1000, (uint32_t)-500 },
        { "m10(-1000,500)", 10, (uint32_t)-1000, 500U },
        { "m10(-1000,-500)",10, (uint32_t)-1000, (uint32_t)-500 },
        { "m10(1000,-500)", 10, 1000U, (uint32_t)-500 },
    };
    Serial.println("[COPEX-FIX] Modes 0..10 Q-format & range (lo/hi):");
    for (size_t i = 0U; i < sizeof(kFix) / sizeof(kFix[0]); i++) {
        uint64_t r = kCopexFns[kFix[i].mode](kFix[i].lo, kFix[i].hi);
        Serial.printf("[COPEX-FIX] %-16s m=%2u -> %08x/%08x\n",
                      kFix[i].tag,
                      (unsigned)kFix[i].mode,
                      (unsigned)(r & 0xFFFFFFFFU),
                      (unsigned)(r >> 32));
    }
}

static __attribute__((noinline)) uint64_t probe_madd_ssat(uint32_t lo, uint32_t hi, uint32_t s, uint32_t *psr_out)
{
    register uint32_t r0 __asm__("r0") = lo;
    register uint32_t r1 __asm__("r1") = hi;
    register uint32_t r2 __asm__("r2") = s;
    uint32_t psr = 0U;
    __asm__ volatile (
        ".short 0xe5c1, 0x0129\n\t" /* r1_r0 += r2.l,r2.h *|* 1 (ssat) */
        "%2 = psr\n\t"
        : "+r"(r0), "+r"(r1), "=r"(psr)
        : "r"(r2)
        : "memory"
    );
    if (psr_out) *psr_out = psr;
    return ((uint64_t)r1 << 32) | (uint64_t)r0;
}

static __attribute__((noinline)) uint64_t probe_madd_usat(uint32_t lo, uint32_t hi, uint32_t s, uint32_t *psr_out)
{
    register uint32_t r0 __asm__("r0") = lo;
    register uint32_t r1 __asm__("r1") = hi;
    register uint32_t r2 __asm__("r2") = s;
    uint32_t psr = 0U;
    __asm__ volatile (
        ".short 0xe5c0, 0x0129\n\t" /* r1_r0 += r2.l,r2.h *|* 1 (usat) */
        "%2 = psr\n\t"
        : "+r"(r0), "+r"(r1), "=r"(psr)
        : "r"(r2)
        : "memory"
    );
    if (psr_out) *psr_out = psr;
    return ((uint64_t)r1 << 32) | (uint64_t)r0;
}

static __attribute__((noinline)) uint32_t probe_ld_npc_r_mod0(uint32_t off)
{
    register uint32_t r0 __asm__("r0") = 0U;
    register uint32_t r1 __asm__("r1") = off;
    __asm__ volatile (
        ".balign 4\n\t"
        ".short 0xe860, 0x0100\n\t" /* +0: r0 = [npc + r1] */
        "goto 1f\n\t"               /* +4: 2B short goto over markers */
        ".short 0x0000\n\t"         /* +6: nop */
        ".long 0xAAAA1111\n\t"      /* +8 */
        ".long 0xBBBB2222\n\t"      /* +12 */
        "1:\n\t"
        : "+r"(r0) : "r"(r1) : "memory"
    );
    return r0;
}

static __attribute__((noinline)) uint32_t probe_ld_npc_r_mod2(uint32_t off)
{
    register uint32_t r0 __asm__("r0") = 0U;
    register uint32_t r1 __asm__("r1") = off;
    __asm__ volatile (
        ".balign 4\n\t"
        ".short 0x0000\n\t"         /* +0: nop */
        ".short 0xe860, 0x0100\n\t" /* +2: r0 = [npc + r1] */
        "goto 1f\n\t"               /* +6: 2B short goto over markers */
        ".long 0xAAAA1111\n\t"      /* +8 */
        ".long 0xBBBB2222\n\t"      /* +12 */
        "1:\n\t"
        : "+r"(r0) : "r"(r1) : "memory"
    );
    return r0;
}

static __attribute__((noinline)) uint64_t probe_rep_reg(uint32_t cnt)
{
    register uint32_t r0 __asm__("r0") = cnt;
    register uint32_t r1 __asm__("r1") = 0U;
    __asm__ volatile (
        ".short 0x0300, 0x8119\n\t" /* rep 2 r0 { r1 += 1 } */
        : "+r"(r0), "+r"(r1) :: "memory"
    );
    return ((uint64_t)r0 << 32) | (uint64_t)r1;
}

static __attribute__((noinline)) uint64_t probe_par_alu16(uint32_t a, uint32_t b)
{
    register uint32_t r0 __asm__("r0") = a;
    register uint32_t r1 __asm__("r1") = b;
    register uint32_t r2 __asm__("r2") = 0U;
    __asm__ volatile (
        ".short 0xdc01, 0x1c1a\n\t" /* r1 = r0 + r0 # ; r2 = r1 + r1 */
        : "+r"(r1), "+r"(r2) : "r"(r0) : "memory"
    );
    return ((uint64_t)r1 << 32) | (uint64_t)r2;
}

static __attribute__((noinline)) uint64_t probe_par_alu32(uint32_t a, uint32_t b)
{
    register uint32_t r0 __asm__("r0") = a;
    register uint32_t r1 __asm__("r1") = b;
    register uint32_t r2 __asm__("r2") = 0U;
    __asm__ volatile (
        ".short 0xdc01, 0xe102, 0x1100\n\t" /* r1 = r0 + r0 # ; r2 = r1 + 256 */
        : "+r"(r1), "+r"(r2) : "r"(r0) : "memory"
    );
    return ((uint64_t)r1 << 32) | (uint64_t)r2;
}

static __attribute__((noinline)) uint32_t probe_nest_rep_if(uint32_t cond)
{
    register uint32_t r0 __asm__("r0") = cond;
    register uint32_t r2 __asm__("r2") = 0U;
    __asm__ volatile (
        ".short 0x8220, 0xea10, 0x0000, 0x812a\n\t" /* rep 6 3 { if ((r0 & r0) == 0) { r2 += 1 } } */
        : "+r"(r2) : "r"(r0) : "memory"
    );
    return r2;
}

static __attribute__((noinline)) uint32_t probe_nest_if_if(uint32_t c0, uint32_t c1)
{
    register uint32_t r0 __asm__("r0") = c0;
    register uint32_t r1 __asm__("r1") = c1;
    register uint32_t r2 __asm__("r2") = 0U;
    __asm__ volatile (
        ".short 0xea10, 0x4000, 0xea11, 0x0100, 0x812a\n\t"
        : "+r"(r2) : "r"(r0), "r"(r1) : "memory"
    );
    return r2;
}

static __attribute__((noinline)) uint32_t probe_nest_if_rep(uint32_t cond)
{
    register uint32_t r0 __asm__("r0") = cond;
    register uint32_t r2 __asm__("r2") = 0U;
    __asm__ volatile (
        ".short 0xea10, 0x4000, 0x8100, 0x812a\n\t" /* if ((r0&r0)==0) { rep 2 2 { r2 += 1 } } */
        : "+r"(r2) : "r"(r0) : "memory"
    );
    return r2;
}

static __attribute__((noinline)) uint32_t probe_nest_rep_rep(void)
{
    register uint32_t r2 __asm__("r2") = 0U;
    __asm__ volatile (
        ".short 0x8110, 0x8100, 0x812a\n\t" /* rep 4 2 { rep 2 2 { r2 += 1 } } */
        : "+r"(r2) :: "memory"
    );
    return r2;
}

static __attribute__((noinline)) void probe_push_plain_loop(uint32_t n)
{
    for (uint32_t i = 0U; i < n; i++) {
        __asm__ volatile (
            ".short 0xe8d8, 0x000f\n\t" /* [--sp] = {r3-r0} */
            ".short 0x0440\n\t"         /* {r3-r0} = [sp++] */
            ::: "memory"
        );
    }
}

static __attribute__((noinline)) void probe_push_c_loop(uint32_t n)
{
    for (uint32_t i = 0U; i < n; i++) {
        __asm__ volatile (
            ".short 0xe8dc, 0x000f\n\t" /* [--sp] = {r3-r0} (c) */
            ".short 0x0440\n\t"         /* {r3-r0} = [sp++] */
            ::: "memory"
        );
    }
}

void run_isa_gap_probe(void)
{
    Serial.println("[ISA-GAP] Starting Tier-1 hardware probes...");

    /* 1. madd.mul2.prhrhi.{ssat,usat} 32-bit clamping */
    uint32_t psr0 = 0U, psr1 = 0U, psr2 = 0U;
    uint64_t ms1 = probe_madd_ssat(0x80000010U, 0x80000010U, 0xFF9CFF9CU, &psr0);
    uint64_t ms2 = probe_madd_ssat(0x7FFFFFF0U, 0x00000000U, 0x00640064U, &psr1);
    uint64_t mu1 = probe_madd_usat(0xFFFFFFF0U, 0x00000000U, 0x00640064U, &psr2);
    Serial.printf("[ISA-GAP] madd.ssat(-ovf,-ovf): lo=%08x hi=%08x psr=%08x\n",
                  (unsigned)(ms1 & 0xFFFFFFFFU), (unsigned)(ms1 >> 32), (unsigned)psr0);
    Serial.printf("[ISA-GAP] madd.ssat(+ovf, ok ): lo=%08x hi=%08x psr=%08x\n",
                  (unsigned)(ms2 & 0xFFFFFFFFU), (unsigned)(ms2 >> 32), (unsigned)psr1);
    Serial.printf("[ISA-GAP] madd.usat(+ovf, ok ): lo=%08x hi=%08x psr=%08x\n",
                  (unsigned)(mu1 & 0xFFFFFFFFU), (unsigned)(mu1 >> 32), (unsigned)psr2);
    delay(15);

    /* 2. ld.w.npc.r at pc % 4 == 0 (off=4) */
    uint32_t npc0 = probe_ld_npc_r_mod0(4U);
    Serial.printf("[ISA-GAP] ld.w.npc.r mod0(off=4): %08x (expect aaaa1111)\n", (unsigned)npc0);
    delay(15);

    /* 3. push.rmask vs push.rmask.c timing */
    uint32_t t0 = micros();
    probe_push_plain_loop(50000U);
    uint32_t dt_plain = (uint32_t)(micros() - t0);
    uint32_t t1 = micros();
    probe_push_c_loop(50000U);
    uint32_t dt_c = (uint32_t)(micros() - t1);
    Serial.printf("[ISA-GAP] push.rmask x50000: plain=%uus  (c)=%uus\n",
                  (unsigned)dt_plain, (unsigned)dt_c);

    /* 4. Nested blocks */
    Serial.printf("[ISA-GAP] nest rep_if: c=0->%u c=1->%u (expect 3, 0)\n",
                  (unsigned)probe_nest_rep_if(0U), (unsigned)probe_nest_rep_if(1U));
    delay(10);
    Serial.println("[ISA-GAP] testing nest if_if...");
    delay(10);
    Serial.printf("[ISA-GAP] nest if_if: (0,0)->%u (0,1)->%u (1,0)->%u (1,1)->%u\n",
                  (unsigned)probe_nest_if_if(0U, 0U), (unsigned)probe_nest_if_if(0U, 1U),
                  (unsigned)probe_nest_if_if(1U, 0U), (unsigned)probe_nest_if_if(1U, 1U));
    delay(10);
    Serial.println("[ISA-GAP] testing nest if_rep...");
    delay(10);
    Serial.printf("[ISA-GAP] nest if_rep: c=0->%u c=1->%u\n",
                  (unsigned)probe_nest_if_rep(0U), (unsigned)probe_nest_if_rep(1U));
    delay(10);
    Serial.println("[ISA-GAP] testing nest rep_rep...");
    delay(10);
    Serial.printf("[ISA-GAP] nest rep_rep: %u\n", (unsigned)probe_nest_rep_rep());
    delay(10);

    /* 5. Parallel pair A # / B with non-load/store B */
    Serial.println("[ISA-GAP] testing par_alu16 (a=10,b=3: par=>r1=20,r2=6 seq=>r1=20,r2=40)...");
    delay(10);
    uint64_t p16 = probe_par_alu16(10U, 3U);
    Serial.printf("[ISA-GAP] par_alu16: r1=%u r2=%u\n", (unsigned)(p16 >> 32), (unsigned)(p16 & 0xFFFFFFFFU));
    delay(10);
    Serial.println("[ISA-GAP] testing par_alu32 (a=10,b=3: par=>r1=20,r2=259 seq=>r1=20,r2=276)...");
    delay(10);
    uint64_t p32 = probe_par_alu32(10U, 3U);
    Serial.printf("[ISA-GAP] par_alu32: r1=%u r2=%u\n", (unsigned)(p32 >> 32), (unsigned)(p32 & 0xFFFFFFFFU));
    delay(10);

    /* 6. rep with count 3, 1, 0 */
    uint64_t rr3 = probe_rep_reg(3U);
    uint64_t rr1 = probe_rep_reg(1U);
    Serial.printf("[ISA-GAP] rep(3): iters=%u rem=%u | rep(1): iters=%u rem=%u\n",
                  (unsigned)(rr3 & 0xFFFFFFFFU), (unsigned)(rr3 >> 32),
                  (unsigned)(rr1 & 0xFFFFFFFFU), (unsigned)(rr1 >> 32));
    Serial.println("[ISA-GAP] testing rep(0)...");
    delay(15);
    uint64_t rr0 = probe_rep_reg(0U);
    Serial.printf("[ISA-GAP] rep(0): iters=%u rem=%u\n",
                  (unsigned)(rr0 & 0xFFFFFFFFU), (unsigned)(rr0 >> 32));
    delay(15);

    /* 7. ld.w.npc.r at pc % 4 == 2 (run last in case of alignment reset) */
    Serial.println("[ISA-GAP] testing ld.w.npc.r mod2(off=4)...");
    delay(15);
    uint32_t npc2 = probe_ld_npc_r_mod2(4U);
    Serial.printf("[ISA-GAP] ld.w.npc.r mod2(off=4): %08x (aaaa1111=>pc+2, bbbb2222=>pc+6)\n", (unsigned)npc2);
    Serial.println("[ISA-GAP] Done!");
}
