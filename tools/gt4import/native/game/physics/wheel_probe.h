#pragma once
// Native port of the per-car wheel ground probes of CORE.GT4 US 1.01: 0x00344420 (wheel mount offsets 0x003458d0,
// tyre load factors 0x00345a50, probe points 0x003697a8) and 0x00344458 (course drops 0x00395760 / 0x003957f0 for the
// 52-byte probe records at car +1976). Lives in gt4ai (course drop of car_input.h). Verified by gt4verify rows
// probe_* / cap_phys_wheel_probe* (docs/research/physics_port.md section 11).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// 0x00345a50(car): w[+64] = min(|w[+40], w[+44]| * 0.02, 1) for every wheel record w = car + 356 + 236 i.
void PhysWheelLoadFactors(const GuestRam& g, uint32_t car);
// 0x003697a8(car): probe record i (car + 1976 + 52 i) = wheel point (x, z, -y) at the base offset 0x003696c8.
void PhysWheelProbePoints(const GuestRam& g, uint32_t car);
// 0x00344420(car).
void PhysWheelProbeSetup(const GuestRam& g, uint32_t car);
// 0x00344458(car).
void PhysWheelProbeDrops(const GuestRam& g, uint32_t car);

} // namespace gt4::game::physics
