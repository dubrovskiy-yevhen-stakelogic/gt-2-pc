// Checks for the PC "CPU Variation" layer (cpu_variation.h / ai_driver.cpp) and its mode gate (race_field.h).
// The layer must be deterministic, keep the field's mean pace at the event's own tune, and never brake earlier
// than the driver's physical model for the corner it is approaching. The multi-section horizon is the only place
// it may start braking sooner, and only for a farther corner the single-section original cannot see.
#include <array>
#include <cstdlib>
#include <iostream>
#include <set>
#include <stdexcept>
#include <vector>

#include "game/shell/race_field.h"
#include "game/sim/ai_driver.h"
#include "game/sim/cpu_variation.h"
#include "game/sim/car_body.h"
#include "game/sim/car_setup.h"
#include "game/sim/fixed.h"

using namespace gt2::sim;

static int checks = 0;
static void Check(bool ok, const char* what) {
    ++checks;
    if (!ok) throw std::runtime_error(what);
}

static void RngChecks() {
    const uint32_t seed = CpuVariationTuning{}.seed;
    Check(CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 7) == CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 7),
          "the rng is pure");
    Check(CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 7) != CpuVariationRng(seed, 4, 1200, CpuVariationPurpose::kBrakeBias, 7),
          "the rng uses the car");
    Check(CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 7) != CpuVariationRng(seed, 3, 1201, CpuVariationPurpose::kBrakeBias, 7),
          "the rng uses the key");
    Check(CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 7) != CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kError, 7),
          "the rng uses the purpose");
    Check(CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 7) != CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 8),
          "the rng uses the section");
    Check(CpuVariationRng(seed, 3, 1200, CpuVariationPurpose::kBrakeBias, 7) != CpuVariationRng(seed + 1, 3, 1200, CpuVariationPurpose::kBrakeBias, 7),
          "the rng uses the seed");
    std::set<uint32_t> seen;
    int buckets[16] = {};
    for (uint32_t key = 0; key < 4096; ++key) {
        const uint32_t value = CpuVariationRng(seed, 1, key, CpuVariationPurpose::kBrakeBias, 2);
        seen.insert(value);
        ++buckets[(value >> 28) & 15];
    }
    Check(seen.size() == 4096, "no collision over 4096 keys");
    for (int bucket = 0; bucket < 16; ++bucket) Check(buckets[bucket] > 100, "consecutive keys spread over the high bits");
}

static void PersonaChecks() {
    const uint32_t seed = CpuVariationTuning{}.seed;
    const AiPersona again = CpuVariationPersona(seed, 5);
    const AiPersona once = CpuVariationPersona(seed, 5);
    Check(again.pace == once.pace && again.consistency == once.consistency && again.error == once.error &&
              again.archetype == once.archetype,
          "the persona is pure");
    int archetypes[5] = {};
    int64_t paceSum = 0;
    int field = 0;
    for (uint32_t car = 0; car < 256; ++car) {
        const AiPersona p = CpuVariationPersona(seed, car);
        Check(p.archetype < 5, "the archetype is in range");
        ++archetypes[p.archetype];
        Check(p.pace >= 0x0F80 && p.pace <= 0x1080, "pace is in the narrow centred band");
        Check(p.consistency >= 0x333 && p.consistency <= 0x1000, "consistency is in 0.2..1.0");
        Check(p.error >= 0 && p.error <= 0x4CC, "error is in 0..0.3");
        Check(p.seed == seed && p.car == car, "the scatter keys are the seed and the car");
        paceSum += p.pace;
        ++field;
    }
    for (int archetype = 0; archetype < 5; ++archetype) Check(archetypes[archetype] >= 20, "every archetype appears over 256 cars");
    // The field's mean pace stays at the event's own tune: the abandoned attempt's asymmetric band made the field slower.
    const int64_t mean = paceSum / field;
    Check(mean >= 0x0FF0 && mean <= 0x1010, "the field mean pace is centred on 0x1000");
    bool adjacentDiffer = true;
    for (uint32_t car = 1; car < 64; ++car) {
        const AiPersona a = CpuVariationPersona(seed, car - 1), b = CpuVariationPersona(seed, car);
        adjacentDiffer = adjacentDiffer && (a.pace != b.pace || a.consistency != b.consistency || a.error != b.error);
    }
    Check(adjacentDiffer, "adjacent cars differ in at least one axis");
}

