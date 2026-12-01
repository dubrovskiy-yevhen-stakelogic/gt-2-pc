// CameraManager::vf22 (camera_manager.h). Transcribed from the R5900 code of CORE.GT4 US 1.01.
#include "game/camera/camera_pit.h"
#include "game/camera/camera_manager.h"
#include "game/camera/camera_internal.h"

#include "game/camera/cam_core.h"
#include "game/camera/camera_designer.h"
#include "game/camera/camera_view.h"
#include "game/camera/camera_render.h"
#include "game/camera/camera_setup.h"
#include "game/menu/rng.h"

namespace gt4::game::camera {

using namespace fpu;

constexpr uint32_t kViewStride = 412;

uint32_t ViewBase(uint32_t mgr, uint32_t k) { return mgr + kViewStride * k; }

// CameraManager::vf42 0x00373d08 (vtable +0x150): mode of view k.
uint32_t Vf42(const Cam& c, uint32_t mgr, uint32_t k) {
    const VCall v = Virtual(c, mgr, 0, 0x150);
    if (v.fn != 0x00373d08u || v.self != mgr) Refuse("CameraManager vf +0x150 of an unknown class");
    const uint32_t b = ViewBase(mgr, k);
    return c.L(b + 324) == 9 ? c.L(b + 312) : c.L(b + 324);
}
// CameraManager::vf27 0x00373700 (vtable +0xd8): camera object of view k.
uint32_t Vf27(const Cam& c, uint32_t mgr, uint32_t k) {
    const VCall v = Virtual(c, mgr, 0, 0xd8);
    if (v.fn != 0x00373700u || v.self != mgr) Refuse("CameraManager vf +0xd8 of an unknown class");
    return c.L(ViewBase(mgr, k) + 316);
}
// Camera state getter vf +0xa0: CameraDesigner::vf20 0x0037c998 / CameraOnBoard::vf20 0x0037ba88 /
// CameraVariable::vf20 0x00379318 (CameraPathanim) (all cam[+232]).
uint32_t CamVf20(const Cam& c, uint32_t cam) {
    const VCall v = Virtual(c, cam, 0, 0xa0);
    // CameraVariable::vf20 0x00379318 (CameraPathanim): the same field
    if (v.fn != 0x0037c998u && v.fn != 0x0037ba88u && v.fn != 0x00379318u) Refuse("camera vf +0xa0 of an unknown class");
    return c.L(v.self + 232);
}
// vf +0xc8: CameraDesigner::vf25 0x0037c9c8 (entry +24, 0 without entry), CameraOnBoard::vf25 0x0037bb30 (cam[+564]).
uint32_t CamVf25(const Cam& c, uint32_t cam) {
    const VCall v = Virtual(c, cam, 0, 0xc8);
    if (v.fn == 0x0037bb30u) return c.L(v.self + 564);
    if (v.fn == 0x00379348u) return kZero;   // CameraVariable::vf25 (CameraPathanim): 0.0
    if (v.fn != 0x0037c9c8u) Refuse("camera vf +0xc8 of an unknown class");
    const uint32_t x = c.L(v.self + 408);
    return x ? c.L(x + 24) : kZero;
}
uint32_t CamVf26(const Cam& c, uint32_t cam) {
    const VCall v = Virtual(c, cam, 0, 0xd0);
    // CameraDesigner::vf26 0x0037c9e0 / CameraOnBoard::vf26 0x0037bb38: both return 0.0
    if (v.fn == 0x0037db48u) return c.L(v.self + 460);   // CameraPathanim::vf26: cam[+460]
    // CameraVariable::vf26 0x00379358 (CameraPitIn / CameraInterrupt): 0.0
    if (v.fn != 0x0037c9e0u && v.fn != 0x0037bb38u && v.fn != 0x00379358u) Refuse("camera vf +0xd0 of an unknown class");
    return kZero;
}

// 0x003744f0(mgr, org, k, type, same): mode the view should be in. Pure except the view +312 writes of the
// controller type 1..4 path.
uint32_t ModeSelect(Cam& c, uint32_t mgr, uint32_t org, uint32_t k, uint32_t type, uint32_t same) {
    const uint32_t b = ViewBase(mgr, k), view = b + 16;
    if (c.L(b + 324) != 9) return c.L(view + 308);
    const uint32_t cam = Vf27(c, mgr, k);
    if (type == 0 || type >= 5) {
        if (same == 0) return c.Ls(org + 188) > 0 ? 3 : 0;
        if (cam != c.L(view + 340)) return 0;
        return CamVf20(c, cam) == 3 ? 0 : 3;
    }
    const uint32_t a1 = c.L(view + 296);
    uint32_t s2 = 1;
    if (a1 == 2) s2 = 2;
    if (c.L(view + 312) == 2) s2 = 8;
    if (same == 0) return c.Ls(org + 188) > 0 ? 4 : s2;
    if (cam == c.L(view + 340)) s2 = CamVf20(c, cam) == 3 ? 1 : 4;
    if (cam != c.L(view + 344) && cam != c.L(view + 348) && c.Lbu(b + 256) != 0) {
        if (a1 == 2) s2 = 1;
        else if (a1 == 1 || a1 == 4) s2 = 2;
    }
    if (c.Lbu(view + 244) != 0) {
        const int32_t v = c.Ls(view + 312);
        c.S(view + 312, v == 1 ? 2u : (v == 0 ? 1u : 0u));
    }
    if (type == 1) c.S(view + 312, 3);
    else if (type == 4 && c.L(view + 312) == 0) c.S(view + 312, 1);
    if (c.L(org + 240) != 0 && c.L(view + 312) == 0) c.S(view + 312, 1);
    if (a1 == 1) {
        if (c.L(view + 400) == 2) s2 = 2;
    } else if (a1 == 2) {
        if (c.L(view + 400) == 1) s2 = 1;
    }
    return s2;
}

// 0x003ddff0(rep4, buf, max, lap, x) (via 0x00396078(course)): REP4 entries whose range holds the course position
// x + lap * rep4[+20] (0x003ddf18, wrap paths refuse), index from the binary search 0x003ddf88; entries of 124 bytes
// at rep4[+36], count rep4[+32]; entry +4 / +8 = range. Writes the entry addresses to buf, returns their count.
int32_t Rep4Entries(Cam& c, uint32_t rep4, uint32_t buf, int32_t max, uint32_t lap, uint32_t x) {
    const uint32_t f20 = Add(x, Mul(CvtSW(static_cast<int32_t>(lap)), c.L(rep4 + 20)));
    if (Lt(f20, kZero)) Refuse("0x003ddf18: negative course position not ported");
    if (!Lt(f20, c.L(rep4 + 24))) Refuse("0x003ddf18: course position beyond the length (wrap) not ported");
    const uint32_t e = c.L(rep4 + 36);
    const int32_t count = c.Ls(rep4 + 32);
    const auto entry = [e](int32_t i) { return e + 124u * static_cast<uint32_t>(i); };
    if (Lt(f20, c.L(e + 4))) Refuse("0x003ddf88: position before the first REP4 entry not ported");
    int32_t lo = 0, hi = count;
    while (lo < hi) {
        const int32_t mid = (lo + hi) >> 1;
        if (Lt(f20, c.L(entry(mid) + 4))) hi = mid;
        else lo = mid + 1;
    }
    int32_t i = lo - 1;
    if (i < 0) Refuse("0x003ddff0: no REP4 entry index not ported");
    if (!Le(c.L(entry(i) + 4), f20)) return 0;
    if (max <= 0) Refuse("0x003ddff0: empty output buffer not ported");
    int32_t n = 0;
    if (Lt(f20, c.L(entry(i) + 8))) {
        c.S(buf + 4u * static_cast<uint32_t>(n), entry(i));
        ++n;
    }
    ++i;
    if (!(i < count)) Refuse("0x003ddff0: REP4 list wrap not ported");
    if (!Le(c.L(entry(i) + 4), f20)) return n;
    Refuse("0x003ddff0: several REP4 entries at one position not ported");
}

// 0x003fd980(org, view, out): out = {view lap +60, REP4 block, first entry at the view's position or 0, position or 0}.
// out = the caller's sp (the original passes its sp); its own frame (entry buffer) is out - 160.
void RepLookup(Cam& c, uint32_t org, uint32_t view, uint32_t out) {
    const uint32_t S = out - 160;
    const uint32_t course = c.L(org + 128);
    const uint32_t lap = c.L(view + 60), x = c.L(view + 52);
    const uint32_t rep4 = c.L(c.L(course + 4) + 176);
    c.S(out + 8, 0);
    c.S(out + 4, rep4);
    c.S(out + 12, 0);
    c.S(out + 0, lap);
    if (Rep4Entries(c, rep4, S, 32, lap, x) > 0) {
        c.S(out + 12, x);
        c.S(out + 8, c.L(S));
    }
}

// 0x003fd940(entry, x): 1 when x lies in the first 5 % of the entry's range.
uint32_t NearStart(const Cam& c, uint32_t e, uint32_t x) {
    const uint32_t f1 = c.L(e + 4);
    return Lt(Div(Sub(x, f1), Sub(c.L(e + 8), f1)), 0x3d4cccccu) ? 1u : 0u;
}

// CameraDesigner::vf39 0x0037bf00(d, view, course, rep4, entry, blend, near): designer start on a REP4 entry.
void DesignerStart(Cam& c, uint32_t d, uint32_t course, uint32_t rep4, uint32_t entry, uint32_t blend, uint32_t near) {
    CameraVariableReset(c, d);
    c.S(d + 328, 2);
    c.S(d + 404, rep4);
    c.S(d + 400, course);
    c.S(d + 408, entry);
    uint32_t f20 = blend;
    if (Le(f20, kZero)) f20 = kZero;   // 0x0037bf48: c.le.s f20, 0 -> mov.s f20, f3 (0)
    if (Le(kOne, f20)) f20 = kOne;
    c.S(d + 420, f20);
    if (course == 0 || entry == 0) return;
    const uint32_t v = c.L(entry);
    c.S(d + 412, v & 3);
    c.S(d + 416, v & 0xc);
    if (v & 0x400) c.S(d + 420, kOne);   // 0x0037bfa0: entry flag 0x400 -> blend 1.0 (no fade)
    uint32_t f0 = c.L(entry + 28);
    if (Lt(f0, kOne)) f0 = 0x41000000u;  // 0x0037bfb4: duration < 1 -> 8.0
    c.S(d + 388, 1);
    c.S(d + 232, 1);
    c.S(d + 392, near);
    c.S(d + 384, 0);
    c.S(d + 336, static_cast<uint32_t>(CvtWS(Mul(f0, 0x42c80000u))));
    c.S(d + 220, Add(c.L(d + 220), kZero));
    c.S(d + 224, Add(c.L(d + 224), 0x3eccccccu));
    c.S(d + 228, Add(c.L(d + 228), kZero));
}
void DesignerStartCall(Cam& c, uint32_t d, uint32_t course, uint32_t rep4, uint32_t entry, uint32_t blend,
                       uint32_t near) {
    const VCall v = Virtual(c, d, 0, 312);
    if (v.fn != 0x0037bf00u || v.self != d) Refuse("camera vf +312 of an unknown class (designer start)");
    DesignerStart(c, d, course, rep4, entry, blend, near);
}

// camera vf +312 (0x13c) of the view +340 object: CameraPathanim::vf39 0x0037d338(cam, view, course, ticks, flag).
void PathanimStartCall(Cam& c, uint32_t obj, uint32_t view, uint32_t course, uint32_t ticks, uint32_t flag) {
    const VCall v = Virtual(c, obj, 0, 312);
    if (v.fn != 0x0037d338u || v.self != obj) Refuse("camera vf +312 of an unknown class (path animation start)");
    PathanimStart(c, obj, view, course, static_cast<int32_t>(ticks), flag);
}

// 0x0037bc20(a, index) -> 0x0037bc68(a, 0, 0): car model view index (RaceCarModel::vf10 0x00390540 -> 0x00450fb0
// table, 32-byte entries, count +64, table +68), byte +620 = entry flag bit 1.
void CarViewIndex(Cam& c, uint32_t a, uint32_t index) {
    c.S(a + 384, index);
    int32_t s0 = c.Ls(a + 384);
    c.Sd(a + 616, c.Ld(a + 616) & 0xffffff00ffffffffull);
    const uint32_t car = c.L(a + 396);
    c.S(a + 384, 0);
    if (car == 0) return;
    const uint32_t model = c.L(car + 10368);
    const VCall v = Virtual(c, model, 8, 80);
    if (v.fn != 0x00390540u) Refuse("0x0037bc68: car model vf +80 of an unknown class");
    const uint32_t holder = c.L(v.self + 24);
    const uint32_t tab = holder ? c.L(holder + 16) : 0;
    if (tab == 0) Refuse("0x0037bc68: car model without a view table");
    const int32_t n = c.Ls(tab + 64);
    if (n <= 0) Refuse("0x0037bc68: empty car view table not ported");
    if (s0 == 20 || s0 == 25) Refuse("0x0037bc68: view index 20 / 25 not ported");
    if (s0 < 0) s0 = n - 1;
    if (!(s0 < n)) s0 = 0;
    const uint32_t ent = c.L(tab + 68) + 32u * static_cast<uint32_t>(s0);
    c.S(a + 384, static_cast<uint32_t>(s0));
    const uint64_t w = (c.Ld(a + 616) & 0xffffff00ffffffffull) |
                       (static_cast<uint64_t>((c.Ls(ent + 28) >> 1) & 1) << 32);
    c.Sd(a + 616, w);
}

// CameraOnBoard::vf40 0x00379ce0(a, view, index): on-board camera start.
void OnBoardStart(Cam& c, uint32_t a, uint32_t view, uint32_t index) {
    CameraVariableReset(c, a);
    uint64_t v0 = c.Ld(a + 616);
    v0 &= 0xffffffffffffff00ull;
    v0 &= 0xffffffffffff00ffull;
    v0 &= 0xffffffffff00ffffull;
    v0 |= 0x10000ull;
    uint64_t a0 = c.Ld(a + 608);
    a0 &= 0xffffff00ffffffffull;
    v0 &= 0xffffffff00ffffffull;
    a0 &= 0xffff00ffffffffffull;
    v0 &= 0xffffff00ffffffffull;
    c.Sd(a + 608, a0);
    v0 &= 0xffff00ffffffffffull;
    v0 |= 0x0000010000000000ull;
    c.S(a + 328, 1);
    c.Sd(a + 616, v0);
    uint64_t w = c.Ld(a + 608);
    c.S(a + 624, 0);
    c.S(a + 628, 0);
    w &= 0xff00ffffffffffffull;
    c.S(a + 632, 0);
    w &= 0x00ffffffffffffffull;
    c.S(a + 564, 0);
    const uint32_t f1 = c.L(a + 388);
    c.S(a + 396, c.L(view + 16));
    c.S(a + 8, 0x42c80000u);    // 100.0
    c.S(a + 12, f1);
    c.Sd(a + 608, w);
    c.S(a + 392, 0x42700000u);  // 60.0
    CarViewIndex(c, a, index);
    c.Sd(a + 360, c.Ld(a + 360) & 0xffffffff00ffffffull);
    c.S(a + 232, 1);
    c.S(a + 636, 0);
    SpringInit(c, a + 400, kZero, 0x42700000u, 0xc1a00000u, kOne, 0x41000000u, 0x420c0000u, 0x420c0000u);
    for (uint32_t o : {440u, 452u, 464u, 476u, 524u, 536u, 548u, 488u, 500u, 512u}) {   // 0x00384a60 / b60 / 0x00385390
        c.S(a + o + 8, 0);
        c.S(a + o + 4, 0);
        c.S(a + o + 0, 0);
    }
}

// 0x003747b8(mgr, org, a2, mode, k): camera mode change of view k (modes 0 and 1). sp = vf22's frame.
void ModeChange(Cam& c, uint32_t mgr, uint32_t org, uint32_t mode, uint32_t k, uint32_t sp) {
    const uint32_t S = sp - 96;
    const uint32_t b = ViewBase(mgr, k), view = b + 16, course = c.L(org + 128);
    if (mode == 3 || mode == 4) {   // CameraPathanim (view +340) started with flag mode - 3
        const uint32_t obj = c.L(view + 340);
        SoundLevelsReset(c, mgr + 2944, org);
        ShakeReset(c, mgr + 3008, mgr + 4);
        PathanimStartCall(c, obj, view, course, c.L(org + 188), mode == 3 ? 0u : 1u);
        c.S(b + 316, obj);
        return;
    }
    if (mode != 0 && mode != 1) {
        static const char* const kWhy[] = {"", "", "0x003747b8: camera mode 2 not ported", "0x003747b8: camera mode 3 not ported",
                                           "0x003747b8: camera mode 4 not ported", "0x003747b8: camera mode 5 not ported",
                                           "0x003747b8: camera mode 6 not ported", "0x003747b8: camera mode 7 not ported",
                                           "0x003747b8: camera mode 8 not ported", "0x003747b8: camera mode 9 not ported"};
        Refuse(mode < 10 ? kWhy[mode] : "0x003747b8: camera mode >= 10 not ported");
    }
    const uint32_t obj = c.L(view + (mode == 0 ? 328 : 332));
    {
        const VCall v = Virtual(c, obj, 0, mode == 0 ? 320 : 312);
        if (v.self != obj || v.fn != (mode == 0 ? 0x00379ce0u : 0x0037bf00u))
            Refuse("0x003747b8: start virtual of an unknown camera class");
    }
    SoundLevelsReset(c, mgr + 2944, org);
    ShakeReset(c, mgr + 3008, mgr + 4);
    if (mode == 0) {
        OnBoardStart(c, obj, view, c.L(b + 404));
        c.S(b + 316, obj);
        return;
    }
    RepLookup(c, org, view, S);
    const uint32_t entry = c.L(S + 8);
    if (entry == 0) Refuse("0x003747b8: mode 1 without a REP4 entry (on-board path) not ported");
    const uint32_t f = CamRandom(c, mgr + 4);
    DesignerStart(c, obj, course, c.L(S + 4), entry, f, 0);
    c.S(b + 316, obj);
}

// 0x00376d90(ctx, 1): switch view ctx[+16] to its designer on the REP4 entry at the view's position; 0 when none.
// ctx = 0x00377170's frame {org, mgr, designer, A, k, view, out, rng}.
uint32_t SwitchToDesigner(Cam& c, uint32_t ctx) {
    const uint32_t S = ctx - 64;
    const uint32_t org = c.L(ctx), view = c.L(ctx + 20);
    const uint32_t course = c.L(org + 128);
    RepLookup(c, org, view, S);
    const uint32_t e = c.L(S + 8);
    if (e == 0) return 0;
    const uint32_t near = NearStart(c, e, c.L(S + 12));
    const uint32_t f = CamRandom(c, c.L(ctx + 28));
    DesignerStartCall(c, c.L(ctx + 8), course, c.L(S + 4), e, f, near);
    c.S(c.L(ctx + 4) + 412 * c.L(ctx + 16) + 316, c.L(ctx + 8));
    c.S(c.L(ctx + 24), 1);
    return 1;
}

// 0x00376e68(ctx, 1): as 0x00376d90, but the REP4 entry must lie at the start of its range: 0x003fda00(org, view,
// out = ctx - 48) = 0x003fd980 then (x - e +4) / (e +8 - e +4) < 0.05 (as 0x003fd940); the designer starts with
// near = 1. 1 when switched, else 0 (nothing switched).
uint32_t SwitchToDesignerNear(Cam& c, uint32_t ctx) {
    const uint32_t S = ctx - 48;
    const uint32_t org = c.L(ctx), view = c.L(ctx + 20);
    RepLookup(c, org, view, S);
    const uint32_t e = c.L(S + 8);
    if (e == 0 || NearStart(c, e, c.L(S + 12)) == 0) return 0;
    const uint32_t course = c.L(org + 128);
    const uint32_t f = CamRandom(c, c.L(ctx + 28));
    DesignerStartCall(c, c.L(ctx + 8), course, c.L(S + 4), e, f, 1);
    c.S(c.L(ctx + 4) + 412 * c.L(ctx + 16) + 316, c.L(ctx + 8));
    c.S(c.L(ctx + 24), 1);
    return 1;
}

// 0x00377170(mgr, org, a2, k, flags, out, t2): end-of-camera check; state 3 (camera finished) switches to the
// designer on the REP4 entry at the position (0x00376d90). sp = the caller's stack pointer.
uint32_t ModeSwitchCheck(Cam& c, uint32_t mgr, uint32_t org, uint32_t k, uint32_t flags, uint32_t out, uint32_t t2,
                         uint32_t sp) {
    const uint32_t S = sp - 144;
    const uint32_t view = ViewBase(mgr, k) + 16;
    const uint32_t s6 = c.L(view + 332), s1 = c.L(view + 328);
    c.S(S + 36, t2);
    c.S(S + 0, org);
    c.S(S + 4, mgr);
    c.S(S + 16, k);
    c.S(S + 8, s6);
    c.S(S + 12, s1);
    c.S(S + 20, view);
    c.S(S + 24, out);
    c.S(S + 28, mgr + 4);
    if (t2 != 0 && Vf27(c, mgr, k) == s1) c.S(s1 + 232, 3);
    if (flags & 2) Refuse("0x00377170: flag 2 path not ported");
    if (flags & 4) Refuse("0x00377170: flag 4 path not ported");
    if (c.L(view + 312) != 3 && t2 == 0 && Vf27(c, mgr, k) != s1) {
        if (c.Lbu(view + 136) != 0) {   // 0x00377354: switch to the view's on-board camera (s1 = view +328)
            {
                const VCall v = Virtual(c, s1, 0, 320);
                if (v.fn != 0x00379ce0u || v.self != s1) Refuse("0x00377170: on-board start virtual of an unknown class");
                const VCall v43 = Virtual(c, s1, 0, 344), v46 = Virtual(c, s1, 0, 368);
                if (v43.fn != 0x00379f68u || v43.self != s1 || v46.fn != 0x005f5c30u || v46.self != s1)
                    Refuse("0x00377170: on-board vf43 / vf46 of an unknown class");
            }
            OnBoardStart(c, s1, view, 0);                                   // vf +320 0x00379ce0(s1, view, 0)
            if (Lt(CamRandom(c, mgr + 4), kHalf))                           // 0x0037738c
                c.Sd(s1 + 616, (c.Ld(s1 + 616) & 0xffffffffffff00ffull) | 0x100ull);
            const uint32_t r = CamRandom(c, mgr + 4);
            // CameraOnBoard::vf43 0x00379f68(s1, 4, f12 = 0.5, f13 = r + r + 1.0)
            c.S(s1 + 660, 4);
            c.S(s1 + 636, 3);
            c.S(s1 + 652, kHalf);
            c.S(s1 + 656, Add(Add(r, r), kOne));
            c.Sd(s1 + 616, c.Ld(s1 + 616) & 0xffffffffff00ffffull);        // CameraOnBoard::vf46 0x005f5c30
            const uint64_t a0 = (c.Ld(s1 + 616) & 0xffffffffffffff00ull) | 1ull;
            const uint64_t a1 = (c.Ld(s1 + 608) & 0x00ffffffffffffffull) | (1ull << 56);
            c.S(s1 + 392, 0x42960000u);                                       // 75.0
            c.Sd(s1 + 616, a0);
            c.Sd(s1 + 608, a1);
            c.S(mgr + 412 * k + 316, s1);
            c.S(out, 1);
            return 1;
        }
        const bool b156 = c.Lbu(view + 156) != 0;
        if (b156 || c.Lbu(view + 176) != 0) {
            {
                const VCall v = Virtual(c, s1, 0, 320);
                if (v.fn != 0x00379ce0u || v.self != s1) Refuse("0x00377170: on-board start virtual of an unknown class");
                const VCall v4x = Virtual(c, s1, 0, b156 ? 352 : 344), v46 = Virtual(c, s1, 0, 368);
                if (v4x.fn != (b156 ? 0x00379f80u : 0x00379f68u) || v4x.self != s1 || v46.fn != 0x005f5c30u || v46.self != s1)
                    Refuse("0x00377170: on-board vf43 / vf44 / vf46 of an unknown class");
                if (b156) {
                    const VCall v23 = Virtual(c, s1, 0, 184);
                    if (v23.fn != 0x0037bb20u || v23.self != s1) Refuse("0x00377170: on-board vf +184 of an unknown class");
                }
            }
            if (b156) {   // 0x00377468: on-board camera with view index 0 or 5 (random), CameraOnBoard::vf44
                const uint32_t index = Lt(CamRandom(c, mgr + 4), kHalf) ? 5u : 0u;
                OnBoardStart(c, s1, view, index);                            // vf +320 0x00379ce0(s1, view, index)
                const uint32_t r = CamRandom(c, mgr + 4);
                // CameraOnBoard::vf44 0x00379f80(s1, f12 = 1.0, f13 = r + r + 1.0): +652, +636 = 4, +656, +324 = 0
                c.S(s1 + 652, kOne);
                c.S(s1 + 636, 4);
                c.S(s1 + 656, Add(Add(r, r), kOne));
                c.S(s1 + 324, 0);
                c.Sd(s1 + 616, c.Ld(s1 + 616) & 0xffffffffff00ffffull);    // CameraOnBoard::vf46 0x005f5c30
                c.Sd(s1 + 616, (c.Ld(s1 + 616) & 0xffffffffffffff00ull) | 1ull);
                if (c.L(s1 + 384) != index) CarViewIndex(c, s1, 0);          // vf +184 0x0037bb20 / 0x0037bc20(s1, 0)
                c.S(mgr + 412 * k + 316, s1);
                c.S(out + 8, kHalf);
                c.S(out, 1);
                return 1;
            }
            // 0x00377570 (view +176): on-board camera with a view index from the tables 0x00621170 / 0x00621188
            // (view +178 != 0) chosen by the random's first bound <= in 0x00621158 [0..4] (clamped 0..4); vf43
            const uint32_t r0 = CamRandom(c, mgr + 4);
            int32_t i = 0;
            while (i < 5 && !Le(r0, c.L(0x00621158u + 4u * static_cast<uint32_t>(i)))) ++i;
            if (i > 4) i = 4;
            const uint32_t table = c.Lbu(view + 178) != 0 ? 0x00621188u : 0x00621170u;
            OnBoardStart(c, s1, view, c.L(table + 4u * static_cast<uint32_t>(i)));
            const uint32_t r = CamRandom(c, mgr + 4);
            // CameraOnBoard::vf43 0x00379f68(s1, 4, f12 = 0.2, f13 = r * 0.4 + 0.4)
            c.S(s1 + 660, 4);
            c.S(s1 + 636, 3);
            c.S(s1 + 652, 0x3e4ccccc);
            c.S(s1 + 656, Add(Mul(r, 0x3ecccccc), 0x3ecccccc));
            c.Sd(s1 + 616, c.Ld(s1 + 616) & 0xffffffffff00ffffull);        // CameraOnBoard::vf46 0x005f5c30
            c.Sd(s1 + 616, (c.Ld(s1 + 616) & 0xffffffffffffff00ull) | 1ull);
            c.S(mgr + 412 * k + 316, s1);
            c.S(out, 1);
            return 1;
        }
    }
    const uint32_t state = CamVf20(c, Vf27(c, mgr, k));
    const uint32_t f20 = CamVf25(c, Vf27(c, mgr, k));
    if (state == 4) {   // 0x0037773c: 0x00376e68(ctx, 1); none -> 0, else out +8 = f20, 1
        if (SwitchToDesignerNear(c, S) == 0) return 0;
        c.S(out + 8, f20);
        return 1;
    }
    if (state != 3) return 0;
    if (SwitchToDesigner(c, S) == 0) Refuse("0x00377170: no REP4 entry at the position (0x00377098 path) not ported");
    c.S(out + 8, f20);
    return 1;
}

// Switch view k to its on-board camera (view +328): 0x00375050 / 0x00375114 in 0x00374e90 (vf +320 start with the
// view's index +388, current camera view +300, out[0] = 1).
void SwitchToOnBoard(Cam& c, uint32_t view) {
    const uint32_t a3 = c.L(view + 328);
    c.S(view + 300, a3);
    const VCall v = Virtual(c, a3, 0, 320);
    if (v.fn != 0x00379ce0u || v.self != a3) Refuse("0x00374e90: on-board start virtual of an unknown class");
    OnBoardStart(c, a3, view, c.L(view + 388));
}

// 0x00374e90(mgr, org, a2, k, flags, out): mode 0 (designer / on-board camera). sp = vf22's frame = out.
void Mode0(Cam& c, uint32_t mgr, uint32_t race, uint32_t a2, uint32_t k, uint32_t flags, uint32_t sp) {
    const uint32_t F = sp - 96, out = sp;
    const uint32_t s3 = ViewBase(mgr, k) + 16, s8 = ViewBase(mgr, k) + 224;
    uint32_t s7 = 1;
    if (c.Ls(s3 + 396) >= 0) Refuse("0x00374e90: pending camera switch (+396) not ported");
    const uint32_t state = ViewRaceState(c, race, a2, s3, 0, F);
    if (state == 5) Refuse("0x00374e90: race state 5 (vf +312 path) not ported");
    if (state == 1 || state == 2) {   // 0x00377898 / 0x00377968: pit-in / interrupt camera (camera_pit.h)
        PitModeSelect(c, mgr, k, flags, out, state == 2);
    } else if (state == 4) {
        s7 = 2;
        ModeSwitchCheck(c, mgr, race, k, flags, out, 1, F);
    } else {   // 0x00375000: states 0, 3 and others
        const uint32_t cur = Vf27(c, mgr, k);
        bool v1 = cur == c.L(s3 + 344);
        if (cur == c.L(s3 + 332)) {
            c.S(out + 8, kHalf);
            v1 = true;
        }
        if (v1) flags |= 2;
    }
    if (flags & 2) {
        SwitchToOnBoard(c, s3);
        c.S(out, 1);
    }
    DesignerStep(c, Vf27(c, mgr, k), race, s8, s3, mgr + 2496, F);
    if (CamVf20(c, Vf27(c, mgr, k)) == 3 && s7 != 2) {
        const uint32_t ob = c.L(s3 + 328);
        SwitchToOnBoard(c, s3);
        DesignerStep(c, ob, race, s8, s3, mgr + 2496, F);
        c.S(out, 1);
    }
    const uint32_t ob = c.L(s3 + 328), cur = Vf27(c, mgr, k);
    if (cur == ob) {   // vf +184: CameraOnBoard::vf23 0x0037bb20 (cam[+384]) -> view +388
        const VCall v = Virtual(c, cur, 0, 184);
        if (v.fn != 0x0037bb20u || v.self != cur) Refuse("0x00374e90: camera vf +184 of an unknown class");
        c.S(s3 + 388, c.L(cur + 384));
    }
}

// 0x003751f0(mgr, org, a2, k, flags, out): mode 1 (race start: designer with the zoom block b + 332). sp = vf22's
// frame.
void Mode1(Cam& c, uint32_t mgr, uint32_t race, uint32_t a2, uint32_t k, uint32_t flags, uint32_t sp) {
    const uint32_t F = sp - 112;
    const uint32_t b = ViewBase(mgr, k), pad = b + 224, view = b + 16, p = b + 332;
    if (c.Lbu(pad + 30) != 0) Refuse("0x003751f0: controller byte +30 path not ported");
    {   // 0x003852a0(p, 0)
        const uint32_t f12 = Mul(kZero, 0x41a00000u);
        const uint32_t f4 = c.L(p);
        c.S(p + 4, f12);
        if (Lt(f4, f12)) Refuse("0x003852a0: rising zoom path not ported");
        const uint32_t f0 = Mul(f4, 0x3f4ccccc);
        c.S(p, f0);
        if (Lt(f0, f12)) Refuse("0x003852a0: zoom clamp path not ported");
    }
    uint32_t f20 = Add(Mul(Div(c.L(p), 0x41a00000u), 0x40400000u), kOne);   // 0x00385370
    if (Le(f20, kOne)) f20 = kOne;
    if (Le(0x40800000u, f20)) Refuse("0x003751f0: zoom >= 4 not ported");
    if (c.Lbu(mgr + 3108) != 0) Refuse("0x003751f0: manager byte +3108 path not ported");
    const int32_t idx = c.Ls(view + 396);
    if (idx >= 0 && c.Lh(view + 12) != idx) Refuse("0x003751f0: view index change (+12 != +396) not ported");
    if (c.Lb(pad + 31) != 0) Refuse("0x003751f0: controller byte +31 path not ported");
    const uint32_t state = ViewRaceState(c, race, a2, view, 0, F);
    if (state == 1 || state == 2 || state == 3) Refuse("0x003751f0: race state 1..3 not ported");
    const uint32_t t0 = Vf27(c, mgr, k) == c.L(view + 344) ? (flags | 2) : flags;
    ModeSwitchCheck(c, mgr, race, k, t0, sp, 0, F);
    const uint32_t cam = Vf27(c, mgr, k);
    c.S(cam + 332, f20);
    DesignerStep(c, cam, race, pad, view, mgr + 2496, F);
}

// 0x00375860(mgr, org, a2, k, flags, out) (mode 3) / 0x003756d8 (mode 4): the path animation camera of view k
// (view +340), restarted when flags has 2 or 4; mode 4 also clears byte +363 of the restarted / current camera.
// sp = vf22's frame = out.
void Mode34(Cam& c, uint32_t mgr, uint32_t race, uint32_t k, uint32_t flags, uint32_t sp, bool four) {
    const uint32_t F = sp - (four ? 80u : 64u);
    const uint32_t b = ViewBase(mgr, k), view = b + 16, pad = b + 224;
    if (c.Ls(view + 396) >= 0) Refuse("0x00375860 / 0x003756d8: pending camera switch (+396, 0x003fc4f0) not ported");
    if (four && c.Lb(pad + 31) != 0) Refuse("0x003756d8: controller byte +31 path (0x003fd5a8) not ported");
    const bool restart = (flags & 6) != 0;
    constexpr uint64_t kClear363 = 0xffffffff00ffffffull;
    if (restart) {
        const uint32_t obj = c.L(view + 340);
        PathanimStartCall(c, obj, view, c.L(obj + 384), c.L(race + 188), c.Lbu(obj + 464));
        if (four) c.Sd(obj + 360, c.Ld(obj + 360) & kClear363);
    }
    const uint32_t cam = Vf27(c, mgr, k);
    DesignerStep(c, cam, race, pad, view, mgr + 2496, F);
    if (four && restart) c.Sd(cam + 360, c.Ld(cam + 360) & kClear363);
}

void Vf22(Cam& c, uint32_t mgr, uint32_t race, uint32_t a2, uint32_t a3, uint32_t entrySp) {
    const uint32_t F = entrySp - 144;
    c.S(mgr + 2752, 0);
    c.S(mgr + 2756, 0);
    c.Sb(mgr + 2760, 0);
    c.Sb(mgr + 2761, 0);
    c.S(F + 20, a3);
    CamRandom(c, mgr + 4);
    SoundLevels(c, mgr + 2944);
    const uint32_t f36 = mgr + 2764;
    for (uint32_t k = 0; static_cast<int32_t>(k) < c.Ls(mgr + 2488); ++k) {
        const uint32_t s1 = ViewBase(mgr, k) + 224, s6 = ViewBase(mgr, k) + 16;
        uint32_t s5 = 0;
        c.S(F + 12, 0);   // 0x003744d8(sp)
        c.S(F + 0, 0);
        c.S(F + 4, 0);
        c.S(F + 8, 0);
        if (c.L(race + 220) == 0) PadUpdate(c, s1, Vf42(c, mgr, k) == 7 ? 2 : 0);
        else PadClear(c, s1);
        if (c.L(F + 20) == 0) PadClearKeepType(c, s1);
        ViewSample(c, s6, F);
        const uint32_t s8 = c.L(s1 + 20);
        if (s8 == 1 && Vf42(c, mgr, k) != 7) PadClear(c, s1);
        c.S(F + 24, 4 * k);
        c.S(F + 28, f36 + 8);
        const uint32_t last = c.L(f36 + 8 + 4 * k);
        const uint32_t s0 = (!(c.Ls(f36 + 4) < c.Ls(race + 188)) && s8 == last) ? 1 : 0;
        const uint32_t res = ModeSelect(c, mgr, race, k, s8, s0);
        c.S(F + 16, res);
        if (res != c.L(s6 + 296) || s0 == 0) {
            PadClear(c, s1);
            s5 = 1;
            ModeChange(c, mgr, race, res, k, F);
        }
        c.S(s6 + 296, res);
        if (s8 == 1 && Vf42(c, mgr, k) != 7) PadClear(c, s1);
        const uint32_t mode = Vf42(c, mgr, k);
        if (mode == 0) Mode0(c, mgr, race, a2, k, s5, F);
        else if (mode == 1) Mode1(c, mgr, race, a2, k, s5, F);
        else if (mode == 3 || mode == 4) Mode34(c, mgr, race, k, s5, F, mode == 4);
        else Refuse("0x00372df8: camera mode 2 / 5..8 not ported");
        c.S(c.L(F + 28) + c.L(F + 24), s8);
        c.S(s6 + 404, 0xffffffffu);
        c.S(s6 + 408, 0);
        c.S(s6 + 396, 0xffffffffu);
        c.S(s6 + 400, 0xffffffffu);
        uint32_t f0 = c.L(F + 8);
        if (Eq(f0, kZero)) f0 = CamVf26(c, Vf27(c, mgr, k));
        if (Lt(kZero, f0)) {
            c.S(mgr + 2752, f0);
            c.Sb(mgr + 2760, 1);
        }
        uint32_t flag = c.L(F) != 0 ? 1 : 0;
        const uint32_t cam = Vf27(c, mgr, k);
        const uint32_t f12 = c.L(F + 12);
        if (c.Lbu(cam + 363) == 0) flag = 1;
        c.S(mgr + 12 + 4 * k + 2784, flag);
        if (Lt(kZero, f12)) {
            c.S(mgr + 2756, f12);
            c.Sb(mgr + 2761, 1);
        }
    }
    c.S(f36, SatInc(c.L(f36)));
    c.S(f36 + 4, c.L(race + 188));
    c.S(mgr + 3116, SatInc(c.L(mgr + 3116)));
    c.Sb(mgr + 3105, 0);
    if (c.Lbu(mgr + 3104) != 0) return;
    const uint32_t s0 = mgr + 16;
    if (Vf27(c, mgr, 0) != c.L(s0 + 332)) return;
    const uint32_t hi = c.L(s0 + 52);
    const uint32_t lo = ViewCourseDistance(c, s0);
    const uint32_t a1 = c.L(c.L(c.L(race + 128) + 4) + 176);
    const int32_t n = c.Ls(a1 + 52);
    for (int32_t i = 0; i < n; ++i) {
        const uint32_t f1 = c.L(c.L(a1 + 56) + 4u * static_cast<uint32_t>(i));
        if (Le(lo, f1) && Le(f1, hi)) {
            c.Sb(mgr + 3105, 1);
            if (i == c.Ls(mgr + 3100)) c.Sb(mgr + 3104, 1);
        }
    }
}

bool CameraFrameRng(const gt4::game::physics::GuestRam& g, uint32_t race, const char** why) {
    Vu0Regs unused;
    Cam c(g, unused, nullptr, 0);
    const VCall v = Virtual(c, race, 100, 208);
    if (v.fn != 0x00387e38u) {   // RaceBase::vf26
        if (why) *why = "RacePS2Base::vf43: race vf +208 of an unknown class";
        return false;
    }
    const uint32_t mgr = v.self + 128;
    uint32_t s = g.U32(mgr + 4);
    const uint32_t r = gt4::game::menu::RngNext(&s);
    g.SetU32(mgr + 4, s);
    g.SetU32(race + 13864 + 0x96d4u, r);
    if (why) *why = nullptr;
    return true;
}

Vu0Regs CameraVuInit() {
    Vu0Regs v;
    v.vf[0].f[3] = kOne;
    return v;
}

bool CameraRaceStartUpdate(const gt4::game::physics::GuestRam& g, Vu0Regs& vu, uint8_t* vuData, uint32_t race,
                           uint32_t sp, const char** why) {
    Vu0Regs unused;
    const Cam c(g, unused, nullptr, 0);
    const VCall v = Virtual(c, race, 100, 208);
    if (v.fn != 0x00387e38u) {   // RaceBase::vf26
        if (why) *why = "0x00388b50: race vf +208 of an unknown class";
        return false;
    }
    CameraCall call;
    call.manager = v.self + 128;
    call.race = g.U32(race + 108);
    call.a2 = g.U32(race + 112);
    call.a3 = 1;
    call.sp = sp;
    call.tid = 1;
    return CameraUpdate(g, vu, vuData, call, why);
}

CameraUpdateObserver g_cameraUpdateObserver = nullptr;
void* g_cameraUpdateObserverContext = nullptr;

bool CameraFrame(const gt4::game::physics::GuestRam& g, Vu0Regs& vu, uint8_t* vuData, uint32_t race, uint32_t stepSp,
                 uint32_t drawSp, uint32_t tid, float rows[16], bool* minusZ, uint32_t proj[16], bool* mirror,
                 const char** why, const std::function<void()>& musicFrame,
                 const std::function<bool(const char**)>& crewFrame) {
    if (!CameraFrameRng(g, race, why)) return false;
    if (crewFrame && !crewFrame(why)) return false;
    Vu0Regs unused;
    const Cam probe(g, unused, nullptr, 0);
    const VCall v = Virtual(probe, race, 100, 208);
    if (v.fn != 0x00387e38u) {   // RaceBase::vf26
        if (why) *why = "0x00389b08: race vf +208 of an unknown class";
        return false;
    }
    const uint32_t mgr = v.self + 128;
    {   // BGM object the camera's sound levels read (org +132 -> +116), sound thread once per frame
        const uint32_t org = g.U32(mgr + 2944);
        const uint32_t holder = org ? g.U32(org + 132) : 0;
        if (musicFrame) musicFrame();
        else if (holder && g.U32(holder + 116)) RaceBgmTrackNoTrack(g, g.U32(holder + 116));
    }
    CameraCall call;
    call.manager = mgr;
    call.race = g.U32(race + 108);
    call.a2 = g.U32(race + 112);
    call.a3 = g.U32(race + 3396) == 0 ? 1u : 0u;
    call.sp = stepSp;
    call.tid = tid;
    if (g_cameraUpdateObserver) g_cameraUpdateObserver(g_cameraUpdateObserverContext, 0, g, call, vu, vuData);
    if (!CameraUpdate(g, vu, vuData, call, why)) return false;
    if (g_cameraUpdateObserver) g_cameraUpdateObserver(g_cameraUpdateObserverContext, 1, g, call, vu, vuData);
    Cam c(g, vu, vuData, tid);
    c.Begin();
    try {
        HeadTrackMatrix(c, race);
        DrawFarClip(c, race);
        // 0x0033eab8 runs at drawSp + 0x70 (measured, see race_native.cpp); its f12 is 0 in the race frames
        // (RaceArcade frame -> RacePS2Base::vf105 -> 0x0033eab8, DEV loop GT4_PROJ_LOG)
        DrawProjection(c, race, 0, drawSp + 0x70u, proj);
        ViewMatrix(c, mgr);
        ViewSetup(c, c.L(c.L(c.L(c.L(race + 108) + 128) + 4) + 128), drawSp);
        *mirror = MirrorShown(c, race, nullptr);
        if (*mirror) MirrorPassFar(c, race, 0);   // 0x0033eab8 calls vf120 with a2 = 0
    } catch (const CamRefusal& r) {
        c.Rollback();
        if (why) *why = r.why;
        return false;
    }
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t w = g.U32(kViewRows + 4 * i);
        std::memcpy(&rows[i], &w, 4);
    }
    {
        const uint32_t cam = g.U32(mgr + 412u * g.U32(mgr + 2492) + 316);
        // CameraDesigner::vf13 0x0037c098 and CameraVariable::vf13 0x00379588 (CameraPathanim) share 0x00379588
        const uint32_t fn = cam != 0 ? Virtual(probe, cam, 0, 104).fn : 0;
        *minusZ = fn == 0x0037c098u || fn == 0x00379588u;
    }
    if (why) *why = nullptr;
    return true;
}

bool CameraUpdate(const gt4::game::physics::GuestRam& g, Vu0Regs& vu, uint8_t* vuData, const CameraCall& call,
                  const char** why) {
    Cam c(g, vu, vuData, call.tid);
    c.Begin();
    try {
        Vf22(c, call.manager, call.race, call.a2, call.a3, call.sp);
    } catch (const CamRefusal& r) {
        c.Rollback();
        if (why) *why = r.why;
        return false;
    }
    if (why) *why = nullptr;
    return true;
}

} // namespace gt4::game::camera
