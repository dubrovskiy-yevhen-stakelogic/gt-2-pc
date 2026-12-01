#include "game/course/progress.h"

#include "ee/fpu.h"

namespace gt4::game::course {

namespace {

using namespace gt4::ee;

constexpr uint32_t kOne = 0x3f800000u, kHalf = 0x3f000000u, kSixty = 0x42700000u, kFifty = 0x42480000u;
constexpr uint32_t kMinusOne = 0xbf800000u;

inline uint32_t Add(uint32_t a, uint32_t b) { return FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return FpuSub(a, b, nullptr); }
inline uint32_t Mul(uint32_t a, uint32_t b) { return FpuMul(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return FpuDiv(a, b, nullptr); }
inline int32_t Trunc(uint32_t a) { return static_cast<int32_t>(FpuCvtWS(a)); }

// Event-layout record (RNW4 +0x9c, 0x20 bytes) for layout >= 0.
uint32_t Layout(const Runway& r, int32_t layout) { return r.P(0x9c) + static_cast<uint32_t>(layout) * 0x20; }

// 0x0034c338 / 0x0034c470: 1 <= d && d <= length - 1 (the distance is queried twice, as in the original).
bool UsableLine(RaceProgressHost& host, bool goal) {
    const uint32_t d = goal ? host.GoalDistance() : host.StartDistance();
    if (!FpuLe(kOne, d)) return false;
    const uint32_t d2 = goal ? host.GoalDistance() : host.StartDistance();
    return FpuLe(d2, Sub(host.Length(), kOne));
}

// 0x00359af0: vt 0x34 and the high half of +0x568 clear.
bool GhostActive(RaceProgressHost& host, const RaceProgress& p) {
    if (host.Query34() == 0) return false;
    return (p.ghostMask & 0xffff0000u) == 0;
}

// (frame base + (int)(frac * 50) + time) / 3, unsigned division as in the original (divu).
uint32_t EventTime(RaceProgressHost& host, int entry, int32_t frac50) {
    const uint32_t sum = static_cast<uint32_t>(host.FrameBase()) + static_cast<uint32_t>(frac50);
    return sum + static_cast<uint32_t>(host.Time(entry));
}

} // namespace

uint32_t CourseLength(const Runway& r) { return r.U32(0x14); }

uint32_t CourseStartDistance(const Runway& r, int32_t layout) {
    return layout < 0 ? r.U32(0x18) : r.U32(Layout(r, layout));
}

uint32_t CourseGoalDistance(const Runway& r, int32_t layout) {
    return layout < 0 ? r.U32(0x1c) : r.U32(Layout(r, layout) + 4);
}

uint32_t CourseSplitListCount(const Runway& r, int32_t layout, int32_t list) {
    uint32_t count, table;
    if (layout < 0) {
        count = r.U16(0x38);
        table = r.P(0x58);
    } else {
        count = r.U16(Layout(r, layout) + 8);
        table = r.P(Layout(r, layout) + 0x14);
    }
    if (list >= static_cast<int32_t>(count)) return 0;
    return r.U32(table + static_cast<uint32_t>(list) * 8);
}

uint32_t CourseSplit(const Runway& r, int32_t layout, int32_t index, int32_t list) {
    uint32_t count, table;
    if (layout < 0) {
        count = r.U16(0x38);
        table = r.P(0x58);
    } else {
        count = r.U16(Layout(r, layout) + 8);
        table = r.P(Layout(r, layout) + 0x14);
    }
    if (list >= static_cast<int32_t>(count)) return 0;
    const uint32_t values = r.P(table + static_cast<uint32_t>(list) * 8 + 4);
    return r.U32(values + static_cast<uint32_t>(index) * 4);
}

int32_t CourseSectorCount(const Runway& r, int32_t layout) {
    const int32_t n = static_cast<int32_t>(CourseSplitListCount(r, layout, 0)) + 1;
    return n < 17 ? n : 16;
}

uint32_t CourseSectorSplit(const Runway& r, int32_t layout, int32_t sector) {
    if (CourseSectorCount(r, layout) - 2 < sector) return kMinusOne;
    return CourseSplit(r, layout, sector, 0);
}

uint32_t EvaluateProgress(uint32_t previous, int entry, RaceProgress* p, RaceProgressHost& host) {
    const uint32_t len = host.Length();
    const uint32_t d = p->distance;
    if (FpuLe(previous, d)) {
        if (FpuLt(Add(previous, Mul(len, kHalf)), d)) {
            // moved more than half a lap forward: a backwards crossing being undone
            p->speed = Mul(Sub(d, Add(previous, len)), kSixty);
            p->odometer = Add(p->odometer, len);
            const uint8_t r = static_cast<uint8_t>(p->reverseLaps + 1);
            p->reverseLaps = r < 251 ? r : 0xfa;
            return 1;
        }
        const uint32_t delta = Sub(d, previous);
        p->speed = Mul(delta, kSixty);
        if (p->reverseLaps != 0 || p->lap == 0 || p->frozen != 0) return 0;
        const uint32_t split = host.SectorSplit(p->sector);
        if (FpuLt(previous, split) && FpuLe(split, d)) {
            const int32_t f = Trunc(Mul(Div(Sub(split, previous), delta), kFifty));
            const uint32_t sum = EventTime(host, entry, f);
            const int32_t t = static_cast<int32_t>(sum / 3);
            const int32_t dt = t - p->timeOffset;
            if (host.Query34() == 0) host.Checkpoint94(entry, p->lap - 1, p->sector, t, dt);
            host.Sector9c(entry, p->lap, p->sector, static_cast<int32_t>(sum), t, dt);
            ++p->sector;
        }
        if (GhostActive(host, *p) && host.GhostEnabled() != 0) {
            const uint32_t g = host.GhostSplit(p->ghostSplit);
            if (FpuLt(previous, g) && FpuLe(g, d)) {
                const uint32_t frac = Div(Sub(g, previous), delta);
                const int32_t f = Trunc(Mul(frac, kFifty));
                const int32_t t = static_cast<int32_t>(EventTime(host, entry, f) / 3);
                const int32_t dt = t - p->timeOffset;
                const int32_t index = host.Index4c(entry, 1);
                host.GhostMark(entry, index, dt, host.GhostRecording());
                ++p->ghostSplit;
                const int32_t index0 = host.Index4c(entry, 0);
                if (host.GhostRecording() != 0) host.GhostRecord(frac, g, d, entry, index0, 50 - f);
            }
        }
        if (p->startState == 1 && UsableLine(host, false)) {
            const uint32_t s = host.StartDistance();
            if (FpuLt(previous, s) && FpuLe(s, d)) {
                const uint32_t frac = Div(Sub(s, previous), delta);
                const int32_t f = Trunc(Mul(frac, kFifty));
                const int32_t t = static_cast<int32_t>(EventTime(host, entry, f) / 3);
                host.StartLineB4(frac, entry, t, 50 - f);
                p->startState = 2;
            }
        }
        if (UsableLine(host, true)) {
            const uint32_t g = host.GoalDistance();
            if (FpuLt(previous, g) && FpuLe(g, d)) {
                const int32_t f = Trunc(Mul(Div(Sub(g, previous), delta), kFifty));
                const uint32_t sum = EventTime(host, entry, f);
                const int32_t t = static_cast<int32_t>(sum / 3);
                const int32_t dt = t - p->timeOffset;
                const bool ghost = GhostActive(host, *p);
                const uint32_t done = host.GoalLineBc(entry, p->lap, static_cast<int32_t>(sum), t, dt);
                if (done != 0 && host.Query34() == 0) host.Checkpoint94(entry, p->lap - 1, p->sector, t, dt);
                if (ghost && done != 0 && host.GhostEnabled() != 0) {
                    const int32_t index = host.Index4c(entry, 1);
                    host.GhostMark(entry, index, dt, host.GhostRecording());
                }
            }
        }
        return 0;
    }
    if (FpuLt(Add(d, Mul(len, kHalf)), previous)) {
        // wrapped past the line forwards: a new lap
        p->speed = Mul(Sub(Add(d, len), previous), kSixty);
        p->odometer = Sub(p->odometer, len);
        if (p->reverseLaps != 0) {
            p->reverseLaps = static_cast<uint8_t>(p->reverseLaps - 1);
            return 0;
        }
        if (p->frozen != 0) return 0;
        const uint32_t before = Sub(len, previous);
        const uint8_t oldSector = p->sector;
        const uint32_t whole = Add(before, d);
        p->sector = 0;
        const int32_t oldLap = p->lap;
        p->lap = static_cast<int16_t>(p->lap + 1);
        const uint32_t frac = Div(before, whole);
        const int32_t f = Trunc(Mul(frac, kFifty));
        const uint32_t sum = EventTime(host, entry, f);
        const int32_t t = static_cast<int32_t>(sum / 3);
        const int32_t rest = 50 - f;
        p->flag6c5 = 0;
        const int32_t dt = t - p->timeOffset;
        if (oldLap == 0) {
            host.FirstLineA4(frac, entry, t, rest);
            if (GhostActive(host, *p) && host.Query3c() == 0 && host.GhostRecording() != 0)
                host.GhostRecord(frac, 0, d, entry, 0, rest);
        } else {
            if (host.Query34() == 0) host.Checkpoint94(entry, oldLap - 1, oldSector, t, dt);
            const bool ghost = GhostActive(host, *p);
            host.LapAc(frac, entry, oldLap, static_cast<int32_t>(sum), t, dt, rest);
            if (ghost && host.GhostEnabled() != 0) {
                const int32_t index = host.Index4c(entry, 1);
                host.GhostMark(entry, index, dt, host.GhostRecording());
                if (host.Query44() != 0 && p->frozen == 0) host.GhostRecord(frac, 0, d, entry, index + 1, rest);
            }
        }
        p->ghostSplit = 0;
        return 0;
    }
    p->speed = Mul(Sub(d, previous), kSixty);
    return 1;
}

} // namespace gt4::game::course
