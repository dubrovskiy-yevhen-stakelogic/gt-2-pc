#include "game/physics/drivetrain_split.h"

#include "ee/fpu.h"
#include "game/math/raw.h"
#include "game/physics/engine.h"
#include "game/physics/engine_speed.h"
#include "game/physics/ev_drive.h"
#include "game/physics/hybrid_drive.h"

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

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u;
constexpr uint32_t kLocked = 0x47bf67ffu, kOpen = 0xc7bf67ffu;   // +-99999.99

[[maybe_unused]] uint32_t Rpm(const uint8_t* car) {
    return FpuCvtSW(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(raw::Ld16(car, 0x5fe)))));
}
} // namespace

uint64_t PhysAnyBrake(const uint8_t* car, const uint8_t* entry) {
    for (int i = 0; i < entry[1]; ++i)
        if (!FpuEq(Ld(car, 476 + 236 * i), 0)) return 1;
    return 0;
}

uint32_t PhysSlipBoost(uint32_t x) {
    x = Abs(x);
    x = Sub(x, 0x42517082u);
    if (FpuLt(x, 0)) x = 0;
    uint32_t r = Add(Div(x, 0x44517082u), kOne);
    if (FpuLe(0x3f900000u, r)) r = 0x3f900000u;
    return r;
}

uint32_t PhysViscousLock(const uint8_t* car, const uint8_t* spec, uint32_t t, uint32_t a, uint32_t b, const uint8_t* g) {
    const uint32_t grip = Abs(Ld(car, 0x690));
    uint32_t f5 = kOne;
    const uint32_t lo = Ld(g, 2);
    if (!FpuLe(grip, lo)) {
        if (FpuLe(kOne, grip)) f5 = Ld(g, 0xa);
        else f5 = Sub(kOne, Div(Mul(Sub(kOne, Ld(g, 0xa)), Sub(grip, lo)), Sub(kOne, lo)));
    }
    uint32_t f3 = Mul(Abs(Sub(Ld(car, 0x634), Ld(car, 0x630))), Ld(spec, 568));
    if (car[0x624] == 0) t = FpuNeg(t);
    if (g[0] != 0 && FpuLt(t, 0)) return kOpen;
    const uint32_t f6 = Ld(spec, 572);
    bool scale = true;
    if (!FpuEq(f6, 0)) {
        if ((Ld(car, 0x624) & 0x00ff00ffu) == 0x10000u) return kLocked;
        const uint8_t state = car[0x626];
        if (state == 0) return kLocked;
        if (FpuEq(f5, kOne)) {
            if (state == 2) return kLocked;
            if (FpuLt(0x3f400000u, Ld(car, 0x590))) return kLocked;
            const uint32_t s = Add(Add(t, a), b);
            if (FpuLt(0, t)) {
                if (FpuLt(0, s)) return kLocked;
            } else if (FpuLt(t, 0)) {
                if (FpuLt(s, 0)) return kLocked;
            }
        }
    }
    if (scale) f3 = Mul(f3, f5);
    if (!FpuLe(kOne, f3)) return f3;
    return FpuEq(f6, 0) ? kOne : kLocked;
}

uint32_t PhysFuelUnits(const uint8_t* obj, uint32_t x) {
    const int32_t mode = static_cast<int32_t>(Ld(obj, 16));
    if (mode == 1) return Mul(x, 0x3e874251u);
    if (mode == 2) return Mul(x, 0x3e61413bu);
    return x;
}

int32_t PhysFuelEconomy(const uint8_t* obj, uint32_t dist, uint32_t fuel) {
    const uint32_t f = PhysFuelUnits(obj, fuel);
    const int32_t mode = static_cast<int32_t>(Ld(obj, 16));
    uint32_t d = dist;
    if (mode == 1 || mode == 2) {
        d = Mul(dist, 0x3f1f136au);
    } else if (mode == 3) {
        if (FpuLt(dist, 0x3a83126eu)) return 999;
        const uint32_t v = Div(Mul(f, 0x49742400u), dist);
        if (FpuLe(0x4479c000u, v)) return 999;
        return static_cast<int32_t>(FpuCvtWS(v));
    }
    if (FpuLt(d, 0x3c23d70au)) return 0;
    if (FpuLt(f, 0x358637bdu)) return 999;
    const uint32_t v = Div(Mul(d, 0x3c23d70au), f);
    if (FpuLt(0x4479c000u, v)) return 999;
    return static_cast<int32_t>(FpuCvtWS(v));
}

