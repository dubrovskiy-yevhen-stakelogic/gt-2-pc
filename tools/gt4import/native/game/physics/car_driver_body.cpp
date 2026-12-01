// Body / head / hand channels of the car controller 0x00403260 (CORE.GT4 US 1.01), transliterated from the R5900 code
// in instruction order (operand order of every FPU op kept).
#include "game/physics/car_driver_body.h"

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/physics/car_driver.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline bool Lt(uint32_t a, uint32_t b) { return FpuLt(a, b); }
inline bool Le(uint32_t a, uint32_t b) { return FpuLe(a, b); }

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kGlobal = 0x00846468u;   // 0x0044f4c0
constexpr uint32_t kHalfPi = 0x3fc90fdau;

struct Blocks {
    uint32_t a, b, c;
};
Blocks Of(const GuestBytes& mem, uint32_t d) {
    return {mem.U32(mem.U32(d)), mem.U32(mem.U32(d + 8)), mem.U32(mem.U32(d + 12))};
}
uint32_t F(const GuestBytes& mem, uint32_t a) { return mem.U32(a); }
void Set(const GuestBytes& mem, uint32_t a, uint32_t v) { mem.SetU32(a, v); }

// The game's LCG at `seed` and the unsigned -> float * 2^-32 conversion (inline in each caller).
uint32_t Random(const GuestBytes& mem, uint32_t seed) {
    const uint32_t s = mem.U32(seed) * 0x0900d309u + 1u;
    mem.SetU32(seed, s);
    uint32_t f;
    if (static_cast<int32_t>(s) >= 0) {
        f = FpuCvtSW(s);
    } else {
        f = FpuCvtSW((s >> 1) | (s & 1u));
        f = Add(f, f);
    }
    return Mul(f, 0x2f800000u);
}

// Dead-zone of 3 used by 0x004043c8 / 0x00404890: |x| < 3 -> 0, else x -+ 3.
uint32_t DeadZone3(uint32_t x) {
    if (Lt(Mul(x, x), 0x41100000u)) return 0;
    return Lt(0, x) ? Sub(x, 0x40400000u) : Add(x, 0x40400000u);
}

// rate = clamp(rate + (acc - rate * damping) * dt) with |rate| <= limit when rate^2 > limit2 (the clamp form shared by
// 0x004043c8 / 0x00404890): acc already holds the spring term.
void Spring(const GuestBytes& mem, uint32_t rateAt, uint32_t acc, uint32_t damping, uint32_t dt, uint32_t limit2, uint32_t limit) {
    const uint32_t v = Sub(acc, Mul(F(mem, rateAt), damping));
    Set(mem, rateAt, Add(F(mem, rateAt), Mul(v, dt)));
    const uint32_t r = F(mem, rateAt);
    if (Lt(limit2, Mul(r, r))) Set(mem, rateAt, Lt(0, r) ? limit : FpuNeg(limit));
}
} // namespace

