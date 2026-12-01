#include "game/physics/ai_driver.h"

#include "game/race/ai_params.h"

#include "ee/fpu.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/physics/engine.h"
#include "game/physics/ai_line.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }   // mul.s fd, fs, ft -> Mul(fs, ft)
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline uint32_t Sqrt(uint32_t a) { return FpuSqrt(a, nullptr); }
constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u;
constexpr uint32_t kGlobalFlags = 0x00623e50u;   // AI tuning block (bytes +0 / +4 / +5, floats +0x24 / +0x44 ...)

uint32_t Car(const GuestRam& g, uint32_t drv) { return g.U32(drv + 0xe8); }
uint32_t SpecEntry(const GuestRam& g, uint32_t spec) {   // 0x00359510: 0x00620478 + 84 * spec[+0x30]
    return 0x00620478u + 84u * g.U8(spec + 0x30);
}
} // namespace

uint32_t AiParams(const GuestRam& g, uint32_t drv) { return gt4::game::RaceAiParams(g.Words(), drv); }   // gt4game

uint32_t AiSpeedCurve(const GuestRam& g, uint32_t p, uint32_t v) {
    if (FpuLe(v, 0)) return g.U32(p + 0x1c);
    const uint32_t x = Mul(g.U32(p + 0x18), v);
    if (FpuLe(kOne, x)) return g.U32(p + 0x20);
    const uint32_t lo = g.U32(p + 0x1c);
    return Add(lo, Mul(x, Sub(g.U32(p + 0x20), lo)));
}

void AiResetOutputs(const GuestRam& g, uint32_t drv) {
    const uint32_t car = Car(g, drv);
    const uint32_t v = g.U32(car + 0x56c);
    g.SetU32(drv + 0x34, 0);
    g.SetU32(drv + 0x30, v);
    g.SetU32(drv + 0x38, 0);
    g.SetU8(drv + 0x3e, 0);
    g.SetU16(drv + 0x3c, 0);
    if (g.U8(kGlobalFlags + 4) != 0) return;
    const uint32_t f1 = g.U32(drv + 0x2c), f2 = g.U32(drv + 0x34);
    if (FpuLt(f2, f1)) {
        const uint32_t f0 = Sub(f1, g.U32(car + 0x54c));
        g.SetU32(drv + 0x2c, f0);
        if (FpuLt(f0, f2)) g.SetU32(drv + 0x2c, f2);
    }
}

uint32_t AiRatioClamp(uint32_t a, uint32_t b, uint32_t base, uint32_t k) {
    const uint32_t d = Sub(a, b);
    const uint32_t lo = 0xc031c71bu, hi = 0x4031c71bu;   // -/+ 2.7777777
    uint32_t f0;
    if (FpuLt(d, lo)) f0 = Mul(k, lo);
    else if (FpuLt(hi, d)) f0 = Mul(k, hi);
    else f0 = Mul(k, d);
    f0 = Add(base, f0);
    if (FpuLt(kOne, f0)) return kOne;
    if (FpuLt(f0, 0)) return 0;
    return f0;
}

void AiCornerThrottle(const GuestRam& g, uint32_t drv, uint32_t f12, uint32_t f13) {
    uint32_t f20 = f12;
    const uint32_t car = Car(g, drv);
    const uint32_t c104 = car + 0x104;
    const uint32_t r = AiRatioClamp(g.U32(c104 + 0x53c), Sub(f20, 0x3f0e38e3u), 0x3f400000u, f13);
    g.SetU32(drv + 0x34, r);
    const uint8_t mode = g.U8(drv + 0x1e);
    if (static_cast<uint8_t>(mode + 253) >= 2) {
        const uint8_t st = g.U8(c104 + 0x467);
        if (static_cast<uint8_t>(st + 254) >= 3) f20 = Add(f20, 0x40b1c71bu);
    }
    const uint32_t f1 = g.U32(drv + 0x34);
    if (FpuEq(f1, 0) && FpuLt(f20, g.U32(c104 + 0x53c))) g.SetU32(drv + 0x38, kOne);
    if (FpuEq(f1, kOne)) return;
    if (!FpuEq(f1, 0)) g.SetU16(drv + 0x3c, 12);
}

void AiSteerToward(const GuestRam& g, uint32_t drv, uint32_t target) {
    const uint32_t dt = g.U32(Car(g, drv) + 0x54c);
    const uint32_t p = AiParams(g, drv);
    const uint32_t f1 = g.U32(drv + 0x30);
    const uint32_t step = Mul(g.U32(p + 0x60), dt);
    if (FpuLt(f1, target)) {
        const uint32_t f0 = Add(f1, step);
        g.SetU32(drv + 0x30, f0);
        if (FpuLt(target, f0)) g.SetU32(drv + 0x30, target);
    } else if (FpuLt(target, f1)) {
        const uint32_t f0 = Sub(f1, step);
        g.SetU32(drv + 0x30, f0);
        if (FpuLt(f0, target)) g.SetU32(drv + 0x30, target);
    }
}

void AiCoast(const GuestRam& g, uint32_t drv) {
    AiResetOutputs(g, drv);
    AiSteerToward(g, drv, 0);
    g.SetU32(drv + 0x34, 0);
    g.SetU32(drv + 0x38, 0);
}

uint32_t AiThrottleForSpeed(const GuestRam& g, uint32_t car, uint32_t v) {
    const uint32_t c = car + 0x104;
    const uint32_t spec = g.U32(car + 0x10);
    const uint32_t x = Add(v, 0x3e0e38e3u);
    uint32_t speed = g.U32(c + 0x53c);
    if (g.U8(c + 0x520) == 0) speed = FpuNeg(speed);
    const uint32_t a = g.U32(c + 0x4e8), b = g.U32(c + 0x4ec);
    const uint32_t sum = Add(a, b);
    if (FpuLe(sum, 0)) return kOne;
    const uint32_t e = Div(Sub(speed, x), 0x3fb1c71bu);
    const uint32_t gear = g.U32(spec + 0x29c + 4u * g.U8(c + 0x520));
    const uint32_t num = Add(g.U32(c + 0x5bc), Mul(b, gear));
    const uint32_t r = Sub(Div(num, Mul(sum, gear)), e);
    if (FpuLt(kOne, r)) return kOne;
    if (FpuLt(r, 0)) return 0;
    return r;
}

uint64_t AiStopCheck(const GuestRam& g, uint32_t drv, uint32_t f12) {
    const uint32_t car = Car(g, drv);
    const uint32_t c = car + 0x104;
    AiResetOutputs(g, drv);
    AiSteerToward(g, drv, f12);
    g.SetU32(drv + 0x34, 0);
    const uint32_t vx = g.U32(c + 0x544), vy = g.U32(c + 0x548), vz = g.U32(c + 0x54c);
    const uint32_t wx = g.U32(c + 0x57c), wy = g.U32(c + 0x584), wz = g.U32(c + 0x580);
    const uint32_t v = Sqrt(Add(Add(Mul(vx, vx), Mul(vy, vy)), Mul(vz, vz)));
    const uint32_t w = Sqrt(Add(Add(Mul(wx, wx), Mul(wy, wy)), Mul(wz, wz)));
    if (FpuLt(v, 0x3d8e38e3u) && FpuLt(w, 0x3d56774eu)) {   // stopped: brake 0, state 8 (0x003455c8)
        g.SetU32(drv + 0x38, 0);
        const uint32_t car2 = Car(g, drv);
        if (static_cast<int8_t>(g.U8(car2 + 0x104 + 0x466)) == 4) return 0;
        g.SetU8(car2 + 0x104 + 0x467, 8);
        return 1;
    }
    if (g.U8(c + 0x467) != 6) {
        g.SetU32(drv + 0x38, 0x3f000000u);
        return 6;
    }
    const uint32_t cnt = drv + 0x52;
    if (g.U8(cnt) == 0) {
        g.SetU32(drv + 0x38, 0x3f4cccccu);
        return 0;
    }
    const uint32_t t = AiThrottleForSpeed(g, Car(g, drv), Sub(g.U32(c + 0x53c), 0x3e8e38e3u));
    g.SetU32(drv + 0x34, t);
    const uint8_t n = g.U8(cnt);
    if (n < 30) {
        const uint32_t k = Mul(FpuCvtSW(n), 0x3d088888u);
        const uint32_t br = Mul(Sub(kOne, k), 0x3f4cccccu);
        g.SetU32(drv + 0x34, Mul(t, k));
        g.SetU32(drv + 0x38, br);
    }
    g.SetU8(cnt, static_cast<uint8_t>(n + 255));
    return static_cast<uint64_t>(n) + 255u;
}

void CarSetWheelInput(const GuestRam& g, uint32_t car, uint32_t v) {
    const uint32_t entry = SpecEntry(g, g.U32(car + 0x10));
    for (uint32_t i = 0; static_cast<int32_t>(i) < static_cast<int32_t>(g.U8(entry + 1)); ++i)
        g.SetU32(car + 0x1c8 + 0xec * i, v);
}

void CarSetBrake(const GuestRam& g, uint32_t car, uint32_t v) {
    g.SetU32(car + 0x590, v);
    CarSetWheelInput(g, car, v);
}

void AiApplyOutputs(const GuestRam& g, uint32_t drv) {
    const uint32_t car = Car(g, drv);
    const uint32_t c = car + 0x104;
    uint32_t f0;
    if (g.U8(kGlobalFlags) != 0) {
        uint32_t f4 = g.U32(c + 0x488);
        const uint32_t f2 = Sub(g.U32(drv + 0x34), f4);
        uint32_t f5 = g.U32(drv + 0x14);
        const uint32_t f3 = Mul(g.U32(kGlobalFlags + 0x44), f5);
        const uint32_t dt = g.U32(car + 0x54c);
        const uint32_t acc = Mul(Sub(Mul(g.U32(kGlobalFlags + 0x24), f2), f3), dt);
        f5 = Add(f5, acc);
        f4 = Add(f4, Mul(f5, dt));
        g.SetU32(c + 0x488, f4);
        if (FpuLt(kOne, f4)) {
            g.SetU32(c + 0x488, kOne);
            g.SetU32(drv + 0x14, 0);
        } else if (FpuLt(f4, 0)) {
            g.SetU32(c + 0x488, 0);
            g.SetU32(drv + 0x14, 0);
        } else {
            g.SetU32(drv + 0x14, f5);
        }
        f0 = g.U32(c + 0x488);
    } else {
        f0 = g.U32(drv + 0x34);
        if (static_cast<uint8_t>(g.U8(drv + 0x1e) + 255) < 2) {
            const uint32_t f1 = g.U32(c + 0x488), f2 = f0;
            const uint32_t dt = g.U32(car + 0x54c);
            if (FpuLt(f1, f2)) {
                f0 = Add(f1, dt);
                if (FpuLt(f2, f0)) f0 = f2;
            } else {
                f0 = Sub(f1, dt);
                if (FpuLt(f0, f2)) f0 = f2;
            }
        }
        g.SetU32(c + 0x488, f0);
    }
    g.SetU32(c + 0x494, f0);
    g.SetU32(c + 0x468, g.U32(drv + 0x30));
    CarSetBrake(g, car, g.U32(drv + 0x38));
    g.SetU8(c + 0x462, g.U8(drv + 0x3e));
    if (g.S16(drv + 0x3c) != 0) g.SetU8(c + 0x526, g.U8(drv + 0x3c));
}

