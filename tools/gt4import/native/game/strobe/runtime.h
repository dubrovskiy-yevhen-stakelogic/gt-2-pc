#pragma once
#include "game/strobe/properties.h"

namespace gt4::game::strobe {
// 0x00475488. dt is raw f12. False means the step budget was exhausted after partial mutation.
bool RuntimeTick(const GuestRam &ram, uint32_t runtime, uint32_t dt, uint32_t sp, PropertyExternals &ext,
                 uint32_t stepBudget = 10000);
} // namespace gt4::game::strobe
