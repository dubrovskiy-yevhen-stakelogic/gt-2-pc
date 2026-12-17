// Checks for the "Career tyre wear" scale option's pure helpers (race_field.h, disc_data.h, tyres.h):
// the scale vocabulary, the endurance-profile injection and the threshold scaling.
#include "game/shell/race_field.h"
#include "game/sim/disc_data.h"
#include "game/sim/tyres.h"
#include "gt2formats/replay.h"
#include "gt2formats/replay_card.h"

#include <iostream>
#include <stdexcept>

static int checks = 0;
static void Check(bool value, const char* message) {
    checks++;
    if (!value) throw std::runtime_error(message);
}

static void ScaleChoicesValidateAndStep() {
    using namespace gt2::shell;
    for (int n : {0, 1, 2, 4, 8}) Check(ValidTyreWearScale(n) == n, "valid scales map to themselves");
    Check(ValidTyreWearScale(3) == 0 && ValidTyreWearScale(9) == 0 && ValidTyreWearScale(-1) == 0, "invalid scales map to 0 (OFF)");
    Check(StepTyreWearScale(0, 1) == 1 && StepTyreWearScale(1, 1) == 2 && StepTyreWearScale(2, 1) == 4 &&
          StepTyreWearScale(4, 1) == 8 && StepTyreWearScale(8, 1) == 0, "step forward cycles 0 -> 1 -> 2 -> 4 -> 8 -> 0");
    Check(StepTyreWearScale(0, -1) == 8 && StepTyreWearScale(8, -1) == 4, "step back cycles the other way");
}

static void InjectWritesTheEnduranceProfile() {
    gt2::sim::RaceSettings s;                       // defaults: wearLimit 0 (wear off)
    Check(gt2::sim::InjectEnduranceTyreWear(s), "zero-wear settings are injected");
    Check(s.wearLimit == 80 && s.wornGripLossPercent == 24 && s.pitGripPercent == 9 &&
          s.coldLimit == 2 && s.coldGripLossPercent == 10 && s.wearKnee == 70 && s.kneeGripLossPercent == 12,
          "the injected profile is the endurance profile");
    Check(s.wearKnee < s.wearLimit && s.kneeGripLossPercent < s.wornGripLossPercent && s.pitGripPercent < s.wornGripLossPercent,
          "the profile passes the original wear enable gates");
}

static void InjectSkipsAnEventWithItsOwnWear() {
    gt2::sim::RaceSettings s;
    s.wearLimit = 80; s.wearKnee = 70;              // an endurance event's block
    Check(!gt2::sim::InjectEnduranceTyreWear(s), "an event with its own wear is skipped");
    Check(s.wearLimit == 80 && s.wearKnee == 70 && s.wornGripLossPercent == 0, "skipped settings are untouched");
}

static void ScaleDividesThresholdsExactly() {
    gt2::sim::TyreWearConstants w;                  // the injected profile as LoadSimConstants converts it
    w.wearLimit = 800000; w.wearKnee = 700000; w.coldLimit = -20000;
    w.wornGripLoss = 983; w.kneeGripLoss = 491; w.coldGripLoss = 409; w.pitGripFactor = 3727;
    gt2::sim::TyreWearConstants x2 = w;
    gt2::sim::ScaleTyreWearThresholds(x2, 2);
    Check(x2.coldLimit == -10000 && x2.wearKnee == 350000 && x2.wearLimit == 400000, "x2 halves the thresholds");
    gt2::sim::TyreWearConstants x8 = w;
    gt2::sim::ScaleTyreWearThresholds(x8, 8);
    Check(x8.coldLimit == -2500 && x8.wearKnee == 87500 && x8.wearLimit == 100000, "x8 divides exactly");
    Check(x8.wornGripLoss == 983 && x8.kneeGripLoss == 491 && x8.coldGripLoss == 409 && x8.pitGripFactor == 3727,
          "the grip-loss shape is unchanged");
    gt2::sim::TyreWearConstants x1 = w;
    gt2::sim::ScaleTyreWearThresholds(x1, 1);
    Check(x1.wearLimit == 800000 && x1.wearKnee == 700000 && x1.coldLimit == -20000, "x1 is the profile verbatim");
}

// The native trailer round trip of the recorded tyre-wear scale (and the catch-up enable beside it).
static gt2::ReplayPayload FixturePayload() {
    gt2::ReplayFile f;
    f.raceBlock[9] = 1;             // a GT-mode race (the loader's GT tables flag)
    f.raceBlock[0xA] = 2;           // game mode 2: the GT-mode event race (one player)
    f.raceBlock[0x5A] = 1;          // one car
    gt2::ReplayEntry e;
    e.carId = 0x00012345;           // any non-zero id
    e.slot[0x8E] = 3;               // entry kind: player 1
    f.cars.push_back(e);
    f.stream.assign(gt2::ReplayStream::kHeaderSize, 0); // no run-length data (used count 0)
    return gt2::PayloadOfReplay(f, {}, {});
}

