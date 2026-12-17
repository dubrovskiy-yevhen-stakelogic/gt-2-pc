#include "game/sim/cpu_variation.h"

#include <algorithm>
#include <cstring>

#include "game/sim/fixed.h"

namespace gt2::sim {
namespace {

int16_t Clamp16(int32_t value, int32_t low, int32_t high) {
    return int16_t(value < low ? low : value > high ? high : value);
}

// A centred jitter window: the row value is the middle of the span. A one-sided jitter would pin the archetype
// that sits on an axis floor to the same values.
int16_t Jitter(uint32_t rng, int32_t span) { return int16_t(int32_t(rng % uint32_t(span)) - span / 2); }

// The archetypes of the specification's table, strongest personality first. Working names only; no UI text.
// The pace column is centred on 0x1000: (4145 + 4116 + 4063 + 4108 + 4047) / 5 = 4095.8.
struct Archetype {
    int16_t pace, consistency, error;
};
constexpr Archetype kArchetypes[5] = {
    {0x1031, 0x0F00, 0x0000}, // metronome: late, clean, repeatable
    {0x1014, 0x0800, 0x0033}, // bruiser: follows closely, dives inside
    {0x0FDF, 0x0333, 0x0080}, // erratic: one quick lap, then an early brake
    {0x100C, 0x0F00, 0x0000}, // smooth: conservative line, clean exits
    {0x0FCF, 0x0333, 0x00A0}, // novice: brakes early, opens the line
};

} // namespace

uint32_t CpuVariationRng(uint32_t seed, uint32_t car, uint32_t key, CpuVariationPurpose purpose, uint32_t section) {
    uint32_t h = seed ^ 0x9E3779B9u;
    const uint32_t words[4] = {car, key, uint32_t(purpose), section};
    for (uint32_t w : words) {
        h ^= w + 0x9E3779B9u + (h << 6) + (h >> 2);
        h *= 0x7FEB352Du;
        h ^= h >> 15;
        h *= 0x846CA68Bu;
        h ^= h >> 16;
    }
    return h;
}

AiPersona CpuVariationPersona(uint32_t seed, uint32_t car) {
    const uint32_t pick = CpuVariationRng(seed, car, 0, CpuVariationPurpose::kArchetype, 0) % 5;
    const Archetype& row = kArchetypes[pick];
    AiPersona persona;
    persona.seed = seed;
    persona.car = car;
    persona.archetype = uint8_t(pick);
    persona.pace = Clamp16(row.pace + Jitter(CpuVariationRng(seed, car, 0, CpuVariationPurpose::kPace, 0), 0x20), 0x0F80, 0x1080);
    persona.consistency = Clamp16(row.consistency + Jitter(CpuVariationRng(seed, car, 0, CpuVariationPurpose::kConsistency, 0), 0x80), 0x333, 0x1000);
    persona.error = Clamp16(row.error + Jitter(CpuVariationRng(seed, car, 0, CpuVariationPurpose::kError, 0), 0x20), 0, 0x4CC);
    return persona;
}

uint32_t CpuVariationSeedFor(const std::string& trackName, std::span<const uint8_t> raceSettings, uint32_t gameMode) {
    uint32_t h = 2166136261u; // FNV-1a
    for (unsigned char c : trackName) {
        h ^= c;
        h *= 16777619u;
    }
    for (uint8_t b : raceSettings) {
        h ^= b;
        h *= 16777619u;
    }
    h ^= gameMode;
    h *= 16777619u;
    return h != 0 ? h : kCpuVariationDefaultSeed;
}

int32_t CpuVariationBrakeBias(const AiPersona& persona, uint32_t lap, uint32_t section) {
    const int32_t spread = Mul12(kCpuVariationBiasMax, 0x1000 - persona.consistency);
    int32_t bias = 0;
    if (spread > 0)
        bias = int32_t(CpuVariationRng(persona.seed, persona.car, lap, CpuVariationPurpose::kBrakeBias, section) % uint32_t(spread + 1));
    if (persona.error > 0 &&
        int32_t(CpuVariationRng(persona.seed, persona.car, lap ^ 0x5A5A5A5Au, CpuVariationPurpose::kError, section) & 0xFFF) < persona.error)
        bias += kCpuVariationErrorBias;
    return bias;
}

void BuildCpuVariationField(const CpuVariationTuning& tuning, int carCount, std::vector<AiPersona>& field) {
    field.assign(size_t(carCount > 0 ? carCount : 0), AiPersona{});
    for (size_t car = 0; car < field.size(); ++car) field[car] = CpuVariationPersona(tuning.seed, uint32_t(car));
}

namespace {

int GripPercent(const CarParams& params, int axle) {
    return params.tyreGripPercent[axle] == 0 ? 100 : params.tyreGripPercent[axle];
}

void CopyCompoundParams(CarParams& dst, const CarParams& src, int axle) {
    if (axle == 0) {
        dst.tyreGripPercent[0] = src.tyreGripPercent[0];
        std::memcpy(dst.loadGripXs, src.loadGripXs, sizeof(dst.loadGripXs));
        std::memcpy(dst.loadGripYs, src.loadGripYs, sizeof(dst.loadGripYs));
        std::memcpy(dst.slipAngleXs, src.slipAngleXs, sizeof(dst.slipAngleXs));
        std::memcpy(dst.slipAngleYs, src.slipAngleYs, sizeof(dst.slipAngleYs));
        std::memcpy(dst.slipRatioNegXs, src.slipRatioNegXs, sizeof(dst.slipRatioNegXs));
        std::memcpy(dst.slipRatioNegYs, src.slipRatioNegYs, sizeof(dst.slipRatioNegYs));
        std::memcpy(dst.slipRatioNegYs2, src.slipRatioNegYs2, sizeof(dst.slipRatioNegYs2));
        std::memcpy(dst.slipRatioPosXs, src.slipRatioPosXs, sizeof(dst.slipRatioPosXs));
        std::memcpy(dst.slipRatioPosYs, src.slipRatioPosYs, sizeof(dst.slipRatioPosYs));
        std::memcpy(dst.slipRatioPosYs2, src.slipRatioPosYs2, sizeof(dst.slipRatioPosYs2));
    } else {
        dst.tyreGripPercent[1] = src.tyreGripPercent[1];
        std::memcpy(dst.loadGripXsRear, src.loadGripXsRear, sizeof(dst.loadGripXsRear));
        std::memcpy(dst.loadGripYsRear, src.loadGripYsRear, sizeof(dst.loadGripYsRear));
        std::memcpy(dst.slipAngleXsRear, src.slipAngleXsRear, sizeof(dst.slipAngleXsRear));
        std::memcpy(dst.slipAngleYsRear, src.slipAngleYsRear, sizeof(dst.slipAngleYsRear));
        std::memcpy(dst.slipRatioNegXsRear, src.slipRatioNegXsRear, sizeof(dst.slipRatioNegXsRear));
        std::memcpy(dst.slipRatioNegYsRear, src.slipRatioNegYsRear, sizeof(dst.slipRatioNegYsRear));
        std::memcpy(dst.slipRatioNegYs2Rear, src.slipRatioNegYs2Rear, sizeof(dst.slipRatioNegYs2Rear));
        std::memcpy(dst.slipRatioPosXsRear, src.slipRatioPosXsRear, sizeof(dst.slipRatioPosXsRear));
        std::memcpy(dst.slipRatioPosYsRear, src.slipRatioPosYsRear, sizeof(dst.slipRatioPosYsRear));
        std::memcpy(dst.slipRatioPosYs2Rear, src.slipRatioPosYs2Rear, sizeof(dst.slipRatioPosYs2Rear));
    }
}

} // namespace

void ApplyCpuTyreGift(const CpuVariationTuning& tuning, std::vector<CarParams>& params) {
    if (!tuning.enabled || params.size() < 2) return;
    const CarParams& player = params[0];
    std::vector<size_t> worse;
    for (size_t car = 1; car < params.size(); ++car)
        if (GripPercent(player, 0) > GripPercent(params[car], 0) && GripPercent(player, 1) > GripPercent(params[car], 1))
            worse.push_back(car);
    if (worse.empty()) return;
    // The same seed and field pick the same cars on every peer and replay; the index breaks hash ties.
    std::sort(worse.begin(), worse.end(), [&](size_t a, size_t b) {
        const uint32_t rankA = CpuVariationRng(tuning.seed, uint32_t(a), 0, CpuVariationPurpose::kTyre, 0);
        const uint32_t rankB = CpuVariationRng(tuning.seed, uint32_t(b), 0, CpuVariationPurpose::kTyre, 0);
        return rankA != rankB ? rankA < rankB : a < b;
    });
    const size_t count = (worse.size() + 1) / 2;
    for (size_t i = 0; i < count; ++i) {
        CopyCompoundParams(params[worse[i]], player, 0);
        CopyCompoundParams(params[worse[i]], player, 1);
    }
}

} // namespace gt2::sim
