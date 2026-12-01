#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
// HUD envelopes, including the mirror visibility ratio. All time arguments are EE float bits.
#include "game/race/session_ram.h"

namespace gt4::game::race {
void DisplayEnvelopeInit(const GuestRam& ram, uint32_t object); // 0x003a9758
void DisplayEnvelopeStep(const GuestRam& ram, uint32_t object, uint32_t dt); // 0x003a9780
void DisplayEnvelopeRise(const GuestRam& ram, uint32_t object, uint32_t duration); // 0x003a9850
void DisplayEnvelopeFall(const GuestRam& ram, uint32_t object, uint32_t duration); // 0x003a98a0
void DisplayEnvelopeSchedule(const GuestRam& ram, uint32_t object, uint32_t delay, uint32_t hold,
                             uint32_t rise, uint32_t fall); // 0x003a98e8
void DisplayEnvelopeReset(const GuestRam& ram, uint32_t object); // 0x003a99a8
} // namespace gt4::game::race
