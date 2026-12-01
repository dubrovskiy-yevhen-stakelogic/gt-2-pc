#include "game/physics/car_driver_modes.h"

#include "ee/fpu.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kTwo = 0x40000000u, kThree = 0x40400000u;
constexpr uint32_t kGlobalObject = 0x00846468u;   // 0x0044f4c0
constexpr uint32_t kProfileTable = 0x00622a20u;   // 0x004145c8: 11 floats
constexpr uint32_t kProfileScale = 0x3f4cccccu;    // f13 of every 0x004145c8 call in 0x00412c78
constexpr uint32_t kRateLimit2 = 0x401de9e5u, kRateLimit = 0x3fc90fdau;
constexpr uint32_t kSettled = 0x3c8efa34u;

// Second-order servo of value [q] (rate [p]) toward `target`, inline in 0x00412c78 states 6 / 19 / 32 (kp 100,
// kd 20), 0x00413fc8 (kp 100, kd 20, accumulator register 0 added as the second operand) and 0x00414130 state 6
// (kp 16, kd 8). `acc` is the stack accumulator word of the original (stored twice, then cleared).
void Servo(const GuestBytes& mem, uint32_t* acc, uint32_t p, uint32_t q, uint32_t target, uint32_t kp, uint32_t kd,
           uint32_t dt, bool accSecond) {
    const uint32_t err = Mul(Sub(target, mem.U32(q)), kp);
    uint32_t a = accSecond ? Add(err, *acc) : Add(*acc, err);
    *acc = a;
    a = Sub(a, Mul(mem.U32(p), kd));
    *acc = a;
    const uint32_t r = Add(mem.U32(p), Mul(a, dt));
    mem.SetU32(p, r);
    if (FpuLt(kRateLimit2, Mul(r, r))) mem.SetU32(p, FpuLt(0, r) ? kRateLimit : FpuNeg(kRateLimit));
    mem.SetU32(q, Add(mem.U32(q), Mul(mem.U32(p), dt)));
    *acc = 0;
}
} // namespace

int32_t DriverContactSide(const GuestBytes& mem, uint32_t car) {
    if (FpuLt(0, mem.U32(car + 0x58c))) return 1;
    if (FpuLt(0, mem.U32(car + 0x590))) return -1;
    return 0;
}

uint32_t DriverMode3Pitch(int32_t k) { return k == 1 ? 0u : 0xbedf66f1u; }

uint32_t DriverMode3Roll(int32_t s) {
    if (s == -1) return 0xbd32b8c1u;
    if (s == 1) return 0x3d32b8c1u;
    return 0;
}

uint32_t DriverMode4Target(int32_t s) {
    if (s == 1) return 0x3f060a90u;
    if (s == -1) return 0xbdb2b8c1u;
    return 0;
}

uint32_t DriverProfile(const GuestBytes& mem, uint32_t x, uint32_t scale) {
    if (FpuLe(x, 0)) return Mul(mem.U32(kProfileTable), scale);
    if (FpuLe(kOne, x)) return Mul(mem.U32(kProfileTable + 40), scale);
    const uint32_t x10 = Mul(x, 0x41200000u);
    const uint32_t i = FpuCvtWS(x10);
    const uint32_t frac = Sub(x10, FpuCvtSW(i));
    const uint32_t hi = mem.U32(kProfileTable + ((i + 1u) << 2));
    const uint32_t lo = mem.U32(kProfileTable + (i << 2));
    const uint32_t b = Mul(hi, frac);
    const uint32_t a = Mul(lo, Sub(kOne, frac));
    return Mul(Add(a, b), scale);
}

