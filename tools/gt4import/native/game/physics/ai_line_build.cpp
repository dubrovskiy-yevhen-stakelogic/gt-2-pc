#include "game/physics/ai_line_build.h"

#include <cstring>

#include "ee/fpu.h"
#include "game/course/runway.h"
#include "game/math/geom.h"
#include "game/math/libm.h"
#include "game/physics/ai_line.h"
#include "game/physics/car_input.h"
#include "game/physics/wheel_contact.h"

namespace gt4::game::physics {

namespace {

using namespace gt4::ee;

constexpr uint32_t kHalf = 0x3f000000u, kOne = 0x3f800000u, kPi = 0x40490fdau, kTwoPi = 0x40c90fdau;

uint32_t RunwayOf(const GuestRam& g, uint32_t course) { return g.U32(g.U32(course + 4) + 220); }   // 0x00396800

bool AttachRunway(const GuestRam& g, uint32_t course, course::Runway* r) {
    const uint32_t a = RunwayOf(g, course);
    return a < 0x02000000u && r->Attach(g.At(a), 0x02000000u - a);
}

// 0x0046a050: line pointer of `line` (0 when absent).
uint32_t LinePtr(const GuestRam& g, uint32_t lineSet, uint32_t line) {
    const uint32_t t = g.U32(lineSet + 8);
    return t ? g.U32(t + 4 * line) : 0;
}

bool IsAdln(const GuestRam& g, uint32_t block) { return g.U32(block) == 0x4e4c4441u; }   // 0x0046b230

} // namespace

uint32_t AiLineProbeHeight(const GuestRam& g, uint32_t course, uint32_t x, uint32_t z, uint32_t y, uint32_t* cell,
                           uint32_t* miss) {
    uint8_t rec[52] = {};
    const uint32_t nz = FpuNeg(z);
    std::memcpy(rec + 0, &x, 4);
    std::memcpy(rec + 4, &y, 4);
    std::memcpy(rec + 8, &nz, 4);
    std::memcpy(rec + 12, cell, 4);
    CourseDropRecord(g, course, rec);
    *miss = rec[48];
    if (rec[48]) return 0;
    std::memcpy(cell, rec + 12, 4);
    uint32_t h;
    std::memcpy(&h, rec + 16, 4);
    return h;
}

uint32_t CoursePointDistance(const GuestRam& g, uint32_t course, uint32_t point[4]) {
    course::Runway r;
    if (!AttachRunway(g, course, &r)) return 0;
    uint16_t state[2] = {static_cast<uint16_t>(point[3]), static_cast<uint16_t>(point[3] >> 16)};
    if (static_cast<int16_t>(state[1]) <= 0) {
        const uint32_t p[3] = {point[0], FpuAdd(point[1], 0x447a0000u, nullptr), point[2]};
        course::HitRecord hit;
        std::memset(hit.w, 0, sizeof hit.w);
        hit.w[11] = 0xffffffffu;
        if (!course::RaycastDown(r, &hit, p)) {
            point[3] = 0xffffffffu;
            return 0;
        }
        state[0] = static_cast<uint16_t>(hit.w[11]);
        state[1] = static_cast<uint16_t>(hit.w[11] >> 16);
        point[3] = (static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(state[1]))) << 16) | state[0];
    }
    const uint32_t p[3] = {point[0], point[1], point[2]};
    return course::CourseDistance(r, p, state);
}

