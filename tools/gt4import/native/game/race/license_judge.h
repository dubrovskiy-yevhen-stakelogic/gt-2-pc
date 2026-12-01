#pragma once
// License-test judging of the race session, CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2),
// decision D2 (bit for bit). DynamicsConductorLicense (vtable 0x00685a40) overrides vf15 (slot 0x7c, 0x003f6880):
// before DynamicsConductor::vf15 0x00357e80 it runs the per-entry judge 0x003f8d70 on every entry.
//   0x003f8d70 judge: failure flags +0x5b7 (bit 1 -> kind 3, bit 2 -> 5, bit 0 -> 4: 0x003f8980), test mode
//              conductor +0xf81a (1 = stop in the zone: 0x003f91f0; 6 = 0x003f8980 kind 6 for rank 1), pylon /
//              target count (+0xf85e vs +0x1003c), timed hold (+0xf85c, 0x003fa238 / 0x003fa248 / 0x003fa2b0)
//   0x003f91f0 stopped in the zone: every wheel (count = spec table 0x00620478 + 84 * byte(*(e+0x10)+0x30), +1)
//              has flag bit 2 at e + 0x7eb + 0x34 w and |velocity e+0x648| <= 0.27777776 m/s; out = speed / that
//   0x003f8ab0 finish (time = (clock +0xf898 + trunc(frac * 50)) / 3 - e+0x718, unsigned division): car finish
//              mode 0x003f8818, 0x00343d78, medal search over 0x003c0b88 (1 gold / 2 silver / 3 bronze from the race
//              spec at org +0x70), org +0x88 = medal + 1 (0 none), org +0x8c = time, 0x00358000 best time, then
//              0x0035e740 time difference and the lap event 0x0035e550
//   0x003f8980 failure (kind 3..6)          0x003f88e8 conductor +0xf858: finish-state of retired entries
// Not ported (refused by LicenseJudgeAccepts): ghost marks (org +0xe0 set: vf09 0x003f6140 + 0x00359c10) and the
// target-count rule +0xf85d (0x00368530). docs/research/license_tests_20261018.md; gate: gt4verify race_license_judge.
#include <cstdint>

#include "game/race/session_events.h"
#include "game/race/session_ram.h"

namespace gt4::game::race {

constexpr uint32_t kVtConductorLicense = 0x00685a40u;

// Everything the judge reaches outside the ported code is a SessionExternals call (car state machine 0x003454a8 ..).
bool LicenseJudgeAccepts(const GuestRam& ram, uint32_t conductor, uint32_t entry);
// 0x003f8d70(conductor, entry)
void LicenseJudge(const GuestRam& ram, uint32_t conductor, uint32_t entry, SessionExternals& ext);

// pieces (also used by the license session handlers)
bool LicenseStoppedInZone(const GuestRam& ram, uint32_t entry, uint32_t* fraction);   // 0x003f91f0
uint32_t LicenseFinishMode(const GuestRam& ram, uint32_t conductor, bool alternative); // 0x003f8818
void LicenseFinish(const GuestRam& ram, uint32_t conductor, uint32_t entry, uint32_t time, SessionExternals& ext);  // 0x003f8ab0
void LicenseFail(const GuestRam& ram, uint32_t conductor, uint32_t entry, int32_t kind, SessionExternals& ext);    // 0x003f8980
int32_t LicenseMedalTime(const GuestRam& ram, uint32_t organization, int32_t index);  // 0x003c0b88

// The DynamicsConductorLicense slots the progress evaluation 0x00358608 calls (course::RaceProgressHost), argument
// order as there. Laps (vf37 0x003f60d0 -> 0x003577f0) = *(s32*)org; sectors (vf42 0x0034c250) = course query.
uint32_t LicenseQuery34();                                                  // vf06 0x003f5fa0: 1
uint32_t LicenseQuery3c(const GuestRam& ram, uint32_t conductor);           // vf07 0x003f60f8: +0xf866 == 0
uint32_t LicenseQuery44(const GuestRam& ram, uint32_t conductor);           // vf08 0x003f6110
int32_t LicenseIndex4c(const GuestRam& ram, uint32_t conductor, uint32_t entryObject, int32_t which);   // vf09 0x003f6140
void LicenseSector(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t sector, int32_t time,
                   int32_t delta, SessionExternals& ext);                   // vf19 0x003f63a0 (slot 0x9c)
void LicenseFirstLine(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t time, SessionExternals& ext);   // vf20 0x003f64d0 (0xa4)
void LicenseLap(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t time, int32_t delta,
                SessionExternals& ext);                                     // vf21 0x003f6588 (0xac)
void LicenseStartLine(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t time, SessionExternals& ext);   // vf22 0x003f6760 (0xb4)
uint32_t LicenseGoal(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t time, int32_t delta,
                     SessionExternals& ext);                                // vf23 0x003f67e8 (0xbc)

}  // namespace gt4::game::race
