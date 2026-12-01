#include "game/physics/tyre_state.h"
#include "game/physics/pit_rebuild.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/drivetrain.h"
#include "game/physics/engine.h"
#include "game/physics/pit_stop.h"
#include "game/race/dynamics.h"
#include "game/race/ai_params.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kHot = 0x427f9999u, kWarm = 0x41ff3333u;

inline int32_t Trunc(uint32_t f) { return static_cast<int32_t>(FpuCvtWS(f)); }

GeoCurve CurveFrom(const GuestBytes& mem, uint32_t header) {
    const int16_t n = static_cast<int16_t>(mem.U16(header));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(header + 4) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(header + 8) - 4, span) + 4;
    return GeoCurve{n, xs, ys};
}
} // namespace

uint64_t PhysTyreCondition(const GuestBytes& mem, uint32_t car, uint32_t ta) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t specAddress = Ld(c, 0x10);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const uint8_t* t = mem.At(ta, 108);
    const bool temp = t[104] != 0, wear = t[105] != 0;
    if (!temp && !wear) return 0;
    if (c[0x5b5] & 0x10) return 0;
    const int n = entry[1];
    if (temp) {
        for (int i = 0; i < n; ++i) {
            uint8_t* w = c + 356 + 236 * i;
            const uint32_t h = Ld(w, 172);
            int32_t state;
            if (FpuLe(Ld(t, 24), h)) {
                St(w, 172, Ld(t, 24));
                St(w, 80, Sub(kOne, Ld(t, 28)));
                if (wear) continue;
                state = 127;
            } else if (FpuLe(Ld(t, 16), h)) {
                const uint32_t r = Div(Sub(h, Ld(t, 16)), Sub(Ld(t, 24), Ld(t, 16)));
                St(w, 80, Sub(Sub(kOne, Ld(t, 20)), Mul(r, Sub(Ld(t, 28), Ld(t, 20)))));
                if (wear) continue;
                state = FpuLe(kOne, r) ? 127 : Trunc(Mul(r, kHot)) + 64;
            } else if (FpuLe(Ld(t, 8), h)) {
                const uint32_t r = Div(Sub(h, Ld(t, 8)), Sub(Ld(t, 16), Ld(t, 8)));
                St(w, 80, Sub(Sub(kOne, Ld(t, 12)), Mul(r, Sub(Ld(t, 20), Ld(t, 12)))));
                if (wear) continue;
                state = FpuLe(kOne, r) ? 64 : Trunc(Mul(r, kWarm)) + 32;
            } else if (FpuLe(0, h)) {
                const uint32_t r = Div(h, Ld(t, 8));
                St(w, 80, Sub(kOne, Mul(Ld(t, 12), r)));
                if (wear) continue;
                state = FpuLe(kOne, r) ? 32 : Trunc(Mul(r, kWarm));
            } else if (FpuLe(Ld(t, 0), h) && !wear) {
                const uint32_t r = Div(h, Ld(t, 0));
                St(w, 80, Sub(kOne, Mul(Ld(t, 4), r)));
                state = FpuLe(kOne, r) ? -63 : -Trunc(Mul(r, kHot));
            } else {
                St(w, 80, kOne);
                if (wear) continue;
                state = -128;
            }
            w[177] = static_cast<uint8_t>(state);
        }
    }
    if (wear) {
        for (int i = 0; i < n; ++i) {
            uint8_t* w = c + 356 + 236 * i;
            const uint32_t h = Ld(w, 168);
            uint32_t f = kOne;
            int32_t state;
            if (FpuLt(Ld(t, 88), h)) {
                uint32_t r = Div(Sub(h, Ld(t, 88)), Sub(Ld(t, 96), Ld(t, 88)));
                if (FpuLt(kOne, r)) r = kOne;
                state = Trunc(Mul(r, kHot)) + 64;
                f = Sub(Sub(kOne, Ld(t, 92)), Mul(Sub(Ld(t, 100), Ld(t, 92)), r));
            } else if (FpuLe(0, h)) {
                const uint32_t r = Div(h, Ld(t, 88));
                state = Trunc(Mul(r, kHot));
                f = Sub(kOne, Mul(Ld(t, 92), r));
            } else if (FpuLe(Ld(t, 80), h)) {
                const uint32_t r = Div(h, Ld(t, 80));
                state = -Trunc(Mul(r, kHot));
                f = Sub(kOne, Mul(Ld(t, 84), r));
            } else {
                state = -128;
            }
            w[177] = static_cast<uint8_t>(state);
            St(w, 80, temp ? Mul(Ld(w, 80), f) : f);
        }
    }
    for (int i = 0; i < n; ++i) {
        uint8_t* w = c + 356 + 236 * i;
        const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, i, w[137]);
        const uint32_t floor = mem.U32(rec + 104);
        if (FpuLt(Ld(w, 80), floor)) St(w, 80, floor);
    }
    return 1;
}

