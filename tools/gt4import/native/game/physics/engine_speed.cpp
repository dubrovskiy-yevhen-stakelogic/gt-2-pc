#include "game/physics/engine_speed.h"

#include "ee/fpu.h"
#include "game/math/raw.h"
#include "game/physics/drivetrain.h"
#include "game/physics/engine.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline uint32_t I2F(int64_t v) { return FpuCvtSW(static_cast<uint32_t>(v)); }
inline int16_t S16(const uint8_t* p, int o) { return static_cast<int16_t>(raw::Ld16(p, o)); }

constexpr uint32_t kOne = 0x3f800000u, kRpmToRad = 0x3dd6774eu;   // 2pi/60
} // namespace

uint32_t EngineGlobals::At(uint32_t address) const { return Ld(bytes, static_cast<int>(address - kBase)); }

uint32_t PhysShapeSum(const uint8_t* table, int64_t a, int64_t b, uint8_t* out) {
    uint32_t sum = 0;
    St(out, 0, 0);
    St(out, 4, 0);
    const int64_t in[2] = {static_cast<int16_t>(static_cast<uint16_t>(a)), static_cast<int16_t>(static_cast<uint16_t>(b))};
    for (int i = 0; i < 2; ++i) {
        if (FpuEq(Ld(table, 228 + 4 * i), 0)) continue;
        const uint32_t r = PhysPiecewiseShape(table, in[i], static_cast<uint64_t>(i));
        sum = Add(sum, r);
        St(out, 4 * i, r);
    }
    return Add(sum, kOne);
}

uint32_t PhysShapeSumClamped(const uint8_t* table, int64_t a, int64_t b, uint8_t* out) {
    uint32_t r = PhysShapeSum(table, static_cast<int16_t>(static_cast<uint16_t>(a)), static_cast<int16_t>(static_cast<uint16_t>(b)), out);
    const uint32_t limit = Add(Ld(table, 252), kOne);
    if (FpuLt(limit, r)) r = limit;
    return r;
}

void PhysFuelGaugeStep(uint8_t* car, uint32_t x, const EngineGlobals& g) {
    const uint32_t f = Mul(x, g.At(0x00843920u));
    int64_t v = static_cast<int8_t>(car[0x78d]);
    v = static_cast<int32_t>(static_cast<uint32_t>(v) + FpuCvtWS(f));
    const bool below = v < 101;
    if (v < -100) v = -100;
    if (!below) v = 100;
    car[0x78d] = static_cast<uint8_t>(v);
}

uint32_t PhysFuelAdd(uint8_t* car, uint32_t x, const EngineGlobals& g) {
    const uint32_t current = Ld(car, 0x788);
    PhysFuelGaugeStep(car, x, g);
    const uint32_t sum = Add(current, x);
    const uint32_t cap = g.At(0x008438dcu);
    uint32_t level;
    if (FpuLt(cap, sum)) {
        level = cap;
        x = Sub(x, Sub(sum, cap));
    } else {
        level = sum;
    }
    St(car, 0x788, level);
    return x;
}

void PhysFuelConsumption(uint8_t* car, const uint8_t* spec, uint32_t throttle) {
    if (DynKindIs(spec + 0x234, 3)) return;
    uint32_t boosting = 0;
    const uint8_t timer = car[0x5e8];
    St(car, 0x5e0, 0);
    if (timer != 0) {
        car[0x5e8] = static_cast<uint8_t>(timer + 255);
        boosting = 1;
    }
    if (FpuLe(throttle, 0)) return;
    uint32_t rpm = Div(Mul(Ld(car, 0x600), 0x42700000u), 0x40c90fdau);
    uint32_t f12 = Div(Mul(throttle, rpm), 0x45db5612u);
    if (boosting) {
        const uint32_t k = Ld(spec, 4308);
        uint32_t f1 = Div(Mul(f12, k), Add(k, kOne));
        const uint32_t used = Mul(f1, Ld(car, 0x54c));
        St(car, 0x5e0, f1);
        const uint32_t left = Sub(Ld(car, 0x5e4), used);
        St(car, 0x5e4, left);
        if (FpuLe(left, 0)) {
            St(car, 0x5e4, 0);
            car[0x5e8] = 0;
        }
    }
    uint32_t f0 = Div(Ld(spec, 4172), 0x4a229900u);
    const bool tank = FpuLt(0, Ld(car, 0x5d0));
    f0 = Mul(f0, f12);
    f12 = Mul(f0, Ld(car, 0x54c));
    St(car, 0x5c4, Add(Ld(car, 0x5c4), f12));
    if (!tank) return;
    if (raw::Ld16(car, 0x5be) != 0) return;
    const uint32_t fuel = Sub(Ld(car, 0x5d4), f12);
    St(car, 0x5d4, fuel);
    if (FpuLt(fuel, 0)) St(car, 0x5d4, 0);
}

