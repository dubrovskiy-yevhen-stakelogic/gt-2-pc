#include "online_race.h"
#include "online_controls.h"
#include "platform/xr/vr_input_merge.h"
// The interactive race in the game window (see race_view.h). The frame loop is the former main.cpp race loop.
#include "race_view.h"
#include "native_race.h"
#include "texture_comparison.h"
#include "gt2view/race_road_contact.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <fstream>
#include <iomanip>
#include <limits>
#include <stdexcept>
#include <thread>

#include "frame_interp.h"
#include "ride_pose.h"
#include "desktop_field_pacing.h"
#include "wheel_race_trace.h"
#include "wheel_shift_hint.h"
#include "wheel_feedback.h"
#include "wheel_driving_aids.h"
#include "xr_field_pacing.h"
#include "graphics_options.h"
#include "menu_race_setup.h"
#include "pc_overlay.h"
#include "game/audio/music_player.h"
#include "game/audio/race_audio.h"
#include "game/audio/race_music.h"
#include "game/camera/game_camera.h"
#include "game/career/career_state.h"
#include "game/career/events.h"
#include "game/menu/menu_car.h"
#include "game/pc_features.h"
#include "game/sim/impact_events.h"
#include "game/shell/title_draw.h"
#include "game/shell/title_options.h"
#include "gt2view/machine_test_views.h"
#include "gt2view/race_result_screens.h"
#include "gt2view/race_menu_views.h"
#include "gt2view/race_record_screens.h"
#include "gt2view/race_session_screens.h"
#include "gt2formats/car_model.h"
#include "game_window.h"
#include "gt2formats/course_data.h"
#include "gt2formats/overlay_data.h"
#include "gt2formats/sponsor_boards.h"
#include "gt2formats/xa_audio.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include "gt2view/hud.h"
#include "gt2view/particles.h"
#include "gt2view/scene_assets.h"
#include "gt2view/procedural_cockpit.h"
#include "mod_scene.h"
#include "mods.h"
#include "panel.h"
#include "platform/input/ps1_pad.h"
#include "platform/input/input_diagnostics.h"
#include "settings_screen.h"
#include "title_attract.h"
#include "title_mode.h"
#include "platform/os/keys.h"
#include "platform/os/paths.h"

using namespace gt2;
using namespace gt2view;

