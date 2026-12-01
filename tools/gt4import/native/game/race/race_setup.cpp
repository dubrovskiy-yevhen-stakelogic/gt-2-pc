#include "game/race/race_setup.h"

#include <cstring>

#include "ee/fpu.h"
#include "game/physics/ai_line.h"
#include "game/physics/contact.h"
#include "game/physics/dynamics_step.h"
#include "game/physics/wheel_ground.h"
#include "game/specdb_guest/specdb_guest.h"

namespace gt4::game::setup {

namespace {

using namespace gt4::ee;
namespace sg = gt4::game::specdb_guest;
using gt4::game::physics::CondVirtualIs;

constexpr uint32_t kStorage = 0x006235a8u;   // SpecDB storage object

uint32_t Entry(uint32_t cond, uint32_t i) { return cond + 0x6698u + 0x10a0u * i; }   // 0x0034c190
int32_t S32(const GuestRam& g, uint32_t a) { return static_cast<int32_t>(g.U32(a)); }
uint32_t CourseOf(const GuestRam& g, uint32_t cond) { return g.U32(cond + 0xcbd8u); }
uint32_t RunwayOf(const GuestRam& g, uint32_t course) { return g.U32(g.U32(course + 4) + 220); }   // 0x00396800

// row lookups of a 64-bit key {table << 32 | id} into a host buffer; false when absent
bool KeyRow(const GuestRam& g, uint64_t key, uint8_t* out) {
    return sg::SpecLookupHost(g, kStorage, static_cast<uint32_t>(key),
                              static_cast<int32_t>(static_cast<int64_t>(key) >> 32), out) != 0;
}
bool KeyRowPresent(const GuestRam& g, uint64_t key) {
    const uint32_t t = sg::SpecTable(g, kStorage, static_cast<int32_t>(static_cast<int64_t>(key) >> 32));
    return t && sg::SpecLockFree(g, t) && sg::SpecFind(g, t, static_cast<uint32_t>(key)) >= 0;
}
uint64_t Key(const GuestRam& g, uint32_t a) { return g.U32(a) | (static_cast<uint64_t>(g.U32(a + 4)) << 32); }

// course start distance (vf38 0x0034c318 -> 0x00395528) and length (0x0034c230 -> 0x00395400)
uint32_t StartDistance(const GuestRam& g, uint32_t cond) {
    const uint32_t course = CourseOf(g, cond), rw = RunwayOf(g, course);
    const int32_t layout = S32(g, course + 176);
    if (layout < 0) return g.U32(rw + 24);
    return g.U32(g.U32(rw + 156) + 32u * static_cast<uint32_t>(layout));
}
uint32_t CourseLength(const GuestRam& g, uint32_t cond) { return g.U32(RunwayOf(g, CourseOf(g, cond)) + 20); }

// 0x0034c338: 1 <= start && start <= length - 1
bool StartInside(const GuestRam& g, uint32_t cond) {
    const uint32_t one = 0x3f800000u;
    if (FpuLt(StartDistance(g, cond), one)) return false;
    const uint32_t d = StartDistance(g, cond);
    return !FpuLt(FpuSub(CourseLength(g, cond), one, nullptr), d);
}

uint32_t GridEntry(const GuestRam& g, uint32_t course, uint32_t i) {
    const uint32_t rw = RunwayOf(g, course);
    const int32_t layout = S32(g, course + 176);
    if (layout < 0) return g.U32(rw + 92) + 16 * i;
    return g.U32(g.U32(rw + 156) + 32u * static_cast<uint32_t>(layout) + 24) + 16 * i;
}

// 0x00468bc8(a u8, b s8, x unsigned): a / 100 + b / 100 * (x / 1000)
uint32_t SkillCurve(uint32_t a, int32_t b, uint32_t x) {
    const uint32_t c100 = 0x42c80000u;
    const uint32_t fa = FpuDiv(FpuCvtSW(a), c100, nullptr);
    const uint32_t fb = FpuDiv(FpuCvtSW(static_cast<uint32_t>(b)), c100, nullptr);
    uint32_t fx;
    if (static_cast<int32_t>(x) < 0) {
        fx = FpuCvtSW((x & 1u) | (x >> 1));
        fx = FpuAdd(fx, fx, nullptr);
    } else {
        fx = FpuCvtSW(x);
    }
    return FpuAdd(fa, FpuMul(fb, FpuDiv(fx, 0x447a0000u, nullptr), nullptr), nullptr);
}

// 0x00468418(level float): trunc(clamp01((v - 0.35) / 0.55) * 8), at most 7
int32_t SkillLevel(uint32_t v) {
    uint32_t t = FpuDiv(FpuSub(v, 0x3eb33333u, nullptr), 0x3f0cccccu, nullptr);
    if (FpuLt(t, 0)) t = 0;
    else if (FpuLt(0x3f800000u, t)) t = 0x3f800000u;
    const int32_t k = static_cast<int32_t>(FpuCvtWS(FpuMul(t, 0x41000000u, nullptr)));
    return k < 8 ? k : 7;
}

struct SkillSums { uint32_t s1 = 0, s4 = 0, s5 = 0, s6 = 0, s7 = 0, s8 = 0; };
SkillSums Skill(const GuestRam& g, uint32_t car, int32_t level) {
    const int32_t lo = level >= 5 ? level - 4 : 0, hi = level < 3 ? level + 5 : 8;   // 0x00467be8
    SkillSums s;
    for (int32_t t = lo; t < hi; ++t) {
        const uint32_t a = car + 140 + 2 * static_cast<uint32_t>(t);
        const uint32_t w = g.U8(0x00623e40u + static_cast<uint32_t>(t));
        const uint32_t v0 = g.U16(a), v1 = g.U16(a + 16), v2 = g.U16(a + 32);
        s.s6 += (v0 < 1025 ? v0 : 1024) * w;
        s.s4 += (v1 < 1025 ? v1 : 1024) * w;
        s.s5 += (v2 < 257 ? v2 : 256) * w;
        s.s8 += w << 8;
        s.s7 += w << 10;
        s.s1 += w << 10;
    }
    return s;
}

bool SkillCar(const GuestRam& g, uint32_t cond, uint32_t i) {
    const uint32_t car = Entry(cond, i), p = car + 260;
    return g.U8(p + 1126) < 2 && g.U8(p + 1089) == 0;
}

} // namespace

bool SetupDriveFlagsAccepts(const GuestRam& g, uint32_t cond) {
    const uint32_t id = g.U32(g.U32(cond) + 120);
    const uint32_t t = sg::SpecTable(g, kStorage, 34);
    return t && sg::SpecLockFree(g, t) && sg::SpecFind(g, t, id) >= 0;
}

void SetupDriveFlags(const GuestRam& g, uint32_t cond) {
    const uint32_t race = g.U32(cond);
    const uint32_t id = g.U32(race + 120);
    uint8_t row[512] = {};
    sg::SpecLookupHost(g, kStorage, id, 34, row);   // 0x00447f48 (24 bytes kept)
    g.SetU8(cond + 0xcbdd, row[16]);
    g.SetU8(cond + 0xcbe0, row[20] != 0 ? 1 : 0);
    g.SetU8(cond + 0xcbdf, row[19]);
    g.SetU8(cond + 0xcbde, row[18]);
    g.SetU8(cond + 0xcbe1, row[19] >= 2 ? 1 : 0);
    // 0x00447f08: the code string of the row (string table 0x00623788), default 0x006a6fa8
    uint8_t row2[512] = {};
    uint32_t str = 0x006a6fa8u;
    if (sg::SpecLookupHost(g, kStorage, id, 34, row2)) {
        uint32_t idx;
        std::memcpy(&idx, row2 + 8, 4);
        const uint32_t tab = g.U32(g.U32(0x00623788u));
        const uint32_t n = g.U32(tab + 4);
        str = 0;
        if (idx < n) str = tab + 16 + n * 4 + g.U32(tab + 16 + idx * 4) + 2;   // 0x00449cd8
    }
    for (uint32_t k = 0; k < 8; ++k) g.SetU8(cond + 0xcbe6 + k, 0);
    for (uint32_t k = 0; k < 8; ++k) {
        uint32_t c = g.U8(str + k);
        if (!c) break;
        const uint32_t d = (c + 208) & 0xffu;
        if (k == 0 || k == 3) {
            if (d < 10) c = d;
        } else if (k < 3) {
            if (d < 10) c = d;
            else if (((c + 159) & 0xffu) < 6) c = (c + 169) & 0xffu;
            else if (((c + 191) & 0xffu) < 6) c = (c + 201) & 0xffu;
        }
        g.SetU8(cond + 0xcbe6 + k, static_cast<uint8_t>(c));
    }
}

uint32_t CondDriveKind(const GuestRam& g, uint32_t cond) {
    const uint32_t v = g.U8(cond + 0xcbdd);
    return v == 255 ? 0 : v;
}

uint32_t DriveTable(const GuestRam& g, uint32_t cond, uint32_t kind, uint32_t slot) {
    if (!(slot < 4)) slot = 0;
    const uint32_t t = g.U32(CourseOf(g, cond) + 160 + 4 * slot);
    if (t) return t;
    const uint32_t k = (kind == 2 || kind == 3) ? 1u : 0u;
    return 0x00623dc0u + 64 * k;
}

uint32_t ClearLine5Flags(const GuestRam& g, uint32_t ls) {
    const uint32_t tab = g.U32(ls + 8);
    if (!tab || !g.U32(tab + 20)) return 0;   // 0x0046a050(ls, 5)
    const physics::AiLineDesc d = physics::AiLineDescribe(g, ls, 5);
    for (int32_t i = 0; i < static_cast<int32_t>(g.U32(g.U32(tab + 20))); ++i) {
        const uint32_t p = physics::AiLinePoint(d, i);
        for (uint32_t k = 0; k < 8; ++k) g.SetU8(p + 56 + k, 0);
    }
    return 1;
}

void CourseLayoutFlags(const GuestRam& g, uint32_t cond) {
    const uint32_t rw = RunwayOf(g, CourseOf(g, cond));
    const bool alt = (g.U32(rw + 152) & 2u) != 0;
    uint32_t f = 0;
    static const uint32_t kBits[15] = {3, 0x10, 0x20, 0x20, 0x20, 8, 4, 3, 3, 3, 0x40, 0x81, 3, 0x200, 0x400};
    for (uint32_t i = 0; i < 24; ++i) {
        if (!((g.U32(rw + 148) >> i) & 1u) || !(i < 15)) continue;
        f |= kBits[i];
        if (kBits[i] == 3 && alt) f |= 4;
    }
    g.SetU32(cond + 0xcbf0, f);
}

void ResetStartGlobals(const GuestRam& g) {
    for (uint32_t k = 0; k < 288; ++k) g.SetU8(0x008456c0u + k, 0);
    for (uint32_t k = 0; k < 288; ++k) g.SetU8(0x008457f8u + k, 0);
    for (uint32_t t = 0; t < 6; ++t) {
        g.SetU32(0x008456c0u + 48 * t, 0xffffffffu);
        g.SetU32(0x008457e0u + 4 * t, 0xffffffffu);
        g.SetU32(0x008457f8u + 48 * t, 0xffffffffu);
        g.SetU32(0x00845918u + 4 * t, 0xffffffffu);
        g.SetU8(0x00845930u + t, 1);
        g.SetU8(0x00845938u + t, 0);
    }
    for (uint32_t t = 0; t < 6; ++t) {   // 0x003eff28
        const uint32_t a = g.U8(0x00622010u + t), b = g.U8(0x00622018u + t);
        g.SetU32(0x00845958u + 4 * t, FpuCvtSW(b));
        g.SetU32(0x00845940u + 4 * t, FpuCvtSW(a * 10));
    }
    for (uint32_t t = 0; t < 6; ++t)
        for (uint32_t k = 0; k < 3; ++k) {
            g.SetU32(0x00845970u + 12 * t + 4 * k, 0);
            g.SetU32(0x008459b8u + 12 * t + 4 * k, 0);
        }
}

void CarEntryInit(const GuestRam& g, uint32_t car, uint32_t cond, uint32_t race, uint32_t phys) {
    for (uint32_t k = 0; k < 0x10a0; ++k) g.SetU8(car + k, 0);
    for (uint32_t k = 0; k < 0x1100; ++k) g.SetU8(phys + k, 0);
    g.SetU32(car + 4, cond);
    g.SetU32(car + 0, race);
    g.SetU32(car + 16, phys);
    const uint32_t drv = car + 20;   // 0x00463930
    g.SetU32(drv + 232, car);
    g.SetU32(drv + 236, cond + 0xda50u);
    g.SetU32(drv + 228, cond);
}

bool CondEntrySlotAccepts(const GuestRam& g, uint32_t cond) {
    if (CondVirtualIs(g, cond, 0xe8, 0x003f5638u) || CondVirtualIs(g, cond, 0xe8, 0x003f6050u)) return true;
    return CondVirtualIs(g, cond, 0xe8, 0x00347838u) && physics::ShellQueryAccepts(g, g.U32(cond));
}

void CondEntrySlot(const GuestRam& g, uint32_t cond, uint32_t i, uint32_t outA, uint32_t outB, uint32_t outKind,
                   uint32_t outC) {
    const uint32_t race = g.U32(cond);
    const uint32_t info = g.U32(g.U32(g.U32(race + 96) + 8) + 4 * i);
    if (CondVirtualIs(g, cond, 0xe8, 0x003f5638u) || CondVirtualIs(g, cond, 0xe8, 0x003f6050u)) {
        // DynamicsConductorFreeRun::vf29 0x003f5638 = 0x0034cf30, then a nonzero outC becomes 2. 0x0034cf30: outA = 0,
        // outB = info +0x3448; controller (info +0x343c) +0x1cc == 0 -> kind 2; else organisation +0xe0 with
        // controller +0x1d0 -> 2; else 0, 1 when 0x003f1760 (race mode 1 / 3), 2 when the setup mode is 4;
        // outC = 1 for entry 1 (the ghost), else 0.
        g.SetU32(outA, 0);
        g.SetU32(outB, g.U32(info + 13384));
        const uint32_t ctl = g.U32(info + 13372);
        uint32_t kind = 2;
        if (g.U32(ctl + 460) != 0 && !(g.U32(race + 0xe0) != 0 && g.U32(ctl + 464) != 0)) {
            const uint32_t m = g.U32(g.U32(race + 132) + 3272);   // 0x003f1760
            kind = (m == 1 || m == 3) ? 1u : g.U8(cond + 0xcbdc) == 4 ? 2u : 0u;
        }
        g.SetU32(outKind, kind);
        g.SetU32(outC, i == 1 ? (CondVirtualIs(g, cond, 0xe8, 0x003f6050u) ? 1u : 2u) : 0u);
        return;
    }
    if (g.U32(g.U32(info + 13372) + 460) != 0) {
        g.SetU32(outKind, 0);
        if (g.U8(cond + 0xcbdc) == 4) g.SetU32(outKind, 2);
        else {
            const uint32_t m = g.U32(g.U32(race + 132) + 3272);   // 0x003f1760
            if (m == 1 || m == 3) g.SetU32(outKind, 1);
        }
    } else {
        g.SetU32(outKind, 2);   // 0x003c0e78 (shell query) answers 0 in the accepted states
    }
    const uint32_t kind = g.U32(outKind);
    g.SetU32(outA, 0);
    g.SetU32(outB, kind < 2 ? g.U32(info + 13384) : 0);
    g.SetU32(outC, 0);
}

int32_t CondStartOffset(const GuestRam& g, uint32_t cond) {
    if (static_cast<int8_t>(g.U8(cond + 0xcbe2)) == -1) return 0;
    if (!StartInside(g, cond)) return 0;
    return static_cast<int32_t>(FpuCvtWS(StartDistance(g, cond)));
}

// 0x0034d288(cond, i, outKind, outLap, outCount): drive-table start (0x00466b90(cond, 0x0034c968(cond), 0) bytes
// 25 / 26): lap = -10 * b25, count = 5 * b26; when lap < 0 and count > 0: kind 3, true.
bool DriveTableStart(const GuestRam& g, uint32_t cond, uint32_t outKind, uint32_t outLap, uint32_t outCount) {
    const uint32_t v = DriveTable(g, cond, CondDriveKind(g, cond), 0);
    const int32_t lap = -10 * static_cast<int32_t>(g.U8(v + 25)), count = 5 * static_cast<int32_t>(g.U8(v + 26));
    if (lap >= 0 || count <= 0) return false;
    g.SetU32(outKind, 3);
    g.SetU32(outLap, static_cast<uint32_t>(lap));
    g.SetU32(outCount, static_cast<uint32_t>(count));
    return true;
}

bool CondStartSlotAccepts(const GuestRam& g, uint32_t cond) {
    if (CondVirtualIs(g, cond, 0xf0, 0x003f6278u))
        return CondVirtualIs(g, cond, 0x118, 0x003f6070u) && CondVirtualIs(g, cond, 0x120, 0x003f6080u) &&
               CondVirtualIs(g, cond, 0x130, 0x0034c318u);
    // DynamicsConductorFreeRun::vf30 0x003f5670: 0x0034d288, else vf31 0x0034d328 (0x0034d168 and the AI line
    // distance 0x0046ab80: not ported, refused)
    if (CondVirtualIs(g, cond, 0xf0, 0x003f5670u)) {
        const uint32_t v = DriveTable(g, cond, CondDriveKind(g, cond), 0);
        return g.U8(v + 25) != 0 && g.U8(v + 26) != 0;
    }
    return CondVirtualIs(g, cond, 0xf0, 0x00347618u) && CondVirtualIs(g, cond, 0x118, 0x0034d030u) &&
           CondVirtualIs(g, cond, 0x120, 0x0034d048u) && CondVirtualIs(g, cond, 0x130, 0x0034c318u);
}

void CondStartSlot(const GuestRam& g, uint32_t cond, uint32_t i, uint32_t outKind, uint32_t outLap, uint32_t outCount) {
    if (CondVirtualIs(g, cond, 0xf0, 0x003f6278u)) {
        // 0x003f6278 -> 0x0034d168, then 0x0034d070: license vf35/vf36 ignore entry index.
        const int32_t distance = g.S16(cond + 0xf86c), count = g.U8(cond + 0xf866);
        if (distance != 0) {
            g.SetU32(outKind, distance < 0 && count > 0 ? 2u : 1u);
            g.SetU32(outLap, static_cast<uint32_t>(distance) + static_cast<uint32_t>(CondStartOffset(g, cond)));
        }
        if (count > 0) g.SetU32(outCount, static_cast<uint32_t>(count));
        return;
    }
    if (CondVirtualIs(g, cond, 0xf0, 0x003f5670u)) {   // FreeRun: the drive-table start (accepted above)
        DriveTableStart(g, cond, outKind, outLap, outCount);
        return;
    }
    const auto vf35 = [&] { return static_cast<int32_t>(g.S16(cond + 0xf86cu + 2 * i)); };
    const auto vf36 = [&] {
        uint32_t v = g.U8(cond + 0xf866u + i);
        if (!v) v = g.U8(cond + 0xf866u);
        return static_cast<int32_t>(v);
    };
    const int32_t a = vf35(), b = vf36();
    if (a != 0 && b > 0) {
        g.SetU32(outKind, a > 0 ? 1u : 2u);
        g.SetU32(outLap, static_cast<uint32_t>(a));
        g.SetU32(outLap, g.U32(outLap) + static_cast<uint32_t>(CondStartOffset(g, cond)));
        g.SetU32(outCount, static_cast<uint32_t>(b));
        return;
    }
    const int32_t a2 = vf35();   // 0x0034d070
    if (a2 != 0) {
        g.SetU32(outKind, 1);
        g.SetU32(outLap, static_cast<uint32_t>(a2));
        g.SetU32(outLap, g.U32(outLap) + static_cast<uint32_t>(CondStartOffset(g, cond)));
    }
    const int32_t b2 = vf36();   // 0x0034d0f8
    if (b2 > 0) {
        g.SetU32(outCount, static_cast<uint32_t>(b2));
        return;
    }
    if (g.U32(outLap) != 0) return;
    const int32_t base = g.S16(cond + 0xf884u);
    const uint32_t cnt = g.U8(cond + 0xf886u), step = g.U8(cond + 0xf887u);
    if (base >= 0 || static_cast<int32_t>(cnt) <= 0) return;
    const uint32_t race = g.U32(cond);
    const uint32_t info = g.U32(g.U32(g.U32(race + 96) + 8) + 4 * i);
    const uint32_t k = g.U32(cond + 0xf8a0u) - g.U32(info + 13380) - 1;
    const int32_t lap = static_cast<int32_t>(k * step) + base;
    g.SetU32(outKind, lap >= 0 ? 1u : 2u);
    g.SetU32(outLap, static_cast<uint32_t>(lap));
    g.SetU32(outCount, cnt);
}

uint32_t CourseGridSlot(const GuestRam& g, uint32_t course, uint32_t i) { return GridEntry(g, course, i); }

uint32_t CourseGridYaw(const GuestRam& g, uint32_t course, uint32_t i) {
    return FpuAdd(g.U32(GridEntry(g, course, i) + 12), 0x40490fdau, nullptr);
}

void CarTyreSettle(const GuestRam& g, uint32_t car) {
    const uint32_t spec = g.U32(car + 16);
    const uint32_t tyre = g.U8(spec + 4214);
    if (!tyre) return;
    uint8_t* c = g.At(car);
    const WheelGroundGlobals gl{g.At(0x00620cb0u), g.At(0x00620288u), g.At(0x00622268u + 32u * tyre)};
    uint32_t sum = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t term = PhysTyreTerm(c, i, gl);
        const uint32_t w = car + 356 + 236 * i;
        g.SetU32(w + 148, FpuSub(g.U32(w + 148), term, nullptr));
        const uint32_t k = g.U32(spec + 32 + 4 * (1 - (i >> 1)));
        sum = FpuSub(sum, FpuMul(term, k, nullptr), nullptr);
    }
    g.SetU32(car + 268, FpuAdd(g.U32(car + 268), FpuMul(sum, 0x3f000000u, nullptr), nullptr));
    const uint8_t* entry = g.At(0x00620478u + 84u * g.U8(spec + 0x30));
    PhysWheelMountOffsets(c, g.At(spec), entry);
}

