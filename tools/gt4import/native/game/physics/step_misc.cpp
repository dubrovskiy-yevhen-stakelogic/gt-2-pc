#include "game/physics/step_misc.h"

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/physics/engine.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline bool Lt(uint32_t a, uint32_t b) { return FpuLt(a, b); }
inline bool Le(uint32_t a, uint32_t b) { return FpuLe(a, b); }
constexpr uint32_t kOne = 0x3f800000u, kMinusOne = 0xbf800000u, kZero = 0;
constexpr uint32_t kDeg = 0x3c8e38e3u, kMinusDeg = 0xbc8e38e3u, kKmh = 0x3e8e38e3u;
uint32_t Entry(const GuestRam& g, uint32_t spec) { return static_cast<uint32_t>(g.U8(spec + 0x30)) * 0x54u + 0x00620478u; }
void SetS8(const GuestRam& g, uint32_t a, int v) { g.SetU8(a, static_cast<uint8_t>(v)); }
} // namespace

void PhysStepSnapshot(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260, entry = Entry(g, g.U32(car + 16));
    for (uint32_t k = 0; k < 3; ++k) g.SetU32(car + 2236 + 4 * k, g.U32(car + 1644 + 4 * k));
    for (uint32_t k = 0; k < 2; ++k) g.SetU32(car + 2248 + 4 * k, g.U32(p + 1396 + 4 * k));
    for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
        const uint32_t w = car + 356 + 236 * i, pr = car + 1976 + 52 * i;
        g.SetU32(car + 2256 + 4 * i, g.U32(w + 148));
        g.SetU32(car + 2272 + 4 * i, g.U32(w + 0));
        g.SetU32(car + 2288 + 4 * i, g.U32(w + 4));
        g.SetU32(car + 2304 + 4 * i, g.U32(w + 8));
        g.SetU32(car + 2320 + 4 * i, g.U32(w + 36));
        g.SetU32(car + 2336 + 4 * i, g.U32(w + 164));
        g.SetU32(car + 2352 + 4 * i, g.U32(pr + 20));
        g.SetU32(car + 2368 + 4 * i, g.U32(pr + 24));
        g.SetU32(car + 2384 + 12 * i, g.U32(pr + 0));
        g.SetU32(car + 2388 + 12 * i, g.U32(w + 140));
        g.SetU32(car + 2392 + 12 * i, g.U32(pr + 8));
        g.SetU32(car + 2432 + 4 * i, g.U32(w + 192));
    }
    g.SetU32(car + 2452, g.U32(p + 1532));
    g.SetU32(car + 2456, g.U32(p + 1536));
    g.SetU32(car + 2460, g.U32(p + 1188));
}

void PhysWheelHeat(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260, spec = g.U32(car + 16), entry = Entry(g, spec);
    const uint32_t dt = g.U32(car + 1356), c = 0x00845a00u;
    for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
        const uint32_t w = car + 356 + 236 * i, k = g.U8(entry + 20 + i);
        uint32_t f5 = g.U32(w + 32);
        const uint32_t f2 = Mul(g.U32(spec + 4112 + 4 * k), g.U32(spec + 708 + 4 * k));
        if (Lt(f5, kZero)) f5 = FpuNeg(f5);
        uint32_t f4 = Mul(Mul(Mul(f2, g.U32(w + 100)), f5), g.U32(c));
        if (FpuEq(g.U32(p + 1164), kZero)) f4 = kZero;
        uint32_t f3 = g.U32(w + 164);
        f4 = Sub(f4, Mul(Mul(Add(f5, g.U32(c + 8)), g.U32(c + 4)), Add(f3, g.U32(c + 12))));
        f3 = Add(f3, Mul(f4, dt));
        if (Lt(kOne, f3)) f3 = kOne;
        else if (Lt(f3, kZero)) f3 = kZero;
        g.SetU32(w + 164, f3);
    }
}

uint32_t PhysLowSpeedRatio(const GuestRam& g, uint32_t index, uint32_t f12) {
    const uint32_t b = 0x00620cd8u + 176u + index;
    if (g.U8(b + 6) == 0) return kOne;
    const uint32_t f4 = Mul(FpuCvtSW(g.U8(b + 8)), 0x3c23d70au);
    const uint32_t f2 = Mul(FpuCvtSW(g.U8(b + 10)), kKmh);
    const uint32_t f0 = Sub(kOne, f4);
    if (Lt(f12, kZero)) f12 = FpuNeg(f12);
    if (Lt(f12, f2)) return Add(f4, Div(Mul(f0, f12), f2));
    return kOne;
}

