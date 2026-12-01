#include "game/race/session_host.h"
#include "game/race/license_judge.h"

namespace gt4::game::race {

namespace {
constexpr uint32_t kTimeCap = 359999999u;

course::Runway RunwayOf(const GuestRam& ram, uint32_t raceCourse, int32_t* layout) {
    *layout = ram.S32(raceCourse + 0xb0);
    const uint32_t rnw = ram.U32(ram.U32(raceCourse + 4) + 0xdc);   // 0x00396800: *(pack + 0xdc)
    course::Runway r;
    r.Attach(ram.Ptr(rnw), ram.U32(rnw + 8));
    return r;
}
} // namespace

course::RaceProgress LoadProgress(const GuestRam& ram, uint32_t e) {
    course::RaceProgress p{};
    p.ghostMask = ram.U32(e + 0x568);
    p.distance = ram.U32(e + 0x5a8);
    p.lap = ram.S16(e + 0x5b0);
    p.sector = ram.U8(e + 0x5b2);
    p.reverseLaps = ram.U8(e + 0x5b4);
    p.frozen = ram.U8(e + 0x5b6);
    p.ghostSplit = ram.U8(e + 0x5b8);
    p.flag6c5 = ram.U8(e + 0x6c5);
    p.timeOffset = ram.S32(e + 0x718);
    p.speed = ram.U32(e + 0x754);
    p.startState = ram.U8(e + 0x75f);
    p.odometer = ram.U32(e + 0x99c);
    return p;
}

void StoreProgress(const GuestRam& ram, uint32_t e, const course::RaceProgress& p) {
    ram.W32(e + 0x568, p.ghostMask);
    ram.W32(e + 0x5a8, p.distance);
    ram.W16(e + 0x5b0, static_cast<uint16_t>(p.lap));
    ram.W8(e + 0x5b2, p.sector);
    ram.W8(e + 0x5b4, p.reverseLaps);
    ram.W8(e + 0x5b6, p.frozen);
    ram.W8(e + 0x5b8, p.ghostSplit);
    ram.W8(e + 0x6c5, p.flag6c5);
    ram.W32(e + 0x718, static_cast<uint32_t>(p.timeOffset));
    ram.W32(e + 0x754, p.speed);
    ram.W8(e + 0x75f, p.startState);
    ram.W32(e + 0x99c, p.odometer);
}

SessionHost::SessionHost(const GuestRam& ram, uint32_t conductor, ConductorKind kind, SessionHostExternals& ext)
    : ram_(ram), conductor_(conductor), kind_(kind), ext_(ext) {}

course::Runway SessionHost::CourseRunway(int32_t* layout) const {
    return RunwayOf(ram_, ram_.U32(conductor_ + 0xcbd8), layout);
}

uint32_t SessionHost::SectorSplit(uint8_t sector) {
    int32_t layout;
    const course::Runway r = CourseRunway(&layout);
    return course::CourseSectorSplit(r, layout, sector);
}

uint32_t SessionHost::StartDistance() {
    int32_t layout;
    const course::Runway r = CourseRunway(&layout);
    return course::CourseStartDistance(r, layout);
}

uint32_t SessionHost::GoalDistance() {
    int32_t layout;
    const course::Runway r = CourseRunway(&layout);
    return course::CourseGoalDistance(r, layout);
}

uint32_t SessionHost::Length() {
    int32_t layout;
    const course::Runway r = CourseRunway(&layout);
    return course::CourseLength(r);
}

int32_t SessionHost::SectorCount() {
    int32_t layout;
    const course::Runway r = CourseRunway(&layout);
    return course::CourseSectorCount(r, layout);
}

int32_t SessionHost::FrameBase() { return ram_.S32(conductor_ + 0xf898); }

int32_t SessionHost::Time(int entry) {
    // SinglePlayer: DynamicsConductor::vf16 0x00358260 returns 0; FreeRun::vf16 0x003f5750 reads +0x10148 + 4e
    if (kind_ != ConductorKind::FreeRun) return 0;
    return ram_.S32(conductor_ + 0x10148 + 4 * static_cast<uint32_t>(entry));
}

uint32_t SessionHost::Query34() { return kind_ != ConductorKind::SinglePlayer ? 1u : 0u; }
uint32_t SessionHost::Query3c() {
    return kind_ == ConductorKind::License ? LicenseQuery3c(ram_, conductor_) : 0;
}
uint32_t SessionHost::Query44() {
    return kind_ == ConductorKind::License ? LicenseQuery44(ram_, conductor_) : 0;
}

int32_t SessionHost::Index4c(int entry, int which) {   // 0x00359b58 / 0x003f6140
    Sync sync(*this);
    if (kind_ == ConductorKind::License)
        return LicenseIndex4c(ram_, conductor_, ConductorEntry(conductor_, entry), which);
    return ram_.U8(ConductorEntry(conductor_, entry) + 0x5b8);
}

void SessionHost::Checkpoint94(int entry, int32_t lap, uint32_t sector, int32_t time, int32_t) {
    Sync sync(*this);
    // SinglePlayer vf18 0x003478e8 -> 0x003578b0; FreeRun keeps DynamicsConductor::vf18 0x00357b08 (empty)
    if (kind_ == ConductorKind::SinglePlayer)
        RecordCheckpoint(ram_, conductor_, entry, lap, static_cast<int32_t>(sector), static_cast<uint32_t>(time), *this);
}

void SessionHost::Sector9c(int entry, int32_t lap, uint32_t sector, int32_t, int32_t time, int32_t delta) {
    Sync sync(*this);
    if (kind_ == ConductorKind::License) {
        LicenseSector(ram_, conductor_, entry, lap, static_cast<int32_t>(sector), time, delta, ext_);
        return;
    }
    if (kind_ == ConductorKind::FreeRun && ram_.U8(conductor_ + 0xcbdc) == 0 &&
        ram_.U8(ConductorEntry(conductor_, entry) + 0x5b7) == 0) {
        // 0x0035e6b0: difference to the best split time of this sector (race + 0x928 + 4 * sector)
        const uint32_t race = ram_.U32(conductor_);
        const uint32_t best = ram_.U32(race + 0x928 + 4 * sector);
        if (best != kTimeCap) PushTimeDiff(ram_, race, entry, static_cast<int32_t>(static_cast<uint32_t>(delta) - best), ext_);
    }
    SectorCrossed(ram_, conductor_, entry, lap, static_cast<int32_t>(sector), time, delta, ext_);
}

void SessionHost::FirstLineA4(uint32_t frac, int entry, int32_t time, int32_t rest) {
    Sync sync(*this);
    if (kind_ == ConductorKind::SinglePlayer) FirstCrossingSinglePlayer(ram_, conductor_, entry, ext_);
    else if (kind_ == ConductorKind::License) LicenseFirstLine(ram_, conductor_, entry, time, ext_);
    else ext_.FreeRunFirstCrossing(entry, time, rest, frac);
}

void SessionHost::LapAc(uint32_t frac, int entry, int32_t lap, int32_t sum, int32_t time, int32_t delta, int32_t rest) {
    Sync sync(*this);
    if (kind_ == ConductorKind::SinglePlayer) LapCompleted(ram_, conductor_, entry, lap, time, delta, *this, ext_);
    else if (kind_ == ConductorKind::License) LicenseLap(ram_, conductor_, entry, lap, time, delta, ext_);
    else ext_.FreeRunLap(entry, lap, sum, time, delta, rest, frac);
}

uint32_t SessionHost::GoalLineBc(int entry, int32_t lap, int32_t, int32_t time, int32_t delta) {
    Sync sync(*this);
    if (kind_ == ConductorKind::License) return LicenseGoal(ram_, conductor_, entry, time, delta, ext_);
    return GoalReached(ram_, conductor_, entry, lap, time, delta, ext_);
}

void SessionHost::StartLineB4(uint32_t, int entry, int32_t time, int32_t) {
    Sync sync(*this);
    if (kind_ == ConductorKind::License) LicenseStartLine(ram_, conductor_, entry, time, ext_);
}

uint32_t SessionHost::GhostEnabled() { return ram_.U32(ram_.U32(conductor_) + 0xe0); }
uint32_t SessionHost::GhostRecording() { return ram_.U32(ram_.U32(conductor_) + 0xe4); }

uint32_t SessionHost::GhostSplit(uint8_t index) {
    // 0x00359ad8 -> 0x003c0098: split list 1 of the race object's RaceCourse (race + 0x80)
    int32_t layout;
    const course::Runway r = RunwayOf(ram_, ram_.U32(ram_.U32(conductor_) + 0x80), &layout);
    return course::CourseSplit(r, layout, index, 1);
}

void SessionHost::GhostMark(int entry, int32_t index, int32_t delta, uint32_t recording) {
    Sync sync(*this);
    // 0x00359c10(entry, index, delta, recording)
    const uint32_t ent = ConductorEntry(conductor_, entry);
    PushEvent(ram_, ram_.U32(ent) + kEventListOffset, 0xf, ram_.U8(ent + 0x544), 0, ext_);
    if (recording == 0) return;
    const uint32_t owner = ram_.U32(ent + 0xc);
    const uint32_t rec = ram_.U32(owner + 0x14c) + static_cast<uint32_t>(index) * 0x14f4u;
    ram_.W32(rec + 16, static_cast<uint32_t>(delta));
    ram_.W32(rec + 8, ram_.U32(owner + 0x11c) - ram_.U32(rec + 4));
}

void SessionHost::GhostRecord(uint32_t f12, uint32_t, uint32_t, int entry, int32_t index, int32_t rest) {
    Sync sync(*this);
    // 0x00359b60(f12 = fraction, entry, index, rest)
    const uint32_t ent = ConductorEntry(conductor_, entry);
    const uint32_t owner = ram_.U32(ent + 0xc);
    const uint32_t records = ram_.U32(owner + 0x14c);
    const uint32_t rec = records + static_cast<uint32_t>(index) * 0x14f4u;
    uint32_t t = ram_.U32(owner + 0x11c);
    if (ram_.S32(owner + 0xd8) == 2 && index != 0) t -= ram_.U32(records + 4);
    const uint32_t c = ram_.U32(ent + 4);
    ext_.GhostSnapshot(c, rec, ram_.U8(ent + 0x544));
    ram_.W32(rec + 12, f12);
    ram_.W8(rec + 2, static_cast<uint8_t>(rest));
    ram_.W32(rec + 4, t);
    ram_.W8(rec + 3, static_cast<uint8_t>((ram_.U32(c + 0xf898) + 50u) % 3u));   // 0x00358468 (divu)
}

int32_t SessionHost::TotalLaps() {
    // SinglePlayer: DynamicsConductor::vf37 0x003577f0 = *(s32*)race; FreeRun::vf37 0x003f56f8 = 0
    return kind_ != ConductorKind::FreeRun ? ram_.S32(ram_.U32(conductor_)) : 0;
}

void SessionHost::LapDiff(int entry, int32_t laps) { PushLapDiff(ram_, conductor_, entry, laps, ext_); }
void SessionHost::TimeDiffToLeader(int entry, int32_t delta) { PushTimeDiff(ram_, ram_.U32(conductor_), entry, delta, ext_); }
void SessionHost::TimeDiffToSecond(int leader, int32_t delta) { PushTimeDiff(ram_, ram_.U32(conductor_), leader, delta, ext_); }

} // namespace gt4::game::race
