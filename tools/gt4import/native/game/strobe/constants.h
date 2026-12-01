#pragma once
#include "game/strobe/storage.h"

namespace gt4::game::strobe {
void ConstantPoolSet(const GuestRam &ram, uint32_t pool, uint32_t data, StorageExternals &ext); // 0x00485368
uint32_t ConstantPoolGet(const GuestRam &ram, uint32_t pool, uint32_t index);                   // 0x00485498
} // namespace gt4::game::strobe
