// Per-view camera state (camera_view.h). Transcribed from the R5900 code of CORE.GT4 US 1.01; register names in the
// comments are the original's.
#include "game/camera/camera_view.h"
#include "game/camera/camera_internal.h"

#include <vector>

#include "game/menu/rng.h"
#include "game/course/line_set.h"
#include "game/specdb_guest/specdb_guest.h"

namespace gt4::game::camera {

using namespace fpu;

uint32_t CamRandom(Cam& c, uint32_t state) {
    uint32_t s = c.L(state);
    const uint32_t f = gt4::game::menu::RngFloat01(&s);
    c.S(state, s);
    return f;
}

void Copy3(Cam& c, uint32_t a, uint32_t b) {
    c.S(b + 8, c.L(a + 8));
    c.S(b + 4, c.L(a + 4));
    c.S(b, c.L(a));
}

// ---- controller block ------------------------------------------------------------------------------------------

void PadReset(Cam& c, uint32_t p, uint32_t pad) {   // 0x003faba0 (a2 unused)
    const uint32_t t3 = 0xff00ffffu, t1 = 0xffffff00u, t0 = 0xffff00ffu;
    uint32_t v0 = c.L(p + 28) & t3;
    uint32_t v1 = c.L(p + 24);
    c.S(p + 28, v0);
    c.Sb(p + 31, 0);
    v1 &= t1;
    uint32_t a3 = c.L(p + 32);
    c.S(p + 24, v1);
    c.Sb(p + 25, 0);
    a3 &= t1;
    v1 = c.L(p + 28);
    a3 &= t0;
    uint32_t a2 = c.L(p + 36);
    const uint32_t t2 = c.Lhu(p + 24);
    v1 &= t1;
    v1 &= t0;
    a2 &= t1;
    c.S(p + 32, a3);
    c.S(p + 20, 2);
    c.S(p + 28, v1);
    c.S(p + 8, pad);
    c.S(p + 36, a2);
    c.S(p + 24, t2);
    c.S(p + 0, pad);
    c.S(p + 4, pad);
    c.S(p + 12, 0);
    c.S(p + 16, 0);
    c.Sb(p + 34, 0);
    c.Sb(p + 35, 0);
    c.S(p + 40, 0);
    c.Sb(p + 44, 0);
    for (uint32_t o = 48; o <= 72; o += 4) c.S(p + o, 0);
    c.Sb(p + 76, 0);
    c.Sb(p + 77, 0);
    c.Sb(p + 78, 0);
    v0 = c.L(p + 84);
    c.Sb(p + 80, 0);
    c.Sb(p + 81, 0);
    v0 &= t1;
    v0 &= t0;
    c.Sb(p + 79, 0);
    v1 = c.Lhu(p + 80);
    v0 &= t3;
    c.S(p + 84, v0);
    c.S(p + 80, v1);
    c.Sb(p + 87, 0);
}

namespace {
// 0x00426a90 (newly pressed buttons) / 0x00426a88 (held buttons) of a port object.
uint32_t PortPressed(const Cam& c, uint32_t port) {
    if (!(c.L(port + 408) & 1)) return 0;
    const uint32_t held = c.L(port + 372);
    return (c.L(port + 420) ^ held) & held;
}
void SetByteOf(Cam& c, uint32_t a, unsigned byte, uint32_t value) {   // word RMW: (w & ~(0xff << 8b)) | value
    c.S(a, (c.L(a) & ~(0xffu << (8 * byte))) | value);
}
} // namespace

void PadRead(Cam& c, uint32_t p) {   // 0x003fb1e0
    const uint32_t s0 = c.L(p + 4);
    const uint32_t type = c.L(s0 + 452);
    c.S(p + 20, type);
    const bool s3 = type == 0;   // 0x003fab98
    const uint32_t s2 = PortPressed(c, s0);
    const uint32_t a1 = c.L(s0 + 372);
    c.S(p + 16, s2);
    c.S(p + 12, a1);
    if (a1 & 0x1) SetByteOf(c, p + 24, 0, 0x1);
    if (a1 & 0x4000) SetByteOf(c, p + 24, 2, 0x10000);
    if (a1 & 0x8000) SetByteOf(c, p + 24, 3, 0x1000000);
    if (a1 & 0x10000) SetByteOf(c, p + 28, 0, 0x1);
    if (a1 & 0x20000) SetByteOf(c, p + 28, 1, 0x100);
    if (s3) {
        if (s2 & 0x2) c.Sb(p + 25, 1);
    } else {
        if (s2 & 0x2) c.Sb(p + 25, 1);
        if (s2 & 0x1) SetByteOf(c, p + 32, 1, 0x100);
        if (a1 & 0x80) c.Sb(p + 34, static_cast<uint8_t>(c.Lbu(p + 34) - 1));
        if (a1 & 0x100) c.Sb(p + 34, static_cast<uint8_t>(c.Lbu(p + 34) + 1));
        if (s2 & 0x200) c.Sb(p + 35, static_cast<uint8_t>(c.Lbu(p + 35) - 1));
        if (s2 & 0x400) c.Sb(p + 35, static_cast<uint8_t>(c.Lbu(p + 35) + 1));
        if (s2 & 0x8) c.Sb(p + 31, 1);
        if (s2 & 0x4) c.Sb(p + 31, 0xff);
    }
    if (s2 & 0x10) SetByteOf(c, p + 32, 0, 0x1);
    if (s2 & 0x2000) SetByteOf(c, p + 36, 0, 0x1);
    if (!s3 && (a1 & 0x20)) SetByteOf(c, p + 28, 2, 0x10000);
}

void PadUpdate(Cam& c, uint32_t p, uint32_t mode) {   // 0x003fac90
    PadReset(c, p, c.L(p));
    if (c.L(p) == 0) return;
    if (mode == 1) Refuse("0x003fac90 mode 1 (0x003fafe8 not ported)");
    if (mode == 2) Refuse("0x003fac90 mode 2 (0x003fad78 not ported)");
    PadRead(c, p);
}

void PadClear(Cam& c, uint32_t p) { PadReset(c, p, c.L(p)); }   // 0x003fad18

void PadClearKeepType(Cam& c, uint32_t p) {   // 0x003fad38
    PadReset(c, p, c.L(p));
    const uint32_t port = c.L(p + 4);
    if (port != 0) c.S(p + 20, c.L(port + 452));
}

// ---- view sample -------------------------------------------------------------------------------------------------

uint32_t CarBlend(const Cam& c, uint32_t car, uint32_t offA, uint32_t offB, uint32_t t) {
    const uint32_t w = Add(t, c.L(car + 0x554));
    const uint32_t a = Mul(c.L(car + offA), w);
    const uint32_t b = Mul(c.L(car + offB), Sub(kOne, w));
    return Add(a, b);
}

constexpr uint32_t kSpecStorage = 0x006235a8u;   // 0x00447f48: lui 0x62 / addiu 13736

uint32_t Blend798(const Cam& c, uint32_t car, uint32_t t) { return CarBlend(c, car, 0x8a4, 0x888, t); }
uint32_t Blend7c8(const Cam& c, uint32_t car, uint32_t t) { return CarBlend(c, car, 0x99c, 0x5a8, t); }
uint32_t Blend7f8(const Cam& c, uint32_t car, uint32_t t) { return CarBlend(c, car, 0x8a8, 0x88c, t); }
uint32_t Blend828(const Cam& c, uint32_t car, uint32_t t) { return CarBlend(c, car, 0x8ac, 0x890, t); }
uint32_t Blend858(const Cam& c, uint32_t car, uint32_t t) { return CarBlend(c, car, 0x8bc, 0x66c, t); }
uint32_t Blend888(const Cam& c, uint32_t car, uint32_t t) { return CarBlend(c, car, 0x8c0, 0x670, t); }
uint32_t Blend8b8(const Cam& c, uint32_t car, uint32_t t) { return CarBlend(c, car, 0x8c4, 0x674, t); }

// 0x00343bc0(car): int16 car[+0x5b0] + int8 at car[+4] + 0xcbe5.
int32_t CarCourseIndex(const Cam& c, uint32_t car) {
    return static_cast<int32_t>(c.Lh(car + 1456)) + static_cast<int32_t>(c.Lb(c.L(car + 4) + 0xcbe5u));
}

// 0x00396800 / 0x00395400(x): float at x[+4][+220] + 20.
uint32_t ModelFloat20(const Cam& c, uint32_t x) { return c.L(c.L(c.L(x + 4) + 220) + 20); }

// 0x003fcab0(obj, index): SpecDB table 34 row of obj[+120] (0x00447f48); 1 when its byte 19 is 2 and
// obj[+96][+8][index][+13380] is set. Refuses when the row is absent (the original then reads stale stack bytes).
uint32_t CameraSpecFlag(Cam& c, uint32_t obj, int32_t index) {
    namespace sg = gt4::game::specdb_guest;
    const uint32_t id = c.L(obj + 120);
    const uint32_t table = sg::SpecTable(c.g(), kSpecStorage, 34);
    if (table == 0) Refuse("0x00447f48: SpecDB table 34 not loaded");
    if (!sg::SpecLockFree(c.g(), table)) Refuse("0x00447f48: SpecDB row cache locked");
    const int32_t row = sg::SpecFind(c.g(), table, id);
    if (row < 0) Refuse("0x00447f48: id not in table 34");
    const uint32_t rowSize = c.L(c.L(table) + 12);
    if (rowSize < 20 || rowSize > 4096) Refuse("0x00447f48: unexpected row size");   // byte 19 must be row data
    // the row fetch updates the row cache (entries and lock) directly: journal them first
    const uint32_t cache = table + 36;
    c.JournalRange(cache, 16 + 48);
    c.JournalRange(c.L(cache + 12), c.L(cache + 8) * c.L(cache + 4));
    std::vector<uint8_t> buf(rowSize);
    if (sg::SpecLookupHost(c.g(), kSpecStorage, id, 34, buf.data()) == 0) Refuse("0x00443f00 returned 0");
    if (buf[19] != 2) return 0;
    const uint32_t entry = c.L(c.L(c.L(obj + 96) + 8) + 4u * static_cast<uint32_t>(index));
    return c.L(entry + 13380) != 0 ? 1 : 0;
}

// 0x003fbe70(view): car pose sample (view type 1).
void ViewSampleCar(Cam& c, uint32_t s5) {
    Copy3(c, s5 + 20, s5 + 64);
    Copy3(c, s5 + 32, s5 + 76);
    {
        const uint32_t s0 = s5 + 44;
        const uint32_t v1 = c.L(s0), f1 = c.L(s0 + 8), f2 = c.L(s0 + 12), f0 = c.L(s0 + 4), v0 = c.L(s0 + 16);
        c.S(s0 + 44, v1);
        c.S(s0 + 52, f1);
        c.S(s0 + 56, f2);
        c.S(s0 + 48, f0);
        c.S(s0 + 60, v0);
    }
    const uint32_t f21 = kZero, f23 = kOne;
    const uint32_t car = c.L(c.L(s5 + 16) + 24);
    int32_t s6 = CarCourseIndex(c, car);
    const uint32_t f24 = Blend7c8(c, car, f21);
    const uint32_t obj = c.L(s5);
    const int32_t index = c.Lh(s5 + 12);
    const uint32_t s7 = c.L(obj + 128);
    const uint32_t s8 = CameraSpecFlag(c, obj, index);
    {
        const uint32_t a = Blend798(c, car, f21), b = Blend7f8(c, car, f21), d = Blend828(c, car, f21);
        c.S(s5 + 20, a);
        c.S(s5 + 24, b);
        c.S(s5 + 28, d);
    }
    {
        const uint32_t a = Blend8b8(c, car, f21), b = Blend858(c, car, f21), d = Blend888(c, car, f21);
        c.S(s5 + 32, a);
        c.S(s5 + 36, b);
        c.S(s5 + 40, d);
    }
    {
        const uint32_t a = Blend798(c, car, f23), b = Blend7f8(c, car, f23), d = Blend828(c, car, f23);
        c.S(s5 + 64, a);
        c.S(s5 + 68, b);
        c.S(s5 + 72, d);
    }
    {
        const uint32_t a = Blend8b8(c, car, f23), b = Blend858(c, car, f23), d = Blend888(c, car, f23);
        c.S(s5 + 76, a);
        c.S(s5 + 80, b);
        c.S(s5 + 84, d);
    }
    if (s6 > 0) {
        // 0x00396118(s7) -> 0x003ddec8(s7[+4][+176]): n = trunc(p[+24] / p[+20]) - trunc(p[+36][+4] / p[+20]) - 1,
        // at least 1; s6 = (s6 - 1) % n + 1
        const uint32_t p = c.L(c.L(s7 + 4) + 176);
        const uint32_t f1 = c.L(p + 20);
        const int32_t lo = CvtWS(Div(c.L(c.L(p + 36) + 4), f1)), hi = CvtWS(Div(c.L(p + 24), f1));
        int32_t n = hi - lo - 1;
        if (n <= 0) n = 1;
        s6 = (s6 - 1) % n + 1;
    } else {
        s6 = 0;
    }
    c.S(s5 + 44, static_cast<uint32_t>(s6));
    const uint32_t len = ModelFloat20(c, s7);
    c.S(s5 + 48, f24);
    c.S(s5 + 52, Add(Mul(len, CvtSW(s6)), f24));
    c.S(s5 + 60, s8);
    c.S(s5 + 56, c.L(car + 1736));
}

// 0x0036f778(p, t): ((p[16] t + p[20]) t + p[24]) t with t clamped to [0, 1].
uint32_t Cubic(const Cam& c, uint32_t p, uint32_t t) {
    if (Le(t, kZero)) t = kZero;
    if (Le(kOne, t)) t = kOne;
    uint32_t f = Mul(c.L(p + 16), t);
    f = Add(f, c.L(p + 20));
    f = Mul(f, t);
    f = Add(f, c.L(p + 24));
    return Mul(f, t);
}

// 0x003fc168(view, index, trigger, f12..f16): event timer record view + 120 + 20 index.
void EventTimer(Cam& c, uint32_t s1, uint32_t index, uint32_t a2, uint32_t f12, uint32_t f13, uint32_t f14,
                uint32_t f15, uint32_t f16) {
    const uint32_t s0 = s1 + 120 + 20 * index;
    const uint32_t f22 = f15;
    uint32_t f20 = f12;
    const uint32_t f2 = kSixtieth;
    const uint32_t v1 = c.L(s0 + 16) & 0xffffff00u;
    c.S(s0 + 16, v1);
    if (c.Lbu(s0 + 17) != 0) {
        uint32_t f0 = Sub(c.L(s0 + 8), f2);
        c.S(s0 + 8, f0);
        if (a2 != 0) {
            c.S(s0 + 4, 0);
        } else {
            f0 = Add(c.L(s0 + 4), f2);
            c.S(s0 + 4, f0);
            if (Lt(f14, f0)) {
                c.S(s0 + 4, 0);
                c.S(s0 + 16, v1 & 0xffff00ffu);
            }
        }
        f0 = c.L(s0 + 8);
        if (Lt(f0, kZero)) {
            const uint32_t w = c.L(s0 + 16);
            c.S(s0 + 4, kZero);
            c.S(s0 + 16, w & 0xffff00ffu);
        }
        return;
    }
    const uint32_t f21 = kZero, f1 = 0x41f00000u;   // 30.0
    uint32_t f0 = Add(c.L(s0), f2);
    c.S(s0, f0);
    if (Le(f0, f21)) c.S(s0, f21);
    f0 = c.L(s0);
    if (Le(f1, f0)) c.S(s0, f1);
    if (a2 == 0) {
        c.S(s0 + 4, f21);
        return;
    }
    f0 = Add(c.L(s0 + 4), f2);
    c.S(s0 + 4, f0);
    if (!Lt(f13, f0)) return;
    uint32_t t = c.L(s0);
    uint32_t w = c.L(s0 + 16);
    t = Div(t, f1);
    c.S(s0 + 8, f16);
    w &= 0xffff00ffu;
    c.S(s0 + 4, f21);
    w |= 0x100;
    c.S(s0 + 16, w);
    f0 = Cubic(c, s1 + 180, t);
    f20 = Mul(f0, f20);
    f0 = CamRandom(c, c.L(s1 + 4));
    if (Lt(f0, f20)) {
        uint32_t v0 = c.L(s0 + 16);
        c.S(s0 + 8, f22);
        v0 = (v0 & 0xffffff00u) | 1;
        c.S(s0, f21);
        c.S(s0 + 16, v0);
    }
}

// 0x0034a910(car, out1, out2)
// 0x00359538(car): 84-byte entry 0x00620478 + 84 * spec byte +48 (spec = car[+16]).
uint32_t CarEntry(const Cam& c, uint32_t car) { return 0x00620478u + 84u * c.Lbu(c.L(car + 16) + 48); }

uint32_t CarFlag730(Cam& c, uint32_t car, uint32_t out1, uint32_t out2) {
    const uint32_t v1 = c.Lbu(car + 1840);
    if (v1 == 0) return 0;
    const uint32_t entry = CarEntry(c, car);
    c.S(out1, v1);
    c.S(out2, c.Lbu(entry + 1));
    return 1;
}

// 0x003fd490(car, out1, out2)
uint32_t EventA(Cam& c, uint32_t car, uint32_t s2, uint32_t s0) {
    c.S(s0, 0);
    c.S(s2, 0);
    if (CarFlag730(c, car, s2, s0) == 0) return 0;
    const int32_t n = c.Ls(s0);
    if (n <= 0) return 0;
    const uint32_t f0 = Div(CvtSW(c.Ls(s2)), CvtSW(n));
    return Lt(0x3f333333u, f0) ? 1 : 0;
}

// 0x0034aa88(car, a1, a2, a3)
uint32_t CarSlipState(Cam& c, uint32_t car, uint32_t a1, uint32_t a2, uint32_t a3) {
    const uint32_t v0 = c.L(car + 4);
    const uint32_t a0 = car + 20;
    if (c.Lbu(v0 + 0xf81au) == 6) return 0;
    const int32_t t0 = c.Lb(a0 + 83);
    uint32_t f0 = c.L(a0 + 100);
    const uint32_t f1 = c.L(a0 + 96);
    if (t0 == -1) return 0;
    f0 = Neg(f0);
    c.S(a1, static_cast<uint32_t>(t0));
    c.S(a2, f1);
    c.S(a3, f0);
    return 1;
}

// 0x003fd528(car, a1, a2, a3)
uint32_t EventB(Cam& c, uint32_t car, uint32_t a1, uint32_t a2, uint32_t a3) {
    c.S(a1, 0);
    c.S(a3, kZero);
    c.S(a2, kZero);
    if (CarSlipState(c, car, a1, a2, a3) == 0) return 0;
    return Lt(c.L(a2), 0x41a00000u) ? 1 : 0;   // 20.0
}

// 0x0034a950(car, out) (tail of 0x003fd590)
uint32_t CarSteerEvent(Cam& c, uint32_t car, uint32_t out) {
    if (Lt(c.L(car + 1600), 0x41b1c71bu)) return 0;
    const uint32_t f20 = Mul(c.L(car + 1636), 0x3dd0fac7u);   // 0x003451b0 getter
    int32_t side;
    if (Lt(0x3f333333u, f20)) side = -1;
    else if (Lt(f20, 0xbf333333u)) side = 1;
    else return 0;
    const uint32_t entry = CarEntry(c, car);
    const uint32_t n = c.Lbu(entry + 1);
    uint32_t result = 0;
    for (uint32_t i = 0; i < n; ++i) {   // wheels whose state byte (car + 493 + 236 i) is 1 or 10
        const uint8_t w = c.Lbu(car + 493 + 236 * i);
        if (w != 1 && w != 10) continue;
        const uint8_t e = c.Lbu(entry + 28 + i);
        if ((side == -1 && e == 0) || (side == 1 && e == 1)) {
            result = 1;
            break;
        }
    }
    c.S(out, f20);
    return result;
}

uint32_t EventC(Cam& c, uint32_t car, uint32_t out) {   // 0x003fd590
    c.S(out, 0);
    return CarSteerEvent(c, car, out);
}

// 0x003fc320(view): event timers of a type-1 view. Scratch outputs (the original's stack) are host words here.
void ViewEvents(Cam& c, uint32_t s3, uint32_t scratch) {
    if (c.L(s3 + 8) != 1) return;
    const uint32_t car = c.L(c.L(s3 + 16) + 24);
    const uint32_t f21 = 0x40a00000u, f22 = 0x3e999999u, f23 = kZero, f20 = 0x40800000u;   // 5, 0.3, 0, 4
    const uint32_t sp0 = scratch, sp4 = scratch + 4, sp8 = scratch + 8, sp12 = scratch + 12;
    uint32_t v = EventA(c, car, sp4, sp0);
    EventTimer(c, s3, 0, v, f22, f23, 0x40400000u, f21, f21);
    v = EventB(c, car, sp4, sp8, sp12);
    EventTimer(c, s3, 1, v, 0x3e4ccccc, 0x40200000u, f20, 0x41400000u, f20);
    c.Sb(s3 + 158, c.Lbu(sp4));
    v = EventC(c, car, sp12);
    EventTimer(c, s3, 2, v, f22, f22, f20, f21, f21);
    const uint32_t f0 = c.L(sp12);
    c.S(s3 + 172, f0);
    c.Sb(s3 + 178, Lt(f23, f0) ? 1 : 0);
    uint32_t m = 0x42700000u;   // 60.0
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t x = c.L(s3 + 120 + 20 * i);
        if (Lt(x, m)) m = x;
    }
    c.S(s3 + 160, m);
    c.S(s3 + 140, m);
    c.S(s3 + 120, m);
}

