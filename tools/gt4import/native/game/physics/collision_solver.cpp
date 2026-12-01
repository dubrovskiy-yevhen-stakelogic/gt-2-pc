#include "game/physics/collision_solver.h"
#include "game/physics/solver.h"

#include "ee/fpu.h"
#include "game/math/libm.h"
#include "game/course/runway.h"
#include "game/race/dynamics.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }   // mul.s fd, fs, ft -> Mul(fs, ft)
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u;
constexpr uint32_t kPoint = 68;
} // namespace

void SolverOutlineFromPose(const GuestRam& g, uint32_t s) {
    uint32_t c0, c1;   // 0x0057d8a0 -> sp+0 (c0), sp+4 (c1)
    LibmSinCos(g.U32(s + 0x39c), &c0, &c1);
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t p = s + kPoint * i;
        const uint32_t lx = g.U32(p + 8);
        g.SetU32(p + 24, Add(Sub(Mul(c1, lx), Mul(c0, g.U32(p + 12))), g.U32(s + 0x390)));
        g.SetU32(p + 28, Add(Add(Mul(c0, lx), Mul(c1, g.U32(p + 12))), g.U32(s + 0x394)));
    }
}

void SolverClearContact(const GuestRam& g, uint32_t s) {
    g.SetU32(s + 0x3f0, 0);
    g.SetU32(s + 0x404, 0x40000000u);
    g.SetU32(s + 0x3f4, 0);
    g.SetU32(s + 0x3f8, 0);
    g.SetU32(s + 0x400, 0);
}

void SolverFlagLateContact(const GuestRam& g, uint32_t s, uint32_t t) {
    if (g.U32(s + 0x400) == 0) return;
    const uint32_t t0 = g.U32(s + 0x38c);
    const uint32_t tc = Add(Mul(Sub(g.U32(s + 0x3a0), t0), g.U32(s + 0x404)), t0);
    if (FpuLt(tc, t)) g.SetU32(s + 0x444, 1);
}

void SolverSetContactMode(const GuestRam& g, uint32_t s, uint32_t m) {
    if (g.U32(s + 0x430) != 0 && m == 0)
        for (uint32_t i = 0; i < 8; ++i) g.SetU32(s + 0x28 + kPoint * i, g.U32(s + 0x28 + kPoint * i) & ~2u);
    g.SetU32(s + 0x430, m);
}

void SolverTranslate(const GuestRam& g, uint32_t s, uint32_t dx, uint32_t dy) {
    g.SetU32(s + 0x390, Add(g.U32(s + 0x390), dx));
    g.SetU32(s + 0x394, Add(g.U32(s + 0x394), dy));
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t p = s + 8 + kPoint * i;
        const uint32_t x = Add(g.U32(p + 16), dx), y = Add(g.U32(p + 20), dy);
        g.SetU32(p + 16, x);
        g.SetU32(p + 20, y);
    }
}

uint32_t SolverWrapTurns(uint32_t a) {
    const uint32_t kPi = 0x40490fdau, kTwoPi = 0x40c90fdau;
    const uint32_t q = Div(Add(FpuAbs(a), kPi), kTwoPi);
    const int32_t n = static_cast<int32_t>(FpuCvtWS(q));
    if (n < 8) return a;
    const uint32_t nf = FpuCvtSW(static_cast<uint32_t>(n));
    if (FpuLt(a, 0)) return Add(a, Mul(nf, kTwoPi));
    return Add(a, Mul(nf, 0xc0c90fdau));
}

uint32_t SolverClampSpin(uint32_t w) {
    const uint32_t lim = 0x427b53d0u;
    if (FpuLt(FpuAbs(w), lim)) return w;
    return FpuLt(w, 0) ? 0xc27b53d0u : lim;
}

void SolverPublish(const GuestRam& g, uint32_t s) {
    const uint32_t a = g.U32(s + 0x3a8), b = g.U32(s + 0x3ac), c = g.U32(s + 0x3c4), d = g.U32(s + 0x3c8);
    const uint32_t e = g.U32(s + 0x3cc), f = g.U32(s + 0x3a4);
    g.SetU32(s + 0x458, a);
    g.SetU32(s + 0x45c, b);
    g.SetU32(s + 0x460, c);
    g.SetU32(s + 0x464, d);
    g.SetU32(s + 0x468, e);
    const uint32_t yaw = g.U32(s + 0x3b0);
    g.SetU32(s + 0x454, f);
    g.SetU32(s + 0x474, SolverWrapTurns(yaw));
    g.SetU32(s + 0x480, SolverClampSpin(g.U32(s + 0x3d0)));
}

void SolverAdvanceTo(const GuestRam& g, uint32_t s, uint32_t t) {
    const uint32_t t0 = g.U32(s + 0x38c);
    const uint32_t span = Sub(g.U32(s + 0x3a0), t0);
    uint32_t k = 0;
    if (!FpuEq(span, 0)) k = Div(Sub(t, t0), span);
    const uint32_t f1 = Mul(g.U32(s + 0x3b4), k), f2 = Mul(g.U32(s + 0x3b8), k), f4 = Mul(g.U32(s + 0x3bc), k);
    const uint32_t f0 = Mul(g.U32(s + 0x3c0), k);
    const uint32_t x = Add(g.U32(s + 0x390), f1), y = Add(g.U32(s + 0x394), f2), z = Add(g.U32(s + 0x398), f4);
    g.SetU32(s + 0x38c, t);
    const uint32_t yaw = Add(g.U32(s + 0x39c), f0);
    g.SetU32(s + 0x3c0, f0);
    g.SetU32(s + 0x3b4, f1);
    g.SetU32(s + 0x3b8, f2);
    g.SetU32(s + 0x3bc, f4);
    g.SetU32(s + 0x39c, yaw);
    g.SetU32(s + 0x390, x);
    g.SetU32(s + 0x394, y);
    g.SetU32(s + 0x398, z);
    SolverOutlineFromPose(g, s);
}

void SolverSeparatePair(const GuestRam& g, uint32_t s, int32_t j) {
    if (g.U32(s + 0x430) == 0) return;
    const uint32_t o = g.U32(s + 0x4a8) + static_cast<uint32_t>(j) * 0x4f0u;
    if (g.U32(o + 0x430) == 0) return;
    if (FpuLt(0x40800000u, FpuAbs(Sub(g.U32(s + 0x398), g.U32(o + 0x398))))) return;
    const uint32_t dx = Sub(g.U32(o + 0x390), g.U32(s + 0x390));
    const uint32_t dy = Sub(g.U32(o + 0x394), g.U32(s + 0x394));
    if (FpuLt(g.U32(s + 0x4c4 + static_cast<uint32_t>(j) * 4), Add(Mul(dx, dx), Mul(dy, dy)))) return;
    uint32_t f20 = 0, f21 = 0, f18 = 0;
    for (uint32_t k = 0; k < 8; ++k) {   // the other block's outline points
        const uint32_t op = o + 8 + kPoint * k;
        const uint32_t px = g.U32(op + 16), py = g.U32(op + 20);   // f12, f11
        uint32_t prev = s + 8 + kPoint * 7, cur = s + 8;
        int32_t a3 = 0;
        bool hit = false;
        uint32_t f10 = 0, f16 = 0, f15 = 0;
        uint32_t ax = g.U32(prev + 16), ay = g.U32(prev + 20);
        uint32_t bx = g.U32(cur + 16), by = g.U32(cur + 20);
        uint32_t f6 = Sub(px, ax), f5 = Sub(py, ay), f9 = Sub(bx, ax), f8 = Sub(by, ay);
        if (!FpuLt(Sub(Mul(f9, f5), Mul(f8, f6)), 0)) {
            for (;;) {
                if (!hit) {
                    const uint32_t f4 = Sub(Mul(dx, f5), Mul(dy, f6));
                    if (!FpuLt(f4, 0)) {
                        const uint32_t f0a = Sub(Mul(dx, Sub(py, by)), Mul(dy, Sub(px, bx)));
                        if (!FpuLt(0, f0a)) {
                            const uint32_t den = Sub(f4, f0a);
                            uint32_t t = 0;
                            if (!FpuEq(den, 0)) t = Div(f4, den);
                            hit = true;
                            f10 = Sub(Mul(t, f8), f5);
                            f16 = Sub(Mul(t, f9), f6);
                            f15 = Add(Mul(f16, dx), Mul(f10, dy));
                        }
                    }
                }
                ++a3;
                prev = cur;
                cur = prev + kPoint;
                if (!(a3 < 8)) break;
                ax = g.U32(prev + 16);
                ay = g.U32(prev + 20);
                bx = g.U32(cur + 16);
                by = g.U32(cur + 20);
                f6 = Sub(px, ax);
                f5 = Sub(py, ay);
                f9 = Sub(bx, ax);
                f8 = Sub(by, ay);
                if (FpuLt(Sub(Mul(f9, f5), Mul(f8, f6)), 0)) break;
            }
        }
        if (a3 == 8 && FpuLt(f18, f15)) {
            f18 = f15;
            f21 = f16;
            f20 = f10;
        }
    }
    if (!FpuLt(0, f18)) return;
    f20 = Mul(f20, kHalf);
    f21 = Mul(f21, kHalf);
    SolverTranslate(g, o, f21, f20);
    SolverTranslate(g, s, FpuNeg(f21), FpuNeg(f20));
}

