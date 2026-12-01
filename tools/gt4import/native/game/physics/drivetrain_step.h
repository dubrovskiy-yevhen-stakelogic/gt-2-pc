#pragma once
// Native port of the per-car drivetrain step 0x003535b0 of CORE.GT4 US 1.01 (per-car call of FUN_0034db30):
// clutch / brakes 0x003511a0, drag 0x003534a0, tyre curves 0x00351850, surface grip scale, wheel split 0x003518e8,
// tyre slip 0x00352408, forward speed 0x00351fa8, drive torque 0x0036d230, LSD 0x0036d2f8, differential 0x0036d818,
// axle coupling 0x0036e4b8, engine speed 0x003519b8 / 0x003694d0 and gearbox 0x00351dc8 / 0x00351eb0, tachometer
// 0x00350ed0, body forces 0x00352848 and planar velocity 0x00352c90.
// Verified by gt4verify row cap_phys_drivetrain_step (whole-memory comparison against oracle captures).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// Checks, without writing, every refusal condition of the step (stack-array layouts of 0x0036d818 / 0x0036e4b8).
bool PhysDrivetrainAccepts(const GuestBytes& mem, uint32_t car);
// 0x003535b0(car). Returns false (nothing written) when PhysDrivetrainAccepts is false or a guest access is missing.
bool PhysDrivetrainStep(const GuestBytes& mem, uint32_t car);

} // namespace gt4::game
