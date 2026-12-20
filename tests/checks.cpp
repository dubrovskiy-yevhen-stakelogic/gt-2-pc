#include "../tools/gt2game/ride_pose.h"
#include "gt2view/course_visibility.h"
#include "gt2formats/replay.h"
#include "gt2formats/car_info.h"
#include "gt2formats/track.h"
#include "gt2formats/boot_images.h"
#include "gt2formats/overlay_data.h"
#include "gt2formats/gt_menu.h"
#include "gt2formats/exe_profile.h"
#include "gt2formats/hud_assets.h"
#include "gt2formats/race_menu_assets.h"
#include "gt2formats/str_video.h"
#include "game/menu/menu_car.h"
#include "gt2vfs/gtfs.h"
#include "game/arcade/arcade_menus.h"
#include "game/menu/menu_runtime.h"
#include "../tools/gt2game/menu_race_setup.h"
#include "game/shell/title_attract.h"
#include "game/sim/ground.h"
#include "game/sim/race_shell.h"
#include "game/sim/disc_data.h"
#include "game/arcade/arcade_setup.h"
#include "game/pc_features.h"
#include "platform/input/dualsense.h"
#include "gt2vfs/disc_image.h"
#include "gt2vfs/inflate.h"
#include <algorithm>
#include <sstream>
#include "game/audio/pause.h"
#include "game/audio/music_player.h"
#include "game/audio/menu_music.h"
#include "game/shell/title_menu.h"
#include "game/career/results.h"
#include "game/career/tuning.h"
#include "game/career/career_state.h"
#include "gt2formats/save_data.h"
#include "game/shell/title_options.h"
#include "gt2formats/save_ids.h"
#include "gt2formats/dataset.h"
#include "gt2formats/generated_world.h"
#include "gt2formats/units.h"
#include "gt2formats/arcade_menu_data.h"
#include "game/shell/title_screens.h"
#include "gt2view/scene_types.h"
#include <chrono>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

static int checks = 0;
static void Check(bool ok, const char* what) { ++checks; if (!ok) throw std::runtime_error(what); }

// The GT-mode map's Demo items (race path 3) run the event's full race, not the event menu's Test Run (0x80017098).
static void CheckMenuRaceSetup() {
    Check(gt2game::IsMapDemoRace(3), "race path 3 (the map's Demo) runs the event's race");
    Check(!gt2game::IsMapDemoRace(2), "race path 2 keeps the checked event race");
    Check(!gt2game::IsMapDemoRace(0), "race path 0 leaves the menus");
    Check(gt2game::kTestRunSetup.cars == 1, "Test Run: one car (0x80017098)");
    Check(gt2game::kTestRunSetup.laps == 100, "Test Run: 100 laps (0x80017098)");
    Check(!gt2game::kTestRunSetup.countdown, "Test Run: no countdown (0x80017098)");
    Check(gt2game::kTestRunSetup.gameMode == 1, "Test Run: game mode 1 (0x80017098)");
}

static void CheckGmPagePictures() {
    using namespace gt2;
    auto page = [](uint32_t textureTiles, size_t storedRows) {
        std::vector<uint8_t> b = {'G', 'M', 3, 0};
        auto u32 = [&](uint32_t v) {
            for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> (8 * i)));
        };
        u32(0);          // groups
        u32(0);          // own items
        u32(0); u32(0xFFFFFFFFu); u32(0); // flags, back, picture
        u32(0);          // picture magic ("GMLL", not read)
        u32(0);          // picture tiles
        b.resize(b.size() + 64 * 8 * 2); // CLUT
        u32(textureTiles);
        b.resize(b.size() + storedRows * 256);
        return b;
    };
    // The A-Spec repack trims the unused strip of a multiple of 32 (n = 96 -> 24 rows, not 32).
    const MenuPage trimmed = ParseMenuPage(page(96, 24), 1);
    Check(trimmed.own.Rows() == 24 && trimmed.own.pixels.size() == 24 * 256, "GM page without the unused picture strip");
    // ... and keeps one on a non-multiple (n = 1 -> 8 rows uploaded, 16 stored).
    const MenuPage extra = ParseMenuPage(page(1, 16), 2);
    Check(extra.own.Rows() == 8 && extra.own.pixels.size() == 8 * 256, "GM page with an unused picture strip");
    for (const auto& [tiles, rows] : {std::pair<uint32_t, size_t>{1, 0}, {33, 8}}) {
        bool rejected = false;
        try { (void)ParseMenuPage(page(tiles, rows), 3); } catch (const std::exception&) { rejected = true; }
        Check(rejected, "GM page rejects a picture shorter than its uploaded rows");
    }
}

static void CheckRegionalUiTail() {
    using namespace gt2;
    constexpr uint32_t base = 0x80010000;
    const std::array<ProfileRange, 4> ranges{{
        {0, ProfileRange::kAligned, base, base + 0x20, 0},
        {0, ProfileRange::kRefRun, base + 0x20, base + 0x80, 0x10},
        {0, ProfileRange::kFact, base + 0x80, base + 0xA0, 0x10},
        {0, ProfileRange::kRefRun, 0x80100000, 0x80200000, 0},
    }};
    ExeProfile profile;
    profile.build = ExeBuild::kSimEu;
    profile.ranges = ranges;
    GuestImage original;
    original.base = base;
    original.module = 0;
    original.profile = &profile;
    original.bytes.resize(0xA0, 0x5A);
    const uint32_t pointer = base + 0x80;
    std::memcpy(original.bytes.data() + 0x40, &pointer, sizeof(pointer));
    const auto mapped = UiLayout(original);
    Check(mapped.End() == base + 0x90, "regional UI includes data tails and clips to available source bytes");
    Check(mapped.Get<uint8_t>(base + 0x8F) == 0x5A, "regional UI copies facts beyond aligned code");
    Check(mapped.Get<uint32_t>(base + 0x30) == base + 0x70, "regional UI relocates pointers into reference-only tails");
    original.profile = &SimProfile();
    Check(UiLayout(original).bytes == original.bytes, "reference UI remains byte-identical");
}

