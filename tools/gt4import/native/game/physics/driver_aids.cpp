#include "game/physics/driver_aids.h"

#include <cstring>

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
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kTenth = 0x3dccccccu;
constexpr uint32_t kEntries = 0x00620478u;

GeoCurve CurveAt(const GuestBytes& mem, uint32_t header) {
    const int16_t n = static_cast<int16_t>(mem.U16(header));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(header + 4) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(header + 8) - 4, span) + 4;
    return GeoCurve{n, xs, ys};
}

void MulAt(uint8_t* b, uint32_t off, uint32_t f) { St(b, off, Mul(Ld(b, off), f)); }
void AddAt(uint8_t* b, uint32_t off, uint32_t f) { St(b, off, Add(Ld(b, off), f)); }

// 0x003f92d0: axle factors 1, per-wheel factors 1 / 1 / 0.
void ScalesInit(uint8_t* b) {
    for (uint32_t k = 0; k < 2; ++k) {
        St(b, 4 * k, kOne);
        St(b, 8 + 4 * k, kOne);
    }
    for (uint32_t k = 0; k < 4; ++k) {
        St(b, 16 + 4 * k, kOne);
        St(b, 32 + 4 * k, kOne);
        St(b, 48 + 4 * k, 0);
    }
}

// 0x003f9340(car, scales, limits).
void ScalesApply(uint8_t* c, const uint8_t* entry, const uint8_t* b, uint8_t* limits) {
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = c + 356 + 236 * i;
        const uint32_t a = entry[20 + i];
        if (a >= 2) continue;
        MulAt(w, 100, Ld(b, 4 * a));
        MulAt(limits, 4 * i, Ld(b, 8 + 4 * a));
        const uint32_t s = entry[28 + i];
        if (s >= 2) continue;
        const uint32_t idx = (s | (a << 1)) & 0xffu;
        MulAt(limits, 4 * i, Ld(b, 16 + 4 * idx));
        MulAt(w, 100, Ld(b, 32 + 4 * idx));
        const uint32_t v = Add(Ld(w, 100), Ld(b, 48 + 4 * idx));
        St(w, 100, v);
        if (FpuLt(kOne, v)) St(w, 100, kOne);
    }
}
} // namespace

uint32_t GeoCurveInverse(const GeoCurve& c, uint32_t y) {
    const int32_t n = c.count;
    if (FpuLe(y, Ld(c.ys, 4 * (n - 1)))) return Ld(c.xs, 4 * (n - 1));
    int32_t k = n - 1;
    for (;;) {
        if (k <= 0) return Ld(c.xs, 4 * k);
        const uint32_t xk = Ld(c.xs, 4 * k);
        if (FpuLe(xk, 0)) return 0;
        const uint32_t yPrev = Ld(c.ys, 4 * (k - 1));
        if (FpuLt(yPrev, y)) {
            --k;
            continue;
        }
        const uint32_t yk = Ld(c.ys, 4 * k);
        const uint32_t t = Div(Sub(y, yk), Sub(yPrev, yk));
        return Add(Mul(Ld(c.xs, 4 * (k - 1)), t), Mul(xk, Sub(kOne, t)));
    }
}

uint64_t PhysAidRequested(const GuestBytes& mem, const uint8_t* t) {
    if (raw::Ld16(t, 48) != 0) return 1;
    if (mem.U8(0x006224a6u) == 0) return 0;
    if (t[50] != 0) return 1;
    if (mem.U8(0x006224a8u) != 0) return 0;
    return t[51] != 0 ? 1 : 0;
}

void PhysAidControl(const GuestBytes& mem, uint32_t car, const uint8_t* t, uint8_t* b, uint32_t active) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10e0);
    for (uint32_t k = 0; k < 2; ++k) MulAt(b, 8 + 4 * k, Ld(spec, 4140 + 4 * k));
    if (active == 0) return;
    uint32_t aid = 0;
    const uint32_t t1 = FpuLt(0, Ld(c, 0x680)) ? 0u : 1u;
    const uint32_t a1 = 1u - t1;
    const uint32_t slip = Ld(c, 0x574), spin = Ld(c, 0x57c);
    if (FpuEq(Ld(c, 0x590), 0)) {
        if (t[48] != 0) {
            const uint32_t f = Mul(Sub(spin, Ld(t, 4)), Ld(t, 0));
            if (FpuLt(0, f)) {
                aid = 1;
                if (t[12] != 0) AddAt(b, 48 + 4 * a1, f);
                if (t[13] != 0) AddAt(b, 56 + 4 * a1, f);
            }
        }
        const bool open = mem.U8(0x006224a7u) != 0 || FpuEq(Ld(c, 0x58c), 0);
        if (open && t[50] != 0) {
            const uint32_t f = Mul(Sub(slip, Ld(t, 20)), Ld(t, 16));
            if (FpuLt(0, f)) {
                if (mem.U8(0x006224a6u) != 0) aid |= 2;
                if (t[28] != 0) AddAt(b, 48 + 4 * t1, f);
                if (t[29] != 0) AddAt(b, 56 + 4 * t1, f);
            }
        }
    } else {
        if (t[49] != 0) {
            uint32_t f = Sub(kOne, Mul(Sub(spin, kTenth), Ld(t, 8)));
            if (FpuLt(f, 0)) f = 0;
            if (FpuLt(f, kOne)) {
                aid = 1;
                if (t[14] != 0) {
                    MulAt(b, 16 + 4 * t1, f);
                    MulAt(b, 32 + 4 * t1, f);
                }
                if (t[15] != 0) {
                    MulAt(b, 24 + 4 * t1, f);
                    MulAt(b, 40 + 4 * t1, f);
                }
            }
        }
        if (t[51] != 0) {
            uint32_t f = Sub(kOne, Mul(Sub(slip, kTenth), Ld(t, 24)));
            if (FpuLt(f, 0)) f = 0;
            if (FpuLt(f, kOne)) {
                if (mem.U8(0x006224a6u) != 0 && mem.U8(0x006224a8u) == 0) aid |= 2;
                if (t[30] != 0) {
                    MulAt(b, 16 + 4 * a1, f);
                    MulAt(b, 32 + 4 * a1, f);
                }
                if (t[31] != 0) {
                    MulAt(b, 24 + 4 * a1, f);
                    MulAt(b, 40 + 4 * a1, f);
                }
            }
        }
    }
    if ((aid & 2) && mem.U8(0x00620e10u) != 0 && static_cast<uint8_t>(c[0x56a] - 1) >= 2 && c[0x56b] == 0) {
        uint32_t f = Sub(kOne, Mul(slip, mem.U32(0x006202a0u)));
        if (FpuLt(f, 0)) f = 0;
        St(c, 0x598, Mul(Ld(c, 0x598), f));
    }
    if (aid != 0) c[0x6fc] = 2;
    else if (PhysAidRequested(mem, t)) c[0x6fc] = 1;
}