static void ScaleCodecRoundTrip() {
    for (int scale : {0, 1, 2, 4, 8})
        Check(gt2::DecodeTyreWearScale(gt2::EncodeTyreWearScale(scale)) == scale, "the codec round-trips 0/1/2/4/8");
    Check(gt2::DecodeTyreWearScale(5) == 0 && gt2::DecodeTyreWearScale(6) == 0 && gt2::DecodeTyreWearScale(7) == 0,
          "an unknown trailer code keeps no scale");
    Check(gt2::EncodeTyreWearScale(3) == 0 && gt2::EncodeTyreWearScale(-1) == 0, "an invalid scale encodes as none");
}

static void TrailerRoundTrip() {
    for (int scale : {0, 1, 2, 4, 8}) for (bool catchUp : {false, true}) for (bool cpuVariation : {false, true}) {
        auto p = FixturePayload();
        p.catchUpEnabled = catchUp;
        p.tyreWearScale = scale;
        p.cpuVariationEnabled = cpuVariation;
        const auto q = gt2::UnpackReplayPayload(gt2::PackReplayPayload(p));
        Check(q.catchUpEnabled == catchUp && q.tyreWearScale == scale && q.cpuVariationEnabled == cpuVariation,
              "recorded options round-trip together");
    }
}

static void TrailerBoundaryChecks() {
    auto p = FixturePayload();
    p.catchUpEnabled = false;
    p.tyreWearScale = 8;
    const auto complete = gt2::PackReplayPayload(p);
    for (size_t dropped = 1; dropped <= 15; ++dropped) {
        auto bytes = complete;
        bytes.resize(bytes.size() - dropped);
        const auto q = gt2::UnpackReplayPayload(bytes);
        if (dropped <= 3)
            Check(!q.catchUpEnabled && q.tyreWearScale == 8, "optional trailer padding can be absent");
        else
            Check(q.catchUpEnabled && q.tyreWearScale == 0, "incomplete trailer or stream padding keeps legacy defaults");
    }
    auto unknown = complete;
    unknown[unknown.size() - 8] = 99;
    const auto q = gt2::UnpackReplayPayload(unknown);
    Check(q.catchUpEnabled && q.tyreWearScale == 0, "unknown trailer version keeps legacy defaults");
    for (int mode : {1, 6, 11})
        Check(!gt2::shell::AiCatchUpForMode(mode, true), "legacy replays retain modes without catch-up");
}

static void TrailerAbsentKeepsDefaults() {   // retail / legacy replay: the same bytes minus the aligned 12-byte trailer
    gt2::ReplayPayload p = FixturePayload();
    p.tyreWearScale = 8;
    std::vector<uint8_t> bytes = gt2::PackReplayPayload(p);
    bytes.resize(bytes.size() - 12);
    const gt2::ReplayPayload q = gt2::UnpackReplayPayload(bytes);
    Check(q.catchUpEnabled == true && q.tyreWearScale == 0 && !q.cpuVariationEnabled,
          "no trailer means catch-up on, no wear scale and no CPU Variation");
}

static void TestRunDropsInjectedWearButKeepsItsOwn() {
    gt2::sim::TyreWearConstants injected;
    injected.wearLimit = 800000; injected.wearKnee = 700000; injected.coldLimit = -20000;
    const gt2::sim::TyreWearConstants run = gt2::sim::WearForTestRun(injected, 2);
    Check(run.wearLimit == 0 && run.wearKnee == 0 && run.coldLimit == 0, "a Test Run drops wear the option injected");
    gt2::sim::TyreWearConstants own;
    own.wearLimit = 800000; own.wearKnee = 700000; // an endurance event's own wear (no injection)
    const gt2::sim::TyreWearConstants kept = gt2::sim::WearForTestRun(own, 0);
    Check(kept.wearLimit == 800000 && kept.wearKnee == 700000, "a Test Run keeps the event's own wear");
}

int main() {
    try {
        ScaleChoicesValidateAndStep();
        InjectWritesTheEnduranceProfile();
        InjectSkipsAnEventWithItsOwnWear();
        ScaleDividesThresholdsExactly();
        ScaleCodecRoundTrip();
        TrailerRoundTrip();
        TrailerBoundaryChecks();
        TrailerAbsentKeepsDefaults();
        TestRunDropsInjectedWearButKeepsItsOwn();
        std::cout << checks << " tyre wear scale checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
