#include "game/physics/car_driver_steer.h"

#include "ee/fpu.h"
#include "game/math/motion_curve.h"
#include "game/physics/car_driver_modes.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u;
constexpr uint32_t kGlobalObject = 0x00846468u;   // 0x0044f4c0

// clamp01(|*a3 - *t1| / *stack[0]) of 0x0040fc78 states 2 / 3 / 5 / 6 / 8.
uint32_t Progress(const GuestBytes& mem, const DriverArmArgs& g) {
    const uint32_t t1 = mem.U32(g.t1), a3 = mem.U32(g.a3), span = mem.U32(g.stack[0]);
    return FpuMin(FpuMax(FpuDiv(FpuAbs(Sub(a3, t1)), span, nullptr), 0), kOne);
}

// *t1 moves toward *a3 by speed * dt; true when it passed *a3. `speed` only reads G and the profile table (never
// written here), so evaluating it before the compare matches the original's call inside each branch.
bool Approach(const GuestBytes& mem, const DriverArmArgs& g, uint32_t speed, uint32_t dt) {
    if (FpuLt(mem.U32(g.t1), mem.U32(g.a3))) {
        const uint32_t v = Add(mem.U32(g.t1), Mul(speed, dt));
        mem.SetU32(g.t1, v);
        return FpuLt(mem.U32(g.a3), v);
    }
    const uint32_t v = Sub(mem.U32(g.t1), Mul(speed, dt));
    mem.SetU32(g.t1, v);
    return FpuLt(v, mem.U32(g.a3));
}

// Tail of 0x0040fc78 states 1 / 4 / 7: *stack[0] = |*a3 - *a2|, state 0 when below `near`, *t1 = *a2.
void Settle(const GuestBytes& mem, const DriverArmArgs& g, uint32_t near) {
    const uint32_t diff = FpuAbs(Sub(mem.U32(g.a3), mem.U32(g.a2)));
    mem.SetU32(g.stack[0], diff);
    if (FpuLt(diff, near)) *g.own = 0;
    mem.SetU32(g.t1, mem.U32(g.a2));
}
} // namespace

DriverArmArgs DriverArmArgsOf(const GuestBytes& mem, uint32_t d, uint32_t k, uint32_t states[2]) {
    const uint32_t A = mem.U32(mem.U32(d + 0));   // 0x00385bd8.. getters: [w0] + offset
    const uint32_t B = mem.U32(mem.U32(d + 8));   // 0x003863d8.. getters: [w2] + offset
    const uint32_t p = 4 * k, m = 4 - 4 * k;      // this side +4k, the other side +4(1-k)
    DriverArmArgs g;
    g.a2 = A + 72 + p;    // 0x00385bd8 / 0x00385be8
    g.a3 = A + 64 + p;    // 0x00385bf8 / 0x00385c08
    g.t0 = A + 80 + p;    // 0x00385c18 / 0x00385c28
    g.t1 = B + 144 + p;   // 0x003863d8 / 0x003863e8
    g.t2 = A + 112 + p;   // 0x00385cb8 / 0x00385cc8
    g.t3 = A + 120 + p;   // 0x00385cd8 / 0x00385ce8
    g.stack[0] = B + 136 + p;   // 0x00386418 / 0x00386428
    g.stack[1] = A + 72 + m;
    g.stack[2] = A + 64 + m;
    g.stack[3] = A + 80 + m;
    g.stack[4] = B + 144 + m;
    g.stack[5] = A + 112 + m;
    g.stack[6] = A + 120 + m;
    g.stack[7] = B + 136 + m;
    g.own = &states[k];
    g.other = &states[1 - k];
    return g;
}

void DriverSetStateByte(const GuestBytes& mem, uint32_t wrapper, uint32_t i, uint32_t v) {
    const uint32_t b = v & 0xffu;
    const uint32_t at = mem.U32(wrapper) + 48;
    if (i == 0) {
        mem.SetU32(at, mem.U32(at) & 0xffffff00u);
        const uint32_t at2 = mem.U32(wrapper) + 48;
        mem.SetU32(at2, mem.U32(at2) | b);
    } else {
        mem.SetU32(at, mem.U32(at) & 0xffff00ffu);
        const uint32_t at2 = mem.U32(wrapper) + 48;
        mem.SetU32(at2, mem.U32(at2) | (b << 8));
    }
}

uint32_t DriverArmLimit(uint32_t side, uint32_t x) {
    uint32_t v = Add(x, side == 0 ? 0xbff14637u : 0x3ff14637u);
    v = FpuMin(FpuMax(v, 0xc020d97au), 0x4020d97au);
    if (side == 0) return FpuLt(0xbf96cbe3u, v) ? 0xbf96cbe3u : v;
    if (side == 1) return FpuLt(v, 0x3f96cbe3u) ? 0x3f96cbe3u : v;
    return v;
}