void SolverSettle(const GuestRam& g, uint32_t s, uint32_t f12) {
    const uint32_t car = g.U32(s + 0x450);
    // 0x003451b8: car state (s8 +0x56a == 0) and +0x56b == 0
    if (!(static_cast<int8_t>(g.U8(car + 0x56a)) == 0 && g.U8(car + 0x56b) == 0)) return;
    bool t0 = ((g.U32(s + 0x3f8) != 0 ? 1u : 0u) | (g.U32(s + 0x3f4) != 0 ? 1u : 0u) | g.U32(s + 0x43c)) != 0;
    if (!t0) {
        for (uint32_t i = 0; i < 8; ++i) {
            if (g.U32(s + 0x28 + kPoint * i) & 1) { t0 = true; break; }
            if (g.U32(s + 0x2c + kPoint * i) != 0 || g.U32(s + 0x244 + 44 * i) != 0 || g.U32(s + 0x248 + 44 * i) != 0) {
                t0 = true;
                break;
            }
        }
    }
    if (!FpuLt(FpuAbs(g.U32(s + 0x3c4)), kOne)) return;
    if (!FpuLt(FpuAbs(g.U32(s + 0x3c8)), kOne)) return;
    if (!FpuLt(f12, 0x3dccccccu)) return;
    if (!t0) return;
    const uint32_t f0 = Mul(Mul(g.U32(g.U32(s + 0x450) + 0x560), 0x41a00000u), g.U32(s + 0x4dc));   // 0x00344680
    g.SetU32(s + 0x3d0, Add(g.U32(s + 0x3d0), f0));
    gt4::game::DynSolverIntegrate(g.At(s));
}

void SolverContactLevel(const GuestRam& g, uint32_t s, uint32_t car) {
    uint32_t f12 = g.U32(s + 0x448);
    uint32_t f2;
    bool rise = false;
    if (FpuLt(0, f12)) {
        if (g.U32(s + 0x4e8) == 0) rise = true;
        else if (FpuLt(g.U32(s + 0x4ec), f12)) rise = true;
    }
    if (rise) {   // 0x00350328(car, -1, -1, x) returns at once for a1 == -1
        f2 = g.U32(s + 0x448);
        g.SetU32(s + 0x4e8, 60);
        g.SetU32(s + 0x4ec, f2);
    } else {
        int32_t n = static_cast<int32_t>(g.U32(s + 0x4e8)) - 1;
        if (n < 0) n = 0;
        const uint32_t level = Mul(g.U32(s + 0x4ec), 0x3f7ae147u);
        f2 = g.U32(s + 0x448);
        g.SetU32(s + 0x4e8, static_cast<uint32_t>(n));
        g.SetU32(s + 0x4ec, level);
    }
    if (FpuLt(kOne, f2)) {
        g.SetU32(s + 0x448, kOne);
        f2 = kOne;
    }
    const int32_t v = static_cast<int32_t>(g.U32(s + 0x4e0));
    if (v <= 0) {
        if (FpuLt(0, f2)) {
            g.SetU32(car + 0x714, f2);
            g.SetU32(s + 0x4e0, 23);
            g.SetU32(s + 0x4e4, g.U32(s + 0x448));
        }
        return;
    }
    if (FpuLt(g.U32(s + 0x4e4), f2)) {
        if (FpuLt(g.U32(car + 0x714), f2)) {
            g.SetU32(car + 0x714, f2);
            f2 = g.U32(s + 0x448);
        }
        g.SetU32(s + 0x4e4, f2);
        g.SetU32(s + 0x4e0, 23);
        return;
    }
    g.SetU32(s + 0x4e0, static_cast<uint32_t>(v - 1));
    if (v - 1 == 0) g.SetU32(car + 0x714, 0);
}

void SolverWallSlide(const GuestRam& g, uint32_t s) {
    const uint32_t pos = s + 0x390;
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t p = s + kPoint * i;
        if ((g.U32(p + 40) & 1) == 0) continue;   // point not on a wall
        uint32_t a1 = g.U32(p + 52);               // current wall vertex (x +0, z +8, s16 link +12)
        uint32_t a2 = a1 + 16;
        { const int32_t l = g.S16(a1 + 12); if (l < 0) a2 += static_cast<uint32_t>(l) << 4; }
        const uint32_t wx = g.U32(p + 24), wy = g.U32(p + 28);
        uint32_t n0 = g.U32(p + 56), n1 = g.U32(p + 60);
        uint32_t sp0 = Sub(wx, g.U32(a1)), sp4 = Add(wy, g.U32(a1 + 8));
        uint32_t f5 = Add(Mul(sp0, n0), Mul(sp4, n1));
        bool step = false;
        uint32_t nv = 0;
        if (FpuLt(f5, 0)) {   // before the segment start: step to the previous vertex
            nv = a1 - 16;
            const int32_t l = g.S16(a1 + 12);
            if (l > 0) nv += static_cast<uint32_t>(l) << 4;
            const uint32_t x = Sub(g.U32(a1), g.U32(nv)), z = Sub(g.U32(nv + 8), g.U32(a1 + 8));
            const uint32_t len = FpuSqrt(Add(Mul(x, x), Mul(z, z)), nullptr);
            if (FpuEq(len, 0)) { n0 = kOne; n1 = 0; }
            else { const uint32_t inv = Div(kOne, len); n0 = Mul(x, inv); n1 = Mul(z, inv); }
            step = true;
        } else {
            const uint32_t f3 = g.U32(a2), f2 = g.U32(a2 + 8);
            const uint32_t f0 = Sub(Mul(Sub(f3, g.U32(a1)), n0), Mul(Sub(f2, g.U32(a1 + 8)), n1));
            if (FpuLt(f0, f5)) {   // past the segment end: step to the next vertex
                nv = a2;
                uint32_t v1 = a2 + 16;
                const int32_t l = g.S16(a2 + 12);
                if (l < 0) v1 += static_cast<uint32_t>(l) << 4;
                const uint32_t z = Sub(f2, g.U32(v1 + 8)), x = Sub(g.U32(v1), f3);
                const uint32_t len = FpuSqrt(Add(Mul(x, x), Mul(z, z)), nullptr);
                if (FpuEq(len, 0)) { n0 = kOne; n1 = 0; }
                else { const uint32_t inv = Div(kOne, len); n0 = Mul(x, inv); n1 = Mul(z, inv); }
                step = true;
            }
        }
        if (step) {
            g.SetU32(p + 56, n0);
            g.SetU32(p + 60, n1);
            g.SetU32(p + 52, nv);
            a1 = nv;
            sp4 = Add(g.U32(p + 28), g.U32(a1 + 8));
            sp0 = Sub(g.U32(p + 24), g.U32(a1));
            n0 = g.U32(p + 56);
            n1 = g.U32(p + 60);
            f5 = Add(Mul(sp0, n0), Mul(sp4, n1));
        }
        const uint32_t v = s + 0x3c4;
        if (!FpuLe(0, Sub(Mul(g.U32(v), n1), Mul(g.U32(v + 4), n0))) || !FpuLt(0, Sub(Mul(sp0, n1), Mul(sp4, n0)))) {
            g.SetU32(p + 40, g.U32(p + 40) & ~1u);
            continue;
        }
        // keep the point on the wall line: move the body by (closest - point)
        const uint32_t cx = Sub(Add(g.U32(a1), Mul(n0, f5)), g.U32(p + 24));
        const uint32_t cy = Sub(Sub(Mul(n1, f5), g.U32(a1 + 8)), g.U32(p + 28));
        g.SetU32(pos + 4, Add(g.U32(pos + 4), cy));
        g.SetU32(pos, Add(g.U32(pos), cx));
        // velocity -> its component along the wall; the removed part spins the body
        const uint32_t ovx = g.U32(v), ovy = g.U32(v + 4);
        const uint32_t dot = Add(Mul(n0, ovx), Mul(n1, ovy));
        g.SetU32(v, Mul(dot, n0));
        g.SetU32(v + 4, Mul(dot, g.U32(p + 60)));
        const uint32_t dvx = Sub(ovx, g.U32(v)), dvy = Sub(ovy, g.U32(v + 4));
        const uint32_t rx = Sub(g.U32(p + 24), g.U32(pos)), ry = Sub(g.U32(p + 28), g.U32(pos + 4));
        const uint32_t tq = Mul(Mul(Sub(Mul(rx, dvy), Mul(ry, dvx)), g.U32(s + 0x498)), g.U32(s + 4));
        g.SetU32(s + 0x3d0, Sub(g.U32(s + 0x3d0), tq));
    }
}