void ViewSample(Cam& c, uint32_t s0, uint32_t sp) {   // 0x003fbc58 (frame sp - 16)
    const uint32_t f1 = c.L(s0 + 112);
    if (Lt(kZero, f1)) {
        const uint32_t f0 = Sub(f1, c.L(s0 + 116));
        c.S(s0 + 112, f0);
        if (Lt(f0, kZero)) c.S(s0 + 112, kZero);
    }
    const uint32_t type = c.L(s0 + 8);
    if (type == 0) Refuse("0x003fbc58: view type 0 (0x003fbda0 not ported)");
    if (type == 1) ViewSampleCar(c, s0);
    ViewEvents(c, s0, sp - 16 - 96);   // 0x003fc320's frame: its outputs live at sp + 0 .. + 12
    uint32_t v = c.L(s0 + 108);
    if (static_cast<int32_t>(v) < 0) {
        c.S(s0 + 108, 0);
        v = 1;
    } else {
        v += 1;
    }
    c.S(s0 + 108, v);
    if (!(static_cast<int32_t>(v) < 3)) c.S(s0 + 108, 2);
}

uint32_t ViewCourseDistance(const Cam& c, uint32_t view) {   // 0x003fc5f8
    return c.Ls(view + 108) < 2 ? c.L(view + 52) : c.L(view + 96);
}