namespace gt2game {

namespace {

// The pad block of the race overlay's views (0x80083998's copy: pressed since the last read, auto-repeat pulses) from the
// keyboard / script / the pad's menu keys: arrows = d-pad, Enter = cross, Space = circle, Backspace / Esc = triangle, Delete =
// square, Q / Page Up = L1, W / Page Down = R1, Home = start (held directions repeat after 20 fields, then every 5).
class MenuPadReader {
public:
    gt2::MenuListPad Read(const GameWindow& window) {
        namespace pb = gt2::menu_list_pad;
        static const std::pair<int, uint32_t> kKeys[] = {
            {keys::kUp, pb::kUp}, {keys::kDown, pb::kDown}, {keys::kLeft, pb::kLeft}, {keys::kRight, pb::kRight}, {keys::kReturn, pb::kCross}, {keys::kSpace, pb::kCircle},
            {keys::kBack, pb::kTriangle}, {keys::kEscape, pb::kTriangle}, {keys::kDelete, pb::kSquare}, {'Q', pb::kL1}, {keys::kPageUp, pb::kL1}, {'W', pb::kR1},
            {keys::kPageDown, pb::kR1}, {keys::kHome, pb::kStart}, {keys::kTab, pb::kSelect}};
        gt2::MenuListPad pad;
        for (const auto& [key, bit] : kKeys) {
            if (window.Held(key)) pad.held |= bit;
            if (window.Pressed(key)) pad.pressed |= bit;
        }
        constexpr uint32_t kRepeating = pb::kUp | pb::kDown | pb::kLeft | pb::kRight;
        const uint32_t held = pad.held & kRepeating;
        if (held && held == (previous_ & held)) {
            if (++timer_ >= 20 && (timer_ - 20) % 5 == 0) pad.repeat = held;
        } else {
            timer_ = 0;
        }
        previous_ = pad.held;
        return pad;
    }

private:
    uint32_t previous_ = 0;
    int timer_ = 0;
};

// The car's render matrix (car + 0x81C / + 0x830), shared by the wheel spawns and the impact-point spawns.
SmokePool::CarInput SmokePose(const sim::RaceSim& race, size_t car) {
    SmokePool::CarInput in;
    const sim::CarPose pose = race.Pose(car);
    for (size_t i = 0; i < 3; i++) {
        for (size_t j = 0; j < 3; j++) in.rotation[i][j] = pose.rotation[i][j];
        in.translation[i] = pose.worldPosition[i];
    }
    return in;
}

// The tyre smoke inputs of one car as 0x800133F0 reads them (gt2view/particles.h SmokePool::CarInput): the physics
// render matrix (car + 0x81C / + 0x830), the wheel records (x = -/+ half track of the axle, y = ride reference -
// travel, z = the .cdo wheel entry's third s16 given in `wheelZ`) and the wheels' skid levels (wheel + 0x1C).
SmokePool::CarInput SmokeInput(const sim::RaceSim& race, size_t car, const std::array<int16_t, 4>& wheelZ) {
    SmokePool::CarInput in = SmokePose(race, car);
    const std::array<sim::WheelVisual, 4> wheels = race.Wheels(car);
    const sim::CarBody& body = race.CarAt(car).body;
    for (size_t w = 0; w < 4; w++) {
        const int16_t halfTrack = body.halfTrack[w >> 1];
        in.wheels[w].x = int16_t((w & 1) ? halfTrack : -halfTrack);
        in.wheels[w].y = wheels[w].verticalOffset;
        in.wheels[w].z = wheelZ[w];
        in.wheels[w].skidLevel = body.wheels[w].skidLevel;
    }
    return in;
}

// The wheel mesh area of a race car as its setup 0x80017FA0 generates it (car_mesh.h): per axle the body's wheel radius,
// width (body + 0x3EC) and tyre height, the dish depth of its configuration's wheel word (CarConfig +0x00).
WheelArea WheelAreaOf(const sim::RaceSim& race, size_t car, const RaceData& data, const WheelTemplates& templates, const std::array<int16_t, 4>& dishes) {
    const sim::CarBody& body = race.CarAt(car).body;
    const int16_t dish = WheelDishDepth(car < data.configs.size() ? data.configs[car].word00 : 0, dishes);
    std::array<WheelAxleDims, 2> dims;
    for (size_t axle = 0; axle < 2; axle++) dims[axle] = RaceWheelDims(body.wheelRadius[axle], body.rimRadius[axle], body.tyreHeight[axle], dish);
    return GenerateWheelArea(dims, templates);
}

enum class Phase { kPreRace, kSettings, kRacing, kPaused, kResult };

// The inputs of the race-end display 0x8002B170 (gt2view/race_overlay_screens.h) from the race and the flow.
gt2::raceui::RaceEndState RaceEndOf(const sim::RaceSim& race, const RaceFlow& flow, const RaceOptions& options) {
    gt2::raceui::RaceEndState s;
    const sim::RaceShellState& shell = race.Shell().State();
    s.subMode = flow.raceEndMode;
    s.timer = shell.endTimer;
    s.auxTimer = shell.endTimerAux;
    s.seriesRaces = flow.seriesRaces;
    s.lapCount = int(options.laps);
    s.licenceResult = shell.licenseResult;
    s.licenceTime = shell.licenseTime;
    for (size_t k = 0; k < 4; k++) s.medalTimes[k] = flow.medalTimes[k];
    s.fourthPrizeCounts = flow.fourthPrizeCounts;
    for (size_t k = 0; k < race.CarCount(); k++) { // the race order (0x801C8578)
        const int car = race.RaceOrder()[k];
        if (car < 0 || size_t(car) >= race.CarCount()) continue;
        gt2::raceui::RaceEndRow r;
        r.name = size_t(car) < flow.carNames.size() ? flow.carNames[size_t(car)] : std::string();
        r.player = car == 0;
        r.car = car;
        r.finishTime = race.CarAt(size_t(car)).finishTime;
        r.finished = race.CarAt(size_t(car)).body.finishFlag != 0;
        r.laps = race.CarAt(size_t(car)).body.lap;
        r.racePoints = shell.pointsRace[size_t(car)];
        r.totalPoints = (size_t(car) < flow.seriesPoints.size() ? flow.seriesPoints[size_t(car)] : 0) + r.racePoints;
        s.rows.push_back(r);
    }
    if (flow.seriesRaces > 1) {
        s.standings = s.rows;
        std::sort(s.standings.begin(), s.standings.end(), [](const auto& a, const auto& b) {
            return a.totalPoints != b.totalPoints ? a.totalPoints > b.totalPoints : a.car < b.car;
        });
    }
    return s;
}

} // namespace

RaceViewResult RunRaceView(GameWindow& window, Panels* panels, const DiscImage& disc, const GtfsVolume& vol, RaceData& data, size_t carCount,
                           const RaceOptions& raceOptions, const RaceViewConfig& config, RaceFlow* flow) {
    SceneRenderer& renderer = window.Renderer();
    const std::string& trackName = data.trackName;
#ifdef __ANDROID__
    SelectRaceRefresh(window, trackName.starts_with("gt4_"));
#endif
    OnlineRace* online = config.online;
    auto simulationMode = [&] {
        if (config.sessionReplay) return config.sessionReplay->physics.at(0).mode;
        if(online || config.replay || config.ghostReplay)return sim::SimulationMode::Gt2;
        return RequestedSimulationMode();
    }();
    const size_t localCar = online ? online->LocalCar() : 0;
    if (localCar >= carCount || (online && (flow || config.sessionReplay || config.replay || config.ghostReplay || !config.replayOut.empty())))
        throw std::invalid_argument("invalid online race presentation configuration");
    const std::string carId = data.carIds.empty() ? std::string() : data.carIds[localCar];
    RaceViewResult result;

    // Race music (game/audio/race_music.h, 0x800299D8): the executable's track table; the pre-race intro raises the
    // start hold to its length (the StartRace raise of the shell, RaceShellOptions::introFields), the race track is
    // drawn from the task generator (the original's state is arbitrary here: seeded from the clock) or --music N.
    const std::vector<MusicTrack> musicTracks = ReadMusicTable(LoadExeImage(disc));
    uint32_t musicRandom = uint32_t(std::chrono::steady_clock::now().time_since_epoch().count());
    if (config.deterministic) musicRandom = 0x1234u; // scripted runs: the same intro / track every time
    audio::RaceMusicInputs musicInputs;
    musicInputs.gameMode = data.constants.gameMode;
    musicInputs.demoFlag = data.constants.flag800A951C;
    auto initRaceMusic = [&](sim::RaceShellState* state) {
        audio::RaceMusicBytes m;
        uint16_t holdInitial = 0, hold = raceOptions.countdown ? 1 : 0; // the shell's hold is non-zero exactly with the countdown
        audio::InitRaceMusic(m, musicRandom, musicInputs, musicTracks, holdInitial, hold);
        if (hold > 1) data.shell.introFields = hold;
        if (config.musicTrack >= 0) m.raceTrack = uint8_t(config.musicTrack);
        if (state) {
            state->musicRequestFlag = m.loop;
            state->musicRequest = m.request;
            state->musicRaceTrack = m.raceTrack;
            state->music2F0 = m.next;
            state->music2F1 = m.kind;
        }
        return m;
    };
    if (!online) initRaceMusic(nullptr); // sets the intro's hold before the race is set up

    // The title's race options (settings.txt mirrors the career's option bytes): Chase View (+0xB0) = the physics' view
    // mode (0x801C9990, the chase cameras' lag), Camera Position / View Angle / Course Map below.
    const shell::PcSettings* settings = config.pcSettings;
    const bool haveOptions = settings && settings->haveCareerOptions;
    if (haveOptions && !online) data.constants.viewMode = settings->options.chaseView; // the same byte (career + 0xB0 = 0x801C9990)

    sim::RaceSim offlineRace;
    sim::RaceSim& race = online ? online->Race() : offlineRace;
    if (!online) SetupRace(race, data, carCount, raceOptions);
    if (!online) AttachNativeRace(race,disc,vol,data,simulationMode);
    bool nativeRaceUsed = race.HasExternalDynamics();
    // Replays (gt2formats/replay.h): player 1's input is recorded like the original's (0x80013EF0 -> 0x80013C90 ->
    // 0x800166CC) and the car is driven from the recorded frame; a replay (--replay, or P after the finish) runs the race
    // again from its start with a stream played back (the physics and the AI are deterministic).
    ReplayDriver replayDriver;
    replayDriver.pedalTable = PedalTable(disc);
    std::vector<uint8_t> replayStream = config.replay ? config.replay->stream : std::vector<uint8_t>{}; // what a replay plays
    bool replaying = config.replay != nullptr || config.ghostReplay || config.sessionReplay;
    std::vector<PhysicsChange> physics{{0, simulationMode}}, playback;
    size_t nextChange = 1;
    if (config.sessionReplay) {
        replayStream = config.sessionReplay->stream;
        playback = config.sessionReplay->physics;
    } else if (replaying) playback = physics;
    auto startInput = [&] {
        if (online) return; // networking owns input and rollback; no legacy recorder callbacks
        if (config.ghostReplay) { // the sim reads the ring (RaceSim::Step, pad slot 2 with 0x800A951C)
            replayDriver.mode = ReplayDriver::Mode::kOff;
            replayDriver.Attach(race);
            return;
        }
        if (replaying) replayDriver.StartPlayback(replayStream, data.constants.gameMode);
        else replayDriver.StartRecording(data.constants.gameMode);
        replayDriver.Attach(race);
    };
    startInput();
    auto replayOver = [&] { return replayDriver.ended || (config.ghostReplay && race.HasGhost() && race.Ghost().replayEnded); }; // 0x800A8D68
    bool replayWritten = false;
    // Player 1's controller as the race overlay reads it (platform/input/ps1_pad.h): the pad object 0x800A9528, polled every
    // field (0x8007FC30 with the race's handlers), its logical pad built every race frame (0x80014BB4 from BeginFrame) through
    // the key tables of the pad block, the motors fed after every step (the tail of 0x800133F0). The keyboard is merged at
    // the logical level (below). The buffer is larger than the object: the original writes a function above 8 that takes an
    // axis past it (ps1_pad.h BuildRaceLogical).
    namespace padobj = input::pad_object;
    const input::PadTables padTables = input::PadTables::Load(LoadExeImage(disc));
    std::vector<uint8_t> padBlock = config.padBlock;
    if (padBlock.size() != input::pad_block::kSize) { // the new game's pad block (0x800104A0: EXE tables, pad configuration)
        const career::CareerState fresh = career::NewCareer(career::ReadNewGameDefaults(disc));
        const uint8_t* b = reinterpret_cast<const uint8_t*>(&fresh) + 0x0A;
        padBlock.assign(b, b + input::pad_block::kSize);
    }
    std::array<uint8_t, 0x200> padObject{};
    input::InitTracker(padObject.data() + padobj::kTracker, padTables);
    std::array<uint8_t, 0x200> padScratch{}; // the logical pad of fields without a race frame (discarded)
    auto keyTablesFor = [&](const input::Ps1PadFrame& f) { // ours: the triggers profile for pads with analogue triggers
        std::array<uint8_t, 4 * input::pad_block::kTableSize> t{};
        std::copy(padBlock.begin(), padBlock.begin() + std::ptrdiff_t(t.size()), t.begin());
        if (config.triggerPedals && f.pressure) {
            const std::array<uint8_t, 11> analog = input::TriggerPedalTable(t.data() + input::pad_block::kTableSize);
            std::copy(analog.begin(), analog.end(), t.begin() + input::pad_block::kTableSize);
        }
        return t;
    };
    uint8_t padTypeLogged = 0xFF;
    // 0x801D5867 of a licence test: its licence, 0 S .. 5 B (ovl4 0x80010078 writes 0x80010000(test name) there); the HUD
    // (0x8002E63C) draws the course map in game mode 3 only when it is 0.
    int licenceIndex = 0;
    if (raceOptions.license) {
        try {
            licenceIndex = career::LicenceOfTest(career::EventMenuData::Load(LoadOverlayImage(disc, 4)), raceOptions.license->name);
        } catch (const std::exception& e) {
            std::printf("hud: licence of %s unknown (%s)\n", raceOptions.license->name.c_str(), e.what());
        }
    }
    auto writeReplay = [&] { // --replay-out: the recorded race in the .gmr layout
        if (nativeRaceUsed || config.replayOut.empty() || replaying || replayWritten || replayDriver.stream.Frames() == 0) return;
        ReplayStream s = replayDriver.stream;
        s.End(false); // 0x800167D0: the last run flushed
        const ReplayFile file = BuildReplayFile(vol, data, race.CarCount(), raceOptions, s);
        // the original's replay file format (.gmr) or a memory card image (.mcd: the title's Replay Theater lists it)
        if (WriteReplayOut(config.replayOut, file, data.params.empty() ? nullptr : &data.params[0], disc)) {
            std::printf("replay: %d frames (%u bytes coded)\n", s.Frames(), unsigned(s.Used()));
            replayWritten = true;
        }
    };
    ShellLog shellLog;
    shellLog.license = raceOptions.license;
    if (!online) shellLog.Attach(race);
    // Visual damage (gt2view/visual_damage.h): offline races feed the impacts of every step directly and
    // clear the repaired car through ShellLog's repaired hook; online races consume the session's
    // confirmed events (EventKind::Impact / Repair) below and clear everything on an authority restore.
    // Visual damage is read once per race from Graphics and performance.
    const bool visualDamageEnabled = pc::visualDamage;
    const bool breakLamps = visualDamageEnabled && pc::lampDamage;
    std::vector<gt2::VisualDamage> damage(race.CarCount());
    std::vector<bool> damagePushed(race.CarCount(), false); // the car's dents were on its slot at the last frame
    std::vector<int> ghostSlots(race.CarCount(), -1); // the alias slot the ghost look last used (-1 = none)
    if (visualDamageEnabled && !online) shellLog.visualDamage = &damage;
    bool standingsPrinted = false;
    std::printf("race: %s, %zu car(s), %u lap(s), hold %u fields, player heading %d, chunk %d\n", trackName.c_str(), race.CarCount(), raceOptions.laps, race.HoldFrames(),
                race.Telemetry(localCar).heading, race.CarAt(localCar).body.chunkIndex);

    renderer.clearColor[0] = 0.45f; renderer.clearColor[1] = 0.58f; renderer.clearColor[2] = 0.78f;
    SceneAssets assets(renderer, vol, true, visualDamageEnabled);
    assets.SetOriginalOpponentModels(data.originalCatalogueOpponents);
    // Post-race previews share the race allocation; a separate slot zero would
    // overwrite geometry/textures still needed when restarting this race.
    struct PanelAssetsScope {
        Panels* panels;
        ~PanelAssetsScope() { if (panels) panels->SetCarAssets(nullptr); }
    } panelAssetsScope{panels};
    if (panels) panels->SetCarAssets(&assets);
    assets.SetGt4Enabled(OverlayGt4ModelSet());
    ProceduralCockpit cockpit(renderer);
    // Sponsor boards (sponsor_boards.h, 0x800275E8): the original seeds its generator with the VSync counter at the
    // race load; a screenshot / scripted run uses a fixed seed (the attract race's, 0x14D57) so that it is reproducible.
    SponsorTable sponsorTable; // outlives the uploads: they refer to its logo images
    std::vector<SponsorUpload> sponsors;
    try {
        const uint32_t seed = config.sponsorSeedGiven ? config.sponsorSeed : (!config.shotPath.empty() || config.deterministic) ? 0x14D57u : uint32_t(gt2::os::TickCountMs() / 17u);
        const CourseInfoTable info = ParseCourseInfo(vol.Read(".crsinfo"));
        uint16_t flags = data.courseIndex >= 0 ? info.entries[size_t(data.courseIndex)].flags : uint16_t(0x40);
        if (data.modCourse) flags = data.modCourse->info.hasEntry ? data.modCourse->info.flags : uint16_t(0x40); // a mod course's own flags (mods.h)
        sponsorTable = ParseSponsorTable(vol.Read(".crstims.tsd"));
        sponsors = PlaceSponsorBoards(sponsorTable, LoadSponsorSlots(LoadOverlayImage(disc, kRaceOverlayIndex)), config.sponsorCategory, seed, flags);
        std::printf("sponsor boards: category %s, seed 0x%X, %zu slots\n", config.sponsorCategory.c_str(), seed, sponsors.size());
    } catch (const std::exception& e) {
        std::printf("sponsor boards: none (%s)\n", e.what());
        sponsors.clear();
    }
    if (data.modCourse) { // a mod course: its texture pack, backdrop and flags (mod_scene.h)
        const SceneAssets::TrackSources sources = ModTrackSources(*data.modCourse);
        assets.UseTrack(trackName, data.track, -1, &sponsors, &sources);
    } else {
        assets.UseTrack(trackName, data.track, -1, &sponsors);
    }
    PreloadModOpponents(assets, data); // --ai-cars mod cars with glTF bodies: loaded under their race ids first (mod_scene.h)
    int carSlot;
    if (data.modCar && data.mod.externalMesh) { // a mod body: the glTF through the renderer's external texture path
        SceneAssets::ExternalCar external;
        external.mesh = data.mod.mesh.get();
        external.scale = float(data.mod.meshScale);
        external.reflection = int(data.mod.meshReflection); // the reflection pass of the glTF body (car_json.md "Reflections")
        for (size_t k = 0; k < 3; k++) { external.wheelFront[k] = float(data.mod.wheelFront[k]); external.wheelRear[k] = float(data.mod.wheelRear[k]); }
        for (size_t k = 0; k < 2; k++) { external.wheelRadius[k] = float(data.mod.wheelRadius[k]); external.wheelWidth[k] = float(data.mod.wheelWidth[k]); }
        carSlot = assets.UseExternalCar(carId, external);
    } else {
        carSlot = -1;
    }
    { // the body models with the wheels of the race's car setup (loaded here so that later look-ups find them)
        WheelTemplates wheelTemplates = GeneratedWheelTemplates();
        std::array<int16_t, 4> dishes = kWheelDishDepths;
        try {
            const GuestImage exe = LoadExeImage(disc);
            wheelTemplates = LoadWheelTemplates(exe);
            dishes = LoadWheelDishDepths(exe);
        } catch (const std::exception& e) {
            std::printf("wheels: the executable's templates are not available (%s), generated ones used\n", e.what());
        }
        for (size_t i = 0; i < race.CarCount() && i < data.carIds.size(); i++) {
            const WheelArea area = WheelAreaOf(race, i, data, wheelTemplates, dishes);
            const auto& body=race.CarAt(i).body;
            SceneAssets::RaceWheelGeometry geometry;
            for(size_t axle=0;axle<2;++axle) {geometry.radius[axle]=body.wheelRadius[axle]/4096.f;geometry.rideHeight[axle]=body.rideHeight[axle]/4096.f;}
            if (i == localCar && carSlot < 0) carSlot = assets.UseCar(data.modCar ? data.mod.modelId : carId, std::string(), &area, &geometry);
            else if (const ResolvedCar* m = OpponentMod(data, i); m && !m->externalMesh) assets.UseCar(m->modelId, "race:"+std::to_string(i)+":"+data.carIds[i], &area, &geometry); // a mod AI car on a disc body: under its id
            else if (i != localCar) assets.UseCar(data.carIds[i], "race:"+std::to_string(i)+":"+data.carIds[i], &area, &geometry);
        }
        if (carSlot < 0 && !(data.modCar && data.mod.externalMesh)) carSlot = assets.UseCar(data.modCar ? data.mod.modelId : carId);
        // Fitted wheels (the race load ovl0 0x80028F5C, every car: CarConfig +0x00 -> 0x800615E8 loads the carwheel/ TIM,
        // its CLUT over the chosen paint's CLUT 0 = the rims' CLUT, 0x800678E8(buffer, slot, 0) its 48 x 48 image over the
        // car texture's top-left texels; game/menu/menu_car.h MenuWheelFile / LoadMenuWheelTexture).
        try {
            const menu::MenuWheelFiles wheelFiles = menu::LoadMenuWheelFiles(vol, LoadExeImage(disc));
            for (size_t i = 0; i < race.CarCount() && i < data.carIds.size() && i < data.configs.size(); i++) {
                if ((i == 0 && data.modCar) || OpponentMod(data, i)) continue; // a mod's own wheels
                const int file = menu::MenuWheelFile(wheelFiles, data.configs[i].word00);
                if (file < 0) continue;
                const int slot = i == localCar ? carSlot : assets.UseCar(data.carIds[i],"race:"+std::to_string(i)+":"+data.carIds[i]);
                if (slot < 0) continue;
                const menu::MenuWheelTexture wheel = menu::LoadMenuWheelTexture(vol, wheelFiles.paths[size_t(file)]);
                assets.SetCarWheelTexture(slot, wheel.image, wheel.words, wheel.rows, wheel.clut);
                std::printf("wheels: car %zu (%s) fitted with %s\n", i, data.carIds[i].c_str(), wheelFiles.paths[size_t(file)].c_str());
            }
        } catch (const std::exception& e) {
            std::printf("wheels: fitted wheels not loaded (%s)\n", e.what());
        }
    }
    if (carSlot < 0) throw std::runtime_error("no free car slot in the scene");
    // A mod course's objects (external glTF meshes, mod_scene.h): in the scene slots left after the cars.
    const std::vector<CourseObjectDraw> courseObjects = data.modCourse ? LoadCourseObjects(assets, *data.modCourse) : std::vector<CourseObjectDraw>{};
    // Tyre smoke (gt2view/particles.h): the original's sprite pool, updated before and fed after every step. The
    // wheel records' z comes from each car's .cdo (a mod mesh: its wheel centres).
    bool particles = config.particles;
    SmokePool smoke;
    ImpactDebris debris;
    std::vector<std::array<int16_t, 4>> smokeWheelZ(race.CarCount(), std::array<int16_t, 4>{});
    if (particles) {
        try {
            smoke.LoadFadeScale(LoadOverlayImage(disc, kRaceOverlayIndex));
            for (size_t i = 0; i < race.CarCount() && i < data.carIds.size(); i++) {
                if (i == 0 && data.modCar && data.mod.externalMesh) {
                    for (size_t w = 0; w < 4; w++) smokeWheelZ[i][w] = int16_t(std::lround((w < 2 ? data.mod.wheelFront[2] : data.mod.wheelRear[2]) * 4096.0));
                    continue;
                }
                if (const ResolvedCar* m = OpponentMod(data, i); m && m->externalMesh) {
                    for (size_t w = 0; w < 4; w++) smokeWheelZ[i][w] = int16_t(std::lround((w < 2 ? m->wheelFront[2] : m->wheelRear[2]) * 4096.0));
                    continue;
                }
                const int slot = i == localCar ? carSlot : assets.UseCar(data.carIds[i],"race:"+std::to_string(i)+":"+data.carIds[i]);
                if (slot >= 0)
                    for (size_t w = 0; w < 4; w++) smokeWheelZ[i][w] = assets.SlotModel(slot).wheels[w].x;
            }
        } catch (const std::exception& e) {
            std::printf("tyre smoke: disabled (%s)\n", e.what());
            particles = false;
        }
    }
    // HUD (gt2view/hud.h): the original's race font, gauge sheet and dial faces, fed from the simulation below.
    std::unique_ptr<Hud> hud;
    if (config.hud) {
        try {
            hud = std::make_unique<Hud>(renderer, vol, LoadExeImage(disc), LoadOverlayImage(disc, kRaceOverlayIndex));
            if(data.modCourse && data.modCourse->courseMap.empty()) {
                std::vector<std::array<float,3>> line;
                for(const auto& ch:data.track.chunks)line.push_back({ch.origin[0]/65536.0f,ch.origin[1]/65536.0f,ch.origin[2]/65536.0f});
                hud->UseCustomCourse(line);
            } else hud->UseCourse(data.modCourse ? data.modCourse->courseMap : trackName);
        } catch (const std::exception& e) {
            std::printf("hud: disabled (%s)\n", e.what());
        }
    }
    if (panels) panels->Upload();

    // Sound (game/audio): the cars' engine banks from the VOL, the effect bank, the ported per-frame logic on the
    // simulation's bodies, the native mixer on the default device. Optional: --no-sound, --shot, or no device.
    std::unique_ptr<audio::MusicPlayer> musicPlayer; // declared first: the mixer (in raceAudio) pulls from it until destroyed
    std::unique_ptr<audio::RaceAudio> raceAudio;
    if (config.sound && config.shotPath.empty()) {
        try {
            std::vector<audio::CarSoundSetup> setups(data.sound.begin(), data.sound.begin() + std::ptrdiff_t(carCount));
            for (size_t i = 0; i < setups.size(); i++) setups[i].controlClass = (i == localCar && !raceOptions.aiPlayer) ? 2 : 0;
            raceAudio = std::make_unique<audio::RaceAudio>();
            raceAudio->Load(vol, LoadExeImage(disc), LoadOverlayImage(disc, kRaceOverlayIndex), setups, data.carIds);
            std::string error;
            if (!config.recordAudio.empty() && !raceAudio->RecordTo(config.recordAudio)) throw std::runtime_error("cannot write " + config.recordAudio);
            if (!raceAudio->OpenDevice(error)) { std::printf("sound: no output device (%s); running silently\n", error.c_str()); raceAudio.reset(); }
            else std::printf("sound: engine set %05u (exhaust %c%u), %zu car(s)\n", data.sound[localCar].soundId, data.sound[localCar].exhaustByte >= 4 ? 't' : 'n',
                             unsigned(data.sound[localCar].exhaustByte & 3), setups.size());
        } catch (const std::exception& e) {
            std::printf("sound: disabled (%s)\n", e.what());
            raceAudio.reset();
        }
    }
    const shell::PcSettings* pc = config.pcSettings;
    if (raceAudio && !config.reverb) raceAudio->SetReverbEnabled(false);
    if (raceAudio && pc && pc->haveCareerOptions) raceAudio->SetMasterVolume(pc->options.sfxVolume); // options +0xB4 (title)
    // The race music: XA streamed from MUSIC.DAT into the mixer's CD input (game/audio/music_player.h).
    if (raceAudio && config.music) {
        try {
            musicPlayer = std::make_unique<audio::MusicPlayer>();
            musicPlayer->Open(config.discPath, LoadExeImage(disc));
            musicPlayer->SetVolume(pc && pc->haveCareerOptions ? pc->options.musicVolume : uint8_t(0xF0)); // 0x801C9993 (0xF0 = new game)
            raceAudio->AttachMusic(musicPlayer.get());
            std::printf("music: MUSIC.DAT at LBA %u, %zu tracks\n", musicPlayer->MusicLba(), musicPlayer->TrackCount());
        } catch (const std::exception& e) {
            std::printf("music: disabled (%s)\n", e.what());
            musicPlayer.reset();
        }
    }
    audio::RaceMusicBytes raceMusic = initRaceMusic(online ? nullptr : &race.Shell().State());
    std::printf("music: intro %d, race track %u, hold %u fields\n", int(int8_t(raceMusic.request)), unsigned(raceMusic.raceTrack), race.HoldFrames());
    // 0x80029B60 once per race frame: the shell's request bytes -> the stream driver.
    auto stepMusic = [&] {
        if (online) { audio::UpdateRaceMusic(raceMusic, musicPlayer.get()); return; }
        sim::RaceShellState& s = race.Shell().State();
        raceMusic.loop = s.musicRequestFlag;
        raceMusic.request = s.musicRequest;
        raceMusic.raceTrack = s.musicRaceTrack;
        raceMusic.next = s.music2F0;
        raceMusic.kind = s.music2F1;
        const uint8_t before = raceMusic.playing;
        audio::UpdateRaceMusic(raceMusic, musicPlayer.get());
        if (raceMusic.playing != before)
            std::printf("music: %s %d%s\n", int8_t(raceMusic.playing) < 0 ? "stop" : "play", int(int8_t(raceMusic.playing)), raceMusic.loop ? " (loop)" : "");
        s.musicRequestFlag = raceMusic.loop;
        s.musicRequest = raceMusic.request;
        s.music2F0 = raceMusic.next;
    };
    shellLog.audio = raceAudio.get();
    audio::Listener listener;
    Vec3 listenerEye{0, 0, 0};
    bool listenerValid = false;
    int stepsSinceListener = 0;
    std::vector<sim::PadRecord> pads(race.CarCount());
    int steps = 0;
    WheelRaceTrace wheelTrace;
    WheelShiftHint wheelShiftHint;
    WheelDrivingAids wheelDrivingAids;
    int shiftRequest = 0;
    int cameraMode = 0; // --old-camera only

    // The race camera (game/camera): the original's camera object, updated after every physics step like 0x800100F4.
    // Options: the title's Camera Position / View Angle (--camera / --view-angle override), the overlay's tables, the
    // course's trackside cameras (used when the shell's demo flag is set: --attract), the cars' LOD 0 shapes.
    const camera::CameraConstants cameraConstants = camera::LoadCameraConstants(LoadOverlayImage(disc, kRaceOverlayIndex));
    std::vector<uint8_t> cameraTro; // the course's trackside cameras (a mod course: its own list, mod_scene.h)
    camera::ReplayCameraData replayCameras;
    if (data.modCourse) replayCameras = ModReplayCameras(*data.modCourse, cameraTro);
    else {
        cameraTro = vol.Read("crsobj/" + trackName + ".tro");
        replayCameras = camera::ReplayCamerasOfTro(cameraTro);
    }
    camera::GameCamera raceCamera;
    int selectedView = 0;
    {
        std::vector<camera::CarShape> shapes;
        for (size_t i = 0; i < race.CarCount(); i++) {
            const ResolvedCar* opponent = OpponentMod(data, i);
            const bool externalMesh = (i == 0 && data.modCar && data.mod.externalMesh) || (opponent && opponent->externalMesh); // no .cdo: the default shape
            const std::string id = i == 0 && data.modCar ? data.mod.modelId : opponent ? opponent->modelId : i < data.carIds.size() ? data.carIds[i] : std::string();
            shapes.push_back(externalMesh || id.empty() ? camera::CarShape{} : camera::CarShapeOf(ParseCarModel(vol.Read("carobj/" + id + ".cdo"))));
        }
        camera::GameCamera::Options o;
        o.player = uint8_t(localCar);
        o.seatedStart = window.StereoAvailable() && !config.oldCamera;
        if (haveOptions) {
            o.cameraPosition = settings->options.cameraPosition;
            o.viewAngle = settings->options.viewAngle;
            o.replayInfo = settings->options.replayInfo;
        }
        selectedView = OverlayRaceView() >= 0 ? OverlayRaceView() : ViewOfCameraPosition(o.cameraPosition);
        if (config.cameraPosition >= 0) selectedView = config.cameraPosition;
        if (selectedView < 0 || selectedView > 4) selectedView = 0;
        o.cameraPosition = ObjectPositionOfView(selectedView, config.oldCamera);
        if (config.viewAngle >= 0) o.viewAngle = uint8_t(config.viewAngle);
        if (o.viewAngle > 2) o.viewAngle = 1;
        o.gameMode = online ? 2 : data.constants.gameMode;
        o.replay = uint8_t(data.constants.flag800A951C != 0 || replaying ? 1 : 0); // the attract race / a replay: the trackside cameras
        raceCamera.Setup(cameraConstants, data.track, replayCameras, std::move(shapes), o);
        raceCamera.SetPosition(ObjectPositionOfView(selectedView, config.oldCamera));
        raceCamera.Start(race);
        std::printf("camera: position %u, view angle %u (H %d)%s\n", unsigned(o.cameraPosition), unsigned(o.viewAngle), int(raceCamera.Camera().H),
                    o.replay ? ", trackside replay cameras" : "");
    }
    std::printf("camera: selected view %d (0 cockpit, 1 hood, 2 chase near, 3 chase far, 4 hidden car)\n", selectedView);
    bool cameraPressed = false; // C since the last step: the camera button (logical 0x100, 0x800 in a replay)
    uint32_t replayButtons = 0; // O / I since the last step: the replay controls 0x400 / 0x200 (camera + 0x6C)
    bool replayEndLogged = false;

    // A fresh race on the grid (the standalone Backspace, the flow's Start / retry): 0x800299D8 again (+0x2EC = 0xFF
    // restarts the intro), the smoke pool cleared like 0x8001681C at the race load.
    // The graphics settings (graphics_options.h; presentation only). Display frame rate: every display refresh draws a state
    // between the last two 30 Hz steps (frame_interp.h); the steps themselves are unchanged. Scripted / shot / --fast runs
    // keep the original's frame-locked presentation (their frames must be reproducible), unless --interp-alpha asks for a
    // fixed in-between state.
    bool headlights = false;
    bool lightsHeld = false;
    shell::GraphicsSettings graphics = CurrentGraphics();
    renderer.SetOptions(RenderOptionsOf(graphics));
    const bool deterministicRun = config.deterministic || !config.shotPath.empty();
    auto warpPacing = [&]() { return window.XrPaced() && (OverlayRefreshRate()==36 || OverlayRefreshRate()==45); };
    bool highRate = (warpPacing() || graphics.frameRate == shell::GraphicsSettings::kFrameRateDisplay) && !deterministicRun && window.Pacing();
    bool interpolating = highRate || config.interpAlpha >= 0;
    std::printf("graphics: %s; presentation %s%s\n", DescribeGraphics(graphics).c_str(),
                highRate ? "at the display rate, interpolated" : "frame-locked to the fields (original)",
                config.interpAlpha >= 0 ? " (fixed in-between state --interp-alpha)" : "");
    RenderSnapshot previous; // the render state before the last step (the interpolation's start)
    RidePose ride;
    auto displayedPose = [&](size_t i) {
        return i == localCar ? ride.Body(race.Pose(i)) : race.Pose(i);
    };
    auto displayedGround = [&](size_t i) {
        return i == localCar ? ride.Ground(race.VisualPose(i)) : race.VisualPose(i);
    };
    FrameLog frameLog(config.frameLog);

    uint8_t ghostToggle = 1; // 0x800AF232 (game mode 6): 1 at the race start 0x8001584C, Select flips it (0x80015B64)
    // The event menu's Test Run (RaceFlow): the race block as 0x80017098 leaves it (1 car, 100 laps, countdown 0, sub-mode 1);
    // "Start Race" puts the event's back (0x8001710C). The race set up by resetRace.
    size_t activeCars = carCount;
    RaceOptions activeOptions = raceOptions;
    const uint8_t eventGameMode = data.constants.gameMode;
    const gt2::sim::TyreWearConstants eventTyreWear = data.constants.wear;
    const int eventTyreWearScale = data.tyreWearScale;
    bool testRun = false;
    std::optional<std::chrono::steady_clock::time_point> resultsStarted;
    // The TRANSMISSION bar's choice for the menus' races (race slot 0 + 0x8F; unset = RaceOptions::manual).
    std::optional<bool> manualChoice;
    if (flow && flow->transmission && panels && (flow->licenceMenu || flow->eventMenu || flow->machineTest)) manualChoice = false; // no bar yet: slot 0 + 0x8F = 0 as the menus built it (ovl4 0x80011000 / 0x80010078); every bar choice sets it
    auto selectRace = [&](bool test) {
        testRun = test;
        activeCars = test ? kTestRunSetup.cars : carCount;
        activeOptions = raceOptions;
        if (manualChoice) activeOptions.manual = *manualChoice;
        if (manualChoice && !data.transmissions.empty()) data.transmissions[0] = uint8_t(*manualChoice ? 1 : 0);
        if (test) {
            activeOptions.laps = kTestRunSetup.laps;
            activeOptions.countdown = kTestRunSetup.countdown;
        }
        data.constants.gameMode = test ? kTestRunSetup.gameMode : eventGameMode;
        // A Test Run keeps the game's rules: wear the PC option injected does not apply (an endurance event's own
        // wear does); "Start Race" restores the event's wear like its game mode above.
        data.constants.wear = test ? gt2::sim::WearForTestRun(eventTyreWear, eventTyreWearScale) : eventTyreWear;
        data.tyreWearScale = test ? 0 : eventTyreWearScale;
    };
    gt2::vr::BrakeReverse vrBrakeReverse;
    uint32_t vrControlsHeld = 0;
    auto resetRace = [&] {
        resultsStarted.reset();
        vrBrakeReverse.Reset(); vrControlsHeld = 0;
        previous.valid = false;
        ride.Reset();
        ghostToggle = 1;
        SetupRace(race, data, activeCars, activeOptions);
        if (!replaying) physics.assign(1, PhysicsChange{0, simulationMode});
        nextChange = 1;
        AttachNativeRace(race, disc, vol, data, replaying ? playback.at(0).mode : simulationMode);
        nativeRaceUsed = race.HasExternalDynamics();
        startInput();
        raceCamera.SetReplay(replaying || data.constants.flag800A951C != 0);
        raceCamera.SetPosition(ObjectPositionOfView(selectedView, config.oldCamera));
        raceCamera.Start(race);
        shellLog.Attach(race);
        if (flow && flow->licence && musicPlayer) musicPlayer->ResetForRetry();
        raceMusic = initRaceMusic(&race.Shell().State());
        smoke.Reset();
        debris.Reset();
        standingsPrinted = false;
        steps = 0;
        wheelShiftHint.Reset();
        wheelDrivingAids.Reset();
        pads.assign(race.CarCount(), sim::PadRecord{});
    };

    // The flow's state.
    camera::RaceCamera frozenCam{};
    bool frozen = false;
    Phase phase = flow ? Phase::kPreRace : Phase::kRacing;
    int menuSelected = 0; // the pre-race menu's selection (startItem below)
    bool racedOnce = false;
    bool exitAfterFinish = false;
    gt2::raceui::PauseMenu pauseMenu; // 0x800A94C0 / 0x800A94C1
    std::vector<std::string> resultLines;
    // The race overlay's menus (RaceFlow: licenceMenu / eventMenu with the panels): every row of the original's list.
    const bool overlayMenus = panels && flow && (flow->licenceMenu || flow->eventMenu || flow->machineTest);
    // The last race of this visit (M+0x240 "a replay exists"): its stream (ended), results record and whether it was a Test Run.
    std::vector<uint8_t> lastStream;
    std::vector<PhysicsChange> lastPhysics;
    bool lastNative = false;
    sim::PlayerResults lastResults{};
    bool lastTestRun = false;
    bool menuCar = false;       // M+0x241: the event menu draws the car
    // What follows the replay state (12 -> 13 -> 6): the menu, the licence result then the menu, or the end of the view.
    enum class AfterReplay { kNone, kMenu, kLicenceResult, kLeave };
    AfterReplay afterReplay = AfterReplay::kNone;
    std::optional<RaceViewResult> pendingLicence; // the licence run's result, applied after its replay (0x8004E104)
    // The race overlay's menus as the original's views (gt2view/race_menu_views.h: their objects' open / close animations) in its
    // view manager (screens::SessionViewStack: the menu, the leave views 0x8005B428 / 0x8005B44C / 0x8005AE30 of 20 fields, the
    // slide transitions); SAVE REPLAY borrows the menu for its own transitions (RaceFlow::lentMenu).
    std::unique_ptr<gt2::screens::LicenceMenuView> licenceView;
    std::unique_ptr<gt2::screens::EventMenuView> eventView;
    std::unique_ptr<gt2::screens::MachineTestMenuView> machineView; // the machine test's menu (RaceFlow::machineTest)
    gt2::screens::PostRaceView* menuView = nullptr;
    // The licence BONUS (0x8005B4B8) pushed over the licence menu after a licence / its all-gold car was won.
    gt2::screens::LicenceBonusView* licenceBonusView = nullptr;
    gt2::screens::SessionViewStack menuStack;
    int pendingCode = 0; // the menu's code (M + 0x7C) while its leave view runs
    MenuPadReader menuPad;
    // The licence menu's selector starts on the race's test at every setup (0x8004ED00: block + 0x4B8 = race block + 0xC).
    const int raceTest = flow && flow->licenceMenu ? flow->licenceMenu->test : 0;
    bool lastManual = raceOptions.manual; // the transmission of the last race (its replay and Save Replay)
    auto menuAssets = [&]() -> const gt2::RaceMenuAssets& { return panels->MenuAssets(flow->licenceMenu ? Panels::Screen::kLicence : Panels::Screen::kSettings); };
    // 0x8004ED00 / 0x80057EAC(again): the menu's setup; a first one (again false) also starts the view manager's task anew.
    auto setupMenu = [&](bool again) {
        if (!overlayMenus) return;
        const bool replay = !lastStream.empty(); // M + 0x240
        if (flow->licenceMenu) {
            if (!licenceView) licenceView = std::make_unique<gt2::screens::LicenceMenuView>(menuAssets());
            if (flow->licenceMenuOfTest) flow->licenceMenu = flow->licenceMenuOfTest(raceTest); // 0x8004CCF8 of race block + 0xC
            licenceView->lastTransmission = flow->transmission ? *flow->transmission : 0;
            licenceView->rowEnabled[gt2::screens::kLicenceRecords] = bool(flow->records);
            licenceView->rowEnabled[gt2::screens::kLicenceDemo] = flow->demonstration;
            licenceView->Setup(*flow->licenceMenu, replay, again);
            menuView = licenceView.get();
        } else if (flow->machineTest) { // 0x800587BC(again)
            if (!machineView) machineView = std::make_unique<gt2::screens::MachineTestMenuView>(menuAssets());
            machineView->lastTransmission = flow->transmission ? *flow->transmission : 0;
            machineView->noTransmission = !flow->transmission || !flow->transmissionDialog;
            machineView->Setup(flow->machineTest, replay, menuCar && flow->menuCarId != 0, again);
            machineView->rowEnabled[gt2::screens::kMtSettings] = flow->settings != nullptr;
            machineView->rowEnabled[gt2::screens::kMtRecords] = bool(flow->recordsView);
            menuView = machineView.get();
        } else {
            if (!eventView) eventView = std::make_unique<gt2::screens::EventMenuView>(menuAssets());
            eventView->lastTransmission = flow->transmission ? *flow->transmission : 0;
            eventView->noTransmission = !flow->transmission || !flow->transmissionDialog;
            eventView->Setup(*flow->eventMenu, replay, menuCar && flow->menuCarId != 0, again);
            eventView->rowEnabled[gt2::screens::kEventSettings] = flow->settings != nullptr;
            menuView = eventView.get();
        }
        menuStack.Start(std::make_unique<gt2::screens::BorrowedView>(*menuView), false);
    };
    setupMenu(false);
    auto preRaceItems = [&]() { // in the order of the original's menu rows (Settings ... above Start Race)
        std::vector<std::string> items; // (our panel; the race overlay's menus are views)
        if (flow && flow->settings) items.push_back("Machine Settings");
        items.push_back(racedOnce && flow && flow->licence ? "Retry" : "Start");
        if (flow && flow->records) items.push_back("Records"); // the licence menu's row below Start
        items.push_back("Exit");
        return items;
    };
    auto itemIndex = [&](const std::string& name) {
        const std::vector<std::string> items = preRaceItems();
        for (size_t i = 0; i < items.size(); i++)
            if (items[i] == name) return int(i);
        return 0;
    };
    auto startItem = [&] { return itemIndex("Start"); }; // our panel opens on Start
    menuSelected = flow ? startItem() : 0;
    // The race just ended (the finish's X wait, or the pause's Exit): its stream is the replay (M+0x240 = 1, 0x80017964).
    auto keepRace = [&] {
        ReplayStream recorded = replayDriver.stream;
        recorded.End(false); // 0x800167D0: the last run flushed
        writeReplay();
        lastStream = recorded.Bytes();
        lastPhysics = physics;
        lastNative = nativeRaceUsed;
        lastResults = race.Shell().State().results[0];
        lastTestRun = testRun;
        lastManual = activeOptions.manual;
    };
    auto playLast = [&](AfterReplay after) { // state 11 -> 12: the last race again from its stream
        selectRace(lastTestRun);
        activeOptions.manual = lastManual; // race slot 0 + 0x8F of that race
        if (!data.transmissions.empty() && manualChoice) data.transmissions[0] = uint8_t(lastManual ? 1 : 0);
        replayStream = lastStream;
        playback = lastPhysics;
        replaying = true;
        replayEndLogged = false;
        afterReplay = after;
        resetRace();
        phase = Phase::kRacing;
        std::printf("replay: %d frames\n", ReplayStream::FromBytes(lastStream).Frames());
    };
    // 0x80017A28 -> the menu again (0x80057EAC / the licence menu's setup): the replay rows by M+0x240, the car by M+0x241
    auto backToPreRaceMenu = [&] {
        phase = Phase::kPreRace;
        menuSelected = startItem();
        menuCar = flow->eventMenu.has_value() || flow->machineTest != 0;
        setupMenu(false);
        if (flow->licenceBonus && flow->licenceMenu && licenceView) { // 0x8004E104 -> the BONUS view 0x8005B4B8 over the menu
            auto v = std::make_unique<gt2::screens::LicenceBonusView>(menuAssets());
            gt2::screens::LicenceBonusInput in;
            in.licence = flow->licenceBonus->licence;
            in.licenceWon = flow->licenceBonus->licenceWon;
            in.carWon = flow->licenceBonus->carWon;
            v->Setup(in);
            const uint32_t modelCar = v->modelCar;
            licenceBonusView = v.get();
            menuStack.Push(std::move(v));
            std::printf("licence %d: BONUS (%s%s), car %08X\n", in.licence, in.licenceWon ? "licence acquired" : "",
                        in.carWon ? (in.licenceWon ? ", new car acquired" : "new car acquired") : "", modelCar);
            flow->licenceBonus.reset();
        }
        std::printf("race f%d: back to the %s menu\n", window.Field(), flow->licenceMenu ? "licence" : flow->machineTest ? "machine test" : "event");
    };
    // State 12 ended (the stream ran out: 0x800A8D68, or the replay pause's Exit) -> 13 -> 6; true = the view ends.
    auto endReplay = [&]() -> bool {
        replaying = false;
        const AfterReplay after = afterReplay;
        afterReplay = AfterReplay::kNone;
        if (after == AfterReplay::kNone) { // our P key: back to the result panel
            phase = Phase::kResult;
            return false;
        }
        if (after == AfterReplay::kLeave) { // an event race: the post-race views follow (0x8001728C, the caller)
            result.exit = RaceExit::kFinished;
            return true;
        }
        if (after == AfterReplay::kLicenceResult && pendingLicence) { // 0x8001736C -> view 0x8005B404: 0x8004E104 (record, NEW RECORD)
            // The machine test's views run here and start their own CD track (0x800481C8(8)): fade the replay's out first.
            if (flow->machineTest && musicPlayer) musicPlayer->Stop();
            resultLines = flow->finished ? flow->finished(*pendingLicence) : std::vector<std::string>{};
            pendingLicence.reset();
        }
        backToPreRaceMenu();
        return false;
    };
    uint32_t enterPressedForShell = 0; // X for the shell's results wait (0x8002A700), latched until the next step
    uint32_t onlineShiftHeld = 0;
    bool onlineMenu = false, confirmDisconnect = false;
    int onlineMenuSelected = 0;
    std::vector<std::pair<uint8_t,std::string>> onlineKickTargets;
    bool emoteWheel=false,emoteHeldPrevious=false;int emoteSelected=0;
    struct ClearEmoteContext { GameWindow& w;~ClearEmoteContext(){w.SetOnlineEmotes(false);} } clearEmoteContext{window};
    Phase loggedPhase = Phase(-1);
    bool finishLogged = false;
    bool postRaceLeaves = false; // The caller owns the next post-race screen.
    Phase autoPhase = phase;
    int phaseFrames = 0;

    using Clock = std::chrono::steady_clock;
    const double stepSeconds = data.constants.step.frameTime / 65536.0; // 1/30 s
    auto lastTime = Clock::now();
    auto nextPresent = lastTime; // the display frame rate's next present (cap cadence)
    // The display frame rate's time base: the steps run on the even fields of the window's paced 60 Hz clock, so the last
    // step's state belongs to its field's scheduled time (`stepAnchor`) and the next step comes exactly one step later; a
    // frame presented at time t shows alpha = (t - stepAnchor) / step (never beyond 1 before the next step exists).
    auto stepAnchor = lastTime;
    double buildEstimate = 0.003; // seconds one in-between frame takes to build (tracked; the present is predicted with it)
    bool presentModeLogged = false;
    std::string windowTitle; // the last SetWindowText
    double accumulator = 0;
    window.ResetPacing();
    std::vector<DrawItem> shownItems; // the last presented frame (the exit fade of the title's replays, config.exitFade)
    size_t shownScene = 0;
    bool exitFade = false;

    // VR (docs/research/vr_port_plan.md): the race scene as a stereo projection layer. The draw list is built
    // ONCE per compositor frame, in the reference space "world - refEye" (DrawItem::space says what each item is),
    // and the renderer applies each eye's view-projection. The CPU work - the scenery LOD and render list, the smoke
    // billboards, the car's reflection axes, the backdrop - runs once from the rig's mid eye. HUD and panels remain
    // flat; the cockpit mirror samples one rear-view pass on a depth-tested surface shared by both eyes.
    const bool vrStereo = window.StereoAvailable() && !config.oldCamera;
    gt2::vr::View rigView;
    bool stereoActive = false;
    // The original camera of a frame as the rig needs it: its world frame and its clip matrix at the eye's aspect.
    std::array<sim::WheelVisual, 4> fittedWheels{};
    auto wheelState = [&](size_t i) {
        return i == localCar && ride.Active() ? fittedWheels : race.Wheels(i);
    };
    auto rawWheelModels = [&](size_t i,int slot,double alpha,const std::array<sim::WheelVisual,4>& now) {
        const bool interp=alpha>=0 && previous.valid && previous.poses.size()==race.CarCount();
        const float at=float(std::clamp(alpha,0.0,1.0));
            std::array<std::array<float, 16>, 4> out{};
            const sim::CarBody& body = race.CarAt(i).body;
            const bool blend = interp && i < previous.wheels.size() && !PoseJump(previous.poses[i], race.Pose(i));
            for (size_t w = 0; w < 4; w++) {
                sim::WheelVisual v = now[w];
                if (blend) {
                    const sim::WheelVisual& p = previous.wheels[i][w];
                    v.steerAngle = int16_t(LerpInt(p.steerAngle, now[w].steerAngle, at));
                    v.verticalOffset = int16_t(LerpInt(p.verticalOffset, now[w].verticalOffset, at));
                    const int32_t turn = int32_t(int16_t(uint16_t((now[w].rotation - p.rotation) << 4))) >> 4; // wrapped to -2048..2047
                    v.rotation = uint16_t(int32_t(p.rotation) + LerpInt(0, turn, at));
                }
                const int16_t halfTrack = body.halfTrack[w >> 1];
                const float centre[3] = {float((w & 1) ? halfTrack : -halfTrack) / 4096.0f, float(v.verticalOffset) / 4096.0f,
                                         i < smokeWheelZ.size() ? float(smokeWheelZ[i][w]) / 4096.0f : assets.SlotWheelCentres(slot)[w][2]};
                WheelModelMatrix(int(w), centre, v.steerAngle, body.camber[w >> 1], v.rotation, out[w].data());


            }
            return out;
        };
    auto carRenderPose = [&](size_t i,int slot,double alpha,float* model) {
        const bool interp=alpha>=0 && previous.valid && previous.poses.size()==race.CarCount();
        const float at=float(std::clamp(alpha,0.0,1.0));
        const auto pose = displayedPose(i);
        if (interp && !PoseJump(previous.poses[i], pose)) InterpolatedModelMatrix(previous.poses[i], pose, at, model);
        else ModelMatrix(pose, model);
        auto wheels=rawWheelModels(i,slot,alpha,wheelState(i));
        if (i != localCar || !ride.Active())
            FitRaceCarRoadContact(assets,slot,race.Course(),uint16_t(race.CarAt(i).body.chunkIndex),model,wheels,&race.CarAt(i).body);
        return wheels;
    };
    // The hood (camera position 3, PC extension) is car-attached like the driver camera; its eye is placed on the
    // fitted shell (PlaceHoodEye) so it rides the body the renderer draws. Gated like CockpitShown: the intro's
    // fly-around (hold >= 60) and the replays' cameras are not car-attached.
    bool previousFlyover=false;
    auto cameraHold = [&]() { return vrStereo && race.HoldFrames()<120 ? 0u : race.HoldFrames(); };
    auto hoodRides = [&](const camera::RaceCamera& c) {
        return c.position == 3 && c.target == uint8_t(localCar) && !c.hideTarget && !c.external &&
            !replaying && data.constants.flag800A951C == 0 && cameraHold() < 60;
    };
    auto rigCameraAt = [&](double alpha) {
        gt2::vr::Camera rc;
        const bool interp = alpha >= 0 && previous.valid && previous.poses.size() == race.CarCount();
        const float at = float(std::clamp(alpha, 0.0, 1.0));
        const camera::RaceCamera& cam = ride.View(raceCamera.Camera());
        const bool cameraInterp = interp && !(vrStereo && previousFlyover!=(cameraHold()>=120)) && !CameraCut(previous.camera, cam);
        camera::CameraProjection p = cameraInterp ? InterpolatedProjection(previous.camera, cam, at) : camera::ProjectionOf(cam);
        const auto& fit = assets.SlotCockpitFit(carSlot);
        const bool inCockpit = fit.valid && CockpitShown(cam, selectedView == 0, replaying || data.constants.flag800A951C != 0, config.oldCamera, cameraHold(), uint8_t(localCar));
        if (inCockpit) {
            float model[16];
            carRenderPose(localCar,carSlot,alpha,model);
            PlaceCockpitEye(p, model, fit, OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)));
        } else if (hoodRides(cam)) {
            float model[16];
            carRenderPose(localCar,carSlot,alpha,model);
            PlaceHoodEye(p, model);
        }
        for (int k = 0; k < 3; k++) {
            rc.eye[k] = p.eye[k];
            rc.right[k] = p.right[k];
            rc.up[k] = p.up[k];
            rc.forward[k] = p.forward[k];
        }
        if (!replaying && !inCockpit && cameraHold() != 0) {
            const auto pose = race.Pose(size_t(cam.target));
            gt2::vr::LowerIntroCamera(rc,float(double(pose.worldPosition[1])/65536.0),OverlayIntroLowering());
        }
        ClipMatrixOf(p, window.StereoAspect(), inCockpit ? 0.03f : 0.1f, rc.clip);
        return rc;
    };
    // The 3D scene is not drawn at all while the race overlay's own menus are up (buildFrame clears the list).
    auto sceneShown = [&] { return !(phase == Phase::kPreRace && overlayMenus); };
    auto beginStereo = [&](double alpha) {
        stereoActive = false;
        if (!vrStereo || !sceneShown()) return false;
        stereoActive = window.BeginStereoScene(rigCameraAt(alpha), rigView);
#ifdef __ANDROID__
        if(stereoActive) {
            const auto& cam=raceCamera.Camera();
            renderer.warpFrame.camera=replaying ? 7+cam.target*32+cam.replayMode*10+cam.onboardView : cameraHold()>=120 ? 6 : cam.lookBack ? 5 : selectedView;
        }
#endif
        return stereoActive;
    };
    SetRacePhysicsContext([&] {
        const char* player=race.UsesExternalDynamics(localCar)?"GT4":"GT2";
        const char* tag = simulationMode == sim::SimulationMode::Gt2 ? "" : " (experimental)";
        const bool fallback = race.HostDriverFallback();
        const char* label = !fallback ? "Physics & AI: " : "Physics: ";
        return std::string(label) + sim::SimulationModeLabel(simulationMode) + tag +
            (fallback ? " / AI: GT2" : "") + " / player: " + player;
    }, [&](int direction) -> std::string {
        if(online || replaying || config.ghostReplay)
            return "Physics switching is available in offline driving only.";
        const auto next=sim::ParseSimulationMode((int(simulationMode)+(direction<0?2:1))%3);
        try {
            AttachNativeRace(race,disc,vol,data,next,true);
            physics.push_back({steps, next});
            simulationMode=next;
            nativeRaceUsed |= race.HasExternalDynamics();
            previous.valid=false;
            ride.Reset();
            std::printf("physics: live switch to %s; player %s\n",sim::SimulationModeLabel(next),race.UsesExternalDynamics(localCar)?"GT4":"GT2");
            if(next==sim::SimulationMode::Hybrid && !race.UsesExternalDynamics(localCar))
                return "Player remains GT2 in Hybrid: select GT4 mode or use an active GT4 car replacement.";
            return "Applied to this race. Position and speed retained.";
        } catch(const std::exception& e) {
            return std::string("Physics unchanged: ")+e.what();
        }
    });
    struct ClearRacePhysics { ~ClearRacePhysics(){SetRacePhysicsContext({},{});} } clearRacePhysics;
    SetOverlayCockpitCar(data.modCar ? data.mod.modelId : carId, vol.IsExpansionAsset("carobj/"+(data.modCar ? data.mod.modelId : carId)+".cdo"));
    struct ClearCockpitCar { ~ClearCockpitCar(){SetOverlayCockpitCar({});} } clearCockpitCar;
    for (int frame = 1;; frame++) {
        input::InputCallTimer frameTimer("race frame (input/simulation/render/present)", 250);
        const int fieldBeforeOverlay = window.Field();
        const uint64_t clockBeforePump = window.ClockRevision();
        const bool seatedCountdown=assets.SlotCockpitFit(carSlot).valid &&
            CockpitShown(raceCamera.Camera(),selectedView == 0,
                         replaying || data.constants.flag800A951C!=0,config.oldCamera,cameraHold(),uint8_t(localCar));
        window.SetOnlineEmotes(online && online->Active());
        window.SetDrivingActive(phase == Phase::kRacing && !replaying && (!online || online->Active()) && (race.HoldFrames()==0 || seatedCountdown));
        if (!window.BeginFrame()) {
            result.exit = RaceExit::kClosed;
            break;
        }
        if (online) {
            const auto before = online->Status().nextTick;
            const unsigned restores = online->Restores();
            online->Poll();
            if (online->Status().phase == net::RoomPhase::Failed || online->Status().phase == net::RoomPhase::Closed) { result.exit = RaceExit::kQuit; break; }
            if (!online->Active()) window.Input().StopFeedback();
            if (online->Status().nextTick != before) {
                previous.valid = false;
                ride.Reset();
                raceCamera.Update(race, {});
            }
            // A restored (or freshly joined) authority starts pristine: the cleared lists are pushed once
            // by damagePushed at the end of the frame. Events confirmed after the restore still land below.
            if (visualDamageEnabled && online->Restores() != restores)
                for (auto& list : damage) list.Clear();
            int smokePuffs = 0; // presentation budget: a pile-up must not drain the tyre smoke's pool
            for (const auto& event : online->TakeEvents()) {
                if (event.kind == net::EventKind::Sound && uint32_t(event.a) == 0x800189C4u) {
                    if (raceAudio) raceAudio->StartLight(event.b);
                    if (event.b) { raceMusic.request = raceMusic.raceTrack; raceMusic.loop = 1; }
                    continue;
                }
                if (!visualDamageEnabled || size_t(event.car) >= damage.size()) continue;
                if (event.kind == net::EventKind::Impact) {
                    if (event.e <= 0) continue; // quantized below the dent threshold: no visible effect
                    // Packed by RaceSession::Step: millimetres and thousandths; the normal is int8 x 127.
                    gt2::Dent dent;
                    dent.point = {event.a * 0.001f, event.b * 0.001f, event.c * 0.001f};
                    std::array<float, 3> normal{
                        int8_t(uint8_t(uint32_t(event.d) >> 16)) / 127.0f,
                        int8_t(uint8_t(uint32_t(event.d) >> 8)) / 127.0f,
                        int8_t(uint8_t(event.d)) / 127.0f};
                    const float length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
                    if (length > 0) for (float& component : normal) component /= length;
                    dent.normal = normal;
                    dent.depth = event.e * 0.001f * gt2::VisualDamage::kDentDepthCap;
                    damage[size_t(event.car)].Add(dent);
                    if (visualDamageEnabled && smokePuffs < 6 && event.e >= int32_t(gt2::kImpactSmokeStrength * 1000.0f)) {
                        const float point[3] = {event.a * 0.001f, event.b * 0.001f, event.c * 0.001f};
                        const SmokePool::CarInput pose = SmokePose(race, size_t(event.car));
                        if (particles) smoke.SpawnAt(pose, point, kTyreSmokeKind, gt2::ImpactSmokeIntensity(event.e * 0.001f));
                        float world[3];
                        SmokePool::WorldPoint(pose, point, world);
                        debris.Spawn(world, event.e * 0.001f);
                        smokePuffs++;
                    }
                } else if (event.kind == net::EventKind::Repair) {
                    damage[size_t(event.car)].Clear();
                }
            }
        }
        if (window.Field() != fieldBeforeOverlay || window.ClockRevision() != clockBeforePump) {
            lastTime = nextPresent = stepAnchor = Clock::now(); accumulator = 0;
        }
        if (!(graphics == CurrentGraphics())) {
            graphics = CurrentGraphics(); renderer.SetOptions(RenderOptionsOf(graphics));
            highRate = (warpPacing() || graphics.frameRate == shell::GraphicsSettings::kFrameRateDisplay) && !deterministicRun && window.Pacing();
            interpolating = highRate || config.interpAlpha >= 0;
        }
        { // 0x8007FC30 for port 1: the field's controller into the pad object, the motors of this poll
            const input::Ps1PadFrame& f = replaying ? window.Pad() : window.RacePad();
            const auto xrAct = window.SeparateVrInput() ? input::ActuatorsOf(padObject.data(),2) : input::Actuators{};
            const input::Actuators act = input::PollPad(padObject.data(), f, padTables, padBlock.data() + input::pad_block::kCalibration,
                                                        window.PadHasMotors() ? 2 : 0);
            window.SetPadActuators(phase == Phase::kRacing && (!online || online->Active()) ? (window.SeparateVrInput() ? xrAct : act) : input::Actuators{});
            if (f.type != padTypeLogged) {
                padTypeLogged = f.type;
                if (f.type != input::kTypeNone)
                    std::printf("pad: %s, type %u (key table %d%s)\n", window.Input().Port1Name().c_str(), unsigned(f.type), input::TableOfType(f.type),
                                config.triggerPedals && f.pressure ? ", triggers as pedals" : "");
            }
        }
        if (!config.recordAudio.empty() && config.recordSeconds > 0 && steps * stepSeconds >= config.recordSeconds) {
            result.exit = RaceExit::kRecorded;
            break;
        }
        // --auto-race (dev aid for automated runs of the menus' races): Enter on the panels after 20 frames (Start,
        // then Exit once raced; Continue / Next race), X for the shell's results wait once the player finished.
        phaseFrames = phase == autoPhase ? phaseFrames + 1 : 0;
        autoPhase = phase;
        const bool autoEnter = flow && config.autoAdvance && phaseFrames > 0 && phaseFrames % 20 == 0 &&
                               (phase != Phase::kRacing || race.CarAt(localCar).body.finishFlag != 0);
        if (autoEnter && phase == Phase::kPreRace && !overlayMenus) menuSelected = racedOnce ? int(preRaceItems().size()) - 1 : itemIndex("Start");
        const auto& kb = OverlayKeyboardBindings();
        bool enter = window.Pressed(keys::kReturn) || autoEnter;
        const bool emoteHeld=window.PhysicalPadHeld(input::ps1::kL3)||window.KeyHeld('G');
        if(online && online->Active() && !onlineMenu) {
            if(emoteHeld && !emoteHeldPrevious) {
                if(emoteWheel) {
                    if(emoteSelected>0)online->SendEmote(uint8_t(emoteSelected));
                    emoteWheel=false;
                } else {emoteWheel=true;emoteSelected=0;}
            }
            if(emoteWheel && (enter || window.PadPressed(input::ps1::kCross))) {
                if(emoteSelected>0)online->SendEmote(uint8_t(emoteSelected));
                emoteWheel=false;enter=false;
            }
            if(emoteWheel) {
                const auto& raw=window.Pad();
                const int axis=2; // PS1 pad layout: LX, LY.
                const float x=float(raw.analog[axis])-128.f,y=float(raw.analog[axis+1])-128.f;
                if(x*x+y*y>1600.f) {
                    float angle=std::atan2(x,-y);if(angle<0)angle+=6.2831853f;
                    emoteSelected=int(std::floor(angle/.8975979f+.5f))%7;
                }
                for(int choice=1;choice<=6;++choice)if(window.KeyHeld('0'+choice))emoteSelected=choice;
            }
        } else emoteWheel=false;
        emoteHeldPrevious=emoteHeld;
        if (online) {
            onlineKickTargets=online->KickTargets();
            const bool back = window.PausePressed() || window.Pressed(keys::kEscape) ||
                (onlineMenu && (window.Pressed(keys::kBack) || window.Pressed(keys::kSpace)));
            if (back) { emoteWheel=false;onlineMenu = !onlineMenu; confirmDisconnect = false; onlineMenuSelected = 0; enter = false; }
            if (onlineMenu) {
                const int menuCount=confirmDisconnect?2:3+int(onlineKickTargets.size());
                onlineMenuSelected=std::clamp(onlineMenuSelected,0,menuCount-1);
                if(window.Pressed(keys::kUp))onlineMenuSelected=(onlineMenuSelected+menuCount-1)%menuCount;
                if(window.Pressed(keys::kDown))onlineMenuSelected=(onlineMenuSelected+1)%menuCount;
                if (enter) {
                    if (!onlineMenuSelected) { onlineMenu = false; confirmDisconnect = false; }
                    else if (!confirmDisconnect && onlineMenuSelected==1) {result.exit=RaceExit::kNetworkNext;break;}
                    else if (!confirmDisconnect && onlineMenuSelected>=3) {online->Kick(onlineKickTargets[size_t(onlineMenuSelected-3)].first);onlineMenuSelected=0;}
                    else if (!confirmDisconnect) { confirmDisconnect = true; onlineMenuSelected = 0; }
                    else { result.exit = RaceExit::kQuit; break; }
                }
                enter = false;
            }
        }
        // ---- panels' input
        bool leave = false;
        // The race of the licence menu's Start when the selector named another test (the caller built it): no menu (0x8004E320).
        // The map's Demo item: the event's full race starts at once.
        if (phase == Phase::kPreRace && flow && flow->startAtOnce && !racedOnce && steps == 0 && frame == 1) {
            if (manualChoice && flow->transmission) manualChoice = *flow->transmission != 0; // 0x8004E320: race block + 0xEB = career + 0x7C8E
            if (overlayMenus || flow->mapDemo) selectRace(false); // a map Demo is a full race, not the event menu's Test Run
            if (flow->raceStarted) flow->raceStarted();
            resetRace();
            phase = Phase::kRacing;
            std::printf("race: start (%s, %s)\n", flow->title.c_str(),
                        flow->mapDemo ? "the map's Demo race" : overlayMenus ? "from the licence menu's selector" : "without a pre-race menu");
        }
        if (phase == Phase::kPreRace && overlayMenus) { // the view manager's update (0x800474F4) with the pad block
            gt2::MenuListPad pad = menuPad.Read(window);
            if (autoEnter) { // the dev aid: Start (Start Race) first, Exit once raced; the bars' choices as they stand ("Exit?": Yes)
                pad.pressed |= gt2::menu_list_pad::kCross;
                if (licenceView && licenceView->dialog == 0)
                    gt2::screens::MenuListSelect(licenceView->list, racedOnce ? gt2::screens::kLicenceExit : gt2::screens::kLicenceStart);
                if (eventView && eventView->dialog == 0) gt2::screens::MenuListSelect(eventView->list, racedOnce ? 5 : gt2::screens::kEventStartRace);
                if (eventView && eventView->dialog == 1) eventView->exitBar.cursor = 0;
                if (machineView && machineView->dialog == 0) gt2::screens::MenuListSelect(machineView->list, racedOnce ? gt2::screens::kMtExit : gt2::screens::kMtStart);
            }
            const int r = menuStack.Update(&pad);
            if (menuStack.Top()) panels->Sounds(menuStack.Top()->sounds);
            if (licenceView && licenceView->testChanged && flow->licenceMenuOfTest) { // 0x8004CCF8: the selector's test
                licenceView->info = flow->licenceMenuOfTest(licenceView->info.test);
                flow->licenceMenu = licenceView->info;
            }
            const bool menuOnTop = dynamic_cast<gt2::screens::BorrowedView*>(menuStack.Top()) != nullptr;
            if (r == 2 && machineView && !menuOnTop) { // the machine test's RECORD view left (0x8005918C returns 2): back to the menu, its setup(1)
                machineView->Setup(flow->machineTest, !lastStream.empty(), menuCar && flow->menuCarId != 0, true);
                menuStack.Pop();
            }
            if (r == 1 && licenceBonusView) { // the licence BONUS left (0x8004E978): Save -> the card manager, then the menu
                if (licenceBonusView->SaveChosen() && flow->saveGame) flow->saveGame();
                menuStack.Pop();
                licenceBonusView = nullptr;
                menuSelected = startItem();
            } else if (r == 1 && menuOnTop) {
                const int code = licenceView ? licenceView->Action() : machineView ? machineView->Action() : eventView->Action();
                const bool start = licenceView || machineView ? code == 1 : (code == 1 || code == 4);
                const bool noBar = (eventView && eventView->noTransmission) || (machineView && machineView->noTransmission);
                if (start && flow->transmission && !noBar) {
                    const int t = licenceView ? licenceView->transmission : machineView ? machineView->transmission : eventView->transmission; // 0x801D156E = 0x801D5947
                    *flow->transmission = uint8_t(t);
                    manualChoice = t != 0;
                    std::printf("race: transmission %s (race slot 0 + 0x8F = %d, career + 0x7C8E)\n", t ? "MT" : "AT", t);
                }
                if (code == -2 && !lastNative) { // SAVE REPLAY (view 0x8005B51C) with this race's replay; it slides the menu out and back in
                    const size_t cars = lastTestRun ? size_t(1) : carCount;
                    RaceOptions o = raceOptions;
                    o.manual = lastManual; // race slot 0 + 0x8F of that race
                    if (lastTestRun) {
                        o.laps = 100;
                        o.countdown = false;
                    }
                    const uint8_t mode = data.constants.gameMode;
                    data.constants.gameMode = lastTestRun ? uint8_t(1) : eventGameMode; // race block + 0xA of that race
                    const ReplayFile file = BuildReplayFile(vol, data, cars, o, ReplayStream::FromBytes(lastStream));
                    data.constants.gameMode = mode;
                    flow->lentMenu = menuView;
                    flow->resetupMenu = [&] {
                        if (licenceView) licenceView->Setup(flow->licenceMenuOfTest ? flow->licenceMenuOfTest(raceTest) : *flow->licenceMenu, !lastStream.empty(), true);
                        else if (machineView) machineView->Setup(flow->machineTest, !lastStream.empty(), menuCar && flow->menuCarId != 0, true);
                        else eventView->Setup(*flow->eventMenu, !lastStream.empty(), menuCar && flow->menuCarId != 0, true);
                    };
                    flow->saveReplay(file, lastResults);
                    flow->lentMenu = nullptr;
                    flow->resetupMenu = nullptr;
                    menuStack.Start(std::make_unique<gt2::screens::BorrowedView>(*menuView), false); // the menu goes on (its setup(1) ran)
                } else if (code == -4 && machineView && flow->recordsView) { // the machine test's RECORD (0x8005D3B4) pushed (0x800483A4)
                    menuStack.Push(flow->recordsView());
                } else if (code == -4 && flow->records) { // RECORD (view 0x8005B4DC), then the menu's setup(1)
                    flow->records();
                    setupMenu(true);
                } else if (code == -3 && flow->settings) { // Settings ... (0x801C90F4 = 1; view 0x8005D1C0), then the menu's setup(1)
                    flow->settings->Open();
                    phase = Phase::kSettings;
                } else { // the leave view (20 fields), then the code
                    pendingCode = code;
                    const uint32_t leaveView = eventView || machineView ? 0x8005AE30u : code == -5 ? 0x8005B44Cu : 0x8005B428u; // 0x80049D28 / 0x8004E464 / 0x8004E320
                    menuStack.Push(std::make_unique<gt2::screens::WaitView>(menuAssets(), leaveView, 20));
                }
            } else if (r == 1 && !menuOnTop) { // the leave view ran out: the code (M + 0x7C) of the loop
                const int code = pendingCode;
                if (code == -5) { // 0x8004E494: the selector's test's demonstration (the caller plays it)
                    result.exit = RaceExit::kDemonstration;
                    result.licenceTest = licenceView ? licenceView->info.test : raceTest;
                    leave = true;
                } else if (code == 0) {
                    playLast(AfterReplay::kMenu); // state 11
                } else if (code == 2) {
                    result.exit = RaceExit::kExited;
                    leave = true;
                } else if (licenceView && licenceView->info.test != raceTest) { // 0x8004E320 -> 0x8004C7A0: the selector's test is another race
                    result.exit = RaceExit::kChangeTest;
                    result.licenceTest = licenceView->info.test;
                    leave = true;
                } else { // licence 1 Start; event 1 Test Run (0x80017098) / 4 Start Race (0x8001710C)
                    if (flow->raceStarted) flow->raceStarted(); // 0x80017500: sub-modes 1 / 10, one race session each
                    selectRace(eventView && code == 1);
                    resetRace();
                    phase = Phase::kRacing;
                    std::printf("race: start (%s%s)\n", flow->title.c_str(), eventView && code == 1 ? ", Test Run" : "");
                    finishLogged = false;
                }
            }
        } else if (phase == Phase::kPreRace) { // our panel (a flow without the race overlay's menus)
            const std::vector<std::string> items = preRaceItems();
            if (window.Pressed(keys::kUp)) menuSelected = (menuSelected + int(items.size()) - 1) % int(items.size());
            if (window.Pressed(keys::kDown)) menuSelected = (menuSelected + 1) % int(items.size());
            if (window.Pressed(keys::kEscape) || window.Pressed(keys::kBack)) menuSelected = int(items.size()) - 1;
            if (enter) {
                const std::string& item = items[size_t(menuSelected)];
                if (item == "Records") {
                    flow->records(); // the RECORD view, back to this menu
                } else if (item == "Start" || item == "Retry") {
                    if (flow && flow->raceStarted) flow->raceStarted(); // 0x80017500 (our panel instead of the event menu)
                    resetRace();
                    phase = Phase::kRacing;
                    std::printf("race: start (%s)\n", flow ? flow->title.c_str() : "");
                    finishLogged = false;
                } else if (item == "Machine Settings") {
                    flow->settings->Open();
                    phase = Phase::kSettings;
                } else {
                    result.exit = RaceExit::kExited;
                    leave = true;
                }
            }
        } else if (phase == Phase::kSettings) {
            const bool open = flow->settings->Update(window);
            if (panels) panels->Sounds(flow->settings->sounds); // 0x800574C0's effects of the page
            if (!open) {
                if (flow->settings->Changed() && flow->settingsChanged) {
                    flow->settingsChanged(); // slot 0's record rebuilt from the committed configuration
                    resetRace();
                }
                phase = Phase::kPreRace;
                setupMenu(true); // back from the settings view: the menu's setup(1) (0x80057EAC)
            }
        } else if (phase == Phase::kPaused) {
            // 0x80029D6C: up / down move (the selection flashes again), X / Enter chooses; Esc = Continue (ours).
            const int chosen = window.PausePressed() ? 0 : pauseMenu.Update(window.Pressed(keys::kUp), window.Pressed(keys::kDown), enter);
            if (chosen >= 0) {
                pauseMenu = gt2::raceui::PauseMenu{};
                if (chosen == 0) {
                    phase = Phase::kRacing;
                    lastTime = Clock::now();
                } else if (replaying) { // Exit of the replay's pause: the replay ends (0x80015DCC returns; the caller goes on)
                    std::printf("replay: exit from the pause menu after %d steps\n", steps);
                    result.steps = steps;
                    if (config.ghostReplay || !flow) { // the arcade loop's views / the theater
                        result.exit = config.ghostReplay ? RaceExit::kExited : config.replayEndLeaves ? RaceExit::kFinished : RaceExit::kQuit;
                        leave = true;
                    } else { // the replay of the race just driven: on as after its end (state 13)
                        leave = endReplay();
                    }
                } else if (flow && !testRun && !flow->mapDemo && !flow->pauseExitEnds &&
                           race.CarAt(localCar).body.finishFlag != 0) {
                    // Exit during the finish animation skips the replay but keeps the normal result callback.
                    exitAfterFinish = true;
                    phase = Phase::kRacing;
                    lastTime = Clock::now();
                } else if (flow && flow->pauseExitEnds) { // game mode 6: the race ends here (0x800153B8), the post-race views follow
                    race.EndGhostRace();
                    const sim::RaceShellState& s = race.Shell().State();
                    result.steps = steps;
                    result.finishTime = s.results[0].finishTime;
                    result.bestLap = s.results[0].count > 0 ? s.results[0].best.time : -1;
                    result.lapTimes.clear();
                    for (int i = 0; i < s.results[0].count && i < 10; i++) result.lapTimes.push_back(uint32_t(s.results[0].laps[i].time));
                    result.lapNumber = s.results[0].lapNumber;
                    result.playerResults = s.results[0];
                    result.newRecord = s.newRecord;
                    result.exit = RaceExit::kExited;
                    std::printf("race: exit from the pause menu (the race ends: %d lap(s) kept, new record %u)\n", int(s.results[0].count), unsigned(s.newRecord));
                    leave = true;
                } else if (flow && flow->mapDemo) { // the map's Demo: the demonstration race is left (no replay, no result)
                    std::printf("race: exit from the pause menu (the demo race ends: back to the GT-mode menus)\n");
                    result.exit = RaceExit::kExited;
                    result.steps = steps;
                    leave = true;
                } else if (overlayMenus && flow->eventMenu && !testRun) { // 0x80017964: sub-mode 2 -> state 7, the overlay is left
                    std::printf("race: exit from the pause menu (the event race is abandoned: back to the GT-mode menus)\n");
                    if (flow->raceEnded) { // 0x80017964 runs before it returns 7: the player's dirt
                        RaceViewResult ended;
                        ended.playerDirt = uint16_t(int32_t(race.CarAt(localCar).body.dirtiness << 12) / 600000);
                        flow->raceEnded(ended);
                    }
                    result.exit = RaceExit::kExited;
                    result.steps = steps;
                    leave = true;
                } else if (overlayMenus) { // 0x80017964: a licence test / a Test Run - M+0x240 = 1, the replay (state 11)
                    racedOnce = true;
                    keepRace();
                    if (flow->raceEnded) { // 0x80017964 (the race's end: the player's dirt), no result
                        RaceViewResult ended;
                        ended.playerDirt = uint16_t(int32_t(race.CarAt(localCar).body.dirtiness << 12) / 600000);
                        flow->raceEnded(ended);
                    }
                    if (gt2::pc::skipRaceReplays || lastStream.empty()) { // ours: the menu without the replay (the state of its end)
                        std::printf("race: exit from the pause menu (no result): the menu\n");
                        selectRace(lastTestRun);
                        resetRace();
                        backToPreRaceMenu();
                    } else {
                        std::printf("race: exit from the pause menu (no result): the replay\n");
                        playLast(AfterReplay::kMenu);
                    }
                } else { // the original's pause "Exit": back to the race overlay's menu, the race abandoned
                    std::printf("race: exit from the pause menu (the race is abandoned, no result)\n");
                    phase = Phase::kPreRace;
                    menuSelected = startItem();
                    resetRace();
                }
            }
        } else if (phase == Phase::kResult) {
            if (!online && window.Pressed('P') && replayDriver.stream.Frames() > 0) { // the race's replay, back to this panel afterwards
                ReplayStream recorded = replayDriver.stream;
                recorded.End(false);
                writeReplay();
                playback = physics;
                replayStream = recorded.Bytes();
                replaying = true;
                replayEndLogged = false;
                resetRace();
                phase = Phase::kRacing;
                std::printf("replay: %d frames\n", recorded.Frames());
            } else if (enter || window.Pressed(keys::kEscape)) {
                if (flow && flow->licence) {
                    phase = Phase::kPreRace;
                    menuSelected = startItem();
                    resetRace();
                } else {
                    result.exit = RaceExit::kFinished;
                    leave = true;
                }
            }
        } else { // racing (keyboard keys alone: the pad drives through the logical pad below; Start = the pause)
            if (!online && window.PausePressed() && replaying && panels) {
                // Start in a replay: the race overlay's pause menu 0x80029D6C / 0x80029E80 over the replay (Continue / Exit; the
                // same function as in the race, arcade_disc.md 17.7); its Exit leaves the replay (below, Phase::kPaused).
                phase = Phase::kPaused;
                pauseMenu.Open();
            } else if (!online && window.PausePressed()) {
                if (config.ghostReplay) { // the mode 6 replay's pause Exit: on to the post-race views
                    result.exit = RaceExit::kExited;
                    result.steps = steps;
                    leave = true;
                    exitFade = config.exitFade;
                } else if (!flow) {
                    result.exit = RaceExit::kQuit;
                    leave = true;
                    exitFade = config.exitFade;
                } else if (replaying) { // leaving the replay: back to the result panel (or on as after the replay's end)
                    leave = endReplay();
                } else {
                    phase = Phase::kPaused;
                    pauseMenu.Open();
                }
            }
            const int lightKey = kb[input::KeyboardAction::kHeadlights];
            const bool desktopLight = (!VrMode() || window.SeparateVrInput()) &&
                gt2::vr::DesktopControlValue(window.RacePad(), OverlayDesktopBindings().source[gt2::vr::kHeadlights]) > 30;
            const bool touchLight = window.XrPaced() && gt2::vr::ControlValue(
                window.SeparateVrInput() ? window.VrPad() : window.Pad(), OverlayControlBindings().source[gt2::vr::kHeadlights]) > 30;
            const bool lightButton = !replaying && (desktopLight || touchLight);
            if ((lightKey && window.KeyPressed(lightKey)) || (lightButton && !lightsHeld) ||
                (!replaying && window.Input().Wheel().Pressed(input::wheel::Headlights)))
                headlights = !headlights;
            lightsHeld = lightButton;
            if (window.KeyPressed(kb[input::KeyboardAction::kCamera]) || (!replaying && window.Input().Wheel().Pressed(input::wheel::Camera))) {
                cameraMode = (cameraMode + 1) % 3;
                cameraPressed = true;
            }
            if (race.HasGhost() && ((!window.XrPaced() && window.PadPressed(input::ps1::kSelect)) || window.KeyPressed('G'))) // 0x80015B64: generic 0x20000
                ghostToggle = sim::GhostDisplayToggle(ghostToggle, 0x20000u);
            if (replaying || data.constants.flag800A951C != 0) { // the replay controls (camera + 0x6C; replays and the map's Demo): O = onboard view 0x400, I = Replay Info 0x200
                if(replaying && VrMode()) {
                    // Latch Touch edges at field rate, including short taps between physics ticks.
                    if(window.PadPressed(input::ps1::kR1)) replayButtons |= 0x800;
                    else if(window.PadPressed(input::ps1::kSquare))
                        replayButtons |= 0x400;
                }
                if (window.Pressed('O')) replayButtons |= 0x400;
                if (window.Pressed('I')) replayButtons |= 0x200;
                // 0x800109FC's other buttons as keys: Up / Down = the followed car (generic 1 / 2), T = triangle (game mode 0:
                // the split), Page Up / Page Down = L1 / R1 (game mode 6: the previous / next lap of the ring, car + 0x21).
                if (window.Pressed(keys::kUp)) replayButtons |= 0x1;
                if (window.Pressed(keys::kDown)) replayButtons |= 0x2;
                if (window.Pressed('T')) replayButtons |= 0x100;
                if (window.Pressed(keys::kPageUp)) replayButtons |= 0x10;
                if (window.Pressed(keys::kPageDown)) replayButtons |= 0x1000;
            }
            // P after the finish: the replay of the race just driven (the recorded stream from the race's start).
            // Not with a flow: the flow applies the result and starts its own replay (playLast); P here would skip
            // flow->finished and leave an empty RaceViewResult (the post-race views then report a Retire).
            if (!flow && window.Pressed('P') && !replaying && !config.replay && race.CarAt(localCar).body.finishFlag != 0 && replayDriver.stream.Frames() > 0) {
                ReplayStream recorded = replayDriver.stream;
                recorded.End(false); // 0x800167D0: the last run flushed
                writeReplay();
                playback = physics;
                replayStream = recorded.Bytes();
                replaying = true;
                replayEndLogged = false;
                resetRace();
                std::printf("replay: %d frames\n", recorded.Frames());
            }
            if (window.KeyPressed(keys::kBack) && !flow && !online) resetRace();
            if (window.KeyPressed(kb[input::KeyboardAction::kShiftUp])) shiftRequest = 1;
            if (window.KeyPressed(kb[input::KeyboardAction::kShiftDown])) shiftRequest = -1;
            if (enter) enterPressedForShell = 0x200; // X: the shell's results wait (0x8002A700)
        }
        if (leave) break;
        if (online && enter) {
            if (online->Complete()) { result.exit = RaceExit::kNetworkNext; break; }
            online->ToggleReady();
        }
        if (online && window.KeyPressed(keys::kF8)) online->Reconnect();

        sim::PadRecord pad{}; // the keyboard: a digital record like the original's from the buttons
        pad.throttle = (window.KeyHeld(kb[input::KeyboardAction::kAccelerate]) || (config.drive && !config.shotPath.empty())) ? 1 : 0;
        pad.brake = window.KeyHeld(kb[input::KeyboardAction::kBrake]) ? 1 : 0;
        pad.steer = int16_t((window.KeyHeld(kb[input::KeyboardAction::kLeft]) ? 2 : 0) - (window.KeyHeld(kb[input::KeyboardAction::kRight]) ? 2 : 0));
        pad.handbrake = window.KeyHeld(kb[input::KeyboardAction::kHandbrake]) ? 1 : 0;
        pad.reverse = window.KeyHeld(kb[input::KeyboardAction::kReverse]) ? 1 : 0;
        pad.shift = int8_t(shiftRequest);

        // Simulation at the original's 30 Hz, decoupled from the render rate. Screenshot and scripted runs lock two
        // render frames per step so that they are reproducible.
        const auto now = Clock::now();
        const auto fieldTime = window.NextField(); // this field's scheduled start (the display frame rate's time base)
        const bool deterministic = config.deterministic || !config.shotPath.empty();
        if (replaying && replayOver()) { // the stream ran out (0x800A8D68): the replay is over
            if (!replayEndLogged) std::printf("replay: end of the stream after %d steps\n", steps);
            replayEndLogged = true;
            if (config.replayEndLeaves && (config.replay || config.ghostReplay || config.sessionReplay)) { // the title's replay theater: back to the theater
                result.exit = RaceExit::kFinished;
                result.steps = steps;
                exitFade = config.exitFade; // the same exit fade as after Start (title_attract.h)
                break;
            }
            if (flow && endReplay()) {
                result.steps = std::max(result.steps, steps);
                break;
            }
        }
        // The logical pad of player 1 (the recorder's input, 0x80013C90): the keyboard's driving map.
        LogicalPad keyboardPad = input::KeyboardDrivingPad(kb, [&](int key) { return window.KeyHeld(key); });
        if (pad.throttle) keyboardPad.buttons |= kPadThrottle;
        replayDriver.pad = keyboardPad;
        if (raceAudio) {
            raceAudio->SetPaused(phase != Phase::kRacing || (replaying && replayOver()));
            raceAudio->SetDriving(phase == Phase::kRacing && !(replaying && replayOver()) && (!online || online->Active()));
        }
        if (online) {
            accumulator = online->CanPredict() ? stepSeconds * 4 : 0;
            if (!online->Active()) window.Input().Wheel().Stop();
        } else if (phase != Phase::kRacing || (replaying && replayOver())) {
            window.Input().Wheel().Stop();
            accumulator = 0;
        } else if (highRate) { // one step on every second field of the paced clock (the display frame rate's time base)
            if (frame % 2 == 0) accumulator = stepSeconds;
        } else if (!deterministic) {
            accumulator += std::chrono::duration<double>(now - lastTime).count();
            if (accumulator > stepSeconds * 4) accumulator = stepSeconds * 4;
        } else if (!window.Pacing()) { // --fast scripted runs: four steps per presented frame (still reproducible)
            accumulator = stepSeconds * 4;
        } else if (frame % 2 == 0) {
            accumulator = stepSeconds;
        }
        lastTime = now;
        // Outside the race (panels, pause) what the pad did is not kept for the next race frame.
        if (phase != Phase::kRacing) input::SnapshotTracker(padObject.data() + padobj::kTracker, padScratch.data());
        uint32_t padLogicalHeld = 0; // the pad's logical held buttons of the last race frame (camera look-back)
        const int stepsAtField = steps;
        while (accumulator >= stepSeconds && (!online || online->CanPredict())) {
            accumulator -= stepSeconds;
            // 0x80014BB4: player 1's logical pad of this race frame (the key table of the controller's type), merged with the
            // keyboard's (ours): buttons or-ed; a function the keyboard drives digitally in this frame drops the pad's axis.
            {
                const std::array<uint8_t, 4 * input::pad_block::kTableSize> tables = keyTablesFor(replaying ? window.Pad() : window.RacePad());
                input::BuildRaceLogical(padObject.data(), tables.data());
                auto u16 = [&](uint32_t o) { return uint16_t(padObject[o] | padObject[o + 1] << 8); };
                auto u32 = [&](uint32_t o) { return uint32_t(u16(o) | uint32_t(u16(o + 2)) << 16); };
                padLogicalHeld = u32(padobj::kLogical);
                uint32_t logicalPressed = u32(padobj::kLogical + 4), genericPressed = u32(padobj::kSnapshot + 4);
                LogicalPad merged;
                merged.buttons = keyboardPad.buttons | (padLogicalHeld & 0x43Fu); // driving functions 0..5 and the stick curve (0x400)
                merged.analog = uint16_t(u16(padobj::kAnalogFlags) & 0xD);
                if (keyboardPad.buttons & (kPadLeft | kPadRight)) merged.analog &= 0xFFFEu;
                if (keyboardPad.buttons & kPadThrottle) merged.analog &= 0xFFFBu;
                if (keyboardPad.buttons & kPadBrake) merged.analog &= 0xFFF7u;
                merged.steerAxis = u16(padobj::kValues + 0);
                merged.throttle = u16(padobj::kValues + 4);
                merged.brake = u16(padobj::kValues + 6);
                if (!replaying && window.XrPaced() && !window.SeparateVrInput()) {
                    const auto& bindings = OverlayControlBindings();
                    gt2::vr::ApplyControlBindings(merged,padLogicalHeld,window.Pad(),bindings);
                    logicalPressed = padLogicalHeld & ~vrControlsHeld;
                    vrControlsHeld = padLogicalHeld;
                    if (OverlayRightStickPedals()) gt2::vr::ApplyRightStickPedals(merged, window.Pad());
                    vrBrakeReverse.Apply(merged,race.CarAt(localCar).body.forwardSpeed / 4096.f,!activeOptions.manual && bindings.brakeReverse);
                }
                if (!replaying && (!VrMode() || window.SeparateVrInput())) {
                    const auto& bindings = OverlayDesktopBindings();
                    if (OverlayDesktopCustomBindings() && window.RacePad().type != input::kTypeNone) {
                        gt2::vr::ApplyDesktopControlBindings(merged,padLogicalHeld,window.RacePad(),bindings);
                        if (!window.SeparateVrInput()) {
                            logicalPressed = padLogicalHeld & ~vrControlsHeld;
                            vrControlsHeld = padLogicalHeld;
                        }
                        merged.buttons |= keyboardPad.buttons;
                        if (keyboardPad.buttons & (kPadLeft|kPadRight)) merged.analog &= ~1u;
                        if (keyboardPad.buttons & kPadThrottle) merged.analog &= ~4u;
                        if (keyboardPad.buttons & kPadBrake) merged.analog &= ~8u;
                    }
                    if (OverlayRightStickPedals()) gt2::vr::ApplyRightStickPedals(merged, window.RacePad());
                    if (window.SeparateVrInput()) {
                        const auto& raw=window.VrPad();
                        LogicalPad touch;
                        uint32_t touchHeld=0;
                        if (raw.type != input::kTypeNone) {
                            touch.analog=1;
                            touch.steerAxis=input::DualShockAxis(raw.analog[2]);
                            touch.buttons=kPadStickCurve;
                            gt2::vr::ApplyControlBindings(touch,touchHeld,raw,OverlayControlBindings());
                        }
                        gt2::vr::MergeDrivingInput(merged,padLogicalHeld,touch,touchHeld);
                        logicalPressed=padLogicalHeld & ~vrControlsHeld;
                        vrControlsHeld=padLogicalHeld;
                    }
                    const bool reverseEnabled=bindings.brakeReverse || (window.SeparateVrInput() && OverlayControlBindings().brakeReverse);
                    vrBrakeReverse.Apply(merged,race.CarAt(localCar).body.forwardSpeed / 4096.f,!activeOptions.manual && reverseEnabled);
                }
                float physicalSteer = 0;
                if (!replaying && window.PhysicalSteering(physicalSteer)) {
                    merged.analog |= 1;
                    merged.buttons &= ~(kPadLeft | kPadRight | kPadStickCurve);
                    merged.fineSteering = true;
                    const float steer = std::clamp(physicalSteer,-1.f,1.f);
                    merged.steerAxis = uint16_t(std::lround(2048 + steer*(steer < 0 ? 2048 : 2047)));
                }
                if (!OverlayDesktopCustomBindings()) gt2::vr::ApplyDpadSteering(merged, window.RacePad());
                PreferDigitalSteering(merged); // the D-pad overrides an analogue stick that still has its axis flag
                replayDriver.pad = merged;
                if (!replaying && (logicalPressed & camera::kButtonView)) cameraPressed = true; // the view button (R1 by default; not read in replays)
                // the replay controls read the generic pad (0x800109FC with pad + 0x6C): Circle / Square / Cross, Up / Down, Triangle,
                // L1 / R1
                if (replaying) {
                    if(VrMode()) genericPressed &= ~(input::generic::kSquare | input::generic::kR1);
                    replayButtons |= genericPressed & (0xE00u | 0x100u | 0x1010u | 0x3u);
                }
                if (!replaying) pad = PadOfFrame(FrameOfPad(merged), replayDriver.pedalTable);
            }
            pads[localCar] = pad;
            replayDriver.pad.buttons &= ~(kPadShiftUp | kPadShiftDown);
            replayDriver.pad.buttons |= padLogicalHeld & (kPadShiftUp | kPadShiftDown); // the pad's shift buttons (held, as the original records them)
            if (shiftRequest > 0) replayDriver.pad.buttons |= kPadShiftUp;
            if (shiftRequest < 0) replayDriver.pad.buttons |= kPadShiftDown;
            if (!replaying) {
                input::wheel::Apply(input::wheel::Config(), window.Input().Wheel().Current(), replayDriver.pad);
                input::wheel::ApplyRaceTransmission(replayDriver.pad, race.CarAt(localCar).body.transmissionMode == 1, race.CarAt(localCar).body.gear);
                wheelDrivingAids.Apply(replayDriver.pad, race.CarAt(localCar).body, input::wheel::Config());
                if (replayDriver.pad.wheel) pads[localCar] = PadOfFrame(FrameOfPad(replayDriver.pad), replayDriver.pedalTable);
            }
            if (online) {
                pads[localCar] = PadOfFrame(FrameOfPad(replayDriver.pad), replayDriver.pedalTable);
                const uint32_t held = replayDriver.pad.buttons & (kPadShiftUp | kPadShiftDown);
                const uint32_t edge = held & ~onlineShiftHeld;
                onlineShiftHeld = held;
                pads[localCar].shift = int8_t(int(bool(edge & kPadShiftUp)) - int(bool(edge & kPadShiftDown)));
                if (shiftRequest) pads[localCar].shift = int8_t(shiftRequest);
                if (!window.Focused() && !window.Scripted()) pads[localCar] = sim::PadRecord{.flags = 7, .brake = 4096};
            }
            if (interpolating) { // what the renderer reads of the state before this step (copies; frame_interp.h)
                previous.valid = true;
                previous.poses.resize(race.CarCount());
                for (size_t i = 0; i < race.CarCount(); i++) previous.poses[i] = displayedPose(i);
                previous.groundPoses.resize(race.CarCount());
                for (size_t i = 0; i < race.CarCount(); i++) previous.groundPoses[i] = displayedGround(i);
                previous.camera = ride.View(raceCamera.Camera());
                previousFlyover = cameraHold()>=120;
                previous.smoke = smoke;
                const sim::CarBody& b = race.CarAt(localCar).body;
                previous.rpm = b.engineRpm;
                previous.speedReadout = b.speedReadout;
                previous.steerAngle = b.steerAngle;
                previous.boost = b.intakeLoad;
                previous.throttle = b.throttle;
                previous.brake = b.brake;
                previous.steerInput = b.steerInput;
                previous.clock = race.RaceClock();
                previous.wheels.resize(race.CarCount());
                for (size_t i = 0; i < race.CarCount(); i++) previous.wheels[i] = wheelState(i);
            }
            if (particles) { smoke.Update(); debris.Update(); } // 0x80016978 from BeginFrame, before the physics of the frame
            const uint32_t buttons[2] = {enterPressedForShell, enterPressedForShell};
            if (online) {
                if(std::getenv("GT2_EMOTE_INPUT_AUDIT")) {
                    const auto& p=pads[localCar];
                    std::printf("emote-input: field %d wheel %d steer %d throttle %u brake %u shift %d handbrake %u\n",window.Field(),int(emoteWheel),p.steer,p.throttle,p.brake,int(p.shift),unsigned(p.handbrake));
                    const auto& raw=window.RacePad();const auto& binding=OverlayDesktopBindings();
                    std::printf("emote-raw: field %d buttons %u axes %u %u %u %u triggers %u %u steering %d custom %d\n",window.Field(),unsigned(raw.buttons),unsigned(raw.analog[0]),unsigned(raw.analog[1]),unsigned(raw.analog[2]),unsigned(raw.analog[3]),unsigned(raw.pressureR2),unsigned(raw.pressureL2),binding.steeringStick,int(OverlayDesktopCustomBindings()));
                }
                online->Predict(pads[localCar]);
            }
            else {
                while (replaying && nextChange < playback.size() && playback[nextChange].step == steps) {
                    AttachNativeRace(race, disc, vol, data, playback[nextChange++].mode, true);
                    nativeRaceUsed |= race.HasExternalDynamics();
                }
                race.Step(pads.data(), buttons);
                // The step's impacts: one dent per event, its strength scaled to the depth cap (impact_events.h: car-local
                // axes), plus one white smoke puff and a handful of dark shards at the first strong event of each car.
                if (visualDamageEnabled)
                    for (size_t i = 0; i < damage.size(); i++) {
                        bool smoked = false;
                        SmokePool::CarInput pose;
                        for (const auto& e : sim::ImpactEventsOf(race.CarAt(i).body, race.Contact(), int(i))) {
                            damage[i].Add({e.point, e.normal, e.strength * gt2::VisualDamage::kDentDepthCap});
                            if (!visualDamageEnabled || smoked || e.strength < gt2::kImpactSmokeStrength) continue;
                            pose = SmokePose(race, i);
                            smoked = true;
                            if (particles) smoke.SpawnAt(pose, e.point.data(), kTyreSmokeKind, gt2::ImpactSmokeIntensity(e.strength));
                            float world[3];
                            SmokePool::WorldPoint(pose, e.point.data(), world);
                            debris.Spawn(world, e.strength);
                        }
                    }
            }
            wheelShiftHint.Tick(race.WheelDirectionBlocked(localCar), race.CarAt(localCar).body.gear, !replaying && phase == Phase::kRacing);
            {
                const auto& b = race.CarAt(localCar).body;
                window.Input().Wheel().Feedback(WheelFeedbackOf(b),
                    !replaying && phase == Phase::kRacing && b.raceState == 0);
            }
            if (!replaying) wheelTrace.Sample(window.Input().Wheel(), pads[localCar], race.CarAt(localCar).body, steps, race.WheelDirectionBlocked(localCar));
            enterPressedForShell = 0;
            { // the camera after the tick (0x80015B64: 0x8003EBF0, then 0x800100F4)
                camera::CameraPad cameraPad;
                if (cameraPressed) {
                    if (!replaying && data.constants.flag800A951C == 0 && !config.oldCamera) {
                        selectedView = (selectedView + 1) % 5;
                        raceCamera.SetPosition(ObjectPositionOfView(selectedView, config.oldCamera));
                        RememberRaceView(selectedView);
                        previous.valid = false;
                        ride.Reset();
                        std::printf("camera: selected view %d\n", selectedView);
                    } else cameraPad.pressed |= camera::kButtonView;
                    cameraPad.replayPressed |= 0x800; // replays: the replay camera mode
                }
                cameraPad.replayPressed |= replayButtons;
                if (replaying && (cameraPad.replayPressed & input::generic::kSquare)) {
                    cameraPad.replayPressed &= ~input::generic::kSquare;
                    cameraPad.replayPressed |= camera::kCycleReplayView;
                }
                replayButtons = 0;
                if (config.lookBack || window.KeyHeld(kb[input::KeyboardAction::kLookBack]) || (padLogicalHeld & camera::kButtonLookBack) || (!replaying && window.Input().Wheel().Current().held[input::wheel::LookBack])) cameraPad.held |= camera::kButtonLookBack;
                raceCamera.Update(race, cameraPad);
                const auto& live = raceCamera.Camera();
                if (config.oldCamera || replaying || data.constants.flag800A951C || race.HoldFrames() ||
                    live.external || live.target != localCar)
                    ride.Reset();
                else {
                    const auto& body = race.CarAt(localCar).body;
                    fittedWheels = race.Wheels(localCar);
                    auto wheels = rawWheelModels(localCar, carSlot, -1, fittedWheels);
                    float model[16];
                    const auto rawPose = race.Pose(localCar);
                    ride.Step(rawPose, live, (body.contactFlags & 3) != 0, [&](sim::CarPose& fitted) {
                        ModelMatrix(fitted, model);
                        FitRaceCarRoadContact(assets, carSlot, race.Course(), uint16_t(body.chunkIndex), model, wheels, &body);
                        for (int k = 0; k < 3; ++k)
                            fitted.worldPosition[k] = int32_t(std::lround(model[12+k] * 65536.0));
                    });
                    // Keep tyre contacts fixed as the suspension rebounds above the stop.
                    const float dy = model[5] > .5f ? (model[13] - ride.Body(rawPose).worldPosition[1] / 65536.f) / model[5] : 0.f;
                    for (size_t w = 0; w < wheels.size(); ++w)
                        fittedWheels[w].verticalOffset = int16_t(std::clamp(std::lround((wheels[w][13] + dy) * 4096.f), -32768L, 32767L));
                }
                cameraPressed = false;
                // game mode 6 replays: the lap step the controls wrote (car + 0x21), read by 0x80013EF0 at the next tick
                if (const int8_t step = raceCamera.TakeLapStep(0); step != 0 && data.shell.ghost) data.shell.ghost->replayLapStep = step;
            }
            if (particles) // 0x800133F0 per car after the physics (frame driver 0x8003EBF0)
                for (size_t i = 0; i < race.CarCount() && i < smokeWheelZ.size(); i++) smoke.SpawnFromCar(SmokeInput(race, i, smokeWheelZ[i]));
            { // the tail of 0x800133F0 for the player's car: the motors of the next polls (vibration option: pad block + 0x2C)
                const sim::Car& car = race.CarAt(localCar);
                input::VibrationSource v;
                v.demo = data.constants.flag800A951C != 0 || replaying;
                v.padSlot = car.padSlot;
                v.vibrationOff = padBlock[input::pad_block::kVibrationOff];
                v.finishTime = car.finishTime;
                v.word760 = car.body.word760;
                v.loadLevel = car.body.loadSoundLevel;
                v.impactFlag = car.body.impactSoundFlag;
                input::FeedVibration(padObject.data(), v);
            }
            shiftRequest = 0;
            pad.shift = 0;
            steps++;
            stepsSinceListener++;
            if (raceAudio) raceAudio->SetEngineMode(engineAudioMode);
            if (raceAudio && listenerValid) {
                // The player's car volume gains: live races only, replays and the attract demo keep the original mix.
                raceAudio->SetPlayerGainEnabled(gt2::pc::carSoundGain && !replaying && !config.attractShell && data.constants.flag800A951C == 0);
                raceAudio->Step(race, listener, config.attractShell);
            }
            stepMusic();
            if (steps % 30 == 0) PrintTelemetry(race, localCar, steps);
            if (steps % 30 == 0 && window.Pad().type != input::kTypeNone) { // the controller's share (0x80013C90's frame -> the pad record)
                const ReplayFrame& f = replayDriver.lastFrame;
                auto s16 = [&](uint32_t o) { return int16_t(uint16_t(padObject[o] | padObject[o + 1] << 8)); };
                std::printf("pad: frame flags %X buttons %02X steer axis %u throttle %u brake %u -> steer %d throttle %u brake %u; motors large %d small %d\n",
                            unsigned(f.flags), unsigned(f.buttons), unsigned(f.steer), unsigned(f.throttle), unsigned(f.brake), int(pad.steer),
                            unsigned(pad.throttle), unsigned(pad.brake), s16(padobj::kVibration + 2) >> 4, s16(padobj::kVibration + 4) >> 4);
            }
            if (particles && steps % 30 == 0 && smoke.ActiveCount() != 0 && !flow) std::printf("tyre smoke: %zu sprites\n", smoke.ActiveCount());
            // The race is over for the player once the shell flagged the finish (body + 0x6FC); the standings
            // are printed once, the cars keep driving their cool-down lap.
            if (!online && !standingsPrinted && race.CarAt(localCar).body.finishFlag != 0) {
                PrintStandings(race, shellLog, data.carIds);
                standingsPrinted = true;
            }
            // The flow: the shell ended the race task (0x8002A700 after the finish and the results wait).
            if (!replaying && replayDriver.mode == ReplayDriver::Mode::kRecord && replayDriver.stream.Ended()) writeReplay(); // recorded to its end (300 / 60 fields after the finish)
            if (flow && !replaying && (race.RaceTaskOver() || exitAfterFinish) && race.CarAt(localCar).body.finishFlag != 0) {
                const bool skipFinishReplay = exitAfterFinish;
                exitAfterFinish = false;
                const sim::RaceShellState& s = race.Shell().State();
                result.finished = true;
                result.steps = steps;
                result.position = s.finishPosition;
                result.licenseResult = s.licenseResult;
                result.licenseTime = s.licenseTime;
                result.finishTime = s.results[0].finishTime;
                result.bestLap = s.results[0].count > 0 ? s.results[0].best.time : -1;
                result.lapTimes.clear();
                for (int i = 0; i < s.results[0].count && i < 10; i++) result.lapTimes.push_back(uint32_t(s.results[0].laps[i].time));
                result.lapNumber = s.results[0].lapNumber;
                result.playerResults = s.results[0];
                result.newRecord = s.newRecord;
                result.positionsAtPlayerFinish = shellLog.positionsAtPlayerFinish;
                result.orderPosition = 0;
                for (size_t i = 0; i < race.CarCount(); i++)
                    if (race.RaceOrder()[i] == 0) result.orderPosition = int32_t(i + 1);
                PrintPlayerResults(race);
                racedOnce = true;
                accumulator = 0;
                if (flow && flow->mapDemo) { // the map's Demo: the race demonstration ended, back to the GT-mode map (nothing applied)
                    result.exit = RaceExit::kFinished;
                    break;
                }
                if (overlayMenus || flow->replayBeforeExit) { // 0x80017964: flag 0x800A8D68 < 2 -> M+0x240 / + 0x241 = 1, the replay at once (state 11 -> 12)
                    keepRace();
                    if (lastNative) result.sessionReplay = {lastStream, lastPhysics};
                    else result.recordedStream = lastStream;
                    result.playerDirt = uint16_t(int32_t(race.CarAt(localCar).body.dirtiness << 12) / 600000); // 0x800131AC -> 0x801DE8B8
                    if (flow->raceEnded) flow->raceEnded(result);                                        // 0x80017964
                    const bool skipReplay = skipFinishReplay || gt2::pc::skipRaceReplays || lastStream.empty(); // ours: the menu / post-race views without the replay
                    if (flow->licenceMenu || flow->machineTest) { // the machine test: 0x80017200 after the replay (M + 0x5D1)
                        if (skipReplay) {
                            // 0x8001736C -> 0x8004E104 applied at once: the record / NEW RECORD, then the menu (as state 13 -> 6)
                            if (flow->machineTest && musicPlayer) musicPlayer->Stop();
                            resultLines = flow->finished ? flow->finished(result) : std::vector<std::string>{};
                            selectRace(lastTestRun);
                            resetRace(); // the menu's next Start builds from a fresh race (the replay did this)
                            backToPreRaceMenu();
                        } else {
                            pendingLicence = result; // applied after the replay (0x8001736C -> 0x8004E104)
                            playLast(AfterReplay::kLicenceResult);
                        }
                    } else {
                        resultLines = flow->finished ? flow->finished(result) : std::vector<std::string>{};
                        if (skipReplay) {
                            if (testRun) { // a Test Run goes back to the event menu (as state 13 -> 6)
                                selectRace(lastTestRun);
                                resetRace();
                                backToPreRaceMenu();
                            } else { // the event race: the post-race views follow (as the replay's end)
                                postRaceLeaves = true;
                                result.exit = RaceExit::kFinished;
                            }
                        } else {
                            playLast(testRun ? AfterReplay::kMenu : AfterReplay::kLeave);
                        }
                    }
                    break;
                }
                resultLines = flow->finished ? flow->finished(result) : std::vector<std::string>{};
                if(flow->callerHandlesResults) {
                    result.exit = RaceExit::kFinished;
                    postRaceLeaves = true;
                } else phase = Phase::kResult;
                break;
            }
        }
        if (postRaceLeaves) break; // the event's post-race views follow (as after the replay)
        if (steps != stepsAtField) stepAnchor = fieldTime;

        // The frame's draw items (the lambda's body keeps the former loop's indentation). `alpha` = how far between the
        // state before the last step (`previous`) and the last step's the frame shows; -1 = the last step as it is (the
        // original's presentation and exactly the former code path). `fieldFrame` = the 60 Hz field's own frame (the
        // listener and the panels' sound tick are updated once per field, not by the in-between frames).
        std::vector<DrawItem> items;
        size_t sceneCount = 0; // items[0, sceneCount) = the 3D scene (the graphics options' scale / MSAA / textures)
        const bool saveLocation = !vrStereo && window.KeyPressed(keys::kF7);
        double lastBuildMs=0;
        auto buildFrame = [&](double alpha, bool fieldFrame) {
        struct BuildTiming { double& ms; Clock::time_point start=Clock::now(); ~BuildTiming(){ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();} } buildTiming{lastBuildMs};
        input::InputCallTimer buildTimer("race scene preparation", 50);
#ifndef __EMSCRIPTEN__
        renderer.BeginFrameUploads(); // prepare on CPU while the preceding GPU frame completes
#endif
        items.clear();
        const bool profilePhases=std::getenv("GT2_PROFILE_BUILD")!=nullptr;
        auto phaseTime=Clock::now();
        auto markPhase=[&](const char* name){if(profilePhases){const auto now=Clock::now();std::printf("build phase %s %.3f ms\n",name,std::chrono::duration<double,std::milli>(now-phaseTime).count());phaseTime=now;}};
        // Every car's slot carries its dents (the ghost's own "ghost:" slot follows in the car loop). A pristine car whose
        // list was never applied keeps its slot untouched, so GT2_DEBUG_DAMAGE's seeded dent shows until a real impact.
        if (visualDamageEnabled)
            for (size_t i = 0; i < damage.size() && i < data.carIds.size(); i++) {
                if (damage[i].Empty() && !damagePushed[i]) continue;
                const int slot = i == localCar ? carSlot : assets.UseCar(data.carIds[i], "race:"+std::to_string(i)+":"+data.carIds[i]);
                if (slot >= 0) {
                    assets.SetCarDamage(slot, damage[i]);
                    // The ghost look's alias slot is only updated while that look is drawn; a repair
                    // on a frame without it must clear the alias too, or damagePushed blocks later
                    // clears and the stale dents show when the ghost look returns.
                    if (damage[i].Empty() && ghostSlots[i] >= 0) assets.SetCarDamage(ghostSlots[i], damage[i]);
                }
            }
        // In VR the frame is built for the eye image, not for the desktop window (they are both 4:3 in the checks).
        const float aspect = stereoActive ? window.StereoAspect() : renderer.AspectRatio();
        const float hudAspect = stereoActive ? 4.0f / 3.0f : aspect;
        // kWorld / kSky items are tagged as they are appended; everything else keeps the default kSpaceScreen (its
        // matrix is the whole world -> clip transform, which is what the desktop path has always produced).
        auto tagSpace = [](std::vector<DrawItem>& list, size_t from, uint32_t space) {
            for (size_t k = from; k < list.size(); k++) list[k].space = space;
        };
        const bool interp = alpha >= 0 && previous.valid && previous.poses.size() == race.CarCount();
        const float at = float(std::clamp(alpha, 0.0, 1.0));
        // Reject distant opponents before fitting tyres and projecting shadows.
        // Only use the side planes. Keep both endpoints of interpolated motion,
        // with room for overhang, suspension travel and a lower shadow receiver.
        const bool testCars = race.Course().Surface().track->heightAwareContacts;
        auto outsideView = [&](size_t i, const float* matrix) {
            if (!testCars || i == localCar) return false;
            const auto pose = race.Pose(i);
            const auto ground = race.VisualPose(i);
            for (float sign : {-1.f, 1.f}) {
                const float x = matrix[3] + sign * matrix[0];
                const float y = matrix[7] + sign * matrix[4];
                const float z = matrix[11] + sign * matrix[8];
                const float edge = matrix[15] + sign * matrix[12] +
                                   10.f * (std::abs(x) + std::abs(z)) + 30.f * std::abs(y);
                auto outside = [&](const auto& p) {
                    const auto& v = p.worldPosition;
                    return x * v[0] + y * v[1] + z * v[2] + edge * 65536.f < -65536.f;
                };
                if (outside(pose) && outside(ground) &&
                    (!interp || (i < previous.groundPoses.size() &&
                                 outside(previous.poses[i]) && outside(previous.groundPoses[i])))) return true;
            }
            return false;
        };
        std::array<bool, sim::kMaxCars> culledCars{};
        double contactMs=0,shadowMs=0;
        using RenderPose=std::pair<std::array<float,16>,std::array<std::array<float,16>,4>>;
        std::map<int,RenderPose> renderPoses;
        auto renderPose = [&](size_t i,int slot)->const RenderPose& {
            auto [it,inserted]=renderPoses.try_emplace(slot);
            if(inserted){const auto before=Clock::now();it->second.second=carRenderPose(i,slot,alpha,it->second.first.data());contactMs+=std::chrono::duration<double,std::milli>(Clock::now()-before).count();}
            return it->second;
        };
        auto carModel = [&](size_t i,float* m,int slot=-1) {
            if(slot<0)slot=i==localCar?carSlot:assets.UseCar(data.carIds[i],"race:"+std::to_string(i)+":"+data.carIds[i]);
            if(slot<0)throw std::runtime_error("race car render slot was not preloaded");
            const auto& pose=renderPose(i,slot);std::copy_n(pose.first.data(),16,m);
#ifdef __ANDROID__
            if(stereoActive && i<renderer.warpFrame.car.size()) {
                renderer.warpFrame.car[i]=gt2view::warp::fromFloat(m);
                if(i==localCar) renderer.warpFrame.local=int(i);
            }
#endif
        };
        auto shadowClip = [&](size_t i, int slot, const float* viewProjection) {
            float ground[16];
            const auto pose = displayedGround(i);
            if (interp && i < previous.groundPoses.size() && !PoseJump(previous.groundPoses[i], pose))
                InterpolatedModelMatrix(previous.groundPoses[i], pose, at, ground);
            else ModelMatrix(pose, ground);
            // Race shadows follow the road pose, not suspension/body pitch. The
            // mesh's menu-space height must be removed before applying this pose.
            GroundShadowMatrix(ground, assets.SlotShadowHeight(slot));
            const auto beforeShadow=Clock::now();
            FitRaceCarRoadShadow(assets,slot,race.Course(),uint16_t(race.CarAt(i).body.chunkIndex),ground);
            shadowMs+=std::chrono::duration<double,std::milli>(Clock::now()-beforeShadow).count();
            std::array<float,16> clip{};
            Multiply(viewProjection, ground, clip.data());
            return clip;
        };
        // The wheels' transforms (car space) as 0x800140A4 / 0x800670F0 build them: the record of 0x800133F0 (-/+ half track,
        // ride reference - travel, the .cdo wheel x) and the angles steer / camber / rolling angle (car_mesh.h WheelModelMatrix);
        // between two steps the angles and the travel are interpolated (the rolling angle the short way round).
        auto wheelModels = [&](size_t i,int slot) { return renderPose(i,slot).second; };
        // Camera: the original's race camera (game/camera), as updated after the last step; --old-camera: gt2game's
        // former chase / bonnet / high camera from the physics pose (debugging only).
        const sim::CarPose pose = race.Pose(localCar);
        const camera::RaceCamera& camLive = ride.View(raceCamera.Camera());
        // A stopped car still has a display-rate chase camera settling by subpixels, which makes one-texel painted
        // lines crawl. Hold the camera exactly while the car is stationary; head tracking and replay cameras are
        // unaffected.
        const bool stationary = !stereoActive && !replaying && race.HoldFrames() == 0 && race.CarAt(localCar).body.forwardSpeed == 0;
        if (stationary) {
            if (!frozen || CameraCut(frozenCam, camLive)) { frozenCam = camLive; frozen = true; }
        } else {
            frozen = false;
        }
        const camera::RaceCamera& cam = frozen ? frozenCam : camLive;
        // What 0x800140A4 reads for the ghost (car 1) in this frame, `c` = the pass's camera (race_shell.h CarDrawRule): the
        // Time Trial's lap ring (mode 6) or a dirt event's recorded opponent (mode 11).
        auto ghostDrawInputs = [&](const camera::RaceCamera& c, bool mirror) {
            sim::CarDrawInputs in;
            const sim::Car& ghostCar = race.CarAt(1);
            in.mirror = mirror;
            in.viewCar = c.target == 1;
            in.viewCarHidden = c.hideTarget != 0;
            if (race.HasGhost()) in.noLap = race.Ghost().ghostPresent ? 0 : race.Ghost().ghostStreamOwned; // car + 0x0F
            in.padSlot = ghostCar.padSlot;
            const sim::CarPose p = race.Pose(1); // car + 0x830: the blended display pose (0x8003F2F0)
            in.dx = int32_t(uint32_t(p.worldPosition[0]) - uint32_t(c.view.t[0]));
            in.dy = int32_t(uint32_t(p.worldPosition[1]) - uint32_t(c.view.t[1]));
            in.dz = int32_t(uint32_t(p.worldPosition[2]) - uint32_t(c.view.t[2]));
            in.gameMode = data.constants.gameMode;
            in.hold = race.Shell().State().hold;
            in.demo = data.constants.flag800A951C;
            in.ghostToggle = ghostToggle;
            in.ghostOption = config.ghostOption;
            for (size_t w = 0; w < 4; w++) in.wheelGround[w] = ghostCar.body.wheels[w].surfaceAttribute; // car + 0x4A1 + w * 0x68
            return in;
        };
        const bool cameraInterp = !frozen && interp && !(vrStereo && previousFlyover!=(cameraHold()>=120)) && !CameraCut(previous.camera, cam); // the camera's output between the two steps
        Vec3 eye{}, cf{}, cs{}, cu{}; // eye, forward, right, up (world, metres)
        float vp[16], model[16];
        float sceneNear = 0.1f; // the near plane vp projected with (the depth of field focus decodes the scene depth with it)
        double projectionDistance = kProjectionDistance; // the view's H on the 320 x 240 frame (scenery LOD, smoke size)
        int cameraChunk = -1;                              // the chunk whose render list is drawn (camera + 0xA0)
        int hiddenCar = -1;                                // camera + 0x108: the followed car is not drawn (driver view)
        assets.SetGt4Enabled(OverlayGt4ModelSet());
        const auto& cockpitFit = assets.SlotCockpitFit(carSlot);
        const bool inCockpit = cockpitFit.valid && CockpitShown(cam, selectedView == 0, replaying || data.constants.flag800A951C != 0, config.oldCamera, cameraHold(), uint8_t(localCar));
        if (!config.oldCamera) {
            camera::CameraProjection p = cameraInterp ? InterpolatedProjection(previous.camera, cam, at) : camera::ProjectionOf(cam);
            if (inCockpit) {
                float cockpitModel[16];
                carModel(localCar, cockpitModel);
                PlaceCockpitEye(p, cockpitModel, cockpitFit, OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)), !stereoActive);
                if (!stereoActive) FrameDesktopCockpit(p);
            } else if (hoodRides(cam)) {
                float hoodModel[16];
                carModel(localCar, hoodModel);
                PlaceHoodEye(p, hoodModel);
            }
            eye = {p.eye[0], p.eye[1], p.eye[2]};
            cf = {p.forward[0], p.forward[1], p.forward[2]};
            cs = {p.right[0], p.right[1], p.right[2]};
            cu = {p.up[0], p.up[1], p.up[2]};
            if (inCockpit) { ClipMatrixOf(p, aspect, 0.03f, vp); sceneNear = 0.03f; }
            else if (cameraInterp || hoodRides(cam)) ClipMatrixOf(p, aspect, 0.1f, vp);
            else camera::ClipMatrix(cam, aspect, 0.1f, vp); // the original's vertical field of view, widened for the aspect
            projectionDistance = p.H;
            cameraChunk = cam.chunk;
            if (cam.hideTarget) hiddenCar = cam.target;
            // the listener for the next simulation steps: camera + 0xB8 / 0xD8 / 0xEC / 0xF4 / 0x10B / 0x10A / 0x10C
            if (fieldFrame) {
                for (int k = 0; k < 3; k++) {
                    listener.position[k] = p.eye[k];
                    listener.velocity[k] = float(cam.velocity[k] / 65536.0);
                    listener.axisSide[k] = float(cam.backAxis[k]) / 4096.0f;
                    listener.axisRight[k] = float(cam.rightAxis[k]) / 4096.0f;
                }
                listener.inCarView = cam.external == 0;
                listener.inCarViewAlt = cam.inCarSound != 0;
                listener.focusedCar = cam.target;
                listenerValid = true;
            }
            if (stereoActive) {
                // VR: the list is built around the rig's mid eye (world - refEye), and the renderer turns it into
                // each eye's clip space. The camera of the CPU work is that mid eye, not the original camera's.
                eye = {rigView.refEye[0], rigView.refEye[1], rigView.refEye[2]};
                if (fieldFrame) for (int k = 0; k < 3; ++k) listener.position[k] = rigView.refEye[k];
                cs = {rigView.right[0], rigView.right[1], rigView.right[2]};
                cu = {rigView.up[0], rigView.up[1], rigView.up[2]};
                cf = {rigView.forward[0], rigView.forward[1], rigView.forward[2]};
                std::fill(vp, vp + 16, 0.0f);
                vp[0] = vp[5] = vp[10] = vp[15] = 1.0f;
                vp[12] = -eye.x;
                vp[13] = -eye.y;
                vp[14] = -eye.z;
            }
        } else {
            const Vec3 position = Position(pose);
            const Vec3 f3 = Forward(pose);
            const Vec3 f = Normalize({f3.x, 0, f3.z});
            const Vec3 up = Normalize({pose.rotation[0][1] / 4096.0f, pose.rotation[1][1] / 4096.0f, pose.rotation[2][1] / 4096.0f});
            Vec3 target;
            if (cameraMode == 0) { eye = position - f * 6.5f + Vec3{0, 2.3f, 0}; target = position + f * 4.0f + Vec3{0, 0.9f, 0}; }
            else if (cameraMode == 1) { eye = position + f3 * 0.6f + up * 1.05f; target = eye + f3 * 10.0f; }
            else { eye = position - f * 18.0f + Vec3{0, 12.0f, 0}; target = position; }
            cf = Normalize(target - eye);
            cs = Normalize(Cross(cf, {0, 1, 0}));
            cu = Cross(cs, cf);
            ViewProjection(eye, target, aspect, vp);
            sceneNear = 0.2f;
            // the listener for the next simulation steps: this camera (velocity per 30 Hz step from the eye's motion)
            if (fieldFrame) {
            const Vec3 motion = listenerValid && stepsSinceListener > 0 ? (eye - listenerEye) * (1.0f / float(stepsSinceListener)) : Vec3{0, 0, 0};
            listener.position[0] = eye.x; listener.position[1] = eye.y; listener.position[2] = eye.z;
            listener.velocity[0] = motion.x; listener.velocity[1] = motion.y; listener.velocity[2] = motion.z;
            listener.axisRight[0] = cs.x; listener.axisRight[1] = cs.y; listener.axisRight[2] = cs.z;
            listener.axisSide[0] = cf.x; listener.axisSide[1] = cf.y; listener.axisSide[2] = cf.z;
            listener.inCarView = cameraMode == 1;
            listener.inCarViewAlt = false;
            listener.focusedCar = int(localCar);
            listenerEye = eye;
            listenerValid = true;
            }
        }
        if (fieldFrame) stepsSinceListener = 0;
        carModel(localCar, model);
        const std::array<std::array<float, 3>, 3> cameraAxes = stereoActive ?
            std::array<std::array<float,3>,3>{{{model[0],model[1],model[2]},{-model[4],-model[5],-model[6]},{-model[8],-model[9],-model[10]}}} :
            std::array<std::array<float,3>,3>{{{cs.x,cs.y,cs.z},{-cu.x,-cu.y,-cu.z},{cf.x,cf.y,cf.z}}}; // rows right, down, forward
        markPhase("camera");
        if(OverlayGt4ModelSet() || gt2::modernCarReflections)assets.UpdatePaintProbe({model[12],model[13]+.8f,model[14]},stereoActive);
        markPhase("paint-probe");
        // Backdrop around the camera (opaque dome + ground fill first, blended layers last), course, car.
        float backdropModel[16], backdropMvp[16];
        const float eyeArray[3] = {eye.x, eye.y, eye.z};
        SceneAssets::BackdropModel(eyeArray, backdropModel);
        Multiply(vp, backdropModel, backdropMvp);
        std::vector<DrawItem> blended;
        const size_t skyFirst = items.size();
        assets.AppendBackdropItems(items, blended, backdropMvp);
        tagSpace(items, skyFirst, kSpaceSky); // the backdrop sits at infinity: no parallax between the eyes
        tagSpace(blended, 0, kSpaceSky);
        const size_t worldFirst = items.size(), worldBlendedFirst = blended.size();
        const auto fit = assets.PlayerLamps(carSlot);
        const int workingLamps = breakLamps ? assets.WorkingLamps(carSlot) : 3;
        assets.SetPlayerLampMask(carSlot,pc::lampGlow && !headlights ? 0 : workingLamps,pc::lampGlow);
        { // the course as the original selects it (render list of the camera chunk, scenery masks and LODs, billboards)
            SceneAssets::TrackView view;
            view.eye = {eye.x, eye.y, eye.z};
            view.positionalBillboards = stereoActive;
            view.stereo = stereoActive;
            view.stereoWorldVP = stereoActive ? rigView.worldVP : nullptr;
            view.right = {cs.x, cs.y, cs.z};
            view.forward = {cf.x, cf.y, cf.z};
            view.projectionDistance = projectionDistance;
            view.fullDetail = !config.raceDetail;
            view.maxDetail = config.maxDetail || graphics.maxDetail;
            view.cameraChunk = cameraChunk;
            view.extendedDistance = float(graphics.drawDistance); // 0 = the render list only (the original)
            if (saveLocation && fieldFrame) {
                try {
                    const auto dir = gt2::os::SavesDir() / "race-captures" /
                        ("capture-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
                    std::filesystem::create_directories(dir.parent_path());
                    if (!std::filesystem::create_directory(dir)) throw std::runtime_error("capture name in use");
                    std::ofstream file;
                    file.exceptions(std::ios::failbit | std::ios::badbit);
                    file.open(dir / "camera.txt");
                    file << std::setprecision(std::numeric_limits<double>::max_digits10)
                         << "GT2-RACE-CAMERA 1\ntrack " << trackName << "\ncar " << carId
                         << "\nstep " << steps << "\naspect " << aspect << "\nchunk " << cameraChunk
                         << "\nprojectionDistance " << projectionDistance << "\nfullDetail " << view.fullDetail
                         << "\nmaxDetail " << view.maxDetail << "\nextendedDistance " << view.extendedDistance
                         << "\ngenerated " << gt2::generated::enabled << "\ncategories " << gt2::generated::categories
                         << "\nupscale " << gt2::hd::Enabled() << "\neye " << eye.x << ' ' << eye.y << ' ' << eye.z
                         << "\nforward " << cf.x << ' ' << cf.y << ' ' << cf.z
                         << "\nright " << cs.x << ' ' << cs.y << ' ' << cs.z
                         << "\ncarPosition " << model[12] << ' ' << model[13] << ' ' << model[14] << "\nworldVP";
                    for (float value : vp) file << ' ' << value;
                    file << '\n';
                    file.close();
                    std::printf("F7 camera saved: %s\n", dir.string().c_str());
                    if (!nativeRaceUsed && !replaying && replayDriver.stream.Frames() > 0) {
                        ReplayStream recorded = replayDriver.stream;
                        recorded.End(false);
                        const auto replay = BuildReplayFile(vol, data, race.CarCount(), activeOptions, recorded);
                        if (!WriteReplayOut((dir / "race.gmr").string(), replay, data.params.empty() ? nullptr : &data.params[0], disc))
                            throw std::runtime_error("could not write replay");
                    }
                } catch (const std::exception& e) { std::fprintf(stderr, "F7 capture: %s\n", e.what()); }
            }
            assets.SetCoursePreparation(graphics.staticCourseCache);
            assets.SetCourseBatching(graphics.staticCourseCache);
            const auto solidStart = items.size(), blendStart = blended.size();
            assets.AppendTrackItems(items, blended, vp, view);
            renderer.headlights = {};
            if (headlights && workingLamps) {
                renderer.headlights.lamps = {fit.offset,fit.height,fit.nose,float(workingLamps)};
                std::copy_n(model, 16, renderer.lightModel.begin());
                for (size_t j=solidStart; j<items.size(); ++j) items[j].headlightReceiver=true;
                for (size_t j=blendStart; j<blended.size(); ++j) blended[j].headlightReceiver=true;
            }
        }
        AppendCourseObjects(assets, items, vp, courseObjects); // a mod course's glTF objects (mod_scene.h)
        float carMvp[16];
        float carClip[2][16]{};
        if (stereoActive && testCars)
            for (int e=0;e<2;++e) Multiply(rigView.worldVP[e],vp,carClip[e]);
        Multiply(vp, model, carMvp);
        std::array<float,16> controlsFrame{};
        std::array<float,16> controlsLocal{};
        if (inCockpit) {
            const auto& vr=VrOptionsInUse();
            controlsLocal=CockpitControlsLocal(cockpitFit,OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)),vr.worldScale,vr.seat);
            Multiply(carMvp,controlsLocal.data(),controlsFrame.data());
        }
        window.SetCockpitWheelCenter(std::nullopt);
        const size_t cockpitFirst=items.size();
        if (inCockpit) {
            const auto& body = race.CarAt(localCar).body;
            const uint32_t paint = data.paints.empty() ? 0u : data.paints[localCar];
            assets.UpdateCockpitReflection(carSlot, model, cameraAxes);
            const auto seatedWheels=wheelModels(localCar,carSlot);
            const bool virtualWheel = vrStereo && OverlayDrivingSettings().mode == 1;
            const bool decorativeWheel=OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).steeringWheel;
            assets.AppendCockpitBodyItems(items, carSlot, carMvp, paint, &seatedWheels,virtualWheel || decorativeWheel,body.brake > 0 ? 1u : 0u,
                OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).clearGlass);
            const bool blendInstruments = interp && !PoseJump(previous.poses[localCar], race.Pose(localCar));
            const float steer = float(blendInstruments ? LerpInt(previous.steerAngle, body.steerAngle, at) : body.steerAngle);
            const float turn = body.steerLock ? std::clamp(steer / float(body.steerLock), -1.f, 1.f) : 0.f;
            const float degrees = window.Input().Wheel().Current().ready ? float(input::wheel::Config().steeringGeometry.wheelDegrees) : 360.f;
            const float rpm = float(blendInstruments ? LerpInt(previous.rpm, body.engineRpm, at) : body.engineRpm);
            const float speed = float(blendInstruments ? LerpInt(previous.speedReadout, body.speedReadout, at) : body.speedReadout) * .01609344f;
            float authoredWheelAngle=turn * degrees * .00872664626f;
            if(virtualWheel && assets.HasAuthoredCar(carSlot))window.PhysicalWheelAngle(authoredWheelAngle);
            assets.AppendAuthoredControls(items,carSlot,carMvp,authoredWheelAngle,speed,rpm,decorativeWheel || virtualWheel);
            cockpit.Append(items, cockpitFit, carMvp, turn * degrees * .00872664626f, speed, rpm, race.WheelInNeutral(localCar) ? -1 : int(body.gear),
                           OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).steeringWheel && !virtualWheel,
                           CockpitSeatHeight(cockpitFit,OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot))),
                           CockpitSeatBack(OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)), false),nullptr,
                           !assets.HasNativeGt4Interior(carSlot));
            if (vrStereo) window.SetCockpitWheelCenter(CockpitWheelTrackingCenter(cockpit.WheelCenter(),controlsLocal),assets.HasAuthoredCar(carSlot),
                cockpitFit.nativeWheel[3]/std::max(.01f,VrOptionsInUse().worldScale),assets.AuthoredWheelAxis(carSlot));
        }
        markPhase("course-cockpit");
        const size_t cockpitLast=items.size();
        if (hiddenCar != int(localCar)) { // reflection pass: the view-space normals need the camera frame (rows right, down, forward - the PS1 camera)
            assets.UpdateCarReflection(carSlot, model, cameraAxes);
            const uint32_t playerPaint = data.paints.empty() ? 0u : data.paints[localCar];
            const auto playerWheels = wheelModels(localCar, carSlot);
            const auto shadow = shadowClip(localCar, carSlot, vp);
            assets.AppendCarItems(items, carSlot, carMvp, playerPaint, race.CarAt(localCar).body.brake > 0 ? 1u : 0u, true, &playerWheels, shadow.data()); // shadow + body + wheels + reflection
        }
        for (size_t i = 0; i < race.CarCount() && i < data.carIds.size(); i++) { // the other cars
            if (i == localCar) continue;
            if (int(i) == hiddenCar) continue;
            // Camera Draw Distance: the original car pass measures with ApproxDistance (0x800140A4); the followed car
            // always stays so a trackside replay does not lose its subject.
            if (graphics.drawDistance > 0 && int(i) != cam.target) {
                const sim::CarPose p = race.Pose(i);
                const int32_t carKey = sim::ApproxDistance(
                    int32_t(uint32_t(p.worldPosition[0]) - uint32_t(cam.view.t[0])),
                    int32_t(uint32_t(p.worldPosition[1]) - uint32_t(cam.view.t[1])),
                    int32_t(uint32_t(p.worldPosition[2]) - uint32_t(cam.view.t[2])));
                if (carKey > int64_t(graphics.drawDistance) * 65536 - 1) continue;
            }
            bool ghostLook = false;
            if (i == 1 && (race.HasGhost() || race.HasRallyGhost())) { // 0x800140A4: hidden / the ghost look / a normal car
                const sim::CarDrawMode m = sim::CarDrawRule(ghostDrawInputs(cam, false));
                if (!m.drawn) continue;
                ghostLook = m.group == sim::kCarDrawGhostLook;
            }
            if (!ghostLook && (stereoActive ? (outsideView(i, carClip[0]) && outsideView(i, carClip[1])) : outsideView(i, vp))) {
                culledCars[i] = true;
                continue;
            }
            const int slot = ghostLook ? assets.UseCar(data.carIds[i], "ghost:" + data.carIds[i]) : assets.UseCar(data.carIds[i], "race:"+std::to_string(i)+":"+data.carIds[i]);
            if (slot < 0) continue;
            if (ghostLook) ghostSlots[i] = slot;
            if (visualDamageEnabled && (!damage[i].Empty() || damagePushed[i])) assets.SetCarDamage(slot, damage[i]);
            float otherModel[16], otherMvp[16];
            carModel(i, otherModel, slot);
            Multiply(vp, otherModel, otherMvp);
            if (ghostLook) { // LOD 2, no body texels (empty CLUT rows), no wheels: the reflection pass (colour by the dirt, 0x800140A4) and the shadow
                const int32_t dirt = std::min<int32_t>(int32_t(race.CarAt(1).body.dirtiness << 12) / 600000, 0x1000);
                assets.UpdateCarReflection(slot, otherModel, cameraAxes, uint16_t(9), uint16_t(0x7FD7), uint8_t(((0x1000 - dirt) * 3) >> 7), 2);
                const auto shadow = shadowClip(i, slot, vp);
                assets.AppendCarItems(items, slot, otherMvp, 0u, 0, false, nullptr, shadow.data());
                continue;
            }
            if (pc::lampShadows && renderer.headlights.lamps[3])
                AddLampBlocker(renderer.headlights,model,otherModel);
            if (slot != carSlot || hiddenCar == int(localCar)) assets.UpdateCarReflection(slot, otherModel, cameraAxes); // a slot shared with a drawn player keeps the player's pass
            const auto otherWheels = wheelModels(i, slot);
            const auto shadow = shadowClip(i, slot, vp);
            assets.AppendCarItems(items, slot, otherMvp, i < data.paints.size() ? data.paints[i] : 0u, race.CarAt(i).body.brake ? 1u : 0u, true, &otherWheels, shadow.data());
        }
        if(online && panels && online->Active()) {
            for(size_t i=0;i<race.CarCount();++i){
                if(i==localCar && Clock::now()>=online->Status().emoteUntil[i])continue;
                float position[16];carModel(i,position);
                const Vec3 centre=(i==localCar && inCockpit)?eye+cf*2.5f+cu*.35f:Vec3{position[12],position[13]+2.1f,position[14]};
                const auto delta=centre-eye;
                if(Dot(delta,delta)>10000.0f || Dot(delta,cf)<0.1f)continue;
                const std::string name=online->Status().names[i].empty()?"AI":online->Status().names[i];
                const float scale=std::clamp(std::sqrt(Dot(delta,delta))/12.0f,1.0f,4.0f);
                float billboard[16]={cs.x*5*scale,cs.y*5*scale,cs.z*5*scale,0,-cu.x*4.6875f*scale,-cu.y*4.6875f*scale,-cu.z*4.6875f*scale,0,0,0,0,0,centre.x,centre.y,centre.z,1},clip[16];
                const auto& status=online->Status();
                const uint8_t emote=Clock::now()<status.emoteUntil[i]?status.emotes[i]:0;
                Multiply(vp,billboard,clip);panels->WorldLabel(name,i,clip,items,emote);
            }
        }
        { // tyre smoke: camera-facing sprites of the pool (0x8002EB60), additive; dark shards opaque (also with the smoke setting off)
            const float smokeEye[3] = {eye.x, eye.y, eye.z}, smokeRight[3] = {cs.x, cs.y, cs.z}, smokeUp[3] = {cu.x, cu.y, cu.z}, smokeForward[3] = {cf.x, cf.y, cf.z};
            if (particles && interp) assets.AppendSmokeItems(items, blended, InterpolatedSmoke(previous.smoke, smoke, at), &debris, vp, smokeEye, smokeRight, smokeUp, smokeForward, float(projectionDistance));
            else assets.AppendSmokeItems(items, blended, smoke, &debris, vp, smokeEye, smokeRight, smokeUp, smokeForward, float(projectionDistance));
        }
        constexpr uint32_t lensBase=SceneAssets::kMirrorVertexBase+96;
        if (workingLamps!=3 && hiddenCar!=int(localCar)) {
            const auto broken=BrokenLenses(fit,workingLamps,visualDamageEnabled?&damage[localCar]:nullptr);
            renderer.SetVertices(lensBase,broken);
            DrawItem lens;
            lens.firstVertex=lensBase;
            lens.vertexCount=uint32_t(broken.size());
            std::copy_n(carMvp,16,lens.mvp);
            items.push_back(lens);
        }
        if (renderer.headlights.lamps[3] && (pc::lampVolume || (pc::lampGlow && hiddenCar!=int(localCar)))) {
            const auto vertices=LampGeometry(renderer.headlights,pc::lampGlow && hiddenCar!=int(localCar),pc::lampVolume,pc::lampQuality);
            constexpr uint32_t first = SceneRenderer::kLampVertexBase;
            static_assert(lensBase + 72 <= SceneAssets::kBackdropVertexBase);
            static_assert(first + kLampVertexBudget <= SceneRenderer::kImportedCourseVertexBase);
            if (!vertices.empty()) {
                renderer.SetVertices(first,vertices);
                DrawItem light;
                light.firstVertex=first;
                light.vertexCount=uint32_t(vertices.size());
                std::copy_n(carMvp,16,light.mvp);
                light.blend=1;
                blended.push_back(light);
            }
        }
        const auto controlsFirst=items.size();
        if (stereoActive && !replaying && (inCockpit || race.HoldFrames()==0))
            window.AppendDrivingVisuals(items,inCockpit ? controlsFrame.data() : nullptr);
        tagSpace(items, worldFirst, kSpaceWorld); // course, cars, mod objects, smoke: the reference space
        tagSpace(blended, worldBlendedFirst, kSpaceWorld);
        // Opaque cabin surfaces occlude the expensive course before it is shaded.
        // Preserve authored ordering for any blended cabin layers.
        if(inCockpit && !std::getenv("GT2_AUDIT_COCKPIT_LAST")) {
            const auto opaqueEnd=std::stable_partition(items.begin()+cockpitFirst,items.begin()+cockpitLast,
                [](const auto& item){return item.blend==kBlendOpaque && !item.clearDepth;});
            std::rotate(items.begin(),items.begin()+cockpitFirst,opaqueEnd);
        }
        if(!inCockpit && controlsFirst<items.size()) {
            const auto opaqueEnd=std::stable_partition(items.begin()+controlsFirst,items.end(),
                [](const auto& item){return item.blend==kBlendOpaque && item.cabinDepth==2 && !item.clearDepth;});
            std::rotate(items.begin(),items.begin()+controlsFirst,opaqueEnd);
        }
        SortModelTransparency(items);
        markPhase("cars");
        if(!std::getenv("GT2_AUDIT_SKY_FIRST"))DeferOpaqueBackdrop(items);
        if(std::getenv("GT2_AUDIT_BACKDROP_ORDER") && OpaqueDrawsAfterBackdrop(items))
            throw std::runtime_error("backdrop regression: opaque world submitted after sky");
        items.insert(items.end(), blended.begin(), blended.end());
        std::copy(assets.SkyColor().begin(), assets.SkyColor().end(), renderer.clearColor);

        std::vector<DrawItem> lateMirrorFrame; // the mirror's 2D chrome: after the scene, so MSAA never covers it
        // The rear-view mirror (0x800294D4, camera + 0x109: the driver view not looking back; not split, game mode != 0,
        // frame-rate mode 0x801D5864 > 1 - 2 in every dumped 30 Hz race): a second view drawn over the scene before the
        // HUD, in the frame's rectangle (100, 20) 120 x 32 (centred like the HUD's centre block), from the camera copy
        // camera::MirrorCamera: the backdrop's two flat colours, the course's mirror copies (chunk + 0x94) nearer than
        // 100 m (0x80020110 with param 1), the cars (0x8001545C with param 1; the followed car stays hidden), the frame.
        if (config.mirror && OverlayHudVisibility().mirror && !config.oldCamera &&
            (!inCockpit || OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).mirror || OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).sideMirrors) &&
            ((inCockpit && !cam.lookBack) || camera::MirrorShown(cam, data.constants.gameMode, data.constants.step.rate == 60 ? 1 : 2))) {
            const size_t mirrorFirst = items.size();
            const camera::RaceCamera mirrorCam = camera::MirrorCamera(cam);
            float rect[4] = {0.5f + float(camera::kMirrorRect[0] - 160) / (240.0f * hudAspect), float(camera::kMirrorRect[1]) / 240.0f,
                                   0.5f + float(camera::kMirrorRect[0] + camera::kMirrorRect[2] - 160) / (240.0f * hudAspect),
                                   float(camera::kMirrorRect[1] + camera::kMirrorRect[3]) / 240.0f};
            const bool hudMirror=stereoActive && !inCockpit;
            const std::array<float,4> hudRect{rect[0],rect[1],rect[2],rect[3]};
            if (inCockpit || hudMirror) { rect[0] = rect[1] = 0; rect[2] = rect[3] = 1; }
            float mirrorVp[16];
            // with the high frame rate: the mirror copies of the two steps' cameras, interpolated like the main view
            const camera::CameraProjection mp = cameraInterp ? InterpolatedProjection(camera::MirrorCamera(previous.camera), mirrorCam, at) : camera::ProjectionOf(mirrorCam);
            if (cameraInterp) ClipMatrixOf(mp, float(camera::kMirrorRect[2]) / float(camera::kMirrorRect[3]), 0.1f, mirrorVp);
            else camera::ClipMatrix(mirrorCam, float(camera::kMirrorRect[2]) / float(camera::kMirrorRect[3]), 0.1f, mirrorVp);
            // NDC of the mirror's own window -> the rectangle inside the game window (x' = sx x + ox w, clip space).
            const float sx = rect[2] - rect[0], ox = rect[0] + rect[2] - 1.0f, sy = rect[3] - rect[1], oy = rect[1] + rect[3] - 1.0f;
            for (int col = 0; col < 4; col++) {
                const float w = mirrorVp[col * 4 + 3];
                mirrorVp[col * 4 + 0] = sx * mirrorVp[col * 4 + 0] + ox * w;
                mirrorVp[col * 4 + 1] = sy * mirrorVp[col * 4 + 1] + oy * w;
            }
            // The horizon row: a far point straight ahead of the mirror camera at its own height.
            float hx = mp.forward[0], hz = mp.forward[2];
            const float hl = std::sqrt(hx * hx + hz * hz);
            float horizonY = rect[1] + (rect[3] - rect[1]) * 0.5f;
            if (hl > 1e-6f) {
                hx /= hl;
                hz /= hl;
                const float p[4] = {mp.eye[0] + hx * 10000.0f, mp.eye[1], mp.eye[2] + hz * 10000.0f, 1.0f};
                float clip[4] = {0, 0, 0, 0};
                for (int row = 0; row < 4; row++)
                    for (int col = 0; col < 4; col++) clip[row] += mirrorVp[col * 4 + row] * p[col];
                if (clip[3] > 1e-6f) horizonY = (clip[1] / clip[3] + 1.0f) * 0.5f;
            }
            const float border[2] = {1.0f / (240.0f * hudAspect), 1.0f / 240.0f};
            // The mirror has its own Draw Distance: Original keeps the PS1's ~100 m key cap, Entire course adds every
            // chunk, a metre setting uses the same original chunk distance key as the main view.
            const float mirrorDistance = graphics.mirrorDrawDistance < 0 ? 1e30f : graphics.mirrorDrawDistance > 0 ? float(graphics.mirrorDrawDistance) : 100.0f;
            std::vector<DrawItem> mirrorFrame, mirrorBlended;
            assets.AppendMirrorFrameItems(items, mirrorFrame, rect, horizonY, border, hudMirror ? hudRect.data() : nullptr);
            assets.AppendMirrorTrackItems(items, mirrorBlended, mirrorVp, {mp.eye[0], mp.eye[1], mp.eye[2]}, mirrorCam.chunk,
                                          mirrorDistance, float(graphics.mirrorDrawDistance), rect);
            const size_t firstCar = items.size();
            for (size_t i = 0; i < race.CarCount() && i < data.carIds.size(); i++) {
                if (int(i) == hiddenCar) continue;
                if (i == 1 && (race.HasGhost() || race.HasRallyGhost()) && !sim::CarDrawRule(ghostDrawInputs(mirrorCam, true)).drawn) continue; // 0x800140A4 in the mirror's pass
                // 0x800140A4 skips cars beyond 0x63FFFF with ApproxDistance; the same key now follows Mirror Distance.
                const sim::CarPose carPose = race.Pose(i);
                const int32_t carKey = sim::ApproxDistance(
                    int32_t(uint32_t(carPose.worldPosition[0]) - uint32_t(mirrorCam.view.t[0])),
                    int32_t(uint32_t(carPose.worldPosition[1]) - uint32_t(mirrorCam.view.t[1])),
                    int32_t(uint32_t(carPose.worldPosition[2]) - uint32_t(mirrorCam.view.t[2])));
                const int64_t carLimit = graphics.mirrorDrawDistance < 0 ? 0x7FFFFFFF
                                       : int64_t(graphics.mirrorDrawDistance > 0 ? graphics.mirrorDrawDistance : 100) * 65536 - 1;
                if (carKey > carLimit || outsideView(i, mirrorVp)) continue;
                const int slot = i == localCar ? carSlot : assets.UseCar(data.carIds[i], "race:"+std::to_string(i)+":"+data.carIds[i]);
                if (slot < 0) continue;
                float mirrorModel[16], carMirrorMvp[16];
                carModel(i, mirrorModel, slot);
                if (culledCars[i] && (slot != carSlot || hiddenCar == int(localCar)))
                    assets.UpdateCarReflection(slot, mirrorModel, cameraAxes);
                Multiply(mirrorVp, mirrorModel, carMirrorMvp);
                const auto mirrorWheels = wheelModels(i, slot);
                const auto shadow = shadowClip(i, slot, mirrorVp);
                assets.AppendCarItems(items, slot, carMirrorMvp, i < data.paints.size() ? data.paints[i] : 0u, race.CarAt(i).body.brake ? 1u : 0u, true, &mirrorWheels, shadow.data());
            }
            for (size_t k = firstCar; k < items.size(); k++) {
                std::copy(rect, rect + 4, items[k].scissor);
                items[k].mirrorView = 3; // cars keep the reflected winding test and solid coverage
            }
            items.insert(items.end(), mirrorBlended.begin(), mirrorBlended.end());
            if (inCockpit || hudMirror) {
                for (size_t k = mirrorFirst; k < items.size(); ++k) {
                    items[k].space = kSpaceMirrorSource;
                    items[k].clearDepth = 0;
                }
            }
            if (inCockpit) {
                const size_t surfaceFirst = items.size();
                if(OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).mirror) cockpit.AppendMirror(items, carMvp, OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).mirrorScalePercent*.01f);
                assets.AppendSideMirrorItems(items, carSlot, carMvp, OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId, assets.UsesGt4(carSlot)).sideMirrors);
                const auto authoredMirrorSettings=OverlayCockpitSettings(data.modCar ? data.mod.modelId : carId,assets.UsesGt4(carSlot));
                assets.AppendAuthoredMirrors(items,carSlot,carMvp,authoredMirrorSettings.mirror,authoredMirrorSettings.sideMirrors);
                tagSpace(items, surfaceFirst, kSpaceWorld);
            } else lateMirrorFrame = std::move(mirrorFrame);
        }
        markPhase("mirrors");
        sceneCount = items.size(); // the HUD and the panels below are 2D layers at the window's resolution
        items.insert(items.end(), lateMirrorFrame.begin(), lateMirrorFrame.end()); // 1x mirror chrome

        if (hud && phase != Phase::kPreRace && phase != Phase::kSettings) { // the HUD's inputs: the player's car record and the race shell (race_shell.h)
            const sim::CarBody& body = race.CarAt(localCar).body; // car record + 0x2C
            const sim::RaceShellState& shell = race.Shell().State();
            const sim::PlayerResults& results = shell.results[localCar];
            // The high frame rate: the needles / readouts and the running clock between the two steps (display only).
            const uint32_t clock = interp && previous.clock <= race.RaceClock() ? uint32_t(LerpInt(int32_t(previous.clock), int32_t(race.RaceClock()), at)) : race.RaceClock();
            HudFrame hf;
            hf.gameMode = testRun ? 1 : config.hudMode; // a Test Run: race block + 0xA = 1 (0x80017098; captured: "Lap 1", Record / Best Lap)
            if (raceOptions.license) hf.licenseType = raceOptions.license->Type(); // 0x801C98A2
            hf.licenseByte = licenceIndex;                                          // 0x801D5867: no course map on licences 1..5
            const camera::RaceCamera& replayCamera = raceCamera.Camera();
            const size_t followedCar = std::min<size_t>(replayCamera.target, race.CarCount() - 1); // the followed car's entry (0x8002E818)
            hf.replay = config.replayHud || replaying || data.constants.flag800A951C != 0;
            hf.replayView = (replaying || data.constants.flag800A951C != 0) && !config.replayViewGiven ? replayCamera.replayInfo : config.replayView; // camera + 0x107: Cross / I cycles it in replays
            hf.carName = config.replay && followedCar < config.replay->cars.size() ? config.replay->cars[followedCar].name()
                         : flow && flow->licence ? std::string() // a licence car's slot has no name (0x8004C7A0; captured replays show "Replay" alone)
                         : flow && followedCar < flow->carNames.size() ? flow->carNames[followedCar] // the race slot's name (+ 0x90) in the replays of the menus' races
                         : followedCar < data.carIds.size() ? data.carIds[followedCar] // a replay file: the followed slot's name
                                                            : carId;
            hf.lapCount = activeOptions.laps;
            hf.lap = body.lap;                           // car + 0x634
            hf.position = int(int8_t(body.racePosition)); // car + 0x77C
            hf.finished = body.finishFlag != 0;          // car + 0x728
            // The interpolated race clock already includes fractional steps and stops during the grid intro.
            hf.totalMs = hf.finished ? results.finishTime : int32_t(clock / 3);
            hf.lapMs = int32_t(clock / 3) - body.lastLineTime; // car + 0x7AC
            if (hf.lapMs < 0) hf.lapMs = int32_t(race.RaceClock() / 3) - body.lastLineTime; // (interpolated) the line was crossed in the last step
            for (int i = 0; i < results.count && i < 10; i++) hf.laps.push_back(results.laps[i].time);
            hf.resultsLapNumber = results.lapNumber;
            hf.bestLapMs = results.count > 0 ? results.best.time : -1;
            hf.bestLapSpeed = results.count > 0 ? results.best.maxSpeed : 0;
            if (online) {
                const auto& r = online->Results()[localCar];
                hf.totalMs = r.finishTime >= 0 ? r.finishTime : int32_t(clock / 3);
                hf.bestLapMs = r.bestLap; hf.bestLapSpeed = 0;
                hf.resultsLapNumber = r.laps;
                hf.laps.clear();
                if (r.lastLap >= 0) hf.laps.push_back(r.lastLap);
                hf.mapHighlight = int(localCar);
            }
            if (flow && flow->licenceBest) {
                hf.licenseRecordMs = flow->licenceBest->time[0];
                hf.licenseRecordSpeed = int16_t(flow->licenceBest->word10);
            }
            hf.recordMs = shell.courseRecord.time;
            hf.recordSpeed = shell.courseRecord.maxSpeed;
            hf.machineRecord = config.machineRecord; // sub-modes 7..9: 0x8002D20C of the career record's entry 0
            hf.rpm = interp ? LerpInt(previous.rpm, body.engineRpm, at) : body.engineRpm; // car + 0x6D8
            hf.revLimitRpm = body.revLimitRpm;     // car + 0x134
            hf.redlineRpm = body.upshiftRpm;       // car + 0x3C2
            hf.speedReadout = interp ? LerpInt(previous.speedReadout, body.speedReadout, at) : body.speedReadout; // car + 0x6DA
            hf.gear = body.gear;                   // car + 0x644
            hf.neutral = race.WheelInNeutral(localCar);
            hf.wheelDirectionBlocked = wheelShiftHint.Visible();
            hf.clutchEngaged = body.clutchState == 1; // car + 0x645
            hf.turbo = body.boostCap;              // car + 0x154
            hf.boost = interp ? LerpInt(previous.boost, body.intakeLoad, at) : body.intakeLoad; // car + 0x76E
            hf.throttle = interp ? LerpInt(previous.throttle, body.throttle, at) : body.throttle; // car + 0x610
            hf.brake = interp ? LerpInt(previous.brake, body.brake, at) : body.brake;            // car + 0x612
            hf.steerInput = interp ? LerpInt(previous.steerInput, body.steerInput, at) : body.steerInput; // car + 0x768
            hf.handbrake = body.handbrake;         // car + 0x614
            hf.frontSteer = {body.wheels[0].steerAngle, body.wheels[1].steerAngle}; // car + 0x498 / 0x500 (the car record is the body at +0x2C)
            hf.metric = OverlayMetricUnits(config.metric);
            for (size_t i = 0; i < race.CarCount(); i++) { // car + 0x832 / 0x83A: the integer metres of the world position
                const sim::CarPose carPose = interp ? InterpolatedPoseRounded(previous.poses[i], race.Pose(i), at) : race.Pose(i);
                hf.mapCars.push_back({int16_t(carPose.worldPosition[0] >> 16), int16_t(carPose.worldPosition[2] >> 16), true});
            }
            hf.courseMap = !haveOptions || settings->options.courseMap; // Course Map option (career + 0xB1; new game: On)
            hf.startTimer = shell.startTimer;   // 0x800AF224: countdown digits and START / REPLAY (0x8002A19C)
            hf.messageCode = body.messageCode;  // car + 0x790: the warning line (0x8002E204)
            if (raceOptions.license)            // mode 3: the medal times of the record block (0x8002D12C)
                for (uint32_t m = 0; m < 3; m++) hf.medalMs[m] = int32_t(raceOptions.license->MedalTime(m + 1));
            hf.tyrePanel = data.constants.wear.wearLimit != 0 || data.constants.shellControlClass == 2; // 0x8002DE8C's test
            for (size_t w = 0; w < 4; w++) {
                hf.wheelDamage[w] = body.wheels[w].damage;       // wheel + 0x22
                hf.wheelWearStage[w] = body.wheels[w].wearStage; // wheel + 0x3F
            }
            hf.raceFinished = body.finishFlag != 0 && !(panels && flow); // with the flow: "Finish" of the race-end display 0x8002B170
            // the shell's message block (car record + 0xA8C..0xAA3, 0x8002D664)
            hf.timeInvalid = body.hudInvalid != 0;
            hf.crashKind = body.hudMessageKind;
            hf.captionTimer = body.hudTimer;
            hf.splitTimer = body.hudTimer2;
            hf.crashTimer = body.hudTimer3;
            hf.captionMs = body.hudValue;
            hf.caption = hud->Strings().At(body.hudLabel);
            hf.splitA = uint32_t(body.hudCompare);
            hf.splitB = uint32_t(body.hudGap);
            hf.visibility = OverlayHudVisibility();
            hud->Build(hf, hudAspect, items);
        }

        // ---- the flow's panels over the scene (a replay without a flow: its pause menu)
        if (panels && (flow || phase == Phase::kPaused)) {
            if (flow && flow->licenceMenu && config.sound && config.music)
                panels->LicenceMusic(phase == Phase::kPreRace, pc && pc->haveCareerOptions ? pc->options.musicVolume : uint8_t(0xF0));
            if (fieldFrame) panels->SoundFrame();
            panels->Clear();
            if (phase == Phase::kPreRace && (flow->licenceMenu || flow->eventMenu || flow->machineTest)) {
                items.clear(); // the menus are the race overlay's full screen (0x800479AC clears it): no race scene behind them
                sceneCount = 0;
                renderer.clearColor[0] = renderer.clearColor[1] = renderer.clearColor[2] = 0.0f; // black around the 352 x 480 frame
                // 0x800479AC: the view manager's frame (the menu, a leave view, the transitions; the event menu's car 0x80048754).
                size_t modelAt = 0;
                std::optional<gt2::screens::PostRaceModel> menuModel;
                std::vector<MenuPrim> prims = menuStack.Frame(menuAssets(), modelAt, menuModel);
                const Panels::Screen screen = flow->licenceMenu ? Panels::Screen::kLicence : Panels::Screen::kSettings;
                // The licence BONUS brings its own car (the licence's GT car); the other views draw the race slot's car.
                const uint32_t modelCar = menuModel && menuModel->carId ? menuModel->carId : flow->menuCarId;
                const int modelPaint = menuModel && menuModel->carId ? menuModel->paint : flow->menuCarPaint;
                if (menuModel && modelCar != 0) panels->FullScreenModel(std::move(prims), screen, modelAt, menuModel, modelCar, modelPaint);
                else panels->FullScreen(std::move(prims), screen);
            } else if (phase == Phase::kPreRace) {
                Panels::Menu m;
                m.title = flow->title;
                m.lines = flow->info;
                m.items = preRaceItems();
                m.selected = std::min(menuSelected, int(m.items.size()) - 1);
                m.footer = {"Up/Down choose, Enter select"};
                panels->DrawMenu(m, 70);
            } else if (phase == Phase::kSettings) {
                flow->settings->Draw(*panels);
            } else if (phase == Phase::kPaused) {
                panels->Overlay(gt2::raceui::BuildPauseFrame(panels->OverlayAssets(), pauseMenu)); // 0x80029E80
            } else if (phase == Phase::kResult) {
                Panels::Menu m;
                m.title = flow->licence ? "Licence Test Result" : "Race Result";
                m.lines = resultLines;
                m.items = {flow->licence ? "Continue" : flow->continueLabel};
                m.selected = 0;
                panels->DrawMenu(m, 150); // below the HUD's lap / record blocks
            } else if (race.CarAt(localCar).body.finishFlag != 0 && !race.RaceTaskOver()) {
                // The race-end display while the shell waits for X (0x8002A700): 0x8002B170 from the HUD.
                auto end = RaceEndOf(race, *flow, activeOptions);
                if (end.timer >= 0xBE) {
                    const auto now = std::chrono::steady_clock::now();
                    if (!resultsStarted) resultsStarted = now;
                    end.resultsPage = unsigned(std::chrono::duration_cast<std::chrono::seconds>(now - *resultsStarted).count() / 6);
                }
                panels->Overlay(gt2::raceui::BuildRaceEndFrame(panels->OverlayAssets(), end));
            }
            panels->Append(hudAspect, items);
        }
        if(online && panels && online->Active() && online->FinishSeconds()) {
            panels->Clear();
            panels->Box(115,48,282,28,0x101010,true);
            panels->TextCentre(256,51,"Race ends in: "+std::to_string(online->FinishSeconds())+" s");
            AppendNetworkPanel(*panels,window,hudAspect,items);
        }
        if(online && panels && emoteWheel) {
            panels->Clear();panels->EmoteWheel(emoteSelected);AppendNetworkPanel(*panels,window,hudAspect,items);
        }
        if (online && panels && (onlineMenu || !online->Active())) {
            panels->Clear();
            if (onlineMenu) {
                Panels::Menu menu; menu.title = confirmDisconnect ? "Disconnect from this room?" : "Multiplayer";
                menu.lines = {"The race continues while this menu is open."};
                menu.items = confirmDisconnect ? std::vector<std::string>{"Stay in room", "Disconnect"} : std::vector<std::string>{"Resume race", "Return to room", "Disconnect..."};
                if(!confirmDisconnect)for(const auto& target:onlineKickTargets)menu.items.push_back("Kick "+target.second);
                menu.selected = onlineMenuSelected; menu.width = 470;
                menu.footer = {NetworkMenuHint(window)}; panels->DrawMenu(menu, 60);
            } else online->DrawPanel(*panels,window);
            AppendNetworkPanel(*panels,window,hudAspect,items);
        }
        if (visualDamageEnabled) // after every slot's call of this frame: a cleared list is pushed exactly once (the repair)
            for (size_t i = 0; i < damagePushed.size(); i++) damagePushed[i] = !damage[i].Empty();
        markPhase("hud-panels");
        if(profilePhases)std::printf("build fit %.3f shadow %.3f ms\n",contactMs,shadowMs);
        // Depth of field: the followed car's drawn centre is the focus; car-attached eyes stay off (distance < 4 m).
        {
            const size_t target = std::min<size_t>(cam.target, race.CarCount() - 1);
            const sim::CarPose focusPose = displayedPose(target);
            float focusModel[16];
            if (interp && !PoseJump(previous.poses[target], focusPose))
                InterpolatedModelMatrix(previous.poses[target], focusPose, at, focusModel);
            else
                ModelMatrix(focusPose, focusModel);
            const Vec3 centre{focusModel[12], focusModel[13], focusModel[14]};
            const float metres = std::sqrt(Dot(eye - centre, eye - centre));
            renderer.SetDepthOfFieldFocus(!stereoActive && metres >= 4.0f ? metres : 0.0f, sceneNear);
        }
        }; // buildFrame

        // The field's frame: the original's presentation (the last step as it is), or with the high frame rate the state of
        // its predicted present time between the last two steps - one step behind, like every fixed-step interpolation.
        auto alphaAt = [&](Clock::time_point t) {
            return std::clamp(std::chrono::duration<double>(t - stepAnchor).count() / stepSeconds, 0.0, 1.0);
        };
        auto seconds = [](double s) { return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(s)); };
        double fieldAlpha = -1;
        if (config.interpAlpha >= 0) fieldAlpha = config.interpAlpha;
        else if (highRate && phase == Phase::kRacing) fieldAlpha = alphaAt(Clock::now() + seconds(buildEstimate));
        if (!(highRate && window.XrPaced())) buildFrame(fieldAlpha, true);
        if (!online && !vrStereo && window.KeyPressed(keys::kF8) && gt2::generated::allowed) {
            try {
                CaptureTexturePair([&](const std::string& path) {
                    buildFrame(fieldAlpha, false);
                    renderer.Draw(items, path, sceneCount);
                });
            } catch (const std::exception& e) { std::fprintf(stderr, "F8 comparison: %s\n", e.what()); }
            buildFrame(fieldAlpha, false);
        }


        {
            const auto telemetry = race.Telemetry(localCar);
            const bool activePedals = phase == Phase::kRacing && !replaying && (!online || online->Active()) && config.triggerPedals && AdaptivePedalStrength() > 0;
            const int strength = AdaptivePedalStrength();
            // A firmer brake as pressure rises; light accelerator resistance rises with engine speed.
            const int accelerator = activePedals ? std::max(1, (2 + std::clamp(int(telemetry.rpm) / 3000, 0, 2)) * strength / 100) : 0;
            const int brake = activePedals ? std::max(1, (3 + std::clamp(int(telemetry.brake) * 3 / 4096, 0, 3)) * strength / 100) : 0;
            window.Input().SetPedalResistance(uint8_t(accelerator), uint8_t(brake));
        }

        if (flow && phase != loggedPhase) { // the flow's screens with the window's field (for scripted runs)
            static const char* const kPhase[] = {"pre-race panel", "machine settings", "racing", "pause panel", "result panel"};
            std::printf("race f%d: %s\n", window.Field(), kPhase[int(phase)]);
            loggedPhase = phase;
        }
        if (flow && !finishLogged && race.CarAt(localCar).body.finishFlag != 0 && phase == Phase::kRacing) {
            std::printf("race f%d: the player finished (the shell waits for X / Enter to end the race task)\n", window.Field());
            finishLogged = true;
        }
        const bool capture = !config.shotPath.empty() && frame == config.shotFrames;
        if (!highRate) {
            // VR without pacing (--xr-deterministic, --shot): one compositor frame per field. The rig runs inside
            // that frame, so the list has to be built again - the field's build above is the mono one.
            if (vrStereo && window.WillPresent(capture ? config.shotPath : std::string())) {
                window.BeginPresent();
                if (beginStereo(fieldAlpha)) buildFrame(fieldAlpha, false);
            }
            window.EndFrame(items, capture ? config.shotPath : std::string(), std::chrono::nanoseconds(16'666'667), sceneCount);
            stereoActive = false;
            if (!config.frameLog.empty()) frameLog.Presented(false, fieldAlpha, steps);
        } else if (window.XrPaced()) {
            // VR (docs/research/vr_port_plan.md): the compositor's frames are the clock. One frame per display
            // period, each built AFTER xrWaitFrame for the time the runtime will show it (predictedDisplayTime), until
            // a frame reaches past the next field's time - which is 72 / 90 frames per second from 60 fields per second
            // with none of the compositor's periods skipped, while the simulation keeps the original's 30 Hz steps.
            window.SkipFrame(std::chrono::nanoseconds(16'666'667), std::chrono::nanoseconds(66'666'667)); // catch up to 4 fields
            const bool racing = phase == Phase::kRacing && !(replaying && replayOver());
            const bool presented = PresentXrField(window.NextField(), window.DisplayTime(), [&](bool between) {
                const auto simulatedThrough = window.DisplayTime();
                window.BeginPresent(); // blocks until the runtime wants the next frame
                if (window.Closed()) return window.NextField();

                const auto display = window.DisplayTime();
                double a = fieldAlpha;
                // The field loop has advanced to the previous XR deadline. At half
                // refresh the new deadline can already be past the next physics
                // tick. Sample on the simulated timeline to avoid clamping.
                if (racing) a = alphaAt(warpPacing() && simulatedThrough>=stepAnchor ? simulatedThrough : display);
                // The rig needs this frame's predicted display time, so it runs after BeginPresent and before the
                // build; no redundant mono frame is constructed for this XR field.
                beginStereo(a);
                buildFrame(a, !between); // field side effects once; pose/geometry for every XR frame
                const auto presentStart = Clock::now();
                window.FinishPresent(items, sceneCount);
                stereoActive = false;
                const auto after = Clock::now();
                frameLog.Presented(between, a, steps, lastBuildMs,
                                   std::chrono::duration<double, std::milli>(after - presentStart).count(), renderer.GpuMilliseconds());
                if (!presentModeLogged) {
                    std::printf("render: OpenXR display-time pacing (no 60 Hz sleep), MSAA %ux\n", renderer.EffectiveMsaa());
                    presentModeLogged = true;
                }
                return display;
            });
            if (!presented) buildFrame(fieldAlpha, true); // field side effects still run exactly once during catch-up
        } else {
            // The display frame rate: the field (input, script, logic: 60 Hz) only advances; the frames are presented at
            // their own cadence, each drawing the state of the time it reaches the screen between the last two steps:
            // - vsync (FIFO): Vulkan synchronizes display; the refresh period paces CPU submissions.
            // - no vsync: at the cap's period (sleeping), or as fast as frames are built without a cap.
            window.SkipFrame(std::chrono::nanoseconds(16'666'667), std::chrono::nanoseconds(66'666'667)); // catch up to 4 fields
            const bool racing = phase == Phase::kRacing && !(replaying && replayOver());
            const auto capPeriod = graphics.frameCap > 0 ? std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / graphics.frameCap))
                                                         : Clock::duration::zero();
            const int presentMode = int(renderer.PresentMode()); // VkPresentModeKHR: 2 FIFO, 3 FIFO_RELAXED
            Clock::time_point vblank;
            Clock::duration refresh{};
            const bool vsyncPaced = (presentMode == 2 || presentMode == 3) && window.VBlankTiming(vblank, refresh);
            const auto presentPeriod = vsyncPaced ? std::max(refresh, capPeriod) : capPeriod;
            bool fresh = true; // `items` = the field's own frame (fieldAlpha, built for its present right away)
            for (;;) {
                const auto t = Clock::now();
                Clock::time_point slot = std::max(t, nextPresent);
                const bool rebuild = racing && (!fresh || slot > t);
                if (!DesktopFrameDue(t, window.NextField(), nextPresent, fresh)) break;
                double a = fieldAlpha;
                const auto buildStart = rebuild ? std::max(Clock::now(), slot - seconds(buildEstimate)) : Clock::now();
                window.SleepUntil(buildStart);
                if (rebuild) {
                    a = alphaAt(std::max(slot, buildStart + seconds(buildEstimate))); // the state of the time it is presented
                    buildFrame(a, false);
                    // a hitch (page-in, a first-use pipeline) must not stop the in-between frames: at most a third of a field
                    const double built = std::min(std::chrono::duration<double>(Clock::now() - buildStart).count(), 0.0055);
                    buildEstimate = built > buildEstimate ? built : buildEstimate * 0.9 + built * 0.1;
                }
                window.SleepUntil(slot);
                const auto presentStart = Clock::now();
                window.Present(items, sceneCount);
                const auto after = Clock::now();
                frameLog.Presented(!fresh, a, steps, lastBuildMs,
                                   std::chrono::duration<double, std::milli>(after - presentStart).count(), renderer.GpuMilliseconds());
                // the cap's cadence: a slot delayed by the field's work is made up by the next one; no catch-up bursts beyond that
                nextPresent = NextDesktopPresent(slot, after, presentPeriod);
                fresh = false;
                if (!presentModeLogged) {
                    static const char* const kModes[] = {"IMMEDIATE", "MAILBOX", "FIFO (vsync)", "FIFO_RELAXED"};
                    const int m = int(renderer.PresentMode());
                    std::printf("render: present mode %s, MSAA %ux\n", m >= 0 && m < 4 ? kModes[m] : "other", renderer.EffectiveMsaa());
                    presentModeLogged = true;
                }
                if (!racing) break; // nothing moves: one frame per field
            }
            window.SleepUntil(window.NextField());
            frameLog.Field(steps);
        }
        if (online) online->SceneLoaded();
        if (config.exitFade) {
            shownItems = items;
            shownScene = sceneCount;
        }
        if (capture) {
            std::printf("wrote %s after %d steps:\n", config.shotPath.c_str(), steps);
            PrintTelemetry(race, localCar, steps);
            const camera::RaceCamera& c = raceCamera.Camera(); // compare with the original's camera object (0x801FF97C + 0xB8)
            std::printf("camera: position %u%s, eye (%d %d %d), H %d, car (%d %d %d)\n", unsigned(c.position), c.lookBack ? " back" : "", c.view.t[0], c.view.t[1],
                        c.view.t[2], int(c.H), race.Pose(localCar).worldPosition[0], race.Pose(localCar).worldPosition[1], race.Pose(localCar).worldPosition[2]);
            result.exit = RaceExit::kShot;
            break;
        }

        if (frame % 30 == 0) {
            const sim::CarTelemetry t = race.Telemetry(localCar);
            const sim::CarBody& body = race.CarAt(localCar).body;
            const int lap = body.lap - ((body.flags78D & 2) ? 1 : 0);
            const uint32_t hold = race.HoldFrames();
            char state[64];
            if (phase == Phase::kPreRace || phase == Phase::kSettings) std::snprintf(state, sizeof(state), "pre-race");
            else if (hold != 0) std::snprintf(state, sizeof(state), "start in %u", (hold + 59) / 60);
            else if (body.finishFlag != 0) std::snprintf(state, sizeof(state), "FINISHED P%u", t.racePosition);
            else std::snprintf(state, sizeof(state), "lap %d/%u P%u", lap < 1 ? 1 : lap, activeOptions.laps, t.racePosition);
            char title[240];
            if (!highRate) {
                std::snprintf(title, sizeof(title), "gt2game - %s - %s - %.0f km/h - %d rpm - gear %u - %s - last lap %s - %s", trackName.c_str(), carId.c_str(),
                              t.forwardSpeed / 4096.0 * 3.6, t.rpm, t.gear, state, ShellLog::Time(PlayerLastLap(race)).c_str(), ShellLog::Time(int32_t(race.RaceClock() / 3)).c_str());
            } else { // the display frame rate: SetWindowText waits for the compositor (~20 ms) - only when the lap / position changes
                std::snprintf(title, sizeof(title), "gt2game - %s - %s - %s - last lap %s", trackName.c_str(), carId.c_str(), state,
                              ShellLog::Time(PlayerLastLap(race)).c_str());
            }
            if (windowTitle != title) {
                windowTitle = title;
                window.SetTitle(title);
            }
        }
    }
    result.steps = std::max(result.steps, steps);
    if (flow && flow->callerHandlesResults && nativeRaceUsed && !replaying && replayDriver.stream.Frames()) {
        ReplayStream recorded = replayDriver.stream;
        recorded.End(false);
        result.sessionReplay = {recorded.Bytes(), physics};
    }
    writeReplay(); // --replay-out when the race was left before the recorder's end
    if (exitFade && !shownItems.empty()) PlayTitleExitFade(window, shownItems, shownScene); // the scene's resources still alive
    window.SetDrivingActive(false);
    window.SetOnlineEmotes(false);
    window.BlockMenuInputUntilRelease();
    return result;
}

} // namespace gt2game
