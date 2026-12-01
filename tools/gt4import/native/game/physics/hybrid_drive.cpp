#include "game/physics/hybrid_drive.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/drivetrain.h"
#include "game/physics/engine.h"
#include "game/physics/engine_speed.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline uint32_t Abs(uint32_t a) { return FpuLt(a, 0) ? FpuNeg(a) : a; }

constexpr uint32_t kOne = 0x3f800000u, kMinusOne = 0xbf800000u, kHalf = 0x3f000000u;
constexpr uint32_t kPowerScale = 0x38dbc307u;   // 2pi / 60000
constexpr uint32_t kTorqueScale = 0x46151b5cu;  // 9549.3 (60000 / 2pi)

inline EngineGlobals Eg(const uint8_t* hg) { return EngineGlobals{hg + 0x1c}; }
} // namespace

uint32_t PhysEnergyDrain(uint8_t* car, uint32_t x, const uint8_t* hg) {
    uint32_t level = Ld(car, 0x788);
    PhysFuelGaugeStep(car, FpuNeg(x), Eg(hg));
    if (FpuLt(level, x)) {
        const uint32_t over = Sub(x, level);
        level = 0;
        x = Sub(x, over);
    } else {
        level = Sub(level, x);
    }
    St(car, 0x788, level);
    return x;
}

uint32_t PhysEnergyRatio(const uint8_t* car, const uint8_t* hg) {
    const uint32_t e = Ld(car, 0x788), hi = Ld(hg, 0x3c);
    if (FpuLe(hi, e)) return kOne;
    const uint32_t lo = Ld(hg, 0x38);
    if (FpuLe(e, lo)) return 0;
    return Div(Sub(e, lo), Sub(hi, lo));
}

uint32_t PhysMotorDemand(const uint8_t* car, const uint8_t* hg, const uint8_t* gears) {
    const uint32_t g4 = Ld(hg, 4);
    uint32_t power = Mul(Mul(Add(Ld(car, 0x5ec), Ld(car, 0x5f0)), FpuCvtSW(static_cast<uint32_t>(static_cast<int32_t>(
                                                                         static_cast<int16_t>(raw::Ld16(car, 0x5fe)))))),
                         kPowerScale);
    const uint32_t share = Div(power, Add(Add(power, g4), g4));
    uint32_t pedal = car[0x626] == 2 ? Ld(car, 0x58c) : Ld(car, 0x598);
    if (FpuLe(pedal, share)) return kMinusOne;
    uint32_t d = Div(Add(Sub(pedal, share), Sub(pedal, share)), Sub(kOne, share));
    const uint32_t r = PhysEnergyRatio(car, hg);
    const int32_t gear = car[0x624];
    d = Mul(d, r);
    if (!(static_cast<int8_t>(gears[2]) < gear)) {
        d = 0;
    } else if (FpuLt(kOne, d)) {
        if (gear < static_cast<int8_t>(gears[0])) d = kOne;
        else if (static_cast<int8_t>(gears[1]) < gear) d = kOne;
    }
    return Add(d, kMinusOne);
}

uint32_t PhysSteerDemand(const GuestBytes& mem, uint32_t car) {
    const uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t specAddress = Ld(c, 0x10);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const uint32_t steer = Ld(c, 0x56c), v = Ld(c, 0x640);
    uint32_t limit = Abs(Mul(v, Div(Mul(v, LibmTan(steer)), Ld(spec, 24))));
    const uint32_t side = FpuLt(0, steer) ? 1 : 0;
    const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, side, c[493 + 236 * side]);
    const uint32_t x = Abs(Mul(steer, 0x3fc00000u));
    const int16_t n = static_cast<int16_t>(mem.U16(rec + 108));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(rec + 112) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(rec + 116) - 4, span) + 4;
    uint32_t grip = Mul(GeoCurveLinear(GeoCurve{n, xs, ys}, x), mem.U32(rec));
    grip = Abs(Add(grip, grip));
    if (FpuLt(grip, limit)) limit = grip;
    if (FpuLt(steer, 0)) limit = FpuNeg(limit);
    return limit;
}