uint32_t AiLineHeading(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t outX, uint32_t outY,
                       uint32_t outH, uint32_t distance) {
    uint32_t x, y, h;
    const uint32_t r = AiLineHeadingHost(g, lineSet, line, hint, &x, &y, &h, distance);
    g.SetU32(outX, x);
    g.SetU32(outY, y);
    g.SetU32(outH, h);
    return r;
}

uint32_t AiLineHeadingHost(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t* outX, uint32_t* outY,
                           uint32_t* outH, uint32_t distance) {
    const bool pit = line == 4;
    AiLineSample s0;   // stack slots sp+0/4/8 (left as 0 if the line has no point there)
    AiLineSampleAt(g, lineSet, line, hint, distance, pit, &s0);
    uint32_t x0 = s0.x, y0 = s0.y, h0 = s0.h;
    uint32_t f20 = distance;
    uint32_t x1 = 0, y1 = 0, dx = 0, dy = 0;
    for (int32_t s3 = 0;;) {
        f20 = Add(f20, 0x3f000000u);
        AiLineSample s1;
        AiLineSampleAt(g, lineSet, pit ? 4 : line, hint, f20, pit, &s1);
        if (s1.written) {
            x1 = s1.x;
            y1 = s1.y;
        }
        dx = Sub(x1, x0);
        dy = Sub(y1, y0);
        const uint32_t d = Sqrt(Add(Mul(dx, dx), Mul(dy, dy)));
        if (FpuLe(0x3e4cccccu, d)) break;
        ++s3;
        if (!(s3 < 10)) break;
    }
    *outX = x0;
    *outY = y0;
    *outH = h0;
    return LibmAtan2(FpuNeg(dx), dy);
}

// ---- corner planning (0x00463ea8 and its helpers) ----

namespace {
bool g_aiUnsupported = false;
// Conductor virtual 6 (entry +0x30 of the vtable at conductor +0x10140): 0x00358248 returns 0 for the
// DynamicsConductor family, DynamicsConductorFreeRun::vf06 0x003f5518 returns 1 (time trial); any other handler is
// flagged (adapters refuse such inputs).
uint32_t ConductorVf06(const GuestRam& g, uint32_t conductor) {
    const uint32_t entry = g.U32(conductor + 0x10140) + 0x30;
    if ((g.U32(entry + 4) == 0x003f5518u || g.U32(entry + 4) == 0x003f5fa0u) && g.S16(entry) == 0) return 1;
    if (g.U32(entry + 4) != 0x00358248u) g_aiUnsupported = true;
    return 0;
}
gt4::game::GeoCurve CurveAt(const GuestRam& g, uint32_t a) {   // {s16 count, xs*, ys*}
    gt4::game::GeoCurve c;
    c.count = g.S16(a);
    c.xs = g.At(g.U32(a + 4));
    c.ys = g.At(g.U32(a + 8));
    return c;
}
uint32_t WheelRecord(const GuestRam& g, uint32_t m, uint32_t entry, uint32_t i, int32_t sel) {   // 0x00360f80
    return gt4::game::DynWheelRecordAddress(m, g.At(m), g.At(entry), static_cast<int64_t>(i), static_cast<uint64_t>(static_cast<int64_t>(sel)));
}
uint32_t ToFloat(int32_t v) { return FpuCvtSW(static_cast<uint32_t>(v)); }
} // namespace

bool AiTakeUnsupported() {
    const bool r = g_aiUnsupported;
    g_aiUnsupported = false;
    return r;
}

uint32_t AiRandom(const GuestRam& g, uint32_t drv) {
    const uint32_t x = static_cast<uint32_t>(g.U16(drv + 104)) * 0x41c64e6du + 12345u;
    const uint32_t r = (x >> 16) & 0x7fff;
    g.SetU16(drv + 104, static_cast<uint16_t>(r));
    return r;
}

uint32_t AiRandomLerp(const GuestRam& g, uint32_t drv, uint32_t lo, uint32_t hi) {
    const uint32_t f = Mul(ToFloat(static_cast<int32_t>(g.U16(drv + 104))), 0x38000000u);
    return Add(lo, Mul(Sub(hi, lo), f));
}

bool CarIsRacing(const GuestRam& g, uint32_t car) {
    const uint32_t b = car + 260;
    return static_cast<int8_t>(g.U8(b + 1126)) == 1 && g.U8(b + 1127) == 0;
}

uint32_t AiGripScale(const GuestRam& g, uint32_t car, int32_t sel) {   // shared with the physics (gt4game)
    return gt4::game::RaceAiGripScale(g.Words(), car, sel);
}

void CarStatAdd(const GuestRam& g, uint32_t base, int32_t row, int32_t col, int32_t add) {
    const uint32_t a = base + static_cast<uint32_t>((row * 8 + col) * 2);
    int32_t v = static_cast<int32_t>(g.U16(a)) + add;
    if (0xffff < v) v = 0xffff;
    g.SetU16(a, static_cast<uint16_t>(v));
}

void CarStatSpread(const GuestRam& g, uint32_t base, int32_t row, int32_t x) {
    int32_t t = x - 4;
    const int32_t cell = (t < 0 ? t + 7 : t) >> 3;
    t -= cell << 3;
    int32_t next = 8, addNext = 0, add = 64;
    if (!(t + 8 < 9)) {
        addNext = t << 3;
        next = cell + 1;
        add = (8 - t) << 3;
    }
    if (static_cast<uint32_t>(cell) < 8) CarStatAdd(g, base, row, cell, add);
    if (static_cast<uint32_t>(next) < 8) CarStatAdd(g, base, row, next, addNext);
}

int32_t CarTyreBand(const GuestRam& g, uint32_t car) {   // 0x00468458 -> 0x00468418 -> 0x004683b8
    uint32_t f = Div(Sub(g.U32(g.U32(car + 16) + 0xfe0), 0x3eb33333u), 0x3f0ccccc);
    if (FpuLt(f, 0)) f = 0;
    else if (FpuLt(kOne, f)) f = kOne;
    int32_t v = static_cast<int32_t>(FpuCvtWS(Mul(f, 0x41000000u)));
    if (!(v < 8)) v = 7;
    return v;
}

void AiRecordCornerStat(const GuestRam& g, uint32_t car, uint32_t kind, uint32_t speed) {
    const uint32_t lo = 0x41855554u;
    const uint32_t span = Sub(kind == 0 ? 0x427471c6u : 0x429071c6u, lo);
    uint32_t x = Mul(Sub(speed, lo), Div(kOne, span));
    if (FpuLt(x, 0)) x = 0;
    else if (FpuLt(kOne, x)) x = kOne;
    CarStatSpread(g, car + 140, static_cast<int32_t>(kind), static_cast<int32_t>(FpuCvtWS(Mul(x, 0x42800000u))));   // 0x00468478
    const uint32_t c = g.U32(car + 4);
    bool crowd = false;
    if (ConductorVf06(g, c) == 0 && static_cast<int32_t>(g.U32(c + 0xf8a0)) >= 2) {
        for (uint32_t i = 0; i < 8; ++i)
            if (static_cast<int8_t>(g.U8(car + 92 + i)) != 0) { crowd = true; break; }
    }
    const int32_t band = CarTyreBand(g, car);
    const int32_t h = band / 2;
    const uint32_t base = car + 140;
    if (!crowd) {
        const uint32_t a = base + 48 + 2u * static_cast<uint32_t>(h);
        int32_t v = static_cast<int32_t>(g.U16(a)) + 4096;
        if (0xffff < v) v = 0xffff;
        g.SetU16(a, static_cast<uint16_t>(v));
        return;
    }
    const uint32_t a = base + 48 + 2u * static_cast<uint32_t>(h), b = base + 56 + 2u * static_cast<uint32_t>(h);
    int32_t v = static_cast<int32_t>(g.U16(a)) + 1365;
    if (0xffff < v) v = 0xffff;
    g.SetU16(a, static_cast<uint16_t>(v));
    v = static_cast<int32_t>(g.U16(b)) + 2730;
    if (0xffff < v) v = 0xffff;
    g.SetU16(b, static_cast<uint16_t>(v));
}

