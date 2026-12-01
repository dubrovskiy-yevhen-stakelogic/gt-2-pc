#include "game/physics/car_driver_class3.h"
#include "game/physics/car_driver_modes.h"

#include <cstring>

#include "ee/fpu.h"
#include "game/physics/car_driver.h"
#include "game/physics/gearbox.h"

namespace gt4::game {

namespace {
using namespace gt4::ee;

inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kFive = 0x40a00000u;
constexpr uint32_t kGlobal = 0x00846468u;     // 0x0044f4c0
constexpr uint32_t kLean = 0x3f490fdau;       // 0x0044fc70
constexpr uint32_t kSway = 0x3d0efa35u;       // 0x0044fc88
constexpr uint32_t kCarSize = 0x10a0u, kSpecSize = 0x10e0u;

// Host stack locals of a caller exposed at a fake guest address (outside EE memory) so that callees taking pointers
// can read / write them through a GuestBytes; every other address goes to the base view.
template <uint32_t N>
struct Frame {
    const GuestBytes* base;
    uint32_t at;
    uint8_t bytes[N];
};
template <uint32_t N>
uint8_t* FrameResolve(const void* ctx, uint32_t a, uint32_t n) {
    auto& f = *const_cast<Frame<N>*>(static_cast<const Frame<N>*>(ctx));
    if (a >= f.at && n <= N && a - f.at <= N - n) return f.bytes + (a - f.at);
    return f.base->At(a, n);
}
constexpr uint32_t kBoardingFrame = 0xfff00000u;   // 0x00412018 sp
constexpr uint32_t kWalkFrame = 0xfff01000u;       // 0x00411628 sp

// Virtual call target and adjusted `this` of entry `offset` of the object's vtable ({s16 adjust, u32 function}).
uint32_t VTarget(const GuestBytes& mem, uint32_t object, uint32_t offset, uint32_t* self) {
    const uint32_t entry = mem.U32(object) + offset;
    *self = object + static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(mem.U16(entry))));
    return mem.U32(entry + 4);
}

// CarGeometry (outer) -> NormalCarGeometry (inner, outer +28) targets of this group.
struct GeoEntry {
    uint32_t offset, outer, inner;
};
constexpr GeoEntry kGeo[] = {{0x10, 0x0038dd08u, 0x0038d2d8u},
                             {0x58, 0x0038deb8u, 0x0038d610u},
                             {0x90, 0x0038e008u, 0x0038d818u},
                             {0x108, 0x0038e4c8u, 0x0038da08u}};

// Inner `this` of the CarGeometry virtual at `offset` (CtrlClass3Accepts holds).
uint32_t GeoInner(const GuestBytes& mem, uint32_t geometry, uint32_t offset) {
    uint32_t self;
    VTarget(mem, geometry, offset, &self);   // 0x0038dd08 / ...: a1 = this +28, inner virtual of the same slot
    const uint32_t in = mem.U32(self + 28);
    uint32_t inner;
    VTarget(mem, in, offset, &inner);
    return inner;
}

uint32_t GeoData(const GuestBytes& mem, uint32_t inner) {   // 0x0038d0c0
    const uint32_t v = mem.U32(inner + 8);
    return v == 0 ? 0 : mem.U32(v + 80);
}

// 0x0038cde8(inner): p[196] - p[52], or -p[52] + -p[52] when p[196..204] are all 0.
uint32_t GeoOffset0(const GuestBytes& mem, uint32_t p) {
    if (FpuEq(mem.U32(p + 196), 0) && FpuEq(mem.U32(p + 200), 0) && FpuEq(mem.U32(p + 204), 0)) {
        const uint32_t n = FpuNeg(mem.U32(p + 52));
        return Add(n, n);
    }
    return Sub(mem.U32(p + 196), mem.U32(p + 52));
}

