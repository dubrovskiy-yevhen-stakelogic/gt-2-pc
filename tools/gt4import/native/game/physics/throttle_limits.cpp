#include "game/physics/throttle_limits.h"

#include "ee/fpu.h"
#include "game/guest/bytes.h"
#include "game/math/libm.h"
#include "game/physics/ai_driver.h"
#include "game/physics/driver_aids.h"
#include "game/physics/engine.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline uint32_t Neg(uint32_t a) { return FpuNeg(a); }
inline bool Lt(uint32_t a, uint32_t b) { return FpuLt(a, b); }
inline bool Le(uint32_t a, uint32_t b) { return FpuLe(a, b); }
inline uint32_t I2F(int32_t v) { return FpuCvtSW(static_cast<uint32_t>(v)); }

constexpr uint32_t kOne = 0x3f800000u, kZero = 0;
constexpr uint32_t kAid = 0x00620cd8u;   // aid switch block (lui 0x62 + 3288)

int32_t S8(const GuestRam& g, uint32_t a) { return static_cast<int8_t>(g.U8(a)); }
uint32_t Entry(const GuestRam& g, uint32_t spec) { return static_cast<uint32_t>(g.U8(spec + 0x30)) * 0x54u + 0x00620478u; }
uint32_t WheelRecord(const GuestRam& g, uint32_t spec, uint32_t entry, uint32_t i, uint32_t sel) {   // 0x00360f80
    return DynWheelRecordAddress(spec, g.At(spec), g.At(entry), static_cast<int64_t>(i), sel);
}
uint32_t Hypot(uint32_t a, uint32_t b) { return FpuSqrt(Add(Mul(a, a), Mul(b, b)), nullptr); }

struct Bytes {
    GuestBytes mem;
    explicit Bytes(const GuestRam& g)
        : mem(&g, [](const void* ctx, uint32_t a, uint32_t) -> uint8_t* { return static_cast<const GuestRam*>(ctx)->At(a); }) {}
};

// 0x003f9c80($f12 slip, $f13 gain, $f14 dead zone): 1 - clamp((|slip| - dead) * gain).
uint32_t SlipScale(uint32_t f12, uint32_t f13, uint32_t f14) {
    if (Lt(f12, kZero)) f12 = Neg(f12);
    f12 = Sub(f12, f14);
    if (Lt(f12, kZero)) return kOne;
    f12 = Mul(f12, f13);
    if (Lt(kOne, f12)) return kZero;
    return Sub(kOne, f12);
}

// 0x003f9cf0(p): filter reset.
void FilterReset(const GuestRam& g, uint32_t p) {
    g.SetU32(p + 1608, 0);
    g.SetU32(p + 1604, g.U32(p + 1172));
}

// 0x003f7828(car): AI parameter aids; 0x003f77b8(car): spec aids. Both end in 0x003f9870.
void AidsAi(const GuestRam& g, uint32_t car) {
    const uint32_t params = AiParams(g, car + 20) + 36;   // 0x00463be0
    PhysTractionControl(g, car, params);
    const Bytes b(g);
    PhysDriverAids(b.mem, car, params, (g.U8(car + 1574) ^ 2u) != 0 ? 1u : 0u);
}
void AidsSpec(const GuestRam& g, uint32_t car) {
    const uint32_t params = g.U32(car + 16) + 4248;
    PhysTractionControl(g, car, params);
    const Bytes b(g);
    PhysDriverAids(b.mem, car, params, Lt(g.U32(car + 260 + 1168), 0x3dccccccu) ? 1u : 0u);
}
} // namespace

