#pragma once
// Native ports of the AI driver (the per-car driver state at car + 0x14, run by 0x003f3400 / 0x00465078) of
// CORE.GT4 US 1.01, bit for bit (decision D2). `drv` = guest address of the driver state (car + 0x14):
//   +0x14 f32 throttle rate, +0x2c f32, +0x30 f32 steer, +0x34 f32 throttle, +0x38 f32 brake, +0x3c s16 / u8 flag,
//   +0x3e u8, +0x1e u8 mode, +0x52 u8 countdown, +0xe4 conductor-side table, +0xe8 car (dynamics object).
// `car` = guest address of the car dynamics object (docs/research/car_state.md).
// Verified on oracle captures by gt4verify rows "cap_ai_*" (docs/research/physics_port.md).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

uint32_t AiParams(const GuestRam& g, uint32_t drv);                       // 0x00463bb8 -> per-car AI parameter block
uint32_t AiSpeedCurve(const GuestRam& g, uint32_t params, uint32_t v);    // 0x00464e88 ($f12 = v) -> f32
void AiResetOutputs(const GuestRam& g, uint32_t drv);                     // 0x00464ed8
uint32_t AiRatioClamp(uint32_t a, uint32_t b, uint32_t base, uint32_t k); // 0x004646f8 ($f12..$f15) -> f32
void AiCornerThrottle(const GuestRam& g, uint32_t drv, uint32_t f12, uint32_t f13);  // 0x00464770
void AiSteerToward(const GuestRam& g, uint32_t drv, uint32_t target);     // 0x00464bb0 (rate-limited +0x30)
void AiCoast(const GuestRam& g, uint32_t drv);                            // 0x00464e40
uint32_t AiThrottleForSpeed(const GuestRam& g, uint32_t car, uint32_t v); // 0x003f76e8 -> f32 in [0, 1]
// 0x00464c80(drv, $f12): stop / stuck handling; returns v0 (only meaningful on the "stopped" path).
uint64_t AiStopCheck(const GuestRam& g, uint32_t drv, uint32_t f12);
void CarSetWheelInput(const GuestRam& g, uint32_t car, uint32_t v);       // 0x00343cf8 (every wheel +0x1c8 + 0xec*i)
void CarSetBrake(const GuestRam& g, uint32_t car, uint32_t v);            // 0x00343d60 (+0x590, then 0x00343cf8)
void AiApplyOutputs(const GuestRam& g, uint32_t drv);                     // 0x00464f38
// 0x004649f0(lineSet, line, hint, &x, &y, &h, $f12 = distance) -> heading of the line at `distance` (atan2).
uint32_t AiLineHeading(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t outX, uint32_t outY,
                       uint32_t outH, uint32_t distance);
uint32_t AiLineHeadingHost(const GuestRam& g, uint32_t lineSet, int32_t line, int32_t hint, uint32_t* outX, uint32_t* outY,
                           uint32_t* outH, uint32_t distance);
