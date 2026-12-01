#pragma once
// Native port of the per-car wheel contact summary 0x00369888 of CORE.GT4 US 1.01 (surface class of each wheel from
// its contact point, surface grip noise 0x00369640, contact counters, off-road flags) and its helpers.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/physics_port.md section 11).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00369640(a, b, k, mode): s = sin(k a) + cos(k b); mode 1 -> s * |s|, otherwise s.
uint32_t PhysSurfaceWave(uint32_t a, uint32_t b, uint32_t k, int64_t mode);
// 0x003f4e40(contact): surface class byte +49, remapped for flag +51 bit 2 (0 / 7 -> 20, 1 / 10..12 -> 21, 9 -> 22).
uint32_t PhysContactSurface(const uint8_t* contact);
// True when the two conductor virtuals 0x00369888 calls (vtable +0x180 / +0x188) have known targets
// (0x0035fa48 returns 1; 0x003479f8 does nothing).
bool PhysWheelContactsAccepts(const GuestBytes& mem, uint32_t car);
// 0x00369888(car). Returns false (and writes nothing) when PhysWheelContactsAccepts is false.
bool PhysWheelContacts(const GuestBytes& mem, uint32_t car);

} // namespace gt4::game
