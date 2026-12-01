#include "game/physics/engine_sound.h"

#include "ee/fpu.h"
#include "game/math/raw.h"
#include "game/physics/engine.h"
#include "game/physics/drivetrain.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) {
    return FpuMul(a, b, nullptr);
}
inline uint32_t Add(uint32_t a, uint32_t b) {
    return FpuAdd(a, b, nullptr);
}
inline uint32_t Sub(uint32_t a, uint32_t b) {
    return FpuSub(a, b, nullptr);
}
inline uint32_t Div(uint32_t a, uint32_t b) {
    return FpuDiv(a, b, nullptr);
}

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, k127 = 0x42fe0000u;

// trunc.w.s, then min(127) (slti/movz: only the upper bound).
int32_t ToByte(uint32_t f) {
    const int32_t v = static_cast<int32_t>(FpuCvtWS(f));
    return v < 128 ? v : 127;
}
uint8_t Smooth(uint8_t old, int32_t target) {
    const int32_t s = static_cast<int32_t>(static_cast<uint32_t>(old) + static_cast<uint32_t>(target));
    return static_cast<uint8_t>((s + static_cast<int32_t>(static_cast<uint32_t>(s) >> 31)) >> 1);
}
} // namespace

uint64_t PhysSoundGate(const uint8_t *car, const GuestWords &mem) {
    if (car[0x545] == 0)
        return 3;
    const int8_t mode = static_cast<int8_t>(car[0x56a]);
    if (mode == 4)
        return car[0x5b6] != 0 ? 0 : 2;
    const uint32_t owner = Ld(car, 0);
    if (mem(owner + 0xe0) == 0) {
        const uint32_t table = mem(owner + 0x84);
        if (mem(table + 0xf050) == 0)
            return 1;
    }
    if (mode == 2)
        return 0;
    const uint8_t sub = car[0x56b];
    if (sub == 6 || sub == 8 || sub == 1)
        return 0;
    return 2;
}

void PhysSoundIdle(uint8_t *car, const uint8_t *entry, const GuestWords &mem) {
    if (PhysSoundGate(car, mem) == 3)
        return;
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t *w = car + 356 + 236 * i;
        St(w, 188, 0);
        St(w, 180, 0);
        St(w, 184, kOne);
    }
    car[0x708] = 0;
    car[0x709] = 0;
    car[0x70a] = 0;
}

namespace {
uint32_t SpeedSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint8_t *output, const GuestWords &mem,
                    bool road) {
    if (PhysSoundGate(car, mem) != 3)
        return 0;
    uint32_t speed = Ld(car, 0x640);
    uint32_t gain = Mul(Mul(Mul(Ld(k, 0), Ld(spec, 0x1064)), speed), speed);
    gain = Mul(gain, Sub(kOne, Ld(car, road ? 0x6a0 : 0x6a4)));
    if (FpuLt(speed, 0))
        speed = FpuNeg(speed);
    const uint32_t lo = Ld(k, 4), hi = Ld(k, 8), outLo = Ld(k, 12), outHi = Ld(k, 16);
    const uint32_t value = FpuLt(speed, lo)   ? outLo
                           : FpuLt(hi, speed) ? outHi
                                              : Add(outLo, Div(Mul(Sub(speed, lo), Sub(outHi, outLo)), Sub(hi, lo)));
    if (road) {
        const uint32_t integer =
            FpuLe(0x4f000000, value) ? FpuCvtWS(Sub(value, 0x4f000000)) | 0x80000000u : FpuCvtWS(value);
        raw::St16(output, 0, static_cast<uint16_t>(integer));
    } else {
        St(output, 0, value);
    }
    if (FpuLt(Ld(k, 20), gain))
        gain = Ld(k, 20);
    return gain;
}
} // namespace

uint32_t PhysRoadSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint8_t *rpm, const GuestWords &mem) {
    return SpeedSound(car, spec, k, rpm, mem, true);
}
uint32_t PhysWindSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint8_t *pitch,
                       const GuestWords &mem) {
    return SpeedSound(car, spec, k, pitch, mem, false);
}

