#pragma once
// Native port of the electric drive step 0x00368628 of CORE.GT4 US 1.01 (drive kind 3, spec byte +0x246 == 3), called
// by 0x0036d818 instead of the engine torque path: motor speed +0x600, store +0x788 / charge +0x78c / state bytes
// +0x790 / +0x791, consumption +0x5c4, with the motor curves 0x00367eb8 / 0x00367dd0 and the curve headers
// 0x00620ba8 / 0x00620bf8 / 0x00620c80 / 0x00620c90 / 0x00620ca0. Verified by gt4verify rows phys_ev_drive /
// cap_phys_drivetrain_step (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00367fd8(car, w): motor torque limit for the shaft speed w (rad/s), curve by spec byte +0x247 (3: 0x00367eb8).
uint32_t PhysMotorLimit(const uint8_t* spec, uint32_t w);
// 0x00368628(car): returns the drive torque.
uint32_t PhysEvDrive(const GuestBytes& mem, uint32_t car);

} // namespace gt4::game
