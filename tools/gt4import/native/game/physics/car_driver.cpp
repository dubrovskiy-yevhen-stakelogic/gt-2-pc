#include "game/physics/car_driver.h"

#include <cstring>

#include "ee/fpu.h"
#include "ee/vu_float.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/raw.h"
#include "game/physics/car_driver_body.h"
#include "game/physics/car_driver_class3.h"
#include "game/physics/car_driver_modes.h"
#include "game/physics/car_driver_steer.h"
#include "game/race/dynamics.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;
using raw::Ld;
using raw::St;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u;

uint32_t PosX(const uint8_t* c) { return CarLerp(c, 0x8a4, 0x888, 0); }   // 0x00344798
uint32_t PosY(const uint8_t* c) { return CarLerp(c, 0x8a8, 0x88c, 0); }   // 0x003447f8
uint32_t PosZ(const uint8_t* c) { return CarLerp(c, 0x8ac, 0x890, 0); }   // 0x00344828
} // namespace

uint32_t CarLerp(const uint8_t* car, uint32_t cur, uint32_t prev, uint32_t t) {
    const uint32_t a = Add(t, Ld(car, 0x554));
    return Add(Mul(Ld(car, cur), a), Mul(Ld(car, prev), Sub(kOne, a)));
}

uint32_t CarLerpWheel(const uint8_t* car, int64_t i, uint32_t t) {
    const uint32_t a = Add(t, Ld(car, 0x554));
    const int32_t k = static_cast<int32_t>(i);
    return Add(Mul(Ld(car, 0x8e0 + 4 * k), a), Mul(Ld(car, 356 + 236 * k), Sub(kOne, a)));
}

void GeoEulerQuat(uint8_t* out, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t a0, a1, b0, b1, c0, c1;
    LibmSinCos(Mul(a, kHalf), &a0, &a1);
    LibmSinCos(Mul(b, kHalf), &b0, &b1);
    LibmSinCos(Mul(c, kHalf), &c0, &c1);
    const uint32_t a0b1 = Mul(a0, b1), a1b1 = Mul(a1, b1), a0b0 = Mul(a0, b0), a1b0 = Mul(a1, b0);
    St(out, 4, Sub(Mul(a1b0, c1), Mul(a0b1, c0)));
    St(out, 0, Add(Mul(a0b1, c1), Mul(a1b0, c0)));
    St(out, 12, Add(Mul(a1b1, c1), Mul(a0b0, c0)));
    St(out, 8, Sub(Mul(a1b1, c0), Mul(a0b0, c1)));
}

void DriverRelativeFrame(uint8_t* frame, const uint8_t* self, const uint8_t* other) {
    uint8_t q[16];
    GeoEulerQuat(q, CarLerp(self, 0x8bc, 0x66c, 0), CarLerp(self, 0x8c4, 0x674, 0), FpuNeg(CarLerp(self, 0x8c0, 0x670, 0)));
    uint8_t v[12];
    St(v, 0, Sub(Ld(other, 0x648), Ld(self, 0x648)));
    St(v, 4, Sub(Ld(other, 0x650), Ld(self, 0x650)));
    St(v, 8, Sub(FpuNeg(Ld(other, 0x64c)), FpuNeg(Ld(self, 0x64c))));
    uint8_t p[12];
    St(p, 0, Sub(PosX(other), PosX(self)));
    St(p, 4, Sub(PosY(other), PosY(self)));
    St(p, 8, Sub(PosZ(other), PosZ(self)));
    St(frame, 36, Ld(q, 12));
    St(frame, 24, FpuNeg(Ld(q, 0)));
    St(frame, 28, FpuNeg(Ld(q, 4)));
    St(frame, 32, FpuNeg(Ld(q, 8)));
    GeoQuatRotate(frame + 24, frame + 12, v);
    GeoQuatRotate(frame + 24, frame, p);
}

uint32_t DriverNearestCar(const GuestBytes& mem, uint8_t* frame, uint32_t carAddress, uint32_t cond) {
    const uint8_t* self = mem.At(carAddress, 0x10a0);
    if (cond == 0 || self[0x545] != 0) return 0;
    const uint8_t myIndex = self[0x544];
    const uint32_t px = PosX(self), py = PosY(self), pz = PosZ(self);
    bool found = false;
    uint32_t best = 0, bestIndex = 0;
    for (int32_t i = 0; i < static_cast<int32_t>(mem.U32(cond + 0xf8a0u)); ++i) {
        const uint8_t* c = mem.At(DynCarAddress(cond, static_cast<uint64_t>(i)), 0x10a0);
        const uint8_t index = c[0x544];
        if (index == myIndex || c[0x545] != 0) continue;
        const uint32_t dx = Sub(px, PosX(c)), dy = Sub(py, PosY(c)), dz = Sub(pz, PosZ(c));
        const uint32_t d2 = Add(Add(Mul(dx, dx), Mul(dy, dy)), Mul(dz, dz));
        if (!found || FpuLt(d2, best)) {
            bestIndex = index;
            found = true;
            best = d2;
        }
    }
    if (!found) return 0;
    const uint32_t other = DynCarAddress(cond, bestIndex);
    DriverRelativeFrame(frame, self, mem.At(other, 0x10a0));
    return other;
}

namespace {
// Virtual call target and adjusted `this` of entry `offset` of the object's vtable ({s16 adjust, u32 function}).
uint32_t VTarget(const GuestBytes& mem, uint32_t object, uint32_t offset, uint32_t* self) {
    const uint32_t entry = mem.U32(object) + offset;
    *self = object + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem.U16(entry))));
    return mem.U32(entry + 4);
}

constexpr uint32_t kOuter[3] = {0x0038dd08u, 0x0038dd38u, 0x0038dd68u};
constexpr uint32_t kInner[3] = {0x0038d2d8u, 0x0038d2f8u, 0x0038d318u};
constexpr uint32_t kGlobalObject = 0x00846468u;   // 0x0044f4c0

bool InnerOf(const GuestBytes& mem, uint32_t geometry, int which, uint32_t* inner) {
    uint32_t self;
    if (VTarget(mem, geometry, 16u + 8u * static_cast<uint32_t>(which), &self) != kOuter[which]) return false;
    const uint32_t in = mem.U32(self + 28);
    uint32_t innerSelf;
    if (VTarget(mem, in, 16u + 8u * static_cast<uint32_t>(which), &innerSelf) != kInner[which]) return false;
    *inner = innerSelf;
    return true;
}

uint32_t GeometryData(const GuestBytes& mem, uint32_t inner) {   // 0x0038d0c0
    const uint32_t v = mem.U32(inner + 8);
    return v == 0 ? 0 : mem.U32(v + 80);
}

// 0x0038cde8 / 0x0038ce98 / 0x0038cf38: p[196 + 4k] - p[52 + 4k], or the special value when p[196..204] are all 0
// (-2 p[52] for k = 0, 0 otherwise).
uint32_t GeometryOffset(const GuestBytes& mem, uint32_t p, int k) {
    if (FpuEq(mem.U32(p + 196), 0) && FpuEq(mem.U32(p + 200), 0) && FpuEq(mem.U32(p + 204), 0)) {
        if (k != 0) return 0;
        const uint32_t n = FpuNeg(mem.U32(p + 52));
        return Add(n, n);
    }
    return Sub(mem.U32(p + 196 + 4 * static_cast<uint32_t>(k)), mem.U32(p + 52 + 4 * static_cast<uint32_t>(k)));
}

// ---- inner geometry objects other than NormalCarGeometry (data byte +2 == 10: SpecialCarGeometry at +12, == 15:
// MTRGeometry at +4; BuildGeometry) ----
struct VtEntry {
    uint32_t offset, target;
};
// Outer CarGeometry forwarders (vtable 0x0067d7c0) of every offset the controller uses: a0 = [this +28] + adjust,
// a1 = [this +28]; the 200 / 208 / 216 ones return the inner value unless all three are 0.
constexpr VtEntry kOuterEntries[] = {{16, 0x0038dd08u},  {24, 0x0038dd38u},  {32, 0x0038dd68u},  {40, 0x0038dd98u},
                                     {48, 0x0038ddc8u},  {56, 0x0038ddf8u},  {88, 0x0038deb8u},  {144, 0x0038e008u},
                                     {192, 0x0038e128u}, {200, 0x0038e158u}, {208, 0x0038e228u}, {216, 0x0038e300u},
                                     {264, 0x0038e4c8u}, {368, 0x0038e738u}, {376, 0x0038e768u}, {384, 0x0038e798u}};
// SpecialCarGeometry (vtable 0x0067dae0). 0x0038c8b0 / 0x0038c8e0 / 0x0038c910 (+40 / +48 / +56) forward to the
// object's own +16 / +24 / +32.
constexpr VtEntry kSpecialEntries[] = {{16, 0x0038c848u},  {24, 0x0038c858u},  {32, 0x0038c868u},  {40, 0x0038c8b0u},
                                       {48, 0x0038c8e0u},  {56, 0x0038c910u},  {88, 0x0038c998u},  {144, 0x0038ca30u},
                                       {192, 0x0038cb08u}, {200, 0x0038cb10u}, {208, 0x0038cb20u}, {216, 0x0038cb38u},
                                       {264, 0x0038cc08u}, {368, 0x0038cdd0u}, {376, 0x0038cdd8u}, {384, 0x0038cde0u}};
constexpr VtEntry kMtrEntries[] = {{16, 0x0038c178u},  {24, 0x0038c198u},  {32, 0x0038c1b8u},  {40, 0x0038c1d8u},
                                   {48, 0x0038c1f8u},  {56, 0x0038c218u},  {88, 0x0038c2f8u},  {144, 0x0038c3c0u},
                                   {192, 0x0038c4c8u}, {200, 0x0038c4d0u}, {208, 0x0038c4f8u}, {216, 0x0038c510u},
                                   {264, 0x0038c5d0u}, {368, 0x0038c828u}, {376, 0x0038c830u}, {384, 0x0038c838u}};

enum class GeoKind { Normal, Special, Mtr, Unknown };

template <size_t N>
bool EntriesAre(const GuestBytes& mem, uint32_t object, const VtEntry (&t)[N]) {
    for (const VtEntry& e : t) {
        uint32_t self;
        if (VTarget(mem, object, e.offset, &self) != e.target || self != object) return false;
    }
    return true;
}