uint32_t AiCornerSpeed(const GuestRam& g, uint32_t drv, int32_t idx) {
    const uint32_t car = g.U32(drv + 0xe8);
    const uint32_t m = g.U32(car + 16), p = car + 260;
    const uint32_t entry = SpecEntry(g, m);
    const AiLineDesc d = AiLineDescribe(g, g.U32(drv + 0xec), g.U8(drv + 0x1c));
    const uint32_t pt = AiLinePoint(d, idx);
    const int32_t sel = static_cast<int8_t>(g.U8(pt + 18));
    uint32_t radius = g.U32(pt + 24);
    uint32_t bal = g.U32(AiParams(g, drv) + 88);
    const uint32_t front = WheelRecord(g, m, entry, g.U8(entry + 12), sel);
    const uint32_t rear = WheelRecord(g, m, entry, g.U8(entry + 13), sel);
    if (static_cast<int8_t>(g.U8(m + 4170)) != 0 || static_cast<int8_t>(g.U8(p + 1474)) != 0) bal = Mul(Add(bal, kHalf), kHalf);
    const uint32_t s4 = 4u * static_cast<uint32_t>(sel);
    uint32_t axle[2];
    axle[0] = Mul(Mul(bal, g.U32(front + s4 + 8)), g.U32(front));
    axle[1] = Mul(Mul(Sub(kOne, bal), g.U32(rear + s4 + 8)), g.U32(rear));
    const uint32_t k = AiGripScale(g, car, sel);
    axle[0] = Mul(axle[0], k);
    axle[1] = Mul(axle[1], k);
    uint32_t grip;
    const uint32_t x = g.U32(drv + 0xe4) + 4;   // 0x00367d40
    const bool perWheel = g.U8(x + 104) != 0 || g.U8(x + 105) != 0;
    if (!perWheel || (g.U8(p + 1201) & 0x10) != 0) {
        grip = Add(axle[0], axle[1]);
    } else {
        grip = 0;
        const uint32_t n = g.U8(entry + 1);
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t ax = g.U8(entry + 20 + i);
            const uint32_t w = Div(Mul(g.U32(car + 436 + 236 * i), axle[ax]), ToFloat(g.U8(entry + 4 + ax)));
            grip = Add(grip, w);
        }
    }
    if (static_cast<int8_t>(g.U8(p + 1474)) != 0) grip = Mul(grip, 0x3f666666u);
    const uint32_t bank = g.U32(pt + 32);
    if (FpuLe(0, radius)) {
        grip = Mul(grip, radius);
        if (FpuLt(bank, 0)) grip = Div(grip, Add(LibmSin(bank), kOne));
    } else {
        grip = Mul(grip, FpuNeg(radius));
        if (FpuLt(0, bank)) grip = Div(grip, Sub(kOne, LibmSin(bank)));
    }
    uint32_t params = AiParams(g, drv);
    const uint32_t aero = g.U8(pt + 40) == 1 ? 0u : g.U32(params + 116);
    const uint32_t drag = g.U32(params + 112);
    uint32_t f0 = Add(aero, kOne), v = 0;
    for (int it = 0; it < 3; ++it) {   // fixed point v = sqrt(grip * (1 + drag v^2 + aero))
        v = FpuSqrt(Mul(grip, f0), nullptr);
        f0 = Add(Add(Mul(Mul(drag, v), v), kOne), aero);
    }
    params = AiParams(g, drv);
    uint32_t skill = g.U32(drv + 184);
    uint32_t off = g.U32(params + 8), scale = g.U32(params + 4);
    if (static_cast<int8_t>(g.U8(p + 1126)) == 0) skill = kOne;
    const uint32_t gl = kGlobalFlags;
    if (g.U8(gl + 10) != 0 && static_cast<uint32_t>(g.U8(p + 1126)) - 1 < 2 && g.U8(p + 1127) == 0) {
        const uint32_t a = gt4::game::GeoCurveBinary(CurveAt(g, gl + 172), skill);
        const uint32_t b = gt4::game::GeoCurveBinary(CurveAt(g, gl + 184), skill);
        skill = Add(skill, AiRandomLerp(g, drv, a, b));
    }
    scale = Mul(scale, skill);
    if ((g.U32(p + 1124) & 0xffff0000u) == 0x10000u) scale = Mul(scale, g.U32(drv + 116));
    if (g.U8(gl + 9) != 0) {
        if ((g.U32(drv + 72) & 0xff00ff00u) != 0 || static_cast<int8_t>(g.U8(drv + 76)) != 0 ||
            static_cast<int8_t>(g.U8(drv + 74)) != 0) {
            const uint32_t w = static_cast<int8_t>(g.U8(p + 1126)) == 0 ? kOne : g.U32(drv + 192);
            scale = Mul(scale, Sub(kOne, Mul(g.U32(gl + 144), w)));
        }
    }
    const int32_t adj = static_cast<int8_t>(g.U8(pt + 2));
    const uint32_t fa = adj == -128 ? 0u : ToFloat(adj);
    off = Add(off, Mul(fa, 0x3e8e38e3u));
    if (g.U8(m + static_cast<uint32_t>(sel) + 3992) == 0)
        scale = Mul(scale, gt4::game::GeoCurveBinary(CurveAt(g, 0x00623fa8u), g.U32(m + 1048)));
    uint32_t r = Add(Mul(scale, v), off);
    const uint32_t vmax = g.U32(m + 4056);
    if (FpuLt(vmax, r)) return vmax;
    if (FpuLt(r, 0x40b1c71bu)) r = 0x40b1c71bu;
    return r;
}

void AiNextCorner(const GuestRam& g, uint32_t drv) {
    const uint32_t m = g.U32(g.U32(drv + 0xe8) + 16);
    const AiLineDesc d = AiLineDescribe(g, g.U32(drv + 0xec), g.U8(drv + 0x1c));
    const int32_t n = static_cast<int32_t>(d.count);
    AiRandom(g, drv);
    int32_t i = g.U8(drv + 0x1d);
    g.SetU8(drv + 0x1e, g.U8(drv + 0x1f));
    if (i == n) i = 0;
    g.SetU32(drv + 0x24, g.U32(drv + 0x28));
    if (static_cast<int8_t>(g.U8(AiLinePoint(d, i) + 2)) == -128) {
        ++i;
        if (!(i < n)) i -= n;
    }
    const uint32_t kind = g.U8(AiLinePoint(d, i));
    g.SetU8(drv + 0x1f, static_cast<uint8_t>(kind));
    if (kind == 0) g.SetU32(drv + 0x28, g.U32(m + 4056));
    else if (kind < 3) g.SetU32(drv + 0x28, AiCornerSpeed(g, drv, i));
}

uint32_t AiBrakePlan(const GuestRam& g, uint32_t drv) {
    uint32_t result = kOne;   // sp16
    const uint32_t car = g.U32(drv + 0xe8);
    const uint32_t m = g.U32(car + 16), p = car + 260;
    g.SetU8(drv + 67, 0);
    if (g.U8(drv + 0x1c) == 4) return kOne;
    const uint32_t lineSet = g.U32(drv + 0xec);
    const AiLineDesc d = AiLineDescribe(g, lineSet, g.U8(drv + 0x1c));
    const uint32_t len = AiLineCourseLength(g, lineSet);
    const int32_t n = static_cast<int32_t>(d.count);
    const uint32_t lap = g.U32(p + 1188);
    bool moved = false;
    {   // keep the segment hint (+0x1d) on the car's lap distance
        const int32_t hint = g.U8(drv + 0x1d);
        if (hint == 0 && FpuLt(Mul(len, kHalf), lap)) {
            g.SetU8(drv + 0x1d, static_cast<uint8_t>(n));
            moved = true;
        } else if (hint < n && FpuLe(g.U32(AiLinePoint(d, hint) + 0x14), lap)) {
            g.SetU8(drv + 0x1d, static_cast<uint8_t>(hint + 1));
            moved = true;
        } else if (hint == n && FpuLt(lap, Mul(len, kHalf))) {
            g.SetU8(drv + 0x1d, 0);
            moved = false;
        } else if (hint != 0 && FpuLt(lap, g.U32(AiLinePoint(d, hint - 1) + 0x14))) {
            g.SetU8(drv + 0x1d, static_cast<uint8_t>(hint - 1));
            moved = true;
        }
    }
    if (moved) {
        if (CarIsRacing(g, car) && static_cast<uint32_t>(g.U8(drv + 0x1e) - 1) < 2) {
            const uint32_t v = g.U32(drv + 0x24);
            if (FpuLt(Sub(v, 0x41055554u), g.U32(p + 1340))) AiRecordCornerStat(g, car, 0, v);
        }
        AiNextCorner(g, drv);
    }
    const uint32_t params = AiParams(g, drv);
    int32_t idx = g.U8(drv + 0x1d);
    const uint32_t kind = g.U8(drv + 0x1f);
    const uint32_t target = g.U32(drv + 0x28);   // $f31
    if (idx == n) idx = 0;
    if (static_cast<int8_t>(g.U8(AiLinePoint(d, idx) + 2)) == -128) {
        ++idx;
        if (!(idx < n)) idx -= n;
    }
    const auto finish = [&]() {
        if (g.U8(drv + 0x1c) == 3) return result;
        const uint32_t k = g.U32(params + 108);
        uint32_t f1 = k;
        if (FpuLt(k, kOne)) {
            const uint32_t b = g.U32(p + 1260), a = g.U32(p + 1256);
            const uint32_t s = Add(a, b);
            if (!FpuEq(s, 0)) f1 = Div(Add(Mul(k, a), b), s);
        }
        result = Mul(result, f1);
        return result;
    };
    if (static_cast<uint32_t>(g.U8(drv + 0x1e) - 3) < 2) {
        g.SetU8(drv + 67, 2);
        return finish();
    }
    if (kind == 0) return finish();
    if (!FpuLt(target, g.U32(p + 1340))) return finish();
    // braking distance from the current speed down to the corner speed
    uint32_t brake = g.U32(params);   // $f30
    uint32_t skill = static_cast<int8_t>(g.U8(p + 1126)) == 0 ? kOne : g.U32(drv + 188);
    const uint32_t gl = kGlobalFlags;
    if (g.U8(gl + 11) != 0 && static_cast<uint32_t>(g.U8(p + 1126)) - 1 < 2 && g.U8(p + 1127) == 0) {
        const uint32_t a = gt4::game::GeoCurveBinary(CurveAt(g, gl + 220), skill);
        const uint32_t b = gt4::game::GeoCurveBinary(CurveAt(g, gl + 232), skill);
        skill = Add(skill, AiRandomLerp(g, drv, a, b));
    }
    brake = Mul(brake, skill);
    if ((g.U32(p + 1124) & 0xffff0000u) == 0x10000u) brake = Mul(brake, g.U32(drv + 112));
    const uint32_t entry = SpecEntry(g, m);
    const int32_t sel = static_cast<int8_t>(g.U8(AiLinePoint(d, idx) + 18));
    const uint32_t rec = WheelRecord(g, m, entry, g.U8(entry + 12), sel);
    const uint32_t k4 = 4u * g.U8(entry + 16);
    uint32_t decel = Mul(g.U32(rec + 4u * static_cast<uint32_t>(sel) + 8), AiGripScale(g, car, sel));
    const uint32_t q = Div(Mul(g.U32(m + 4156), kHalf), g.U32(m + 4 + k4 + 720));
    decel = Mul(decel, gt4::game::GeoCurveBinary(CurveAt(g, rec + 428), q));
    decel = Mul(decel, g.U32(rec + 364));
    decel = Mul(decel, g.U32(m + 4 + k4 + 4080));   // $f29
    if ((g.U8(p + 1201) & 0x10) == 0) {
        uint32_t sum = 0;
        int32_t cnt = 0;
        const int32_t wn = g.U8(entry + 1);
        for (int32_t i = 0; i < wn; ++i) {
            if (static_cast<int8_t>(g.U8(entry + 60 + static_cast<uint32_t>(i))) > 0) {
                ++cnt;
                sum = Add(sum, g.U32(car + 436 + 236u * static_cast<uint32_t>(i)));
            }
        }
        if (cnt != 0) decel = Div(Mul(decel, sum), ToFloat(cnt));
    }
    const uint32_t v0 = g.U32(p + 1340);   // $f25 (current speed), $f24 = target
    uint32_t dist = 0;                     // $f27
    {
        const uint32_t drag = g.U32(params + 112);
        uint32_t aero = g.U32(params + 116);
        const uint32_t d0 = Add(Mul(Mul(drag, v0), v0), kOne);
        const uint32_t d1 = Add(Mul(Mul(drag, target), target), kOne);
        const uint32_t pt = AiLinePoint(d, idx);
        const uint32_t g98 = Mul(decel, 0x411cccccu);
        if (g.U8(pt + 40) == 1) aero = 0;
        uint32_t inv = g.U32(m + 4124);
        const uint32_t den = Mul(Mul(g98, Add(Add(d0, aero), Add(d1, aero))), kHalf);
        const uint32_t r = Div(kOne, Add(den, den));
        if (FpuLt(inv, r)) inv = r;
        inv = Mul(inv, Sub(kOne, LibmSin(g.U32(AiLinePoint(d, idx) + 28))));
        dist = Add(dist, Mul(Mul(Add(v0, target), Sub(v0, target)), inv));
    }
    if (!(static_cast<uint32_t>(g.U8(p + 1126)) - 1 < 2) && g.U8(p + 1127) == 0) dist = Add(dist, g.U32(p + 1340));
    {
        const int32_t a = static_cast<int8_t>(g.U8(AiLinePoint(d, idx) + 1));
        uint32_t f = Add(Mul(ToFloat(a), 0x3c23d70au), kOne);
        if (FpuLt(f, 0x3dccccccu)) f = 0x3dccccccu;
        dist = Mul(dist, f);
        if (FpuLt(kOne, brake)) dist = Div(dist, brake);
    }
    const uint32_t cond = g.U32(drv + 0xe4);
    if (ConductorVf06(g, cond) == 0 && static_cast<uint32_t>(g.U8(p + 1126)) - 1 < 2) {
        dist = Add(dist, ToFloat(g.U8(drv + 106)));
        if (g.S16(drv + 24) == 0 && FpuLt(0, g.U32(drv + 68))) {
            dist = Add(dist, 0x41200000u);
            const int32_t other = static_cast<int8_t>(g.U8(drv + 81));
            if (other != -1) {
                const uint32_t oc = g.RaceCar(cond, static_cast<uint32_t>(other));   // 0x0034c190
                if (FpuLt(0, g.U32(oc + 88))) dist = Add(dist, 0x41000000u);
            }
        }
    }
    const uint32_t pt = AiLinePoint(d, idx);
    const uint32_t dx = Sub(g.U32(pt + 4), g.U32(p)), dy = Sub(g.U32(AiLinePoint(d, idx) + 8), g.U32(p + 4));
    const uint32_t gap = FpuSqrt(Add(Mul(dx, dx), Mul(dy, dy)), nullptr);
    if (FpuLt(dist, gap)) {   // still before the braking point
        uint32_t margin = 0;
        if (FpuLt(brake, kOne)) margin = Mul(dist, Sub(Div(kOne, brake), kOne));
        const uint32_t room = Sub(gap, dist);
        if (FpuLt(room, Add(margin, 0x41c80000u))) g.SetU8(drv + 67, 1);   // 0x00469490 = 25 m
        if (FpuLt(0, margin) && FpuLt(room, margin)) result = Div(room, margin);
        return finish();
    }
    g.SetU8(drv + 0x1e, g.U8(drv + 0x1e) != 0 ? 4 : 3);   // braking phase
    g.SetU8(drv + 67, 2);
    if (CarIsRacing(g, car)) AiRecordCornerStat(g, car, 1, g.U32(p + 1340));
    return finish();
}

