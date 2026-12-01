#include "game/race/dynamics.h"

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/math/raw.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kOdometerWrap = 0x4c989680u;   // 8e7
} // namespace

uint32_t DynCarAddress(uint32_t conductor, uint64_t index) {
    return conductor + 0x10a0u * static_cast<uint32_t>(index) + 0x6698u;
}

uint32_t DynSpecEntryAddress(const uint8_t* obj) { return 0x00620478u + 84u * obj[0x30]; }

void DynSetTimeScale(uint8_t* car) {
    const uint32_t scale = Ld(car, 0x548);
    const uint32_t inverse = Div(0x42700000u, scale);
    St(car, 0x54c, Mul(scale, 0x3c888888u));
    St(car, 0x550, inverse);
}

void DynTachFilter(uint8_t* car) {
    const int16_t target = static_cast<int16_t>(raw::Ld16(car, 0x5fe));
    uint32_t v = Ld(car, 0x73c);
    const uint32_t dt = Ld(car, 0x54c);
    uint32_t a = Sub(FpuCvtSW(static_cast<uint32_t>(static_cast<int32_t>(target))), Ld(car, 0x738));
    const uint32_t damping = Mul(v, 0x42480000u);
    a = Mul(a, 0x447a0000u);
    a = Sub(a, damping);
    a = Mul(a, dt);
    v = Add(v, a);
    St(car, 0x73c, v);
    St(car, 0x738, Add(Ld(car, 0x738), Mul(v, dt)));
}

uint32_t DynAccumulate(uint8_t* counter, uint32_t d) {
    const uint32_t whole = FpuCvtWS(d);
    if (FpuLe(d, 0)) return 0;
    const uint32_t sum = Ld(counter, 0) + whole;
    St(counter, 0, sum);
    if (sum > 0x5f5e0fffu) {
        St(counter, 0, 0x5f5e1000u);
        return 0;
    }
    return Sub(d, FpuCvtSW(whole));
}

void DynOdometer(uint8_t* car) {
    uint32_t speed = Ld(car, 0x6c8);
    if (FpuLt(speed, 0)) return;
    const uint32_t step = Mul(speed, Ld(car, 0x54c));
    const uint32_t fraction = DynAccumulate(car + 0x6dc, Add(Ld(car, 0x6d8), step));
    const uint32_t total = Add(Ld(car, 0x6d4), step);
    St(car, 0x6d8, fraction);
    St(car, 0x6d4, total);
    if (FpuLe(kOdometerWrap, total)) St(car, 0x6d4, Sub(total, kOdometerWrap));
    if (static_cast<int8_t>(car[0x56a]) == 1) {
        const uint32_t lap = Add(Ld(car, 0x7b0), step);
        St(car, 0x7b0, lap);
        if (FpuLe(kOdometerWrap, lap)) St(car, 0x7b0, Sub(lap, kOdometerWrap));
    }
}

void DynSetSpeed(uint8_t* car, uint32_t speed) {
    const uint32_t best = Ld(car, 0x6cc);
    St(car, 0x6c8, speed);
    St(car, 0x6d0, speed);
    if (FpuLt(best, speed)) St(car, 0x6cc, speed);
}

