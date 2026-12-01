#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
// Display event dispatch. External calls must be bound to native implementations by the caller.
#include <initializer_list>
#include "game/race/session_events.h"

namespace gt4::game::race {
void InitializeRaceEventState(const GuestRam& ram, uint32_t race); // 00387c2c..00387c5c, constructor tail
void InitializeArcadeEventState(const GuestRam& ram, uint32_t race); // 00386f4c..00386f54, derived constructor tail
struct DisplayEventExternals : SessionExternals {
    virtual int64_t Call(uint32_t function, std::initializer_list<uint32_t> args) = 0;
    virtual void StartCountdown(uint32_t course, uint32_t secondsBits) = 0; // 0x003973d0(a0, f12)
};

// RaceBase::vf73 0x00389758: age, consume control/music events, notify finished entries.
// sp is the original entry stack pointer; two payload words use sp-64 and sp-60.
bool DispatchRaceEvents(const GuestRam& ram, uint32_t race, uint32_t sp, DisplayEventExternals& ext);
// RaceDisplay::vf36 0x003a0228: once for the player, push finish music and result events.
void DisplayFinishEvent(const GuestRam& ram, uint32_t display, uint32_t org, int32_t entry, int32_t player,
                        DisplayEventExternals& ext);
// RaceDisplay handler 0x0039e9b0: countdown cues, start notifications, finish notifications.
void DispatchDisplayEvents(const GuestRam& ram, uint32_t display, uint32_t sp, DisplayEventExternals& ext);
// Race organization callbacks before and after the physics step.
void StartRaceEvents(const GuestRam& ram, uint32_t org, DisplayEventExternals& ext); // 0x003c0208
void UpdateRaceEvents(const GuestRam& ram, uint32_t org, uint32_t sp, DisplayEventExternals& ext); // 0x003c0310
uint32_t ComputeRacePoints(const GuestRam& ram, uint32_t org, int32_t player, DisplayEventExternals& ext); // 0x003c0ff8
void StoreRacePoints(const GuestRam& ram, uint32_t org, int32_t player, DisplayEventExternals& ext); // 0x003c1220
void NotifyRaceStarted(const GuestRam& ram, uint32_t race, DisplayEventExternals& ext); // 0x00389d48
void PauseRaceEvents(const GuestRam& ram, uint32_t race, DisplayEventExternals& ext); // 0x00389f90
void ResumeRaceEvents(const GuestRam& ram, uint32_t race, DisplayEventExternals& ext); // 0x0038a010
} // namespace gt4::game::race