GeoKind KindOf(const GuestBytes& mem, uint32_t geometry) {
    if (!EntriesAre(mem, geometry, kOuterEntries)) return GeoKind::Unknown;
    const uint32_t inner = mem.U32(geometry + 28), vt = mem.U32(inner);
    if (vt == 0x0067d950u && inner == geometry + 16) return GeoKind::Normal;
    if (vt == 0x0067dae0u && inner == geometry + 12) return EntriesAre(mem, inner, kSpecialEntries) ? GeoKind::Special : GeoKind::Unknown;
    if (vt == 0x0067dc70u && inner == geometry + 4) return EntriesAre(mem, inner, kMtrEntries) ? GeoKind::Mtr : GeoKind::Unknown;
    return GeoKind::Unknown;
}

// The CarGeometry virtual `off` for a Special / MTR inner object (KindOf): $f0 and v0.
void OtherGeoCall(const GuestBytes& mem, uint32_t geometry, GeoKind kind, uint32_t off, uint32_t* f0, uint32_t* v0) {
    uint32_t r = 0, v = 0;
    if (kind == GeoKind::Special) {
        switch (off) {
        case 16: case 40: case 88: r = 0; break;
        case 24: case 48: r = 0x3ec00000u; break;
        case 32: case 56: r = Add(mem.U32(kGlobalObject + 84), 0x3dccccccu); break;   // 0x0038c868 (global is never 0)
        case 144: r = 0xbe624dd2u; break;
        case 192: v = 1; break;
        case 200: r = kOne; break;
        case 208: r = 0x3e4cccccu; break;
        case 216: r = 0xc0a00000u; break;
        case 264: v = 0; break;
        case 368: v = 1; break;
        case 376: v = 0; break;
        case 384: v = 1; break;
        default: break;
        }
    } else {
        const bool flag = mem.U32(geometry + 8) != 0;        // MTRGeometry +4 (BuildGeometry)
        const auto y = [](bool a1) { return a1 ? 0x3e808312u : 0x3e8fdf3bu; };   // 0x0038c128
        const auto z = [](bool a1) { return a1 ? 0xbefef9dbu : 0x3e947ae1u; };   // 0x0038c150
        switch (off) {
        case 16: case 40: case 88: r = 0; break;
        case 24: r = y(!flag); break;
        case 32: r = z(!flag); break;
        case 48: r = y(flag); break;
        case 56: r = z(flag); break;
        case 144: r = 0xbe624dd2u; break;
        case 192: v = 1; break;
        case 200: r = flag ? 0xbfc00000u : 0x40a00000u; break;
        case 208: r = 0x3e4cccccu; break;
        case 216: r = 0xbfd99999u; break;
        case 264: v = 0; break;
        case 368: case 376: v = 1; break;
        case 384: v = 0; break;
        default: break;
        }
    }
    *f0 = r;
    *v0 = v;
}
} // namespace

bool DriverGeometryAccepts(const GuestBytes& mem, uint32_t geometry) {
    const GeoKind kind = KindOf(mem, geometry);
    if (kind == GeoKind::Special || kind == GeoKind::Mtr) return !mem.missing();
    for (int k = 0; k < 3; ++k) {
        uint32_t inner;
        if (!InnerOf(mem, geometry, k, &inner)) return false;
        if (mem.U32(inner + 8) == 0 || GeometryData(mem, inner) == 0) return false;
    }
    return !mem.missing();
}

uint32_t DriverGeometryQuery(const GuestBytes& mem, uint32_t geometry, int which, uint32_t) {
    const GeoKind kind = KindOf(mem, geometry);
    if (kind == GeoKind::Special || kind == GeoKind::Mtr) {
        uint32_t f0, v0;
        OtherGeoCall(mem, geometry, kind, 16u + 8u * static_cast<uint32_t>(which), &f0, &v0);
        return f0;
    }
    uint32_t inner = 0;
    InnerOf(mem, geometry, which, &inner);
    const bool flag = mem.U32(inner + 4) == 0;
    const uint32_t p = GeometryData(mem, inner);
    const uint32_t base = mem.U32(p + 52 + 4 * static_cast<uint32_t>(which));
    if (flag) {
        if (which == 0) return Add(base, mem.U32(kGlobalObject + 88));
        if (which == 2) return Add(base, mem.U32(kGlobalObject + 84));
        return base;
    }
    return Add(base, GeometryOffset(mem, p, which));
}

bool DriverSetup(const GuestBytes& mem, uint32_t d, uint32_t carAddress, const uint32_t w[5], uint32_t geometry, uint32_t flag) {
    if (!DriverGeometryAccepts(mem, geometry)) return false;
    uint8_t* D = mem.At(d, 292);
    const uint8_t* car = mem.At(carAddress, 0x10a0);
    St(D, 284, flag);
    St(D, 4, w[1]);
    St(D, 16, w[4]);
    St(D, 0, w[0]);
    St(D, 8, w[2]);
    St(D, 12, w[3]);
    St(D, 20, geometry);
    St(D, 24, carAddress);
    GeoEulerQuat(D + 32, CarLerp(car, 0x8bc, 0x66c, 0), CarLerp(car, 0x8c4, 0x674, 0), FpuNeg(CarLerp(car, 0x8c0, 0x670, 0)));
    St(D, 48, FpuNeg(Ld(D, 32)));
    St(D, 52, FpuNeg(Ld(D, 36)));
    St(D, 56, FpuNeg(Ld(D, 40)));
    St(D, 60, Ld(D, 44));
    const uint32_t dt = Ld(car, 0x54c);
    St(D, 272, dt);
    St(D, 276, FpuDiv(kOne, dt, nullptr));
    // 0x00421e50 copies 16 bytes from its stack: the 4th word is the stale stack word at the caller's sp - 20,
    // which in 0x0040d0a0 is the high half of the return address 0x00488528 saved there (0).
    const auto rotate = [&](uint32_t out, uint8_t* q, const uint8_t* v) {
        GeoQuatRotate(q, D + out, v);
        St(D, out + 12, 0);
    };
    const uint32_t axes[6][2] = {{64, 0x00622b50u}, {80, 0x00622b20u}, {96, 0x00622b00u}, {112, 0x00622b30u}, {128, 0x00622b10u}, {144, 0x00622b40u}};
    for (const auto& a : axes) rotate(a[0], D + 32, mem.At(a[1], 12));
    for (int k = 0; k < 3; ++k) St(D, 224 + 4 * k, DriverGeometryQuery(mem, geometry, k, 0));
    rotate(160, D + 32, D + 224);
    std::memcpy(D + 176, D + 160, 16);
    St(D, 176, Add(Ld(D, 176), PosX(car)));
    St(D, 180, Add(Ld(D, 180), PosY(car)));
    St(D, 184, Add(Ld(D, 184), PosZ(car)));
    const uint32_t inv = Ld(D, 276);
    const uint32_t prev = mem.U32(w[2]);   // wrapper w2 -> previous state block
    if (mem.U32(mem.U32(w[3]) + 40) == 1) {
        St(D, 192, Ld(car, 0x648));
        St(D, 196, Ld(car, 0x650));
        St(D, 200, FpuNeg(Ld(car, 0x64c)));
    } else {
        for (int k = 0; k < 3; ++k) St(D, 192 + 4 * k, Mul(Sub(Ld(D, 176 + 4 * k), mem.U32(prev + 60 + 4 * k)), inv));
    }
    for (int k = 0; k < 3; ++k) St(D, 208 + 4 * k, Mul(Sub(Ld(D, 192 + 4 * k), mem.U32(prev + 72 + 4 * k)), inv));
    rotate(240, D + 48, D + 192);
    rotate(256, D + 48, D + 208);
    St(D, 280, Mul(Add(CarLerpWheel(car, 0, 0), CarLerpWheel(car, 1, 0)), kHalf));
    const uint32_t setting = mem.U32(mem.U32(Ld(car, 4)) + 188);   // 0x00343b30 -> 0x0034c210 -> 0x0034c1c8
    St(D, 288, static_cast<int32_t>(setting) > 0 ? 1u : 0u);
    return !mem.missing();
}

bool DriverModeAccepts(const GuestBytes& mem, uint32_t geometry) {
    const GeoKind kind = KindOf(mem, geometry);
    if (kind == GeoKind::Special || kind == GeoKind::Mtr) return !mem.missing();
    uint32_t self;
    if (VTarget(mem, geometry, 384, &self) != 0x0038e798u) return false;
    uint32_t innerSelf;
    if (VTarget(mem, mem.U32(self + 28), 384, &innerSelf) != 0x0038db28u) return false;
    return !mem.missing();
}

uint32_t DriverMode(const GuestBytes& mem, uint32_t geometry) {
    const uint32_t g = mem.U32(geometry + 16 + 8);   // 0x0038dc18 -> 0x0038d0b8
    if (g == 0) return 0;
    // CarGeometry vf48 -> NormalCarGeometry vf48 (0x0038db28) / MTRGeometry vf48 (0x0038c838) return 0,
    // SpecialCarGeometry vf48 (0x0038cde0) returns 1: mode 1.
    if (KindOf(mem, geometry) == GeoKind::Special) return 1;
    if (mem.U8(g + 2) == 15) return 2;
    const uint32_t p = mem.U32(g + 80);   // 0x0038dc00 -> 0x0038d0c0
    if (p == 0) return 0;
    const uint16_t m = mem.U16(p + 106);
    return (m == 3 || m == 4 || m == 5) ? m : 0u;
}

