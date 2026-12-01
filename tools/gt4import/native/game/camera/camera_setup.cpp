// Camera system construction / reset (camera_setup.h). Transcribed from the R5900 code of CORE.GT4 US 1.01; offsets
// and constants are the original's.
#include "game/camera/camera_setup.h"

#include <array>
#include <vector>

#include "game/camera/cam_core.h"
#include "game/camera/camera_internal.h"
#include "game/camera/camera_view.h"
#include "game/math/libm.h"
#include "game/menu/rng.h"

namespace gt4::game::camera {

using namespace fpu;

namespace {

constexpr uint32_t kOptions = 0x00622f4cu;      // options object pointer (lui 0x62 / 12108)
constexpr uint32_t kGlobalRng = 0x00874d50u;
constexpr uint32_t kVtBase = 0x00688450u;       // 0x0044f188
constexpr uint32_t kVtManager = 0x0067a078u;
constexpr uint32_t kVtVariable = 0x0067a498u;   // CameraVariable (0x00378ae0)

void Memset0(Cam& c, uint32_t a, uint32_t n) {   // 0x005a48d8(a, 0, n), n = 12 here: word stores
    for (uint32_t k = 0; k < n; k += 4) c.S(a + k, 0);
}

void ClearByte(Cam& c, uint32_t a) { c.Sb(a, 0); }

// 0x00378ae0: CameraVariable base ctor.
void VariableCtor(Cam& c, uint32_t o) {
    c.S(o, kVtBase);
    c.S(o, kVtVariable);
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t s = o + 108 * i;
        c.S(s + 4, kOne);
        c.S(s + 8, kOne);
        c.S(s + 12, 0x428c0000u);   // 70.0
        Memset0(c, s + 16, 12);
        c.S(s + 28, kOne);
        c.S(s + 32, kOne);
        c.S(s + 36, kOne);
        for (uint32_t off = 40; off <= 100; off += 12) Memset0(c, s + off, 12);
    }
    ClearByte(c, o + 363);
}

// 0x00378cb8: CameraVariable::vf11 (reset), also reached through 0x00379cc0 / 0x0037bee0.
void VariableReset(Cam& c, uint32_t o) {
    for (uint32_t a1 = 0; a1 < 4; ++a1)
        for (uint32_t a0 = 0; a0 < 4; ++a0) c.S(o + 256 + 4 * a1 + 16 * a0, a1 == a0 ? kOne : 0);
    c.S(o + 328, 0);
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t s = o + 108 * i;
        c.S(s + 4, kOne);
        c.S(s + 8, 0x42c80000u);    // 100.0
        c.S(s + 12, 0x428c0000u);   // 70.0
        Memset0(c, s + 16, 12);
        for (uint32_t off = 40; off <= 100; off += 12) Memset0(c, s + off, 12);
    }
    ClearByte(c, o + 363);
    Memset0(c, o + 220, 12);
    ClearByte(c, o + 365);
    c.S(o + 232, 1);
    c.S(o + 332, kOne);
    c.S(o + 336, 10000);
    c.S(o + 340, static_cast<uint32_t>(-60));
    c.S(o + 348, 0x45abe000u);      // 5500.0
    c.S(o + 236, 0);
    c.S(o + 320, 0);
    c.S(o + 324, 0);
    c.S(o + 344, 0);
    c.S(o + 352, 0);
    for (uint32_t b = 361; b >= 356; --b) ClearByte(c, o + b);
    ClearByte(c, o + 362);
}

void OnBoardCtor(Cam& c, uint32_t o) {   // 0x00379c08
    VariableCtor(c, o);
    c.S(o + 396, 0);
    c.S(o + 388, 0x42b40000u);      // 90.0
    c.S(o + 0, 0x0067a5d8u);
    c.S(o + 384, 0);
}

