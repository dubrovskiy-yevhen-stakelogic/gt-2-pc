// Settings-table unpackers of the race start (DynamicsConductor::vf26 0x0034ca20 callees), CORE.GT4 US 1.01.
#include "game/race/race_setup.h"

#include <initializer_list>

#include "ee/fpu.h"
#include "game/physics/carparams_init.h"
#include "game/physics/dynamics_step.h"

namespace gt4::game::setup {

namespace {

using namespace gt4::ee;

uint32_t F(uint32_t v) { return FpuCvtSW(v); }
uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

constexpr uint32_t k001 = 0x3c23d70au, k01 = 0x3dccccccu, k100 = 0x42c80000u, kOne = 0x3f800000u;
constexpr uint32_t kKmh = 0x3e8e38e3u;   // 1 / 3.6
constexpr uint32_t kDeg = 0x3c8efa34u, kDeg01 = 0x3ae4c385u;

// 0x00359a38(a0, n, p, q): curve header {u16 n, u8 0, u8 0, p, q}
void Curve(const GuestRam& g, uint32_t a, uint32_t n, uint32_t p, uint32_t q) {
    g.SetU16(a, static_cast<uint16_t>(n));
    g.SetU32(a + 4, p);
    g.SetU32(a + 8, q);
    g.SetU8(a + 2, 0);
    g.SetU8(a + 3, 0);
}

// 0x0035a818(out, kind, percent): damping response coefficients.
void Response(const GuestRam& g, uint32_t o, int32_t kind, int32_t pc) {
    g.SetU32(o, static_cast<uint32_t>(kind));
    if (kind == 2) {
        pc = pc < 0 ? 0 : (pc < 101 ? pc : 100);
        uint32_t f2 = Add(Mul(F(static_cast<uint32_t>(100 - pc)), k001), kOne);
        const uint32_t f3 = Mul(f2, f2);
        g.SetU32(o + 12, f2);
        f2 = FpuNeg(f2);
        uint32_t f1 = Sub(f3, kOne);
        const uint32_t d = Mul(f3, 0x40800000u);
        f1 = FpuNeg(Mul(f1, f1));
        f1 = Div(f1, d);
        const uint32_t s = FpuSqrt(FpuNeg(f1), nullptr);
        g.SetU32(o + 4, f1);
        g.SetU32(o + 8, Mul(f2, s));
        return;
    }
    if (kind == 1) {
        pc = pc > 0 ? (pc < 101 ? pc : 100) : 0;
        uint32_t f0 = Mul(F(static_cast<uint32_t>(pc)), k001);
        g.SetU32(o + 12, f0);
        if (FpuLt(f0, 0x3a83126eu)) g.SetU32(o + 12, 0x3a83126eu);
        f0 = g.U32(o + 12);
        const uint32_t two = Add(f0, f0);
        uint32_t f1 = Sub(kOne, f0);
        f0 = FpuNeg(f0);
        f1 = FpuNeg(f1);
        f1 = Div(f1, two);
        f0 = Mul(f0, f1);
        g.SetU32(o + 4, f1);
        g.SetU32(o + 8, Mul(f0, f1));
        return;
    }
    if (kind == 3) {
        pc = pc > 0 ? (pc < 101 ? pc : 100) : 0;
        const uint32_t f0 = Mul(F(static_cast<uint32_t>(pc)), k001);
        g.SetU32(o + 4, 0);
        g.SetU32(o + 12, f0);
        g.SetU32(o + 8, Sub(kOne, f0));
        return;
    }
    g.SetU32(o + 12, 0);
    g.SetU32(o + 4, 0);
    g.SetU32(o + 8, 0);
}

// 0x003fa980 / 0x003fa9c0 / 0x003faa10: clamps in the sound / engine settings table (static data)
void Clamp4(const GuestRam& g, uint32_t a, bool hi) {
    g.SetU8(a + 3, 4);
    g.SetU8(a + 1, 4);
    g.SetU8(a + 2, 4);
    if (hi) {
        g.SetU8(a + 8, 0);
        g.SetU8(a + 16, 0);
        g.SetU8(a + 24, 0);
    }
    if (!(g.U8(a + 33) < 51)) g.SetU8(a + 33, 50);
}
void Order(const GuestRam& g, uint32_t lo, uint32_t hi) {
    const uint32_t h = g.U8(hi), l = g.U8(lo);
    if (l < h) return;
    if (l != 255) { g.SetU8(hi, static_cast<uint8_t>(l + 1)); return; }
    if (h == 0) { g.SetU8(lo, 0xff); return; }
    g.SetU8(lo, static_cast<uint8_t>(h + 255));
}
void TableClamps(const GuestRam& g, uint32_t t) {
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t s0 = t + 40 * k;
        Clamp4(g, s0, true);
        Clamp4(g, s0 + 160, false);
        const uint32_t v = g.U8(s0 + 192);
        if (v < 50) g.SetU8(s0 + 192, 50);
        else if (!(v < 201)) g.SetU8(s0 + 192, 200);
        Clamp4(g, t + 320 + 40 * k, false);
    }
    Order(g, t + 489, t + 490);
    Order(g, t + 496, t + 497);
    Order(g, t + 503, t + 504);
    Order(g, t + 513, t + 515);
    if (g.U8(t + 482) == 0) g.SetU8(t + 482, 1);
}

// 0x00366b28 / 0x00366bc8 / 0x00366cd8: one curve record r -> dst (0x84 bytes)
void CurveA(const GuestRam& g, uint32_t dst, uint32_t r, uint32_t f12, uint32_t f13) {
    const uint32_t n = g.U8(r + 1);
    for (uint32_t i = 0; i < n; ++i) {
        g.SetU32(dst + 4 * i, Mul(F(g.U8(r + 4 + i)), f12));
        g.SetU32(dst + 16 + 4 * i, Mul(F(g.U8(r + 8 + i)), f13));
    }
    Curve(g, dst + 32, n, dst, dst + 16);
}
void CurveB(const GuestRam& g, uint32_t dst, uint32_t r, uint32_t f12, uint32_t f13, uint32_t f14) {
    const uint32_t n = g.U8(r + 2), m = g.U8(r + 3);
    const uint32_t t3 = dst + 44, t4 = dst + 76;
    for (uint32_t i = 0; i < n; ++i) {
        g.SetU32(t3 + 4 * i, Mul(FpuNeg(F(g.U8(r + 12 + n - 1 - i))), f12));
        g.SetU32(t4 + 4 * i, Mul(F(g.U8(r + 16 + n - 1 - i)), f13));
    }
    for (uint32_t i = 0; i < m; ++i) {
        g.SetU32(t3 + 4 * (n + i), Mul(F(g.U8(r + 20 + i)), f12));
        g.SetU32(t4 + 4 * (n + i), Mul(F(g.U8(r + 24 + i)), f14));
    }
    Curve(g, dst + 108, n + m, t3, t4);
}
void CurveC(const GuestRam& g, uint32_t dst, uint32_t r) {
    g.SetU32(dst + 120, Mul(F(g.U8(r + 32)), k001));
    const uint32_t f0 = Mul(F(g.U8(r + 33)), kKmh);
    g.SetU32(dst + 124, Div(f0, 0x4247ffffu));
    const uint32_t f2 = Sub(0x41de38e2u, f0);
    g.SetU32(dst + 128, Div(Mul(Mul(F(g.U8(r + 34)), k001), 0x4247ffffu), f2));
}

} // namespace

