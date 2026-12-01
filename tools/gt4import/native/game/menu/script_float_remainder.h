#pragma once
#include "ee/fpu.h"
#include <cstdint>

namespace gt4::game::menu {
inline uint32_t ScriptFloatRemainder(uint32_t left,uint32_t right) { //57d788
    const auto a=ee::FpuAbs(left),b=ee::FpuAbs(right);
    if(ee::FpuLt(a,b))return left;
    const auto sign=left&0x80000000u;const auto divisorExponent=b>>23;
    if(!divisorExponent)return sign;
    const auto divisor=(b&0x7fffffu)|0x800000u;
    auto remainder=(a&0x7fffffu)|0x800000u;auto exponent=a>>23;
    for(;;){
        if(remainder>=divisor){remainder-=divisor;if(!remainder)return sign;}
        if(exponent<=divisorExponent)break;
        remainder<<=1;--exponent;
    }
    while(remainder<0x800000u){if(!--exponent)return sign;remainder<<=1;}
    return sign|(exponent<<23)|(remainder-0x800000u);
}
} // namespace gt4::game::menu