// vf +0x58 -> 0x0038d610: p[0] (inner +4 == 0) or p[0] + 0x0038cde8.
// Special / MTR inner objects (car_driver.h DriverGeometryKind 1 / 2) take DriverGeometryOther.
bool OtherKind(const GuestBytes& mem, uint32_t geometry) {
    const uint32_t k = DriverGeometryKind(mem, geometry);
    return k == 1 || k == 2;
}
uint32_t GeoVf58(const GuestBytes& mem, uint32_t geometry) {
    if (OtherKind(mem, geometry)) return DriverGeometryOther(mem, geometry, 0x58, nullptr);
    const uint32_t inner = GeoInner(mem, geometry, 0x58);
    if (mem.U32(inner + 4) == 0) return mem.U32(GeoData(mem, inner));
    const uint32_t p = GeoData(mem, inner);
    const uint32_t off = GeoOffset0(mem, p);
    return Add(mem.U32(p), off);
}
// vf +0x90 -> 0x0038d818: p[76].
uint32_t GeoVf90(const GuestBytes& mem, uint32_t geometry) {
    if (OtherKind(mem, geometry)) return DriverGeometryOther(mem, geometry, 0x90, nullptr);
    return mem.U32(GeoData(mem, GeoInner(mem, geometry, 0x90)) + 76);
}
// vf +0x108 -> 0x0038da08: 0 for data byte +2 in {0, 15, 16, 17, 32}, else 1.
uint32_t GeoVf108(const GuestBytes& mem, uint32_t geometry) {
    if (OtherKind(mem, geometry)) {
        uint32_t v0 = 0;
        DriverGeometryOther(mem, geometry, 0x108, &v0);
        return v0;
    }
    const uint32_t g = mem.U32(GeoInner(mem, geometry, 0x108) + 8);   // 0x0038d0b8
    const uint8_t c = mem.U8(g + 2);
    return (c == 0 || c == 15 || c == 16 || c == 17 || c == 32) ? 0u : 1u;
}

// Wrapper contents of the driver block.
struct Blocks {
    uint32_t A, B, C, W;
};
Blocks BlocksOf(const GuestBytes& mem, uint32_t d) {
    return {mem.U32(mem.U32(d + 0)), mem.U32(mem.U32(d + 8)), mem.U32(mem.U32(d + 12)), mem.U32(mem.U32(d + 16))};
}

// 0x00386030(w3, i, v): byte i (0 / 1) of the word C+48 = v.
void SetLookByte(const GuestBytes& mem, uint32_t C, uint32_t i, uint32_t v) {
    const uint32_t b = v & 0xffu;
    const uint32_t w = mem.U32(C + 48);
    if (i == 0) mem.SetU32(C + 48, (w & 0xffffff00u) | b);
    else mem.SetU32(C + 48, (w & 0xffff00ffu) | (b << 8));
}

// min(max(1 - v, 0), 1) of 0x00412360 / 0x00412688.
uint32_t Flip(uint32_t v) { return FpuMin(FpuMax(Sub(kOne, v), 0), kOne); }
} // namespace

uint32_t DriverBodySpeedSmall(const GuestBytes& mem, uint32_t d) {
    const uint32_t v = mem.U32(d + 248);
    if (!FpuLt(0xbe0e38e3u, v)) return 0;
    return FpuLt(v, 0x3e0e38e3u) ? 1u : 0u;
}

uint32_t DriverTimerIdle(const GuestBytes& mem, uint32_t d) {
    const uint32_t B = mem.U32(mem.U32(d + 8));
    return FpuLt(0, mem.U32(B + 120)) ? 0u : 1u;   // 0x00386398
}

