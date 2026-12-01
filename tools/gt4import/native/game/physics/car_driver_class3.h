#pragma once
// Native ports of the boarding / walk / blend helpers of the car controller 0x00403260 (CORE.GT4 US 1.01) used by
// geometry classes 2 / 3 and driver modes 3 / 4 / 5: the boarding state machine 0x00411fb0 -> 0x00412018 (state word
// C+24, walk 0x00411628 toward the grid side of 0x00411eb0, shift hints 0x0040ca58), the blend pair 0x004113b8 /
// 0x00411570 (0x004104b8) and the look switch 0x00411150. `d` is the driver block of 0x0040d0a0 (car_driver.h
// DriverSetup): A = [[d]] (controller +352), B = [[d+8]] (controller +64), C = [[d+12]] (the controller),
// W = [[d+16]] (car +4224), geometry = [d+20] (CarGeometry -> NormalCarGeometry), car = [d+24]. G = the global object
// 0x00846468 (0x0044f4c0). Pointer arguments are guest addresses read and written through `mem` (callers that pass
// their own stack locals resolve them through an overlay GuestBytes).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x0040d588(d): 1 when the body-frame speed d+248 lies strictly inside (-0x3e0e38e3, 0x3e0e38e3) (0.5 km/h), else 0.
uint32_t DriverBodySpeedSmall(const GuestBytes& mem, uint32_t d);
// 0x0040d5c8(d): 0 when 0 < B+120, else 1.
uint32_t DriverTimerIdle(const GuestBytes& mem, uint32_t d);
// 0x0040ca58(car, up*, down*, over*, gearOut*): gear shift hints from the engine speed car +0x738, throttle +0x58c,
// brake +0x590, gear byte +0x624 and the gear for speed of the smaller of car +56 / +60 (0x0036bf68); writes 1 (up: the gear
// value) to *up / *down / *over when the respective condition holds, never writes 0. gearOut == 0: not written.
void CtrlShiftHints(const GuestBytes& mem, uint32_t car, uint32_t up, uint32_t down, uint32_t over, uint32_t gearOut);
// 0x00411628(w0, w1, w2, w3, n, x*, y*, vx*, vy*, timer*, outA*, outB*, $f12 dt): walks the point (*x, *y) toward the
// grid side point of 0x00411eb0(w0..w3, n) with velocities *vx / *vy (accelerations G+40 / G+44, speed limits G+32 /
// G+36, damping 3.0 on y while |*y| >= 0.75); *outA / *outB = lean angles (+-0x3f490fda / +-0x3d0efa35) or 0;
// *timer += G+52 * dt below 1.0. Returns 1 when the point is (or arrives) on the target in y, else 0.
uint32_t CtrlWalkToSide(const GuestBytes& mem, uint32_t dt, int32_t w0, int32_t w1, int32_t w2, int32_t w3, int32_t n,
                        uint32_t x, uint32_t y, uint32_t vx, uint32_t vy, uint32_t timer, uint32_t outA, uint32_t outB);
// 0x004104b8(a0 mode, a1 state, $f12 a, $f13 b, $f14 v, $f15 dt): v moved by G+148 * dt toward 1 or 0 by the state
// (jump table 0x006a4630, states 0..35) and the mode byte, clamped to [0, 1].
uint32_t CtrlBlendStep(const GuestBytes& mem, uint32_t a, uint32_t b, uint32_t v, uint32_t dt, uint32_t mode, int32_t state);

// CarGeometry virtuals of this group on the geometry object d+20: vtable +0x10 / +0x58 / +0x90 / +0x108 ->
// 0x0038dd08 / 0x0038deb8 / 0x0038e008 / 0x0038e4c8, inner object +28 with NormalCarGeometry targets 0x0038d2d8 /
// 0x0038d610 / 0x0038d818 / 0x0038da08, and a valid data block (inner +8 -> +80). False (nothing written) otherwise.
bool CtrlClass3Accepts(const GuestBytes& mem, uint32_t d);
// 0x00412018(d): boarding state machine (C+24 states 0..9, C+0 / C+4 gears, B+108 timer) with three PD channels
// A+28 (rate B+28, curve 0x004145c8), A+40 (B+40, +-0x3f490fda) and A+44 (B+44, +-0x3d0efa35), then A+48 toward the
// weight from A+28 (rate 5 / s). Requires CtrlClass3Accepts.
void CtrlBoarding(const GuestBytes& mem, uint32_t d);
// 0x00411fb0(d): CtrlBoarding when W+0 is 1 or 4.
void CtrlBoardingUpdate(const GuestBytes& mem, uint32_t d);
// 0x004113b8(d): A+128 / A+132 = CtrlBlendStep(byte C+48 / C+49, state, A+28, A+192, A+128 / A+132, dt) where the
// state C+24 goes to the first (vf +0x90 < vf +0x58) or the second channel (the other one gets 0) when geometry
// vf +0x108 is 1, else 0 to both. Requires CtrlClass3Accepts.
void CtrlBlendPair(const GuestBytes& mem, uint32_t d);
// 0x00411570(d): A+128 = CtrlBlendStep(byte C+48, 0, A+28, A+192, A+128, dt); A+132 = 1.0.
void CtrlBlendSingle(const GuestBytes& mem, uint32_t d);
// 0x00411150(d, enable): look switch: bytes C+48 / C+49 (0x00386030 sets C+48 / C+49 to 4 or 7) by the steering angles
// A+72 / A+76 and the timer B+116 (+dt; thresholds 0.25 / 2.0); B+116 = 0 when C+48..+51 bytes pairs differ.
void CtrlLookSwitch(const GuestBytes& mem, uint32_t d, uint32_t enable);

} // namespace gt4::game
