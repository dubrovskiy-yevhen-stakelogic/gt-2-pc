#pragma once
// Native ports of the per-car speed bookkeeping step 0x0035de20 of CORE.GT4 US 1.01 (called from the per-car update
// 0x00344530) and its helpers. `car` = byte image of the car dynamics object, `spec` = image of the block at
// car[+0x10], `entry` = image of its 0x00359510 table entry. Verified by gt4verify rows phys_* / cap_phys_*
// (docs/research/vu0.md).
#include <cstdint>

namespace gt4::game {

// Image-resident blocks the distance counters use: `consts` = 0x00620320 (36 bytes, filled once by 0x00350678 from
// `bytes` = 0x00620cd8 block, flag at +0xcc), `limit` = float 0x00620b18.
struct DistanceBlocks {
    uint8_t* consts;
    uint8_t* bytes;
    uint32_t limit;
};

// 0x003435e8 / 0x00343708 / 0x003439e8 (p = car + 0x6dc, d = distance step), skipped while byte p[+0x14] != 0:
// p[+4] = min(p[+4] + d, consts[+0xc]); p[+8] += d (when it was negative and reaches 0 it restarts at
// -3 * consts[+0x14]), then min(p[+8], consts[+0x1c]); p[+0x10] = min(p[+0x10] + d, limit).
void PhysDistanceCounterA(uint8_t* p, uint32_t d, const DistanceBlocks& b);
void PhysDistanceCounterB(uint8_t* p, uint32_t d, const DistanceBlocks& b);
void PhysDistanceCounterC(uint8_t* p, uint32_t d, const DistanceBlocks& b);
// 0x0035d990(car): driven-axle rim speeds car[+0x630 + 4a] = ratio * (rim speed of the axle's wheel pair) / 2
// (ratio spec[+0x2cc + 4 entry[16+a]], or spec[+0x2cc + 4 spec[+0x237]] when spec[+0x235] != 0), skipped for
// undriven axles without a free wheel; free wheels (w[+0x46] == 0) first get w[+0x20] = cos(w[0]) w[+0x28] -
// sin(w[0]) w[+0x2c]. Nothing for drive kind 3 with +0x594 != 0 and |forward speed| < 1 km/h.
// Returns false (nothing written) for more than 4 axles or wheel/axle indices > 3 (the original's stack array
// overflows).
bool PhysAxleRimSpeeds(uint8_t* car, const uint8_t* spec, const uint8_t* entry);
// 0x0035de20(car): PhysBodyVelocity, |speed| +0x6c8 from the forward speed, odometer 0x0035dd00, distance counters
// (unless byte +0x6f0), maximum speed +0x6cc (unless byte +0x5b6), speed filters 0x0035dc08, then PhysAxleRimSpeeds.
// `table`/`g784`/`g788` as for PhysBodyVelocity. Returns false like PhysAxleRimSpeeds (checked first).
bool PhysSpeedUpdate(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* table, uint32_t g784,
                     uint32_t g788, const DistanceBlocks& b);

} // namespace gt4::game
