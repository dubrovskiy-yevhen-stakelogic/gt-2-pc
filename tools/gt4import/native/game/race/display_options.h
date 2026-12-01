#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/session_ram.h"
namespace gt4::game::race {
struct DisplayMessageExternals;
void SetDisplayPlayerIndex(const GuestRam &ram, uint32_t display, int32_t index);                          // 0039cdf0
void SetDisplayVerticalOffset(const GuestRam &ram, uint32_t display, uint32_t offset);                     // 003a2270
void ResetDisplayLapTimes(const GuestRam &ram, uint32_t object);                                           // 003a4650
void ResetDisplayMtr(const GuestRam &ram, uint32_t object);                                                // 003ad580
void ResetDisplayTooltip(const GuestRam &ram, uint32_t object, DisplayMessageExternals &ext);              // 003adf00
void SetDisplayTooltipVisible(const GuestRam &ram, uint32_t object, uint32_t visible);                     // 003ae2b8
void SetDisplayPicture(const GuestRam &ram, uint32_t object, uint32_t name, DisplayMessageExternals &ext); // 003aecb0
int32_t FindDisplayCarType(const GuestRam &ram, uint32_t display, int32_t type);                           // 0039f0c0
void SelectDisplayAILabel(const GuestRam &ram, uint32_t display, int32_t index);                           // 003a0a20
void InitializeDisplayAILabel(const GuestRam &ram, uint32_t display);                                      // 003a09e8
void ApplyDisplayModeMask(const GuestRam &ram, uint32_t display, uint32_t mode);                           // 0039ccf0
void ConfigureDisplayMask(const GuestRam &ram, uint32_t display, uint32_t type, uint32_t mask);            // 003a2130
void SelectDisplayMask(const GuestRam &ram, uint32_t display, uint32_t choice);                            // 003a2040
void ResetDisplayViewFlags(const GuestRam &ram, uint32_t display);                                         // 0039bca8
void SetDisplayView(const GuestRam &ram, uint32_t display, uint32_t view);                                 // 0039b3a0
void SetDisplayMode(const GuestRam &ram, uint32_t display, uint32_t mode);                                 // 0039b3c0
void SetDisplayCameraType(const GuestRam &ram, uint32_t display, int32_t type); // 0039ce60
void SetDisplayCameraSuppressed(const GuestRam &ram, uint32_t display, uint32_t suppressed); // 0039cf60
void SetDisplayProjection(const GuestRam &ram, uint32_t display, uint32_t left, uint32_t right, uint32_t bottom,
                          uint32_t top);                                                    // 0039bb38
void ResetDisplayCountdown(const GuestRam &ram, uint32_t object);                           // 003a3930
void ResetDisplayIcon(const GuestRam &ram, uint32_t object);                                // 003a68c8
void InitializeDisplayMinimap(const GuestRam &ram, uint32_t object, uint32_t organization); // 003becb0
void SetDisplayValueLabel(const GuestRam &ram, uint32_t object, uint32_t text);             // 003a4308
void FormatDisplayCount(const GuestRam &ram, uint32_t object);                              // 003aafa0
void SetDisplayCountCurrent(const GuestRam &ram, uint32_t object, uint32_t count);          // 003aaf40
void SetDisplayCountTotal(const GuestRam &ram, uint32_t object, uint32_t count);            // 003aaf70
} // namespace gt4::game::race
