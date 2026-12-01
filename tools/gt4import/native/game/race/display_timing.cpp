#include "game/race/display_timing.h"
#include "ee/fpu.h"

namespace gt4::game::race {
void DisplayEnvelopeInit(const GuestRam& ram, uint32_t object) {
    for (uint32_t i = 0; i < 24; i += 4) ram.W32(object + i, 0);
    ram.W32(object + 24, 2);
}

void DisplayEnvelopeReset(const GuestRam& ram, uint32_t object) {
    ram.W32(object, 0);
    ram.W32(object + 24, 2);
}

void DisplayEnvelopeStep(const GuestRam& ram, uint32_t object, uint32_t dt) {
    uint32_t velocity = 0;
    switch (ram.S32(object + 24)) {
    case 0: {
        uint32_t timer = ee::FpuSub(ram.U32(object + 20), dt, nullptr);
        ram.W32(object + 20, timer);
        if (ee::FpuLt(timer, 0)) {
            ram.W32(object + 24, 1);
            timer = ee::FpuAdd(timer, ram.U32(object + 8), nullptr);
            ram.W32(object + 20, timer);
        }
        velocity = ee::FpuNeg(ram.U32(object + 16));
        break;
    }
    case 1:
        if (ee::FpuLe(0, ram.U32(object + 8))) {
            const uint32_t timer = ee::FpuSub(ram.U32(object + 20), dt, nullptr);
            ram.W32(object + 20, timer);
            if (ee::FpuLt(timer, 0)) ram.W32(object + 24, 2);
        }
        velocity = ram.U32(object + 12);
        break;
    case 2:
        ram.W32(object + 20, 0);
        velocity = ee::FpuNeg(ram.U32(object + 16));
        break;
    default: break;
    }
    const uint32_t value = ee::FpuAdd(ram.U32(object), ee::FpuMul(velocity, dt, nullptr), nullptr);
    ram.W32(object, ee::FpuMin(ee::FpuMax(value, 0), 0x3f800000u));
}

void DisplayEnvelopeRise(const GuestRam& ram, uint32_t object, uint32_t duration) {
    ram.W32(object + 12, ee::FpuLe(duration, 0) ? ram.U32(0x006a1628u) : ee::FpuDiv(0x3f800000u, duration, nullptr));
    ram.W32(object + 24, 1);
    ram.W32(object + 8, 0xbf800000u);
}

void DisplayEnvelopeFall(const GuestRam& ram, uint32_t object, uint32_t duration) {
    ram.W32(object + 16, ee::FpuLe(duration, 0) ? ram.U32(0x006a162cu) : ee::FpuDiv(0x3f800000u, duration, nullptr));
    ram.W32(object + 24, 2);
}

void DisplayEnvelopeSchedule(const GuestRam& ram, uint32_t object, uint32_t delay, uint32_t hold,
                             uint32_t rise, uint32_t fall) {
    ram.W32(object + 4, delay);
    ram.W32(object + 8, hold);
    ram.W32(object + 24, 0);
    ram.W32(object + 20, delay);
    if (ee::FpuLe(delay, 0)) {
        ram.W32(object + 24, 1);
        ram.W32(object + 20, hold);
        if (ee::FpuEq(hold, 0) && ee::FpuLe(rise, 0)) {
            ram.W32(object + 24, 2);
            ram.W32(object, 0x3f800000u);
        }
    }
    ram.W32(object + 12, ee::FpuLe(rise, 0) ? ram.U32(0x006a1630u) : ee::FpuDiv(0x3f800000u, rise, nullptr));
    ram.W32(object + 16, ee::FpuLe(fall, 0) ? ram.U32(0x006a1630u) : ee::FpuDiv(0x3f800000u, fall, nullptr));
}
} // namespace gt4::game::race
