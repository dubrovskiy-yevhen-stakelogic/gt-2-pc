#include "game/physics/contact.h"

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/drivetrain.h"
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

constexpr uint32_t kHalf = 0x3f000000u;

inline int WheelIndex(const uint8_t* entry, int64_t i) { return i < entry[1] ? entry[20 + i] : 0; }

// One tilt axis of 0x0036ba88: angle += atan2(a - b, base) unless a == b; returns half the lower depth.
uint32_t Tilt(uint8_t* car, int angle, uint32_t a, uint32_t b, uint32_t base) {
    if (FpuLt(b, a) || FpuLt(a, b)) {
        const bool bLower = FpuLt(b, a);
        const uint32_t t = LibmAtan2(Sub(a, b), base);
        St(car, angle, Add(Ld(car, angle), t));
        return Mul(bLower ? b : a, kHalf);
    }
    return Mul(a, kHalf);
}
} // namespace

void PhysWheelPitchOffsets(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        const int k = entry[44 + i];
        const uint32_t f0 = Mul(Ld(car, 0x124), Ld(spec, 40 + 4 * k));
        const uint8_t mode = entry[28 + i];
        if (mode == 0) St(w, 20, FpuNeg(f0));
        else if (mode == 1) St(w, 20, f0);
        else St(w, 20, 0);
        const uint32_t f1 = Mul(Ld(car, 0x118), Ld(spec, 16 + 4 * k));
        const int8_t side = static_cast<int8_t>(entry[60 + i]);
        if (side > 0) St(w, 20, Add(Ld(w, 20), f1));
        else if (side < 0) St(w, 20, Sub(Ld(w, 20), f1));
    }
}

void PhysWheelPlanarOffsets(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = car + 356 + 236 * i;
        const int k = entry[44 + i];
        const uint32_t arm = Ld(spec, 40 + 4 * k);
        const uint32_t y = Mul(Ld(car, 0x120), arm), x = Mul(Ld(car, 0x11c), arm);
        const uint8_t mode = entry[28 + i];
        if (mode == 0) {
            St(w, 12, FpuNeg(x));
            St(w, 16, FpuNeg(y));
        } else if (mode == 1) {
            St(w, 12, x);
            St(w, 16, y);
        } else {
            St(w, 12, 0);
            St(w, 16, 0);
        }
        const uint32_t len = Ld(spec, 16 + 4 * k);
        const uint32_t fx = Mul(Ld(car, 0x110), len), fy = Mul(Ld(car, 0x114), len);
        const int8_t side = static_cast<int8_t>(entry[60 + i]);
        if (side > 0) {
            St(w, 12, Add(Ld(w, 12), fx));
            St(w, 16, Add(Ld(w, 16), fy));
        } else if (side < 0) {
            St(w, 12, Sub(Ld(w, 12), fx));
            St(w, 16, Sub(Ld(w, 16), fy));
        }
    }
}

void PhysWheelMountOffsets(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    PhysWheelPitchOffsets(car, spec, entry);
    PhysWheelPlanarOffsets(car, spec, entry);
}

uint32_t PhysWheelBaseOffset(const uint8_t* spec, const uint8_t* entry, int64_t i) {
    const int k = WheelIndex(entry, i);
    const uint32_t f1 = Sub(Ld(spec, 708 + 4 * k), Ld(spec, 732 + 4 * k));
    return Add(Sub(FpuNeg(Ld(spec, 792 + 88 * k)), f1), Ld(spec, 788 + 88 * k));
}

void PhysWheelSuspensionLengths(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    for (int i = 0; i < entry[1]; ++i) {
        const uint32_t base = PhysWheelBaseOffset(spec, entry, i);
        const uint32_t z = PhysWheelPointAxis(car, static_cast<uint64_t>(i), 2, base);
        const uint8_t* w = car + 356 + 236 * i;
        uint32_t f2 = Add(Ld(w, 140), Ld(w, 144));
        f2 = Div(Mul(Sub(z, f2), Ld(car, 0x160)), Ld(w, 200));
        const int k = entry[20 + i];
        const uint32_t f0 = Add(Sub(f2, Ld(spec, 708 + 4 * k)), Ld(spec, 788 + 88 * k));
        St(car, 0x514 + 4 * i, Sub(f0, base));
    }
}

uint64_t PhysWheelContactMask(const uint8_t* car, const uint8_t* spec, const uint8_t* entry, uint64_t mask) {
    uint64_t bit = 1;
    for (int i = 0; i < entry[1]; ++i, bit <<= 1)
        if (FpuLt(Ld(car, 0x514 + 4 * i), Ld(spec, 780 + 88 * WheelIndex(entry, i)))) mask |= bit;
    return mask;
}

