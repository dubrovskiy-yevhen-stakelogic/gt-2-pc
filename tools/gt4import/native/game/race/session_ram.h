#pragma once
// Guest-RAM view for the race-session ports: the session code walks the original object graph (conductor, race
// object, entries) by guest address, so the natives operate on a 32 MiB image of EE RAM with the original
// layout. Addresses are masked to the RAM size as the EE user segment maps them (no bounds traps here: callers
// pass objects that live in RAM).
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace gt4::game::race {

struct GuestRam {
    uint8_t* base = nullptr;          // host image of guest RAM starting at guest address `origin`
    uint32_t origin = 0;              // 0 for a full 32 MiB image; benches map a window of RAM
    uint32_t size = 0x02000000u;      // bytes mapped at `base`
    uint8_t* base2 = nullptr;         // optional second window (e.g. the course data), used outside the first
    uint32_t origin2 = 0;
    static constexpr uint32_t kMask = 0x01ffffffu;

    uint8_t* Ptr(uint32_t a) const {
        const uint32_t off = (a & kMask) - origin;
        return off < size || base2 == nullptr ? base + off : base2 + ((a & kMask) - origin2);
    }
    uint32_t U32(uint32_t a) const { uint32_t v; std::memcpy(&v, Ptr(a), 4); return v; }
    int32_t S32(uint32_t a) const { return static_cast<int32_t>(U32(a)); }
    uint16_t U16(uint32_t a) const { uint16_t v; std::memcpy(&v, Ptr(a), 2); return v; }
    int16_t S16(uint32_t a) const { return static_cast<int16_t>(U16(a)); }
    uint8_t U8(uint32_t a) const { return *Ptr(a); }
    int8_t S8(uint32_t a) const { return static_cast<int8_t>(*Ptr(a)); }
    // Optional write journal (old byte per written address, in write order): a caller that must refuse after the
    // native has started writing (an unbound external was reached) restores RAM with Rollback().
    std::vector<std::pair<uint32_t, uint8_t>>* journal = nullptr;
    void Note(uint32_t a, uint32_t n) const {
        if (journal)
            for (uint32_t k = 0; k < n; ++k) journal->emplace_back(a + k, *Ptr(a + k));
    }
    void Rollback() const {
        if (!journal) return;
        for (auto it = journal->rbegin(); it != journal->rend(); ++it) *Ptr(it->first) = it->second;
        journal->clear();
    }
    void W32(uint32_t a, uint32_t v) const { Note(a, 4); std::memcpy(Ptr(a), &v, 4); }
    void W16(uint32_t a, uint16_t v) const { Note(a, 2); std::memcpy(Ptr(a), &v, 2); }
    void W8(uint32_t a, uint8_t v) const { Note(a, 1); *Ptr(a) = v; }
    void WBlock(uint32_t a, const void* src, uint32_t n) const {
        Note(a, n);
        std::memcpy(Ptr(a), src, n);
    }
};

// 0x0034c190: entry (car) i of a DynamicsConductor.
inline uint32_t ConductorEntry(uint32_t conductor, int32_t i) {
    return conductor + 0x6698u + static_cast<uint32_t>(i) * 0x10a0u;
}

} // namespace gt4::game::race
