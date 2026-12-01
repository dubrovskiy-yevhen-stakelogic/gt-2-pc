#pragma once
// Native port of the per-wheel tyre sound parameters 0x00367148 of CORE.GT4 US 1.01 (fields w[+0xb3] hold counter,
// w[+0xb4] / w[+0xb8] / w[+0xbc] read by the sound code, reset by 0x00366718). Verified by gt4verify rows
// phys_tyre_sound / cap_phys_tyre_sound (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00367148(car): per wheel, by surface group (classes 2-5, 13, 14 -> 1; 6, 20-22 -> 2; else 0; class 12 uses
// group 1 for the third value), three values from the curve pairs of the sound parameter block 0x00843a40
// (132 bytes per group, curve headers at +0 / +0x4c, +0x210 / +0x25c, +0x420 / +0x46c, offset / threshold / slope
// floats after the second header) selected by the byte flags of 0x006224b0 + 40 * group; classes 1, 10, 11, 21
// use the load ramp of 0x00844050 instead. Then the distance counter car+0x6e8 (0x003438c8) advances by the sum
// of the third values (x4 when 0x0034c968(car[+4]) is 0) * 0.0005 * dt. `car` = guest address of the car.
void PhysTyreSound(const GuestBytes& mem, uint32_t car);

} // namespace gt4::game