uint32_t CtrlBodyLean(const GuestBytes& mem, uint32_t d, uint32_t a, uint32_t b) {
    const Blocks k = Of(mem, d);
    uint32_t ret = 0;
    const uint32_t gain = 0x42b3ffffu, damping = 0x41a00000u;
    const uint32_t dt0 = F(mem, d + 272);
    const uint32_t cap = Mul(dt0, 0x457a0000u);   // dt * 4000
    uint32_t f23 = F(mem, d + 264);
    const uint32_t target = Add(b, F(mem, kGlobal + 28));
    const uint32_t sum = Add(f23, F(mem, k.b + 104));
    if (Lt(cap, sum)) {
        f23 = cap;
        ret = 1;
        Set(mem, k.b + 104, Sub(sum, cap));
        Set(mem, k.b + 104, FpuMin(0x44fa0000u, F(mem, k.b + 104)));
    } else {
        const uint32_t neg = FpuNeg(cap);
        if (Lt(sum, neg)) {
            f23 = neg;
            ret = 1;
            Set(mem, k.b + 104, Add(sum, cap));
            Set(mem, k.b + 104, FpuMax(0xc4fa0000u, F(mem, k.b + 104)));
        } else {
            f23 = sum;
            Set(mem, k.b + 104, 0);
        }
    }
    const uint32_t top = Add(a, F(mem, kGlobal + 24));
    // Channel A+12 / B+12.
    uint32_t acc = DeadZone3(Add(0, f23));
    const uint32_t dt = F(mem, d + 272);
    acc = Add(acc, Mul(Sub(target, F(mem, k.a + 12)), gain));
    Spring(mem, k.b + 12, acc, damping, dt, 0x4476bd75u, 0x41fb53d0u);
    Set(mem, k.a + 12, Add(F(mem, k.a + 12), Mul(F(mem, k.b + 12), dt)));
    if (Lt(top, F(mem, k.a + 12))) {
        Set(mem, k.b + 12, 0);
        Set(mem, k.a + 12, top);
    } else if (Lt(F(mem, k.a + 12), 0)) {
        Set(mem, k.b + 12, 0);
        Set(mem, k.a + 12, 0);
    }
    // Channel A+4 / B+4: the acceleration term only while A+12 is at least a quarter of its range or exactly 0.
    uint32_t acc2 = 0;
    const uint32_t a12 = F(mem, k.a + 12);
    if (Le(Mul(top, 0x3e800000u), a12) || FpuEq(a12, 0)) acc2 = Add(0, f23);
    acc2 = DeadZone3(acc2);
    const uint32_t dt2 = F(mem, d + 272);
    acc2 = Add(acc2, Mul(Sub(0, F(mem, k.a + 4)), gain));
    Spring(mem, k.b + 4, acc2, damping, dt2, 0x4476bd75u, 0x41fb53d0u);
    Set(mem, k.a + 4, Add(F(mem, k.a + 4), Mul(F(mem, k.b + 4), dt2)));
    if (Lt(0x3e860a90u, F(mem, k.a + 4))) {
        Set(mem, k.b + 4, 0);
        Set(mem, k.a + 4, 0x3e860a90u);
    } else if (Lt(F(mem, k.a + 4), 0xbe860a90u)) {
        Set(mem, k.b + 4, 0);
        Set(mem, k.a + 4, 0xbe860a90u);
    }
    return ret;
}

