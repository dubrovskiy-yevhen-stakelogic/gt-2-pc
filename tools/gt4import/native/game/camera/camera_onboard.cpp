// CameraSys::CameraOnBoard per-frame update (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2),
// transcribed from the R5900 code; see camera_internal.h. Paths the oracle runs never reached refuse (cam_core.h).
#include "game/camera/camera_internal.h"

#include "game/camera/camera_designer.h"
#include "game/camera/camera_view.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/math/vu0_matrix.h"

namespace gt4::game::camera {

using namespace fpu;

namespace {
constexpr uint32_t kSixty = 0x42700000u;
constexpr uint32_t kDeg = 0x42652ee0u;   // 57.295776
constexpr uint32_t kPi = 0x40490fdau;
constexpr uint32_t k180 = 0x43340000u;

uint32_t Sqrt(uint32_t x) { return ee::FpuSqrt(x, nullptr); }

// 0x00384a70(f12 = w, f13 = p, a0 = q, a1 = rng): random target q[1] with probability p (<= 0: 0.29999998), then
// q[0] += (q[1] - q[0]) * w * 0.39999995.
void Wander(Cam& c, uint32_t q, uint32_t rng, uint32_t w, uint32_t p) {
    if (Le(p, kZero)) p = 0x3e999999u;
    if (Lt(CamRandom(c, rng), p)) {
        const uint32_t r = CamRandom(c, rng);
        c.S(q + 4, Sub(Add(r, r), kOne));
    }
    const uint32_t f0 = c.L(q), f1 = c.L(q + 4);
    c.S(q, Add(Mul(Mul(Sub(f1, f0), w), 0x3ecccccbu), f0));
}

// 0x00384b70(f12 = x, a0 = p): p[2] = x; p[1] += ((x - old p[2]) + p[1] * -12) / 60; p[0] += p[1] / 60.
void Spring12(Cam& c, uint32_t p, uint32_t x) {
    uint32_t f2 = c.L(p + 4);
    const uint32_t f4 = Mul(f2, 0xc1400000u);
    uint32_t f0 = Sub(x, c.L(p + 8));
    const uint32_t f3 = c.L(p);
    c.S(p + 8, x);
    f0 = Div(Add(f0, f4), kSixty);
    f2 = Add(f2, f0);
    const uint32_t f1 = Div(f2, kSixty);
    c.S(p + 4, f2);
    c.S(p, Add(f3, f1));
}

// 0x003853a0(f12 = x, a0 = p): p[2] = x; p[1] += ((x - p[0]) * 750 + p[1] * -17) / 60; p[0] += p[1] / 60.
void Spring750(Cam& c, uint32_t p, uint32_t x) {
    const uint32_t f4 = c.L(p);
    uint32_t f3 = c.L(p + 4);
    uint32_t f0 = Sub(x, f4);
    const uint32_t f1 = Mul(f3, 0xc1880000u);
    c.S(p + 8, x);
    f0 = Mul(f0, 0x443b8000u);
    f0 = Div(Add(f0, f1), kSixty);
    f3 = Add(f3, f0);
    const uint32_t f2 = Div(f3, kSixty);
    c.S(p + 4, f3);
    c.S(p, Add(f4, f2));
}

// 0x0037a448(t, a, b) = b + (a - b) * t
uint32_t Lerp448(uint32_t t, uint32_t a, uint32_t b) { return Add(b, Mul(Sub(a, b), t)); }
// 0x0037a418(t, a, b): d = (a - b) * (t - 0.5); (t - 0.5 < 0 ? -b : b) + (d + d)
uint32_t Signed418(uint32_t t, uint32_t a, uint32_t b) {
    const uint32_t a1 = Sub(a, b), t1 = Sub(t, kHalf);
    const uint32_t d = Mul(a1, t1);
    if (Lt(t1, kZero)) b = Neg(b);
    return Add(b, Add(d, d));
}

// 0x00384bc8 / 0x00384b28: p[0] clamped to [-1, 1] (c.le / c.lt variants give the same value)
uint32_t Clamp1(const Cam& c, uint32_t p) {
    uint32_t f0 = c.L(p);
    if (Le(f0, 0xbf800000u)) f0 = 0xbf800000u;
    if (Le(kOne, f0)) f0 = kOne;
    return f0;
}
uint32_t Clamp1Lt(const Cam& c, uint32_t p) {
    uint32_t f0 = c.L(p);
    if (Lt(f0, 0xbf800000u)) f0 = 0xbf800000u;
    if (Lt(kOne, f0)) f0 = kOne;
    return f0;
}
uint32_t ClampSym(uint32_t x, uint32_t lim) {   // c.le.s x, -lim -> -lim; c.le.s lim, x -> lim
    if (Le(x, Neg(lim))) x = Neg(lim);
    if (Le(lim, x)) x = lim;
    return x;
}

uint32_t ViewIndex(const Cam& c, uint32_t cam) {   // vf +184: CameraOnBoard::vf23 0x0037bb20
    const VCall v = Virtual(c, cam, 0, 184);
    if (v.fn != 0x0037bb20u || v.self != cam) Refuse("CameraOnBoard vf +184 of an unknown class");
    return c.L(cam + 384);
}

bool Flipped(const Cam& c, uint32_t cam) { return c.Lbu(cam + 619) != 0 || c.Lbu(cam + 617) != 0; }

constexpr uint64_t kClear363 = 0xffffffff00ffffffull;   // byte 3 of the doubleword (+360 -> +363, +616 -> +619)
constexpr uint64_t kClear621 = 0xffff00ffffffffffull;   // byte 5 (+616 -> +621)

// CameraOnBoard::vf39 0x0037ad40(cam, pad): view buttons of the controller block (pad = view + 208).
uint32_t OnBoardButtons(Cam& c, uint32_t cam, uint32_t pad) {
    int32_t s0 = c.Lb(pad + 25);
    const uint32_t car = c.L(c.L(cam + 396) + 24);
    const bool s3 = c.Lbu(car + 1350) != 6;   // sltiu s3, (0x003481c8: car byte +0x546 == 6), 1
    uint32_t v1 = c.Lbu(cam + 618);
    if (v1 == 0) s0 = 0;
    uint32_t s4 = 0;
    if (s0 != 0) Refuse("0x0037ad40: view change button (0x0037bc20 path) not ported");
    if (v1 != 0) {
        const uint32_t a1 = Flipped(c, cam) ? 1u : 0u;
        uint64_t d = c.Ld(cam + 616) & kClear363;
        c.Sd(cam + 616, d);
        if (c.Lbu(pad + 24) != 0) c.Sd(cam + 616, (d & kClear363) | 0x01000000ull);
        if (s3 && c.Lbu(pad + 29) != 0) c.Sd(cam + 616, (c.Ld(cam + 616) & kClear363) | 0x01000000ull);
        const uint32_t now = Flipped(c, cam) ? 1u : 0u;
        if (a1 != now) {
            c.S(cam + 628, 0);
            s4 = 1;
            c.Sd(cam + 360, c.Ld(cam + 360) & kClear363);
        }
    }
    c.Sd(cam + 616, c.Ld(cam + 616) & kClear621);
    const uint32_t idx = ViewIndex(c, cam);
    if ((idx == 0 || idx == 25) && !Flipped(c, cam)) c.Sd(cam + 616, (c.Ld(cam + 616) & kClear621) | 0x10000000000ull);
    if (s3 && c.Lbu(cam + 618) != 0) {
        const uint32_t i2 = ViewIndex(c, cam);
        if (i2 == 0 || i2 == 25) {
            uint32_t f3 = kZero;
            const uint32_t f4 = c.L(cam + 628);
            if (c.Lbu(pad + 26) != 0) f3 = 0xc2700000u;
            if (c.Lbu(pad + 27) != 0) f3 = kSixty;
            const uint32_t f0 = Mul(Sub(f3, f4), 0x3e4ccccbu);
            c.S(cam + 628, Add(f4, f0));
            if (!Eq(f3, kZero)) c.Sd(cam + 616, c.Ld(cam + 616) & kClear621);
        }
    }
    return s4;
}

// 0x0037b580(cam): view matrix of the mounted views (index 2..24 except 20) on the VU0 current matrix: the car
// model's view table entry (position +0 / +4 / +8, angles +12 / +16 / +20, +24 lens, +28 flags), the spring shake
// (flag 4 clear or byte +613), the flipped rear view (index 6), the car's attitude, the inverse car position; the
// camera's position / angle words, the fov 2 atan(1 / e +24) in degrees and byte +614.
void OnBoardViewMounted(Cam& c, uint32_t cam) {
    uint32_t f28 = kZero;
    const uint32_t owner = c.L(cam + 396);
    const uint32_t model = c.L(owner + 10368), s2 = c.L(owner + 24);
    const VCall mv = Virtual(c, model, 8, 80);
    if (mv.fn != 0x00390540u) Refuse("0x0037b580: car model vf +80 of an unknown class");
    const uint32_t holder = c.L(mv.self + 24);   // 0x00450fb0(model + 24)
    const uint32_t table = holder ? c.L(holder + 16) : 0u;
    if (!table) Refuse("0x0037b580: car model without a view table");
    const uint32_t e = c.L(table + 68) + (ViewIndex(c, cam) << 5);
    const uint32_t z = c.L(e + 8);
    uint32_t f26 = c.L(e), f27 = c.L(e + 4), f24 = c.L(e + 12), f23 = c.L(e + 16), f25 = c.L(e + 20);
    const uint32_t f31 = Mul(CarBlend(c, s2, 0x8c0, 0x670, kZero), kDeg);         // 0x00344888
    const uint32_t f30 = Mul(Neg(CarBlend(c, s2, 0x8bc, 0x66c, kZero)), kDeg);    // 0x00344858
    const uint32_t f29 = Mul(Neg(CarBlend(c, s2, 0x8c4, 0x674, kZero)), kDeg);    // 0x003448b8
    auto& vu = c.vu();
    uint8_t* spr = c.spr();
    if ((c.L(e + 28) & 4) == 0 || c.Lbu(cam + 613) != 0) {   // 0x0037b690
        Vu0MatRotateX(vu, spr, Mul(Clamp1Lt(c, cam + 440), 0x3f333333u));   // 0x00384b28, 0x004a7988
        Vu0MatRotateY(vu, spr, Mul(Clamp1Lt(c, cam + 452), 0x3f333333u));   // 0x00384b28, 0x004a79b0
        {
            const uint32_t f0 = Clamp1(c, cam + 464);                         // 0x00384bc8
            f26 = Add(f26, Add(f0, f0));
        }
        {
            const uint32_t f0 = Clamp1(c, cam + 476);
            f27 = Add(f27, Add(f0, f0));
        }
    }
    if ((c.Lbu(cam + 619) != 0 || c.Lbu(cam + 617) != 0) && ViewIndex(c, cam) == 6) {   // 0x0037b6e0
        f24 = Neg(f24);
        f25 = Neg(f25);
        f23 = Add(f23, k180);
        f28 = k180;
    }
    Vu0MatRotateZ(vu, spr, f25);
    Vu0MatRotateX(vu, spr, f24);
    Vu0MatRotateY(vu, spr, f23);
    Vu0MatTranslate(vu, spr, f26, f27, z);
    Vu0MatRotateZ(vu, spr, f31);
    Vu0MatRotateX(vu, spr, f30);
    Vu0MatRotateY(vu, spr, f29);
    {
        const uint32_t x = Neg(CarBlend(c, s2, 0x8a4, 0x888, kZero));   // 0x00344798
        const uint32_t y = Neg(CarBlend(c, s2, 0x8a8, 0x88c, kZero));   // 0x003447f8
        const uint32_t w = Neg(CarBlend(c, s2, 0x8ac, 0x890, kZero));   // 0x00344828
        Vu0MatTranslate(vu, spr, x, y, w);
    }
    c.S(cam + 76, f23);
    c.S(cam + 80, f24);
    c.S(cam + 84, f25);
    c.S(cam + 64, f26);
    c.S(cam + 68, f27);
    c.S(cam + 52, f29);
    c.S(cam + 72, z);
    c.S(cam + 56, f30);
    c.S(cam + 60, f31);
    c.S(cam + 40, Neg(CarBlend(c, s2, 0x8a4, 0x888, kZero)));
    c.S(cam + 44, Neg(CarBlend(c, s2, 0x8a8, 0x88c, kZero)));
    c.S(cam + 48, Neg(CarBlend(c, s2, 0x8ac, 0x890, kZero)));
    c.S(cam + 8, 0x42c80000u);                                           // 100.0
    c.S(cam + 632, Add(c.L(e + 16), f28));
    {
        const uint32_t a = LibmAtan(Div(kOne, c.L(e + 24)));             // 0x0057d008
        c.S(cam + 12, Div(Add(a, a), 0x3c8efa34u));                       // / 0.01745329
    }
    c.Sd(cam + 608, (c.Ld(cam + 608) & 0xff00ffffffffffffull) | 0x1000000000000ull);
    if (c.Lbu(cam + 615) != 0) {
        c.S(cam + 12, c.L(cam + 392));
        c.Sd(cam + 608, (c.Ld(cam + 608) & 0xff00ffffffffffffull) | 0x1000000000000ull);
    }
}

// 0x0037b020(cam): view matrix of the bumper / driver views (index 0, 1, 25) on the VU0 current matrix.
void OnBoardViewNear(Cam& c, uint32_t cam) {
    uint32_t f27 = kZero;
    const uint32_t owner = c.L(cam + 396);
    const uint32_t model = c.L(owner + 10368), s2 = c.L(owner + 24);
    const VCall mv = Virtual(c, model, 8, 80);
    if (mv.fn != 0x00390540u) Refuse("0x0037b020: car model vf +80 of an unknown class");
    const uint32_t holder = c.L(mv.self + 24);   // 0x00450fb0(model + 24)
    const uint32_t s0 = holder ? c.L(holder + 16) : 0u;
    uint32_t f28 = c.L(cam + 388);
    auto& vu = c.vu();
    uint8_t* spr = c.spr();
    uint32_t idx = ViewIndex(c, cam);
    if (idx == 0 || idx == 25) {
        Vu0MatRotateX(vu, spr, Mul(Mul(Clamp1(c, cam + 476), 0x41000000u), c.L(cam + 560)));
        {
            const uint32_t f0 = Clamp1(c, cam + 464);
            Vu0MatRotateY(vu, spr, Mul(Add(f0, f0), c.L(cam + 560)));
        }
        if (c.Lbu(cam + 613) != 0) {
            const uint32_t f20 = Mul(Clamp1Lt(c, cam + 440), 0x3f666666u);
            Vu0MatRotateY(vu, spr, Mul(Clamp1Lt(c, cam + 452), 0x3e999999u));
            Vu0MatRotateX(vu, spr, f20);
        }
        uint32_t f21 = c.L(cam + 488), f20 = c.L(cam + 500), f0 = c.L(cam + 512);   // 0x00385408
        f21 = ClampSym(f21, 0x42b40000u);
        f20 = ClampSym(f20, 0x42b40000u);
        f0 = ClampSym(f0, 0x42b40000u);
        Vu0MatRotateZ(vu, spr, f0);
        Vu0MatRotateX(vu, spr, f21);
        Vu0MatRotateY(vu, spr, f20);
        f21 = ClampSym(c.L(cam + 524), 0x3f199999u);
        f20 = ClampSym(c.L(cam + 536), 0x3dccccccu);
        f0 = ClampSym(c.L(cam + 548), 0x3e999999u);
        Vu0MatTranslate(vu, spr, f21, f20, f0);
    }
    idx = ViewIndex(c, cam);
    if (idx == 0 || idx == 25) {
        Vu0MatRotateY(vu, spr, c.L(cam + 628));
        f27 = c.L(cam + 628);
    }
    uint32_t a0 = ViewIndex(c, cam);
    if (a0 == 25) a0 = 0;
    if (!s0) Refuse("0x0037b020: car model without a view table");
    if (!(c.Ls(s0 + 64) < 3)) {
        const uint32_t e = c.L(s0 + 68) + (a0 << 5);
        Vu0MatTranslate(vu, spr, c.L(e), c.L(e + 4), c.L(e + 8));
        c.S(cam + 64, c.L(e));
        c.S(cam + 68, c.L(e + 4));
        c.S(cam + 72, c.L(e + 8));
    }
    const uint32_t f26 = kZero;
    uint32_t f25 = CarBlend(c, s2, 0x8c4, 0x674, f26);   // 0x003448b8
    uint32_t f21 = CarBlend(c, s2, 0x8bc, 0x66c, f26);   // 0x00344858
    uint32_t f23 = CarBlend(c, s2, 0x8c0, 0x670, f26);   // 0x00344888
    const uint32_t v = ViewIndex(c, cam);
    if (v == 0 || v == 25) {
        if (v == 25) Vu0MatRotateZ(vu, spr, Mul(Neg(c.L(cam + 400)), 0x41700000u));
        // 0x0034a760(car): float at car[+4] + 48 * byte car[+0x544] + 0xcad0
        f21 = Add(f21, c.L(c.L(s2 + 4) + 48u * c.Lbu(s2 + 1348) + 0xcad0u));
    } else {
        f25 = Sub(f25, CarBlend(c, s2, 0x994, 0x700, f26));   // 0x00345138
        f23 = f26;
        f21 = Sub(f21, CarBlend(c, s2, 0x998, 0x704, f26));   // 0x00345168
    }
    if (Flipped(c, cam)) {
        f21 = Neg(f21);
        f23 = Neg(f23);
        f25 = Add(f25, kPi);
        f27 = Add(f27, k180);
    }
    f21 = Neg(f21);
    uint32_t f20 = Neg(f25);
    f23 = Mul(f23, kDeg);
    f21 = Mul(f21, kDeg);
    f20 = Mul(f20, kDeg);
    f23 = Add(f23, f26);
    Vu0MatRotateZ(vu, spr, f23);
    Vu0MatRotateX(vu, spr, f21);
    Vu0MatRotateY(vu, spr, f20);
    c.S(cam + 52, f20);
    c.S(cam + 56, f21);
    c.S(cam + 60, f23);
    c.S(cam + 40, Neg(CarBlend(c, s2, 0x8a4, 0x888, kZero)));   // 0x00344798
    c.S(cam + 44, Neg(CarBlend(c, s2, 0x8a8, 0x88c, kZero)));   // 0x003447f8
    c.S(cam + 48, Neg(CarBlend(c, s2, 0x8ac, 0x890, kZero)));   // 0x00344828
    {
        const uint32_t x = Neg(CarBlend(c, s2, 0x8a4, 0x888, kZero));
        const uint32_t y = Neg(CarBlend(c, s2, 0x8a8, 0x88c, kZero));
        const uint32_t z = Neg(CarBlend(c, s2, 0x8ac, 0x890, kZero));
        Vu0MatTranslate(vu, spr, x, y, z);
    }
    c.S(cam + 632, f27);
    uint64_t w = c.Ld(cam + 608) & 0xff00ffffffffffffull;
    c.Sd(cam + 608, w);
    c.S(cam + 8, 0x42c80000u);
    if (c.Lbu(cam + 615) != 0) {
        f28 = c.L(cam + 392);
        c.Sd(cam + 608, (w & 0xff00ffffffffffffull) | 0x1000000000000ull);
    }
    c.S(cam + 12, f28);
}
} // namespace

// CameraOnBoard::vf10 0x0037a458(cam, race, pad, view): one frame of the on-board camera. sp = its stack pointer.
uint32_t OnBoardUpdate(Cam& c, uint32_t s1, uint32_t, uint32_t pad, uint32_t view, uint32_t sp) {
    const uint32_t s4 = c.L(c.L(s1 + 396) + 24);
    c.S(s1 + 624, 0);
    {
        const VCall v = Virtual(c, s1, 0, 312);
        if (v.fn != 0x0037ad40u || v.self != s1) Refuse("CameraOnBoard vf +312 of an unknown class");
        OnBoardButtons(c, s1, pad);
    }
    const uint32_t s2 = ViewIndex(c, s1);
    {   // 0x0037a4e4: timed on-board states +636 (jump table 0x0069fab0); 2 / 3 (0x0037a558 / 0x0037a590):
        // t = (float)+320 / 60; +652 < t -> +232 = +660; state 3 also +656 < t -> +232 = 3
        const uint32_t state = c.L(s1 + 636);
        if (state == 2 || state == 3) {
            const uint32_t t = Div(CvtSW(c.Ls(s1 + 320)), kSixty);
            if (Lt(c.L(s1 + 652), t)) c.S(s1 + 232, c.L(s1 + 660));
            if (state == 3 && Lt(c.L(s1 + 656), t)) c.S(s1 + 232, 3);
        } else if (state == 4) {   // 0x0037a5e0: 0x003fd528(car, sp, sp + 4, sp + 8) resets the +324 counter, else
            // from 481 on +652 = -1.0; then +652 < t -> +232 = 4, +656 < t -> +232 = 3
            if (EventB(c, s4, sp, sp + 4, sp + 8) != 0) c.S(s1 + 324, 0);
            else if (!(c.Ls(s1 + 324) < 481)) c.S(s1 + 652, 0xbf800000u);
            const uint32_t t = Div(CvtSW(c.Ls(s1 + 320)), kSixty);
            if (Lt(c.L(s1 + 652), t)) c.S(s1 + 232, 4);
            if (Lt(c.L(s1 + 656), t)) c.S(s1 + 232, 3);
        } else if (state - 1u < 5u) {
            Refuse("0x0037a458: on-board state +636 = 1 / 5 not ported");
        }
    }
    // 0x003fc698(view, sp + 16): position - previous position, then * 60
    const uint32_t v16 = sp + 16;
    Copy3(c, view + 20, v16);
    for (int k = 2; k >= 0; --k) c.S(v16 + 4 * k, Sub(c.L(v16 + 4 * k), c.L(view + 64 + 4 * k)));
    for (uint32_t k = 0; k < 3; ++k) c.S(v16 + 4 * k, Mul(c.L(v16 + 4 * k), kSixty));
    uint32_t f23 = kZero;
    for (uint32_t k = 0; k < 3; ++k) f23 = Add(f23, Mul(c.L(v16 + 4 * k), c.L(v16 + 4 * k)));   // 0x005f5010
    c.S(s1 + 560, 0);
    uint32_t f22 = c.L(s1 + 560);
    uint32_t f20 = Sub(f23, 0x40f6e9dfu);
    if (Le(f20, f22)) f20 = f22;
    const uint32_t rng = c.L(s1 + 436);
    if (Le(0x43f6e9dfu, f20)) f20 = 0x43f6e9dfu;
    f20 = Div(f20, 0x43f6e9dfu);
    Wander(c, s1 + 440, rng, f20, 0xbf800000u);
    Wander(c, s1 + 452, rng, f20, 0xbf800000u);
    if (s2 == 0 || s2 == 25) {
        uint32_t f21 = f22;
        for (uint32_t k = 0; k < 4; ++k) {
            const uint32_t w = s4 + 356 + 236 * k;
            f21 = Add(f21, Abs(Mul(c.L(w + 56), 0x3e999999u)));
            f21 = Add(f21, Abs(Div(c.L(w + 52), 0x3fc90fdau)));
        }
        if (Lt(CamRandom(c, rng), kHalf)) {
            uint32_t r = CamRandom(c, rng);
            Spring12(c, s1 + 464, Mul(Mul(Sub(r, kHalf), f21), 0x437a0000u));
            r = CamRandom(c, rng);
            Spring12(c, s1 + 476, Mul(Mul(Sub(r, kHalf), f21), 0x437a0000u));
        } else {
            Spring12(c, s1 + 464, kZero);
            Spring12(c, s1 + 476, kZero);
        }
        uint32_t f0 = Sqrt(f23);
        if (Le(f0, 0x4031c71cu)) f0 = 0x4031c71cu;
        if (Le(0x42055555u, f0)) f0 = 0x42055555u;
        f0 = Div(f0, 0x42055555u);
        uint32_t f25 = kZero, f26 = kZero, f24 = kZero;
        f23 = kZero;
        c.S(s1 + 560, f0);
        // 0x0034a8b0(car, sp + 8, sp + 4)
        const uint32_t slot = c.L(s4 + 4) + 48u * c.Lbu(s4 + 1348);
        if (c.L(slot + 0xcadc) != 0) {
            c.S(sp + 8, c.L(slot + 0xcad8));
            c.S(sp + 4, c.L(slot + 0xcad4));
            uint32_t f2 = c.L(sp + 8), f3 = c.L(sp + 4);
            f2 = Mul(f2, Abs(f2));
            f3 = Mul(f3, Abs(f3));
            f23 = Sqrt(Add(Abs(f2), Abs(f3)));
            c.S(s1 + 624, f23);
            const uint32_t f20b = 0x41200000u, f27 = 0x3f4ccccc;
            c.S(sp + 8, f2);
            c.S(sp + 4, f3);
            f25 = Mul(Neg(f2), f20b);
            const uint32_t f21b = Lerp448(CamRandom(c, rng), f27, 0x3ecccccc);
            const uint32_t f0b = Lerp448(CamRandom(c, rng), kHalf, 0x3dcccccc);
            f3 = c.L(sp + 4);
            uint32_t f1 = Mul(Abs(c.L(sp + 8)), f20b);
            uint32_t f2b = Mul(Abs(f3), f20b);
            const bool neg = Lt(f26, f3);
            f1 = Mul(f1, f0b);
            f2b = Mul(f2b, f21b);
            f24 = Add(f2b, f1);
            if (neg) f24 = Neg(f24);
            const uint32_t s = Signed418(CamRandom(c, rng), f27, 0x3dcccccc);
            f26 = Mul(Mul(f23, 0x40a00000u), s);
        } else {
            c.S(sp + 4, 0);
            c.S(sp + 8, 0);
        }
        f22 = Mul(f23, Signed418(CamRandom(c, rng), 0x3f4ccccc, 0x3ecccccc));
        f21 = Mul(f23, Signed418(CamRandom(c, rng), 0x3e4ccccc, 0x3d4ccccc));
        f20 = Mul(f23, Signed418(CamRandom(c, rng), 0x3e999999, 0x3cf5c28f));
        Spring750(c, s1 + 524, f22);
        Spring750(c, s1 + 536, f21);
        Spring750(c, s1 + 548, f20);
        Spring750(c, s1 + 488, f24);
        Spring750(c, s1 + 500, f25);
        Spring750(c, s1 + 512, f26);
    } else {
        Spring12(c, s1 + 464, Mul(c.L(s4 + 0x658), kHalf));   // 0x00345198
        {
            const uint32_t f0 = c.L(s4 + 0x65c);              // 0x003451a8
            Spring12(c, s1 + 476, Add(f0, f0));
        }
        for (uint32_t o : {524u, 536u, 548u, 488u, 500u, 512u}) Spring750(c, s1 + o, f22);
    }
    {
        uint32_t f12 = Div(c.L(s4 + 0x664), 0x411cccccu);   // 0x003451b0 / 9.799999
        if (Le(f12, 0xc0400000u)) f12 = 0xc0400000u;
        if (Le(0x40400000u, f12)) f12 = 0x40400000u;
        Spring(c, s1 + 400, f12);
    }
    Vu0Lock(c);
    Vu0Push(c);
    Vu0MatIdentity(c.vu(), c.spr());
    if (c.Lbu(s1 + 612) != 0) {
        uint32_t f12 = kZero;
        const uint32_t f2 = c.L(s1 + 608);
        if (Lt(kZero, f2)) {
            f12 = Div(CvtSW(c.Ls(s1 + 320)), Mul(f2, kSixty));
            if (Le(f12, kZero)) f12 = kZero;
            if (Le(kOne, f12)) f12 = kOne;
        }
        Vu0MatRotateZ(c.vu(), c.spr(), GeoHermiteRemap(c.g().At(s1 + 568), f12));
    }
    if (s2 < 26) {
        if (s2 == 20) Refuse("0x0037a458: view index 20 (0x0037b918) not ported");
        if (s2 == 0 || s2 == 1 || s2 == 25) OnBoardViewNear(c, s1);
        else OnBoardViewMounted(c, s1);   // 0x0037b580
    }
    MatStoreGuest(c, s1 + 256);
    Vu0Pop(c);
    Vu0Unlock(c);
    return 1;
}

// CameraOnBoard::vf12 0x0037a170(cam): 0x00378f18(cam, 1, 1, 1 / tan(cam[+12] * 0.5 * pi / 180)).
void OnBoardLens(Cam& c, uint32_t cam) {
    const uint32_t t = LibmTan(Mul(Mul(c.L(cam + 12), kHalf), 0x3c8efa34u));   // 0x0057d380
    const uint32_t f14 = Div(kOne, t);
    c.S(cam + 36, f14);   // 0x00378f18
    c.S(cam + 28, kOne);
    c.S(cam + 32, kOne);
}

} // namespace gt4::game::camera