namespace {
// RaceBGMPS2::vf03 0x0033d498 (float obj[+188 + 4 i]) / vf04 0x0033d4a8 (word obj[+316 + 4 i]) through the vtable
// at obj + 4 (entries +24 / +32); the default RaceBGMBase object 0x00621340: vf03 0x0038c030 = word 0x006a0110,
// vf04 0x0038c040 = 0.
uint32_t SoundVf(const Cam& c, uint32_t obj, uint32_t off, uint32_t i) {
    const VCall v = Virtual(c, obj, 4, off);
    if (off == 24 && v.fn == 0x0033d498u) return c.L(v.self + 188 + 4 * i);
    if (off == 32 && v.fn == 0x0033d4a8u) return c.L(v.self + 316 + 4 * i);
    if (off == 24 && v.fn == 0x0038c030u) return c.L(0x006a0110u);   // RaceBGMBase::vf03 (the race has no BGM)
    if (off == 32 && v.fn == 0x0038c040u) return 0;                   // RaceBGMBase::vf04
    Refuse("0x00400a18: sound object of an unknown class");
}
} // namespace

void SoundLevels(Cam& c, uint32_t p) {   // 0x00400a18
    c.S(p + 28, 0);
    c.S(p + 4, c.L(p + 4) + 1);
    uint32_t f21 = 0x42c80000u;   // 100.0
    const uint32_t x = c.L(p);
    const uint32_t holder = c.L(x + 132);   // 0x003c0c00
    const uint32_t obj = holder == 0 ? 0x00621340u : c.L(holder + 116);
    bool s5 = false;
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t f20 = SoundVf(c, obj, 24, i);
        c.S(p + 8 + 4 * i, f20);
        c.S(p + 16 + 4 * i, SoundVf(c, obj, 32, i));
        if (i == 0) {
            if (Lt(f20, f21)) f21 = f20;
            if (SoundVf(c, obj, 32, 0) != 0) s5 = true;
        }
    }
    const uint32_t f3 = 0x41000000u;   // 8.0
    if (Lt(f3, f21)) {
        const uint32_t f0 = Sub(c.L(p + 24), kSixtieth);
        c.S(p + 24, f0);
        if (Lt(f0, kZero)) {
            c.S(p + 24, f3);
            s5 = true;
        }
    } else {
        c.S(p + 24, f21);
    }
    if (s5) c.S(p + 28, 1);
}

