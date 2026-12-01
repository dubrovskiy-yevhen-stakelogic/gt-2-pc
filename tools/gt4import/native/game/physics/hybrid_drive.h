#pragma once
// Native ports of the electric / hybrid drive helpers of CORE.GT4 US 1.01 (energy store car+0x788, globals
// 0x008438c0..0x00843923) used by the drivetrain step 0x003535b0 (0x0036d2f8, 0x0036d818). `car` = byte image of
// the car object, `spec` = image of its spec block, `hg` = image of the 0x64 bytes at 0x008438c0 (EngineGlobals is
// the sub-block at +0x1c). Verified by gt4verify rows phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00355f08(car, x): drains x from the store +0x788 (gauge step 0x00355e40 with -x); returns the part available.
uint32_t PhysEnergyDrain(uint8_t* car, uint32_t x, const uint8_t* hg);
// 0x00356168(car): store level ratio between the thresholds 0x008438f8 / 0x008438fc (0..1).
uint32_t PhysEnergyRatio(const uint8_t* car, const uint8_t* hg);
// 0x003561d0(car): motor demand in [-1, 1] from the pedal (+0x598, or +0x58c while engaging) vs. the engine power
// share, gated by the gear limits s8 0x0062046b..0x0062046d. `gears` = image of those 3 bytes.
uint32_t PhysMotorDemand(const uint8_t* car, const uint8_t* hg, const uint8_t* gears);
// 0x00356300(car): steering-limited lateral demand from tan(+0x56c), speed and the front tyre curve +0x6c.
uint32_t PhysSteerDemand(const GuestBytes& mem, uint32_t car);
// 0x00356bb8(car): regenerative braking (rear wheels) and motor torque; returns the motor torque factor.
uint32_t PhysMotorTorque(uint8_t* car, const uint8_t* hg, const uint8_t* gears);
// 0x00356418(car): drive mode 7 front motors: per-wheel torque w[+0x84] of wheels 0 / 1, store drain, +0x620.
void PhysFrontMotors(const GuestBytes& mem, uint32_t car);

} // namespace gt4::game
