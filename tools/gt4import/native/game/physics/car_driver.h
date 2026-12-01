#pragma once
// Native ports of the per-car driver model called from 0x00403260 of CORE.GT4 US 1.01 (the car-controller object
// of each car: nearest-car relative frame, steering / speed intent state machine 0x0040ddc0, controller outputs
// 0x0040d0a0 / 0x00403f90) and their helpers.
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/physics_port.md section 11).
#include <cstdint>

#include "game/guest/bytes.h"

namespace gt4::game {

// Interpolated car state getters cur * (t + car[+0x554]) + prev * (1 - (t + car[+0x554])):
// 0x00344798 (+0x8a4 / +0x888), 0x003447f8 (+0x8a8 / +0x88c), 0x00344828 (+0x8ac / +0x890),
// 0x00344858 (+0x8bc / +0x66c), 0x00344888 (+0x8c0 / +0x670), 0x003448b8 (+0x8c4 / +0x674),
// 0x003447c8 (+0x99c / +0x5a8); 0x00344da8(car, i, t): wheel i (+0x8e0 + 4i / wheel +0).
uint32_t CarLerp(const uint8_t* car, uint32_t cur, uint32_t prev, uint32_t t);
uint32_t CarLerpWheel(const uint8_t* car, int64_t i, uint32_t t);
// 0x0048be88 / 0x00488528(out, a, b, c): quaternion of the Euler angles (a, b, c) from three 0x0057d8a0 pairs.
void GeoEulerQuat(uint8_t* out, uint32_t a, uint32_t b, uint32_t c);
// 0x0040d618(frame, car, other): frame +0 = other's interpolated position relative to car, +12 = relative velocity
// (render axes), both rotated into car's frame; +24 = the conjugate of car's orientation quaternion.
void DriverRelativeFrame(uint8_t* frame, const uint8_t* car, const uint8_t* other);
// 0x0040d800(frame, car, conductor): nearest other car in contact (by interpolated position); fills `frame` with
// 0x0040d618 and returns its address, or 0.
uint32_t DriverNearestCar(const GuestBytes& mem, uint8_t* frame, uint32_t car, uint32_t conductor);

// Car geometry queries through the CarGeometry object of the controller (vtable +0x10 / +0x18 / +0x20 ->
// 0x0038dd08 / 0x0038dd38 / 0x0038dd68, inner object +28 with NormalCarGeometry targets 0x0038d2d8 / 0x0038d2f8 /
// 0x0038d318 -> 0x0038d130 / 0x0038d1d0 / 0x0038d238). Accepts tells whether `geometry` has exactly those targets
// and a valid data block (inner +8 -> +80).
bool DriverGeometryAccepts(const GuestBytes& mem, uint32_t geometry);
uint32_t DriverGeometryQuery(const GuestBytes& mem, uint32_t geometry, int which, uint32_t x);
// 0x0040d0a0(driver, car, w0, w1, w2, w3, w4, geometry, flag): per-frame setup of the controller block `driver`
// (orientation quaternion +32 and its conjugate +48, rotated axes +64..+159, geometry point +160 / +176, velocity
// +192 and acceleration +208 and their body-frame copies +240 / +256, dt +272 / 1/dt +276, wheel average +280,
// +288 = conductor setting > 0). `wrappers` = {w0, w1, w2, w3, w4} (the accessor wrapper objects). Returns false
// (and writes nothing) when DriverGeometryAccepts is false.
bool DriverSetup(const GuestBytes& mem, uint32_t driver, uint32_t car, const uint32_t wrappers[5], uint32_t geometry,
                 uint32_t flag);

// 0x00402270(geometry, -): controller mode of the car geometry: 0 none, 1 (inner vf48, always 0 for
// NormalCarGeometry), 2 (data byte +2 == 15), 3 / 4 / 5 from the data block u16 +106. Accepts checks the vf48
// targets (0x0038e798 -> 0x0038db28).
bool DriverModeAccepts(const GuestBytes& mem, uint32_t geometry);
uint32_t DriverMode(const GuestBytes& mem, uint32_t geometry);
// 0x00403f90(driver, assisted): steering target (mode 3 / 4 / 5: wheel-angle servo on the steering value, otherwise
// the steering-wheel angle car +0x768 scaled and clamped) written to the steer value (w0 +52), pushed into the
// 4-entry history (w2 +172) and returned as the history average.
uint32_t DriverSteer(const GuestBytes& mem, uint32_t driver, uint32_t assisted);

// VU0 registers left by the cross product 0x0048d4c0 (vopmula / vopmsub) inside 0x00423988; `set` is false when the
// call did not happen.
struct DriverVu0 {
    bool set = false;
    uint32_t vf1[4] = {}, vf2[4] = {}, acc[3] = {};
};
// Every CarGeometry virtual 0x0040ddc0 uses (vtable +0x10..+0x38, +0xc0..+0xd8, +0x180) has the known
// CarGeometry -> NormalCarGeometry targets and the data block is valid.
bool DriverIntentAccepts(const GuestBytes& mem, uint32_t driver);
// 0x0040ddc0(driver, mode, seed*): driving intent state machine (state word w3 +28, timers w2 +160..+168 / +244 /
// +248, look target w2 +124..+132) with the game's LCG seed*(0x0900d309) + 1 at `seed`, then the three PD
// channels toward the look target (outputs w0 +88..+96, rates w2 +48..+56).
void DriverIntent(const GuestBytes& mem, uint32_t driver, uint64_t mode, uint32_t seed, DriverVu0* vu);

// 0x00403260(controller, car) with the caller's sp: per-car vehicle controller. The original builds its stack
// objects (accessor wrappers, the CarGeometry object of 0x0038db30 / 0x0038dc30 / 0x0038cfd8, the driver block) in
// its 544-byte frame below sp; the native builds the same objects at the same addresses (dead stack after return).
// Every geometry class of 0x00459178 (0 / 1 / 2 / 3) and driver mode 0..5; the channel functions are in
// car_driver_body / _class3 / _modes / _steer. Controller +872 == 0 runs the reset 0x00402320 first. Accepts is false
// (nothing written) for an unknown RaceCarModel target, a null geometry data block, CarGeometry virtual targets other
// than the CarGeometry -> NormalCarGeometry ones and the virtual targets the class-3 channels accept.
bool CarControllerAccepts(const GuestBytes& mem, uint32_t controller, uint32_t car);
// 0x0038cfd8: geometry data of the car (RaceCarModel vf10 0x00390540 -> [+24] +16), or 0; `known` false for another
// RaceCarModel target.
uint32_t CarGeometryDataOf(const GuestBytes& mem, uint32_t car, bool* known);
bool CarController(const GuestBytes& mem, uint32_t controller, uint32_t car, uint32_t sp, DriverVu0* vu);

// CarGeometry virtual at vtable offset `offset` (one of +0x10..+0x38, +0xc0..+0xd8; the known NormalCarGeometry
// targets, see DriverIntentAccepts), argument 0.
uint32_t DriverGeometryCall(const GuestBytes& mem, uint32_t geometry, uint32_t offset);
// Inner geometry object kind (0 NormalCarGeometry, 1 SpecialCarGeometry (data byte 10), 2 MTRGeometry (15), 3 unknown
// targets) and, for kinds 1 / 2, the CarGeometry virtual at vtable `offset` ($f0 returned, v0 in *v0).
uint32_t DriverGeometryKind(const GuestBytes& mem, uint32_t geometry);
uint32_t DriverGeometryOther(const GuestBytes& mem, uint32_t geometry, uint32_t offset, uint32_t* v0);
// 0x00411eb0(w0, w1, w2, w3, n, out0*, out1*): grid side of the car.
void DriverGridSide(const GuestBytes& mem, int32_t w0, int32_t w1, int32_t w2, int32_t w3, int32_t n, uint32_t out0, uint32_t out1);

// 0x003f71a0(car, v) -> 0x00386b80(car +0x9a0, car, v): both controllers k = 0 / 1 (car +0x9a0 + 880 k: +864 = k,
// +876 = car +0x9a0) reset by 0x003868e0 -> 0x00402320 (+868 = v; +872 = geometry present; accessor-wrapper fields
// of +352 / +0 / +64; look point 0x0040dc08; grid side 0x00411eb0; seed (b1348 * 131 + k * 8161 + 1619) LCG).
// Accepts is false (nothing written) for the 0x00401148 branch (0x0035a458 true), an unknown RaceCarModel target,
// a null data block and other CarGeometry targets (DriverMode 5: the 0x00423450 bound).
bool CarControllersResetAccepts(const GuestBytes& mem, uint32_t car);
bool CarControllersReset(const GuestBytes& mem, uint32_t car, uint32_t v);

} // namespace gt4::game
