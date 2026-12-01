#include "vehicle_awareness.h"
#include "game/physics/car_pairs.h"
#include "game/math/raw.h"
#include "ee/fpu.h"
#include <array>
#include <stdexcept>
namespace gt4::host {
void UpdateVehicleAwareness(const game::physics::GuestRam& g,std::span<const uint32_t> cars){
    if(cars.size()>16)throw std::runtime_error("GT4 awareness capacity exceeded");
    const game::GuestBytes mem{&g,[](const void* p,uint32_t a,uint32_t n)->uint8_t*{
        const auto& v=*static_cast<const game::physics::GuestRam*>(p);
        if((a>>28)==7)return uint64_t(a&0x3fff)+n<=0x4000?v.At(a):nullptr;
        return uint64_t(a&0x1fffffff)+n<=0x2000000?v.At(a):nullptr;
    }};
    std::array<uint8_t,16> indices{};
    std::array<uint32_t,16> overlaps{};
    for(size_t i=0;i<cars.size();++i){
        indices[i]=g.U8(cars[i]+0x544);g.SetU8(cars[i]+0x544,uint8_t(i));
        g.SetU8(cars[i]+126,0);game::AiSensorReset(g.At(cars[i]+20));
    }
    const auto add=[](uint32_t a,uint32_t b){return ee::FpuAdd(a,b,nullptr);};
    for(size_t i=0;i<cars.size();++i)for(size_t j=i+1;j<cars.size();++j){
        auto* a=g.At(cars[i]);auto* b=g.At(cars[j]);
        const auto* sa=g.At(g.U32(cars[i]+16));const auto* sb=g.At(g.U32(cars[j]+16));
        uint8_t out[20]{};
        if(!game::PhysCarPairTest(out,a,sa,b,sb))continue;
        const auto ld=game::raw::Ld;
        const uint32_t width=ee::FpuMul(add(ld(sa,8),ld(sb,8)),0x3f000000u,nullptr);
        const uint32_t la=add(ld(sa,0),ld(sb,4)),lb=add(ld(sa,4),ld(sb,0)),distance=ld(out,16);
        game::AiSensorUpdate(a+20,distance,ld(out,0),ld(out,4),la,lb,width);
        game::AiSensorUpdate(b+20,distance,ld(out,8),ld(out,12),lb,la,width);
        uint32_t gap=0,closing=0;
        if(game::PhysCarPairGap(mem,cars[i],cars[j],&gap,&closing,ld(out,4)))game::AiTargetSelect(a,b,gap,closing);
        else game::AiTargetClear(a,b);
        if(game::PhysCarPairGap(mem,cars[j],cars[i],&gap,&closing,ld(out,12)))game::AiTargetSelect(b,a,gap,closing);
        else game::AiTargetClear(b,a);
        // Original row i receives the overlap of B projected in A, in ascending j order.
        overlaps[i]=add(overlaps[i],game::PhysCarPairOverlap(b,sb,ld(out,8),ld(out,12)));
        overlaps[j]=add(overlaps[j],game::PhysCarPairOverlap(a,sa,ld(out,0),ld(out,4)));
    }
    for(size_t i=0;i<cars.size();++i){
        g.SetU32(cars[i]+0x6a0,ee::FpuLt(0x3f800000u,overlaps[i])?0x3f800000u:overlaps[i]);
        size_t next=i;uint8_t steps=0;
        for(size_t n=0;n<cars.size();++n){
            const int target=int8_t(g.U8(cars[next]+101));
            if(target<0)break;
            if(size_t(target)>=cars.size())throw std::runtime_error("GT4 AI follow target outside race");
            next=size_t(target);++steps;
        }
        g.SetU8(cars[i]+126,steps);g.SetU8(cars[i]+0x544,indices[i]);
    }
    if(mem.missing())throw std::runtime_error("GT4 awareness accessed missing memory");
}
}
