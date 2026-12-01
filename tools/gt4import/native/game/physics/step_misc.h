#pragma once
// Native ports of small per-car callees of the dynamics step 0x0034db30 of CORE.GT4 US 1.01: the state snapshot
// 0x00343ed0, the wheel state integrator 0x003f38d8 (w[+164]) and the wheel slip direction / ratio pass 0x00351778
// (0x003513f8, 0x00351358). Verified by gt4verify rows misc_* / cap_phys_* (docs/research/physics_port.md).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// 0x00343ed0(car): copies of position / wheel / probe values into car +2236..+2460.
void PhysStepSnapshot(const GuestRam& g, uint32_t car);
// 0x003f38d8(car): per wheel w = car + 356 + 236 i: w[+164] += (heating - cooling) * dt, clamped to [0, 1]
// (spec +708 / +4112 by wheel class, constants 0x00845a00..0x00845a0c, heating 0 while p +1164 == 0).
void PhysWheelHeat(const GuestRam& g, uint32_t car);
// 0x00351358(index, $f12 speed): low-speed ratio of the aid block 0x00620cd8 + 176 + index.
uint32_t PhysLowSpeedRatio(const GuestRam& g, uint32_t index, uint32_t speed);
// 0x003513f8(w, spec, record, $f12 x): slip direction bytes w[+68] / w[+69], ratio w[+60], slip w[+56].
void PhysWheelSlip(const GuestRam& g, uint32_t w, uint32_t spec, uint32_t record, uint32_t x);
// 0x00351778(car).
void PhysWheelSlips(const GuestRam& g, uint32_t car);
// 0x00343c20(car): 0 racing, 1 / 2 lap or time limit state (race time limit cond +0xf850 minutes against the clock
// cond +0xf898 / 3, lap limit = conductor vf296, accepted only as 0x003577f0 = [[cond]]). Pure.
uint32_t CarLapState(const GuestRam& g, uint32_t car);
// 0x0035b060 pit rules: game/physics/pit_rules.h.

} // namespace gt4::game::physics
