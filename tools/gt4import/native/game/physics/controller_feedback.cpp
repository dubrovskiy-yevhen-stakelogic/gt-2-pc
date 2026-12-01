#include "game/physics/controller_feedback.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/car_step.h"
#include "game/physics/drivetrain.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kMinusOne = 0xbf800000u;
constexpr uint32_t kParams = 0x008436b0u;

uint32_t Clamp1(uint32_t v) {
    if (FpuLt(kOne, v)) return kOne;
    if (FpuLt(v, kMinusOne)) return kMinusOne;
    return v;
}

// GCC 2.x vtable slot {s16 delta, -, fn} of `object` (vtable pointer at object + vptr).
struct Slot {
    uint32_t self, fn;
};
Slot Virtual(const GuestBytes& mem, uint32_t object, uint32_t vptr, uint32_t offset) {
    const uint32_t e = mem.U32(object + vptr) + offset;
    return {object + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem.U16(e)))), mem.U32(e + 4)};
}

// 0x00359568 on the curve header at `header`.
uint32_t CurveBinaryAt(const GuestBytes& mem, uint32_t header, uint32_t x) {
    const int16_t n = static_cast<int16_t>(mem.U16(header));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(header + 4) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(header + 8) - 4, span) + 4;
    return GeoCurveBinary(GeoCurve{n, xs, ys}, x);
}
} // namespace

bool PhysInputFeedbackFlags(const GuestBytes& mem, uint32_t input, int16_t out[2]) {
    out[0] = 1;
    out[1] = 1;
    if (mem.U32(input + 456) != 0) return true;
    if (mem.U32(input + 460) == 0) return true;
    const uint32_t option = mem.U32(input + 404);
    if (option == 0) return true;
    const Slot s = Virtual(mem, option, 0, 40);
    if (s.fn != 0x0043cf30u) return false;   // OptionRaceInputPortPS2::vf05_028
    out[0] = static_cast<int8_t>(mem.U8(s.self + 140 + 38 + 1));   // 0x0043cbd8(this + 140, 1)
    out[1] = static_cast<int8_t>(mem.U8(s.self + 140 + 38 + 2));
    return true;
}