uint32_t DriverSteer(const GuestBytes& mem, uint32_t d, uint32_t assisted) {
    const uint8_t* D = mem.At(d, 292);
    const uint32_t history = mem.U32(Ld(D, 8)) + 172;
    const uint32_t steerAt = mem.U32(Ld(D, 0)) + 52;   // 0x00385ba8
    const uint8_t* car = mem.At(Ld(D, 24), 0x10a0);
    uint32_t rate = mem.U32(history);
    const uint32_t mode = DriverMode(mem, Ld(D, 20));
    if (mode >= 3 && mode <= 5) {
        const uint32_t gain = mode == 3 ? 0x44070000u : 0x43070000u;
        const uint32_t lim = mode == 3 ? 0x40490fdau : 0x4016cbe3u;
        const uint32_t raw = FpuDiv(Mul(FpuNeg(Ld(car, 0x56c)), gain), 0x41f00000u, nullptr);
        const uint32_t target = FpuMin(FpuMax(raw, FpuNeg(lim)), lim);
        const uint32_t dt = Ld(D, 272);
        uint32_t acc = Add(0, Mul(Sub(target, mem.U32(steerAt)), 0x43c80000u));
        acc = Sub(acc, Mul(rate, 0x42200000u));
        rate = Add(rate, Mul(acc, dt));
        if (FpuLt(0x4476bd75u, Mul(rate, rate))) rate = FpuLt(0, rate) ? 0x41fb53d0u : 0xc1fb53d0u;
        mem.SetU32(steerAt, Add(mem.U32(steerAt), Mul(rate, dt)));
    } else {
        // 0x00385478(car, assisted): steering-wheel angle (0x0035a540(car, 8) = car +0x768) scaled.
        uint32_t v;
        if (assisted == 0) {
            v = Mul(FpuNeg(Ld(car, 0x768)), 0x3eccccccu);
            if (FpuLt(v, 0xbfc90fdau)) v = 0xbfc90fdau;
            else if (FpuLt(0x3fc90fdau, v)) v = 0x3fc90fdau;
        } else {
            v = Mul(FpuNeg(Ld(car, 0x768)), mem.U32(kGlobalObject + 156));
        }
        uint32_t hi = mem.U32(kGlobalObject + 152), lo = FpuNeg(mem.U32(kGlobalObject + 152));
        const uint32_t g = mem.U32(Ld(D, 20) + 16 + 8);
        if (g != 0) {
            const uint32_t p = mem.U32(g + 80);
            if (p != 0 && mem.U16(p + 106) == 1) {
                hi = FpuMin(0x3fc90fdau, hi);
                lo = FpuMax(0xbfc90fdau, lo);
            }
        }
        v = FpuMin(FpuMax(v, lo), hi);
        rate = Mul(Sub(v, mem.U32(steerAt)), Ld(D, 276));
        mem.SetU32(steerAt, v);
    }
    uint32_t sum = 0;
    for (uint32_t k = 3; k > 0; --k) {
        const uint32_t moved = mem.U32(history + 4 * (k - 1));
        mem.SetU32(history + 4 * k, moved);
        sum = Add(sum, moved);
    }
    mem.SetU32(history, rate);
    sum = Add(sum, rate);
    return FpuDiv(sum, 0x40800000u, nullptr);
}

namespace {
// ---- CarGeometry virtuals used by 0x0040ddc0 ----
struct VEntry {
    uint32_t offset, outer, inner;
};
constexpr VEntry kGeometryVirtuals[] = {
    {16, 0x0038dd08u, 0x0038d2d8u},  {24, 0x0038dd38u, 0x0038d2f8u},  {32, 0x0038dd68u, 0x0038d318u},
    {40, 0x0038dd98u, 0x0038d338u},  {48, 0x0038ddc8u, 0x0038d358u},  {56, 0x0038ddf8u, 0x0038d378u},
    {192, 0x0038e128u, 0x0038d8d8u}, {200, 0x0038e158u, 0x0038d8e0u}, {208, 0x0038e228u, 0x0038d900u},
    {216, 0x0038e300u, 0x0038d920u}, {384, 0x0038e798u, 0x0038db28u}};

// Query k (0..2) of the NormalCarGeometry inner object with selector flag (0x0038d130 / 0x0038d1d0 / 0x0038d238).
uint32_t InnerQuery(const GuestBytes& mem, uint32_t inner, int k, bool flag) {
    const uint32_t p = GeometryData(mem, inner);
    const uint32_t base = mem.U32(p + 52 + 4 * static_cast<uint32_t>(k));
    if (flag) {
        if (k == 0) return Add(base, mem.U32(kGlobalObject + 88));
        if (k == 2) return Add(base, mem.U32(kGlobalObject + 84));
        return base;
    }
    return Add(base, GeometryOffset(mem, p, k));
}

// CarGeometry virtual at vtable offset `off` (one of kGeometryVirtuals), argument 0.
uint32_t GeoCall(const GuestBytes& mem, uint32_t geometry, uint32_t off) {
    const GeoKind kind = KindOf(mem, geometry);
    if (kind == GeoKind::Special || kind == GeoKind::Mtr) {
        uint32_t f0, v0;
        OtherGeoCall(mem, geometry, kind, off, &f0, &v0);
        return off == 192 ? v0 : f0;
    }
    uint32_t self;
    VTarget(mem, geometry, off, &self);
    uint32_t inner;
    VTarget(mem, mem.U32(self + 28), off, &inner);
    if (off <= 56) {
        const int k = static_cast<int>((off - 16) / 8) % 3;
        const bool zero = mem.U32(inner + 4) == 0;
        return InnerQuery(mem, inner, k, off < 40 ? zero : !zero);
    }
    if (off == 192) return 1;   // 0x0038d8d8
    const uint32_t p = GeometryData(mem, inner);
    const bool none = FpuEq(mem.U32(p + 136), 0) && FpuEq(mem.U32(p + 140), 0) && FpuEq(mem.U32(p + 144), 0);
    if (off == 200) return none ? 0u : mem.U32(p + 136);
    if (off == 208) return none ? kHalf : mem.U32(p + 140);
    return none ? 0xc0400000u : mem.U32(p + 144);
}

// The game's LCG (seed * 0x0900d309 + 1) and its unsigned -> float * 2^-32 use.
uint32_t NextRandom(const GuestBytes& mem, uint32_t seedAt) {
    const uint32_t s = mem.U32(seedAt) * 0x0900d309u + 1u;
    mem.SetU32(seedAt, s);
    uint32_t f;
    if (static_cast<int32_t>(s) >= 0) {
        f = FpuCvtSW(s);
    } else {
        f = FpuCvtSW((s >> 1) | (s & 1u));
        f = Add(f, f);
    }
    return Mul(f, 0x2f800000u);
}

// 0x00421df8(out, q, x, y, z): out.xyz = q applied to (x, y, z).
void RotateXyz(uint8_t* out, const uint8_t* q, uint32_t x, uint32_t y, uint32_t z) {
    uint8_t v[12];
    St(v, 0, x);
    St(v, 4, y);
    St(v, 8, z);
    GeoQuatRotate(q, out, v);
}

// 0x0040dd38(driver, a, b) -> 0x0040dc08(geometry, &w2[124], &w2[128], &w2[132], a, b): look target = the geometry
// point (z - 6.25) rotated by the yaw / pitch quaternion 0x00487c68(b, a).
// 0x0040dc08(geometry, ox*, oy*, oz*; $f12 = a, $f13 = b).
void GeometryLookPoint(const GuestBytes& mem, uint32_t geometry, uint32_t ox, uint32_t oy, uint32_t oz, uint32_t a,
                       uint32_t b) {
    const uint32_t x = Add(GeoCall(mem, geometry, 16), 0);
    mem.SetU32(ox, x);
    const uint32_t y = Add(GeoCall(mem, geometry, 24), 0);
    mem.SetU32(oy, y);
    const uint32_t z = Add(GeoCall(mem, geometry, 32), 0xc0c80000u);
    uint32_t a0, a1, b0, b1;   // 0x00487c68(q, b, a)
    LibmSinCos(Mul(b, kHalf), &a0, &a1);
    LibmSinCos(Mul(a, kHalf), &b0, &b1);
    uint8_t q[16];
    St(q, 0, Mul(a0, b1));
    St(q, 12, Mul(a1, b1));
    St(q, 4, Mul(a1, b0));
    St(q, 8, FpuNeg(Mul(a0, b0)));
    mem.SetU32(oz, z);
    uint8_t r[12];
    RotateXyz(r, q, mem.U32(ox), mem.U32(oy), mem.U32(oz));
    mem.SetU32(ox, Ld(r, 0));
    mem.SetU32(oy, Ld(r, 4));
    mem.SetU32(oz, Ld(r, 8));
}

void LookTarget(const GuestBytes& mem, const uint8_t* D, uint32_t a, uint32_t b) {
    const uint32_t w2 = mem.U32(Ld(D, 8));
    GeometryLookPoint(mem, Ld(D, 20), w2 + 124, w2 + 128, w2 + 132, a, b);
}

// 0x004256f0(out, angle*, v): out.xyz = (v.x c + v.z s, v.y, -v.x s + v.z c) with (s, c) from 0x0057d8a0.
void RotateY(uint8_t* out, uint32_t angle, const uint8_t* v) {
    uint32_t s0, s1;
    LibmSinCos(angle, &s0, &s1);
    const uint32_t vx = Ld(v, 0), vy = Ld(v, 4), vz = Ld(v, 8);
    St(out, 4, vy);
    St(out, 8, Add(Mul(FpuNeg(vx), s0), Mul(vz, s1)));
    St(out, 0, Add(Mul(vx, s1), Mul(vz, s0)));
}

// 0x0040da48(v, out): clamps the horizontal direction of v into the forward cone; returns 1 when out was set.
bool ForwardCone(const uint8_t* v, uint8_t* out) {
    const uint32_t x = Ld(v, 0), z = Ld(v, 8);
    const uint32_t len2 = Add(Mul(x, x), Mul(z, z));
    if (!FpuLt(0, len2)) return false;
    const uint32_t inv = FpuRsqrt(kOne, len2, nullptr);
    const uint32_t nx = Mul(x, inv), nz = Mul(z, inv);
    if (FpuLt(nz, 0xbf000000u)) {
        std::memcpy(out, v, 12);
        return true;
    }
    if (!FpuLt(nz, 0x3f3504f3u)) return false;
    const uint32_t side = FpuLt(0, nx) ? 0x3f5db3d7u : 0xbf5db3d7u;
    const uint32_t s = LibmAsin(Add(Mul(side, nx), Mul(nz, 0xbf000000u)));
    uint32_t angle = Sub(0x3fc90fdau, s);
    if (!FpuLt(0, nx)) angle = FpuNeg(angle);
    RotateY(out, angle, v);
    return true;
}

// 0x00424140(out, a, n): out.xyz = a - n (a . n).
void Reject(uint32_t out[3], const uint32_t a[3], const uint32_t n[3]) {
    const uint32_t d = Add(Add(Mul(a[0], n[0]), Mul(a[1], n[1])), Mul(a[2], n[2]));
    for (int k = 0; k < 3; ++k) out[k] = Sub(a[k], Mul(n[k], d));
}

// 0x00423aa0(out, a, b, n) with 0x00423988: signed angle between a and b projected on the plane normal to n.
uint32_t PlaneAngle(const uint32_t a[3], uint32_t aw, const uint32_t b[3], const uint32_t n[3], uint32_t nw, DriverVu0* vu) {
    uint32_t pa[3], pb[3];
    Reject(pa, a, n);
    Reject(pb, b, n);
    const uint32_t la = Add(Add(Mul(pa[0], pa[0]), Mul(pa[1], pa[1])), Mul(pa[2], pa[2]));
    const uint32_t lb = Add(Add(Mul(pb[0], pb[0]), Mul(pb[1], pb[1])), Mul(pb[2], pb[2]));
    if (FpuEq(la, 0) || FpuEq(lb, 0)) return 0;
    const uint32_t ia = FpuRsqrt(kOne, la, nullptr), ib = FpuRsqrt(kOne, lb, nullptr);
    for (int k = 0; k < 3; ++k) {
        pa[k] = Mul(pa[k], ia);
        pb[k] = Mul(pb[k], ib);
    }
    const uint32_t d = Add(Add(Mul(pa[0], pb[0]), Mul(pa[1], pb[1])), Mul(pa[2], pb[2]));
    uint32_t angle = Sub(0x3fc90fdau, LibmAsin(FpuMin(FpuMax(d, 0xbf800000u), kOne)));
    // 0x0048d4c0: c = n x pa on VU0 (vopmula ACC = n.yzx * pa.zxy, vopmsub vf1 = ACC - pa.yzx * n.zxy).
    uint32_t acc[3], c[3];
    for (int k = 0; k < 3; ++k) acc[k] = VuMul(n[(k + 1) % 3], pa[(k + 2) % 3], nullptr);
    for (int k = 0; k < 3; ++k) c[k] = VuMsub(acc[k], pa[(k + 1) % 3], n[(k + 2) % 3], nullptr);
    if (vu != nullptr) {
        vu->set = true;
        for (int k = 0; k < 3; ++k) {
            vu->vf1[k] = c[k];
            vu->vf2[k] = pa[k];
            vu->acc[k] = acc[k];
        }
        vu->vf1[3] = nw;
        vu->vf2[3] = aw;
    }
    const uint32_t s = Add(Add(Mul(pb[0], c[0]), Mul(pb[1], c[1])), Mul(pb[2], c[2]));
    if (FpuLt(s, 0)) angle = FpuNeg(angle);
    return angle;
}

// One PD channel of the tail of 0x0040ddc0.
void Channel(const GuestBytes& mem, uint32_t value, uint32_t rateAt, uint32_t outAt, uint32_t damping, uint32_t dt) {
    const uint32_t v = Sub(value, Mul(mem.U32(rateAt), damping));
    mem.SetU32(rateAt, Add(mem.U32(rateAt), Mul(v, dt)));
    const uint32_t r = mem.U32(rateAt);
    if (FpuLt(0x42610000u, Mul(r, r))) mem.SetU32(rateAt, FpuLt(0, r) ? 0x40f00000u : 0xc0f00000u);
    mem.SetU32(outAt, Add(mem.U32(outAt), Mul(mem.U32(rateAt), dt)));
}
} // namespace

