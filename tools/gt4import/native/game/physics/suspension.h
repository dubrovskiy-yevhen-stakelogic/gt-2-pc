#pragma once
// Native ports of the suspension / attitude step 0x0036b0c8 of CORE.GT4 US 1.01 and its helpers
// (docs/research/car_state.md). `car` = byte image of the car dynamics object (0x10a0 bytes), `spec` = image of
// the block at car[+0x10] (>= 0x1090 bytes), `entry` = image of its 0x00359510 table entry. Verified by gt4verify
// rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/words.h"

namespace gt4::game {

// 0x0036a298(n, &mode, x): ramp of the hold counter n: n >= 720 -> 0 (mode 0); n >= 660 -> x * (720 - n) / 60
// (mode 1); n >= 60 -> x (mode 2); else 0 (mode 0).
uint32_t PhysHoldRamp(int64_t n, uint32_t* mode, uint32_t x);
// 0x0036a318(car, &flag, x): while held (u16 car[+0x5be]): raises the height +0x10c so that both axle points
// (spec[+0x10] / [+0x14] along forward z +0x118) clear the ground +0x13c + ramp; when it does it sets pitch +0x66c
// (atan2), vertical speed +0x65c, clears roll +0x670, +0x650, +0x684, +0x688 and returns 1. `flag` = 1 when the
// ramp of n + 15 is active.
uint64_t PhysHoldLift(uint8_t* car, const uint8_t* spec, uint32_t* flag, uint32_t x);
// 0x0046be70(lineSet, index): forwards to CoursePitLineHeading (gt4course, game/course/line_set.h).
uint32_t PhysPitLineHeading(const GuestWords& mem, uint32_t lineSet, int64_t index);
// 0x0036ae20(car): hold placement: when u16 car[+0x5be] != 0 and PhysHoldLift succeeds, turns the yaw +0x674
// towards the pit-line heading (car[+4] + 0xda50, point s8 car[+0x5bb]) by at most dt * 0.5236 and rebuilds the rows
// +0x110..; returns 1 then, else 0.
uint64_t PhysHoldPlacement(uint8_t* car, const uint8_t* spec, const GuestWords& mem);
// 0x0036af30(car, &a, &b): a = sum cos(steer w[+0]) * (w[+0x70] + w[+0x74]) * spec[+0x2c4 + 4k] * spec[+0x12c + 4j],
// b = +-(the same without the last factor) / spec[+0x10 + 4j] by the sign of s8 entry[60+i]
// (k = entry[20+i], j = entry[44+i]).
void PhysWheelForceMoments(const uint8_t* car, const uint8_t* spec, const uint8_t* entry, uint32_t* a, uint32_t* b);
// 0x0036b0c8(car): suspension / body attitude: pitch rate +0x684 / angle +0x66c (+-pi/4) and roll rate +0x688 /
// angle +0x670 from the per-wheel loads +0x524 and w[+0xa0] (layout 1 adds the lean terms with the globals
// 0x0062076c..0x00620783), rows rebuilt, then the vertical motion: velocity +0x648 += up-row * accel * dt,
// +0x65c accel. `g` = image of 0x0062076c..0x00620783, `flag` = byte 0x00620dec.
// Returns false (nothing written) for inputs where the original reads or writes undefined stack: more than 4
// wheels, entry[20+i] > 3, or layout 1 with fewer than 2 wheels.
bool PhysSuspension(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* g, uint8_t flag,
                    const GuestWords& mem);

} // namespace gt4::game