void CtrlShiftHints(const GuestBytes& mem, uint32_t carAddress, uint32_t up, uint32_t down, uint32_t over, uint32_t gearOut) {
    const uint8_t* car = mem.At(carAddress, kCarSize);
    uint32_t specAddress;
    std::memcpy(&specAddress, car + 16, 4);
    const uint8_t* spec = mem.At(specAddress, kSpecSize);
    uint32_t f;
    std::memcpy(&f, car + 1848, 4);
    const int32_t rpm = static_cast<int32_t>(FpuCvtWS(f));   // 0x00350f30
    const int32_t gears = spec[566];
    const int32_t gear = car[1572];
    // 0x00343be0(car) (car[1574] == 1): result unused.
    uint32_t throttle, brake, v56, v60;
    std::memcpy(&throttle, car + 1420, 4);   // 0x00344698
    std::memcpy(&brake, car + 1424, 4);      // 0x003446a0
    std::memcpy(&v56, car + 56, 4);
    std::memcpy(&v60, car + 60, 4);
    // c.lt.s +60, +56; bc1fl (delay slot $f0 = +56 only when the branch is taken): the smaller one.
    const uint32_t v = FpuLt(v60, v56) ? v60 : v56;
    const int64_t target = PhysGearForSpeed(car, spec, v);   // 0x0036bf68
    if (gearOut != 0) mem.SetU32(gearOut, static_cast<uint32_t>(target));
    int32_t upRpm;
    if (gear == 0 || gear == gears) upRpm = 99999;
    else upRpm = PhysUpshiftRpm(car, spec);   // 0x0036bee0(car, gear)
    int32_t downRpm = -99999;
    if (!(gear < 2)) downRpm = PhysDownshiftRpm(car, spec, gear);   // 0x0036bf28
    if (gear == 1) {
        if (upRpm - 1000 < rpm && FpuLt(0x3e4ccccc, throttle)) mem.SetU32(up, static_cast<uint32_t>(gear));
    } else {
        if (upRpm - 300 < rpm && FpuLt(0x3f333333, throttle)) mem.SetU32(up, 1);
    }
    bool hint;
    if (gear == target) {
        hint = rpm < downRpm - 1000;
    } else if (FpuLt(0, throttle)) {
        hint = rpm < downRpm;
    } else if (FpuEq(brake, 0)) {
        hint = rpm < downRpm + 500;
    } else {
        if (rpm < downRpm + 1000) mem.SetU32(down, 1);
        if (target > 0 && target < gear) mem.SetU32(over, 1);
        return;
    }
    if (hint) mem.SetU32(down, 1);
}