void SetupGripTables(const GuestRam& g) {   // 0x003f7be0
    g.SetU32(0x00845bf0u, g.U8(0x00620dc5u));
    g.SetU32(0x00845bf4u, g.U8(0x00620dc6u));
    for (uint32_t k = 0; k < 2; ++k) {
        const uint32_t v = g.U8(0x00620dc7u + k);
        if (!v) g.SetU32(0x00845bf0u, 0);
        g.SetU32(0x00845bf8u + 4 * k, Mul(F(v), kDeg01));
        g.SetU32(0x00845c08u + 4 * k, F(g.U8(0x00620dcbu + k)));
        g.SetU32(0x00845c00u + 4 * k, Mul(F(g.U8(0x00620dc9u + k)), 0x41200000u));
    }
}

void SetupSteerTable(const GuestRam& g, uint32_t d, uint32_t s, int32_t a2, int32_t a3) {   // 0x00366100
    const uint32_t f22 = F(static_cast<uint32_t>(a3));
    g.SetU32(d + 4, Mul(Mul(F(g.U8(s + 1)), k001), kDeg));
    g.SetU32(d + 8, Mul(F(g.U8(s + 2)), k100));
    g.SetU32(d + 12, F(g.U8(s + 3)));
    g.SetU32(d + 28, 0);
    g.SetU32(d + 20, Mul(F(static_cast<uint32_t>(static_cast<int32_t>(g.S16(s + 4)))), 0x447a0000u));
    g.SetU32(d + 32, f22);
    g.SetU32(d + 24, Mul(F(static_cast<uint32_t>(static_cast<int32_t>(g.S16(s + 6)))), 0x447a0000u));
    Curve(g, d + 36, 2, d + 20, d + 28);
    g.SetU32(d + 48, 0);
    const uint32_t inv = Div(kOne, f22);
    g.SetU32(d + 52, F(static_cast<uint32_t>(a2 + a3)));
    g.SetU32(d + 16, inv);
    g.SetU32(d + 56, Div(F(g.U8(s + 8)), k100));
    g.SetU32(d + 60, Div(F(g.U8(s + 9)), k100));
    Curve(g, d + 64, 2, d + 48, d + 56);
    g.SetU32(d + 76, Div(Mul(F(g.U8(s + 10)), kDeg), k100));
    g.SetU32(d + 80, Div(Mul(F(g.U8(s + 11)), kDeg), k100));
    Curve(g, d + 84, 2, d + 48, d + 76);
}

void SetupTyreTypes(const GuestRam& g) {   // 0x003f2390
    for (uint32_t t = 0; t < 5; ++t) {
        const uint32_t s = 0x00622240u + 8 * t, d = 0x00622268u + 32 * t;
        g.SetU8(d, g.U8(s));
        g.SetU32(d + 4, Mul(F(g.U8(s + 1)), 0x3a83126eu));
        g.SetU32(d + 8, Div(F(g.U8(s + 2)), k100));
        for (uint32_t k = 0; k < 2; ++k) g.SetU32(d + 12 + 4 * k, Div(F(g.U8(s + 3 + k)), k100));
        g.SetU32(d + 28, Mul(F(g.U8(s + 7)), kKmh));
        g.SetU32(d + 20, Mul(F(g.U8(s + 5)), 0x3a83126eu));
        g.SetU32(d + 24, Mul(F(g.U8(s + 6)), kKmh));
    }
}

void SetupSurfaceTables(const GuestRam& g, uint32_t cond) {   // 0x00350a40
    const uint32_t course = g.U32(cond + 0xcbd8u);
    for (uint32_t i = 0; i < 11; ++i) {
        uint32_t idx = i;
        const uint32_t kind = CondDriveKind(g, cond);
        const uint32_t km = kind == 2 ? 1u : (kind == 3 ? 2u : 0u);   // 0x0034c998
        if (km == 2 && i == 4) idx = 11;
        if (km == 0 && kind != 1 && i == 5) idx = 12;
        const uint32_t src = 0x00620348u + 8 * idx;
        const uint32_t t0 = g.U32(g.U32(course + 4) + 128), s2 = 68 * i;
        const uint32_t pa = t0 + 12 + 1232 + s2;
        if (FpuLt(g.U32(pa), k001)) g.SetU32(pa, kOne);
        g.SetU32(t0 + 1248 + s2, Mul(F(g.U8(src + 0)), k001));
        g.SetU32(t0 + 1252 + s2, Mul(F(g.U8(src + 1)), k01));
        g.SetU32(t0 + 1256 + s2, Mul(F(g.U8(src + 2)), k001));
        g.SetU32(t0 + 12 + 1248 + s2, F(g.U8(src + 3)));
        g.SetU32(t0 + 1264 + s2, Mul(F(g.U8(src + 4)), k001));
        g.SetU32(t0 + 12 + 1264 + s2, Mul(F(g.U8(src + 5)), k001));
        g.SetU32(t0 + s2 + 1280, Mul(F(g.U8(src + 6)), k001));
        g.SetU32(t0 + s2 + 1296, g.U8(src + 7));
    }
}

