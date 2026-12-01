#pragma once
// Native ports of two per-frame helpers of the drivetrain step 0x003535b0 of CORE.GT4 US 1.01. `car` = byte image of
// the car dynamics object, `spec` = image of the block at car[+0x10], `entry` = image of its 0x00359510 table entry.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"
#include "game/math/geom.h"

namespace gt4::game {

// 0x003534a0(car): clears +0x668, +0x654, +0x6b4; load sum s = sum w[+0x48] * table[4 * w[+0x89]] (`table` = image
// of 0x00620984, 256 floats), then +0x6b4 = -sign(v) * curve(|v|) * s for the forward speed v = +0x640 (`curve` =
// the 0x00620938 curve, linear search 0x00359830).
void PhysSpeedDrag(uint8_t* car, const uint8_t* entry, const uint8_t* table, const GeoCurve& curve);
// 0x00351850(car): per wheel the tyre record 0x00360f80(spec, i, w[+0x89]) of the spec block gives two curves
// (+0xf8 and the ys of +0x170) evaluated at w[+0x38] by 0x003598f8 into w[+0x54] / w[+0x58]. `car` = guest address.
void PhysTyreCurves(const GuestBytes& mem, uint32_t car);
// 0x0036d230(car): per wheel w[+0x84] = -spec[+0x2c4 + 4k] * (w[+0x7c] + w[+0x80]) -+ w[+0x78] (by the sign of the
// rim speed w[+0x20]; no w[+0x78] term when it is 0), k = entry[20+i].
void PhysWheelDriveTorque(uint8_t* car, const uint8_t* spec, const uint8_t* entry);

} // namespace gt4::game
