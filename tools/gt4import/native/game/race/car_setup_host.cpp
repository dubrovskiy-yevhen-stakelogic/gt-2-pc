#include "game/race/car_setup_host.h"

#include <cstdio>
#include <cstring>

#include "ee/fpu.h"
#include "game/course/progress.h"
#include "game/math/libm.h"
#include "game/physics/ai_driver.h"
#include "game/physics/ai_line.h"
#include "game/physics/ai_line_build.h"
#include "game/physics/car_pairs.h"
#include "game/physics/dynamics_step.h"
#include "game/physics/player_input.h"
#include "game/race/race_setup.h"

namespace gt4::game::setup {

namespace {

using namespace gt4::ee;
namespace phys = gt4::game::physics;
namespace cp = gt4::game::carparams;

constexpr uint32_t kOne = 0x3f800000u, k001 = 0x3c23d70au, k01 = 0x3dccccccu, k100 = 0x42c80000u;
constexpr uint32_t kKmh = 0x3e8e38e3u, kDeg = 0x3c8efa34u;
constexpr uint32_t kSinglePlayerVt = 0x00679ce8u;
constexpr uint32_t kFreeRunVt = 0x00685890u;   // DynamicsConductorFreeRun (time trial)

uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
uint32_t I2F(int32_t v) { return FpuCvtSW(static_cast<uint32_t>(v)); }
int32_t S32(const GuestRam& g, uint32_t a) { return static_cast<int32_t>(g.U32(a)); }
int8_t S8(const GuestRam& g, uint32_t a) { return static_cast<int8_t>(g.U8(a)); }

uint32_t Entry(uint32_t cond, uint32_t i) { return cond + 0x6698u + 0x10a0u * i; }   // 0x0034c190

// course object (RaceCourse) of the conductor and its runway / event layout
uint32_t CourseOf(const GuestRam& g, uint32_t cond) { return g.U32(cond + 0xcbd8u); }
bool CourseRunway(const GuestRam& g, uint32_t course, gt4::game::course::Runway* r, int32_t* layout) {
    *layout = S32(g, course + 0xb0);
    const uint32_t rnw = g.U32(g.U32(course + 4) + 0xdc);   // 0x00396800
    if ((rnw & 0x01ffffffu) + 16 > 0x02000000u) return false;
    return r->Attach(g.At(rnw), g.U32(rnw + 8));
}
uint32_t CourseLen(const GuestRam& g, uint32_t cond) {   // 0x0034c230 -> 0x00395400
    return g.U32(g.U32(g.U32(CourseOf(g, cond) + 4) + 220) + 20);
}
int32_t SectorCount(const GuestRam& g, uint32_t cond) {   // vf42 0x0034c250
    gt4::game::course::Runway r;
    int32_t layout;
    if (!CourseRunway(g, CourseOf(g, cond), &r, &layout)) return 0;
    return gt4::game::course::CourseSectorCount(r, layout);
}
uint32_t SectorSplit(const GuestRam& g, uint32_t cond, int32_t i) {   // vf43 0x0034c288
    gt4::game::course::Runway r;
    int32_t layout;
    if (!CourseRunway(g, CourseOf(g, cond), &r, &layout)) return 0;
    return gt4::game::course::CourseSectorSplit(r, layout, i);
}
uint32_t GoalDistance(const GuestRam& g, uint32_t cond) {   // vf39 0x0034c450 -> 0x00395588
    gt4::game::course::Runway r;
    int32_t layout;
    if (!CourseRunway(g, CourseOf(g, cond), &r, &layout)) return 0;
    return gt4::game::course::CourseGoalDistance(r, layout);
}
// vf33 0x003585f0 -> 0x00358558(cond, car): course distance of the car point (0x003955e8)
uint32_t CarDistance(const GuestRam& g, uint32_t cond, uint32_t car) {
    const uint32_t p = car + 260;
    uint32_t pt[4];
    if (S8(g, p + 1126) == 4) {
        const uint32_t t = 0x00622020u + 12u * g.U8(p + 1088);
        pt[0] = g.U32(t);
        pt[1] = g.U32(t + 8);
        pt[2] = FpuNeg(g.U32(t + 4));
    } else {
        pt[0] = g.U32(p);
        pt[1] = g.U32(p + 8);
        pt[2] = FpuNeg(g.U32(p + 4));
    }
    pt[3] = g.U32(p + 1192);
    return phys::CoursePointDistance(g, CourseOf(g, cond), pt);
}

// 0x0034c998(cond): race kind 2 -> 1, 3 -> 2, else 0
uint32_t RaceKindClass(const GuestRam& g, uint32_t cond) {
    const uint8_t k = g.U8(cond + 0xcbddu);
    return k == 2 ? 1u : (k == 3 ? 2u : 0u);
}

// ---- 0x0046ade8 ----
struct Pose {
    uint32_t x = 0, y = 0, h = 0, yaw = 0, cell = 0;
};
// 0 = no line, 1 = pose, -1 = refused
int LinePoseCompute(const GuestRam& g, uint32_t ls, int32_t line, uint32_t flag, uint32_t f20, Pose* out) {
    const uint32_t f21 = phys::AiLineCourseLength(g, ls);
    const int32_t s2 = phys::AiLineSubstitute(g, ls, line);
    if (s2 == -1) return 0;
    if (!FpuLt(0, f21)) return -1;
    const phys::AiLineDesc d = phys::AiLineDescribe(g, ls, s2);
    const int32_t n = static_cast<int32_t>(d.count);
    int32_t s0 = n - 1;
    if (flag != 0) {
        const uint32_t f0 = Sub(g.U32(phys::AiLinePoint(d, s0) + 20), f21);
        if (FpuLt(f20, f0)) f20 = f0;
    }
    if (FpuLt(f20, 0)) {
        do f20 = Add(f20, f21);
        while (FpuLt(f20, 0));
    }
    while (FpuLe(f21, f20)) f20 = Sub(f20, f21);
    for (int32_t k = 0; k < n; ++k) {
        if (FpuLe(f20, g.U32(phys::AiLinePoint(d, k) + 20))) {
            s0 = k;
            break;
        }
    }
    phys::AiLineSample a, b;
    phys::AiLineSampleAt(g, ls, s2, s0, f20, false, &a);
    phys::AiLineSampleAt(g, ls, s2, s0, Add(f20, 0x41200000u), false, &b);
    if (!a.written || !b.written) return -1;
    uint32_t cell = static_cast<uint32_t>(static_cast<int32_t>(g.S16(phys::AiLinePoint(d, s0) + 16)));
    const uint32_t course = g.U32(ls);
    uint32_t miss = 0;
    uint32_t h = phys::AiLineProbeHeight(g, course, a.x, a.y, a.h, &cell, &miss);
    if (miss != 0) {
        uint32_t cell2 = 0xffffffffu;
        h = phys::AiLineProbeHeight(g, course, a.x, a.y, Add(a.h, kOne), &cell2, &miss);
        if (miss == 0) cell = cell2;
    }
    out->x = a.x;
    out->y = a.y;
    out->h = h;
    out->yaw = gt4::game::LibmAtan2(Sub(a.x, b.x), Sub(b.y, a.y));
    out->cell = cell;
    return 1;
}

// ---- 0x0034c5e0 ----
struct StartArgs {
    uint32_t line;
    uint32_t flag;
    uint32_t distance;
};
StartArgs StartPoseArgs(const GuestRam& g, uint32_t cond, int32_t lapOffset, int64_t grid) {
    const uint32_t k20 = 0x41a00000u;
    uint32_t f20 = I2F(lapOffset);
    uint32_t f0 = Sub(CourseLen(g, cond), k20);
    const uint32_t f1 = FpuNeg(f0);
    if (FpuLt(f20, f1)) f20 = f1;
    const uint32_t s1 = g.U8(cond + 0xcbdeu) == 1 ? 1u : 0u;
    if (s1) {
        const int32_t n = SectorCount(g, cond);
        f0 = Sub(SectorSplit(g, cond, n - 2), k20);
    }
    if (FpuLt(f0, f20)) f20 = f0;
    return {grid != -1 ? static_cast<uint32_t>(grid) : 6u, s1, f20};
}

void WritePose(const GuestRam& g, const Pose& p, uint32_t outCell, uint32_t outX, uint32_t outY, uint32_t outH,
               uint32_t outYaw) {
    g.SetU32(outX, p.x);
    g.SetU32(outY, p.y);
    g.SetU32(outH, p.h);
    g.SetU32(outYaw, p.yaw);
    g.SetU32(outCell, p.cell);
}

bool VirtualsKnown(const GuestRam& g, uint32_t cond) {
    using phys::CondVirtualIs;
    const bool common = CondVirtualIs(g, cond, 0x150, 0x0034c250u) && CondVirtualIs(g, cond, 0x158, 0x0034c288u) &&
                        CondVirtualIs(g, cond, 0x138, 0x0034c450u) && CondVirtualIs(g, cond, 0x108, 0x003585f0u);
    if (g.U32(cond + 0x10140u) == kFreeRunVt)   // time trial: vf48 0x003f5f60, vf06 0x003f5518, vf52 0x003f5520 (all 1)
        return common && CondVirtualIs(g, cond, 0x180, 0x003f5f60u) && CondVirtualIs(g, cond, 0x30, 0x003f5518u) &&
               CondVirtualIs(g, cond, 0x1a0, 0x003f5520u);
    if (g.U32(cond + 0x10140u) == 0x00685a40u)
        return common && CondVirtualIs(g, cond, 0x180, 0x003f6930u) && CondVirtualIs(g, cond, 0x30, 0x003f5fa0u) &&
               CondVirtualIs(g, cond, 0x1a0, 0x0034c098u);
    return g.U32(cond + 0x10140u) == kSinglePlayerVt && common &&
           CondVirtualIs(g, cond, 0x180, 0x0035fa48u) && CondVirtualIs(g, cond, 0x30, 0x00358248u) &&
           CondVirtualIs(g, cond, 0x1a0, 0x003475b0u);
}

// 0x0046b108 core: -2 = refused
int32_t GridLineCompute(const GuestRam& g, uint32_t ls, uint32_t x, uint32_t z, uint32_t dist) {
    uint32_t best = k100;
    int32_t res = 6;
    for (uint32_t k = 0; k < 3; ++k) {
        const int32_t s0 = S32(g, 0x00624020u + 4 * k);
        const int32_t s1 = phys::AiLineSubstitute(g, ls, s0);
        if (s1 != s0) continue;
        phys::AiLineSample smp;
        phys::AiLineSampleAt(g, ls, s1, 0, dist, false, &smp);
        if (!smp.written) return -2;
        const uint32_t dx = Sub(smp.x, x), dz = Sub(smp.y, z);
        const uint32_t d = FpuSqrt(Add(Mul(dx, dx), Mul(dz, dz)), nullptr);
        if (FpuLt(d, best)) {
            best = d;
            res = s1;
        }
    }
    return res;
}

uint32_t GridSlotAddr(const GuestRam& g, uint32_t course, uint32_t i) {
    return CourseGridSlot(g, course, i) & ~15u;   // lq
}

} // namespace

bool LinePoseAccepts(const GuestRam& g, uint32_t lineSet, int32_t line, uint32_t flag, uint32_t distance) {
    Pose p;
    return LinePoseCompute(g, lineSet, line, flag, distance, &p) >= 0;
}

uint32_t LinePose(const GuestRam& g, uint32_t lineSet, int32_t line, uint32_t outCell, uint32_t outX, uint32_t outY,
                  uint32_t outH, uint32_t outYaw, uint32_t flag, uint32_t distance) {
    Pose p;
    if (LinePoseCompute(g, lineSet, line, flag, distance, &p) <= 0) return 0;
    WritePose(g, p, outCell, outX, outY, outH, outYaw);
    return 1;
}

bool StartPoseAccepts(const GuestRam& g, uint32_t cond, int32_t lapOffset, int64_t grid) {
    if (g.U8(cond + 0xcbdeu) == 1 &&
        (!phys::CondVirtualIs(g, cond, 0x150, 0x0034c250u) || !phys::CondVirtualIs(g, cond, 0x158, 0x0034c288u)))
        return false;
    const StartArgs s = StartPoseArgs(g, cond, lapOffset, grid);
    return LinePoseAccepts(g, cond + 0xda50u, static_cast<int32_t>(s.line), s.flag, s.distance);
}

int32_t StartPose(const GuestRam& g, uint32_t cond, uint32_t outCell, uint32_t outX, uint32_t outY, uint32_t outH,
                  uint32_t outYaw, int32_t lapOffset, int64_t grid) {
    const StartArgs s = StartPoseArgs(g, cond, lapOffset, grid);
    if (LinePose(g, cond + 0xda50u, static_cast<int32_t>(s.line), outCell, outX, outY, outH, outYaw, s.flag,
                 s.distance) == 0)
        return 0;
    return lapOffset < 0 ? -1 : 1;
}

int32_t LaneMirror(const GuestRam& g, uint32_t cond, int32_t i) {
    return g.S16(cond + 0xda50u + 12) != 0 ? 8 - i : 0;
}

bool AiRequestAccepts(const GuestRam& g, uint32_t cond, uint32_t kind) {
    if (kind - 1 >= 10) return true;
    if (kind == 2) return phys::CondVirtualIs(g, cond, 0x30, 0x00358248u);
    return kind == 1 || kind == 3;
}

int64_t AiRequest(const GuestRam& g, uint32_t cond, uint32_t kind, int32_t i) {
    if (kind - 1 >= 10) return -1;
    if (kind == 1) {
        SetupPitTables(g);
        return 0;
    }
    if (kind == 2) {
        AiStartLine(g, cond, i);
        return 0;
    }
    return g.U8(cond + 0xcbe0u) == 1 ? 1 : 0;   // kind 3
}

void AiStartLine(const GuestRam& g, uint32_t cond, int32_t i) {
    const uint32_t car = Entry(cond, static_cast<uint32_t>(i)), drv = car + 20;
    const bool first = g.U8(car + 1386) < 2;
    const uint32_t b = g.U8(first ? 0x00622080u : 0x00622081u);
    g.SetU8(drv + 109, static_cast<uint8_t>(b));
    g.SetU32(drv + 116, g.U32(0x006220c8u + 4 * b));
    g.SetU32(drv + 112, g.U32(0x006220b0u + 4 * b));
    g.SetU8(drv + 110, first ? 0 : 1);
    g.SetU8(drv + 111, g.U8(0x006220a8u + b));
    // conductor vf6 (0x00358248) returns 0: drv +110 stays
    if (!FpuLt(0, g.U32(car + 1488))) g.SetU8(drv + 111, 0x80);   // 0x00354e38
    g.SetU8(drv + 108, 0);
}

bool PitStartPoseAccepts(const GuestRam& g, uint32_t lineSet) { return g.S16(lineSet + 12) != 0; }

void PitStartPose(const GuestRam& g, uint32_t lineSet, int32_t i, uint32_t outPos, uint32_t outDir, uint32_t outCell) {
    if (g.S16(lineSet + 12) == 0) return;
    const int32_t idx = 8 - i;   // 0x0046bda0
    const phys::AiLineDesc d = phys::AiLineDescribe(g, lineSet, 4);
    const uint32_t pt = phys::AiLinePoint(d, idx);
    g.SetU32(outPos + 0, g.U32(pt + 4));
    g.SetU32(outPos + 4, g.U32(pt + 8));
    g.SetU32(outPos + 8, g.U32(pt + 12));
    g.SetU32(outDir + 0, g.U32(pt + 28));
    g.SetU32(outDir + 4, g.U32(pt + 32));
    g.SetU32(outDir + 8, g.U32(pt + 36));
    g.SetU32(outCell, static_cast<uint32_t>(static_cast<int32_t>(g.S16(pt + 16))));
}

bool GridLineAccepts(const GuestRam& g, uint32_t lineSet, uint32_t x, uint32_t z, uint32_t distance) {
    return GridLineCompute(g, lineSet, x, z, distance) != -2;
}

int32_t GridLine(const GuestRam& g, uint32_t lineSet, uint32_t x, uint32_t z, uint32_t distance) {
    const int32_t r = GridLineCompute(g, lineSet, x, z, distance);
    return r == -2 ? 6 : r;
}

bool AiResetAccepts(const GuestRam& g, uint32_t drv, int32_t mode) {
    if (mode != -1) return true;
    const uint32_t p = g.U32(drv + 232) + 260;
    return GridLineAccepts(g, g.U32(drv + 236), g.U32(p), g.U32(p + 4), g.U32(p + 1188));
}

void AiReset(const GuestRam& g, uint32_t drv, int32_t mode) {
    const uint32_t p = g.U32(drv + 232) + 260;
    g.SetU16(drv + 104, static_cast<uint16_t>(S8(g, p + 1126) == 2 ? g.U8(p + 1088) + 1u : 1u));
    phys::AiRandom(g, drv);
    std::memset(g.At(drv + 120), 255, 64);
    g.SetU8(drv + 27, 0);
    g.SetU8(drv + 107, 0);
    const uint32_t f = g.U32(g.U32(g.U32(drv + 232) + 16) + 4056);
    g.SetU32(drv + 40, f);
    g.SetU32(drv + 36, f);
    const uint32_t ls = g.U32(drv + 236);
    int32_t x;
    if (mode == -1) x = GridLine(g, ls, g.U32(p), g.U32(p + 4), g.U32(p + 1188));   // 0x004639b0
    else x = phys::AiLineSubstitute(g, ls, mode);
    phys::AiSetLine(g, drv, static_cast<uint32_t>(phys::AiLineSubstitute(g, ls, x)));
    g.SetU8(drv + 32, 0);
    g.SetU16(drv + 34, 0);
    g.SetU8(drv + 63, 0);
    g.SetU8(drv + 82, 0);
    gt4::game::AiSensorReset(g.At(drv));
    g.SetU16(drv + 24, 0);
    g.SetU8(drv + 106, 0);
    g.SetU8(drv + 81, 0xff);
    g.SetU8(drv + 80, 0);
    g.SetU8(drv + 65, 0);   // 0x00469e48
    g.SetU8(drv + 64, 0xff);
    g.SetU8(drv + 26, 0);
}

void AiStartFlag(const GuestRam& g, uint32_t car, uint32_t flag) {
    const uint32_t p = car + 260, drv = car + 20, cond = g.U32(car + 4);
    uint32_t a1 = 0;
    if (static_cast<uint32_t>(g.U8(p + 1126)) - 1 < 2 && RaceKindClass(g, cond) == 0 &&
        !FpuLe(0x41055554u, g.U32(p + 1340)) && g.U8(p + 1127) == 0)
        a1 = flag != 0 ? 1u : 0u;
    if (a1 == 0) g.SetU8(drv + 26, 1);
    if (g.U8(drv + 26) == 0) g.SetU8(drv + 26, g.U8(cond + 0xcbe9u));
}

void AiDriveParams(const GuestRam& g, uint32_t drv, uint32_t slot, uint32_t kind) {
    const uint32_t s = DriveTable(g, g.U32(drv + 228), kind, slot);
    const uint32_t t = phys::AiParams(g, drv);
    auto B = [&](uint32_t o) { return static_cast<int32_t>(g.U8(s + o)); };
    g.SetU32(t + 12, Mul(I2F(5 * B(3)), k001));
    g.SetU32(t + 28, I2F(B(7)));
    g.SetU32(t + 32, I2F(B(8)));
    g.SetU32(t + 108, kOne);
    g.SetU32(t + 24, Div(kOne, Mul(I2F(2 * B(6)), kKmh)));
    const uint32_t f3 = Mul(I2F(B(0)), k001);
    g.SetU32(t + 0, f3);
    g.SetU32(t + 4, Mul(I2F(B(1)), k001));
    g.SetU32(t + 8, Mul(I2F(B(2) - 100), kKmh));
    g.SetU32(t + 16, Mul(I2F(B(4)), k001));
    g.SetU32(t + 20, Mul(I2F(B(5)), k001));
    g.SetU32(t + 88, Mul(I2F(B(14)), k001));
    g.SetU32(t + 92, Mul(I2F(B(15)), kKmh));
    g.SetU32(t + 96, Mul(I2F(10 * B(16)), kDeg));
    g.SetU32(t + 104, static_cast<uint32_t>(10 * B(17)));
    g.SetU32(t + 100, Mul(I2F(B(18) != 0 ? B(18) : 80), kKmh));
    g.SetU32(t + 0, Mul(f3, g.U32(0x00623f44u)));
    const uint32_t a = t + 36;
    const uint32_t b19 = g.U8(s + 19);
    g.SetU32(a + 0, Mul(I2F(B(9)), k001));
    g.SetU32(a + 4, Mul(I2F(B(10)), k001));
    g.SetU32(a + 8, Mul(I2F(B(20)), k001));
    g.SetU8(a + 12, static_cast<uint8_t>(b19 & 1));
    g.SetU8(a + 13, static_cast<uint8_t>((b19 >> 1) & 1));
    g.SetU8(a + 14, static_cast<uint8_t>((b19 >> 2) & 1));
    g.SetU8(a + 15, static_cast<uint8_t>((b19 >> 3) & 1));
    uint32_t w = g.U32(a + 12);
    g.SetU8(a + 48, (w & 0xffffu) != 0 && !FpuEq(g.U32(a + 0), 0) ? 1 : 0);
    g.SetU8(a + 49, (w & 0xffff0000u) != 0 && !FpuEq(g.U32(a + 8), 0) ? 1 : 0);
    const uint32_t f2 = Mul(I2F(B(21)), k001);
    g.SetU32(a + 16, f2);
    g.SetU32(a + 20, Mul(I2F(B(22)), k001));
    g.SetU8(a + 28, static_cast<uint8_t>((b19 >> 4) & 1));
    g.SetU8(a + 29, static_cast<uint8_t>((b19 >> 5) & 1));
    g.SetU8(a + 30, static_cast<uint8_t>((b19 >> 6) & 1));
    g.SetU8(a + 31, static_cast<uint8_t>(b19 >> 7));
    g.SetU32(a + 24, Mul(I2F(B(23)), k001));
    w = g.U32(a + 28);
    g.SetU8(a + 50, (w & 0xffffu) != 0 && !FpuEq(f2, 0) ? 1 : 0);
    g.SetU8(a + 51, (w & 0xffff0000u) != 0 && !FpuEq(g.U32(a + 24), 0) ? 1 : 0);
    g.SetU32(a + 36, Mul(I2F(B(11)), k01));
    g.SetU32(a + 40, Mul(I2F(B(12)), k001));
    g.SetU32(a + 32, Mul(I2F(B(13)), k01));
    const int32_t b24 = B(24);
    g.SetU32(a + 44, b24 == 100 || b24 == 0 ? kOne : Mul(I2F(b24), k001));
    g.SetU8(t + 120, 0);
    g.SetU32(t + 124, 0);
    g.SetU32(t + 128, 0);
    if (B(29) != 0 && B(28) != 0) {
        g.SetU8(t + 120, 1);
        g.SetU32(t + 124, Mul(I2F(B(28)), kDeg));
        g.SetU32(t + 128, Mul(I2F(B(29)), kKmh));
    }
    const int32_t sc = g.U8(0x00623fd8u + slot);
    if (sc != 0 && sc != 100) g.SetU32(t + 128, Mul(g.U32(t + 128), Div(I2F(sc), k100)));
    for (uint32_t k = 0; k < 3; ++k) {
        g.SetU32(t + 168 + 4 * k, kOne);
        if (B(27) != 32) continue;
        const int32_t v = B(32 + k);
        if (v != 0 && v != 100) g.SetU32(t + 168 + 4 * k, Div(I2F(v), k100));
    }
    g.SetU32(drv + 192, kOne);
    g.SetU32(drv + 184, kOne);
    g.SetU32(drv + 188, kOne);
}

void AiGridSkill(const GuestRam& g, uint32_t drv, uint32_t slot) {
    const uint32_t t = phys::AiParams(g, drv);
    const uint32_t cond = g.U32(drv + 228);
    int32_t a3 = g.U8(cond + slot + 0xf824u);
    int32_t t0 = g.U8(cond + slot + 0xf828u);
    int32_t t1 = g.U8(cond + slot + 0xf82cu);
    int32_t a1 = 0;
    if (a3 == 0) a3 = 100;
    if (t1 == 0) t1 = 100;
    if (!(a3 < 101)) a3 = 100;
    if (t0 == 0) t0 = 100;
    if (g.U8(0x00620de9u) != 0) {
        const uint32_t p = g.U32(drv + 232) + 260;
        if (S8(g, p + 1126) == 2) {
            const int32_t a2 = g.U8(p + 1088);
            const uint32_t t2 = 0x00623e50u;
            if (g.U8(t2 + 11) == 0) t0 -= 7 * (a2 % 3);
            if (g.U8(t2 + 10) == 0) {
                t1 -= (a2 * 4) & 4;
                a1 = -2 * ((7 * a2) % 5);
            }
            const int32_t a0 = (a2 + 1) % 3;
            g.SetU32(t + 12, Mul(g.U32(t + 12), Mul(I2F(3 * a0 + 97), k001)));
        }
    }
    if (a3 != 100) g.SetU32(t + 108, Mul(I2F(a3), k001));
    if (t0 != 100) g.SetU32(drv + 188, Mul(g.U32(drv + 188), Mul(I2F(t0), k001)));
    if (t1 != 100) g.SetU32(drv + 184, Mul(g.U32(drv + 184), Mul(I2F(t1), k001)));
    if (a1 != 0) g.SetU32(t + 8, Add(g.U32(t + 8), Mul(I2F(a1), kKmh)));
}

void AiMassParams(const GuestRam& g, uint32_t drv, uint32_t phys) {
    const uint32_t t = phys::AiParams(g, drv);
    g.SetU32(t + 112, Div(Add(g.U32(phys + 4204), g.U32(phys + 4208)), g.U32(phys + 4156)));
    g.SetU32(t + 116, 0);
    if (g.U8(phys + 4215) == 7)
        g.SetU32(t + 116, Div(Mul(g.U32(phys + 4228), 0x3f4cccccu), g.U32(phys + 4156)));
}

void AiTuneInit(const GuestRam& g) {
    const uint32_t d = 0x00623e50u, s = 0x00623fb8u;
    auto F = [&](uint32_t o) { return I2F(static_cast<int32_t>(g.U8(s + o))); };
    std::memset(g.At(d), 0, 356);
    g.SetU8(d + 0, g.U8(s + 0));
    g.SetU8(d + 1, g.U8(s + 1));
    g.SetU8(d + 5, 0);
    g.SetU8(d + 2, g.U8(s + 2));
    g.SetU32(d + 120, 0);
    g.SetU32(d + 124, 0);
    g.SetU32(d + 132, 0);
    g.SetU32(d + 128, 0);
    if (g.U8(s + 40) != 0) {
        g.SetU8(d + 5, 1);
        g.SetU32(d + 120, Mul(F(43), k01));
        g.SetU32(d + 124, Mul(F(44), k01));
    }
    if (g.U8(s + 41) != 0) g.SetU8(d + 5, static_cast<uint8_t>(g.U8(d + 5) | 2));
    if (g.U8(s + 42) != 0) g.SetU8(d + 5, static_cast<uint8_t>(g.U8(d + 5) | 4));
    if (g.U8(d + 5) != 0) {
        g.SetU32(d + 128, Mul(F(45), k01));
        g.SetU32(d + 132, Mul(F(46), k01));
    }
    g.SetU8(d + 8, g.U8(s + 48));
    if (g.U8(s + 48) != 0) {
        g.SetU32(d + 136, Mul(F(49), k001));
        g.SetU32(d + 140, Mul(F(50), k001));
    }
    g.SetU8(d + 9, g.U8(s + 52));
    g.SetU32(d + 144, Mul(F(53), k001));
    g.SetU8(d + 4, g.U8(s + 36));
    g.SetU32(d + 116, Mul(F(37), k01));
    g.SetU32(d + 16, F(9));
    g.SetU32(d + 20, F(10));
    g.SetU32(d + 24, Mul(F(11), k01));
    g.SetU32(d + 28, Mul(F(12), k01));
    g.SetU32(d + 32, Mul(F(13), k01));
    g.SetU32(d + 36, Mul(F(14), k01));
    for (uint32_t k = 0; k < 7; ++k) g.SetU32(d + 44 + 4 * k, Mul(F(16 + k), k01));
    g.SetU8(d + 10, 0);
    g.SetU32(d + 92, Mul(F(28), k001));
    // two response curves of two points each (0x00359a38)
    auto Curve = [&](uint32_t a, uint32_t n, uint32_t p, uint32_t q) {
        g.SetU16(a, static_cast<uint16_t>(n));
        g.SetU32(a + 4, p);
        g.SetU32(a + 8, q);
        g.SetU8(a + 2, 0);
        g.SetU8(a + 3, 0);
    };
    g.SetU32(d + 148, Div(F(57), k100));
    g.SetU32(d + 152, Div(F(58), k100));
    g.SetU32(d + 156, Div(FpuNeg(F(59)), k100));
    g.SetU32(d + 160, Div(FpuNeg(F(60)), k100));
    g.SetU32(d + 164, Div(F(61), k100));
    g.SetU32(d + 168, Div(F(62), k100));
    Curve(d + 172, 2, d + 148, d + 156);
    Curve(d + 184, 2, d + 148, d + 164);
    g.SetU8(d + 11, 0);
    g.SetU32(d + 196, Div(F(64), k100));
    g.SetU32(d + 200, Div(F(65), k100));
    g.SetU32(d + 204, Div(FpuNeg(F(66)), k100));
    g.SetU32(d + 208, Div(FpuNeg(F(67)), k100));
    g.SetU32(d + 212, Div(F(68), k100));
    g.SetU32(d + 216, Div(F(69), k100));
    Curve(d + 220, 2, d + 196, d + 204);
    Curve(d + 232, 2, d + 196, d + 212);
    g.SetU32(d + 244, Div(F(70), k100));
    const uint32_t n = g.U8(s + 71);
    for (uint32_t k = 0; k < n; ++k) {
        g.SetU32(d + 248 + 4 * k, Div(F(72 + k), k100));
        g.SetU32(d + 296 + 4 * k, Div(F(84 + k), k100));
    }
    Curve(d + 344, n, d + 248, d + 296);
}

void AiTuneCopy(const GuestRam& g) {
    g.SetU8(0x00623e5bu, g.U8(0x00623ff7u));
    g.SetU8(0x00623e5au, g.U8(0x00623ff0u));
}

uint32_t GoalInside(const GuestRam& g, uint32_t cond) {
    if (FpuLt(GoalDistance(g, cond), kOne)) return 0;
    const uint32_t d = GoalDistance(g, cond);
    return FpuLt(Sub(CourseLen(g, cond), kOne), d) ? 0u : 1u;
}

// ---- NativeRaceHost ----

cp::HostResult NativeRaceHost::Call(uint32_t fn, std::initializer_list<uint64_t> args,
                                    std::initializer_list<uint32_t> fargs, uint32_t /*frame*/) {
    ++calls;
    uint64_t a[8] = {};
    uint32_t f[4] = {};
    {
        size_t k = 0;
        for (uint64_t v : args) if (k < 8) a[k++] = v;
        k = 0;
        for (uint32_t v : fargs) if (k < 4) f[k++] = v;
    }
    auto A = [&](int i) { return static_cast<uint32_t>(a[i]); };
    auto Sx = [](int64_t v) { return static_cast<uint64_t>(v); };
    const GuestRam& g = g_;
    cp::HostResult r;
    switch (fn) {
    case 0x0034c3e0u: r.v0 = Sx(CondStartOffset(g, A(0))); break;
    case 0x0034c230u: r.f0 = CourseLen(g, A(0)); break;
    case 0x003952c0u: {
        const uint32_t e = GridSlotAddr(g, A(0), A(1));
        r.v0 = g.U32(e) | (static_cast<uint64_t>(g.U32(e + 4)) << 32);
        r.v0hi = g.U32(e + 8) | (static_cast<uint64_t>(g.U32(e + 12)) << 32);
        break;
    }
    case 0x00395228u: r.f0 = CourseGridYaw(g, A(0), A(1)); break;
    case 0x0046b108u: r.v0 = Sx(GridLine(g, A(0), f[0], f[1], f[2])); break;
    case 0x0034c5e0u:
        r.v0 = Sx(StartPose(g, A(0), A(1), A(2), A(3), A(4), A(5), static_cast<int32_t>(A(6)),
                            static_cast<int64_t>(a[7])));
        break;
    case 0x0034c760u: r.v0 = Sx(LaneMirror(g, A(0), static_cast<int32_t>(A(1)))); break;
    case 0x003f1bd8u: r.v0 = Sx(AiRequest(g, A(0), A(1), static_cast<int32_t>(A(2)))); break;
    case 0x004639e0u:
        if (!AiResetAccepts(g, A(0), static_cast<int32_t>(A(1)))) {
            if (error.empty()) error = "0x004639e0 mode -1: 0x0046b108 line sample not produced";
            break;
        }
        AiReset(g, A(0), static_cast<int32_t>(A(1)));
        break;
    case 0x0046bec0u:
        if (!PitStartPoseAccepts(g, A(0))) {
            if (error.empty()) error = "0x0046bec0 without a mirrored line set (outputs left unwritten)";
            break;
        }
        PitStartPose(g, A(0), static_cast<int32_t>(A(1)), A(2), A(3), A(4));
        break;
    case 0x00362df8u: r.v0 = 1; break;   // jr ra; li v0, 1
    case 0x00463ae0u: AiStartFlag(g, A(0), A(1)); break;
    case 0x00466c20u: AiDriveParams(g, A(0), A(1), A(2)); break;
    case 0x00467148u: AiGridSkill(g, A(0), A(1)); break;
    case 0x004673d8u: AiMassParams(g, A(0), A(1)); break;
    case 0x00469440u: AiTuneInit(g); break;
    case 0x00469468u: AiTuneCopy(g); break;
    case 0x00469e58u: phys::AiGearHint(g, A(0)); break;
    case 0x003452f0u: r.v0 = phys::CarStateDefault(g, A(0)); break;
    case 0x00345400u: r.v0 = phys::CarPitLane(g, A(0)); break;
    case 0x0034c470u: r.v0 = GoalInside(g, A(0)); break;
    // conductor virtuals (DynamicsConductorSinglePlayer vtable 0x00679ce8)
    case 0x003475b0u: r.v0 = 1; break;                                     // vf52
    case 0x003f5520u: r.v0 = 1; break;                                     // FreeRun vf52
    case 0x003f5518u: r.v0 = 1; break;                                     // FreeRun vf06
    case 0x003f5fa0u: r.v0 = 1; break;                                     // License vf06
    case 0x003f6930u: r.v0 = 0; break;                                     // License vf48
    case 0x003f5f60u: r.v0 = 1; break;                                     // FreeRun vf48
    case 0x0034c098u: r.v0 = 0; break;                                     // DynamicsConductor vf52
    case 0x0034c250u: r.v0 = Sx(SectorCount(g, A(0))); break;              // vf42
    case 0x0034c288u: r.f0 = SectorSplit(g, A(0), static_cast<int32_t>(A(1))); break;   // vf43
    case 0x0034c450u: r.f0 = GoalDistance(g, A(0)); break;                // vf39
    case 0x0035fa48u: r.v0 = 1; break;                                     // vf48
    case 0x003585f0u: r.f0 = CarDistance(g, A(0), A(1)); break;            // vf33
    default: {
        char line[64];
        std::snprintf(line, sizeof line, "native race host: no port of %08x", fn);
        if (error.empty()) error = line;
        break;
    }
    }
    return r;
}

bool NativeCarSetupAccepts(const GuestRam& g, const cp::RaceCarArgs& a, std::string* why) {
    const auto no = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    const uint32_t dyn = a.dyn, cond = g.U32(dyn + 4);
    if (!VirtualsKnown(g, cond)) return no("conductor vtable is not SinglePlayer 0x00679ce8 or a virtual differs");
    // start kinds 6 / 7 take the pit-box pose 0x0046bec0; kind 8 (and 6 / 7) reset the AI with mode -1, whose
    // 0x0046b108 sample at the placed car is checked by NativeRaceHost at the call (error -> vf28 refused)
    if ((a.start == 6 || a.start == 7) && !PitStartPoseAccepts(g, cond + 0xda50u))
        return no("0x0046bec0 without a mirrored line set");
    const uint32_t list = g.U32(dyn + 0);
    const uint32_t entry = g.U32(g.U32(g.U32(list + 96) + 8) + a.index * 4);
    int64_t grid = -1;
    if (g.U8(cond + 0xcbdeu) != 2) {
        const uint32_t e = GridSlotAddr(g, g.U32(list + 128), g.U32(entry + 0x3444));
        const uint32_t x = g.U32(e), z = FpuNeg(g.U32(e + 8));
        if (!GridLineAccepts(g, cond + 0xda50u, x, z, 0)) return no("0x0046b108 line sample not produced");
        grid = GridLine(g, cond + 0xda50u, x, z, 0);
    }
    if (a.start - 1 < 5) {
        // lap offset as normalised by 0x00363b10 before the call
        int32_t lap = static_cast<int32_t>(g.U32(a.sp + 0));
        const int32_t len = static_cast<int32_t>(FpuCvtWS(CourseLen(g, cond)));
        if (lap > 0) {
            if (len <= 0) return no("course length <= 0 with a lap offset");
            while (!(lap < len)) lap -= len;
        } else if (lap < 0) {
            if (len <= 0) return no("course length <= 0 with a lap offset");
            while (!(-len < lap)) lap += len;
        }
        const int64_t t3 = g.U8(cond + 0xcbdeu) == 1 ? grid : -1;
        if (!StartPoseAccepts(g, cond, lap, t3)) return no("0x0034c5e0 start pose refused");
    }
    return true;
}

} // namespace gt4::game::setup
