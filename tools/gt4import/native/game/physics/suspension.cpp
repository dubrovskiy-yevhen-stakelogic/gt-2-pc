#include "game/physics/suspension.h"

#include "ee/fpu.h"
#include "game/course/line_set.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/race/dynamics.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kHalf = 0x3f000000u, kOne = 0x3f800000u, kG = 0x411ccccc;   // 9.8
constexpr uint32_t kQuarterPi = 0x3f490fd9u, kHalfPi = 0x3fc90fdau, kFourPi = 0x41490fdau;

// Wheel load term used by 0x0036b0c8: w[+0xa0] unless w[+0x48] == 0.
uint32_t WheelLoad(const uint8_t* car, int i) {
    const uint8_t* w = car + 356 + 236 * i;
    return FpuEq(Ld(w, 72), 0) ? 0 : Ld(w, 160);
}

uint32_t Clamp(uint32_t v, uint32_t limit) {
    if (FpuLt(limit, v)) return limit;
    if (FpuLt(v, FpuNeg(limit))) return FpuNeg(limit);
    return v;
}
} // namespace

uint32_t PhysHoldRamp(int64_t n, uint32_t* mode, uint32_t x) {
    if (!(n < 720)) { *mode = 0; return 0; }
    if (!(n < 660)) {
        *mode = 1;
        return Div(Mul(x, FpuCvtSW(static_cast<uint32_t>(720 - n))), 0x42700000u);
    }
    if (!(n < 60)) { *mode = 2; return x; }
    *mode = 0;
    return 0;
}

uint64_t PhysHoldLift(uint8_t* car, const uint8_t* spec, uint32_t* flag, uint32_t x) {
    uint32_t mode = 0;
    const int64_t n = raw::Ld16(car, 0x5be);
    const uint32_t front = PhysHoldRamp(n, &mode, x);
    const uint32_t rear = PhysHoldRamp(n + 15, &mode, x);
    *flag = mode == 0 ? 0 : 1;
    const uint32_t fz = Ld(car, 0x118), ground = Ld(car, 0x13c), height = Ld(car, 0x10c);
    const uint32_t f1 = Mul(fz, Ld(spec, 16));
    const uint32_t lo1 = Add(ground, front), lo2 = Add(ground, rear);
    const uint32_t f0 = Mul(fz, Ld(spec, 20));
    uint32_t a = Add(height, f1), b = Sub(height, f0);
    bool lifted = false;
    if (FpuLt(a, lo1)) { a = lo1; lifted = true; }
    if (FpuLt(b, lo2)) { b = lo2; lifted = true; }
    if (!lifted) return 0;
    if (*flag == 2) {
        St(car, 0x66c, 0);
        St(car, 0x65c, 0);
        St(car, 0x10c, Add(ground, x));
    } else {
        const uint32_t y = Sub(a, b);
        St(car, 0x10c, Add(Mul(a, Ld(spec, 36)), Mul(b, Ld(spec, 32))));
        const uint32_t pitch = LibmAtan2(y, Ld(spec, 24));
        const uint32_t dz = Sub(Ld(car, 0x10c), height);
        St(car, 0x66c, pitch);
        St(car, 0x65c, Mul(dz, Ld(car, 0x550)));
    }
    St(car, 0x670, 0);
    St(car, 0x650, 0);
    St(car, 0x688, 0);
    St(car, 0x684, 0);
    return 1;
}

uint32_t PhysPitLineHeading(const GuestWords& mem, uint32_t lineSet, int64_t index) {
    return CoursePitLineHeading(mem, lineSet, static_cast<int32_t>(index));
}

uint64_t PhysHoldPlacement(uint8_t* car, const uint8_t* spec, const GuestWords& mem) {
    const uint32_t dt = Ld(car, 0x54c);
    if (raw::Ld16(car, 0x5be) == 0) return 0;
    uint32_t flag = 0;
    const uint32_t x = Sub(0x3eeb851du, Sub(Ld(spec, 788), Ld(spec, 844)));
    if (PhysHoldLift(car, spec, &flag, x) == 0) return 0;
    const uint32_t heading = PhysPitLineHeading(mem, Ld(car, 4) + 0xda50u, static_cast<int8_t>(car[0x5bb]));
    const uint32_t d = GeoAngleDiffRadians(heading, Ld(car, 0x674));
    if (!FpuEq(d, 0)) {
        const uint32_t step = Mul(dt, 0x3f060a90u);
        if (FpuLt(step, d)) St(car, 0x674, Add(Ld(car, 0x674), step));
        else if (FpuLt(d, FpuNeg(step))) St(car, 0x674, Sub(Ld(car, 0x674), step));
        else St(car, 0x674, heading);
    }
    DynEulerToRows(car + 0x110, car + 0x11c, car + 0x128, Ld(car, 0x66c), Ld(car, 0x670), Ld(car, 0x674));
    return 1;
}

