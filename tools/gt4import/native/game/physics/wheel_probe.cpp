#include "game/physics/wheel_probe.h"

#include "ee/fpu.h"
#include "game/physics/car_input.h"
#include "game/physics/contact.h"
#include "game/physics/drivetrain.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
uint32_t Entry(const GuestRam& g, uint32_t car) {
    return static_cast<uint32_t>(g.U8(g.U32(car + 16) + 0x30)) * 0x54u + 0x00620478u;
}
} // namespace

void PhysWheelLoadFactors(const GuestRam& g, uint32_t car) {
    const uint32_t entry = Entry(g, car);   // 0x00359538
    for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
        const uint32_t w = car + 356 + 236 * i;
        const uint32_t a = g.U32(w + 40), b = g.U32(w + 44);
        uint32_t f = FpuMul(FpuSqrt(FpuAdd(FpuMul(a, a, nullptr), FpuMul(b, b, nullptr), nullptr), nullptr), 0x3ca3d70bu, nullptr);
        if (FpuLt(0x3f800000u, f)) f = 0x3f800000u;
        g.SetU32(w + 64, f);
    }
}

void PhysWheelProbePoints(const GuestRam& g, uint32_t car) {
    const uint32_t spec = g.U32(car + 16), entry = Entry(g, car);
    for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
        const uint32_t d = PhysWheelBaseOffset(g.At(spec), g.At(entry), i);
        uint32_t v[3];
        for (uint32_t a = 0; a < 3; ++a) v[a] = PhysWheelPointAxis(g.At(car), i, a, d);
        const uint32_t rec = car + 1976 + 52 * i;
        g.SetU32(rec + 0, v[0]);
        g.SetU32(rec + 4, v[2]);
        g.SetU32(rec + 8, FpuNeg(v[1]));
    }
}

void PhysWheelProbeSetup(const GuestRam& g, uint32_t car) {
    PhysWheelPlanarOffsets(g.At(car), g.At(g.U32(car + 16)), g.At(Entry(g, car)));   // 0x003458d0
    PhysWheelLoadFactors(g, car);
    PhysWheelProbePoints(g, car);
}

void PhysWheelProbeDrops(const GuestRam& g, uint32_t car) {
    const uint32_t n = g.U8(Entry(g, car) + 1);
    for (uint32_t k = 0; k < n; ++k) CourseDrop(g, g.U32(car + 8), car + 1976 + 52 * k);   // 0x003957f0 when n == 4
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t a = car + 1976 + 52 * k;
        if (FpuLt(g.U32(a + 32), 0x3f000000u)) {
            g.SetU32(a + 28, 0);
            g.SetU32(a + 32, 0x3f800000u);
            g.SetU32(a + 36, 0);
        }
    }
}

} // namespace gt4::game::physics