// GCC 2.95 RTTI: a __tf function returns its class's type_info object (bss), building it on the first call:
//   si class:   if (!ti[0]) { base_tf(); 0x005bfb68(ti, name, base_ti) }   (+8 base, +0 name, +4 vtable 0x0068a258)
//   root class: if (!ti[0]) 0x005bfb88(ti, name)                       (+0 name, +4 vtable 0x0068a288)
// The constants are decoded from the function's instruction words (strict pattern; anything else refuses).
struct TfCode {
    uint32_t ti = 0, baseTf = 0, name = 0, baseTi = 0;
    bool root = false;
};
uint32_t Hi(uint32_t w) { return (w & 0xffffu) << 16; }
uint32_t Lo(uint32_t w) { return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(w & 0xffffu))); }
TfCode DecodeTf(const Cam& c, uint32_t tf) {
    uint32_t w[16];
    for (uint32_t i = 0; i < 16; ++i) w[i] = c.L(tf + 4 * i);
    TfCode t;
    if (w[0] != 0x27bdfff0u || (w[1] >> 16) != 0x3c02u || w[2] != 0xffb00000u || (w[3] >> 16) != 0x2450u || w[4] != 0x8e030000u)
        Refuse("dynamic_cast: unknown __tf code");
    t.ti = Hi(w[1]) + Lo(w[3]);
    if ((w[5] >> 16) == 0x1460u && w[6] == 0xffbf0008u && (w[7] >> 26) == 3u && w[8] == 0 && (w[9] >> 16) == 0x3c05u &&
        (w[10] >> 16) == 0x3c06u && (w[11] >> 16) == 0x24a5u && (w[12] >> 16) == 0x24c6u && w[13] == 0x0c16fedau &&
        w[14] == 0x0200202du && w[15] == 0x0200102du) {
        t.baseTf = (w[7] & 0x3ffffffu) << 2;
        t.name = Hi(w[9]) + Lo(w[11]);
        t.baseTi = Hi(w[10]) + Lo(w[12]);
        return t;
    }
    if (w[5] == 0x0200202du && (w[6] >> 16) == 0x1460u && w[7] == 0xffbf0008u && (w[8] >> 16) == 0x3c05u &&
        w[9] == 0x0c16fee2u && (w[10] >> 16) == 0x24a5u && w[11] == 0x0200102du) {
        t.root = true;
        t.name = Hi(w[8]) + Lo(w[10]);
        return t;
    }
    Refuse("dynamic_cast: unknown __tf code");
}
uint32_t TypeInfoOf(Cam& c, uint32_t tf, int depth = 0) {
    if (depth > 32) Refuse("dynamic_cast: __tf chain too deep");
    const TfCode t = DecodeTf(c, tf);
    if (c.L(t.ti) != 0) return t.ti;
    if (t.root) {
        c.S(t.ti, t.name);
        c.S(t.ti + 4, 0x0068a288u);
        return t.ti;
    }
    if (TypeInfoOf(c, t.baseTf, depth + 1) != t.baseTi) Refuse("dynamic_cast: __tf base mismatch");
    c.S(t.ti + 8, t.baseTi);
    c.S(t.ti, t.name);
    c.S(t.ti + 4, 0x0068a258u);
    return t.ti;
}
// 0x005bfb00: same type_info (pointer or strcmp 0x0057f238 of the names at +0).
bool SameType(const Cam& c, uint32_t a, uint32_t b) {
    if (a == b) return true;
    uint32_t p = c.L(a), q = c.L(b);
    for (;;) {
        const uint8_t x = c.Lbu(p++), y = c.Lbu(q++);
        if (x != y) return false;
        if (x == 0) return true;
    }
}
// 0x005c0fc8 -> 0x005bfc20 -> __si_type_info::vf03 0x005bff28 chain (boff 0, single inheritance only).
uint32_t DynamicCast(Cam& c, uint32_t wholeTf, uint32_t targetTf, uint32_t address, uint32_t subTf, uint32_t subptr) {
    uint32_t ti = TypeInfoOf(c, wholeTf);
    const uint32_t target = TypeInfoOf(c, targetTf), sub = TypeInfoOf(c, subTf);
    for (int depth = 0; depth < 64; ++depth) {
        const VCall v = Virtual(c, ti, 4, 24);
        if (v.fn != 0x005bff28u || v.self != ti) Refuse("dynamic_cast: not an __si_type_info chain");
        if (address == subptr && SameType(c, ti, sub)) Refuse("dynamic_cast: source type reached first");
        if (SameType(c, ti, target)) {
            if (subptr - address != 0) Refuse("dynamic_cast: offset sub-object");
            return address;
        }
        ti = c.L(ti + 8);
    }
    Refuse("dynamic_cast: chain too deep");
}

