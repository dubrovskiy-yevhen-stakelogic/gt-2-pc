#pragma once
// Sector / lap / goal handlers of the race session (CORE.GT4 US 1.01, decision D2): what the DynamicsConductor
// vtable slots called by the progress evaluation 0x00358608 do in the arcade single race
// (DynamicsConductorSinglePlayer) - display events, lap records, finish detection and the car finish state.
//   0x0035e428 sector event (CheckPoint + GeneralTime events, replay sector record)
//   0x0035e550 lap event (best lap, LapTime + GeneralTime events, lap history, best-lap store, replay lap record)
//   0x00357b10 DynamicsConductor::vf19 (slot 0x9c)    0x00357b98 DynamicsConductor::vf21 (slot 0xac, lap done)
//   0x00357d00 DynamicsConductor::vf23 (slot 0xbc, goal line)    0x00347928 DynamicsConductorSinglePlayer::vf20
//   (slot 0xa4, first crossing)    0x00343d78 car finish (+0x5b6) and state change    0x0034c158 time limit
// docs/research/race_session.md; verified by gt4verify rows session_*.
#include <cstdint>

#include "game/race/session_events.h"

namespace gt4::game::race {

struct FinishHost {
    virtual ~FinishHost() = default;
    virtual int32_t TotalLaps() = 0;   // vt 0x12c (vf37): SinglePlayer = *(s32*)race, FreeRun = 0
};

// 0x0035e428(conductor, entry, lap - 1, sector, -, time, flag). `time` is t1, `flag` t2 (entry +0x5b7).
void SectorEvent(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lapMinus1, int32_t sector,
                 int32_t time, int32_t flag, SessionExternals& ext);
// 0x0035e550(conductor, entry, lap, -, lapTime, flag).
void LapEvent(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, uint32_t lapTime, int32_t flag,
              SessionExternals& ext);

// vt 0x9c: (conductor, entry, lap, sector, sum, time, delta).
void SectorCrossed(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t sector, int32_t time,
                   int32_t delta, SessionExternals& ext);
// vt 0xac: (conductor, entry, oldLap, sum, time, delta) - lap completed, finish detection.
void LapCompleted(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t oldLap, int32_t time,
                  int32_t delta, FinishHost& host, SessionExternals& ext);
// vt 0xbc: (conductor, entry, lap, sum, time, delta) - goal line of a point-to-point layout. Returns v0.
uint32_t GoalReached(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t time, int32_t delta,
                     SessionExternals& ext);
// SinglePlayer vt 0xa4: (conductor, entry, ...) - first crossing of the line (race start).
void FirstCrossingSinglePlayer(const GuestRam& ram, uint32_t conductor, int32_t entry, SessionExternals& ext);

// 0x00343d78(entry, mode).
void FinishCar(const GuestRam& ram, uint32_t entry, int32_t mode, SessionExternals& ext);
// DynamicsConductor::vf49 0x0035fa98(conductor, entry, wheels on attribute-bit-0 triangles, wheels off track): the
// licence / mission / time-trial course-out rule (docs/formats/crs.md, surface ids). `zoneRule` / `offTrackRule`
// are vt 0x174 / 0x17c (FreeRun 1 / 0, License 1 / mode-dependent, base 0 / 0). The wheel count comes from the
// car spec table entry 0x00359538 (0x00620478 + 84 * byte(*(entry+0x10) + 0x30), byte +1).
struct CourseOutRules {
    virtual ~CourseOutRules() = default;
    virtual int32_t ZoneRule() = 0;       // vt 0x174 (vf46)
    virtual int32_t OffTrackRule() = 0;   // vt 0x17c (vf47)
};
void CourseOutRule(const GuestRam& ram, uint32_t entry, uint32_t zoneWheels, uint32_t offTrackWheels,
                   CourseOutRules& rules);

// 0x0034c158(conductor, time): time limit (u16 conductor +0xf850 minutes) reached.
bool TimeLimitReached(const GuestRam& ram, uint32_t conductor, uint32_t time);

} // namespace gt4::game::race