uint32_t CtrlWalkToSide(const GuestBytes& base, uint32_t dt, int32_t w0, int32_t w1, int32_t w2, int32_t w3, int32_t n,
                        uint32_t px, uint32_t py, uint32_t pvx, uint32_t pvy, uint32_t timer, uint32_t outA, uint32_t outB) {
    Frame<8> frame{&base, kWalkFrame, {}};
    const GuestBytes mem(&frame, &FrameResolve<8>);
    uint32_t damping = 0;
    if (!FpuLt(FpuAbs(mem.U32(py)), 0x3f400000u)) damping = 0x40400000u;   // 0x0044fc60
    DriverGridSide(mem, w0, w1, w2, w3, n, kWalkFrame, kWalkFrame + 4);   // 0x00411eb0 -> sp+0 / sp+4
    const uint32_t gx = mem.U32(kWalkFrame), gy = mem.U32(kWalkFrame + 4);
    uint32_t accX = 0, accY = 0;   // sp+16 / sp+32
    mem.SetU32(outA, 0);
    mem.SetU32(outB, 0);
    uint32_t x = mem.U32(px);
    const uint32_t y0 = mem.U32(py);
    const uint32_t dx = Sub(gx, x);
    const uint32_t dy = Sub(gy, y0);
    bool reload = true;   // 0x00411828 reloads *x before 0x0041182c
    if (FpuEq(x, gx)) {
        if (FpuLt(0, dy)) mem.SetU32(outA, FpuNeg(kLean));
        else if (FpuLt(dy, 0)) mem.SetU32(outA, kLean);
        else reload = false;
    } else if (FpuEq(y0, 0)) {
        if (FpuLt(0, dx)) mem.SetU32(outB, FpuNeg(kSway));
        else if (FpuLt(dx, 0)) mem.SetU32(outB, kSway);
        else reload = false;
    } else if (FpuLt(0, y0)) {
        mem.SetU32(outA, kLean);
    } else if (FpuLt(y0, 0)) {
        mem.SetU32(outA, FpuNeg(kLean));
    } else {
        reload = false;
    }
    if (reload) x = mem.U32(px);
    if (FpuEq(x, gx) && FpuEq(mem.U32(py), gy)) {
        mem.SetU32(timer, 0);
        return 1;
    }
    if (FpuLt(mem.U32(timer), kOne)) {
        const uint32_t step = Mul(mem.U32(kGlobal + 52), dt);
        mem.SetU32(timer, Add(mem.U32(timer), step));
        return 0;
    }
    // Speed step on y: acceleration a (+-G+44), damping on *vy, limit G+36; *y += *vy * dt.
    const auto moveY = [&](uint32_t a) {
        accY = Add(accY, a);
        const uint32_t vmax = mem.U32(kGlobal + 36);
        const uint32_t lim = Mul(vmax, vmax);
        accY = Sub(accY, Mul(mem.U32(pvy), damping));
        mem.SetU32(pvy, Add(mem.U32(pvy), Mul(accY, dt)));
        const uint32_t v = mem.U32(pvy);
        if (FpuLt(lim, Mul(v, v))) mem.SetU32(pvy, FpuLt(0, v) ? vmax : FpuNeg(vmax));
        mem.SetU32(py, Add(mem.U32(py), Mul(mem.U32(pvy), dt)));
        accY = 0;
    };
    // Same on x without damping (G+40, limit G+32).
    const auto moveX = [&](uint32_t a) {
        accX = Add(accX, a);
        const uint32_t vmax = mem.U32(kGlobal + 32);
        mem.SetU32(pvx, Add(mem.U32(pvx), Mul(accX, dt)));
        const uint32_t lim = Mul(vmax, vmax);
        const uint32_t v = mem.U32(pvx);
        if (FpuLt(lim, Mul(v, v))) mem.SetU32(pvx, FpuLt(0, v) ? vmax : FpuNeg(vmax));
        mem.SetU32(px, Add(mem.U32(px), Mul(mem.U32(pvx), dt)));
        accX = 0;
    };
    // 0x00411e54: stop on y at `at`.
    const auto clampY = [&](uint32_t at) {
        accY = 0;
        mem.SetU32(pvy, 0);
        mem.SetU32(py, at);
    };
    // 0x00411a60: arrived on y.
    const auto arriveY = [&](uint32_t at) {
        mem.SetU32(pvy, 0);
        mem.SetU32(py, at);
        mem.SetU32(timer, 0);
        return 1u;
    };
    if (FpuEq(x, gx)) {
        if (FpuLt(0, dy)) {
            moveY(mem.U32(kGlobal + 44));
            const uint32_t y = mem.U32(py), t = mem.U32(kWalkFrame + 4);
            if (FpuLe(t, y)) return arriveY(t);
            if (FpuLt(y, 0xbf800000u)) clampY(0xbf800000u);
            return 0;
        }
        if (!FpuLt(dy, 0)) return 0;
        moveY(FpuNeg(mem.U32(kGlobal + 44)));
        const uint32_t y = mem.U32(py), t = mem.U32(kWalkFrame + 4);
        if (FpuLe(y, t)) return arriveY(t);
        if (FpuLt(kOne, y)) clampY(kOne);
        return 0;
    }
    const uint32_t y = mem.U32(py);
    if (FpuEq(y, 0)) {
        uint32_t a;
        if (FpuLt(0, dx)) a = mem.U32(kGlobal + 40);
        else if (FpuLt(dx, 0)) a = FpuNeg(mem.U32(kGlobal + 40));
        else return 0;
        const bool up = FpuLt(0, dx);
        moveX(a);
        const uint32_t xn = mem.U32(px), t = mem.U32(kWalkFrame);
        if (up ? FpuLe(t, xn) : FpuLe(xn, t)) {
            mem.SetU32(pvx, 0);
            mem.SetU32(px, t);
            return 0;
        }
        const uint32_t edge = up ? 0xc0000000u : 0x40000000u;
        if (up ? FpuLt(xn, edge) : FpuLt(edge, xn)) {
            accX = 0;
            mem.SetU32(pvx, 0);
            mem.SetU32(px, edge);
        }
        return 0;
    }
    if (FpuLt(0, y)) {
        moveY(FpuNeg(mem.U32(kGlobal + 44)));
        const uint32_t yn = mem.U32(py);
        if (FpuLt(yn, 0)) {
            mem.SetU32(pvy, 0);
            mem.SetU32(py, 0);
            return 0;
        }
        if (FpuLt(kOne, yn)) clampY(kOne);
        return 0;
    }
    moveY(mem.U32(kGlobal + 44));
    const uint32_t yn = mem.U32(py);
    if (FpuLt(0, yn)) {
        mem.SetU32(pvy, 0);
        mem.SetU32(py, 0);
        return 0;
    }
    if (FpuLt(yn, 0xbf800000u)) clampY(0xbf800000u);
    (void)accX;
    (void)accY;
    return 0;
}