// 0x0046bdc0(cond +0xda50, i): course distance (+20) of point i of line 4 (pit lane), negative i from the end; 0
// without lines (game/course/line_set.h).
uint32_t PitPointDistance(const Cam& c, uint32_t cond, int32_t i) {
    const uint32_t set = cond + 0xda50u;
    if (c.Lh(set + 12) == 0) return 0;
    const gt4::game::GuestWords w = c.g().Words();
    const gt4::game::CourseLineDesc d = gt4::game::CourseLineDescribe(w, set, 4);
    return c.L(gt4::game::CourseLinePoint(d, i + (i < 0 ? static_cast<int32_t>(d.count) : 0)) + 20);
}
// 0x0035ae58(car): 1 when car[+0x56b] is 2..4 and the distance +0x5a8 (+ course length when below half of it) lies
// between pit-lane points 1 and -1.
uint32_t CarInPitLane(const Cam& c, uint32_t car) {
    if (static_cast<uint8_t>(c.Lbu(car + 1387) + 254) >= 3) return 0;
    const uint32_t cond = c.L(car + 4);
    const uint32_t len = ModelFloat20(c, c.L(cond + 0xcbd8u));   // 0x0034c230
    uint32_t d = c.L(car + 1448);
    if (Lt(d, Mul(len, kHalf))) d = Add(d, len);
    if (Lt(d, PitPointDistance(c, cond, 1))) return 0;
    if (Lt(PitPointDistance(c, cond, -1), d)) return 0;
    return 1;
}
// RacePS2Base::vf135 0x0033cb10(obj, index) -> 0x003d2788(obj + 13864, index): the crew of car `index` is working
// (0x003cbcb0 on the crew block P + 4: index < 6, motion id +0xb0 != -1, elapsed +0x98 >= 1.0) when 0x003cc7b0
// and P +0x2c.
bool RaceFlag9908(const Cam& c, uint32_t p);
uint32_t RaceVf135(const Cam& c, uint32_t obj, int32_t index) {
    const uint32_t p = obj + 13864;
    if (!RaceFlag9908(c, p) || c.L(p + 0x2c) == 0) return 0;
    if (static_cast<uint32_t>(index) >= 6) return 0;
    const uint32_t q = p + 4 + 4u * static_cast<uint32_t>(index);
    if (c.Ls(q + 0xb0) == -1) return 0;
    return Lt(c.L(q + 0x98), kOne) ? 0 : 1;
}