void PhysEconomyDisplay(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t t = static_cast<uint8_t>(c[0x5c1] - 1);
    c[0x5c1] = t;
    if (t != 0) return;
    const int32_t v = PhysFuelEconomy(mem.At(0x006244d8u, 20), Sub(Ld(c, 0x6d4), Ld(c, 0x5cc)), Sub(Ld(c, 0x5c4), Ld(c, 0x5c8)));
    const uint32_t d = Ld(c, 0x6d4), f = Ld(c, 0x5c4);
    c[0x5c1] = 30;
    raw::St16(c, 0x5c2, static_cast<uint16_t>(v));
    St(c, 0x5cc, d);
    St(c, 0x5c8, f);
}

void PhysCvtInit(const GuestBytes& mem) {
    if (mem.U8(0x0062210cu) != 0) return;
    const uint32_t k = 0x3c23d70au;
    const uint32_t a = Mul(FpuCvtSW(mem.U8(0x006220f4u)), k), b = Mul(FpuCvtSW(mem.U8(0x006220f5u)), k);
    const uint32_t c = Mul(FpuCvtSW(mem.U8(0x00622100u)), k), d = Mul(FpuCvtSW(mem.U8(0x00622101u)), k);
    mem.SetU8(0x0062210cu, 1);
    mem.SetU32(0x006220f8u, a);
    mem.SetU32(0x006220fcu, b);
    mem.SetU32(0x00622104u, c);
    mem.SetU32(0x00622108u, d);
}

uint32_t PhysCvtTorque(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* drive = spec + 564;
    const uint32_t dt = Ld(c, 0x54c);
    PhysCvtInit(mem);
    const uint32_t pedal = Ld(c, 0x598), clutch = Ld(c, 0x58c);
    uint32_t ratio = kOne;
    if (c[0x626] == 1 && c[0x624] != 0) {
        uint32_t target = kOne;
        ratio = Div(Ld(c, 0x600), Ld(c, 0x614));
        bool shiftTimer = false;
        if (FpuLt(kOne, ratio)) {
            ratio = kOne;
        } else {
            const uint32_t top = Ld(drive, 64 + 4 * drive[2]);
            if (FpuLt(ratio, top)) ratio = top;
        }
        uint32_t rate;
        if (DynKindIs(drive, 1)) {
            const uint32_t limit = Mul(Mul(FpuCvtSW(raw::Ld16(drive, 48)), 0x3dd6774eu),
                                       Add(Mul(clutch, 0x3ecccccc), 0x3f199999u));
            const uint32_t w = Ld(c, 0x614);
            if (FpuLt(limit, w)) {
                target = Div(limit, w);
                const uint32_t top = Ld(drive, 64 + 4 * drive[2]);
                if (FpuLt(target, top)) target = top;
                else if (FpuLt(kOne, target)) target = kOne;
            }
            const uint32_t lo = mem.U32(0x006220fcu);
            rate = Add(lo, Mul(clutch, Sub(mem.U32(0x006220f8u), lo)));
        } else {
            const uint8_t gear = c[0x624];
            if (!(gear < 2)) target = Ld(drive, 64 + 4 * gear);
            rate = FpuLt(target, ratio) ? mem.U32(0x00622104u) : mem.U32(0x00622108u);
            shiftTimer = static_cast<int8_t>(c[0x56a]) == 1 || c[0x56b] != 0 || c[0x546] == 0;
        }
        if (!FpuEq(target, ratio)) {
            const uint32_t step = Mul(Mul(rate, dt), Ld(c, 0x61c));
            bool reached;
            if (FpuLt(ratio, target)) {
                ratio = Add(ratio, step);
                reached = FpuLe(target, ratio);
            } else {
                ratio = Sub(ratio, step);
                reached = FpuLe(ratio, target);
            }
            if (reached) ratio = target;
            else if (shiftTimer) c[0x62a] = 1;
        }
    }
    St(c, 0x61c, ratio);
    return Mul(ratio, PhysEngineTorque(c, spec, pedal));
}

