#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/display_messages.h"
namespace gt4::game::race {
// 0039bd50: first-frame virtual dispatch, with the standard RaceDisplay notice implementations.
void StartRaceDisplay(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayNoticeExternals &ext);
void ShowDisplayNotification(const GuestRam &ram, uint32_t display, uint32_t text, uint32_t duration,
                             DisplayMessageExternals &ext); // 0039d138
void ShowDisplayVehiclePreview(const GuestRam &ram, uint32_t display, uint32_t sp, uint32_t delay, uint32_t duration,
                               uint32_t rise, uint32_t fall, DisplayNoticeExternals &ext); // 0039c838
void ShowDisplayFreeRunNotice(const GuestRam &ram, uint32_t display, uint32_t sp,
                              DisplayNoticeExternals &ext); // 0039bec8 / 0039c028
void ShowDisplayPointsPreview(const GuestRam &ram, uint32_t display, uint32_t sp, uint32_t delay, uint32_t duration,
                              uint32_t rise, uint32_t fall, DisplayNoticeExternals &ext); // 0039c570
void ShowDisplayCountdownNotice(const GuestRam &ram, uint32_t display, uint32_t sp, bool longIntro,
                                DisplayNoticeExternals &ext); // 0039c188 / 0039c318
} // namespace gt4::game::race