uint32_t GeoCurveNegative(const GuestRam& g, uint32_t c, uint32_t x) {
    const uint32_t xs = g.U32(c + 8), ys = g.U32(c + 4);
    if (Le(x, g.U32(xs))) return g.U32(ys);
    const int32_t last = g.S16(c) - 1;
    uint32_t f0 = g.U32(ys);
    for (int32_t i = 0; i < last;) {
        const uint32_t xi = xs + 4u * static_cast<uint32_t>(i), yi = ys + 4u * static_cast<uint32_t>(i);
        const uint32_t f4 = g.U32(yi);
        ++i;
        if (Le(kZero, f4)) return kZero;
        const uint32_t f3 = g.U32(xi + 4);
        if (!Lt(f3, x)) {
            const uint32_t x0 = g.U32(xi);
            const uint32_t t = Div(Sub(x, x0), Sub(f3, x0));
            return Add(Mul(g.U32(yi + 4), t), Mul(f4, Sub(kOne, t)));
        }
        f0 = g.U32(yi + 4);
    }
    return f0;
}

void PhysAidDemand(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260, spec = g.U32(car + 16), entry = Entry(g, spec);
    uint32_t f23 = kZero, f24 = kZero, f25 = kZero;
    if (!Le(g.U32(p + 1340), kZero)) {
        const uint32_t n = g.U8(entry + 1);
        for (uint32_t i = 0; i < n; ++i) f25 = Add(f25, g.U32(WheelRecord(g, spec, entry, i, g.U8(car + 493 + 236 * i))));
        uint32_t f12 = g.U32(p + 1128), f20 = g.U32(p + 1404);
        uint32_t f21 = g.U32(p + 1416);
        const uint32_t f3 = g.U32(p + 1340);
        if (Le(kZero, Mul(f12, f20))) {
            if (Lt(f12, kZero)) {
                f12 = Neg(f12);
                f20 = Neg(f20);
                f21 = Neg(f21);
            }
            const uint32_t f1 = Div(Mul(f3, LibmSin(f12)), g.U32(spec + 24));
            if (Lt(kZero, f1)) {
                uint32_t f2 = g.U32(p + 1364);
                if (Lt(f2, kZero)) f2 = Neg(f2);
                f2 = Div(f2, f25);
                if (Lt(0x3e4ccccc, f2)) {
                    if (Lt(kZero, Mul(f21, f20))) f20 = Add(f20, Mul(f21, 0x3f000000u));
                    if (Lt(f20, f1)) f24 = Sub(kOne, Div(f20, f1));
                }
            }
            const uint32_t kind0 = g.U8(p + 1126);
            if (kind0 - 1u >= 2u && g.U8(p + 1127) == 0 && S8(g, car + 85) != 0 && g.U8(kAid + 308) != 0) {
                f24 = Mul(f24, g.U32(0x006202a4u));
                if (Lt(kOne, f24)) f24 = kOne;
            }
        }
        const uint32_t kind = g.U8(p + 1126);
        const bool racing = kind - 1u < 2u || g.U8(p + 1127) != 0;
        if (!racing) {
            for (uint32_t i = 0; i < n; ++i)
                if (S8(g, entry + 60 + i) < 0) {
                    uint32_t f0 = g.U32(car + 408 + 236 * i);
                    if (Lt(f0, kZero)) f0 = Neg(f0);
                    if (Lt(f23, f0)) f23 = f0;
                }
            uint32_t f6 = Mul(Hypot(f3, g.U32(p + 1344)), 0x3c9374bdu);
            if (Lt(kOne, f6)) f6 = kOne;
            const uint32_t deg = 0x3c8efa34u;
            const uint32_t a1 = Mul(I2F(g.U8(kAid + 221)), deg), a2 = Mul(I2F(g.U8(kAid + 222)), deg);
            const uint32_t f5 = Add(Mul(f6, Sub(a2, a1)), a1);
            if (Le(f5, f23)) {
                const uint32_t f4 = Sub(f23, f5);
                const uint32_t b1 = Mul(I2F(g.U8(kAid + 223)), 0x3dccccccu), b2 = Mul(I2F(g.U8(kAid + 224)), 0x3dccccccu);
                const uint32_t f2 = Sub(0x3fc90fd9u, f5);
                f23 = Div(Mul(Add(Mul(f6, Sub(b2, b1)), b1), f4), f2);
                if (S8(g, car + 85) != 0 && g.U8(kAid + 309) != 0) f23 = Mul(f23, g.U32(0x006202a8u));
                if (Lt(kOne, f23)) f23 = kOne;
            }
        } else {
            uint32_t f1 = Hypot(f3, g.U32(p + 1344));
            if (!Lt(f1, 0x40de38e2u)) {
                uint32_t f2 = g.U32(p + 1364);
                f1 = Mul(f1, g.U32(p + 1404));
                if (!Le(kZero, Mul(f1, f2))) {
                    if (Lt(f1, kZero)) f1 = Neg(f1);
                    if (Lt(f2, kZero)) f2 = Neg(f2);
                    f1 = Sub(f1, f2);
                    if (Lt(f1, kZero)) f1 = kZero;
                    f23 = Div(Add(f1, f1), f25);
                }
            }
        }
    }
    const uint32_t dt = g.U32(car + 1356);
    if (g.U8(kAid + 310) != 0) {
        uint32_t v = g.U32(p + 1140);
        const uint32_t f0 = Mul(Sub(Mul(Sub(f24, g.U32(p + 1136)), 0x43fa0000u), Mul(v, 0x41a00000u)), dt);
        v = Add(v, f0);
        g.SetU32(p + 1140, v);
        f24 = Add(g.U32(p + 1136), Mul(v, dt));
    }
    if (g.U8(kAid + 311) != 0) {
        uint32_t v = g.U32(p + 1148);
        const uint32_t f0 = Mul(Sub(Mul(Sub(f23, g.U32(p + 1144)), 0x43fa0000u), Mul(v, 0x41a00000u)), dt);
        v = Add(v, f0);
        g.SetU32(p + 1148, v);
        f23 = Add(g.U32(p + 1144), Mul(v, dt));
    }
    g.SetU32(p + 1144, f23);
    g.SetU32(p + 1136, f24);
}