bool PhysDifferential(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* drive = spec + 564;
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const int n = entry[1], axles = entry[2];
    // The original keeps per-axle sums in a 4-slot stack array zeroed for a < entry[2] and two inertia slots;
    // inputs that reach unwritten slots are refused.
    if (axles > 4 || axles < 2 || drive[0] >= 11) return false;
    for (int i = 0; i < n; ++i)
        if (entry[20 + i] >= axles) return false;
    if (drive[1] != 0 && drive[3] > 1) return false;
    for (int a = 0; a < axles; ++a)
        if (drive[16 + entry[16 + a]] != 0 && entry[16 + a] > 1) return false;
    const uint32_t dt = Ld(c, 0x54c);
    uint32_t torque = 0;   // f23
    if (c[0x626] != 0) {
        for (int i = 0; i < n; ++i) {
            uint8_t* w = c + 356 + 236 * i;
            const int8_t side = static_cast<int8_t>(entry[60 + i]);
            const bool front = side > 0, rear = side < 0;
            switch (drive[0]) {
            case 0: case 4: case 5: case 6:
                if (rear) w[70] |= 8;
                break;
            case 1: case 9:
                if (front) w[70] |= 8;
                break;
            case 2:
                if (front) w[70] |= 8;
                if (rear) w[70] |= 4;
                break;
            case 3: case 7: case 8: case 10:
                if (front) w[70] |= 4;
                if (rear) w[70] |= 8;
                break;
            default: break;
            }
        }
    }
    if (DynKindIs(drive, 3)) {
        const uint32_t r = PhysEvDrive(mem, car);   // 0x00368628
        torque = c[0x626] != 0 ? r : 0;
    } else if (c[0x626] != 0) {
        uint32_t engine;   // f21
        if (DynKindIs1or2(drive)) {
            engine = PhysCvtTorque(mem, car);
        } else if (drive[0] == 7) {
            const uint8_t* hg = mem.At(0x008438c0u, 0x64);
            const uint32_t p = PhysPowerRatio(c, Ld(hg, 4));
            engine = PhysEngineTorque(c, spec, p);
            engine = Add(engine, PhysMotorTorque(c, hg, mem.At(0x0062046bu, 3)));
        } else if (drive[19] == 4) {
            const uint32_t pedal = Ld(c, 0x598);
            engine = PhysEngineTorque(c, spec, pedal);
            engine = Add(engine, PhysInverseScale(static_cast<int16_t>(raw::Ld16(c, 0x5fe)), pedal));
        } else {
            engine = PhysEngineTorque(c, spec, Ld(c, 0x598));
        }
        const uint8_t state = c[0x626];
        torque = engine;
        if (state != 1) {
            if (state == 3) {
                torque = Ld(drive, 176);
            } else {
                torque = Mul(Ld(c, 0x5ec), 0x3d4ccccc);
                if (FpuLt(0, engine))
                    torque = Add(torque, Mul(PhysSlipBoost(Sub(Ld(c, 0x610), Ld(c, 0x614))), engine));
            }
            if (FpuLt(Ld(c, 0x610), Ld(c, 0x614))) torque = FpuNeg(torque);
            St(c, 0x600, Add(Ld(c, 0x600), Mul(Mul(Sub(engine, torque), Ld(drive, 200)), dt)));
        }
    }
    PhysEconomyDisplay(mem, car);
    if (drive[0] != 7) {
        St(c, 0x620, torque);
        if (!FpuLe(0, torque)) St(c, 0x620, FpuNeg(torque));
    }
    {
        int g = c[0x624];
        if (DynKindIs(drive, 2) && !(g < 2)) g = 1;
        torque = Mul(torque, Ld(drive, 64 + 4 * g));
    }
    uint32_t axle[4] = {0, 0, 0, 0};
    for (int i = 0; i < n; ++i) axle[entry[20 + i]] = Add(axle[entry[20 + i]], Ld(c, 488 + 236 * i));
    if (drive[1] != 0) {
        const int a = drive[3], b = 1 - a;
        axle[b] = Mul(axle[b], Mul(Ld(drive, 144 + 4 * b), Ld(drive, 152 + 4 * a)));
    }
    int s6 = 0;
    uint32_t transfer = 0;   // f20
    switch (drive[0]) {
    case 2: s6 = 1; break;
    case 3: case 10: s6 = 2; break;
    case 4: case 5: case 6: case 8: case 9: {
        uint32_t f3 = 0;
        switch (drive[0]) {
        case 4: {
            const uint32_t k = Ld(drive, 4);
            if (FpuEq(k, kOne)) { f3 = kLocked; break; }
            if (FpuLt(0x3e4ccccc, Ld(c, 0x594))) break;
            f3 = kLocked;
            if (FpuLe(torque, 0)) break;
            if ((Ld(c, 0x624) & 0x00ff00ffu) == 0x10000u) break;
            f3 = Mul(k, torque);
            break;
        }
        case 5:
        case 6: {
            if (drive[0] == 5) {
                f3 = PhysViscousLock(c, spec, torque, axle[0], axle[1], mem.At(0x0062030au, 14));
            } else if (!FpuLt(0x3e4ccccc, Ld(c, 0x594))) {
                f3 = kLocked;
                if ((Ld(c, 0x624) & 0x00ff00ffu) != 0x10000u) {
                    uint32_t s = Sub(kOne, Mul(Abs(Ld(c, 0x56c)), Ld(drive, 4)));
                    if (FpuLt(s, 0)) s = 0;
                    if (FpuLt(s, 0x3f7d70a3u)) f3 = s;
                }
            }
            if (!FpuEq(f3, kLocked) && !FpuEq(f3, kOpen)) f3 = Mul(Mul(f3, torque), kHalf);
            break;
        }
        default:   // 8, 9
            f3 = Mul(Ld(drive, 4), torque);
            break;
        }
        uint8_t locked = c[0x627];
        if (locked != 0) {
            if (FpuEq(f3, kLocked)) {
                s6 = 3;
            } else if (FpuEq(f3, kOpen)) {
                c[0x627] = 0;
                locked = 0;
            } else {
                const int a = drive[3];
                const uint32_t d = Abs(Sub(Sub(axle[1 - a], axle[a]), torque));
                if (FpuLt(Abs(f3), d)) {
                    c[0x627] = 0;
                    locked = 0;
                } else {
                    s6 = 3;
                }
            }
        }
        if (locked == 0) {
            transfer = 0;
            if (!FpuEq(f3, kOpen)) {
                if (FpuEq(f3, kLocked)) transfer = Ld(drive, 8);
                else transfer = Abs(f3);
            }
            if (!FpuEq(transfer, 0)) s6 = 1;
        }
        if (s6 != 0) {
            for (int i = 0; i < n; ++i)
                if (entry[44 + i] != drive[3]) c[356 + 236 * i + 70] |= 4;
        }
        break;
    }
    default: break;
    }
    uint32_t engineDrag = 0;   // f21
    if (!DynKindIs(drive, 3) && c[0x626] == 1) {   // kind 3 skips the engine drag (0x0036df54)
        int g = c[0x624];
        if (DynKindIs(drive, 2) && !(g < 2)) g = 1;
        engineDrag = Mul(Ld(drive, 12), Ld(drive, 64 + 4 * g));
        if (c[0x624] == 0) engineDrag = FpuNeg(engineDrag);
        if (DynKindIs1or2(drive)) engineDrag = Mul(engineDrag, Ld(c, 0x61c));
    }
    if (s6 == 3) {
        const uint32_t old = Ld(c, 0x630);
        const uint32_t inertia = Add(Add(Ld(drive, 188), Ld(drive, 192)), engineDrag);
        St(c, 0x630, Add(old, Mul(Div(Add(Add(torque, axle[0]), axle[1]), inertia), dt)));
        uint32_t v = Ld(c, 0x630);
        if (PhysAnyBrake(c, entry)) {
            if (FpuLt(Mul(v, old), 0) || FpuEq(old, 0)) {
                St(c, 0x630, 0);
                v = 0;
            }
        }
        St(c, 0x634, v);
        St(c, 0x63c, Mul(torque, kHalf));
        St(c, 0x638, Mul(torque, kHalf));
        return !mem.missing();
    }
    if (s6 == 2) {
        const uint32_t inertia = Add(Add(Ld(drive, 188), Ld(drive, 192)), engineDrag);
        const uint32_t mean = Mul(Add(Ld(c, 0x630), Ld(c, 0x634)), kHalf);
        uint32_t centre = Add(mean, Mul(Div(Add(Add(torque, axle[0]), axle[1]), inertia), dt));
        if (PhysAnyBrake(c, entry)) {
            if (FpuLt(Mul(centre, mean), 0) || FpuEq(mean, 0)) centre = 0;
        }
        const uint32_t diff = Sub(Ld(c, 0x630), Ld(c, 0x634));
        uint32_t half = Mul(diff, kHalf);
        const uint32_t prev = half;
        half = Add(half, Mul(Mul(Sub(Sub(axle[0], axle[1]), Mul(Ld(drive, 4), diff)), Ld(drive, 196)), dt));
        if (FpuLt(Mul(prev, half), 0)) half = 0;
        const uint32_t q = Mul(torque, kHalf);
        St(c, 0x63c, q);
        St(c, 0x634, Sub(centre, half));
        St(c, 0x630, Add(centre, half));
        St(c, 0x638, q);
        return !mem.missing();
    }
    uint32_t inertia[2] = {0, 0};   // sp16 / sp20
    switch (drive[0]) {
    case 1:
        St(c, 0x638, torque);
        inertia[1] = 0;
        St(c, 0x63c, 0);
        inertia[0] = Add(Ld(drive, 188), engineDrag);
        break;
    case 2: {
        const uint32_t d = Sub(Ld(c, 0x630), Ld(c, 0x634));
        inertia[0] = Add(Ld(drive, 188), engineDrag);
        inertia[1] = Ld(drive, 192);
        const uint32_t r = Mul(Ld(drive, 4), d);
        St(c, 0x63c, r);
        St(c, 0x638, Sub(torque, r));
        break;
    }
    case 0: case 7:
        inertia[0] = 0;
        St(c, 0x63c, torque);
        St(c, 0x638, 0);
        inertia[1] = Add(Ld(drive, 192), engineDrag);
        break;
    case 4: case 5: case 6: case 8:
        inertia[0] = Ld(drive, 188);
        inertia[1] = Add(Ld(drive, 192), engineDrag);
        if (FpuLt(Ld(c, 0x634), Ld(c, 0x630))) {
            St(c, 0x63c, Add(torque, transfer));
            St(c, 0x638, FpuNeg(transfer));
        } else {
            St(c, 0x638, transfer);
            St(c, 0x63c, Sub(torque, transfer));
        }
        break;
    case 9:
        inertia[0] = Add(Ld(drive, 188), engineDrag);
        inertia[1] = Ld(drive, 192);
        if (FpuLt(Ld(c, 0x634), Ld(c, 0x630))) {
            St(c, 0x63c, transfer);
            St(c, 0x638, Sub(torque, transfer));
        } else {
            St(c, 0x638, Add(torque, transfer));
            St(c, 0x63c, FpuNeg(transfer));
        }
        break;
    default: break;
    }
    uint32_t split = 0;
    if (s6 == 1) split = Sub(Ld(c, 0x630), Ld(c, 0x634));
    for (int a = 0; a < axles; ++a) {
        const int wheel = entry[12 + a];
        const int k = entry[16 + a];
        if (drive[16 + k] == 0) continue;
        const int o = 0x630 + 4 * k;
        const uint32_t old = Ld(c, o);
        uint32_t step = 0;
        if (!FpuEq(inertia[k], 0)) step = Mul(Div(Add(Ld(c, 0x638 + 4 * k), axle[k]), inertia[k]), dt);
        const uint32_t v = Add(old, step);
        St(c, o, v);
        bool clamp = !FpuEq(Ld(c, 476 + 236 * wheel), 0);
        if (!clamp) {
            const int pair = entry[36 + wheel] == 127 ? wheel : entry[36 + wheel];
            clamp = !FpuEq(Ld(c, 476 + 236 * pair), 0);
        }
        if (clamp && (FpuLt(Mul(v, old), 0) || FpuEq(old, 0))) St(c, o, 0);
    }
    if (s6 == 1) {
        const uint32_t now = Sub(Ld(c, 0x630), Ld(c, 0x634));
        bool lock = false;
        if (FpuLt(0, split)) lock = FpuLe(now, 0);
        else if (FpuLt(split, 0)) lock = FpuLe(0, now);
        if (lock) {
            const int a = drive[3];
            St(c, 0x630 + 4 * (1 - a), Ld(c, 0x630 + 4 * a));
            const uint8_t kind = drive[0];
            if (static_cast<uint8_t>(kind - 4) < 3 || kind == 9) c[0x627] = 1;
        }
    }
    return !mem.missing();
}

