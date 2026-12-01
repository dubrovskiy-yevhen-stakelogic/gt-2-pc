#pragma once
// Native port of 0x00355868(car) of CORE.GT4 US 1.01: for spec +50 == 3 a phase car +0x788 advances by
// (2.2 * s + 0.8) / 60 per step with s = min(|car +0x640| / 66.667, 1); on wrap car +0x78c = 0.4 s + 0.6, else 0.
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

void PhysSpecPulse(const GuestRam& g, uint32_t car);

} // namespace gt4::game::physics