uint32_t CtrlHeadRoll(const GuestBytes& mem, uint32_t d, uint32_t a) {
    const Blocks k = Of(mem, d);
    const uint32_t na = FpuNeg(a);
    uint32_t ret = 0;
    const uint8_t* car = mem.At(mem.U32(d + 24), 0x10a0);
    const uint32_t roll = CarLerp(car, 0x8c0, 0x670, 0);   // 0x00344888(car, 0)
    const uint32_t absRoll = FpuAbs(roll);
    uint32_t s, c;
    LibmSinCos(roll, &s, &c);
    {
        const uint32_t ax = FpuNeg(F(mem, d + 256));
        const uint32_t t1 = Mul(s, 0x411cccccu);
        const uint32_t t0 = Mul(c, 0xc11cccccu);
        uint32_t y = Mul(ax, s);
        uint32_t x = Mul(ax, c);
        y = Add(y, t0);
        x = Add(x, t1);
        y = FpuNeg(y);
        x = FpuNeg(x);
        const uint32_t angle = LibmAtan2(x, y);   // $f12 = x, $f13 = y
        // B+208 (rate B+212) toward clamp(angle, -a, a).
        const uint32_t dt = F(mem, d + 272);
        uint32_t acc = Add(0, Mul(Sub(FpuMin(FpuMax(angle, na), a), F(mem, k.b + 208)), 0x42c80000u));
        Spring(mem, k.b + 212, acc, 0x41a00000u, dt, 0x3dca2122u, 0x3ea0d97au);
        Set(mem, k.b + 208, Add(F(mem, k.b + 208), Mul(F(mem, k.b + 212), dt)));
        // A+104 (rate B+216) toward clamp(angle + roll, +-0.3489).
        const uint32_t t = FpuMin(FpuMax(Add(angle, roll), 0xbeb2b8c1u), 0x3eb2b8c1u);
        const uint32_t dt2 = F(mem, d + 272);
        acc = Add(0, Mul(Sub(t, F(mem, k.a + 104)), 0x42c80000u));
        Spring(mem, k.b + 216, acc, 0x41a00000u, dt2, 0x3dca2122u, 0x3ea0d97au);
        Set(mem, k.a + 104, Add(F(mem, k.a + 104), Mul(F(mem, k.b + 216), dt2)));
    }
    const uint32_t b208 = F(mem, k.b + 208);
    uint32_t f23 = FpuNeg(F(mem, d + 256));
    const uint32_t cap = Mul(F(mem, d + 272), 0x447a0000u);   // dt * 1000
    const uint32_t sum = Add(f23, F(mem, k.b + 100));
    if (Lt(cap, sum)) {
        f23 = cap;
        ret = 1;
        Set(mem, k.b + 100, Sub(sum, cap));
        Set(mem, k.b + 100, FpuMin(0x43fa0000u, F(mem, k.b + 100)));
    } else {
        const uint32_t neg = FpuNeg(cap);
        if (Lt(sum, neg)) {
            f23 = neg;
            ret = 1;
            Set(mem, k.b + 100, Add(sum, cap));
            Set(mem, k.b + 100, FpuMax(0xc3fa0000u, F(mem, k.b + 100)));
        } else {
            f23 = sum;
            Set(mem, k.b + 100, 0);
        }
    }
    // A+8 (rate B+8) toward B+208.
    uint32_t acc = DeadZone3(Add(0, f23));
    if (F(mem, d + 284) != 0) {
        const uint32_t damping = Mul(0x41a00000u, Mul(FpuSqrt(0x3ec00000u, nullptr), 0x3f866666u));
        const uint32_t dt = F(mem, d + 272);
        acc = Add(acc, Mul(Sub(b208, F(mem, k.a + 8)), 0x4206ffffu));
        Spring(mem, k.b + 8, acc, damping, dt, 0x4476bd75u, 0x41fb53d0u);
        Set(mem, k.a + 8, Add(F(mem, k.a + 8), Mul(F(mem, k.b + 8), dt)));
    } else {
        const uint32_t dt = F(mem, d + 272);
        acc = Add(acc, Mul(Sub(b208, F(mem, k.a + 8)), 0x42b3ffffu));
        Spring(mem, k.b + 8, acc, 0x41a00000u, dt, 0x4476bd75u, 0x41fb53d0u);
        Set(mem, k.a + 8, Add(F(mem, k.a + 8), Mul(F(mem, k.b + 8), dt)));
    }
    if (Lt(a, F(mem, k.a + 8))) {
        Set(mem, k.b + 8, 0);
        Set(mem, k.a + 8, a);
    } else if (Lt(F(mem, k.a + 8), na)) {
        Set(mem, k.b + 8, 0);
        Set(mem, k.a + 8, na);
    }
    // A+0 (rate B+0) toward 0 with the accumulator term.
    {
        uint32_t acc0 = DeadZone3(Add(0, f23));
        const uint32_t dt = F(mem, d + 272);
        acc0 = Add(acc0, Mul(Sub(0, F(mem, k.a + 0)), 0x42b3ffffu));
        Spring(mem, k.b + 0, acc0, 0x41a00000u, dt, 0x4476bd75u, 0x41fb53d0u);
        Set(mem, k.a + 0, Add(F(mem, k.a + 0), Mul(F(mem, k.b + 0), dt)));
        if (Lt(0x3db2b8c1u, F(mem, k.a + 0))) {
            Set(mem, k.b + 0, 0);
            Set(mem, k.a + 0, 0x3db2b8c1u);
        } else if (Lt(F(mem, k.a + 0), 0xbdb2b8c1u)) {
            Set(mem, k.b + 0, 0);
            Set(mem, k.a + 0, 0xbdb2b8c1u);
        }
    }
    // Look gain A+100 toward clamp(0.79577 |roll| + 0.375, 0.375, 1) at rate clamp(5.7296 |dA8/dt| + 0.5, 0.5, 5).
    const uint32_t goal = FpuMin(FpuMax(Add(Mul(0x3f4bb7e3u, absRoll), 0x3ebffffeu), 0x3ec00000u), kOne);
    uint32_t speed = FpuAbs(Sub(F(mem, k.a + 8), F(mem, mem.U32(mem.U32(d + 4)) + 8)));
    speed = Mul(speed, F(mem, d + 276));
    const uint32_t rate = FpuMin(FpuMax(Add(Mul(0x40b758b3u, speed), 0x3efffffeu), kHalf), 0x40a00000u);
    bool snap;
    if (Lt(F(mem, k.a + 100), goal)) {
        Set(mem, k.a + 100, Add(F(mem, k.a + 100), Mul(rate, F(mem, d + 272))));
        snap = Lt(goal, F(mem, k.a + 100));
    } else {
        Set(mem, k.a + 100, Sub(F(mem, k.a + 100), Mul(rate, F(mem, d + 272))));
        snap = Lt(F(mem, k.a + 100), goal);
    }
    if (snap) Set(mem, k.a + 100, goal);
    return ret;
}