// ---- line changes / overtaking (0x00469ae8 tree) ----

namespace {
uint32_t LinePtr(const GuestRam& g, uint32_t lineSet, int32_t line) {   // 0x0046a050
    const uint32_t t = g.U32(lineSet + 8);
    return t ? g.U32(t + 4u * static_cast<uint32_t>(line)) : 0;
}
} // namespace

int32_t AiLineSubstitute(const GuestRam& g, uint32_t lineSet, uint32_t line) {
    if (!(line < 8)) line = 6;
    const uint32_t tbl = 0x00624030u + line * 6;   // preference lists, s8, -1 terminated
    for (int32_t i = 0; i < 6; ++i) {
        const int32_t l = static_cast<int8_t>(g.U8(tbl + static_cast<uint32_t>(i)));
        if (l == -1) return -1;
        if (LinePtr(g, lineSet, l) != 0) return l;
    }
    return -1;
}

int32_t AiLeftLine(const GuestRam& g, uint32_t lineSet, int32_t line) {   // 0x0046bc80 -> 0x0046bc00
    const uint32_t t = g.U32(lineSet + 8);
    if (line == 1 && g.U32(t + 24) != 0) return 6;
    if (line == 1 || line == 6) return g.U32(t + 8) != 0 ? 2 : -1;
    return -1;
}

int32_t AiRightLine(const GuestRam& g, uint32_t lineSet, int32_t line) {   // 0x0046bc98 -> 0x0046bc40
    const uint32_t t = g.U32(lineSet + 8);
    if (line == 2 && g.U32(t + 24) != 0) return 6;
    if (line == 2 || line == 6) return g.U32(t + 4) != 0 ? 1 : -1;
    return -1;
}

void AiResyncLine(const GuestRam& g, uint32_t drv) {
    const uint32_t car = g.U32(drv + 0xe8);
    const uint32_t m = g.U32(car + 16), p = car + 260;
    const AiLineDesc d = AiLineDescribe(g, g.U32(drv + 0xec), g.U8(drv + 0x1c));
    const uint32_t lap = g.U32(p + 1188);
    const int32_t n = static_cast<int32_t>(d.count);
    g.SetU8(drv + 0x1d, static_cast<uint8_t>(n));
    for (int32_t i = 0; i < n; ++i) {
        if (FpuLt(lap, g.U32(AiLinePoint(d, i) + 0x14))) {
            g.SetU8(drv + 0x1d, static_cast<uint8_t>(i));
            break;
        }
    }
    int32_t k = static_cast<int32_t>(g.U8(drv + 0x1d)) + n - 1;
    while (!(k < n)) k -= n;
    if (static_cast<int8_t>(g.U8(AiLinePoint(d, k) + 2)) == -128) {
        --k;
        k += (k < 0 ? 1 : 0) * n;
    }
    const uint32_t kind = g.U8(AiLinePoint(d, k));
    g.SetU8(drv + 0x1f, static_cast<uint8_t>(kind));
    g.SetU32(drv + 0x28, kind == 0 ? g.U32(m + 4056) : AiCornerSpeed(g, drv, k));
    AiNextCorner(g, drv);
}

void AiSetLine(const GuestRam& g, uint32_t drv, uint32_t line) {
    g.SetU8(drv + 33, static_cast<uint8_t>(line));
    g.SetU32(drv + 84, 0);
    g.SetU8(drv + 0x1c, static_cast<uint8_t>(line));
    g.SetU32(drv + 44, 0);
    AiResyncLine(g, drv);
}

uint32_t AiChangeLine(const GuestRam& g, uint32_t drv, uint32_t line, uint32_t immediate) {
    const int32_t l = AiLineSubstitute(g, g.U32(drv + 0xec), line);
    if (l == -1) return 0;
    if (immediate != 0) {
        AiSetLine(g, drv, static_cast<uint32_t>(l));
        return 1;
    }
    g.SetU32(drv + 44, line != g.U8(drv + 33) ? kOne : Sub(kOne, g.U32(drv + 44)));   // blend restarts / reverses
    const uint8_t prev = g.U8(drv + 0x1c);
    g.SetU8(drv + 0x1c, static_cast<uint8_t>(l));
    g.SetU8(drv + 33, prev);
    AiResyncLine(g, drv);
    return 1;
}

void AiOvertake(const GuestRam& g, uint32_t drv) {
    const uint32_t car = g.U32(drv + 0xe8);
    const uint32_t lineSet = g.U32(drv + 0xec), p = car + 260;
    if (g.S16(drv + 24) > 0) g.SetU16(drv + 24, static_cast<uint16_t>(g.U16(drv + 24) - 1));
    const uint32_t line = g.U8(drv + 0x1c);
    if (line == 4) return;
    int32_t want = 1;   // s3: 1 = may pull out, -1 = pull out now, 0 = stay
    const auto s8 = [&](uint32_t off) { return static_cast<int32_t>(static_cast<int8_t>(g.U8(drv + off))); };
    if (line == 3) {
        bool slow = false;
        if (s8(75) != 0 && s8(73) != 0) slow = true;
        else if (s8(76) != 0 && s8(74) != 0) slow = true;
        want = 0;
        if (slow) {
            if (FpuLt(g.U32(p + 1340), 0x41055554u)) g.SetU16(drv + 24, static_cast<uint16_t>(g.U16(drv + 24) + 1));
            else g.SetU32(drv + 52, Mul(g.U32(drv + 52), kHalf));
        }
    }
    const int32_t phase = s8(67);
    if (static_cast<uint32_t>(phase - 1) < 5) {
        if (phase == 3 || phase == 4) {
            if (static_cast<uint32_t>(line - 1) < 2) want = -1;
        } else {
            want = 0;
        }
    }
    uint32_t block = g.S16(drv + 24) > 0 ? 0u : g.U32(drv + 68);   // $f20
    if (FpuLt(0, g.U32(drv + 44))) want = 0;
    if (static_cast<int8_t>(g.U8(car + 1386)) == 1 && g.U8(drv + 110) == 0 && want == 1) want = -1;
    if (want > 0 && FpuLt(0, block)) {
        int32_t left = AiLeftLine(g, lineSet, static_cast<int32_t>(line));
        const int32_t l2 = AiLeftLine(g, lineSet, left);
        if (l2 >= 0) left = l2;
        int32_t right = AiRightLine(g, lineSet, static_cast<int32_t>(line));
        const int32_t r2 = AiRightLine(g, lineSet, right);
        if (r2 >= 0) right = r2;
        const uint32_t kind = g.U8(drv + 0x1f);
        int32_t pick = -1;
        bool tryRight = false;
        if (kind == 1) {
            if (left < 0) tryRight = true;
            else pick = left;
        } else if (kind == 2 && right >= 0) {
            pick = right;
        } else {
            if (left < 0 || s8(67) == 3) tryRight = true;
            else pick = left;
        }
        if (tryRight && right >= 0 && s8(67) != 4) pick = right;
        if (pick >= 0) {
            AiChangeLine(g, drv, static_cast<uint32_t>(pick), 0);
            g.SetU16(drv + 24, 180);
            if (CarIsRacing(g, car)) AiRecordCornerStat(g, car, 2, g.U32(p + 1340));
            block = 0;
        }
    }
    g.SetU32(drv + 52, Mul(g.U32(drv + 52), Sub(kOne, block)));
    if (want == 0) return;
    if (s8(72) + s8(76) + (s8(74) + s8(73)) + s8(75) != 0) return;
    if (g.U8(drv + 0x1c) == 6) return;
    AiChangeLine(g, drv, 6, 0);
}

