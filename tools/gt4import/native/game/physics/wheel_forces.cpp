#include "game/physics/wheel_forces.h"

#include "ee/fpu.h"
#include "game/math/raw.h"
#include "game/physics/engine.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
} // namespace

void PhysSpeedDrag(uint8_t* car, const uint8_t* entry, const uint8_t* table, const GeoCurve& curve) {
    St(car, 0x668, 0);
    St(car, 0x654, 0);
    St(car, 0x6b4, 0);
    uint32_t load = Ld(car, 0x668);
    for (int i = 0; i < entry[1]; ++i) {
        const uint8_t* w = car + 356 + 236 * i;
        load = Add(load, Mul(Ld(w, 72), Ld(table, 4 * w[137])));
    }
    const uint32_t v = Ld(car, 0x640);
    uint32_t f;
    if (FpuLt(0, v)) f = FpuNeg(GeoCurveLinear(curve, v));
    else f = GeoCurveLinear(curve, FpuNeg(v));
    St(car, 0x6b4, Mul(f, load));
}

void PhysTyreCurves(const GuestBytes& mem, uint32_t car) {
    const uint32_t specAddress = mem.U32(car + 0x10);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    for (uint32_t i = 0; i < entry[1]; ++i) {
        uint8_t* w = mem.At(car + 356 + 236 * i, 236);
        const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, i, w[137]);
        const int16_t n = static_cast<int16_t>(mem.U16(rec + 248));
        const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
        const uint8_t* xs = mem.At(mem.U32(rec + 248 + 4) - 4, span) + 4;
        const uint8_t* ys = mem.At(mem.U32(rec + 248 + 8) - 4, span) + 4;
        const uint8_t* ys2 = mem.At(mem.U32(rec + 368 + 8) - 4, span) + 4;
        PhysCurvePair(PhysCurve{n, xs, ys}, ys2, w + 84, w + 88, Ld(w, 56));
    }
}

void PhysWheelDriveTorque(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    const uint8_t* drive = spec + 564;
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        const int k = entry[20 + i];
        const uint32_t t = Mul(FpuNeg(Ld(drive, 144 + 4 * k)), Add(Ld(w, 124), Ld(w, 128)));
        const uint32_t rim = Ld(w, 32);
        St(w, 132, t);
        if (FpuEq(rim, 0)) continue;
        St(w, 132, FpuLt(0, rim) ? Sub(t, Ld(w, 120)) : Add(t, Ld(w, 120)));
    }
}

} // namespace gt4::game
