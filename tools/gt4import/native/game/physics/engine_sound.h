#pragma once
// Native port of the engine-sound input step 0x00350080 of CORE.GT4 US 1.01 (docs/formats/audio.md section 3: the
// smoothed volume bytes car+0x708 (engine) / +0x709 (exhaust) read by 0x00392640) and its gate 0x00366678.
// `car` = byte image of the car dynamics object, `spec` = image of the block at car[+0x10] (>= 0x250 bytes).
// Verified by gt4verify rows phys_* / cap_phys_* (docs/research/vu0.md).
#include <cstdint>

#include "game/guest/words.h" // GuestWords

namespace gt4::game {

// 0x00366678(car): 3 when car[+0x545] == 0; for s8 car[+0x56a] == 4: car[+0x5b6] ? 0 : 2; otherwise with
// o = car[+0] (word): o[+0xe0] == 0 && (o[+0x84])[+0xf050] == 0 -> 1, else 0 for car[+0x56a] == 2 or car[+0x56b] in
// {1, 6, 8} and 2 for the rest.
uint64_t PhysSoundGate(const uint8_t *car, const GuestWords &mem);
// 0x00366718(car, entry): unless PhysSoundGate == 3: per wheel w[+0xbc] = 0, w[+0xb4] = 0, w[+0xb8] = 1.0, and the
// bytes +0x708/+0x709/+0x70a = 0.
void PhysSoundIdle(uint8_t *car, const uint8_t *entry, const GuestWords &mem);
// 0x00350080(car, spec, k): k = image of the four floats 0x00843694..0x008436a3 (gains). For gate != 3 clears
// +0x608 and the bytes +0x708/+0x709/+0x70a; else (unless drive kind 3 is below idle speed) updates the engine
// (+0x708) and exhaust (+0x709) volume bytes as (old + target) / 2, scales +0x70a and +0x608.
void PhysEngineSoundInputs(uint8_t *car, const uint8_t *spec, const uint8_t *k, const GuestWords &mem);

// 0x0034fa90 / 0x0034fbc0: raw EE gain; preserve the output when SoundGate != 3.
// k points to the six raw floats at 0x843630 (road) or 0x843648 (wind).
uint32_t PhysRoadSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint8_t *rpm, const GuestWords &mem);
uint32_t PhysWindSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint8_t *pitch,
                       const GuestWords &mem);
// 0x0034fcc0; k points to 0x843660. Pitch is retained when the car gate is closed.
uint32_t PhysWheelRollSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint32_t wheel, uint8_t *pitch,
                            const GuestWords &mem);
// 0x0035ffb0..0x00360320, in the eleven-channel order used by 0x003b5e80.
// scratchPitch is the original temporary at caller sp-64, needed only by channel 1.
void PhysWheelSoundParameters(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint32_t wheel,
                              uint32_t channel, uint32_t gain, uint32_t doppler, uint8_t *volume, uint8_t *pitch,
                              uint8_t *scratchPitch, const GuestWords &mem);
// 0x0034fed0, including type-7 / kind-3 alternatives 0x00356d88 / 0x00369510.
// k points to 0x843680. Raw EE gain with pitch output.
uint32_t PhysDrivetrainSound(const uint8_t *car, const uint8_t *spec, const uint8_t *k, uint8_t *pitch,
                             const GuestWords &mem);

} // namespace gt4::game