void PhysDriverAids(const GuestBytes& mem, uint32_t car, uint32_t params, uint32_t active) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t specAddress = Ld(c, 0x10);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(kEntries + 84u * spec[0x30], 84);
    uint8_t b[80];
    std::memset(b, 0, sizeof b);
    ScalesInit(b);
    uint8_t* limits = b + 64;
    for (int i = 0; i < entry[1]; ++i) {
        const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, i, c[493 + 236 * i]);
        St(limits, 4 * i, mem.U32(rec + 360));
    }
    for (int i = 0; i < entry[1]; ++i) {
        const uint8_t* w = c + 356 + 236 * i;
        const uint32_t mix = mem.U8(0x00620dedu + entry[20 + i]);
        if (mix == 0) continue;
        const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, i, w[137]);
        if (mem.U8(rec + 472) != 1) continue;
        const uint32_t v = GeoCurveInverse(CurveAt(mem, rec + 368), Ld(w, 92));
        const uint32_t cur = Ld(limits, 4 * i);
        if (FpuLt(v, cur)) {
            const uint32_t k = Div(FpuCvtSW(mix), 0x42c80000u);
            St(limits, 4 * i, Add(Mul(k, v), Mul(Sub(kOne, k), cur)));
        }
    }
    // 0x0034c998(conductor): race mode byte (conductor +0xcbdd via 0x0034c968) 2 -> 1, 3 -> 2, else 0.
    const uint32_t cond = Ld(c, 4);
    const uint8_t modeByte = mem.U8(cond + 0xcbddu);
    const uint32_t mode = modeByte == 255 ? 0u : modeByte;
    if (mode == 2 || mode == 3) {
        const uint32_t deg = mem.U8(0x00620dbdu);
        if (deg != 0) {
            uint32_t steer = Ld(c, 0x56c);
            const uint32_t range = Mul(FpuCvtSW(deg), 0x3c8efa34u);
            if (FpuLt(steer, 0)) steer = FpuNeg(steer);
            if (FpuLe(range, steer)) steer = kOne;
            else steer = Div(steer, range);
            for (uint32_t k = 0; k < 2; ++k) {
                const uint32_t pct = Mul(FpuCvtSW(mem.U8(0x00620dbeu + k)), 0x3c23d70au);
                MulAt(b, 4 * k, Sub(kOne, Mul(steer, pct)));
            }
        }
    }
    PhysAidControl(mem, car, mem.At(params, 52), b, active);
    if (spec[50] == 2) {
        for (uint32_t k = 0; k < 4; ++k) {
            uint8_t* w = c + 356 + 236 * k;
            w[136] = 0;
            const bool neutral = FpuEq(Ld(b, 16 + 4 * k), kOne) && FpuEq(Ld(b, 32 + 4 * k), kOne) && FpuEq(Ld(b, 48 + 4 * k), 0);
            if (!neutral) w[136] = 1;
        }
    }
    ScalesApply(c, entry, b, limits);
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = c + 356 + 236 * i;
        const uint32_t k = entry[20 + i];
        const uint32_t torque = Ld(w, 100);
        if (FpuEq(torque, 0)) continue;
        const uint32_t peak = Mul(Ld(w, 76), Ld(spec, 4148 + 4 * k));
        uint32_t f = Mul(peak, Sub(kOne, Mul(Sub(Ld(w, 56), Ld(limits, 4 * i)), Mul(Ld(spec, 4132 + 4 * k), Ld(w, 60)))));
        if (FpuLt(f, 0)) f = 0;
        else if (FpuLt(kOne, f)) f = kOne;
        f = Mul(f, torque);
        St(w, 100, FpuEq(f, 0) ? 0x3a83126eu : f);
    }
}

} // namespace gt4::game