void PhysTractionControl(const GuestRam& g, uint32_t car, uint32_t params) {
    const uint32_t p = car + 260, spec = g.U32(car + 16), drive = spec + 564;
    const uint8_t on = FpuEq(g.U32(params + 32), kZero) ? 0 : 1;   // 0x003f9cd0
    g.SetU8(p + 1529, on);
    if (!on) {
        FilterReset(g, p);
        return;
    }
    uint32_t f23 = kOne;
    if (g.U8(kAid + 279) == 0) f23 = SlipScale(g.U32(p + 1420), g.U32(params + 36), g.U32(params + 40));
    if (Le(g.U32(p + 1256), kZero)) return;
    if (g.U8(p + 1314) == 0) {
        FilterReset(g, p);
        return;
    }
    if (!Lt(kZero, g.U32(p + 1172))) return;
    const uint32_t entry = Entry(g, spec);
    uint32_t f20 = kOne, f21 = kOne, f22 = kOne;
    uint32_t n = g.U8(entry + 1);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t kind = g.U8(drive);
        const int32_t e = S8(g, entry + 60 + i);
        bool use;
        if (kind == 1) use = e > 0;
        else if (kind == 0 || (kind >= 5 && kind < 8)) use = e < 0;
        else use = true;
        if (!use) continue;
        const uint32_t w = car + 356 + 236 * i;
        if (!Lt(kZero, g.U32(w + 72))) continue;
        const uint32_t f2 = g.U32(w + 56);
        if (!Lt(f2, f21)) continue;
        f21 = f2;
        const uint32_t rec = WheelRecord(g, spec, entry, i, g.U8(w + 137));
        f22 = g.U32(w + 60);
        f20 = g.U32(rec + 356);
        if (g.U8(kAid + 279) == 1) {
            const uint32_t f0 = GeoCurveNegative(g, rec + 368, g.U32(w + 92));
            if (Lt(f20, f0)) f20 = f0;
        }
        n = g.U8(entry + 1);
    }
    if (g.U8(kAid + 279) == 0) f20 = Mul(f20, f23);
    f20 = Mul(f20, g.U32(params + 44));
    if ((g.U32(p + 1124) & 0xffff0000u) == 0x10000u) f20 = Mul(f20, g.U32(0x006220e0u + 4u * g.U8(car + 129)));   // 0x003f1e40
    const uint32_t f5 = g.U32(p + 1340);
    if (g.U8(kAid + 326) != 0) {
        const uint32_t f6 = 0x4031c71bu;
        const uint32_t f4 = Mul(I2F(g.U8(kAid + 327)), f6);
        if (Lt(f4, f5)) {
            const uint32_t f1 = Mul(I2F(g.U8(kAid + 328)), f6);
            uint32_t f2 = Add(Mul(I2F(g.U8(kAid + 329)), 0x3c23d70au), kOne);
            if (Lt(f5, f1)) f2 = Mul(f2, Div(Sub(f5, f4), Sub(f1, f4)));
            f20 = Mul(f20, f2);
        }
    }
    uint32_t f1 = Add(Mul(Sub(f21, f20), Mul(g.U32(params + 32), f22)), kOne);
    if (Lt(f1, kZero)) f1 = kZero;
    else if (Lt(kOne, f1)) f1 = kOne;
    if (Lt(f5, 0x41de38e2u)) {
        if (Lt(f1, kOne)) g.SetU8(p + 1529, 2);
        g.SetU32(p + 1172, Mul(g.U32(p + 1172), f1));
        FilterReset(g, p);
        return;
    }
    const uint32_t target = Mul(Mul(g.U32(p + 1172), f1), 0x3f8cccccu);
    const uint32_t k = 0x3c888888u;
    uint32_t rate = g.U32(p + 1608);
    rate = Add(rate, Mul(Sub(Mul(Sub(target, g.U32(p + 1604)), 0x43fa0000u), Mul(rate, 0x42480000u)), k));
    g.SetU32(p + 1608, rate);
    const uint32_t f0 = Add(g.U32(p + 1604), Mul(rate, k));
    g.SetU32(p + 1604, f0);
    const uint32_t thr = g.U32(p + 1172);
    if (Lt(thr, f0)) {
        g.SetU32(p + 1604, thr);
        g.SetU32(p + 1608, 0);
    } else if (Lt(f0, kZero)) {
        g.SetU32(p + 1604, kZero);
        g.SetU32(p + 1608, kZero);
    }
    if (Lt(g.U32(p + 1604), g.U32(p + 1172))) {
        g.SetU8(p + 1529, 2);
        g.SetU32(p + 1172, g.U32(p + 1604));
    }
}