bool DriverIntentAccepts(const GuestBytes& mem, uint32_t d) {
    const uint32_t geometry = mem.U32(d + 20);
    const GeoKind kind = KindOf(mem, geometry);
    if (kind == GeoKind::Special || kind == GeoKind::Mtr) return !mem.missing();
    for (const VEntry& e : kGeometryVirtuals) {
        uint32_t self;
        if (VTarget(mem, geometry, e.offset, &self) != e.outer) return false;
        uint32_t inner;
        if (VTarget(mem, mem.U32(self + 28), e.offset, &inner) != e.inner) return false;
        if (e.offset != 192 && e.offset != 384 && (mem.U32(inner + 8) == 0 || GeometryData(mem, inner) == 0)) return false;
    }
    return !mem.missing();
}

void DriverIntent(const GuestBytes& mem, uint32_t d, uint64_t modeArg, uint32_t seed, DriverVu0* vu) {
    const uint8_t* D = mem.At(d, 292);
    const uint32_t w0 = mem.U32(Ld(D, 0)), w2 = mem.U32(Ld(D, 8)), w3 = mem.U32(Ld(D, 12));
    const uint32_t carAddress = Ld(D, 24);
    const uint8_t* car = mem.At(carAddress, 0x10a0);
    const uint32_t cond = Ld(car, 4);
    const uint32_t geometry = Ld(D, 20);
    const uint32_t dt = Ld(D, 272);
    const bool player = Ld(D, 284) != 0;
    const auto F = [&](uint32_t a) { return mem.U32(a); };
    const auto Set = [&](uint32_t a, uint32_t v) { mem.SetU32(a, v); };
    uint64_t mode = modeArg;
    const uint32_t oldState = F(w3 + 28);
    uint8_t frame[40];
    std::memset(frame, 0, sizeof frame);
    const uint32_t other = DriverNearestCar(mem, frame, carAddress, cond);
    bool forced = false;   // s5
    if (other != 0) {
        const uint32_t fx = Ld(frame, 0), fy = Ld(frame, 4), fz = Ld(frame, 8);
        const uint32_t dist2 = Add(Add(Mul(fx, fx), Mul(fy, fy)), Mul(fz, fz));
        if (FpuLt(0, fz) && FpuLt(Ld(D, 248), 0xc131c71cu)) {
            const uint32_t g = player ? F(kGlobalObject + 68) : F(kGlobalObject + 64);
            if (FpuLt(dist2, 0x43610000u)) Set(w2 + 160, Add(F(w2 + 160), Mul(g, dt)));
            else if (FpuLt(dist2, 0x441c4000u)) Set(w2 + 160, Add(F(w2 + 160), Mul(Mul(g, kHalf), dt)));
            else if (FpuLt(dist2, 0x45c80000u)) Set(w2 + 160, Sub(F(w2 + 160), Mul(Mul(g, kHalf), dt)));
            if (FpuLt(kOne, F(w2 + 160))) {
                // 0x0040d600 -> 0x0040d5c8: 1 when w2[120] <= 0.
                if (player || !FpuLt(0, F(w2 + 120))) {
                    Set(w3 + 44, FpuLt(0, fx) ? 1u : 0u);
                    Set(w3 + 28, 4);
                    forced = true;
                } else {
                    Set(w2 + 160, 0x3f733333u);
                }
            } else if (FpuLt(F(w2 + 160), 0)) {
                Set(w2 + 160, 0);
            }
        }
        if (!forced && F(w3 + 32) == 0xffffffffu && FpuLt(fz, 0) && FpuLt(Ld(frame, 20), 0xc131c71cu) &&
            FpuLt(0x41c80000u, dist2) && FpuLt(dist2, 0x441c4000u) && FpuEq(F(w2 + 164), 0)) {
            Set(w3 + 32, mem.U8(other + 0x544));
            Set(w3 + 28, 6);
            Set(w2 + 164, kOne);
        }
    }
    if (player) {
        if (F(w3 + 28) == 1 && !FpuLt(0, F(w2 + 120))) {
            const uint32_t r = NextRandom(mem, seed);
            Set(w2 + 168, Sub(F(w2 + 168), Mul(Add(Mul(0x3e19999au, r), 0x3dccccccu), dt)));
            if (FpuLt(F(w2 + 168), 0)) {
                Set(w3 + 28, 2);
                Set(w2 + 168, kOne);
            }
        } else if (F(w3 + 28) == 2) {
            const uint32_t r = NextRandom(mem, seed);
            Set(w2 + 168, Sub(F(w2 + 168), Mul(Add(Mul(kHalf, r), kHalf), dt)));
            if (FpuLt(F(w2 + 168), 0)) {
                Set(w3 + 28, 1);
                Set(w2 + 168, kOne);
            }
        }
    }
    const uint32_t limit = player ? F(kGlobalObject + 60) : F(kGlobalObject + 56);
    if (mode == 2) {
        Set(w3 + 28, 1);
    } else {
        switch (F(w3 + 28)) {
        case 0:
        case 1:
            if (Ld(D, 288) != 0) {
                Set(w3 + 28, 0);
            } else if (FpuLt(FpuNeg(Ld(D, 248)), limit)) {
                Set(w3 + 28, 3);
                const uint32_t r = NextRandom(mem, seed);
                Set(w3 + 44, FpuLt(Add(Mul(kOne, r), 0), kHalf) ? 0u : 1u);
            } else {
                Set(w3 + 28, 1);
            }
            break;
        case 3:
            if (FpuLe(limit, FpuNeg(Ld(D, 248)))) Set(w3 + 28, 1);
            break;
        case 4:
            Set(w2 + 160, Sub(F(w2 + 160), Mul(Mul(F(kGlobalObject + 72), dt), kHalf)));
            if (FpuLt(F(w2 + 160), kHalf)) Set(w3 + 28, 5);
            break;
        case 5:
            Set(w2 + 160, Sub(F(w2 + 160), Mul(Mul(F(kGlobalObject + 72), dt), kHalf)));
            if (FpuLt(F(w2 + 160), 0)) {
                Set(w2 + 160, 0);
                Set(w3 + 28, 1);
            }
            break;
        case 6:
            Set(w2 + 164, Sub(F(w2 + 164), Mul(Mul(F(kGlobalObject + 76), dt), kHalf)));
            if (FpuLt(F(w2 + 164), kHalf)) {
                Set(w3 + 28, 7);
                Set(w3 + 32, 0xffffffffu);
            }
            break;
        case 7:
            Set(w2 + 164, Sub(F(w2 + 164), Mul(Mul(F(kGlobalObject + 76), dt), kHalf)));
            if (FpuLt(F(w2 + 164), 0)) {
                Set(w2 + 164, 0);
                Set(w3 + 28, 1);
            }
            break;
        default:
            break;
        }
    }
    // Second switch: look target per state.
    const uint32_t state = F(w3 + 28);
    if (state == 0 || state == 1 || state == 5 || state == 7) {
        uint64_t s4 = mode;
        if (F(kGlobalObject + 256) == 1) s4 = 1;
        if (state == 0) s4 = 1;
        uint32_t rel[3] = {0, 0, 0};
        bool haveTarget = false;   // s6
        if (s4 == 0) {
            const uint32_t steer = FpuAbs(F(w0 + 52));
            if (FpuLt(steer, F(kGlobalObject + 112))) Set(w2 + 244, Add(F(w2 + 244), dt));
            else Set(w2 + 244, 0);
            // 0x00350ce8(car, out): pit / target point of the car.
            if (mem.U8(cond + 0xcbdeu) == 2 || static_cast<int32_t>(Ld(car, 0x72c)) < 0) {
                s4 = 1;
            } else {
                const uint32_t tx = Ld(car, 0x720), ty = Ld(car, 0x728), tz = FpuNeg(Ld(car, 0x724));
                uint8_t v[12];
                St(v, 0, Sub(tx, Ld(D, 176)));
                St(v, 4, Sub(ty, Ld(D, 180)));
                St(v, 8, Sub(tz, Ld(D, 184)));
                haveTarget = true;
                uint8_t r[12];
                GeoQuatRotate(D + 48, r, v);
                for (int k = 0; k < 3; ++k) rel[k] = Ld(r, 4 * k);
                const uint32_t heading = LibmAtan2(rel[0], FpuNeg(rel[2]));
                const uint32_t window = F(kGlobalObject + 108);
                bool reset;
                if (FpuLt(FpuAbs(heading), window)) {
                    reset = true;
                } else {
                    const uint32_t prev = F(w2 + 248);
                    const uint32_t neg = FpuNeg(window);
                    if (FpuLe(window, prev) && FpuLe(heading, neg)) reset = true;
                    else reset = FpuLe(F(w2 + 248), neg) && FpuLe(window, heading);
                }
                if (reset) {
                    Set(w2 + 244, 0);
                } else if (FpuLe(F(kGlobalObject + 116), F(w2 + 244))) {
                    s4 = 1;
                }
                Set(w2 + 248, heading);
            }
        }
        for (;;) {
            bool again = false;   // s5
            if (s4 == 1 || s4 == 2) {
                const uint32_t cap = s4 == 2 ? 0u : 0x3f060a90u;
                uint32_t a = FpuMin(FpuMax(Ld(D, 280), FpuNeg(cap)), cap);
                if (F(w3 + 28) == 0) a = Mul(a, 0x3dccccccu);
                LookTarget(mem, D, a, 0);
            } else if (s4 == 0) {
                const uint32_t len2 = Add(Add(Mul(rel[0], rel[0]), Mul(rel[1], rel[1])), Mul(rel[2], rel[2]));
                uint8_t vin[12], out[16];
                for (int k = 0; k < 3; ++k) St(vin, 4 * k, rel[k]);
                if (!haveTarget || !FpuLt(0, len2) || !ForwardCone(vin, out)) {
                    again = true;
                } else {
                    const uint32_t ox = Ld(out, 0), oz = Ld(out, 8);
                    const uint32_t flat = FpuSqrt(Add(Mul(ox, ox), Mul(oz, oz)), nullptr);
                    const uint32_t height = Add(GeoCall(mem, geometry, 24), 0x3f4ccccdu - 1u);
                    uint32_t e = LibmAtan2(Sub(Ld(out, 4), height), flat);
                    if (FpuLt(0x3e860a90u, e)) e = Sub(e, 0x3e860a90u);
                    else if (FpuLt(e, 0xbe860a90u)) e = Add(e, 0x3e860a90u);
                    else e = 0;
                    uint32_t y;
                    if (FpuLt(0x3f060a90u, e)) y = Mul(0x3f13cd35u, flat);
                    else if (FpuLt(e, 0xbf060a90u)) y = Mul(0xbf13cd35u, flat);
                    else y = Mul(LibmTan(e), flat);
                    Set(w2 + 124, ox);
                    Set(w2 + 128, Add(y, height));
                    Set(w2 + 132, oz);
                }
            }
            if (!again) break;
            s4 = 1;
        }
    } else if (state == 3 || state == 4) {
        Set(w2 + 244, 0);
        if (GeoCall(mem, geometry, 192) != 0) {
            Set(w2 + 124, GeoCall(mem, geometry, 200));
            Set(w2 + 128, GeoCall(mem, geometry, 208));
            Set(w2 + 132, Sub(GeoCall(mem, geometry, 216), kHalf));
        } else {
            uint32_t a = 0;
            if (F(w3 + 44) == 0) a = 0x3f490fdau;
            else if (F(w3 + 44) == 1) a = 0xbf490fdau;
            LookTarget(mem, D, a, 0);
        }
    } else if (state == 6) {
        for (int32_t i = 0; i < static_cast<int32_t>(F(cond + 0xf8a0u)); ++i) {
            const uint8_t* c = mem.At(DynCarAddress(cond, static_cast<uint64_t>(i)), 0x10a0);
            if (static_cast<uint32_t>(c[0x544]) != F(w3 + 32)) continue;
            const uint32_t px = Sub(CarLerp(c, 0x8a4, 0x888, 0), Ld(D, 176));
            const uint32_t py = Sub(CarLerp(c, 0x8a8, 0x88c, 0), Ld(D, 180));
            const uint32_t pz = Sub(CarLerp(c, 0x8ac, 0x890, 0), Ld(D, 184));
            uint8_t r[12];
            RotateXyz(r, D + 48, px, py, pz);
            const uint32_t rx = Ld(r, 0), ry = Ld(r, 4), rz = Ld(r, 8);
            const uint32_t len2 = Add(Add(Mul(rx, rx), Mul(ry, ry)), Mul(rz, rz));
            if (!FpuLt(0x3c23d70au, len2)) {
                LookTarget(mem, D, 0, 0);
                break;
            }
            Set(w2 + 124, rx);
            Set(w2 + 128, ry);
            Set(w2 + 132, rz);
            const uint32_t inv = FpuDiv(kOne, len2, nullptr);
            const uint32_t b[3] = {Mul(rx, inv), Mul(ry, inv), Mul(rz, inv)};
            const uint32_t a[3] = {F(0x00622b50u), F(0x00622b54u), F(0x00622b58u)};
            const uint32_t n[3] = {F(0x00622b10u), F(0x00622b14u), F(0x00622b18u)};
            const uint32_t angle = PlaneAngle(a, F(0x00622b5cu), b, n, F(0x00622b1cu), vu);
            if (FpuLt(0x3f20d97au, FpuAbs(angle))) LookTarget(mem, D, FpuLt(0, angle) ? 0x3f20d97au : 0xbf20d97au, 0);
            break;
        }
    } else if (state == 2) {
        if (FpuEq(F(w2 + 168), kOne)) {
            const uint32_t r1 = NextRandom(mem, seed);
            const uint32_t r2 = NextRandom(mem, seed);
            const uint32_t a = Mul(Add(Add(r1, r1), 0xbf800000u), 0x3f490fdau);
            const uint32_t b = Mul(Add(Add(r2, r2), 0xbf800000u), 0x3e20d97au);
            LookTarget(mem, D, a, b);
        }
    } else if (state == 11) {
        Set(w3 + 28, 1);
    } else if (state == 10) {
        Set(w2 + 124, GeoCall(mem, geometry, 40));
        Set(w2 + 128, Add(GeoCall(mem, geometry, 48), 0x3f4ccccdu - 1u));
        Set(w2 + 132, Sub(GeoCall(mem, geometry, 56), kHalf));
    }
    // Tail: PD channels toward the look target.
    if (F(w3 + 28) != oldState) {
        Set(w2 + 48, 0);
        Set(w2 + 52, 0);
        Set(w2 + 56, 0);
    }
    const uint32_t stiffness = player ? 0x41c80000u : 0x42480000u;
    const uint32_t damping = player ? 0x41200000u : 0x41623d70u;
    const uint32_t ex = GeoCall(mem, geometry, 16);
    const uint32_t ey = Add(GeoCall(mem, geometry, 24), 0x3f4ccccdu - 1u);
    const uint32_t ez = GeoCall(mem, geometry, 32);
    uint32_t dx = Sub(F(w2 + 124), ex), dy = Sub(F(w2 + 128), ey), dz = Sub(F(w2 + 132), ez);
    const uint32_t len2 = Add(Add(Mul(dx, dx), Mul(dy, dy)), Mul(dz, dz));
    if (FpuLt(0x3a83126eu, len2)) {
        const uint32_t inv = FpuRsqrt(kOne, len2, nullptr);
        dz = Mul(dz, inv);
        dx = Mul(dx, inv);
        dy = Mul(dy, inv);
        const uint32_t pitch = Sub(0x3fc90fdau, LibmAsin(FpuNeg(dz)));
        if (FpuLt(0x3f860a90u, pitch)) {
            const uint32_t c866 = 0x3f5db3d7u;
            if (FpuLt(pitch, 0x4046d3f0u)) {
                const uint32_t yaw = Sub(0x3fc90fdau, LibmAtan2(dy, dx));
                const uint32_t s = LibmSin(yaw);
                const uint32_t c = LibmCos(yaw);
                dz = 0xbf000000u;
                dx = Add(Mul(c, 0), Mul(s, c866));
                dy = Add(Mul(FpuNeg(s), 0), Mul(c, c866));
            } else {
                dx = 0;
                dy = c866;
                dz = 0xbf000000u;
            }
        }
        dx = Mul(dx, 0x40200000u);
        dy = Mul(dy, 0x40200000u);
        dz = Mul(dz, 0x40200000u);
    } else {
        dy = 0;
        dz = 0xc0200000u;
        dx = 0;
    }
    const uint32_t tz = Add(dz, ez), tx = Add(dx, ex), ty = Add(dy, ey);
    if (F(w3 + 40) == 1) {
        Set(w2 + 48, 0);
        Set(w0 + 88, tx);
        Set(w2 + 52, 0);
        Set(w0 + 92, ty);
        Set(w2 + 56, 0);
        Set(w0 + 96, tz);
        return;
    }
    const uint32_t v0 = Add(0, Mul(Sub(tx, F(w0 + 88)), stiffness));
    const uint32_t v1 = Add(0, Mul(Sub(ty, F(w0 + 92)), stiffness));
    const uint32_t v2 = Add(0, Mul(Sub(tz, F(w0 + 96)), stiffness));
    Channel(mem, v0, w2 + 48, w0 + 88, damping, Ld(D, 272));
    Channel(mem, v1, w2 + 52, w0 + 92, damping, Ld(D, 272));
    Channel(mem, v2, w2 + 56, w0 + 96, damping, Ld(D, 272));
}

