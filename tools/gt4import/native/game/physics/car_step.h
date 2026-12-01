#pragma once
// Native ports of the per-car update 0x00344530 of CORE.GT4 US 1.01 (called for every car by FUN_0034db30) and its
// smaller callees. `car` = byte image of the car dynamics object (0x10a0 bytes), `spec` = image of the block at
// car[+0x10], `entry` = image of its 0x00359510 table entry. Per-car records live behind car[+4]:
// rec48 = car[+4] + 0xcab8 + 48 * car[+0x544] (view lag filters), rec16 = car[+4] + 0xca58 + 16 * car[+0x544]
// (controller feedback bytes). Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

uint32_t CarRecord48(const GuestBytes& mem, uint32_t car);   // car[+4] + 0xcab8 + 48 * car[+0x544]
uint32_t CarRecord16(const GuestBytes& mem, uint32_t car);   // 0x00353eb8: car[+4] + 0xca58 + 16 * car[+0x544]

// 0x00344858 / 0x00344888 / 0x00344978 / 0x003449a8(car, t): blend of the angle pairs (+0x8bc, +0x66c),
// (+0x8c0, +0x670), (+0x8c8, +0x678), (+0x8cc, +0x67c) with weight t + car[+0x554]: a * w + b * (1 - w).
uint32_t PhysAngleBlend(const uint8_t* car, int which, uint32_t t);
// 0x0034a668 (axis 0, flag byte 0x006202b0) / 0x0034a788 (axis 1, flag byte 0x006202b5): when the flag is set, a
// spring (k, c) on rec48[+0x14/+0x18] (axis 0) or rec48[+0x28/+0x2c] (axis 1) driven by the clamped difference of
// two angle blends, dt 1/60. `g` = image of the 8 floats at 0x006202c8 (limit, gain, k, c per axis).
void PhysViewSpring(const uint8_t* car, uint8_t* rec48, const uint8_t* g, int axis, uint8_t flag);
// 0x00345658(car): yaw / pitch lag springs on rec48[+0 .. +0x10] (k 120 / c 15 from 0x0069f4c8 / 0x0069f4d0 for
// yaw, 20 / 10 for pitch), wrapped to [-pi, pi); +0x700 / +0x704 = angle differences to the car yaw / pitch.
void PhysViewLag(uint8_t* car, uint8_t* rec48);
// 0x00344040(car): wraps yaw +0x674 (and +0x8c4) and wheel spin angles w[+0x24] (counters +0x910 + 4i) into
// [-2pi, 2pi); keeps the previous and current view positions +0x888.. / +0x894.. (spec[+0x50] along the rows,
// height offset spec[+0x2c8] - table[+0x10] - spec[+0x3c] for 0x0035a080 cars), +0x8a0 = clamped steering share,
// filters +0x780 / +0x784 with the weights 0x0062075c / 0x00620760. `table` = 120-byte entry
// 0x006205c8 + 120 * (spec[+0x33] < 3 ? spec[+0x33] : 0), `g` = image of 0x0062075c..0x00620763.
// Returns false when a spin angle needs more than 4096 wrap steps (the original then spins for a very long time).
bool PhysPoseHistory(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, const uint8_t* g);
// 0x0036cee8(car): controller rumble byte rec16[+1] from the wheel loads / slips / surface (classes 1, 10, 11, 21)
// and +0x714; both rec16 bytes cleared for cars in modes 1 / 2 or with byte +0x56b set.
void PhysRumble(const uint8_t* car, const uint8_t* entry, uint8_t* rec16);
// 0x003438c8(p, d): p[+0xc] = min(p[+0xc] + d, 0.8) unless byte p[+0x14] (p = car + 0x6dc).
void PhysDistanceCounterD(uint8_t* p, uint32_t d);

} // namespace gt4::game
