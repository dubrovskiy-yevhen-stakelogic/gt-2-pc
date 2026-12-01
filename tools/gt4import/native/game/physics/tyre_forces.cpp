#include "game/physics/tyre_forces.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/drivetrain.h"
#include "game/physics/engine.h"
#include "game/race/ai_params.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kMinusOne = 0xbf800000u, kPi = 0x40490fdau, kTwoPi = 0x40c90fdau;

uint32_t CurveAt(const GuestBytes& mem, uint32_t header, uint32_t x) {
    const int16_t n = static_cast<int16_t>(mem.U16(header));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(header + 4) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(header + 8) - 4, span) + 4;
    return GeoCurveLinear(GeoCurve{n, xs, ys}, x);
}

// Steering-assist override of w[0] (word 0x00845bf0: 1 adds w[+0x1c], 2 replaces it).
void AssistSteer(const GuestBytes& mem, uint8_t* w) {
    const uint32_t mode = mem.U32(0x00845bf0u);
    if (mode == 1) St(w, 0, Add(Ld(w, 0), Ld(w, 28)));
    else if (mode == 2) St(w, 0, Ld(w, 28));
}
} // namespace

void PhysTyreSlip(const GuestBytes& mem, uint32_t car) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t specAddress = Ld(c, 0x10);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    uint32_t sum = 0;
    int count = 0;
    for (uint32_t i = 0; i < entry[1]; ++i) {
        uint8_t* w = c + 356 + 236 * i;
        const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, i, w[137]);
        const uint8_t* r = mem.At(rec, 492);
        St(w, 52, 0);
        if (FpuEq(Ld(w, 96), 0)) {
            St(w, 104, 0);
            St(w, 108, 0);
            continue;
        }
        const uint32_t vy = Ld(w, 40), dir = Ld(w, 48), steer = Ld(w, 0);
        AssistSteer(mem, w);
        uint32_t a = Ld(w, 0);
        if (FpuLt(vy, 0)) a = Add(a, kPi);
        const uint32_t slip = GeoAngleDiffRadians(a, dir);
        St(w, 52, slip);
        uint8_t sign[4];
        uint32_t x;
        if (r[473] != 0) {
            const uint32_t s0 = Ld(w, 0);
            x = Mul(Add(Mul(LibmCos(s0), Ld(w, 44)), Mul(LibmSin(s0), Ld(w, 40))), Ld(spec, 4044));
            St(sign, 0, kOne);
            if (FpuLt(x, 0)) {
                x = FpuNeg(x);
                St(sign, 0, kMinusOne);
            }
            if (r[474] == 0 && FpuLt(Ld(w, 32), 0)) St(sign, 0, FpuNeg(Ld(sign, 0)));
        } else {
            x = PhysFoldAngle(sign, slip);
            if (r[474] == 1 && FpuLt(Ld(w, 32), 0)) St(sign, 0, FpuNeg(Ld(sign, 0)));
        }
        if (i < entry[1] && static_cast<int8_t>(entry[60 + i]) > 0) {
            sum = Add(sum, x);
            ++count;
        }
        const uint32_t grip = CurveAt(mem, rec + 108, x);
        St(w, 92, grip);
        uint32_t lat = Mul(Ld(sign, 0), grip);
        uint32_t camber = 0;
        if (static_cast<int8_t>(entry[68 + i]) == 2) {
            uint32_t d = Sub(Ld(c, 0x670), Ld(c, 0x67c));
            d = entry[28 + i] == 1 ? Add(d, Ld(w, 4)) : Sub(d, Ld(w, 4));
            d = Div(d, Mul(mem.U32(0x00620764u), 0x3c8efa34u));
            if (FpuLt(kOne, d)) d = kOne;
            else if (FpuLt(d, kMinusOne)) d = kMinusOne;
            camber = Mul(d, FpuNeg(mem.U32(0x00620768u)));
        }
        if (r[473] == 0) {
            camber = Mul(camber, Ld(w, 96));
            lat = Mul(lat, Ld(w, 96));
        }
        const uint32_t limit = Ld(w, 88), scale = Ld(w, 76);
        if (r[474] == 1) {
            if (FpuLt(limit, lat)) lat = limit;
            else if (FpuLt(lat, FpuNeg(limit))) lat = FpuNeg(limit);
            St(w, 104, Mul(lat, scale));
            St(c, 0x534 + 4 * i, Mul(camber, scale));
            St(w, 108, 0);
        } else {
            uint32_t lon = CurveAt(mem, rec + 188, x);
            if (r[473] == 0) lon = Mul(lon, Ld(w, 96));
            const uint32_t mag = FpuSqrt(Add(Mul(lat, lat), Mul(lon, lon)), nullptr);
            if (FpuLt(limit, mag)) {
                const uint32_t k = Div(limit, mag);
                lon = Mul(lon, k);
                lat = Mul(lat, k);
            }
            St(w, 104, Mul(lat, scale));
            St(c, 0x534 + 4 * i, Mul(camber, scale));
            St(w, 108, Mul(lon, scale));
        }
        St(w, 0, steer);
    }
    if (mem.U8(0x00623e52u) != 0) {
        if (count < 2) St(c, 0x570, sum);
        else St(c, 0x570, Div(sum, FpuCvtSW(static_cast<uint32_t>(count))));
    }
}

