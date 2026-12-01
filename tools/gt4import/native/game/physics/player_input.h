#pragma once
// Native port of the player-car input path of the per-car input step 0x00349fd0 of CORE.GT4 US 1.01: the input
// recorder 0x00346138 (replay stream, bit writer 0x0057ade0), the pad buttons 0x003484d0, the player control
// 0x00349418 / 0x00349f48 with the steering input model 0x00348850 and its helpers, the AI gear hint 0x00469e58 and
// the request flags 0x0035bfe8. Verified by gt4verify rows player_* / cap_car_input (docs/research/physics_port.md).
// `rec` is the guest address of the 32-byte controller record (u8 flags, u8 mode, s8 +2, s8 count +3, s16 steer +4,
// u8 +7, s16 throttle +8, s16 +10, s16 brake +12, s16 clutch +14, request bytes +16..).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::physics {

// 0x0057ade0(writer, value, n): appends the low n bits of the 64-bit value MSB first (writer +4 byte pointer,
// +8 partial byte, +12 bit count 0..7).
void BitWrite(const GuestRam& g, uint32_t writer, uint64_t value, uint32_t n);
// 0x00346138(stream, rec): delta-encodes rec against the stream's previous record (+24..+55) into the replay
// stream and copies rec there; 0x00346498(stream) closes the stream when it is full.
void InputRecord(const GuestRam& g, uint32_t stream, uint32_t rec);
void InputRecordClose(const GuestRam& g, uint32_t stream);
void InputRecordsClose(const GuestRam& g, uint32_t organization); // 003c0830
uint64_t BitRead(const GuestRam& g, uint32_t stream, uint32_t bits); // 0057ad58
uint32_t InputReadGamma(const GuestRam& g, uint32_t stream); // 00345c90
uint32_t InputReadDelta(const GuestRam& g, uint32_t stream); // 00345cf0, raw signed word
void InputPlayback(const GuestRam& g, uint32_t stream, uint32_t record); // 00345d70
void InputPlaybackSeek(const GuestRam& g, uint32_t stream, int32_t frames, bool relative); // 00345f78
bool InputControllerAccepts(const GuestRam& g, uint32_t controller);
void InputController(const GuestRam& g, uint32_t controller, uint32_t output, uint32_t request); // 00426d50
// 0x003484d0(p = car + 260, rec): steer byte p[+1120] and the throttle-held byte p[+1121].
void CarPadButtons(const GuestRam& g, uint32_t p, uint32_t rec);
// 0x003481d8(car, rec, transmission): clutch command p[+1300].
void CarClutchCommand(const GuestRam& g, uint32_t car, uint32_t rec, uint32_t transmission);
// 0x00348428(p, rec): creep throttle for drive kind 3 (0x00368548).
void CarCreepThrottle(const GuestRam& g, uint32_t p, uint32_t rec);
// 0x003485d0(car, $f12 target, a1 table, $f13 slip, a2 table): rate-limited steer p[+1128] / rate p[+1156].
void CarSteerApproach(const GuestRam& g, uint32_t car, uint32_t target, uint32_t table, uint32_t slip,
                      uint32_t table2);
// 0x00348850(car, rec): steering input model (lock limits, counter-steer assists, 0x003485d0).
void CarSteerInput(const GuestRam& g, uint32_t car, uint32_t rec);
// 0x00349418(car, rec): player control (steering, throttle, brake, clutch); 0x00349f48 adds the wheel input.
void CarPlayerControl(const GuestRam& g, uint32_t car, uint32_t rec);
void CarPlayerInput(const GuestRam& g, uint32_t car, uint32_t rec);
// 0x00469e58(drv): AI gear hint drv[+64] / drv[+65].
void AiGearHint(const GuestRam& g, uint32_t drv);
// 0x0035bfe8(car, req): request flags p[+1208] / p[+1210] / p[+1614..1615].
void CarRequestFlags(const GuestRam& g, uint32_t car, uint32_t req);

} // namespace gt4::game::physics
