// Checks for the "Career tyre wear" scale option's pure helpers (race_field.h, disc_data.h, tyres.h):
// the scale vocabulary, the endurance-profile injection and the threshold scaling.
#include "game/shell/race_field.h"
#include "game/sim/disc_data.h"
#include "game/sim/tyres.h"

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

int main() {
    try {
        ScaleChoicesValidateAndStep();
        InjectWritesTheEnduranceProfile();
        InjectSkipsAnEventWithItsOwnWear();
        ScaleDividesThresholdsExactly();
        std::cout << checks << " tyre wear scale checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