uint32_t PhysWheelScrub(const uint8_t* w) {
    if (FpuEq(Ld(w, 76), 0)) return 0;
    const uint32_t rim = Ld(w, 32);
    const uint32_t rel = Sub(Ld(w, 40), rim);
    if (FpuLt(rim, 0xbfb1c71bu)) return 0;
    if (FpuLt(0x3fb1c71bu, rim)) return 0;
    if (FpuLt(rel, 0xbf0e38e3u)) return 0;
    if (FpuLt(0x3f0e38e3u, rel)) return 0;
    const uint32_t s0 = Ld(w, 0);
    const uint32_t v = Add(Mul(LibmCos(s0), Ld(w, 44)), Mul(LibmSin(s0), Ld(w, 40)));
    if (FpuLt(0x3f8e38e3u, v)) return 0;
    if (FpuLt(v, 0xbf8e38e3u)) return 0;
    const uint32_t a = LibmSin(Mul(v, 0x4034f4abu));
    const uint32_t b = LibmCos(Mul(rim, 0x3f90c3bcu));
    return Mul(Mul(a, b), Ld(w, 76));
}

void PhysBodyForces(const GuestBytes& mem, uint32_t car, int64_t stopped) {
    uint8_t* c = mem.At(car, 0x10a0);
    const uint32_t specAddress = Ld(c, 0x10);
    const uint8_t* spec = mem.At(specAddress, 0x10e0);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    const uint32_t dt = Ld(c, 0x54c);
    if (stopped != 0) {
        St(c, 0x690, 0);
        St(c, 0x658, 0);
        for (uint32_t i = 0; i < entry[1]; ++i) St(c, 568 + 236 * i, 0);
        return;
    }
    uint32_t fy = 0, moment = 0;
    for (uint32_t i = 0; i < entry[1]; ++i) {
        uint8_t* w = c + 356 + 236 * i;
        const uint32_t steer = Ld(w, 0);
        AssistSteer(mem, w);
        const uint32_t drive = Add(Ld(w, 112), Ld(w, 116));
        const uint32_t lat = Ld(w, 104);
        uint32_t ax, ay;
        if (w[221] == 1) {
            const uint32_t s0 = Ld(w, 0);
            ax = Mul(FpuNeg(LibmCos(s0)), lat);
            ay = Mul(FpuNeg(LibmSin(s0)), lat);
        } else {
            const uint32_t d = Ld(w, 48);
            const uint32_t nc = FpuNeg(LibmCos(d)), sn = LibmSin(d);
            const uint32_t lon = Ld(w, 108);
            ax = Add(Mul(nc, lat), Mul(sn, lon));
            ay = Add(Mul(FpuNeg(sn), lat), Mul(nc, lon));
        }
        const uint32_t s0 = Ld(w, 0);
        const uint32_t align = Ld(c, 0x534 + 4 * i);
        ax = Add(ax, Mul(FpuNeg(LibmCos(s0)), align));
        ay = Add(ay, Mul(FpuNeg(LibmSin(s0)), align));
        const uint32_t scrub = PhysWheelScrub(w);
        ax = Sub(ax, Mul(LibmCos(s0), scrub));
        ay = Sub(ay, Mul(LibmSin(s0), scrub));
        ax = Sub(ax, Mul(LibmSin(s0), drive));
        ay = Add(ay, Mul(LibmCos(s0), drive));
        St(w, 212, ax);
        fy = Add(fy, ax);
        const int k = entry[44 + i];
        uint32_t lever = Ld(spec, 40 + 4 * k);
        const uint8_t m = entry[28 + i];
        if (m == 0) lever = FpuNeg(lever);
        else if (m != 1) lever = 0;
        const uint32_t arm = Ld(spec, 16 + 4 * k);
        const int8_t side = static_cast<int8_t>(entry[60 + i]);
        uint32_t fwd = arm;
        if (!(side > 0)) fwd = side < 0 ? FpuNeg(arm) : 0;
        const uint32_t t = Sub(Mul(lever, ay), Mul(fwd, ax));
        St(w, 0, steer);
        moment = Add(moment, t);
    }
    St(c, 0x68c, Mul(moment, Ld(spec, 280)));
    PhysFollower(c + 260);
    uint32_t yaw = Add(Ld(c, 0x680), Mul(Ld(c, 0x68c), dt));
    St(c, 0x680, yaw);
    if (FpuLt(kTwoPi, yaw)) St(c, 0x680, kTwoPi);
    else if (FpuLt(yaw, FpuNeg(kTwoPi))) St(c, 0x680, FpuNeg(kTwoPi));
    const uint32_t accel = Div(fy, Ld(c, 0x5d8));
    St(c, 0x658, accel);
    uint32_t grip = 0;
    const GuestWords words = mem.Words();
    for (uint32_t i = 0; i < entry[1]; ++i) {
        const uint8_t cls = c[493 + 236 * i];
        const uint32_t rec = DynWheelRecordAddress(specAddress, spec, entry, i, cls);
        uint32_t g = mem.U32(rec + 4u * cls + 8);
        g = Mul(g, RaceAiGripScale(words, car, cls));
        g = Mul(g, mem.U32(rec));
        grip = Add(grip, g);
    }
    St(c, 0x690, Div(Mul(accel, FpuCvtSW(entry[1])), grip));
}

} // namespace gt4::game
