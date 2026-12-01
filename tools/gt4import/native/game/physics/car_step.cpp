#include "game/physics/car_step.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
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

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kSixtieth = 0x3c888888u, kTwoPi = 0x40c90fdau;
constexpr uint32_t kYawK = 0x42f00000u, kYawC = 0x41700000u;   // 120, 15: rodata 0x0069f4c8 / 0x0069f4d0
} // namespace

uint32_t CarRecord48(const GuestBytes& mem, uint32_t car) {
    return mem.U32(car + 4) + 48u * mem.U8(car + 0x544) + 0xcab8u;
}

uint32_t CarRecord16(const GuestBytes& mem, uint32_t car) {
    return mem.U32(car + 4) + 16u * mem.U8(car + 0x544) + 0xca58u;
}

uint32_t PhysAngleBlend(const uint8_t* car, int which, uint32_t t) {
    static constexpr int kA[4] = {0x8bc, 0x8c0, 0x8c8, 0x8cc}, kB[4] = {0x66c, 0x670, 0x678, 0x67c};
    const uint32_t w = Add(t, Ld(car, 0x554));
    const uint32_t r = Sub(kOne, w);
    return Add(Mul(Ld(car, kA[which]), w), Mul(Ld(car, kB[which]), r));
}

void PhysViewSpring(const uint8_t* car, uint8_t* rec, const uint8_t* g, int axis, uint8_t flag) {
    if (flag == 0) return;
    const uint8_t* k = g + 16 * axis;
    const int vel = axis == 0 ? 20 : 40, pos = vel + 4;
    const uint32_t a = PhysAngleBlend(car, axis, 0), b = PhysAngleBlend(car, axis + 2, 0);
    uint32_t d = Sub(a, b);
    const uint32_t lim = Ld(k, 0);
    if (FpuLt(lim, d)) d = lim;
    else if (FpuLt(d, FpuNeg(lim))) d = FpuNeg(lim);
    const uint32_t p = Ld(rec, pos), v = Ld(rec, vel);
    const uint32_t target = Sub(Mul(d, Ld(k, 4)), p);
    const uint32_t accel = Mul(Sub(Mul(Ld(k, 8), target), Mul(Ld(k, 12), v)), kSixtieth);
    const uint32_t nv = Add(v, accel);
    St(rec, vel, nv);
    St(rec, pos, Add(p, Mul(nv, kSixtieth)));
}

void PhysViewLag(uint8_t* car, uint8_t* rec) {
    {
        const uint32_t d = GeoAngleDiffRadians(Ld(car, 0x674), Ld(rec, 0));
        const uint32_t v = Ld(rec, 4);
        const uint32_t a = Sub(Mul(d, kYawK), Mul(v, kYawC));
        const uint32_t avg = Add(Ld(rec, 8), a);
        St(rec, 8, a);
        const uint32_t nv = Add(v, Mul(Mul(avg, kHalf), kSixtieth));
        St(rec, 4, nv);
        St(rec, 0, Add(Ld(rec, 0), Mul(nv, kSixtieth)));
        St(rec, 0, GeoWrapRadians(Ld(rec, 0)));
        St(car, 0x700, GeoAngleDiffRadians(Ld(car, 0x674), Ld(rec, 0)));
    }
    {
        const uint32_t d = GeoAngleDiffRadians(Ld(car, 0x66c), Ld(rec, 12));
        const uint32_t v = Ld(rec, 16);
        const uint32_t a = Mul(Sub(Mul(d, 0x41a00000u), Mul(v, 0x41200000u)), kSixtieth);
        const uint32_t nv = Add(v, a);
        St(rec, 16, nv);
        St(rec, 12, Add(Ld(rec, 12), Mul(nv, kSixtieth)));
        St(rec, 12, GeoWrapRadians(Ld(rec, 12)));
        St(car, 0x704, GeoAngleDiffRadians(Ld(car, 0x66c), Ld(rec, 12)));
    }
}

