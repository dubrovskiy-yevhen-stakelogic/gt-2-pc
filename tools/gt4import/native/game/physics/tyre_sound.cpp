#include "game/physics/tyre_sound.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/car_step.h"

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

constexpr uint32_t kOne = 0x3f800000u;
constexpr uint32_t kParams = 0x006224b0u, kCurves = 0x00843a40u, kLoadRamp = 0x00844050u;

// Surface class -> sound group (jump table 0x0069f7b0 over classes 2..22).
int Group(uint8_t cls) {
    switch (cls) {
    case 2: case 3: case 4: case 5: case 13: case 14: return 1;
    case 6: case 20: case 21: case 22: return 2;
    default: return 0;
    }
}

// Curve {s16 n, xs*, ys*} at a guest address, evaluated with 0x00359830.
uint32_t CurveAt(const GuestBytes& mem, uint32_t header, uint32_t x) {
    const int16_t n = static_cast<int16_t>(mem.U16(header));
    const uint32_t span = 4u * static_cast<uint32_t>(n > 0 ? n : 1) + 8u;
    const uint8_t* xs = mem.At(mem.U32(header + 4) - 4, span) + 4;
    const uint8_t* ys = mem.At(mem.U32(header + 8) - 4, span) + 4;
    return GeoCurveLinear(GeoCurve{n, xs, ys}, x);
}

// One value: |curve(a)|, |curve(b)| combined as sqrt(a^2 + b^2) plus the slope term above the threshold.
// `set` = byte offset of the curve set in the block (0, 0x210, 0x420); `flags` = byte offsets of the two selectors.
struct Pair {
    uint32_t root;    // sqrt(a^2 + b^2) [+ slope * (w[+0x40] - threshold)]
    uint32_t extra;   // offset float (B + 12)
};
Pair Evaluate(const GuestBytes& mem, int group, uint32_t set, int flagA, int flagB, uint32_t lat, uint32_t lon,
              uint32_t slipA, uint32_t slipB, uint32_t w40) {
    const uint32_t params = kParams + 40u * static_cast<uint32_t>(group);
    const uint32_t a = CurveAt(mem, kCurves + set + 132u * group, mem.U8(params + flagA) ? lon : lat);
    const uint32_t b0 = mem.U8(params + flagB) ? slipA : slipB;
    const uint32_t B = kCurves + set + 0x4c + 132u * group;
    const uint32_t b = CurveAt(mem, B, b0);
    const uint32_t over = Sub(w40, mem.U32(B + 16));
    uint32_t root = FpuSqrt(Add(Mul(b, b), Mul(a, a)), nullptr);
    if (FpuLt(0, over)) root = Add(root, Mul(over, mem.U32(B + 20)));
    return {root, mem.U32(B + 12)};
}
} // namespace