// ---- the per-frame AI driver (0x00465078) ----

namespace {
int32_t ConductorRaceKind(const GuestRam& g, uint32_t cond) {   // 0x0034c998 (via 0x0034c968)
    uint32_t b = g.U8(cond + 0xcbdd);
    if (b == 255) b = 0;
    if (b == 2) return 1;
    return b == 3 ? 2 : 0;
}
uint32_t ConductorClock3(const GuestRam& g, uint32_t cond) { return g.U32(cond + 0xf89c) / 3u; }   // 0x00358418
} // namespace

void AiDrive(const GuestRam& g, uint32_t drv) {
    const uint32_t car = g.U32(drv + 0xe8);
    const uint32_t p = car + 260;
    const uint32_t cond = g.U32(drv + 0xe4);   // sp48
    const uint32_t lineSet = g.U32(drv + 0xec);   // sp52
    const uint32_t gl = kGlobalFlags;
    uint32_t keep = kOne;   // sp68
    bool hold = false;      // sp76
    if (static_cast<uint32_t>(g.U8(p + 1126)) - 1 < 2) hold = g.U8(p + 1212) != 0;
    if (hold) keep = g.U32(drv + 52);
    AiResetOutputs(g, drv);
    if (hold) g.SetU32(drv + 52, keep);
    if (g.U8(p + 1127) == 7) {
        AiStopCheck(g, drv, 0);
        return;
    }
    const uint32_t params = AiParams(g, drv);   // sp56
    keep = AiBrakePlan(g, drv);                 // sp68: throttle scale from the braking plan
    int32_t gearDir = 0;     // sp60: 1 forward drive, -1 reverse
    int32_t brakeHard = 0;   // sp64
    uint32_t slip = 0;       // sp72
    const uint32_t blk = cond + 0xda6c + 12 + static_cast<uint32_t>(g.U8(p + 1088)) * 0x4f0u;   // solver block
    // 0x0045cc40 (always 0) gates two more "reverse out" cases that can never trigger.
    const uint32_t c84 = g.U32(blk + 0x434);   // 0x0045cc48: front contact
    const uint32_t c88 = g.U32(blk + 0x438);   // 0x0045cc50: rear contact
    const uint32_t yaw = g.U32(p + 1392);
    const uint32_t msin = FpuNeg(LibmSin(yaw));   // $f23
    const uint32_t vcos = LibmCos(yaw);           // $f24
    const uint32_t speed = g.U32(p + 1340);
    // look-ahead distance
    uint32_t ahead = 0x40a00000u;   // 5 m
    const uint32_t state = g.U8(p + 1127);
    if (state == 3) {
        ahead = 0x40a00000u;
    } else if (state == 4 && g.U8(drv + 32) != 0) {
        ahead = FpuLt(speed, 0x41055554u) ? 0x40a00000u : 0x41200000u;
    } else if (g.U8(drv + 27) != 0) {   // 0x00463e98
        ahead = g.U8(drv + 27) == 1 ? 0x41200000u : 0x42200000u;
    } else {
        ahead = AiSpeedCurve(g, params, speed);
        bool fresh = true;
        if (g.U8(drv + 26) != 0) {
            fresh = false;
            if (FpuLe(0x41055554u, speed)) g.SetU8(drv + 26, 1);
        }
        const int32_t base = fresh ? 5000 : 2000;
        const int32_t a = base - static_cast<int32_t>(ConductorClock3(g, cond)) +
                          1000 * g.S16(cond + 0xf878 + 2u * g.U8(p + 1088));
        if (a > 0) {
            const uint32_t f = fresh ? Div(Mul(ToFloat(a), 0x43480000u), 0x459c4000u)
                                     : Div(Mul(ToFloat(a), 0x42200000u), 0x44fa0000u);
            ahead = Add(ahead, f);
        }
        const uint32_t n82 = g.U8(drv + 82);
        if (n82 != 0) ahead = Add(ahead, Mul(ToFloat(static_cast<int32_t>(n82)), 0x3eaaaaaau));
    }
    uint32_t tdx, tdy;   // sp0 / sp4: target relative to the car
    ahead = AiLookAheadHost(g, lineSet, p, g.U8(drv + 0x1c), g.U8(drv + 0x1d), &tdx, &tdy, ahead);
    if (FpuLt(0, g.U32(drv + 44))) {   // blending from the previous line (+33)
        uint32_t odx, ody;   // sp8 / sp12
        AiLookAheadHost(g, lineSet, p, g.U8(drv + 33), g.U8(drv + 0x1d), &odx, &ody, ahead);
        if (g.U8(gl + 4) == 1) {
            const uint32_t ex = Sub(tdx, odx), ey = Sub(tdy, ody);
            const uint32_t rate = Mul(g.U32(gl + 116), g.U32(car + 1356));
            const uint32_t d = FpuSqrt(Add(Mul(ex, ex), Mul(ey, ey)), nullptr);
            if (FpuLt(d, rate)) {
                g.SetU32(drv + 44, 0);
            } else {
                const uint32_t b = Sub(g.U32(drv + 44), Div(rate, d));
                g.SetU32(drv + 44, b);
                if (FpuLt(b, 0)) g.SetU32(drv + 44, 0);
            }
        }
        const uint32_t b = g.U32(drv + 44);
        const uint32_t ex = Mul(Sub(odx, tdx), b), ey = Mul(Sub(ody, tdy), b);
        tdx = Add(tdx, ex);
        tdy = Add(tdy, ey);
    }
    // lateral offset (avoidance / traffic / surface), rate limited into +84
    if (g.U8(gl + 5) != 0 && g.U8(drv + 27) == 0) {
        uint32_t off = 0;   // $f21
        if (g.U8(gl + 5) & 1) {
            uint32_t ax, ay;   // sp12 / sp8
            AiLookAheadHost(g, lineSet, p, g.U8(drv + 0x1c), g.U8(drv + 0x1d), &ax, &ay, 0);
            if (!FpuEq(g.U32(drv + 44), 0)) {
                uint32_t bx, by;   // sp16 / sp20
                AiLookAheadHost(g, lineSet, p, g.U8(drv + 33), g.U8(drv + 0x1d), &bx, &by, 0);
                const uint32_t b = g.U32(drv + 44);
                const uint32_t ex = Mul(Sub(bx, ax), b), ey = Mul(Sub(by, ay), b);
                ax = Add(ax, ex);
                ay = Add(ay, ey);
            }
            const uint32_t c = LibmCos(yaw);
            const uint32_t t0 = Mul(c, ax);
            const uint32_t s = LibmSin(yaw);
            const uint32_t along = Add(t0, Mul(s, ay));
            uint32_t k = g.U32(gl + 120);
            if (static_cast<uint32_t>((g.U8(drv + 0x1c) + 253) & 0xff) < 2) k = g.U32(gl + 124);
            off = Add(Mul(k, along), off);
        }
        if ((g.U8(gl + 5) & 2) && g.U8(drv + 0x1c) != 4) {
            uint32_t f2 = 0;
            const uint32_t two = 0x40000000u;
            if (FpuLt(g.U32(drv + 88), two)) f2 = Add(Sub(two, g.U32(drv + 88)), f2);
            if (FpuLt(g.U32(drv + 92), two)) f2 = Sub(f2, Sub(two, g.U32(drv + 92)));
            off = Add(off, f2);
        }
        if (ConductorRaceKind(g, cond) == 0 && (g.U8(gl + 5) & 4) &&
            (g.U8(drv + 30) == 0 || static_cast<int8_t>(g.U8(drv + 67)) == 0)) {
            int32_t onGrass = 0, onKerb = 0;   // s7 / s5
            const uint32_t entry = SpecEntry(g, g.U32(car + 16));   // 0x00359538
            const uint32_t n = g.U8(entry + 1);
            for (uint32_t i = 0; i < n; ++i) {
                const uint32_t w = car + 1976 + 52 * i;
                if (g.U32(0x00622430u + 4u * g.U8(w + 49)) == 0) continue;   // 0x003f4ea0
                const uint32_t side = g.U8(entry + 28 + i);
                if (side == 0) onGrass = 1;
                else if (side == 1) onKerb = 1;
            }
            const int32_t d = onGrass - onKerb;
            if (d != 0) off = Add(off, Mul(ToFloat(d), kHalf));
        }
        uint32_t lim = g.U32(gl + 132);
        if (g.U8(gl + 8) != 0) {
            uint32_t x = g.U32(p + 1420);
            if (FpuLt(x, 0)) x = FpuNeg(x);
            const uint32_t hi = g.U32(gl + 140), lo = g.U32(gl + 136);
            if (FpuLe(hi, x)) lim = 0;
            else if (FpuLt(lo, x)) lim = Div(Sub(hi, x), Sub(hi, lo));
        }
        if (FpuLt(off, FpuNeg(lim))) off = FpuNeg(lim);
        else if (FpuLt(lim, off)) off = lim;
        uint32_t cur = g.U32(drv + 84);
        const uint32_t step = Mul(g.U32(gl + 128), g.U32(car + 1356));
        if (FpuLt(cur, off)) {
            const uint32_t v = Add(cur, step);
            g.SetU32(drv + 84, v);
            if (FpuLt(off, v)) { g.SetU32(drv + 84, off); cur = off; }
            else cur = v;
        } else if (FpuLt(off, cur)) {
            const uint32_t v = Sub(cur, step);
            g.SetU32(drv + 84, v);
            if (FpuLt(v, off)) { g.SetU32(drv + 84, off); cur = off; }
            else cur = v;
        }
        tdx = Add(tdx, Mul(cur, g.U32(p + 24)));
        tdy = Add(tdy, Mul(cur, g.U32(p + 28)));
    }
    g.SetU32(p + 1564, Add(g.U32(p), tdx));
    g.SetU32(p + 1568, Add(g.U32(p + 4), tdy));
    if (static_cast<int8_t>(g.U8(p + 1126)) == 0) {
        if (g.U8(p + 1127) == 0) return;
        if (g.U16(p + 1210) != 0) return;
    }
    if (hold) return;

    // heading error and drive direction
    const uint32_t herr = GeoAngleDiffRadians(LibmAtan2(FpuNeg(tdx), tdy), yaw);   // $f30
    const uint32_t aerr = FpuLt(herr, 0) ? FpuNeg(herr) : herr;                   // $f20
    const uint32_t mode = g.U8(drv + 27);
    uint32_t lim1 = 0x3f860a90u;   // $f1 (60 degrees)
    if (mode == 1) {   // reversing out
        if (FpuLe(0, speed)) lim1 = 0x3e32b8c1u;
        else if (FpuLt(0xc1055554u, speed)) lim1 = Sub(0x3e32b8c1u, Div(Mul(speed, 0x3f5f66f1u), 0x41055554u));
        gearDir = -1;
    } else if (FpuLt(aerr, lim1) || mode == 2) {
        if (!FpuLt(0xbf0e38e3u, speed)) {
            brakeHard = 1;
        } else {
            gearDir = 1;
            if (FpuLt(speed, 0) && g.U8(p + 1314) == 0) brakeHard = 1;
        }
    } else {
        if (FpuLt(0x3f0e38e3u, speed)) brakeHard = 1;
        else gearDir = -1;
    }
    const uint32_t timer = g.U8(drv + 107);
    if (timer != 0) {
        g.SetU8(drv + 107, static_cast<uint8_t>(timer - 1));
    } else {   // mode decision (0 normal, 1 reverse out, 2 recover)
        const uint32_t old = mode;
        if (old == 1) {
            if (FpuLt(aerr, lim1)) g.SetU8(drv + 27, FpuLt(0x3f555554u, speed) ? 0 : 2);
            else if (c88 != 0) g.SetU8(drv + 27, 2);
        } else if (old == 2) {
            if (FpuLt(aerr, 0x3f32b8c1u) && FpuLt(0x41055554u, speed)) {
                g.SetU8(drv + 27, 0);
            } else if (c84 != 0) {
                uint32_t hx, hy, hh;
                const uint32_t lh = AiLineHeadingHost(g, lineSet, g.U8(drv + 0x1c), g.U8(drv + 0x1d), &hx, &hy, &hh,
                                                      g.U32(p + 1188));
                uint32_t d = GeoAngleDiffRadians(lh, yaw);
                if (FpuLt(d, 0)) d = FpuNeg(d);
                if (FpuLt(0x3f860a90u, d)) g.SetU8(drv + 27, 1);
                else if (FpuLt(speed, 0x3e8e38e3u) && FpuLt(0xbe8e38e3u, speed)) g.SetU8(drv + 27, 1);
                else if (FpuLt(0x3f860a90u, aerr)) g.SetU8(drv + 27, 1);
            }
        } else {
            if (FpuLe(lim1, aerr)) g.SetU8(drv + 27, 2);
            else if (c84 != 0 && FpuLt(speed, 0x3e8e38e3u) && FpuLt(0xbe8e38e3u, speed)) g.SetU8(drv + 27, 1);
            else if (c88 != 0 && FpuLt(0x3f490fd9u, aerr)) g.SetU8(drv + 27, 2);
        }
        if (g.U8(g.U32(car + 16) + 50) == 4 && g.U8(drv + 27) == 1) g.SetU8(drv + 27, 2);
        if (old != g.U8(drv + 27)) g.SetU8(drv + 107, 180);
    }
    bool steerOn = g.U8(gl + 2) < 2;   // s8
    if (g.U8(drv + 27) != 0) steerOn = true;
    int32_t moveDir = 0;   // sp92
    if (FpuLt(0x3f0e38e3u, speed)) moveDir = 1;
    else if (FpuLt(speed, 0xbf0e38e3u)) moveDir = -1;
    uint32_t steer = 0;   // $f26
    if (moveDir != 0 && gearDir == 1) {
        const uint32_t m = g.U32(car + 16);
        uint32_t lock = 0;   // $f27: mean steering lock of the steered wheels
        {
            const uint32_t entry = SpecEntry(g, m);
            int32_t cnt = 0;
            for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
                if (static_cast<int8_t>(g.U8(entry + 60 + i)) > 0) {
                    ++cnt;
                    const uint32_t rec = WheelRecord(g, m, entry, i, g.U8(car + 236 * i + 493));
                    lock = Add(lock, g.U32(rec + 184));
                }
            }
            if (cnt != 0) lock = Div(lock, ToFloat(cnt));
        }
        uint32_t wheelAngle = 0;   // sp96: mean steer angle of the steered wheels
        {
            const uint32_t entry = SpecEntry(g, g.U32(car + 16));
            int32_t cnt = 0;
            uint32_t sum = 0;
            for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
                if (static_cast<int8_t>(g.U8(entry + 60 + i)) > 0) {
                    ++cnt;
                    sum = Add(sum, g.U32(car + 236 * i + 404));
                }
            }
            if (cnt != 0) wheelAngle = Add(wheelAngle, Div(sum, ToFloat(cnt)));
        }
        if (g.U8(drv + 27) != 0) {
            if (FpuLt(0x3fb2b8c1u, herr)) steer = lock;
            else if (FpuLt(herr, 0xbfb2b8c1u)) steer = FpuNeg(lock);
        }
        if (FpuEq(steer, 0)) {
            const uint32_t vx = g.U32(p + 1348), vy = g.U32(p + 1352);
            const uint32_t vmag = FpuSqrt(Add(Mul(vx, vx), Mul(vy, vy)), nullptr);   // $f21
            const uint32_t tt = Add(Mul(tdx, tdx), Mul(tdy, tdy));                      // $f22
            uint32_t ms = msin, mc = vcos;
            if (!FpuLt(vmag, 0x3fb1c71bu)) {   // use the velocity direction instead of the heading
                const uint32_t a = LibmAtan2(FpuNeg(vx), vy);
                ms = FpuNeg(LibmSin(a));
                mc = LibmCos(a);
            }
            uint32_t demand = Div(Mul(Mul(vmag, 0xc0000000u), Sub(Mul(mc, tdx), Mul(ms, tdy))), tt);   // $f24
            if (FpuLt(speed, 0)) demand = FpuNeg(demand);
            const uint32_t yawRate = g.U32(p + 1404);   // $f25
            uint32_t gain = g.U32(params + 12);         // $f28
            if (g.U8(gl + 2) != 0) {
                uint32_t r = Div(FpuNeg(Sub(g.U32(p + 1132), lock)), lock);
                if (FpuLt(kOne, r)) r = kOne;
                else if (FpuLt(r, 0xbf800000u)) r = 0xbf800000u;
                gain = Mul(gain, r);
                if (!steerOn) {   // PD controller on wheel angle, yaw rate, line heading, lateral offset, slip
                    const uint32_t kp = g.U32(p + 1100);
                    const uint32_t e0 = Sub(wheelAngle, g.U32(drv + 48));
                    const uint32_t d0 = Sub(e0, g.U32(drv + 0));
                    const uint32_t dt = g.U32(car + 1356);   // sp100
                    g.SetU32(drv + 0, e0);
                    uint32_t u = Sub(0, Mul(Mul(g.U32(gl + 48), kp), d0));
                    const uint32_t e1 = Sub(demand, yawRate);
                    const uint32_t d1 = Sub(e1, g.U32(drv + 4));
                    g.SetU32(drv + 4, e1);
                    u = Add(u, Mul(g.U32(gl + 16), e0));
                    u = Add(u, Mul(Mul(g.U32(gl + 52), kp), d1));
                    if ((FpuLt(0, demand) && FpuLt(yawRate, demand)) || (FpuLt(demand, 0) && FpuLt(demand, yawRate)))
                        u = Add(u, Mul(Mul(g.U32(gl + 20), e1), gain));
                    uint32_t lx, ly, lhh;
                    const uint32_t lh = AiLineHeadingHost(g, lineSet, g.U8(drv + 0x1c), g.U8(drv + 0x1d), &lx, &ly, &lhh,
                                                          g.U32(p + 1188));
                    const uint32_t e2 = GeoAngleDiffRadians(lh, LibmAtan2(FpuNeg(g.U32(p + 1348)), g.U32(p + 1352)));
                    const uint32_t e3 = GeoAngleDiffRadians(lh, g.U32(p + 1392));
                    uint32_t lat = Mul(Sub(g.U32(p), lx), LibmCos(lh));
                    lat = Add(lat, Mul(Sub(g.U32(p + 4), ly), LibmSin(lh)));
                    const uint32_t cap = g.U32(gl + 92);
                    if (FpuLt(cap, lat)) lat = cap;
                    else if (FpuLt(lat, FpuNeg(cap))) lat = FpuNeg(cap);
                    const uint32_t d2 = Sub(e2, g.U32(drv + 8));
                    g.SetU32(drv + 8, e2);
                    const uint32_t d3 = Sub(lat, g.U32(drv + 12));
                    g.SetU32(drv + 12, lat);
                    const uint32_t d4 = Sub(e3, g.U32(drv + 16));
                    g.SetU32(drv + 16, e3);
                    u = Add(u, Mul(Mul(g.U32(gl + 56), kp), d2));
                    u = Add(u, Mul(g.U32(gl + 24), e2));
                    u = Sub(u, Mul(Mul(g.U32(gl + 60), kp), d3));
                    u = Add(u, Mul(Mul(g.U32(gl + 28), lat), lock));
                    u = Sub(u, Mul(Mul(g.U32(gl + 64), kp), d4));
                    u = Sub(u, Mul(g.U32(gl + 32), e3));
                    const uint32_t integ = g.U32(p + 1156);
                    u = Sub(u, Mul(g.U32(gl + 44), integ));
                    uint32_t rate = Add(integ, Mul(u, dt));
                    const uint32_t rmax = g.U32(AiParams(g, drv) + 96);
                    if (FpuLt(rmax, rate)) rate = rmax;
                    else if (FpuLt(rate, FpuNeg(rmax))) rate = FpuNeg(rmax);
                    const uint32_t a = Add(g.U32(drv + 48), Mul(rate, dt));
                    g.SetU32(drv + 48, a);
                    if (FpuLt(0x3f490fd9u, a)) {
                        g.SetU32(drv + 48, 0x3f490fd9u);
                        g.SetU32(p + 1156, 0);
                    } else if (FpuLt(a, 0xbf490fd9u)) {
                        g.SetU32(drv + 48, 0xbf490fd9u);
                        g.SetU32(p + 1156, 0);
                    } else {
                        g.SetU32(p + 1156, rate);
                    }
                }
            }
            // feed-forward from the curvature demand beyond the yaw-rate the car already has
            if (FpuLt(0, demand)) {
                if (FpuLt(yawRate, demand)) {
                    steer = Add(steer, Mul(Sub(demand, yawRate), gain));
                    if (FpuLt(lock, steer)) {
                        slip = Div(steer, lock);
                        if (ConductorRaceKind(g, cond) == 0) steer = lock;
                    }
                }
            } else if (FpuLt(demand, 0) && FpuLt(demand, yawRate)) {
                const uint32_t nl = FpuNeg(lock);
                steer = Sub(steer, Mul(Sub(yawRate, demand), gain));
                if (FpuLt(steer, nl)) {
                    slip = Div(FpuNeg(steer), lock);
                    if (ConductorRaceKind(g, cond) == 0) steer = nl;
                }
            }
        }
        steer = Add(steer, wheelAngle);
        if (FpuLt(0x3f490fd9u, steer)) steer = 0x3f490fd9u;
        else if (FpuLt(steer, 0xbf490fd9u)) steer = 0xbf490fd9u;
        if (moveDir == -1) steer = FpuNeg(steer);
    } else if (moveDir != 0) {   // reversing / turning on the spot: fixed lock
        if (FpuLt(herr, 0xbeb2b8c1u)) steer = 0xbf060a90u;
        else if (FpuLt(0x3eb2b8c1u, herr)) steer = 0x3f060a90u;
        else steer = Mul(herr, 0x3fbffffeu);
        if (moveDir == -1) steer = FpuNeg(steer);
    }
    {
        const uint32_t mx = g.U32(g.U32(car + 16) + 84);
        if (FpuLt(mx, steer)) steer = mx;
        else if (FpuLt(steer, FpuNeg(mx))) steer = FpuNeg(mx);
    }
    const uint32_t st = g.U8(p + 1127);
    if (st == 6) {
        AiStopCheck(g, drv, steer);
        return;
    }
    if (static_cast<uint32_t>(g.U8(p + 1126)) - 1 < 2 || st != 0)
        if (steerOn) AiSteerToward(g, drv, steer);
    if (gearDir == 1) {
        if (brakeHard == 1) g.SetU32(drv + 56, 0x3db851ebu);
        const uint32_t line = g.U8(drv + 0x1c);
        g.SetU8(drv + 32, 0);
        uint32_t f21 = 0, f20 = 0;
        uint32_t phase = 0;   // s7
        bool cornerDone = false;
        if (line == 4) {
            f21 = 0x40de38e2u;
            phase = 3;
            g.SetU8(drv + 32, 1);
            f20 = f21;
        } else if (line == 3) {   // pit lane: speed limit between pit points 2 and n-3
            const uint32_t len = AiLineCourseLength(g, lineSet);
            const AiLineDesc d4 = AiLineDescribe(g, g.U32(drv + 0xec), 4);
            uint32_t lap = g.U32(p + 1188);
            if (FpuLt(lap, Mul(len, kHalf))) lap = Add(lap, len);
            const int32_t n4 = static_cast<int32_t>(d4.count);
            if (FpuLt(lap, g.U32(AiLinePoint(d4, 1) + 0x14)) || FpuLt(lap, g.U32(AiLinePoint(d4, 2) + 0x14)) ||
                !FpuLt(lap, g.U32(AiLinePoint(d4, n4 - 3) + 0x14))) {
                f21 = g.U32(drv + 36);
                phase = g.U8(drv + 30);
                f20 = g.U32(drv + 40);
            } else {
                phase = 1;
                const uint32_t lim = 0x3f0e38e3u;
                f21 = Add(g.U32(params + 100), lim);
                g.SetU8(drv + 32, 1);
                if (FpuLt(g.U32(drv + 36), f21)) {
                    g.SetU8(drv + 32, 0);
                    f21 = g.U32(drv + 36);
                    phase = g.U8(drv + 30);
                }
                f20 = Add(g.U32(params + 100), lim);
                if (FpuLt(g.U32(drv + 40), f20)) f20 = g.U32(drv + 40);
            }
        } else {
            const int32_t other = static_cast<int8_t>(g.U8(drv + 81));
            f21 = g.U32(drv + 36);
            f20 = g.U32(drv + 40);
            phase = g.U8(drv + 30);
            if (other != -1 && g.S16(drv + 24) < 120) {   // following a car: cap the target by its speed
                const uint32_t oc = g.RaceCar(cond, static_cast<uint32_t>(other));
                uint32_t v = g.U32(oc + 1600);
                const int32_t ph = static_cast<int8_t>(g.U8(drv + 67));
                if (ph > 0 && ph < 3) {
                    v = Sub(v, 0x40b1c71bu);
                } else {
                    if (ph > 0 && ph < 6) v = Sub(v, 0x4031c71bu);
                    v = Sub(v, 0x3fb1c71bu);
                }
                if (FpuLt(v, 0x41055554u)) v = 0x41055554u;
                phase = 4;
                if (FpuLt(v, f20)) f20 = v;
            }
            if (g.U8(drv + 27) == 2) {
                f21 = 0x415e38e2u;
                AiCornerThrottle(g, drv, f21, 0xbf000000u);
                g.SetU16(drv + 34, 0);
                cornerDone = true;
            }
        }
        if (!cornerDone && (line == 4 || line == 3) && g.U8(drv + 27) == 2) {
            AiCornerThrottle(g, drv, f21, 0xbf000000u);
            g.SetU16(drv + 34, 0);
            cornerDone = true;
        }
        if (!cornerDone) {
            bool bump = false, clamp = true;
            switch (phase < 5 ? phase : 99) {
            case 0:
                g.SetU16(drv + 34, 0);
                g.SetU32(drv + 52, kOne);
                break;
            case 3:
                AiCornerThrottle(g, drv, f20, 0xc0000000u);
                g.SetU16(drv + 34, 0);
                break;
            case 4:
                AiCornerThrottle(g, drv, f20, 0xbf800000u);
                bump = true;
                break;
            case 1:
            case 2: {
                uint32_t target = f21;
                if ((g.U8(p + 1201) & 0x10) == 0 && !(static_cast<int32_t>(g.U16(drv + 34)) < static_cast<int32_t>(g.U32(params + 104)))) {
                    target = Add(target, g.U32(params + 92));
                    if (g.U8(params + 120) != 0) {
                        const uint32_t a = FpuLt(herr, 0) ? FpuNeg(herr) : herr;
                        const uint32_t w = g.U32(params + 124);
                        if (FpuLt(a, w)) target = Add(target, Div(Mul(g.U32(params + 128), Sub(w, a)), w));
                    }
                }
                AiCornerThrottle(g, drv, target, 0xbf000000u);
                if (static_cast<int8_t>(g.U8(drv + 67)) == 0) {   // wheelspin check
                    const uint32_t m = g.U32(car + 16);
                    const uint32_t entry = SpecEntry(g, m);
                    uint32_t sum = 0;
                    uint32_t i = 0;
                    for (; i < g.U8(entry + 1); ++i) {
                        const uint32_t rec = WheelRecord(g, m, entry, i, g.U8(car + 493 + 236 * i));
                        sum = Add(sum, g.U32(rec));
                    }
                    sum = Div(sum, ToFloat(static_cast<int32_t>(g.U8(entry + 1))));
                    uint32_t r = Div(g.U32(car + 1636), sum);
                    if (FpuLt(r, 0)) r = FpuNeg(r);
                    if (FpuLt(0x3f666666u, r)) g.SetU8(drv + 67, 5);
                    else if (FpuLt(kHalf, r)) g.SetU8(drv + 67, phase == 1 ? 4 : 3);
                }
                bump = true;
                break;
            }
            default:
                clamp = true;
                break;
            }
            if (bump) g.SetU16(drv + 34, static_cast<uint16_t>(g.U16(drv + 34) + 1));
            if (clamp && !(g.U16(drv + 34) < 6001)) g.SetU16(drv + 34, 6000);
        }
        g.SetU32(drv + 52, Mul(g.U32(drv + 52), keep));
        const int32_t clock = static_cast<int32_t>(ConductorClock3(g, cond));
        if (static_cast<int8_t>(g.U8(p + 1199)) * 100 + 5000 < clock && g.U8(cond + 0xcbe1) == 0) AiOvertake(g, drv);
    } else {
        if (gearDir == -1) {
            g.SetU8(drv + 62, 1);
            g.SetU32(drv + 52, kOne);
        } else {
            g.SetU32(drv + 52, 0);
        }
        g.SetU32(drv + 56, brakeHard != 0 ? kOne : 0u);
        g.SetU16(drv + 34, 0);
    }
    const uint32_t tcs = g.U8(0x00620de7u);
    if (tcs != 0) slip = g.U32(p + 1136);
    if (FpuLt(0, slip) && !(g.U8(p + 1312) < 2)) {   // traction / slide control
        const uint32_t ex = tcs != 0 ? slip : Sub(slip, kOne);
        uint32_t cut = Sub(kOne, Mul(g.U32(params + 16), ex));
        if (FpuLt(cut, 0)) cut = 0;
        g.SetU32(drv + 52, Mul(g.U32(drv + 52), cut));
        const uint32_t b = Add(g.U32(drv + 56), Mul(ex, g.U32(params + 20)));
        g.SetU32(drv + 56, b);
        if (FpuLt(kOne, b)) g.SetU32(drv + 56, kOne);
    }
    if (g.U8(p + 1127) != 5) return;
    // state 5 (pace / rolling start): throttle limited to a target speed
    uint32_t lim = static_cast<int8_t>(g.U8(p + 1126)) == 2 ? g.U8(cond + 0xf85b) : g.U8(cond + 0xf85a);
    if (!(static_cast<int32_t>(lim) < 81)) lim = 0;
    uint32_t vt = 0x41b1c71bu, k = kOne;
    const uint32_t cnt = g.U8(drv + 82);
    if (lim != 0) vt = Mul(ToFloat(static_cast<int32_t>(lim)), 0x3e8e38e3u);
    if (cnt != 0) {
        if (lim == 0) {
            vt = Sub(speed, 0x3e8e38e3u);
            if (cnt < 30) k = Mul(ToFloat(static_cast<int32_t>(cnt)), 0x3d088888u);
        }
        g.SetU8(drv + 82, static_cast<uint8_t>(cnt - 1));
    }
    const uint32_t t = Mul(AiThrottleForSpeed(g, car, vt), k);
    if (FpuLt(t, g.U32(drv + 52))) g.SetU32(drv + 52, t);
}

