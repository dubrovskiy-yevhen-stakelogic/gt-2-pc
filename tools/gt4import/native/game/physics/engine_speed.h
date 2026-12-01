#pragma once
// Native port of the engine-speed step 0x003519b8 of CORE.GT4 US 1.01 and its subtree (docs/research/car_state.md:
// it writes the engine angular speed +0x600). `car` = byte image of the car dynamics object, `spec` = image of the
// block at car[+0x10] (at least 0x1100 bytes), `entry` = image of the 0x00359510 table entry of spec,
// `g` = image of the global block 0x008438dc..0x00843924 (EngineGlobals::kBase). Verified by gt4verify rows
// phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

namespace gt4::game {

struct EngineGlobals {
    static constexpr uint32_t kBase = 0x008438dcu;
    static constexpr uint32_t kSize = 0x48u;
    const uint8_t* bytes;   // image of [kBase, kBase + kSize)
    uint32_t At(uint32_t address) const;
};

// 0x0034ec30(table, a s16, b s16, out[2]): out[i] = shape(table, (a|b), i) for the segments with a nonzero
// coefficient table[+0xe4 + 4i] (out zeroed first); returns 1 + sum.
uint32_t PhysShapeSum(const uint8_t* table, int64_t a, int64_t b, uint8_t* out);
// 0x0034ecf0(table, a, b, out): min(PhysShapeSum(...), table[+0xfc] + 1).
uint32_t PhysShapeSumClamped(const uint8_t* table, int64_t a, int64_t b, uint8_t* out);
// 0x00355e40(car, x, g): s8 car[+0x78d] += trunc(x * g[0x00843920]), clamped to [-100, 100].
void PhysFuelGaugeStep(uint8_t* car, uint32_t x, const EngineGlobals& g);
// 0x00355e88(car, x, g): PhysFuelGaugeStep, then car[+0x788] = min(car[+0x788] + x, g[0x008438dc]); returns x
// reduced by the overflow.
uint32_t PhysFuelAdd(uint8_t* car, uint32_t x, const EngineGlobals& g);
// 0x00354b78(car, spec, throttle): fuel consumption (+0x5c4 used, +0x5d4 tank, +0x5e0/+0x5e4/+0x5e8 boost-like
// timer), skipped for drive kind 3 (spec[+0x246]).
void PhysFuelConsumption(uint8_t* car, const uint8_t* spec, uint32_t throttle);
// 0x003554a0(car, spec, throttle): engine torque factor (shape table spec+0x134, s16 states +0x5f8/+0x5fa/+0x5fc,
// +0x5f4/+0x604/+0x608/+0x60c, flag bytes +0x70a/+0x70b), then the rev limiter 0x00355410 and the fuel step
// 0x00354b78. Returns the limited value.
uint32_t PhysEngineTorque(uint8_t* car, const uint8_t* spec, uint32_t throttle);
// 0x00355f80(car, spec, g): variant for drive mode 7 (globals 0x008438dc..f4), then PhysEngineTorque and PhysFuelAdd.
uint32_t PhysEngineTorqueMode7(uint8_t* car, const uint8_t* spec, const EngineGlobals& g);
// 0x00350f48 (tail of 0x003519b8): tachometer target s16 +0x5fe = trunc(+0x600 * 60 / 2pi), at least 0 for drive kind
// 4 and at least spec[+0x202] - 1 otherwise.
void PhysRpmTargetClamped(uint8_t* car, const uint8_t* spec);
// 0x003519b8(car, spec, entry, g): engine angular speed +0x600 from the clutch state byte +0x626 (0: free revving
// from the torque factor, 1: locked to the drive train, 2/3: engaging), wheel rim speeds w[+0x20] for the driven
// wheels, rev limits spec[+0x200]/[+0x202]; then 0x0035a5f8 and 0x00350f48.
void PhysEngineSpeed(uint8_t* car, const uint8_t* spec, const uint8_t* entry, const EngineGlobals& g);

} // namespace gt4::game