bool PhysPoseHistory(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, const uint8_t* g) {
    const uint32_t dt = Ld(car, 0x54c);
    {
        const uint32_t yaw = Ld(car, 0x674);
        if (FpuLe(kTwoPi, yaw)) {
            St(car, 0x674, Sub(yaw, kTwoPi));
            St(car, 0x8c4, Sub(Ld(car, 0x8c4), kTwoPi));
        } else if (FpuLe(yaw, FpuNeg(kTwoPi))) {
            St(car, 0x674, Add(yaw, kTwoPi));
            St(car, 0x8c4, Add(Ld(car, 0x8c4), kTwoPi));
        }
    }
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        uint32_t step = Mul(Mul(Ld(w, 32), Ld(spec, 716 + 4 * entry[20 + i])), dt);
        if (car[0x5c0] != 0) step = 0;
        uint32_t a = Add(Ld(w, 36), step);
        const int counter = 0x910 + 4 * i;
        if (FpuLe(kTwoPi, a)) {
            uint32_t c = Ld(car, counter);
            bool again;
            int steps = 0;
            do {
                a = Sub(a, kTwoPi);
                again = FpuLe(kTwoPi, a);
                c = Sub(c, kTwoPi);
                if (++steps > 4096) return false;
            } while (again);
            St(car, counter, c);
        }
        if (FpuLe(a, FpuNeg(kTwoPi))) {
            uint32_t c = Ld(car, counter);
            bool again;
            int steps = 0;
            do {
                a = Add(a, kTwoPi);
                again = FpuLe(a, FpuNeg(kTwoPi));
                c = Add(c, kTwoPi);
                if (++steps > 4096) return false;
            } while (again);
            St(car, counter, c);
        }
        St(w, 36, a);
    }
    const uint32_t lift = Ld(spec, 80);
    for (int k = 0; k < 3; ++k) St(car, 0x8a4 + 4 * k, Ld(car, 0x888 + 4 * k));
    St(car, 0x888, Sub(Ld(car, 0x104), Mul(lift, Ld(car, 0x110))));
    St(car, 0x88c, Sub(Ld(car, 0x10c), Mul(lift, Ld(car, 0x118))));
    St(car, 0x890, FpuNeg(Sub(Ld(car, 0x108), Mul(lift, Ld(car, 0x114)))));
    if (entry[0] == 1 || spec[50] == 6) {   // 0x0035a080
        const uint32_t h = Sub(Sub(Ld(spec, 712), Ld(table, 16)), Ld(spec, 60));
        St(car, 0x888, Add(Ld(car, 0x888), Mul(h, Ld(car, 0x128))));
        St(car, 0x88c, Add(Ld(car, 0x88c), Mul(h, Ld(car, 0x130))));
        St(car, 0x890, Add(Ld(car, 0x890), Mul(h, Ld(car, 0x12c))));
    }
    for (int k = 0; k < 3; ++k) St(car, 0x8b0 + 4 * k, Ld(car, 0x894 + 4 * k));
    const uint32_t share = Ld(car, 0x8a0);
    St(car, 0x894, Sub(Ld(car, 0x134), Mul(lift, Ld(car, 0x140))));
    St(car, 0x898, Sub(Ld(car, 0x13c), Mul(lift, Ld(car, 0x148))));
    St(car, 0x990, share);
    St(car, 0x89c, FpuNeg(Sub(Ld(car, 0x138), Mul(lift, Ld(car, 0x144)))));
    uint32_t s;
    if (entry[0] == 1) {
        s = Sub(kHalf, Mul(Ld(car, 0x760), kHalf));
    } else {
        s = Sub(kHalf, Mul(Div(Ld(car, 0x56c), Ld(spec, 84)), kHalf));
    }
    if (FpuLt(s, 0)) s = 0;
    else if (FpuLt(kOne, s)) s = kOne;
    St(car, 0x8a0, s);
    {
        const uint32_t k = Ld(g, 0);
        St(car, 0x780, Add(Mul(Ld(car, 0x598), k), Mul(Ld(car, 0x780), Sub(kOne, k))));
    }
    {
        const uint32_t k = Ld(g, 4);
        St(car, 0x784, Add(Mul(Ld(car, 0x590), k), Mul(Ld(car, 0x784), Sub(kOne, k))));
    }
    return true;
}

void PhysRumble(const uint8_t* car, const uint8_t* entry, uint8_t* rec) {
    if (static_cast<uint8_t>(car[0x56a] - 1) < 2 || car[0x56b] != 0) {
        rec[1] = 0;
        rec[0] = 0;
        return;
    }
    const int n = entry[1];
    uint32_t slip = 0, load = 0, sq = 0;
    int count = 0;
    for (int i = 0; i < n; ++i) {
        if (static_cast<int8_t>(entry[60 + i]) <= 0) continue;
        const uint8_t* w = car + 356 + 236 * i;
        ++count;
        load = Add(load, Ld(w, 116));
        slip = Add(slip, Ld(w, 112));
        sq = Add(sq, Mul(Ld(w, 56), Ld(w, 56)));
    }
    if (count != 0) slip = Mul(slip, Add(Div(sq, FpuCvtSW(static_cast<uint32_t>(count))), 0x3dccccccu));
    if (FpuLt(slip, 0)) slip = FpuNeg(slip);
    constexpr uint32_t kCap = 0x3eaa7ef9u, kLoadScale = 0x46991fffu;
    slip = Mul(slip, 0x3a2a7ef9u);
    if (FpuLt(kCap, slip)) slip = kCap;
    load = Div(load, kLoadScale);
    load = Mul(load, load);
    if (FpuLt(kCap, load)) load = kCap;
    uint32_t floor = 0;
    const uint32_t shake = Ld(car, 0x714);
    const uint32_t base = Add(slip, load);
    if (FpuLt(0x3c23d70au, shake)) floor = Add(Mul(shake, 0x41000000u), 0x3e800000u);
    uint32_t spin = 0, bump = 0;
    for (int i = 0; i < n; ++i) {
        if (car[0x5c0] != 0) continue;
        const uint8_t* w = car + 356 + 236 * i;
        const uint32_t drive = Ld(w, 160);
        if (FpuLt(0, drive)) {
            const uint32_t r = Div(drive, kLoadScale);
            spin = Add(spin, FpuLt(kOne, r) ? kOne : r);
        }
        if (static_cast<int8_t>(entry[60 + i]) <= 0) continue;
        const uint8_t cls = w[137];
        if (cls != 1 && cls != 10 && cls != 11 && cls != 21) continue;
        uint32_t r = Mul(Div(Ld(w, 72), 0x4537bfffu), Mul(Ld(car, 0x640), 0x3c800000u));
        if (FpuLt(r, 0)) r = FpuNeg(r);
        bump = Add(bump, FpuLt(0x3e800000u, r) ? 0x3e800000u : r);
    }
    uint32_t level = Add(spin, bump);
    if (FpuLt(level, base)) level = base;
    if (FpuLt(level, floor)) level = floor;
    int32_t v = static_cast<int32_t>(FpuCvtWS(Mul(level, 0x43800000u)));
    if (!(v < 128)) v = 127;
    rec[1] = static_cast<uint8_t>(v);
}

void PhysDistanceCounterD(uint8_t* p, uint32_t d) {
    if (p[20] != 0) return;
    const uint32_t v = Add(Ld(p, 12), d);
    St(p, 12, v);
    if (FpuLt(0x3f4ccccc, v)) St(p, 12, 0x3f4ccccc);
}

} // namespace gt4::game
