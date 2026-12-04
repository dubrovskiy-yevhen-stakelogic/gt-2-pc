#pragma once
// What a GT-mode menu race request runs (0x801EF5F5): race path 3 is the map's Demo, a full event race with the
// event's AI field (ovl0 sub-mode 12, 0x80017500 / 0x80017784), not the event menu's Test Run (0x80017098).
#include <cstddef>
#include <cstdint>

namespace gt2game {

// The Test Run block 0x80017098 leaves in the race block: one car, 100 laps, no countdown, game mode 1.
struct TestRunSetup {
    size_t cars = 1;        // race block + 0x5A
    uint8_t laps = 100;     // + 0xF
    bool countdown = false; // + 0xD
    uint8_t gameMode = 1;   // + 0xA
};
inline constexpr TestRunSetup kTestRunSetup{};

// The menu result 0x801EF5F5: 3 is the map's Demo (no entry check), a demonstration race of the event; 2 is the
// checked event race (the event's Start Race / Test Run menu).
constexpr bool IsMapDemoRace(int racePath) { return racePath == 3; }

} // namespace gt2game
