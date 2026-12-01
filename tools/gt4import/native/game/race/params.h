#pragma once
// Native ports of small leaf helpers of the race code (CORE.GT4 US 1.01, 0x00344xxx..0x00360xxx) that read float
// fields of a participant-like object (`obj` = byte image of the object; offsets as in the original).
// Verified by gt4verify rows "race_*" (docs/research/vu0.md). Roles are recorded there only where evidenced.
#include <cstdint>

namespace gt4::game {

// The 0x00344798.. family: t' = t + obj[+0x554]; result = obj[a] * t' + obj[b] * (1 - t').
struct LerpParamSpec {
    uint32_t address;   // original function
    uint32_t a, b;      // field offsets
};
extern const LerpParamSpec kLerpParams[13];
uint32_t RaceLerpParam(const uint8_t* obj, uint32_t t, const LerpParamSpec& spec);

// 0x00344720 / 0x00344748 / 0x00344770: t = *(float*)(*(u32*)(obj + 4) + 0xcbf8), then the lerp of
// 0x00344798 / 0x003447f8 / 0x00344828. `settingsField` = image of the float at that pointer + 0xcbf8.
uint32_t RaceLerpParamFromSettings(const uint8_t* obj, const uint8_t* settingsField, const LerpParamSpec& spec);

// 0x00344da8 / 0x00344df8 / 0x00344e48: indexed lerp: obj[a + 4*i] * t' + obj[b + 236*i] * (1 - t').
struct IndexedLerpSpec {
    uint32_t address;
    uint32_t a, b;
};
extern const IndexedLerpSpec kIndexedLerps[3];
uint32_t RaceLerpIndexed(const uint8_t* obj, uint64_t index, uint32_t t, const IndexedLerpSpec& spec);

// 0x00354e38 / 0x003446b8: 1 if obj[field] > 0 (flushed compare), else 0.
uint64_t RaceFieldPositive(const uint8_t* obj, uint32_t field);

// 0x00360258(obj, i, tag, outA, outB, x, y): e = obj + 356 + 236*i; if byte e[137] == tag:
// *outA = x * e[180], then *outB = y * e[184] (outputs may alias the object). Returns false when nothing is written.
bool RaceScaleIfTagged(const uint8_t* obj, uint64_t index, uint64_t tag, uint32_t x, uint32_t y, uint8_t* outA,
                       uint8_t* outB);

} // namespace gt4::game