// The 15 new() blocks of one view, in the ctor's order (manager + 412 k + 344 + 4 j).
void ObjectCtor(Cam& c, int j, uint32_t o) {
    switch (j) {
    case 0: OnBoardCtor(c, o); break;   // 704 B, 0x00379c08
    case 1:                              // 1344 B, CameraDesigner 0x0037be30
        VariableCtor(c, o);
        c.S(o + 424, 0);
        c.S(o + 400, 0);
        c.S(o + 0, 0x0067a758u);
        c.S(o + 408, 0);
        break;
    case 2:   // 448 B, 0x0037cbb8
        VariableCtor(c, o);
        c.S(o + 384, 0);
        c.S(o + 0, 0x0067a8a0u);
        break;
    case 3:   // 512 B, 0x0037d288 (+388: 0x003ebb90)
        VariableCtor(c, o);
        c.S(o + 0, 0x0067ab70u);
        c.S(o + 392, 0);
        c.S(o + 388, 0xffffffffu);
        c.S(o + 384, 0);
        break;
    case 4:   // 448 B, 0x0037db50
    case 5:   // 448 B, 0x0037e360 = 0x0037db50 + vtable
        VariableCtor(c, o);
        c.S(o + 388, 0xffffffffu);
        c.S(o + 0, 0x0067ae00u);
        if (j == 5) c.S(o + 0, 0x0067acb8u);
        break;
    case 6:   // 1472 B, 0x0037e430
        VariableCtor(c, o);
        c.S(o + 396, 0);
        c.S(o + 0, 0x0067af48u);
        break;
    case 7:   // 448 B, 0x00381bf0
        VariableCtor(c, o);
        c.S(o + 0, 0x0067b320u);
        break;
    case 8:   // 512 B, 0x0037fb40
        VariableCtor(c, o);
        c.S(o + 384, 0);
        c.S(o + 0, 0x0067b090u);
        break;
    case 9:   // 768 B, 0x0037cdf8 = 0x00379c08 + vtable, bytes +704..+707, +708
        OnBoardCtor(c, o);
        c.S(o + 0, 0x0067a9e8u);
        for (uint32_t b = 704; b < 708; ++b) ClearByte(c, o + b);
        c.S(o + 708, 0xffffffffu);
        break;
    case 10:   // 576 B, 0x00380da8
        VariableCtor(c, o);
        c.S(o + 0, 0x0067b1d8u);
        break;
    case 11:   // 768 B, 0x00382c98
        VariableCtor(c, o);
        c.S(o + 384, 0);
        c.S(o + 0, 0x0067b468u);
        break;
    case 12:   // 832 B, 0x00383400
        VariableCtor(c, o);
        c.S(o + 0, 0x0067b5b0u);
        break;
    case 13:   // 448 B, 0x00383c68
        VariableCtor(c, o);
        c.S(o + 0, 0x0067b6f8u);
        break;
    default:   // 20 B block: no ctor
        break;
    }
}

// Per-object RNG pointer setters after the ctors (a1 = manager + 4): {object index j, field offset}, ctor order.
constexpr std::array<std::pair<int, uint32_t>, 11> kRngFields = {{
    {0, 436}, {1, 428}, {9, 436}, {10, 384}, {4, 392}, {5, 392}, {6, 388}, {7, 384}, {11, 388}, {12, 384}, {13, 384}}};

// 0x003fbab0(view + 16, org, rng, index 0).
void ViewStateReset(Cam& c, uint32_t p, uint32_t org, uint32_t rng, int32_t index) {
    c.S(p + 4, rng);
    c.S(p + 0, org);
    c.S(p + 8, 0);
    c.Sh(p + 12, static_cast<uint16_t>(index));
    c.S(p + 16, 0);
    if (org) {
        const uint32_t list = c.L(org + 96);
        if (index < 0) index = 0;
        c.S(p + 8, 1);
        const int32_t n = c.Ls(list);
        if (!(index < n)) index = n - 1;
        const uint32_t entry = c.L(c.L(list + 8) + 4u * static_cast<uint32_t>(index));
        c.Sh(p + 12, static_cast<uint16_t>(index));
        c.S(p + 16, entry);
    }
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t s = p + 44 * i;
        Memset0(c, s + 20, 12);
        Memset0(c, s + 32, 12);
        c.S(s + 44, 0);
        c.S(s + 48, 0);
        c.S(s + 52, 0);
        c.S(s + 56, 0);
        c.S(s + 60, 0);
    }
    c.S(p + 108, 0);
    c.S(p + 112, 0);
    c.S(p + 116, kOne);
    {   // 0x0036f710(p + 180, 1.0, 0.04, 0.01, f15): cubic coefficients
        const uint32_t q = p + 180, f12 = kOne, f13 = 0x3d23d70au, f14 = 0x3c23d70au, f15 = 0x3d0b4395u;
        const uint32_t f1 = Div(f13, f12);
        c.S(q + 0, f12);
        c.S(q + 4, f13);
        c.S(q + 8, f14);
        const uint32_t f2 = Div(f15, f14);
        c.S(q + 12, f15);
        uint32_t f0 = Mul(f1, 0xc0000000u);
        c.S(q + 24, f1);
        f0 = Sub(f0, f2);
        const uint32_t g1 = Add(f1, f2);
        f0 = Add(f0, 0x40400000u);
        c.S(q + 20, f0);
        c.S(q + 16, Sub(g1, 0x40000000u));
    }
    for (uint32_t i = 0; i < 3; ++i) {
        c.S(p + 120 + 20 * i, 0);
        ClearByte(c, p + 136 + 20 * i);
    }
    for (uint32_t i = 0; i < 3; ++i) {   // 0x003fc108
        c.Sb(p + 137 + 20 * i, 1);
        c.S(p + 124 + 20 * i, 0);
        c.S(p + 128 + 20 * i, 0);
    }
}

