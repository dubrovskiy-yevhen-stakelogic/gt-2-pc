#include "game/physics/motion.h"

#include <initializer_list>

#include "ee/fpu.h"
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

constexpr int kWheels = 356, kWheelStride = 236;
} // namespace

void PhysForwardSpeed(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    const uint32_t dt = Ld(car, 0x54c);
    uint32_t drive = 0;
    for (uint32_t k = 0; k < entry[1]; ++k) {
        const uint8_t* w = car + kWheels + kWheelStride * k;
        drive = Add(drive, Mul(LibmCos(Ld(w, 0)), Ld(w, 112)));
    }
    St(car, 0x668, Add(Add(Ld(car, 0x668), drive), Ld(car, 0x6b4)));
    uint32_t inertia = 0;
    const uint32_t count = entry[1];
    for (uint32_t k = 0; k < count; ++k) {
        if (car[0x1aa + kWheelStride * k] != 0) continue;
        const uint32_t slot = k < count ? entry[20 + k] : 0;
        inertia = Add(inertia, Ld(spec, static_cast<int>(16 + 752 + 4 * slot)));
    }
    const uint32_t invMass = Div(0x3f800000u, Add(inertia, Ld(car, 0x5d8)));
    uint32_t accel = Add(Ld(car, 0x654), Mul(Add(Ld(car, 0x668), Ld(car, 0x6a8)), invMass));
    St(car, 0x654, accel);
    uint32_t speed = Add(Ld(car, 0x640), Mul(accel, dt));
    St(car, 0x640, speed);
    if (FpuEq(speed, 0)) return;
    uint32_t lateral = 0;
    for (uint32_t k = 0; k < entry[1]; ++k) {
        const uint8_t* w = car + kWheels + kWheelStride * k;
        lateral = Add(lateral, Mul(LibmCos(Ld(w, 0)), Ld(w, 116)));
        if (w[221] == 1) {
            lateral = Sub(lateral, Mul(LibmSin(Ld(w, 0)), Ld(w, 104)));
        } else {
            const uint32_t a = Ld(w, 48);
            lateral = Sub(lateral, Mul(LibmSin(a), Ld(w, 104)));
            lateral = Sub(lateral, Mul(LibmCos(a), Ld(w, 108)));
        }
    }
    const uint32_t dAccel = Mul(lateral, invMass);
    speed = Ld(car, 0x640);
    uint32_t next = Add(speed, Mul(dAccel, dt));
    if (FpuLt(0, Mul(speed, next))) {
        St(car, 0x668, Add(Ld(car, 0x668), lateral));
        St(car, 0x654, Add(Ld(car, 0x654), dAccel));
    } else {
        next = 0;
        St(car, 0x654, Add(Ld(car, 0x654), Mul(Ld(car, 0x550), FpuNeg(speed))));
    }
    St(car, 0x640, next);
}

void PhysPlanarVelocity(uint8_t* car, const uint8_t* entry, uint64_t skip) {
    const uint32_t dt = Ld(car, 0x54c);
    if (raw::Ld16(car, 0x5be) != 0) {
        St(car, 0x64c, 0);
        St(car, 0x668, 0);
        St(car, 0x680, 0);
        St(car, 0x648, 0);
        return;
    }
    if (skip != 0) return;
    bool park = false;
    if (car[0x5c0] != 0) {
        park = true;
    } else {
        const uint8_t state = car[0x56b];
        const int8_t mode = static_cast<int8_t>(car[0x56a]);
        const uint32_t v = Ld(car, 0x640);
        if (state == 8) {
            park = true;
        } else if (static_cast<uint8_t>(state + 255) < 2 || state == 4 || mode == 1 || mode == 2) {
            park = false;
        } else if (FpuLt(0xbe8e38e3u, v) && FpuLt(v, 0x3e8e38e3u)) {
            bool wheelsIdle = true;
            for (uint32_t k = 0; k < entry[1]; ++k)
                if (!FpuEq(0, Ld(car, static_cast<int>(452 + kWheelStride * k)))) { wheelsIdle = false; break; }
            const bool pushed = FpuLt(0, Ld(car, 0x590)) || FpuLt(0, Ld(car, 0x594));
            if (wheelsIdle) park = pushed;
        }
    }
    if (park) {
        for (int offset : {0x644, 0x680, 0x648, 0x64c, 0x668, 0x654, 0x658, 0x690, 0x640}) St(car, offset, 0);
        return;
    }
    const uint32_t fwd = Mul(Ld(car, 0x654), dt);
    const uint32_t lat = Mul(Ld(car, 0x658), dt);
    for (int k = 0; k < 2; ++k) {
        const uint32_t d = Add(Mul(fwd, Ld(car, 0x110 + 4 * k)), Mul(lat, Ld(car, 0x11c + 4 * k)));
        St(car, 0x648 + 4 * k, Add(Ld(car, 0x648 + 4 * k), d));
    }
}