void CtrlSeat(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    const uint32_t g20 = F(mem, kGlobal + 20);
    const uint32_t r = Div(F(mem, k.a + 16), g20);
    const uint32_t dt = F(mem, d + 272);
    uint32_t acc = Sub(Mul(Sub(kOne, r), 0xc11cccccu), Mul(r, 0x4243ffffu));
    acc = Add(0, acc);
    acc = Sub(acc, Mul(F(mem, k.b + 16), 0));
    Set(mem, k.b + 16, Add(F(mem, k.b + 16), Mul(acc, dt)));
    Set(mem, k.b + 96, Add(F(mem, k.b + 96), Mul(F(mem, k.b + 16), dt)));
    const uint32_t floor = F(mem, d + 180);
    if (Le(F(mem, k.b + 96), floor)) {
        Set(mem, k.b + 96, F(mem, d + 180));
        Set(mem, k.b + 16, F(mem, d + 196));
    } else {
        const uint32_t top = Add(F(mem, d + 180), F(mem, kGlobal + 20));
        if (Lt(top, F(mem, k.b + 96))) Set(mem, k.b + 96, Add(F(mem, d + 180), F(mem, kGlobal + 20)));
    }
    Set(mem, k.a + 16, Sub(F(mem, k.b + 96), F(mem, d + 180)));
}

void CtrlHandSpread(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    uint32_t l = Mul(F(mem, k.a + 56), kHalfPi);
    uint32_t r = Mul(F(mem, k.a + 60), kHalfPi);
    l = Mul(FpuMax(Sub(l, 0x3f449807u), 0), 0x3e333333u);
    r = Mul(FpuMax(Sub(r, 0x3f449807u), 0), 0x3e333333u);
    Set(mem, k.a + 140, l);
    Set(mem, k.a + 144, r);
}

void CtrlPedalA(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    const uint32_t target = mem.U32(mem.U32(d + 24) + 0x598);   // 0x003446a8
    const uint32_t v = k.a + 20, rate = k.b + 20;
    uint32_t dt = F(mem, d + 272);
    uint32_t acc = Add(Mul(Sub(target, F(mem, v)), 0x41b80000u), 0);
    acc = Sub(acc, Mul(F(mem, rate), 0x41200000u));
    Set(mem, rate, Add(F(mem, rate), Mul(acc, dt)));
    Set(mem, v, Add(F(mem, v), Mul(F(mem, rate), dt)));
    bool second = false;
    if (Lt(0, F(mem, rate)) && Lt(target, F(mem, v))) second = true;
    else if (Lt(F(mem, rate), 0) && Lt(F(mem, v), target)) second = true;
    if (second) {   // overshoot: stiffer spring
        dt = F(mem, d + 272);
        acc = Add(Mul(Sub(target, F(mem, v)), 0x428a0000u), 0);
        acc = Sub(acc, Mul(F(mem, rate), 0x418a8f5cu));
        Set(mem, rate, Add(F(mem, rate), Mul(acc, dt)));
        Set(mem, v, Add(F(mem, v), Mul(F(mem, rate), dt)));
    }
    if (Lt(kOne, F(mem, v))) {
        Set(mem, rate, 0);
        Set(mem, v, kOne);
    } else if (Lt(F(mem, v), 0)) {
        Set(mem, rate, 0);
        Set(mem, v, 0);
    }
}