void SolverPointContacts(const GuestRam& g, uint32_t s) {
    if (g.U32(s + 0x430) == 0) return;
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t p = s + kPoint * i;
        const uint32_t fl = g.U32(p + 40);
        if ((fl & 2) == 0) continue;   // point not touching another car
        const uint32_t o = g.U32(s + 0x4a8) + g.U32(p + 68) * 0x4f0u;
        const uint32_t e = g.U32(p + 72);
        const uint32_t a = o + e * kPoint + 24, b = o + ((e + 1) & 7) * kPoint + 24;
        const uint32_t dx = Sub(g.U32(p + 24), g.U32(a)), dy = Sub(g.U32(p + 28), g.U32(a + 4));
        const uint32_t ex = Sub(g.U32(b), g.U32(a)), ey = Sub(g.U32(b + 4), g.U32(a + 4));
        const uint32_t inv = Div(kOne, Add(Mul(ex, ex), Mul(ey, ey)));
        const uint32_t t = Mul(Add(Mul(dx, ex), Mul(dy, ey)), inv);
        if (FpuLt(t, 0) || FpuLt(kOne, t)) {
            g.SetU32(p + 40, fl & ~2u);
            continue;
        }
        if (FpuLt(0, Sub(Mul(dx, ey), Mul(dy, ex)))) {
            g.SetU32(p + 40, fl & ~2u);   // left the edge; the velocity part still runs
        } else {   // penetration: each body moves half way
            const uint32_t cx = Mul(Sub(Mul(ex, t), dx), kHalf), cy = Mul(Sub(Mul(ey, t), dy), kHalf);
            g.SetU32(s + 0x394, Add(g.U32(s + 0x394), cy));
            g.SetU32(s + 0x390, Add(g.U32(s + 0x390), cx));
            g.SetU32(o + 0x390, Sub(g.U32(o + 0x390), cx));
            g.SetU32(o + 0x394, Sub(g.U32(o + 0x394), cy));
        }
        const uint32_t sv = s + 0x3c4, ov = o + 0x3c4;
        const uint32_t rvx = Sub(g.U32(sv), g.U32(ov));
        const uint32_t rvy = Sub(g.U32(sv + 4), g.U32(ov + 4));
        if (!FpuLt(Sub(Mul(rvx, ey), Mul(rvy, ex)), 0)) continue;   // separating
        const uint32_t k = Mul(Add(Mul(rvx, ex), Mul(rvy, ey)), inv);
        const uint32_t jx = Mul(Sub(Mul(ex, k), rvx), kHalf), jy = Mul(Sub(Mul(ey, k), rvy), kHalf);
        const uint32_t svx = g.U32(sv), svy = g.U32(sv + 4);
        g.SetU32(sv + 4, Add(svy, jy));
        g.SetU32(sv, Add(svx, jx));
        g.SetU32(ov, Sub(g.U32(ov), jx));
        g.SetU32(ov + 4, Sub(g.U32(ov + 4), jy));
    }
}

// Earliest time at which a corner of block j's outline crosses an edge of s's outline during the step (both
// moving; positions/yaws at t0 and t1 expressed in s's frame). Records the contact in s (+0x3f0..+0x418) when it is
// earlier than the one already recorded.
uint32_t SolverPairTimeOfImpact(const GuestRam& g, uint32_t s, int32_t j) {
    if (g.U32(s + 0x430) == 0) return 0;
    const uint32_t o = g.U32(s + 0x4a8) + static_cast<uint32_t>(j) * 0x4f0u;
    if (g.U32(o + 0x430) == 0) return 0;
    if (FpuLt(0x40800000u, FpuAbs(Sub(g.U32(s + 0x398), g.U32(o + 0x398))))) return 0;
    const uint32_t bx = Sub(g.U32(o + 0x3dc), g.U32(s + 0x3d4));
    const uint32_t by = Sub(g.U32(o + 0x3e0), g.U32(s + 0x3d8));
    if (FpuLt(bx, 0) || FpuLt(by, 0)) return 0;
    if (FpuLt(Add(g.U32(o + 0x3e4), g.U32(s + 0x3e4)), bx)) return 0;
    if (FpuLt(Add(g.U32(o + 0x3e8), g.U32(s + 0x3e8)), by)) return 0;
    // closest approach of the two centres during the step
    const uint32_t rx = Sub(g.U32(o + 0x3b4), g.U32(s + 0x3b4)), ry = Sub(g.U32(o + 0x3b8), g.U32(s + 0x3b8));
    const uint32_t rr = Add(Mul(rx, rx), Mul(ry, ry));
    const uint32_t dx = Sub(g.U32(o + 0x390), g.U32(s + 0x390)), dy = Sub(g.U32(o + 0x394), g.U32(s + 0x394));
    const uint32_t proj = Sub(Mul(FpuNeg(dx), rx), Mul(dy, ry));
    uint32_t cx, cy;
    if (FpuLe(proj, 0)) { cx = dx; cy = dy; }
    else if (FpuLe(rr, proj)) { cx = Add(dx, rx); cy = Add(dy, ry); }
    else { const uint32_t k = Div(proj, rr); cy = Add(dy, Mul(ry, k)); cx = Add(dx, Mul(rx, k)); }
    if (FpuLt(g.U32(s + 0x4c4 + static_cast<uint32_t>(j) * 4), Add(Mul(cx, cx), Mul(cy, cy)))) return 0;

    const uint32_t ex = Sub(g.U32(o + 0x3a4), g.U32(s + 0x3a4)), ey = Sub(g.U32(o + 0x3a8), g.U32(s + 0x3a8));
    const uint32_t yaw0 = Sub(g.U32(o + 0x39c), g.U32(s + 0x39c)), yaw1 = Sub(g.U32(o + 0x3b0), g.U32(s + 0x3b0));
    const uint32_t s0 = LibmSin(FpuNeg(g.U32(s + 0x39c))), c0 = LibmCos(FpuNeg(g.U32(s + 0x39c)));
    const uint32_t s1 = LibmSin(FpuNeg(g.U32(s + 0x3b0))), c1 = LibmCos(FpuNeg(g.U32(s + 0x3b0)));
    const uint32_t oy0 = Add(Mul(s0, dx), Mul(c0, dy)), oy1 = Add(Mul(s1, ex), Mul(c1, ey));
    const uint32_t ox0 = Sub(Mul(c0, dx), Mul(s0, dy)), ox1 = Sub(Mul(c1, ex), Mul(s1, ey));
    const uint32_t sa = LibmSin(yaw0), ca = LibmCos(yaw0), sb = LibmSin(yaw1), cb = LibmCos(yaw1);
    uint32_t best = 0x40000000u, hx = 0, hy = 0;   // f24, f21 (x), f20 (y)
    int32_t point = -1, edge = -1;
    for (uint32_t k = 0; k < 8; ++k) {
        if (g.U32(o + 40 + kPoint * k) != 0) continue;
        const uint32_t a = o + 0x228 + 44 * k;
        const uint32_t ax = g.U32(a), ay = g.U32(a + 4);
        const uint32_t x0 = Add(Sub(Mul(ca, ax), Mul(sa, ay)), ox0);
        const uint32_t y0 = Add(Add(Mul(sa, g.U32(a)), Mul(ca, g.U32(a + 4))), oy0);
        const uint32_t x1 = Add(Sub(Mul(cb, g.U32(a)), Mul(sb, g.U32(a + 4))), ox1);
        const uint32_t y1 = Add(Add(Mul(sb, g.U32(a)), Mul(cb, g.U32(a + 4))), oy1);
        for (uint32_t e = 0; e < 8; ++e) {
            const uint32_t q = s + 0x228 + 44 * e;   // edge: start x/y +0, end x/y +8, normal +16, offset +24
            const uint32_t nx = g.U32(q + 16), ny = g.U32(q + 20), d = g.U32(q + 24);
            const uint32_t d1 = Add(Add(Mul(x1, nx), Mul(y1, ny)), d);
            const uint32_t d0 = Add(Add(Mul(x0, nx), Mul(y0, ny)), d);
            if (FpuLt(0, d1)) continue;
            if (FpuLt(d0, 0)) continue;
            const uint32_t mx = Sub(x1, x0), my = Sub(y1, y0);
            const uint32_t f3 = Sub(Mul(Sub(g.U32(q), x0), my), Mul(Sub(g.U32(q + 4), y0), mx));
            const uint32_t f4 = Sub(Mul(Sub(g.U32(q + 8), x0), my), Mul(Sub(g.U32(q + 12), y0), mx));
            if (FpuLt(f3, 0) && FpuLt(f4, 0)) continue;
            if (FpuLt(0, f3) && FpuLt(0, f4)) continue;
            const uint32_t den = Sub(d0, d1);
            uint32_t u = kOne;
            if (!FpuEq(den, 0)) u = Div(d0, den);
            const uint32_t t0 = g.U32(s + 0x38c);
            const uint32_t t = Add(Mul(Sub(g.U32(s + 0x3a0), t0), u), t0);
            if (FpuLt(t, 0) || FpuLt(kOne, t)) continue;
            if (!FpuLt(t, best)) continue;
            best = t;
            point = static_cast<int32_t>(k);
            edge = static_cast<int32_t>(e);
            hy = Add(y0, Mul(my, u));
            hx = Add(x0, Mul(mx, u));
        }
    }
    if (point < 0) return 0;
    if ((g.U32(s + 0x3f0) != 0 || g.U32(s + 0x3f4) != 0) && FpuLt(g.U32(s + 0x3fc), best)) return 0;
    g.SetU32(s + 0x408, static_cast<uint32_t>(edge));
    g.SetU32(s + 0x3fc, best);
    g.SetU32(s + 0x40c, static_cast<uint32_t>(j));
    g.SetU32(s + 0x410, static_cast<uint32_t>(point));
    g.SetU32(s + 0x3f0, 1);
    g.SetU32(s + 0x414, hx);
    g.SetU32(s + 0x418, hy);
    g.SetU32(s + 0x440, 1);
    const int32_t se = static_cast<int32_t>(g.U32(s + 0x408));
    if (se < 3) g.SetU32(s + 0x434, 1);
    else if (static_cast<uint32_t>(se - 4) < 3) g.SetU32(s + 0x438, 1);
    g.SetU32(o + 0x440, 1);
    if (static_cast<int32_t>(g.U32(s + 0x410)) < 4) g.SetU32(o + 0x434, 1);
    else g.SetU32(o + 0x438, 1);
    return 1;
}

