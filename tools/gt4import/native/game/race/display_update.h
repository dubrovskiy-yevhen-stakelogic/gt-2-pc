#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/display_messages.h"
namespace gt4::game::race {
void ShowDisplayDrivingNotice(const GuestRam &ram, uint32_t display, uint32_t state, DisplayMessageExternals &ext); // 0039d7c8
void UpdateDisplayPenaltyNotice(const GuestRam &ram, uint32_t display, uint32_t car, uint32_t sp,
                                DisplayNoticeExternals &ext); // 0039d6d8
void RefreshDisplayPlayer(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayMessageExternals &ext); // 0039bbe0
void RefreshDisplayChanges(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayMessageExternals &ext); // 0039ec40
void UpdateDisplayReplayState(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext); // 0039ee78
void ShowDisplaySystemNotice(const GuestRam &ram, uint32_t display, uint32_t text, uint32_t background,
                             uint32_t foreground, uint32_t duration, DisplayMessageExternals &ext); // 0039f018
void StepDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t dt); // 003a4aa8
void StepDisplayQueue(const GuestRam &ram, uint32_t queue, uint32_t dt); // 003a4fc8
void StepDisplayIcon(const GuestRam &ram, uint32_t icon, uint32_t dt); // 003a6638
void StepDisplayTooltip(const GuestRam &ram, uint32_t tooltip, uint32_t dt); // 003adfd8
void StepDisplayCountdown(const GuestRam &ram, uint32_t countdown); // 003a39b0, fixed 1/60 second
void StepDisplayMusic(const GuestRam &ram, uint32_t music, uint32_t dt); // 003ae330
void StepDisplayMinimap(const GuestRam &ram, uint32_t minimap, uint32_t dt); // 003bee58
uint32_t DisplayBestLapTime(const GuestRam &ram, uint32_t display, uint32_t entry); // 0039f160
void UpdateDisplayTimes(const GuestRam &ram, uint32_t display, uint32_t entry); // 0039ecd0
void UpdateDisplayRank(const GuestRam &ram, uint32_t display, uint32_t organization, uint32_t dt); // 0039ee10
void SetDisplayActive(const GuestRam &ram, uint32_t display, uint32_t active, uint32_t duration); // 0039cda8
void ShowDisplayFlagNotice(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext);  // 003a1330
void ShowDisplaySelectedCar(const GuestRam &ram, uint32_t display, uint32_t sp,
                            DisplayMessageExternals &ext);                           // 0039cfd8
void FormatDisplayTime(const GuestRam &ram, uint32_t output, uint32_t milliseconds); // 003aff38
void FormatDisplayLongTime(const GuestRam& ram, uint32_t output, uint32_t milliseconds); // 003b00a8
void FormatDisplaySpeed(const GuestRam &ram, uint32_t output, uint32_t speed);       // 003b0230, EE float bits
void ShowDisplayLapTime(const GuestRam &ram, uint32_t display, uint32_t lap, uint32_t time, uint32_t sp,
                        DisplayNoticeExternals &ext); // 003a0a78
void ShowDisplayCheckpointTime(const GuestRam &ram, uint32_t display, uint32_t checkpoint, uint32_t time, uint32_t sp,
                               DisplayNoticeExternals &ext); // 003a0c30
void ProcessDisplayLapTimeEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                 uint32_t sp, DisplayNoticeExternals &ext); // 0039f200
void ProcessDisplayCheckpointEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                    uint32_t sp, DisplayNoticeExternals &ext); // 0039f368
void ShowDisplayLapGap(const GuestRam &ram, uint32_t display, int32_t gap, int32_t other, uint32_t sp,
                       DisplayNoticeExternals &ext); // 003a0e40
void ShowDisplayTimeGap(const GuestRam &ram, uint32_t display, int32_t gap, int32_t other, uint32_t color, uint32_t sp,
                        DisplayMessageExternals &ext); // 003a1098
void ProcessDisplayLapGapEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                uint32_t sp, DisplayNoticeExternals &ext); // 003a0308
void ProcessDisplayTimeGapEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                 uint32_t sp, DisplayMessageExternals &ext); // 003a04b0
void ShowDisplaySpeed(const GuestRam &ram, uint32_t display, uint32_t speed, uint32_t sp,
                      DisplayMessageExternals &ext); // 003a12a0
void ProcessDisplaySpeedEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                               uint32_t sp, DisplayMessageExternals &ext); // 003a0600
void ProcessDisplayInformationEvents(const GuestRam &ram, uint32_t display, uint32_t organization, uint32_t sp,
                                     DisplayNoticeExternals &ext); // 003a06b0
void ProcessDisplayMessageEvents(const GuestRam &ram, uint32_t display, uint32_t organization, uint32_t sp,
                                 DisplayMessageExternals &ext); // 003a0900
} // namespace gt4::game::race
