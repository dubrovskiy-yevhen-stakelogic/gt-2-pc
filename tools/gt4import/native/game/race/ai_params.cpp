#include "game/race/ai_params.h"

namespace gt4::game {

uint32_t RaceAiParams(const GuestWords& mem, uint32_t drv) {
    const uint32_t car = mem(drv + 0xe8);
    return mem(mem(drv + 0xe4) + 4u * mem.Byte(car + 0x544) + 0x10000u + 0x24u);
}

uint32_t RaceAiGripScale(const GuestWords& mem, uint32_t car, int32_t sel) {
    const uint32_t b = car + 260;
    const int32_t st = static_cast<int8_t>(mem.Byte(b + 1126));
    if (st != 1 && st != 2 && mem.Byte(b + 1127) == 0) return 0x3f800000u;
    const uint32_t params = RaceAiParams(mem, car + 20);
    const uint32_t spec = mem(car + 16);
    return mem(params + 168 + 4u * mem.Byte(spec + static_cast<uint32_t>(sel) + 3992));
}

} // namespace gt4::game