namespace {
// Course wall vertex (x +0, z +8, s16 link +12, u16 flags +14): the next vertex of the wall polyline.
uint32_t WallNext(const GuestRam& g, uint32_t w) {
    uint32_t n = w + 16;
    const int32_t l = g.S16(w + 12);
    if (l < 0) n += static_cast<uint32_t>(l) << 4;
    return n;
}
struct WallVisitContext {
    const GuestRam* g;
    uint32_t base;   // guest address of the RNW4 section (pointers = base + offset)
    uint32_t ctx;
    void (*visit)(const GuestRam&, uint32_t, uint32_t);
};
void WallVisitThunk(uint32_t offset, void* p) {
    const auto* c = static_cast<const WallVisitContext*>(p);
    c->visit(*c->g, c->base + offset, c->ctx);
}
} // namespace

void CourseWallQuery(const GuestRam& g, uint32_t course, uint32_t cell, uint32_t xMin, uint32_t zMin, uint32_t xMax,
                     uint32_t zMax, void (*visit)(const GuestRam&, uint32_t, uint32_t), uint32_t ctx) {
    const uint32_t rnw4 = g.U32(g.U32(course + 4) + 0xdc);   // 0x00396800
    gt4::game::course::Runway rw;
    if (!rw.Attach(g.At(rnw4), 0x02000000u - (rnw4 & 0x01ffffffu))) return;
    if (static_cast<int32_t>(cell) < 0) {   // no cached cell: drop from 9984 m at the box centre (0x003e5a30)
        const uint32_t point[3] = {Mul(Add(xMin, xMax), kHalf), 0x461c4000u, Mul(Add(zMin, zMax), kHalf)};
        gt4::game::course::HitRecord h{};
        h.w[11] = 0xffffffffu;
        if (!gt4::game::course::RaycastDown(rw, &h, point)) return;
        cell = h.w[11];
    }
    const uint16_t hit[2] = {static_cast<uint16_t>(cell), static_cast<uint16_t>(cell >> 16)};
    WallVisitContext c{&g, rnw4, ctx, visit};
    gt4::game::course::WallQuery(rw, xMin, zMin, xMax, zMax, hit, WallVisitThunk, &c);   // 0x003e6a58
}

void SolverWallToiVisit(const GuestRam& g, uint32_t w, uint32_t s) {
    const uint32_t n = WallNext(g, w);
    const uint32_t by = FpuNeg(g.U32(n + 8)), bx = g.U32(n), ay = FpuNeg(g.U32(w + 8)), ax = g.U32(w);
    const uint32_t flags = g.U16(w + 14);
    const uint32_t ex = Sub(bx, ax), ey = Sub(by, ay);
    const bool global = (flags & 2) != 0;
    for (uint32_t k = 0; k < 8; ++k) {   // outline points crossing the wall during the step
        const uint32_t p = s + kPoint * k;
        if (g.U32(p + 40) != 0) continue;
        const uint32_t x1 = g.U32(p + 32), y1 = g.U32(p + 36);
        const uint32_t c1 = Sub(Mul(ex, Sub(y1, ay)), Mul(ey, Sub(x1, ax)));
        if (FpuLe(0, c1)) continue;
        const uint32_t x0 = g.U32(p + 24), y0 = g.U32(p + 28);
        const uint32_t f6 = Sub(x0, ax), f4 = Sub(y0, ay);
        const uint32_t c0 = Sub(Mul(ex, f4), Mul(ey, f6));
        if (FpuLe(c0, 0)) continue;
        const uint32_t mx = Sub(x1, x0), my = Sub(y1, y0);
        if (FpuLt(Sub(Mul(mx, f4), Mul(my, f6)), 0)) continue;
        if (FpuLt(0, Sub(Mul(mx, Sub(y0, by)), Mul(my, Sub(x0, bx))))) continue;
        const uint32_t den = Sub(c0, c1);
        uint32_t u = kOne;
        if (!FpuEq(den, 0)) u = Div(c0, den);
        if (!FpuLt(u, g.U32(p + 48))) continue;
        if (global) {
            if (!FpuLt(u, g.U32(s + 0x404))) continue;
            g.SetU32(s + 0x404, u);
            g.SetU32(s + 0x400, 1);
            continue;
        }
        const uint32_t exx = Mul(ex, ex);
        g.SetU32(p + 48, u);
        g.SetU32(p + 44, 1);
        g.SetU32(p + 52, w);
        const uint32_t len = FpuSqrt(Add(exx, Mul(ey, ey)), nullptr);
        if (FpuEq(len, 0)) {
            g.SetU32(p + 56, kOne);
            g.SetU32(p + 60, 0);
        } else {
            g.SetU32(p + 60, Div(ey, len));
            g.SetU32(p + 56, Div(ex, len));
        }
    }
    if ((flags & 1) == 0) return;
    for (uint32_t k = 0; k < 8; ++k) {   // the wall end point crossing an outline edge (prev -> k)
        const uint32_t q = s + 8 + kPoint * ((k + 7) & 7), c = s + 8 + kPoint * k;
        const uint32_t qx1 = g.U32(q + 24), qy1 = g.U32(q + 28), cx1 = g.U32(c + 24), cy1 = g.U32(c + 28);
        const uint32_t f16 = Sub(Mul(Sub(cx1, qx1), Sub(ay, qy1)), Mul(Sub(cy1, qy1), Sub(ax, qx1)));
        if (FpuLe(f16, 0)) continue;
        const uint32_t qx0 = g.U32(q + 16), qy0 = g.U32(q + 20), cx0 = g.U32(c + 16), cy0 = g.U32(c + 20);
        const uint32_t f11 = Sub(ay, qy0), f10 = Sub(ax, qx0), f9 = Sub(cx0, qx0), f8 = Sub(cy0, qy0);
        const uint32_t f13 = Sub(Mul(f9, f11), Mul(f8, f10));
        if (FpuLe(0, f13)) continue;
        const uint32_t f4 = Sub(qx1, qx0), f3 = Sub(qy1, qy0), f12 = Sub(cy1, cy0), f7 = Sub(cx1, cx0);
        const uint32_t g1 = Sub(Mul(f4, f8), Mul(f3, f9));
        const uint32_t g3 = Sub(Mul(f4, f11), Mul(f3, f10));
        const uint32_t g2 = Sub(Mul(f7, Sub(ay, cy0)), Mul(f12, Sub(ax, cx0)));
        if (FpuLt(g1, 0) && (FpuLt(0, g3) || FpuLt(0, g2))) continue;
        if (FpuLt(Sub(Mul(f7, f8), Mul(f12, f9)), 0) && (FpuLt(g3, 0) || FpuLt(g2, 0))) continue;
        if (FpuLt(g3, 0) || FpuLt(0, g2)) continue;
        const uint32_t den = Sub(f13, f16);
        uint32_t u = kOne;
        if (!FpuEq(den, 0)) u = Div(f13, den);
        if (global) {
            if (!FpuLt(u, g.U32(s + 0x404))) continue;
            g.SetU32(s + 0x404, u);
            g.SetU32(s + 0x400, 1);
            continue;
        }
        const uint32_t e = s + 0x228 + 44 * ((k + 7) & 7);
        if (!FpuLt(u, g.U32(e + 36))) continue;
        g.SetU32(e + 36, u);
        g.SetU32(e + 40, w);
        g.SetU32(e + 32, 1);
    }
}

uint32_t SolverWallToi(const GuestRam& g, uint32_t s) {
    uint32_t x0 = g.U32(s + 24), y0 = g.U32(s + 28);
    uint32_t xMin = x0, xMax = x0, yMin = y0, yMax = y0;
    for (uint32_t k = 0; k < 8; ++k) {
        const uint32_t p = s + kPoint * k;
        const uint32_t sx = g.U32(p + 24), sy = g.U32(p + 28);
        if (FpuLt(sx, xMin)) xMin = sx;
        if (FpuLt(xMax, sx)) xMax = sx;
        if (FpuLt(sy, yMin)) yMin = sy;
        if (FpuLt(yMax, sy)) yMax = sy;
        const uint32_t ex = g.U32(p + 32);
        if (FpuLt(ex, xMin)) xMin = ex;
        if (FpuLt(xMax, ex)) xMax = ex;
        const uint32_t ey = g.U32(p + 36);
        if (FpuLt(ey, yMin)) yMin = ey;
        if (FpuLt(yMax, ey)) yMax = ey;
        g.SetU32(p + 44, 0);
        g.SetU32(p + 48, 0x40000000u);
        g.SetU32(s + 0x228 + 44 * k + 32, 0);
        g.SetU32(s + 0x228 + 44 * k + 36, 0x40000000u);
    }
    CourseWallQuery(g, g.U32(s + 0x488), g.U32(s + 0x484), xMin, FpuNeg(yMax), xMax, FpuNeg(yMin), SolverWallToiVisit, s);
    uint32_t best = 0x40000000u;
    int32_t hit = -1;
    for (uint32_t k = 0; k < 8; ++k) {
        const uint32_t p = s + kPoint * k, e = s + 0x228 + 44 * k;
        if (g.U32(p + 44) != 0 && g.U32(p + 40) == 0 && FpuLt(g.U32(p + 48), best)) {
            best = g.U32(p + 48);
            hit = static_cast<int32_t>(k);
        }
        if (g.U32(e + 32) != 0 && FpuLt(g.U32(e + 36), best)) {
            best = g.U32(e + 36);
            hit = static_cast<int32_t>(k) + 8;
        }
    }
    if (hit < 0) return 0;
    const uint32_t t0 = g.U32(s + 0x38c);
    g.SetU32(s + 0x3fc, Add(Mul(Sub(g.U32(s + 0x3a0), t0), best), t0));
    if (hit < 8) {   // an outline point hits a wall edge
        g.SetU32(s + 0x41c, static_cast<uint32_t>(hit));
        g.SetU32(s + 0x3f4, 1);
        const uint32_t p = s + kPoint * static_cast<uint32_t>(hit);
        g.SetU32(s + 0x428, g.U32(p + 52));
        g.SetU32(s + 0x420, g.U32(p + 56));
        g.SetU32(s + 0x424, g.U32(p + 60));
        g.SetU32(s + 0x43c, 1);
        if (static_cast<int32_t>(g.U32(s + 0x41c)) < 4) g.SetU32(s + 0x434, 1);
        else g.SetU32(s + 0x438, 1);
        return 1;
    }
    const int32_t e = hit - 8;   // a wall end hits an outline edge
    g.SetU32(s + 0x3f8, 1);
    g.SetU32(s + 0x42c, static_cast<uint32_t>(e));
    g.SetU32(s + 0x43c, 1);
    if (e < 3) g.SetU32(s + 0x434, 1);
    if (static_cast<uint32_t>(static_cast<int32_t>(g.U32(s + 0x42c)) - 4) < 3) g.SetU32(s + 0x438, 1);
    return 1;
}

