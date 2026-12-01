#pragma once
// Native port of the driver-aid step 0x003f9870 of CORE.GT4 US 1.01 (traction / stability control scaling of the
// wheel torques +100 and the per-wheel grip limits) and its helpers 0x003f92d0, 0x003f9340, 0x003f94c0, 0x003f9470,
// 0x00359778, 0x0034c998.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/physics_port.md section 11).
#include <cstdint>

#include "game/math/geom.h"
#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00359778(curve, y): inverse lookup on a curve {s16 n, xs*, ys*} with ys descending: x at y.
uint32_t GeoCurveInverse(const GeoCurve& c, uint32_t y);
// 0x003f9470(params): 1 when the aid parameter block requests an aid (u16 +48, or bytes +50 / +51 with the global
// switches 0x006224a6 / 0x006224a8).
uint64_t PhysAidRequested(const GuestBytes& mem, const uint8_t* params);
// 0x003f94c0(car, params, scales, active): traction / stability control on the 80-byte scale block (axle factors
// [0..3], per wheel factors [4..15]); writes car +0x6fc (2 = intervening, 1 = armed) and may reduce car +0x598.
void PhysAidControl(const GuestBytes& mem, uint32_t car, const uint8_t* params, uint8_t* scales, uint32_t active);
// 0x003f9870(car, params, active).
void PhysDriverAids(const GuestBytes& mem, uint32_t car, uint32_t params, uint32_t active);

} // namespace gt4::game