bool AiLineSlopeProbe(const GuestRam& g, uint32_t course, uint32_t x, uint32_t z, uint32_t y, uint32_t yaw,
                      uint32_t cell, AiLineSlope* o) {
    uint8_t rec[52] = {};
    const uint32_t nz = FpuNeg(z);
    std::memcpy(rec + 0, &x, 4);
    std::memcpy(rec + 4, &y, 4);
    std::memcpy(rec + 8, &nz, 4);
    std::memcpy(rec + 12, &cell, 4);
    CourseDropRecord(g, course, rec);
    std::memcpy(&cell, rec + 12, 4);
    o->angle2 = 0;
    o->angle1 = 0;
    if (rec[48]) {
        o->height = 0;
        o->attr = 0;
        o->surface = 0;
        o->byte50 = 0;
        return false;
    }
    uint32_t hit;
    std::memcpy(&hit, rec + 16, 4);
    o->height = hit;
    o->attr = rec[51] & 1u;
    o->surface = PhysContactSurface(rec);
    o->byte50 = rec[50];
    const uint32_t s = FpuMul(LibmSin(yaw), kHalf, nullptr);
    const uint32_t c = FpuMul(LibmCos(yaw), kHalf, nullptr);
    uint32_t miss[4];
    const uint32_t h0 = AiLineProbeHeight(g, course, FpuSub(x, s, nullptr), FpuAdd(z, c, nullptr), y, &cell, &miss[0]);
    const uint32_t h1 = AiLineProbeHeight(g, course, FpuAdd(x, s, nullptr), FpuSub(z, c, nullptr), y, &cell, &miss[1]);
    const uint32_t h2 = AiLineProbeHeight(g, course, FpuSub(x, c, nullptr), FpuSub(z, s, nullptr), y, &cell, &miss[2]);
    const uint32_t h3 = AiLineProbeHeight(g, course, FpuAdd(x, c, nullptr), FpuAdd(z, s, nullptr), y, &cell, &miss[3]);
    if (miss[0] && miss[1]) return false;
    if (miss[2] && miss[3]) return false;
    uint32_t dy, dx;
    if (miss[0]) { dx = kHalf; dy = FpuSub(hit, h1, nullptr); }
    else if (!miss[1]) { dx = kOne; dy = FpuSub(h0, h1, nullptr); }
    else { dx = kHalf; dy = FpuSub(h0, hit, nullptr); }
    o->angle1 = LibmAtan2(dy, dx);
    if (miss[2]) { dx = kHalf; dy = FpuSub(hit, h3, nullptr); }
    else if (!miss[3]) { dx = kOne; dy = FpuSub(h2, h3, nullptr); }
    else { dx = kHalf; dy = FpuSub(h2, hit, nullptr); }
    o->angle2 = LibmAtan2(dy, dx);
    return true;
}

void AdlnRelocate(const GuestRam& g, uint32_t a) {
    if (g.U32(a + 4) != 0) return;
    const uint32_t table = a + g.U32(a + 24);
    g.SetU32(a + 4, a);
    g.SetU32(a + 24, table);
    uint32_t count = g.U32(a + 20);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = table + 4 * i;
        const uint32_t off = g.U32(e);
        if (!off) continue;
        const uint32_t line = g.U32(a + 4) + off;
        g.SetU32(e, line);
        const int32_t n = static_cast<int32_t>(g.U32(line));
        if (n == 0) g.SetU32(e, 0);
        else
            for (int32_t k = 0; k < n; ++k) {
                const uint32_t p = line + 64 + 64 * static_cast<uint32_t>(k);
                g.SetU32(p + 4, FpuNeg(g.U32(p + 4)));
                g.SetU32(p + 8, FpuNeg(g.U32(p + 8)));
                g.SetU32(p + 36, FpuAdd(g.U32(p + 36), kPi, nullptr));
            }
        count = g.U32(a + 20);
    }
}

bool AiLineBuildAccepts(const GuestRam& g, uint32_t, uint32_t course) {
    const uint32_t block = g.U32(course + 156);
    if (!block || block > 0x02000000u - 40) return false;
    if (IsAdln(g, block)) return true;
    // Legacy AD has eight offsets, changed into absolute pointers on its first use.
    const bool relocated = static_cast<int32_t>(g.U32(block)) < 0;
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t entry = g.U32(block + 8 + 4 * i);
        if (!entry) continue;
        const uint64_t line = relocated ? entry : uint64_t(block) + entry;
        if (line > 0x02000000u - 4) return false;
        const int32_t count = static_cast<int32_t>(g.U32(static_cast<uint32_t>(line)));
        // The common builder also writes the extended segment fields (+40..+52).
        if (count > 0 && line + 4 + uint64_t(count) * 40 + 16 > 0x02000000u) return false;
    }
    return true;
}

