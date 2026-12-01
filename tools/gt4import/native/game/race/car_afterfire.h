#pragma once
// Car model tail of the race frame (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2): the part of
// the per-entry model update that changes simulation-visible state, i.e. the global RNG word 0x00874d50
// (docs/research/race_session.md "Afterfire latch and the global RNG").
//   0x0033c858(race) after 0x00389b08 (step 0x0034db30, camera 0x00372df8) and 0x0033fc60: entries = race +0x6c
//   -> +0x60 -> {count +0, array +8}; per entry e:
//     race +0xcd0 == 0 && race +0xd44 == 0 -> 0x003b5e80(e, view, race +0xcc8 != 0): its only global-RNG use is
//       latch = 0x003b6b78(e, 0) (0x003d6f30: read-and-clear afterfire latch e +0x2890 +0x64; nonzero only when
//       RaceCarModel vf41 0x00390898 = section word +0x38 of the loaded model (model +0x18 -> +0x10) is nonzero);
//       e +0x198 != 1 && latch -> 0x00579358 = clock + one LCG step of 0x00874d50 (the drawn value only picks the
//       flame side, display data).
//     e +0x2888 != 0 -> RaceCarModel vf34 0x00390980 (display) and 0x003b5e10 -> RaceCarModel vf03 0x00390c90, whose
//       tail calls the afterfire object's (model +0) vf03 0x003d6d30(dt = 1/60): rising edge of 0x003f33a8(car) >
//       0.1 (car +0x6c4 == 1 ? (car +0x10) +0x10dc : 0) vs an own-RNG draw (0x00578598 on afterfire +0x68), four
//       flame slots {+0x10 phase, +0x14, +0x18, +0x1c rate, +0x20 busy} of 20 bytes, latch +0x64 = 1 on a launch.
//   RaceBase::vf38 per entry: RaceCarModel vf16 0x00390478 = model +0x1660 / +0x1664 = 0x00844368, afterfire vf02
//     0x003d6c18 (AfterfireReset), 0x00450cb8 (display), RaceCarModel vf03 0x00390c90 (afterfire tail as above).
// Full 0x003b5e80 is in car_audio_spatial.h. Not ported (display only): vf34 0x00390980, the
// rest of 0x00390c90 / 0x003b5e10 (0x003b4d80 name copies when e +0x3488 == 0).
#include <cstdint>
#include <string>

#include "game/physics/ai_guest.h"

namespace gt4::game::race {

// Refuses (no write) when the race's entry list, a model or an afterfire object is not the measured shape.
bool CarModelTailAccepts(const gt4::game::physics::GuestRam& g, uint32_t race, std::string* why = nullptr);
// The simulation-visible part of the 0x0033c858 entry loop (afterfire objects and the global RNG word).
void CarModelTail(const gt4::game::physics::GuestRam& g, uint32_t race, bool audioPrepared = false);
// 003b6b78(e,0) plus the conditional 00579358 draw in 003b5e80.
// Returns 0 (none), 1 or 2 (burst side). Clock is the low word of 005b8450.
uint32_t ConsumeCarAfterfireSound(const gt4::game::physics::GuestRam& g, uint32_t entry, uint32_t clock);

// 0x003d6d30(dt, afterfire) on one afterfire object (rows / mutation checks).
void AfterfireUpdate(const gt4::game::physics::GuestRam& g, uint32_t obj, uint32_t dt);
// 0x003d6c18(afterfire) (vf02, from RaceCarModel vf16 0x00390478 in RaceBase::vf38): with a car (+4): flame order
// bytes +12..+15 from the car layout byte (0x00359538: 0x00620478 + 84 * byte (car +16) +48), slots, +0x60, latch
// +0x64 cleared, own RNG seed +0x68 = 0x54321098.
void AfterfireReset(const gt4::game::physics::GuestRam& g, uint32_t obj);

}  // namespace gt4::game::race
