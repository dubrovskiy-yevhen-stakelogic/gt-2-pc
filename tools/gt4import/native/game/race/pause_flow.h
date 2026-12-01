#pragma once
#include "game/strobe/properties.h"

namespace gt4::game::race {
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
void SimplePauseConstruct(const GuestRam &ram, uint32_t self);                      // 003c39d0
uint32_t SimplePauseFrame(const GuestRam &ram, uint32_t self, uint32_t controller); // 003c3a90
struct PauseDrawTarget {
    virtual ~PauseDrawTarget()=default;
    // Graphics/font/localization boundaries; 004a2808 has raw f12 as the second word.
    virtual uint32_t Invoke(uint32_t function,std::initializer_list<uint32_t> args)=0;
};
void DrawSimplePause(const GuestRam &ram,uint32_t viewport,PauseDrawTarget &target); // 003c3b08
// RaceArcade vf150/vf151. Sound virtuals and the course animation transition are
// explicit external calls; callers must bind them before product integration.
void EnterRacePause(const GuestRam &ram, uint32_t race, uint32_t pause, uint32_t sp,
                    strobe::PropertyExternals &ext); // 0038b428
void LeaveRacePause(const GuestRam &ram, uint32_t race, uint32_t sp,
                    strobe::PropertyExternals &ext); // 0038b4b8
// 00396a90 / 00397638 / 00457400 with the standard course clock callbacks
// 00396278 and 00396288. Unknown callbacks are refused before writes.
bool SetCoursePaused(const GuestRam &ram, uint32_t coursePack, bool paused);
void PausedRaceFrame(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext); // 0038b2b0
bool RacePauseButtons(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext); // 0038b0e0
bool TogglePausedRaceHud(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext); // 0038bb60
bool ReplayPauseButtons(const GuestRam &ram, uint32_t race, uint32_t sp,
                        strobe::PropertyExternals &ext);               // 0038b0e0, modes 2..4
void PauseConstruct(const GuestRam &ram, uint32_t self);               // 003c2d80, RacePause
void PauseLimit(const GuestRam &ram, uint32_t self, uint32_t seconds); // 003c6570
bool PauseTimedOut(const GuestRam &ram, uint32_t self);                // 003c6598
void PauseInitialize(const GuestRam &ram, uint32_t self, uint32_t sp, strobe::PropertyExternals &ext); // 003c2fc0
void PauseStop(const GuestRam &ram, uint32_t self, uint32_t sp, strobe::PropertyExternals &ext);       // 003c3048
uint32_t PauseFrame(const GuestRam &ram, uint32_t self, uint32_t controller, uint32_t organization, uint32_t sp,
                    strobe::PropertyExternals &ext); // 003c3820
uint32_t PauseCommand(const GuestRam &ram, uint32_t output, uint32_t self, uint32_t method, uint32_t argc,
                      uint32_t stack, uint32_t sp, strobe::PropertyExternals &ext); // 003c3260
} // namespace gt4::game::race