// ---- car race-state machine and pit-lane line switches (callers: session events, pit rules 0x0035b060) ----
// P = car + 260: s8 +1126 race kind (4 = not racing), u8 +1127 state (0 racing, 1 normal, 2 pit entry, 3 pit lane,
// 4 pit box, 5 finished, 6 retired, 7 stopped, 8 coasting).

void CarSetRaceState(const GuestRam& g, uint32_t car, uint32_t state) {
    const uint32_t p = car + 260, drv = car + 20;
    const uint32_t old = g.U8(p + 1127);
    g.SetU8(p + 1127, static_cast<uint8_t>(state));
    if (state == 6 || (state == 5 && old != 4)) g.SetU8(drv + 82, 120);
}

uint32_t CarStartLine(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260, drv = car + 20;
    g.SetU8(drv + 27, 0);   // 0x00463e90
    if (g.U8(g.U32(car + 4) + 0xcbe1) == 0) {
        if (static_cast<int8_t>(g.U8(p + 1126)) == 0) {
            if (AiChangeLine(g, drv, 7, 0) == 0) return 0;
        } else {
            const uint32_t st = g.U8(p + 1127);
            if ((st == 2 || st == 4 || st == 3) && AiChangeLine(g, drv, 6, 0) == 0) return 0;
        }
    }
    g.SetU8(p + 1127, 0);
    g.SetU8(p + 1587, 30);   // 0x00353ed8
    return 1;
}