static void SeedChecks() {
    const std::vector<uint8_t> settings(0x40, 0);
    Check(CpuVariationSeedFor("cbr0001.tro", settings, 2) == CpuVariationSeedFor("cbr0001.tro", settings, 2), "the seed is pure");
    Check(CpuVariationSeedFor("cbr0001.tro", settings, 2) != CpuVariationSeedFor("cbr0002.tro", settings, 2), "the seed uses the course");
    Check(CpuVariationSeedFor("cbr0001.tro", settings, 2) != CpuVariationSeedFor("cbr0001.tro", settings, 4), "the seed uses the mode");
    auto other = settings;
    other[0x1A] = 3;
    Check(CpuVariationSeedFor("cbr0001.tro", settings, 2) != CpuVariationSeedFor("cbr0001.tro", other, 2), "the seed uses the settings");
    std::vector<AiPersona> field;
    BuildCpuVariationField(CpuVariationTuning{}, 4, field);
    Check(field.size() == 4 && field[3].car == 3 && field[3].pace == CpuVariationPersona(CpuVariationTuning{}.seed, 3).pace,
          "the field maps the seed to every car");
    BuildCpuVariationField(CpuVariationTuning{}, 0, field);
    Check(field.empty(), "an empty field is allowed");
}

static void BiasChecks() {
    AiPersona clean;
    clean.seed = 1234;
    clean.car = 3;
    Check(CpuVariationBrakeBias(clean, 2, 5) == 0, "full consistency and no error has no scatter");
    AiPersona scattered = clean;
    scattered.consistency = 0x333;
    const int32_t spread = Mul12(kCpuVariationBiasMax, 0x1000 - 0x333);
    bool movedLap = false;
    bool movedSection = false;
    for (uint32_t lap = 0; lap < 12; ++lap) {
        for (uint32_t section = 0; section < 8; ++section) {
            const int32_t bias = CpuVariationBrakeBias(scattered, lap, section);
            Check(bias >= 0 && bias <= spread, "the scatter is early-only and bounded");
            movedLap = movedLap || bias != CpuVariationBrakeBias(scattered, 0, 0);
            movedSection = movedSection || bias != CpuVariationBrakeBias(scattered, lap, 0);
        }
    }
    Check(movedLap, "the scatter changes from lap to lap");
    Check(movedSection, "the scatter changes from section to section");
    AiPersona error = clean;
    error.error = 0x1000; // 1.0: the error roll always fires
    Check(CpuVariationBrakeBias(error, 4, 2) >= kCpuVariationErrorBias, "an error roll brakes early by the error offset");
    Check(CpuVariationBrakeBias(scattered, 3, 1) == CpuVariationBrakeBias(scattered, 3, 1), "the scatter is pure");
}


// ---- the driver fixture ----
struct Fixture {
    std::array<DriveClassTuning, 4> tuning{};
    RaceSectionList list{};
    AiContext context;
    CarBody body{};