// Accepts the vf +88 entry of a camera object as one of the CameraVariable::vf11 bodies.
void CheckVf11(const Cam& c, uint32_t o) {
    const VCall v = Virtual(c, o, 0, 88);
    if (v.self != o || (v.fn != 0x00378cb8u && v.fn != 0x00379cc0u && v.fn != 0x0037bee0u))
        throw CamRefusal{"0x00372970: camera object vf +88 of an unknown class"};
}

// 0x00372970(manager, org).
void ManagerReset(Cam& c, uint32_t m, uint32_t org) {
    // validation before any write: the 6 x 14 objects' vf11 and, with org, the course pack REP4 count
    for (uint32_t k = 0; k < 6; ++k)
        for (uint32_t j = 0; j < 14; ++j) {
            const uint32_t o = c.L(m + 412 * k + 344 + 4 * j);
            if (!o) throw CamRefusal{"0x00372970: camera object missing"};
            CheckVf11(c, o);
        }
    if (!c.L(m + 412 * 0 + 400)) throw CamRefusal{"0x00372970: 20-byte block missing"};
    {   // 0x003fb430(manager + 2496)
        const uint32_t p = m + 2496;
        for (uint32_t a3 = 0; a3 < 4; ++a3)
            for (uint32_t a1 = 0; a1 < 4; ++a1) c.S(p + 4 * a3 + 16 * a1, a3 == a1 ? kOne : 0);
        c.S(p + 68, 0x3dccccccu);
        c.S(p + 72, 0x443b8000u);
        c.S(p + 64, kOne);
        c.S(p + 80, 0);
        c.S(p + 76, kOne);
    }
    c.S(m + 2488, 1);
    for (uint32_t base : {2624u, 2688u})
        for (uint32_t r = 0; r < 4; ++r)
            for (uint32_t col = 0; col < 4; ++col) c.S(m + base + 16 * r + 4 * col, r == col ? kOne : 0);
    c.S(m + 2492, 0);
    c.S(m + 2752, 0);
    ClearByte(c, m + 2760);
    c.S(m + 2756, 0);
    ClearByte(c, m + 2761);
    c.S(m + 2768, 0xffffffffu);
    c.S(m + 2764, 0);
    for (uint32_t i = 0; i < 6; ++i) {
        c.S(m + 2772 + 4 * i, 5);
        c.S(m + 2796 + 4 * i, 0);
    }
    SoundLevelsReset(c, m + 2944, org);   // 0x004009f0
    ShakeReset(c, m + 3008, m + 4);       // 0x00400758
    uint32_t s4 = c.L(m + 8) == 0 ? 1u : 0u;
    if (c.L(m + 12) == 1) s4 = 2;
    c.S(m + 3112, 0);
    c.S(m + 3116, 0);
    c.S(m + 3120, 1);
    if (org) c.S(m + 3120, c.L(c.L(org + 132) + 3372));
    if (c.Lbu(m + 3108) != 0) s4 = c.Lbu(m + 3109) ? 2u : 1u;
    for (uint32_t k = 0; k < 6; ++k) {
        const uint32_t s0 = m + 412 * k + 16;
        ViewStateReset(c, s0, org, m + 4, 0);
        PadReset(c, m + 412 * k + 224, 0);
        c.S(s0 + 296, 9);
        c.S(s0 + 308, 9);
        c.S(s0 + 300, 0);
        c.S(s0 + 304, 0xffffffffu);
        c.S(s0 + 312, s4);
        c.S(s0 + 316 + 8, 0);   // 0x00385290(manager + 412 k + 332)
        c.S(s0 + 316 + 0, 0);
        c.S(s0 + 316 + 4, 0);
        c.S(s0 + 396, k);
        c.S(s0 + 400, 0xffffffffu);
        c.S(s0 + 404, 0xffffffffu);
        c.S(s0 + 408, 0);
        for (uint32_t j = 0; j < 14; ++j) VariableReset(c, c.L(s0 + 328 + 4 * j));
        {   // 0x003ff750(20-byte block, manager + 4, 0)
            const uint32_t o = c.L(s0 + 384);
            c.S(o + 8, m + 4);
            c.S(o + 0, 0);
            c.S(o + 12, 2);
            c.S(o + 16, 0);
            c.S(o + 4, 0);
        }
        c.S(s0 + 388, 0);
        for (uint32_t b = 0; b < 4; ++b) ClearByte(c, m + 412 * k + 408 + b);
    }
    ClearByte(c, m + 3105);
    c.Sb(m + 3104, 1);
    c.S(m + 3100, 0);
    if (org) {
        const int32_t n = c.Ls(c.L(c.L(c.L(org + 128) + 4) + 176) + 52);
        if (n > 0) {
            const uint32_t f = CamRandom(c, m + 4);   // 0x00578598(manager + 4)
            ClearByte(c, m + 3104);
            const int32_t v = CvtWS(Mul(f, 0x43800000u));
            c.S(m + 3100, static_cast<uint32_t>(v % n));
        }
    }
}

