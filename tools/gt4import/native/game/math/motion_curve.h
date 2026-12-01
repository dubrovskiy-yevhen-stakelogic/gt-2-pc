#pragma once
// CORE.GT4 US1.01 SHA1 30031137ce494323816bb707b90d3ec0d07937d2.
#include <array>
#include <cstdint>
#include "ee/fpu.h"

namespace gt4::game {
inline uint32_t MotionCurveSegment(uint32_t time,const std::array<uint32_t,6>& key) { //004861a8
    using namespace ee;
    const uint32_t a = FpuMul(FpuSub(key[2],key[3],nullptr),0x40400000,nullptr);
    const uint32_t t = FpuDiv(FpuSub(time,key[0],nullptr),FpuSub(key[4],key[0],nullptr),nullptr);
    const uint32_t b = FpuMul(FpuSub(key[1],key[2],nullptr),0x40400000,nullptr);
    uint32_t value = FpuAdd(FpuSub(key[5],key[1],nullptr),a,nullptr);
    value = FpuAdd(FpuMul(value,t,nullptr),FpuSub(b,a,nullptr),nullptr);
    value = FpuSub(FpuMul(value,t,nullptr),b,nullptr);
    return FpuAdd(FpuMul(value,t,nullptr),key[1],nullptr);
}
inline uint32_t MotionBlend(uint32_t first,uint32_t second,uint32_t blend) { //0042b288
    return ee::FpuAdd(ee::FpuMul(first,ee::FpuSub(0x3f800000,blend,nullptr),nullptr),
                      ee::FpuMul(second,blend,nullptr),nullptr);
}
inline uint32_t MotionFloor(uint32_t operand) { //00422a20; two conversions through EE float
    const uint32_t rounded = ee::FpuCvtSW(ee::FpuCvtWS(operand));
    uint32_t result = ee::FpuCvtWS(rounded);
    if (!ee::FpuLt(0,operand) && !ee::FpuEq(ee::FpuSub(operand,rounded,nullptr),0)) --result;
    return result;
}
inline uint32_t MotionNodeTime(uint32_t time,uint32_t end,uint32_t begin) { //0042d430
    if (ee::FpuLt(time,0)) return 0;
    if (ee::FpuLt(time,end)) return time;
    const uint32_t duration = ee::FpuSub(end,begin,nullptr);
    time = ee::FpuSub(time,begin,nullptr);
    if (!ee::FpuEq(duration,0)) {
        const uint32_t periods = MotionFloor(ee::FpuDiv(time,duration,nullptr));
        time = ee::FpuSub(time,ee::FpuMul(duration,ee::FpuCvtSW(periods),nullptr),nullptr);
    }
    return ee::FpuAdd(time,begin,nullptr);
}
inline uint32_t MotionOptionTime(uint32_t time,uint32_t duration) { //0042a4a8
    time = ee::FpuSub(time,0,nullptr);
    if (!ee::FpuEq(duration,0)) {
        const uint32_t periods = MotionFloor(ee::FpuDiv(time,duration,nullptr));
        time = ee::FpuSub(time,ee::FpuMul(duration,ee::FpuCvtSW(periods),nullptr),nullptr);
    }
    return ee::FpuAdd(time,0,nullptr);
}
} // namespace gt4::game
