#pragma once
// Native ports of the clutch / gearbox logic of the drivetrain step 0x003535b0 of CORE.GT4 US 1.01: clutch state
// byte car+0x626 (0 free, 1 locked, 2 engaging, 3 shifting), gear byte +0x624, shift timer +0x62a, auto-gearbox
// timers +0x62b..+0x62e, shift inputs s8 +0x566 (neutral) / +0x567 (up > 0, down < 0). `car` = byte image of the
// car object, `spec` = image of its spec block (drive block at spec+0x234). Verified by gt4verify rows phys_* /
// cap_phys_* (docs/research/vu0.md).
#include <cstdint>

namespace gt4::game {

// 0x003f1e30(p, x): (p[+0x83] * x) >> 7 (32-bit product).
uint32_t PhysScaleByte(const uint8_t* p, uint32_t x);
// 0x0036bee0(car, -): upshift rpm u16 spec[+0x262] (scaled by car[+0x83] for mode byte +0x56a == 1, +0x56b == 0).
int32_t PhysUpshiftRpm(const uint8_t* car, const uint8_t* spec);
// 0x0036bf28(car, g): downshift rpm u16 spec[+0x260 + 2g] (scaled by car[+0x83] for s8 +0x56a == 1).
int32_t PhysDownshiftRpm(const uint8_t* car, const uint8_t* spec, int64_t g);
// 0x0036bf68(car, v): lowest gear whose upshift speed exceeds v (0 for v < 0; 1 for drive kinds 1 / 3).
int64_t PhysGearForSpeed(const uint8_t* car, const uint8_t* spec, uint32_t v);
// 0x0036c098(car + 0x104): throttle-based target gear offset +0x62b with hysteresis counters +0x62c / +0x62d.
void PhysGearTiming(uint8_t* car);
// 0x0036c160(car, automatic): automatic gearbox decision: target gear or -1. `g` = image of the 4 bytes 0x00622118
// (mode, down / up / throttle offsets in 100 rpm units).
int64_t PhysAutoGear(uint8_t* car, const uint8_t* spec, const uint8_t* entry, int64_t automatic, const uint8_t* g);
// 0x0036c8e8(car): requested gear or -1 (held cars: 1 unless already in 1; else by transmission byte +0x546 through
// 0x0036c160 / 0x0036c690 / 0x0036c780 / 0x0036c850).
int64_t PhysGearRequest(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* g);
// 0x0036beb8(car, g): gear +0x624 = g unless spec[+0x32] == 4 and g == 0.
void PhysSetGear(uint8_t* car, const uint8_t* spec, int64_t g);
// 0x00351dc8(car): applies PhysGearRequest (clutch state, shift slot byte via 0x0035a5f8).
void PhysGearChange(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const uint8_t* g);
// 0x00351eb0(car): simple forward / reverse / neutral selection for drive kinds 1 / 3 and spec[+0x32] == 2.
void PhysGearSelectSimple(uint8_t* car, const uint8_t* spec);
// 0x00350fb8(car): clutch state machine (+0x610 / +0x614 / +0x618 / +0x598).
void PhysClutchUpdate(uint8_t* car, const uint8_t* spec);
// 0x003511a0(car): clears +0x610 / +0x614, clutch update (0x00351178 for drive kind 3), wheel brake torques
// w[+0x78] = w[+0x64] * spec[+0x1010 + 4k] (+ handbrake +0x594 * spec[+0x1018] on the rear side), wheel flags w[+0x46].
void PhysDrivetrainPrep(uint8_t* car, const uint8_t* spec, const uint8_t* entry);

} // namespace gt4::game
