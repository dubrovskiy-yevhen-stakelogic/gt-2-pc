#include "game/physics/motion.h"
#include "game/math/raw.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <stdexcept>
int main(){try{
    for(unsigned slot=0;slot<16;++slot){
        std::array<uint8_t,0x10a0> car{};std::array<uint8_t,0x1000> spec{};std::array<uint8_t,84> entry{};
        entry[1]=4;for(unsigned i=0;i<4;++i)entry[20+i]=uint8_t(i);
        const float mass=1000.f+slot*100.f;
        auto put=[&](int off,float v){gt4::game::raw::St(car.data(),off,std::bit_cast<uint32_t>(v));};
        put(0x54c,1.f/60);put(0x550,60);put(0x5d8,mass);put(0x668,mass);put(0x640,10);
        gt4::game::PhysForwardSpeed(car.data(),spec.data(),entry.data());
        const float speed=std::bit_cast<float>(gt4::game::raw::Ld(car.data(),0x640));
        if(std::abs(speed-(10.f+1.f/60))>0.00001f)throw std::runtime_error("native F/m acceleration reference failed");
        if(!std::isfinite(speed))throw std::runtime_error("nonfinite native speed");
    }
    std::puts("GT4 native longitudinal dynamics: 16 mass cases passed (not complete vehicle/race acceptance)");return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}}