    explicit Fixture(const RaceSection* sections, int count, int32_t courseLength) {
        for (auto& record : tuning) {
            record.brakeMarginFactor = 0x1000; // the event's own tune: no early lift
            record.cornerSpeedGain = 0x1000;
            record.cornerSpeedBase = 0;
            record.throttleScale = 0x1000;
        }
        list.count = count;
        list.sections = sections;
        context.course.lines[6] = list;
        context.course.courseLength = courseLength;
        context.classTuning = tuning.data();
        body.driveClass = 0;
        body.aiLine = 6;
        body.raceState = 0;
        body.aiRecovery = 0;
        body.aiPreviousType = 1;
        body.aiSectionType = 1;
        body.aiTargetSpeed = 0x58E8;
        body.aiPreviousTargetSpeed = 0x58E8;
        body.lap = 1;
        body.topSpeed = 0x6000;
        body.forwardSpeed = 0x6000;
        body.inverseGripWeight = 0x0800;
        body.brakeBalanceSpeed = 0x100;
        body.gripAtZeroSlip = 0x1000;
        for (auto& grip : body.surfaceGrip) grip = 0x100;
        for (auto& grip : body.inverseSurfaceGrip) grip = 0x1000;
    }

    // `courseDistance` is 16.16 m; the car sits on the section's straight, so the legacy's point-to-point distance
    // and the horizon's along-course distance agree.
    bool Latches(int32_t courseDistance, const AiPersona* persona, int32_t* horizon = nullptr) {
        CarBody probe = body;
        probe.courseDistance = courseDistance;
        probe.position[0] = courseDistance >> 4;
        probe.position[1] = 0;
        probe.position[2] = 0;
        int32_t situation = 0;
        int32_t allowed = 0x7FFFFFFF;
        AdvanceLine(context, probe, situation, persona, persona ? &allowed : nullptr);
        if (horizon) *horizon = allowed;
        return probe.aiPreviousType >= 3;
    }
};

static RaceSection MakeSection(int8_t type, int32_t distance16, int32_t curvature) {
    RaceSection section{};
    section.type = type;
    section.distance = distance16;
    section.x = distance16 >> 4;
    section.y = 0;
    section.curvature = curvature;
    return section;
}

// One 100 m corner on a 128 m round: the approached corner, so the original and the persona share the same model
// and the persona must not brake earlier for it.
static RaceSection kOneCorner[3] = {
    MakeSection(0, 0x000000, 0),
    MakeSection(1, 0x640000, 0x1000),
    MakeSection(0, 0x780000, 0),
};

// A 16 m straight immediately followed by a slow corner: the original sees only the straight it approaches and
// never brakes for the corner behind it; the persona's horizon does, when the corner is inside the braking distance.
static RaceSection kHiddenCorner[4] = {
    MakeSection(0, 0x000000, 0),
    MakeSection(0, 0x400000, 0),
    MakeSection(1, 0x500000, 0x1000),
    MakeSection(0, 0x700000, 0),
};

static void BrakingDistanceChecks() {
    Fixture fixture(kOneCorner, 3, 0x800000);
    RaceSection section = kOneCorner[1];
    Check(BrakingDistance(fixture.context, fixture.body, section, 0x8000, 0x4000) > 0, "a deceleration needs distance");
    Check(BrakingDistance(fixture.context, fixture.body, section, 0x10000, 0x4000) >
              BrakingDistance(fixture.context, fixture.body, section, 0x8000, 0x4000),
          "a faster car needs more distance");
    RaceSection downhill = section;
    downhill.gradient = -0x400;
    Check(BrakingDistance(fixture.context, fixture.body, downhill, 0x8000, 0x4000) >
              BrakingDistance(fixture.context, fixture.body, section, 0x8000, 0x4000),
          "a downhill section needs more distance");
    RaceSection loose = section;
    loose.surface = 7;
    fixture.body.inverseSurfaceGrip[7] = 0x2000;
    Check(BrakingDistance(fixture.context, fixture.body, loose, 0x8000, 0x4000) >
              BrakingDistance(fixture.context, fixture.body, section, 0x8000, 0x4000),
          "a low-grip surface needs more distance");
}