void SolverWallPushVisit(const GuestRam& g, uint32_t w, uint32_t s) {
    const uint32_t n = WallNext(g, w);
    const uint32_t by = FpuNeg(g.U32(n + 8)), ay = FpuNeg(g.U32(w + 8)), ax = g.U32(w), bx = g.U32(n);
    const uint32_t ex = Sub(bx, ax), ey = Sub(by, ay);
    const uint32_t pub = s + 0x3a4;
    for (uint32_t i = 0; i < 16; ++i) {   // each end-of-step outline edge, both neighbours of every point
        const uint32_t pk = s + 8 + kPoint * (i & 7);
        if (g.U32(pk + 32) != 0) continue;
        const uint32_t m = ((i & 8) ? i + 1 : i - 1) & 7;
        const uint32_t qa = s + 8 + kPoint * m + 24;
        const uint32_t px = g.U32(pk + 24), py = g.U32(pk + 28), qx = g.U32(qa), qy = g.U32(qa + 4);
        const uint32_t f13 = Sub(py, ay), f12 = Sub(px, ax), f11 = Sub(qx, ax), f10 = Sub(qy, ay);
        const uint32_t f5 = Mul(ey, f12), f0a = Mul(ex, f13), f3a = Mul(ey, f11), f1a = Mul(ex, f10);
        const uint32_t f6 = Sub(px, qx), f7 = Sub(py, qy), f4 = Sub(qx, bx), f9 = Sub(qy, by);
        const uint32_t cp = Sub(f0a, f5), cq = Sub(f1a, f3a);
        const uint32_t f8 = Mul(f6, f10), f3b = Mul(f7, f11), f5b = Mul(f6, f9), f2b = Mul(f7, f4);
        if (FpuLe(0, cp)) continue;
        if (FpuLe(cq, 0)) continue;
        if (FpuLt(Sub(f8, f3b), 0)) continue;
        if (FpuLt(0, Sub(f5b, f2b))) continue;
        uint32_t dot = Add(Mul(f12, ex), Mul(f13, ey));
        const uint32_t ee = Add(Mul(ex, ex), Mul(ey, ey));
        if (FpuLt(dot, 0) || FpuLt(ee, dot)) {   // the wall end lies on the edge: push by (closest point - end)
            const bool before = FpuLt(dot, 0);
            const uint32_t rx = before ? f11 : f4, ry = before ? f10 : f9;
            const uint32_t ll = Add(Mul(f6, f6), Mul(f7, f7));
            uint32_t k = 0;
            if (!FpuEq(ll, 0)) k = Div(Sub(Mul(FpuNeg(rx), f6), Mul(ry, f7)), ll);
            const uint32_t oy = Add(Mul(k, f7), ry), ox = Add(Mul(k, f6), rx);
            const uint32_t nx = Sub(g.U32(pub), ox), ny = Sub(g.U32(pub + 4), oy);
            g.SetU32(pub + 4, ny);
            g.SetU32(pub, nx);
            gt4::game::DynSolverCorners(g.At(s));   // 0x0045c7e8 (end-of-step outline)
            continue;
        }
        uint32_t inv = FpuRsqrt(kOne, ee, nullptr);
        if (FpuEq(ee, 0)) inv = kOne;
        if (!FpuEq(ee, 0)) dot = Div(dot, ee);
        const uint32_t dx = Sub(Mul(dot, ex), f12), dy = Sub(Mul(dot, ey), f13);
        if (FpuLt(0x3e800000u, Add(Mul(dx, dx), Mul(dy, dy)))) {   // deeper than 0.5 m: push along the wall
            const uint32_t f = i < 8 ? Sub(kOne, dot) : FpuNeg(dot);
            const uint32_t sy = Mul(f, ey), sx = Mul(f, ex);
            const uint32_t nx = Add(g.U32(pub), sx), ny = Add(g.U32(pub + 4), sy);
            g.SetU32(pub, nx);
            g.SetU32(pub + 4, ny);
            gt4::game::DynSolverCorners(g.At(s));   // 0x0045c7e8 (end-of-step outline)
            continue;
        }
        const uint32_t nx = Add(g.U32(pub), dx), ny = Add(g.U32(pub + 4), dy);
        g.SetU32(pub, nx);
        g.SetU32(pub + 4, ny);
        gt4::game::DynSolverCorners(g.At(s));   // 0x0045c7e8 (end-of-step outline)
        g.SetU32(pk + 44, w);
        g.SetU32(pk + 32, g.U32(pk + 32) | 1);
        g.SetU32(pk + 52, Mul(ey, inv));
        g.SetU32(pk + 48, Mul(ex, inv));
    }
}

void SolverWallPush(const GuestRam& g, uint32_t s) {
    uint32_t xMin = g.U32(s + 32), xMax = xMin, yMax = g.U32(s + 36), yMin = yMax;
    for (uint32_t k = 0; k < 7; ++k) {   // points 0..6 (the loop ends before point 7)
        const uint32_t x = g.U32(s + kPoint * k + 32), y = g.U32(s + kPoint * k + 36);
        if (FpuLt(x, xMin)) xMin = x;
        if (FpuLt(xMax, x)) xMax = x;
        if (FpuLt(y, yMin)) yMin = y;
        if (FpuLt(yMax, y)) yMax = y;
    }
    CourseWallQuery(g, g.U32(s + 0x488), g.U32(s + 0x484), xMin, FpuNeg(yMax), xMax, FpuNeg(yMin), SolverWallPushVisit, s);
}

// ---- car hit events (side effects of every collision impulse) ----

namespace {
bool g_unsupportedHandler = false;   // set when a conductor's hit handler is not the ported one
// 0x0035c7c8: the car's model descriptor (car +16) has byte +50 == 1
bool CarHasHitSignal(const GuestRam& g, uint32_t car) { return g.U8(g.U32(car + 16) + 50) == 1; }
// 0x0035fbc8: hit class of an outline index (jump table at 0x0069f6f0), 4 for indices >= 16
uint32_t HitClass(uint32_t i) {
    static const uint8_t kClass[16] = {2, 1, 1, 2, 3, 4, 4, 3, 1, 1, 1, 3, 4, 4, 4, 3};
    return i < 16 ? kClass[i] : 4;
}
} // namespace

bool SolverTakeUnsupported() {
    const bool r = g_unsupportedHandler;
    g_unsupportedHandler = false;
    return r;
}

void CarHitSignal(const GuestRam& g, uint32_t car, uint32_t kind, int32_t level) {
    if (!CarHasHitSignal(g, car)) return;
    const uint32_t b = car + 0x788;
    if (static_cast<int8_t>(g.U8(b + 3)) > 0 && level != 255) return;
    const uint32_t cur2 = g.U8(b + 2);
    if (cur2 == 255) return;
    if (level == 0 && cur2 != 0) return;
    const uint32_t old = g.U8(car + 0x789) & 0xf;   // 0x0035c828
    if (old != kind) {
        g.SetU8(b + 6, static_cast<uint8_t>(kind));
        g.SetU8(b + 1, static_cast<uint8_t>((old << 4) | kind));
    }
    if (level != -1) g.SetU8(b + 2, static_cast<uint8_t>(level));
    else g.SetU8(b + 2, g.U8(0x00620880u + kind));
    const uint32_t to = g.U8(0x006208a0u + kind), from = g.U8(0x006208a0u + old);
    if (from == to) return;
    g.SetU8(b + 3, from != 0 ? 36 : 24);
}

void ConductorHitRule(const GuestRam& g, uint32_t c, uint32_t car, int32_t type, uint32_t idx, uint32_t strength) {
    const uint32_t b = car + 0x104;
    if (static_cast<int8_t>(g.U8(b + 1126)) != 0) return;
    if (g.U8(b + 1127) != 0) return;
    if (g.U8(b + 1202) != 0) return;
    const uint32_t mode = g.U8(c + 0xf862);
    if (mode == 0) return;
    if (mode == 255) {
        if (g.U8(b + 1582) != 0) return;
    } else if (g.U16(b + 1550) != 0) {   // 0x0035fc60
        return;
    }
    bool hit = false;
    uint32_t limit = 0, value = 0;
    bool test = false;
    if (type == 1) {
        if (HitClass(idx) < 3) { value = Mul(strength, 0x42c80000u); limit = g.U8(c + 0xf860); test = true; }
    } else if (type == 0) {
        if (HitClass(idx) < 3) { value = Div(strength, g.U32(g.U32(car + 16) + 72)); limit = g.U8(c + 0xf861); test = true; }
    }
    if (test) {   // 0x0035fc10
        if (limit == 0) hit = true;
        else if (limit == 255) hit = false;
        else hit = !(static_cast<int32_t>(FpuCvtWS(value)) < static_cast<int32_t>(limit));
    }
    if (!hit) return;
    if (mode == 255) { g.SetU8(b + 1582, 1); return; }
    g.SetU16(b + 1550, static_cast<uint16_t>(mode * 60));   // 0x0035fc48
}

