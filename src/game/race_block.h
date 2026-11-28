#pragma once
// The race entry block: the race setup the game shell passes around (guest 0x801D52BC, the 6-entry layout of
// db/sim_us12_symbols.yaml:2790). The port's internal block runs 12 entries of 0xD0 and moves the record car's
// name and the control tail past the entry area (they sat exactly where entries 7+ would go). The frozen
// external formats (the replay payload of replay_card.h / replay.h, the dirt-ghost record) keep the guest's
// 6-entry layout and go through BlockFromSixCarPayload below. Old guest offsets in parentheses.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace gt2::raceblock {

constexpr size_t kSize = 0xA6C;        // (0x58C) the whole internal block
constexpr size_t kCount = 0x5A;        // u8 entry count
constexpr size_t kEntryBase = 0x5C;    // kEntryCount entries of kEntryStride bytes
constexpr size_t kEntryStride = 0xD0;
constexpr size_t kEntryCount = 12;     // (6)
constexpr size_t kName = 0xA1C;        // (0x53C) the record car's name
constexpr size_t kNameSize = 0x40;
constexpr size_t kResultIndex = 0xA5C; // (0x57C) s16 result entry index (0x801D5DD8's block source)
constexpr size_t kRecord = 0xA5E;      // (0x57E) s8 course record number
constexpr size_t kRecordFlags = 0xA5F; // (0x57F) s8 record flags
constexpr size_t kGtw = 0xA60;         // (0x580) u8 the GTW flag (0x8001859C)
constexpr size_t kGarage = 0xA62;      // (0x582) s16 garage id
constexpr size_t kGarageSlot = 0xA64;  // (0x584) s16 garage slot
constexpr size_t kPowerLimit = 0xA66;  // (0x586) s16 power limit
constexpr size_t kFlags = 0xA68;       // (0x588) u32 setup flags

// A frozen 6-entry payload (the replay file / memory-card ghost record layout: head 0x00..0x5B, entries at
// 0x5C..0x53B, the name at 0x53C..0x57B, the control tail at 0x57C..0x58B) translated into the internal block:
// entries 6..11 zeroed, everything else copied to its new home.
inline std::array<uint8_t, kSize> BlockFromSixCarPayload(std::span<const uint8_t, 0x58C> old) {
    std::array<uint8_t, kSize> b{};
    std::memcpy(b.data(), old.data(), kEntryBase + 6 * kEntryStride); // head and entries 0..5
    std::memcpy(b.data() + kName, old.data() + 0x53C, kNameSize);
    std::memcpy(b.data() + kResultIndex, old.data() + 0x57C, 0x10);
    return b;
}

// The inverse: the frozen 6-entry payload view of the internal block, as the guest's builders would have left it
// (the card record's Save Replay / Save Ghost paths). The payload's count byte cannot exceed its six entries (the
// readers reject larger counts), so a bigger block clamps there; a smaller count (2 player Battle) is kept.
inline std::array<uint8_t, 0x58C> BlockToSixCarPayload(const std::array<uint8_t, kSize>& b) {
    std::array<uint8_t, 0x58C> old{};
    std::memcpy(old.data(), b.data(), kEntryBase + 6 * kEntryStride); // head and entries 0..5
    if (old[kCount] > 6) old[kCount] = 6;
    std::memcpy(old.data() + 0x53C, b.data() + kName, kNameSize);
    std::memcpy(old.data() + 0x57C, b.data() + kResultIndex, 0x10);
    return old;
}

} // namespace gt2::raceblock
