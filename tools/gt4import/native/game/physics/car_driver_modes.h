#pragma once
// Native ports of the driver modes 3 / 4 / 5 of the car controller 0x00403260 of CORE.GT4 US 1.01 (SHA-1
// 30031137ce494323816bb707b90d3ec0d07937d2): 0x00412c78 / 0x00413fc8 / 0x00414130 (a0 = the driver block d built
// by 0x0040d0a0, see DriverSetup in car_driver.h) and their helpers.
// Notation: A = [[d +0]] (ctrl +352), B = [[d +8]] (ctrl +64), C = [[d +12]] (ctrl), car = [d +24], dt = [d +272].
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// 0x0040ccd8(car): 1 when car +0x58c (0x00344698) > 0, else -1 when car +0x590 (0x003446a0) > 0, else 0.
int32_t DriverContactSide(const GuestBytes& mem, uint32_t car);
// 0x00412bf0(k): 0 for k == 1, else 0xbedf66f1.
uint32_t DriverMode3Pitch(int32_t k);
// 0x00412c30(s): 0xbd32b8c1 for s == -1, 0x3d32b8c1 for s == 1, else 0.
uint32_t DriverMode3Roll(int32_t s);
// 0x00413f68(s): 0x3f060a90 for s == 1, 0xbdb2b8c1 for s == -1, else 0.
uint32_t DriverMode4Target(int32_t s);
// 0x004145c8(x, scale): 11-entry profile table at 0x00622a20 (guest data) sampled at x in [0, 1] (clamped to the
// end entries, else linear between entries trunc(10 x) and trunc(10 x) + 1), times scale.
uint32_t DriverProfile(const GuestBytes& mem, uint32_t x, uint32_t scale);

// 0x00412c78(d): mode 3 state machine (state C +24, 40 states via the jump table at 0x006a46f0). Reads car +0x624,
// car +0x58c / +0x590, C +0 / +8 / +16 / +24 / +40 / +52, dt, global 0x00846468 +48; writes C +0 / +4 / +8 / +12 /
// +16 / +20 / +24 / +52, A +28 / +32 / +36 / +48 / +192 / +196 / +200 / +208 / +212 / +216 / +224, B +28 / +36 /
// +108 / +228 / +232 / +236 / +240.
void DriverMode3(const GuestBytes& mem, uint32_t d);
// 0x00413fc8(d): mode 4 steering servo. Reads car +0x58c / +0x590, C +40, dt; writes A +28 / +32 / +36 / +48,
// B +36.
void DriverMode4(const GuestBytes& mem, uint32_t d);
// 0x00414130(d): mode 5 state machine (state C +24 in {0, 3, 6, 9}). Reads car +0x598, dt; writes C +24,
// A +28 / +32 / +36 / +48 / +176 / +208, B +36 / +236.
void DriverMode5(const GuestBytes& mem, uint32_t d);

} // namespace gt4::game