void SetupSoundTables(const GuestRam& g) {   // 0x00366d68
    const uint32_t t = 0x006224b0u;
    TableClamps(g, t);   // 0x003faa10
    const uint32_t k2550 = 0x451f6000u;
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t recs[3] = {t + 40 * k, t + 160 + 40 * k, t + 320 + 40 * k};
        const uint32_t dsts[3] = {0x00843a20u + 132 * k, 0x00843c30u + 132 * k, 0x00843e40u + 132 * k};
        for (int j = 0; j < 3; ++j) {
            const uint32_t r = recs[j], d = dsts[j];
            for (uint32_t b = 0; b < 132; ++b) g.SetU8(d + b, 0);
            CurveA(g, d, r, g.U8(r) ? 0x3de38e37u : 0x3b64c385u, Div(F(g.U8(r + 28)), k2550));
            CurveB(g, d, r, g.U8(r + 31) ? 0x3d638e37u : 0x3b808080u, Div(F(g.U8(r + 29)), k2550),
                   Div(F(g.U8(r + 30)), k2550));
            CurveC(g, d, r);
        }
    }
    // 0x0034f6a0(t): engine record at t + 480 -> 0x00843630
    const uint32_t a = t + 480, o = 0x00843630u;
    const uint32_t f4 = 0x41200000u, f5 = 0x4031c71bu, f6 = 0x411cccccu, f7 = 0x4482e651u;
    uint32_t f1 = Div(F(g.U8(a + 15)), f4);
    uint32_t f2 = Div(F(g.U8(a + 14)), f4);
    f1 = Div(f1, k100);
    g.SetU32(o + 0, Mul(Mul(f2, f1), f1));
    g.SetU32(o + 4, Mul(F(g.U8(a + 16)), f5));
    g.SetU32(o + 8, Mul(F(g.U8(a + 17)), f5));
    g.SetU32(o + 12, F(g.U8(a + 18) * 100));
    g.SetU32(o + 16, F(g.U8(a + 19) * 100));
    g.SetU32(o + 20, Div(F(g.U8(a + 20)), f4));
    {
        const uint32_t q = Div(Div(F(g.U8(a + 22)), f4), k100);
        g.SetU32(o + 24, Mul(Mul(f2, q), q));
    }
    g.SetU32(o + 28, Mul(F(g.U8(a + 23)), f5));
    g.SetU32(o + 32, Mul(F(g.U8(a + 24)), f5));
    g.SetU32(o + 36, Div(F(g.U8(a + 25)), k100));
    g.SetU32(o + 40, Div(F(g.U8(a + 26)), k100));
    g.SetU32(o + 44, Div(F(g.U8(a + 27)), f4));
    g.SetU32(o + 48, Div(F(g.U8(a + 6)), k100));
    g.SetU32(o + 52, Div(F(g.U8(a + 7)), k100));
    g.SetU32(o + 56, Div(F(g.U8(a + 8)), k100));
    g.SetU32(o + 60, Mul(F(g.U8(a + 9)), f5));
    g.SetU32(o + 64, Mul(F(g.U8(a + 10)), f5));
    g.SetU32(o + 68, Div(F(g.U8(a + 11)), k100));
    g.SetU32(o + 72, Div(F(g.U8(a + 12)), k100));
    g.SetU32(o + 76, Div(F(g.U8(a + 13)), f4));
    g.SetU32(o + 80, Div(F(g.U8(a + 0)), k100));
    g.SetU32(o + 84, Div(F(g.U8(a + 1)), k100));
    g.SetU32(o + 88, Mul(F(g.U8(a + 2)), f6));
    {
        const uint32_t x4 = Div(F(g.U8(a + 4)), f4), x3 = Div(F(g.U8(a + 3)), f4);
        g.SetU32(o + 96, x4);
        g.SetU32(o + 92, Div(Sub(x3, x4), f7));
    }
    g.SetU32(o + 100, Div(F(g.U8(a + 28)), k100));
    g.SetU32(o + 104, Div(F(g.U8(a + 29)), k100));
    g.SetU32(o + 108, Div(F(g.U8(a + 30)), k100));
    g.SetU32(o + 112, Div(F(g.U8(a + 31)), f4));
    g.SetU32(o + 116, Div(F(g.U8(a + 38)), k100));
    g.SetU32(o + 120, Div(F(g.U8(a + 40)), k100));
    g.SetU32(o + 124, Div(F(g.U8(a + 41)), k100));
    // tail of 0x00366d68
    const uint32_t s = t + 480, w = 0x00844050u;
    g.SetU32(w + 16, Mul(F(g.U8(s + 36)), k01));
    g.SetU32(w + 0, Mul(F(g.U8(s + 32)), k01));
    g.SetU32(w + 12, Mul(F(g.U8(s + 35)), f5));
    g.SetU32(w + 4, Mul(F(g.U8(s + 33)), f5));
    g.SetU32(w + 8, Mul(F(g.U8(s + 34)), k01));
}

void SetupSlipTables(const GuestRam& g) {   // 0x003f3ab8
    for (uint32_t i = 0; i < 5; ++i)
        for (uint32_t j = 0; j < 24; ++j) {
            const int32_t v = g.S16(0x00622330u + 48 * i + 2 * j);
            g.SetU32(0x00845a10u + (i * 24 + j) * 4, Mul(F(static_cast<uint32_t>(v)), k001));
        }
}

