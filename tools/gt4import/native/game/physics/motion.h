#pragma once
// Native ports of the per-frame car motion steps of CORE.GT4 US 1.01 named in docs/research/car_state.md.
// `car` = byte image of a car dynamics object (0x10a0 bytes), `spec` = image of the block at car[+0x10],
// `entry` = image of the 84-byte table entry 0x00620478 + 84*spec[+0x30] (0x00359510: entry[+1] = wheel count,
// entry[+20+i] = per-wheel index). Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

namespace gt4::game {

// 0x00351fa8: forward speed. Sums the wheels' longitudinal forces w[+0x70] * cos(steer w[+0]) into the force sum
// +0x668 (+ +0x6b4), divides by mass +0x5d8 plus per-wheel terms spec[+0x300 + 4*entry[20+i]] (wheels with byte
// w[+0x46] == 0) into the acceleration +0x654, integrates the forward speed +0x640 with dt +0x54c, then corrects with
// the lateral/steer terms (w[+0x74], w[+0x68], w[+0x6c], w[+0x30], mode byte w[+0xdd]); a sign change of the speed
// stops the car (+0x654 += -v * +0x550, speed 0).
void PhysForwardSpeed(uint8_t* car, const uint8_t* spec, const uint8_t* entry);
// 0x00352c90(car, skip): planar velocity update: velocity.xy (+0x648) += (+0x654*dt) * forward.xy (+0x110) +
// (+0x658*dt) * right.xy (+0x11c); zeroes the motion state when held (+0x5be), when parked (flags, |v| < 1 km/h
// with all wheels' w[+0x60] == 0 and +0x590 / +0x594 > 0) and returns early for skip != 0.
void PhysPlanarVelocity(uint8_t* car, const uint8_t* entry, uint64_t skip);

// 0x0035d350: chassis attitude from the wheel heights w[+0x8c] (per vehicle layout byte entry[+0]: 0 = four
// wheels, 1 = two wheels using the contact points +0x7b8, 2 / 3 = three-wheel variants; spec[+0x18..+0x2c] are
// geometry): sets the second pose +0x134/+0x138 (= position xy), height +0x13c, angles +0x678 / +0x67c (libm
// atan2f) and rebuilds the rows +0x140/+0x14c/+0x158 from (+0x678, +0x67c, yaw +0x674) with 0x0036c9f8.
// Returns false (nothing written) when the layout needs more wheel heights than entry[+1] provides (the original
// then reads uninitialised stack).
bool PhysChassisAttitude(uint8_t* car, const uint8_t* spec, const uint8_t* entry);

// 0x0035d6b0: per-wheel contact velocities: w[+0x2c] = lateral speed +0x644 + yaw rate (+0x680) * arm (spec
// [+0x10 + 4*entry[44+i]], sign from s8 entry[60+i]) [+ a steering term for layout 1 when the global int
// 0x00620788 != 0: spec[+0x2c4 + 4*entry[20+i]] * tan(a) - b / cos(a) with (a, b) = table 0x006205c8 entry
// spec[+0x33] (+0x30, +0x34), times +0x584 * cos(+0x670)] [- +0x688 * spec[+0x40 + ...] * +0x130 when the global
// int 0x00620784 != 0]; w[+0x28] = forward speed +0x640 + yaw rate * spec[+0x28 + ...] (sign from entry[28+i]).
// `table` = image of the three 120-byte entries at 0x006205c8; `g784` / `g788` = the two global ints.
void PhysWheelVelocities(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, uint32_t g784,
                         uint32_t g788);
// 0x0035d920: body-frame velocity: +0x640 = row(+0x140) . velocity(+0x648), +0x644 = row(+0x14c) . velocity, then
// PhysWheelVelocities.
void PhysBodyVelocity(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, uint32_t g784,
                      uint32_t g788);

} // namespace gt4::game