uint32_t PhysEngineTorque(uint8_t* car, const uint8_t* spec, uint32_t x) {
    const uint8_t* limiter = spec + 308;
    const uint32_t dt = Ld(car, 0x54c);
    uint32_t f12 = x;
    if (FpuEq(Ld(limiter, 252), 0)) {
        St(car, 0x5f4, x);
        car[0x70a] = 0;
        St(car, 0x604, x);
    } else {
        uint8_t scratch[8];
        const int64_t rpm = S16(car, 0x5fe);
        const uint32_t peak = PhysShapeSumClamped(limiter, rpm, rpm, scratch);
        const uint32_t f0 = Ld(car, 0x5f4);
        St(car, 0x604, f0);
        const uint32_t f2 = Div(Mul(f0, I2F(S16(car, 0x5fe))), peak);
        for (int i = 0; i < 2; ++i) {
            if (FpuEq(Ld(spec, 312 + 224 + 4 * i), 0)) continue;
            const int o = 0x5f8 + 2 * i;
            uint32_t d = Mul(Mul(Sub(f2, I2F(S16(car, o))), Ld(spec, 320 + 224 + 4 * i)), dt);
            const uint32_t s = static_cast<uint32_t>(raw::Ld16(car, o)) + FpuCvtWS(d);
            raw::St16(car, o, static_cast<uint16_t>(s));
            if (s & 0x8000u) raw::St16(car, o, 0);
        }
        const uint32_t factor = PhysShapeSumClamped(limiter, S16(car, 0x5f8), S16(car, 0x5fa), scratch);
        const uint32_t f4 = Mul(x, factor);
        uint32_t f2b = Sub(0x3f000000u, Mul(Mul(I2F(S16(car, 0x5fe)), 0x39800000u), 0x3e800000u));
        if (FpuLt(f2b, 0x3d800000u)) f2b = 0x3d800000u;
        const uint8_t state = car[0x70b];
        St(car, 0x608, 0);
        const uint32_t idle = Mul(Sub(kOne, x), f2b);
        St(car, 0x60c, Mul(Add(Ld(car, 0x60c), Add(f4, idle)), 0x3f000000u));
        if (state == 0) {
            if (FpuLt(x, 0x3f400000u)) {
                uint32_t f1 = Sub(Ld(car, 0x5f4), 0x3f4ccccc);
                const uint32_t floor = Ld(car, 0x608);
                if (FpuLt(f1, floor)) f1 = floor;
                car[0x70b] = 1;
                St(car, 0x608, Mul(f1, 0x3b800000u));
            }
        } else if (state == 1) {
            if (FpuLt(0x3f666666u, x)) car[0x70b] = 0;
        }
        const bool full = FpuLe(peak, f4);
        f12 = kOne;
        St(car, 0x5f4, f4);
        if (!full) f12 = Div(f4, peak);
        const uint16_t a = raw::Ld16(car, 0x5f8);
        raw::St16(car, 0x5fc, a);
        if (static_cast<int64_t>(a) < static_cast<int64_t>(S16(car, 0x5fa))) raw::St16(car, 0x5fc, raw::Ld16(car, 0x5fa));
    }
    const uint32_t limited = PhysRevLimiter(car, spec, f12);
    if (FpuLt(0, Ld(limiter, 252))) {
        const uint32_t f2 = Sub(Ld(car, 0x604), 0x3f400000u);
        if (FpuLe(f2, 0)) {
            car[0x70a] = 1;
        } else if (FpuLe(limited, 0)) {
            car[0x70a] = 1;
        } else {
            uint32_t f1 = f2;
            if (!FpuLe(0x4412ffffu, limited)) f1 = Mul(Mul(f2, limited), 0x3adee95du);
            const uint32_t q = Mul(Mul(f1, f1), 0x43000000u);
            int32_t v = static_cast<int32_t>(FpuCvtWS(q));
            if (!(v < 128)) v = 127;
            if (!(0 < v)) v = 1;
            car[0x70a] = static_cast<uint8_t>(v);
        }
    }
    PhysFuelConsumption(car, spec, limited);
    return limited;
}