namespace {
// 0x0038cfd8: geometry data of the car (its RaceCarModel entry +10368, vf10 0x00390540 -> [+24] +16), or 0.
// `known` is false when the RaceCarModel virtual has another target.
uint32_t CarGeometryData(const GuestBytes& mem, uint32_t car, bool* known) {
    *known = true;
    const uint32_t a = mem.U32(car + 4);
    if (a == 0) return 0;
    const uint32_t v = mem.U32(a);
    if (v == 0) return 0;
    const uint32_t t0 = mem.U32(v + 96);
    if (t0 == 0) return 0;
    const int32_t n = static_cast<int32_t>(mem.U32(t0));
    for (int32_t k = 0; k < n; ++k) {
        const uint32_t e = mem.U32(mem.U32(t0 + 8) + 4u * static_cast<uint32_t>(k));
        if (mem.U32(e + 24) != car) continue;
        const uint32_t model = mem.U32(e + 10368);
        if (model == 0) continue;
        const uint32_t entry = mem.U32(model + 8) + 80;
        if (mem.U32(entry + 4) != 0x00390540u) {
            *known = false;
            return 0;
        }
        const uint32_t self = model + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem.U16(entry))));
        const uint32_t x = mem.U32(self + 24);   // 0x00450fb0
        return x == 0 ? 0 : mem.U32(x + 16);
    }
    return 0;
}

