#pragma once
// Pit rules of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2): 0x0035b060(car, $f12, $f13), called
// by 0x00359008 after the race progress of the car, with its callees: pit entry / lane / box state changes
// (0x003453a0 / 0x00345400 / 0x00345450 / 0x00345228, ai_driver.h), the pit line set queries 0x0034c780 /
// 0x0034c7a0 / 0x0034c7c0 (line 4 of the conductor line set +0xda50), the pit counter 0x0035ad10, the work flags
// 0x0035af18, the pit-out event 0x0035adf0, the information event push 0x0035e000 (RaceDisplayInformationEvent,
// type 0x14), the box stop (car reset 0x00363560, box pose 0x0036c9f8) and the refuel step 0x00354d60.
// Car state (P = car + 260): u8 P+1127 race state (2 pit entry, 3 pit lane / box, 4 leaving the box), u16 P+1208
// work flags (0x40 / 0x80 tyres, 0x100 fuel, 0x20 / 0x200 progress), u16 P+1210 box timer (721 at the stop),
// s8 P+1207 box index, u8 P+1201 bits (1 line jump, 4, 8 pit request, 0x10 inside the pit area).
// docs/research/pit_stops_20261018.md; verified by gt4verify rows cap_pit_rules / syn_pit_rules and the DEV loop.
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// True when 0x0035b060 runs natively for this car: conductor virtuals +0x128 = 0x003577f0 and +0x198 =
// 0x0035af10, race virtual +0x120 = 0x0038b980 (race +0xe408), display event list below 256 entries (no eviction
// through the interrupt guard). Side-effect free.
bool PhysPitRulesAccepts(const GuestRam& g, uint32_t car);
// 0x0035b060(car, f12 = distance after the progress (car +0x5a8), f13 = distance before (car +0x99c at the entry of
// 0x00359008)). Returns false (nothing written) when PhysPitRulesAccepts is false.
bool PhysPitRules(const GuestRam& g, uint32_t car, uint32_t f12, uint32_t f13);

// Pieces (also used by the verification rows).
uint32_t PitLineDistance(const GuestRam& g, uint32_t cond, int32_t index);   // 0x0034c780 -> 0x0046bdc0
uint32_t PitBoxDistance(const GuestRam& g, uint32_t cond, int32_t index);    // 0x0034c7a0 -> 0x0046be20
uint32_t PitBoxHeading(const GuestRam& g, uint32_t cond, int32_t index);     // 0x0034c7c0 -> 0x0046be70
uint32_t PitWorkFlags(const GuestRam& g, uint32_t car);                      // 0x0035af18
void PitCountUp(const GuestRam& g, uint32_t cond, uint32_t index);           // 0x0035ad10
void PitRefuel(const GuestRam& g, uint32_t car, uint32_t f12);               // 0x00354d60

// Dynamics step 0x0034db30, start-delay counter cond +0xcbfc + 4 i reaching 1 (0x0034ddb0..0x0034dde8): the counter
// becomes 0 and 0x0035df80(*(cond), 4, car +0x544, 0) pushes typed event 4 (car +0x5c0 keeps its value). False
// (nothing written) when the display event list is full (eviction runs under the interrupt guard).
bool StartDelayEndAccepts(const GuestRam& g, uint32_t cond);
void StartDelayEnd(const GuestRam& g, uint32_t cond, uint32_t car, uint32_t counter);

} // namespace gt4::game::physics