uint32_t PhysEngineTorqueMode7(uint8_t* car, const uint8_t* spec, const EngineGlobals& g) {
    const uint32_t rpm = I2F(S16(car, 0x5fe));
    uint32_t f20 = Ld(car, 0x598);
    if (FpuLe(kOne, PhysScaledByGlobal(car, g.At(0x008438dcu)))) return PhysEngineTorque(car, spec, f20);
    uint32_t f1 = Mul(g.At(0x008438f4u), 0x46151b5cu);
    const uint32_t f4 = Ld(car, 0x5ec);
    const uint32_t f0 = Sub(g.At(0x008438e8u), rpm);
    uint32_t f21 = Mul(f4, g.At(0x008438f0u));
    f1 = Div(f1, rpm);
    uint32_t f2 = Mul(f0, g.At(0x008438ecu));
    if (FpuLt(f1, f21)) f21 = f1;
    const uint32_t base = Ld(car, 0x5f0);
    f2 = Add(f2, Div(Add(f21, base), Add(f4, base)));
    if (FpuLt(f2, 0)) f2 = 0;
    if (FpuLt(f20, f2)) f20 = f2;
    if (FpuLt(kOne, f20)) f20 = kOne;
    St(car, 0x598, f20);
    const uint32_t torque = PhysEngineTorque(car, spec, f20);
    const uint32_t dt = Ld(car, 0x54c);
    const uint32_t power = Mul(Mul(Mul(f21, rpm), 0x38dbc307u), dt);
    const uint32_t r = Sub(torque, f21);
    PhysFuelAdd(car, power, g);
    return r;
}

void PhysRpmTargetClamped(uint8_t* car, const uint8_t* spec) {
    const uint32_t f = Div(Mul(Ld(car, 0x600), 0x42700000u), 0x40c90fdau);
    int64_t rpm = static_cast<int32_t>(FpuCvtWS(f));
    const int64_t idle = static_cast<int32_t>(static_cast<uint32_t>(raw::Ld16(spec, 514)) - 1u);
    if (spec[582] == 4) {
        if (rpm < 0) rpm = 0;
    } else if (rpm < idle) {
        rpm = idle;
    }
    raw::St16(car, 0x5fe, static_cast<uint16_t>(rpm));
}

