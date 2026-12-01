#pragma once
#include "game/race/session_ram.h"
namespace gt4::game::strobe {
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
uint64_t SoundNameHash(const race::GuestRam &ram, uint32_t text); // 00485ba0
void ConstructSoundRegistry(const race::GuestRam &ram, uint32_t self, uint32_t table, uint32_t capacity); // 004858e0
// 004859f0. Host serial execution replaces the mutex boundary, as for RequestSound.
// Caller must provide the original preallocated table with room for a new key.
bool RegisterSound(const race::GuestRam &ram, uint32_t registry, uint64_t key, uint64_t id);
struct SoundTarget {
    virtual ~SoundTarget() = default;
    virtual void Play(uint64_t id) = 0; // 00463560 audio backend boundary
    // The same with the entry sp of 00463560 (its callees read never-written stack words there); targets without a
    // stack model ignore it.
    virtual void PlayAt(uint64_t id, uint32_t sp) { (void)sp; Play(id); }
};
// 004857c8 + 00485b28. Host serial execution replaces the mutex boundary.
// An empty / missing registry entry returns false as in the original; a present
// entry requires a real sound target and never silently discards the request. sp = the caller's stack pointer at
// the call of 004857c8 (0 = unknown): 004857c8 (frame 16) -> 00485b28 (frame 32) -> 00463560 at sp - 48.
bool RequestSound(const race::GuestRam &ram, uint32_t text, SoundTarget *target, uint32_t sp = 0);
} // namespace gt4::game::strobe