uint32_t PhysMotorTorque(uint8_t* car, const uint8_t* hg, const uint8_t* gears) {
    const uint32_t demand = PhysMotorDemand(car, hg, gears);
    const uint32_t dt = Ld(car, 0x54c);
    uint32_t regen = 0;
    for (int k = 2; k < 4; ++k) {
        const uint8_t* w = car + 356 + 236 * k;
        if (FpuEq(Ld(w, 100), 0)) continue;
        regen = Add(regen, Mul(Abs(Mul(Ld(w, 128), Ld(w, 32))), 0x3a832923u));
    }
    if (FpuLt(Ld(hg, 0x24), regen)) regen = Ld(hg, 0x24);
    PhysFuelAdd(car, Mul(regen, dt), Eg(hg));
    const uint32_t rpm = FpuCvtSW(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(raw::Ld16(car, 0x5fe)))));
    const uint32_t peak = Mul(Ld(hg, 4), kTorqueScale);
    if (FpuLt(0, demand)) {
        uint32_t t = Div(peak, rpm);
        if (FpuLt(Ld(hg, 0xc), t)) t = Ld(hg, 0xc);
        uint32_t e = Mul(t, rpm);
        t = Mul(t, demand);
        e = Mul(Mul(Div(e, kTorqueScale), demand), dt);
        const uint32_t got = PhysEnergyDrain(car, e, hg);
        return Mul(t, Div(got, e));
    }
    uint32_t t = Div(peak, rpm);
    if (FpuLt(Ld(hg, 0x14), t)) t = Ld(hg, 0x14);
    uint32_t e = Mul(t, rpm);
    t = Mul(t, demand);
    e = FpuNeg(Mul(Div(e, kTorqueScale), demand));
    PhysFuelAdd(car, Mul(e, dt), Eg(hg));
    return t;
}