void PhysLsdTransfer(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    const uint8_t* drive = spec + 564;
    if (drive[0] == 7) PhysFrontMotors(mem, car);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    for (int a = 0; a < entry[2]; ++a) {
        const int wheel = entry[12 + a], pair = entry[36 + wheel];
        if (pair == 127) continue;
        const int k = entry[16 + a];
        const uint8_t type = drive[16 + k];
        if (type < 6 || !(type < 8)) continue;
        const uint32_t v = Ld(c, 0x640);
        if (FpuLt(v, 0x4031c71bu) || FpuLt(0x4247ffffu, v)) continue;
        const uint32_t steer = Ld(c, 0x56c);
        uint32_t s = Mul(Abs(steer), 0x40747648u);
        if (FpuLt(kOne, s)) s = kOne;
        const uint32_t amount = Mul(s, Ld(spec, 584 + 4 * k));
        if (FpuEq(amount, 0)) continue;
        uint8_t* wa = c + 356 + 236 * wheel;
        uint8_t* wb = c + 356 + 236 * pair;
        uint32_t mean = Mul(Add(Ld(wa, 32), Ld(wb, 32)), kHalf);
        const uint32_t bias = Mul(mean, 0x3e000000u);
        if (FpuLt(0, steer)) mean = Add(mean, bias);
        else if (FpuLt(steer, 0)) mean = Sub(mean, bias);
        const uint32_t big = Mul(amount, 0x3f100000u), small = Mul(amount, 0x3ee00000u);
        const uint32_t rb = Ld(wb, 32);
        if (FpuLt(rb, mean)) {
            St(wb, 132, Add(Ld(wb, 132), small));
            St(wa, 132, Sub(Ld(wa, 132), big));
        } else if (FpuLt(mean, rb)) {
            St(wb, 132, Sub(Ld(wb, 132), big));
            St(wa, 132, Add(Ld(wa, 132), small));
        }
    }
}