void DriverMode3(const GuestBytes& mem, uint32_t d) {
    const auto F = [&](uint32_t a) { return mem.U32(a); };
    const auto S = [&](uint32_t a, uint32_t v) { mem.SetU32(a, v); };
    const auto A = [&] { return mem.U32(mem.U32(d + 0)); };
    const auto B = [&] { return mem.U32(mem.U32(d + 8)); };
    const auto C = [&] { return mem.U32(mem.U32(d + 12)); };
    const auto Dt = [&] { return mem.U32(d + 272); };
    const auto SetState = [&](uint32_t v) { S(C() + 24, v); };   // 0x00385f70

    const uint32_t car = F(d + 24);
    const uint32_t s4 = mem.U8(car + 0x624);
    const int32_t s5 = DriverContactSide(mem, car);
    if (F(C() + 40) == 1) {
        S(C() + 0, s4);
        S(C() + 16, static_cast<uint32_t>(s5));
        S(A() + 36, DriverMode3Pitch(static_cast<int32_t>(s4)));
        S(A() + 196, DriverMode3Roll(s5));
    }
    const uint32_t s7 = F(C());
    const uint32_t c16 = F(C() + 16);
    const bool sideSame = static_cast<uint32_t>(s5) == c16;
    S(C() + 52, s4 == s7 ? 0u : 1u);
    const uint32_t s6 = F(C() + 52);
    const uint32_t s8 = F(C() + 8);
    S(C() + 4, s4);
    S(C() + 20, static_cast<uint32_t>(s5));
    S(C() + 12, s6);
    // Three (accumulator, rate, value) groups of the original's stack (sp +0 / +16 / +32) and a scratch one (+48).
    uint32_t l1 = 0, l2 = 0, l3 = 0, l4 = 0;
    const uint32_t p1 = B() + 28, q1 = A() + 28;
    const uint32_t p2 = B() + 228, q2 = A() + 192;
    const uint32_t p3 = B() + 236, q3 = A() + 208;
    S(A() + 48, 0);
    S(A() + 32, 0);

    // "1 - value" restart of a group (states 1 / 8 / 14 / 21 / 27 / 34).
    const auto Restart = [&](uint32_t* l, uint32_t p, uint32_t q, bool above) {
        const uint32_t x = F(q);
        const bool c = above ? FpuLt(kHalf, x) : FpuLt(x, kHalf);
        *l = 0;
        S(p, 0);
        if (c) S(q, FpuMin(FpuMax(Sub(kOne, x), 0), kOne));
    };
    // Profile step of a group (states 3 / 16 / 29 with bias 0, 9 / 22 / 35 with bias 1).
    const auto Step = [&](uint32_t* l, uint32_t p, uint32_t q, bool bias) {
        uint32_t x = F(q);
        x = Add(x, x);
        if (bias) x = Sub(x, kOne);
        S(p, DriverProfile(mem, x, kProfileScale));
        const uint32_t dt = Dt();
        S(p, Add(F(p), Mul(*l, dt)));
        S(q, Add(F(q), Mul(F(p), dt)));
        *l = 0;
    };
    const auto Clear = [&](uint32_t* l, uint32_t p, uint32_t q) {
        *l = 0;
        S(p, 0);
        S(q, 0);
    };
    // Timer B +108 against global +48 (0x0044f910); true when it expired.
    const auto Timer = [&] {
        S(B() + 108, Add(F(B() + 108), Dt()));
        const uint32_t t = B() + 108;
        return !FpuLt(F(t), F(kGlobalObject + 48));
    };
    const auto Ramp = [&](bool up) {   // A +224 +- 2 dt
        const uint32_t a = A() + 224;
        const uint32_t dt = Dt();
        const uint32_t v = F(a);
        S(a, up ? Add(v, Add(dt, dt)) : Sub(v, Add(dt, dt)));
        return F(A() + 224);
    };
    // Steering-angle servo toward `target` on (rate p, value q); true (and value = target) once settled.
    const auto Settle = [&](uint32_t p, uint32_t q, uint32_t target) {
        Servo(mem, &l4, p, q, target, 0x42c80000u, 0x41a00000u, Dt(), false);
        if (!FpuLt(FpuAbs(Sub(target, F(q))), kSettled)) return false;
        l4 = 0;
        S(p, 0);
        S(q, target);
        return true;
    };

    const uint32_t state = F(C() + 24);
    switch (state) {
    case 0:   // 0x00412e50
        Clear(&l1, p1, q1);
        Clear(&l2, p2, q2);
        if (s6 != s8) {
            SetState(27);
            S(A() + 224, kTwo);
        } else if (s4 != s7) {
            SetState(1);
            S(A() + 224, 0);
        } else if (!sideSame) {
            SetState(14);
            S(A() + 224, kOne);
        }
        break;
    case 1:   // 0x00412ed0
        Restart(&l1, p1, q1, true);
        SetState(3);
        [[fallthrough]];
    case 3:   // 0x00412f34
        if (s4 == s7) {
            SetState(8);
            break;
        }
        Step(&l1, p1, q1, false);
        if (FpuLt(F(q1), kHalf)) break;
        S(p1, 0);
        S(q1, kHalf);
        SetState(6);
        break;
    case 6:   // 0x00412fd8
        if (Settle(B() + 36, A() + 36, DriverMode3Pitch(static_cast<int32_t>(s4)))) {
            S(C() + 0, s4);
            SetState(7);
            S(B() + 108, 0);
        }
        break;
    case 7:   // 0x00413118
        if (s6 != s8) {
            SetState(12);
            S(A() + 224, 0);
        } else if (!sideSame) {
            SetState(10);
            S(A() + 224, 0);
        } else if (Timer()) {
            SetState(8);
        }
        break;
    case 8:   // 0x004131b0
        Restart(&l1, p1, q1, false);
        SetState(9);
        [[fallthrough]];
    case 9:   // 0x00413214
        Step(&l1, p1, q1, true);
        if (s4 != s7) {
            SetState(1);
            break;
        }
        if (FpuLt(F(q1), kOne)) break;
        SetState(0);
        Clear(&l1, p1, q1);
        break;
    case 10:   // 0x004132d8
        l2 = 0;
        S(p2, 0);
        S(q2, kHalf);
        SetState(11);
        [[fallthrough]];
    case 11:   // 0x00413308
        if (!FpuLe(kOne, Ramp(true))) break;
        S(A() + 224, kOne);
        SetState(14);
        Clear(&l1, p1, q1);
        break;
    case 23:   // 0x00413360
        l1 = 0;
        S(p1, 0);
        S(q1, kHalf);
        SetState(24);
        [[fallthrough]];
    case 24:   // 0x00413390
        if (!FpuLe(Ramp(false), 0)) break;
        S(A() + 224, 0);
        SetState(1);
        Clear(&l2, p2, q2);
        break;
    case 12:   // 0x004133f8
        l3 = 0;
        S(p3, 0);
        S(q3, kHalf);
        SetState(13);
        S(A() + 224, kThree);
        [[fallthrough]];
    case 13:   // 0x0041343c
        if (!FpuLe(Ramp(false), kTwo)) break;
        S(A() + 224, kTwo);
        SetState(27);
        Clear(&l1, p1, q1);
        break;
    case 36:   // 0x004134b0
        l1 = 0;
        S(p1, 0);
        S(q1, kHalf);
        SetState(37);
        [[fallthrough]];
    case 37:   // 0x004134e0
        if (!FpuLe(kThree, Ramp(true))) break;
        S(A() + 224, 0);
        SetState(1);
        Clear(&l3, p3, q3);
        break;
    case 25:   // 0x00413538
        l3 = 0;
        S(p3, 0);
        S(q3, kHalf);
        SetState(26);
        [[fallthrough]];
    case 26:   // 0x00413568
        if (!FpuLe(kTwo, Ramp(true))) break;
        S(A() + 224, kTwo);
        SetState(27);
        Clear(&l2, p2, q2);
        break;
    case 38:   // 0x004135e0
        l2 = 0;
        S(p2, 0);
        S(q2, kHalf);
        SetState(39);
        [[fallthrough]];
    case 39:   // 0x00413610
        if (!FpuLe(Ramp(false), kOne)) break;
        S(A() + 224, kOne);
        SetState(14);
        Clear(&l3, p3, q3);
        break;
    case 14:   // 0x00413688
        Restart(&l2, p2, q2, true);
        SetState(16);
        [[fallthrough]];
    case 16:   // 0x004136f0
        if (sideSame) {
            SetState(21);
            break;
        }
        Step(&l2, p2, q2, false);
        if (FpuLt(F(q2), kHalf)) break;
        S(p2, 0);
        S(q2, kHalf);
        SetState(19);
        break;
    case 19:   // 0x00413798
        if (Settle(B() + 232, A() + 196, DriverMode3Roll(s5))) {
            S(C() + 16, static_cast<uint32_t>(s5));
            SetState(20);
            S(B() + 108, 0);
        }
        break;
    case 20:   // 0x004138d8
        if (s6 != s8) {
            SetState(25);
            S(A() + 224, kOne);
        } else if (s4 != s7) {
            SetState(23);
            S(A() + 224, kOne);
        } else if (Timer()) {
            SetState(21);
        }
        break;
    case 21:   // 0x00413978
        Restart(&l2, p2, q2, false);
        SetState(22);
        [[fallthrough]];
    case 22:   // 0x004139e0
        Step(&l2, p2, q2, true);
        if (!sideSame) {
            SetState(14);
            break;
        }
        if (FpuLt(F(q2), kOne)) break;
        SetState(0);
        Clear(&l2, p2, q2);
        break;
    case 27:   // 0x00413aa0
        Restart(&l3, p3, q3, true);
        SetState(29);
        [[fallthrough]];
    case 29:   // 0x00413b08
        if (s6 == s8) {
            SetState(34);
            break;
        }
        Step(&l3, p3, q3, false);
        if (FpuLt(F(q3), kHalf)) break;
        S(p3, 0);
        S(q3, kHalf);
        SetState(32);
        break;
    case 32:   // 0x00413bb0
        if (Settle(B() + 240, A() + 212, s6 == 1 ? 0x3db2b8c1u : 0u)) {
            S(C() + 8, s6);
            SetState(33);
            S(B() + 108, 0);
        }
        break;
    case 33:   // 0x00413d10
        if (s4 != s7) {
            SetState(36);
            S(A() + 224, kTwo);
        } else if (!sideSame) {
            SetState(38);
            S(A() + 224, kTwo);
        } else if (Timer()) {
            SetState(34);
        }
        break;
    case 34:   // 0x00413db0
        Restart(&l3, p3, q3, false);
        SetState(35);
        [[fallthrough]];
    case 35:   // 0x00413e18
        Step(&l3, p3, q3, true);
        if (s6 != s8) {
            SetState(27);
            break;
        }
        if (FpuLt(F(q3), kOne)) break;
        SetState(0);
        Clear(&l3, p3, q3);
        break;
    default:   // 2, 4, 5, 15, 17, 18, 28, 30, 31 and >= 40 (unsigned): 0x00413ed4
        break;
    }
    // 0x00413ed4.
    S(A() + 200, FpuDiv(F(A() + 196), 0x3db2b8c1u, nullptr));
    S(A() + 216, FpuDiv(F(A() + 212), 0x3db2b8c1u, nullptr));
}

