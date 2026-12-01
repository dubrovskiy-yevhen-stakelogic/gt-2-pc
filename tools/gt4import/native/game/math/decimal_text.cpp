#include "game/math/decimal_text.h"

namespace gt4::game {
uint32_t NarrowDoubleForScript(uint64_t raw) {
    const auto sign=static_cast<uint32_t>(raw>>32)&0x80000000u;
    auto exponent=static_cast<int32_t>((raw>>52)&0x7ff)-896;
    auto mantissa=static_cast<uint32_t>((raw&0xfffffffffffffull)>>29);
    if(exponent<1){exponent=0;mantissa=0;}
    else if(exponent>255){exponent=255;mantissa=0;}
    return sign|(static_cast<uint32_t>(exponent)<<23)|mantissa;
}
uint64_t ExtendFloatForText(uint32_t raw) {
    const auto sign=uint64_t(raw>>31)<<63;
    if((raw&0x7f800000)==0)return sign;
    return sign|((uint64_t(raw&0x7fffffff)<<29)+(uint64_t{0x380}<<52));
}
std::string FloatFixedSixText(uint32_t raw,std::span<const uint64_t,633> powers) {
    const uint64_t extended=ExtendFloatForText(raw),bits=extended&UINT64_C(0x7fffffffffffffff);
    std::string output=extended>>63?"-":"";
    if(!bits)return output+"0.000000";
    int32_t low=0,high=633,index=316;
    while(powers[static_cast<size_t>(index)]!=bits){
        if(powers[static_cast<size_t>(index)]<=bits)low=index;else high=index;
        index=(low+high)/2;if(low==index)break;
    }
    const auto decimal=index-324>0?index-324:0,integerDigits=decimal+1;
    uint32_t exponent=static_cast<uint32_t>((bits>>52)&0x7ff);
    uint64_t remainder=(bits&0xfffffffffffffull)|0x10000000000000ull;
    for(int32_t i=0;i<integerDigits+6;++i){
        const auto power=powers[static_cast<size_t>(decimal+324-i)];
        const auto powerExponent=static_cast<uint32_t>((power>>52)&0x7ff);
        const auto mantissa=(power&0xfffffffffffffull)|(powerExponent?0x10000000000000ull:0ull);
        const auto shift=static_cast<int32_t>(exponent-powerExponent);uint32_t digit=0;
        if(shift>=0){
            exponent-=static_cast<uint32_t>(shift);remainder<<=(shift&63);
            while(mantissa<=remainder){++digit;remainder-=mantissa;}
            if(remainder)while(remainder<0x10000000000000ull){remainder<<=1;--exponent;}
        }
        if(i==integerDigits)output+='.';
        output+=static_cast<char>('0'+digit);
    }
    return output;
}
}