uint32_t Lcg(const GuestBytes& mem, uint32_t seedAt) {
    const uint32_t s = mem.U32(seedAt) * 0x0900d309u + 1u;
    mem.SetU32(seedAt, s);
    return s;
}
} // namespace

uint32_t CarGeometryDataOf(const GuestBytes& mem, uint32_t car, bool* known) { return CarGeometryData(mem, car, known); }

namespace {
// Geometry object of 0x0038db30 kept in a host buffer: the controller reset reads it only through the CarGeometry
// virtuals (the original builds it in its dead stack frame, outside every compared range).
struct GeoOverlay {
    const GuestBytes* base;
    uint32_t at;
    uint8_t bytes[32];
};
uint8_t* GeoOverlayResolve(const void* ctx, uint32_t a, uint32_t n) {
    auto& o = *const_cast<GeoOverlay*>(static_cast<const GeoOverlay*>(ctx));
    if (a >= o.at && n <= 32 && a - o.at <= 32 - n) return o.bytes + (a - o.at);
    return o.base->At(a, n);
}
// The object 0x0038db30 -> 0x0038dc30 -> 0x0038cfd8 builds: CarGeometry +0, MTRGeometry +4 (+8 = flag for data byte
// 15), SpecialCarGeometry +12, NormalCarGeometry +16 (+20 = flag, +24 = data); +28 = the inner object selected by the
// data byte +2 (`kind`, read even when the data pointer is 0): 10 -> +12, 15 -> +4, anything else -> +16.
void BuildGeometry(uint8_t* b, uint32_t at, uint32_t flag, uint32_t g, uint8_t kind) {
    const uint32_t inner = kind == 10 ? at + 12 : kind == 15 ? at + 4 : at + 16;
    const uint32_t w[8] = {0x0067d7c0u, 0x0067dc70u, kind == 15 ? flag : 0u, 0x0067dae0u, 0x0067d950u, flag, g, inner};
    std::memcpy(b, w, sizeof w);
}
constexpr uint32_t kGeoAt = 0x01fff000u;   // any address: only the overlay resolves it

bool ControllerInitAccepts(const GuestBytes& mem, uint32_t car, uint32_t flag) {
    bool known;
    const uint32_t g = CarGeometryData(mem, car, &known);
    if (!known || mem.missing()) return false;
    if (g == 0) return true;
    if (mem.U32(g + 80) == 0) return false;   // the original reads the mode word through a null data block
    GeoOverlay o{&mem, kGeoAt, {}};
    BuildGeometry(o.bytes, kGeoAt, flag, g, mem.U8(g + 2));
    const GuestBytes geo(&o, &GeoOverlayResolve);
    if (!DriverModeAccepts(geo, kGeoAt) || !DriverGeometryAccepts(geo, kGeoAt)) return false;
    return !geo.missing() && !mem.missing();
}

// 0x00411eb0(w0, w1, w2, w3, n, out0*, out1*).
void GridSide(const GuestBytes& mem, int32_t w0, int32_t w1, int32_t w2, int32_t w3, int32_t n, uint32_t o0, uint32_t o1) {
    if (w0 == 1) {
        int32_t t = n < w3 ? n : w3;
        t = t > 0 ? t + w1 - 1 : w2;
        const int32_t h = t > 0 ? (t - 1) / 2 - 1 : t / 2 - 2;
        mem.SetU32(o0, Mul(FpuCvtSW(static_cast<uint32_t>(h)), kHalf));
        mem.SetU32(o1, (t & 1) != 0 ? kOne : 0xbf800000u);
        return;
    }
    mem.SetU32(o0, 0);
    if (w0 == 4) {
        mem.SetU32(o1, n < 1 ? kOne : 0xbf800000u);
        return;
    }
    mem.SetU32(o1, 0);
}

// 0x00402320(ctrl, car, v): controller reset (ControllerInitAccepts holds).
void ControllerInit(const GuestBytes& mem, uint32_t ctrl, uint32_t car, uint32_t v) {
    const uint32_t A = ctrl + 352, C = ctrl, B = ctrl + 64;
    const auto set = [&](uint32_t a, uint32_t x) { mem.SetU32(a, x); };
    set(ctrl + 868, v);
    bool known;
    const uint32_t g = CarGeometryData(mem, car, &known);
    GeoOverlay o{&mem, kGeoAt, {}};
    BuildGeometry(o.bytes, kGeoAt, mem.U32(ctrl + 864), g, mem.U8(g + 2));
    const GuestBytes geo(&o, &GeoOverlayResolve);
    if (g == 0) {   // 0x0038dc18 == 0
        set(ctrl + 872, 0);
        return;
    }
    set(ctrl + 872, 1);
    const uint32_t p = mem.U32(g + 80);
    const uint32_t b1348 = mem.U8(car + 1348), b1572 = mem.U8(car + 1572);
    const uint32_t mode = DriverMode(geo, kGeoAt);   // 0x00402270
    for (uint32_t k = 0; k < 32; k += 4) {
        set(A + k, 0);
        set(B + k, 0);
    }
    set(A + 40, 0);
    set(A + 44, 0);
    set(B + 40, 0);
    set(B + 44, 0);
    set(A + 48, 0);
    const uint32_t w = car + 4224;
    GridSide(mem, static_cast<int32_t>(mem.U32(w)), static_cast<int32_t>(mem.U32(w + 4)), static_cast<int32_t>(mem.U32(w + 8)),
             static_cast<int32_t>(mem.U32(w + 12)), static_cast<int32_t>(b1572), A + 32, A + 36);
    set(B + 32, 0);
    set(B + 36, 0);
    GeometryLookPoint(geo, kGeoAt, A + 88, A + 92, A + 96, 0, 0);
    set(B + 48, 0);
    set(B + 52, 0);
    set(B + 56, 0);
    set(A + 52, 0);
    set(A + 56, 0x3e999999u);
    set(A + 60, 0x3e999999u);
    bool commonZero = true;
    if (mem.U16(p + 106) == 1) {
        set(A + 72, 0xbfc90fdau);
        set(A + 76, 0x3fc90fdau);
        set(A + 180, 0);
    } else if (mode == 3) {
        set(A + 72, 0xc016cbe3u);
        set(A + 76, 0x4016cbe3u);
        set(A + 180, 0xbf8cbe4bu);
        set(A + 172, 0);
        set(A + 176, 0);
        set(A + 204, 0xbfc90fdau);
        set(A + 220, 0xbfc90fdau);
        commonZero = false;
    } else if (mode == 5) {
        // Lower bound -1.0998; upper bound = 0x00423450: pi/2 - asin(clamp(n . s)) with s = data +88..+96 and n the
        // normalised (0, +20, -(+16)) of the data block, or the vector 0x00622b10 when +16 is 0.
        const uint32_t sv[3] = {mem.U32(p + 88), mem.U32(p + 92), mem.U32(p + 96)};
        uint32_t nv[3];
        if (FpuEq(mem.U32(p + 16), 0)) {
            for (uint32_t k = 0; k < 3; ++k) nv[k] = mem.U32(0x00622b10u + 4 * k);
        } else {
            const uint32_t x = 0, y = mem.U32(p + 20), z = FpuNeg(mem.U32(p + 16));
            const uint32_t len2 = Add(Add(Mul(x, x), Mul(y, y)), Mul(z, z));
            const uint32_t inv = FpuRsqrt(kOne, len2, nullptr);
            nv[0] = Mul(x, inv);
            nv[1] = Mul(y, inv);
            nv[2] = Mul(z, inv);
        }
        set(A + 72, 0xbf8cbe4bu);
        const uint32_t dot = Add(Add(Mul(nv[0], sv[0]), Mul(nv[1], sv[1])), Mul(nv[2], sv[2]));
        set(A + 76, Sub(0x3fc90fdau, LibmAsin(FpuMin(FpuMax(dot, 0xbf800000u), kOne))));
        set(A + 180, 0);
    } else if (mode == 4) {
        set(A + 72, 0xc0490fdau);
        set(A + 76, 0x40490fdau);
        set(A + 180, 0xbfc90fdau);
    } else {
        set(A + 72, 0xbf8cbe4bu);
        set(A + 76, 0x3f8cbe4bu);
        set(A + 180, 0xbf5f66f1u);
    }
    if (commonZero) {
        set(A + 172, 0);
        set(A + 176, 0);
        set(A + 204, 0);
        set(A + 220, 0);
    }
    set(B + 152, mem.U32(A + 72));
    set(B + 156, mem.U32(A + 76));
    set(A + 64, mem.U32(A + 72));
    set(A + 68, mem.U32(A + 76));
    set(A + 80, kOne);
    set(A + 84, kOne);
    set(A + 140, 0);
    set(A + 144, 0);
    set(C + 24, 0);
    set(C + 28, 0);
    set(C + 32, 0xffffffffu);
    set(C + 36, (b1348 * 131u + mem.U32(ctrl + 864) * 8161u + 1619u) * 0x0900d309u + 1u);
    set(C + 40, 1);
    set(C + 44, 0);
    set(C + 0, b1572);
    set(C + 4, b1572);
    for (uint32_t k = 8; k <= 20; k += 4) set(C + k, 0);
    set(C + 48, 0);   // 0x00386030 / 0x003860b0: bytes 0..3
    set(C + 52, 0);
    set(B + 72, mem.U32(car + 1608));
    set(B + 76, mem.U32(car + 1616));
    set(B + 80, FpuNeg(mem.U32(car + 1612)));
    for (uint32_t off : {84u, 88u, 92u, 100u, 104u}) set(B + off, 0);
    const uint8_t* c = mem.At(car, 0x10a0);
    uint8_t q[16], vec[16], r[16];
    GeoEulerQuat(q, CarLerp(c, 0x8bc, 0x66c, 0), CarLerp(c, 0x8c4, 0x674, 0), FpuNeg(CarLerp(c, 0x8c0, 0x670, 0)));
    for (int k = 0; k < 3; ++k) St(vec, 4 * static_cast<uint32_t>(k), DriverGeometryQuery(geo, kGeoAt, k, 0));
    St(vec, 12, 0);
    GeoQuatRotate(q, r, vec);   // 0x00421e50
    set(B + 60, Add(PosX(c), Ld(r, 0)));
    set(B + 64, Add(PosY(c), Ld(r, 4)));
    set(B + 68, Add(PosZ(c), Ld(r, 8)));
    set(B + 96, mem.U32(B + 64));
    for (uint32_t off : {108u, 112u, 116u, 120u}) set(B + off, 0);
    set(B + 124, mem.U32(A + 88));
    set(B + 128, mem.U32(A + 92));
    set(B + 132, mem.U32(A + 96));
    set(B + 136, 0);
    set(B + 140, 0);
    set(B + 144, mem.U32(A + 72));
    set(B + 148, mem.U32(A + 76));
    set(B + 160, 0);
    set(B + 164, 0);
    set(B + 168, kOne);
    for (uint32_t k = 0; k < 4; ++k) set(B + 4 * (k + 43), 0);   // 0x00386468 / 0x00386480
    set(A + 100, kHalf);
    if (mode == 5) {   // 0x00402e88: hand anchors from the geometry data (NormalCarGeometry virtuals +88..+256, $f12 = 0)
        const bool shifted = mem.U32(ctrl + 864) != 0;   // inner +4: the 0x0038cde8 / 0x0038ce98 / 0x0038cf38 offsets
        const auto anchor = [&](int k) {   // +88 / +96 / +104
            const uint32_t base = mem.U32(p + 4 * static_cast<uint32_t>(k));
            return shifted ? Add(base, GeometryOffset(mem, p, k)) : base;
        };
        uint32_t f23 = mem.U32(p + 12);
        uint32_t f20 = FpuNeg(f23);
        uint32_t f25 = mem.U32(p + 16);
        uint32_t f24 = mem.U32(p + 20);
        f20 = Mul(f20, anchor(0));
        const uint32_t f21 = Mul(f25, anchor(1));
        const uint32_t f0 = Mul(f24, anchor(2));
        f20 = Sub(f20, f21);
        f20 = Sub(f20, f0);
        f23 = Mul(f23, mem.U32(p + 76));
        f25 = Mul(f25, mem.U32(p + 80));
        f24 = Mul(f24, mem.U32(p + 84));
        set(A + 112, 0);
        f23 = Add(f23, f25);
        f23 = Add(f23, f24);
        f23 = Add(f23, f20);
        set(A + 116, Sub(mem.U32(p + 100), Add(mem.U32(p + 24), mem.U32(kGlobalObject + 104))));
        set(A + 120, 0);
        set(A + 124, Sub(f23, 0x3d23d70au));
    } else {
        for (uint32_t off : {112u, 116u, 120u, 124u}) set(A + off, 0);
    }
    set(A + 128, kOne);
    set(A + 132, kOne);
    set(A + 136, 0);
    for (uint32_t off : {188u, 192u, 196u}) set(B + off, 0);
    set(A + 148, 0);
    set(B + 200, 0);
    set(A + 152, kHalf);
    set(B + 204, 0);
    set(A + 168, 0);
    set(B + 220, 0);
    set(A + 104, 0);
    for (uint32_t off : {208u, 212u, 216u}) set(B + off, 0);
    set(A + 184, 0);
    set(B + 224, 0);
    set(A + 108, mode == 1 ? 0x3fc90fdau : 0u);
    set(A + 188, mode == 1 ? kHalf : kOne);
    for (uint32_t off : {192u, 196u, 200u}) set(A + off, 0);
    set(B + 228, 0);
    set(B + 232, 0);
    for (uint32_t off : {208u, 212u, 216u}) set(A + off, 0);
    set(B + 236, 0);
    set(B + 240, 0);
    set(A + 224, 0);
    set(B + 244, mem.U32(kGlobalObject + 116));   // 0x0044f4c0 is never 0 -> 0x0044fa20
    set(B + 248, 0);
    set(A + 228, 0x3dccccccu);
    set(A + 232, 0x3dccccccu);
    set(B + 252, 0);
    set(B + 256, 0);
}

// 0x0035a458(car): 0x0035a080(car +0x10) - spec entry (0x00359510) byte 0 == 1 or parameter byte +0x32 == 6.
bool ControllerAltPath(const GuestBytes& mem, uint32_t car) {
    const uint32_t prm = mem.U32(car + 0x10);
    if (mem.U8(0x00620478u + 84u * mem.U8(prm + 0x30)) == 1) return true;
    return mem.U8(prm + 0x32) == 6;
}
} // namespace

