// 0x00355868(car) of CORE.GT4 US 1.01, transliterated from the R5900 code.
#include "game/physics/spec_pulse.h"

#include "ee/fpu.h"

namespace gt4::game::physics {

void PhysSpecPulse(const GuestRam& g, uint32_t car) {
    using namespace gt4::ee;
    if (g.U8(g.U32(car + 16) + 50) != 3) return;
    const uint32_t phase = car + 1928, out = car + 1932;
    constexpr uint32_t kOne = 0x3f800000u;
    uint32_t v = g.U32(car + 1600);
    if (FpuLt(v, 0)) v = FpuNeg(v);
    uint32_t s = FpuDiv(v, 0x42855554u, nullptr);
    if (FpuLt(kOne, s)) s = kOne;
    const uint32_t step = FpuMul(FpuAdd(FpuMul(s, 0x400cccccu, nullptr), 0x3f4cccccu, nullptr), 0x3c888888u, nullptr);
    const uint32_t p = FpuAdd(g.U32(phase), step, nullptr);
    g.SetU32(phase, p);
    if (FpuLe(kOne, p)) {
        g.SetU32(out, FpuAdd(FpuMul(s, 0x3eccccccu, nullptr), 0x3f199999u, nullptr));
        g.SetU32(phase, FpuSub(g.U32(phase), kOne, nullptr));
        return;
    }
    g.SetU32(out, 0);
}

} // namespace gt4::game::physics