bool PhysChassisAttitude(uint8_t* car, const uint8_t* spec, const uint8_t* entry) {
    const uint8_t layout = entry[0];
    const unsigned needed = layout == 0 ? 4 : layout == 1 ? 2 : (layout == 2 || layout == 3) ? 3 : 0;
    if (entry[1] < needed) return false;
    uint32_t h[4] = {0, 0, 0, 0};
    for (unsigned k = 0; k < needed; ++k) h[k] = Ld(car, static_cast<int>(496 + kWheelStride * k));
    St(car, 0x134, Ld(car, 0x104));
    St(car, 0x138, Ld(car, 0x108));
    const uint32_t half = 0x3f000000u;
    if (layout == 0) {
        uint32_t f20 = h[0], f23 = h[1], f22 = h[2];
        const uint32_t f2 = h[3];
        uint32_t f25 = Add(f20, f23);
        uint32_t f1 = Sub(f22, f20);
        const uint32_t f3 = Ld(spec, 32);
        uint32_t f0 = Sub(f2, f23);
        f22 = Add(f22, f2);
        uint32_t f21 = Ld(spec, 24), f24 = Ld(spec, 28);
        f1 = Mul(f1, f3);
        f0 = Mul(f0, f3);
        f25 = Sub(f25, f22);
        f20 = Add(f20, f1);
        f23 = Add(f23, f0);
        f21 = Mul(f21, LibmCos(Ld(car, 0x66c)));
        f24 = Mul(f24, LibmCos(Ld(car, 0x670)));
        St(car, 0x678, LibmAtan2(Mul(f25, half), f21));
        const uint32_t pitchY = Sub(f20, f23);
        f20 = Add(f20, f23);
        St(car, 0x67c, LibmAtan2(pitchY, f24));
        St(car, 0x13c, Mul(f20, half));
    } else if (layout == 1) {
        const uint32_t f20 = h[0], f21 = h[1];
        const uint32_t e0 = LibmAtan2(Sub(f20, f21), Ld(spec, 24));
        St(car, 0x678, e0);
        uint8_t rows[36];
        DynEulerToRows(rows, rows + 12, rows + 24, e0, 0, Ld(car, 0x674));
        uint32_t r[2];
        const uint8_t* p = car + 0x7b8;
        for (int i = 0; i < 2; ++i, p += 52) {
            uint32_t f6 = Ld(p, 28), f4 = Ld(p, 32);
            uint32_t f1 = FpuNeg(Ld(p, 36));
            const uint32_t a0 = Ld(rows, 0), a1 = Ld(rows, 4), a2 = Ld(rows, 8);
            uint32_t d = Add(Add(Mul(f6, a0), Mul(f1, a1)), Mul(f4, a2));
            f6 = Sub(f6, Mul(d, a0));
            f1 = Sub(f1, Mul(d, a1));
            f4 = Sub(f4, Mul(d, a2));
            const uint32_t y = Add(Add(Mul(f6, Ld(rows, 12)), Mul(f1, Ld(rows, 16))), Mul(f4, Ld(rows, 20)));
            r[i] = LibmAtan2(y, 0x3f800000u);
        }
        const uint32_t k = Ld(spec, 32);
        St(car, 0x67c, Add(r[0], Mul(Sub(r[1], r[0]), k)));
        St(car, 0x13c, Add(f20, Mul(Sub(f21, f20), Ld(spec, 32))));
    } else if (layout == 2 || layout == 3) {
        uint32_t base, a, b;
        if (layout == 2) { base = h[0]; a = h[1]; b = h[2]; }
        else { base = h[2]; a = h[0]; b = h[1]; }
        const uint32_t mid = Mul(Add(a, b), half);
        const uint32_t k = Ld(spec, 32);
        uint32_t height;
        uint32_t e0;
        if (layout == 2) {
            e0 = LibmAtan2(Sub(base, mid), Ld(spec, 24));
            height = Add(base, Mul(Sub(mid, base), k));
        } else {
            e0 = LibmAtan2(Sub(mid, base), Ld(spec, 24));
            height = Add(mid, Mul(Sub(base, mid), k));
        }
        St(car, 0x678, e0);
        const uint32_t w = Ld(spec, layout == 2 ? 44 : 40);
        const uint32_t e1 = LibmAtan2(Sub(a, b), Add(w, w));
        St(car, 0x13c, height);
        St(car, 0x67c, e1);
    }
    DynEulerToRows(car + 0x140, car + 0x14c, car + 0x158, Ld(car, 0x678), Ld(car, 0x67c), Ld(car, 0x674));
    return true;
}