void PhysEngineSpeed(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const EngineGlobals& g) {
    const uint8_t* drive = spec + 0x234;
    const uint32_t dt = Ld(car, 0x54c);
    uint32_t a0;
    if (car[0x626] == 0) {
        const uint32_t idle = Mul(I2F(raw::Ld16(spec + 308, 206)), kRpmToRad);
        const uint32_t f2 = drive[0] == 7 ? PhysEngineTorqueMode7(car, spec, g) : PhysEngineTorque(car, spec, Ld(car, 0x598));
        const uint32_t w = Add(Ld(car, 0x600), Mul(Mul(f2, Ld(drive, 200)), dt));
        St(car, 0x600, w);
        if (FpuLt(w, idle)) St(car, 0x600, idle);
        a0 = car[0x626];
    } else {
        uint32_t f20 = PhysGearScaledDrive(car, spec);
        a0 = car[0x626];
        uint32_t f3;
        bool skipLimits = false;
        if (a0 == 1) {
            if (DynKindIs1or2(drive) == 0) {
                St(car, 0x600, f20);
                f3 = f20;
            } else {
                const uint32_t f0 = Mul(Ld(car, 0x61c), f20);
                St(car, 0x600, f0);
                f3 = f0;
            }
            a0 = car[0x626];
        } else if (static_cast<uint8_t>(a0 + 254) >= 2) {
            f3 = Ld(car, 0x600);
        } else {
            uint8_t v1 = 0;
            if (static_cast<int8_t>(car[0x56a]) != 1 && car[0x56b] == 0) v1 = car[0x546];
            uint32_t f1;
            bool engaged = false;
            if (v1 == 3 || v1 == 6) {
                f1 = Ld(car, 0x618);
                if (FpuEq(f1, kOne)) engaged = true;
                else f1 = Ld(car, 0x614);
            } else {
                f1 = Ld(car, 0x614);
            }
            if (engaged) {
                f20 = Ld(car, 0x600);
                int64_t gear = car[0x624];
                if (DynKindIs(drive, 2) && !(gear < 2)) gear = 1;
                f20 = Div(f20, Ld(drive, static_cast<int>(64 + 4 * gear)));
                if (entry[2] != 0) {
                    for (uint32_t k = 0; k < entry[2]; ++k) {
                        St(car, static_cast<int>(0x630 + 4 * k), f20);
                        const uint8_t wheel = entry[12 + k];
                        const uint32_t t2 = entry[16 + k];
                        f20 = Mul(f20, Ld(drive, static_cast<int>(144 + 4 * t2)));
                        St(car, static_cast<int>(236 * wheel + 388), f20);
                        const uint8_t other = entry[4 + wheel + 32];
                        if (other != 127) St(car, static_cast<int>(236 * other + 388), f20);
                    }
                }
                f3 = Ld(car, 0x600);
                car[0x626] = 1;
                a0 = 1;
            } else {
                const uint32_t f0 = Ld(car, 0x610);
                f3 = Ld(car, 0x600);
                bool lock = false;
                if (FpuLe(f0, f1) && FpuLe(f20, f3)) lock = true;
                else if (FpuLe(f1, f0) && FpuLe(f3, f20)) lock = true;
                if (lock) {
                    car[0x626] = 1;
                    f3 = f20;
                    car[0x62a] = 12;
                    a0 = 1;
                    St(car, 0x600, f20);
                }
            }
            if (a0 == 3) {
                const uint32_t lo = Mul(I2F(raw::Ld16(spec, 514)), kRpmToRad);
                if (FpuLe(Ld(car, 0x614), lo)) {
                    car[0x626] = 0;
                    a0 = 0;
                }
            }
            if (a0 == 2 && FpuLt(0x3f400000u, Ld(car, 0x590))) {
                const uint32_t lo = Mul(I2F(static_cast<int32_t>(raw::Ld16(spec, 514)) + 500), kRpmToRad);
                if (FpuLt(f3, lo)) {
                    car[0x626] = 0;
                    a0 = 0;
                } else {
                    const uint32_t v = Ld(car, 0x640);
                    if (FpuLt(v, 0x4031c71bu) && FpuLt(0xc031c71bu, v)) {
                        car[0x626] = 0;
                        a0 = 0;
                    }
                }
            }
        }
        if (!skipLimits) {
            if (FpuLt(f3, 0)) {
                St(car, 0x600, 0);
            } else {
                const uint32_t hi = Mul(I2F(static_cast<int32_t>(raw::Ld16(spec, 512)) + 10), kRpmToRad);
                if (FpuLe(hi, f3)) St(car, 0x600, hi);
            }
        }
    }
    if (a0 != 3) DynSetSlotByte(car, 0, 0);
    PhysRpmTargetClamped(car, spec);
}

} // namespace gt4::game