// License vf50 0x003f6938 -> 0x0035fe80 (CORE.GT4 US 1.01): immediate failure / pylon count.
void LicenseHitRule(const GuestRam& g, uint32_t c, uint32_t car, int32_t type, uint32_t idx, uint32_t strength) {
    if (g.U8(car + 0x56a) != 0 || g.U8(car + 0x56b) != 0 || g.U8(car + 0x5b6) != 0) return;
    uint32_t value = 0, limit = 0;
    bool hit = false;
    if (type == 2) {
        const uint8_t target = g.U8(c + 0xf85e);
        if (target == 0) hit = true;
        else if (g.S16(c + 0x1003c) < target)
            g.SetU16(c + 0x1003c, static_cast<uint16_t>(g.S16(c + 0x1003c) + 1));
    } else {
        if (type == 1) {
            if (HitClass(idx) >= 3) return;
            value = Mul(strength, 0x42c80000u);
            limit = g.U8(c + 0xf860);
        } else if (type == 0) {
            value = Div(strength, g.U32(g.U32(car + 16) + 72));
            limit = g.U8(c + 0xf861);
        } else return;
        hit = limit == 0 || (limit != 255 && static_cast<int32_t>(FpuCvtWS(value)) >= static_cast<int32_t>(limit));
    }
    if (hit) g.SetU8(car + 0x5b7, static_cast<uint8_t>(g.U8(car + 0x5b7) | 1));
}

void CarHitFeedback(const GuestRam& g, uint32_t car, int32_t type, uint32_t idx, uint32_t strength) {
    const uint32_t b = car + 260;
    if (type == -1) return;
    uint32_t f2 = 0;
    if (type == 1) f2 = Add(strength, strength);
    else if (type == 0) f2 = Div(strength, 0x47435000u);
    else if (type == 2) {
        if (g.U8(g.U32(car + 4) + 0xf85e) == 0) return;   // 0x0035df00
        f2 = Div(strength, 0x42480000u);
        if (FpuLt(f2, 0)) f2 = FpuNeg(f2);
        if (FpuLt(f2, 0x3e4ccccc)) f2 = 0x3e4ccccc;
    }
    if (FpuLt(kOne, f2)) f2 = kOne;
    if (FpuLt(f2, 0x3e4ccccc)) f2 = 0;
    if (!FpuLt(g.U32(b + 1544), f2)) return;
    g.SetU8(b + 1549, static_cast<uint8_t>(idx));
    g.SetU32(b + 1544, f2);
    g.SetU8(b + 1548, static_cast<uint8_t>(type));
}

void CarHitEvent(const GuestRam& g, uint32_t car, int32_t type, uint32_t idx, uint32_t strength) {
    if (type == 1) {   // 0x0035cf88
        if (CarHasHitSignal(g, car)) {
            if (idx - 1 < 2) CarHitSignal(g, car, 5, -1);
            else if (idx - 5 < 2) CarHitSignal(g, car, 8, -1);
            else if (static_cast<int32_t>(idx) < 8) CarHitSignal(g, car, 4, -1);
            else if (static_cast<int32_t>(idx) < 11) CarHitSignal(g, car, 5, 210);
            else if (idx == 11 || idx == 15) CarHitSignal(g, car, 4, 210);
            else CarHitSignal(g, car, 8, 210);
        }
    } else if (type == 0) {   // 0x0035cf40
        if (CarHasHitSignal(g, car)) CarHitSignal(g, car, 9, -1);
    } else if (type == 2) {   // 0x0035d0c0
        if (CarHasHitSignal(g, car)) CarHitSignal(g, car, 5, -1);
    }
    const uint32_t b = car + 260;
    if (g.U8(b + 1127) == 0) {
        const uint32_t v = g.U8(b + 1584);
        if ((v & 2) == 0) {
            const uint32_t n = g.U8(b + 1583);
            if (n < 100) g.SetU8(b + 1583, static_cast<uint8_t>(n + 1));
        }
        g.SetU8(b + 1585, 60);
        g.SetU8(b + 1584, static_cast<uint8_t>(v | 2));
    }
    const uint32_t c = g.U32(car + 4);
    const uint32_t entry = g.U32(c + 0x10140) + 0x190;   // conductor virtual 50
    const int16_t off = g.S16(entry);
    if (g.U32(entry + 4) == 0x0035fcc8u) ConductorHitRule(g, c + static_cast<uint32_t>(static_cast<int32_t>(off)), car, type, idx, strength);
    else if (g.U32(entry + 4) == 0x003f6938u) LicenseHitRule(g, c + static_cast<uint32_t>(static_cast<int32_t>(off)), car, type, idx, strength);
    else g_unsupportedHandler = true;
    CarHitFeedback(g, car, type, idx, strength);
}

// ---- wall impulse response ----

void SolverWallSnap(const GuestRam& g, uint32_t s) {
    const uint32_t w = g.U32(s + 0x428);
    const uint32_t nx = g.U32(s + 0x420), ny = g.U32(s + 0x424);
    const uint32_t ax = g.U32(w), ay = FpuNeg(g.U32(w + 8));
    const uint32_t p = s + kPoint * g.U32(s + 0x41c);
    const uint32_t px = g.U32(p + 24), py = g.U32(p + 28);
    const uint32_t dx = Sub(px, ax), dy = Sub(py, ay);
    if (!FpuLt(0, Sub(Mul(dx, ny), Mul(dy, nx)))) return;
    const uint32_t ll = Add(Mul(nx, nx), Mul(ny, ny));
    uint32_t k = kOne;
    if (!FpuEq(ll, 0)) k = Div(Add(Mul(dx, nx), Mul(dy, ny)), ll);
    const uint32_t cx = Sub(Add(Mul(k, g.U32(s + 0x420)), ax), px);
    const uint32_t cy = Sub(Add(Mul(k, g.U32(s + 0x424)), ay), py);
    g.SetU32(s + 0x390, Add(g.U32(s + 0x390), cx));
    g.SetU32(s + 0x394, Add(g.U32(s + 0x394), cy));
    SolverOutlineFromPose(g, s);
}

void SolverWallFriction(const GuestRam& g, uint32_t s, const uint32_t j[2], const uint32_t pv[2], uint32_t out[3]) {
    const uint32_t jj = Add(Mul(j[0], j[0]), Mul(j[1], j[1]));
    uint32_t k = 0;
    if (!FpuEq(jj, 0)) k = Div(Add(Mul(pv[0], j[0]), Mul(pv[1], j[1])), jj);
    const uint32_t tx = Sub(Mul(k, j[0]), pv[0]), ty = Sub(Mul(k, j[1]), pv[1]);
    const uint32_t tz = FpuNeg(g.U32(s + 0x3cc));
    const uint32_t tt = Add(Add(Mul(tx, tx), Mul(ty, ty)), Mul(tz, tz));
    if (FpuEq(tt, 0)) { out[2] = 0; out[0] = 0; out[1] = 0; return; }
    const uint32_t jn = FpuSqrt(jj, nullptr);
    const uint32_t inv = FpuRsqrt(kOne, tt, nullptr);
    uint32_t m = Mul(Mul(g.U32(0x0084663cu), jn), inv);   // 0x0045c0e8: friction coefficient
    if (FpuLt(g.U32(s + 0x498), m)) m = g.U32(s + 0x498);
    out[0] = Mul(m, tx);
    out[1] = Mul(m, ty);
    out[2] = Mul(m, tz);
}

void SolverWallImpulse(const GuestRam& g, uint32_t s, uint32_t j[2], const uint32_t rot[4], const uint32_t pv[2]) {
    const uint32_t e = g.U32(0x00846634u);   // 0x0045c0c8: restitution
    const uint32_t nny = FpuNeg(g.U32(s + 0x424)), nx = g.U32(s + 0x420);
    const uint32_t c = rot[0], sn = rot[2], c2 = rot[3], msn = rot[1];
    const uint32_t ln0 = Add(Mul(c, nny), Mul(sn, nx));      // sp16
    const uint32_t ln1 = Add(Mul(msn, nny), Mul(c2, nx));    // sp20
    const uint32_t q = s + 0x228 + 44 * g.U32(s + 0x41c);
    const uint32_t lx = g.U32(q), ly = g.U32(q + 4), mlx = FpuNeg(lx);
    const uint32_t r0 = Add(Mul(c, ly), Mul(msn, mlx));      // sp32
    const uint32_t r1 = Add(Mul(sn, ly), Mul(c2, mlx));      // sp36
    const uint32_t arm = Sub(Mul(lx, ln1), Mul(ly, ln0));
    const uint32_t den = Add(g.U32(s), Mul(Add(Mul(r0, nny), Mul(r1, nx)), Mul(FpuNeg(arm), g.U32(s + 4))));
    uint32_t imp = 0;
    if (!FpuEq(den, 0))
        imp = Div(Mul(FpuNeg(Add(e, kOne)), Add(Mul(pv[0], nny), Mul(pv[1], nx))), den);
    j[0] = Mul(imp, nny);
    j[1] = Mul(imp, nx);
    const uint32_t mag = FpuLt(imp, 0) ? FpuNeg(imp) : imp;
    g.SetU32(s + 0x448, Add(g.U32(s + 0x448), Div(mag, 0x47c35000u)));
    CarHitEvent(g, g.U32(s + 0x450), 0, g.U32(s + 0x41c), mag);
}

