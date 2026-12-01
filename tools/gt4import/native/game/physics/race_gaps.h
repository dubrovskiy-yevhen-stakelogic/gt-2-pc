#pragma once
// Native ports of two per-step passes of CORE.GT4 US 1.01: the car-pair lap / distance gap table 0x00365e80 (with
// 0x00365910, 0x003658f0, 0x0034c190, 0x0034c230) and the tyre wobble noise 0x0035a678 (game random 0x00579398).
// Verified by gt4verify rows gap_* / wobble_* / cap_race_gaps / cap_tyre_wobble (docs/research/physics_port.md).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// 0x00365910(conductor, pa, pb, &laps, &distance): lap difference (0x003658f0) and distance difference of two cars
// (p = car + 260), normalised by one course length so that both have the same sign.
void RaceCarGap(const GuestRam& g, uint32_t cond, uint32_t pa, uint32_t pb, int32_t* laps, uint32_t* distance);
// 0x00365e80(conductor): for every ordered pair i != j of the +0xf8a0 cars (car j = cond + 26264 + 4256 j):
// byte cond +0xccc8 + 6 i + j = clamp(laps, -127, 127), float cond +0xccec + 24 i + 4 j = distance.
void RaceGapTable(const GuestRam& g, uint32_t cond);
// 0x003f4c18(conductor): per car: copies the published pose (cond +0xdecc + 1264 i) into the car and, when the
// smoothing switch 0x006202ba is set and the car's slot (cond +0xcab8 + 48 i) is idle, a capped correction vector.
void RacePoseSync(const GuestRam& g, uint32_t cond);
// 0x0035a678(car): per wheel w = car + 356 + 236 i: random-driven spring w[+192] / rate w[+196].
void PhysTyreWobble(const GuestRam& g, uint32_t car);

} // namespace gt4::game::physics
