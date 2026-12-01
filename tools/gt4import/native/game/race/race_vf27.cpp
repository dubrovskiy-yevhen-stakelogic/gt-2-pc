#include "game/race/race_vf27.h"

#include <cstring>

#include "ee/fpu.h"
#include "game/guest/bytes.h"
#include "game/physics/car_driver.h"
#include "game/physics/dynamics_step.h"
#include "game/physics/race_gaps.h"
#include "game/physics/solver.h"

namespace gt4::game::setup {

namespace {

using namespace gt4::ee;
using gt4::game::physics::CondVirtualIs;

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kFifth = 0x3e4ccccc, kTen = 0x41200000u;
constexpr uint32_t kDegToRad = 0x3c8efa34u;   // 0.01745329
constexpr uint32_t kHundredth = 0x3c23d70au;  // 0.01

uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
uint32_t Sqrt(uint32_t a) { return FpuSqrt(a, nullptr); }
uint32_t ByteF(const GuestRam& g, uint32_t a) { return FpuCvtSW(g.U8(a)); }   // lbu + mtc1 + cvt.s.w

int32_t Count(const GuestRam& g, uint32_t cond) { return static_cast<int32_t>(g.U32(cond + 0xf8a0u)); }
uint32_t Car(uint32_t cond, uint32_t i) { return cond + i * 0x10a0u + 0x6698u; }   // 0x0034c190

void Memset(const GuestRam& g, uint32_t a, uint32_t n) { std::memset(g.At(a), 0, n); }

// 0x0045c170(s, i, a2, car; $f12..$f18): one solver block from the car parameters.
void SolverBlock(const GuestRam& g, uint32_t s, uint32_t i, uint32_t a2, uint32_t car, uint32_t f12, uint32_t f13,
                 uint32_t f14, uint32_t f15, uint32_t f16, uint32_t f17, uint32_t f18) {
    f14 = Mul(f14, kHalf);
    g.SetU32(s + 1100, i);
    g.SetU32(s + 1164, f12);
    g.SetU32(s + 1168, f13);
    g.SetU32(s + 1184, f15);
    g.SetU32(s + 1188, f16);
    g.SetU32(s + 1172, f14);
    g.SetU32(s + 1176, f17);
    const uint32_t scale = g.U32(0x00846638u);   // 0x0045c0d8
    g.SetU32(s + 1160, a2);
    const uint32_t f20 = Mul(f18, scale);
    const uint32_t h = g.U32(s + 1172), w = g.U32(s + 1176), x0 = g.U32(s + 1164);
    const uint32_t f11 = FpuNeg(h);
    const uint32_t f4 = Div(kOne, w);
    const uint32_t r1 = g.U32(s + 1184), r2 = g.U32(s + 1188), f3a = g.U32(s + 1168);
    const uint32_t f9 = Sub(x0, r1), f7 = Sub(r1, h);
    g.SetU32(s + 148, x0);
    const uint32_t f10 = FpuNeg(f3a);
    g.SetU32(s + 280, f11);
    const uint32_t f3 = Sub(r2, f3a);
    g.SetU32(s + 484, h);
    const uint32_t f5 = Div(kOne, f20);
    g.SetU32(s + 216, f9);
    const uint32_t f8 = Sub(h, r2);
    g.SetU32(s + 144, f7);
    const uint32_t f1 = Sub(h, r1);
    g.SetU32(s + 0, f4);
    const uint32_t f2 = Sub(r2, h);
    g.SetU32(s + 420, f10);
    g.SetU32(s + 488, f3);
    g.SetU32(s + 416, f8);
    g.SetU32(s + 76, f1);
    g.SetU32(s + 348, f2);
    g.SetU32(s + 4, f5);
    g.SetU32(s + 1180, f20);
    g.SetU32(s + 8, h);
    g.SetU32(s + 12, f9);
    g.SetU32(s + 80, x0);
    g.SetU32(s + 212, f11);
    g.SetU32(s + 284, f3);
    g.SetU32(s + 352, f10);
    uint32_t mx = 0;
    g.SetU32(s + 1104, car);
    for (uint32_t k = 0; k < 8; ++k) {
        const uint32_t pt = s + 8 + 68 * k, nx = s + 8 + 68 * ((k + 1) & 7), e = s + 44 * k;
        const uint32_t x = g.U32(pt), y = g.U32(pt + 4);
        const uint32_t len = Sqrt(Add(Mul(x, x), Mul(y, y)));
        const uint32_t ny = Div(y, len), nxv = Div(x, len);
        g.SetU32(s + 16 + 68 * k, nxv);
        g.SetU32(s + 20 + 68 * k, ny);
        g.SetU32(s + 40 + 68 * k, 0);
        g.SetU32(s + 52 + 68 * k, 0);
        g.SetU32(e + 580, 0);
        g.SetU32(e + 552, x);
        g.SetU32(e + 556, y);
        g.SetU32(e + 560, g.U32(nx));
        g.SetU32(e + 564, g.U32(nx + 4));
        const uint32_t dx = Sub(g.U32(nx), x), dy = Sub(g.U32(nx + 4), y);
        const uint32_t mdx = FpuNeg(dx);
        const uint32_t el = Sqrt(Add(Mul(dy, dy), Mul(mdx, mdx)));
        const uint32_t ey = Div(mdx, el), ex = Div(dy, el);
        g.SetU32(e + 568, ex);
        g.SetU32(e + 572, ey);
        g.SetU32(e + 576, Sub(Mul(FpuNeg(g.U32(e + 568)), x), Mul(ey, y)));
        const uint32_t r = Add(Mul(x, x), Mul(y, y));
        if (FpuLt(mx, r)) mx = r;
    }
    g.SetU32(s + 904, Sqrt(mx));
    g.SetU32(s + 1072, 1);
    g.SetU32(s + 1260, 0);
    g.SetU32(s + 1004, 0);
    g.SetU32(s + 1248, 0);
    g.SetU32(s + 1252, 0);
    g.SetU32(s + 1256, 0);
}

// 0x0045c438(si, s0, n): pair radii of block si against the n blocks from s0.
void SolverPairRadii(const GuestRam& g, uint32_t si, uint32_t s0, int32_t n) {
    g.SetU32(si + 1192, s0);
    for (int32_t j = 0; j < n; ++j) {
        const uint32_t ju = static_cast<uint32_t>(j);
        const uint32_t f1 = Add(g.U32(si + 904), g.U32(s0 + 1264 * ju + 904));
        g.SetU32(si + 1196 + 4 * ju, f1);
        g.SetU32(si + 1220 + 4 * ju, Mul(f1, f1));
    }
}

// 0x0035e968: angle / distance globals 0x006208b8..0x006208cc from the bytes 0x006221f4..0x006221f9.
void CameraLimits(const GuestRam& g) {
    const uint32_t b = 0x00622110u, o = 0x006208b8u;
    g.SetU32(o + 20, Mul(ByteF(g, b + 233), kDegToRad));
    g.SetU32(o + 8, Mul(ByteF(g, b + 230), kTen));
    g.SetU32(o + 0, Mul(ByteF(g, b + 228), kTen));
    g.SetU32(o + 4, Mul(ByteF(g, b + 229), kTen));
    g.SetU32(o + 12, Mul(ByteF(g, b + 231), kDegToRad));
    g.SetU32(o + 16, Mul(ByteF(g, b + 232), kDegToRad));
}

uint8_t* RamResolve(const void* ctx, uint32_t a, uint32_t length) {
    const GuestRam& g = *static_cast<const GuestRam*>(ctx);
    if ((a >> 28) == 7) return (a & 0x3fffu) + length <= 0x4000u ? g.spr + (a & 0x3fffu) : nullptr;
    const uint32_t p = a & 0x1fffffffu;
    return p < 0x02000000u && length <= 0x02000000u - p ? g.ram + p : nullptr;
}

} // namespace

bool ControllersResetAccepts(const GuestRam& g, uint32_t car) {
    const gt4::game::GuestBytes mem(&g, &RamResolve);
    return gt4::game::CarControllersResetAccepts(mem, car);
}
uint32_t CarGeometryDataFor(const GuestRam& g, uint32_t car) {
    const gt4::game::GuestBytes mem(&g, &RamResolve);
    bool known;
    const uint32_t d = gt4::game::CarGeometryDataOf(mem, car, &known);
    return known && !mem.missing() ? d : 0;
}
bool ControllersReset(const GuestRam& g, uint32_t car, uint32_t v) {
    const gt4::game::GuestBytes mem(&g, &RamResolve);
    return gt4::game::CarControllersReset(mem, car, v);
}

void CondOrderReset(const GuestRam& g, uint32_t cond) {
    for (uint32_t k = 0; k < 6; ++k) g.SetU32(cond + 0xf8b8u - 4 * k, 0xffffffffu);
    for (int32_t i = 0; i < Count(g, cond); ++i) {
        const uint32_t iu = static_cast<uint32_t>(i);
        g.SetU8(Car(cond, iu) + 1459, static_cast<uint8_t>(iu + 1));
        g.SetU32(cond + 0xf8a4u + 4 * iu, iu);
    }
}

void CondClearCC14(const GuestRam& g, uint32_t cond) { Memset(g, cond + 0xcc14u, 144); }
void CondClearCCA4(const GuestRam& g, uint32_t cond) { Memset(g, cond + 0xcca4u, 36); }
void CondClearGaps(const GuestRam& g, uint32_t cond) {
    Memset(g, cond + 0xccc8u, 36);
    Memset(g, cond + 0xccecu, 144);
}

void PairTableClear(const GuestRam& g, uint32_t p) {
    const int32_t n = Count(g, g.U32(p));
    for (int32_t i = 0; i < n; ++i)
        for (int32_t j = 0; j < n; ++j) {
            const uint32_t iu = static_cast<uint32_t>(i), ju = static_cast<uint32_t>(j);
            g.SetU16(p + 4 + 12 * iu + 2 * ju, 0);
            g.SetU8(p + 76 + 6 * iu + ju, 0);
        }
}

void SolverGlobals(const GuestRam& g, uint32_t x) {
    const uint32_t f2 = Mul(x, 0);
    const uint32_t f3 = Mul(x, 0x40e00000u);
    const uint32_t f12 = Mul(x, kFifth);
    g.SetU32(0x00846634u, Add(f2, 0x3d4ccccc));
    g.SetU32(0x00846638u, Sub(kTen, f3));
    g.SetU32(0x0084663cu, Add(f12, kHalf));
    g.SetU32(0x00846630u, Add(f2, kHalf));
}

void SolverInit(const GuestRam& g, uint32_t p, uint32_t cond, uint32_t a2) {
    SolverGlobals(g, 0);
    g.SetU32(p + 8, a2);
    g.SetU32(p + 0, cond);
    g.SetU32(p + 4, g.U32(cond + 0xf8a0u));
    for (int32_t i = 0; i < static_cast<int32_t>(g.U32(p + 4)); ++i) {   // 0x0045b978(p, i)
        const uint32_t iu = static_cast<uint32_t>(i);
        const uint32_t car = Car(g.U32(p), iu), prm = g.U32(car + 0x10);
        const uint32_t p8 = g.U32(prm + 8);
        SolverBlock(g, p + 12 + 0x4f0u * iu, iu, g.U32(p + 8), car, g.U32(prm), g.U32(prm + 4), p8, Mul(p8, kFifth),
                    Mul(p8, kFifth), g.U32(prm + 0x48), g.U32(prm + 0x114));
    }
    // 0x0045bae0(p)
    g.SetU32(p + 4, g.U32(g.U32(p) + 0xf8a0u));
    for (int32_t k = 0; k < static_cast<int32_t>(g.U32(p + 4)); ++k)
        SolverPairRadii(g, p + 12 + 1264 * static_cast<uint32_t>(k), p + 12, static_cast<int32_t>(g.U32(p + 4)));
}

void SolverBlockReset(const GuestRam& g, uint32_t p, uint32_t i) {
    // 0x0045b948(p, i): 0x0045b978(p, i) (the block of car i, as in SolverInit), then 0x0045bae0(p)
    const uint32_t car = Car(g.U32(p), i), prm = g.U32(car + 0x10);
    const uint32_t p8 = g.U32(prm + 8);
    SolverBlock(g, p + 12 + 0x4f0u * i, i, g.U32(p + 8), car, g.U32(prm), g.U32(prm + 4), p8, Mul(p8, kFifth),
                Mul(p8, kFifth), g.U32(prm + 0x48), g.U32(prm + 0x114));
    g.SetU32(p + 4, g.U32(g.U32(p) + 0xf8a0u));
    for (int32_t k = 0; k < static_cast<int32_t>(g.U32(p + 4)); ++k)
        SolverPairRadii(g, p + 12 + 1264 * static_cast<uint32_t>(k), p + 12, static_cast<int32_t>(g.U32(p + 4)));
}

void LapClockReset(const GuestRam& g, uint32_t a) {
    g.SetU32(a + 0, 0xfffffffeu);
    g.SetU32(a + 4, 0x157529ffu);
    g.SetU32(a + 36, 0);
    g.SetU32(a + 8, 0);
    g.SetU32(a + 12, 0);
    g.SetU32(a + 16, 0);
    g.SetU8(a + 20, 0);
}

void CourseCameraGlobals(const GuestRam& g, uint32_t cond) {
    // 0x0035ea08
    {
        const uint32_t b = 0x00622110u;
        const uint32_t f3 = ByteF(g, b + 223), f2 = ByteF(g, b + 220), f1 = ByteF(g, b + 221), f0 = ByteF(g, b + 222);
        for (uint32_t k = 0; k < 3; ++k) {
            g.SetU32(0x00843988u + 4 * k, f2);
            g.SetU32(0x00843994u + 4 * k, f1);
            g.SetU32(0x008439a0u + 4 * k, f0);
            g.SetU32(0x008439acu + 4 * k, f3);
        }
        CameraLimits(g);
    }
    // 0x0035ea90 body
    uint32_t lv = g.U8(cond + 0xcbddu);   // 0x0034c968: 255 -> 0
    if (lv == 255) lv = 0;
    const uint32_t sel = lv < 4 ? (lv >= 2 ? 1u : 0u) : 0u;
    const uint32_t x = 0x0062211cu + 32 * sel;
    const uint32_t a1 = 0x00843928u, v1 = 0x00843958u;
    const struct { uint32_t dst, src; } map[] = {
        {a1 + 0, 224},  {a1 + 4, 225},  {a1 + 8, 226},  {v1 + 0, 230},  {v1 + 4, 231},  {v1 + 8, 232},
        {a1 + 12, 227}, {a1 + 16, 228}, {a1 + 20, 229}, {v1 + 12, 233}, {v1 + 16, 234}, {v1 + 20, 235},
        {a1 + 24, 236}, {a1 + 28, 237}, {v1 + 24, 242}, {a1 + 32, 238}, {v1 + 28, 243}, {a1 + 36, 239},
        {a1 + 40, 240}, {a1 + 44, 241}, {v1 + 36, 245}, {v1 + 40, 246}, {v1 + 44, 247}, {v1 + 32, 244}};
    for (const auto& m : map) g.SetU32(m.dst, ByteF(g, x + m.src));
    if (g.U8(x + 238) == 0) {
        g.SetU32(a1 + 32, Add(ByteF(g, x + 238), 0x41f00000u));
        g.SetU32(v1 + 32, Add(ByteF(g, x + 244), kTen));
    }
    const uint32_t o = 0x006208d0u;
    g.SetU32(o + 8, Mul(ByteF(g, x + 250), kTen));
    g.SetU32(o + 0, Mul(ByteF(g, x + 248), kTen));
    g.SetU32(o + 16, Mul(ByteF(g, x + 252), kDegToRad));
    g.SetU32(o + 20, Mul(ByteF(g, x + 253), kHundredth));
    g.SetU32(o + 4, Mul(ByteF(g, x + 249), kTen));
    g.SetU32(o + 12, Mul(ByteF(g, x + 251), kDegToRad));
    CameraLimits(g);
    g.SetU32(0x006208b0u, 0);   // 0x0035f630
}

bool CondVf27TailAccepts(const GuestRam& g, uint32_t cond) {
    return CondVirtualIs(g, cond, 0x10, 0x00365d80u) && CondVirtualIs(g, cond, 0x18, 0x00365bc0u) &&
           gt4::game::physics::CondSortAccepts(g, cond);
}

void CondVf27Tail(const GuestRam& g, uint32_t cond) {
    CondOrderReset(g, cond);                       // vf02 0x00365d80
    gt4::game::physics::CondSort(g, cond);         // vf03 0x00365bc0
    CondClearCC14(g, cond);                        // 0x003f4478
    CondClearCCA4(g, cond);                        // 0x003f40d0
    CondClearGaps(g, cond);                        // 0x00365e38
    gt4::game::physics::RaceGapTable(g, cond);     // 0x00365e80
    PairTableClear(g, cond + 0xcd7cu);             // 0x00414660
    gt4::game::physics::SolverGatherCars(g.At(cond));   // 0x003f4b20
    SolverInit(g, cond + 0xda6cu, cond, g.U32(cond + 0xcbd8u));   // 0x0045b8c0
    const uint32_t shell = g.U32(cond);
    LapClockReset(g, shell + 136);                 // 0x003c12b0
    if (g.U32(g.U32(shell + 132) + 3272) == 0) CourseCameraGlobals(g, cond);   // 0x0035f630
}

} // namespace gt4::game::setup
