#pragma once
// What a GT-mode menu race request runs (0x801EF5F5): race path 3 is the map's Demo, which runs the event's Test Run
// (ovl0 0x80017098) instead of the scored event race. race_view.cpp also uses kTestRunSetup for the event menu's
// Test Run row, so both entries prepare the same block.
#include <cstddef>
#include <cstdint>
#include <optional>

namespace gt2game {

// The Test Run block 0x80017098 leaves in the race block: one car, 100 laps, no countdown, game mode 1.
struct TestRunSetup {
    size_t cars = 1;        // race block + 0x5A
    uint8_t laps = 100;     // + 0xF
    bool countdown = false; // + 0xD
    uint8_t gameMode = 1;   // + 0xA
};
inline constexpr TestRunSetup kTestRunSetup{};

// The menu result 0x801EF5F5: 3 is the map's Demo (no entry check), which runs a Test Run; nullopt = the checked
// event race (2).
constexpr std::optional<TestRunSetup> TestRunOfMenuRace(int racePath) {
    return racePath == 3 ? std::optional<TestRunSetup>(kTestRunSetup) : std::nullopt;
}

} // namespace gt2game