void PhysWheelSlip(const GuestRam& g, uint32_t w, uint32_t spec, uint32_t rec, uint32_t f22) {
    g.SetU8(w + 68, 0);
    const uint32_t f21 = g.U32(w + 32);
    uint32_t f20, f1 = kOne;
    if (g.U8(rec + 472) != 0) {
        f20 = Sub(f22, f21);
        if (Le(kZero, f21)) {
            const int v = Le(f22, f21) ? 1 : -1;
            SetS8(g, w + 68, v);
            SetS8(g, w + 69, v);
        } else {
            f20 = FpuNeg(f20);
            if (Le(f21, f22)) {
                SetS8(g, w + 69, -1);
                SetS8(g, w + 68, 1);
            } else {
                SetS8(g, w + 69, 1);
                SetS8(g, w + 68, -1);
            }
        }
        f20 = Mul(f20, g.U32(spec + 4040));
        g.SetU32(w + 60, kOne);
        if (Lt(kOne, f20)) f20 = kOne;
        else if (Lt(f20, kMinusOne)) f20 = kMinusOne;
        g.SetU32(w + 56, f20);
        return;
    }
    const auto small = [&](uint32_t x) { return Lt(x, kDeg) && Lt(kMinusDeg, x); };
    if (Lt(kMinusDeg, f21) && Lt(f21, kDeg)) {
        f1 = PhysLowSpeedRatio(g, 0, g.U32(w + 40));
        if (Lt(f21, f22)) {
            f20 = kOne;
            SetS8(g, w + 69, -1);
        } else if (Lt(f22, f21)) {
            f20 = kOne;
            SetS8(g, w + 69, 1);
        } else {
            SetS8(g, w + 69, 0);
            f20 = kZero;
        }
        SetS8(g, w + 68, -1);
    } else if (Lt(kZero, f21)) {
        f20 = kZero;
        if (Le(f22, f21)) {
            f1 = PhysLowSpeedRatio(g, 1, g.U32(w + 40));
            SetS8(g, w + 68, 1);
            f20 = Div(Mul(Sub(f22, f21), f1), f21);
            SetS8(g, w + 69, 1);
        } else {
            f1 = PhysLowSpeedRatio(g, 0, g.U32(w + 40));
            if (!small(f22)) f20 = Div(Mul(Sub(f22, f21), f1), f22);
            SetS8(g, w + 68, -1);
            SetS8(g, w + 69, -1);
        }
    } else {
        f20 = kZero;
        if (Le(f21, f22)) {
            f1 = PhysLowSpeedRatio(g, 1, g.U32(w + 40));
            f20 = Div(Mul(Sub(f22, f21), f1), f21);
            SetS8(g, w + 69, -1);
            SetS8(g, w + 68, 1);
        } else {
            f1 = PhysLowSpeedRatio(g, 0, g.U32(w + 40));
            if (!small(f22)) f20 = Div(Mul(Sub(f22, f21), f1), f22);
            SetS8(g, w + 69, 1);
            SetS8(g, w + 68, -1);
        }
    }
    g.SetU32(w + 60, f1);
    if (Lt(kOne, f20)) f20 = kOne;
    else if (Lt(f20, kMinusOne)) f20 = kMinusOne;
    const int v = static_cast<int8_t>(g.U8(w + 68));
    if (v == 0) {
        g.SetU32(w + 56, kZero);
        return;
    }
    uint32_t f12 = v >= 0 ? f21 : f22;
    const uint32_t b = g.U8(v >= 0 ? 0x00620d8du : 0x00620d8cu);
    if (b != 0) {
        const uint32_t lim = Mul(FpuCvtSW(b), kKmh);
        if (Lt(f12, kZero)) f12 = FpuNeg(f12);
        if (Lt(f12, lim)) f20 = Mul(f20, Div(f12, lim));
    }
    g.SetU32(w + 56, f20);
}

void PhysWheelSlips(const GuestRam& g, uint32_t car) {
    const uint32_t spec = g.U32(car + 16), entry = Entry(g, spec);
    for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
        const uint32_t w = car + 356 + 236 * i;
        const uint32_t rec = DynWheelRecordAddress(spec, g.At(spec), g.At(entry), i, g.U8(w + 137));
        const uint32_t a = g.U32(w + 0);
        const uint32_t x = Sub(Mul(LibmCos(a), g.U32(w + 40)), Mul(LibmSin(a), g.U32(w + 44)));
        PhysWheelSlip(g, w, spec, rec, x);
    }
}

uint32_t CarLapState(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260, cond = g.U32(car + 4);
    if (g.U8(p + 1200) != 0) return 0;
    const uint32_t t = g.U32(cond + 0xf898u) / 3u;                       // 0x00358440
    const uint32_t limit = static_cast<uint32_t>(g.U16(cond + 0xf850u)) * 60000u;   // 0x0034c140
    if (limit != 0 && !(t < limit)) return 1;                           // 0x0034c158
    // vf296: 0x003577f0 = *(s32*)race; DynamicsConductorFreeRun::vf37 0x003f56f8 = 0 (time trial, no lap count)
    int32_t n = g.U32(g.U32(cond + 0x10140u) + 296 + 4) == 0x003f56f8u ? 0 : static_cast<int32_t>(g.U32(g.U32(cond)));
    if (n == 0) return 0;
    if (g.S16(p + 1196) < n) return 0;
    const uint32_t len = g.U32(g.U32(g.U32(g.U32(cond + 0xcbd8u) + 4) + 220) + 20);   // 0x0034c230
    if (Lt(g.U32(p + 1188), Mul(len, 0x3f000000u))) ++n;
    return g.S16(p + 1196) < n ? 2u : 1u;
}

} // namespace gt4::game::physics
