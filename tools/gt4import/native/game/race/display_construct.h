#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/display_messages.h"
namespace gt4::game::race {
struct DisplayConstructionExternals : DisplayMessageExternals {
    virtual void AcquireTextResources() = 0; // 003ae850, shared localized text resources
    virtual void LoadPictureResources() = 0; // 0039b2b8, shared display picture group
};
void ConstructRaceDisplay(const GuestRam &ram, uint32_t display, DisplayConstructionExternals &ext); // 0039a908
// Native constructor routing for the HUD member types. Unknown functions return false before writes.
bool ConstructDisplayComponent(const GuestRam &ram, uint32_t function, uint32_t object, DisplayMessageExternals &ext);
} // namespace gt4::game::race
