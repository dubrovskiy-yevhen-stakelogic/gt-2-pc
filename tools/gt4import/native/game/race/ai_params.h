#pragma once
// AI parameter lookups of CORE.GT4 US 1.01 that both the car physics (gt4game) and the AI driver (gt4ai) use.
// The AI driver's AiParams / AiGripScale (src/game/physics/ai_driver.h) forward here.
#include <cstdint>

#include "game/guest/words.h"

namespace gt4::game {

// 0x00463bb8(drv): per-car AI parameter block: word at drv[+0xe4] + 4 * car[+0x544] + 0x10024, car = drv[+0xe8].
uint32_t RaceAiParams(const GuestWords& mem, uint32_t drv);
// 0x00467470(car, sel): grip scale of the car's tyre slot: 1.0 unless s8 car[+0x56a] is 1 / 2 or byte car[+0x56b]
// is set; then params[+0xa8 + 4 * spec[+0xf98 + sel]] (params = RaceAiParams(car + 0x14), spec = car[+0x10]).
uint32_t RaceAiGripScale(const GuestWords& mem, uint32_t car, int32_t sel);

} // namespace gt4::game
