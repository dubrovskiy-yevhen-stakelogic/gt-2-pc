#include "game/race/session_finish.h"

namespace gt4::game::race {

namespace {

// 0x0035e3f8(race, conductor): events are not recorded for replay / demo playback.
bool PlaybackOrDemo(const GuestRam& ram, uint32_t race, uint32_t conductor) {
    if (ram.U8(conductor + 0xcbdc) != 0) return true;
    if (ram.U32(race + 0xec) != 0) return true;
    return ram.U32(race + 0xdc) != 0;
}

// Entry information object of entry e: (*(race + 0x60) + 8)[e].
uint32_t EntryInfo(const GuestRam& ram, uint32_t race, int32_t e) {
    return ram.U32(ram.U32(ram.U32(race + 0x60) + 8) + 4 * static_cast<uint32_t>(e));
}

// 0x00363528: clears the course-out state.
void ClearCourseOut(const GuestRam& ram, uint32_t entry) {
    ram.W8(entry + 0x5ba, 0);
    ram.W8(entry + 0x5b7, 0);
}

// 0x0034c0a0(conductor, seconds): in mode 4 arms the end countdown (+0xcbf4 = seconds * 60 + 1 frames).
void ArmCountdown(const GuestRam& ram, uint32_t conductor, int16_t seconds) {
    if (ram.U8(conductor + 0xcbdc) == 4) ram.W16(conductor + 0xcbf4, static_cast<uint16_t>(seconds * 0x3c + 1));
}

} // namespace

void SectorEvent(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lapMinus1, int32_t sector,
                 int32_t time, int32_t flag, SessionExternals& ext) {
    const uint32_t ent = ConductorEntry(conductor, entry);
    if (ram.U8(ent + 0x545) != 0 || ram.U8(ent + 0x736) != 0) return;
    const uint32_t race = ram.U32(conductor);
    const bool record = !PlaybackOrDemo(ram, race, conductor);
    if (ram.U32(race + 0xdc) == 0) {
        PushEvent(ram, race + kEventListOffset, 0xe, PayloadCheckPoint(entry, lapMinus1, sector, ent), 2, ext);
        PushEvent(ram, race + kEventListOffset, 0x10,
                  PayloadDiff(entry, static_cast<int32_t>(ClampGeneralTime(static_cast<uint32_t>(time))), 0), 2, ext);
    }
    if (flag == 0 && record) SplitRecordSector(ram, race, entry, static_cast<uint32_t>(sector), static_cast<uint32_t>(time));
}

void LapEvent(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, uint32_t lapTime, int32_t flag,
              SessionExternals& ext) {
    const uint32_t ent = ConductorEntry(conductor, entry);
    EntryBestLap(ram, ent, lapTime);
    if (ram.U8(ent + 0x545) != 0 || ram.U8(ent + 0x736) != 0) return;
    const uint32_t race = ram.U32(conductor);
    const bool record = !PlaybackOrDemo(ram, race, conductor);
    if (ram.U32(race + 0xdc) == 0) {
        PushEvent(ram, race + kEventListOffset, 0xd, PayloadLapTime(entry, lap, ent), 2, ext);
        PushEvent(ram, race + kEventListOffset, 0x10,
                  PayloadDiff(entry, static_cast<int32_t>(ClampGeneralTime(lapTime)), 0), 2, ext);
    }
    if (!record) return;
    LapHistoryAdd(ram, EntryInfo(ram, race, entry) + 0x1a0, lapTime);
    if (flag != 0) return;
    BestLapStore(ram, EntryInfo(ram, race, entry) + 0x11e0, lapTime);
    SplitRecordLap(ram, race, entry, lapTime, 1);
}

void SectorCrossed(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t sector, int32_t time,
                   int32_t delta, SessionExternals& ext) {
    (void)time;   // passed on in t0 and not read by 0x0035e428
    const uint32_t ent = ConductorEntry(conductor, entry);
    SectorEvent(ram, conductor, entry, lap - 1, sector, delta, ram.U8(ent + 0x5b7), ext);
}

bool TimeLimitReached(const GuestRam& ram, uint32_t conductor, uint32_t time) {
    const uint32_t limit = static_cast<uint32_t>(ram.U16(conductor + 0xf850)) * 60000u;
    return limit != 0 && limit <= time;
}

void LapCompleted(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t oldLap, int32_t time,
                  int32_t delta, FinishHost& host, SessionExternals& ext) {
    const uint32_t ent = ConductorEntry(conductor, entry);
    LapEvent(ram, conductor, entry, oldLap, static_cast<uint32_t>(delta), ram.U8(ent + 0x5b7), ext);
    const int32_t laps = host.TotalLaps();
    const int32_t lead = ram.S32(conductor + 0xf8a4);
    bool finish = ram.U8(ConductorEntry(conductor, lead) + 0x5b6) != 0;
    if (laps != 0 && oldLap == laps) finish = true;
    if (TimeLimitReached(ram, conductor, static_cast<uint32_t>(time)) && ram.S32(conductor + 0xf8a4) == entry) finish = true;
    if (finish) {
        PushTyped(ram, ram.U32(conductor), 5, entry, 2, ext);
        FinishCar(ram, ConductorEntry(conductor, entry), 3, ext);
        if (entry == 0) ArmCountdown(ram, conductor, 3);
    }
    ClearCourseOut(ram, ent);
    ram.W32(ent + 0x718, static_cast<uint32_t>(time));
}

uint32_t GoalReached(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t time, int32_t delta,
                     SessionExternals& ext) {
    if (ram.U8(conductor + 0xcbde) != 1 && ram.U8(conductor + 0xf81a) != 2) return 0;
    const uint32_t ent = ConductorEntry(conductor, entry);
    LapEvent(ram, conductor, entry, lap, static_cast<uint32_t>(delta), ram.U8(ent + 0x5b7), ext);
    PushTyped(ram, ram.U32(conductor), 5, entry, 2, ext);
    FinishCar(ram, ent, 3, ext);
    if (entry == 0) ArmCountdown(ram, conductor, 3);
    ClearCourseOut(ram, ent);
    ram.W32(ent + 0x718, static_cast<uint32_t>(time));
    return 1;
}

void FirstCrossingSinglePlayer(const GuestRam& ram, uint32_t conductor, int32_t entry, SessionExternals& ext) {
    const uint32_t race = ram.U32(conductor);
    const uint32_t ent = ConductorEntry(conductor, entry);
    if (ram.U8(ent + 0x56b) == 1) {
        ext.CarStartLine(ent);
        ram.W16(ent + 0x694, 0);   // 0x003f37b8
        if (entry == 0) PushTyped(ram, race, 4, 0, 0, ext);
    }
    ram.W8(conductor + 0xcbe4, 0);
}

void FinishCar(const GuestRam& ram, uint32_t entry, int32_t mode, SessionExternals& ext) {
    int32_t m = mode;
    if (mode == 4) m = (ram.U8(entry + 0x5b5) >> 3) & 2;
    if (ram.U8(entry + 0x5b6) == 0) {
        ram.W8(entry + 0x5b6, 1);
        if (static_cast<uint8_t>(ram.U8(entry + 0x56b) - 2) < 3) return;
    }
    if (ram.S8(entry + 0x56a) == 0) {
        ext.CarControlReset(entry);
        ext.CarControlSelect(entry, ram.U8(ram.U32(entry + 0x10) + 0x31));
    }
    const uint32_t c = ram.U32(entry + 4);
    const int32_t raceMode = ram.U8(c + 0xcbde);
    int32_t v = raceMode;
    if (m != 0) v = m;
    if (raceMode == 1) m = v;
    if (m == 1) ext.CarStateRetire(entry);
    else if (m < 2) ext.CarStateDefault(entry);
    else if (m == 2) ext.CarStateMode2(entry);
    else if (m == 3) ext.CarStateFinish(entry);
    else ext.CarStateDefault(entry);
}

void CourseOutRule(const GuestRam& ram, uint32_t entry, uint32_t zoneWheels, uint32_t offTrackWheels,
                   CourseOutRules& rules) {
    if (ram.U8(entry + 0x5b7) != 0 || ram.S8(entry + 0x56a) != 0) return;
    const uint32_t spec = 0x00620478u + 84u * ram.U8(ram.U32(entry + 0x10) + 0x30);
    const uint32_t wheels = ram.U8(spec + 1);
    int32_t penalty = 0;
    const bool zone = zoneWheels == wheels;
    if (zone) {
        const int32_t v = rules.ZoneRule();
        penalty = 0 < v ? v : 0;
    }
    if (offTrackWheels == wheels) {
        const int32_t v = rules.OffTrackRule();
        if (penalty < v) penalty = v;
    }
    if (penalty == 1) ram.W8(entry + 0x5ba, static_cast<uint8_t>(ram.U8(entry + 0x5ba) + 1));
    else if (penalty == 2) ram.W8(entry + 0x5ba, 0xff);
    else ram.W8(entry + 0x5ba, 0);
    if (ram.U8(entry + 0x5ba) != 0) ram.W8(entry + 0x5b7, zone ? 4 : 2);
}

} // namespace gt4::game::race