bool CarControllersResetAccepts(const GuestBytes& mem, uint32_t car) {
    if (ControllerAltPath(mem, car) || mem.missing()) return false;   // 0x00401148: not ported
    return ControllerInitAccepts(mem, car, 0) && ControllerInitAccepts(mem, car, 1);
}

uint32_t DriverGeometryCall(const GuestBytes& mem, uint32_t geometry, uint32_t offset) { return GeoCall(mem, geometry, offset); }

uint32_t DriverGeometryKind(const GuestBytes& mem, uint32_t geometry) { return static_cast<uint32_t>(KindOf(mem, geometry)); }

uint32_t DriverGeometryOther(const GuestBytes& mem, uint32_t geometry, uint32_t offset, uint32_t* v0) {
    uint32_t f0, r;
    OtherGeoCall(mem, geometry, KindOf(mem, geometry), offset, &f0, &r);
    if (v0 != nullptr) *v0 = r;
    return f0;
}

void DriverGridSide(const GuestBytes& mem, int32_t w0, int32_t w1, int32_t w2, int32_t w3, int32_t n, uint32_t out0, uint32_t out1) {
    GridSide(mem, w0, w1, w2, w3, n, out0, out1);
}

bool CarControllersReset(const GuestBytes& mem, uint32_t car, uint32_t v) {
    if (!CarControllersResetAccepts(mem, car)) return false;
    const uint32_t x = car + 2464;   // 0x003f71a0 -> 0x00386b80(car +0x9a0, car, v)
    for (uint32_t k = 0; k < 2; ++k) {
        const uint32_t ctrl = x + 880 * k;
        mem.SetU32(ctrl + 864, k);
        mem.SetU32(ctrl + 876, x);
        ControllerInit(mem, ctrl, car, v);   // 0x003868e0 -> 0x00402320
    }
    return !mem.missing();
}

namespace {
// Geometry object (as BuildGeometry) plus a driver-block stub whose +20 points at it, for the up-front checks.
struct CtrlOverlay {
    const GuestBytes* base;
    uint32_t at;
    uint8_t bytes[64];
};
uint8_t* CtrlOverlayResolve(const void* ctx, uint32_t a, uint32_t n) {
    auto& o = *const_cast<CtrlOverlay*>(static_cast<const CtrlOverlay*>(ctx));
    if (a >= o.at && n <= 64 && a - o.at <= 64 - n) return o.bytes + (a - o.at);
    return o.base->At(a, n);
}

// 0x00459178: geometry class of the data byte +2 (0 -> 0, 0x10 / 0x11 -> 2, 0x20 / 0x21 -> 1, anything else -> 3).
uint32_t GeometryClass(uint8_t b) {
    if (b == 0) return 0;
    if (b == 0x10 || b == 0x11) return 2;
    if (b == 0x20 || b == 0x21) return 1;
    return 3;
}

// The branch words of 0x00403260's frame (+392 / +396 / +400 / +404): which channel groups run.
struct CtrlFlags {
    uint8_t byte = 0;
    uint32_t cls = 0;
    bool s98 = true, s94 = true, s90 = true, s8c = false;
};
CtrlFlags FlagsOf(uint8_t byte, bool second) {
    CtrlFlags f;
    f.byte = byte;
    f.cls = GeometryClass(byte);
    if (f.cls == 2) {
        f.s94 = false;
        f.s8c = true;
    } else if (f.cls == 1) {
        f.s98 = f.s94 = f.s90 = false;
    }
    if (second) f.s98 = f.s94 = false;   // driver block +284 (controller k = 1)
    return f;
}
} // namespace

