// Race camera designer (camera_designer.h). Transcribed from the R5900 code of CORE.GT4 US 1.01.
#include "game/camera/camera_pit.h"
#include "game/camera/camera_designer.h"
#include "game/camera/camera_internal.h"

#include "game/camera/camera_view.h"
#include "game/math/libm.h"
#include "game/math/trig.h"
#include "game/math/vu0_matrix.h"

namespace gt4::game::camera {

using namespace fpu;

namespace {
constexpr uint32_t kDeg = 0x42652ee0u;   // 57.29578 (180 / pi)
constexpr uint32_t kPi = 0x40490fdau;
constexpr uint32_t k180 = 0x43340000u, k360 = 0x43b40000u, kSixty = 0x42700000u;
constexpr uint32_t kVuLockOwner = 0x70002114u, kVuLockCount = 0x70002118u, kVuDirty = 0x70002000u;
} // namespace

// The VU0 lock of the core: scratchpad 0x70002110 semaphore, +0x114 owner thread, +0x118 recursion count.
// WaitSema / SignalSema on the uncontended semaphore leave no game-visible state (the native race runs one thread).
void Vu0Lock(Cam& c) {   // 0x004a0690
    if (c.L(kVuLockOwner) != c.tid()) c.S(kVuLockOwner, c.tid());   // WaitSema(0x70002110) path
    c.S(kVuLockCount, c.L(kVuLockCount) + 1);
}

void Vu0Unlock(Cam& c) {   // 0x004a06f0
    const uint32_t n = c.L(kVuLockCount) - 1;
    c.S(kVuLockCount, n);
    if (n == 0) c.S(kVuLockOwner, 0xffffffffu);   // then SignalSema(0x70002110)
}

void Vu0Push(Cam& c) {   // micro 0x900: SQI vf28..vf31, (vi13++)
    Vu0Regs& v = c.vu();
    for (int r = 28; r <= 31; ++r) {
        std::memcpy(c.vuData() + 16u * (v.vi[13] & 0xffu), v.vf[r].f, 16);
        v.vi[13] = static_cast<uint16_t>(v.vi[13] + 1);
    }
}

void Vu0Pop(Cam& c) {   // 0x004a5400: dirty byte, micro 0x930: LQD vf31..vf28, (--vi13)
    c.Sb(kVuDirty, 1);
    Vu0Regs& v = c.vu();
    for (int r = 31; r >= 28; --r) {
        v.vi[13] = static_cast<uint16_t>(v.vi[13] - 1);
        std::memcpy(v.vf[r].f, c.vuData() + 16u * (v.vi[13] & 0xffu), 16);
    }
}


void MatStoreGuest(Cam& c, uint32_t a) {   // 0x004a7550
    uint32_t m[16];
    Vu0MatStore(c.vu(), m);
    for (uint32_t i = 0; i < 16; ++i) c.S(a + 4 * i, m[i]);
}
void MatGuest(const Cam& c, uint32_t a, uint32_t m[16]) {
    for (uint32_t i = 0; i < 16; ++i) m[i] = c.L(a + 4 * i);
}

// 0x005f5230 / 0x005f5268: a += b / a -= b (z, y, x order); 0x005f5010: x*x + y*y + z*z.
void Add3(Cam& c, uint32_t a, uint32_t b) {
    for (int k = 2; k >= 0; --k) c.S(a + 4 * k, Add(c.L(a + 4 * k), c.L(b + 4 * k)));
}
void Sub3(Cam& c, uint32_t a, uint32_t b) {
    for (int k = 2; k >= 0; --k) c.S(a + 4 * k, Sub(c.L(a + 4 * k), c.L(b + 4 * k)));
}
uint32_t Dot3(const Cam& c, uint32_t a) {
    uint32_t s = kZero;
    for (int k = 0; k < 3; ++k) s = Add(s, Mul(c.L(a + 4 * k), c.L(a + 4 * k)));
    return s;
}

// 0x0036ea50(v): -atan2(v.y, sqrt(x*x + z*z)) in degrees; 0x0036ea98(v): (pi - atan2(v.x, v.z)) in degrees.
uint32_t Pitch(const Cam& c, uint32_t v) {
    uint32_t h = Mul(c.L(v), c.L(v));
    const uint32_t z2 = Mul(c.L(v + 8), c.L(v + 8));
    h = Add(h, z2);
    h = ee::FpuSqrt(h, nullptr);
    return Mul(Neg(Atan2(c.L(v + 4), h)), kDeg);
}
uint32_t Yaw(const Cam& c, uint32_t v) { return Mul(Sub(kPi, Atan2(c.L(v), c.L(v + 8))), kDeg); }

// 0x003ddbc8(curve, x): piecewise-linear table {int n; {x, y}[n]} (binary search, extrapolates at both ends).
uint32_t Curve(const Cam& c, uint32_t a2, uint32_t x) {
    const int32_t n = c.Ls(a2);
    int32_t a1 = 0, a0 = n;
    const uint32_t a3 = a2 + 4;
    if (n > 0) {
        int32_t v0 = a1 + a0;
        for (;;) {
            v0 >>= 1;
            if (Lt(x, c.L(a3 + 8u * static_cast<uint32_t>(v0)))) a0 = v0;
            else a1 = v0 + 1;
            if (!(a1 < a0)) break;
            v0 = a1 + a0;
        }
    }
    int32_t v0 = a1 - 1;
    if (!(v0 < n - 1)) v0 = n - 2;
    const uint32_t p = a2 + 8u * static_cast<uint32_t>(v0);
    const uint32_t x0 = c.L(p + 4), y0 = c.L(p + 8), y1 = c.L(p + 16), x1 = c.L(p + 12);
    const uint32_t dx = Sub(x, x0);
    uint32_t f0 = Sub(y1, y0);
    const uint32_t f1 = Sub(x1, x0);
    f0 = Mul(f0, dx);
    f0 = Div(f0, f1);
    return Add(f0, y0);
}

// 0x003fc860(out, src, t): out = (1, 1, 1); out.x / out.y from the curves src[0] / src[4] when present.
void Curves2(Cam& c, uint32_t out, uint32_t src, uint32_t t) {
    c.S(out, kOne);
    c.S(out + 4, kOne);
    c.S(out + 8, kOne);
    if (const uint32_t a = c.L(src)) c.S(out, Curve(c, a, t));
    if (const uint32_t a = c.L(src + 4)) c.S(out + 4, Curve(c, a, t));
}
// 0x003fc7b0(out, src, t): the same for all three components.
void Curves3(Cam& c, uint32_t out, uint32_t src, uint32_t t) {
    c.S(out, kOne);
    c.S(out + 4, kOne);
    c.S(out + 8, kOne);
    for (uint32_t k = 0; k < 3; ++k)
        if (const uint32_t a = c.L(src + 4 * k)) c.S(out + 4 * k, Curve(c, a, t));
}

// 0x003fd7e0(lo, hi, period, x): x wrapped into [lo, hi]; only the in-range case is ported.
uint32_t Wrap(uint32_t lo, uint32_t hi, uint32_t p, uint32_t x) {
    if (Le(lo, x) && Le(x, hi)) return x;
    if (Le(hi, lo)) return x;
    int32_t v0;
    if (Lt(x, lo)) {   // up by the period (at most 256 steps, then lo + 1)
        v0 = 255;
        for (;;) {
            x = Add(x, p);
            if (v0 < 0) x = Add(lo, kOne);
            if (!Lt(x, lo)) break;
            --v0;
        }
    } else {           // down below lo, then one period up
        v0 = 256;
        while (Lt(lo, x)) {
            --v0;
            x = Sub(x, p);
            if (v0 < 0) x = Sub(lo, kOne);
        }
        x = Add(x, p);
    }
    if (Le(lo, x) && Le(x, hi)) return x;
    if (Lt(lo, x)) {
        v0 = 255;
        for (;;) {
            x = Sub(x, p);
            if (v0 < 0) x = Sub(lo, kOne);
            const bool more = Lt(lo, x);
            --v0;
            if (!more) break;
        }
    }
    const uint32_t below = x, f12 = Sub(lo, x);
    if (Lt(x, hi)) {
        v0 = 255;
        for (;;) {
            x = Add(x, p);
            if (v0 < 0) x = Add(hi, kOne);
            if (!Lt(x, hi)) break;
            --v0;
        }
    }
    return Lt(f12, Sub(x, hi)) ? below : x;   // the nearer end
}

// 0x003fc8e8(p, x, out): (x - p[4]) / (p[8] - p[4]) clamped to [0, 1]; *out = 1 when clamped.
uint32_t Ratio(Cam& c, uint32_t p, uint32_t x, uint32_t out) {
    const uint32_t f1 = c.L(p + 4);
    const uint32_t d = Sub(x, f1), r = Sub(c.L(p + 8), f1);
    uint32_t f0 = Div(d, r);
    c.S(out, 0);
    if (Lt(f0, kZero)) {
        f0 = kZero;
        c.S(out, 1);
    }
    if (Lt(kOne, f0)) {
        f0 = kOne;
        c.S(out, 1);
    }
    return f0;
}

// 0x00385058(p, f12 .. f18): spring init (value / target f12, k f13, c f14, gain f15, rate f16 / 60, f17, f18).
void SpringInit(Cam& c, uint32_t p, uint32_t f12, uint32_t f13, uint32_t f14, uint32_t f15, uint32_t f16,
                uint32_t f17, uint32_t f18) {
    c.S(p + 32, f18);
    const uint32_t rate = Div(f16, kSixty);
    c.S(p + 4, f12);
    c.S(p + 16, f13);
    c.S(p + 20, f14);
    c.S(p + 24, f15);
    c.S(p + 28, f17);
    c.S(p + 0, f12);
    c.S(p + 8, 0);
    c.S(p + 12, rate);
}

// 0x00384e58(p, rng, f12, f13, f14): angle follower init; 0x00384d88(p + 20, f12) history clear, 0x00384c00(p + 284,
// rng) noise phase (random * 256).
void AngleInit(Cam& c, uint32_t p, uint32_t rng, uint32_t f12, uint32_t f13, uint32_t f14) {
    c.S(p + 0, f12);
    c.S(p + 4, AngleDiff(f12, f13));
    c.S(p + 8, 0x44160000u);    // 600.0
    c.S(p + 12, 0xc2700000u);   // -60.0
    c.S(p + 16, kOne);
    c.S(p + 280, f14);
    const uint32_t q = p + 20;
    for (uint32_t i = 0; i < 32; ++i) {
        c.S(q + 4 + 4 * i, 0);
        c.S(q + 132 + 4 * i, 0);
    }
    c.S(q + 4, f12);
    c.S(q + 0, 0);
    const uint32_t r = p + 284;
    const uint32_t f = Mul(CamRandom(c, rng), 0x43800000u);
    c.S(r + 12, 0);
    c.S(r + 8, 0);
    c.S(r + 4, f);
    c.S(r + 0, f);
}

// 0x00385098(p, x): rate-limited target p[4], damped spring p[0] / p[8] (k p[16], c p[20], gain p[24], dt 1/60).
void Spring(Cam& c, uint32_t p, uint32_t x) {
    const uint32_t f2 = c.L(p + 12), f3 = c.L(p + 4);
    c.S(p + 4, x);
    if (Lt(kZero, f2)) {
        const uint32_t d = Sub(x, f3);
        if (Lt(f2, Abs(d))) c.S(p + 4, Lt(kZero, d) ? Add(f3, f2) : Sub(f3, f2));
    }
    const uint32_t f7 = c.L(p);
    uint32_t f5 = c.L(p + 8);
    const uint32_t f1 = Sub(c.L(p + 4), f7);
    uint32_t f0 = c.L(p + 16);
    uint32_t g = c.L(p + 20);
    g = Mul(g, f5);
    const uint32_t f3b = c.L(p + 24);
    f0 = Mul(f0, f1);
    const uint32_t f6 = c.L(p + 32);
    f0 = Add(f0, g);
    f0 = Div(f0, kSixty);
    f0 = Mul(f0, f3b);
    f5 = Add(f5, f0);
    c.S(p + 8, f5);
    if (Lt(kZero, f6) && Lt(f6, f5)) c.S(p + 8, f6);
    uint32_t v = c.L(p + 8);
    const uint32_t lim = c.L(p + 28);
    if (Lt(kZero, lim)) {
        const uint32_t m = Neg(lim);
        if (Lt(v, m)) {
            c.S(p + 8, m);
            v = m;
        }
    }
    c.S(p, Add(f7, Div(v, kSixty)));
}

// 0x0036eb98(a, b): a - b wrapped into [-180, 180] (one step each way).
uint32_t AngleDiff(uint32_t a, uint32_t b) {
    uint32_t d = Sub(a, b);
    if (Lt(k180, d)) d = Sub(d, k360);
    if (Lt(d, Neg(k180))) d = Add(d, k360);
    return d;
}
// 0x0036ead8(x): x wrapped into [0, 360).
uint32_t Wrap360(uint32_t x) {
    if (Le(k360, x)) x = Sub(x, Mul(CvtSW(CvtWS(Div(x, k360))), k360));
    if (Lt(x, kZero)) {
        x = Neg(x);
        x = Sub(x, Mul(CvtSW(CvtWS(Div(x, k360))), k360));
        x = Sub(k360, x);
    }
    return x;
}

// 0x00384db8(h, x): 32-entry histories h + 4 (values) and h + 132 (deltas), count h[0] (max 32).
void History(Cam& c, uint32_t h, uint32_t x) {
    const int32_t n = c.Ls(h);
    if (n < 32) c.S(h, static_cast<uint32_t>(n + 1));
    for (uint32_t v0 = h + 128, k = 31; k > 0; --k, v0 -= 4) {
        const uint32_t a = c.L(v0 - 4), b = c.L(v0 + 124);
        c.S(v0, a);
        c.S(v0 + 128, b);
    }
    const int32_t m = c.Ls(h);
    c.S(h + 4, x);
    c.S(h + 132, 0);
    if (!(m < 2)) c.S(h + 132, AngleDiff(x, c.L(h + 8)));
}

// 0x00384c48(q, state, a, b): random target noise (q[4] in [0, 256)), spring q[0] / q[8] (k 60, c 10, dt 1/60).
void Noise(Cam& c, uint32_t q, uint32_t state, uint32_t a, uint32_t b) {
    const uint32_t f2 = CamRandom(c, state);
    const int32_t n = c.Ls(q + 12);
    if (n < 2) {
        c.S(q + 12, static_cast<uint32_t>(n + 1));
    } else {
        const uint32_t p = Add(Mul(a, 0xbe2147b0u), 0x3f7e4b17u);
        c.S(q + 12, 0);
        if (Lt(p, f2)) c.S(q + 4, Mul(CamRandom(c, state), 0x43800000u));
    }
    if (Lt(kOne, b)) c.S(q + 4, 0x43800000u);
    uint32_t f4 = c.L(q);
    uint32_t f0 = Sub(c.L(q + 4), f4);
    uint32_t f2b = c.L(q + 8);
    const uint32_t f1 = Mul(f2b, 0xc1200000u);
    f0 = Mul(f0, kSixty);
    f0 = Add(f0, f1);
    f0 = Div(f0, kSixty);
    f2b = Add(f2b, f0);
    const uint32_t f3 = Div(f2b, kSixty);
    c.S(q + 8, f2b);
    f4 = Add(f4, f3);
    c.S(q, f4);
}

// 0x00384ee8(p, state, noisy, target, weight): angle follower with history, noise and a damped spring.
void AngleFollow(Cam& c, uint32_t p, uint32_t state, uint32_t noisy, uint32_t target, uint32_t f22) {
    const uint32_t f23 = kOne;
    c.S(p + 280, f22);
    History(c, p + 20, target);
    Noise(c, p + 284, state, f23, f22);
    uint32_t f20 = Add(c.L(p + 20 + 4), Mul(c.L(p + 20 + 132), 0x40a00000u));   // 0x00384e38
    const uint32_t d = AngleDiff(target, c.L(p));
    f20 = Sub(f20, target);
    f20 = Add(d, f20);
    uint32_t f5 = f23;
    if (noisy != 0) {
        const uint32_t q = Mul(c.L(p + 284), 0x3b800000u);   // 0x00384d70
        f5 = Add(Mul(q, 0x3f666666u), 0x3f199999u);
    }
    if (Le(f22, kZero)) f22 = kZero;
    if (Le(f23, f22)) f22 = f23;
    uint32_t f0 = c.L(p + 8);
    uint32_t f2 = c.L(p + 4);
    f0 = Mul(f0, f5);
    uint32_t f1 = c.L(p + 12);
    f1 = Mul(f1, f2);
    const uint32_t f3 = c.L(p + 16), f4 = c.L(p);
    f0 = Mul(f0, f20);
    f0 = Mul(f0, f22);
    f0 = Add(f0, f1);
    f0 = Div(f0, kSixty);
    f0 = Mul(f0, f3);
    f2 = Add(f2, f0);
    uint32_t f12 = Div(f2, kSixty);
    c.S(p + 4, f2);
    f12 = Add(f4, f12);
    c.S(p, Wrap360(f12));
}

// 0x0036ebe8(a, b, c): a - cos(a pi / 180) * (b / 2) * c.
uint32_t Fov(uint32_t a, uint32_t b, uint32_t cc) {
    uint32_t f0 = Mul(a, kPi);
    f0 = Div(f0, k180);
    f0 = LibmCos(f0);
    f0 = Mul(f0, Mul(b, kHalf));
    f0 = Mul(f0, cc);
    return Sub(a, f0);
}

// 0x0036edb0(x): near-plane curve (16 below 2 m, then 4 + 12 (15 - x) / 13, then 1 + 3 (30 - x) / 15).
uint32_t NearCurve(uint32_t x) {
    const uint32_t f0 = 0x41800000u;   // 16
    if (Le(x, 0x40000000u)) return f0;
    const uint32_t f3 = 0x41700000u;   // 15
    uint32_t r, top;
    if (Lt(x, f3)) {
        r = Add(Div(Mul(Sub(f3, x), 0x41400000u), 0x41500000u), 0x40800000u);
        if (Le(r, 0x40800000u)) r = 0x40800000u;
        top = 0x41800000u;
    } else if (Lt(x, 0x41f00000u)) {
        r = Add(Div(Mul(Sub(0x41f00000u, x), 0x40400000u), f3), kOne);
        if (Le(r, kOne)) r = kOne;
        top = 0x40800000u;
    } else if (Lt(x, 0x42b40000u)) {   // 90
        r = Sub(kOne, Div(Mul(Sub(x, 0x41f00000u), 0x3f666666u), kSixty));
        if (Le(r, 0x3dccccccu)) r = 0x3dccccccu;
        top = kOne;
    } else {
        return 0x3dccccccu;
    }
    return Le(top, r) ? top : r;
}

// 0x004575f8(bounds): deepest view-space z of the bounding points {int8 n; {x, y, z, +12}[n]} (start
// value 0x006ab060), negated.
uint32_t BoundsDepth(Cam& c, uint32_t s1) {
    uint32_t f20 = c.L(0x006ab060u);
    const int32_t n = c.Lb(s1);
    for (int32_t i = 0; i < n; ++i) {
        const uint32_t p = s1 + 4 + 24u * static_cast<uint32_t>(i);
        const uint32_t in[4] = {c.L(p), c.L(p + 4), c.L(p + 8), kOne};
        uint32_t out[4];
        Vu0MatTransformPoint(c.vu(), out, in);
        if (Lt(f20, out[2])) f20 = out[2];
    }
    return Neg(f20);
}

// 0x003fd260(target, matrix): depth of the target car's bounds in the camera matrix at `matrix`.
uint32_t CarDepth(Cam& c, uint32_t s2, uint32_t s1) {
    const uint32_t car = c.L(s2 + 24);
    Vu0Lock(c);
    Vu0Push(c);
    Vu0MatIdentity(c.vu(), c.spr());
    uint32_t m[16];
    MatGuest(c, s1, m);
    Vu0MatMultiply(c.vu(), c.spr(), m);
    const uint32_t x = CarBlend(c, car, 0x8a4, 0x888, kZero), y = CarBlend(c, car, 0x8a8, 0x88c, kZero),
                   z = CarBlend(c, car, 0x8ac, 0x890, kZero);
    Vu0MatTranslate(c.vu(), c.spr(), x, y, z);
    Vu0MatRotateY(c.vu(), c.spr(), Mul(CarBlend(c, car, 0x8c4, 0x674, kZero), kDeg));
    Vu0MatRotateX(c.vu(), c.spr(), Mul(CarBlend(c, car, 0x8bc, 0x66c, kZero), kDeg));
    Vu0MatRotateZ(c.vu(), c.spr(), Neg(Mul(CarBlend(c, car, 0x8c0, 0x670, kZero), kDeg)));
    const uint32_t model = c.L(s2 + 10368);
    const VCall vc = Virtual(c, model, 8, 88);
    if (vc.fn != 0x00390558u) Refuse("0x003fd260: car model of an unknown class");   // RaceCarModel::vf11
    const uint32_t holder = c.L(vc.self + 24);   // 0x00450fc8
    const uint32_t bounds = holder ? c.L(holder + 20) : 0;
    if (bounds == 0) Refuse("0x003fd260: car without bounds (vf +312 path not ported)");
    const uint32_t d = BoundsDepth(c, bounds);
    Vu0Pop(c);
    Vu0Unlock(c);
    return d;
}

// CameraDesigner::vf10 0x0037c138(cam, race, pad, view, noise, 1); F = its stack frame.
void DesignerUpdate(Cam& c, uint32_t s1, uint32_t view, uint32_t F) {
    const uint32_t s4 = c.L(s1 + 408);
    c.S(F + 104, 0);
    c.S(F + 100, view);
    uint32_t f27 = c.L(s1 + 332);
    if (c.L(s4) & 0x30) Refuse("0x0037c138: designer kind 0x10 / 0x20 not ported");
    const uint32_t len = c.L(c.L(c.L(c.L(s1 + 400) + 4) + 220) + 20);   // 0x00395400
    const uint32_t w = Wrap(c.L(s4 + 4), c.L(s4 + 8), len, c.L(view + 52));
    uint32_t f25 = Ratio(c, s4, w, F + 96);
    const bool reset = c.L(s1 + 388) != 0;   // first update after the designer start 0x0037bf00
    if (reset && Lt(kHalf, f25)) c.S(s1 + 384, 1);
    Curves2(c, F + 64, s4 + 100, f25);
    if (c.L(s1 + 384) != 0) { c.S(F + 64, kOne); c.S(F + 68, kOne); c.S(F + 72, kOne); }
    Curves2(c, F + 80, s4 + 80, f25);
    const uint32_t s5 = s1 + 1104, s3a = s1 + 1140, s2a = s1 + 1176, s0a = s1 + 1212;
    if (reset) {
        constexpr uint32_t k50 = 0x42480000u, k70 = 0x428c0000u, kM20 = 0xc1a00000u, k1p5 = 0x3fc00000u,
                           k100 = 0x42c80000u, k150 = 0x43160000u, k2 = 0x40000000u;
        SpringInit(c, s5, c.L(F + 64), k50, kM20, kOne, k1p5, k100, k100);
        SpringInit(c, s3a, c.L(F + 68), k50, kM20, kOne, k1p5, k100, k100);
        SpringInit(c, s2a, c.L(F + 80), k70, kM20, kOne, k2, k150, k150);
        SpringInit(c, s0a, c.L(F + 84), k70, kM20, kOne, k2, k150, k150);
    } else {
        Spring(c, s5, c.L(F + 64));
        Spring(c, s3a, c.L(F + 68));
        Spring(c, s2a, c.L(F + 80));
        Spring(c, s0a, c.L(F + 84));
    }
    c.S(F + 64, c.L(s5));
    c.S(F + 68, c.L(s3a));
    c.S(F + 80, c.L(s2a));
    c.S(F + 84, c.L(s0a));
    const bool curveTarget = c.L(s1 + 392) != 0 && (c.L(s4) & 0x200) && c.L(s1 + 384) == 0;
    uint32_t f26 = kZero;
    if (c.L(s1 + 416) == 0 || curveTarget) {   // target point from the curves s4 + 64, unit fov reference
        Curves3(c, F + 16, s4 + 64, f25);
        f27 = kOne;
    } else {
        f26 = 0x3e999999u;
        Copy3(c, view + 20, F + 16);   // 0x003fc618
        Add3(c, F + 16, s1 + 220);
    }
    const uint32_t keep = c.L(s1 + 416);
    Curves3(c, F + 0, s4 + 52, f25);
    c.S(F + 108, keep != 0 ? 1 : 0);
    Copy3(c, F + 16, F + 32);
    Sub3(c, F + 32, F + 0);
    const uint32_t f23 = ee::FpuSqrt(Dot3(c, F + 32), nullptr);   // eye-to-target distance (kept in $f23)
    c.S(F + 48, Pitch(c, F + 32));
    c.S(F + 52, Yaw(c, F + 32));
    c.S(F + 56, 0);
    if (const uint32_t a = c.L(s4 + 108)) c.S(F + 56, Curve(c, a, f25));
    uint32_t f20 = c.L(s4 + 92);
    uint32_t f21 = c.L(s4 + 96);
    const uint32_t f0c = Curve(c, c.L(s4 + 76), f25);
    uint32_t f22 = f0c;
    if (c.L(s4) & 0x100) {   // 0x0037c4d0: fov from the distance, 2 atan(curve / 2d) in degrees (0x0057d008)
        const uint32_t q = Div(kOne, Div(Add(f23, f23), f0c));
        const uint32_t a = LibmAtan(q);
        f22 = Div(Add(a, a), 0x3c8efa34u);
    }
    if (Le(f22, f20)) f22 = f20;
    if (Le(f21, f22)) f22 = f21;
    f20 = Div(f22, f27);
    if (Lt(f20, kOne)) f20 = kOne;
    f25 = kHalf;
    {
        uint32_t f1 = Mul(c.L(F + 80), f20);
        f1 = Mul(f1, f25);
        c.S(F + 52, Sub(c.L(F + 52), f1));
    }
    {
        const uint32_t f0 = Fov(c.L(F + 48), f20, f26);
        uint32_t f1 = c.L(F + 84);
        c.S(F + 48, f0);
        f1 = Mul(f1, f20);
        f1 = Mul(f1, f25);
        const uint32_t f12 = Add(f0, f1);
        c.S(F + 48, f12);
        if (reset) {   // 0x0037c5ac: follower / spring initialisation
            const uint32_t rng = c.L(s1 + 428);
            AngleInit(c, s1 + 432, rng, f12, f12, c.L(F + 64));
            AngleInit(c, s1 + 732, rng, c.L(F + 52), c.L(F + 52), c.L(F + 68));
            SpringInit(c, s1 + 1032, c.L(F + 56), 0x43960000u, 0xc2200000u, kOne, kZero, 0x43160000u, 0x43160000u);
            SpringInit(c, s1 + 1068, f22, 0x42c80000u, 0xc1a00000u, kOne, kZero, 0x43160000u, 0x42c80000u);
            uint32_t g = kOne;
            if (Lt(CamRandom(c, rng), 0x3e23d70au)) g = Sub(CamRandom(c, rng), f25);
            SpringInit(c, s1 + 1248, g, 0x42480000u, 0xc1a00000u, kOne, 0x40000000u, 0x41c80000u, 0x41c80000u);
        }
    }
    const uint32_t s6 = s1 + 432, s5b = s1 + 732, s2 = s1 + 1032, s0 = s1 + 1068, s3 = s1 + 1248;
    f21 = kOne;
    {
        const uint32_t f13 = c.L(F + 64);
        AngleFollow(c, s6, c.L(s1 + 428), Le(f13, f21) ? 1 : 0, c.L(F + 48), f13);
    }
    {
        const uint32_t f13 = c.L(F + 68);
        AngleFollow(c, s5b, c.L(s1 + 428), Le(f13, f21) ? 1 : 0, c.L(F + 52), f13);
    }
    Spring(c, s2, c.L(F + 56));
    Spring(c, s0, f22);
    Spring(c, s3, 0x40000000u);
    if (c.L(F + 108) != 0) {
        c.S(F + 48, c.L(s6));
        c.S(F + 52, c.L(s5b));
        c.S(F + 56, c.L(s2));
    }
    {
        const uint32_t f1 = c.L(s1 + 420);
        f22 = c.L(s0);
        c.S(F + 56, Mul(c.L(F + 56), f1));
    }
    Vu0Lock(c);
    Vu0Push(c);
    Vu0MatIdentity(c.vu(), c.spr());
    Vu0MatRotateZ(c.vu(), c.spr(), c.L(F + 56));
    Vu0MatRotateX(c.vu(), c.spr(), c.L(F + 48));
    Vu0MatRotateY(c.vu(), c.spr(), c.L(F + 52));
    Vu0MatTranslate(c.vu(), c.spr(), Neg(c.L(F + 0)), Neg(c.L(F + 4)), Neg(c.L(F + 8)));
    MatStoreGuest(c, s1 + 256);
    Vu0Pop(c);
    Vu0Unlock(c);
    const uint32_t target = c.L(c.L(F + 100) + 16);
    if (target == 0) Refuse("0x0037c138: view without a target (bounds path not ported)");
    uint32_t far = Add(CarDepth(c, target, s1 + 256), 0x3f333333u);
    uint32_t k = c.L(s3);
    f20 = kZero;
    if (Le(k, f20)) k = f20;
    if (Le(f21, k)) k = f21;
    far = Mul(far, k);
    if (Le(far, 0x3a83126eu)) far = 0x3a83126eu;
    if (Le(0x47c35000u, far)) far = 0x47c35000u;
    {
        const uint32_t nearLimit = NearCurve(f22);
        if (Lt(far, nearLimit)) far = nearLimit;
    }
    f22 = Div(f22, f27);
    const uint32_t f1 = Neg(c.L(F + 4)), f2 = Neg(c.L(F + 8)), f0 = Neg(c.L(F + 0));
    const uint32_t f3 = c.L(F + 48), f4 = c.L(F + 52), f5 = c.L(F + 56);
    c.S(s1 + 8, far);
    c.S(s1 + 52, f3);
    c.S(s1 + 12, f22);
    c.S(s1 + 56, f4);
    c.S(s1 + 60, f5);
    c.S(s1 + 40, f0);
    c.S(s1 + 44, f1);
    c.S(s1 + 48, f2);
    uint32_t flags = 0;
    if (Lt(f20, c.L(s4 + 12))) flags = 0x2000;
    if (Lt(f20, c.L(s4 + 16))) flags |= 0x4000;
    if (Lt(f20, c.L(s4 + 20))) flags |= 0x8000;
    c.S(F + 104, flags);
    c.S(s1 + 388, 0);
    c.S(s1 + 236, flags);
    c.S(s1 + 392, 0);
    if (c.L(F + 96) != 0) c.S(s1 + 232, 3);
}

// CameraVariable::vf12 0x003794a8 (via CameraDesigner::vf12 0x0037c048): lens terms from the fov cam[+12].
void DesignerLens(Cam& c, uint32_t cam) {
    constexpr uint32_t kRad = 0x3c8efa34u;
    uint32_t f12 = Mul(Mul(c.L(cam + 12), kHalf), kRad);
    uint32_t f20 = Div(kOne, LibmTan(f12));
    f12 = Mul(Mul(c.L(cam + 12), kHalf), kRad);
    f20 = Mul(f20, 0x3f3340cdu);
    const uint32_t f14 = Div(kOne, LibmTan(f12));
    c.S(cam + 36, f14);   // 0x00378f18
    c.S(cam + 28, f20);
    c.S(cam + 32, kOne);
}


void DesignerStep(Cam& c, uint32_t s7, uint32_t race, uint32_t pad, uint32_t view, uint32_t, uint32_t sp) {
    const uint32_t F = sp - 144;
    const bool fresh = c.L(s7 + 320) == 0;
    // history: one block of 108 bytes (+4 .. +108 -> +112 .. +216); repeated after the update on a camera's first
    // frame (0x00379240)
    const auto history = [&c, s7]() {
        const uint32_t s0 = s7 + 108;
        const uint32_t f2 = c.L(s0 - 104), f1 = c.L(s0 - 100), f0 = c.L(s0 - 96);
        c.S(s0 + 4, f2);
        c.S(s0 + 8, f1);
        c.S(s0 + 12, f0);
        Copy3(c, s0 - 92, s0 + 16);
        const uint32_t g1 = c.L(s0 - 80), g2 = c.L(s0 - 76), g0 = c.L(s0 - 72);
        c.S(s0 + 28, g1);
        c.S(s0 + 32, g2);
        c.S(s0 + 36, g0);
        Copy3(c, s0 - 68, s0 + 40);
        for (uint32_t k = 0; k < 5; ++k) Copy3(c, s0 - 56 + 12 * k, s0 + 52 + 12 * k);
    };
    history();
    const uint32_t a1 = c.L(s7 + 320);
    if (a1 != 0) c.Sb(s7 + 363, 1);
    c.S(s7 + 320, SatInc(a1));
    c.S(s7 + 324, SatInc(c.L(s7 + 324)));
    c.Sb(s7 + 364, 0);
    const VCall up = Virtual(c, s7, 0, 80);
    // vf +80: CameraDesigner::vf10 0x0037c138 (frame 256 bytes) / CameraOnBoard::vf10 0x0037a458 (frame 144 bytes)
    if (up.self != s7) Refuse("0x00378f28: camera of an unknown class (vf +80)");
    if (up.fn == 0x0037c138u) DesignerUpdate(c, s7, view, F - 256);
    else if (up.fn == 0x0037a458u) OnBoardUpdate(c, s7, race, pad, view, F - 144);
    else if (up.fn == 0x0037d620u) PathanimUpdate(c, s7, F - 336);   // CameraPathanim::vf10
    else if (up.fn == 0x0037dc78u) PitCamUpdate(c, s7, race, pad, view, F - 368);   // CameraPitIn / Interrupt::vf10
    else Refuse("0x00378f28: camera of an unknown class (vf +80)");
    const uint32_t result = fresh ? 0 : 1;   // vf10 returns 1; movn v0, zero, s4
    Vu0Lock(c);
    Vu0Push(c);
    {
        uint32_t m[16];
        MatGuest(c, s7 + 256, m);
        Vu0MatLoad(c.vu(), c.spr(), m);
    }
    Vu0MatInvertRigid(c.vu(), c.spr());
    {
        c.S(F + 8, kZero);
        c.S(F + 4, kZero);
        c.S(F + 0, kZero);
        c.S(F + 12, kOne);
        const uint32_t in[4] = {kZero, kZero, kZero, kOne};
        uint32_t out[4];
        Vu0MatTransformPoint(c.vu(), out, in);
        for (uint32_t k = 0; k < 4; ++k) c.S(F + 4 * k, out[k]);
        c.S(s7 + 16, out[0]);
        c.S(s7 + 20, out[1]);
        c.S(s7 + 24, out[2]);
    }
    Vu0Pop(c);
    Vu0Unlock(c);
    const VCall lens = Virtual(c, s7, 0, 96);
    // vf +96: CameraDesigner::vf12 0x0037c048 / CameraOnBoard::vf12 0x0037a170
    if (lens.self != s7) Refuse("0x00378f28: camera of an unknown class (vf +96)");
    if (lens.fn == 0x0037c048u) DesignerLens(c, s7);
    else if (lens.fn == 0x0037a170u) OnBoardLens(c, s7);
    else if (lens.fn == 0x003794a8u) DesignerLens(c, s7);   // CameraVariable::vf12 (CameraPathanim)
    else Refuse("0x00378f28: camera of an unknown class (vf +96)");
    if (c.Lbu(s7 + 362) != 0) Refuse("0x00378f28: byte +362 set (target table path not ported)");
    if (result == 0) history();
}

} // namespace gt4::game::camera