bool SpecRowPresent(const GuestRam& g, uint32_t info) {
    const uint64_t key = Key(g, info + 72);
    return key == ~0ull || KeyRowPresent(g, key);
}

uint32_t SpecByte34(const GuestRam& g, uint32_t info) {
    const uint64_t key = Key(g, info + 72);
    if (key == ~0ull) return 0xffffffffu;
    uint8_t row[512] = {};
    KeyRow(g, key, row);
    return row[34];
}

void CarSpecColumns(const GuestRam& g, uint32_t info, uint32_t dst) {
    uint8_t row[512] = {};
    KeyRow(g, Key(g, info + 72), row);
    const uint32_t d = dst + 1760;
    g.SetU32(d + 0, row[44]);
    g.SetU32(d + 4, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(row[42]))));
    g.SetU32(d + 8, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(row[43]))));
    g.SetU32(d + 12, row[36]);
}

void CarClearTimers(const GuestRam& g, uint32_t car) {
    g.SetU32(car + 1968, 0);
    g.SetU32(car + 1748, 0);
}

bool AiSkillAllAccepts(const GuestRam& g, uint32_t cond) {
    if (!g.U8(0x00623e48u)) return true;
    const uint32_t race = g.U32(cond);
    for (uint32_t i = 0; i < g.U32(cond + 0xf8a0u); ++i) {
        if (!SkillCar(g, cond, i)) continue;
        const uint32_t car = Entry(cond, i);
        // the skill reads the table copied from the race object just before
        const int32_t level = SkillLevel(g.U32(g.U32(car + 16) + 4064));
        const int32_t lo = level >= 5 ? level - 4 : 0, hi = level < 3 ? level + 5 : 8;
        uint32_t sum = 0;
        for (int32_t t = lo; t < hi; ++t) sum += g.U8(0x00623e40u + static_cast<uint32_t>(t));
        (void)race;
        if (sum == 0) return false;
    }
    return true;
}

