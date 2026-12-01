#pragma once
// Native port of the movable-aero step 0x003f28b8(car) of CORE.GT4 US 1.01 (SHA-1 30031137...): spec byte +4215
// selects the wing behaviour (1 speed hysteresis, 2 speed ramp 0x003f2798, 4 speed + throttle hysteresis with a
// second channel from the longitudinal acceleration, 5 speed + throttle hysteresis, 6 three-state wing, 3 / >6 target
// 0); the state bytes p +1426 / +1427 (p = car + 260) and the outputs p +1428 / +1432 move toward the targets at
// spec +4224 (x2 for channel 1) per second. Spec +4215 == 0 returns at once.
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

void PhysActiveAero(const GuestRam& g, uint32_t car);

} // namespace gt4::game::physics
