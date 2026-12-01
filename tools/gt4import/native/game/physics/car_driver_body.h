#pragma once
// Native ports of the per-frame body / head / hand channels of the car controller 0x00403260 (CORE.GT4 US 1.01) used
// by geometry classes 2 / 3 (data byte +2 not 32 / 33) and driver modes 3 / 4 / 5. `d` is the driver block of
// 0x0040d0a0 (car_driver.h DriverSetup): A = [[d]] (controller +352), B = [[d+8]] (controller +64), C = [[d+12]]
// (the controller). Every channel is a critically damped spring of the original: value += rate * dt after
// rate += (gain * (target - value) - damping * rate) * dt, then clamped.
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x004043c8($f12 a, $f13 b, d): body lean A+12 (rate B+12, target b + global +28, limit [0, a + global +24]) and A+4
// (rate B+4, limit +-0.2618) driven by the body-frame acceleration d+264 / d+256 through the accumulator B+104
// (+-dt*4000, |B+104| <= 2000). Returns 1 when the accumulator saturated.
uint32_t CtrlBodyLean(const GuestBytes& mem, uint32_t d, uint32_t a, uint32_t b);
// 0x00404890($f12 a, d): head roll A+104 (B+216) and B+208 (B+212) from the car roll (0x00344888) and the lateral
// acceleration; A+8 (B+8) / A+0 (B+0) with the accumulator B+100 (+-dt*1000, |B+100| <= 500); look gain A+100.
uint32_t CtrlHeadRoll(const GuestBytes& mem, uint32_t d, uint32_t a);
// 0x004051e0(d): seat height A+16 / B+96 / B+16 under gravity against the world point d+180 and global +20.
void CtrlSeat(const GuestBytes& mem, uint32_t d);
// 0x004053a8(d): A+140 / A+144 from the hand weights A+56 / A+60.
void CtrlHandSpread(const GuestBytes& mem, uint32_t d);
// 0x00405470(d) / 0x00405668(d): pedal channels A+20 (B+20, car +0x598) and A+24 (B+24, car +0x590).
void CtrlPedalA(const GuestBytes& mem, uint32_t d);
void CtrlPedalB(const GuestBytes& mem, uint32_t d);
// 0x00405800(d): A+168 (B+220) toward A+8 / 4; A+228 (B+252) / A+232 (B+256) from B+208 and the driver mode.
void CtrlHeadTilt(const GuestBytes& mem, uint32_t d);
// 0x00405c68(d, flag, seed*): blink / glance timer A+148 with the random level B+200 (game LCG at `seed`).
void CtrlBlink(const GuestBytes& mem, uint32_t d, uint32_t flag, uint32_t seed);
// 0x004060a8(d, seed*): breathing / bounce A+152 (B+204) from the body-frame speed d+248.
void CtrlBounce(const GuestBytes& mem, uint32_t d, uint32_t seed);
// 0x00406388(d): hand weights A+56 / A+60 from B+144 / B+148 and globals +120..+132.
void CtrlHandWeights(const GuestBytes& mem, uint32_t d);
// 0x004065b8(d): A+56 / A+60 constants by driver mode (mode 4: 0 / 0.25, else 0.25 / 0.25).
void CtrlHandWeightsFixed(const GuestBytes& mem, uint32_t d);
// 0x00406650(d): A+156 from the steering angles A+72 / A+76 (B+260 / B+264); mode 3: B+268 (B+272), A+184 (B+224),
// A+108.
void CtrlSteerArm(const GuestBytes& mem, uint32_t d);
// 0x00406c30(d): A+188 by driver mode 3 (timer by A+28) / 4 (from A+52).
void CtrlModeTimer(const GuestBytes& mem, uint32_t d);

} // namespace gt4::game