namespace {
// 0x003f7880 without its stack output: returns 0 / 1 / 2 and the value the original leaves in *out.
uint32_t LimiterCore(const GuestRam& g, uint32_t car, uint32_t* value) {
    const uint32_t p = car + 260;
    if (g.S16(p + 1196) > 0) return 0;
    if (g.U8(p + 1127) != 1) return 0;
    const uint32_t cond = g.U32(car + 4);
    uint32_t s0 = g.U8(cond + 0xf818u + 110);
    if (s0 == 0) {
        // conductor vf06 (vtable +0x30): 0x00358248 returns 0 -> per-car byte; DynamicsConductorFreeRun 0x003f5518
        // returns 1 (time trial) -> byte 0
        const uint32_t query = g.U32(g.U32(cond + 0x10140u) + 0x30 + 4);
        const bool one = query == 0x003f5518u || query == 0x003f5fa0u;
        s0 = g.U8(cond + 0xf866u + (one ? 0u : g.U8(p + 1088)));
        if (s0 == 0) return 0;
    }
    *value = s0;
    const uint32_t len = g.U32(g.U32(g.U32(g.U32(cond + 0xcbd8u) + 4) + 220) + 20);   // 0x0034c230
    if (Lt(Mul(I2F(static_cast<int32_t>(s0 * 3u)), 0x3e8e38e3u), Sub(len, g.U32(p + 1188)))) return 1;
    *value = 0;
    return 2;
}
} // namespace

