// In-race car setup 0x00363b10 and its car-physics callees (CORE.GT4 US 1.01), transliterated from the R5900 code.
#include "game/physics/carsetup.h"

#include <cstring>

#include "game/math/libm.h"
#include "game/physics/carparams_guest.h"
#include "game/course/runway.h"
#include "game/physics/contact.h"
#include "game/physics/drivetrain.h"
#include "game/physics/motion.h"
#include "game/race/dynamics.h"

namespace gt4::game::carparams {

namespace {

using namespace guest;

// 0x0034c968(cond): race kind byte cond+0xcbdd (0xff -> 0)
uint32_t RaceKind(M& m, uint32_t cond) {
    const uint8_t k = m.u8(cond + 0xcbdd);
    return k == 0xff ? 0 : k;
}
// 0x0034c998(cond): 2 -> 1, 3 -> 2, else 0
uint32_t RaceKindClass(M& m, uint32_t cond) {
    const uint32_t k = RaceKind(m, cond);
    return k == 2 ? 1 : k == 3 ? 2 : 0;
}

// 0x003f1700 / 0x003f1728 / 0x003f1748 / 0x003f1750 on the car parameter block
void AssistsOff(M& m, uint32_t c) {
    if (m.u8(0x006224a8u) != 0) m.w8(c + 0x1b8, m.u8(c + 0x1b8) & 0xc0);
    else m.w8(c + 0x1b8, 0);
}
bool AssistsNone(M& m, uint32_t c) {
    uint8_t b = m.u8(c + 0x1b8);
    if (m.u8(0x006224a8u) != 0) b &= 0x3f;
    return b == 0;
}
void TcsOff(M& m, uint32_t c) { m.w8(c + 0x1c2, 0); }
bool TcsNone(M& m, uint32_t c) { return m.u8(c + 0x1c2) == 0; }

// 0x00363538(v, dyn)
void SetSpeedRefs(M& m, uint32_t v, uint32_t dyn) {
    m.w32(dyn + 0x6c8, v);
    m.w32(dyn + 0x6d0, v);
    if (Lt(m.f(dyn + 0x6cc), v)) m.w32(dyn + 0x6cc, v);
}

// 0x0036beb8(dyn, gear)
void SetGear(M& m, uint32_t dyn, uint32_t gear) {
    if (m.u8(m.u32(dyn + 0x10) + 0x32) != 4 || gear != 0) m.w8(dyn + 0x624, gear);
}

// 0x00363018(dyn): per-wheel state
void WheelStateReset(M& m, uint32_t dyn) {
    const uint32_t e = SpecEntry(m, m.u32(dyn + 0x10));
    for (uint32_t i = 0; static_cast<int32_t>(i) < static_cast<int32_t>(m.u8(e + 1)); ++i) {
        const uint32_t w = dyn + 0x164 + 0xec * i;
        m.w32(w + 0xbc, 0);
        m.w8(w + 0xb2, 0xff);
        m.w32(w + 0xb4, 0);
        m.w32(w + 0xb8, kOne);
        for (uint32_t o : {0x24u, 0x40u, 0x38u, 0x58u, 0x90u, 0x98u, 0x9cu, 0xa0u, 0xc0u, 0xc4u, 0x5cu, 0xccu, 0xd0u, 0xd4u})
            m.w32(w + o, 0);
    }
}


// 0x003455f0(dyn): yaw / pitch history entry of the car in the conductor (cond + 0xcab8 + 0x30 * slot)
void HistoryReset(M& m, uint32_t dyn) {
    const uint32_t a1 = dyn + 260;
    const uint32_t v = m.u32(dyn + 4) + static_cast<uint32_t>(m.u8(a1 + 1088)) * 0x30 + 0xcab8;
    m.w32(a1 + 1532, 0);
    m.w32(a1 + 1536, 0);
    m.w32(v, m.f(a1 + 1392));
    m.w32(v + 8, 0);
    m.w32(v + 4, 0);
    m.w32(v + 44, 0);
    m.w32(v + 12, m.f(a1 + 1384));
    for (uint32_t o = 16; o <= 40; o += 4) m.w32(v + o, 0);
}

// 0x00362e58(dyn, wheel): grip / surface factors of a wheel from the race settings flags at cond+4
void WheelGrip(M& m, uint32_t dyn, uint32_t w) {
    const uint32_t s0 = dyn + 356 + 236 * w;
    m.w32(s0 + 80, kOne);
    m.w32(s0 + 172, 0);
    m.w8(s0 + 177, 0);
    m.w8(s0 + 176, 0);
    m.w32(s0 + 164, 0);
    m.w32(s0 + 168, 0);
    const uint32_t s1 = m.u32(dyn + 4) + 4;
    if (m.u8(s1 + 104) != 0) {
        m.w32(s0 + 172, m.f(s1));
        if (m.u8(s1 + 105) == 0) m.w8(s0 + 177, Lt(m.f(s0 + 172), kZero) ? 0xc1 : 0);
        m.w32(s0 + 80, Sub(kOne, m.f(s1 + 4)));
    }
    if (m.u8(s1 + 105) != 0) {
        const uint32_t f0 = m.f(s1 + 80);
        m.w32(s0 + 168, f0);
        m.w8(s0 + 177, Lt(f0, kZero) ? 0xc1 : 0);
        m.w32(s0 + 80, Mul(m.f(s0 + 80), Sub(kOne, m.f(s1 + 84))));
    }
    if (m.u8(m.u32(dyn + 16) + 50) == 4) {
        m.w32(s0 + 168, 0);
        m.w32(s0 + 80, kOne);
        m.w32(s0 + 172, 0);
        m.w8(s0 + 177, 0);
    }
}

// 0x00354af8(dyn, settings): fuel load (then 0x00354ac0 = PhysMassWithFuel)
void FuelSetup(M& m, uint32_t dyn, uint32_t settings) {
    const uint32_t a3 = dyn + 260;
    m.w8(a3 + 1213, 1);
    m.w32(a3 + 1216, 0);
    m.w16(a3 + 1214, 0);
    m.w32(a3 + 1220, 0);
    m.w32(a3 + 1224, 0);
    const uint32_t phys = m.u32(dyn + 16);
    uint32_t fuel = m.u8(phys + 4171);
    if (m.u8(settings + 76) == 0) fuel = 0;
    const uint32_t f1 = U8F(fuel);
    m.w32(a3 + 1232, f1);
    m.w32(a3 + 1228, f1);
    if (fuel != 0) {
        const uint32_t lo = m.f(a3 + 1216);
        const uint32_t f0 = Sub(f1, U8F(m.u8(0x00620e24u)));
        m.w32(a3 + 1232, f0);
        if (Lt(f0, lo)) m.w32(a3 + 1232, lo);
    }
    PhysMassWithFuel(m.p(dyn), m.p(phys));
}

// 0x003f2798(v, dyn)
uint32_t WingRamp(M& m, uint32_t v, uint32_t dyn) {
    const uint32_t p = m.u32(dyn + 16);
    const uint32_t lo = m.f(p + 4216);
    if (Le(v, lo)) return kZero;
    const uint32_t hi = m.f(p + 4220);
    if (Le(hi, v)) return kOne;
    return Div(Sub(v, lo), Sub(hi, lo));
}

// 0x003f27e8(dyn): wing state
void WingState(M& m, uint32_t dyn) {
    const uint32_t s0 = dyn + 260, p = m.u32(dyn + 16);
    const uint8_t type = m.u8(p + 4215);
    m.w32(s0 + 1428, 0);
    m.w32(s0 + 1432, 0);
    m.w8(s0 + 1426, 0);
    m.w8(s0 + 1427, 0);
    if (type == 2) {
        m.w32(s0 + 1428, WingRamp(m, m.f(s0 + 1340), dyn));
    } else if (type == 1 || type == 6) {
        if (!Le(m.f(p + 4220), m.f(s0 + 1340))) return;
        m.w8(s0 + 1426, 1);
        m.w32(s0 + 1428, type == 1 ? kOne : 0x3e1d89d8u);
    }
}

// 0x00368260(dyn): power curve table 0x00844068 / 0x00844098 (once, kind-3 cars with curve flag 3)
void PowerTable(M& m, uint32_t dyn) {
    if (!GearKind3(m, m.u32(dyn + 16) + 0x234)) return;
    if (m.u32(0x00620cacu) != 0) return;
    const uint32_t t0 = m.u32(dyn + 16);
    if (m.u8(t0 + 583) != 3) return;
    int32_t n = m.s16(t0 + 308) + 1;
    if (n >= 13) n = 12;
    m.w16(0x00620ca0u, static_cast<uint32_t>(n));
    m.w32(0x00844068u, 0);
    m.w32(0x00844098u, 0);
    for (int32_t i = 1; i < n; ++i) {
        const uint32_t a = t0 + 416 + 4 * static_cast<uint32_t>(i - 1);
        const uint32_t f2 = m.f(a - 96), f0a = m.f(a);
        uint32_t f1 = Mul(f2, kSixty);
        uint32_t f0 = Div(f0a, kG);
        m.w32(0x00844098u + 4 * static_cast<uint32_t>(i), f2);
        f1 = Div(f1, kTwoPi);
        f0 = Mul(f0, f1);
        f0 = Div(f0, 0x44330cccu);
        f0 = Mul(f0, 0x3f3c49bau);
        m.w32(0x00844068u + 4 * static_cast<uint32_t>(i), f0);
    }
    m.w32(0x00620cacu, 1);
}

// 0x003683c8(dyn)
void KindThreeSetup(M& m, uint32_t dyn) {
    if (!GearKind3(m, m.u32(dyn + 16) + 0x234)) return;
    m.w32(dyn + 0x78c, kOne);
    m.w8(dyn + 0x791, 0);
    m.w32(dyn + 0x788, 0);
    m.w8(dyn + 0x790, 0);
    PowerTable(m, dyn);
}

// 0x0036bee0(dyn, gear): rev limit, scaled by dyn[+0x83] / 128 when the mode word dyn+0x568 is 1 (0x003f1e30)
uint32_t RevLimit(M& m, uint32_t dyn) {
    uint32_t rpm = m.u16(m.u32(dyn + 16) + 610);
    if ((m.u32(dyn + 1384) & 0xffff0000u) == 0x10000u) rpm = (rpm * m.u8(dyn + 131)) >> 7;
    return rpm;
}

// 0x0036bf68(v, dyn): gear for a road speed
uint32_t GearForSpeed(M& m, uint32_t v, uint32_t dyn) {
    if (Lt(v, kZero)) return 0;
    const uint32_t p = m.u32(dyn + 16), d = p + 564;
    if (GearKind3(m, d) || GearKind1(m, d)) return 1;
    uint32_t n = m.u8(d + 2);
    if (!(1 < static_cast<int32_t>(n))) return n;
    uint32_t s2 = p + 672;
    for (uint32_t g = 1; static_cast<int32_t>(g) < static_cast<int32_t>(m.u8(d + 2)); ++g) {
        const int32_t margin = g == 1 ? 2000 : 500;
        const int32_t rpm = static_cast<int32_t>(RevLimit(m, dyn));
        uint32_t f = Mul(I2F(rpm - margin), kRpm);
        f = Div(f, m.f(s2));
        if (Lt(v, f)) return g;
        s2 += 4;
    }
    return m.u8(d + 2);
}

// 0x00363868(v, dyn): rolling start at speed v (m/s)
void RollingStart(M& m, uint32_t v0, uint32_t dyn) {
    const uint32_t p = m.u32(dyn + 16), s0 = dyn + 260, d = p + 564;
    uint32_t v = v0;
    if (Lt(m.f(p + 4056), v)) v = m.f(p + 4056);
    m.w32(s0 + 1404, 0);
    for (uint32_t i = 0; i < 3; ++i) m.w32(dyn + 1608 + 4 * i, Mul(m.f(dyn + 272 + 4 * i), v));
    SetSpeedRefs(m, v, dyn);
    SetGear(m, dyn, GearForSpeed(m, v, dyn));
    const uint32_t wAddr = s0 + 1276, rAddr = s0 + 1304;
    m.w32(rAddr, kOne);
    m.w32(wAddr, Mul(v, m.f(p + 668 + 4 * m.u8(s0 + 1312))));
    if (GearKind1(m, d)) {   // 0x003f1fb0 on guest memory
        const uint32_t w0 = m.f(wAddr);
        const uint32_t lim = Mul(U8F(m.u16(d + 0x30)), kRpm);
        if (Lt(w0, lim)) {
            m.w32(rAddr, kOne);
        } else {
            const uint32_t r = Div(lim, w0);
            m.w32(rAddr, r);
            const uint32_t floor = m.f(d + 0x40 + 4 * m.u8(d + 2));
            if (Lt(r, floor)) m.w32(rAddr, floor);
            m.w32(wAddr, Mul(m.f(rAddr), w0));
        }
    }
    {
        const uint32_t lo = Mul(U8F(m.u16(p + 514)), kRpm);
        const uint32_t w = m.f(wAddr);
        if (Lt(w, lo)) {
            m.w32(wAddr, lo);
        } else {
            const uint32_t hi = Mul(U8F(m.u16(p + 512)), kRpm);
            if (Lt(hi, w)) m.w32(wAddr, hi);
        }
    }
    const int32_t rpm = F2I(Div(Mul(m.f(wAddr), kSixty), kTwoPi));
    m.w16(s0 + 1274, static_cast<uint32_t>(rpm));
    if (!Eq(m.f(p + 560), kZero)) {
        m.w16(s0 + 1268, static_cast<uint32_t>(rpm));
        if (Lt(kZero, m.f(p + 540))) m.w16(s0 + 1270, static_cast<uint32_t>(rpm));
        uint32_t tmp[2];
        const int16_t r = m.s16(s0 + 1274);
        const uint32_t f = ShapeSumLimited(m, p + 308, r, r, tmp);
        m.w32(s0 + 1288, f);
        m.w32(s0 + 1264, kOne);
        m.w16(s0 + 1272, m.u16(s0 + 1274));
        m.w32(s0 + 1284, kZero);
        m.w32(s0 + 1280, kOne);
        m.w8(s0 + 1543, 0);
    }
    if (m.u8(dyn + 20 + 0x1e) == 0) {   // 0x00463b98
        m.w32(s0 + 1172, kOne);
        m.w32(s0 + 1160, kOne);
    }
    m.w8(s0 + 1314, 1);
    m.w32(s0 + 1300, kOne);
    m.w32(s0 + 1340, v);
    m.w32(s0 + 1344, 0);
    const uint32_t e = SpecEntry(m, p);
    for (uint32_t i = 0; static_cast<int32_t>(i) < static_cast<int32_t>(m.u8(e + 1)); ++i) {
        m.w32(dyn + 356 + 236 * i + 32, v);
        m.w32(dyn + 356 + 236 * i + 40, v);
    }
    for (uint32_t i = 0; i < 2; ++i) {
        uint32_t f = m.f(p + 716 + 4 * i);
        if (m.u8(d + 1) != 0) f = m.f(p + 572 + 144 + 4 * m.u8(d + 3));
        m.w32(dyn + 272 + 1312 + 4 * i, Mul(f, v));
    }
}

// 0x00395760(query, rec): ground probe below rec{x, y, -z} (from y + 5) through the course runway
// (*(query+4))+0xdc (0x003e5a30 = course::RaycastDown); copies the hit into rec (0x003956f8), rec+48 = miss.
void GroundProbe(M& m, uint32_t query, uint32_t rec) {
    const uint32_t point[3] = {m.u32(rec), Add(m.f(rec + 4), 0x40a00000u), m.u32(rec + 8)};
    const uint32_t rnw = m.u32(m.u32(query + 4) + 0xdc);
    course::Runway r;
    course::HitRecord hit{};
    bool ok = r.Attach(m.p(rnw), 0x02000000u - rnw) && course::RaycastDown(r, &hit, point);
    if (!ok) {
        m.w8(rec + 48, 1);
        return;
    }
    m.w8(rec + 48, 0);
    m.w32(rec + 16, hit.w[1]);
    m.w32(rec + 28, hit.w[7]);
    m.w32(rec + 32, hit.w[8]);
    m.w32(rec + 36, hit.w[9]);
    m.w32(rec + 40, hit.w[10]);
    m.w32(rec + 12, hit.w[11]);
    m.w8(rec + 50, 0);
    m.w8(rec + 49, hit.w[3]);
    m.w8(rec + 51, hit.w[4]);
    m.w32(rec + 20, hit.w[5]);
    m.w32(rec + 24, hit.w[6]);
}

// 0x003f4e40(rec): surface class (attribute bit 1 remaps 0/7 -> 20, 1/10/11/12 -> 21, 9 -> 22)
uint32_t SurfaceClass(M& m, uint32_t rec) {
    const uint8_t s = m.u8(rec + 49);
    if ((m.u8(rec + 51) & 2) == 0) return s;
    switch (s) {
    case 0: case 7: return 20;
    case 1: case 10: case 11: case 12: return 21;
    case 9: return 22;
    default: return s;
    }
}

// 0x003f7ca8(v, phys, wheel): steering angle of a wheel for the input v (+ toe phys[+0x1008])
uint32_t WheelSteer(M& m, uint32_t v, uint32_t p, int32_t i) {
    const uint32_t e = SpecEntry(m, p);
    const int32_t n = m.u8(e + 1);
    const uint32_t side = m.u8(e + 28 + static_cast<uint32_t>(i));
    uint32_t f1 = kZero;
    const bool front = i < n && m.s8(e + 60 + static_cast<uint32_t>(i)) > 0;
    if (front) {
        f1 = v;
        if (side < 2) {
            const uint32_t k = Le(kZero, v) ? side : 1 - side;
            f1 = Mul(f1, m.f(p + 268 + 4 * k));
        }
    } else {
        const bool rear = i < n && m.s8(e + 60 + static_cast<uint32_t>(i)) < 0;
        if (rear && m.u8(p + 4304) == 1) {
            f1 = Mul(Neg(v), m.f(p + 4300));
            if (side < 2) {
                const uint32_t k = Le(kZero, v) ? side : 1 - side;
                f1 = Mul(f1, m.f(p + 268 + 4 * k));
            }
        }
    }
    const uint32_t k = i < static_cast<int32_t>(m.u8(e + 1)) ? m.u8(e + 20 + static_cast<uint32_t>(i)) : 0;
    const uint32_t toe = m.f(p + 4104 + 4 * k);
    if (side == 0) f1 = Sub(f1, toe);
    else if (side == 1) f1 = Add(f1, toe);
    return f1;
}

// 0x0036a578(x, y, phys, wheel): camber of a wheel (static + roll term y + steer term x)
uint32_t WheelCamber(M& m, uint32_t x, uint32_t y, uint32_t p, int32_t i) {
    const uint32_t e = SpecEntry(m, p);
    const int32_t n = m.u8(e + 1);
    const uint32_t k = i < n ? m.u8(e + 20 + static_cast<uint32_t>(i)) : 0;
    const uint32_t b = p + 4064 + 4 * k;
    uint32_t f1 = Add(m.f(b + 4), Mul(m.f(b + 12), y));
    if (!(i < n && m.s8(e + 60 + static_cast<uint32_t>(i)) > 0)) return f1;
    const uint32_t c = m.f(p + 4100);
    if (Eq(c, kZero)) return f1;
    uint32_t f12 = Mul(x, c);
    if (m.u8(e + 36 + static_cast<uint32_t>(i)) != 127) {
        if (Le(kZero, f12)) {
            if (i != 0) f12 = Neg(Mul(m.f(p + 272), f12));
            else f12 = Mul(f12, m.f(p + 268));
        } else {
            if (i != 0) f12 = Neg(Mul(m.f(p + 268), f12));
            else f12 = Mul(f12, m.f(p + 272));
        }
    }
    return Add(f1, f12);
}

// 0x0036a690(x, y, phys, wheel): lateral wheel position (half track, shortened by the camber arm)
uint32_t WheelTrack(M& m, uint32_t y, uint32_t p, int32_t i) {
    const uint32_t e = SpecEntry(m, p);
    const uint8_t side = m.u8(e + 28 + static_cast<uint32_t>(i));
    if (side == 2) return kZero;
    const uint32_t k = m.u8(e + 44 + static_cast<uint32_t>(i));
    const uint32_t arm = m.f(p + 4092 + 4 * k);
    uint32_t t = m.f(p + 40 + 4 * k);
    if (!Eq(arm, kZero)) {
        const uint32_t c = LibmCos(LibmAtan2(y, arm));
        t = Sub(t, Mul(Sub(kOne, c), arm));
    }
    if (m.u8(e + 28 + static_cast<uint32_t>(i)) == 0) t = Neg(t);
    return t;
}

// 0x003630c0(pose, dyn, a1): place the car on the course: position / yaw, ground probes per wheel, wheel angles,
// chassis attitude (0x0035d350), conductor virtuals 0x180 / 0x108 through the host. `G` = its frame.
void RaceCarPlace(M& m, const uint32_t pose[4], uint32_t dyn, uint32_t a1, uint32_t G, RaceHost& host) {
    const uint32_t x = pose[0], z = pose[1], y = pose[2], yaw = pose[3];
    const uint32_t s2 = dyn + 260, p = m.u32(dyn + 16);
    m.w32(G + 68, z);
    m.w32(G + 72, y);
    m.w32(G + 64, x);
    m.w32(G + 12, a1);
    m.w32(G + 0, x);
    m.w32(G + 4, y);
    m.w32(G + 8, Neg(z));
    GroundProbe(m, m.u32(dyn + 8), G);
    m.w32(s2 + 0, x);
    m.w32(s2 + 1192, m.u32(G + 12));
    m.w32(s2 + 4, z);
    const uint32_t ground = m.f(G + 16);
    m.w32(s2 + 1384, 0);
    m.w32(s2 + 1388, 0);
    const uint32_t e0 = m.f(s2 + 1384);
    m.w32(s2 + 1392, yaw);
    m.w32(s2 + 8, Add(ground, m.f(p + 60)));
    DynEulerToRows(m.p(dyn + 272), m.p(dyn + 284), m.p(dyn + 296), e0, e0, yaw);
    m.w32(G + 72, ground);
    const uint32_t e = SpecEntry(m, p);
    PhysWheelMountOffsets(m.p(dyn), m.p(p), m.p(e));
    int32_t contacts = 0, flagged = 0;   // s8, s7
    for (uint32_t i = 0; static_cast<int32_t>(i) < static_cast<int32_t>(m.u8(e + 1)); ++i) {
        const uint32_t w = dyn + 356 + 236 * i, rec = dyn + 1976 + 52 * i;
        const uint32_t px = Add(m.f(s2), m.f(w + 12));
        const uint32_t pz = Add(m.f(s2 + 4), m.f(w + 16));
        const uint32_t py = Add(m.f(s2 + 8), m.f(w + 20));
        m.w32(G + 64, px);
        m.w32(G + 68, pz);
        m.w32(G + 72, py);
        m.w32(rec + 4, py);
        m.w32(rec + 8, Neg(pz));
        m.w32(rec + 0, px);
        m.w32(rec + 12, m.u32(s2 + 1192));
        GroundProbe(m, m.u32(dyn + 8), rec);
        if (m.u8(rec + 48) == 0) {
            m.w32(w + 140, m.f(rec + 16));
            m.w8(w + 137, SurfaceClass(m, rec));
            m.w8(w + 138, m.u8(rec + 50));
            m.w8(w + 139, m.u8(rec + 51));
            flagged += m.u8(rec + 51) & 1;
            if (m.u32(0x00622430u + 4 * m.u8(rec + 49)) != 0) ++contacts;   // 0x003f4ea0
        } else {
            m.w8(w + 137, 0);
            m.w8(w + 138, 0);
            m.w8(w + 139, 0);
            m.w32(w + 140, Add(ground, m.f(w + 20)));
        }
    }
    m.w8(s2 + 1201, m.u8(s2 + 1201) & 0xef);
    if (flagged != 0) {
        const uint32_t cond = m.u32(dyn + 4);
        const uint32_t ent = m.u32(cond + 0x10140) + 384;
        if (host.Call(m.u32(ent + 4), {cond + static_cast<uint32_t>(static_cast<int32_t>(m.s16(ent)))}, {}, G).v0 != 0)
            m.w8(s2 + 1201, m.u8(s2 + 1201) | 0x10);
    }
    m.w8(s2 + 1580, static_cast<uint32_t>(contacts));
    m.w8(s2 + 1581, static_cast<uint32_t>(flagged));
    for (uint32_t i = 0; static_cast<int32_t>(i) < static_cast<int32_t>(m.u8(e + 1)); ++i) {
        const uint32_t w = dyn + 356 + 236 * i;
        const uint32_t k = static_cast<int32_t>(i) < static_cast<int32_t>(m.u8(e + 1)) ? m.u8(e + 20 + i) : 0;
        uint32_t f1 = Div(m.f(p + 4160 + 4 * k), U8F(m.u8(e + 4 + k)));
        m.w8(w + 179, 0);
        f1 = Add(f1, m.f(p + 20 + 88 * k + 816));
        m.w32(w + 76, f1);
        m.w32(w + 72, f1);
        m.w32(w + 148, m.f(p + 8 + 88 * k + 784));
        const uint32_t st = WheelSteer(m, kZero, p, static_cast<int32_t>(i));
        m.w32(w + 28, kZero);
        m.w32(w + 0, st);
        m.w32(w + 24, kZero);
        if (m.u32(0x00845bf0u) == 2) {   // 0x003f7c80
            m.w32(w + 24, kZero);
            m.w32(w + 28, m.f(w + 0));
        }
        m.w32(w + 4, WheelCamber(m, kZero, kZero, p, static_cast<int32_t>(i)));
        m.w32(w + 8, WheelTrack(m, kZero, p, static_cast<int32_t>(i)));
    }
    PhysChassisAttitude(m.p(dyn), m.p(p), m.p(e));
    m.w32(s2 + 1384, m.f(s2 + 1396));
    m.w32(s2 + 1388, m.f(s2 + 1400));
    const uint32_t pitch = Add(m.f(s2 + 1384), LibmAtan2(Sub(m.f(p + 64), m.f(p + 68)), m.f(p + 24)));
    m.w32(s2 + 1384, pitch);
    DynEulerToRows(m.p(s2 + 12), m.p(s2 + 24), m.p(s2 + 36), pitch, m.f(s2 + 1388), m.f(s2 + 1392));
    m.w32(s2 + 8, Add(m.f(s2 + 56), Mul(m.f(s2 + 44), m.f(p + 60))));
    PhysWheelMountOffsets(m.p(dyn), m.p(p), m.p(e));
    const uint32_t cond = m.u32(dyn + 4);
    if (m.u8(cond + 0xcbde) == 2) {
        m.w32(s2 + 1188, 0);
    } else {
        const uint32_t ent = m.u32(cond + 0x10140) + 264;
        m.w32(s2 + 1188, host.Call(m.u32(ent + 4), {cond + static_cast<uint32_t>(static_cast<int32_t>(m.s16(ent))), dyn}, {}, G).f0);
    }
    m.w32(s2 + 1576, m.u32(s2 + 1192));
    m.w32(s2 + 1572, m.f(s2 + 56));
    m.w32(s2 + 1564, m.f(s2 + 48));
    m.w32(s2 + 1568, m.f(s2 + 52));
    m.w32(s2 + 1616, 0);
}
} // namespace

void RaceCarPlaceAt(Guest g, const uint32_t pose[4], uint32_t dyn, uint32_t mode, uint32_t frame, RaceHost& host) {
    M m{g.ram};
    RaceCarPlace(m, pose, dyn, mode, frame, host);
}

void RaceCarHistoryReset(Guest g, uint32_t dyn) {
    M m{g.ram};
    HistoryReset(m, dyn);
}

// 0x00363560
void RaceCarReset(Guest g, uint32_t dyn) {
    M m{g.ram};
    const uint32_t s0 = dyn + 260;
    const uint32_t spec = m.u32(dyn + 0x10);
    const uint32_t e = SpecEntry(m, spec);
    for (uint32_t i = 0; i < m.u8(e + 1); ++i) {
        const uint32_t w = dyn + 356 + 236 * i;
        m.w32(w + 48, 0);
        m.w32(w + 96, 0);
        m.w32(w + 108, 0);
        m.w32(w + 104, 0);
        m.w32(w + 112, 0);
        m.w32(w + 116, 0);
        m.w32(w + 40, 0);
        m.w32(w + 44, 0);
        m.w32(w + 32, 0);
        m.w8(w + 70, 0);
        m.w32(w + 60, kOne);
        m.w32(dyn + 1332 + 4 * i, 0);
    }
    for (uint32_t i = 0; i < 2; ++i) {
        m.w8(s0 + 1316 + i, 0);
        if (static_cast<uint8_t>(m.u8(spec + 580 + i) + 253) < 2) m.w8(s0 + 1316 + i, 1);
        m.w32(s0 + 1324 + 4 * i, 0);
    }
    m.w8(s0 + 1315, 0);
    const uint8_t kind = m.u8(spec + 564);
    if (static_cast<uint8_t>(kind + 252) < 3 || kind == 9) m.w8(s0 + 1315, 1);
    m.w32(s0 + 1308, 0);
    m.w32(s0 + 1092, kOne);
    m.w32(s0 + 1152, 0);
    m.w32(s0 + 1128, 0);
    m.w32(s0 + 1176, Neg(m.f(spec + 84)));
    m.w32(s0 + 1404, 0);
    m.w32(s0 + 1180, m.f(spec + 84));
    for (uint32_t o : {1156u, 1184u, 1132u, 1436u, 1440u, 1348u, 1352u, 1356u, 1116u}) m.w32(s0 + o, 0);
    m.w8(s0 + 1120, 0);
    m.w32(s0 + 1160, 0);
    m.w32(s0 + 1172, 0);
    m.w32(s0 + 1164, 0);
    for (uint32_t i = 0; i < m.u8(e + 1); ++i) m.w32(dyn + 456 + 236 * i, 0);
    m.w32(s0 + 1288, 0);
    m.w8(s0 + 1121, 0);
    const uint32_t f20 = m.f(s0 + 1288);
    m.w16(s0 + 1270, 0);
    m.w32(s0 + 1280, f20);
    m.w32(s0 + 1284, f20);
    m.w32(s0 + 1256, f20);
    m.w32(s0 + 1260, f20);
    m.w32(s0 + 1264, f20);
    m.w16(s0 + 1268, 0);
    m.w16(s0 + 1272, 0);
    m.w8(s0 + 1543, 0);
    m.w8(s0 + 1313, 0);
    m.w32(dyn + 1740, f20);
    SetSpeedRefs(m, f20, dyn);
    SetGear(m, dyn, 1);
    m.w16(s0 + 1274, 0);
    m.w8(s0 + 1528, 0);
    m.w8(s0 + 1529, 0);
    m.w32(s0 + 1552, f20);
    {   // 0x00353eb8 / 0x00353ea0
        const uint32_t r = m.u32(dyn + 4) + static_cast<uint32_t>(m.u8(dyn + 0x544)) * 0x10 + 0xca58;
        m.w8(r + 3, 0);
        m.w8(r + 2, 0x80);
        m.w8(r + 1, 0);
        m.w8(r, 0);
    }
    m.w16(s0 + 1108, 0);
    m.w16(s0 + 1110, 0);
    m.w16(s0 + 1112, 0);
    m.w16(s0 + 1114, 0);
    m.w8(s0 + 0x633, 0x1e);   // 0x00353ed8
    m.w8(s0 + 1541, 127);
    m.w8(s0 + 1540, 127);
    m.w8(s0 + 1542, 0);
    WheelStateReset(m, dyn);
    m.w32(s0 + 1340, f20);
    const int8_t mode = m.s8(s0 + 1126);
    m.w32(s0 + 1412, f20);
    m.w32(s0 + 1344, f20);
    m.w8(s0 + 1314, 0);
    m.w32(s0 + 1300, f20);
    m.w32(s0 + 1276, f20);
    m.w32(s0 + 1408, f20);
    m.w8(s0 + 1205, 0);
    m.w8(s0 + 1318, 0);
    const uint8_t start = m.u8(s0 + 1090);
    if (mode == 1 || m.u8(s0 + 1127) != 0 || start == 0 || start == 2) m.w8(s0 + 1318, 12);
    m.w32(s0 + 1632, 0);
    m.w16(s0 + 1322, 0);
    m.w8(s0 + 1319, 0);
    m.w8(s0 + 1320, 0);
    m.w8(s0 + 1321, 0);
    for (uint32_t o : {1448u, 1452u, 1360u, 1364u, 1368u, 1420u, 1416u, 1380u, 1468u, 1136u, 1144u, 1140u, 1148u, 1628u})
        m.w32(s0 + o, 0);
    std::memset(m.p(dyn + 0x774), 0, 4);   // 0x0035a638
    std::memset(m.p(dyn + 0x778), 0, 0x10);
}

namespace {

// vtable call on the conductor: entry at vt + off = {s16 this-adjust, u32 function}
HostResult CondVirtual(M& m, RaceHost& host, uint32_t cond, uint32_t off, std::initializer_list<uint64_t> extra,
                       uint32_t frame) {
    const uint32_t e = m.u32(cond + 0x10140) + off;
    const uint32_t self = cond + static_cast<uint32_t>(static_cast<int32_t>(m.s16(e)));
    const uint32_t fn = m.u32(e + 4);
    if (extra.size() == 0) return host.Call(fn, {self}, {}, frame);
    return host.Call(fn, {self, *extra.begin()}, {}, frame);
}

inline uint64_t S(uint32_t v) { return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v))); }

} // namespace

