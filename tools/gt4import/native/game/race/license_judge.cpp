// License-test judging (DynamicsConductorLicense vf15 part), see license_judge.h. CORE.GT4 US 1.01.
#include "game/race/license_judge.h"

#include "ee/fpu.h"
#include "game/course/progress.h"
#include "game/race/session_finish.h"

namespace gt4::game::race {
namespace {

constexpr uint32_t kTimeCap = 359999999u;
constexpr uint32_t kZoneSpeed = 0x3e8e38e3u;   // 0.27777776 m/s (1 km/h)

uint32_t SpecWheels(const GuestRam& ram, uint32_t entry) {   // 0x00359510(*(entry + 0x10)) + 1
    return ram.U8(0x00620478u + 84u * ram.U8(ram.U32(entry + 0x10) + 0x30) + 1);
}

// 0x003f88e8: conductor +0xf858 set -> every entry in state +0x56a == 2 gets the finish state 0x003454a8
void ClearRetired(const GuestRam& ram, uint32_t conductor, SessionExternals& ext) {
    if (ram.U8(conductor + 0xf858) == 0) return;
    for (int32_t i = 0; i < ram.S32(conductor + 0xf8a0); ++i) {
        const uint32_t e = ConductorEntry(conductor, i);
        if (ram.S8(e + 0x56a) == 2) ext.CarStateFinish(e);
    }
}

// 0x00358000(conductor, entry index, time): new best of the test for entry 0 (org +0x968); DynamicsConductorLicense
// vf06 (slot 0x34) 0x003f5fa0 returns 1, so without a pylon count (+0xf85e) org +0x98 = 1 (FUN_0011cb38: ghost save)
void RecordBest(const GuestRam& ram, uint32_t conductor, uint32_t index, uint32_t time, SessionExternals& ext) {
    if (index != 0) return;
    const uint32_t org = ram.U32(conductor);
    if (ram.U32(org + 0xdc) != 0 || ram.U8(conductor + 0xcbdc) != 0 || ram.U32(org + 0xe0) != 0) return;
    if (time == kTimeCap || !(time < ram.U32(org + 0x968))) return;
    if (ram.U8(conductor + 0xf85e) == 0) ram.W32(org + 0x98, 1);
    if (ram.U32(org + 0x88) != 0) PushTyped(ram, org, 0x16, 0, 0, ext);
}

// 0x0035e740(conductor, entry index, time): difference to org +0x968 (RaceDisplayTimeDiffEvent)
void TimeDiff(const GuestRam& ram, uint32_t conductor, uint32_t index, uint32_t time, SessionExternals& ext) {
    if (ram.U8(conductor + 0xcbdc) != 0) return;
    if (ram.U8(ConductorEntry(conductor, static_cast<int32_t>(index)) + 0x5b7) != 0) return;
    const uint32_t org = ram.U32(conductor), best = ram.U32(org + 0x968);
    if (best != kTimeCap) PushTimeDiff(ram, org, static_cast<int32_t>(index), static_cast<int32_t>(time - best), ext);
}

// 0x0035df00 / 0x0035df70 / 0x003fa228 / 0x003fa238 / 0x003fa248 / 0x003fa2b0
uint8_t TargetCount(const GuestRam& ram, uint32_t c) { return ram.U8(c + 0xf85e); }
uint16_t TargetsHit(const GuestRam& ram, uint32_t c) { return ram.U16(c + 0x1003c); }
uint8_t HoldSeconds(const GuestRam& ram, uint32_t c) { return ram.U8(c + 0xf85c); }
void HoldReset(const GuestRam& ram, uint32_t c) { ram.W16(c + 0x1003e, 0); }
void HoldCount(const GuestRam& ram, uint32_t c) {
    const uint8_t s = HoldSeconds(ram, c);
    if (s == 0) return;
    const int16_t v = ram.S16(c + 0x1003e);
    if (static_cast<int32_t>(v) < static_cast<int32_t>(s) * 0x3c) ram.W16(c + 0x1003e, static_cast<uint16_t>(v + 1));
}
int32_t HoldRemaining(const GuestRam& ram, uint32_t c) {
    const int16_t v = ram.S16(c + 0x1003e);
    if (v == 0) return -1;
    const uint8_t s = HoldSeconds(ram, c);
    if (s == 0) return -1;
    return static_cast<int32_t>(s) - static_cast<int32_t>(v) / 0x3c;
}

uint32_t ClockTime(const GuestRam& ram, uint32_t conductor, uint32_t add, uint32_t entry) {   // divu by 3
    return (ram.U32(conductor + 0xf898) + add) / 3u - ram.U32(entry + 0x718);
}

}  // namespace

int32_t LicenseMedalTime(const GuestRam& ram, uint32_t org, int32_t index) {
    // 0x003c0b88: 1 / 2 / 3 -> 0x00447670 / 0x004476b0 / 0x004476f0 on the race spec org +0x70; else 0
    if (index < 1 || index > 3) return 0;
    const uint32_t spec = ram.U32(org + 0x70);
    const uint32_t m = 0x76u + 2u * static_cast<uint32_t>(index - 1), half = 0x1au + 2u * static_cast<uint32_t>(index - 1);
    const uint32_t t = ram.U8(spec + m) * 60000u + (ram.U8(spec + m + 1) * 0x7cu + ram.U8(spec + m + 1)) * 8u + ram.U16(spec + half);
    return t == 0 ? static_cast<int32_t>(kTimeCap) : static_cast<int32_t>(t);
}

bool LicenseStoppedInZone(const GuestRam& ram, uint32_t entry, uint32_t* fraction) {
    *fraction = 0;
    const uint32_t wheels = SpecWheels(ram, entry);
    uint32_t in = 0;
    for (uint32_t w = 0; w < wheels; ++w)
        if (ram.U8(entry + 0x7eb + 0x34 * w) & 4) ++in;
    if (static_cast<int32_t>(in) < static_cast<int32_t>(wheels)) return false;
    const uint32_t x = ram.U32(entry + 0x648), y = ram.U32(entry + 0x64c), z = ram.U32(entry + 0x650);
    uint32_t s = ee::FpuMul(x, x, nullptr);
    const uint32_t yy = ee::FpuMul(y, y, nullptr), zz = ee::FpuMul(z, z, nullptr);
    s = ee::FpuAdd(s, yy, nullptr);
    s = ee::FpuAdd(s, zz, nullptr);
    s = ee::FpuSqrt(s, nullptr);
    if (ee::FpuLt(kZoneSpeed, s)) return false;
    *fraction = ee::FpuDiv(s, kZoneSpeed, nullptr);
    return true;
}

uint32_t LicenseFinishMode(const GuestRam& ram, uint32_t c, bool alternative) {
    const uint8_t f859 = ram.U8(c + 0xf859);
    if (f859 == 1) return 3;
    if (f859 == 2) return 1;
    if (f859 == 3) return 2;
    const uint8_t mode = ram.U8(c + 0xf81a);
    uint32_t r;
    if (mode < 5) {
        if (mode < 3) r = mode == 1 ? (alternative ? 1u : 2u) : 1u;
        else r = 3;
    } else {
        r = mode == 6 ? 3u : 1u;
    }
    if (TargetCount(ram, c) != 0) r = 2;
    if (ram.U8(c + 0xf858) != 0) r = 3;
    return r;
}

void LicenseFinish(const GuestRam& ram, uint32_t c, uint32_t entry, uint32_t time, SessionExternals& ext) {
    const uint32_t org = ram.U32(c);
    FinishCar(ram, entry, static_cast<int32_t>(LicenseFinishMode(ram, c, false)), ext);
    if (ram.S8(entry + 0x56a) == 2) return;
    ClearRetired(ram, c, ext);
    const uint32_t index = ram.U8(entry + 0x544);
    if (ram.U8(entry + 0x545) == 0) {
        if (ram.U32(org + 0xdc) != 0) return;
        if (ram.U32(org + 0xf0) != 0) {
            PushTyped(ram, org, 5, static_cast<int32_t>(index), 2, ext);
        } else {
            bool found = false;
            uint32_t medal = 0;
            if (ram.U8(c + 0xf858) < 3) {
                for (int32_t i = 0; i < 5; ++i) {   // 0x003c0b80 returns 5
                    if (static_cast<uint32_t>(LicenseMedalTime(ram, org, i)) < time) continue;
                    medal = static_cast<uint32_t>(i + 1);
                    found = true;
                    break;
                }
            } else if (ram.S8(entry + 0x5b3) < 4) {
                medal = static_cast<uint32_t>(ram.S8(entry + 0x5b3) + 1);
                found = true;
            } else {
                medal = 0;
                time = kTimeCap;
            }
            // +0xf85d (target rule 0x00368530) is refused by LicenseJudgeAccepts
            if (found) {
                if (ram.U8(c + 0xcbdc) != 0) PushTyped(ram, org, 5, static_cast<int32_t>(index), 2, ext);
            } else {
                PushTyped(ram, org, 10, static_cast<int32_t>(index), 0, ext);
            }
            if (ram.U8(c + 0xcbdc) == 0) {
                ram.W32(org + 0x88, medal);
                ram.W32(org + 0x8c, time);
                RecordBest(ram, c, index, time, ext);
            }
        }
    }
    if (time == kTimeCap) return;
    if (ram.U8(c + 0xf858) == 0 || ram.U8(c + 0xf81a) == 6) TimeDiff(ram, c, index, time, ext);
    LapEvent(ram, c, static_cast<int32_t>(index), 1, time, ram.U8(entry + 0x5b7), ext);
}

void LicenseFail(const GuestRam& ram, uint32_t c, uint32_t entry, int32_t kind, SessionExternals& ext) {
    if (ram.S8(entry + 0x56a) == 2) return;
    const uint32_t org = ram.U32(c);
    if (kind < 3 || (kind >= 5 && kind != 6)) {
        ClearRetired(ram, c, ext);
        FinishCar(ram, entry, 2, ext);
    } else {
        uint32_t mode = LicenseFinishMode(ram, c, true);
        if (ram.U8(c + 0xf858) == 0 && mode == 3) mode = 1;
        ClearRetired(ram, c, ext);
        FinishCar(ram, entry, static_cast<int32_t>(mode), ext);
    }
    if (ram.U32(org + 0xdc) != 0 || ram.U8(entry + 0x545) != 0 || ram.U32(org + 0xf0) != 0) return;
    PushTyped(ram, org, 10, ram.U8(entry + 0x544), 0, ext);
    if (ram.U8(c + 0xcbdc) != 0) return;
    ram.W32(org + 0x8c, kTimeCap);
    ram.W32(org + 0x88, 0xffffffffu);
}

bool LicenseJudgeAccepts(const GuestRam& ram, uint32_t c, uint32_t entry) {
    if (ram.U32(c + 0x10140) != kVtConductorLicense) return false;
    if (ram.U8(c + 0xf85d) != 0) return false;                       // 0x00368530 target rule
    if (ram.U8(entry + 0x5b6) == 0 && (ram.U8(entry + 0x5b7) & 7) == 0 && ram.U8(c + 0xf81a) == 1 &&
        ram.U32(ram.U32(c) + 0xe0) != 0)
        return false;                                                // ghost mark (vf09 0x003f6140 + 0x00359c10)
    return true;
}

void LicenseJudge(const GuestRam& ram, uint32_t c, uint32_t entry, SessionExternals& ext) {
    if (ram.U8(entry + 0x5b6) != 0) return;
    const uint8_t flags = ram.U8(entry + 0x5b7);
    if (flags & 2) { LicenseFail(ram, c, entry, 3, ext); return; }
    if (flags & 4) { LicenseFail(ram, c, entry, 5, ext); return; }
    if (flags & 1) { LicenseFail(ram, c, entry, 4, ext); return; }
    const uint8_t mode = ram.U8(c + 0xf81a);
    if (mode == 1) {
        uint32_t frac = 0;
        if (LicenseStoppedInZone(ram, entry, &frac)) {
            const uint32_t add = ee::FpuCvtWS(ee::FpuMul(frac, 0x42480000u, nullptr));   // trunc.w.s(frac * 50)
            const uint32_t time = ClockTime(ram, c, add, entry);
            // DynamicsConductorLicense vf06 (slot 0x34) returns 1; the ghost mark needs org +0xe0 (refused above)
            LicenseFinish(ram, c, entry, time, ext);
            return;
        }
    } else if (mode == 6) {
        if (ram.S8(entry + 0x5b3) == 1) LicenseFail(ram, c, entry, 6, ext);
    }
    const uint8_t targets = TargetCount(ram, c);
    if (targets > 0 && TargetsHit(ram, c) == targets) LicenseFinish(ram, c, entry, ClockTime(ram, c, 50, entry), ext);
    if (HoldSeconds(ram, c) == 0) return;
    if (ram.U8(entry + 0x544) != 0) return;
    if (ram.S8(entry + 0x5b3) == 1) HoldCount(ram, c);
    else HoldReset(ram, c);
    if (HoldRemaining(ram, c) == 0) LicenseFinish(ram, c, entry, ClockTime(ram, c, 50, entry), ext);
}

namespace {

// RaceCourse (conductor +0xcbd8 / org +0x80) -> runway of its pack and the event layout (0x00396800, +0xb0)
course::Runway CourseRunwayOf(const GuestRam& ram, uint32_t raceCourse, int32_t* layout) {
    *layout = ram.S32(raceCourse + 0xb0);
    const uint32_t rnw = ram.U32(ram.U32(raceCourse + 4) + 0xdc);
    course::Runway r;
    r.Attach(ram.Ptr(rnw), ram.U32(rnw + 8));
    return r;
}
int32_t Laps(const GuestRam& ram, uint32_t c) { return ram.S32(ram.U32(c)); }   // vf37 0x003f60d0 -> 0x003577f0
int32_t Sectors(const GuestRam& ram, uint32_t c) {                                // vf42 0x0034c250
    int32_t layout;
    const course::Runway r = CourseRunwayOf(ram, ram.U32(c + 0xcbd8), &layout);
    return course::CourseSectorCount(r, layout);
}
bool SplitsFit(const GuestRam& ram, uint32_t c) {                                 // 0x003f6320
    int32_t laps = Laps(ram, c);
    const int32_t sectors = Sectors(ram, c);
    if (laps == 0) laps = 1;
    return laps * sectors < 0x11;
}
// 0x0035e6b0(conductor, entry, split, delta): difference to the session best split org +0x928 + 4 split
void SplitDiff(const GuestRam& ram, uint32_t c, int32_t entry, int32_t split, int32_t delta, SessionExternals& ext) {
    if (ram.U8(c + 0xcbdc) != 0) return;
    if (ram.U8(ConductorEntry(c, entry) + 0x5b7) != 0) return;
    const uint32_t org = ram.U32(c), best = ram.U32(org + 0x928 + 4u * static_cast<uint32_t>(split));
    if (best != kTimeCap) PushTimeDiff(ram, org, entry, static_cast<int32_t>(static_cast<uint32_t>(delta) - best), ext);
}

}  // namespace

uint32_t LicenseQuery34() { return 1; }
uint32_t LicenseQuery3c(const GuestRam& ram, uint32_t c) { return ram.U8(c + 0xf866) == 0 ? 1u : 0u; }
uint32_t LicenseQuery44(const GuestRam& ram, uint32_t c) {
    return ram.U8(c + 0xf81a) == 3 && ram.U8(c + 0xf819) != 1 ? 1u : 0u;
}

int32_t LicenseIndex4c(const GuestRam& ram, uint32_t c, uint32_t entryObject, int32_t which) {
    if (LicenseQuery44(ram, c) == 0) return ram.U8(entryObject + 0x5b8);
    int32_t layout;
    const course::Runway r = CourseRunwayOf(ram, ram.U32(ram.U32(c) + 0x80), &layout);
    const int32_t perLap = static_cast<int32_t>(course::CourseSplitListCount(r, layout, 1)) + 1;   // 0x00359ab8
    const uint32_t v = static_cast<uint32_t>((ram.S16(entryObject + 0x5b0) - 1) * perLap) + ram.U8(entryObject + 0x5b8);
    return static_cast<int32_t>(which == 0 ? v : v - 1);
}

void LicenseSector(const GuestRam& ram, uint32_t c, int32_t entry, int32_t lap, int32_t sector, int32_t,
                   int32_t delta, SessionExternals& ext) {
    const uint32_t e = ConductorEntry(c, entry);
    if (!SplitsFit(ram, c)) return;
    const int32_t split = (lap - 1) * Sectors(ram, c) + sector;
    if (split >= 16) return;
    if (ram.U8(c + 0xf858) != 0 && ram.U8(c + 0xf81a) != 6) return;
    SplitDiff(ram, c, entry, split, delta, ext);
    SectorEvent(ram, c, entry, 1, split, delta, ram.U8(e + 0x5b7), ext);
}

void LicenseFirstLine(const GuestRam& ram, uint32_t c, int32_t entry, int32_t time, SessionExternals& ext) {
    const uint32_t e = ConductorEntry(c, entry);
    if (ram.U8(e + 0x75f) != 0) return;
    if (ram.U8(c + 0xf866) == 0) return;   // 0x003f60e8(conductor + 0xf818)
    ram.W32(e + 0x718, static_cast<uint32_t>(time));
    ext.CarStartLine(e);
    if (entry == 0) PushTyped(ram, ram.U32(c), 4, 0, 0, ext);
}

void LicenseLap(const GuestRam& ram, uint32_t c, int32_t entry, int32_t lap, int32_t time, int32_t delta,
                SessionExternals& ext) {
    const uint32_t e = ConductorEntry(c, entry);
    const uint8_t mode = ram.U8(c + 0xf81a);
    if (mode == 3 || mode == 6) {
        if (Laps(ram, c) == lap) {
            LicenseFinish(ram, c, e, static_cast<uint32_t>(delta), ext);
            ram.W32(e + 0x718, static_cast<uint32_t>(time));
            return;
        }
    } else if (mode == 5) {
        if (Laps(ram, c) != lap) return;
        FinishCar(ram, e, 3, ext);
        ram.W32(e + 0x718, static_cast<uint32_t>(time));
        return;
    }
    int32_t split = lap - 1;
    if (SplitsFit(ram, c)) split = lap * Sectors(ram, c) - 1;
    if (split >= 16) return;
    if (ram.U8(c + 0xf858) != 0 && ram.U8(c + 0xf81a) != 6) return;
    SplitDiff(ram, c, entry, split, delta, ext);
    SectorEvent(ram, c, entry, lap, split, delta, ram.U8(e + 0x5b7), ext);
}

void LicenseStartLine(const GuestRam& ram, uint32_t c, int32_t entry, int32_t time, SessionExternals& ext) {
    ram.W8(ConductorEntry(c, entry) + 0x75f, 0);
    LicenseFirstLine(ram, c, entry, time, ext);   // vt 0xa4 = vf20 0x003f64d0
}

uint32_t LicenseGoal(const GuestRam& ram, uint32_t c, int32_t entry, int32_t time, int32_t delta, SessionExternals& ext) {
    if (ram.U8(c + 0xf81a) != 2) return 0;
    const uint32_t e = ConductorEntry(c, entry);
    LicenseFinish(ram, c, e, static_cast<uint32_t>(delta), ext);
    ram.W32(e + 0x718, static_cast<uint32_t>(time));
    return 1;
}

}  // namespace gt4::game::race