void SetupBrakeConstants(const GuestRam& g) {   // 0x003f3808
    uint32_t a = g.U8(0x00620d84u), b = g.U8(0x00620d85u);
    if (!a) a = 1;
    if (!b) b = 1;
    const uint32_t f3 = Mul(F(a), 0x46191fffu);
    const uint32_t f1 = Mul(F(g.U8(0x00620d86u)), kKmh);
    const uint32_t f0 = Mul(F(g.U8(0x00620d87u)), k001);
    const uint32_t f2 = Mul(Mul(F(b), k01), k100);
    g.SetU32(0x00845a08u, f1);
    g.SetU32(0x00845a0cu, f0);
    g.SetU32(0x00845a00u, Div(kOne, f3));
    g.SetU32(0x00845a04u, Div(kOne, f2));
}

void SetupGearAssist(const GuestRam& g, uint32_t cond) {   // 0x0034a4b8
    const uint32_t s = 0x006202b0u, v = 0x006202c8u;
    g.SetU32(v + 16, Mul(F(g.U8(s + 6)), kDeg01));
    g.SetU32(v + 0, Mul(F(g.U8(s + 1)), kDeg01));
    g.SetU32(v + 4, Mul(F(g.U8(s + 2)), k01));
    g.SetU32(v + 8, F(g.U8(s + 3)));
    g.SetU32(v + 12, F(g.U8(s + 4)));
    g.SetU32(v + 28, F(g.U8(s + 9)));
    g.SetU32(v + 20, Mul(F(g.U8(s + 7)), k01));
    g.SetU32(v + 24, F(g.U8(s + 8)));
    uint32_t lo = g.U8(s + 11), hi = g.U8(s + 12);
    if (lo == hi) hi = lo + 1;
    const uint32_t kind = CondDriveKind(g, cond);
    if (kind == 2) { lo += g.U8(s + 15); hi += g.U8(s + 15); }
    else if (kind == 3) { lo += g.U8(s + 16); hi += g.U8(s + 16); }
    const uint32_t f2 = Mul(F(lo), kKmh), f1 = Mul(F(hi), kKmh);
    const uint32_t f0 = Mul(F(g.U8(s + 14)), kKmh), f3 = Mul(F(g.U8(s + 13)), kKmh);
    g.SetU32(v + 32, f2);
    g.SetU32(v + 36, f1);
    g.SetU32(v + 44, f0);
    g.SetU32(v + 40, f3);
    g.SetU32(v + 48, Div(Sub(f0, f3), Sub(f1, f2)));
}

void SetupDraftTable(const GuestRam& g, uint32_t cond, bool on) {   // 0x00365480
    if (!on) {
        g.SetU32(cond + 128, 0);
        g.SetU32(cond + 148, kOne);
        g.SetU32(cond + 132, 0);
        g.SetU32(cond + 124, 0);
        g.SetU32(cond + 140, 0);
        g.SetU32(cond + 144, 0);
        g.SetU32(cond + 136, 0);
        return;
    }
    const uint32_t v = cond + 0xf818u;
    g.SetU32(cond + 128, F(g.U8(v + 37)));
    g.SetU32(cond + 132, Mul(F(g.U8(v + 38)), 0x41200000u));
    g.SetU32(cond + 124, Mul(F(g.U8(v + 36)), k001));
    g.SetU32(cond + 140, F(g.U8(v + 41)));
    g.SetU32(cond + 144, Mul(F(g.U8(v + 42)), 0x41200000u));
    g.SetU32(cond + 136, Mul(F(g.U8(v + 40)), k001));
    uint32_t b = g.U8(v + 32);
    if (!b) b = 100;
    g.SetU32(cond + 148, Mul(F(b), k001));
}

