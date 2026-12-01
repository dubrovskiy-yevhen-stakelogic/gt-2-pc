#include "game/physics/race_gaps.h"

#include "ee/fpu.h"
#include "game/menu/rng.h"

namespace gt4::game::physics {

namespace {
using namespace gt4::ee;
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

int32_t CarLap(const GuestRam& g, uint32_t p) {   // 0x003658f0
    const int32_t lap = g.S16(p + 1196);
    return g.U8(p + 1202) != 0 ? lap : lap - static_cast<int32_t>(g.U8(p + 1200));
}
uint32_t CourseLength(const GuestRam& g, uint32_t cond) {   // 0x0034c230 -> 0x00395400
    return g.U32(g.U32(g.U32(g.U32(cond + 0xcbd8u) + 4) + 220) + 20);
}
} // namespace

void RaceCarGap(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb, int32_t* laps, uint32_t* distance) {
    int32_t d = CarLap(g, pa) - CarLap(g, pb);
    uint32_t f = Sub(g.U32(pa + 1188), g.U32(pb + 1188));
    if (d > 0) {
        if (FpuLt(f, 0)) {
            --d;
            f = Add(f, CourseLength(g, cond));
        }
    } else if (d < 0) {
        if (FpuLt(0, f)) {
            ++d;
            f = Sub(f, CourseLength(g, cond));
        }
    }
    *laps = d;
    *distance = f;
}

void RaceGapTable(const GuestRam& g, uint32_t cond) {
    const int32_t n = static_cast<int32_t>(g.U32(cond + 0xf8a0u));
    for (int32_t i = 0; i < n; ++i)
        for (int32_t j = 0; j < n; ++j) {
            if (i == j) continue;
            const uint32_t pj = cond + 26264u + 4256u * static_cast<uint32_t>(j) + 260u;   // 0x0034c190
            const uint32_t pi = cond + 26264u + 4256u * static_cast<uint32_t>(i) + 260u;
            int32_t laps;
            uint32_t dist;
            RaceCarGap(g, cond, pj, pi, &laps, &dist);
            if (laps < -127) laps = -127;
            else if (!(laps < 128)) laps = 127;
            g.SetU8(cond + 0xccc8u + 6u * static_cast<uint32_t>(i) + static_cast<uint32_t>(j), static_cast<uint8_t>(laps));
            g.SetU32(cond + 0xccecu + 24u * static_cast<uint32_t>(i) + 4u * static_cast<uint32_t>(j), dist);
        }
}

void RacePoseSync(const GuestRam& g, uint32_t cond) {
    for (int32_t i = 0; i < static_cast<int32_t>(g.U32(cond + 0xf8a0u)); ++i) {
        const uint32_t car = cond + 26264u + 4256u * static_cast<uint32_t>(i), p = car + 260;
        const uint32_t s1 = cond + 0xcab8u + 48u * static_cast<uint32_t>(i);
        const uint32_t s0 = cond + 0xdeccu + 1264u * static_cast<uint32_t>(i);
        if (g.U8(0x006202bau) != 0 && g.U32(s1 + 36) == 0) {
            uint32_t d[3];
            for (uint32_t k = 0; k < 3; ++k) d[k] = Sub(g.U32(s0 + 12 + 4 * k), g.U32(car + 1608 + 4 * k));
            uint32_t f5 = 0, f6 = 0;
            for (uint32_t k = 0; k < 3; ++k) {
                f6 = Add(f6, Mul(g.U32(p + 24 + 4 * k), d[k]));
                f5 = Add(f5, Mul(g.U32(p + 12 + 4 * k), d[k]));
            }
            uint32_t f3 = FpuSqrt(Add(Mul(f5, f5), Mul(f6, f6)), nullptr);
            const uint32_t gb = 0x006202c8u;
            uint32_t f2 = g.U32(gb + 32);
            if (FpuLt(f2, f3)) {
                uint32_t f4 = 0x3f800000u;
                const uint32_t cap = g.U32(gb + 36);
                if (FpuLt(cap, f3)) {
                    f4 = FpuDiv(cap, f3, nullptr);
                    f3 = cap;
                }
                f2 = Sub(f3, f2);
                g.SetU32(s1 + 36, 1);
                f4 = Mul(f4, FpuDiv(Add(g.U32(gb + 40), Mul(g.U32(gb + 48), f2)), f3, nullptr));
                g.SetU32(s1 + 28, Mul(f5, f4));
                g.SetU32(s1 + 32, Mul(f6, f4));
            }
        } else {
            g.SetU32(s1 + 36, 0);
        }
        for (uint32_t k = 0; k < 3; ++k) {
            g.SetU32(p + 4 * k, g.U32(s0 + 4 * k));
            g.SetU32(car + 1608 + 4 * k, g.U32(s0 + 12 + 4 * k));
        }
        g.SetU32(p + 1392, g.U32(s0 + 32));
        g.SetU32(p + 1404, g.U32(s0 + 44));
    }
}

void PhysTyreWobble(const GuestRam& g, uint32_t car) {
    const uint32_t entry = static_cast<uint32_t>(g.U8(g.U32(car + 16) + 0x30)) * 0x54u + 0x00620478u;
    constexpr uint32_t kOne = 0x3f800000u, kMinusOne = 0xbf800000u, k = 0x3c888888u;
    for (uint32_t i = 0; i < g.U8(entry + 1); ++i) {
        const uint32_t w = car + 356 + 236 * i;
        uint32_t f20 = Mul(g.U32(w + 40), 0x3dccccccu);
        uint32_t f21 = g.U32(w + 192), f22 = g.U32(w + 196);
        if (FpuLt(f20, 0)) f20 = FpuNeg(f20);
        if (FpuLt(0x40000000u, f20)) f20 = 0x40000000u;
        f20 = Add(f20, kMinusOne);
        uint32_t state = g.U32(0x00874d50u);
        const uint32_t r = game::menu::RngScaled(&state, kOne);   // 0x00579398
        g.SetU32(0x00874d50u, state);
        uint32_t f1 = Mul(Sub(f20, kMinusOne), r);
        f1 = Add(Add(f1, f1), kMinusOne);
        f1 = Mul(Sub(Mul(Sub(f1, f21), 0x43fa0000u), Mul(f22, 0x41200000u)), k);
        f22 = Add(f22, f1);
        f21 = Add(f21, Mul(f22, k));
        if (FpuLt(kOne, f21)) {
            f21 = kOne;
            f22 = 0;
        } else if (FpuLt(f21, kMinusOne)) {
            f21 = kMinusOne;
            f22 = 0;
        }
        g.SetU32(w + 192, f21);
        g.SetU32(w + 196, f22);
    }
}

} // namespace gt4::game::physics