void CtrlPedalB(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    const uint32_t target = mem.U32(mem.U32(d + 24) + 0x590);   // 0x003446a0
    const uint32_t v = k.a + 24, rate = k.b + 24;
    const uint32_t dt = F(mem, d + 272);
    uint32_t acc = Add(Mul(Sub(target, F(mem, v)), 0x41f00000u), 0);
    acc = Sub(acc, Mul(F(mem, rate), 0x40a00000u));
    Set(mem, rate, Add(F(mem, rate), Mul(acc, dt)));
    Set(mem, v, Add(F(mem, v), Mul(F(mem, rate), dt)));
    bool snap = false;
    if (Lt(0, F(mem, rate)) && Lt(target, F(mem, v))) snap = true;
    else if (Lt(F(mem, rate), 0) && Lt(F(mem, v), target)) snap = true;
    if (snap) {   // overshoot: stop on the target
        Set(mem, rate, 0);
        Set(mem, v, target);
    }
    if (Lt(kOne, F(mem, v))) {
        Set(mem, rate, 0);
        Set(mem, v, kOne);
    } else if (Lt(F(mem, v), 0)) {
        Set(mem, rate, 0);
        Set(mem, v, 0);
    }
}

void CtrlHeadTilt(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    const uint32_t target = Mul(F(mem, k.a + 8), 0x3e800000u);
    // A+168 (rate B+220).
    {
        const uint32_t v = k.a + 168, rate = k.b + 220;
        const bool far = Lt(FpuAbs(F(mem, v)), FpuAbs(target));
        const uint32_t gain = far ? 0x40800000u : 0x42c80000u;
        const uint32_t damping = far ? 0x40800000u : 0x41a00000u;
        const uint32_t dt = F(mem, d + 272);
        uint32_t acc = Add(0, Mul(Sub(target, F(mem, v)), gain));
        acc = Sub(acc, Mul(F(mem, rate), damping));
        Set(mem, rate, Add(F(mem, rate), Mul(acc, dt)));
        Set(mem, v, Add(F(mem, v), Mul(F(mem, rate), dt)));
    }
    const uint32_t mode = DriverMode(mem, mem.U32(d + 20));   // 0x00402270
    uint32_t scale = 0x3dccccccu;
    if (mode == 1) scale = 0;
    else if (static_cast<int32_t>(mode) >= 3 && static_cast<int32_t>(mode) < 6) scale = 0x3e800000u;
    const uint32_t s = Div(F(mem, k.b + 208), 0x3e860a90u);
    const uint32_t a228 = k.a + 228, b252 = k.b + 252, a232 = k.a + 232, b256 = k.b + 256;
    if (Lt(s, 0)) {
        const uint32_t goal = Add(Mul(FpuMin(FpuMax(FpuNeg(s), 0), kOne), scale), 0x3dccccccu);
        const uint32_t dt = F(mem, d + 272);
        uint32_t acc0 = Add(0, Mul(Sub(goal, F(mem, a228)), 0x42480000u));
        uint32_t acc1 = Add(0, Mul(Sub(0x3dccccccu, F(mem, a232)), 0x41c80000u));
        acc0 = Sub(acc0, Mul(F(mem, b252), 0x41623d70u));
        Set(mem, b252, Add(F(mem, b252), Mul(acc0, dt)));
        Set(mem, a228, Add(F(mem, a228), Mul(F(mem, b252), dt)));
        const uint32_t dt2 = F(mem, d + 272);
        acc1 = Sub(acc1, Mul(F(mem, b256), 0x41200000u));
        Set(mem, b256, Add(F(mem, b256), Mul(acc1, dt2)));
        Set(mem, a232, Add(F(mem, a232), Mul(F(mem, b256), dt2)));
    } else {
        const uint32_t m = Mul(FpuMin(FpuMax(s, 0), kOne), scale);
        const uint32_t dt = F(mem, d + 272);
        uint32_t acc0 = Add(0, Mul(Sub(0x3dccccccu, F(mem, a228)), 0x41c80000u));
        const uint32_t goal = Add(m, 0x3dccccccu);
        uint32_t acc1 = Add(0, Mul(Sub(goal, F(mem, a232)), 0x42480000u));
        acc0 = Sub(acc0, Mul(F(mem, b252), 0x41200000u));
        Set(mem, b252, Add(F(mem, b252), Mul(acc0, dt)));
        Set(mem, a228, Add(F(mem, a228), Mul(F(mem, b252), dt)));
        const uint32_t dt2 = F(mem, d + 272);
        acc1 = Sub(acc1, Mul(F(mem, b256), 0x41623d70u));
        Set(mem, b256, Add(F(mem, b256), Mul(acc1, dt2)));
        Set(mem, a232, Add(F(mem, a232), Mul(F(mem, b256), dt2)));
    }
}

