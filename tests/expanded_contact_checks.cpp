#include "game/shell/opponent_diversity.h"
#include "game/sim/car_contact.h"
#include "gt2view/scene_types.h"
#include "game/sim/race_sim.h"
#include "game/shell/race_field.h"
#include "game/career/results.h"
#include "game/career/championship.h"
#include <memory>
#include <algorithm>
#include "gt2formats/replay_card.h"
#include <array>
#include <iostream>
#include <stdexcept>
using namespace gt2::sim;
void Check(bool ok) { if (!ok) throw std::runtime_error("expanded contact check failed"); }
template<class F> void Reject(F f) {
    bool rejected = false;
    try { f(); } catch (const std::out_of_range&) { rejected = true; }
    Check(rejected);
}
void ChampionshipChecks() {
    using namespace gt2::career;
    const std::array<uint8_t,6> table{10,6,4,3,2,1};
    for (size_t count : {6u,8u,12u,16u}) {
        SeriesStandings state; state.carCount=count;
        SeriesBlock legacy{};
        std::array<int32_t,16> expected{};
        for (size_t stage=0;stage<6;++stage) {
            std::vector<int32_t> positions(count);
            for (size_t car=0;car<count;++car) positions[car]=int32_t((car+stage*3)%count+1);
            SetRacePoints(state,positions,table);
            for(size_t car=0;car<count;++car) {
                const int points=positions[car]<=6?table[size_t(positions[car]-1)]:0;
                Check(state.pointsRace[car]==points);expected[car]+=points;
            }
            AddRacePoints(state);Check(state.pointsTotal==expected);
            const auto order=ChampionshipOrder(state);
            Check(order.size()==count);
            for(size_t i=1;i<count;++i) {
                const auto a=size_t(order[i-1]),b=size_t(order[i]);
                Check(state.pointsTotal[a]>state.pointsTotal[b] || (state.pointsTotal[a]==state.pointsTotal[b] && a<b));
            }
            if(count==6) {
                SetRacePoints(legacy,positions,table);AddRacePoints(legacy);
                std::array<int8_t,6> originalOrder{};ChampionshipOrder(legacy,originalOrder);
                for(size_t car=0;car<6;++car) {
                    Check(legacy.pointsTotal[car]==state.pointsTotal[car]);
                    Check(originalOrder[car]==order[car]);
                }
            }
        }
        // DNF / places outside the field cannot index the six-place award table.
        std::vector<int32_t> invalid(count,0);invalid.back()=100;
        SetRacePoints(state,invalid,table);
        Check(std::all_of(state.pointsRace.begin(),state.pointsRace.end(),[](int v){return v==0;}));
    }
    SeriesStandings state;state.carCount=16;
    for(size_t i=0;i<16;++i)state.pointsTotal[i]=int(i);
    auto career=std::make_unique<CareerState>();career->record.results[0]=0x50;
    PrizeBlock prizes{};prizes.bonus=500;
    auto end=FinishChampionship(*career,state,prizes,0,false,1);
    Check(end.place==16 && !end.champion && career->record.results[0]==0x56 && career->garage.money==0);
    state.pointsTotal[0]=100;
    end=FinishChampionship(*career,state,prizes,0,false,1);
    Check(end.place==1 && end.champion && career->record.results[0]==0x51 && career->garage.money==500);
    state.carCount=17;Reject([&]{ChampionshipOrder(state);});
}
int main() {
    // Duplicate rows/paint variants share one identity; the player counts too.
    std::vector<uint32_t> candidates{10,10,20,30,40}, field{10};
    for (int i=0; i<31; ++i) {
        auto slots=gt2::shell::LeastUsedOpponentSlots(candidates,field);
        Check(!slots.empty());
        const auto id=candidates[slots[size_t(i)%slots.size()]];
        const auto count=std::count(field.begin(),field.end(),id);
        for (auto other:candidates) Check(count<=std::count(field.begin(),field.end(),other));
        if(i<3) Check(count==0);
        field.push_back(id);
    }
    Check(gt2::shell::LeastUsedOpponentSlots({},field).empty());
    Check(gt2::shell::LeastUsedOpponentSlots(std::vector<uint32_t>{10},field)==std::vector<size_t>{0});

    ChampionshipChecks();
    gt2view::DrawItem hud;
    Check(gt2view::DepthBand(hud, false) == 3);
    gt2view::DrawItem cabin; cabin.cabinDepth = 1;
    Check(gt2view::DepthBand(cabin, false) == 1);
    gt2view::DrawItem world; world.space = gt2view::kSpaceWorld;
    Check(gt2view::DepthBand(world, false) == 0);
    Check(gt2view::DepthBand(hud, true) == 3);
    gt2::Track gridTrack;
    gridTrack.startAngle = -1024;
    for (int i = 0; i < 6; ++i) gridTrack.startGrid[size_t(i)] = {i * 10 * 65536, 0, (i % 2 ? -4 : 4) * 65536};
    // An aligned grid keeps the old extrapolation's values.
    for (size_t i = 6; i < 16; ++i)
        Check(gt2::StartGridPosition(gridTrack, i) == std::array<int32_t, 3>{int32_t(i) * 10 * 65536, 0, (i % 2 ? -4 : 4) * 65536});
    // An angled grid: the continuation keeps each column step's lateral and y components.
    gt2::Track angled;
    for (int r = 0; r < 3; ++r) {
        angled.startGrid[size_t(2 * r)] = {-0x4000 - r * 0x8000, r * 0x10000, -r * 0x10000};
        angled.startGrid[size_t(2 * r + 1)] = {0x4000 + r * 0x8000, r * 0x10000, -r * 0x10000};
    }
    Check(gt2::StartGridPosition(angled, 6) == std::array<int32_t, 3>{-0x1C000, 0x30000, -0x30000});
    Check(gt2::StartGridPosition(angled, 7) == std::array<int32_t, 3>{0x1C000, 0x30000, -0x30000});
    Check(gt2::StartGridPosition(angled, 11) == std::array<int32_t, 3>{0x2C000, 0x50000, -0x50000});
    // An authored row wins; the continuation anchors at the last authored row.
    gt2::Track mixed = angled;
    mixed.startGrid[6] = {-0x20000, 0x30000, -0x30000};
    mixed.startGrid[7] = {0x20000, 0x30000, -0x30000};
    Check(gt2::StartGridPosition(mixed, 7) == std::array<int32_t, 3>{0x20000, 0x30000, -0x30000});
    Check(gt2::StartGridPosition(mixed, 8) == std::array<int32_t, 3>{-0x2C000, 0x40000, -0x40000});
    // A later stored row that does not continue its column is stale (US disc: Clubman slot 15, reversed Grand
    // Valley East slots 6-7): continue the rows instead of trusting it.
    gt2::Track stale = gridTrack;
    stale.startGrid[6] = {-100 * 65536, 0, 4 * 65536};
    stale.startGrid[7] = {-110 * 65536, 0, -4 * 65536};
    stale.startGrid[15] = {-134 * 65536, 0, 4 * 65536};
    Check(gt2::StartGridPosition(stale, 6) == std::array<int32_t, 3>{60 * 65536, 0, 4 * 65536});
    Check(gt2::StartGridPosition(stale, 7) == std::array<int32_t, 3>{70 * 65536, 0, -4 * 65536});
    Check(gt2::StartGridPosition(stale, 15) == std::array<int32_t, 3>{150 * 65536, 0, -4 * 65536});
    // A single defined column drives both columns' continuation.
    gt2::Track odd;
    odd.startGrid[0] = {0, 0, -0x10000};
    odd.startGrid[2] = {0, 0, -0x30000};
    Check(gt2::StartGridPosition(odd, 4) == std::array<int32_t, 3>{0, 0, -0x50000});
    Check(gt2::StartGridPosition(odd, 5) == std::array<int32_t, 3>{0, 0, -0x50000});
    auto RejectRuntime = [](auto f) {
        try { f(); } catch (const std::runtime_error&) { return; }
        throw std::runtime_error("expected a rejection");
    };
    RejectRuntime([&] { (void)gt2::StartGridPosition(gridTrack, 16); });
    RejectRuntime([&] { (void)gt2::StartGridPosition(gt2::Track{}, 0); });
    // A lone stored slot (the licence course) still returns its position; only a missing one cannot continue.
    gt2::Track single;
    single.startGrid[0] = {0x10000, 0x20000, -0x30000};
    Check(gt2::StartGridPosition(single, 0) == std::array<int32_t, 3>{0x10000, 0x20000, -0x30000});
    RejectRuntime([&] { (void)gt2::StartGridPosition(single, 1); });
    CarContactState legacy{};
    ExpandedCarContactState expanded{};
    std::array<Car, 16> cars{};
    for (int i = 0; i < 16; ++i) {
        auto& b = cars[i].body;
        b.width = 4096; b.frontExtent = b.rearExtent = 4096;
        b.position[0] = i * 8192;
        for (int k = 0; k < 4; ++k) {
            b.footprint[0][k][0] = b.position[0] + (k < 2 ? -2048 : 2048);
            b.footprint[0][k][1] = (k % 2 ? -4096 : 4096);
        }
    }
    for (int step = 0; step < 2; ++step) {
        UpdateCarProximity(legacy, cars.data(), 6);
        UpdateCarProximity(expanded, cars.data(), 6);
        SweepCarPairs(legacy, cars.data(), 6);
        SweepCarPairs(expanded, cars.data(), 6);
        Check(legacy.buffer == expanded.buffer);
        for (int i = 0; i < 6; ++i) for (int j = 0; j < 5; ++j) {
            Check(legacy.fraction[i][j] == expanded.fraction[i][j]);
            Check(legacy.corner[i][j] == expanded.corner[i][j]);
            Check(legacy.side[i][j] == expanded.side[i][j]);
            for (int k = 0; k < 4; ++k) for (int b = 0; b < 2; ++b) {
                Check(legacy.corners[i][j][k].edgeFlags[b] == expanded.corners[i][j][k].edgeFlags[b]);
                Check(legacy.corners[i][j][k].x[b] == expanded.corners[i][j][k].x[b]);
                Check(legacy.corners[i][j][k].y[b] == expanded.corners[i][j][k].y[b]);
            }
        }
    }
    for (int count : {8, 12, 16}) {
        UpdateCarProximity(expanded, cars.data(), count);
        SweepCarPairs(expanded, cars.data(), count);
        Check(expanded.fraction[count - 1][count - 2] == 0x1000);
        MoveContext context{};
        ResolveCarContacts(context, expanded, cars.data(), count); // no contact: no track query
    }
    // Last car / last other-car slot crosses the front edge halfway through the step.
    expanded.buffer = 1;
    auto& c = expanded.corners[15][14][0];
    c.edgeFlags[0] = 8; c.edgeFlags[1] = 0;
    c.x[0] = c.x[1] = 0; c.y[0] = 8192; c.y[1] = 0;
    int32_t corner = -1, side = -1;
    Check(SweepCarPair(expanded, 15, 14, cars[15].body, corner, side) == 2048);
    Check(corner == 0 && side == 0);
    SweepCarPairs(expanded, cars.data(), 16);
    Check(expanded.fraction[15][14] == 2048 && expanded.side[15][14] == 0);
    Reject([&] { UpdateCarProximity(legacy, cars.data(), 7); });
    Reject([&] { UpdateCarProximity(expanded, cars.data(), 17); });
    Reject([&] { SweepCarPairs(expanded, cars.data(), -1); });
    Reject([&] { SweepCarPair(expanded, 16, 0, cars[0].body, corner, side); });
    Reject([&] { SweepCarPair(expanded, 0, 15, cars[0].body, corner, side); });
    SectorBoard board{};
    for (int r = 0; r < 4; ++r) board.bestLap[r] = -1;
    for (int i = 0; i < 16; ++i) RecordSector(board, 1, 0, 1000 + i, i);
    Check(board.count[0] == 16 && board.car[0][15] == 15 && board.times[0][15] == 1015);
    Check(gt2::shell::ValidOpponentCount(16) == 5);
    Check(gt2::shell::StepOpponentCount(5, -1) == 15);
    Check(gt2::shell::ValidLapsMultiplier(2) == 2 && gt2::shell::ValidLapsMultiplier(8) == 8 && gt2::shell::ValidLapsMultiplier(3) == 1);
    Check(gt2::shell::StepLapsMultiplier(1, 1) == 2 && gt2::shell::StepLapsMultiplier(8, 1) == 1 && gt2::shell::StepLapsMultiplier(1, -1) == 8);
    Check(gt2::shell::MultipliedLaps(2, 1) == 2 && gt2::shell::MultipliedLaps(2, 2) == 4 && gt2::shell::MultipliedLaps(9, 8) == 72);
    Check(gt2::shell::MultipliedLaps(99, 1) == 99 && gt2::shell::MultipliedLaps(100, 1) == 100);
    Check(gt2::shell::MultipliedLaps(13, 8) == 98); // clamped: 99 and 0 are the race shell's sentinels
    // The PC "CPU Handicap" option gates the AI catch-up of game modes 2 / 4 / 0xC only.
    Check(!gt2::shell::AiCatchUpForMode(2, false) && !gt2::shell::AiCatchUpForMode(4, false) && !gt2::shell::AiCatchUpForMode(0xC, false));
    Check(gt2::shell::AiCatchUpForMode(2, true) && gt2::shell::AiCatchUpForMode(4, true) && gt2::shell::AiCatchUpForMode(0xC, true));
    Check(!gt2::shell::AiCatchUpForMode(0, true)); // the 2 player Battle keeps its Slow Car Boost option
    Check(!gt2::shell::AiCatchUpForMode(1, true) && !gt2::shell::AiCatchUpForMode(6, true)); // no AI catch-up in those modes
    // The "CPU Handicap: OFF" state of the tuning (race_sim.h): zero gains, neutral scale, `chained` still read.
    std::array<uint8_t, 0x1D> block{};
    block[0x16] = 1; block[0x17] = 100; block[0x1A] = 100;
    const gt2::sim::CatchUpTuning off = gt2::sim::CatchUpFromSettings(block, false);
    Check(off.slowGain == 0 && off.fastGain == 0 && off.scale == 0x1000 && off.chained == 1);
    const gt2::sim::CatchUpTuning on = gt2::sim::CatchUpFromSettings(block, true);
    Check(on.slowGain == 0x1000 && on.fastGain == 0x1000 && on.scale == 0x1000); // the block's gains apply when enabled
    for (int count : {6, 8, 12, 16}) {
        gt2::ReplayFile replay;
        replay.raceBlock[0x5A] = uint8_t(count); replay.raceBlock[0xA] = 4;
        replay.catchUpEnabled = false;
        if (count > 6) replay.nativeSettings.assign(64, 100);
        gt2::ReplayStream stream(4096);
        stream.Record(gt2::ReplayFrame{}); stream.End(false);
        replay.stream = stream.Bytes();
        for (int i = 0; i < count; ++i) {
            gt2::ReplayEntry e; e.carId = uint32_t(i + 1); e.slot[0] = uint8_t(i + 1);
            e.slot[0x8D] = uint8_t(count - i - 1); e.slot[0x8E] = i ? kEntryAi : kEntryPlayer1;
            replay.cars.push_back(e);
        }
        const auto bytes = gt2::WriteReplayFile(replay, {});
        const auto parsed = gt2::ParseReplayFile(bytes);
        Check(parsed.cars.size() == size_t(count) && parsed.cars.back().carId == uint32_t(count));
        Check(parsed.nativeSettings == replay.nativeSettings && parsed.cars.front().gridSlot() == count - 1);
        Check(!parsed.catchUpEnabled); // the recorded AI catch-up enable round-trips (replay playback fidelity)
        if (count > 6) {
            const auto payload = gt2::PayloadOfReplay(replay, {}, {});
            auto packed = gt2::PackReplayPayload(payload);
            packed.resize(packed.size() - 16); // through the native trailer into the last car slot
            bool rejected = false;
            try { (void)gt2::UnpackReplayPayload(packed); } catch (const std::runtime_error&) { rejected = true; }
            Check(rejected);
        }
    }
    // Retail and legacy replay payloads carry no native trailer: the AI catch-up reads back as enabled.
    {
        gt2::ReplayFile legacyReplay;
        legacyReplay.raceBlock[0x5A] = 3; legacyReplay.raceBlock[0xA] = 4;
        gt2::ReplayStream legacyStream(256);
        legacyStream.Record(gt2::ReplayFrame{}); legacyStream.End(false);
        legacyReplay.stream = legacyStream.Bytes();
        for (int i = 0; i < 3; ++i) {
            gt2::ReplayEntry e; e.carId = uint32_t(i + 1); e.slot[0x8E] = i ? kEntryAi : kEntryPlayer1;
            legacyReplay.cars.push_back(e);
        }
        auto packed = gt2::PackReplayPayload(gt2::PayloadOfReplay(legacyReplay, {}, {}));
        packed.resize(packed.size() - 12); // drop the native trailer: the pre-extension layout
        Check(gt2::UnpackReplayPayload(packed).catchUpEnabled);
    }
    auto record = std::make_unique<gt2::career::CareerRecord>();
    auto garage = std::make_unique<gt2::career::GarageBlock>();
    gt2::career::PrizeBlock prizes{};
    record->results[0] = 0x20;
    const auto result = gt2::career::ApplyRaceResult(*record, *garage, prizes, 16, 0, 1);
    Check(result.position == 16 && result.prize == 0 && record->results[0] == 0x26 && record->positionSum == 16);
    std::cout << "expanded contact checks passed\n";
}
