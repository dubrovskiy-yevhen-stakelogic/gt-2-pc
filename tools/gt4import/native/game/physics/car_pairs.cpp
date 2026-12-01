#include "game/physics/car_pairs.h"

#include <cstring>

#include "ee/fpu.h"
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

constexpr uint32_t kHalf = 0x3f000000u, kFive = 0x40a00000u, kTwenty = 0x41a00000u;

inline void Mark2(uint8_t* b, int k) {
    if (static_cast<int8_t>(b[k]) < 2) b[k] = 2;
}
inline void Mark1(uint8_t* b, int k) {
    if (static_cast<int8_t>(b[k]) <= 0) b[k] = 1;
}
} // namespace

uint64_t PhysCarOutOfContact(const uint8_t* car) {
    if (car[0x545] != 0) return 1;
    return car[0x30] == 4 ? 1 : 0;
}

uint64_t PhysCarPairTest(uint8_t* out, const uint8_t* a, const uint8_t* specA, const uint8_t* b, const uint8_t* specB) {
    if (PhysCarOutOfContact(a) || PhysCarOutOfContact(b)) return 0;
    if ((a[0x5b5] & 0x10) != (b[0x5b5] & 0x10)) return 0;
    uint32_t d[3];
    for (int k = 0; k < 3; ++k) d[k] = Sub(Ld(b, 0x104 + 4 * k), Ld(a, 0x104 + 4 * k));
    const uint32_t dist = FpuSqrt(Add(Add(Mul(d[0], d[0]), Mul(d[1], d[1])), Mul(d[2], d[2])), nullptr);
    St(out, 16, dist);
    if (FpuLt(0x42c80000u, dist)) return 0;
    if (FpuLt(d[2], FpuNeg(Add(Ld(specB, 12), 0x40a00000u)))) return 0;
    if (FpuLt(Add(Ld(specA, 12), 0x40a00000u), d[2])) return 0;
    St(out, 0, 0);
    St(out, 12, 0);
    St(out, 8, 0);
    St(out, 4, 0);
    for (int k = 0; k < 3; ++k) {
        St(out, 0, Add(Ld(out, 0), Mul(Ld(a, 0x110 + 4 * k), d[k])));
        St(out, 4, Add(Ld(out, 4), Mul(Ld(a, 0x11c + 4 * k), d[k])));
        St(out, 8, Sub(Ld(out, 8), Mul(Ld(b, 0x110 + 4 * k), d[k])));
        St(out, 12, Sub(Ld(out, 12), Mul(Ld(b, 0x11c + 4 * k), d[k])));
    }
    return 1;
}

uint64_t PhysCarPairZone(uint32_t dist, uint32_t f13, uint32_t f14, uint32_t f15, uint32_t f16, uint32_t f17) {
    constexpr uint32_t kFour = 0x40800000u;
    if (FpuLt(0x42480000u, dist)) return 0;
    uint64_t v;
    const uint32_t n16 = FpuNeg(f16);
    if (FpuLt(Mul(f15, kFour), f13)) v = 6;
    else if (FpuLt(f15, f13)) v = 5;
    else if (FpuLt(0, f13)) v = 4;
    else if (FpuLe(n16, f13)) v = 3;
    else if (FpuLe(Mul(n16, kFour), f13)) v = 2;
    else v = 1;
    const uint32_t n17 = FpuNeg(f17);
    if (FpuLt(f14, Mul(n17, kFour))) return v | 0x10;
    if (FpuLt(f14, n17)) return v | 0x20;
    if (FpuLt(f14, Mul(n17, kHalf))) return v | 0x30;
    if (FpuLe(f14, Mul(f17, kHalf))) return v | 0x40;
    if (FpuLe(f14, f17)) return v | 0x50;
    if (FpuLe(f14, Mul(f17, kFour))) return v | 0x60;
    return v | 0x70;
}

uint32_t PhysCarPairOverlap(const uint8_t* car, const uint8_t* spec, uint32_t x, uint32_t y) {
    const uint32_t v = Ld(car, 0x640), half = Ld(spec, 8);
    if (!FpuLt(0x41de38e2u, v)) return 0;
    const uint32_t reach = Add(v, Mul(v, 0x3f000000u));
    if (!FpuLt(x, 0)) return 0;
    if (!FpuLt(FpuNeg(reach), x)) return 0;
    if (!FpuLt(FpuNeg(half), y)) return 0;
    if (!FpuLt(y, half)) return 0;
    return FpuDiv(Add(reach, x), reach, nullptr);
}