void PhysWheelForceMoments(const uint8_t* car, const uint8_t* spec, const uint8_t* entry, uint32_t* a, uint32_t* b) {
    uint32_t sumA = 0, sumB = 0;
    for (int i = 0; i < entry[1]; ++i) {
        const uint8_t* w = car + 356 + 236 * i;
        const int k = entry[20 + i], j = entry[44 + i];
        const uint32_t c = LibmCos(Ld(w, 0));
        const uint32_t f = Mul(Mul(c, Add(Ld(w, 112), Ld(w, 116))), Ld(spec, 708 + 4 * k));
        sumA = Add(sumA, Mul(f, Ld(spec, 300 + 4 * j)));
        const int8_t side = static_cast<int8_t>(entry[60 + i]);
        if (side > 0) sumB = Add(sumB, Div(f, Ld(spec, 16 + 4 * j)));
        else if (side < 0) sumB = Sub(sumB, Div(f, Ld(spec, 16 + 4 * j)));
    }
    *a = sumA;
    *b = sumB;
}

bool PhysSuspension(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* g, uint8_t flag,
                    const GuestWords& mem) {
    const int n = entry[1];
    if (n > 4) return false;
    for (int i = 0; i < n; ++i)
        if (entry[20 + i] > 3) return false;
    if (entry[0] == 1 && n < 2) return false;

    const uint32_t dt = Ld(car, 0x54c);
    uint32_t momentA, momentB;
    PhysWheelForceMoments(car, spec, entry, &momentA, &momentB);
    if (PhysHoldPlacement(car, spec, mem) != 0) return true;

    uint32_t acc[4] = {};
    for (int i = 0; i < n; ++i) acc[entry[20 + i]] = Add(acc[entry[20 + i]], Ld(car, 0x524 + 4 * i));
    for (int i = 0; i < n; ++i) acc[entry[20 + i]] = Add(acc[entry[20 + i]], WheelLoad(car, i));
    {
        const uint32_t m = Add(Sub(Mul(acc[0], Ld(spec, 284)), Mul(acc[1], Ld(spec, 288))), momentA);
        uint32_t rate = Clamp(Add(Ld(car, 0x684), Mul(m, dt)), kHalfPi);
        const uint32_t angle = Add(Ld(car, 0x66c), Mul(rate, dt));
        St(car, 0x66c, angle);
        if (FpuLt(angle, FpuNeg(kQuarterPi))) { St(car, 0x66c, FpuNeg(kQuarterPi)); rate = 0; }
        else if (FpuLt(kQuarterPi, angle)) { St(car, 0x66c, kQuarterPi); rate = 0; }
        St(car, 0x684, rate);
    }
    acc[0] = acc[1] = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i) {
            const uint32_t v = pass == 0 ? Ld(car, 0x524 + 4 * i) : WheelLoad(car, i);
            const uint8_t mode = entry[28 + i];
            uint32_t& s = acc[entry[20 + i]];
            if (mode == 0) s = Add(s, v);
            else if (mode == 1) s = Sub(s, v);
        }
    if (entry[0] == 1) {
        const uint32_t g25 = Ld(g, 4);   // 0x00620770
        uint32_t lean = Mul(FpuNeg(Ld(car, 0x760)), Ld(g, 0));
        if (FpuLt(0, g25)) {
            const uint32_t roll = Ld(car, 0x670);
            uint32_t f21 = Mul(Ld(spec, 724), kHalf);
            const uint32_t t = LibmTan(roll);
            const uint32_t s = LibmSin(roll);
            uint32_t f20 = Mul(g25, s);
            const uint32_t c = LibmCos(roll);
            f21 = Mul(f21, t);
            const uint32_t x = Mul(g25, c);
            f20 = Sub(f20, f21);
            const uint32_t a = LibmAtan2(f20, x);
            const uint32_t c2 = LibmCos(roll);
            f21 = Mul(g25, c2);
            const uint32_t ca = LibmCos(a);
            f20 = Mul(Ld(car, 0x5d8), kG);
            f21 = Div(f21, ca);
            const uint32_t sa = LibmSin(a);
            f20 = Mul(Mul(f20, sa), f21);
            lean = Add(lean, f20);
        }
        lean = Sub(lean, Mul(Ld(car, 0x6bc), Ld(g, 8)));
        uint32_t steer[4] = {};
        for (int i = 0; i < n; ++i) {
            const uint8_t* w = car + 356 + 236 * i;
            steer[i] = Div(Ld(w, 32), Ld(spec, 708 + 4 * entry[20 + i]));
            steer[i] = Mul(steer[i], LibmCos(Ld(w, 0)));
        }
        const uint32_t f2 = Mul(Mul(Ld(g, 12), steer[0]), Ld(car, 0x584));
        const uint32_t f3 = Mul(Mul(Ld(g, 16), steer[0]), Ld(car, 0x680));
        const uint32_t f0 = Mul(Mul(Ld(g, 20), steer[1]), Ld(car, 0x680));
        lean = Add(Add(Add(lean, f2), f3), f0);
        acc[1] = Add(acc[1], lean);
        acc[0] = Add(acc[0], lean);
    }
    {
        const uint32_t m = Add(Mul(acc[0], Ld(spec, 292)), Mul(acc[1], Ld(spec, 296)));
        uint32_t rate = Clamp(Add(Ld(car, 0x688), Mul(m, dt)), kFourPi);
        const uint32_t angle = Add(Ld(car, 0x670), Mul(rate, dt));
        St(car, 0x670, angle);
        if (FpuLt(angle, FpuNeg(kQuarterPi))) { St(car, 0x670, FpuNeg(kQuarterPi)); rate = 0; }
        else if (FpuLt(kQuarterPi, angle)) { St(car, 0x670, kQuarterPi); rate = 0; }
        St(car, 0x688, rate);
    }
    DynEulerToRows(car + 0x110, car + 0x11c, car + 0x128, Ld(car, 0x66c), Ld(car, 0x670), Ld(car, 0x674));

    const uint8_t mode = flag != 0 ? flag : (entry[0] == 1 ? 1 : 0);
    if (mode == 0) {
        uint32_t f3 = 0;
        for (int i = 0; i < n; ++i) f3 = Add(f3, Ld(car, 0x524 + 4 * i));
        for (int i = 0; i < n; ++i) f3 = Add(f3, WheelLoad(car, i));
        f3 = Div(Add(f3, momentB), Ld(car, 0x5dc));
        St(car, 0x65c, Sub(f3, Mul(Ld(car, 0x130), kG)));
        f3 = Mul(f3, dt);
        for (int k = 0; k < 3; ++k) St(car, 0x648 + 4 * k, Add(Ld(car, 0x648 + 4 * k), Mul(Ld(car, 0x128 + 4 * k), f3)));
        St(car, 0x650, Sub(Ld(car, 0x650), Mul(dt, kG)));
        return true;
    }
    uint32_t v[3] = {0, 0, 0};
    for (int i = 0; i < n; ++i) {
        uint32_t dir[3];
        if (mode == 2) {
            const uint8_t* p = car + 0x7b8 + 52 * i;
            dir[0] = Ld(p, 28);
            dir[1] = FpuNeg(Ld(p, 36));
            dir[2] = Ld(p, 32);
        } else {
            for (int k = 0; k < 3; ++k) dir[k] = Ld(car, 0x158 + 4 * k);
        }
        uint32_t dot = 0;
        for (int k = 0; k < 3; ++k) dot = Add(dot, Mul(dir[k], Ld(car, 0x128 + 4 * k)));
        uint32_t depth = Sub(Ld(car, 356 + 236 * i + 72), Ld(spec, 836 + 88 * entry[20 + i]));
        if (FpuLt(depth, 0)) depth = 0;
        dot = Mul(dot, depth);
        for (int k = 0; k < 3; ++k) v[k] = Add(v[k], Mul(dot, dir[k]));
    }
    uint32_t f4 = Sub(momentB, Add(Ld(car, 0x6ac), Ld(car, 0x6b0)));
    if (spec[4215] == 7) {
        uint32_t h = Sub(Ld(car, 0x10c), Ld(car, 0x13c));
        h = Sub(h, Add(Ld(spec, 60), 0x3dccccccu));
        const uint32_t f5 = Ld(spec, 4228);
        if (FpuLe(h, 0)) f4 = Sub(f4, f5);
        else if (!FpuLt(0x3dccccccu, h)) f4 = Sub(f4, Mul(f5, Sub(kOne, Mul(h, 0x41200000u))));
    }
    for (int k = 0; k < 3; ++k) v[k] = Add(v[k], Mul(f4, Ld(car, 0x128 + 4 * k)));
    const uint32_t mass = Ld(car, 0x5dc);
    for (int k = 0; k < 3; ++k) v[k] = Div(v[k], mass);
    v[2] = Sub(v[2], kG);
    uint32_t accel = 0;
    for (int k = 0; k < 3; ++k) {
        const uint32_t vel = Add(Ld(car, 0x648 + 4 * k), Mul(v[k], dt));
        accel = Add(accel, Mul(v[k], Ld(car, 0x128 + 4 * k)));
        St(car, 0x648 + 4 * k, vel);
    }
    St(car, 0x65c, accel);
    return true;
}

} // namespace gt4::game
