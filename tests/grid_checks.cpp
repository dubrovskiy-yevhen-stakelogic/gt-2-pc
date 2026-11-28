// 12-car grid mod: places 7-12 earn zero points and zero prize with the table reads guarded, and the in-race
// points writer never stores outside the 6-entry car tables.
#include "game/career/championship.h"
#include "game/career/results.h"
#include "game/sim/race_shell.h"

#include <array>
#include <cstdio>
#include <stdexcept>

namespace {

int checks = 0;

void Check(bool ok, const char* what) { ++checks; if (!ok) throw std::runtime_error(what); }

void CheckPrizeAboveSixth() {
    gt2::career::CareerRecord r{};
    gt2::career::GarageBlock g{};
    gt2::career::PrizeBlock prizes{};
    prizes.prize[2] = 5000; // the table prize for position 3

    gt2::career::RaceOutcome o = gt2::career::ApplyRaceResult(r, g, prizes, 3, -1, 0);
    Check(o.prize == 5000, "ApplyRaceResult pays the table prize for 3rd place");
    o = gt2::career::ApplyRaceResult(r, g, prizes, 7, -1, 0);
    Check(o.prize == 0, "ApplyRaceResult pays no prize above 6th place");
    o = gt2::career::ApplyRaceResult(r, g, prizes, 12, -1, 0);
    Check(o.prize == 0, "ApplyRaceResult pays no prize for 12th place");

    o = gt2::career::ApplyChampionshipRace(r, g, prizes, 3);
    Check(o.prize == 5000, "ApplyChampionshipRace pays the table prize for 3rd place");
    o = gt2::career::ApplyChampionshipRace(r, g, prizes, 11);
    Check(o.prize == 0, "ApplyChampionshipRace pays no prize above 6th place");

    // SetRacePoints over 12 finishing positions with the six-entry table.
    const std::array<uint8_t, 6> pointsByPosition = {10, 8, 6, 4, 2, 1};
    gt2::career::SeriesBlock b{};
    const int32_t positions1[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    gt2::career::SetRacePoints(b, positions1, pointsByPosition);
    Check(b.pointsRace[0] == 10 && b.pointsRace[1] == 8 && b.pointsRace[2] == 6 &&
              b.pointsRace[3] == 4 && b.pointsRace[4] == 2 && b.pointsRace[5] == 1,
          "SetRacePoints pays the table for positions 1..6");
    const int32_t positions2[12] = {7, 2, 3, 4, 5, 6, 1, 8, 9, 10, 11, 12};
    gt2::career::SetRacePoints(b, positions2, pointsByPosition);
    Check(b.pointsRace[0] == 0, "SetRacePoints pays nothing to a car finishing 7th");
    Check(b.pointsRace[1] == 8 && b.pointsRace[5] == 1, "SetRacePoints keeps table positions for the other cars");
}

void CheckFinishPointsSkipsUntrackedCars() {
    const std::array<uint8_t, 6> pointsByPosition = {10, 8, 6, 4, 2, 1};
    std::array<uint8_t, 6> pointsRace = {9, 9, 9, 9, 9, 9};
    std::array<uint8_t, 6> pointsTotal = {1, 2, 3, 4, 5, 6};
    const int16_t carOfPosition[6] = {9, 3, 11, 1, 5, 0}; // position 1..6 -> car index
    gt2::sim::AwardFinishPoints(pointsRace, pointsTotal, pointsByPosition, carOfPosition, 6);
    // Positions 2, 4, 5, 6 go to tracked cars 3, 1, 5, 0; positions 1 and 3 go to cars 9 and 11, which are not
    // tracked in the 6-entry tables and earn nothing there.
    Check(pointsRace[3] == 8 && pointsRace[1] == 4 && pointsRace[5] == 2 && pointsRace[0] == 1,
          "AwardFinishPoints stores by car index for the tracked cars");
    Check(pointsRace[2] == 0 && pointsRace[4] == 0, "AwardFinishPoints leaves unplaced tracked cars at zero");
    Check(pointsTotal[0] == 2 && pointsTotal[1] == 6 && pointsTotal[3] == 12 && pointsTotal[5] == 8,
          "AwardFinishPoints adds this race's points into the totals");

    const int16_t none[6] = {-1, -1, -1, -1, -1, -1};
    pointsRace.fill(9);
    gt2::sim::AwardFinishPoints(pointsRace, pointsTotal, pointsByPosition, none, 6);
    Check(pointsRace == std::array<uint8_t, 6>{0, 0, 0, 0, 0, 0}, "AwardFinishPoints stores nothing without finishers");
}

} // namespace

int main() {
    try {
        CheckPrizeAboveSixth();
        CheckFinishPointsSkipsUntrackedCars();
        std::printf("grid checks: %d checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::printf("grid checks: FAIL: %s\n", e.what());
        return 1;
    }
}