void AiSensorReset(uint8_t* b) {
    St(b, 68, 0);
    for (int k = 79; k >= 72; --k) b[k] = 0;
    b[83] = 0xff;
    St(b, 100, 0xc47a0000u);
    St(b, 96, 0x447a0000u);
    St(b, 88, 0x447a0000u);
    St(b, 92, 0x447a0000u);
}

void AiSensorUpdate(uint8_t* b, uint32_t dist, uint32_t x, uint32_t y, uint32_t a, uint32_t bw, uint32_t h) {
    if (FpuLt(kTwenty, dist)) return;
    const uint32_t wide = Add(h, 0x40400000u);
    if (FpuLt(y, FpuNeg(wide))) return;
    if (FpuLt(wide, y)) return;
    constexpr uint32_t k09 = 0x3f666666u;
    if (FpuLt(Mul(a, k09), x)) {
        // Ahead of the front.
        const uint32_t side = Mul(h, 0x3f400000u);
        const uint32_t ax = Sub(x, a);
        if (FpuLt(y, FpuNeg(side))) {
            if (FpuLt(ax, kFive)) Mark2(b, 73);
            else if (FpuLt(ax, kTwenty)) Mark1(b, 73);
            return;
        }
        if (FpuLt(side, y)) {
            if (FpuLt(ax, kFive)) Mark2(b, 74);
            else if (FpuLt(ax, kTwenty)) Mark1(b, 74);
            return;
        }
        if (FpuLt(ax, kTwenty)) Mark2(b, 72);
        if (FpuLt(y, FpuNeg(Mul(h, kHalf)))) {
            if (FpuLt(ax, kFive)) Mark2(b, 73);
            else if (FpuLt(ax, kTwenty)) Mark1(b, 73);
        }
        if (!FpuLt(Mul(h, kHalf), y)) return;
        if (FpuLt(ax, kFive)) Mark2(b, 74);
        else if (FpuLt(ax, kTwenty)) Mark1(b, 74);
        return;
    }
    if (FpuLt(x, FpuNeg(Mul(bw, k09)))) {
        // Behind the rear.
        if (FpuLt(y, FpuNeg(h))) {
            Mark2(b, 77);
            return;
        }
        if (FpuLt(h, y)) {
            Mark2(b, 78);
            return;
        }
        Mark2(b, 79);
        if (FpuLt(0, y)) Mark1(b, 78);
        else Mark1(b, 77);
        return;
    }
    // Alongside.
    if (FpuLt(y, 0)) {
        const uint32_t gap = Sub(FpuNeg(y), h);
        if (FpuLt(gap, Ld(b, 88))) St(b, 88, gap);
        Mark2(b, 75);
        if (FpuLt(Mul(a, kHalf), x)) Mark1(b, 73);
        else if (FpuLt(x, FpuNeg(Mul(bw, kHalf)))) Mark1(b, 77);
        return;
    }
    const uint32_t gap = Sub(y, h);
    if (FpuLt(gap, Ld(b, 92))) St(b, 92, gap);
    Mark2(b, 76);
    if (FpuLt(Mul(a, kHalf), x)) Mark1(b, 74);
    else if (FpuLt(x, FpuNeg(Mul(bw, kHalf)))) Mark1(b, 78);
}

void AiTargetClear(uint8_t* car, const uint8_t* other) {
    if (static_cast<int32_t>(static_cast<int8_t>(car[101])) == static_cast<int32_t>(other[0x544])) car[101] = 0xff;
}

void AiTargetCandidate(uint8_t* car, const uint8_t* other, uint32_t gap, uint32_t closing) {
    const uint8_t id = other[0x544];
    bool take;
    if (FpuLt(0, closing)) {
        const uint32_t best = Ld(car, 120);
        if (FpuLe(best, 0)) take = true;
        else take = FpuLt(Div(gap, closing), Div(Ld(car, 116), best));
    } else {
        if (FpuLt(0, Ld(car, 120))) return;
        take = FpuLt(gap, Ld(car, 116));
    }
    if (!take) return;
    St(car, 116, gap);
    St(car, 120, closing);
    car[103] = id;
}