// 0x00363b10
uint32_t RaceCarSetup(Guest g, const RaceCarArgs& a, RaceHost& host) {
    M m{g.ram};
    const uint32_t F = a.sp - 0x100;   // the original's frame
    const uint32_t dyn = a.dyn, cprm = a.cprm, s1 = dyn + 260;
    m.w32(F + 0, a.a2);
    int32_t lapOffset = static_cast<int32_t>(m.u32(a.sp + 0));
    const uint32_t cond = m.u32(dyn + 4);
    m.w32(F + 80, cprm);
    m.w32(F + 104, cond);
    for (int i = 0; i < 4; ++i) m.w32(F + 4 + 4 * static_cast<uint32_t>(i), a.pose[i]);
    m.w32(F + 84, a.t0);
    m.w32(F + 88, a.index);
    m.w32(F + 92, a.start);
    m.w32(F + 112, 0);
    const uint32_t phys = m.u32(dyn + 16);
    m.w32(F + 100, phys);
    const uint32_t list = m.u32(dyn + 0);
    m.w32(F + 108, list);
    if (host.Call(0x0034c3e0u, {cond}, {}, F).v0 != 0 && lapOffset > 0) {
        m.w32(F + 112, 1);
        const int32_t r = static_cast<int32_t>(host.Call(0x0034c3e0u, {cond}, {}, F).v0);
        m.w32(F + 112, lapOffset < r ? 1u : 2u);
    }
    const uint32_t opt = m.u32(a.sp + 16);
    if (opt == 0) {   // 0x003433e8
        std::memset(m.p(dyn + 0x6dc), 0, 0x20);
        m.w8(dyn + 0x6dc + 0x14, 1);
    } else {          // 0x0035dca8
        std::memmove(m.p(dyn + 0x6dc), m.p(opt), 0x20);
        m.w32(dyn + 0x6d8, 0);
    }
    const uint32_t idx4 = a.index * 4;
    m.w32(F + 116, idx4);
    m.w32(dyn + 8, m.u32(list + 128));
    const uint32_t entry = m.u32(m.u32(m.u32(list + 96) + 8) + idx4);
    m.w32(dyn + 12, m.u32(entry + 0x343c));
    {
        const int32_t k = static_cast<int32_t>(m.u32(entry + 0x344c));
        uint32_t v = 1;
        if (k == 1) v = 2;
        else if (k == 2) v = 3;
        m.w8(dyn + 0x547, v);   // 0x003487f0
    }
    m.w8(s1 + 1089, a.t1);
    m.w8(s1 + 1088, a.index);
    m.w8(s1 + 0x466, a.mode);   // 0x00362e00
    m.w8(s1 + 0x467, 0);
    const uint32_t s5flag = m.u32(entry + 0x3458);
    uint32_t abs = m.u32(entry + 0x3450), tcs = m.u32(entry + 0x3454);   // s2, s0
    if (RaceKindClass(m, cond) != 0) abs = tcs = 0;
    if (abs == 0) AssistsOff(m, cprm);
    if (tcs == 0) TcsOff(m, cprm);
    if (AssistsNone(m, cprm)) abs = 0;
    if (TcsNone(m, cprm)) tcs = 0;
    const uint32_t flags = s1 + 1253;
    m.w8(flags, 0);
    const uint8_t mode = m.u8(s1 + 1126);
    if (mode < 2 || static_cast<int8_t>(mode) == 3) {
        if (tcs) m.w8(flags, 1);
        if (abs) m.w8(flags, m.u8(flags) | 4);
        const uint8_t o1 = m.u8(0x00620e09u);
        if ((o1 == 1 && tcs) || (o1 == 2 && abs) || o1 == 3) m.w8(flags, m.u8(flags) | 2);
        if (s5flag) m.w8(flags, m.u8(flags) | 8);
        const uint8_t o2 = m.u8(0x00620e0bu);
        if ((o2 == 1 && abs) || o2 == 2) m.w8(flags, m.u8(flags) | 0x10);
    }
    // tyre switch around the physics initialisation for race kind class 2
    const uint32_t t = m.u8(cprm + 0x1ff);
    const uint8_t old1f5 = m.u8(cprm + 0x1f5);
    m.w32(F + 120, old1f5);
    const uint32_t s5 = cprm + 4 + t * 0xa8 + 629, s6 = cprm + 4 + (t + 3) * 0xa8 + 629;
    const uint8_t b5 = m.u8(s5), b6 = m.u8(s6);
    m.w32(F + 32, b5);
    m.w32(F + 36, b6);
    if (RaceKindClass(m, cond) == 2) {
        m.w8(cprm + 0x1f5, t);
        m.w8(s5, m.u8(cprm + 4 + t * 0xa8 + 639));
        m.w8(s6, m.u8(cprm + 4 + (t + 3) * 0xa8 + 639));
    }
    PhysInit(g, phys, cprm, m.s8(s1 + 1126), 0, cond + 0xf818, opt);
    const uint32_t result = 0;
    m.w32(F + 96, result);
    if (RaceKindClass(m, cond) == 2) {
        m.w8(cprm + 0x1f5, m.u32(F + 120));
        m.w8(s5, m.u32(F + 32));
        m.w8(s6, m.u32(F + 36));
    }
    {
        const uint32_t i = m.u8(s1 + 1088);
        m.w32(cond + 0x10024 + 4 * i, cond + i * 212 + 0xfb2c);
    }
    const uint32_t ai = dyn + 20;
    host.Call(0x00469440u, {dyn}, {}, F);
    host.Call(0x00466c20u, {ai, m.u8(phys + 49), RaceKind(m, cond)}, {}, F);
    if (CondVirtual(m, host, cond, 0x1a0, {}, F).v0 != 0) host.Call(0x00469468u, {cond}, {}, F);
    if (m.s8(s1 + 1126) == 2) host.Call(0x00467148u, {ai, m.u8(phys + 49)}, {}, F);
    host.Call(0x004673d8u, {ai, phys}, {}, F);
    int32_t laps = 0;   // s5
    {   // 0x00362e10
        const int8_t md = m.s8(s1 + 0x466);
        if (md == 2) m.w8(s1 + 0x442, 0);
        else if ((md >= 0 && md < 3) || md == 4) m.w8(s1 + 0x442, m.u32(F + 84));
    }
    m.w8(s1 + 1201, 0);
    m.w8(s1 + 1474, 0);
    m.w8(s1 + 1615, 0xff);
    m.w8(s1 + 1473, 0);
    m.w16(s1 + 1208, 0);
    m.w8(s1 + 1614, 0xff);
    m.w16(s1 + 1612, 0);
    m.w8(s1 + 1580, 0);
    m.w8(s1 + 1581, 0);
    {
        const int32_t len = F2I(host.Call(0x0034c230u, {m.u32(dyn + 4)}, {}, F).f0);
        if (lapOffset > 0) {
            laps = 1;
            while (!(lapOffset < len)) {
                lapOffset -= len;
                ++laps;
            }
        } else if (lapOffset < 0) {
            while (!(-len < lapOffset)) lapOffset += len;
        }
    }
    bool skipLap = false;   // s0
    int64_t grid = -1;      // s8
    if (m.u8(cond + 0xcbde) != 2) {
        const uint32_t obj = m.u32(list + 128);
        const HostResult p = host.Call(0x003952c0u, {obj, S(m.u32(entry + 0x3444))}, {}, F);
        const uint32_t x = static_cast<uint32_t>(p.v0), z = Neg(static_cast<uint32_t>(p.v0hi));
        grid = static_cast<int64_t>(host.Call(0x0046b108u, {cond + 0xda50}, {x, z, kZero}, F).v0);
    }
    uint32_t s7;
    const uint32_t start = m.u32(F + 92);
    if (start - 1 < 5) {
        const int64_t t3 = m.u8(cond + 0xcbde) == 1 ? grid : -1;
        const int64_t r = static_cast<int64_t>(host.Call(0x0034c5e0u,
            {cond, F + 0, F + 4, F + 8, F + 12, F + 16, S(static_cast<uint32_t>(lapOffset)), static_cast<uint64_t>(t3)}, {}, F).v0);
        s7 = static_cast<uint32_t>(-6);
        if (r == 0) {
            m.w32(F + 92, 0);
        } else {
            if (r < 0) skipLap = true;
            s7 = m.u32(F + 92) - 6;
        }
    } else {
        s7 = start - 6;
        if (s7 < 2) {
            host.Call(0x0046bec0u, {cond + 0xda50, S(m.u32(F + 88)), F + 48, F + 64, F + 0}, {}, F);
            m.w32(F + 4, m.u32(F + 48));
            m.w32(F + 8, m.u32(F + 52));
            m.w32(F + 12, m.u32(F + 56));
            m.w32(F + 16, m.u32(F + 72));
        }
    }
    {
        const uint32_t k = m.u32(F + 92);
        if (k == 0 || k == 8) {
            const uint32_t f20 = m.f(phys);
            const uint32_t s = LibmSin(m.f(F + 16));
            m.w32(F + 4, Add(m.f(F + 4), Mul(f20, s)));
            const uint32_t c = LibmCos(m.f(F + 16));
            m.w32(F + 8, Sub(m.f(F + 8), Mul(f20, c)));
        }
        m.w8(s1 + 1627, 0);
        const uint32_t lapFlag = m.u32(F + 112);
        if (lapFlag != 0) m.w8(s1 + 1627, m.u32(F + 92) == 2 ? 1 : lapFlag);
    }
    {
        const uint32_t pose[4] = {m.f(F + 4), m.f(F + 8), m.f(F + 12), m.f(F + 16)};
        RaceCarPlace(m, pose, dyn, m.u32(F + 0), F - 208, host);
    }
    HistoryReset(m, dyn);
    RaceCarReset(g, dyn);
    {   // 0x00362fa8
        const uint32_t e = SpecEntry(m, m.u32(dyn + 0x10));
        for (uint32_t w = 0; static_cast<int32_t>(w) < static_cast<int32_t>(m.u8(e + 1)); ++w) WheelGrip(m, dyn, w);
    }
    m.w8(dyn + 0x5ba, 0);   // 0x00363528
    m.w8(dyn + 0x5b7, 0);
    m.w16(s1 + 0x60e, 0);   // 0x0035fc48(s1, 0)
    m.w8(s1 + 1582, 0);
    m.w8(s1 + 1475, 0);
    m.w8(s1 + 1583, 0);
    m.w8(s1 + 1584, 0);
    m.w8(s1 + 1585, 0);
    FuelSetup(m, dyn, cond + 0xf818);
    if (Lt(kZero, m.f(phys + 4308))) m.w32(s1 + 1248, m.f(phys + 4312));
    else m.w32(s1 + 1248, kZero);
    m.w8(s1 + 1252, 0);
    m.w32(s1 + 1244, 0);
    m.w8(dyn + 0x6c4, 0);   // 0x003f3360
    if (m.u8(phys + 0x32) == 3) {   // 0x00355840
        m.w32(dyn + 0x78c, 0);
        m.w32(dyn + 0x788, 0);
    }
    if (m.u8(phys + 0x234) == 7) {   // 0x00355dc8 / 0x00355d68
        m.w32(dyn + 0x788, Mul(kOne, m.f(0x008438dcu)));
        m.w8(dyn + 0x78d, 0);
        m.w8(dyn + 0x78c, 0);
    }
    if (m.u8(phys + 0x32) == 1) m.w8(dyn + 0x788, 0);   // 0x0035d108(dyn, 0)
    DynSetTimeScale(m.p(dyn));   // 0x003658a0
    m.w8(s1 + 1200, 0);
    m.w8(s1 + 1204, 0);
    bool clearLap = skipLap;   // -> L43c
    uint32_t lapCount = 0;     // halfword s1+1196 written at the end (L44c/L440)
    bool done = false;
    if (!skipLap) {
        const int32_t n = static_cast<int32_t>(CondVirtual(m, host, cond, 0x150, {}, F).v0) - 1;
        m.w8(s1 + 1198, static_cast<uint32_t>(n));
        for (int32_t i = 0; i < n; ++i) {
            const uint32_t d = CondVirtual(m, host, cond, 0x158, {S(static_cast<uint32_t>(i))}, F).f0;
            if (Lt(m.f(s1 + 1188), d)) {
                m.w8(s1 + 1198, static_cast<uint32_t>(i));
                break;
            }
        }
        if (m.u32(F + 92) == 6) {
            const uint32_t h = Mul(host.Call(0x0034c230u, {m.u32(dyn + 4)}, {}, F).f0, kHalf);
            if (Lt(h, m.f(s1 + 1188))) {
                m.w8(s1 + 1200, 1);
                clearLap = true;
            } else {
                m.w8(s1 + 1198, 0);
                m.w16(s1 + 1196, 0);
                done = true;
            }
        } else if (laps > 0) {
            m.w16(s1 + 1196, static_cast<uint32_t>(laps));
            done = true;
        } else if (static_cast<int32_t>(m.u8(s1 + 1198)) != n) {
            lapCount = 1;
        } else {
            bool zeroAndOne = false;
            if (host.Call(0x0034c470u, {cond}, {}, F).v0 != 0) {
                const uint32_t d = CondVirtual(m, host, cond, 0x138, {}, F).f0;
                if (Lt(m.f(s1 + 1188), d)) zeroAndOne = true;
            }
            if (zeroAndOne) {
                m.w8(s1 + 1198, 0);
                lapCount = 1;
            } else {
                const uint32_t h = Mul(host.Call(0x0034c230u, {cond}, {}, F).f0, kHalf);
                if (Lt(m.f(s1 + 1188), h)) {
                    m.w8(s1 + 1198, 0);
                    lapCount = 1;
                } else {
                    clearLap = true;
                }
            }
        }
    }
    if (!done) {
        if (clearLap) {
            m.w8(s1 + 1198, 0);
            m.w16(s1 + 1196, 0);
        } else {
            m.w16(s1 + 1196, lapCount);
        }
    }
    m.w32(s1 + 1556, 0);
    int64_t ai_mode = -1;   // s0
    const uint32_t s4 = m.u32(F + 92) - 2;
    m.w32(dyn + 0x71c, 359999999);   // 0x0035e3b8
    m.w8(s1 + 1212, 0);
    m.w16(s1 + 1210, 0);
    m.w8(s1 + 1202, 0);
    m.w8(s1 + 1586, 0);
    m.w8(s1 + 1530, 0);
    m.w8(s1 + 1531, 0);
    m.w8(s1 + 1207, static_cast<uint32_t>(host.Call(0x0034c760u, {cond, S(m.u32(F + 88))}, {}, F).v0));
    m.w8(s1 + 1199, m.u32(F + 88) + 1);
    if (s4 < 4) {
        ai_mode = 6;
    } else if (m.u32(F + 92) == 8) {
        ai_mode = -1;
    } else if (m.u8(cond + 0xcbde) == 1) {
        ai_mode = grid;
    } else if (m.s8(s1 + 1126) == 0) {
        ai_mode = 7;
    } else if (host.Call(0x00362df8u, {m.u32(F + 108)}, {}, F).v0 != 0) {
        const uint32_t e2 = m.u32(m.u32(m.u32(list + 96) + 8) + idx4);
        const int32_t sel = static_cast<int32_t>(m.u32(e2 + 0x3444)) % 6;
        const uint32_t obj = m.u32(list + 128);
        const HostResult p0 = host.Call(0x003952c0u, {obj, 0}, {}, F);
        uint32_t f21 = static_cast<uint32_t>(p0.v0), f23 = static_cast<uint32_t>(p0.v0hi);
        const HostResult p1 = host.Call(0x003952c0u, {obj, 1}, {}, F);
        f23 = Sub(f23, static_cast<uint32_t>(p1.v0hi));
        f21 = Sub(f21, static_cast<uint32_t>(p1.v0));
        const uint32_t ang = host.Call(0x00395228u, {obj, 0}, {}, F).f0;
        f23 = Neg(f23);
        const uint32_t f20 = Neg(LibmSin(ang));
        const uint32_t cs = LibmCos(ang);
        f21 = Mul(f21, cs);
        const uint32_t f20b = Mul(f20, f23);
        f21 = Sub(f21, f20b);
        ai_mode = static_cast<int32_t>(m.u32(0x00620ad8u + 4 * static_cast<uint32_t>(sel)));
        if (!Lt(f21, kZero)) {
            if (ai_mode == 2) ai_mode = 1;
            else if (ai_mode == 1) ai_mode = 2;
        }
    }
    host.Call(0x003f1bd8u, {m.u32(dyn + 4), 2, S(m.u32(F + 88)), 0}, {}, F);
    host.Call(0x004639e0u, {ai, static_cast<uint64_t>(ai_mode)}, {}, F);
    host.Call(0x00469e58u, {ai}, {}, F);
    if (s7 < 2) {
        host.Call(0x00345400u, {dyn}, {}, F);
        m.w16(s1 + 1210, 120);
    }
    m.w16(s1 + 1424, 0);
    if (s4 < 3 || m.u32(F + 92) == 8) {
        host.Call(0x003452f0u, {dyn}, {}, F);
        m.w8(s1 + 1318, 12);
        if (m.u32(F + 92) == 3) m.w16(s1 + 1424, 180);
        else if (m.u32(F + 92) == 8) m.w16(s1 + 1424, 300);
    }
    uint32_t speed;
    if (m.u32(F + 92) == 4) speed = m.f(ai + 40);
    else speed = Mul(I2F(static_cast<int32_t>(m.u32(a.sp + 8))), kKmh);
    if (!Eq(speed, kZero)) RollingStart(m, speed, dyn);
    host.Call(0x00463ae0u, {dyn, m.u32(F + 92) == 0 ? 1u : 0u}, {}, F);
    m.w32(s1 + 0x648, 0);   // 0x003f9cf0
    m.w32(s1 + 0x644, m.u32(s1 + 0x494));
    WingState(m, dyn);
    if (m.u8(phys + 0x32) == 1) {   // 0x0035c7e0
        m.w8(dyn + 0x78e, 0);
        m.w8(dyn + 0x78a, 0x3c);
        m.w8(dyn + 0x789, 0);
        m.w8(dyn + 0x78b, 0);
        m.w8(dyn + 0x78c, 0);
        m.w8(dyn + 0x78d, 0);
    }
    KindThreeSetup(m, dyn);
    m.w32(s1 + 1592, 0);   // 0x00350eb0: tachometer needle = rpm target
    m.w32(s1 + 1588, I2F(m.s16(s1 + 1274)));
    m.w32(dyn + 0x758, 0);   // 0x00366388
    m.w8(dyn + 0x75e, 0);
    m.w16(dyn + 0x75c, 0);
    return m.u32(F + 96);
}

} // namespace gt4::game::carparams