uint32_t PhysWheelRollSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint32_t wheel, uint8_t *pitch,
                            const GuestWords &mem) {
    if (PhysSoundGate(car, mem) != 3)
        return 0;
    const uint8_t *w = car + 0x164 + 236 * wheel;
    const uint32_t surface = w[0x89];
    if (!w[0xb3] || !(surface < 2 || (surface >= 7 && surface < 13))) {
        St(pitch, 0, Ld(k, 20));
        return 0;
    }
    const uint32_t entry = 0x620478 + 84u * spec[0x30];
    const uint32_t tyre = static_cast<int32_t>(wheel) < mem.Byte(entry + 1) ? mem.Byte(entry + 20 + wheel) : 0;
    const uint32_t compound = Ld(spec, 0x2d4 + 4 * tyre), low = Ld(k, 0), high = Ld(k, 4);
    const uint32_t factor = FpuLt(compound, 0x3e0a3d70) ? low
                            : FpuLt(0x3eb5c28e, compound)
                                ? high
                                : Add(low, Div(Mul(Sub(compound, 0x3e0a3d70), Sub(high, low)), 0x3e6147ad));
    uint32_t speed = Ld(w, 0x20);
    if (FpuLt(speed, 0))
        speed = FpuNeg(speed);
    const uint32_t scaled = Div(speed, 0x42c80000);
    uint32_t gain = Mul(Mul(Mul(scaled, scaled), Ld(k, 8)), factor);
    const uint32_t lo = Ld(k, 12), hi = Ld(k, 16), outLo = Ld(k, 20), outHi = Ld(k, 24);
    St(pitch, 0,
       FpuLt(speed, lo)   ? outLo
       : FpuLt(hi, speed) ? outHi
                          : Add(outLo, Div(Mul(Sub(speed, lo), Sub(outHi, outLo)), Sub(hi, lo))));
    if (FpuLt(Ld(k, 28), gain))
        gain = Ld(k, 28);
    return gain;
}

void PhysWheelSoundParameters(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint32_t wheel,
                              uint32_t channel, uint32_t gain, uint32_t doppler, uint8_t *volume, uint8_t *pitch,
                              uint8_t *scratchPitch, const GuestWords &mem) {
    const uint8_t *w = car + 0x164 + 236 * wheel;
    const uint32_t surface = w[0x89];
    bool active = false;
    switch (channel) {
    case 0:
    case 1:
        active = surface == 0 || (surface >= 7 && surface <= 9) || surface == 12;
        break;
    case 2:
        active = surface == 6 || surface == 20 || surface == 22;
        break;
    case 3:
        active = surface == 5;
        break;
    case 4:
        active = surface == 1 || surface == 21;
        break;
    case 5:
        active = surface >= 2 && surface <= 4;
        break;
    case 6:
        active = surface == 10;
        break;
    case 7:
        active = surface == 11;
        break;
    case 8:
        return; // Original 0x003602f0 is an empty function.
    case 9:
        active = surface == 13;
        break;
    case 10:
        active = surface == 14;
        break;
    default:
        return;
    }
    if (!active)
        return;
    if (channel == 1) {
        const uint32_t v = PhysWheelRollSound(car, spec, k, wheel, scratchPitch, mem);
        St(volume, 0, Mul(gain, v));
        St(pitch, 0, Mul(doppler, Ld(scratchPitch, 0)));
    } else {
        St(volume, 0, Mul(gain, Ld(w, 0xb4)));
        St(pitch, 0, Mul(doppler, Ld(w, 0xb8)));
    }
}