void AiTargetSelect(uint8_t* car, const uint8_t* other, uint32_t gap, uint32_t closing) {
    AiTargetCandidate(car, other, gap, closing);
    uint8_t* b = car + 20;
    const uint8_t id = other[0x544];
    uint32_t urge = 0;
    int32_t follow = -1;
    const auto same = [&]() { return static_cast<int32_t>(static_cast<int8_t>(b[81])) == static_cast<int32_t>(id); };
    bool following = same();
    if (following && FpuLt(0x40c00000u, gap)) {
        AiTargetClear(car, other);
        following = same();
    }
    if (!following && FpuLt(0, closing) && FpuLt(gap, kFive)) {
        urge = 0x40000000u;
        follow = id;
    } else if (FpuLt(0x40b1c71bu, closing)) {
        urge = 0x3f800000u;
    } else if (FpuLt(0x3ce38e37u, closing)) {
        if (FpuLt(Div(gap, closing), kFive)) urge = kHalf;
    }
    if (FpuEq(urge, 0)) {
        if (FpuLt(gap, kHalf)) urge = 0x3d4cccccu;
        else if (FpuLt(gap, 0x40800000u)) urge = 0x3dccccccu;
    }
    if (!FpuLt(Ld(b, 68), urge)) return;
    if (follow == -1) {
        St(b, 68, urge);
        return;
    }
    b[81] = static_cast<uint8_t>(follow);
    St(b, 68, 0x3f800000u);
}

uint64_t PhysCarPairGap(const GuestBytes& mem, uint32_t a, uint32_t b, uint32_t* gap, uint32_t* closing, uint32_t y) {
    const uint8_t* ca = mem.At(a, 0x10a0);
    const uint8_t* cb = mem.At(b, 0x10a0);
    const uint8_t* sa = mem.At(Ld(ca, 0x10), 16);
    const uint8_t* sb = mem.At(Ld(cb, 0x10), 16);
    const uint32_t halfA = Ld(sa, 8), lenA = Ld(sa, 0), halfB = Ld(sb, 8), lenB = Ld(sb, 4);
    *gap = 0;
    *closing = 0;
    // 0x0034c230 -> 0x00395400: course length = [[[conductor + 0xcbd8] + 4] + 220] + 20.
    const uint32_t course = mem.U32(Ld(ca, 4) + 0xcbd8u);
    const uint32_t length = mem.U32(mem.U32(mem.U32(course + 4) + 220) + 20);
    const uint32_t da = Ld(ca, 0x5a8), db = Ld(cb, 0x5a8);
    uint32_t d;
    if (FpuLt(Mul(length, 0x3f400000u), da) && FpuLt(db, Mul(length, 0x3e800000u))) d = Sub(Add(db, length), da);
    else d = Sub(db, da);
    const uint32_t g = Sub(Sub(d, lenB), lenA);
    if (FpuLe(g, 0)) return 0;
    const uint32_t dv = Sub(Ld(cb, 0x754), Ld(ca, 0x754));
    if (FpuLt(g, kTwenty)) {
        const uint32_t w = Mul(Add(halfA, halfB), kHalf);
        if (FpuLt(w, y)) return 0;
        if (FpuLt(y, FpuNeg(w))) return 0;
    }
    *gap = g;
    *closing = FpuNeg(dv);
    return 1;
}

