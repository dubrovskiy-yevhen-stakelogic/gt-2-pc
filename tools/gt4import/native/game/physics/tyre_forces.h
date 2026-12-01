#pragma once
// Native ports of the tyre force steps of the drivetrain step 0x003535b0 of CORE.GT4 US 1.01. Tyre records are the
// 492-byte blocks of the spec selected by 0x00360f80 (wheel slot byte w[+0x89]); their curves {s16 n, xs*, ys*}
// point into guest memory, so these ports take a GuestBytes view and the car's guest address.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00352408(car): per wheel slip angle w[+0x34] (0x0036cc40 of steer w[0] (+pi when rolling backwards) vs. the
// travel direction w[+0x30]), lateral force w[+0x68] / aligning term car[+0x534 + 4i] / longitudinal w[+0x6c] from
// the record curves +0x6c / +0xbc, friction circle w[+0x58], camber-like term for entry[68+i] == 2 (globals
// 0x00620764 / 0x00620768), mean front slip +0x570 when byte 0x00623e52 is set. Steering assist mode word
// 0x00845bf0 temporarily changes w[0] (restored).
void PhysTyreSlip(const GuestBytes& mem, uint32_t car);
// 0x003522b0(w): low-speed scrub term of a wheel image (0 outside |rim speed| <= 1.389 m/s etc.).
uint32_t PhysWheelScrub(const uint8_t* w);
// 0x00352848(car, stopped): body force sums: w[+0xd4] per wheel, yaw moment +0x68c (spec[+0x118]) through the
// follower 0x00350d40 into the yaw rate +0x680 (+-2pi), lateral accel +0x658, grip ratio +0x690 (tyre record grip *
// 0x00467470 scale). With `stopped` != 0 only clears +0x690, +0x658 and w[+0xd4].
void PhysBodyForces(const GuestBytes& mem, uint32_t car, int64_t stopped);

} // namespace gt4::game