bool PhysAxleCoupling(uint8_t* c, const uint8_t* spec, const uint8_t* entry) {
    const uint8_t* drive = spec + 564;
    const uint32_t dt = Ld(c, 0x54c);
    for (int a = 0; a < entry[2]; ++a)
        if (entry[8 + a] > 2 && drive[16 + entry[16 + a]] == 0) return false;
    for (int a = 0; a < entry[2]; ++a) {
        const int wheel = entry[12 + a];
        int pair = entry[36 + wheel];
        const int k = entry[16 + a];
        if (pair == 127) pair = wheel;
        uint8_t* wa = c + 356 + 236 * wheel;
        uint8_t* wb = c + 356 + 236 * pair;
        const uint32_t d = Sub(Ld(wa, 32), Ld(wb, 32));
        uint8_t type = drive[16 + k];
        if (type == 3 || type == 4) {
            const uint32_t bias = Ld(c, 0x638 + 4 * a);
            uint32_t lock = FpuLe(0, bias) ? Mul(bias, Ld(drive, 28 + 4 * k)) : Mul(Ld(drive, 36 + 4 * k), FpuNeg(bias));
            if (FpuLt(lock, Ld(drive, 20 + 4 * k))) lock = Ld(drive, 20 + 4 * k);
            bool apply = true;
            if (c[0x628 + a] != 0) {
                const uint32_t m = Sub(Ld(wa, 132), Ld(wb, 132));
                const uint32_t two = Add(lock, lock);
                if (FpuLt(two, m) || FpuLt(m, FpuNeg(two))) c[0x628 + a] = 0;
                else { type = 1; apply = false; }
            }
            if (apply) {
                if (FpuLt(0, d)) {
                    St(wa, 132, Sub(Ld(wa, 132), lock));
                    St(wb, 132, Add(Ld(wb, 132), lock));
                } else if (FpuLt(d, 0)) {
                    St(wa, 132, Add(Ld(wa, 132), lock));
                    St(wb, 132, Sub(Ld(wb, 132), lock));
                }
            }
        } else if (type == 5) {
            uint32_t s = Mul(d, d);
            if (FpuLt(Ld(drive, 20 + 4 * k), s)) s = Ld(drive, 20 + 4 * k);
            const uint32_t t = Mul(Ld(drive, 28 + 4 * k), s);
            if (FpuLt(0, d)) {
                St(wa, 132, Sub(Ld(wa, 132), t));
                St(wb, 132, Add(Ld(wb, 132), t));
            } else if (FpuLt(d, 0)) {
                St(wa, 132, Add(Ld(wa, 132), t));
                St(wb, 132, Sub(Ld(wb, 132), t));
            }
        }
        if (type == 0) {
            const uint8_t m = entry[8 + a];
            for (int j = 0; j < m; ++j) {
                const uint8_t* src = j == 0 ? wa : wb;
                uint8_t* w = c + 356 + 236 * (j == 0 ? wheel : pair);
                const uint32_t add = Mul(Mul(Ld(src, 132), Ld(drive, 180 + 4 * k)), dt);
                const uint32_t rim = Ld(w, 32);
                const uint32_t nv = Add(rim, add);
                uint32_t out = nv;
                if (!FpuEq(Ld(src, 120), 0)) {
                    if (FpuLt(0, rim)) out = FpuLt(nv, 0) ? 0 : nv;
                    else if (FpuLt(rim, 0)) out = FpuLt(0, nv) ? 0 : nv;
                    else out = 0;
                }
                St(w, 32, out);
            }
        } else if (type == 1) {
            uint32_t r = Ld(drive, 144 + 4 * k);
            if (drive[1] != 0) r = Ld(drive, 144 + 4 * drive[3]);
            const uint32_t v = Mul(r, Ld(c, 0x630 + 4 * a));
            St(wb, 32, v);
            St(wa, 32, v);
        } else {
            uint32_t h = Add(Mul(d, kHalf), Mul(Mul(Mul(Sub(Ld(wa, 132), Ld(wb, 132)), Ld(drive, 180 + 4 * k)), kHalf), dt));
            if (FpuLt(Mul(d, h), 0)) {
                if (static_cast<uint8_t>(type - 3) < 2) c[0x628 + a] = 1;
                h = 0;
            }
            uint32_t r = Ld(drive, 144 + 4 * k);
            if (drive[1] != 0) r = Ld(drive, 144 + 4 * drive[3]);
            const uint32_t v = Mul(r, Ld(c, 0x630 + 4 * a));
            St(wa, 32, Add(v, h));
            St(wb, 32, Sub(v, h));
        }
    }
    return true;
}

} // namespace gt4::game