void CtrlBlink(const GuestBytes& mem, uint32_t d, uint32_t flag, uint32_t seed) {
    const Blocks k = Of(mem, d);
    const uint32_t level = k.b + 200, timer = k.a + 148;
    if (mem.U32(k.c + 40) == 1 && F(mem, d + 284) != 0) {
        const uint32_t r = Random(mem, seed);
        Set(mem, level, Add(Mul(kHalf, r), kHalf));
    }
    uint32_t speed = 0x41200000u;
    if (FpuEq(F(mem, timer), 0)) {
        if (flag != 0) {
            const uint32_t r = Random(mem, seed);
            const uint32_t cur = F(mem, level);
            Set(mem, level, FpuMax(cur, Add(Mul(0x3c23d740u, r), 0x3f7d70a3u)));
        }
        const uint32_t r = Random(mem, seed);
        const uint32_t dt = F(mem, d + 272);
        const uint32_t cur = F(mem, level);
        Set(mem, level, Add(cur, Mul(Add(Mul(0x3e4ccccdu, r), 0x3d4cccccu), dt)));
        if (!Lt(kOne, F(mem, level))) speed = 0;
    }
    if (!Lt(0, speed)) return;
    if (Lt(0, F(mem, level))) {
        Set(mem, timer, Add(F(mem, timer), Mul(speed, F(mem, d + 272))));
        if (!Le(kOne, F(mem, timer))) return;
        Set(mem, timer, kOne);
        Set(mem, level, 0);
        return;
    }
    Set(mem, timer, Sub(F(mem, timer), Mul(speed, F(mem, d + 272))));
    if (!Le(F(mem, timer), 0)) return;
    Set(mem, timer, 0);
    const uint32_t r = Random(mem, seed);
    Set(mem, level, Add(Mul(0x3f400000u, r), 0));
    if (Lt(0x3f199999u, F(mem, level))) Set(mem, level, 0x3f799999u);
}

