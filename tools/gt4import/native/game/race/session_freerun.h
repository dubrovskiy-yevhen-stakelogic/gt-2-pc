#pragma once
// Time trial (Arcade "Time Trial", sequence 11 FUN_00112620) session handlers of CORE.GT4 US 1.01
// (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2), bit for bit (decision D2). The time trial runs RaceFreeRun
// (vtable 0x00680140) with DynamicsConductorFreeRun (vtable 0x00685890, conductor at race +0xf140): the player is
// car 0, the ghost car 1 (two entries, conductor +0xf8a0 == 2). The ghost is the player's best lap replayed:
//   - while the player drives, every lap is recorded: the input stream of RaceInput "0x100" (RaceFreeRun::vf72,
//     race +0xe48c) page 0 (manager +0x148) and, at the lap start, a car snapshot record at the page start
//     (0x003f5820 -> 0x0035ab08: car entry 0x10a0 bytes at +0x54, solver block 0x228 bytes at +0x10f4, fraction
//     +0xc, rest +2, clock phase +3);
//   - a lap faster than the best one (manager +0x144 page, +0x10 lap time) copies the page (0x00426ca0 ->
//     0x00346a90), so the ghost controller (RaceInput "1", race +0xe66c, stream manager +0xd4 on the same page)
//     replays it;
//   - at every lap start (0x003f58b0) car 1 is restored from the best page's snapshot (0x0035aba8), its stream
//     rewound (0x00346b70), and, when its fraction is negative, stepped once alone (0x0034db30(cond, 1)).
// Functions: 0x003f59f8 (vf20, first crossing), 0x003f5b80 (vf21, lap done), 0x003f5eb0 (vf14, start trigger),
// 0x003f58b0 (ghost start), 0x003f5820 (record start), 0x0035ab08 / 0x0035aba8 (snapshot / restore),
// 0x0045cdc8 / 0x0045cf18 (solver block save / restore), 0x0035e740 (lap time difference to the session best).
// docs/research/time_trial_20261018.md.
#include <cstdint>

#include "game/race/replay_transition.h"
#include "game/race/session_events.h"

namespace gt4::game::race {

constexpr uint32_t kVtConductorFreeRun = 0x00685890u;   // DynamicsConductorFreeRun ctor 0x003f54e0
constexpr uint32_t kVtRaceFreeRun = 0x00680140u;        // RaceFreeRun ctor 0x003b9a18 (race +100)

// Calls of the handlers that leave the session layer.
struct FreeRunExternals : SessionExternals {
    virtual void CarStateFinishRace(uint32_t entry) = 0;   // 0x003454a8
    virtual bool GhostCatchUpStep(uint32_t conductor) = 0;   // 0x0034db30(conductor, 1); false = refused
    virtual void Unsupported(const char* what) = 0;          // a path that is not ported was reached
    // callees of 0x003c08c0 (PrepareReplay; native: ReplayBindings, which throws on an unbound call)
    virtual ReplayExternals& Replay() = 0;
};

// RaceFreeRun::vf72 0x003ea970 for which == 0x100 (0x003ea8c8: race +0xe48c, or +0xe84c while race +0xf054 or
// organisation +0xe0 is set) and which == 1 (0x003ea908: +0xe66c / +0xea2c). 0 for another race class.
uint32_t FreeRunInput(const GuestRam& ram, uint32_t race, uint32_t which);

// 0x0035ab08(conductor, record, car index).
void GhostSnapshot(const GuestRam& ram, uint32_t conductor, uint32_t record, uint32_t index);
// 0x0035aba8(conductor, car index, record).
void GhostRestore(const GuestRam& ram, uint32_t conductor, uint32_t index, uint32_t record);
// 0x003f5820($f12 = fraction, controller, car entry, rest).
void GhostRecordStart(const GuestRam& ram, uint32_t frac, uint32_t controller, uint32_t car, uint32_t rest);
// 0x003f58b0($f12 = fraction, ghost controller, ghost car entry, lap). False = the catch-up step refused.
bool GhostStart(const GuestRam& ram, uint32_t frac, uint32_t controller, uint32_t car, int32_t lap, FreeRunExternals& ext);

// DynamicsConductorFreeRun::vf20 0x003f59f8(conductor, entry, time, rest; $f12 = fraction).
bool FreeRunFirstCrossing(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t time, int32_t rest,
                          uint32_t frac, FreeRunExternals& ext);
// DynamicsConductorFreeRun::vf21 0x003f5b80(conductor, entry, lap, sum, time, delta, rest; $f12 = fraction).
bool FreeRunLap(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t sum, int32_t time,
                int32_t delta, int32_t rest, uint32_t frac, FreeRunExternals& ext);
// DynamicsConductorFreeRun::vf14 0x003f5eb0(conductor): car 0's start countdown +0x694 (0x003f37c0); at 1 -> 0 the
// car starts (0x00345228) and typed event 4 is pushed.
void FreeRunStartTrigger(const GuestRam& ram, uint32_t conductor, FreeRunExternals& ext);

} // namespace gt4::game::race