uint32_t DriverArmRate(const GuestBytes& mem, uint32_t x) {
    // 0x0044f4c0 is never 0: the defaults (12.0, 37.7, 1.5) are always replaced by G +136 / +140 / +144
    // (0x0044fa70 / 0x0044fa80 / 0x0044fa90).
    const uint32_t gain = mem.U32(kGlobalObject + 136);
    const uint32_t lo = mem.U32(kGlobalObject + 140);
    const uint32_t hi = mem.U32(kGlobalObject + 144);
    return FpuMin(FpuMax(Mul(FpuAbs(x), gain), lo), hi);
}

uint32_t DriverArmSpeed(const GuestBytes& mem, uint32_t x, uint32_t y) {
    return DriverProfile(mem, x, DriverArmRate(mem, y));   // tail call 0x004145c8
}

uint32_t DriverArmEase(uint32_t x) {
    uint32_t v = FpuMin(FpuMax(x, 0), kOne);
    v = Sub(v, kHalf);
    v = Add(v, v);
    v = Mul(v, v);
    return Mul(Sub(kOne, v), 0x3dccccccu);
}

void DriverArmServo(const GuestBytes& mem, uint32_t side, uint32_t flag, uint32_t f13, uint32_t dt, uint32_t f15,
                    const DriverArmArgs& g) {
    const auto F = [&](uint32_t a) { return mem.U32(a); };
    const auto S = [&](uint32_t a, uint32_t v) { mem.SetU32(a, v); };
    const uint32_t mag = FpuAbs(f15);
    // Stack locals 0(sp) / 4(sp): the free range of state 0.
    uint32_t lo = side == 0 ? 0xc03f0242u : 0xc034f4aau;
    uint32_t hi = side == 0 ? 0x4034f4aau : 0x403f0242u;
    {
        const uint32_t m = Mul(mag, 0x3dccccccu);
        const uint32_t h = Sub(hi, m);
        const uint32_t l = Add(lo, m);
        if (*g.other != 2) {
            lo = l;
            hi = h;
        }
        lo = FpuMin(lo, 0xc016cbe3u);
        hi = FpuMax(hi, 0x4016cbe3u);
    }
    bool again;
    do {
        again = false;
        const uint32_t state = *g.own;
        switch (state) {
        case 0: {
            const uint32_t x = Add(F(g.t1), f13);
            S(g.t1, x);
            if (flag != 0) {
                if (FpuLt(x, lo)) {
                    S(g.t1, lo);
                    *g.own = 1;
                } else if (FpuLt(hi, x)) {
                    S(g.t1, hi);
                    *g.own = 1;
                }
            }
            const uint32_t v = F(g.t1);
            S(g.a2, v);
            S(g.a3, v);
            S(g.t0, 0);
            break;
        }
        case 1: {
            const uint32_t o = *g.other;
            if (o - 2u < 2u || o == 5 || o == 6) {
                *g.own = 0;
                again = true;
                break;
            }
            uint32_t v;
            if (FpuLt(mag, 0x40490fdau)) {
                v = FpuMin(FpuMax(Add(Mul(0xbde38e3fu, mag), 0x3fcd87a9u), 0x3ea0d97au), 0x3fc90fdau);
                if (FpuLt(F(g.a2), 0)) v = FpuNeg(v);
            } else {
                v = FpuMin(FpuMax(Add(Mul(0x3d888887u, mag), 0xbe56774du), 0x3ea0d97au), 0x3f8cbe4bu);
                if (!FpuLt(F(g.a2), 0)) v = FpuNeg(v);
            }
            S(g.a3, v);
            S(g.t0, 0);
            uint32_t next = 3;
            if (side == 0) {
                if (FpuLt(F(g.stack[1]), F(g.a3))) next = 2;
            } else if (side == 1) {
                if (FpuLt(F(g.a3), F(g.stack[1]))) next = 2;
            }
            *g.own = next;
            Settle(mem, g, 0x3ea0d97au);
            again = true;
            break;
        }
        case 2:
        case 3: {
            const uint32_t r = Progress(mem, g);
            uint32_t e;
            if (state != 3) {
                S(g.t0, 0);
                e = DriverArmEase(r);
            } else {
                S(g.t0, Sub(kOne, r));
                e = Mul(DriverArmEase(r), 0x3dccccccu);
            }
            S(g.t3, e);
            const bool reached = Approach(mem, g, DriverArmSpeed(mem, r, f15), dt);
            if (*g.own == 2) S(g.a2, F(g.t1));
            if (reached) {
                const uint32_t v = F(g.a3);
                S(g.a2, v);
                S(g.t1, v);
                S(g.t0, 0);
                S(g.t3, 0);
                *g.own = 0;
                *g.other = 4;
            }
            break;
        }
        case 4: {
            const uint32_t o = *g.other;
            if (o - 2u < 2u || o == 5 || o == 6) {
                *g.own = 0;
                again = true;
                break;
            }
            const uint32_t w = F(g.stack[3]);
            const uint32_t inv = Sub(kOne, w);
            const uint32_t p = F(g.stack[1]);
            const uint32_t q = F(g.stack[2]);
            S(g.t0, 0);
            const uint32_t r = DriverArmLimit(side, Add(Mul(p, inv), Mul(q, w)));
            S(g.a3, r);
            uint32_t next = 6;
            if (side == 0) {
                if (FpuLt(F(g.stack[1]), r)) next = 5;
            } else if (side == 1) {
                if (FpuLt(r, F(g.stack[1]))) next = 5;
            }
            *g.own = next;
            Settle(mem, g, 0x3ea0d97au);
            again = true;
            break;
        }
        case 5:
        case 6: {
            const uint32_t r = Progress(mem, g);
            if (state != 6) {
                S(g.t0, 0);
                S(g.t3, DriverArmEase(r));
            } else {
                S(g.t0, Sub(kOne, r));
                S(g.t3, 0);
            }
            const bool reached = Approach(mem, g, DriverArmSpeed(mem, r, f15), dt);
            if (*g.own == 5) S(g.a2, F(g.t1));
            if (reached) {
                const uint32_t v = F(g.a3);
                S(g.a2, v);
                S(g.t1, v);
                S(g.t0, 0);
                S(g.t3, 0);
                *g.own = 0;
            }
            break;
        }
        case 7:
            *g.own = 8;
            S(g.a3, side != 0 ? 0x3f8cbe4bu : 0xbf8cbe4bu);
            Settle(mem, g, 0x3e20d97au);
            again = true;
            break;
        case 8: {
            if (*g.other == 2) {
                *g.own = 0;
                *g.other = 4;
                break;
            }
            const uint32_t r = Progress(mem, g);
            S(g.t3, DriverArmEase(r));
            const bool reached = Approach(mem, g, DriverArmSpeed(mem, r, f15), dt);
            S(g.a2, F(g.t1));
            if (reached) {
                const uint32_t v = F(g.a3);
                S(g.a2, v);
                S(g.t1, v);
                S(g.t0, 0);
                S(g.t3, 0);
                S(g.t1, F(g.a3));
                *g.own = 0;
            }
            break;
        }
        default:   // sltiu state, 9: no case
            break;
        }
    } while (again);
}

