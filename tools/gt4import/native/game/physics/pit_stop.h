#pragma once
// Native ports of the pit stop step 0x0035c0b8 of CORE.GT4 US 1.01 (called by 0x00357700 while the halfword timer
// car[+0x5be] is non-zero) and its helpers: 0x0035bf08 (+ case 10 of 0x003f1bd8), 0x00361798, 0x00362e58.
// Verified by gt4verify rows phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x0035bf08(car, a, b, c, mode): clears car[+0x750], fills the conductor request slot (+0xf910 + 4 * car[+0x544])
// unless it is busy with a == 254; mode 0 / 1 (by car byte +0x56a) also posts request 10 via 0x003f1bd8.
void PhysPitRequest(const GuestBytes& mem, uint32_t car, uint8_t a, uint8_t b, uint8_t c, uint8_t mode);
// 0x00362e58(car, i): resets wheel i grip factor / temperature / wear state from the tyre parameter block.
void PhysWheelTyreReset(const GuestBytes& mem, uint32_t car, int64_t i);
// 0x00361798(spec, axles, -): rescales the tyre record grips +0 of the front (1), rear (2) or all records by the
// record load curve; spec byte +0x104a = records differ.
void PhysTyreGripRescale(const GuestBytes& mem, uint32_t spec, uint64_t axles);
// True when 0x0035c0b8 runs without the tyre model rebuild frame (timer 646 -> 645 with a new compound), which
// needs the car model loader 0x003f3b68 (not ported).
bool PhysPitStopAccepts(const GuestBytes& mem, uint32_t car);
// 0x0035c0b8(car). Returns false (and writes nothing) when PhysPitStopAccepts is false or `mem` is incomplete.
bool PhysPitStop(const GuestBytes& mem, uint32_t car);

} // namespace gt4::game