void PhysWheelVelocities(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, uint32_t g784,
                         uint32_t g788) {
    const uint32_t yawRate = Ld(car, 0x680);
    for (uint32_t i = 0; i < entry[1]; ++i) {
        uint8_t* w = car + kWheels + kWheelStride * i;
        const uint32_t s5 = 4u * entry[44 + i];
        const uint32_t arm = Ld(spec, static_cast<int>(16 + s5));
        const int8_t side = static_cast<int8_t>(entry[60 + i]);
        uint32_t lateral = 0;
        if (side > 0) lateral = Mul(FpuNeg(arm), yawRate);
        else if (side < 0) lateral = Mul(arm, yawRate);
        if (side > 0 && entry[0] == 1 && g788 != 0) {
            uint32_t k = Ld(spec, static_cast<int>(708 + 4 * entry[20 + i]));
            const uint8_t sel = spec[51];
            const uint8_t* t = table + 120 * (sel < 3 ? sel : 0);
            const uint32_t a = Ld(t, 48);
            k = Mul(k, LibmTan(a));
            const uint32_t c = LibmCos(a);
            const uint32_t b = Div(Ld(t, 52), c);
            uint32_t f20 = Ld(car, 0x584);
            k = Sub(k, b);
            f20 = Mul(f20, k);
            f20 = Mul(f20, LibmCos(Ld(car, 0x670)));
            lateral = Add(lateral, f20);
        }
        if (g784 != 0) {
            const uint32_t d = Mul(Mul(Ld(car, 0x688), Ld(spec, static_cast<int>(64 + s5))), Ld(car, 0x130));
            lateral = Sub(lateral, d);
        }
        St(w, 44, Add(Ld(car, 0x644), lateral));
        const uint8_t mode = entry[28 + i];
        uint32_t arm2 = Ld(spec, static_cast<int>(40 + s5));
        uint32_t term = 0;
        if (mode == 0) term = Mul(FpuNeg(arm2), yawRate);
        else if (mode == 1) term = Mul(arm2, yawRate);
        St(w, 40, Add(Ld(car, 0x640), term));
    }
}

void PhysBodyVelocity(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, uint32_t g784,
                      uint32_t g788) {
    uint32_t fwd = 0, lat = 0;
    for (int k = 0; k < 3; ++k) {
        const uint32_t v = Ld(car, 0x648 + 4 * k);
        fwd = Add(fwd, Mul(Ld(car, 0x140 + 4 * k), v));
        lat = Add(lat, Mul(Ld(car, 0x14c + 4 * k), v));
    }
    St(car, 0x644, lat);
    St(car, 0x640, fwd);
    PhysWheelVelocities(car, spec, entry, table, g784, g788);
}

} // namespace gt4::game
