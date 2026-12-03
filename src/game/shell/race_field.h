#pragma once
#include <algorithm>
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
inline constexpr std::array<int, 4> kLapsMultiplierChoices{1, 2, 4, 8};
inline int ValidLapsMultiplier(int value) {
    for (int n : kLapsMultiplierChoices) if (n == value) return n;
    return 1;
}
inline int StepLapsMultiplier(int value, int direction) {
    int i = 0;
    while (i < 3 && kLapsMultiplierChoices[i] != value) ++i;
    return kLapsMultiplierChoices[(i + (direction < 0 ? 3 : 1)) % 4];
}
// The laps of a race x the option, clamped to 1..98: 99 is the race shell's time-limited sentinel, 0 means 100 laps.
inline int MultipliedLaps(int baseLaps, int multiplier) {
    return std::clamp(baseLaps * multiplier, 1, 98);
}
}