uint32_t Opt(const Cam& c, uint32_t off) { return c.L(c.L(kOptions) + off); }

// 0x00439288 -> 0x004392e0(out): projection matrix from the display settings (options + 0x38cd4 / + 0x39ff4).
void Projection(Cam& c, uint32_t out) {
    const uint32_t a1 = c.L(kOptions) + 0x38cd4u, v0 = c.L(kOptions) + 0x39ff4u;
    const uint32_t t1w = c.L(a1);
    const int32_t a3 = 1 - c.Ls(v0 + 144), a2 = c.Ls(v0 + 140) - 1;
    const bool t0 = ((static_cast<int32_t>(t1w) >> 1) & 1) != 0, t1 = (t1w & 1) != 0;
    const uint32_t k = 0x3a83126eu;
    const uint32_t sp0 = Mul(c.L(a1 + 12), k), sp4 = Mul(c.L(a1 + 16), k);
    const uint32_t f12 = Add(Add(Mul(c.L(a1 + 28), k), sp0), Mul(c.L(a1 + 32), k));
    const uint32_t f24 = Add(Add(Mul(c.L(a1 + 36), k), sp4), Mul(c.L(a1 + 40), k));
    const uint32_t f21 = Mul(c.L(a1 + 8), k), f23 = c.L(a1 + 20), f30 = c.L(a1 + 24), f31 = c.L(a1 + 4);
    uint32_t f29 = 0, f22 = 0, f25 = kOne, f27 = 0, f26 = kOne, f28 = 0;
    if (t1) {
        const uint32_t a = LibmAtan2(f12, Add(f21, f21));
        uint32_t f20 = Mul(a, CvtSW(a2));
        f20 = Add(f20, f20);
        f25 = LibmCos(f20);
        f22 = LibmSin(f20);
    } else {
        f27 = Mul(f12, CvtSW(a2));
    }
    if (t0) {
        const uint32_t f0 = Mul(f21, f21);
        uint32_t f13 = Add(Mul(f27, f27), f0);
        f13 = ee::FpuSqrt(f13, nullptr);
        const uint32_t a = LibmAtan2(f24, Add(f13, f13));
        uint32_t f20 = Mul(a, CvtSW(a3));
        f20 = Add(f20, f20);
        f26 = LibmCos(f20);
        f28 = LibmSin(f20);
    } else {
        f29 = Mul(f24, CvtSW(a3));
    }
    const uint32_t f1 = Add(f30, f30);
    const bool cond = Le(kOne, f23);
    const uint32_t f9 = Mul(f26, f25), f13 = Mul(f26, f22), f14 = Div(f1, sp4), f11 = Mul(f28, f25);
    const uint32_t f10 = Div(f1, sp0), f2a = Mul(f28, f22);
    uint32_t f12b = f31, f8 = f31;
    if (cond) f12b = Div(f8, f23);
    else f8 = Mul(f8, f23);
    const uint32_t f4a = Neg(f21);
    const uint32_t f3 = Mul(f27, f22), f1b = Mul(f27, f11), f6 = Mul(f21, f25), f0b = Mul(f29, f11);
    c.S(out + 60, kOne);
    c.S(out + 40, f9);
    const uint32_t f7 = Mul(f21, f26);
    uint32_t f4 = Mul(f4a, f2a);
    c.S(out + 48, 0);
    uint32_t f2 = Neg(f29);
    c.S(out + 52, 0);
    uint32_t f5 = Mul(f21, f28);
    uint32_t f6b = Add(f6, f3);
    c.S(out + 56, 0);
    const uint32_t f3b = Mul(f29, f9);
    f4 = Sub(f4, f1b);
    c.S(out + 12, 0);
    uint32_t f1c = Mul(f21, f13);
    uint32_t f7b = Sub(f7, f0b);
    c.S(out + 28, 0);
    const uint32_t f0c = Mul(f27, f9);
    f2 = Mul(f2, f22);
    c.S(out + 44, 0);
    f6b = Mul(f10, f6b);
    f4 = Mul(f10, f4);
    f1c = Add(f1c, f0c);
    f5 = Add(f5, f3b);
    f2 = Mul(f14, f2);
    f7b = Mul(f14, f7b);
    uint32_t f0d = Neg(f22);
    uint32_t f3c = Neg(f11);
    f1c = Mul(f10, f1c);
    f5 = Mul(f14, f5);
    f0d = Mul(f0d, f12b);
    f3c = Mul(f3c, f8);
    f6b = Mul(f6b, f12b);
    c.S(out + 32, f1c);
    f4 = Mul(f4, f8);
    c.S(out + 36, f5);
    f2 = Mul(f2, f12b);
    c.S(out + 8, f0d);
    f7b = Mul(f7b, f8);
    c.S(out + 24, f3c);
    c.S(out + 0, f6b);
    c.S(out + 16, f4);
    c.S(out + 4, f2);
    c.S(out + 20, f7b);
}