// 0x003cc7b0(p)
bool RaceFlag9908(const Cam& c, uint32_t p) {
    if (c.L(p + 0x9908u) == 0) return false;
    const uint32_t v = c.L(p);
    if (v == 0) return false;
    return c.L(v + 4) != 0;   // 0x003e7400
}
// RacePS2Base::vf137 0x0033cb50(obj, index) -> 0x003d28a0(obj + 13864, index)
uint32_t RaceVf137(const Cam& c, uint32_t obj, int32_t index) {
    const uint32_t p = obj + 13864;
    if (!RaceFlag9908(c, p)) return 0;
    if (c.L(p + 4u * static_cast<uint32_t>(index) + 0x9684u) != 5) return 0;
    // state 5: P +0x9290 + 4 index != 0 and the crew of that car no longer working (0x003d2788 = vf135) -> 1
    if (c.L(p + 4u * static_cast<uint32_t>(index) + 0x9290u) == 0) return 0;
    return RaceVf135(c, obj, index) != 0 ? 0 : 1;
}

// 0x003f7880(car, out = 0)
uint32_t CarStartClass(const Cam& c, uint32_t car) {
    if (c.Lh(car + 1456) > 0) return 0;
    if (c.Lbu(car + 1387) != 1) return 0;
    const uint32_t s1 = c.L(car + 4);
    uint32_t s0 = c.Lbu(s1 + 0xf818u + 110);
    if (s0 == 0) {
        // conductor vf06 (vtable +0x30): 0x00358248 returns 0 -> byte +0xf866 + car index; DynamicsConductorFreeRun
        // 0x003f5518 returns 1 (time trial) -> byte +0xf866
        const uint32_t vf = c.L(c.L(s1 + 0x10140u) + 0x30 + 4);
        if (vf == 0x00358248u) s0 = c.Lbu(s1 + 0xf866u + c.Lbu(car + 1348));
        else if (vf == 0x003f5518u) s0 = c.Lbu(s1 + 0xf866u);
        else Refuse("0x003f7880: conductor vf06 of an unknown class");
        if (s0 == 0) return 0;
    }
    const uint32_t len = ModelFloat20(c, c.L(s1 + 0xcbd8u));   // 0x0034c230(car[+4])
    const uint32_t d = Sub(len, c.L(car + 1448));
    const uint32_t lim = Mul(CvtSW(static_cast<int32_t>(s0 * 3)), 0x3e8e38e3u);
    return Lt(lim, d) ? 1 : 2;
}