static void NoEarlyBrakeChecks() {
    Fixture fixture(kOneCorner, 3, 0x800000);
    AiPersona persona;
    persona.pace = 0x1000;
    persona.consistency = 0x1000; // no scatter
    persona.error = 0;
    // Scan the approach with the corner as the approached section (aiSection 1, section type 1).
    fixture.body.aiSection = 1;
    fixture.body.aiSectionType = 1;
    fixture.body.aiTargetSpeed = 0x58E8;
    auto threshold = [&](const AiPersona* p) {
        // The latch is monotonic in the distance: find the farthest course distance that still brakes.
        int32_t low = 0x000000, high = 0x640000; // 0..100 m
        for (int i = 0; i < 20; ++i) {
            const int32_t mid = low + (high - low) / 2;
            if (fixture.Latches(mid, p)) high = mid;
            else low = mid;
        }
        return high;
    };
    const int32_t legacy = threshold(nullptr);
    const int32_t shaped = threshold(&persona);
    Check(std::abs(legacy - shaped) <= 0x20000, "a single approached corner is not braked earlier than the original");
    // And the two agree on both sides of the physical point.
    Check(fixture.Latches(legacy + 0x20000, nullptr) && fixture.Latches(legacy + 0x20000, &persona),
          "both brake well inside the physical distance");
    Check(!fixture.Latches(legacy - 0x40000, nullptr) && !fixture.Latches(legacy - 0x40000, &persona),
          "neither brakes well beyond the physical distance");
}

static void HorizonChecks() {
    Fixture fixture(kHiddenCorner, 4, 0x800000);
    AiPersona persona;
    persona.pace = 0x1000;
    persona.consistency = 0x1000;
    persona.error = 0;
    fixture.body.aiSection = 1; // the 64 m straight, with the corner at 80 m behind it
    fixture.body.aiSectionType = 0;
    fixture.body.aiTargetSpeed = fixture.body.topSpeed;

    int32_t legacyHorizon = 0x7FFFFFFF;
    Check(!fixture.Latches(0x3F0000, nullptr), "the original does not brake for the hidden corner"); // 63 m
    const bool personaBrakes = fixture.Latches(0x3F0000, &persona, &legacyHorizon);
    Check(personaBrakes, "the persona brakes for a corner the single-section original cannot see");
    Check(legacyHorizon > 0 && legacyHorizon < fixture.body.topSpeed, "the horizon target is below the top speed");
    // Beyond the braking distance the horizon does not add a margin: 30 m before the 20 m stop, no brake.
    int32_t farHorizon = 0;
    Check(!fixture.Latches(0x320000, &persona, &farHorizon), "the horizon does not brake beyond the physical distance");
    Check(farHorizon == fixture.body.topSpeed, "no constraint means the top speed");
    // The pace axis modulates the allowed speed coherently.
    AiPersona fast = persona, slow = persona;
    fast.pace = 0x1080;
    slow.pace = 0x0F80;
    int32_t fastHorizon = 0, slowHorizon = 0;
    fixture.Latches(0x3F0000, &fast, &fastHorizon);
    fixture.Latches(0x3F0000, &slow, &slowHorizon);
    Check(fastHorizon > slowHorizon, "a higher pace allows more speed at the same distance");
}

static void ModeChecks() {
    Check(gt2::shell::CpuVariationForMode(2, true) && gt2::shell::CpuVariationForMode(4, true) && gt2::shell::CpuVariationForMode(0xC, true),
          "the normal circuit modes take the option");
    Check(!gt2::shell::CpuVariationForMode(2, false), "the option off wins");
    Check(!gt2::shell::CpuVariationForMode(0, true) && !gt2::shell::CpuVariationForMode(1, true) &&
              !gt2::shell::CpuVariationForMode(6, true) && !gt2::shell::CpuVariationForMode(11, true),
          "no CPU Variation in Battle, licence, time trial or dirt");
}

int main() {
    try {
        RngChecks();
        PersonaChecks();
        SeedChecks();
        BiasChecks();
        BrakingDistanceChecks();
        NoEarlyBrakeChecks();
        HorizonChecks();
        ModeChecks();
        std::cout << checks << " cpu variation checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