uint32_t CarStateDefault(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260;
    if (static_cast<int8_t>(g.U8(p + 1126)) == 4) return 0;
    const uint32_t st = g.U8(p + 1127);
    bool back = st == 2 || st == 3 || st == 4;
    if ((g.U32(p + 1124) & 0xffff0000u) == 0) back = true;
    if (back && g.U8(car + 48) == 7) AiChangeLine(g, car + 20, 6, 1);   // 0x00345218
    g.SetU8(p + 1127, 1);
    return 1;
}

uint32_t CarPitEnter(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260;
    if (static_cast<int8_t>(g.U8(p + 1126)) == 4) return 0;
    if (AiChangeLine(g, car + 20, 3, 1) == 0) return 0;
    g.SetU8(p + 1127, 2);
    g.SetU8(p + 1201, static_cast<uint8_t>(g.U8(p + 1201) | 8));
    return 1;
}

uint32_t CarPitLane(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260;
    if (static_cast<int8_t>(g.U8(p + 1126)) == 4) return 0;
    if (AiChangeLine(g, car + 20, 4, 1) == 0) return 0;   // a1 still holds the constant 4
    g.SetU8(p + 1127, 3);
    return 1;
}

uint32_t CarPitBox(const GuestRam& g, uint32_t car) {
    const uint32_t p = car + 260;
    if (static_cast<int8_t>(g.U8(p + 1126)) == 4) return 0;
    if (AiChangeLine(g, car + 20, 3, 1) == 0) return 0;
    g.SetU8(p + 1127, 4);
    return 1;
}