void PhysTyreSound(const GuestBytes& mem, uint32_t car) {
    const uint8_t* spec = mem.At(mem.U32(car + 0x10), 0x40);
    const uint8_t* entry = mem.At(0x00620478u + 84u * spec[0x30], 84);
    uint32_t total = 0;
    for (int i = 0; i < entry[1]; ++i) {
        uint8_t* w = mem.At(car + 356 + 236 * i, 236);
        if (!FpuEq(Ld(w, 72), 0)) {
            w[179] = 6;
        } else if (w[179] != 0) {
            w[179] = static_cast<uint8_t>(w[179] + 255);
        }
        if (w[179] == 0) {
            St(w, 188, 0);
            St(w, 184, kOne);
            St(w, 180, 0);
            continue;
        }
        const uint8_t cls = w[137];
        int group = Group(cls);
        const uint32_t lat = Abs(Ld(w, 52));
        uint32_t lon;
        {
            const uint32_t s = Ld(w, 0);
            const uint32_t c = Mul(LibmCos(s), Ld(w, 44));
            const uint32_t n = Mul(LibmSin(s), Ld(w, 40));
            lon = Abs(Add(c, n));
        }
        const uint32_t slipB = Ld(w, 56);
        const uint32_t rim = Ld(w, 32);
        uint32_t slipA;
        {
            const uint32_t s = Ld(w, 0);
            const uint32_t c = Mul(LibmCos(s), Ld(w, 40));
            const uint32_t n = Mul(LibmSin(s), Ld(w, 44));
            const uint32_t v = Sub(c, n);
            slipA = Sub(v, rim);
            if (FpuLt(v, 0)) slipA = FpuNeg(slipA);
        }
        const uint32_t w40 = Ld(w, 64);
        if (cls == 1 || cls == 10 || cls == 11 || cls == 21) {
            uint32_t share = Sub(Div(Ld(w, 72), 0x45191fffu), 0x3e800000u);
            if (FpuLt(share, 0)) share = 0;
            else if (FpuLt(kOne, share)) share = kOne;
            const uint32_t speed = Abs(rim);
            uint32_t f = Mul(Sub(speed, 0x3fb1c71bu), 0x3e1374bdu);
            if (FpuLt(f, 0)) f = 0;
            else if (FpuLt(kOne, f)) f = kOne;
            const uint8_t* ramp = mem.At(kLoadRamp, 20);
            St(w, 180, Mul(Mul(f, share), Ld(ramp, 0)));
            const uint32_t lo = Ld(ramp, 4);
            uint32_t v;
            if (FpuLe(speed, lo)) {
                v = Ld(ramp, 8);
            } else {
                const uint32_t hi = Ld(ramp, 12);
                if (FpuLe(hi, speed)) {
                    v = Ld(ramp, 16);
                } else {
                    const uint32_t y0 = Ld(ramp, 8);
                    v = Add(y0, Div(Mul(Sub(speed, lo), Sub(Ld(ramp, 16), y0)), Sub(hi, lo)));
                }
            }
            St(w, 184, v);
        } else {
            bool changed = false;
            const Pair p1 = Evaluate(mem, group, 0, 0, 31, lat, lon, slipA, slipB, w40);
            uint32_t v1 = p1.root;
            if (!FpuEq(v1, 0)) v1 = Add(v1, p1.extra);
            if (FpuEq(Ld(w, 180), p1.extra) && !FpuEq(v1, p1.extra)) changed = true;
            St(w, 180, v1);
            // Second value: offset + sqrt, then the slope term (no zero test).
            uint32_t v2;
            {
                const uint32_t params = kParams + 40u * static_cast<uint32_t>(group);
                const uint32_t a = CurveAt(mem, kCurves + 0x210 + 132u * group, mem.U8(params + 160) ? lon : lat);
                const uint32_t B = kCurves + 0x210 + 0x4c + 132u * group;
                const uint32_t b = CurveAt(mem, B, mem.U8(params + 191) ? slipA : slipB);
                const uint32_t over = Sub(w40, mem.U32(B + 16));
                v2 = Add(mem.U32(B + 12), FpuSqrt(Add(Mul(b, b), Mul(a, a)), nullptr));
                if (FpuLt(0, over)) v2 = Add(v2, Mul(over, mem.U32(B + 20)));
            }
            if (changed && (i & 1)) v2 = Mul(v2, 0x3f400000u);
            St(w, 184, v2);
        }
        if (cls == 12) group = 1;
        const Pair p3 = Evaluate(mem, group, 0x420, 320, 351, lat, lon, slipA, slipB, w40);
        uint32_t v3 = p3.root;
        if (cls == 8) v3 = 0;
        if (!FpuEq(v3, 0)) v3 = Add(v3, p3.extra);
        if (FpuLt(kOne, v3)) v3 = kOne;
        St(w, 188, v3);
        if (group != 0) total = Add(total, v3);
    }
    const uint32_t c4 = mem.U32(car + 4);
    const uint8_t mode = mem.U8(c4 + 0xcbdd);   // 0x0034c968: byte car[+4][+0xcbdd], 255 -> 0
    if (mode == 255 || mode == 0) total = Mul(total, 0x40800000u);
    const uint32_t d = Mul(Mul(total, 0x3a03126eu), mem.U32(car + 0x54c));
    PhysDistanceCounterD(mem.At(car + 0x6dc, 24), d);
}

} // namespace gt4::game