void SetupChassisTables(const GuestRam& g, uint32_t cond) {   // 0x00347a00 (+ 0x00353938)
    const uint32_t s0 = 0x00622110u, a3 = 0x00620270u, k60 = 0x42700000u;
    uint32_t v[6];
    for (uint32_t k = 0; k < 6; ++k) v[k] = Div(k100, Mul(F(g.U8(s0 + 20 + k)), k60));
    g.SetU32(a3 + 0, v[0]);
    g.SetU32(a3 + 20, v[5]);
    for (uint32_t k = 1; k < 5; ++k) g.SetU32(a3 + 4 * k, v[k]);
    for (uint32_t k = 0; k < 6; ++k)
        if (FpuLt(kOne, g.U32(a3 + 4 * k))) g.SetU32(a3 + 4 * k, kOne);
    const uint32_t f7 = 0x4031c71bu;
    const uint32_t f4 = Mul(F(g.U8(s0 + 42) * 10), kKmh), f5 = Mul(F(g.U8(s0 + 43) * 10), kKmh);
    g.SetU32(0x00620268u, Mul(F(g.U8(s0 + 4)), k001));
    g.SetU32(0x00843568u, Mul(F(g.U8(s0 + 39)), k001));
    g.SetU32(0x0084356cu, Mul(F(g.U8(s0 + 35)), k001));
    g.SetU32(0x00843574u, f4);
    g.SetU32(0x00843570u, Mul(F(g.U8(s0 + 41)), k001));
    g.SetU32(0x00843578u, f5);
    if (FpuLt(f4, f7)) g.SetU32(0x00843574u, f7);
    if (FpuLt(f5, f7)) g.SetU32(0x00843578u, f7);
    g.SetU32(0x0084357cu, g.U8(s0 + 44));
    if (g.U8(cond + 0xcbde) == 2) g.SetU32(0x0084357cu, 0);
    g.SetU32(0x0084358cu, g.U8(s0 + 48));
    g.SetU32(0x00843580u, Mul(F(g.U8(s0 + 45)), k01));
    g.SetU32(0x00843584u, Mul(F(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(g.U8(s0 + 46))))), k001));
    g.SetU32(0x00843588u, Mul(F(g.U8(s0 + 47)), kDeg01));
    if (g.U8(s0 + 49) == 0) g.SetU32(0x00843590u, 0x40c90fdau);
    else g.SetU32(0x00843590u, Mul(F(g.U8(s0 + 49)), kDeg));
    const bool on = g.U8(s0 + 16) != 0;
    for (uint32_t t = 0; t < 2; ++t) {
        const uint32_t t2 = 4 * t, t9 = 2 * t;
        g.SetU32(0x00843598u + t2, F(g.U8(s0 + 28 + t)));
        g.SetU32(0x008435a0u + t2, F(g.U8(s0 + 30 + t)));
        g.SetU32(0x008435a8u + t2, F(g.U8(s0 + 32 + t)));
        if (!on) g.SetU32(0x008435a8u + t2, 0);
        g.SetU32(0x008435b0u + t2, Mul(F(g.U8(s0 + 36 + t)), k01));
        for (uint32_t k = 0; k < 2; ++k) {
            const uint32_t v1 = t9 + k;
            g.SetU32(0x008435b8u + 4 * v1, Mul(F(g.U8(s0 + 60 + v1)), kDeg));
            g.SetU32(0x008435c8u + 4 * v1, Mul(F(g.U8(s0 + 64 + v1)), kDeg));
            g.SetU32(0x008435d8u + 4 * v1, Mul(F(g.U8(s0 + 68 + v1)), kDeg));
        }
        g.SetU32(0x008435e8u + t2, 1);
        if (!(g.U8(s0 + 54 + t) < g.U8(s0 + 56 + t))) g.SetU32(0x008435e8u + t2, 0);
        g.SetU32(0x008435f0u + t2, Mul(F(g.U8(s0 + 54 + t)), kKmh));
        g.SetU32(0x008435f8u + t2, Mul(F(g.U8(s0 + 56 + t)), kKmh));
        for (uint32_t k = 0; k < 2; ++k) {
            const uint32_t v1 = t9 + k;
            g.SetU32(0x00843600u + 4 * v1, Mul(F(g.U8(s0 + 76 + v1)), kDeg));
            g.SetU32(0x00843610u + 4 * v1, Mul(F(g.U8(s0 + 80 + v1)), kDeg));
            g.SetU32(0x00843620u + 4 * v1, Mul(F(g.U8(s0 + 84 + v1)), kDeg));
        }
    }
    g.SetU32(0x00620248u, Mul(F(g.U8(s0 + 92)), kDeg));
    g.SetU32(0x0062024cu, Mul(F(g.U8(s0 + 93)), kDeg));
    g.SetU32(0x00620250u, Mul(F(g.U8(s0 + 94)), kDeg));
    const uint32_t rate[3][2] = {{97, 0x0062025cu}, {100, 0x00620260u}, {98, 0x00620264u}};
    for (const auto& r : rate) {
        const uint32_t b = g.U8(s0 + r[0]);
        if (!b) g.SetU32(r[1], 0x39800000u);
        else g.SetU32(r[1], Div(0x44610000u, Mul(F(b * 60), 0x45800000u)));
    }
    Response(g, 0x00843538u, g.U8(s0 + 101), g.U8(s0 + 102));
    Response(g, 0x00843548u, g.U8(s0 + 108), g.U8(s0 + 109));
    Response(g, 0x00843558u, g.U8(s0 + 112), g.U8(s0 + 113));
    // 0x00353938: three axle / engine records 0x0062218c + 32 i -> 0x008436b0 + 176 i
    const uint32_t s7 = 0x008436b0u;
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t r = 0x0062218cu + 32 * i, s4 = 176 * i, s1 = s7 + 112 + s4;
        const uint32_t k002 = 0x3ca3d70au, k8192 = 0x46000000u;
        g.SetU32(s1 - 108, Mul(F(g.U8(r + 0)), k002));
        g.SetU32(s1 - 112, Mul(F(g.U8(r + 3)), k01));
        g.SetU32(s1 - 104, Mul(F(g.U8(r + 20)), k002));
        Response(g, s7 + 12 + s4, g.U8(r + 1), g.U8(r + 2));
        Response(g, s7 + 28 + s4, g.U8(r + 21), g.U8(r + 22));
        const uint32_t f2 = Mul(F(g.U8(r + 7)), kDeg01);
        const uint32_t f0 = Mul(Mul(F(g.U8(r + 5)), k001), 0x39800000u);
        g.SetU32(s1 - 60, f2);
        g.SetU32(s1 - 68, f0);
        if (!g.U8(r + 6)) g.SetU32(s1 - 64, 0);
        else g.SetU32(s1 - 64, Div(Mul(F(g.U8(r + 6)), k001), f2));
        const uint32_t x = Mul(F(g.U8(r + 16)), k001);
        const uint32_t y =
            Div(Mul(F(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(g.U8(r + 17))))), k001), kDeg);
        g.SetU32(s7 + 48 + s4 + 8, x);
        g.SetU32(s7 + 48 + s4 + 12, y);
        Response(g, s7 + 64 + s4, g.U8(r + 18), g.U8(r + 19));
        const uint32_t a3b = s4 + s7 + 80;
        g.SetU8(a3b, 0);
        const uint32_t b10 = g.U8(r + 10), b11 = g.U8(r + 11), b12 = g.U8(r + 12);
        if (b10 + b11 != 0 && b12 != 0) {
            const uint32_t x2 = F(b10), x3 = F(b11), x4 = F(g.U8(r + 13));
            const uint32_t sum = Add(x2, x3);
            const uint32_t x1 = Mul(F(b12), kDeg);
            const uint32_t q4 = Div(x4, sum), q2 = Div(x2, sum), q3 = Div(x3, sum);
            g.SetU32(s1 - 28, q2);
            const uint32_t inv = Div(kOne, x1);
            g.SetU32(s4 + s7 + 80 + 8, q3);
            g.SetU32(s4 + s7 + 80 + 12, inv);
            g.SetU32(96 + s4 + s7, q4);
            g.SetU8(a3b, 1);
        }
        const uint32_t c = 0x00622110u;
        g.SetU32(s1 - 4, Div(0x41000000u, g.U32(0x00620264u)));
        g.SetU32(s1 - 8, Div(0x41000000u, g.U32(0x0062025cu)));
        g.SetU32(s1 - 12, Div(F(g.U8(c + 116)), k100));
        if (g.U8(c + 122) == 0) {
            const uint32_t v0 = 112 + s4 + s7;
            g.SetU32(v0, 0);
            g.SetU8(v0 + 8, g.U8(c + 117));
        } else {
            const uint32_t v0 = s4 + 112 + s7;
            g.SetU8(v0 + 8, 0);
            g.SetU32(v0, Mul(F(g.U8(c + 117)), 0x40233333u));
        }
        g.SetU8(s1 + 9, g.U8(c + 119));
        g.SetU8(s1 + 10, g.U8(c + 120));
        g.SetU8(s1 + 11, g.U8(c + 121));
        g.SetU8(s1 + 12, g.U8(r + 23));
        g.SetU32(s1 + 4, Mul(F(g.U8(c + 118)), 0x40233333u));
        for (uint32_t k = 0; k < 3; ++k) g.SetU32(s7 + 128 + s4 + 4 * k, Mul(F(g.U8(r + 24 + k)), k001));
        const uint32_t rpm = Mul(i != 0 ? 0x44610000u : 0x43480000u, k60);
        const uint32_t e2 = Div(Mul(F(g.U8(r + 29) * 10), k8192), rpm);
        const uint32_t e3 = Div(Mul(F(g.U8(r + 30) * 10), k8192), rpm);
        g.SetU32(s1 + 40, 0);
        g.SetU32(s1 + 28, kOne);
        g.SetU32(s1 + 36, Mul(F(g.U8(r + 28)), k001));
        g.SetU32(s1 + 32, Mul(F(g.U8(r + 27)), k001));
        g.SetU32(s1 + 44, e2);
        g.SetU32(s1 + 48, e3);
        Curve(g, s4 + s7 + 164, 3, s4 + s7 + 152, s4 + 0x0084373cu);
    }
}

