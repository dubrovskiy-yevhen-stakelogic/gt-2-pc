#pragma once
// Native ports of the per-side arm servos of the car controller 0x00403260 of CORE.GT4 US 1.01 (SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2): 0x00410e60 / 0x00410880 / 0x00410b70 / 0x00410630 (a0 = the driver
// block d built by 0x0040d0a0, see DriverSetup in car_driver.h) and their helpers 0x0040fc78 / 0x0040f888 /
// 0x0040f850 / 0x0040f5c0 / 0x0040f670 / 0x0040f718 / 0x0040f7c8, plus the byte setter 0x00386030.
// Notation: A = [[d +0]] (ctrl +352), B = [[d +8]] (ctrl +64), C = [[d +12]] (ctrl), dt = [d +272],
// G = the global object 0x00846468 (0x0044f4c0).
// Call sites in 0x00403260 (0x00403784..0x00403800): $f12 = steer value, $f13, $f14 (the caller's $f22 / $f20 /
// $f21), a1 = flag (s6; not set for 0x00410630, which does not read it).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// Register / stack arguments shared by 0x0040fc78 / 0x0040f888 / 0x0040f850 (all guest addresses of floats except
// `own` / `other`, which point at the caller's stack words holding the side state bytes C +48 / C +49).
// For side k of the callers: a2 = A +72+4k, a3 = A +64+4k, t0 = A +80+4k, t1 = B +144+4k, t2 = A +112+4k,
// t3 = A +120+4k; stack[0..7] (caller sp +0..+56) = B +136+4k, A +76-4k, A +68-4k, A +84-4k, B +148-4k,
// A +116-4k, A +124-4k, B +140-4k; own = state k, other = state 1-k.
struct DriverArmArgs {
    uint32_t a2 = 0, a3 = 0, t0 = 0, t1 = 0, t2 = 0, t3 = 0;
    uint32_t stack[8] = {};
    uint32_t* own = nullptr;     // caller sp +64
    uint32_t* other = nullptr;   // caller sp +72
};
// The arguments the four callers pass for side k (0 / 1); `states` = {state of side 0, state of side 1}.
DriverArmArgs DriverArmArgsOf(const GuestBytes& mem, uint32_t d, uint32_t k, uint32_t states[2]);

// 0x00386030(wrapper, i, v): byte i (0 for i == 0, else 1) of the word C +48 (C = [wrapper]) = v & 0xff, as two
// read-modify-write word stores.
void DriverSetStateByte(const GuestBytes& mem, uint32_t wrapper, uint32_t i, uint32_t v);

// 0x0040f5c0(side, x): x + (side == 0 ? -1.885 : +1.885) clamped to +-2.513, then side 0: at most -1.178,
// side 1: at least +1.178 (other sides: the clamped value).
uint32_t DriverArmLimit(uint32_t side, uint32_t x);
// 0x0040f670(x): min(max(|x| * G +136, G +140), G +144).
uint32_t DriverArmRate(const GuestBytes& mem, uint32_t x);
// 0x0040f718(x, y): 0x004145c8(x, 0x0040f670(y)) (DriverProfile in car_driver_modes.h).
uint32_t DriverArmSpeed(const GuestBytes& mem, uint32_t x, uint32_t y);
// 0x0040f7c8(x): (1 - (2 (clamp01(x) - 0.5))^2) * 0.1.
uint32_t DriverArmEase(uint32_t x);

// 0x0040fc78(side, flag, -, f13, dt, f15, args): 9-state arm servo (state *own, jump table 0x006a4600). Reads and
// writes *a2 / *a3 / *t0 / *t1 / *t3 / *stack[0], reads *stack[1..3], *own / *other (writes *other = 4 in
// states 2 / 3 / 8); reads G +136..+144 and the table 0x00622a20 through 0x0040f718.
void DriverArmServo(const GuestBytes& mem, uint32_t side, uint32_t flag, uint32_t f13, uint32_t dt, uint32_t f15,
                    const DriverArmArgs& g);
// 0x0040f888(side, flag, steer, f13, dt, f15, args): 3-state arm sweep (state *own). Reads and writes *a2 / *a3 /
// *t0 / *t1 / *t3, *own / *other; reads G +136..+144 through 0x0040f670.
void DriverArmSweep(const GuestBytes& mem, uint32_t side, uint32_t flag, uint32_t steer, uint32_t f13, uint32_t dt,
                    uint32_t f15, const DriverArmArgs& g);
// 0x0040f850(-, -, -, f13, -, -, args): *t1 += f13, *own = 0, *a2 = *a3 = *t1, *t0 = 0, *t3 = *t2 = *t0.
void DriverArmHold(const GuestBytes& mem, uint32_t f13, const DriverArmArgs& g);

// 0x00410e60(d, flag; $f12, $f13, $f14): both sides through 0x0040fc78 (side 0 then 1, f13 = $f13, dt, f15 = $f14),
// then the side states back into C +48 / C +49. Reads C +48 / +49, dt; the fields listed at DriverArmArgs.
void DriverArmsServo(const GuestBytes& mem, uint32_t d, uint32_t steer, uint32_t f13, uint32_t f14, uint32_t flag);
// 0x00410880(d, flag; $f12, $f13, $f14): both sides through 0x0040f850; C +48 / +49 written back.
void DriverArmsHold(const GuestBytes& mem, uint32_t d, uint32_t steer, uint32_t f13, uint32_t f14, uint32_t flag);
// 0x00410b70(d, flag; $f12, $f13, $f14): both sides through 0x0040f888 (steer = $f12); C +48 / +49 written back.
void DriverArmsSweep(const GuestBytes& mem, uint32_t d, uint32_t steer, uint32_t f13, uint32_t f14, uint32_t flag);
// 0x00410630(d; $f12, $f13, $f14): side 0 through 0x0040fc78 with flag 0, then B +148 = A +68 = A +76 =
// B +156 - A +36 + 0.131, A +84 = 0; C +48 / +49 written back.
void DriverArmsServoSingle(const GuestBytes& mem, uint32_t d, uint32_t steer, uint32_t f13, uint32_t f14);

} // namespace gt4::game