uint32_t PhysDrivetrainSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint8_t *pitch,
                             const GuestWords &mem) {
    if (PhysSoundGate(car, mem) != 3)
        return 0;
    if (spec[0x234] == 7) {
        uint32_t sum = 0;
        for (uint32_t i = 0; i < 2; ++i) {
            uint32_t speed = Ld(car, 0x184 + 236 * i);
            if (FpuLt(speed, 0))
                speed = FpuNeg(speed);
            sum = Add(sum, speed);
        }
        St(pitch, 0, Add(Mul(Mul(sum, kHalf), 0x3c449ba6), 0x3ecccccc));
        return Mul(Ld(car, 0x620), 0x3e800000);
    }
    if (DynKindIs(spec + 0x234, 3)) {
        if (FpuEq(Ld(car, 0x590), 0) || FpuEq(Ld(car, 0x618), 0)) {
            St(pitch, 0, kOne);
            return 0;
        }
        const uint32_t entry = 0x620478 + 84u * spec[0x30];
        const uint32_t first = mem.Byte(entry + 12 + spec[0x237]);
        const uint32_t second = mem.Byte(entry + 36 + first);
        const uint8_t *a = car + 0x164 + 236 * first;
        const uint8_t *b = car + 0x164 + 236 * second;
        uint32_t speed = Mul(Add(Ld(a, 0x20), Ld(b, 0x20)), kHalf);
        if (FpuLt(speed, 0))
            speed = FpuNeg(speed);
        St(pitch, 0, Add(Mul(speed, 0x3c449ba6), 0x3e999999));
        return Mul(Add(Ld(a, 0x64), Ld(b, 0x64)), 0x3e4ccccc);
    }
    if (!spec[0x10d1] || !car[0x626]) {
        St(pitch, 0, kOne);
        return 0;
    }
    uint32_t value = Ld(car, 0x620);
    if (FpuLt(value, 0))
        value = FpuNeg(value);
    if (FpuLt(Ld(k, 8), value))
        value = Ld(k, 8);
    value = Div(Mul(value, Ld(spec, 0x274 + 4 * car[0x624])), Mul(Ld(k, 8), Ld(spec, 0x278)));
    if (FpuLt(value, 0))
        value = FpuNeg(value);
    const uint32_t gain = Add(Ld(k, 0), Mul(Sub(Ld(k, 4), Ld(k, 0)), value));
    uint32_t drive = PhysDriveSelect(car, spec);
    if (FpuLt(drive, 0))
        drive = FpuNeg(drive);
    St(pitch, 0, Add(Ld(k, 16), Mul(drive, Ld(k, 12))));
    return gain;
}

void PhysEngineSoundInputs(uint8_t *car, const uint8_t *spec, const uint8_t *k, const GuestWords &mem) {
    if (PhysSoundGate(car, mem) != 3) {
        St(car, 0x608, 0);
        car[0x709] = 0;
        car[0x70a] = 0;
        car[0x708] = 0;
        return;
    }
    const uint8_t *drive = spec + 564;
    const uint32_t idle = Mul(FpuCvtSW(raw::Ld16(spec, 514)), 0x3dd6774eu);
    if (DynKindIs(drive, 3) && FpuLt(Ld(car, 0x600), idle)) {
        car[0x708] = 0;
        car[0x709] = 0;
        return;
    }
    uint32_t t = Ld(car, 0x5f4);
    if (FpuLt(kOne, t))
        t = kOne;
    const uint32_t a = Ld(car, 0x5f0);
    const uint32_t share = Div(a, Add(a, Ld(car, 0x5ec)));
    uint32_t d = Sub(t, share);
    uint32_t v = FpuLt(d, 0) ? FpuNeg(d) : d;
    v = Add(v, share);
    if (car[0x626] != 1)
        v = Mul(v, kHalf);
    if (DynKindIs(drive, 3))
        v = Mul(v, kHalf);
    const bool negative = FpuLt(d, 0);
    car[0x708] = Smooth(car[0x708], ToByte(Mul(Mul(v, k127), Ld(k, 0))));
    if (negative)
        d = 0;
    uint32_t x = Sub(kOne, Div(d, Sub(kOne, share)));
    for (int i = 0; i < 4; ++i)
        x = Mul(x, x);
    x = Add(Mul(Sub(kOne, x), 0x3f199999u), 0x3ecccccc);
    if (DynKindIs(drive, 3))
        x = Mul(x, kHalf);
    const uint8_t b70a = car[0x70a];
    const uint32_t f608 = Ld(car, 0x608);
    car[0x709] = Smooth(car[0x709], ToByte(Mul(Mul(x, k127), Ld(k, 4))));
    car[0x70a] = static_cast<uint8_t>(ToByte(Mul(FpuCvtSW(b70a), Ld(k, 8))));
    St(car, 0x608, Mul(f608, Ld(k, 12)));
}

} // namespace gt4::game