namespace {
uint32_t CarStateEnd(const GuestRam& g, uint32_t car, uint32_t state) {
    if (static_cast<int8_t>(g.U8(car + 1386)) == 4) return 0;
    if (g.U8(g.U32(car + 4) + 0xcbe1) == 0 && g.U8(car + 48) == 7) AiChangeLine(g, car + 20, 6, 1);
    CarSetRaceState(g, car, state);
    return 1;
}
} // namespace

uint32_t CarStateFinish(const GuestRam& g, uint32_t car) { return CarStateEnd(g, car, 5); }
uint32_t CarStateRetire(const GuestRam& g, uint32_t car) { return CarStateEnd(g, car, 6); }

uint32_t CarStateStop(const GuestRam& g, uint32_t car) {
    if (static_cast<int8_t>(g.U8(car + 1386)) == 4) return 0;
    CarSetRaceState(g, car, 7);
    return 1;
}

// ---- per-car AI / automatic control wrapper (0x003f3400) ----

void CarAutoClutch(const GuestRam& g, uint32_t p) {
    if (g.U8(p + 1212) != 0 || g.U16(p + 1210) != 0 || g.U8(p + 1127) == 8) {
        g.SetU32(p + 1300, 0);
        return;
    }
    if (g.U8(p + 1314) != 0) {
        const uint32_t x = g.U32(p + 1164);
        g.SetU32(p + 1300, kOne);
        if (FpuLt(0x3dccccccu, x)) {
            const uint32_t v = g.U32(p + 1340);
            if (FpuLt(v, 0x3e8e38e3u) && FpuLt(0xbe8e38e3u, v)) g.SetU32(p + 1300, 0);
        }
        return;
    }
    g.SetU32(p + 1300, 0);
    if (FpuLt(g.U32(p + 1164), 0x3dccccccu)) g.SetU32(p + 1300, kOne);
}

uint32_t ConductorGridOffset(const GuestRam& g, uint32_t cond, int32_t idx) {
    uint32_t r = g.U32(g.U32(cond) + 188);
    if (idx >= 0 && idx < static_cast<int32_t>(g.U32(cond + 0xf8a0))) r += g.U32(cond + 4u * static_cast<uint32_t>(idx) + 0xcbfc);
    return r;
}

void AiLaunchControl(const GuestRam& g, uint32_t drv, int32_t v) {
    const uint32_t car = g.U32(drv + 0xe8);
    const uint32_t p = car + 260, m = g.U32(car + 16);
    const uint32_t skill = ToFloat(static_cast<int8_t>(g.U8(car + 1459)));
    g.SetU32(p + 1300, 0);
    if (v < 13) {   // countdown: hold the revs around a fraction of the limiter
        const int32_t d = static_cast<int32_t>(g.S16(p + 1274)) - static_cast<int32_t>(g.U16(m + 610));
        const uint32_t k = Div(ToFloat(d), ToFloat(static_cast<int32_t>(g.U16(m + 512))));
        const uint32_t t = Sub(Sub(0x3f200000u, Mul(skill, 0x3b03126eu)), Add(k, k));
        g.SetU32(drv + 52, t);
        if (FpuLt(kOne, t)) g.SetU32(drv + 52, kOne);
        else if (FpuLt(t, 0)) g.SetU32(drv + 52, 0);
        return;
    }
    const uint32_t dt = g.U32(car + 1356);
    bool rising = g.U8(drv + 63) != 0;
    const int32_t rpm = g.S16(p + 1274);
    if (!rising) {
        const int32_t lim = (static_cast<int32_t>(g.U16(m + 610)) * 3) >> 2;
        if (rpm < lim) {
            rising = true;
            g.SetU8(drv + 63, 1);
        }
    } else {
        int32_t v15 = static_cast<int32_t>(g.U16(m + 610)) * 15;
        if (v15 < 0) v15 += 15;
        if (!(rpm < (v15 >> 4))) {
            g.SetU8(drv + 63, 0);
            rising = false;
        }
    }
    const uint32_t t = g.U32(drv + 52);
    if (rising) {
        const uint32_t n = Add(t, Mul(dt, Sub(0x40a00000u, Mul(skill, 0x3e4ccccc))));
        g.SetU32(drv + 52, n);
        if (FpuLt(kOne, n)) g.SetU32(drv + 52, kOne);
    } else {
        const uint32_t n = Sub(t, Mul(dt, Sub(0x41200000u, Mul(skill, 0x3ecccccc))));
        g.SetU32(drv + 52, n);
        if (FpuLt(n, 0)) g.SetU32(drv + 52, 0);
    }
}

void AiCarControl(const GuestRam& g, uint32_t car, uint32_t ctl) {
    const uint32_t p = car + 260, drv = car + 20;
    g.SetU32(p + 1168, 0);
    g.SetU8(p + 1122, 0);
    g.SetU8(p + 1123, 0);
    const uint32_t k = g.U8(ctl + 1);
    uint8_t mode;
    if (k == 4) mode = 0;
    else if (k < 5) mode = k == 2 ? 2 : 1;
    else mode = k == 6 ? 3 : 1;
    g.SetU8(p + 1125, mode);
    if (g.U8(p + 1212) != 0) AiDrive(g, drv);
    const uint32_t m = g.U32(car + 16);
    if (g.U8(m + 564 + 18) == 3) {   // 0x00368398: automatic gearbox kind 3
        CarAutoClutch(g, p);   // 0x00348368
        if (FpuEq(g.U32(p + 1300), 0) && g.U8(p + 1127) == 8) {
            AiCoast(g, drv);
            return;
        }
        if (g.U8(p + 1212) != 0) return;
        AiDrive(g, drv);
        return;
    }
    const uint32_t hold = g.U8(p + 1212);
    if (g.U8(m + 582) == 4) {
        g.SetU32(p + 1300, kOne);
        if (hold != 0 || g.U16(p + 1210) != 0) {
            CarSetBrake(g, car, 0);
            g.SetU32(p + 1128, 0);
            return;
        }
        if (g.U8(p + 1127) == 8) AiCoast(g, drv);
        else AiDrive(g, drv);
        return;
    }
    if (hold != 0) {
        const uint32_t cond = g.U32(car + 4);
        AiLaunchControl(g, drv, static_cast<int32_t>(ConductorGridOffset(g, cond, g.U8(p + 1088))));
        CarSetBrake(g, car, 0);
        g.SetU32(p + 1128, 0);
        return;
    }
    if (g.U16(p + 1210) != 0) {
        AiCoast(g, drv);
        AiApplyOutputs(g, drv);
        return;
    }
    if (g.U8(p + 1127) == 8) {
        g.SetU32(p + 1300, 0);
        AiCoast(g, drv);
        return;
    }
    const int32_t rpm = g.S16(p + 1274);
    if (g.U8(p + 1314) != 0) {
        g.SetU32(p + 1300, kOne);
        if (rpm < static_cast<int32_t>(g.U16(m + 514))) g.SetU32(p + 1300, 0);
    } else {
        g.SetU32(p + 1300, 0);
        if (((static_cast<int32_t>(g.U16(m + 610)) * 3) >> 2) < rpm) g.SetU32(p + 1300, kOne);
    }
    AiDrive(g, drv);
}

} // namespace gt4::game::physics