uint32_t CtrlBlendStep(const GuestBytes& mem, uint32_t a, uint32_t b, uint32_t v, uint32_t dt, uint32_t mode, int32_t state) {
    uint32_t sel = a;
    if (!(state < 14)) sel = b;
    const uint32_t rate = kGlobal + 148;   // 0x0044fae0
    const auto down = [&]() {              // 0x004105b0
        if (FpuLt(0, v)) v = Sub(v, Mul(mem.U32(rate), dt));
    };
    const auto up = [&]() {   // 0x00410580
        if (FpuLt(v, kOne)) v = Add(v, Mul(mem.U32(rate), dt));
    };
    bool again;
    do {
        again = false;
        if (FpuLt(0, sel)) {
            if (static_cast<uint32_t>(state) >= 36u) break;
            switch (state) {   // jump table 0x006a4630 (36 entries)
            case 0: case 1: case 2: case 14: case 15: case 27: case 28:   // 0x00410550
                sel = 0;
                again = true;
                break;
            case 3: case 4: case 16: case 17: case 29: case 30:   // 0x00410528
                if (FpuLt(0x3e800000u, v)) v = Sub(v, Mul(mem.U32(rate), dt));
                break;
            case 5: case 6: case 7: case 18: case 19: case 20: case 31: case 32: case 33:   // 0x00410580
                up();
                break;
            case 8: case 9: case 21: case 22: case 34: case 35:   // 0x00410538
                if (FpuLt(sel, 0x3f733333u)) {
                    down();
                } else {
                    sel = 0;
                    again = true;
                }
                break;
            default:   // 10..13, 23..26: 0x004105d8
                break;
            }
        } else {
            const int32_t m = static_cast<int32_t>(mode);
            if (m == 0) up();
            else if (m >= 0 && m < 9) down();
        }
    } while (again);
    if (FpuLt(v, 0)) return 0;
    if (FpuLt(kOne, v)) return kOne;
    return v;
}

bool CtrlClass3Accepts(const GuestBytes& mem, uint32_t d) {
    const uint32_t geometry = mem.U32(d + 20);
    if (OtherKind(mem, geometry)) return !mem.missing();
    if (DriverGeometryKind(mem, geometry) != 0) return false;
    for (const GeoEntry& e : kGeo) {
        uint32_t self;
        if (VTarget(mem, geometry, e.offset, &self) != e.outer) return false;
        uint32_t inner;
        if (VTarget(mem, mem.U32(self + 28), e.offset, &inner) != e.inner) return false;
        if (mem.U32(inner + 8) == 0 || GeoData(mem, inner) == 0) return false;
    }
    return !mem.missing();
}

