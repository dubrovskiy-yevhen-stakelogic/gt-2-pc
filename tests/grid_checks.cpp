// 12-car grid mod: places 7-12 earn zero points and zero prize with the table reads guarded, and the in-race
// points writer never stores outside the 6-entry car tables.
#include "game/career/championship.h"
#include "game/career/events.h"
#include "game/career/results.h"
#include "game/arcade/arcade_setup.h"
#include "game/race_block.h"
#include "game/sim/physics_core.h"
#include "game/sim/race_shell.h"
#include "game/sim/race_sim.h"
#include "gt2formats/arcade_data.h"
#include "gt2formats/arcade_menu_data.h"
#include "gt2formats/car_info.h"
#include "gt2formats/car_params.h"
#include "gt2formats/course_data.h"
#include "gt2formats/gtmode_tables.h"
#include "gt2formats/track.h"
#include "gt2game/race_common.h"
#include "gt2view/scene_assets.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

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

// The renderer must reserve a vertex range for every car of a 12-car race (observed gap: cars 9-12 did not draw).
void CheckRendererCarSlotsForTwelveCars() {
    Check(gt2view::SceneAssets::kCarSlots >= gt2::sim::kMaxCars, "kCarSlots below sim::kMaxCars (12)");
    Check(gt2view::SceneAssets::kCarSlots * 64 <= gt2view::SceneRendererState::kVramWidth,
          "car paint texture pages exceed the VRAM width");
    Check(gt2view::SceneAssets::kCarClutRow + gt2view::SceneAssets::kCarSlots * 16 <= gt2view::SceneAssets::kOverlayRow,
          "car CLUT rows reach the overlay row");
    Check(gt2view::SceneAssets::kCarSlotsSplit == gt2view::SceneAssets::kCarSlots - 2 && gt2view::SceneAssets::kCarSlotsSplit >= 2,
          "split-view reservation is not two slots");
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

void CheckTwelveCarContact() {
    std::array<gt2::sim::Car, 12> cars{};
    for (size_t i = 0; i < cars.size(); i++) {
        gt2::sim::CarBody& body = cars[i].body;
        body.position[0] = int32_t(i % 4) * 0x4000; // a 4 m grid: beyond car length, every pair within 16 m
        body.position[1] = int32_t(i / 4) * 0x4000;
        body.heading = int16_t(i * 0x100);
        for (int k = 0; k < 4; k++) {
            body.footprint[0][k][0] = body.position[0] + ((k & 1) ? 0x800 : -0x800);
            body.footprint[0][k][1] = body.position[1] + ((k & 2) ? 0x800 : -0x800);
            body.footprint[1][k][0] = body.footprint[0][k][0];
            body.footprint[1][k][1] = body.footprint[0][k][1];
        }
    }
    gt2::sim::CarContactState state{};
    gt2::sim::MarkContactCorners(state, 11, 12); // today throws "car index outside the contact tables" for car >= 6
    Check(state.corners[11][0][0].edgeFlags[0] == 0xF, "MarkContactCorners accepts the 12th car");
    Check(state.corners[5][10][3].edgeFlags[1] == 0xF, "MarkContactCorners marks the grown tables");
    gt2::sim::UpdateCarProximity(state, cars.data(), 12);
    gt2::sim::UpdateCarProximity(state, cars.data(), 12); // a standing grid: both step parities hold the same corners
    gt2::sim::SweepCarPairs(state, cars.data(), 12);
    gt2::sim::MoveContext context;
    gt2::sim::ResolveCarContacts(context, state, cars.data(), 12);
    for (int car = 0; car < 12; car++) {
        for (int other = 0; other < 12; other++) {
            if (other == car) continue;
            const int slot = other < car ? other : other - 1;
            const gt2::sim::ContactCorner& c = state.corners[car][slot][0];
            Check(c.x[0] != 0 || c.y[0] != 0 || c.x[1] != 0 || c.y[1] != 0,
                  "UpdateCarProximity records every other car's corners in the grown tables");
        }
    }
}

void CheckTwelveCarSimSetup() {
    gt2::Track track{};
    track.chunks.resize(1); // the car start queries the road surface of the car's chunk
    gt2::sim::CourseExtras extras{};
    extras.chunks.resize(1);
    extras.grids.resize(1);
    gt2::sim::SimConstants constants{};
    gt2::sim::RaceCourseData courseData{};
    courseData.sections[0].push_back({}); // the setup's car start walks an AI section list (0x800367AC)
    std::vector<gt2::sim::CarParams> params(12);
    std::vector<gt2::sim::RaceSlot> slots(13);
    gt2::sim::RaceSim sim;
    bool rejected = false;
    try {
        sim.Setup(track, extras, constants, courseData, params, slots);
    } catch (const std::runtime_error& e) {
        rejected = std::strcmp(e.what(), "race: 1 to 12 cars") == 0;
    }
    Check(rejected, "RaceSim::Setup rejects a 13-car grid");
    slots.resize(12);
    sim.Setup(track, extras, constants, courseData, params, slots);
}

static int32_t BoardTime(const gt2::sim::SectorBoard& board, int row, int entry) { return board.times[row][entry]; }
static int8_t BoardCar(const gt2::sim::SectorBoard& board, int row, int entry) { return board.car[row][entry]; }

void CheckSectorBoardTwelveRows() {
    gt2::sim::SectorBoard board{};
    board.bestLap[0] = -1;
    const int32_t arrivals[12] = {900, 100, 1200, 400, 1100, 200, 800, 300, 1300, 500, 700, 600};
    const int32_t cars[12] = {5, 2, 11, 0, 8, 3, 10, 1, 7, 4, 9, 6};
    for (int i = 0; i < 12; i++) gt2::sim::RecordSector(board, 0, 0, arrivals[i], cars[i]);
    Check(board.count[0] == 12, "the sector board holds twelve arrivals on one row");
    for (int i = 1; i < 12; i++)
        Check(uint32_t(BoardTime(board, 0, i - 1)) < uint32_t(BoardTime(board, 0, i)), "sector entries sort by arrival time");
    Check(BoardTime(board, 0, 0) == 100 && BoardCar(board, 0, 0) == 2, "the fastest arrival leads the row");
    // Only the lead pairing is guaranteed: the guest's insert (0x8003C520) shifts the times and writes the car at
    // the insertion slot, so shifted entries keep their time but not their car (verify_shell's SectorRec pins this).
    Check(BoardTime(board, 0, 11) == 1300, "the slowest arrival closes the row");
    bool rejected = false;
    try {
        gt2::sim::RecordSector(board, 0, 0, 2000, 3);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    Check(rejected, "a thirteenth arrival is rejected instead of corrupting the row");
    for (int i = board.shown[0]; i < board.count[0]; i++) (void)BoardCar(board, 0, i); // the ShowGap walk over a full row
    Check(board.count[0] == 12, "row capacity is twelve");
}

void CheckGridBoxExtrapolation() {
    gt2::sim::RaceGridInfo g;
    g.count = 9;
    g.distance = {100, 200, 300, 1000, 1100, 1200, 1300, 1400, 1500}; // entries 0..2 lines, 3..8 the six car boxes
    g.heading = {10, 20, 30, 100, 110, 120, 130, 140, 150};
    Check(gt2::sim::GridBoxDistance(g, 3) == 1000, "a defined box distance comes from the list");
    Check(gt2::sim::GridBoxDistance(g, 8) == 1500, "the player's box (slot 8) is raw");
    Check(gt2::sim::GridBoxDistance(g, -1) == 600, "slot -1 continues the box step below entry 3"); // 1000 + (-1-3)*(1100-1000)
    Check(gt2::sim::GridBoxDistance(g, -3) == 400, "slot -3 is the third synthetic box");
    Check(gt2::sim::GridBoxHeading(g, -2) == 100, "synthetic boxes share the first box's heading");
}

void CheckSixCarPayloadTranslation() {
    std::array<uint8_t, 0x58C> old{};
    old[0x5A] = 6;
    old[0x5C + 0x8D] = 5;                       // entry 0's grid byte
    std::memcpy(old.data() + 0x53C, "CAR NAME", 8);
    old[0x57C] = 0x34; old[0x57D] = 0x12;       // result index 0x1234
    old[0x582] = 1;                             // garage
    old[0x588] = 5;                             // flags
    const auto b = gt2::raceblock::BlockFromSixCarPayload(old);
    Check(b.size() == gt2::raceblock::kSize, "the internal block holds 12 entries");
    Check(b[gt2::raceblock::kCount] == 6, "a payload race keeps its car count");
    Check(b[gt2::raceblock::kEntryBase + 0x8D] == 5, "entries keep their bytes");
    Check(std::memcmp(b.data() + gt2::raceblock::kName, "CAR NAME", 8) == 0, "the name moved to 0xA1C");
    Check(b[gt2::raceblock::kResultIndex] == 0x34 && b[gt2::raceblock::kResultIndex + 1] == 0x12, "the control tail moved to 0xA5C");
    Check(b[gt2::raceblock::kGarage] == 1 && b[gt2::raceblock::kFlags] == 5, "tail fields map one to one");
    Check(b[gt2::raceblock::kEntryBase + 6 * gt2::raceblock::kEntryStride] == 0, "entries 6..11 are zeroed");
}

void CheckStartGridContinuation() {
    gt2::Track t;
    // Two columns, rows one metre apart in -Z (16.16 m units); x = -/+0x4000.
    for (int row = 0; row < 3; row++) {
        t.startGrid[size_t(row) * 2 + 0] = {-0x4000, 0, -row * 0x10000};
        t.startGrid[size_t(row) * 2 + 1] = {+0x4000, 0, -row * 0x10000};
    }
    Check(gt2::StartGridPosition(t, 2) == (std::array<int32_t, 3>{-0x4000, 0, -0x10000}), "a defined slot returns its stored position");
    Check(gt2::StartGridPosition(t, 6) == (std::array<int32_t, 3>{-0x4000, 0, -0x30000}), "slot 6 continues the left column one row back");
    Check(gt2::StartGridPosition(t, 7) == (std::array<int32_t, 3>{+0x4000, 0, -0x30000}), "slot 7 continues the right column one row back");
    Check(gt2::StartGridPosition(t, 11) == (std::array<int32_t, 3>{+0x4000, 0, -0x50000}), "slot 11 is the third continued row on the right");
    gt2::Track odd;
    odd.startGrid[0] = {0, 0, -0x10000};                    // one column only: slots 0 and 2 defined
    odd.startGrid[2] = {0, 0, -0x30000};
    Check(gt2::StartGridPosition(odd, 4) == (std::array<int32_t, 3>{0, 0, -0x50000}), "a single defined column drives both columns");
    Check(gt2::StartGridPosition(odd, 5) == (std::array<int32_t, 3>{0, 0, -0x50000}), "the empty column borrows the defined column's step");
    gt2::Track empty;
    bool threw = false;
    try {
        (void)gt2::StartGridPosition(empty, 0);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    Check(threw, "a grid with fewer than two defined slots is a data error");
}

// ---------------------------------------------------------------- synthetic gt2formats tables (parsed by the real loaders)

void Put16(std::vector<uint8_t>& v, size_t at, uint16_t x) { v[at] = uint8_t(x); v[at + 1] = uint8_t(x >> 8); }
void Put32(std::vector<uint8_t>& v, size_t at, uint32_t x) {
    for (int i = 0; i < 4; i++) v[at + size_t(i)] = uint8_t(x >> (8 * i));
}
void Put16(uint8_t* v, size_t at, uint16_t x) { v[at] = uint8_t(x); v[at + 1] = uint8_t(x >> 8); }
void Put32(uint8_t* v, size_t at, uint32_t x) {
    for (int i = 0; i < 4; i++) v[at + size_t(i)] = uint8_t(x >> (8 * i));
}

std::vector<uint8_t> MakeGtdt(const std::vector<std::vector<uint8_t>>& entries) {
    std::vector<uint8_t> out(8 + entries.size() * 8, 0);
    std::memcpy(out.data(), "GTDT", 4);
    Put16(out, 6, uint16_t(entries.size()));
    size_t at = 8 + entries.size() * 8;
    for (size_t i = 0; i < entries.size(); i++) {
        Put32(out, 8 + i * 8, uint32_t(at));
        Put32(out, 12 + i * 8, uint32_t(entries[i].size()));
        out.insert(out.end(), entries[i].begin(), entries[i].end());
        at += entries[i].size();
    }
    return out;
}

std::vector<uint8_t> MakeNamePool(const std::vector<std::string>& names) {
    std::vector<uint8_t> out(2, 0);
    Put16(out, 0, uint16_t(names.size()));
    for (const std::string& n : names) {
        out.push_back(uint8_t(n.size()));
        out.insert(out.end(), n.begin(), n.end());
        out.push_back(0);
    }
    return out;
}

constexpr uint32_t kOppCar = 0x11223344, kPlayerCar = 0x55667788;

std::vector<uint8_t> MakeEventRow() {
    std::vector<uint8_t> r(0x9C, 0);
    Put16(r, 0, 0);                    // name pool index 0 = "AEVT"
    Put16(r, 2, 1);                    // course pool index 1 = "test_t"
    for (size_t s = 0; s < 16; s++) Put32(r, 4 + 4 * s, 1); // sixteen opponent slots naming opponent 1
    Put16(r, 0x94, 2);                 // tag pool index 2 = "TAG"
    return r;
}

std::vector<uint8_t> MakeOpponentRow(uint32_t carId) {
    std::vector<uint8_t> r(gt2::kOpponentRowSize, 0);
    Put32(r, 0, carId);
    return r;
}

std::vector<uint8_t> MakeCarInfo(uint32_t carId, const std::string& name) {
    std::vector<uint8_t> d(16, 0);
    std::memcpy(d.data(), "CAR\0", 4);
    Put16(d, 4, 1);                    // one car
    Put32(d, 8, carId);
    Put32(d, 12, 16);                  // word: paint block at 16, one paint, no region exclusion
    d.push_back(0x34);                 // chip colour low
    d.push_back(0x12);                 // chip colour high
    d.push_back('a');                  // the one paint id
    d.push_back(0);                    // code byte
    d.insert(d.end(), name.begin(), name.end());
    d.push_back(0);
    return d;
}

std::vector<uint8_t> MakeCarTables() {
    std::vector<std::vector<uint8_t>> entries(2 * gt2::kCarParamTableCount);
    for (size_t t = 0; t < gt2::kCarParamTableCount; t++) entries[t].assign(gt2::kCarParamRowSizes[t], 0);
    return MakeGtdt(entries);
}

void CheckTwelveCarBuilder() {
    // Career: twelve picks among the event's sixteen opponent slots.
    gt2::career::CareerData d{
        gt2::CarParamTables(MakeCarTables()),
        gt2::CarInfoDirectory(MakeCarInfo(kOppCar, "OPPCAR")),
        gt2::GtModeRaceData([&] {
            std::vector<std::vector<uint8_t>> entries(6);
            entries[0] = MakeEventRow();
            entries[1] = MakeOpponentRow(kOppCar);
            entries[3] = MakeNamePool({"AEVT", "test_t", "TAG"});
            return MakeGtdt(entries);
        }()),
        {},      // raceCarKinds
        {},      // exe
        {},      // ovl4
        false,   // strict
        false,   // menuDirtCourse
    };
    const gt2::RaceEvent event = d.race.EventAt(0);
    uint32_t seed = 7;
    const std::vector<gt2::career::GridCar> picks = gt2::career::PickEventOpponents(d, event, 1, seed, 12);
    Check(picks.size() == 12, "the career builder draws twelve opponents");
    for (const gt2::career::GridCar& g : picks) Check(g.carId == kOppCar, "every pick comes from the event's opponent slots");

    // Arcade: the built block carries twelve entries, the player last.
    std::vector<std::vector<uint8_t>> entries(68);
    for (size_t t = 0; t < gt2::kCarParamTableCount - 1; t++) entries[t].assign(gt2::kCarParamRowSizes[t], 0);
    entries[gt2::kArcadeEventTable] = MakeEventRow();
    entries[gt2::kArcadeOpponentTable] = MakeOpponentRow(kOppCar);
    std::vector<uint8_t> player(gt2::kArcadePlayerCarRowSize, 0);
    Put32(player, 0, kPlayerCar);
    entries[gt2::kArcadePlayerCarTable] = player;
    entries[gt2::kArcadePlayerCarTableAlt] = player;
    entries[64] = MakeNamePool({"AEVT", "test_t", "TAG"});
    gt2::arcade::ArcadeSetupData ad{
        gt2::ArcadeData(MakeGtdt(entries)),
        [] {
            gt2::ArcadeMenuData menu;
            menu.eventNames[0][0] = "AEVT";
            return menu;
        }(),
        gt2::CarInfoDirectory(MakeCarInfo(kOppCar, "OPPCAR")),
        [] {
            gt2::CourseInfoTable courses;
            courses.entries.push_back({"Test Course", gt2::CourseFileId("test_t"), 0, {}});
            return courses;
        }(),
    };
    std::array<uint8_t, gt2::arcade::kMenuRegionSize> menuRegion{};
    uint8_t* sel = menuRegion.data() + (gt2::arcade::kSelectionAddress - gt2::arcade::kMenuRegionAddress);
    sel[gt2::arcade::Sel::kLevel] = 0;
    sel[gt2::arcade::Sel::kClass] = 0;
    sel[gt2::arcade::Sel::kMode] = 4;
    Put16(sel, gt2::arcade::Sel::kLaps, 2);
    Put16(sel, gt2::arcade::Sel::kGarage, uint16_t(-1)); // a car of the class lists, not a garage car
    Put32(sel, gt2::arcade::Sel::kCar, kPlayerCar);
    Put16(sel, gt2::arcade::Sel::kColour, 0);
    const std::array<uint8_t, 16> careerBytes{};
    const gt2::arcade::ArcadeRaceSetup setup = gt2::arcade::BuildArcadeRace(ad, menuRegion, careerBytes, 0, 0, 7);
    const auto& b = setup.raceBlock;
    Check(b[gt2::raceblock::kCount] == 12, "the arcade block counts twelve entries");
    for (size_t i = 0; i < 12; i++) {
        uint32_t carId = 0;
        std::memcpy(&carId, b.data() + gt2::raceblock::kEntryBase + i * gt2::raceblock::kEntryStride, 4);
        Check(carId != 0, "every block entry holds a car");
    }
    for (size_t i = 0; i < 12; i++)
        Check(b[gt2::raceblock::kEntryBase + i * gt2::raceblock::kEntryStride + 0x8D] == 11 - i, "the player starts last: entry grid bytes run 11 down to 0");
}

void CheckReplaySuppression() {
    Check(!gt2game::CanRecordReplay(7) && !gt2game::CanRecordReplay(12), "12-car races record no replay");
    Check(gt2game::CanRecordReplay(6) && gt2game::CanRecordReplay(1), "6-car races and single-car test runs keep their replay");
}

void CheckSixCarPayloadRoundTrip() {
    std::array<uint8_t, gt2::raceblock::kSize> b{};
    b[gt2::raceblock::kCount] = 12;
    b[gt2::raceblock::kEntryBase + 0x8D] = 11;
    std::memcpy(b.data() + gt2::raceblock::kName, "CAR NAME", 8);
    b[gt2::raceblock::kResultIndex] = 0x34;
    b[gt2::raceblock::kGarage] = 1;
    b[gt2::raceblock::kFlags] = 5;
    const auto p = gt2::raceblock::BlockToSixCarPayload(b);
    Check(p.size() == 0x58C, "the payload keeps the frozen size");
    Check(p[0x5A] == 6, "the payload's count fits its six entries");
    Check(p[0x5C + 0x8D] == 11, "entries keep their bytes");
    Check(std::memcmp(p.data() + 0x53C, "CAR NAME", 8) == 0, "the name moves back to 0x53C");
    Check(p[0x57C] == 0x34 && p[0x582] == 1 && p[0x588] == 5, "the tail moves back to 0x57C");
    Check(p[0x53C + 8] == 0, "the moved-from name region is zero");
    const auto back = gt2::raceblock::BlockFromSixCarPayload(p);
    Check(back[gt2::raceblock::kName] == uint8_t('C') && back[gt2::raceblock::kResultIndex] == 0x34 && back[gt2::raceblock::kGarage] == 1,
          "the round trip preserves the name and the tail");
    std::array<uint8_t, gt2::raceblock::kSize> battle{};
    battle[gt2::raceblock::kCount] = 2;
    Check(gt2::raceblock::BlockToSixCarPayload(battle)[0x5A] == 2, "a two-car block keeps its count");
}

} // namespace

int main() {
    try {
        CheckPrizeAboveSixth();
        CheckFinishPointsSkipsUntrackedCars();
        CheckTwelveCarContact();
        CheckTwelveCarSimSetup();
        CheckSectorBoardTwelveRows();
        CheckGridBoxExtrapolation();
        CheckSixCarPayloadTranslation();
        CheckStartGridContinuation();
        CheckTwelveCarBuilder();
        CheckReplaySuppression();
        CheckSixCarPayloadRoundTrip();
        CheckRendererCarSlotsForTwelveCars();
        std::printf("grid checks: %d checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::printf("grid checks: FAIL: %s\n", e.what());
        return 1;
    }
}
