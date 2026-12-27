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
INL num dvd(num a, num b) { /* b > 0 */
    if (!a) return 0;
    return mk((((a & 0xffff) << 15) / (b & 0xffff)) << 1, (int)(a >> 16) - (int)(b >> 16) - 16);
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
