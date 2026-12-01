#pragma once
// Native port of the per-car throttle limit / driver aid pass 0x003f79a0 of CORE.GT4 US 1.01 and its helpers:
// aid demand 0x003f71e8, traction control 0x003f9d00 (0x003f9c80, 0x003f9cd0, 0x003f9cf0, 0x003596c0, 0x003f1e40),
// the aid dispatch 0x003f7828 / 0x003f77b8 (then 0x003f9870), and the pit / race speed limiter 0x003f7880.
// Lives in gt4ai (AI parameter block, 0x003f76e8). Verified by gt4verify rows thr_* / cap_phys_throttle_limits
// (docs/research/physics_port.md section 11).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// 0x003596c0(curve {s16 n, ys*, xs*}, x): walk while ys < 0, interpolate in x (returns 0 at a non-negative y).
uint32_t GeoCurveNegative(const GuestRam& g, uint32_t curve, uint32_t x);
// 0x003f71e8(car): traction (p +1136 / +1140) and stability (p +1144 / +1148) aid demand.
void PhysAidDemand(const GuestRam& g, uint32_t car);
// 0x003f9d00(car, params): traction control; throttle p +1172, filter p +1604 / +1608, state p +1529.
void PhysTractionControl(const GuestRam& g, uint32_t car, uint32_t params);
// 0x003f7880(car, out or 0): speed limiter; 0 none, 1 limit active (out = limit), 2 limit known but not active.
uint32_t PhysSpeedLimiter(const GuestRam& g, uint32_t car, uint32_t out);
// Conductor vf48 must be 0x00358248 (returns 0) for 0x003f7880; anything else is refused.
bool PhysThrottleLimitsAccepts(const GuestRam& g, uint32_t car);
// 0x003f79a0(car).
bool PhysThrottleLimits(const GuestRam& g, uint32_t car);

} // namespace gt4::game::physics