static void CheckRegionalCareerScreens(const char* discPath) {
    if (!discPath) return;
    using namespace gt2;
    DiscImage disc(discPath);
    const auto& profile = ProfileOf(disc);
    if (profile.arcade) return;
    GtfsVolume vol(disc);
    const auto race = UiLayout(LoadOverlayImage(disc, 0));
    const auto list = MenuListWidget::Read(race, 0x8005D284);
    Check(list.count == 7 && list.visible == 7 && list.width == 128,
          "career event menu retains its complete widget template");
    const auto assets = TitleAssets::Load(disc, vol).SimLayoutScreens();
    const auto bar = shell::CardManager::ReadBar(assets.exe, 0x800920D8);
    Check(bar.x > 0 && bar.x < TitleAssets::kScreenWidth && bar.y > 0 && bar.y < TitleAssets::kScreenHeight,
          "save confirmation is positioned inside the screen");
    Check(assets.Text(bar.label0) == "Yes" && assets.Text(bar.label1) == "No",
          "save confirmation has readable yes and no labels");
    Check(!assets.Text(0x801EF8DC).empty(), "save prompt survives regional widget relocation");

    const auto dir = std::filesystem::temp_directory_path() /
        ("gt2-regional-card-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Check(std::filesystem::create_directory(dir), "regional card test gets a new isolated directory");
    const auto path = (dir / "test.mcd").string();
    auto state = career::NewCareer(career::ReadNewGameDefaults(disc));
    state.garage.money = 9876;
    career::WriteFileBytes(path, career::FormatMemoryCard());
    auto drive = [&](shell::CardManager& manager, bool save) {
        for (int f = 0; f < 500 && !(save ? manager.Saved() : manager.Loaded()); ++f) {
            MenuListPad pad;
            if (f % 40 == 20) pad.pressed = menu_list_pad::kLeft;
            if (f % 40 == 30) pad.pressed = menu_list_pad::kCross;
            manager.Update(&pad);
            (void)manager.Frame();
        }
        Check(save ? manager.Saved() : manager.Loaded(), "regional card manager completes the requested operation");
    };
    {
        shell::CardManager manager(assets, shell::CardManager::kSaveGame, state, {{{path}, {}}});
        drive(manager, true);
    }
    const auto saved = career::LoadCareer(path);
    Check(saved.CrcOk() && saved.state.garage.money == 9876, "regional save has a valid CRC and the expected career");
    state.garage.money = 1234;
    {
        shell::CardManager manager(assets, shell::CardManager::kLoadGame, state, {{{path}, {}}});
        drive(manager, false);
    }
    Check(state.garage.money == 9876, "regional load restores the saved career");
    Check(std::filesystem::remove(path) && std::filesystem::remove(dir), "regional card test releases its temporary files");
}

static void CheckPcChanges(const char* discPath) {
    using namespace gt2;
    {
        audio::MenuMusic music;
        Check(sizeof(music) < 4096 && !music.IsOpen(), "unopened menu music keeps sample RAM off the game stack");
        music.Play(0, 240);
        music.Stop();
        Check(music.Current() == -1, "unopened menu music can stop safely");
        Check(!music.Open("", GuestImage{}) && !music.IsOpen(), "failed menu music open releases the player");
        Check(!music.Open("", GuestImage{}) && !music.IsOpen(), "failed menu music open can be retried safely");
    }
    std::array<uint8_t, 64> usb{};
    usb[0] = 1;
    std::fill(usb.begin() + 1, usb.begin() + 5, uint8_t(128));
    usb[6] = 255; usb[8] = 0x28; usb[9] = 8; // R2 and Cross, no brake, centred sticks
    input::Ps1PadFrame pad;
    Check(input::DecodeDualSenseInput(usb, false, pad) && pad.pressureR2 == 255 && pad.pressureL2 == 0 &&
          pad.buttons == (input::ps1::kCross | input::ps1::kR2), "USB input maps accelerator and buttons");
    std::array<uint8_t, 78> bt{};
    bt[0] = 0x31;
    std::copy(usb.begin() + 1, usb.end(), bt.begin() + 2);
    uint32_t crc = 0xFFFFFFFF;
    for (int i = -1; i < 74; ++i) {
        const uint8_t byte = i < 0 ? 0xA1 : bt[size_t(i)];
        for (unsigned bit = 0; bit < 8; ++bit) {
            const bool feedback = ((crc ^ (byte >> bit)) & 1) != 0;
            crc >>= 1; if (feedback) crc ^= 0xEDB88320;
        }
    }
    crc = ~crc;
    for (unsigned i = 0; i < 4; ++i) bt[74 + i] = uint8_t(crc >> (8 * i));
    Check(input::DecodeDualSenseInput(bt, true, pad) && pad.pressureR2 == 255 && pad.pressureL2 == 0 &&
          pad.analog == std::array<uint8_t, 4>{128,128,128,128}, "enhanced Bluetooth input retains accelerator and sticks");
    const auto goodPad = pad;
    bt[8] ^= 1;
    Check(!input::DecodeDualSenseInput(bt, true, pad) && pad.pressureR2 == goodPad.pressureR2, "bad Bluetooth CRC leaves input untouched");
    const std::array<uint8_t, 10> simple = {1,128,128,128,128,0x28,8,0,0,255};
    Check(input::DecodeDualSenseInput(simple, true, pad) && pad.pressureR2 == 255 && (pad.buttons & input::ps1::kCross), "simple Bluetooth input before effects start");
    Check(!input::DecodeDualSenseInput(std::span(usb).first(10), false, pad), "truncated USB input rejected");
    input::PadTables mappings;
    std::array<uint8_t, 0x200> object{};
    std::array<uint8_t, 20> calibration{};
    std::array<uint8_t, 44> tables{};
    tables.fill(31);
    const auto pedals = input::TriggerPedalTable(tables.data() + 11);
    std::copy(pedals.begin(), pedals.end(), tables.begin() + 11);
    input::InitTracker(object.data() + input::pad_object::kTracker, mappings);
    input::PollPad(object.data(), pad, mappings, calibration.data(), 2);
    input::BuildRaceLogical(object.data(), tables.data());
    auto word = [&](size_t at) { return unsigned(object[at]) | unsigned(object[at + 1]) << 8; };
    Check(word(input::pad_object::kValues + 4) == 255 && word(input::pad_object::kValues + 6) == 0 &&
          (word(input::pad_object::kAnalogFlags) & 12) == 12, "decoded Bluetooth R2 reaches native logical gas without brake");

    shell::GraphicsSettings graphics;
    Check(!graphics.modernCarReflections,"legacy car reflections remain the default");
    graphics.Parse("modern_car_reflections", "1");
    Check(shell::VrSettings{}.renderScale == 100,"default VR eye resolution");
    Check(graphics.staticCourseCache,"static course cache defaults to on");
    graphics.Parse("render_height", "2160");
    shell::GraphicsSettings restored;
    std::istringstream settings(graphics.Serialize());
    std::string line;
    while (std::getline(settings, line)) { const auto at = line.find('='); if (at != std::string::npos) restored.Parse(line.substr(0, at), line.substr(at + 1)); }
    Check(restored == graphics && restored.renderHeight * 16 / 9 == 3840, "4K fixed resolution survives settings round trip");
    Check(restored.staticCourseCache,"static course cache survives settings round trip");
    restored.Parse("static_course_cache","0");
    Check(!restored.staticCourseCache,"static course cache can be disabled");
    Check(restored.modernCarReflections,"modern car reflections survive settings round trip");
    Check(restored.carReflections,"car reflections are on by default");
    restored.Parse("car_reflections", "off");
    Check(!restored.carReflections && !restored.modernCarReflections, "car reflections can be turned off");
    restored.Parse("car_reflections", "modern");
    Check(restored.carReflections && restored.modernCarReflections, "modern car reflections survive the tri-state key");
    restored.Parse("car_reflections", "original");
    Check(restored.carReflections && !restored.modernCarReflections, "original car reflections survive the tri-state key");
    restored.Parse("render_height", "99999");
    Check(restored.renderHeight == 0, "invalid fixed resolution falls back to window scale");
    const shell::GraphicsSettings lowSpec = shell::GraphicsSettings::LowSpec();
    Check(lowSpec.msaa == 1 && lowSpec.outputHeight == 720 && !lowSpec.carReflections,
          "low spec preset renders at 720p without MSAA or car reflections");
    Check(shell::GraphicsSettings::Vanilla().renderScale == 100 && shell::GraphicsSettings::Modern().renderScale == 100 &&
              shell::GraphicsSettings::LowSpec().renderScale == 100,
          "every preset keeps the scene scale at 100%: Resolution is the output knob");
    Check(shell::GraphicsSettings::Modern().modernCarReflections && shell::GraphicsSettings::Modern().carReflections,
          "the Modern preset uses modern car reflections");
    shell::GraphicsSettings outputHeight;
    outputHeight.Parse("output_height", "900");
    Check(outputHeight.outputHeight == 900, "the output height parses");
    outputHeight.Parse("output_height", "99999");
    Check(outputHeight.outputHeight == 0, "an invalid output height falls back to the display");
    shell::GraphicsSettings lowSpecRestored;
    std::istringstream lowSpecSettings(lowSpec.Serialize());
    while (std::getline(lowSpecSettings, line)) { const auto at = line.find('='); if (at != std::string::npos) lowSpecRestored.Parse(line.substr(0, at), line.substr(at + 1)); }
    Check(lowSpecRestored == lowSpec, "low spec preset survives the settings round trip");

    // The PC SETTINGS page derives every row from the settings: stepping the preset updates the rows it changes.
    shell::PcSettings preset;
    Check(shell::PcRowOf(preset, shell::kPcRowCount - 1).index == 2, "the preset row starts Custom");
    Check(shell::StepPcRow(preset, shell::kPcRowCount - 1, -1) && preset.graphics == shell::GraphicsSettings::Vanilla(), "the preset steps left to Vanilla");
    Check(shell::PcRowOf(preset, 1).index == 0 && shell::PcRowOf(preset, 5).index == 0 && shell::PcRowOf(preset, 6).index == 0,
          "the Vanilla preset updates frame rate, anti-aliasing and textures immediately");
    Check(shell::StepPcRow(preset, shell::kPcRowCount - 1, -1) && preset.graphics == shell::GraphicsSettings::LowSpec(), "the preset steps left to Low spec");
    Check(shell::PcRowOf(preset, 4).index == 0, "the Low spec preset sets Resolution to 720p immediately");
    Check(shell::PcRowOf(preset, 4).values.size() == 4 && shell::PcRowOf(preset, 4).values[3] == "Display",
          "the Resolution row offers Display as the sharpest option");
    Check(shell::StepPcRow(preset, 4, 1) && preset.graphics.outputHeight == 900, "the Resolution row steps up to 900p");
    shell::PcSettings stepping;
    stepping.graphics = shell::GraphicsSettings::Modern();
    Check(shell::StepPcRow(stepping, shell::kPcRowCount - 1, -1) && stepping.graphics == shell::GraphicsSettings::Vanilla(), "the preset row steps left from Modern");
    Check(shell::StepPcRow(stepping, shell::kPcRowCount - 1, 1) && stepping.graphics == shell::GraphicsSettings::Modern(), "the preset row steps right back to Modern");
    stepping.graphics = shell::GraphicsSettings{};
    Check(shell::StepPcRow(stepping, shell::kPcRowCount - 1, 1) && stepping.graphics == shell::GraphicsSettings::Modern(), "Custom steps right to Modern");
    stepping.graphics = shell::GraphicsSettings{};
    Check(shell::StepPcRow(stepping, shell::kPcRowCount - 1, -1) && stepping.graphics == shell::GraphicsSettings::Vanilla(), "Custom steps left to Vanilla");
    stepping.graphics = shell::GraphicsSettings::LowSpec();
    Check(shell::StepPcRow(stepping, shell::kPcRowCount - 1, 1) && stepping.graphics == shell::GraphicsSettings::Vanilla(), "Low spec steps right to Vanilla");
    stepping.powerUnits = gt2::PowerUnits::kHp;
    stepping.graphics.mirrorDrawDistance = 0;
    Check(shell::StepPcRow(stepping, 10, 1) && stepping.graphics.mirrorDrawDistance == 500,
          "mirror distance steps independently of the preset and power rows");
    Check(shell::kPcRowCount == 13 && shell::PcRowOf(stepping, 11).label == std::string("Power Units") && shell::StepPcRow(stepping, 11, 1) && stepping.powerUnits == gt2::PowerUnits::kPs,
          "the Power Units row still steps to PS");

    struct CounterStream final : audio::StreamSource {
        size_t cursor = 0;
        void MixStream(float* out, size_t frames) override { std::fill(out, out + frames * 2, 0.25f); cursor += frames; }
    } stream;
    auto mixer = std::make_unique<audio::Mixer>();
    mixer->SetStream(&stream);
    std::array<float, 64> output{};
    mixer->Mix(output.data(), 32);
    Check(stream.cursor == 32 && output[0] != 0, "stream plays before overlay");
    {
        audio::ScopedMixPause pause;
        output.fill(0);
        mixer->Mix(output.data(), 32);
        Check(stream.cursor == 32 && std::all_of(output.begin(), output.end(), [](float f) { return f == 0; }), "overlay stops output and stream advancement");
        { audio::ScopedMixPause nested; }
        mixer->Mix(output.data(), 32);
        Check(stream.cursor == 32, "nested pause cannot prematurely resume audio");
    }
    mixer->Mix(output.data(), 32);
    Check(stream.cursor == 64, "closing overlay resumes stream at its previous position");
    // A looping tyre/engine voice must freeze with its mixer, not keep repeating behind the pause menu.
    auto raceMixer = std::make_unique<audio::Mixer>();
    auto referenceMixer = std::make_unique<audio::Mixer>();
    std::array<uint8_t, 16> loop{};
    loop[1] = 7; // loop end + repeat + loop start
    for (size_t i = 2; i < loop.size(); ++i) loop[i] = uint8_t(i * 13);
    audio::VoiceRequest voice;
    voice.address = 0x200 / 8; voice.volumeLeft = voice.volumeRight = 0x3FFF;
    int8_t handle = -1, referenceHandle = -1;
    raceMixer->Upload(0x200, loop); referenceMixer->Upload(0x200, loop);
    raceMixer->Play(&handle, voice); referenceMixer->Play(&referenceHandle, voice);
    std::vector<float> mixed(4096), referenceMixed(4096);
    raceMixer->Mix(mixed.data(), 2048); referenceMixer->Mix(referenceMixed.data(), 2048);
    Check(mixed == referenceMixed && std::any_of(mixed.begin(), mixed.end(), [](float f) { return f != 0; }), "looping race voice plays before pause");
    CounterStream raceStream;
    raceMixer->SetStream(&raceStream);
    raceMixer->SetPaused(true);
    std::fill(mixed.begin(), mixed.end(), 0.0f);
    raceMixer->Mix(mixed.data(), 2048);
    Check(raceStream.cursor == 0 && std::all_of(mixed.begin(), mixed.end(), [](float f) { return f == 0; }), "race pause freezes voices and music together");
    { audio::ScopedMixPause overlay; }
    raceMixer->Mix(mixed.data(), 2048);
    Check(raceStream.cursor == 0 && std::all_of(mixed.begin(), mixed.end(), [](float f) { return f == 0; }), "closing overlay does not resume an already paused race");
    raceMixer->SetStream(nullptr);
    raceMixer->SetPaused(false);
    std::fill(referenceMixed.begin(), referenceMixed.end(), 0.0f);
    raceMixer->Mix(mixed.data(), 2048); referenceMixer->Mix(referenceMixed.data(), 2048);
    Check(mixed == referenceMixed && raceMixer->ActiveVoices() == 1, "looping race voice resumes sample-identically");
    raceMixer->SetVoicesPaused(true);
    raceMixer->SetStream(&raceStream);
    std::fill(mixed.begin(), mixed.end(), 0.0f);
    raceMixer->Mix(mixed.data(), 2048);
    Check(raceStream.cursor == 2048 && std::all_of(mixed.begin(), mixed.end(), [](float f) { return f == .25f; }),
          "voice-only pause leaves the independent music stream available");
    raceMixer->SetPaused(true);
    std::fill(mixed.begin(), mixed.end(), 0.0f);
    raceMixer->Mix(mixed.data(), 2048);
    Check(raceStream.cursor == 2048 && std::all_of(mixed.begin(), mixed.end(), [](float f) { return f == 0; }),
          "full menu pause silences both the previously paused engine and active race music");
    raceMixer->SetPaused(false);
    raceMixer->SetStream(nullptr);
    std::fill(mixed.begin(), mixed.end(), 0.0f);
    raceMixer->Mix(mixed.data(), 2048);
    Check(std::all_of(mixed.begin(), mixed.end(), [](float f) { return f == 0; }), "menu without music has no lingering engine sound");
    raceMixer->SetVoicesPaused(false);
    std::fill(referenceMixed.begin(), referenceMixed.end(), 0.0f);
    raceMixer->Mix(mixed.data(), 2048); referenceMixer->Mix(referenceMixed.data(), 2048);
    Check(mixed == referenceMixed, "restarting driving resumes race voices without advancing them in menus");
    if (discPath) {
        DiscImage disc(discPath);
        const auto exe = LoadExeImage(disc);
        const auto& previousProfile = ActiveProfile();
        SetActiveProfile(ProfileOf(exe)); // The installer also validates standalone Arcade discs.
        GtfsVolume vol(disc);
        Check(!shell::AttractDemoFilePath(LoadOverlayImage(disc, 1), vol, 1).empty(), "disc attract replay resolves");
        auto checkArcade = [&] {
            // The combined disc keeps the Simulation build: the Arcade tables are read through the Arcade layout.
            const GuestImage arcadeExe = IsCombinedDisc(disc) ? UiLayout(exe, true) : exe;
            auto overlay = [&](uint32_t index) {
                GuestImage image = LoadOverlayImage(disc, index);
                return IsCombinedDisc(disc) ? UiLayout(std::move(image), true) : image;
            };
            const auto assets = arcade::ArcadeMenuAssets::Load(disc, vol);
            Check(assets.data.LegacyText(0x800F8227) == "CAR SELECTION", "Arcade English text relocation");
            Check(assets.data.LegacyText(0x800F845F).find("%d") != std::string::npos, "Arcade course length format");
            Check(!assets.data.courses[0].empty(), "Arcade road course list resolves");
            const auto movies = ReadStreamMovieTable(arcadeExe);
            const auto vlc = ReadGtVlcTable(overlay(5), kMovieVlcTableAddress);
            Check(vlc.entries == ReadGtVlcTable(overlay(2), kCourseMovieVlcTableAddress).entries,
                  "course and movie AC tables match");
            GtMovieReader reader(disc, StreamFileLba(disc), movies.at(5));
            GtMovieReader::Frame frame;
            Check(reader.NextFrame(frame), "course preview has a video frame");
            const auto codes = GtFrameToMdecCodes(frame.data.data(), frame.data.size(), vlc);
            Check(!DecodeMovieFrame(MdecCoreFromExe(arcadeExe), codes).rgb.empty(), "course preview decodes");
            if (IsCombinedDisc(disc)) {
                Check(assets.data.Text(0x800F82B1) == "TRANSMISSION", "combined disc's moved Arcade strings");
                for (uint32_t address : {0x800F8295u, 0x800F829Au, 0x800F829Du, 0x800F82A3u, 0x800F82FAu, 0x800F8323u, 0x800F8334u,
                                         0x800F8347u, 0x800F8352u, 0x800F8361u, 0x800F836Du, 0x800F8375u, 0x800F837Au, 0x800F838Au,
                                         0x800F839Au, 0x800F839Fu, 0x800F83B1u, 0x800F83C4u, 0x800F83D8u, 0x800F83E4u, 0x800F841Fu,
                                         0x800F842Eu, 0x800F8445u, 0x800F845Fu, 0x800F8469u, 0x800F8475u, 0x800F8490u})
                    Check(!assets.data.Text(address).empty(), "combined disc Arcade text literal");
                Check(assets.data.Text(0x800F8490).find("Courses") != std::string::npos,
                      "combined disc's longer Arcade string is not truncated");
                shell::TitleMenu title(LoadOverlayImage(disc, 1), 1);
                Check(title.Widget().count == 9, "combined title menu has the Arcade Mode row");
                const RaceMenuAssets race = RaceMenuAssets::Load(disc, vol, RaceMenuAssets::Pictures::kSettings);
                Check(race.Text(0x801C6EE7) == "RESULTS" && race.Text(0x801C6F03) == "TOTAL TIME",
                      "combined race post-race text resolves");
            }
        };
        if (ProfileOf(exe).arcade) {
            checkArcade();
        } else {
            if (IsCombinedDisc(disc)) {
                SetCombinedArcadeFlow(true);
                try { checkArcade(); } catch (...) { SetCombinedArcadeFlow(false); throw; }
                SetCombinedArcadeFlow(false);
            }
            const bool pal = ProfileOf(disc).build == ExeBuild::kSimEu;
            const auto logoPath = pal ? "carlogo/nprinp--.tim" : "carlogo/nprinn--.tim";
            if (vol.Has(logoPath)) {
                const auto logo = menu::LoadMenuCarLogo(vol, PackCarId("nprin"));
                Check(logo && logo->image == menu::ParseMenuCarLogo(vol.Read(logoPath)).image, "regional Primera/G20 logo");
            }
            if (pal) {
                const auto layout = TitleAssets::Load(disc, vol).SimLayoutScreens();
                career::CareerState state{};
                shell::OptionsScreen options(layout, state);
                for (int i = 0; i < 60; ++i) options.Update(nullptr, nullptr);
                Check(!options.Frame().empty(), "European Simulation Options opens");
                const auto race = RaceMenuAssets::Load(disc, vol, RaceMenuAssets::Pictures::kSettings);
                for (uint32_t table : {0x8005C364u, 0x8005C384u}) {
                    const auto turbo = race.ovl0.Get<uint32_t>(table + 5 * 4);
                    Check(race.ovl0.Get<int16_t>(turbo + 0x2C) == career::kTuneIntercooler, "PAL Turbo intercooler entry");
                }
            }
            const auto data = menu::MenuData::Load(disc, vol);
            const auto pages = MenuPages::Load(vol);
            const auto assets = MenuAssets::Load(disc, vol);
            Check(pages.Count() > 0 && !pages.Page(0).items.empty(), "Simulation home page resolves");
            Check(!data.career.raceCarKinds.empty() && !assets.strings.empty(), "Simulation career and menu text load");
            { // 0x8001B9AC case 0x9D: fewer than two racing bodies fill out the Change Type control (0x8007D024 black TILE)
                using namespace gt2;
                // The Racing Modification page's id is data: the 0x9C item's target. Page ids are not a stable
                // constant (page 1000 is a parts page on the PAL pack), so follow the disc's own link.
                uint32_t racingPage = 0;
                bool racingPageFound = false;
                for (uint32_t id = 0; id < pages.Count() && !racingPageFound; ++id) {
                    for (const MenuItem& item : pages.Page(id).items) {
                        if (item.Type() != 0x9C || !item.Has(menu_item_flag::kAction)) continue;
                        const uint32_t target = item.Target();
                        if (target == 0 || target >= pages.Count()) continue;
                        const MenuPage page = pages.Page(target);
                        if (std::any_of(page.items.begin(), page.items.end(), [](const MenuItem& it) { return it.Type() == 0x9D; })) {
                            racingPage = target;
                            racingPageFound = true;
                            break;
                        }
                    }
                }
                Check(racingPageFound, "Racing Modification page has a Change Type control");
                auto carWithBodies = [&](bool two) {
                    for (size_t i = 0; i < data.career.cars.Count(); ++i) {
                        const uint32_t carId = data.career.cars.BaseAt(i).carId;
                        const auto config = CatalogueCarConfig(data.career.tables, carId);
                        if (!config) continue;
                        career::GarageCar car{};
                        car.carId = carId;
                        car.config = *config;
                        career::TuneSheet sheet{};
                        try {
                            career::LoadCarSheet(sheet, car, data.career.tables);
                        } catch (const std::exception&) {
                            continue;
                        }
                        const int bodies = career::RacingBodyCount(sheet);
                        if (two ? bodies >= 2 : bodies == 1) return carId;
                    }
                    throw std::runtime_error("no catalogue car with the wanted racing-body count");
                };
                auto changeTypeFilled = [&](uint32_t carId) {
                    const auto config = CatalogueCarConfig(data.career.tables, carId);
                    career::CareerState state = career::NewCareer({});
                    state.garage.count = 1;
                    state.garage.currentCar = 0;
                    state.garage.cars[0].carId = carId;
                    state.garage.cars[0].config = *config;
                    menu::CareerMenuActions actions(state, data);
                    menu::MenuRuntime runtime(pages, data, actions);
                    runtime.Start(racingPage);
                    for (int i = 0; i < 8; ++i) runtime.Update({});
                    const MenuItem* change = nullptr;
                    for (const MenuItem& item : runtime.Page().items)
                        if (item.Type() == 0x9D) change = &item;
                    Check(change != nullptr, "Racing Modification page has a Change Type control");
                    const MenuFrame frame = BuildMenuFrame(assets, runtime.Page(), runtime.RenderState(assets));
                    return std::any_of(frame.prims.begin(), frame.prims.end(), [&](const MenuPrim& p) {
                        return p.kind == MenuPrim::kTile && p.colour[0] == 0 && p.x[0] == change->x0 && p.y[0] == change->y0 &&
                               p.w == change->x1 - change->x0 && p.h == change->y1 - change->y0;
                    });
                };
                Check(changeTypeFilled(carWithBodies(false)), "one racing body fills out the Change Type control");
                Check(!changeTypeFilled(carWithBodies(true)), "two or more racing bodies keep the Change Type control");
            }
        }
        audio::MusicPlayer music, reference;
        music.Open(discPath, exe); reference.Open(discPath, exe);
        music.Play(0, true); reference.Play(0, true);
        std::vector<float> actual(88200), expected(88200);
        music.MixStream(actual.data(), 44100); reference.MixStream(expected.data(), 44100);
        Check(actual == expected && std::any_of(actual.begin(), actual.end(), [](float f) { return f != 0; }), "disc music reference plays non-silent audio");
        music.SetPaused(true);
        std::fill(actual.begin(), actual.end(), 0.0f);
        music.MixStream(actual.data(), 44100);
        Check(std::all_of(actual.begin(), actual.end(), [](float f) { return f == 0; }), "race music pause is silent");
        music.SetPaused(false);
        std::fill(expected.begin(), expected.end(), 0.0f);
        music.MixStream(actual.data(), 44100); reference.MixStream(expected.data(), 44100);
        Check(actual == expected, "race music resumes sample-identically at the paused position");
        SetActiveProfile(previousProfile);
    }
}

static void CheckDepthBands() {
    using namespace gt2view;
    DrawItem hud; // HUD, menus and panels: the top band, in front of the cockpit
    Check(DepthBand(hud, false) == 3, "2D layers stay above the desktop cockpit");
    DrawItem cabin; cabin.space = kSpaceScreen; cabin.cabinDepth = 1;
    Check(DepthBand(cabin, false) == 1, "the cabin keeps its own band");
    DrawItem world; world.space = kSpaceWorld;
    Check(DepthBand(world, false) == 0, "the course keeps the scene band");
    DrawItem controls; controls.space = kSpaceWorld; controls.cabinDepth = 2;
    Check(DepthBand(controls, false) == 2, "tracked controls keep the control band");
    Check(DepthBand(cabin, true) == 3 && DepthBand(hud, true) == 3, "stereo screen layers keep the top band");
}

static void CheckLicenceBonusModelMotion() {
    using namespace gt2;
    menu::OverlayModelCamera camera = menu::ModelViewCamera(0x160, 0x1E0); // 0x8004E070
    camera.floor = false;                                                 // 0x8004E080
    const int16_t startYaw = camera.yaw;
    menu::LicenceBonusModelMotion(camera, 1); // 0x8004E804(camera, t): the licence BONUS's GT car
    Check(camera.position[2] == (1 * 0x80000) / 0x5A + 0x40000, "licence bonus camera: z at t = 1");
    Check(camera.roll == -534, "licence bonus camera: roll at t = 1");
    Check(camera.pitch == -0x20 && camera.position[0] == 0, "licence bonus camera: pitch and x");
    Check(camera.yaw == ((startYaw + 0x84 - 1) & 0x3FFF), "licence bonus camera: yaw at t = 1");
    menu::LicenceBonusModelMotion(camera, 0x5A);
    Check(camera.position[2] == 0xC0000 && camera.roll == 0, "licence bonus camera: settled at t = 90");
}

static void CheckRidePose() {
    gt2game::RidePose ride;
    gt2::sim::CarPose car{};
    gt2::camera::RaceCamera cam{};
    cam.position = 1;
    for (int i = 0; i < 3; ++i) car.rotation[i][i] = cam.view.m[i][i] = 4096;
    for (int tick = 0; tick < 80; ++tick) {
        const int sign = tick % 2 ? 1 : -1;
        car.worldPosition = {tick < 10 ? 0 : sign * 2400, 0, -tick * 145000};
        car.rotation[1][2] = cam.view.m[1][2] = int16_t(sign * 12);
        car.rotation[2][1] = cam.view.m[2][1] = int16_t(-sign * 12);
        cam.view.t[0] = car.worldPosition[0];
        cam.view.t[1] = sign * 12 * 80;
        cam.view.t[2] = car.worldPosition[2] + 4096 * 80;
        ride.Step(car, cam);
        const auto shown = ride.Body(car);
        const auto& view = ride.View(cam);
        Check(shown.worldPosition[2] == car.worldPosition[2], "steady forward speed has no camera lag");
        Check(view.view.t[0] == shown.worldPosition[0], "camera and body share lateral correction");
        if (tick > 30) {
            Check(std::abs(shown.worldPosition[0]) < 900, "repeated contact chatter attenuated");
            Check(std::abs(shown.rotation[1][2]) <= 4 && std::abs(view.view.t[1]) < 400, "acceleration pitch chatter attenuated");
        }
    }
    for (int tick = 0; tick < 40; ++tick) {
        const int sign = tick % 2 ? 1 : -1;
        car.worldPosition = {sign * 2400, std::max(0, 65536 - tick * 4096), -80 * 145000};
        for (int i = 0; i < 3; ++i) cam.view.t[i] = car.worldPosition[i];
        ride.Step(car, cam, true);
        const auto shown = ride.Body(car);
        Check(std::abs(shown.worldPosition[1] - car.worldPosition[1]) <= 1311, "impact follows jump and landing");
        Check(std::abs(shown.worldPosition[2] - car.worldPosition[2]) <= 5243, "wall stops forward motion");
        if (tick > 25)
            Check(std::abs(shown.worldPosition[0]) < 500, "sustained wall contact suppresses lateral chatter");
    }
    ride.Reset();
    car = {};
    cam = {};
    for (int i = 0; i < 3; ++i) car.rotation[i][i] = cam.view.m[i][i] = 4096;
    for (int tick = 0; tick < 40; ++tick) {
        const int compression = tick % 2 ? 9000 : 0;
        car.worldPosition[1] = -compression;
        cam.view.t[1] = 65536 - compression;
        ride.Step(car, cam, true, [](auto& fitted) { fitted.worldPosition[1] = 0; });
        Check(ride.Body(car).worldPosition[1] == 0, "road stop supports compressed body");
        Check(ride.View(cam).view.t[1] == 65536, "chase pivot follows fitted body on alternate contacts");
    }
    ride.Reset();
    cam.position = 1;
    for (int tick=0;tick<24;++tick) {
        car.worldPosition[2] = cam.view.t[2] = std::min(tick, 5) * 65536;
        ride.Step(car, cam, tick == 6);
        const int lead = ride.View(cam).view.t[2] - car.worldPosition[2];
        if (tick == 6) Check(lead > 8000 && lead < 26000, "chase absorbs sudden stop");
        if (tick == 23) Check(std::abs(lead) < 32, "chase settles at rest");
    }
    car.worldPosition[0] += 30 * 65536;
    ride.Step(car, cam);
    Check(ride.Body(car).worldPosition == car.worldPosition, "teleport clears ride history");
    cam.lookBack = 1;
    cam.view.m[2][2] = -4096;
    ride.Step(car, cam);
    Check(ride.View(cam).view.m[2][2] == -4096, "look back cuts immediately");
    ride.Reset();
    cam.view.t[1] = 500;
    Check(ride.View(cam).view.t[1] == 500, "replay uses unfiltered camera");
}

int main(int argc, char** argv) {
    try {
        CheckRidePose();
        {
            const uint8_t compact[] = {2,0,0,0, 0,0,0,0, 8,0,0,0};
            const auto pages = gt2::ParseMenuPackIndex(compact, 20);
            Check(pages.Count() == 2 && pages.ReadLength(1) == 12, "implicit last menu page end");
            for (uint32_t size : {0u, 7u, 8u}) {
                bool rejected = false;
                try { gt2::ParseMenuPackIndex(compact, size); }
                catch (const std::runtime_error&) { rejected = true; }
                Check(rejected, "missing or invalid menu pack boundary");
            }
        }
        {
            gt2::ReplayFile replay;
            replay.raceBlock[0xA] = 2;
            replay.raceBlock[9] = 1;
            replay.SetSimulationDamage(true);
            Check(replay.SimulationDamage(), "Simulation replay retains enabled damage");
            Check(replay.raceBlock[9] == 1, "Simulation replay retains GT event tables");
            replay.raceBlock[0x5A] = 1;
            replay.cars.resize(1);
            gt2::ReplayStream stream;
            stream.Init(false, gt2::ReplayStream::kPlayerCapacity);
            stream.Record(gt2::ReplayFrame{});
            stream.End(false);
            replay.stream = stream.Bytes();
            const auto loaded = gt2::ParseReplayFile(gt2::WriteReplayFile(replay, {}));
            Check(loaded.SimulationDamage() && loaded.raceBlock[9] == 1, "saved replay roundtrip preserves GT damage and event tables");
            auto rally = replay;
            rally.raceBlock[0xA] = 11;
            rally.raceBlock[0x5A] = 2;
            rally.cars.resize(2);
            for (uint8_t kind : {uint8_t(1), uint8_t(2)}) {
                rally.cars[1].slot[0x8E] = kind;
                const auto saved = gt2::ParseReplayFile(gt2::WriteReplayFile(rally, {}));
                Check(saved.cars.size() == 2 && saved.cars[1].kind() == kind, "saved rally retains CPU or ghost rival");
            }
            auto copied = replay;
            copied.SetSimulationDamage(false);
            Check(!copied.SimulationDamage() && replay.SimulationDamage(), "replay damage is independent of later settings");
            replay.raceBlock[0xA] = 3;
            Check(!replay.SimulationDamage(), "licence replay ignores Simulation damage marker");
            replay.raceBlock[0xA] = 2; replay.raceBlock[9] = 0;
            Check(!replay.SimulationDamage(), "Arcade replay keeps original damage rules");
        }
        { // a dirt event's ghost file (gt2formats/replay.h ParseDirtGhostFile): a RAM image of the race overlay from 0x801D585C
            std::vector<uint8_t> bytes(0x1200, 0);
            const uint32_t carId = gt2::PackCarId("goasr");
            bytes[0xA] = 11;   // game mode
            bytes[0xD] = 1;    // countdown
            bytes[0xF] = 1;    // laps
            bytes[0x5A] = 1;   // one car
            std::memcpy(bytes.data() + 0x5C, &carId, 4);
            bytes[0x5C + 0x8D] = 1; // grid slot
            bytes[0x5C + 0x8E] = 3; // the recorded driver's entry kind
            gt2::ReplayStream stream;
            stream.Init(false, gt2::ReplayStream::kPlayerCapacity);
            gt2::ReplayFrame frame{};
            frame.buttons = 4; // throttle
            for (int i = 0; i < 5; i++) stream.Record(frame);
            stream.End(false);
            std::memcpy(bytes.data() + gt2::kDirtGhostStreamOffset, stream.Bytes().data(),
                        std::min(stream.Bytes().size(), bytes.size() - gt2::kDirtGhostStreamOffset));
            const gt2::ReplayFile ghost = gt2::ParseDirtGhostFile(bytes);
            Check(ghost.GameMode() == 11 && ghost.Laps() == 1 && ghost.Countdown() == 1, "dirt ghost: race block");
            Check(ghost.cars.size() == 1 && ghost.cars[0].carId == carId, "dirt ghost: the recorded car slot");
            Check(ghost.cars[0].gridSlot() == 1 && ghost.cars[0].kind() == 3, "dirt ghost: the recorded grid slot and entry");
            Check(gt2::ReplayStream::FromBytes(ghost.stream).Frames() == 5, "dirt ghost: the recorded stream");
            auto rejected = [](std::vector<uint8_t> b) {
                try { gt2::ParseDirtGhostFile(b); } catch (const std::exception&) { return true; }
                return false;
            };
            std::vector<uint8_t> noCar = bytes;
            noCar[0x5A] = 0;
            Check(rejected(noCar), "dirt ghost: no car rejected");
            Check(rejected(std::vector<uint8_t>(bytes.begin(), bytes.begin() + 0x200)), "dirt ghost: short file rejected");
            std::vector<uint8_t> badSlot = bytes;
            badSlot[0x5C + 0x8D] = 6; // outside the six-slot grid
            Check(rejected(badSlot), "dirt ghost: grid slot 6 rejected");
            std::vector<uint8_t> openStream = bytes;
            openStream[gt2::kDirtGhostStreamOffset + 0x0C] = 0; // the recording was not ended
            Check(rejected(openStream), "dirt ghost: an unended stream rejected");
            std::vector<uint8_t> cutStream = bytes;
            cutStream[gt2::kDirtGhostStreamOffset + 0x10] = 0x00; // 0x1000 used bytes, past the file's stream data
            cutStream[gt2::kDirtGhostStreamOffset + 0x11] = 0x10;
            Check(rejected(cutStream), "dirt ghost: used data outside the file rejected");
        }
        { // a dirt event's ghost (mode 11, pad slot 1): 0x800140A4's look - see-through once the start hold is over, a
          // normal car during it (the recording's own start), per the career's ghost option + 0xB5
            gt2::sim::CarDrawInputs in;
            in.padSlot = 1;
            in.gameMode = 11;
            in.ghostOption = 1; // Type1
            Check(gt2::sim::CarDrawRule(in).group == gt2::sim::kCarDrawGhostLook, "rally ghost: see-through after the start");
            in.hold = 180;
            Check(gt2::sim::CarDrawRule(in).group != gt2::sim::kCarDrawGhostLook, "rally ghost: normal car during the start hold");
            in.hold = 0;
            in.ghostOption = 2; // Type2: the ghost look only within 3 m
            in.dx = 0x40000;
            Check(gt2::sim::CarDrawRule(in).group != gt2::sim::kCarDrawGhostLook, "rally ghost: Type2 normal when far");
            in.dx = 0;
            Check(gt2::sim::CarDrawRule(in).group == gt2::sim::kCarDrawGhostLook, "rally ghost: Type2 see-through up close");
            in.dx = 0x40000;
            in.ghostOption = 0; // "No Ghost": not drawn in mode 6, the ghost look in another mode
            Check(gt2::sim::CarDrawRule(in).group == gt2::sim::kCarDrawGhostLook, "rally ghost: No Ghost in mode 11");
            in.ghostToggle = 0; // Select
            Check(!gt2::sim::CarDrawRule(in).drawn, "rally ghost: Select hides it");
        }
        for (uint8_t speed : std::array<uint8_t, 3>{0, 80, 100}) {
            const auto shell = gt2::sim::EventRaceShell(speed);
            const auto damaged = gt2::sim::EventRaceShell(speed, true);
            Check(gt2::sim::ShellControlClass(damaged, false) == 2, "GT event damage enabled at setup");
            Check(gt2::sim::ShellControlClass(damaged, true) == 0, "GT dirt event remains undamaged");
            Check(shell.gameMode == 2, "GT event uses mode 2 before constants are built");
            Check(shell.byte801D5869 == (speed == 0 ? 1 : 0), "GT event preserves standing/rolling start");
            Check(gt2::sim::ShellControlClass(shell, false) == 0, "GT events have no wheel damage");
            Check(gt2::sim::ShellControlClass(shell, true) == 0, "GT dirt events have no wheel damage");
        }
        {
            gt2::sim::ShellState arcade;
            arcade.gameMode = 2; arcade.modeFlag65 = 0; arcade.modeFlag5D = 1;
            Check(gt2::sim::ShellControlClass(arcade, false) == 2, "Arcade damage option remains enabled");
            arcade.modeFlag5D = 0;
            Check(gt2::sim::ShellControlClass(arcade, false) == 0, "Arcade damage option remains disabled");
        }
        CheckRegionalUiTail();
        CheckMenuRaceSetup();
        CheckGmPagePictures();
        CheckDepthBands();
        CheckLicenceBonusModelMotion();
        CheckRegionalCareerScreens(argc > 1 ? argv[1] : nullptr);
        {
            // An indexed row validates nibble order and PS1 BGR555 conversion.
            std::vector<uint8_t> tim(66, 0);
            tim[0] = 0x10; tim[4] = 8; tim[8] = 44; tim[16] = 16; tim[18] = 1;
            tim[22] = 31; tim[25] = 0x7c;
            tim[52] = 14; tim[60] = 1; tim[62] = 1; tim[64] = 0x21;
            const auto picture = gt2::DecodeBootTim(tim);
            Check(picture.width == 4 && picture.height == 1 && picture.rgb[0] == 255 &&
                  picture.rgb[1] == 0 && picture.rgb[2] == 0 && picture.rgb[5] == 255,
                  "boot TIM palette and packed pixel order");
            tim.resize(65);
            bool rejectedTim = false;
            try { (void)gt2::DecodeBootTim(tim); } catch (const std::exception&) { rejectedTim = true; }
            Check(rejectedTim, "boot TIM rejects truncated pixels");
            if (argc > 1) {
                gt2::DiscImage disc(argv[1]);
                const auto exe = gt2::LoadExeImage(disc);
                for (const char* name : {"logo-scea.tim", "notice.tim"}) {
                    const auto image = gt2::LoadBootImage(exe, name);
                    Check(image.width == 640 && image.height == 512 && image.rgb.size() == 640 * 512 * 3,
                          "original boot artwork decodes from installed disc");
                }
            }
        }
        CheckPcChanges(argc > 1 ? argv[1] : nullptr);
        std::vector<uint8_t> paddedGzip = {0x1F,0x8B,8,0,0,0,0,0,0,3,1,3,0,0xFC,0xFF,'a','b','c',0xC2,0x41,0x24,0x35,3,0,0,0};
        paddedGzip.resize(2048, 0);
        Check(gt2::Gunzip(paddedGzip) == std::vector<uint8_t>({'a','b','c'}), "gzip trailer in padded VOL entry");
        paddedGzip[18] ^= 1;
        bool corruptRejected = false;
        try { (void)gt2::Gunzip(paddedGzip); } catch (const std::exception&) { corruptRejected = true; }
        Check(corruptRejected, "padded gzip must still validate CRC");
        // The rendered road must agree with collision height across positive/negative cell boundaries.
        for (int32_t height : {-8388609, -4194304, -1, 0, 4194303, 4194304, 8388608}) {
            gt2::TrackChunk c;
            c.centre = {0, height, 0};
            c.cellOrigin = {0, 0};
            c.road.vertices = {{0, 0, 640}, {64, 0, 640}, {64, 64, 640}, {0, 64, 640}};
            gt2::TrackPolygon p; p.vertex = {0, 1, 2, 3}; p.primCode = 0x28;
            const int32_t point[] = {32768, 0, 32768};
            const double physical = gt2::sim::InterpolateRoadHeight(c, p, point) / 65536.0;
            const auto rendered = gt2::TrackVertexToWorld(c, c.road.vertices[0]);
            Check(std::abs(rendered[1] - physical) < 0.0001, "rendered road does not match collision height");
        }
        using gt2::input::DualSenseReportTransport;
        using gt2::input::DualSenseTransport;
        Check(DualSenseReportTransport(64, 48) == DualSenseTransport::Usb, "USB report capabilities");
        Check(DualSenseReportTransport(78, 547) == DualSenseTransport::Bluetooth, "Bluetooth maximum report is longer than effect report");
        Check(DualSenseReportTransport(78, 48) == DualSenseTransport::Unsupported &&
              DualSenseReportTransport(12, 78) == DualSenseTransport::Unsupported &&
              DualSenseReportTransport(78, 65535) == DualSenseTransport::Unsupported, "reject invalid HID capabilities");
        const auto off = gt2::input::DualSenseReport({}, false, 0);
        Check(off[0] == 2 && off[3] == 0 && off[4] == 0 && off[11] == 5 && off[22] == 5, "USB effect release");
        const auto usb = gt2::input::DualSenseReport({1, 200, 8, 3}, false, 0);
        Check(usb[1] == 15 && usb[3] == 127 && usb[4] == 100, "PS1 motors to DualSense rumble");
        const auto halfRumble = gt2::input::DualSenseReport({1, 200, 8, 3, 50}, false, 0);
        const auto quarterRumble = gt2::input::DualSenseReport({1, 200, 8, 3, 25}, false, 0);
        const auto mutedRumble = gt2::input::DualSenseReport({1, 200, 8, 3, 0}, true, 0);
        Check(halfRumble[3] == 63 && halfRumble[4] == 50 && quarterRumble[3] == 31 && quarterRumble[4] == 25, "vibration strength scales both physical motors");
        Check(mutedRumble[5] == 0 && mutedRumble[6] == 0 && mutedRumble[13] == usb[11] && mutedRumble[24] == usb[22], "muting Bluetooth vibration preserves adaptive triggers");
        Check(usb[11] == 0x21 && usb[12] == 0xFC && usb[13] == 3 && usb[14] == 0xC0 && usb[17] == 0x3F, "accelerator zone mask/force");
        const auto bt = gt2::input::DualSenseReport({1, 200, 8, 3}, true, 31);
        Check(bt[0] == 0x31 && bt[1] == 0xF0 && bt[2] == 0x10, "Bluetooth header/sequence");
        Check(bt[13] == usb[11] && bt[24] == usb[22], "Bluetooth effect payload offset");
        // Independent bit-polynomial remainder including the HID output prefix.
        uint32_t remainder = 0xFFFFFFFF;
        for (int i = -1; i < 74; ++i) {
            const uint8_t byte = i < 0 ? 0xA2 : bt[size_t(i)];
            for (unsigned bit = 0; bit < 8; ++bit) {
                const bool feedback = ((remainder ^ (byte >> bit)) & 1) != 0;
                remainder >>= 1; if (feedback) remainder ^= 0xEDB88320;
            }
        }
        const uint32_t actual = uint32_t(bt[74]) | uint32_t(bt[75]) << 8 | uint32_t(bt[76]) << 16 | uint32_t(bt[77]) << 24;
        Check(actual == ~remainder, "Bluetooth CRC32");

        std::vector<uint8_t> career(0x7C9C);
        const auto original = career;
        Check(!gt2::arcade::TierOpen(career, 0), "new save should not have licence tier");
        gt2::pc::SetUnlocks(true, true);
        Check(gt2::arcade::TierOpen(career, 0), "course unlock override");
        gt2::ArcadeMenuData menu;
        menu.classes[0].cars.resize(3); menu.classes[6].cars.resize(5);
        const auto unlocked = gt2::arcade::ComputeClassUnlocks(menu, career);
        Check(unlocked.classSOpen && unlocked.classS.size() == 3 && unlocked.bonus.size() == 5, "car unlock overrides full roster");
        gt2::pc::SetUnlocks(false, false);
        Check(!gt2::arcade::TierOpen(career, 0) && career == original, "cheats are reversible without changing saves");

        const auto path = std::filesystem::temp_directory_path() / "gt2-invalid-disc-test.raw2352";
        { std::ofstream out(path, std::ios::binary); std::array<char, 2352> bytes{}; out.write(bytes.data(), bytes.size()); }
        bool rejected = false;
        try { gt2::DiscImage bad(path.string()); } catch (const std::exception&) { rejected = true; }
        Check(rejected, "truncated disc must be rejected");
        Check(std::filesystem::remove(path), "failed disc constructor must release the file");

        { // a dataset fingerprint names the save folder; an unregistered version still gets its own suffix
            Check(gt2::DatasetSuffix("be0dc795dbc8aca62d812ab5443edd8c82a2d979").empty(), "retail tables keep the original folder");
            Check(gt2::DatasetSuffix("03092e33fd4a2990bb6fd9b0c33f775227f8692b") == "aspec", "A-Spec tables use the aspec suffix");
            Check(gt2::DatasetSuffix("3e100467293cb53e574ed83a134b2d15ee8ce830") == "plus", "GT2+ tables use the plus suffix");
            Check(gt2::DatasetSuffix("a2526857eb6c9940c443a74683541d661e45abcc").empty() &&
                  gt2::DatasetSuffix("4c916e3b65bf66ecf3d6e1f1e42d2e682007f20a").empty(),
                  "retail arcade tables keep the arcade folder");
            Check(gt2::DatasetSuffix("0123456789abcdef") == "01234567", "unknown tables get their own suffix");
            Check(gt2::InstallFolder("simulation", "") == "simulation" && gt2::InstallFolder("combined", "aspec") == "combined-aspec",
                  "install folders carry the suffix");
        }
        { // a modified dataset's install folder reuses its retail mode's HD texture pack
            const auto folder = std::filesystem::temp_directory_path() /
                ("gt2-texture-pack-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
            Check(std::filesystem::create_directory(folder), "create isolated texture pack fixture");
            std::filesystem::create_directories(folder / "textures" / "simulation");
            std::filesystem::create_directories(folder / "simulation-aspec");
            gt2::generated::SetRoot((folder / "simulation-aspec" / "disc.raw2352").string());
            Check(gt2::generated::root == folder / "textures" / "simulation", "A-Spec uses the simulation HD pack");
            std::filesystem::create_directories(folder / "textures" / "simulation-aspec");
            gt2::generated::SetRoot((folder / "simulation-aspec" / "disc.raw2352").string());
            Check(gt2::generated::root == folder / "textures" / "simulation-aspec", "a dataset-specific HD pack wins");
            std::filesystem::create_directories(folder / "simulation-aspec" / "textures" / "simulation");
            gt2::generated::SetRoot((folder / "simulation-aspec" / "disc.raw2352").string());
            Check(gt2::generated::root == folder / "simulation-aspec" / "textures" / "simulation", "local retail pack takes priority over common packs");
            std::filesystem::create_directories(folder / "simulation-aspec" / "textures" / "simulation-aspec");
            gt2::generated::SetRoot((folder / "simulation-aspec" / "disc.raw2352").string());
            Check(gt2::generated::root == folder / "simulation-aspec" / "textures" / "simulation-aspec", "local dataset pack takes priority");
            gt2::generated::root.clear();
            Check(std::filesystem::remove_all(folder) > 0, "texture pack test folders removed");
        }
        { // card file names come from the disc's executable (GT2+ appends 7C so both games coexist)
            gt2::GuestImage exe;
            exe.base = 0x80010000;
            exe.bytes.resize(0x92000);
            exe.profile = &gt2::SimProfile();
            std::memcpy(exe.bytes.data() + (0x80091C94u - exe.base), "BASCUS-94455GAME7C", 18);
            std::memcpy(exe.bytes.data() + (0x80091AB8u - exe.base), "BASCUS-94455REPL7C", 18);
            const gt2::SaveFileIds ids = gt2::ReadSaveFileIds(exe);
            Check(ids.game == "BASCUS-94455GAME7C" && ids.replay == "BASCUS-94455REPL7C", "card names come from the executable");
        }
        { // a GT2+ save lands beside an existing vanilla save without changing it
            auto find = [](const std::vector<gt2::MemoryCardFile>& files, const std::string& name) -> const gt2::MemoryCardFile* {
                for (const auto& f : files) if (f.name == name) return &f;
                return nullptr;
            };
            gt2::SetActiveSaveFileIds({});
            std::vector<uint8_t> card = gt2::career::FormatMemoryCard();
            gt2::career::CareerSave save;
            save.header.assign(0x200, 0);
            save.header[0] = 'S'; save.header[1] = 'C'; save.header[3] = 4;
            gt2::career::StoreCareerOnCard(card, save);
            const auto before = gt2::ReadMemoryCardFiles(card);
            const gt2::MemoryCardFile* vanilla = find(before, "BASCUS-94455GAME");
            Check(vanilla != nullptr, "vanilla save is on the card");
            const std::vector<uint8_t> vanillaBytes = vanilla->bytes;
            gt2::SetActiveSaveFileIds({"BASCUS-94455GAME7C", "BASCUS-94455REPL7C"});
            gt2::career::StoreCareerOnCard(card, save);
            const auto files = gt2::ReadMemoryCardFiles(card);
            const gt2::MemoryCardFile* stillVanilla = find(files, "BASCUS-94455GAME");
            Check(stillVanilla != nullptr && find(files, "BASCUS-94455GAME7C") != nullptr, "both saves coexist");
            Check(stillVanilla->bytes == vanillaBytes, "GT2+ save leaves the vanilla save byte-identical");
            Check(gt2::career::LoadCareerFromCard(card).CrcOk(), "the active GT2+ save loads");
            gt2::SetActiveSaveFileIds({});
        }
        { // 0x80017500: a GT event race session counts in the career's total races (+0x48), not in the ranking count (+0x54)
            gt2::career::CareerRecord record{};
            gt2::career::AddRaceEntry(record);
            Check(record.word48 == 1 && record.races == 0, "a race session adds only to the total races");
            gt2::career::AddRaceEntry(record);
            Check(record.word48 == 2, "every race session counts");
            record.races = 10; // a save from before the writer was ported: total races behind the ranked races
            gt2::career::AddRaceEntry(record);
            Check(record.word48 == 11, "the first race repairs a total below the ranked races");
        }
        for (const auto& profile : gt2::KnownProfiles()) {
            if (profile.build != gt2::ExeBuild::kArcadeUs11) continue;
            const bool rev1 = profile.Data(gt2::HudStrings::kBase, -1) == 0x801C69F0u;
            const size_t stride = rev1 ? 6467 : 5759;
            std::vector<uint8_t> file(7 * stride);
            std::memcpy(file.data(), "Lap", 4);
            std::memcpy(file.data() + stride + (rev1 ? 412 : 411), "Continue\0\0Exit", 15);
            if (rev1) {
                std::memcpy(file.data() + stride + 497, "2PLAYER BATTLE", 15);
                std::memcpy(file.data() + stride + 1349, "%d.%dkgm/%drpm", 15);
                std::memcpy(file.data() + stride + 3056, "PLAYER 2 WINS !!", 17);
            }
            const auto strings = gt2::ArcadeRaceStrings(file, 1, profile);
            if (rev1) Check(strings.At(profile.Data(0x801C6E3Du, -1)) == "2PLAYER BATTLE" &&
                            strings.At(profile.Data(0x801C7185u, -1)) == "%d.%dkgm/%drpm" &&
                            strings.At(profile.Data(0x801C782Bu, -1)) == "PLAYER 2 WINS !!", "Rev1 Arcade race text facts");
            Check(strings.At(profile.Data(0x801C6DE8u, -1)) == "Continue" &&
                  strings.At(profile.Data(0x801C6DF2u, -1)) == "Exit", "US Arcade pause labels by revision");
        }
        { // US Arcade v1.1 moved the revisionMenu text block and its strings; reference constants map to the new offsets.
            gt2::ArcadeMenuData revisionMenu;
            revisionMenu.textBase = 0x800F8290u;
            revisionMenu.text.assign(0x330, 0);
            std::memcpy(revisionMenu.text.data() + 0x162, "Max Speed", 10); // v1.1 address of the reference 0x800F8334
            Check(revisionMenu.LegacyText(0x800F8334u) == "Max Speed", "v1.1 arcade text map");
            Check(revisionMenu.Text(0x800F83F2u) == "Max Speed", "v1.1 arcade text base");
            std::memcpy(revisionMenu.text.data() + 0x100, "Weight Reduction", 17);
            Check(revisionMenu.Text(0x800F8290u + 0x103u) == "Weight Reduction", "v1.1 text inside a string backs up to its start");
            Check(revisionMenu.Text(0x800F8290u + 0x100u) == "Weight Reduction", "v1.1 text at a string start is unchanged");
        }
        { // the arcade title's blocks drift the same way (reference addresses land a few bytes into the string)
            gt2::TitleAssets title;
            title.titleTextAt = 0x801B9330u;
            title.titleText = {'D', 'E', 'L', 'E', 'T', 'E', 0, 'O', 'P', 'T', 'I', 'O', 'N', 'S', 0};
            Check(title.Text(0x801B9333u) == "ETE", "reference text preserves intentional substring offsets");
            title.textProfile = &gt2::KnownProfiles()[4];
            Check(title.Text(gt2::TitleAssets::kBuildTextTag + 0x801B9333u) == "DELETE", "title text inside a string backs up to its start");
            Check(title.Text(gt2::TitleAssets::kBuildTextTag + 0x801B9337u) == "OPTIONS", "title text at a string start is unchanged");
        }
        { // 0x8005F7C8: retail reads the upgrade slots only; GT2+'s fix also counts the stock kit (stage 0, not the
          // NA dummy row 0), and belongs to the GT2+ executable alone.
            gt2::career::TuneSheet sheet{};
            Check(!gt2::career::HasTurboKit(sheet, false) && !gt2::career::HasTurboKit(sheet, true), "NA sheet has no Turbo section");
            sheet.turboKitRow[0] = 7;
            Check(!gt2::career::HasTurboKit(sheet, false), "retail: a stock-only turbo has no Turbo section");
            Check(gt2::career::HasTurboKit(sheet, true), "GT2+: the stock turbo shows the Turbo section");
            sheet.turboKitRow[0] = 0;
            sheet.turboKitRow[3] = 12;
            Check(gt2::career::HasTurboKit(sheet, false), "an upgraded turbo kit shows the Turbo section");
            gt2::GuestImage exe;
            exe.fileSha1 = "3030aa271c0a4022fc69ce09d76a6bc75e69a32a"; // retail US Simulation v1.2
            Check(!gt2::IsGt2Plus(exe), "retail and A-Spec keep the retail rule");
            exe.fileSha1 = "9d733c40f91b7ff5c6b4e4141ce3ebf8f4f5bde1"; // GT2+ Complete Simulation
            Check(gt2::IsGt2Plus(exe), "GT2+ applies its own fix");
            const auto savedFix = gt2::pc::turboSectionFix;
            gt2::pc::turboSectionFix = gt2::pc::TurboSectionFix::kAuto;
            Check(!gt2::pc::AppliesTurboSectionFix(false) && gt2::pc::AppliesTurboSectionFix(true), "turbo fix Auto follows the disc");
            gt2::pc::turboSectionFix = gt2::pc::TurboSectionFix::kOn;
            Check(gt2::pc::AppliesTurboSectionFix(false) && gt2::pc::AppliesTurboSectionFix(true), "turbo fix On applies to every disc");
            gt2::pc::turboSectionFix = gt2::pc::TurboSectionFix::kOff;
            Check(!gt2::pc::AppliesTurboSectionFix(true), "turbo fix Off keeps the retail menu");
            gt2::pc::turboSectionFix = savedFix;
        }
        { // ps vs hp display (GT2+ metric-horsepower patch)
            gt2::metricPower = false;
            Check(gt2::DisplayPower(300) == 295, "hp conversion");
            Check(gt2::DisplayPowerText("%dhp / %drpm") == "%dhp / %drpm", "hp label and format preserved");
            gt2::metricPower = true;
            Check(gt2::DisplayPower(300) == 300, "PS value shown unchanged");
            Check(gt2::DisplayPowerText("%dhp / %drpm") == "%dPS / %drpm", "PS label preserves rpm formatting");
            Check(gt2::DisplayPowerText("~%dHP") == "~%dPS", "PS event restriction label");
            Check(gt2::DisplayPowerText(" hp") == " PS", "PS graph label");
            Check(gt2::DisplayPowerText("PS") == "PS", "metric disc label unchanged");
            gt2::metricPower = false;
            // Auto shows PS only on a GT2+ disc; hp / PS force the unit.
            const auto savedUnits = gt2::powerUnits;
            gt2::powerUnits = gt2::PowerUnits::kAuto;
            gt2::gt2PlusDisc = false;
            gt2::ApplyPowerUnits();
            Check(!gt2::metricPower, "power units Auto: retail shows hp");
            gt2::gt2PlusDisc = true;
            gt2::ApplyPowerUnits();
            Check(gt2::metricPower, "power units Auto: GT2+ shows PS");
            gt2::powerUnits = gt2::PowerUnits::kHp;
            gt2::ApplyPowerUnits();
            Check(!gt2::metricPower, "power units hp overrides GT2+");
            gt2::powerUnits = gt2::PowerUnits::kPs;
            gt2::ApplyPowerUnits();
            Check(gt2::metricPower, "power units PS overrides retail");
            gt2::powerUnits = savedUnits;
            gt2::gt2PlusDisc = false;
            gt2::ApplyPowerUnits();
            { // the old power_units=hp default migrates to Auto; ps / the new key keep an explicit choice
                const auto settingsPath = std::filesystem::temp_directory_path() / "gt2-power-units-test.txt";
                auto load = [&] { return gt2::shell::PcSettings::Load(settingsPath.string()).powerUnits; };
                { std::ofstream out(settingsPath); out << "power_units=hp\n"; }
                Check(load() == gt2::PowerUnits::kAuto, "legacy power_units=hp migrates to Auto");
                { std::ofstream out(settingsPath); out << "power_units=ps\n"; }
                Check(load() == gt2::PowerUnits::kPs, "legacy power_units=ps stays PS");
                { std::ofstream out(settingsPath); out << "power_units_mode=hp\n"; }
                Check(load() == gt2::PowerUnits::kHp, "power_units_mode=hp selects hp");
                gt2::shell::PcSettings written;
                written.powerUnits = gt2::PowerUnits::kHp;
                written.Save(settingsPath.string());
                Check(load() == gt2::PowerUnits::kHp, "power units round trip");
                Check(std::filesystem::remove(settingsPath), "power units test file removed");
            }
        }
        {
            gt2::CourseVisibility grid;
            grid.nx=grid.nz=2;grid.models=4;grid.origin={0,0};grid.scale={.05f,.05f};
            grid.cells={{0},{1},{2},{3}};
            const float inside[3]={5,0,5},boundary[3]={10,0,10},outside[3]={1,0,5};
            Check(gt2view::CourseVisibleModels(grid,inside)==std::vector<uint8_t>({1,0,0,0}),"course PVS selects cell");
            Check(gt2view::CourseVisibleModels(grid,boundary)==std::vector<uint8_t>({1,1,1,1}),"course PVS unions head and mirror margin");
            Check(gt2view::CourseVisibleModels(grid,outside).empty(),"course PVS outside extent keeps full scene");
            Check(gt2view::CourseVisibleModels(grid,nullptr).empty(),"course PVS unknown camera keeps full scene");
            grid.cells[3].clear();
            Check(gt2view::CourseVisibleModels(grid,boundary).empty(),"course PVS absent source cell keeps full scene");
        }
        std::cout << checks << " regression checks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