void CtrlBoarding(const GuestBytes& base, uint32_t d) {
    Frame<256> frame{&base, kBoardingFrame, {}};
    const GuestBytes mem(&frame, &FrameResolve<256>);
    const uint32_t sp = kBoardingFrame;
    const Blocks k = BlocksOf(mem, d);
    const uint32_t A = k.A, B = k.B, C = k.C, W = k.W;
    const uint32_t geometry = mem.U32(d + 20), car = mem.U32(d + 24);
    const auto word = [&](uint32_t i) { return static_cast<int32_t>(mem.U32(W + 4 * i)); };   // 0x00386610..40
    const auto setState = [&](uint32_t s) { mem.SetU32(C + 24, s); };                       // 0x00385f70
    const auto state = [&]() { return mem.U32(C + 24); };                                    // 0x00385f00
    uint32_t s1 = 1;
    const uint32_t gear = mem.U8(car + 1572);   // sp+144
    const uint32_t s3 = mem.U32(C);             // 0x00385ed0(C)
    mem.SetU32(sp + 32, 0);
    mem.SetU32(sp + 36, 0);
    mem.SetU32(sp + 40, 0);
    const uint32_t g10 = DriverGeometryCall(mem, geometry, 0x10);
    const uint32_t g90 = GeoVf90(mem, geometry);
    if (!FpuLt(g90, g10)) s1 = 0;
    CtrlShiftHints(mem, car, sp + 32, sp + 36, sp + 40, 0);
    uint32_t s4 = 0;
    mem.SetU32(C + 4, gear);   // 0x00385fe0
    const uint32_t p52 = B + 28, p56 = A + 28, p68 = B + 40, p72 = A + 40, p84 = B + 44, p88 = A + 44;
    uint32_t acc48 = 0, acc64 = 0, acc80 = 0;
    mem.SetU32(sp + 100, 0);
    mem.SetU32(sp + 96, 0);
    if (mem.U32(sp + 32) != 0 || mem.U32(sp + 36) != 0 || mem.U32(sp + 40) != 0) {
        if (DriverTimerIdle(mem, d) != 0) {
            uint32_t still = 0;
            if (mem.U32(d + 288) != 0) still = DriverBodySpeedSmall(mem, d) != 0 ? 1u : 0u;
            if (still == 0) s4 = word(0) == 1 ? 1u : 0u;
        }
    }
    const uint32_t st = state();
    switch (st < 10 ? st : 10u) {
    case 0:
        acc48 = 0;
        mem.SetU32(p52, 0);
        mem.SetU32(p56, 0);
        if (gear != s3) {
            DriverGridSide(mem, word(0), word(1), word(2), word(3), static_cast<int32_t>(gear), sp + 104, sp + 108);
            DriverGridSide(mem, word(0), word(1), word(2), word(3), static_cast<int32_t>(s3), sp + 112, sp + 116);
            const int32_t w = word(0);
            if (w == 1 || w == 4) {
                if (!(FpuEq(mem.U32(sp + 104), mem.U32(sp + 112)) && FpuEq(mem.U32(sp + 108), mem.U32(sp + 116)))) setState(2);
            }
        } else if (s4 != 0) {
            setState(1);
        }
        if (state() == 0) break;
        [[fallthrough]];
    case 1:
    case 2: {
        const uint32_t f3 = mem.U32(p56);
        acc48 = 0;
        mem.SetU32(p52, 0);
        if (FpuLt(kHalf, f3)) mem.SetU32(p56, Flip(f3));
        setState(state() == 1 ? 3u : 4u);
    }
        [[fallthrough]];
    case 3:
    case 4: {
        if (gear == s3 && s4 == 0) {
            setState(8);
            break;
        }
        const uint32_t scale = state() == 3 ? kOne : 0x40200000u;
        const uint32_t v = mem.U32(p56);
        mem.SetU32(p52, DriverProfile(mem, Add(v, v), scale));
        if (FpuLt(mem.U32(p56), kHalf)) break;
        acc48 = 0;
        mem.SetU32(p52, 0);
        mem.SetU32(p56, kHalf);
        setState(gear != s3 ? 6u : 5u);
        break;
    }
    case 5:
        if (gear == s3 && s4 == 0) {
            setState(8);
            break;
        }
        {
            const uint32_t x = mem.U32(A + 32), y = mem.U32(A + 36);   // 0x00385b58 / 0x00385b68
            mem.SetU32(sp + 116, x);
            mem.SetU32(sp + 112, y);
            mem.SetU32(sp + 108, 0);
            mem.SetU32(sp + 104, 0);
            mem.SetU32(sp + 120, 0);
            (void)CtrlWalkToSide(mem, mem.U32(d + 272), word(0), word(1), word(2), word(3), static_cast<int32_t>(gear), sp + 116,
                                 sp + 112, sp + 108, sp + 104, sp + 120, sp + 96, sp + 100);
        }
        if (gear == s3) break;
        setState(6);
        [[fallthrough]];
    case 6: {
        const int32_t a0 = word(0), a1 = word(1), a2 = word(2), a3 = word(3);
        const uint32_t dt = mem.U32(d + 272);
        const int32_t n = mem.U8(car + 1572);
        if (CtrlWalkToSide(mem, dt, a0, a1, a2, a3, n, A + 32, A + 36, B + 32, B + 36, B + 112, sp + 96, sp + 100) == 0) break;
        mem.SetU32(C, gear);   // 0x00385fd0
        setState(7);
        mem.SetU32(B + 108, 0);   // 0x00386368
        break;
    }
    case 8: {
        const uint32_t f3 = mem.U32(p56);
        acc48 = 0;
        mem.SetU32(p52, 0);
        if (FpuLt(f3, kHalf)) mem.SetU32(p56, Flip(f3));
        setState(9);
    }
        [[fallthrough]];
    case 7:
    case 9: {
        const uint32_t angle = s1 != 0 ? mem.U32(A + 72) : mem.U32(A + 76);   // 0x003857a8 / 0x003857c0
        const uint32_t f3 = FpuAbs(angle);
        uint32_t scale = Mul(0x3dc391ceu, f3);
        uint32_t x = mem.U32(p56);
        x = Add(x, x);
        scale = Add(scale, 0x3efffffeu);
        scale = FpuMax(scale, kHalf);
        x = Sub(x, kOne);
        scale = FpuMin(scale, 0x3f4cccccu);
        mem.SetU32(p52, DriverProfile(mem, x, scale));
        if (gear != s3) {
            setState(2);
            break;
        }
        if (s4 != 0) {
            setState(1);
            break;
        }
        if (state() == 7) {
            mem.SetU32(B + 108, Add(mem.U32(B + 108), mem.U32(d + 272)));
            if (FpuLt(mem.U32(B + 108), mem.U32(kGlobal + 48))) break;   // 0x0044f910
            setState(8);
            break;
        }
        if (state() != 9) break;
        if (FpuLt(mem.U32(p56), kOne)) break;
        setState(0);
        acc48 = 0;
        mem.SetU32(p52, 0);
        mem.SetU32(p56, 0);
        break;
    }
    default:
        break;
    }
    // 0x0041285c: the three channels.
    uint32_t dt = mem.U32(d + 272);
    mem.SetU32(p52, Add(mem.U32(p52), Mul(acc48, dt)));
    mem.SetU32(p56, Add(mem.U32(p56), Mul(mem.U32(p52), dt)));
    acc64 = Add(acc64, Mul(Sub(mem.U32(sp + 96), mem.U32(p72)), 0x44be0000u));
    acc64 = Sub(acc64, Mul(mem.U32(p68), 0x42a00000u));
    dt = mem.U32(d + 272);
    mem.SetU32(p68, Add(mem.U32(p68), Mul(acc64, dt)));
    mem.SetU32(p72, Add(mem.U32(p72), Mul(mem.U32(p68), dt)));
    acc80 = Add(acc80, Mul(Sub(mem.U32(sp + 100), mem.U32(p88)), 0x44be0000u));
    acc80 = Sub(acc80, Mul(mem.U32(p84), 0x42a00000u));
    dt = mem.U32(d + 272);
    mem.SetU32(p84, Add(mem.U32(p84), Mul(acc80, dt)));
    mem.SetU32(p88, Add(mem.U32(p88), Mul(mem.U32(p84), dt)));
    {
        const uint32_t lo = FpuNeg(kLean), v = mem.U32(p72);
        if (FpuLt(kLean, v)) {
            mem.SetU32(p68, 0);
            mem.SetU32(p72, kLean);
        } else if (FpuLt(v, lo)) {
            mem.SetU32(p68, 0);
            mem.SetU32(p72, lo);
        }
    }
    {
        const uint32_t lo = FpuNeg(kSway), v = mem.U32(p88);
        if (FpuLt(kSway, v)) {
            mem.SetU32(p84, 0);
            mem.SetU32(p88, kSway);
        } else if (FpuLt(v, lo)) {
            mem.SetU32(p84, 0);
            mem.SetU32(p88, lo);
        }
    }
    // 0x00412a54: weight target from A+28, then A+48 moves toward it at 5 / s.
    uint32_t target = 0;
    uint32_t still = 0;
    if (mem.U32(d + 288) != 0) still = DriverBodySpeedSmall(mem, d) != 0 ? 1u : 0u;
    if (still != 0) {
        target = kOne;
    } else {
        const uint32_t v = mem.U32(p56);
        if (FpuLe(0, v) && FpuLe(v, 0x3e4cccccu)) {
            target = Mul(v, kFive);
        } else {
            const uint32_t f0 = mem.U32(p56);
            if (FpuLe(f0, 0x3f4cccccu)) target = kOne;
            else if (FpuLe(f0, kOne)) target = Sub(kOne, Mul(Sub(f0, 0x3f4cccccu), kFive));
        }
    }
    const uint32_t a48 = A + 48;   // 0x00385b98
    if (FpuLt(mem.U32(a48), target)) {
        mem.SetU32(a48, Add(mem.U32(a48), Mul(mem.U32(d + 272), kFive)));
        if (FpuLt(target, mem.U32(a48))) mem.SetU32(a48, target);
    } else if (FpuLt(target, mem.U32(a48))) {
        mem.SetU32(a48, Sub(mem.U32(a48), Mul(mem.U32(d + 272), kFive)));
        if (FpuLt(mem.U32(a48), target)) mem.SetU32(a48, target);
    }
    (void)acc48;
    (void)acc64;
    (void)acc80;
}