void DriverMode4(const GuestBytes& mem, uint32_t d) {
    const uint32_t w0 = mem.U32(d + 0);
    mem.SetU32(mem.U32(w0) + 28, kHalf);
    mem.SetU32(mem.U32(w0) + 48, 0);
    mem.SetU32(mem.U32(w0) + 32, 0);
    const uint32_t target = DriverMode4Target(DriverContactSide(mem, mem.U32(d + 24)));
    if (mem.U32(mem.U32(mem.U32(d + 12)) + 40) == 1) mem.SetU32(mem.U32(w0) + 36, target);
    const uint32_t p = mem.U32(mem.U32(d + 8)) + 36;
    const uint32_t q = mem.U32(w0) + 36;
    uint32_t acc = 0;
    Servo(mem, &acc, p, q, target, 0x42c80000u, 0x41a00000u, mem.U32(d + 272), true);
}

void DriverMode5(const GuestBytes& mem, uint32_t d) {
    const auto F = [&](uint32_t a) { return mem.U32(a); };
    const auto S = [&](uint32_t a, uint32_t v) { mem.SetU32(a, v); };
    const auto A = [&] { return mem.U32(mem.U32(d + 0)); };
    const auto B = [&] { return mem.U32(mem.U32(d + 8)); };
    const auto C = [&] { return mem.U32(mem.U32(d + 12)); };
    constexpr uint32_t kScale = 0xbf060a90u;   // f24
    const uint32_t p = B() + 236, q = A() + 208;
    uint32_t acc = 0;
    const uint32_t lever = mem.U32(F(d + 24) + 0x598);   // 0x003446a8
    const uint32_t target = Mul(Mul(Sub(lever, 0x3f400000u), 0x40800000u), kScale);
    const int32_t state = static_cast<int32_t>(F(C() + 24));
    // Linear ramp of q toward `goal` (states 3 / 9): rate p += (L + (goal - q) 100 - p 20) dt, q += p dt.
    const auto Ramp = [&](uint32_t goal) {
        const uint32_t dt = F(d + 272);
        uint32_t a = Add(acc, Mul(Sub(goal, F(q)), 0x42c80000u));
        acc = a;
        a = Sub(a, Mul(F(p), 0x41a00000u));
        acc = a;
        S(p, Add(F(p), Mul(a, dt)));
        S(q, Add(F(q), Mul(F(p), dt)));
        acc = 0;
    };
    if (state == 0) {   // 0x00414200
        const bool go = FpuLt(0x3f400000u, lever);
        acc = 0;
        S(p, 0);
        S(q, 0);
        if (go) S(C() + 24, 3);
    } else if (state == 3) {   // 0x00414228
        Ramp(0x3fc00000u);
        if (FpuLe(kOne, F(q))) {
            S(p, 0);
            S(q, kOne);
            S(C() + 24, 6);
        }
    } else if (state == 6) {   // 0x004142e0
        uint32_t l = 0;
        const uint32_t pb = B() + 36, qa = A() + 36;
        Servo(mem, &l, pb, qa, target, 0x41800000u, 0x41000000u, F(d + 272), false);
        if (FpuLt(0, F(A() + 36))) {
            S(pb, 0);
            S(qa, 0);
            S(C() + 24, 9);
        }
    } else if (state == 9) {   // 0x004143f0
        Ramp(0xbf000000u);
        if (FpuLt(F(q), 0)) {
            S(p, 0);
            S(q, 0);
            S(C() + 24, 0);
        }
    }
    // 0x00414494.
    S(A() + 48, 0);
    S(A() + 28, 0);
    S(A() + 32, 0);
    if (FpuLe(kOne, F(q))) {
        uint32_t v = F(A() + 36);
        const uint32_t out = A() + 176;
        v = FpuDiv(v, kScale, nullptr);
        const uint32_t r = Sub(kOne, v);
        S(out, Sub(Mul(v, 0xbf860a90u), Mul(r, kRateLimit)));
    } else {
        S(A() + 176, Mul(F(q), 0xbf860a90u));
    }
}

} // namespace gt4::game