void DynEulerToRows(uint8_t* rowA, uint8_t* rowB, uint8_t* rowC, uint32_t e0, uint32_t e1, uint32_t yaw) {
    const uint32_t se0 = LibmSin(e0), ce0 = LibmCos(e0);
    const uint32_t se1 = LibmSin(e1), ce1 = LibmCos(e1);
    const uint32_t sy = LibmSin(yaw), cy = LibmCos(yaw);
    uint32_t f2 = Mul(cy, se0);
    uint32_t f1 = Mul(sy, se0);
    uint32_t f7 = Mul(sy, se1);
    uint32_t f6 = Mul(cy, se1);
    const uint32_t f9 = Mul(f2, ce1);
    const uint32_t f8 = Mul(f1, ce1);
    uint32_t f3 = Mul(cy, ce1);
    f1 = Mul(f1, se1);
    uint32_t f4 = Mul(sy, ce1);
    f2 = Mul(f2, se1);
    uint32_t f5 = FpuNeg(ce0);
    uint32_t f20 = FpuNeg(sy);
    const uint32_t f21 = Mul(ce0, ce1);
    const uint32_t f0 = Mul(cy, ce0);
    f5 = Mul(f5, se1);
    f20 = Mul(f20, ce0);
    f3 = Sub(f3, f1);
    f4 = Add(f4, f2);
    f6 = Add(f6, f8);
    St(rowB, 8, f5);
    f7 = Sub(f7, f9);
    St(rowB, 0, f3);
    St(rowB, 4, f4);
    St(rowA, 8, se0);
    St(rowA, 0, f20);
    St(rowA, 4, f0);
    St(rowC, 8, f21);
    St(rowC, 0, f6);
    St(rowC, 4, f7);
}

void DynSolverIntegrate(uint8_t* s) {
    const uint32_t dt = Mul(Sub(Ld(s, 0x3a0), Ld(s, 0x38c)), Ld(s, 0x4dc));
    const uint32_t dYaw = Mul(Ld(s, 0x3d0), dt);
    const uint32_t dx = Mul(Ld(s, 0x3c4), dt);
    const uint32_t dy = Mul(Ld(s, 0x3c8), dt);
    const uint32_t dz = Mul(Ld(s, 0x3cc), dt);
    const uint32_t yaw = Add(Ld(s, 0x39c), dYaw);
    const uint32_t px = Add(Ld(s, 0x390), dx);
    const uint32_t py = Add(Ld(s, 0x394), dy);
    const uint32_t pz = Add(Ld(s, 0x398), dz);
    St(s, 0x3c0, dYaw);
    St(s, 0x3b4, dx);
    St(s, 0x3b8, dy);
    St(s, 0x3bc, dz);
    St(s, 0x3b0, yaw);
    St(s, 0x3a4, px);
    St(s, 0x3a8, py);
    St(s, 0x3ac, pz);
    DynSolverSweptBox(s);
    DynSolverCorners(s);
}

void DynSolverSweptBox(uint8_t* s) {
    const uint32_t radius = Ld(s, 0x388);
    uint32_t lo, hi;
    if (FpuLt(Ld(s, 0x3b4), 0)) { lo = Ld(s, 0x3a4); hi = Ld(s, 0x390); }
    else { lo = Ld(s, 0x390); hi = Ld(s, 0x3a4); }
    St(s, 0x3d4, Sub(lo, radius));
    St(s, 0x3dc, Add(hi, radius));
    if (FpuLt(Ld(s, 0x3b8), 0)) { lo = Ld(s, 0x3a8); hi = Ld(s, 0x394); }
    else { lo = Ld(s, 0x394); hi = Ld(s, 0x3a8); }
    St(s, 0x3d8, Sub(lo, radius));
    St(s, 0x3e0, Add(hi, radius));
    const uint32_t w = Sub(Ld(s, 0x3dc), Ld(s, 0x3d4));
    const uint32_t h = Sub(Ld(s, 0x3e0), Ld(s, 0x3d8));
    St(s, 0x3e4, w);
    St(s, 0x3e8, h);
}

void DynSolverCorners(uint8_t* s) {
    uint32_t c0, c1;
    LibmSinCos(Ld(s, 0x3b0), &c0, &c1);   // $a0 -> c0, $a1 -> c1
    for (int i = 0; i < 8; ++i) {
        const int base = 68 * i;
        const uint32_t x = Sub(Mul(c1, Ld(s, 8 + base)), Mul(c0, Ld(s, 12 + base)));
        St(s, 32 + base, Add(x, Ld(s, 0x3a4)));
        const uint32_t y = Add(Mul(c0, Ld(s, 8 + base)), Mul(c1, Ld(s, 12 + base)));
        St(s, 36 + base, Add(y, Ld(s, 0x3a8)));
    }
}

} // namespace gt4::game