void CtrlBoardingUpdate(const GuestBytes& mem, uint32_t d) {
    const uint32_t W = mem.U32(mem.U32(d + 16));
    if (mem.U32(W) == 1) {
        CtrlBoarding(mem, d);
        return;
    }
    if (mem.U32(W) == 4) CtrlBoarding(mem, d);
}

void CtrlBlendPair(const GuestBytes& mem, uint32_t d) {
    const Blocks k = BlocksOf(mem, d);
    const uint32_t geometry = mem.U32(d + 20);
    uint32_t s0 = 0, s1 = 0;   // sp+0 / sp+4
    if (GeoVf108(mem, geometry) == 1) {
        const uint32_t a = GeoVf90(mem, geometry);
        const uint32_t b = GeoVf58(mem, geometry);
        if (FpuLt(a, b)) s0 = mem.U32(k.C + 24);
        else s1 = mem.U32(k.C + 24);
    }
    const uint32_t dt = mem.U32(d + 272);
    {
        const uint32_t m = mem.U8(k.C + 48);   // 0x00385ee0(C)
        const uint32_t r = CtrlBlendStep(mem, mem.U32(k.A + 28), mem.U32(k.A + 192), mem.U32(k.A + 128), dt, m, static_cast<int32_t>(s0));
        mem.SetU32(k.A + 128, r);
    }
    const uint32_t m = mem.U8(k.C + 49);   // 0x00385ee8(C)
    const uint32_t r = CtrlBlendStep(mem, mem.U32(k.A + 28), mem.U32(k.A + 192), mem.U32(k.A + 132), dt, m, static_cast<int32_t>(s1));
    mem.SetU32(k.A + 132, r);
}