void PhysCarPairs(const GuestBytes& mem, uint32_t cond) {
    const auto count = [&]() { return static_cast<int32_t>(mem.U32(cond + 0xf8a0u)); };
    const auto addr = [&](int32_t i) { return DynCarAddress(cond, static_cast<uint64_t>(static_cast<int64_t>(i))); };
    const auto car = [&](int32_t i) { return mem.At(addr(i), 0x10a0); };
    const auto slot = [&](int32_t i, int32_t j) { return static_cast<uint32_t>(6 * i + j); };
    const auto setF = [&](int32_t i, int32_t j, uint32_t v) { mem.SetU32(cond + 0xcc14u + 4u * slot(i, j), v); };
    const auto setB = [&](int32_t i, int32_t j, uint64_t v) { mem.SetU8(cond + 0xcca4u + slot(i, j), static_cast<uint8_t>(v)); };
    for (int32_t i = 0; i < count(); ++i) car(i)[126] = 0;
    for (int32_t i = 0; i < count(); ++i) AiSensorReset(car(i) + 20);
    for (int32_t i = 0; i < count(); ++i) {
        for (int32_t j = i + 1; j < count(); ++j) {
            uint8_t* A = car(i);
            uint8_t* B = car(j);
            const uint8_t* sA = mem.At(Ld(A, 0x10), 16);
            const uint8_t* sB = mem.At(Ld(B, 0x10), 16);
            uint8_t o[20];
            std::memset(o, 0, sizeof o);
            if (!PhysCarPairTest(o, A, sA, B, sB)) {
                setF(i, j, 0);
                setF(j, i, 0);
                setB(i, j, 0);
                setB(j, i, 0);
                continue;
            }
            const uint32_t h = Mul(Add(Ld(sA, 8), Ld(sB, 8)), kHalf);
            const uint32_t la = Add(Ld(sA, 0), Ld(sB, 4)), lb = Add(Ld(sA, 4), Ld(sB, 0));
            const uint32_t dist = Ld(o, 16);
            AiSensorUpdate(A + 20, dist, Ld(o, 0), Ld(o, 4), la, lb, h);
            AiSensorUpdate(B + 20, dist, Ld(o, 8), Ld(o, 12), lb, la, h);
            setB(i, j, PhysCarPairZone(dist, Ld(o, 0), Ld(o, 4), la, lb, h));
            setB(j, i, PhysCarPairZone(dist, Ld(o, 8), Ld(o, 12), lb, la, h));
            if (mem.U8(cond + 0xf81au) != 6) {
                uint32_t gap = 0, closing = 0;
                if (PhysCarPairGap(mem, addr(i), addr(j), &gap, &closing, Ld(o, 4))) AiTargetSelect(A, B, gap, closing);
                else AiTargetClear(A, B);
                if (PhysCarPairGap(mem, addr(j), addr(i), &gap, &closing, Ld(o, 12))) AiTargetSelect(B, A, gap, closing);
                else AiTargetClear(B, A);
            } else {
                AiTargetClear(A, B);
                AiTargetClear(B, A);
            }
            setF(i, j, PhysCarPairOverlap(B, sB, Ld(o, 8), Ld(o, 12)));
            setF(j, i, PhysCarPairOverlap(A, sA, Ld(o, 0), Ld(o, 4)));
        }
    }
    for (int32_t i = 0; i < count(); ++i) {
        uint32_t sum = 0;
        for (int32_t j = 0; j < count(); ++j) sum = Add(sum, mem.U32(cond + 0xcc14u + 4u * slot(i, j)));
        if (FpuLt(0x3f800000u, sum)) sum = 0x3f800000u;
        St(car(i), 0x6a0, sum);
    }
    for (int32_t i = 0; i < count(); ++i) {
        uint8_t steps = 0;
        int32_t next = i;
        for (int32_t s = 0; s < count(); ++s) {
            next = static_cast<int8_t>(car(next)[101]);
            if (next == -1) break;
            ++steps;
        }
        car(i)[126] = steps;
    }
}

void PhysPairStates(const GuestBytes& mem, uint32_t obj) {
    const uint32_t cond = mem.U32(obj);
    const int32_t n = static_cast<int32_t>(mem.U32(cond + 0xf8a0u));
    for (int32_t i = 0; i < n; ++i) {
        for (int32_t j = 0; j < n; ++j) {
            if (i == j) continue;
            const uint32_t slot = static_cast<uint32_t>(6 * i + j), back = static_cast<uint32_t>(6 * j + i);
            const uint32_t cntAt = obj + 4u + 2u * slot;
            const uint32_t overlap = mem.U32(cond + 0xcc14u + 4u * slot);
            const int16_t cnt = static_cast<int16_t>(mem.U16(cntAt));
            if (FpuLt(0, overlap)) {
                if (cnt < 300) mem.SetU16(cntAt, static_cast<uint16_t>(cnt + 1));
            } else if (cnt > 0) {
                mem.SetU16(cntAt, static_cast<uint16_t>(cnt - 1));
            }
            const uint32_t zone = mem.U8(cond + 0xcca4u + slot) & 0xfu;
            const uint32_t at = obj + 76u + slot, backAt = obj + 76u + back;
            const uint8_t st = mem.U8(at);
            const auto counter = [&]() { return static_cast<int16_t>(mem.U16(cntAt)); };
            if (st == 0) {
                if (mem.U8(backAt) != 0) continue;
                if (zone == 4) mem.SetU8(at, 3);
                else if (zone == 5) mem.SetU8(at, 2);
                else if (counter() >= 61) mem.SetU8(at, 1);
            } else if (st == 1) {
                if (mem.U8(backAt) == 0 && zone == 4) mem.SetU8(at, 3);
                else if (mem.U8(backAt) == 0 && zone == 5) mem.SetU8(at, 2);
                else if (counter() == 0) mem.SetU8(at, 0);
            } else if (st == 2) {
                if (zone == 3 || zone == 4) mem.SetU8(at, 3);
                else if (zone == 0 || zone == 6) mem.SetU8(at, 1);
                else if (zone == 1 || zone == 2) {
                    mem.SetU8(backAt, 2);
                    mem.SetU8(at, 0);
                }
            } else if (st == 3) {
                if (zone == 1 || zone == 2) {
                    mem.SetU8(backAt, 2);
                    mem.SetU8(at, 0);
                } else if (zone == 5 || zone == 6) {
                    mem.SetU8(at, 2);
                }
            }
        }
    }
}

} // namespace gt4::game
