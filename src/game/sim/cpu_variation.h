#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "game/sim/ai_driver.h"
#include "game/sim/car_setup.h"

namespace gt2::sim {

// "CPU Variation": the optional, deterministic AI shaping layer of the PC builds.
//
// It differs from the abandoned "Smart CPU" attempt in where it acts. Smart CPU ran after RunAiDriver and rewrote
// the throttle and the brakes of an already-decided frame (a multiplicative throttle gain and an added, larger
// braking margin), which made the field slower: the gain overshot the corners and the added margin braked early.
// CPU Variation instead feeds the AI's own decisions inside AiDrive / AdvanceLine: a per-car persona scales the
// corner target speeds the driver already follows, and the braking horizon only adds braking for a farther corner
// the single-section original cannot see (the approached corner keeps its original decision byte for byte).
// With the option off (the null persona) the driver takes its original path bit for bit.
inline constexpr uint32_t kCpuVariationDefaultSeed = 0x43564152u; // "CVAR"
inline constexpr int32_t kCpuVariationHorizonDistance = 400 << 16; // 400 m in 16.16, the farthest section of the profile
inline constexpr int32_t kCpuVariationHorizonSections = 128;       // cap on the profile's backward pass
inline constexpr int32_t kCpuVariationBiasMax = 0x2000;           // 2 m of consistency scatter at the floor
inline constexpr int32_t kCpuVariationErrorBias = 0x1000;         // 1 m early on an error roll

// A pure 32-bit hash: no state, no clock, no implementation-defined behaviour (unsigned wrap only). The same tuple
// is the same value on every peer and in every replay.
enum class CpuVariationPurpose : uint32_t { kArchetype = 1, kPace = 2, kConsistency = 3, kBrakeBias = 4, kError = 5, kTyre = 6 };
uint32_t CpuVariationRng(uint32_t seed, uint32_t car, uint32_t key, CpuVariationPurpose purpose, uint32_t section);

// The persona of a car: its skill vector (ai_driver.h AiPersona) from the seed and the car index. The pace band is
// centred on 1.0 (0.984..1.016) rather than the spec's 0.97..1.00 so the field's mean pace is the event's own tune;
// the abandoned attempt's asymmetric band and added margin were part of its net slowdown.
AiPersona CpuVariationPersona(uint32_t seed, uint32_t car);

// The seed of a race: the course, the event's settings block and the mode. Pure, so every peer of the same race
// derives the same field and a replay re-derives it from the block it restores.
uint32_t CpuVariationSeedFor(const std::string& trackName, std::span<const uint8_t> raceSettings, uint32_t gameMode);

struct CpuVariationTuning {
    bool enabled = false;
    uint32_t seed = kCpuVariationDefaultSeed;
};

// The deterministic brake-point scatter of one lap's section, in 1/4096 m: early only. A late bias would risk the
// corner without the physical model's safety; consistency sets the spread and a rare error roll brakes early.
int32_t CpuVariationBrakeBias(const AiPersona& persona, uint32_t lap, uint32_t section);

// One persona per car, from the tuning's seed.
void BuildCpuVariationField(const CpuVariationTuning& tuning, int carCount, std::vector<AiPersona>& field);

// The PC "CPU Skill: Advanced" tyre gift: CPU cars whose compound grip is worse than the player's on both axles
// take the player's compound; half of them (rounded up) by the deterministic seed. `params[0]` is the player.
// No-op when the tuning is off, the field has fewer than two cars, or no car is worse.
void ApplyCpuTyreGift(const CpuVariationTuning& tuning, std::vector<CarParams>& params);

} // namespace gt2::sim