void PhysFrontMotors(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* drive = spec + 564;
    const uint8_t* hg = mem.At(0x008438c0u, 0x64);
    const uint8_t* gears = mem.At(0x0062046bu, 3);
    const uint32_t dt = Ld(c, 0x54c);
    St(c, 0x620, 0);
    const uint32_t pedal = c[0x626] == 3 ? Ld(c, 0x58c) : Ld(c, 0x598);
    const uint32_t lim = PhysRevLimiter(c, spec, pedal);
    uint32_t p = Mul(Mul(lim, FpuCvtSW(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(raw::Ld16(c, 0x5fe)))))),
                     kPowerScale);
    const uint32_t q = PhysMotorDemand(c, hg, gears);
    const uint32_t g904 = Ld(hg, 0x44);
    p = Div(Mul(Add(p, Mul(Ld(hg, 4), q)), g904), Sub(kOne, g904));
    uint32_t drv = Div(p, Add(Ld(hg, 0), Ld(hg, 0)));
    if (FpuLt(kOne, drv)) drv = kOne;
    else if (FpuLt(drv, kMinusOne)) drv = kMinusOne;
    {
        const uint32_t r = PhysEnergyRatio(c, hg);
        const uint32_t cap = Add(r, Mul(Ld(hg, 0x40), Sub(kOne, r)));
        if (FpuLt(cap, drv)) drv = cap;
    }
    int32_t slow[2];
    for (int k = 0; k < 2; ++k) {
        const uint8_t* w = c + 356 + 236 * k;
        const uint32_t rim = Abs(Ld(w, 32));
        slow[k] = FpuLt(rim, 0x3e8e38e3u) ? 1 : 0;
        uint32_t e = Mul(Mul(Abs(Ld(w, 128)), rim), 0x3a832923u);
        if (FpuLt(Ld(hg, 0x20), e)) e = Ld(hg, 0x20);
        PhysFuelAdd(c, Mul(e, dt), Eg(hg));
    }
    const uint32_t f25 = Div(Mul(Mul(Mul(Ld(drive, 144), 0x40c90fdau), 0x411ccccc), 0x44330cccu), 0x4230851eu);
    uint32_t out[2], split[2];   // sp16/sp20, sp32/sp36
    if (FpuLt(0, drv)) {
        const uint32_t limit = Mul(Ld(hg, 0x18), Ld(hg, 8));
        const uint32_t steer = PhysSteerDemand(mem, car);
        split[1] = drv;
        split[0] = drv;
        uint32_t d = Sub(Mul(steer, Ld(hg, 0x4c)), Mul(Ld(c, 0x658), Ld(hg, 0x48)));
        if (FpuLt(0, d)) {
            d = Sub(d, Ld(hg, 0x50));
            if (!FpuLt(d, 0)) {
                d = Mul(d, kHalf);
                const uint32_t hi = Mul(drv, Add(d, kOne)), lo = Mul(drv, Sub(kOne, d));
                split[1] = hi;
                split[0] = lo;
                if (FpuLt(kOne, hi)) {
                    split[1] = kOne;
                    split[0] = Sub(lo, Sub(hi, kOne));
                }
                if (FpuLt(split[0], kMinusOne)) split[0] = kMinusOne;
            }
        } else if (FpuLt(d, 0)) {
            d = Add(d, Ld(hg, 0x50));
            if (!FpuLt(0, d)) {
                d = Mul(d, kHalf);
                const uint32_t hi = Mul(drv, Sub(kOne, d)), lo = Mul(drv, Add(d, kOne));
                split[0] = hi;
                split[1] = lo;
                if (FpuLt(kOne, hi)) {
                    split[0] = kOne;
                    split[1] = Sub(lo, Sub(hi, kOne));
                }
                if (FpuLt(split[1], kMinusOne)) split[1] = kMinusOne;
            }
        }
        for (int k = 0; k < 2; ++k) {
            const uint8_t* w = c + 356 + 236 * k;
            out[k] = 0;
            if (slow[k] == 0) {
                const uint32_t rim = Ld(w, 32);
                uint32_t s = Mul(split[k], Div(Mul(Ld(hg, 0), f25), rim));
                if (FpuLt(rim, 0)) s = FpuNeg(s);
                split[k] = s;
                if (FpuLt(limit, s)) split[k] = limit;
                else if (FpuLt(s, FpuNeg(limit))) split[k] = FpuNeg(limit);
                uint32_t o = Div(Mul(split[k], rim), f25);
                if (FpuLt(rim, 0)) o = FpuNeg(o);
                out[k] = o;
            } else if (FpuEq(Ld(c, 0x590), out[k])) {
                split[k] = limit;
                out[k] = 0;
            }
        }
        uint32_t used = 0;
        const uint32_t e = Mul(Add(out[0], out[1]), dt);
        if (FpuLt(0, e)) {
            const uint32_t k = Div(PhysEnergyDrain(c, e, hg), e);
            split[1] = Mul(split[1], k);
            out[0] = Mul(out[0], k);
            split[0] = Mul(split[0], k);
            out[1] = Mul(out[1], k);
        }
        if (FpuLt(used, out[0])) used = Add(out[0], used);
        if (FpuLt(0, out[1])) used = Add(used, out[1]);
        St(c, 0x620, Div(used, Ld(hg, 0)));
        if (c[0x624] == 0) {
            split[0] = FpuNeg(split[0]);
            split[1] = FpuNeg(split[1]);
        }
        St(c, 356 + 132, Add(Ld(c, 356 + 132), split[0]));
        St(c, 592 + 132, Add(Ld(c, 592 + 132), split[1]));
        return;
    }
    // Negative demand: motor braking on the front wheels.
    const uint32_t limitB = Mul(Ld(hg, 0x18), Ld(hg, 0x10));
    uint32_t a = drv, b = drv;   // f22 -> sp16, f21 -> sp20
    const uint32_t steer = PhysSteerDemand(mem, car);
    out[1] = drv;
    out[0] = drv;
    uint32_t d = Sub(Mul(steer, Ld(hg, 0x58)), Mul(Ld(c, 0x658), Ld(hg, 0x54)));
    if (FpuLt(0, d)) {
        d = Sub(d, Ld(hg, 0x5c));
        if (!FpuLt(d, 0)) {
            d = Mul(d, kHalf);
            a = Mul(a, Add(d, kOne));
            b = Mul(b, Sub(kOne, d));
            out[0] = a;
            out[1] = b;
            if (FpuLt(a, kMinusOne)) {
                out[0] = kMinusOne;
                b = Sub(b, Add(a, kOne));
                out[1] = b;
            }
            if (FpuLt(0, out[1])) out[1] = 0;
        }
    } else if (FpuLt(d, 0)) {
        d = Add(d, Ld(hg, 0x5c));
        if (!FpuLt(0, d)) {
            d = Mul(d, kHalf);
            b = Mul(b, Sub(kOne, d));
            a = Mul(a, Add(d, kOne));
            out[1] = b;
            out[0] = a;
            if (FpuLt(b, kMinusOne)) {
                out[1] = kMinusOne;
                a = Sub(a, Add(b, kOne));
                out[0] = a;
            }
            if (FpuLt(0, out[0])) out[0] = 0;
        }
    }
    for (int k = 0; k < 2; ++k) {
        uint8_t* w = c + 356 + 236 * k;
        uint32_t t = out[k];
        if (slow[k] == 0) {
            const uint32_t rim = Ld(w, 32);
            t = Mul(t, Div(Mul(Ld(hg, 0), f25), rim));
            if (FpuLt(rim, 0)) t = FpuNeg(t);
            if (FpuLt(t, FpuNeg(limitB))) t = FpuNeg(limitB);
            else if (FpuLt(limitB, t)) t = limitB;
        }
        if (c[0x624] == 0) t = FpuNeg(t);
        St(w, 132, Add(Ld(w, 132), t));
    }
}

} // namespace gt4::game