void CtrlBlendSingle(const GuestBytes& mem, uint32_t d) {
    const Blocks k = BlocksOf(mem, d);
    const uint32_t m = mem.U8(k.C + 48);
    const uint32_t r = CtrlBlendStep(mem, mem.U32(k.A + 28), mem.U32(k.A + 192), mem.U32(k.A + 128), mem.U32(d + 272), m, 0);
    mem.SetU32(k.A + 128, r);
    mem.SetU32(k.A + 132, kOne);   // 0x00385d08
}

void CtrlLookSwitch(const GuestBytes& mem, uint32_t d, uint32_t enable) {
    if (enable == 0) return;
    const Blocks k = BlocksOf(mem, d);
    const uint32_t A = k.A, B = k.B, C = k.C;
    const uint32_t timer = B + 116;   // 0x00386388
    const uint32_t dt = mem.U32(d + 272);
    if (mem.U8(C + 48) == 0 && mem.U8(C + 49) == 0) {
        const uint32_t diff = FpuAbs(Sub(mem.U32(A + 72), mem.U32(A + 76)));
        if (FpuLt(diff, 0x3fc90fdau)) {
            mem.SetU32(timer, Add(mem.U32(timer), dt));
            if (FpuLt(0x3e800000u, mem.U32(timer))) {
                uint32_t side;
                if (FpuLt(0, mem.U32(A + 72))) side = 0;
                else if (FpuLt(mem.U32(A + 76), 0)) side = 1;
                else side = FpuLt(FpuNeg(mem.U32(A + 72)), mem.U32(A + 76)) ? 0u : 1u;
                SetLookByte(mem, C, side, 4);
                mem.SetU32(timer, 0);
            }
        } else if (FpuLt(mem.U32(A + 76), 0)) {
            mem.SetU32(timer, Add(mem.U32(timer), dt));
            if (FpuLt(0x40000000u, mem.U32(timer))) {
                SetLookByte(mem, C, 1, 7);
                mem.SetU32(timer, 0);
            }
        } else if (FpuLt(0, mem.U32(A + 72))) {
            mem.SetU32(timer, Add(mem.U32(timer), dt));
            if (FpuLt(0x40000000u, mem.U32(timer))) {
                SetLookByte(mem, C, 0, 7);
                mem.SetU32(timer, 0);
            }
        } else {
            mem.SetU32(timer, 0);
        }
    }
    if (mem.U8(C + 48) == mem.U8(C + 50) && mem.U8(C + 49) == mem.U8(C + 51)) return;
    mem.SetU32(timer, 0);
}

} // namespace gt4::game