void SolverWallPointResponse(const GuestRam& g, uint32_t s) {
    const uint32_t c = LibmCos(g.U32(s + 0x39c)), sn = LibmSin(g.U32(s + 0x39c));
    const uint32_t rot[4] = {c, FpuNeg(sn), sn, c};
    const uint32_t k = g.U32(s + 0x41c);
    const uint32_t q = s + 0x228 + 44 * k;
    const uint32_t mlx = FpuNeg(g.U32(q)), ly = g.U32(q + 4);
    const uint32_t a0 = Add(Mul(c, ly), Mul(FpuNeg(sn), mlx));   // sp48
    const uint32_t a1 = Add(Mul(sn, ly), Mul(c, mlx));           // sp52
    const uint32_t w = g.U32(s + 0x3d0);
    const uint32_t pv[2] = {Sub(g.U32(s + 0x3c4), Mul(w, a0)), Sub(g.U32(s + 0x3c8), Mul(w, a1))};
    uint32_t j[2];
    SolverWallImpulse(g, s, j, rot, pv);
    uint32_t fr[3];
    SolverWallFriction(g, s, j, pv, fr);
    const uint32_t l0 = Add(Mul(c, j[0]), Mul(sn, j[1]));             // sp80
    const uint32_t l1 = Add(Mul(FpuNeg(sn), j[0]), Mul(c, j[1]));     // sp84
    const uint32_t jx = Add(j[0], fr[0]), jy = Add(j[1], fr[1]);
    SolverWallSnap(g, s);
    const uint32_t kk = g.U32(s + 0x41c);
    g.SetU32(s + kPoint * kk + 40, g.U32(s + kPoint * kk + 40) | 1);
    const uint32_t im = g.U32(s);
    const uint32_t vz = g.U32(s + 0x3cc);
    g.SetU32(s + 0x3c4, Add(g.U32(s + 0x3c4), Mul(jx, im)));
    g.SetU32(s + 0x3c8, Add(g.U32(s + 0x3c8), Mul(jy, im)));
    const bool down = FpuLt(vz, 0);
    const uint32_t nz = Add(vz, Mul(fr[2], im));
    g.SetU32(s + 0x3cc, nz);
    if (down ? FpuLt(0, nz) : FpuLt(nz, 0)) g.SetU32(s + 0x3cc, 0);   // friction never reverses vz
    const uint32_t q2 = s + 0x228 + 44 * g.U32(s + 0x41c);
    const uint32_t tq = Mul(Sub(Mul(g.U32(q2), l1), Mul(g.U32(q2 + 4), l0)), g.U32(s + 4));
    g.SetU32(s + 0x3d0, Add(g.U32(s + 0x3d0), tq));
}

void SolverWallEdgeImpulse(const GuestRam& g, uint32_t s, uint32_t j[2], const uint32_t pv[2], const uint32_t n[2],
                           const uint32_t r[2]) {
    const uint32_t e = g.U32(0x00846634u);
    const uint32_t arm = Sub(Mul(r[0], n[1]), Mul(r[1], n[0]));
    const uint32_t den = Add(g.U32(s), Mul(Mul(arm, arm), g.U32(s + 4)));
    uint32_t imp = 0;
    if (!FpuEq(den, 0)) imp = Div(Mul(FpuNeg(Add(e, kOne)), Add(Mul(pv[0], n[0]), Mul(pv[1], n[1]))), den);
    j[0] = Mul(imp, n[0]);
    j[1] = Mul(imp, n[1]);
    const uint32_t mag = FpuLt(imp, 0) ? FpuNeg(imp) : imp;
    g.SetU32(s + 0x448, Add(g.U32(s + 0x448), Div(mag, 0x47c35000u)));
    CarHitEvent(g, g.U32(s + 0x450), 0, g.U32(s + 0x42c) + 8, mag);
}

void SolverWallEdgeResponse(const GuestRam& g, uint32_t s) {
    const uint32_t c = LibmCos(g.U32(s + 0x39c)), sn = LibmSin(g.U32(s + 0x39c));
    const uint32_t q = s + 0x228 + 44 * g.U32(s + 0x42c);
    const uint32_t w = g.U32(q + 40);   // the wall vertex that hit edge 0x42c
    const uint32_t lnx = g.U32(q + 16), lny = g.U32(q + 20);
    const uint32_t r[2] = {Sub(g.U32(w), g.U32(s + 0x390)), Sub(FpuNeg(g.U32(w + 8)), g.U32(s + 0x394))};
    const uint32_t n[2] = {Add(Mul(c, lnx), Mul(FpuNeg(sn), lny)), Add(Mul(sn, lnx), Mul(c, lny))};
    const uint32_t om = g.U32(s + 0x3d0);
    const uint32_t pv[2] = {Sub(g.U32(s + 0x3c4), Mul(om, r[1])), Add(g.U32(s + 0x3c8), Mul(om, r[0]))};
    uint32_t j[2];
    SolverWallEdgeImpulse(g, s, j, pv, n, r);
    uint32_t fr[3];
    SolverWallFriction(g, s, j, pv, fr);
    const uint32_t tq = Sub(Mul(r[0], j[1]), Mul(r[1], j[0]));
    const uint32_t jx = Add(j[0], fr[0]), jy = Add(j[1], fr[1]);
    const uint32_t im = g.U32(s), ii = g.U32(s + 4), vz = g.U32(s + 0x3cc);
    g.SetU32(s + 0x3c4, Add(g.U32(s + 0x3c4), Mul(jx, im)));
    g.SetU32(s + 0x3c8, Add(g.U32(s + 0x3c8), Mul(jy, im)));
    g.SetU32(s + 0x3d0, Add(g.U32(s + 0x3d0), Mul(tq, ii)));
    const bool down = FpuLt(vz, 0);
    const uint32_t nz = Add(vz, Mul(fr[2], im));
    g.SetU32(s + 0x3cc, nz);
    if (down ? FpuLt(0, nz) : FpuLt(nz, 0)) g.SetU32(s + 0x3cc, 0);
}

// ---- car-car impulse response (contact recorded by 0x0045ecb0: s +0x408 edge of s, +0x40c other block,
// +0x410 point of the other block, +0x414/+0x418 contact point in s's frame) ----

uint32_t SolverCarImpulse(const GuestRam& g, uint32_t s, uint32_t j[2], const uint32_t rs[4], const uint32_t ro[4]) {
    const uint32_t o = g.U32(s + 0x4a8) + g.U32(s + 0x40c) * 0x4f0u;
    const uint32_t e = g.U32(0x00846630u);   // 0x0045c0b8: car-car restitution
    const uint32_t hx = g.U32(s + 0x414), hy = g.U32(s + 0x418), mhx = FpuNeg(hx);
    const uint32_t ed = s + 0x238 + 44 * g.U32(s + 0x408);
    const uint32_t nx = g.U32(ed), ny = g.U32(ed + 4);
    const uint32_t rx = Add(Mul(rs[0], hy), Mul(rs[1], mhx)), ry = Add(Mul(rs[2], hy), Mul(rs[3], mhx));
    const uint32_t ws = g.U32(s + 0x3d0);
    const uint32_t vsy = Sub(g.U32(s + 0x3c8), Mul(ws, ry)), vsx = Sub(g.U32(s + 0x3c4), Mul(ws, rx));
    const uint32_t wnx = Add(Mul(rs[0], nx), Mul(rs[1], ny)), wny = Add(Mul(rs[2], nx), Mul(rs[3], ny));
    uint32_t f5 = FpuNeg(Sub(Mul(hx, ny), Mul(hy, nx)));
    const uint32_t q = o + 0x228 + 44 * g.U32(s + 0x410);
    const uint32_t lx = g.U32(q), ly = g.U32(q + 4), mlx = FpuNeg(lx);
    const uint32_t rox = Add(Mul(ro[0], ly), Mul(ro[1], mlx)), roy = Add(Mul(ro[2], ly), Mul(ro[3], mlx));
    const uint32_t wo = g.U32(o + 0x3d0);
    const uint32_t vox = Sub(g.U32(o + 0x3c4), Mul(wo, rox));
    const uint32_t nox = Add(Mul(ro[0], wnx), Mul(ro[2], wny));
    const uint32_t voy = Sub(g.U32(o + 0x3c8), Mul(wo, roy));
    f5 = Mul(f5, g.U32(s + 4));
    const uint32_t noy = Add(Mul(ro[1], wnx), Mul(ro[3], wny));
    uint32_t f8 = Mul(f5, rx);
    f5 = Mul(f5, ry);
    const uint32_t rvx = Sub(vsx, vox), rvy = Sub(vsy, voy);
    const uint32_t f1 = Mul(FpuNeg(Sub(Mul(lx, noy), Mul(ly, nox))), g.U32(o + 4));
    f8 = Add(f8, Mul(f1, rox));
    f5 = Add(f5, Mul(f1, roy));
    const uint32_t den = Add(Add(g.U32(s), g.U32(o)), Add(Mul(f8, wnx), Mul(f5, wny)));
    uint32_t imp = 0;
    if (!FpuEq(den, 0)) imp = Div(Mul(FpuNeg(Add(e, kOne)), Add(Mul(rvx, wnx), Mul(rvy, wny))), den);
    j[0] = Mul(imp, wnx);
    j[1] = Mul(imp, wny);
    return imp;
}