// Corner planning (0x00463ea8 tree). Conductor virtual 6 is assumed to be 0x00358248 (returns 0); other handlers
// are flagged and reported by AiTakeUnsupported() (true once, then cleared).
bool AiTakeUnsupported();
uint32_t AiRandom(const GuestRam& g, uint32_t drv);                                  // 0x00463960 (u16 LCG at +104)
uint32_t AiRandomLerp(const GuestRam& g, uint32_t drv, uint32_t lo, uint32_t hi);    // 0x00463988
bool CarIsRacing(const GuestRam& g, uint32_t car);                                   // 0x003f33d8
uint32_t AiGripScale(const GuestRam& g, uint32_t car, int32_t sel);                  // 0x00467470
void CarStatAdd(const GuestRam& g, uint32_t base, int32_t row, int32_t col, int32_t add);  // 0x004682a0
void CarStatSpread(const GuestRam& g, uint32_t base, int32_t row, int32_t x);        // 0x004682d0
int32_t CarTyreBand(const GuestRam& g, uint32_t car);                                // 0x00468458
void AiRecordCornerStat(const GuestRam& g, uint32_t car, uint32_t kind, uint32_t speed);  // 0x004684a8
uint32_t AiCornerSpeed(const GuestRam& g, uint32_t drv, int32_t idx);                // 0x004674f0 -> m/s
void AiNextCorner(const GuestRam& g, uint32_t drv);                                  // 0x004679c0
uint32_t AiBrakePlan(const GuestRam& g, uint32_t drv);                               // 0x00463ea8 -> throttle scale
// Line changes / overtaking (0x00469ae8 tree). Lines: 1 / 2 = left / right, 6 = centre, 3 / 4 special.
int32_t AiLineSubstitute(const GuestRam& g, uint32_t lineSet, uint32_t line);       // 0x0046bb48 (first existing)
int32_t AiLeftLine(const GuestRam& g, uint32_t lineSet, int32_t line);              // 0x0046bc80
int32_t AiRightLine(const GuestRam& g, uint32_t lineSet, int32_t line);             // 0x0046bc98
void AiResyncLine(const GuestRam& g, uint32_t drv);                                 // 0x00467aa8
void AiSetLine(const GuestRam& g, uint32_t drv, uint32_t line);                     // 0x00463c00
uint32_t AiChangeLine(const GuestRam& g, uint32_t drv, uint32_t line, uint32_t immediate);  // 0x00463c28 -> v0
void AiOvertake(const GuestRam& g, uint32_t drv);                                   // 0x00469ae8
// 0x00465078: the per-frame AI driver of one car (look-ahead target, line blending and lateral offset, heading
// error, drive mode / reverse recovery, PD steering, corner throttle and braking, traction control, pace speed).
// Writes the driver outputs (+0x30 steer, +0x34 throttle, +0x38 brake ...) and the car's target point +0x620/+0x624
// (car +260 + 1564/1568). Conductor virtual 6 is assumed to be 0x00358248 (see AiTakeUnsupported).
void AiDrive(const GuestRam& g, uint32_t drv);
// Car race-state machine (P = car + 260: s8 +1126 race kind, 4 = not racing; u8 +1127 state 0 racing, 1 normal,
// 2 pit entry, 3 pit lane, 4 pit box, 5 finished, 6 retired, 7 stopped, 8 coasting). Bindings for the session
// layer's SessionExternals (game/race/session_events.h) and the pit rules 0x0035b060. All return v0.
void CarSetRaceState(const GuestRam& g, uint32_t car, uint32_t state);   // 0x00464c38
uint32_t CarStartLine(const GuestRam& g, uint32_t car);                  // 0x00345228
uint32_t CarStateDefault(const GuestRam& g, uint32_t car);               // 0x003452f0
uint32_t CarPitEnter(const GuestRam& g, uint32_t car);                   // 0x003453a0 (line 3, state 2)
uint32_t CarPitLane(const GuestRam& g, uint32_t car);                    // 0x00345400 (line 4, state 3)
uint32_t CarPitBox(const GuestRam& g, uint32_t car);                     // 0x00345450 (line 3, state 4)
uint32_t CarStateFinish(const GuestRam& g, uint32_t car);                // 0x003454a8 (state 5)
uint32_t CarStateRetire(const GuestRam& g, uint32_t car);                // 0x00345520 (state 6)
uint32_t CarStateStop(const GuestRam& g, uint32_t car);                  // 0x00345598 (state 7)

// Per-car control wrapper of the controller stage 0x00349fd0 for AI cars.
void CarAutoClutch(const GuestRam& g, uint32_t p);                                 // 0x00348368 (p = car + 260)
uint32_t ConductorGridOffset(const GuestRam& g, uint32_t cond, int32_t idx);       // 0x0034c1c8
void AiLaunchControl(const GuestRam& g, uint32_t drv, int32_t v);                  // 0x00463cd8 (start revs)
void AiCarControl(const GuestRam& g, uint32_t car, uint32_t ctl);                  // 0x003f3400

} // namespace gt4::game::physics
