#pragma once
// Native ports of the ground-contact step 0x0036ba88 of CORE.GT4 US 1.01 and its helpers (docs/research/car_state.md:
// wheel records at car+0x164 stride 0xec, entry = 0x00359510 table entry of spec). `car` = byte image of the car
// dynamics object, `spec` = image of the block at car[+0x10] (wheel geometry records at spec+0x30c stride 88).
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

namespace gt4::game {

// 0x003457b0(car): per wheel i: w[+0x14] = +-(row z +0x124 * spec[+0x28 + 4k]) (sign by entry[28+i]: 0 -> -, 1 -> +,
// else 0) +- (forward z +0x118 * spec[+0x10 + 4k]) (by the sign of s8 entry[60+i]), k = entry[44+i].
void PhysWheelPitchOffsets(uint8_t* car, const uint8_t* spec, const uint8_t* entry);
// 0x003458d0(car): the same for x / y: w[+0xc] / w[+0x10] = +-(right row xy +0x11c/+0x120 * spec[+0x28 + 4k])
// +- (forward row xy +0x110/+0x114 * spec[+0x10 + 4k]).
void PhysWheelPlanarOffsets(uint8_t* car, const uint8_t* spec, const uint8_t* entry);
// 0x00345a20(car): PhysWheelPitchOffsets then PhysWheelPlanarOffsets (wheel mount offsets w[+0xc..+0x14]).
void PhysWheelMountOffsets(uint8_t* car, const uint8_t* spec, const uint8_t* entry);
// 0x003696c8(car, i): -spec[+0x318 + 88k] - (spec[+0x2c4 + 4k] - spec[+0x2dc + 4k]) + spec[+0x314 + 88k],
// k = entry[20+i] (0 when i >= entry[1]).
uint32_t PhysWheelBaseOffset(const uint8_t* spec, const uint8_t* entry, int64_t i);
// 0x0036a080(car): per wheel car[+0x514 + 4i] = ((axisZ - (w[+0x8c] + w[+0x90])) * car[+0x160] / w[+0xc8])
// - spec[+0x2c4 + 4k] + spec[+0x314 + 88k] - base, axisZ = PhysWheelPointAxis(car, i, 2, base),
// base = PhysWheelBaseOffset.
void PhysWheelSuspensionLengths(uint8_t* car, const uint8_t* spec, const uint8_t* entry);
// 0x0036a1d8(car, mask): mask | bit i for every wheel with car[+0x514 + 4i] < spec[+0x30c + 88k].
uint64_t PhysWheelContactMask(const uint8_t* car, const uint8_t* spec, const uint8_t* entry, uint64_t mask);
// 0x0036a490(car): +0x6b8 = up-row(+0x128) . row(+0x158); per wheel w[+0xc8] = up-row . contact normal
// (car+0x7b8 + 52i: +0x1c, -(+0x24), +0x20); then PhysWheelSuspensionLengths and history byte +0x5b9 =
// PhysWheelContactMask(0).
void PhysContactNormals(uint8_t* car, const uint8_t* spec, const uint8_t* entry);
// 0x0036ba88(car): when the history byte car[+0x5b9] != 0: the helpers above, new history = mask(old << 4); if a
// wheel is compressed (low nibble) the penetration depths per layout entry[+0] tilt the angles +0x66c / +0x670
// (libm atan2f over spec[+0x18] / [+0x1c]) and lift the height +0x10c; then the rows +0x110.. are rebuilt from
// (+0x66c, +0x670, +0x674) and the vertical velocity +0x650 is raised to min(0, projected) when lower.
// Returns false (nothing written) when the layout needs more depths than entry[+1] provides (the original then
// reads uninitialised stack) or for more than 8 wheels (the original's depth array overruns its saved registers).
bool PhysGroundContact(uint8_t* car, const uint8_t* spec, const uint8_t* entry);

} // namespace gt4::game