void SetupRaceClocks(const GuestRam& g, uint32_t cond) {   // 0x00358270 (+ 0x003f10e8)
    const uint32_t big = 0x157529ffu;   // 359999999
    g.SetU32(cond + 0xf898u, 0);
    g.SetU32(cond + 0xf89cu, 0);
    g.SetU32(cond + 0xf8c0u, 0);
    g.SetU32(cond + 0xf8bcu, 0);
    g.SetU32(cond + 0xf8f4u, 0xfffffff5u);
    for (uint32_t k = 0; k < 12; ++k) g.SetU32(cond + 0xf8f0u - 4 * k, 0);
    const uint32_t t0 = cond + 12;
    for (uint32_t t1 = 0; t1 < 4; ++t1)
        for (uint32_t a3 = 0; a3 < 16; ++a3) {
            const uint32_t top = t0 + 0xcdf4u + 384 * t1 + 24 * a3;
            for (uint32_t k = 0; k < 6; ++k) g.SetU32(top - 4 * k, big);
            g.SetU16(t0 + 0xd3e0u + 2 * a3, 0xffff);
            const uint32_t a0 = t0 + 16 * t1 + 0xd440u + a3;
            g.SetU8(a0 - 64, 0);
            g.SetU8(a0, 0);
        }
    for (uint32_t a3 = 0; a3 < 6; ++a3) {
        const uint32_t a0 = cond + 8 * a3, a2 = cond + 4 + 32 * a3, tt = cond + 4 + 64 * a3;
        g.SetU32(cond + 12 + 0xd600u + 4 * a3, 0);
        for (uint32_t k = 0; k < 16; ++k) {
            g.SetU32(tt + 0xd7a0u + 4 * k - 384, big);
            g.SetU32(tt + 0xd7a0u + 4 * k, big);
            g.SetU16(a2 + 0xd920u + 2 * k, 0xffff);
        }
        g.SetU16(cond + 0xd9e4u + 2 * a3, 0);
        for (uint32_t k = 0; k < 4; ++k) {
            const uint32_t v0 = a0 + 0xda21u + 2 * k;
            g.SetU16(v0 - 49, 0xffff);
            g.SetU8(v0 - 1, 0xff);
            g.SetU8(v0, 0xff);
        }
    }
}

void SetupPitTables(const GuestRam& g) {   // 0x003f1790
    for (uint32_t t = 0; t < 5; ++t) {
        const int32_t a0 = static_cast<int8_t>(g.U8(0x00622088u + t));
        const int32_t a1 = static_cast<int8_t>(g.U8(0x006220a0u + t));
        const int32_t q = ((a0 << 7) + 12800) / 100;
        g.SetU32(0x006220b0u + 4 * t, Div(F(g.U8(0x00622090u + t)), k100));
        g.SetU32(0x006220c8u + 4 * t, Div(F(g.U8(0x00622098u + t)), k100));
        g.SetU32(0x006220e0u + 4 * t, Div(F(static_cast<uint32_t>(a1 + 100)), k100));
        g.SetU8(0x006220a8u + t, static_cast<uint8_t>(q));
    }
}

