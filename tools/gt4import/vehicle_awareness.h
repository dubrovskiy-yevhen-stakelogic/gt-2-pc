#pragma once
#include <span>
#include "game/physics/ai_guest.h"
namespace gt4::host {
// Original per-pair decisions, with host-owned car addresses instead of six-slot matrices.
// Caller supplies stable ascending race-slot order. Original local parameter indices are restored.
void UpdateVehicleAwareness(const game::physics::GuestRam& g,std::span<const uint32_t> cars);
}
