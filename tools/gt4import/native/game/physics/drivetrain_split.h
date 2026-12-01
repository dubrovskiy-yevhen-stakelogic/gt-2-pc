#pragma once
// Native ports of the torque distribution part of the drivetrain step 0x003535b0 of CORE.GT4 US 1.01: engine speed
// integration and differential / centre coupling 0x0036d818, LSD transfer 0x0036d2f8, axle coupling 0x0036e4b8 and
// their helpers. Ports that touch globals take a GuestBytes view and the car's guest address.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x0036d7a8(car): 1 when any wheel has brake torque w[+0x78] != 0.
uint64_t PhysAnyBrake(const uint8_t* car, const uint8_t* entry);
// 0x0036d738(x): coupling boost min(1.125, 1 + max(0, |x| - 52.36) / 837.76).
uint32_t PhysSlipBoost(uint32_t x);
// 0x0036d548(car, t, a, b): viscous centre coupling torque ratio (99999.99 = locked, -99999.99 = open);
// `g` = image of 0x0062030a..0x00620317 (flag byte +0, thresholds +2 / +0xa).
uint32_t PhysViscousLock(const uint8_t* car, const uint8_t* spec, uint32_t t, uint32_t a, uint32_t b, const uint8_t* g);
// 0x00472a78(obj, x) / 0x00472ae0(obj, dist, fuel): fuel unit conversion and economy figure (0..999) by unit mode
// obj[+0x10] (obj = 0x006244d8).
uint32_t PhysFuelUnits(const uint8_t* obj, uint32_t x);
int32_t PhysFuelEconomy(const uint8_t* obj, uint32_t dist, uint32_t fuel);
// 0x00354ce8(car): every 30 frames the economy figure u16 +0x5c6 from the distance / fuel deltas.
void PhysEconomyDisplay(const GuestBytes& mem, uint32_t car);
// 0x003f2070(): once converts the bytes 0x006220f4/f5/0x00622100/01 into the floats 0x006220f8.. (flag 0x0062210c).
void PhysCvtInit(const GuestBytes& mem);
// 0x003f2110(car): CVT ratio +0x61c (drive kinds 1 / 2) and the resulting engine torque.
uint32_t PhysCvtTorque(const GuestBytes& mem, uint32_t car);
// 0x0036d818(car): wheel drive flags w[+0x46], engine speed integration +0x600 / torque +0x620, differential state
// +0x627 and axle speeds +0x630..+0x63c. Drive kind 3 runs the electric drive 0x00368628 (ev_drive.h).
// Returns false (nothing written) for layouts where the original indexes its axle array outside the slots it wrote.
bool PhysDifferential(const GuestBytes& mem, uint32_t car);
// 0x0036d2f8(car): drive mode 7 front motors (0x00356418), then the LSD torque transfer w[+0x84] for diff types 6 / 7.
void PhysLsdTransfer(const GuestBytes& mem, uint32_t car);
// 0x0036e4b8(car): per axle coupling of the wheel pair rim speeds w[+0x20] / torques w[+0x84] by diff type.
// Returns false for entry[8+a] > 2 (the original reads past its two-element wheel array).
bool PhysAxleCoupling(uint8_t* car, const uint8_t* spec, const uint8_t* entry);

} // namespace gt4::game