// 0x00439240(): atan2(options[+0x38ce4] * 0.5, options[+0x38cdc] * options[+0x38cd8]).
uint32_t ProjectionAngle(const Cam& c) {
    const uint32_t v0 = c.L(kOptions) + 0x38cd4u;
    return LibmAtan2(Mul(c.L(v0 + 16), kHalf), Mul(c.L(v0 + 8), c.L(v0 + 4)));
}

uint32_t ManagerOf(const Cam& c, uint32_t race) {   // RaceBase::vf26 0x00387e38 = race + 128
    const VCall v = Virtual(c, race, 100, 208);
    if (v.fn != 0x00387e38u) throw CamRefusal{"race vf +208 (RaceBase::vf26) of an unknown class"};
    return v.self + 128;
}

void CheckManager(const Cam& c, uint32_t m) {
    if (c.L(m) != kVtManager) throw CamRefusal{"CameraManager vtable expected at race + 128"};
}

template <class F>
bool Run(const gt4::game::physics::GuestRam& g, std::string* why, F&& body) {
    Vu0Regs vu{};
    std::vector<uint8_t> vuData(4096);
    Cam c(g, vu, vuData.data(), 0);
    c.Begin();
    try {
        body(c);
    } catch (const CamRefusal& r) {
        c.Rollback();
        if (why) *why = r.why;
        return false;
    }
    return true;
}

}  // namespace

void SoundLevelsReset(Cam& c, uint32_t p, uint32_t org) {
    c.S(p, org);
    c.S(p + 28, 1);
    c.S(p + 24, 0x41000000u);
    c.S(p + 32, 0);
    c.S(p + 4, 0);
}

