#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/display_messages.h"
#include <functional>
namespace gt4::game::race {
void SyncRaceDisplayStatus(const GuestRam &ram, uint32_t race, const std::function<void()> &buttons = {});
// 0038af80..0038b0bc: pit/penalty message, music notice, buttons, visibility.
void SyncRaceDisplayCamera(const GuestRam &ram, uint32_t race); // 003d5ff8 camera/display prefix, before vf02
void StepRaceDisplay(const GuestRam &ram, uint32_t display, uint32_t dt, uint32_t sp,
                     DisplayNoticeExternals &ext); // 0039dbb8
} // namespace gt4::game::race
