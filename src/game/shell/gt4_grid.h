#pragma once
#include "race_field.h"
#include <cstdint>
#include <vector>

namespace gt2::shell {
inline int Gt4GridSize(bool timeAttack, int opponents) {
    return timeAttack ? 1 : ValidOpponentCount(opponents) + 1;
}

inline std::vector<uint8_t> Gt4GridSlots(int count) {
    std::vector<uint8_t> slots(count);
    for (int i = 0; i < count; ++i) slots[i] = uint8_t(count - 1 - i);
    return slots;
}
}
