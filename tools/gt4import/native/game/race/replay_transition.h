#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include <initializer_list>
#include "game/race/session_ram.h"

namespace gt4::game::race {
uint32_t RaceClock(const GuestRam &ram, uint32_t conductor);         // 0x00358440, unsigned DIVU
void SetRaceMode(const GuestRam &ram, uint32_t race, uint32_t mode); // 0x00387cf0
void StoreExitTime(const GuestRam &ram, uint32_t race);              // RaceBase::vf80 0x00389d98
void RequestReplayExit(const GuestRam &ram, uint32_t race);          // RacePS2Base::vf80 0x0033ccf0
bool RequestLicenseExit(const GuestRam &ram, uint32_t race);        // RaceLicense::vf80 003bc530

struct ReplayExternals {
    virtual ~ReplayExternals() = default;
    virtual uint32_t Call(uint32_t function, std::initializer_list<uint32_t> args) = 0;
};
void ScheduleRaceExit(const GuestRam &ram, uint32_t org, uint32_t delay, uint32_t fade); // 003c0f40
uint32_t RemainingRaceExit(const GuestRam &ram, uint32_t org); // 003c0f88, raw EE float
uint32_t RaceExitFactor(const GuestRam &ram, uint32_t org);    // 003c0fb0
void ResetRaceFade(const GuestRam &ram, uint32_t race);       // 0033bff4..0033c09c
void TickRaceFade(const GuestRam &ram, uint32_t race, uint32_t dt); // 0033c7cc..0033c81c
// RacePS2Base vf108 tail: false means no overlay; factor is the raw f12 passed to 003425e0.
bool RaceFadeFactor(const GuestRam &ram, uint32_t race, uint32_t *factor);
uint8_t RaceFadeFix(uint32_t factor); // 004a2808: GS ALPHA FIX, blend (Cd-Cs)*FIX/128+Cs
void TickRaceExit(const GuestRam &ram, uint32_t org, uint32_t dt, ReplayExternals &ext); // 003c04e8
void ReplayExitCountdown(const GuestRam &ram, uint32_t race, ReplayExternals &ext);      // 00387e88
// 00389c38..00389ce0, after the physics/display update and before the camera.
void ReplayFrameProgress(const GuestRam &ram, uint32_t race, uint32_t controller, ReplayExternals &ext);
// RaceArcade::vf74 tail 003d616c..003d6208: recording full or playback EOF.
void ArcadeRecordEnd(const GuestRam &ram, uint32_t race, ReplayExternals &ext);
// RaceFreeRun::vf74 (also inherited by License), toggle before HUD and EOF after HUD.
void FreeRunDisplayToggle(const GuestRam &ram, uint32_t race);
void FreeRunRecordEnd(const GuestRam &ram, uint32_t race, ReplayExternals &ext);
// 0038b0e0..0038b1f8, exit-button branch in replay modes 2/3/4. Active director
// speed changes remain unsupported and return false before writing. Does not handle pause menus.
bool ArcadeReplayExitButton(const GuestRam &ram, uint32_t race);
// 0038aab0 with absent/inactive B-spec director. Refuses active unbound director before writes.
bool ArcadeScheduleExit(const GuestRam &ram, uint32_t race, uint32_t reason, uint32_t delay, uint32_t fade);
// Organization replay preparation. Record/list/car helpers are explicit external boundaries.
void PrepareReplay(const GuestRam &ram, uint32_t organization, uint32_t mode, uint32_t save,
                   ReplayExternals &ext);                                                  // 0x003c08c0
void RestoreReplayEntry(const GuestRam &ram, uint32_t organization, ReplayExternals &ext); // 0x003c0b30
} // namespace gt4::game::race
