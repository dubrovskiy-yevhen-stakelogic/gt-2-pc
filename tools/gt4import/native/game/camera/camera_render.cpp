// Race view setup of the draw list (camera_render.h). Transcribed from the R5900 / VU0 macro code of CORE.GT4 US 1.01.
#include "game/camera/camera_render.h"

#include "game/camera/camera_designer.h"
#include "game/camera/camera_internal.h"
#include "game/math/libm.h"
#include "game/math/vu0_matrix.h"

namespace gt4::game::camera {

using namespace fpu;
namespace vu = gt4::game::vu;
using gt4::game::Vec4;

namespace {
Vec4 Lq(const Cam& c, uint32_t a) {
    Vec4 v;
    for (uint32_t k = 0; k < 4; ++k) v.f[k] = c.L(a + 4 * k);
    return v;
}
void Sq(Cam& c, uint32_t a, const Vec4& v) {
    for (uint32_t k = 0; k < 4; ++k) c.S(a + 4 * k, v.f[k]);
}
// d.lanes = s.lanes op t.f[field] for the masked lanes (VU broadcast forms not covered by vu0_regs.h)
void SubS(Vec4& d, const Vec4& s, uint32_t t, unsigned m) {
    vu::Lanes(d, m, [&](int k) { return ee::VuSub(s.f[k], t, nullptr); });
}
// ACC = r0 * v.x; ACC += r1 * v.y; d = ACC + r2 * v.z (VMULAx / VMADDAy / VMADDz, lanes `m`)
void Combine3(Vec4& acc, Vec4& d, const Vec4& r0, const Vec4& r1, const Vec4& r2, const Vec4 v, unsigned m) {
    vu::MulS(acc, r0, v.f[0], m);
    vu::MaddS(acc, acc, r1, v.f[1], m);
    vu::MaddS(d, acc, r2, v.f[2], m);
}
uint32_t RsqrtX(const Vu0Regs& v, const Vec4& s) { return ee::VuRsqrt(v.vf[0].f[3], s.f[0], nullptr); }
} // namespace

void ViewMatrix(Cam& c, uint32_t mgr) {
    Vu0MatIdentity(c.vu(), c.spr());
    const uint32_t index = c.L(mgr + 2492);
    const uint32_t cam = Vf27(c, mgr, index);
    if (cam == 0) return;   // 0x004a7454 (identity)
    uint32_t m[16];
    auto mul = [&](uint32_t a) {
        for (uint32_t i = 0; i < 16; ++i) m[i] = c.L(a + 4 * i);
        Vu0MatMultiply(c.vu(), c.spr(), m);
    };
    if (cam == c.L(mgr + 412 * index + 344)) mul(mgr + 2624);
    const VCall v = Virtual(c, cam, 0, 112);
    // CameraDesigner::vf14 0x0037c0f8 (-> CameraVariable::vf14 0x003797f8) / CameraOnBoard::vf14 0x0037a3d8: both
    // 0x004a7698(cam + 256)
    if (v.fn != 0x0037c0f8u && v.fn != 0x0037a3d8u && v.fn != 0x003797f8u) Refuse("0x00373548: camera vf +112 of an unknown class");
    mul(v.self + 256);
    mul(mgr + 2688);
}

uint32_t PseudoAngle(uint32_t y, uint32_t x) {   // 0x004a5f48
    const uint32_t ny = Neg(y);
    if (Lt(y, x)) return Lt(ny, x) ? Div(y, x) : Sub(0x40c00000u, Div(x, y));
    return Lt(ny, x) ? Sub(0x40000000u, Div(x, y)) : Add(Div(y, x), 0x40800000u);
}

void SkyRows(Cam& c, uint32_t x, uint32_t y, uint32_t z, uint32_t sp) {   // 0x0049f658
    Vu0Regs& v = c.vu();
    const uint32_t F = sp - 32;
    c.S(F + 0, x);
    c.S(F + 4, y);
    c.S(F + 8, z);
    v.vf[9] = Lq(c, F);
    v.vf[1] = Lq(c, 0x0084aff0u);
    v.vf[2] = Lq(c, 0x0084b000u);
    v.vf[3] = Lq(c, 0x0084b010u);
    Combine3(v.acc, v.vf[9], v.vf[1], v.vf[2], v.vf[3], v.vf[9], vu::XYZW);
    Sq(c, F, v.vf[9]);
    uint32_t f0 = PseudoAngle(c.L(F + 8), c.L(F + 0));
    f0 = Mul(Add(f0, kOne), 0x3e000000u);
    f0 = Neg(f0);
    const uint32_t deg = Mul(f0, 0xc3b40000u);
    c.S(0x00624da8u, f0);
    Vu0SinCosDegrees(v, deg);
    const Vec4& z0 = v.vf[0];
    Vec4 r4 = v.vf[4], r5 = v.vf[5], r6 = v.vf[6];
    vu::AddS(r4, z0, v.vf[1].f[1], vu::X);   // vaddy.x vf4x, vf0x, vf1y
    vu::Add(r4, z0, z0, vu::Y);
    SubS(r4, z0, v.vf[1].f[0], vu::Z);       // vsubx.z vf4z, vf0z, vf1x
    vu::Add(r5, z0, z0, vu::X | vu::Z);
    vu::AddS(r5, z0, z0.f[3], vu::Y);        // vaddw.y
    vu::AddS(r6, z0, v.vf[1].f[0], vu::X);   // vaddx.x
    vu::Add(r6, z0, z0, vu::Y);
    vu::AddS(r6, z0, v.vf[1].f[1], vu::Z);   // vaddy.z
    v.vf[4] = r4;
    v.vf[5] = r5;
    v.vf[6] = r6;
    v.vf[1] = Lq(c, 0x0084aff0u);
    v.vf[2] = Lq(c, 0x0084b000u);
    v.vf[3] = Lq(c, 0x0084b010u);
    for (int r = 1; r <= 3; ++r) Combine3(v.acc, v.vf[r], v.vf[4], v.vf[5], v.vf[6], v.vf[r], vu::XYZW);
    v.vf[4] = Lq(c, 0x0084b020u);
    v.vf[5] = Lq(c, 0x0084b030u);
    v.vf[6] = Lq(c, 0x0084b040u);
    for (int r = 4; r <= 6; ++r) Combine3(v.acc, v.vf[r], v.vf[1], v.vf[2], v.vf[3], v.vf[r], vu::XYZW);
    Sq(c, 0x0084afc0u, v.vf[4]);
    Sq(c, 0x0084afd0u, v.vf[5]);
    Sq(c, 0x0084afe0u, v.vf[6]);
}

void ViewRows(Cam& c, const uint32_t f[6], uint32_t sp) {   // 0x0049f7d8
    Vu0Regs& v = c.vu();
    const uint32_t F = sp - 48;
    c.S(F + 0, f[3]);
    c.S(F + 4, f[4]);
    c.S(F + 8, f[5]);
    c.S(F + 16, f[0]);
    c.S(F + 20, f[1]);
    c.S(F + 24, f[2]);
    v.vf[2] = Lq(c, F);
    v.vf[3] = Lq(c, F + 16);
    vu::OpMula(v.acc, v.vf[2], v.vf[3]);
    vu::OpMsub(v.vf[4], v.acc, v.vf[3], v.vf[2]);
    for (int r : {3, 4}) {
        vu::Mul(v.vf[1], v.vf[r], v.vf[r], vu::XYZW);
        vu::AddS(v.vf[1], v.vf[1], v.vf[1].f[1], vu::X);
        vu::AddS(v.vf[1], v.vf[1], v.vf[1].f[2], vu::X);
        const uint32_t q = RsqrtX(v, v.vf[1]);
        vu::MulS(v.vf[r], v.vf[r], q, vu::XYZW);
    }
    vu::OpMula(v.acc, v.vf[3], v.vf[4]);
    vu::OpMsub(v.vf[2], v.acc, v.vf[4], v.vf[3]);
    Sq(c, 0x0084b010u, v.vf[4]);
    Sq(c, 0x0084b000u, v.vf[3]);
    Sq(c, 0x0084aff0u, v.vf[2]);
    if (c.Lbu(0x70002001u) == 0) {
        for (int r = 0; r < 4; ++r) v.vf[20 + r] = v.vf[28 + r];
    } else {
        for (int r = 0; r < 4; ++r) v.vf[20 + r] = Lq(c, 0x70002ed0u + 16u * static_cast<uint32_t>(r));
    }
    Vec4& t = v.vf[23];
    vu::Sub(t, v.vf[0], t, vu::XYZ);
    {   // qmfc2 / pextlw / pextuw / pcpyld / pcpyud / qmtc2: transpose the 3x3, w lanes 0
        const Vec4 a = v.vf[20], b = v.vf[21], d = v.vf[22];
        v.vf[20] = Vec4{{a.f[0], b.f[0], d.f[0], 0}};
        v.vf[21] = Vec4{{a.f[1], b.f[1], d.f[1], 0}};
        v.vf[22] = Vec4{{a.f[2], b.f[2], d.f[2], 0}};
    }
    Combine3(v.acc, t, v.vf[20], v.vf[21], v.vf[22], t, vu::XYZ);
    Sq(c, 0x0084b020u, v.vf[20]);
    Sq(c, 0x0084b030u, v.vf[21]);
    Sq(c, 0x0084b040u, v.vf[22]);
    vu::Sub(v.vf[1], v.vf[0], v.vf[0], vu::X | vu::Y);
    SubS(v.vf[1], v.vf[0], v.vf[0].f[3], vu::Z);
    const Vec4 z0 = v.vf[0];
    vu::MulS(v.acc, v.vf[20], z0.f[0], vu::XYZW);
    vu::MaddS(v.acc, v.acc, v.vf[21], z0.f[1], vu::XYZW);
    vu::MaddS(v.acc, v.acc, v.vf[22], z0.f[2], vu::XYZW);
    vu::MaddS(v.vf[2], v.acc, t, z0.f[3], vu::XYZW);
    Combine3(v.acc, v.vf[1], v.vf[20], v.vf[21], v.vf[22], v.vf[1], vu::XYZW);
    Sq(c, 0x0084b050u, v.vf[2]);
    Sq(c, F, v.vf[1]);
    SkyRows(c, c.L(F), c.L(F + 4), c.L(F + 8), F);
}

void ViewSetup(Cam& c, uint32_t obj, uint32_t sp) {   // 0x00397d50
    const uint32_t f[6] = {kZero, kOne, kZero, kOne, kZero, kZero};
    ViewRows(c, f, sp - 16);
    c.S(0x00624dacu, c.L(obj + 3776));
    c.S(0x00624db0u, c.L(obj + 3780));
}

void LensPerspective(Cam& c, uint32_t lens, uint32_t a1, uint32_t sp) {   // 0x003fb4c0
    const uint32_t F = sp - 160;
    uint32_t far = c.L(lens + 72), near = c.L(lens + 68);
    uint32_t f2 = Add(far, far);
    uint32_t f3 = Add(far, near);
    far = Sub(far, near);
    f2 = Mul(f2, near);
    f3 = Neg(f3);
    f2 = Neg(f2);
    f3 = Div(f3, far);
    f2 = Div(f2, far);
    // P: rows (1 0 0 0) (0 1 0 0) (0 0 f3 -1) (0 0 f2 0), built at sp + 0 of the frame
    uint32_t m[16] = {kOne, kZero, kZero, kZero, kZero, kOne, kZero, kZero, kZero, kZero, f3, 0xbf800000u, kZero, kZero, f2, kZero};
    for (uint32_t i = 0; i < 16; ++i) c.S(F + 4 * i, m[i]);
    Vu0MatMultiply(c.vu(), c.spr(), m);
    {
        uint32_t t[16];
        for (uint32_t i = 0; i < 16; ++i) t[i] = c.L(lens + 4 * i);
        Vu0MatMultiply(c.vu(), c.spr(), t);
    }
    const uint32_t zoom = c.L(lens + 76);
    const uint32_t s = a1 != 0 ? Mul(zoom, c.L(lens + 64)) : zoom;
    const uint32_t d[16] = {s, kZero, kZero, kZero, kZero, s, kZero, kZero, kZero, kZero, kOne, kZero, kZero, kZero, kZero, kOne};
    for (uint32_t i = 0; i < 16; ++i) c.S(F + 4 * i, d[i]);
    std::memcpy(m, d, sizeof m);
    Vu0MatMultiply(c.vu(), c.spr(), m);
}

void LensLodK(Cam& c, uint32_t sp) {   // 0x00379aa8
    const uint32_t G = sp - 80;
    uint32_t m[16];
    Vu0MatStore(c.vu(), m);
    for (uint32_t i = 0; i < 16; ++i) c.S(G + 4 * i, m[i]);
    uint32_t f0 = LibmLog(m[5]);
    f0 = Neg(f0);
    f0 = Mul(f0, 0x3fb8aa3bu);   // 1 / ln 2
    f0 = Add(f0, c.L(0x00623874u));
    f0 = Mul(f0, 0x43800000u);   // 256
    c.S(0x70002044u, static_cast<uint32_t>(CvtWS(f0)));   // 0x004a4550(10, k): scratchpad 0x70002000 + 68
}

namespace {
// lens block copy (128 bytes, 0x00379588 / 0x0037a208 loops of four doublewords) to the frame at F
void CopyLens(Cam& c, uint32_t lens, uint32_t F) {
    for (uint32_t i = 0; i < 128; i += 4) c.S(F + i, c.L(lens + i));
}
} // namespace

void VariableProjection(Cam& c, uint32_t cam, uint32_t lens, uint32_t sp) {   // 0x00379588
    const uint32_t F = sp - 160;
    CopyLens(c, lens, F);
    const uint32_t f4 = c.L(cam + 28), f3 = c.L(cam + 32);
    const uint32_t f2 = Mul(c.L(lens + 72), f3);
    const uint32_t f0 = Mul(c.L(lens + 68), f4);
    c.S(F + 76, c.L(cam + 36));
    c.S(F + 72, f2);
    c.S(F + 68, f0);
    LensPerspective(c, F, 1, F);
    LensLodK(c, F);
}

void OnBoardProjection(Cam& c, uint32_t cam, uint32_t lens, uint32_t sp) {   // 0x0037a208 (CameraOnBoard::vf13)
    const uint32_t F = sp - 144;
    CopyLens(c, lens, F);
    c.S(F + 76, c.L(cam + 36));
    LensPerspective(c, F, c.Lbu(cam + 614), F);
    LensLodK(c, F);
}

void ManagerProjection(Cam& c, uint32_t mgr, uint32_t f12, uint32_t sp) {   // 0x00373490
    const uint32_t F = sp - 32;
    const uint32_t cam = Vf27(c, mgr, c.L(mgr + 2492));
    const uint32_t lens = mgr + 2496;
    // not in the measured coverage (captures camp_<course>, DEV loop): no camera (j 0x003fb4c0 with a1 = 0), f12 != 0
    // (camera vf +128)
    if (cam == 0) Refuse("0x00373490: no current camera (0x003fb4c0 with a1 = 0) not in the coverage");
    if (!Eq(f12, kZero)) Refuse("0x00373490: camera vf +128 (f12 != 0) not ported");
    const VCall v = Virtual(c, cam, 0, 104);
    switch (v.fn) {
    case 0x0037c098u: VariableProjection(c, v.self, lens, F - 16); break;   // CameraDesigner::vf13 -> 0x00379588
    case 0x00379588u: VariableProjection(c, v.self, lens, F); break;        // CameraVariable::vf13
    case 0x0037a208u: OnBoardProjection(c, v.self, lens, F); break;          // CameraOnBoard::vf13
    default: Refuse("0x00373490: camera vf +104 of an unknown class");
    }
}

void DrawProjection(Cam& c, uint32_t race, uint32_t f12, uint32_t entrySp, uint32_t out[16]) {
    const VCall v = Virtual(c, race, 100, 208);
    if (v.fn != 0x00387e38u) Refuse("0x0033eab8: race vf +208 of an unknown class");
    Vu0MatSelectContext(c.vu(), c.spr(), 1);
    Vu0MatIdentity(c.vu(), c.spr());
    ManagerProjection(c, v.self + 128, f12, entrySp - 96);
    uint32_t m[16];
    for (uint32_t i = 0; i < 16; ++i) m[i] = c.L(race + 0xe36c + 4 * i);
    Vu0MatMultiply(c.vu(), c.spr(), m);
    Vu0MatStore(c.vu(), out);
    Vu0MatSelectContext(c.vu(), c.spr(), 0);
}

uint32_t MirrorRatio(const Cam& c, uint32_t race) {
    const VCall rv = Virtual(c, race, 100, 952);
    if (rv.fn != 0x0038bcd8u && rv.fn != 0x00341d78u) Refuse("mirror: race vf +952 of an unknown class");
    if (rv.fn == 0x00341d78u) return kOne;
    const uint32_t display = c.L(rv.self + 0xe420);
    if (!display) return kOne;
    const VCall value = Virtual(c, display, 0, 0x80);
    if (value.fn != 0x5f78c0) Refuse("mirror: unknown HUD envelope getter");
    return c.L(value.self + 0xbc);
}
bool MirrorShown(const Cam& c, uint32_t race, uint32_t* ratioOut) {
    // RacePS2Base::vf118 0x00341cc8 (race vf +944) and the ratio vf119 (+952).
    const VCall e = Virtual(c, race, 100, 944);
    if (e.fn != 0x00341cc8u) Refuse("mirror: race vf +944 of an unknown class");
    const uint32_t ratio = MirrorRatio(c, race);
    if (ratioOut) *ratioOut = ratio;
    bool enabled = false;
    {
        const VCall m = Virtual(c, e.self, 100, 208);
        if (m.fn != 0x00387e38u) Refuse("mirror: race vf +208 of an unknown class");
        const uint32_t mgr = m.self + 128;
        if (Lt(0x3c23d70au, ratio) && c.L(e.self + 3272) == 0) {   // ratio > 0.01, race +3272 == 0
            const VCall q = Virtual(c, mgr, 0, 416);                   // CameraManager::vf52 0x00373e30
            if (q.fn != 0x00373e30u || q.self != mgr) Refuse("mirror: manager vf +416 of an unknown class");
            const uint32_t cam = Vf27(c, mgr, c.L(mgr + 2492));
            if (cam != 0) {
                const VCall k = Virtual(c, cam, 0, 232);
                if (k.fn == 0x00379388u) enabled = false;   // CameraVariable::vf29: 0
                // CameraOnBoard::vf29 0x0037bb50: byte +616 == 0 ? byte +621 : 0
                else if (k.fn == 0x0037bb50u) enabled = c.Lbu(k.self + 616) == 0 && c.Lbu(k.self + 621) != 0;
                else Refuse("mirror: camera vf +232 of an unknown class");
            }
        }
    }
    // 0x0033ef40: race +0xe324 = (ratio <= 0.999) && enabled; vf120 (the mirror view) only when enabled and that is 0
    if (!enabled) return false;
    // 00341d88 only clears depth inside the mirror rectangle: 004a3230(2) emits
    // TEST_1=0x32001 (alpha NEVER, AFAIL=ZB_ONLY, depth ALWAYS), then restores GS state.
    // There is no colour write or mirror scene during the envelope transition. The
    // host renderer clears depth for each scene; this discarded GS depth has no consumer.
    if (Le(ratio, 0x3f7fbe76u)) return false;
    return true;
}

void DrawFarClip(Cam& c, uint32_t race) {
    const VCall v = Virtual(c, race, 100, 208);
    if (v.fn != 0x00387e38u) Refuse("0x0033eab8: race vf +208 of an unknown class");
    const uint32_t pack = c.L(c.L(c.L(race + 108) + 128) + 4);
    c.S(v.self + 128 + 2568, c.L(c.L(pack + 128) + 32));
}

void MirrorPassFar(Cam& c, uint32_t race, uint32_t a2) {   // RacePS2Base::vf120 0x00341e50: manager +2568
    const VCall v = Virtual(c, race, 100, 208);
    if (v.fn != 0x00387e38u) Refuse("RacePS2Base::vf120: race vf +208 of an unknown class");
    c.S(v.self + 128 + 2568, a2 == 0 ? 0x42f00000u : 0x42700000u);   // 120.0 / 60.0
}

void HeadTrackMatrix(Cam& c, uint32_t race) {
    const VCall v = Virtual(c, race, 100, 208);
    if (v.fn != 0x00387e38u) Refuse("RacePS2Base::vf76: race vf +208 of an unknown class");
    const uint32_t mgr = v.self + 128;
    // angles (6 halfwords, the original's sp + 0 .. + 11) stay 0: with race +3272 != 0 the device is not asked; the
    // head tracking device object 0x00617d50 is not built by the native boot (0x001024a8 returns zeros without it)
    if (c.L(race + 3272) == 0 && c.L(0x00617d50u) != 0) Refuse("RacePS2Base::vf76: head tracking device query not ported");
    // 0x001025e8(out, angles): push, identity, rotate X / Y / Z by angle[3..5] * 0x3bb40000, store, pop
    Vu0Push(c);
    Vu0MatIdentity(c.vu(), c.spr());
    const uint32_t zero = Mul(CvtSW(0), 0x3bb40000u);
    Vu0MatRotateX(c.vu(), c.spr(), zero);
    Vu0MatRotateY(c.vu(), c.spr(), zero);
    Vu0MatRotateZ(c.vu(), c.spr(), zero);
    uint32_t m[16];
    Vu0MatStore(c.vu(), m);
    Vu0Pop(c);
    for (uint32_t i = 0; i < 16; ++i) c.S(mgr + 2624 + 4 * i, m[i]);
}

} // namespace gt4::game::camera
