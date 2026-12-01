#pragma once
// Native ports of the car-pair pass 0x003f4638 of CORE.GT4 US 1.01 (per frame, every pair of cars) and its helpers.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/physics_port.md section 11).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00343bf0(car): 1 when the car takes no part in car contacts (byte +0x545 set, or AI state byte +0x30 == 4).
uint64_t PhysCarOutOfContact(const uint8_t* car);
// 0x003f40f8(out, a, b): pair test of cars a / b. Returns 0 when either is out of contact, their +0x5b5 bit 0x10
// differs, the distance of the positions +0x104 is above 100 (out[+0x10] = distance is still written) or the
// height difference exceeds the spec half heights (+12) + 5; otherwise out[0..3] = the offset b - a projected on
// the axes +0x110 / +0x11c of a (+) and of b (-) and returns 1.
uint64_t PhysCarPairTest(uint8_t* out, const uint8_t* a, const uint8_t* specA, const uint8_t* b, const uint8_t* specB);

// 0x003f4520(dist, f13, f14, f15, f16, f17): pair zone code. 0 when dist > 50; low nibble 1..6 from f13 against
// -4 f16, -f16, 0, f15, 4 f15; high nibble 0x10..0x70 from f14 against -4 f17, -f17, -f17 / 2, f17 / 2, f17, 4 f17.
uint64_t PhysCarPairZone(uint32_t dist, uint32_t f13, uint32_t f14, uint32_t f15, uint32_t f16, uint32_t f17);
// 0x003f44a0(-, car, x, y): above 100 km/h (+0x640 > 27.78 m/s) and with -1.5 v < x < 0 and |y| < spec +8:
// (1.5 v + x) / (1.5 v); otherwise 0.
uint32_t PhysCarPairOverlap(const uint8_t* car, const uint8_t* spec, uint32_t x, uint32_t y);

// AI neighbour sensors of a car (block b = car + 20).
// 0x004694a0(b): clears +68 and bytes +72..+79, +83 = -1, +88 / +92 / +96 = 1000, +100 = -1000.
void AiSensorReset(uint8_t* b);
// 0x004694f8(b, dist, x, y, a, bw, h): marks the zone bytes +72..+79 (2 = close, 1 = near) and the side gaps +88 / +92
// for a neighbour at offset (x, y) with the half extents a / bw (length) and h (width).
void AiSensorUpdate(uint8_t* b, uint32_t dist, uint32_t x, uint32_t y, uint32_t a, uint32_t bw, uint32_t h);
// 0x00469868(car, other): forgets the follow target +101 when it is `other` (index +0x544).
void AiTargetClear(uint8_t* car, const uint8_t* other);
// 0x00469888(car, other, gap, closing): keeps the neighbour with the smallest time gap in +116 / +120 / +103.
void AiTargetCandidate(uint8_t* car, const uint8_t* other, uint32_t gap, uint32_t closing);
// 0x00469918(car, other, -, -, gap, closing): candidate update, follow target +101 and urgency +88 (= b +68).
void AiTargetSelect(uint8_t* car, const uint8_t* other, uint32_t gap, uint32_t closing);
// 0x003f42d0(a, b, gapOut, closingOut, -, y): course-distance gap of b ahead of a (lap distance +0x5a8 with wrap at
// the course length, minus the spec half lengths) and closing speed +0x754; 0 when b is not ahead or is beside.
uint64_t PhysCarPairGap(const GuestBytes& mem, uint32_t a, uint32_t b, uint32_t* gap, uint32_t* closing, uint32_t y);
// 0x003f4638(conductor): pass over all car pairs (pair test, AI sensors, zone codes, follow targets, slipstream
// overlap -> car +0x6a0, chain lengths -> car +126).
void PhysCarPairs(const GuestBytes& mem, uint32_t conductor);

// 0x004146e8(obj): per ordered car pair (i, j) of obj = {conductor, s16 counters [6][6] at +4, u8 states [6][6]
// at +76}: counter up to 300 while the pair overlap (0x003f4450) is positive, down to 0 otherwise; the state machine
// 0 none / 1 near / 2 / 3 follows the pair zone code (0x003f40a8, low nibble) and the reverse state.
void PhysPairStates(const GuestBytes& mem, uint32_t obj);

} // namespace gt4::game
