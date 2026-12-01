#include "game/race/params.h"

#include "ee/fpu.h"
#include "game/math/raw.h"

namespace gt4::game {

using namespace gt4::ee;
using raw::Ld;

const LerpParamSpec kLerpParams[13] = {
    {0x00344798u, 0x8a4u, 0x888u}, {0x003447c8u, 0x99cu, 0x5a8u}, {0x003447f8u, 0x8a8u, 0x88cu},
    {0x00344828u, 0x8acu, 0x890u}, {0x00344858u, 0x8bcu, 0x66cu}, {0x00344888u, 0x8c0u, 0x670u},
    {0x003448b8u, 0x8c4u, 0x674u}, {0x003448e8u, 0x8b0u, 0x894u}, {0x00344918u, 0x8b4u, 0x898u},
    {0x00344948u, 0x8b8u, 0x89cu}, {0x00344978u, 0x8c8u, 0x678u}, {0x003449a8u, 0x8ccu, 0x67cu},
    {0x003449d8u, 0x8c4u, 0x674u},
};

const IndexedLerpSpec kIndexedLerps[3] = {
    {0x00344da8u, 0x8e0u, 0x164u}, {0x00344df8u, 0x8f0u, 0x168u}, {0x00344e48u, 0x910u, 0x188u},
};

uint32_t RaceLerpParam(const uint8_t* obj, uint32_t t, const LerpParamSpec& spec) {
    t = FpuAdd(t, Ld(obj, 0x554), nullptr);
    const uint32_t inverse = FpuSub(0x3f800000u, t, nullptr);
    const uint32_t a = FpuMul(Ld(obj, static_cast<int>(spec.a)), t, nullptr);
    const uint32_t b = FpuMul(Ld(obj, static_cast<int>(spec.b)), inverse, nullptr);
    return FpuAdd(a, b, nullptr);
}

uint32_t RaceLerpParamFromSettings(const uint8_t* obj, const uint8_t* settingsField, const LerpParamSpec& spec) {
    return RaceLerpParam(obj, Ld(settingsField, 0), spec);
}

uint32_t RaceLerpIndexed(const uint8_t* obj, uint64_t index, uint32_t t, const IndexedLerpSpec& spec) {
    const uint32_t i = static_cast<uint32_t>(index);
    t = FpuAdd(t, Ld(obj, 0x554), nullptr);
    const uint32_t inverse = FpuSub(0x3f800000u, t, nullptr);
    const uint32_t a = FpuMul(Ld(obj, static_cast<int>(spec.a + 4 * i)), t, nullptr);
    const uint32_t b = FpuMul(Ld(obj, static_cast<int>(spec.b + 236 * i)), inverse, nullptr);
    return FpuAdd(a, b, nullptr);
}

uint64_t RaceFieldPositive(const uint8_t* obj, uint32_t field) {
    return FpuLt(0, Ld(obj, static_cast<int>(field))) ? 1 : 0;
}

bool RaceScaleIfTagged(const uint8_t* obj, uint64_t index, uint64_t tag, uint32_t x, uint32_t y, uint8_t* outA,
                       uint8_t* outB) {
    const uint8_t* e = obj + 356 + 236 * static_cast<uint32_t>(index);
    if (e[137] != tag) return false;
    raw::St(outA, 0, FpuMul(x, Ld(e, 180), nullptr));
    raw::St(outB, 0, FpuMul(y, Ld(e, 184), nullptr));
    return true;
}

} // namespace gt4::game