void PhysContactNormals(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    St(car, 0x6b8, 0);
    for (int k = 0; k < 3; ++k) St(car, 0x6b8, Add(Ld(car, 0x6b8), Mul(Ld(car, 0x158 + 4 * k), Ld(car, 0x128 + 4 * k))));
    for (int i = 0; i < entry[1]; ++i) {
        const uint8_t* p = car + 0x7b8 + 52 * i;
        const uint32_t f0 = Mul(Ld(p, 28), Ld(car, 0x128)), f3 = Mul(Ld(p, 36), Ld(car, 0x12c));
        const uint32_t f2 = Mul(Ld(p, 32), Ld(car, 0x130));
        St(car, 556 + 236 * i, Add(Sub(f0, f3), f2));
    }
    PhysWheelSuspensionLengths(car, spec, entry);
    car[0x5b9] = static_cast<uint8_t>(PhysWheelContactMask(car, spec, entry, 0));
}

bool PhysGroundContact(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    const uint8_t history = car[0x5b9];
    if (history == 0) return true;
    const uint8_t layout = entry[0];
    const unsigned needed = layout == 0 ? 4 : layout == 1 ? 2 : (layout == 2 || layout == 3) ? 3 : 0;
    if (entry[1] < needed || entry[1] > 8) return false;
    PhysWheelPitchOffsets(car, spec, entry);
    PhysWheelSuspensionLengths(car, spec, entry);
    const uint64_t mask = PhysWheelContactMask(car, spec, entry, static_cast<uint64_t>(history) << 4);
    car[0x5b9] = static_cast<uint8_t>(mask);
    if ((mask & 0xf) != 0) {
        uint32_t d[4] = {};
        for (int i = 0; i < entry[1] && i < 4; ++i) {
            const uint32_t f0 = Sub(Ld(spec, 780 + 88 * entry[20 + i]), Ld(car, 0x514 + 4 * i));
            d[i] = FpuLt(f0, 0) ? 0 : f0;
        }
        uint32_t f20 = 0, f21 = 0, f22 = 0, f23 = 0;
        if (layout == 1) {
            f20 = d[0];
            f23 = d[1];
        } else if (layout == 0) {
            const uint32_t s = Ld(spec, 32);
            f20 = Mul(Add(d[0], d[1]), kHalf);
            const uint32_t f2 = Mul(Sub(d[2], d[0]), s), f0 = Mul(Sub(d[3], d[1]), s);
            f23 = Mul(Add(d[2], d[3]), kHalf);
            f22 = Add(d[0], f2);
            f21 = Add(d[1], f0);
        } else if (layout == 2) {
            const uint32_t s = Ld(spec, 32);
            f20 = d[0];
            const uint32_t f2 = Mul(Sub(d[1], d[0]), s), f0 = Mul(Sub(d[2], d[0]), s);
            f23 = Mul(Add(d[1], d[2]), kHalf);
            f22 = Add(d[0], f2);
            f21 = Add(d[0], f0);
        } else if (layout == 3) {
            const uint32_t s = Ld(spec, 36);
            f23 = d[2];
            const uint32_t f2 = Mul(Sub(d[0], d[2]), s), f0 = Mul(Sub(d[1], d[2]), s);
            f20 = Mul(Add(d[0], d[1]), kHalf);
            f22 = Add(d[2], f2);
            f21 = Add(d[2], f0);
        }
        uint32_t lift = 0;
        if (!(FpuEq(f22, 0) && FpuEq(f21, 0))) lift = Tilt(car, 0x670, f22, f21, Ld(spec, 28));
        if (!(FpuEq(f20, 0) && FpuEq(f23, 0))) lift = Add(lift, Tilt(car, 0x66c, f20, f23, Ld(spec, 24)));
        St(car, 0x10c, Add(Ld(car, 0x10c), lift));
    }
    DynEulerToRows(car + 0x110, car + 0x11c, car + 0x128, Ld(car, 0x66c), Ld(car, 0x670), Ld(car, 0x674));
    uint32_t a = 0, b = 0;
    for (int k = 0; k < 3; ++k) {
        const uint32_t v = Ld(car, 0x648 + 4 * k);
        const uint32_t p = Mul(Ld(car, 0x140 + 4 * k), v), q = Mul(Ld(car, 0x14c + 4 * k), v);
        a = Add(a, p);
        b = Add(b, q);
    }
    uint32_t up = Add(Mul(a, Ld(car, 0x148)), Mul(b, Ld(car, 0x154)));
    if (FpuLt(0, up)) up = 0;
    if (FpuLt(Ld(car, 0x650), up)) St(car, 0x650, up);
    return true;
}

} // namespace gt4::game
