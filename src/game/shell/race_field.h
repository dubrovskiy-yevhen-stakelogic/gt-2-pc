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
    if (multiplier == 1) return baseLaps;
    return std::clamp(baseLaps * multiplier, 1, 98);
}
// The PC "Career tyre wear" scale (0 = OFF, then the endurance pace x1 / x2 / x4 / x8).
inline constexpr std::array<int, 5> kTyreWearScaleChoices{0, 1, 2, 4, 8};
inline int ValidTyreWearScale(int value) {
    for (int n : kTyreWearScaleChoices) if (n == value) return n;
    return 0;
}
inline int StepTyreWearScale(int value, int direction) {
    int i = 0;
    while (i < 4 && kTyreWearScaleChoices[i] != value) ++i;
    return kTyreWearScaleChoices[(i + (direction < 0 ? 4 : 1)) % 5];
}
// The AI catch-up ("rubber band") is gated by the PC "CPU Handicap" option in game modes 2 / 4 / 0xC
// (arcade and career event races). Mode 0 (2 player Battle) keeps its own Slow Car Boost option; modes 1 / 6
// have no AI catch-up.
inline bool AiCatchUpForMode(int gameMode, bool rubberBanding) {
    return rubberBanding && (gameMode == 2 || gameMode == 4 || gameMode == 0xC);
}
// The PC "CPU Variation" persona layer runs only in the normal circuit modes (2 arcade / 4 GT event / 0xC
// championship). Licence tests, time trials, the 2 player Battle and dirt events (mode 11) keep the standard AI;
// network races are excluded by the session (SetupNetworkRace / ConfigureNetworkDrivers), not by this gate.
inline bool CpuVariationForMode(int gameMode, bool enabled) {
    return enabled && (gameMode == 2 || gameMode == 4 || gameMode == 0xC);
}
}