uint32_t PhysSpeedLimiter(const GuestRam& g, uint32_t car, uint32_t out) {
    uint32_t v = 0;
    const uint32_t r = LimiterCore(g, car, &v);
    if (out && r != 0) g.SetU32(out, v);
    return r;
}

bool PhysThrottleLimitsAccepts(const GuestRam& g, uint32_t car) {
    const uint32_t cvt = g.U32(g.U32(car + 4) + 0x10140u);
    const uint32_t query = g.U32(cvt + 0x30 + 4);
    return (query == 0x00358248u || query == 0x003f5518u || query == 0x003f5fa0u) && g.S16(cvt + 0x30) == 0;
}

bool PhysThrottleLimits(const GuestRam& g, uint32_t car) {
    if (!PhysThrottleLimitsAccepts(g, car)) return false;
    const uint32_t p = car + 260;
    PhysAidDemand(g, car);
    g.SetU8(p + 1529, 0);
    g.SetU8(p + 1528, 0);
    const int32_t k = S8(g, p + 1126);
    if (k < 3) {
        if (k > 0) {
            AidsAi(g, car);
            g.SetU8(p + 1529, 0);
            g.SetU8(p + 1528, 0);
        } else if (k == 0) {
            if (g.U8(p + 1127) != 0 && g.U16(p + 1210) == 0) {
                AidsAi(g, car);
                const uint32_t params = g.U32(car + 16) + 4248;
                g.SetU8(p + 1529, FpuEq(g.U32(params + 32), kZero) ? 0 : 1);
                const Bytes b(g);
                g.SetU8(p + 1528, static_cast<uint8_t>(PhysAidRequested(b.mem, g.At(params))));
            } else {
                AidsSpec(g, car);
            }
        }
    }
    const uint32_t s2 = g.U32(car + 4) + 0xf818u;
    uint32_t s0 = S8(g, p + 1126) == 2 ? g.U8(s2 + 67) : g.U8(s2 + 66);
    {   // 0x0035fc68: countdown p +1550
        const uint32_t v = g.U16(p + 1550);
        g.SetU16(p + 1550, static_cast<uint16_t>(v - (v != 0 ? 1u : 0u)));
        if (v != 0) {
            const uint32_t lim = g.U8(s2 + 75);
            if (s0 == 0 || lim < s0) s0 = lim;
        }
    }
    if (Lt(kZero, g.U32(p + 1228)) && Le(g.U32(p + 1232), kZero)) {   // 0x00354e68
        const uint32_t lim = g.U8(s2 + 76);
        if (s0 == 0 || lim < s0) s0 = lim;
    }
    if (S8(g, p + 1475) != 0) s0 = 10;
    {   // 0x003f7880(car, sp): the limit word lives in the dead frame; the native keeps it in a local.
        uint32_t v = 0;
        if (LimiterCore(g, car, &v) == 1) s0 = v;
    }
    if (s0 != 0) {
        const uint32_t f = AiThrottleForSpeed(g, car, Mul(I2F(static_cast<int32_t>(s0)), 0x3e8e38e3u));
        if (Lt(f, g.U32(p + 1172))) g.SetU32(p + 1172, f);
    }
    if (g.U8(p + 1253) & 2) {
        const int32_t kk = S8(g, p + 1126);
        if ((kk == 0 || kk == 3) && g.U8(p + 1127) == 0) {
            uint32_t f3 = AiThrottleForSpeed(g, car, g.U32(p + 1340));
            const uint32_t s = g.U32(p + 1420);
            uint32_t f0 = Sub(Mul(Mul(s, s), 0x3fc00000u), 0x3e199999u);
            if (Lt(kOne, f0)) f0 = kOne;
            else if (Lt(f0, kZero)) f0 = kZero;
            f3 = Mul(f3, f0);
            if (Lt(g.U32(p + 1160), f3)) g.SetU32(p + 1172, f3);
        }
    }
    return true;
}

} // namespace gt4::game::physics
