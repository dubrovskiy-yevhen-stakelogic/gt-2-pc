#include "game/physics/ai_driver.h"
#include "../src/game/sim/simulation_mode.h"
#include <bit>
#include <cstdio>
#include <stdexcept>
#include <vector>
int main(){try {
    using namespace gt2::sim;
    for(unsigned i=0;i<16;++i){
        const auto origin=i%2?VehicleOrigin::Gt4:VehicleOrigin::Gt2;
        if(BackendFor(SimulationMode::Hybrid,origin)!=(i%2?SimulationBackend::Gt4:SimulationBackend::Gt2))
            throw std::runtime_error("hybrid origin routing failed");
        if(BackendFor(SimulationMode::Gt2,origin)!=SimulationBackend::Gt2 || BackendFor(SimulationMode::Gt4,origin)!=SimulationBackend::Gt4)
            throw std::runtime_error("forced backend routing failed");
    }
    if(CanUseSimulationMode(SimulationMode::Hybrid,false) || CanUseSimulationMode(SimulationMode::Gt4,false))
        throw std::runtime_error("unavailable backend cannot silently fall back to GT2");
    std::vector<uint8_t> ram(32*1024*1024),spr(16*1024);
    gt4::game::physics::GuestRam g{ram.data(),spr.data()};
    auto bits=[](float f){return std::bit_cast<uint32_t>(f);};
    // Host-owned slots are separate from the six-car GT4 conductor layout.
    constexpr uint32_t cond=0x100000,carBase=0x200000,paramBase=0x300000;
    for(unsigned i=0;i<16;++i){
        const uint32_t car=carBase+i*0x2000,drv=car+20,param=paramBase+i*0x200;
        g.SetU32(drv+0xe8,car);g.SetU32(drv+0xe4,cond);g.SetU8(car+0x544,uint8_t(i));
        g.SetU32(cond+0x10024+4*i,param);g.SetU32(car+0x54c,bits(1.f/60));
        g.SetU32(param+0x60,bits(1.f));g.SetU32(drv+0x30,0);
    }
    for(unsigned frame=0;frame<120;++frame)for(unsigned i=0;i<16;++i){
        const uint32_t drv=carBase+i*0x2000+20;
        gt4::game::physics::AiSteerToward(g,drv,bits(i&1?-.5f:.5f));
    }
    for(unsigned i=0;i<16;++i){
        const float result=std::bit_cast<float>(g.U32(carBase+i*0x2000+20+0x30));
        if(result!=(i&1?-.5f:.5f))throw std::runtime_error("native steering state isolation failed");
    }
    if(gt4::game::physics::AiRatioClamp(bits(0),bits(0),bits(.5f),bits(1))!=bits(.5f))
        throw std::runtime_error("native throttle neutral reference failed");
    std::puts("GT4 native steering kernel: 16 independent host slots passed (not complete AI race acceptance)");
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}}