uint32_t PhysLoadRatio(const uint8_t* spec, const uint8_t* entry, int64_t i, uint32_t x) {
    const int k = i < entry[1] ? entry[20 + i] : 0;
    return Div(x, Ld(spec, 724 + 4 * k));
}

void PhysWheelGrip(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t specAddress = Ld(c, 0x10);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const uint64_t cond = PhysTyreCondition(mem, car, Ld(c, 4) + 4);
    const uint32_t camber = Sub(Ld(c, 0x670), Ld(c, 0x67c));
    const GuestWords words = mem.Words();
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = c + 356 + 236 * i;
        const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, i, w[137]);
        const int k = entry[20 + i];
        w[221] = mem.U8(rec + 474);
        const uint32_t load = Ld(w, 72);
        uint32_t g = Mul(load, GeoCurveLinear(CurveFrom(mem, rec + 428), PhysLoadRatio(spec, entry, i, load)));
        if (cond) g = Mul(g, Ld(w, 80));
        g = Mul(g, Ld(spec, 4048 + 4 * k));
        uint32_t x = 0;
        if (entry[0] != 1) {
            const uint8_t m = entry[28 + i];
            if (m == 0) x = FpuNeg(camber);
            else if (m == 1) x = camber;
            x = Add(x, Ld(w, 4));
        }
        const uint8_t* cv = spec + 952 + 12 * k;
        const int16_t n = static_cast<int16_t>(raw::Ld16(cv, 0));
        const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
        const uint8_t* xs = mem.At(Ld(cv, 4) - 4, span) + 4;
        const uint8_t* ys = mem.At(Ld(cv, 8) - 4, span) + 4;
        const uint32_t s = GeoCurveLinear(GeoCurve{n, xs, ys}, x);
        St(w, 76, Mul(Mul(g, mem.U32(rec + 4u * w[137] + 8)), s));
        St(w, 76, Mul(Ld(w, 76), RaceAiGripScale(words, car, w[137])));
    }
}

uint32_t PhysSlipDirection(uint8_t* out, uint32_t a, uint32_t b) {
    const uint32_t m = FpuSqrt(Add(Mul(b, b), Mul(a, a)), nullptr);
    uint32_t wgt;
    if (FpuLe(0x4031c71bu, m)) wgt = kOne;
    else if (FpuLe(m, 0x3e8e38e3u)) wgt = 0;
    else wgt = Mul(Sub(m, 0x3e8e38e3u), 0x3ecccccfu);
    St(out, 0, wgt);
    if (FpuEq(wgt, 0)) return 0;
    return LibmAtan2(FpuNeg(b), a);
}

void PhysWheelSlipDirections(uint8_t* car, const uint8_t* entry) {
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        St(w, 48, PhysSlipDirection(w + 96, Ld(w, 40), Ld(w, 44)));
    }
}

void PhysAero(uint8_t* c, const uint8_t* spec, const uint8_t* g) {
    const uint32_t dt = Ld(c, 0x54c), v = Ld(c, 0x640);
    const uint32_t v2 = Mul(v, v);
    if (!FpuEq(Ld(c, 0x6a0), 0)) {
        const uint32_t s = Add(Ld(c, 0x6a4), Mul(Mul(Ld(c, 0x6a0), Ld(g, 8)), dt));
        St(c, 0x6a4, s);
        if (FpuLt(kOne, s)) St(c, 0x6a4, kOne);
    } else {
        const uint32_t s = Sub(Ld(c, 0x6a4), Mul(Ld(g, 12), dt));
        St(c, 0x6a4, s);
        if (FpuLt(s, 0)) St(c, 0x6a4, 0);
    }
    const uint32_t up = Add(Add(Mul(Ld(c, 0x648), Ld(c, 0x128)), Mul(Ld(c, 0x64c), Ld(c, 0x12c))), Mul(Ld(c, 0x650), Ld(c, 0x130)));
    uint32_t aoa = LibmAtan2(up, v);
    const uint32_t rest = Sub(kOne, Ld(c, 0x6a4));
    uint32_t k = Add(Ld(g, 0), Mul(Sub(kOne, Ld(g, 0)), rest));
    if (static_cast<int8_t>(c[0x6c7]) == 2) k = 0x41a00000u;
    uint32_t drag = Mul(Ld(spec, 4200), Mul(k, v2));
    if (FpuLe(0, v)) drag = FpuNeg(drag);
    St(c, 0x6a8, drag);
    uint32_t lift = Add(Ld(g, 4), Mul(Sub(kOne, Ld(g, 4)), rest));
    if (FpuLt(aoa, 0)) aoa = FpuNeg(aoa);
    if (FpuLt(0x3e32b8c1u, aoa)) lift = 0;
    else if (FpuLt(0x3db2b8c1u, aoa)) lift = Mul(lift, Div(Sub(0x3e32b8c1u, aoa), 0x3db2b8c1u));
    lift = Mul(lift, v2);
    for (int k2 = 0; k2 < 2; ++k2) St(c, 0x6ac + 4 * k2, Mul(Ld(spec, 4204 + 4 * k2), lift));
    const uint8_t wing = spec[4215];   // 0x003f2db8
    if (wing != 0 && (wing < 3 || (wing >= 5 && wing < 7)))
        St(c, 0x6b0, Add(Ld(c, 0x6b0), Mul(Mul(Ld(spec, 4228), lift), Ld(c, 0x698))));
}