bool CarControllerAccepts(const GuestBytes& mem, uint32_t ctrl, uint32_t car) {
    bool known;
    const uint32_t g = CarGeometryData(mem, car, &known);
    if (!known || g == 0 || mem.missing()) return false;
    if (mem.U32(g + 80) == 0) return false;
    const uint32_t flag = mem.U32(ctrl + 864);
    CtrlOverlay o{&mem, kGeoAt, {}};
    BuildGeometry(o.bytes, kGeoAt, flag, g, mem.U8(g + 2));
    const uint32_t stub = kGeoAt + 32;
    std::memcpy(o.bytes + 32 + 20, &kGeoAt, 4);
    const GuestBytes geo(&o, &CtrlOverlayResolve);
    if (!DriverGeometryAccepts(geo, kGeoAt) || !DriverModeAccepts(geo, kGeoAt) || !DriverIntentAccepts(geo, stub)) return false;
    // CarGeometry vf46 / vf47 (+0x170 / +0x178) -> NormalCarGeometry 0x0038db18 / 0x0038db20 (both return 0); the
    // Special / MTR targets are checked by KindOf.
    const GeoKind kind = KindOf(geo, kGeoAt);
    if (kind == GeoKind::Unknown) return false;
    if (kind == GeoKind::Normal) {
        const uint32_t vf[2][3] = {{368, 0x0038e738u, 0x0038db18u}, {376, 0x0038e768u, 0x0038db20u}};
        for (const auto& e : vf) {
            uint32_t self, inner;
            if (VTarget(geo, kGeoAt, e[0], &self) != e[1]) return false;
            if (VTarget(geo, geo.U32(self + 28), e[0], &inner) != e[2]) return false;
        }
    }
    if (mem.U32(ctrl + 872) == 0 && !ControllerInitAccepts(mem, car, flag)) return false;   // 0x00402320 first
    const CtrlFlags f = FlagsOf(mem.U8(g + 2), flag != 0);
    if (f.byte != 0 && f.s98 && !CtrlClass3Accepts(geo, stub)) return false;
    return !geo.missing() && !mem.missing();
}

bool CarController(const GuestBytes& mem, uint32_t ctrl, uint32_t car, uint32_t sp, DriverVu0* vu) {
    if (!CarControllerAccepts(mem, ctrl, car)) return false;
    bool known;
    const uint32_t g = CarGeometryData(mem, car, &known);
    const uint32_t f = sp - 544;
    // Accessor wrappers (0x00385470 / 0x00385ec8 / 0x00386148 / 0x00386660).
    mem.SetU32(f + 16, ctrl + 352);
    mem.SetU32(f + 20, ctrl + 608);
    mem.SetU32(f + 24, ctrl);
    mem.SetU32(f + 28, ctrl + 64);
    mem.SetU32(f + 32, car + 4224);
    mem.SetU32(f + 36, car + 4224);
    // CarGeometry object at f + 48 (0x0038db30 -> 0x0038dc30 -> 0x0038cfd8).
    const uint32_t geom = f + 48;
    const uint32_t flag864 = mem.U32(ctrl + 864);
    {
        uint8_t b[32];
        BuildGeometry(b, geom, flag864, g, mem.U8(g + 2));
        for (uint32_t k = 0; k < 8; ++k) mem.SetU32(geom + 4 * k, Ld(b, 4 * k));
    }
    mem.SetU32(f + 0, flag864 != 0 ? 1u : 0u);
    const uint32_t d = f + 80;
    const uint32_t w[5] = {f + 16, f + 20, f + 28, f + 24, f + 32};
    if (!DriverSetup(mem, d, car, w, geom, flag864 != 0 ? 1u : 0u)) return false;
    if (mem.U32(ctrl + 872) == 0) {   // 0x00402320, then +872 = 1
        ControllerInit(mem, ctrl, car, mem.U32(ctrl + 868));
        mem.SetU32(ctrl + 872, 1);
    }
    const CtrlFlags fl = FlagsOf(mem.U8(g + 2), mem.U32(d + 284) != 0);
    if (fl.byte == 0) return !mem.missing();
    const uint32_t mode = DriverMode(mem, geom);   // 0x00402270
    const bool is3 = mode == 3, is4 = mode == 4, is5 = mode == 5, s78 = is3 || is4 || is5;
    const uint32_t p = mem.U32(g + 80);
    const uint32_t s6 = (mem.U16(p + 106) == 1 || is4 || is5) ? 0u : 1u;
    // 0x00407208: controller +608 <- +352 (64 words).
    for (uint32_t k = 0; k < 64; ++k) mem.SetU32(ctrl + 608 + 4 * k, mem.U32(ctrl + 352 + 4 * k));
    const uint32_t dt = mem.U32(d + 272);
    const uint32_t seed = f + 384;
    mem.SetU32(seed, mem.U32(ctrl + 36));
    const uint32_t A = ctrl + 352, B = ctrl + 64, C = ctrl;
    if (mem.U32(C + 40) == 1) {
        mem.SetU32(B + 16, 0);
        mem.SetU32(B + 96, mem.U32(d + 180));
    }
    const uint32_t steerAvg = DriverSteer(mem, d, s6);
    const uint32_t steer = mem.U32(A + 52);
    const uint64_t intentMode = mode == 1 ? 2u : (is3 || is4) ? 1u : (mem.U32(ctrl + 868) == 1 ? 1u : 0u);
    DriverIntent(mem, d, intentMode, seed, vu);
    uint32_t s84 = 0;
    if (fl.s90) {
        const bool small = static_cast<uint32_t>(fl.byte) - 1u < 2u || fl.cls == 2;
        s84 = CtrlBodyLean(mem, d, small ? 0x3db2b8c1u : 0x3e860a90u, small ? 0x3cb2b8c1u : 0x3d32b8c1u) != 0 ? 1u : 0u;   // 0x004043c8
        if (CtrlHeadRoll(mem, d, s78 ? 0x3edf66f1u : 0x3d8efa34u) != 0) s84 = 1;   // 0x00404890
        CtrlSeat(mem, d);                                                          // 0x004051e0
    }
    if (is3) {
        DriverMode3(mem, d);   // 0x00412c78
    } else if (is4) {
        DriverMode4(mem, d);   // 0x00413fc8
    } else if (is5) {
        DriverMode5(mem, d);   // 0x00414130
    } else if (!fl.s98) {      // 0x00414578
        mem.SetU32(A + 28, 0);
        mem.SetU32(A + 48, 0);
        mem.SetU32(A + 32, 0);
        mem.SetU32(A + 36, 0);
    } else {
        CtrlBoardingUpdate(mem, d);   // 0x00411fb0
    }
    // CarGeometry vf47 / vf46 (+0x178 / +0x170): 0 / 0 for NormalCarGeometry, 1 / 1 for MTRGeometry, 0 / 1 for
    // SpecialCarGeometry.
    const GeoKind kind = KindOf(mem, geom);
    const auto vf4x = [&](uint32_t off) -> uint32_t {
        if (kind == GeoKind::Normal) return 0;
        uint32_t f0, v0;
        OtherGeoCall(mem, geom, kind, off, &f0, &v0);
        return v0;
    };
    if (fl.s94) {
        if (vf4x(376) != 1 && !s78) CtrlPedalA(mem, d);   // 0x00405470
    }
    if (fl.s94) {
        if (vf4x(368) != 1 && !s78) CtrlPedalB(mem, d);   // 0x00405668
    }
    if (fl.s94 && s78) CtrlHeadTilt(mem, d);   // 0x00405800
    if (fl.s90) {
        CtrlBlink(mem, d, s84, seed);   // 0x00405c68
        CtrlBounce(mem, d, seed);       // 0x004060a8
    }
    if (fl.s98) {
        const uint32_t f20 = Mul(mem.U32(B + 172), dt);   // 0x00386468(w2, 0)
        uint32_t word = mem.U32(C + 48);                    // 0x003860b0 twice: bytes 2 / 3 <- bytes 0 / 1
        word = (word & 0xff00ffffu) | (static_cast<uint32_t>(mem.U8(C + 48)) << 16);
        mem.SetU32(C + 48, word);
        word = (mem.U32(C + 48) & 0x00ffffffu) | (static_cast<uint32_t>(mem.U8(C + 49)) << 24);
        mem.SetU32(C + 48, word);
        if (is3) DriverArmsSweep(mem, d, steer, f20, steerAvg, s6);          // 0x00410b70
        else if (is4) DriverArmsHold(mem, d, steer, f20, steerAvg, s6);      // 0x00410880
        else if (is5) DriverArmsServoSingle(mem, d, steer, f20, steerAvg);   // 0x00410630
        else DriverArmsServo(mem, d, steer, f20, steerAvg, s6);              // 0x00410e60
        if (s6 == 1 && !s78) CtrlLookSwitch(mem, d, 1);                      // 0x00411150
    }
    if (s78) {
        CtrlHandWeightsFixed(mem, d);   // 0x004065b8
    } else if (fl.s98 && vf4x(368) != 1) {
        CtrlHandWeights(mem, d);        // 0x00406388
    } else {
        mem.SetU32(A + 56, 0x3dccccccu);
        mem.SetU32(A + 60, 0x3dccccccu);
    }
    if (fl.s90) CtrlModeTimer(mem, d);    // 0x00406c30
    if (fl.s98) CtrlHandSpread(mem, d);   // 0x004053a8
    if (FpuLt(0, mem.U32(B + 120))) mem.SetU32(B + 120, Sub(mem.U32(B + 120), Mul(dt, 0x3e800000u)));
    if (FpuLt(0x3ea0d97au, FpuAbs(steer))) mem.SetU32(B + 120, kOne);
    if (fl.s98 && !fl.s8c) {
        if (is5) CtrlBlendSingle(mem, d);   // 0x00411570
        else CtrlBlendPair(mem, d);         // 0x004113b8
    }
    if (s78) CtrlSteerArm(mem, d);   // 0x00406650
    if (FpuLt(0x3ea0d97au, FpuAbs(mem.U32(d + 280)))) Lcg(mem, seed);
    if (mem.U32(d + 284) != 0) {
        if (FpuLt(kHalf, mem.U32(A + 20))) Lcg(mem, seed);
    } else if (FpuLt(kHalf, mem.U32(A + 24))) {
        Lcg(mem, seed);
    }
    mem.SetU32(ctrl + 36, Lcg(mem, seed));
    if (mem.U32(ctrl + 40) == 1) mem.SetU32(ctrl + 40, 0);
    const uint32_t copies[9][2] = {{84, 208}, {88, 212}, {92, 216}, {72, 192}, {76, 196}, {80, 200}, {60, 176}, {64, 180}, {68, 184}};
    for (const auto& cp : copies) mem.SetU32(B + cp[0], mem.U32(d + cp[1]));
    return !mem.missing();
}

} // namespace gt4::game