void CtrlBounce(const GuestBytes& mem, uint32_t d, uint32_t seed) {
    const Blocks k = Of(mem, d);
    const uint32_t speed = FpuAbs(F(mem, d + 248));
    uint32_t f20 = Div(speed, 0x41de38e3u);
    if (Lt(kOne, f20)) f20 = kOne;
    const uint32_t r = Random(mem, seed);
    f20 = Mul(f20, Add(Mul(0x3fc00000u, r), 0xbf400000u));
    const uint32_t phase = Mul(Sub(F(mem, k.a + 152), kHalf), 0x40490fdau);
    const uint32_t v = k.a + 152, rate = k.b + 204;
    const uint32_t lin = Mul(FpuNeg(F(mem, d + 248)), 0x42c80000u);
    f20 = Mul(f20, lin);
    f20 = Add(f20, lin);
    f20 = Mul(f20, LibmCos(phase));
    f20 = Sub(f20, Mul(LibmSin(phase), 0x43e10000u));
    uint32_t acc = Add(0, f20);
    acc = Add(acc, Mul(Sub(kHalf, F(mem, v)), 0x3e800000u));
    const uint32_t dt = F(mem, d + 272);
    if (Lt(speed, 0x3fb1c71cu)) {
        acc = Sub(acc, Mul(F(mem, rate), 0x40a00000u));
        Set(mem, rate, Add(F(mem, rate), Mul(acc, dt)));
    } else {
        acc = Sub(acc, F(mem, rate));
        Set(mem, rate, Add(F(mem, rate), Mul(acc, dt)));
    }
    Set(mem, v, Add(F(mem, v), Mul(F(mem, rate), dt)));
    uint32_t bound;
    if (Lt(F(mem, v), 0)) {
        bound = 0;
    } else if (Lt(kOne, F(mem, v))) {
        bound = kOne;
    } else {
        return;
    }
    Set(mem, v, bound);
    Set(mem, rate, Mul(F(mem, rate), 0xbe4cccccu));
}

void CtrlHandWeights(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    const uint32_t g120 = F(mem, kGlobal + 120), lo = F(mem, kGlobal + 124), hi = F(mem, kGlobal + 128);
    const uint32_t l = FpuMin(FpuMax(Mul(Add(F(mem, k.b + 144), kHalfPi), g120), lo), hi);
    const uint32_t wl = FpuMin(FpuMax(Div(l, kHalfPi), 0), kOne);
    const uint32_t r = FpuMin(FpuMax(Mul(Sub(kHalfPi, F(mem, k.b + 148)), g120), lo), hi);
    const uint32_t wr = FpuMin(FpuMax(Div(r, kHalfPi), 0), kOne);
    const uint32_t step = Div(Mul(F(mem, kGlobal + 132), F(mem, d + 272)), kHalfPi);
    const uint32_t dl = Sub(wl, F(mem, k.a + 56));
    const uint32_t dr = Sub(wr, F(mem, k.a + 60));
    if (Lt(FpuAbs(dl), step)) Set(mem, k.a + 56, wl);
    else if (Lt(dl, 0)) Set(mem, k.a + 56, Sub(F(mem, k.a + 56), step));
    else Set(mem, k.a + 56, Add(F(mem, k.a + 56), step));
    if (Lt(FpuAbs(dr), step)) Set(mem, k.a + 60, wr);
    else if (Lt(dr, 0)) Set(mem, k.a + 60, Sub(F(mem, k.a + 60), step));
    else Set(mem, k.a + 60, Add(F(mem, k.a + 60), step));
}

void CtrlHandWeightsFixed(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    const uint32_t mode = DriverMode(mem, mem.U32(d + 20));   // 0x00402270
    if (mode == 4) {
        Set(mem, k.a + 56, 0);
        Set(mem, k.a + 60, 0x3e800000u);
    } else {
        Set(mem, k.a + 56, 0x3e800000u);
        Set(mem, k.a + 60, 0x3e800000u);
    }
}

