#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include <initializer_list>
#include "game/race/session_ram.h"

namespace gt4::game::race {
struct RaceMusicExternals {
    virtual ~RaceMusicExternals() = default;
    // Arguments are integer registers and raw f12. Return is v0, except 0x462db0
    // and the BGM time callback (object +16) return raw f0.
    virtual uint32_t Call(uint32_t function, std::initializer_list<uint32_t> args, uint32_t f12 = 0) = 0;
};
uint32_t RaceMusicEnabled(const GuestRam& ram, uint32_t bgm); // 0x0033d4b8
uint32_t RaceMusicVolume(const GuestRam& ram, uint32_t bgm); // 0x0033d510
void RaceMusicFrame(const GuestRam& ram, uint32_t bgm, uint32_t scratchTop, RaceMusicExternals& ext); // 0033d170
void RaceMusicSetLevel(const GuestRam& ram, uint32_t bgm, uint32_t level); // 0x0033d560
void RaceMusicReset(const GuestRam& ram, uint32_t bgm, uint32_t volume, RaceMusicExternals& ext); // 0x0033d110
void RaceMusicSelect(const GuestRam& ram, uint32_t bgm, int32_t track, uint32_t repeat, uint32_t sp,
                     RaceMusicExternals& ext); // 0x0033d568
void RaceMusicPlaylistStart(const GuestRam& ram, uint32_t bgm, uint32_t index, uint32_t repeat,
                            uint32_t volume, RaceMusicExternals& ext); // 0x0033d810
void RaceMusicStop(const GuestRam& ram, uint32_t bgm, RaceMusicExternals& ext); // 0x0033d8d0
void RaceMusicPause(RaceMusicExternals& ext); // 0x0033d890
void RaceMusicResume(RaceMusicExternals& ext); // 0x0033d8b0
uint32_t MusicRandom(const GuestRam& ram, RaceMusicExternals& ext); // 0x00461f88
void MusicRandomMode(const GuestRam& ram, uint32_t mode); // 0x00461ff8
uint32_t MusicCategory(const GuestRam& ram, uint32_t output, int32_t category); // 0x0045ff50
void MusicPlaylistReset(const GuestRam& ram, uint32_t playlist); // 0x00437e50
void MusicPlaylistSequential(const GuestRam& ram, uint32_t playlist); // 0x00437ef0
uint32_t MusicPlaylistNext(const GuestRam& ram, uint32_t playlist); // 0x00438170; valid order permutation required
void MusicPlaylistShuffle(const GuestRam& ram, uint32_t playlist); // 0x00437f58
void MusicPlaylistReorder(const GuestRam& ram, uint32_t playlist); // 0x00437eb8
void MusicPlaylistMode(const GuestRam& ram, uint32_t playlist, uint8_t mode); // 0x00437e98
void MusicPlaylistSetCount(const GuestRam& ram, uint32_t playlist, uint32_t count); // 0x00438150
} // namespace gt4::game::race
