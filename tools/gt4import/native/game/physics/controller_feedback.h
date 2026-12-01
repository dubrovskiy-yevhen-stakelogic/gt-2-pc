#pragma once
// Native port of the controller force-feedback step 0x00353ee8 of CORE.GT4 US 1.01 (per-car call of 0x00344530):
// writes the 16-byte record rec16 = car[+4] + 0xca58 + 16 * car[+0x544] (feedback bytes +2, +8..+0xf; +0/+1 are
// the rumble bytes of 0x0036cee8). Parameters: groups of 176 bytes at 0x008436b0 (group 0 for every car, 1 / 2 for
// cars with byte +0x569 == 3 by spec[+0x10d3]), assist mode word 0x00845bf0 / floats 0x00845bf8, byte 0x00622173.
// Verified by gt4verify rows phys_controller_feedback / cap_phys_controller_feedback (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// RaceInput::vf04_020 (0x00426ce0) on the car's input object: out = {1, 1} (0x003f7170), then, when +0x1c8 == 0 and
// +0x1cc != 0, the option object +0x194 fills it through its vf05 (only OptionRaceInputPortPS2 0x0043cf30 is
// known: s8 bytes +0xb3 / +0xb4). Returns false for an unknown virtual target.
bool PhysInputFeedbackFlags(const GuestBytes& mem, uint32_t input, int16_t out[2]);
// 0x00353ee8(car). Returns false (refused) when a virtual call goes to a target this port does not know or a guest
// access is missing.
bool PhysControllerFeedback(const GuestBytes& mem, uint32_t car);

} // namespace gt4::game