bool AiLineBuild(const GuestRam& g, uint32_t ls, uint32_t course, bool prepared) {
    if (!AiLineBuildAccepts(g, ls, course)) return false;
    g.SetU32(ls + 0, course);
    const uint32_t adln = g.U32(course + 156);
    // 0x0046a510(ls, adln)
    const uint32_t len = AiLineCourseLength(g, ls);
    if (IsAdln(g, adln)) {
        AdlnRelocate(g, adln);
        g.SetU32(ls + 4, g.U32(adln + 20));
        g.SetU32(ls + 8, g.U32(adln + 24));
    } else {
        // 0x0046bcb0: older license courses use fixed-point AD records.
        // A negative size marks already-relocated data; never convert it twice.
        if (static_cast<int32_t>(g.U32(adln)) >= 0) {
            g.SetU32(adln, 0u - g.U32(adln));
            for (uint32_t i = 0; i < 8; ++i) {
                const uint32_t slot = adln + 8 + 4 * i;
                const uint32_t offset = g.U32(slot);
                if (!offset) continue;
                const uint32_t line = adln + offset;
                const int32_t count = static_cast<int32_t>(g.U32(line));
                g.SetU32(slot, count ? line : 0);
                for (int32_t j = 0; j < count; ++j) {
                    const uint32_t p = line + 4 + 40 * static_cast<uint32_t>(j);
                    constexpr uint32_t scale = 0x39800000u;
                    g.SetU32(p + 24, FpuMul(FpuCvtSW(g.U32(p + 24)), scale, nullptr));
                    g.SetU32(p + 4, FpuMul(FpuNeg(FpuCvtSW(g.U32(p + 4))), scale, nullptr));
                    g.SetU32(p + 8, FpuMul(FpuNeg(FpuCvtSW(g.U32(p + 8))), scale, nullptr));
                    const uint32_t heading = FpuMul(FpuCvtSW(g.U32(p + 36)), kTwoPi, nullptr);
                    g.SetU32(p + 36, FpuAdd(FpuMul(heading, scale, nullptr), kPi, nullptr));
                }
            }
        }
        g.SetU32(ls + 4, g.U32(adln + 4));
        g.SetU32(ls + 8, adln + 8);
    }
    uint32_t cellCache = 0, missFlag = 0;   // the original's stack slots +36 / +40 (never read before written)
    for (uint32_t k = 0; k < 8; ++k) {
        const uint32_t line = g.U8(0x00624018u + k);
        uint32_t prevDist = 0;   // $f22
        bool wrapped = false;
        if (!LinePtr(g, ls, line)) continue;
        const AiLineDesc d = AiLineDescribe(g, ls, static_cast<int32_t>(line));
        bool pitWrap = false;
        uint32_t level = 0x447a0000u;   // $f21 = 1000
        uint32_t px = 0, pz = 0;        // $f23 / $f20
        const int32_t n = static_cast<int32_t>(d.count);
        for (int32_t i = 0; i < n; ++i) {
            const uint32_t p = AiLinePoint(d, i);
            if (prepared) {
                const uint32_t dist = g.U32(p + 20);
                if (i && FpuLe(dist, prevDist)) wrapped = true;
                prevDist = dist;
                continue;
            }
            uint32_t x = g.U32(p + 4), z = g.U32(p + 8);
            if (i > 0) {
                uint32_t dz = FpuSub(z, pz, nullptr), dx = FpuSub(x, px, nullptr);
                dz = FpuMul(dz, dz, nullptr);
                dx = FpuMul(dx, dx, nullptr);
                uint32_t t = FpuSqrt(FpuAdd(dx, dz, nullptr), nullptr);
                t = FpuAdd(FpuMul(t, 0x3dccccccu, nullptr), kOne, nullptr);
                const uint32_t probeY = FpuAdd(level, t, nullptr);
                uint32_t h = AiLineProbeHeight(g, course, x, z, probeY, &cellCache, &missFlag);
                if (missFlag) {
                    h = AiLineProbeHeight(g, course, x, z, FpuAdd(probeY, 0x42c80000u, nullptr), &cellCache, &missFlag);
                    if (missFlag) h = FpuAdd(level, 0x40400000u, nullptr);
                }
                level = FpuCvtSW(FpuCvtWS(h) + 2);
            }
            px = x;
            pz = z;
            const int32_t hint = g.S16(p + 16);
            if (g.U8(p) != 0) {
                if (line == 5) g.SetU8(p, 1);
                else g.SetU8(p, FpuLt(0, g.U32(p + 24)) ? 1 : 2);
            }
            if (line == 4 && i >= 3 && !(n - 4 < i)) {
                // snap to the nearest pit box within 5 m
                const uint32_t rw = RunwayOf(g, course);
                const uint32_t cnt = g.U16(rw + 82);
                int32_t best = -1;
                uint32_t bestD = 0x47c35000u;
                const uint32_t boxes = g.U32(rw + 144);
                for (uint32_t b = 0; b < cnt; ++b) {
                    const uint32_t e = boxes + 16 * b;
                    uint32_t ex = FpuSub(g.U32(e + 0), x, nullptr), ez = FpuSub(FpuNeg(g.U32(e + 8)), z, nullptr);
                    ex = FpuMul(ex, ex, nullptr);
                    ez = FpuMul(ez, ez, nullptr);
                    const uint32_t dist = FpuSqrt(FpuAdd(ex, ez, nullptr), nullptr);
                    if (FpuLt(0x40a00000u, dist)) continue;
                    if (FpuLt(dist, bestD) || best == -1) {
                        bestD = dist;
                        best = static_cast<int32_t>(b);
                    }
                }
                if (best != -1) {
                    const uint32_t e = boxes + 16 * static_cast<uint32_t>(best);
                    x = g.U32(e + 0);
                    g.SetU32(p + 4, x);
                    z = FpuNeg(g.U32(e + 8));
                    g.SetU32(p + 8, z);
                    g.SetU32(p + 36, GeoWrapRadians(FpuAdd(g.U32(e + 12), kPi, nullptr)));
                }
            }
            uint32_t pt[4] = {x, level, FpuNeg(z), static_cast<uint32_t>(hint)};
            const uint32_t dist0 = CoursePointDistance(g, course, pt);
            g.SetU32(p + 20, dist0);
            g.SetU32(p + 12, 0);
            g.SetU32(p + 28, 0);
            g.SetU32(p + 32, 0);
            g.SetU8(p + 18, 0);
            g.SetU8(p + 19, 0);
            if (line != 5) {
                AiLineSlope s;
                const bool ok = AiLineSlopeProbe(g, course, g.U32(p + 4), g.U32(p + 8), level, g.U32(p + 36),
                                                 static_cast<uint32_t>(hint), &s);
                missFlag = s.surface;   // the original's out-pointers are its probe slots +40 / +36
                cellCache = s.byte50;
                if (ok) {
                    level = s.height;
                    g.SetU32(p + 12, s.height);
                    g.SetU32(p + 28, s.angle1);
                    g.SetU32(p + 32, s.angle2);
                    g.SetU8(p + 18, static_cast<uint8_t>(s.surface));
                    g.SetU8(p + 19, static_cast<uint8_t>(s.byte50));
                }
            }
            uint32_t dist = g.U32(p + 20);
            if (line == 4) {
                if (FpuLt(dist, FpuMul(len, kHalf, nullptr))) pitWrap = true;
                if (pitWrap) {
                    dist = FpuAdd(dist, len, nullptr);
                    g.SetU32(p + 20, dist);
                }
            }
            if (FpuLe(dist, prevDist)) wrapped = true;
            prevDist = dist;
        }
        // arc lengths and height steps
        for (int32_t i = 0; i < n; ++i) {
            const uint32_t p = AiLinePoint(d, i);
            const uint32_t q = AiLinePoint(d, i < n - 1 ? i + 1 : 0);
            g.SetU8(p + 40, 0);
            g.SetU8(p + 41, 0);
            g.SetU8(p + 42, 0);
            g.SetU8(p + 43, 0);
            uint32_t dx = FpuSub(g.U32(q + 4), g.U32(p + 4), nullptr);
            const uint32_t arc = g.U8(p);
            uint32_t dz = FpuSub(g.U32(q + 8), g.U32(p + 8), nullptr);
            dx = FpuMul(dx, dx, nullptr);
            dz = FpuMul(dz, dz, nullptr);
            g.SetU32(p + 44, FpuSqrt(FpuAdd(dx, dz, nullptr), nullptr));
            if (arc == 1 || arc == 2) {
                uint32_t r = g.U32(p + 24);
                if (FpuLt(r, 0)) r = FpuNeg(r);
                uint32_t h2 = g.U32(q + 36), h1 = g.U32(p + 36);
                if (arc == 1) {
                    if (FpuLt(h2, h1)) h1 = FpuSub(h1, kTwoPi, nullptr);
                } else {
                    if (FpuLt(h1, h2)) h2 = FpuSub(h2, kTwoPi, nullptr);
                }
                uint32_t a = FpuSub(h2, h1, nullptr);
                if (FpuLt(a, 0)) a = FpuNeg(a);
                g.SetU32(p + 44, FpuMul(r, a, nullptr));
            }
            const uint32_t step = FpuSub(g.U32(q + 12), g.U32(p + 12), nullptr);
            const uint32_t arcLen = g.U32(p + 44);
            g.SetU32(p + 48, step);
            if (FpuLt(0, arcLen)) g.SetU32(p + 52, LibmAtan2(step, arcLen));
        }
        // gradient drops of more than one degree
        for (int32_t i = 0; i < n; ++i) {
            const uint32_t p = AiLinePoint(d, i);
            const uint32_t q = AiLinePoint(d, i > 0 ? i - 1 : n - 1);
            if (FpuLt(FpuSub(g.U32(p + 52), g.U32(q + 52), nullptr), 0xbc8efa34u)) g.SetU8(p + 40, 1);
        }
        if (wrapped && (line == 1 || line == 2 || line == 7)) g.SetU32(g.U32(ls + 8) + 4 * line, 0);
    }
    (void)cellCache;
    (void)missFlag;
    // 0x0046b0a8 tail: line pair flag
    g.SetU16(ls + 12, 1);
    if (!LinePtr(g, ls, 3) || !LinePtr(g, ls, 4)) g.SetU16(ls + 12, 0);
    return true;
}

} // namespace gt4::game::physics