namespace {

// 0x003bfd00(race): __dynamic_cast of the race shell (race +132) to RaceArcadeSingle; only the RaceArcadeSingle
// vtable (0x0067bad8) is known: -1 = unknown class (refused), else 0 / 1.
// 0x003bfd00(org): dynamic cast of org +0x84 (the race) to RaceArcadeSingle (type 0x005f64f0): 1 for
// RaceArcadeSingle, 0 for no race, RaceGTmode (vtable 0x00684678) or RaceFreeRun (0x00680140, time trial), neither
// derived from it; -1 for other classes.
int32_t ShellIsArcadeSingle(const GuestRam& g, uint32_t race) {
    const uint32_t shell = g.U32(race + 132);
    if (!shell) return 0;
    const uint32_t vt = g.U32(shell + 100);
    if (vt == 0x00684678u || vt == 0x00680140u || vt == 0x006807a8u) return 0;
    return vt == 0x0067bad8u ? 1 : -1;
}

// DynamicsConductorFreeRun (time trial): vf06 0x003f5518 returns 1, vf11 0x0034d488 / vf12 0x00365470 return 0,
// vf26 0x003f5530 = DynamicsConductor::vf26 + 0x003f5718 + organisation mode byte (CondRaceSettings).
bool FreeRunConductor(const GuestRam& g, uint32_t cond) { return physics::CondVirtualIs(g, cond, 0xd0, 0x003f5530u); }

uint32_t Kind998(const GuestRam& g, uint32_t cond) {   // 0x0034c998
    const uint32_t k = CondDriveKind(g, cond);
    return k == 2 ? 1u : (k == 3 ? 2u : 0u);
}

// 0x00354f30(rec, mode): race-mode bytes rec +0x2c..+0x34; returns the original's v0
uint32_t RaceModeBytes(const GuestRam& g, uint32_t r, uint32_t mode, bool write) {
    if (mode == 1) {
        if (write) {
            const uint8_t b[9][2] = {{0x31, 4}, {0x2e, 12}, {0x34, 5}, {0x2c, 8}, {0x2d, 40}, {0x2f, 1}, {0x30, 5}, {0x32, 0}, {0x33, 5}};
            for (const auto& e : b) g.SetU8(r + e[0], e[1]);
        }
        return 1;
    }
    if (mode != 2) {
        if (write)
            for (uint32_t o : {0x2eu, 0x2fu, 0x30u, 0x31u, 0x33u, 0x34u, 0x2cu, 0x2du}) g.SetU8(r + o, 0);
        return mode != 0 ? 1u : 0u;
    }
    if (write) {
        const uint8_t b[9][2] = {{0x2e, 12}, {0x2f, 1}, {0x31, 3}, {0x33, 4}, {0x34, 5}, {0x2c, 6}, {0x2d, 40}, {0x30, 5}, {0x32, 0}};
        for (const auto& e : b) g.SetU8(r + e[0], e[1]);
    }
    return 1;
}

// DynamicsConductorSinglePlayer::vf11 0x00347858(cond, rec)
uint32_t CondModeRecord(const GuestRam& g, uint32_t cond, uint32_t rec, bool write) {
    const uint32_t race = g.U32(cond);
    if (ShellIsArcadeSingle(g, race) == 1) return RaceModeBytes(g, rec, g.U32(race + 8), write);
    return 1;
}

// 0x00367af8(d): the tyre temperature model parameters from the race settings table 0x00620b60 (when its flag byte is
// set): shorts +2..+0x10 x 0.001 (the last one also x 0x38d5fec0), bytes +0x12 x -0.01, +0x13..+0x16 x 0.01, d +0x60 =
// 1.0, d +0x69 = 1.
void TyreTemperatureSetup(const GuestRam& g, uint32_t d) {
    using gt4::ee::FpuCvtSW;
    using gt4::ee::FpuMul;
    if (g.U8(0x00620b60u) == 0) return;
    constexpr uint32_t kMilli = 0x3a83126eu, kCenti = 0x3c23d70au;
    const auto h = [&](uint32_t a) { return FpuCvtSW(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(g.U16(a))))); };
    const auto b = [&](uint32_t a) { return FpuCvtSW(g.U8(a)); };
    for (uint32_t k = 0; k < 7; ++k) g.SetU32(d + 48 + 4 * k, FpuMul(h(0x00620b62u + 2 * k), kMilli, nullptr));
    g.SetU32(d + 76, FpuMul(FpuMul(h(0x00620b70u), kMilli, nullptr), 0x38d5fec0u, nullptr));
    g.SetU32(d + 80, FpuMul(b(0x00620b72u), 0xbc23d70au, nullptr));
    g.SetU32(d + 84, FpuMul(b(0x00620b73u), kCenti, nullptr));
    g.SetU32(d + 88, FpuMul(b(0x00620b74u), kCenti, nullptr));
    g.SetU32(d + 96, 0x3f800000u);
    g.SetU32(d + 92, FpuMul(b(0x00620b75u), kCenti, nullptr));
    g.SetU8(d + 105, 1);
    g.SetU32(d + 100, FpuMul(b(0x00620b76u), kCenti, nullptr));
}

// 0x00367918(d, rec): the tyre wear model from the race record bytes rec +0x2c..+0x34 when they are ordered
// (+0x2c != 0, +0x33 < +0x2c, +0x34 < +0x2d, +0x31 < +0x33, +0x32 < +0x34, +0x2e < +0x2d) and the globals
// 0x00620d96 / 0x00620d9a / 0x00620d9b; d +0x68 = 1. With the temperature model (d +0x69) d +0 / +4 are 0.
void TyreWearSetup(const GuestRam& g, uint32_t d, uint32_t rec) {
    using gt4::ee::FpuCvtSW;
    using gt4::ee::FpuDiv;
    using gt4::ee::FpuMul;
    using gt4::ee::FpuNeg;
    const auto r = [&](uint32_t o) { return g.U8(rec + o); };
    if (r(0x2c) == 0 || !(r(0x33) < r(0x2c)) || !(r(0x34) < r(0x2d)) || !(r(0x31) < r(0x33)) || !(r(0x32) < r(0x34)) ||
        !(r(0x2e) < r(0x2d)))
        return;
    constexpr uint32_t kTenK = 0x461c4000u, kCenti = 0x3c23d70au, kHundred = 0x42c80000u;
    const auto c = [&](int32_t v) { return FpuCvtSW(static_cast<uint32_t>(v)); };
    g.SetU32(d + 24, FpuMul(c(r(0x2c)), kTenK, nullptr));
    g.SetU32(d + 28, FpuMul(c(r(0x2d)), kCenti, nullptr));
    g.SetU32(d + 32, FpuMul(c(100 - static_cast<int32_t>(r(0x2e))), kCenti, nullptr));
    if (g.U8(d + 105) != 0) {
        g.SetU32(d + 0, 0);
        g.SetU32(d + 4, 0);
    } else {
        g.SetU32(d + 0, FpuMul(FpuNeg(c(r(0x2f))), kTenK, nullptr));
        g.SetU32(d + 4, FpuMul(c(r(0x30)), kCenti, nullptr));
    }
    g.SetU32(d + 8, FpuMul(c(r(0x31)), kTenK, nullptr));
    g.SetU32(d + 12, FpuMul(c(r(0x32)), kCenti, nullptr));
    g.SetU32(d + 16, FpuMul(c(r(0x33)), kTenK, nullptr));
    g.SetU32(d + 20, FpuMul(c(r(0x34)), kCenti, nullptr));
    g.SetU32(d + 36, FpuDiv(c(g.U8(0x00620d96u)), kHundred, nullptr));
    g.SetU32(d + 40, FpuDiv(c(g.U8(0x00620d9au)), kHundred, nullptr));
    g.SetU8(d + 104, 1);
    g.SetU32(d + 44, FpuDiv(FpuNeg(c(g.U8(0x00620d9bu))), kHundred, nullptr));
}

} // namespace

