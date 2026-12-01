#pragma once
// Native port of the per-car input step 0x00349fd0 of CORE.GT4 US 1.01 (request slots, controller record with the
// player recorder, request flags, boost, input smoothing, AI / player car control by car kind, the spec type 4 wheel
// reset and the ground point 0x00350c20). Lives in gt4ai because it calls the AI natives (ai_driver.h); the player
// path is in player_input.h. Verified by gt4verify rows cap_car_input / syn_car_input / syn_car_input_player and
// the player_* leaf rows (docs/research/physics_port.md).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// 0x00350c20(car): ground point under the car's target position (+0x720..+0x72c) by a course drop (0x00395760 ->
// 0x003e5a30), retried from +0x5ac; on a double miss the cached cell +0x72c is negated.
void CarGroundPoint(const GuestRam& g, uint32_t car);
// 0x00395760(courseObject, rec): drop from rec (x, y + 5, z) with cell hint rec +12; on a hit 0x003956f8 fills the
// 52-byte record (rec +48 = 0), else rec +48 = 1.
bool CourseDrop(const GuestRam& g, uint32_t courseObject, uint32_t rec);
// The same on a host copy of the 52-byte record (callers that keep it in their own stack frame).
bool CourseDropRecord(const GuestRam& g, uint32_t courseObject, uint8_t rec[52]);
// Supported by the native 0x00349fd0: controller (car +12) vf40 = 0x00426d50 (zero this-adjustment); for a player
// controller (+460 != 0) vf56 = 0x00426e58 for replay or vf64 = 0x00426e80 for live recording, with a sane bit count; conductor
// virtuals +200 = 0x00349fc8, +0x30 = 0x00358248, +0x190 = 0x0035fcc8, race virtuals +656 = 0x00389df0 / +792 =
// 0x0038a3b0, spec +50 != 6, and no pending second request slot (0x003f19e0) for a kind 0 / 1 player car.
// Anything else is refused before any write.
bool CarInputAccepts(const GuestRam& g, uint32_t car);
// 0x00349fd0(car); `sp` = the caller's stack pointer (the controller record is built in the dead frame below it).
bool CarInput(const GuestRam& g, uint32_t car, uint32_t sp);

} // namespace gt4::game::physics
