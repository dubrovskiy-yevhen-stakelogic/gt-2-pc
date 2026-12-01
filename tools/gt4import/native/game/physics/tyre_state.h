#pragma once
// Native ports of the per-car tyre / aero steps called by 0x00357700 of CORE.GT4 US 1.01: tyre temperature / wear
// grip factors 0x00356ef0, wheel grip 0x00357418, wheel slip direction 0x00357690 / 0x003575e0, aero / drag
// 0x003f3090 / 0x003f2db8, engine output scaling 0x0034e9a0 / 0x00350868 and 0x0035acb0.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x00356ef0(car, t): per wheel grip factor w[+0x50] and state byte w[+0xb1] from temperature w[+0xac] (t[+0x68])
// and wear w[+0xa8] (t[+0x69]) against the thresholds of the tyre parameter block t (= car[+4] + 4), floored at the
// tyre record value +0x68. Returns 0 when neither model is active or byte car[+0x5b5] has bit 0x10, else 1.
uint64_t PhysTyreCondition(const GuestBytes& mem, uint32_t car, uint32_t t);
// 0x003573a8(spec, i, x): x / spec[+0x2d4 + 4k], k = entry[20+i].
uint32_t PhysLoadRatio(const uint8_t* spec, const uint8_t* entry, int64_t i, uint32_t x);
// 0x00357418(car): wheel grip w[+0x4c] (record curves +0x1ac and spec+0x3b8 + 12k, tyre grip, AI grip scale) and
// record byte +0x1da copied to w[+0xdd].
void PhysWheelGrip(const GuestBytes& mem, uint32_t car);
// 0x003575e0(out, a, b): out = weight of |(a, b)| (0 below 1 km/h, 1 above 10 km/h); returns atan2(-b, a) or 0.
uint32_t PhysSlipDirection(uint8_t* out, uint32_t a, uint32_t b);
// 0x00357690(car): per wheel w[+0x30] = PhysSlipDirection(w + 0x60, w[+0x28], w[+0x2c]).
void PhysWheelSlipDirections(uint8_t* car, const uint8_t* entry);
// 0x003f3090(car): aero: downforce share +0x6a4 (rate globals 0x00622314 / 0x00622318), drag +0x6a8, lift
// +0x6ac / +0x6b0 by angle of attack, then 0x003f2db8 (rear wing for spec byte +0x1077). `g` = image of
// 0x0062230c..0x0062231b.
void PhysAero(uint8_t* car, const uint8_t* spec, const uint8_t* g);
// 0x00350868(consts, p): engine output factor from the distance counters p[+4] / p[+8] (consts 0x00620320 via
// 0x00350678); 1 when byte p[+0x14] is set.
uint32_t PhysCounterFactor(uint8_t* consts, uint8_t* bytes, const uint8_t* p);
// 0x0034e9a0(curve, x, p): GeoCurveBinary(curve, x) * PhysCounterFactor(p or a cleared block).
uint32_t PhysEngineOutput(const GuestBytes& mem, uint32_t curve, uint32_t x, uint32_t p);
// 0x0035acb0(car): counts byte +0x6ff down (not below 0, 255 stays).
void PhysCountdown(uint8_t* car);
// 0x00357700(car): pit stop (0x0035c0b8 while car[+0x5be] != 0), countdown, time scale, mass, aero, engine output
// +0x5ec / +0x5f0, vertical load +0x6c0, wheel grip, slip directions. Returns false (and writes nothing) when the pit
// stop step would need the unported model rebuild (PhysPitStopAccepts) or `mem` is incomplete.
// `rebuild`: the pit stop's tyre model rebuild (pit_rebuild.h), nullptr = that frame refuses.
class PitRebuild;
bool PhysTyreStepAccepts(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild = nullptr);
bool PhysTyreStep(const GuestBytes& mem, uint32_t car, const PitRebuild* rebuild = nullptr);

} // namespace gt4::game