bool CondRaceSettingsAccepts(const GuestRam& g, uint32_t cond) {
    using physics::CondVirtualIs;
    if (ShellIsArcadeSingle(g, g.U32(cond)) < 0) return false;
    if (FreeRunConductor(g, cond))
        return CondVirtualIs(g, cond, 0x30, 0x003f5518u) && CondVirtualIs(g, cond, 0x60, 0x00365470u) &&
               CondVirtualIs(g, cond, 0x58, 0x0034d488u);   // vf11 0: the 0x00367c90 third argument is 0
    if (g.U32(cond + 0x10140u) == 0x00685a40u)
        return CondVirtualIs(g, cond, 0x30, 0x003f5fa0u) && CondVirtualIs(g, cond, 0x60, 0x00365470u) &&
               CondVirtualIs(g, cond, 0x58, 0x0034d488u);
    if (!CondVirtualIs(g, cond, 0x30, 0x00358248u) || !CondVirtualIs(g, cond, 0x60, 0x003478b0u) ||
        !CondVirtualIs(g, cond, 0x58, 0x00347858u))
        return false;
    return ShellIsArcadeSingle(g, g.U32(cond)) >= 0;
}

void CondRaceSettings(const GuestRam& g, uint32_t cond) {   // DynamicsConductor::vf26 0x0034ca20(cond, a1)
    const uint32_t course = g.U32(cond + 0xcbd8u);
    int32_t layout = static_cast<int8_t>(g.U8(cond + 0xf839u));
    const uint32_t n = g.U16(g.U32(g.U32(course + 4) + 220) + 84);   // 0x00395200
    if (!(layout < static_cast<int32_t>(n))) layout = -1;
    g.SetU32(course + 176, static_cast<uint32_t>(layout));          // 0x00395220
    g.SetU8(cond + 0xcbe2u, static_cast<uint8_t>(layout));
    const uint32_t race = g.U32(cond);
    g.SetU8(cond + 0xcbe5u, 0);
    const bool freeRun = FreeRunConductor(g, cond);
    const bool license = g.U32(cond + 0x10140u) == 0x00685a40u;
    if (ShellIsArcadeSingle(g, race) == 1) {
        const int32_t mode = static_cast<int32_t>(g.U32(race + 4));   // vf06 answers 0 (SinglePlayer)
        if (mode == 1) {
            g.SetU8(cond + 0xf861u, 8);
            g.SetU8(cond + 0xf860u, 40);
            g.SetU8(cond + 0xf862u, 10);
        } else if (mode == 2) {
            g.SetU8(cond + 0xf861u, 8);
            g.SetU8(cond + 0xf860u, 40);
            g.SetU8(cond + 0xf862u, 0xff);
        } else {
            g.SetU8(cond + 0xf862u, 0);
            g.SetU8(cond + 0xf860u, 0xff);
            g.SetU8(cond + 0xf861u, 0xff);
        }
    }
    if (g.U8(cond + 0xcbe0u) != 1 || Kind998(g, cond) != 0 || freeRun || license) {
        if (g.U8(cond + 0xf862u) == 255) g.SetU8(cond + 0xf862u, 0);
        g.SetU8(cond + 0xf864u, 0);
    }
    carparams::RaceSettings(carparams::Guest{g.ram}, static_cast<int32_t>(Kind998(g, cond)));   // 0x0035f808
    SetupGripTables(g);
    SetupSteerTable(g, 0x00620b00u, 0x00620af0u, 4, 2);
    SetupTyreTypes(g);
    SetupSurfaceTables(g, cond);
    SetupSoundTables(g);
    SetupSlipTables(g);
    SetupBrakeConstants(g);
    SetupGearAssist(g, cond);
    const uint32_t s1 = freeRun || license ? 0u : 1u;   // vf12: base 0x00365470 returns 0
    uint32_t s0 = freeRun || license ? 0u : CondModeRecord(g, cond, cond + 0xf818u, true);
    SetupDraftTable(g, cond, s1 != 0);
    if (Kind998(g, cond) != 0) s0 = 0;
    // 0x00367c90(cond + 4, rec, cond +0xcbe0 == 1 ? s0 : 0) -> 0x003678a8: zeroes the tyre model block; with a
    // non-zero third argument (RaceGTmode: vf11 0x00347858 answers 1) the temperature / wear models 0x00367af8 /
    // 0x00367918
    const uint32_t d = cond + 4;
    for (uint32_t w : {0x19u, 6u, 7u, 8u, 0u, 1u, 2u, 3u, 4u, 5u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 0x11u, 0x12u, 0x13u,
                       0x15u, 0x14u, 0x16u, 0x17u})
        g.SetU32(d + 4 * w, 0);
    g.SetU8(d + 0x68, 0);
    g.SetU8(d + 0x69, 0);
    if (g.U8(cond + 0xcbe0) == 1 && s0 != 0) {
        TyreTemperatureSetup(g, d);
        TyreWearSetup(g, d, cond + 0xf818u);
    }
    g.SetU16(cond + 0x1003cu, 0);   // 0x0035df10
    SetupChassisTables(g, cond);
    SetupRaceClocks(g, cond);
    g.SetU32(cond + 0xcbf8u, 0x3f800000u);
    SetupPitTables(g);   // 0x003f1bd8(cond, 1, 0, 0)
    if (freeRun) {   // DynamicsConductorFreeRun::vf26 0x003f5530 after the base: 0x003f5718, mode byte
        for (uint32_t k = 0; k < 6; ++k) g.SetU32(cond + 0x10148u + 4 * k, 0);   // +0x10148..+0x1015c
        if (g.U8(cond + 0xcbe0u) != 0) g.SetU8(cond + 0xcbe0u, 2);
    }
}

} // namespace gt4::game::setup