void ShakeReset(Cam& c, uint32_t p, uint32_t rng) {
    const uint32_t v1 = c.L(p + 60) & 0xffffff00u & 0xffff00ffu;
    c.S(p, rng);
    c.S(p + 60, v1);
    c.S(p + 56, 0);
    c.S(p + 52, 0);
    c.S(p + 20, kOne);
    c.S(p + 24, kOne);
    c.S(p + 12, kOne);
    c.S(p + 8, kOne);
    c.S(p + 4, kOne);
    c.S(p + 16, 0);
    c.S(p + 44, kOne);
    c.S(p + 40, 0);
    c.S(p + 48, kOne);
    c.S(p + 36, kOne);
    c.S(p + 32, kOne);
    c.S(p + 28, kOne);
}

void CameraVariableReset(Cam& c, uint32_t o) { VariableReset(c, o); }

uint32_t ClockModel(uint64_t frame) {
    return static_cast<uint32_t>(frame * 147456000ull * 1001ull / 60000ull);
}

bool CameraManagerBuild(const gt4::game::physics::GuestRam& g, uint32_t m, const CameraObjects& objects, std::string* why) {
    for (const auto& view : objects.at)
        for (uint32_t o : view)
            if (!o) {
                if (why) *why = "0x003721d8: camera object block missing in the heap manifest";
                return false;
            }
    return Run(g, why, [&](Cam& c) {
        c.S(m, kVtBase);
        c.S(m, kVtManager);
        c.S(m + 4, 0x12345678u);   // 0x005792d8
        c.S(m + 2944 + 36, 0x00686118u);   // 0x004009a8
        {   // 0x004006f8(manager + 3008)
            const uint32_t p = m + 3008, w = c.L(p + 60) & 0xffff00ffu;
            c.S(p + 64, 0x00686130u);
            c.S(p + 60, w);
        }
        {   // 0x003ff910(manager + 3076) -> 0x003ff9a0 (both buffers 0: no free)
            const uint32_t p = m + 3076;
            c.S(p + 16, 0);
            c.S(p + 20, 0x00686100u);
            c.S(p + 4, 0);
            c.S(p + 8, 0);
            c.S(p + 0, 0);
            c.S(p + 4, 0);
            c.S(p + 12, 0);
        }
        ClearByte(c, m + 3108);
        ClearByte(c, m + 3109);
        c.S(m + 3120, 1);
        c.S(m + 3112, 0);
        c.S(m + 3116, 0);
        c.S(m + 2764, 0);
        c.S(m + 8, 0);
        c.S(m + 12, 0);
        for (uint32_t k = 0; k < 6; ++k) {
            for (int j = 0; j < 15; ++j) {
                ObjectCtor(c, j, objects.at[k][j]);
                c.S(m + 412 * k + 344 + 4 * static_cast<uint32_t>(j), objects.at[k][j]);
            }
            for (const auto& [j, off] : kRngFields) c.S(objects.at[k][j] + off, m + 4);
        }
        ManagerReset(c, m, 0);
    });
}

bool CameraRaceStartVf40(const gt4::game::physics::GuestRam& g, uint32_t race, uint32_t clock, std::string* why) {
    return Run(g, why, [&](Cam& c) {
        // RaceBase::vf47 0x003889e0
        if (Virtual(c, race, 100, 376).fn != 0x003889e0u) throw CamRefusal{"race vf +376 (RaceBase::vf47) of an unknown class"};
        if (Virtual(c, race, 100, 368).fn != 0x00388958u) throw CamRefusal{"race vf +368 not 0x00388958"};
        if (c.L(race + 120) != 0x00387b70u) throw CamRefusal{"race +120 clock function not 0x00387b70"};
        const uint32_t m = ManagerOf(c, race);
        CheckManager(c, m);
        if (Virtual(c, m, 0, 168).fn != 0x00372970u || Virtual(c, m, 0, 192).fn != 0x00371f38u)
            throw CamRefusal{"CameraManager vf21 / vf24 of an unknown class"};
        // 0x00388958: manager + 8 = options[+0x39df0] & 1 (0x00371f28), + 12 = options[+0x39dec] (0x00371f30)
        c.S(m + 8, Opt(c, 0x39df0u) & 1u);
        c.S(m + 12, Opt(c, 0x39decu));
        // race +120 = 0x00387b70 -> 0x00579358: clock (0x005b8450) + 0x00579330(global RNG) -> 0x00371f20
        uint32_t s = c.L(kGlobalRng);
        const uint32_t r = gt4::game::menu::RngNext(&s);
        c.S(kGlobalRng, s);
        c.S(m + 4, clock + r);
        ManagerReset(c, m, c.L(race + 108));   // vf21(manager, race + 108)
        {   // 0x00388a80: projection on the stack (host scratch here), then vf24 0x00371f38
            // the original builds the matrix on its stack and vf24 copies the 64 bytes to manager + 2496; every
            // word is written, so it is built in place here
            const uint32_t opts = c.L(kOptions) + 0x38cb0u;
            uint32_t mat[16];
            const uint32_t dst = m + 2496;
            Projection(c, dst);
            for (uint32_t w = 0; w < 16; ++w) mat[w] = c.L(dst + 4 * w);
            if (c.L(opts + 5808) == 2) mat[5] = Mul(mat[0], c.L(opts + 20) ? 0x3fe66666u : 0x3facccccu);
            for (uint32_t w = 0; w < 16; ++w) c.S(dst + 4 * w, mat[w]);
            c.S(m + 2560, ProjectionAngle(c));
        }
        // RaceBase::vf40 0x00388880 after vf47: race + 0xd48 != 0 -> 0x00372088(manager, 0): view 0 +324 = 5
        if (c.L(race + 3400) != 0) c.S(m + 324, 5);
    });
}