void SolverCarSeparate(const GuestRam& g, uint32_t s, const uint32_t rs[4], const uint32_t ro[4]) {
    const uint32_t o = g.U32(s + 0x4a8) + g.U32(s + 0x40c) * 0x4f0u;
    const uint32_t q = o + 0x228 + 44 * g.U32(s + 0x410);
    const uint32_t ed = s + 0x238 + 44 * g.U32(s + 0x408);
    const uint32_t px = Add(Mul(ro[0], g.U32(q)), Mul(ro[1], g.U32(q + 4)));
    const uint32_t py = Add(Mul(ro[2], g.U32(q)), Mul(ro[3], g.U32(q + 4)));
    const uint32_t sx = g.U32(s + 0x390), sy = g.U32(s + 0x394);
    const uint32_t nx = g.U32(ed), ny = g.U32(ed + 4), d = g.U32(ed + 8);
    const uint32_t wnx = Add(Mul(rs[0], nx), Mul(rs[1], ny)), wny = Add(Mul(rs[2], nx), Mul(rs[3], ny));
    const uint32_t dx = Add(Sub(g.U32(o + 0x390), sx), px);
    const uint32_t dy = Add(Sub(g.U32(o + 0x394), sy), py);
    const uint32_t dist = Add(Add(Mul(wnx, dx), Mul(wny, dy)), d);
    if (FpuLe(dist, 0)) return;
    const uint32_t m = FpuNeg(dist);
    const uint32_t cy = Mul(Mul(m, wny), kHalf), cx = Mul(Mul(m, wnx), kHalf);
    g.SetU32(o + 0x390, Add(g.U32(o + 0x390), cx));
    g.SetU32(o + 0x394, Add(g.U32(o + 0x394), cy));
    g.SetU32(s + 0x390, Sub(g.U32(s + 0x390), cx));
    g.SetU32(s + 0x394, Sub(g.U32(s + 0x394), cy));
}

void SolverCarResponse(const GuestRam& g, uint32_t s) {
    const uint32_t o = g.U32(s + 0x4a8) + g.U32(s + 0x40c) * 0x4f0u;
    const uint32_t pk = o + kPoint * g.U32(s + 0x410) + 8;
    const uint32_t ca = LibmCos(g.U32(s + 0x39c)), sa = LibmSin(g.U32(s + 0x39c));
    const uint32_t cb = LibmCos(g.U32(o + 0x39c)), sb = LibmSin(g.U32(o + 0x39c));
    const uint32_t rs[4] = {ca, FpuNeg(sa), sa, ca}, ro[4] = {cb, FpuNeg(sb), sb, cb};
    uint32_t j[2];
    uint32_t imp = SolverCarImpulse(g, s, j, rs, ro);
    if (FpuLt(imp, 0)) imp = FpuNeg(imp);
    const uint32_t lvl = Div(imp, 0x466a6000u);
    g.SetU32(s + 0x448, Add(g.U32(s + 0x448), lvl));
    g.SetU32(o + 0x448, Add(g.U32(o + 0x448), lvl));
    SolverCarSeparate(g, s, rs, ro);
    g.SetU32(pk + 32, g.U32(pk + 32) | 2);   // the other car's point now rests on s's edge (0x0045e9d8)
    g.SetU32(pk + 60, g.U32(s + 0x44c));
    g.SetU32(pk + 64, g.U32(s + 0x408));
    const uint32_t ims = g.U32(s);
    const uint32_t l0 = Add(Mul(ca, j[0]), Mul(sa, j[1]));
    g.SetU32(s + 0x3c8, Add(g.U32(s + 0x3c8), Mul(j[1], ims)));
    g.SetU32(s + 0x3c4, Add(g.U32(s + 0x3c4), Mul(j[0], ims)));
    const uint32_t l1 = Add(Mul(FpuNeg(sa), j[0]), Mul(ca, j[1]));
    const uint32_t tq = Mul(Sub(Mul(g.U32(s + 0x414), l1), Mul(g.U32(s + 0x418), l0)), g.U32(s + 4));
    g.SetU32(s + 0x3d0, Add(g.U32(s + 0x3d0), tq));
    const uint32_t imo = g.U32(o);
    g.SetU32(o + 0x3c4, Sub(g.U32(o + 0x3c4), Mul(j[0], imo)));
    g.SetU32(o + 0x3c8, Sub(g.U32(o + 0x3c8), Mul(j[1], imo)));
    const uint32_t m0 = Add(Mul(cb, j[0]), Mul(sb, j[1]));
    const uint32_t m1 = Add(Mul(FpuNeg(sb), j[0]), Mul(cb, j[1]));
    const uint32_t tqo = Mul(Sub(Mul(g.U32(pk), m1), Mul(g.U32(pk + 4), m0)), g.U32(o + 4));
    g.SetU32(o + 0x3d0, Sub(g.U32(o + 0x3d0), tqo));
    CarHitEvent(g, g.U32(s + 0x450), 1, g.U32(s + 0x408) + 8, lvl);
    CarHitEvent(g, g.U32(o + 0x450), 1, g.U32(s + 0x410), lvl);
}

// ---- the per-frame solver driver ----

void SolverStep(const GuestRam& g, uint32_t p) {
    const auto count = [&] { return static_cast<int32_t>(g.U32(p + 4)); };
    const auto block = [&](int32_t i) { return p + 12 + static_cast<uint32_t>(i) * 0x4f0u; };
    const auto car = [&](int32_t i) { return g.U32(p) + 0x6698u + static_cast<uint32_t>(i) * 0x10a0u; };   // 0x0045b8a8
    for (int32_t i = 0; i < count(); ++i) {
        SolverBeginStep(g.At(block(i)), g.U32(car(i) + 0x54c));   // 0x0045c488
        const uint32_t c = car(i);
        // 0x00343bf0: the car takes part in contacts unless +0x545 is set or its AI state byte +0x30 is 4
        const bool off = g.U8(c + 0x545) != 0 || g.U8(c + 0x30) == 4;
        SolverSetContactMode(g, block(i), off ? 0u : 1u);
    }
    uint32_t tEnd = kOne;   // $f21
    for (int32_t iter = 0; iter < 2; ++iter) {
        for (int32_t i = 0; i < count(); ++i)
            for (int32_t j = 0; j < count(); ++j)
                if (i != j) SolverSeparatePair(g, block(i), j);
        for (int32_t i = 0; i < count(); ++i) {   // 0x0045c578
            SolverPointContacts(g, block(i));
            SolverWallSlide(g, block(i));
        }
        for (int32_t i = 0; i < count(); ++i) gt4::game::DynSolverIntegrate(g.At(block(i)));   // 0x0045c5a8
        int32_t first = -1;          // block of the earliest contact (+0x200: a wall contact)
        uint32_t tHit = 0x40000000u;  // $f20
        for (int32_t i = 0; i < count(); ++i) {
            const uint32_t s = block(i);
            SolverClearContact(g, s);
            if (SolverWallToi(g, s) != 0 && FpuLt(g.U32(s + 0x3fc), tHit)) {
                tHit = g.U32(s + 0x3fc);
                first = i + 512;
            }
            for (int32_t j = 0; j < count(); ++j)
                if (i != j) SolverPairTimeOfImpact(g, s, j);
            if (g.U32(s + 0x3f0) != 0 && FpuLt(g.U32(s + 0x3fc), tHit)) {
                tHit = g.U32(s + 0x3fc);
                first = i;
            }
        }
        for (int32_t i = 0; i < count(); ++i) SolverFlagLateContact(g, block(i), tHit);
        if (first < 0) break;
        tEnd = tHit;
        for (int32_t i = 0; i < count(); ++i) SolverAdvanceTo(g, block(i), tHit);
        if (first & 0x200) {
            const uint32_t s = block(first & ~0x200);
            if (g.U32(s + 0x3f4) != 0) SolverWallPointResponse(g, s);
            else SolverWallEdgeResponse(g, s);
        } else {
            SolverCarResponse(g, block(first));
        }
    }
    for (int32_t i = 0; i < count(); ++i) {
        const uint32_t s = block(i);
        SolverSettle(g, s, tEnd);
        SolverWallPush(g, s);
        SolverPublish(g, s);
        SolverContactLevel(g, s, car(i));
    }
}

void SolverStepSingle(const GuestRam& g, uint32_t p, int32_t i) {
    const uint32_t s = p + 12 + static_cast<uint32_t>(i) * 0x4f0u;
    const uint32_t car = g.U32(p) + 0x6698u + static_cast<uint32_t>(i) * 0x10a0u;   // 0x0045b8a8
    uint32_t t = kOne;
    SolverBeginStep(g.At(s), g.U32(car + 0x54c));   // 0x0045c488
    SolverSetContactMode(g, s, 0);                  // no car-car contacts
    for (int32_t iter = 0; iter < 2; ++iter) {
        SolverPointContacts(g, s);                  // 0x0045c578
        SolverWallSlide(g, s);
        gt4::game::DynSolverIntegrate(g.At(s));     // 0x0045c5a8
        SolverClearContact(g, s);
        if (SolverWallToi(g, s) == 0) {
            SolverFlagLateContact(g, s, 0x40000000u);
            break;
        }
        t = g.U32(s + 0x3fc);
        SolverFlagLateContact(g, s, t);
        SolverAdvanceTo(g, s, t);
        if (g.U32(s + 0x3f4) == 0) SolverWallEdgeResponse(g, s);
        else SolverWallPointResponse(g, s);
    }
    SolverSettle(g, s, t);
    SolverWallPush(g, s);
    SolverPublish(g, s);
    SolverContactLevel(g, s, car);
}

} // namespace gt4::game::physics