uint32_t PhysCounterFactor(uint8_t* consts, uint8_t* bytes, const uint8_t* p) {
    if (p[20] != 0) return kOne;
    PhysLoadByteConstants(consts, bytes);
    const uint8_t* C = consts;
    uint32_t a = kOne;
    const uint32_t d = Ld(p, 4);
    if (FpuLt(d, Ld(C, 0))) {
        a = Sub(a, Ld(C, 4));
    } else if (FpuLt(d, 0)) {
        a = Sub(a, Div(Mul(d, Ld(C, 4)), Ld(C, 0)));
    } else if (!FpuLe(d, Ld(C, 8))) {
        if (FpuLt(d, Ld(C, 12))) a = Sub(a, Div(Mul(Sub(d, Ld(C, 8)), Ld(C, 16)), Sub(Ld(C, 12), Ld(C, 8))));
        else a = Sub(a, Ld(C, 16));
    }
    uint32_t b = kOne;
    const uint32_t e = Ld(p, 8);
    if (FpuLt(e, Ld(C, 20))) {
        b = Add(Ld(C, 24), b);
    } else if (FpuLt(e, 0)) {
        b = Add(Div(Mul(e, Ld(C, 24)), Ld(C, 20)), b);
    } else if (FpuLt(Ld(C, 32), e)) {
        uint32_t r = Div(Sub(e, Ld(C, 32)), Sub(Ld(C, 28), Ld(C, 32)));
        if (FpuLt(b, r)) r = b;
        b = Sub(b, Mul(Ld(C, 24), r));
    }
    return Mul(a, b);
}

uint32_t PhysEngineOutput(const GuestBytes& mem, uint32_t curve, uint32_t x, uint32_t p) {
    uint8_t blank[32] = {};
    blank[20] = 1;   // 0x00343490 on the caller's stack block
    const uint8_t* block = p != 0 ? mem.At(p, 24) : blank;
    const uint32_t g = GeoCurveBinary(CurveFrom(mem, curve), x);
    return Mul(g, PhysCounterFactor(mem.At(0x00620320u, 36), mem.At(0x00620cd8u, 0xdc), block));
}

void PhysCountdown(uint8_t* c) {
    const uint8_t b = c[0x6ff];
    if (b != 0 && b != 255) c[0x6ff] = static_cast<uint8_t>(b - 1);
}

bool PhysTyreStepAccepts(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild) {
    const uint8_t* c = mem.At(car, 0x10a0);
    if (mem.missing()) return false;
    return raw::Ld16(c, 0x5be) == 0 || PhysPitStopAccepts(mem, car, rebuild);
}

bool PhysTyreStep(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild) {
    if (!PhysTyreStepAccepts(mem, car, rebuild)) return false;
    uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t specAddress = Ld(c, 0x10);
    if (raw::Ld16(c, 0x5be) != 0 && !PhysPitStop(mem, car, rebuild)) return false;
    PhysCountdown(c);
    DynSetTimeScale(c);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    PhysMassWithFuel(c, spec);
    PhysAero(c, spec, mem.At(0x0062230cu, 16));
    St(c, 0x5ec, PhysEngineOutput(mem, specAddress + 308, Ld(c, 0x600), car + 0x6dc));
    St(c, 0x5f0, PhysQuadraticTerm(spec + 308, Ld(c, 0x600), mem.U8(0x00620e14u)));
    const uint32_t weight = FpuNeg(Mul(Mul(Ld(c, 0x148), Ld(spec, 72)), 0x411cccccu));
    St(c, 0x6c0, FpuNeg(Add(Add(Ld(c, 0x6b4), Ld(c, 0x6a8)), weight)));
    PhysWheelGrip(mem, car);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    PhysWheelSlipDirections(c, entry);
    return !mem.missing();
}

} // namespace gt4::game