void CtrlSteerArm(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    {
        const uint32_t l = FpuAbs(F(mem, k.a + 72)), r = FpuAbs(F(mem, k.a + 76));
        const uint32_t m = FpuMin(l, r);
        const uint32_t inv = Div(kOne, Sub(0, 0x3f490fdau));
        const uint32_t off = Mul(inv, Sub(0, Mul(0x3f490fdau, kHalfPi)));
        const uint32_t gain = Mul(inv, Sub(kHalfPi, 0));
        uint32_t x = Add(Mul(gain, m), off);
        x = FpuMin(FpuMax(x, 0), kHalfPi);
        const uint32_t target = Mul(LibmSin(x), 0x3da0d97au);
        const uint32_t v = k.b + 260, rate = k.b + 264;
        const uint32_t dt = F(mem, d + 272);
        uint32_t acc = Add(0, Mul(Sub(target, F(mem, v)), 0x42c80000u));
        acc = Sub(acc, Mul(F(mem, rate), 0x41a00000u));
        Set(mem, rate, Add(F(mem, rate), Mul(acc, dt)));
        Set(mem, v, Add(F(mem, v), Mul(F(mem, rate), dt)));
        Set(mem, k.a + 156, F(mem, k.b + 260));
    }
    if (DriverMode(mem, mem.U32(d + 20)) != 3) return;
    const uint32_t b268 = k.b + 268, b272 = k.b + 272, b224 = k.b + 224, a184 = k.a + 184;
    uint32_t t0, t1;   // targets of B+268 and A+184
    const uint32_t a28 = F(mem, k.a + 28);
    if (Le(0x3dccccccu, a28) && Le(F(mem, k.a + 28), 0x3f666666u)) {
        t0 = 0x3f8074cau;
        t1 = 0xbd4cccccu;
    } else {
        const uint32_t a192 = F(mem, k.a + 192);
        if (Le(0x3dccccccu, a192) && Le(F(mem, k.a + 192), 0x3f666666u)) {
            t0 = mem.U32(k.c + 20) == 1 ? 0x3f543b64u : 0x3f579541u;
            t1 = 0xbd4cccccu;
        } else {
            t0 = 0;
            t1 = 0;
        }
    }
    {
        const uint32_t dt = F(mem, d + 272);
        uint32_t acc = Add(0, Mul(Sub(t0, F(mem, b268)), 0x42800000u));
        acc = Sub(acc, Mul(F(mem, b272), 0x41800000u));
        Set(mem, b272, Add(F(mem, b272), Mul(acc, dt)));
        Set(mem, b268, Add(F(mem, b268), Mul(F(mem, b272), dt)));
    }
    {
        const uint32_t dt = F(mem, d + 272);
        uint32_t acc = Add(0, Mul(Sub(t1, F(mem, a184)), 0x42800000u));
        acc = Sub(acc, Mul(F(mem, b224), 0x41800000u));
        Set(mem, b224, Add(F(mem, b224), Mul(acc, dt)));
        Set(mem, a184, Add(F(mem, a184), Mul(F(mem, b224), dt)));
    }
    Set(mem, k.a + 156, Add(F(mem, k.a + 156), F(mem, b268)));
    Set(mem, k.a + 108, Mul(FpuNeg(F(mem, b268)), kHalf));
}

void CtrlModeTimer(const GuestBytes& mem, uint32_t d) {
    const Blocks k = Of(mem, d);
    const uint32_t mode = DriverMode(mem, mem.U32(d + 20));   // 0x00402270
    const uint32_t t = k.a + 188;
    if (mode == 3) {
        uint32_t bound;
        bool hit;
        if (Le(0x3dccccccu, F(mem, k.a + 28)) && Le(F(mem, k.a + 28), 0x3f666666u)) {
            bound = 0x3dccccccu;
            Set(mem, t, Sub(F(mem, t), F(mem, d + 272)));
            hit = Lt(F(mem, t), bound);
        } else {
            bound = kOne;
            Set(mem, t, Add(F(mem, t), F(mem, d + 272)));
            hit = Lt(bound, F(mem, t));
        }
        if (hit) Set(mem, t, bound);
    } else if (mode == 4) {
        const uint32_t steer = F(mem, k.a + 52);
        const uint32_t slope = Lt(0, steer) ? 0xbf747644u : 0x3f747644u;
        Set(mem, t, FpuMin(FpuMax(Add(Mul(slope, steer), 0x3fdffffdu), 0x3e800000u), kOne));
    }
}

} // namespace gt4::game
