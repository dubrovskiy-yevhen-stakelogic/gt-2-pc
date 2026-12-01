#pragma once
#include <array>
namespace gt2::shell {
inline constexpr std::array<int, 4> kOpponentChoices{5, 7, 11, 15};
inline int ValidOpponentCount(int value) {
    for (int n : kOpponentChoices) if (n == value) return n;
    return 5;
}
inline int StepOpponentCount(int value, int direction) {
    int i = 0;
    while (i < 3 && kOpponentChoices[i] != value) ++i;
    return kOpponentChoices[(i + (direction < 0 ? 3 : 1)) % 4];
}
}