void DriverArmSweep(const GuestBytes& mem, uint32_t side, uint32_t flag, uint32_t steer, uint32_t f13, uint32_t dt,
                    uint32_t f15, const DriverArmArgs& g) {
    const auto F = [&](uint32_t a) { return mem.U32(a); };
    const auto S = [&](uint32_t a, uint32_t v) { mem.SetU32(a, v); };
    const uint32_t backwards = FpuLe(0, f13) ? 0u : 1u;
    const uint32_t widen = side == backwards ? 0x3eb2b8c1u : 0u;
    const uint32_t near0 = side != 0 ? 0x3f1c61a9u : 0xc021f76fu;   // $f31
    const uint32_t near1 = side != 0 ? 0x4021f76fu : 0xbf1c61a9u;   // $f30
    const uint32_t far1 = Add(near1, widen);                       // $f27
    const uint32_t far0 = Sub(near0, widen);                       // $f26
    bool again;
    do {
        again = false;
        const uint32_t state = *g.own;
        if (state == 1) {
            const uint32_t o = *g.other;
            *g.own = (o - 2u < 2u || o == 5 || o == 6) ? 0u : 2u;
            again = true;
        } else if (static_cast<int32_t>(state) >= 2) {
            if (state != 2) break;
            const uint32_t base = Sub(steer, 0x4016cbe3u);
            for (int32_t k = 0; k < 8; ++k) {
                uint32_t a = Add(base, Mul(FpuCvtSW(static_cast<uint32_t>(k % 4)), 0x3fc90fdau));
                a = Sub(a, 0xc0490fdau);
                const uint32_t turns = MotionFloor(FpuDiv(a, 0x40c90fdau, nullptr));   // 0x00422a20
                a = Sub(a, Mul(FpuCvtSW(turns), 0x40c90fdau));
                a = Add(a, 0xc0490fdau);
                const bool inside = k < 4 ? (FpuLe(near0, a) && FpuLe(a, near1)) : (FpuLe(far0, a) && FpuLe(a, far1));
                if (inside) {
                    S(g.a3, a);
                    break;
                }
            }
            const bool reached = Approach(mem, g, DriverArmRate(mem, f15), dt);
            S(g.a2, F(g.t1));
            if (reached) {
                const uint32_t v = F(g.a3);
                S(g.a2, v);
                S(g.t1, v);
                S(g.t0, 0);
                S(g.t3, 0);
                *g.own = 0;
                *g.other = 0;
            }
        } else if (state == 0) {
            const uint32_t x = Add(F(g.t1), f13);
            S(g.t1, x);
            uint32_t v = x;
            if (flag != 0) {
                bool hit = FpuLe(x, far0) && (FpuLt(f13, 0) || *g.other == 0);
                if (!hit) {
                    v = F(g.t1);
                    hit = FpuLe(far1, v) && (FpuLt(0, f13) || *g.other == 0);
                }
                if (hit) {
                    *g.own = 1;
                    v = F(g.t1);
                }
            }
            S(g.a2, v);
            S(g.a3, v);
            S(g.t0, 0);
        }
    } while (again);
}