bool CameraRaceStartVf180Tail(const gt4::game::physics::GuestRam& g, uint32_t race, std::string* why) {
    return Run(g, why, [&](Cam& c) {
        const uint32_t m = ManagerOf(c, race);
        CheckManager(c, m);
        // vf70 (+560): RaceArcade 0x003d5eb0 = race +0x123cc; RaceFreeRun 0x003ea948 = race +0xe48c, or +0xe84c while
        // organisation +0xe0 is set (time trial)
        const uint32_t vf70 = Virtual(c, race, 100, 560).fn;
        if (Virtual(c, race, 100, 552).fn != 0x00389560u || (vf70 != 0x003d5eb0u && vf70 != 0x003ea948u))
            throw CamRefusal{"race vf +552 / +560 of an unknown class"};
        if (Virtual(c, race, 100, 392).fn != 0x00388c00u) throw CamRefusal{"race vf +392 not 0x00388c00"};
        const uint32_t input = vf70 == 0x003d5eb0u ? race + 0x123ccu
                                                   : race + (c.L(c.L(race + 0x6c) + 0xe0) != 0 ? 0xe84cu : 0xe48cu);
        PadReset(c, m + 224, input);   // 0x00372050(manager, 0, vf70(race))
        if (c.L(race + 3280) == 0) {             // 0x00388c00 -> 0x00388d40(options[+0x39da4]) -> 0x003743b8
            const int32_t a0 = static_cast<int32_t>(Opt(c, 0x39da4u));
            const uint32_t v = a0 == 1 ? 6u : a0 == 2 ? 1u : 0u;
            c.S(m + 404, v);
        }
    });
}

void RaceBgmBuild(const gt4::game::physics::GuestRam& g, uint32_t bgm) {
    g.SetU32(bgm + 4, 0x00679828u);
    g.SetU32(bgm + 8, 0x0033d920u);
    g.SetU32(bgm + 16, 0x0033d928u);
    g.SetU32(bgm + 12, 0x004601a8u);
    g.SetU32(bgm + 20, 0);
    g.SetU32(bgm + 48, 0);
    g.SetU32(bgm + 52, 0);
    // 0x0033d110(bgm, 1.0): +8 call (0x0033d920: returns), +444 = 1.0, +56 = 0, channel words cleared
    g.SetU32(bgm + 444, kOne);
    g.SetU32(bgm + 56, 0);
    for (uint32_t i = 0; i < 32; ++i) {
        g.SetU32(bgm + 60 + 4 * i, 0);
        g.SetU32(bgm + 188 + 4 * i, 0);
        g.SetU32(bgm + 316 + 4 * i, 0);
    }
}

void RaceBgmTrackNoTrack(const gt4::game::physics::GuestRam& g, uint32_t bgm) {
    g.SetU32(bgm + 20, 0);
    const uint32_t level = g.U32(0x0069f3b8u);
    for (uint32_t i = 0; i < 32; ++i) {
        g.SetU32(bgm + 188 + 4 * i, level);
        g.SetU32(bgm + 316 + 4 * i, 0);
    }
}

} // namespace gt4::game::camera
