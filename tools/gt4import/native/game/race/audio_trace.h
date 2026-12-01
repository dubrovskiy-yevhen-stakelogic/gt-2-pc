#pragma once
// DEV diagnostic (both builds, off unless GT4_AUDIO_TRACE names a file): the EE -> sound driver command stream of a
// race in one normalized text form, written by the native race (every ReplayBindings call into SDDRV code, the
// engine player inputs at every step entry) and by the DEV loop's oracle (race_hybrid.cpp: every entry of SDDRV code
// from code outside the driver in the frame thread, the same player inputs at the oracle's step entry 0x0034db30).
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2; SDDRV layout docs/formats/audio.md section 10.
//
// Normalization: pool objects whose choice depends on the driver's asynchronous tick (one-shot pool 0x00650500,
// SE sequence pool 0x00650ec8) are printed by class only ("os", "se"); parameter blocks on the caller's stack are
// printed by content. Engine players (0x0064fbf8, 24 x 0x58) keep their index: they are allocated at the race start
// only, in a fixed order.
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>

namespace gt4::game::race {

using AudioTraceRead = std::function<uint32_t(uint32_t)>;   // guest word read

bool IsSddrvCode(uint32_t pc);   // [0x00558d00, 0x0055ed00) and [0x00611000, 0x00612000)
// One call line without the step prefix; args = a0..a3, t0..t3 (EE EABI). Empty for functions that are not logged.
std::string FormatSddrvCall(uint32_t fn, const uint32_t* args, size_t count, const AudioTraceRead& read);
// Input words of every allocated engine player (+0x54 != 0): state, entry table, doppler +0x40, +0x44, rpm +0x48,
// masters +0x4c / +0x4e, flag +0x50.
std::string FormatEnginePlayers(const AudioTraceRead& read);
// Race audio gain words 0x006213d4..0x006213f3, fade 0x0088f2d0..0x0088f2df, driver output mode 0x006518c8.
std::string FormatAudioGlobals(const AudioTraceRead& read);
// The 0x2cc-byte car audio parameter frame CarAudioFrame 0x00392640 consumes (a1), at its entry.
std::string FormatCarAudioParams(const AudioTraceRead& read, uint32_t params);
// Inputs of 0x003b5e80 for race entry `entry`: car position words +0x888..+0x8b7 and the conductor words +0xcbf8..
std::string FormatCarAudioInputs(const AudioTraceRead& read, uint32_t entry, uint32_t manager);

struct AudioTrace {
    std::FILE* file = nullptr;
    const uint64_t* step = nullptr;   // bucket: dynamics steps completed so far
    void Line(const std::string& text) const;
};
// The native race's trace (null = off). Set by the owner of the race image; ReplayBindings::Call writes to it.
AudioTrace*& ActiveAudioTrace();

} // namespace gt4::game::race