uint32_t ViewRaceState(Cam& c, uint32_t race, uint32_t cond, uint32_t view, uint32_t fallback, uint32_t out) {   // 0x003fd620
    c.S(out, 0);
    const uint32_t a2 = c.L(view + 16);
    if (a2 == 0) return 0;
    const uint32_t v1 = c.L(race + 132);
    const uint32_t car = c.L(a2 + 24);
    if (v1 == 0) Refuse("0x003fd620: race object without the PS2 base (null)");
    const VCall tf = Virtual(c, v1, 100, 0);
    const uint32_t s0 = DynamicCast(c, tf.fn, 0x005f3ae0u, tf.self, 0x005f65f0u, v1);
    if (s0 == 0) Refuse("0x003fd620: dynamic_cast failed");
    const int32_t index = c.Lh(view + 12);
    if (CarInPitLane(c, car) != 0) {
        const VCall p = Virtual(c, s0, 100, 0x438);
        if (p.fn != 0x0033cb10u) Refuse("0x003fd620: vf +0x438 of an unknown class");
        if (RaceVf135(c, p.self, index) != 0) return 1;
    }
    const VCall a = Virtual(c, s0, 100, 1112);
    if (a.fn == 0x003bcaa8u) {
        const uint32_t p = a.self + 0x24e5c;
        if (index == 0 && c.L(p + 0x18) && c.L(p + 0x3c) && c.Ls(p + 0x24) >= 2) return 2;
    } else if (a.fn != 0x0033cc80u) Refuse("0x003fd620: vf +0x458 of an unknown class");
    const VCall b = Virtual(c, s0, 100, 1096);
    if (b.fn != 0x0033cb50u) Refuse("0x003fd620: vf +0x448 of an unknown class");
    if (RaceVf137(c, b.self, index) != 0) return 3;
    if (CarStartClass(c, car) == 1) return 4;
    // conductor vf +0x148 (DynamicsConductor 0x0034da58: s16 cond +0xf878 != 0), then the first entry i >= 1 of
    // the race's entry count (**(race + 0x60)) whose 0x0034c1c8(cond, i) == 1 -> *out = i, 5; else a3 (fallback)
    const VCall q = Virtual(c, cond, 0x10140, 0x148);
    if (q.fn != 0x0034da58u || q.self != cond) Refuse("0x003fd620: conductor vf +0x148 of an unknown class");
    if (c.Lh(cond + 0xf878u) == 0) return fallback;
    const int32_t n = static_cast<int32_t>(c.L(c.L(race + 0x60)));
    for (int32_t i = 1; i < n; ++i) {
        uint32_t v = c.L(c.L(cond) + 0xbc);   // 0x0034c1c8
        if (i < static_cast<int32_t>(c.L(cond + 0xf8a0u))) v += c.L(cond + 0xcbfcu + 4u * static_cast<uint32_t>(i));
        if (v == 1) {
            c.S(out, static_cast<uint32_t>(i));
            return 5;
        }
    }
    return fallback;
}

} // namespace gt4::game::camera
