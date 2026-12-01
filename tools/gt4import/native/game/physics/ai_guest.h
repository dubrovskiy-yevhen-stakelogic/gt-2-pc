#pragma once
// Guest-memory view for native ports that follow guest pointers (AI and collision code of CORE.GT4 US 1.01):
// the 32 MiB EE RAM image plus the 16 KiB scratchpad, addressed with guest addresses. Raw 32-bit patterns only;
// arithmetic goes through src/ee/fpu (decision D2).
#include <cstdint>
#include <cstring>

#include "game/guest/words.h"

namespace gt4::game::physics {

struct GuestRam {
    uint8_t* ram = nullptr;   // EE RAM, physical 0x00000000.. (user segment, kseg0/1 and 0x2/0x3 mirrors map here)
    uint8_t* spr = nullptr;   // scratchpad, 0x70000000..0x70003fff

    // Optional host layout for AI follow targets. Null preserves original six-car addressing.
    const void* carContext = nullptr;
    uint32_t (*carLookup)(const void*, uint32_t, uint32_t) = nullptr;
    uint32_t RaceCar(uint32_t conductor,uint32_t index) const {
        return carLookup ? carLookup(carContext,conductor,index) : conductor+0x6698u+index*0x10a0u;
    }
    uint8_t* At(uint32_t a) const {
        if ((a >> 28) == 7) return spr + (a & 0x3fffu);
        return ram + (a & 0x01ffffffu);
    }
    uint32_t U32(uint32_t a) const { uint32_t v; std::memcpy(&v, At(a), 4); return v; }
    void SetU32(uint32_t a, uint32_t v) const { std::memcpy(At(a), &v, 4); }
    uint8_t U8(uint32_t a) const { return *At(a); }
    void SetU8(uint32_t a, uint8_t v) const { *At(a) = v; }
    int16_t S16(uint32_t a) const { int16_t v; std::memcpy(&v, At(a), 2); return v; }
    uint16_t U16(uint32_t a) const { uint16_t v; std::memcpy(&v, At(a), 2); return v; }
    void SetU16(uint32_t a, uint16_t v) const { std::memcpy(At(a), &v, 2); }
    // Reader for the shared course readers (game/course/line_set.h); valid while this GuestRam lives.
    GuestWords Words() const {
        return GuestWords{this, [](const void* ctx, uint32_t a) { return static_cast<const GuestRam*>(ctx)->U32(a); }};
    }
};

} // namespace gt4::game::physics
