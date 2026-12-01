#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/display_messages.h"
namespace gt4::game::race {
void PositionDisplayInstrumentPanel(const GuestRam &ram, uint32_t function, uint32_t object, uint32_t x,
                                    uint32_t y);                       // 003a7ab8 / 003a9008 / 003a9f00
bool DisplayCompactInstruments(const GuestRam &ram, uint32_t display); // 003a1ee0
uint32_t DisplayInstrumentKind(const GuestRam &ram, uint32_t display, uint32_t preferred);    // 003a18a8
void ResetDisplayLayout(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext); // 003a16a8
void ApplyDisplayLayoutTable(const GuestRam &ram, uint32_t display, uint32_t table);          // 003a2630
void ApplyDisplayInstruments(const GuestRam &ram, uint32_t display, uint32_t preferred);      // 003a1970
void ConfigureDisplayLayout(const GuestRam &ram, uint32_t display, uint32_t view, uint32_t mode, uint32_t preferred,
                            DisplayMessageExternals &ext); // 003a2360
void RefreshDisplayLayout(const GuestRam &ram, uint32_t display, uint32_t preferred,
                          DisplayMessageExternals &ext); // 003a1638
} // namespace gt4::game::race