void AiSkillAll(const GuestRam& g, uint32_t cond) {
    const uint32_t race = g.U32(cond);
    for (uint32_t i = 0; i < g.U32(cond + 0xf8a0u); ++i) {
        if (!SkillCar(g, cond, i)) continue;
        const uint32_t car = Entry(cond, i);
        for (uint32_t k = 0; k < 64; ++k) g.SetU8(car + 140 + k, g.U8(race + 32 + k));
        // 0x00468c50(car)
        if (!g.U8(0x00623e48u)) continue;
        const int32_t level = SkillLevel(g.U32(g.U32(car + 16) + 4064));
        const SkillSums s = Skill(g, car, level);
        const int32_t half = (level + static_cast<int32_t>(static_cast<uint32_t>(level) >> 31)) >> 1;
        uint32_t s2 = 255, s3 = 255;
        if (g.U8(g.U32(car + 4) + 0xcbe7u) != 0) {   // 0x00468a40 = 1
            const uint32_t a = car + 140 + 2 * static_cast<uint32_t>(half);
            s2 = g.U16(a + 48) >> 8;
            s3 = g.U16(a + 56) >> 8;
        }
        uint32_t s6 = (s.s6 * 700) / s.s1;
        if (!(s6 < 701)) s6 = 700;
        uint32_t t2 = (300 * s2) / 255;
        if (!(t2 < 301)) t2 = 300;
        uint32_t t3 = (300 * s3) / 255;
        if (!(t3 < 301)) t3 = 300;
        uint32_t s4 = (s.s4 * 700) / s.s7;
        if (!(s4 < 701)) s4 = 700;
        uint32_t s5 = (s.s5 * 700) / s.s8;
        if (!(s5 < 701)) s5 = 700;
        const uint32_t tab = 0x00623e48u, drv = car + 20;
        g.SetU32(drv + 184, SkillCurve(g.U8(tab + 2), static_cast<int8_t>(g.U8(tab + 3)), s6 + t2));
        g.SetU32(drv + 188, SkillCurve(g.U8(tab + 4), static_cast<int8_t>(g.U8(tab + 5)), s4 + t2));
        g.SetU32(drv + 192, SkillCurve(g.U8(tab + 6), static_cast<int8_t>(g.U8(tab + 7)), s5 + t3));
    }
}

} // namespace gt4::game::setup