void DriverArmHold(const GuestBytes& mem, uint32_t f13, const DriverArmArgs& g) {
    mem.SetU32(g.t1, Add(mem.U32(g.t1), f13));
    *g.own = 0;
    const uint32_t v = mem.U32(g.t1);
    mem.SetU32(g.a2, v);
    mem.SetU32(g.a3, v);
    mem.SetU32(g.t0, 0);
    const uint32_t z = mem.U32(g.t0);
    mem.SetU32(g.t3, z);
    mem.SetU32(g.t2, z);
}

namespace {
// Common frame of 0x00410e60 / 0x00410880 / 0x00410b70: side states from C +48 / +49 (0x00385ee0 / 0x00385ee8),
// side 0 then side 1 (dt re-read before each call), states written back with 0x00386030.
template <typename Call>
void BothSides(const GuestBytes& mem, uint32_t d, Call call) {
    const uint32_t c = mem.U32(mem.U32(d + 12));
    uint32_t states[2] = {mem.U8(c + 48), mem.U8(c + 49)};
    for (uint32_t k = 0; k < 2; ++k) call(k, mem.U32(d + 272), DriverArmArgsOf(mem, d, k, states));
    DriverSetStateByte(mem, mem.U32(d + 12), 0, states[0]);
    DriverSetStateByte(mem, mem.U32(d + 12), 1, states[1]);
}
} // namespace

void DriverArmsServo(const GuestBytes& mem, uint32_t d, uint32_t, uint32_t f13, uint32_t f14, uint32_t flag) {
    BothSides(mem, d, [&](uint32_t k, uint32_t dt, const DriverArmArgs& g) { DriverArmServo(mem, k, flag, f13, dt, f14, g); });
}

void DriverArmsHold(const GuestBytes& mem, uint32_t d, uint32_t, uint32_t f13, uint32_t, uint32_t) {
    BothSides(mem, d, [&](uint32_t, uint32_t, const DriverArmArgs& g) { DriverArmHold(mem, f13, g); });
}

void DriverArmsSweep(const GuestBytes& mem, uint32_t d, uint32_t steer, uint32_t f13, uint32_t f14, uint32_t flag) {
    BothSides(mem, d, [&](uint32_t k, uint32_t dt, const DriverArmArgs& g) {
        DriverArmSweep(mem, k, flag, steer, f13, dt, f14, g);
    });
}

void DriverArmsServoSingle(const GuestBytes& mem, uint32_t d, uint32_t, uint32_t f13, uint32_t f14) {
    const uint32_t c = mem.U32(mem.U32(d + 12));
    uint32_t states[2] = {mem.U8(c + 48), mem.U8(c + 49)};
    DriverArmServo(mem, 0, 0, f13, mem.U32(d + 272), f14, DriverArmArgsOf(mem, d, 0, states));
    const uint32_t A = mem.U32(mem.U32(d + 0)), B = mem.U32(mem.U32(d + 8));
    const uint32_t v = Add(Sub(mem.U32(B + 156), mem.U32(A + 36)), 0x3e060a90u);   // 0x00386408 / 0x00385b68
    mem.SetU32(B + 148, v);
    mem.SetU32(A + 68, v);
    mem.SetU32(A + 76, v);
    mem.SetU32(A + 84, 0);
    DriverSetStateByte(mem, mem.U32(d + 12), 0, states[0]);
    DriverSetStateByte(mem, mem.U32(d + 12), 1, states[1]);
}

} // namespace gt4::game