bool PhysControllerFeedback(const GuestBytes& mem, uint32_t car) {
    const uint8_t* c = mem.At(car, 0x10a0);
    const uint8_t* spec = mem.At(Ld(c, 0x10), 0x10d8);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    uint8_t* rec = mem.At(CarRecord16(mem, car), 16);
    rec[8] = 0;
    rec[9] = 0;
    rec[10] = 0;
    rec[11] = 0;
    rec[13] = 0;
    rec[14] = 0;
    int16_t flags[2] = {1, 1};
    rec[15] = 0;
    {
        const Slot s = Virtual(mem, Ld(c, 12), 208, 32);
        if (s.fn != 0x00426ce0u) return false;   // RaceInput::vf04_020
        if (!PhysInputFeedbackFlags(mem, s.self, flags)) return false;
    }
    uint32_t group = 0;
    if (c[0x569] == 3) group = spec[4307] == 0 ? 1 : 2;
    const uint32_t P = kParams + 176u * group;
    const uint8_t* p = mem.At(P, 176);
    const uint32_t c4 = Ld(c, 4);
    // 0x0034c998(car[+4]) != 0: byte [+0xcbdd] (0x0034c968, 255 -> 0) is 2 or 3.
    const uint8_t mode = mem.U8(c4 + 0xcbdd);
    const uint8_t sel = mode == 255 ? 0 : mode;
    const bool alt = sel == 2 || sel == 3;
    if (static_cast<uint8_t>(c[0x56a] - 1) < 2 || c[0x56b] != 0) {
        int32_t h = static_cast<int16_t>(raw::Ld16(c, 0x558));
        if (c[0x569] == 3) h = static_cast<int32_t>(static_cast<uint32_t>(h) << 1);
        const int32_t v = (h < 0 ? h + 31 : h) >> 5;
        int32_t a = 128 - v;
        if (a < 0) a = 0;
        else if (!(a < 256)) a = 255;
        rec[2] = static_cast<uint8_t>(a);
        return !mem.missing();
    }
    const uint32_t mass = Ld(spec, 4160);
    uint32_t f = 0;
    for (int i = 0; i < entry[1]; ++i) {
        if (static_cast<int8_t>(entry[60 + i]) <= 0) continue;
        const uint8_t* w = c + 356 + 236 * i;
        uint32_t t = Ld(w, 104);
        if (p[80] != 0) {
            uint32_t slip = Ld(w, 52);
            if (FpuLt(slip, 0)) slip = FpuNeg(slip);
            const uint32_t half = Mul(mass, 0x3f000000u);
            const uint32_t sum = Add(Ld(w, 112), Ld(w, 116));
            const uint32_t k = Sub(kOne, Mul(slip, Ld(p, 92)));
            uint32_t s = Add(Ld(p, 84), Mul(k, Ld(p, 88)));
            s = Add(s, Mul(Div(sum, half), Ld(p, 96)));
            if (FpuLt(0x40000000u, s)) s = 0x40000000u;
            else if (FpuLt(s, kMinusOne)) s = kMinusOne;
            t = Mul(t, s);
        }
        f = Add(f, t);
    }
    f = Clamp1(Div(f, mass));
    f = PhysResponseCurve(p + (alt ? 28 : 12), nullptr, f);
    uint32_t scale = kOne;
    if (c[0x569] == 3) scale = mem.U32(P + 128u + 4u * static_cast<uint32_t>(static_cast<int32_t>(flags[0])));
    const uint8_t shape = p[124];
    const uint32_t gain = Ld(p, alt ? 8 : 4);
    if (shape == 1) {
        if (FpuLt(gain, f)) f = gain;
        else if (FpuLt(f, FpuNeg(gain))) f = FpuNeg(gain);
        f = Mul(f, scale);
    } else if (shape == 2) {
        if (FpuLt(scale, f)) f = scale;
        else if (FpuLt(f, FpuNeg(scale))) f = FpuNeg(scale);
        f = Mul(f, gain);
    } else {
        f = Mul(Mul(f, gain), scale);
    }
    const uint32_t vx = Ld(c, 0x648), vy = Ld(c, 0x64c);
    const bool slow = FpuLt(FpuSqrt(Add(Mul(vx, vx), Mul(vy, vy)), nullptr), 0x3f0e38e3u);
    bool assist = false;
    if (mem.U32(0x00845bf0u) != 0) {
        const uint8_t a = mem.U8(0x00622173u);
        if (a == 2) assist = true;
        else if (a == 1 && slow) assist = true;
    }
    if (assist) {
        for (int i = 0; i < entry[1]; ++i) {
            if (static_cast<int8_t>(entry[60 + i]) <= 0) continue;
            const uint8_t* w = c + 356 + 236 * i;
            const uint8_t axle = entry[44 + i];
            const uint32_t am = mem.U32(0x00845bf0u);
            uint32_t a = 0;
            if (am == 1) a = FpuNeg(Ld(w, 28));
            else if (am == 2) a = FpuNeg(Sub(Ld(w, 28), Ld(w, 0)));
            const uint32_t r = PhysResponseCurve(p + 64, nullptr, Div(a, mem.U32(0x00845bf8u + 4u * axle)));
            f = Add(f, Mul(Ld(p, 56), r));
            f = Sub(f, Mul(Ld(w, 24), Ld(p, 60)));
        }
        f = Clamp1(f);
    }
    {
        const int32_t d = static_cast<int16_t>(raw::Ld16(c, 0x558)) - static_cast<int16_t>(raw::Ld16(c, 0x55a));
        f = Add(f, Mul(FpuCvtSW(static_cast<uint32_t>(60 * d)), Ld(p, 44)));
        uint32_t steer = Ld(c, 0x56c);
        const uint32_t lim = Ld(p, 52);
        if (FpuLt(lim, steer)) steer = lim;
        else if (FpuLt(steer, FpuNeg(lim))) steer = FpuNeg(lim);
        f = Add(f, Mul(Ld(p, 48), steer));
    }
    uint32_t align = 0;
    for (int i = 0; i < entry[1]; ++i) {
        if (static_cast<int8_t>(entry[60 + i]) <= 0) continue;
        const uint8_t* w = c + 356 + 236 * i;
        const uint32_t cs = LibmCos(Ld(w, 0)), sn = LibmSin(Ld(w, 0));
        uint32_t t[3];
        for (int k = 0; k < 3; ++k) t[k] = Sub(Mul(cs, Ld(c, 0x11c + 4 * k)), Mul(sn, Ld(c, 0x110 + 4 * k)));
        const uint8_t* q = c + 0x7b8 + 52 * i;
        const uint32_t nv[3] = {Ld(q, 28), FpuNeg(Ld(q, 36)), Ld(q, 32)};
        uint32_t dot = 0;
        for (int k = 0; k < 3; ++k) dot = Add(dot, Mul(t[k], nv[k]));
        align = Add(align, Mul(dot, Ld(w, 72)));
    }
    {
        const uint32_t k = Div(Add(Ld(spec, 796), 0x473f67ffu), 0x483f67ffu);
        align = Mul(align, k);
        f = Add(f, Div(Mul(align, Ld(p, 0)), mass));
    }
    if (slow && !assist) {
        uint32_t s = Ld(c, 0x56c);
        if (FpuLt(0x3db2b8c1u, s)) s = 0x3db2b8c1u;
        else if (FpuLt(s, 0xbdb2b8c1u)) s = 0xbdb2b8c1u;
        f = Mul(s, 0x40b758b5u);
    }
    if (c[0x569] == 3 && !alt) {
        rec[13] = p[121];
        rec[14] = p[122];
        rec[15] = p[123];
    }
    f = Clamp1(f);
    if (c[0x569] == 3 && flags[1] != 0) {
        int32_t d = static_cast<int16_t>(raw::Ld16(c, 0x558)) - static_cast<int16_t>(raw::Ld16(c, 0x55a));
        const uint32_t race = mem.U32(Ld(c, 0) + 132);
        const Slot s = Virtual(mem, race, 100, 792);
        int32_t r;
        if (s.fn == 0x0038a3b0u) r = 0;                                                    // RaceBase::vf99_318
        else if (s.fn == 0x003385c0u) r = static_cast<int32_t>(mem.U32(s.self + 0xe44cu));   // RaceLanBattle::vf99_318
        else return false;
        if (r > 0) {
            const int32_t h = static_cast<int16_t>(raw::Ld16(c, 0x558));
            const int32_t sum = static_cast<int32_t>(static_cast<uint32_t>(h) + static_cast<uint32_t>(static_cast<int16_t>(raw::Ld16(c, 0x55e))));
            d = h - ((sum + static_cast<int32_t>(static_cast<uint32_t>(sum) >> 31)) >> 1);
        }
        uint32_t x = FpuCvtSW(static_cast<uint32_t>(d));
        if (FpuLt(x, 0)) x = FpuNeg(x);
        const uint32_t k = CurveBinaryAt(mem, P + 164, x);
        if (d > 0) {
            if (FpuLt(0, f)) f = Mul(f, k);
        } else if (d < 0) {
            if (FpuLt(f, 0)) f = Mul(f, k);
        }
    }
    uint8_t* fade = mem.At(car + 0x737, 1);
    if (*fade != 0) {
        const uint8_t v = *fade;
        *fade = static_cast<uint8_t>(v + 255);
        f = Mul(f, Mul(FpuCvtSW(static_cast<uint32_t>(30 - v)), 0x3d088888u));
    }
    const int32_t b = static_cast<int32_t>(FpuCvtWS(Mul(f, 0x42fe0000u)));
    rec[2] = static_cast<uint8_t>(-128 - b);
    return !mem.missing();
}

} // namespace gt4::game
