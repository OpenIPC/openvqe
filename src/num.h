/* SPDX-License-Identifier: BSD-3-Clause
 * Positive numbers for processors without floating point: a 16-bit mantissa
 * with its top bit set and an exponent above it, so that they compare as
 * integers do. Good to 1 part in 60000 and the same on every target. */
#ifndef OVQ_NUM_H
#define OVQ_NUM_H
#include <stdint.h>
typedef uint32_t num; /* m * 2^(e - BIAS), e in the top half; 0 is 0 */
#define BIAS 16384
#define INL static inline __attribute__((always_inline))

INL num mk(uint32_t x, int e) { /* x * 2^e */
    if (!x) return 0;
    const int s = __builtin_clz(x);
    return ((uint32_t)(e + 16 - s + BIAS) << 16) | ((x << s) >> 16);
}
INL num mk64(uint64_t x, int e) {
    const uint32_t hi = (uint32_t)(x >> 32);
    if (!hi) return mk((uint32_t)x, e);
    const int s = __builtin_clz(hi);
    return ((uint32_t)(e + 48 - s + BIAS) << 16) | (uint32_t)((x << s) >> 48);
}
/* a constant between 1e-4 and 2000, folded by the compiler */
#define K(x) mk((uint32_t)((x) * 1048576.0 + .5), -20)
#define ONE K(1.)

INL num mul(num a, num b) {
    if (!a || !b || (a >> 16) + (b >> 16) < BIAS + BIAS / 2) return 0; /* squares of squares would wrap */
    const uint32_t p = (a & 0xffff) * (b & 0xffff) + 0x4000, e = (a >> 16) + (b >> 16) - BIAS;
    return p >> 31 ? ((e + 16) << 16) | (p >> 16) : ((e + 15) << 16) | (p >> 15);
}
INL num add(num a, num b) {
    if (a < b) { const num t = a; a = b; b = t; }
    const uint32_t d = (a >> 16) - (b >> 16);
    if (d > 16) return a;
    const uint32_t s = (a & 0xffff) + (((b & 0xffff) + ((1u << d) >> 1)) >> d);
    return s >> 16 ? ((a >> 16) + 1) << 16 | ((s + 1) >> 1) : (a & 0xffff0000u) | s;
}
INL num sub(num a, num b) { /* 0 if b is larger */
    if (a <= b) return 0;
    const uint32_t d = (a >> 16) - (b >> 16);
    if (d > 16) return a;
    return mk(((a & 0xffff) << 15) - (((b & 0xffff) << 15) >> d), (int)(a >> 16) - BIAS - 15);
}
/* 2^30 / m for the middles of 128 steps of m from 2^15 to 2^16 */
static const uint16_t ovq_rcp[128] = {
    32640, 32388, 32140, 31896, 31655, 31418, 31184, 30954, 30728, 30504, 30284, 30067, 29853, 29642, 29434, 29229,
    29026, 28827, 28630, 28436, 28244, 28056, 27869, 27685, 27504, 27324, 27148, 26973, 26801, 26631, 26462, 26297,
    26133, 25971, 25811, 25653, 25497, 25343, 25191, 25041, 24892, 24745, 24600, 24457, 24315, 24175, 24036, 23899,
    23764, 23630, 23498, 23367, 23237, 23109, 22982, 22857, 22733, 22611, 22490, 22370, 22251, 22134, 22017, 21902,
    21789, 21676, 21565, 21454, 21345, 21237, 21130, 21024, 20919, 20815, 20713, 20611, 20510, 20410, 20311, 20214,
    20117, 20021, 19925, 19831, 19738, 19645, 19554, 19463, 19373, 19284, 19196, 19108, 19022, 18936, 18851, 18766,
    18683, 18600, 18518, 18437, 18356, 18276, 18197, 18118, 18040, 17963, 17886, 17810, 17735, 17660, 17586, 17513,
    17440, 17368, 17296, 17225, 17155, 17085, 17015, 16947, 16878, 16811, 16744, 16677, 16611, 16546, 16481, 16416,
};
INL num dvd(num a, num b) { /* b > 0; one step of Newton's instead of a division */
    if (!a) return 0;
    const uint32_t m = b & 0xffff, r = ovq_rcp[(m >> 8) - 128];
    const int32_t e = (int32_t)((1u << 30) - m * r);
    const uint32_t q = 2 * r + (uint32_t)(((e >> 8) * (int32_t)r) >> 21); /* 2^31 / m */
    return mk((a & 0xffff) * (q > 0xffff ? 0xffff : q), (int)(a >> 16) - (int)(b >> 16) - 31);
}
INL int32_t mw(int32_t a, int16_t b) { /* a * b / 2^16, rounded down */
#if defined(__ARM_FEATURE_DSP) && !defined(__ARM_NEON) && defined(__GNUC__)
    int32_t o;
    __asm__("smulwb %0, %1, %2" : "=r"(o) : "r"(a), "r"(b)); /* one cycle; GCC does not find it */
    return o;
#else
    return (int32_t)(((int64_t)a * b) >> 16);
#endif
}
INL num least(num a, num b) { return a < b ? a : b; }
INL num most(num a, num b) { return a > b ? a : b; }
/* v moved towards x by the share a */
INL num mix(num v, num x, num a) { return add(mul(v, sub(ONE, a)), mul(x, a)); }
/* a * 2^q as an integer, at most 2^31 - 1 */
INL int32_t fix(num a, int q) {
    const int e = (int)(a >> 16) - BIAS + q;
    if (!a || e <= -16) return 0;
    if (e > 15) return INT32_MAX;
    return (int32_t)(e >= 0 ? (a & 0xffff) << e : (a & 0xffff) >> -e);
}
static inline uint32_t root(uint32_t x) { /* floor of the square root */
    uint32_t r = 0, b = 1u << 30;
    for (; b; b >>= 2) {
        if (x >= r + b) { x -= r + b; r = (r >> 1) + b; } else r >>= 1;
    }
    return r;
}
static inline num sqr(num a) {
    const int e = (int)(a >> 16) - BIAS, up = 15 + ((e + 1) & 1);
    return a ? mk(root((a & 0xffff) << up), (e - up) / 2) : 0;
}
INL num pw(int32_t r, int32_t i) { /* r^2 + i^2 */
    const uint32_t a = (uint32_t)(r < 0 ? -r : r), b = (uint32_t)(i < 0 ? -i : i), o = a | b;
    if (!o) return 0;
    const int z = __builtin_clz(o), s = z < 17 ? 17 - z : 0;
    return mk((a >> s) * (a >> s) + (b >> s) * (b >> s), 2 * s);
}
#endif
