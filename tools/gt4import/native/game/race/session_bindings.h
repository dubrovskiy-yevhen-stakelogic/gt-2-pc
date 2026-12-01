#pragma once
#include "game/race/session_ram.h"
#include <functional>
namespace gt4::game::race {
struct RaceMusicExternals;
struct DisplayNoticeExternals;
// 003c0208 with native course texture countdown and single-threaded interrupt guards.
// Requires an unlocked queue and enabled interrupts at entry; refuses a locked queue before writes.
bool StartRaceEventsNative(const GuestRam &ram, uint32_t organization);
// Returns the original dispatcher keep-running flag. Throws on an unknown callback/locked queue;
// nested refusals may already have mutated RAM, so callers must abandon that frame image.
bool DispatchRaceEventsNative(const GuestRam &ram, uint32_t race, uint32_t sp, RaceMusicExternals &music);
void DispatchDisplayEventsNative(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayNoticeExternals &resources);
void PushDisplayInformationNative(const GuestRam &ram, uint32_t display); // 0039cc98
void EndDisplayEventsNative(const GuestRam &ram, uint32_t organization,
                            const std::function<void(uint32_t)> &sound); // 0039da80, sound boundary 00393428(id,64,1,1)
} // namespace gt4::game::race
