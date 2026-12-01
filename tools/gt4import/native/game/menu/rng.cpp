// Game random generator - see rng.h. Addresses: CORE.GT4 US 1.01.
#include "game/menu/rng.h"

#include "ee/fpu.h"

namespace gt4::game::menu {

uint32_t RngNext(uint32_t* state) {
    // 0x00579330: lw v1; v0 = (v1 << 4) + v1 + 17; sw v0; return v0 ^ ((v0 << 16) | (v0 >> 16))
    const uint32_t v = (*state << 4) + *state + 17u;
    *state = v;
    return v ^ ((v << 16) | (v >> 16));
}

uint32_t RngFloat01(uint32_t* state) {
    // 0x00578598: a1 = next; if a1 == 0 -> 0.0; a0 = (plzcw(a1) & 31) | (a1 >> 31 arithmetic);
    // v1 = 125 - a0; result = (v1 << 23) | ((a1 << (-v1 & 31)) >> 9)
    const uint32_t x = RngNext(state);
    if (x == 0) return 0;
    // plzcw: number of leading bits equal to bit 31, minus one
    const uint32_t sign = x >> 31;
    int n = 0;
    for (int b = 30; b >= 0 && ((x >> b) & 1u) == sign; --b) ++n;
    const uint32_t a0 = (static_cast<uint32_t>(n) & 31u) | (sign ? 0xffffffffu : 0u);
    const uint32_t v1 = 125u - a0;
    const uint32_t shift = (0u - v1) & 31u;
    return (v1 << 23) | ((x << shift) >> 9);
}

uint32_t RngScaled(uint32_t* state, uint32_t f) {
    const uint32_t r = RngFloat01(state);
    return ee::FpuMul(r, f, nullptr);   // mul.s $f0, $f0, $f20
}

uint32_t RngRange(uint32_t* state, uint32_t lo, uint32_t hi) {
    const uint32_t d = ee::FpuSub(hi, lo, nullptr);   // sub.s in the delay slot of the jal
    const uint32_t r = RngFloat01(state);
    return ee::FpuAdd(ee::FpuMul(d, r, nullptr), lo, nullptr);
}

int32_t RngIndex(uint32_t* state, int32_t n) {
    const uint32_t f = RngScaled(state, ee::FpuCvtSW(static_cast<uint32_t>(n)));
    return static_cast<int32_t>(ee::FpuCvtWS(f));
}

uint32_t RngPrev(uint32_t state) {
    // 17 * 0xf0f0f0f1 == 1 (mod 2^32)
    return (state - 17u) * 0xf0f0f0f1u;
}

int64_t RngDistance(uint32_t from, uint32_t to, int64_t limit) {
    uint32_t s = from;
    for (int64_t n = 0; n <= limit; ++n) {
        if (s == to) return n;
        s = s * 17u + 17u;
    }
    return -1;
}

}  // namespace gt4::game::menu
