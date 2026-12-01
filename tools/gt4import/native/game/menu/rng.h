#pragma once
// The game's linear congruential random generator (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2).
// One global state word lives at 0x00874d50 (static initialiser 0x00579400 -> 0x005793c8(1, 0xffff) -> 0x005792d8:
// state = 0x12345678); other instances are local (MRandom.GetValue with a seed, 0x005792e8). Transcribed from the
// R5900 code; float results go through the EE FPU model (src/ee/fpu.h). Consumers on the menu path and their step
// counts: docs/formats/adhoc.md section 12.
#include <cstdint>

namespace gt4::game::menu {

constexpr uint32_t kRngSeed = 0x12345678u;   // 0x005792d8

// 0x00579330(state): state = state * 17 + 17; returns state ^ rotate(state, 16).
uint32_t RngNext(uint32_t* state);
// 0x00578598(state): float bit pattern in [0, 1) built from RngNext with the original's exponent / shift
// arithmetic (plzcw; the mantissa keeps the bits below the two leading ones, not an exact u32 / 2^32).
uint32_t RngFloat01(uint32_t* state);
// 0x00579398(f): RngFloat01(global) * f (mul.s), f and the result as bit patterns.
uint32_t RngScaled(uint32_t* state, uint32_t f);
// 0x005792f0(lo, hi, state): lo + (hi - lo) * RngFloat01(state) (sub.s, mul.s, add.s).
uint32_t RngRange(uint32_t* state, uint32_t lo, uint32_t hi);
// (int)RngScaled(state, (float)n) - the pattern used by 0x00130690 and the colour pick of 0x001308c8.
int32_t RngIndex(uint32_t* state, int32_t n);
// Inverse step (17 is odd): the state before RngNext.
uint32_t RngPrev(uint32_t state);
// Number of RngNext steps from `from` to `to` (bounded search), -1 when not reached within `limit`.
int64_t RngDistance(uint32_t from, uint32_t to, int64_t limit);

}  // namespace gt4::game::menu
