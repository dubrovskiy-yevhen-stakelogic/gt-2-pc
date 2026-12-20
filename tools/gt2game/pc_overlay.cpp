#include "game/shell/race_field.h"
#include "online_controls.h"
#include <cmath>
#include "pc_overlay.h"
#include <charconv>
#ifdef __ANDROID__
#include "quest_refresh_profiles.h"
#include "android_host.h"
#include <jni.h>
#elif !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <SDL.h>
#endif
#include "game/audio/music_player.h"
#include "gt2_version.h"
#include "gt2formats/generated_world.h"
#if defined(_WIN32) || defined(__ANDROID__)
#include "pack_download.h"
#endif
#include "gt2formats/hd_media.h"
#include "gt2formats/json.h"
#include "gt2formats/model_set.h"
#include "gt2formats/car_info.h"
#include "gt2formats/units.h"
#include "game/shell/shared_vr_settings.h"
#include "movie_player.h"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif
#include "game_window.h"
#include "disc_launch.h"
#include "graphics_options.h"
#include "game/pc_features.h"
#include "game/audio/pause.h"
#include "game/career/cheats.h"
#include "game/career/campaign_storage.h"
#include "campaign_confirmation.h"
#include <chrono>
#include <cstring>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <map>
#include <stdexcept>
#include <tuple>

namespace gt2game {
namespace {
std::string settingsPath, baseSettingsPath;
gt2::shell::VrSettings baseVrSettings;
#ifdef __ANDROID__
QuestRefreshProfiles refreshProfiles;
#endif
int adaptive = 60, rumble = 50, vrScale = -1, vrRefresh = 72;
bool profiler = false;
bool playStationIntro = true;
bool consoleStartupHandled = false;
bool gameChangeAvailable = false, gameChangeRequested = false, gameChangeDirect = false;
std::string gameChangePreference;
bool discImportAvailable = false, discImportRequested = false;
int foveation = 2;
int metricUnits = -1;
bool baseMetricUnits = true;
constexpr gt2view::HudVisibility kDefaultHudVisibility{};
gt2view::HudVisibility hudVisibility = kDefaultHudVisibility;
gt2::vr::DrivingSettings drivingSettings;
gt2::vr::ControlBindings controlBindings;
bool rightStickPedals = false;
gt2::vr::ControlBindings desktopBindings = gt2::vr::DesktopBindings();
gt2::input::KeyboardBindings keyboardBindings;
bool desktopCustom = false;
int introLowerCm = 200;
CockpitSettings cockpitSettings;
int raceView = -1;
std::map<std::string,int> carSeatHeights;
std::string cockpitCar;
bool cockpitCarHasGt4 = false, cockpitCarRequiresGt4 = false;
std::string CarSeatKey(const std::string& car, bool gt4) { return std::string(gt4?"gt4_":"gt2_")+car; }
bool CockpitCarGt4() { return cockpitCarRequiresGt4 || (gt2::gt4ModelSetEnabled && cockpitCarHasGt4); }

std::function<std::string()> racePhysicsLabel;
std::function<std::string(int)> racePhysicsToggle;
int raceOpponents = 5;
int raceOpponentSource = 0;
int careerLapsMultiplier = 1;
int careerTyreWearScale = 0; // the "Career tyre wear" scale: 0 off (default), 1, 2, 4 or 8
bool& gt4ModelSet = gt2::gt4ModelSetEnabled;
struct HudSetting { const char* label; const char* key; bool gt2view::HudVisibility::*member; };
constexpr HudSetting hudSettings[] = {
    {"Course map", "vr_hud_map", &gt2view::HudVisibility::map},
    {"Lap counter and times", "vr_hud_lap", &gt2view::HudVisibility::lap},
    {"Records and best lap", "vr_hud_records", &gt2view::HudVisibility::records},
    {"Speed / RPM / gear", "vr_hud_gauges", &gt2view::HudVisibility::gauges},
    {"Turbo gauge", "vr_hud_turbo", &gt2view::HudVisibility::turbo},
    {"Tyre indicators", "vr_hud_tyres", &gt2view::HudVisibility::tyres},
    {"Rear-view mirror", "vr_hud_mirror", &gt2view::HudVisibility::mirror},
    {"Start countdown", "vr_hud_countdown", &gt2view::HudVisibility::countdown},
    {"Driving warnings", "vr_hud_warnings", &gt2view::HudVisibility::warnings},
    {"Split times and messages", "vr_hud_messages", &gt2view::HudVisibility::messages},
    {"Replay caption", "vr_hud_replay", &gt2view::HudVisibility::replay},
    {"Movie skip hint", "vr_hud_movie_hint", &gt2view::HudVisibility::movieHint},
    {"Throttle / brake / steering", "vr_hud_meters", &gt2view::HudVisibility::meters}
};
constexpr uint32_t vertexBase = gt2view::SceneRenderer::kNativeUiVertexBase, fontRow = gt2view::SceneRenderer::kNativeFontRow;

#include "vr_type.inc"
std::vector<uint16_t> pauseStrip;
void UploadMenuAtlas(gt2view::SceneRenderer& renderer,std::vector<uint16_t>& atlas) {
    for(size_t i=0;i<std::size(vrCoverage);i+=2)atlas[672+vrCoverage[i]]=uint16_t(vrCoverage[i+1]);
    if(!pauseStrip.empty())for(int y=0;y<104;++y)
        std::copy_n(pauseStrip.data()+416*y,416,atlas.data()+1024*y+256);
    renderer.UploadVram(fontRow,144,atlas.data());
}
void UploadFont(gt2view::SceneRenderer& renderer) {
#ifdef _WIN32
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 256; info.bmiHeader.biHeight = -144;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HFONT font = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, FIXED_PITCH, L"Consolas");
    if (!dc || !bitmap || !font || !pixels) {
        if (font) DeleteObject(font); if (bitmap) DeleteObject(bitmap); if (dc) DeleteDC(dc);
        throw std::runtime_error("cannot create overlay font");
    }
    auto oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, font);
    PatBlt(dc, 0, 0, 256, 144, BLACKNESS);
    SetTextColor(dc, RGB(255, 255, 255)); SetBkColor(dc, RGB(0, 0, 0));
    for (int c = 32; c < 128; ++c) { const char ch = char(c); TextOutA(dc, ((c - 32) % 16) * 16, ((c - 32) / 16) * 24, &ch, 1); }
    GdiFlush();
    std::vector<uint16_t> atlas(1024 * 144);
    const auto* rgba = static_cast<const uint32_t*>(pixels);
    for (int y = 0; y < 144; ++y) for (int x = 0; x < 256; ++x) {
        const uint16_t v = uint16_t((rgba[y * 256 + x] & 255) >> 3);
        atlas[size_t(y) * 1024 + size_t(x)] = uint16_t(v | (v << 5) | (v << 10));
    }
    SelectObject(dc, oldFont); SelectObject(dc, oldBitmap); DeleteObject(font); DeleteObject(bitmap); DeleteDC(dc);
    UploadMenuAtlas(renderer,atlas);
#else
    // Compact built-in 5x7 lettering; no platform font files are required on the headset.
    static constexpr uint8_t glyphs[][5] = {
        {0x3e,0x51,0x49,0x45,0x3e},{0,0x42,0x7f,0x40,0},{0x42,0x61,0x51,0x49,0x46},
        {0x21,0x41,0x45,0x4b,0x31},{0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},
        {0x3c,0x4a,0x49,0x49,0x30},{1,0x71,9,5,3},{0x36,0x49,0x49,0x49,0x36},{6,0x49,0x49,0x29,0x1e},
        {0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},
        {0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,9,9,9,1},
        {0x3e,0x41,0x49,0x49,0x7a},{0x7f,8,8,8,0x7f},{0,0x41,0x7f,0x41,0},
        {0x20,0x40,0x41,0x3f,1},{0x7f,8,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},
        {0x7f,2,0x0c,2,0x7f},{0x7f,4,8,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
        {0x7f,9,9,9,6},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,9,0x19,0x29,0x46},
        {0x46,0x49,0x49,0x49,0x31},{1,1,0x7f,1,1},{0x3f,0x40,0x40,0x40,0x3f},
        {0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},{0x63,0x14,8,0x14,0x63},
        {7,8,0x70,8,7},{0x61,0x51,0x49,0x45,0x43}
    };
    std::vector<uint16_t> atlas(1024 * 144);
    for (int c = 32; c < 128; ++c) {
        const int upper = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
        const int index = upper >= '0' && upper <= '9' ? upper - '0' : upper >= 'A' && upper <= 'Z' ? upper - 'A' + 10 : -1;
        for (int x = 0; x < 5; ++x) for (int y = 0; y < 7; ++y) {
            bool pixel = index >= 0 && ((glyphs[index][x] >> y) & 1);
            if (c == '-') pixel = y == 3;
            if (c == '/') pixel = x + y == 5;
            if (c == ':') pixel = x == 2 && (y == 2 || y == 5);
            if (c == '.') pixel = x == 2 && y == 6;
            if (c == '%') pixel = x + y == 5 || (x == 0 && y < 2) || (x == 4 && y > 4);
            if (c == '(') pixel = x == (y == 0 || y == 6 ? 3 : 2);
            if (c == ')') pixel = x == (y == 0 || y == 6 ? 1 : 2);
            if (c == '+') pixel = y == 3 || (x == 2 && y > 0 && y < 6);
            if (!pixel) continue;
            for (int dy = 0; dy < 2; ++dy) for (int dx = 0; dx < 2; ++dx)
                atlas[size_t(((c - 32) / 16) * 24 + y * 2 + 4 + dy) * 1024 +
                      size_t(((c - 32) % 16) * 16 + x * 2 + 1 + dx)] = 0x7fff;
        }
    }
    UploadMenuAtlas(renderer,atlas);
#endif
}

template<size_t N> int Cycle(int value, const int (&values)[N], int direction) {
    const auto it = std::find(std::begin(values), std::end(values), value);
    const int index = it == std::end(values) ? 0 : int(it - std::begin(values));
    return values[(index + direction + int(N)) % int(N)];
}

void Save() {
    const auto dir = std::filesystem::path(settingsPath).parent_path();
    if (!dir.empty()) std::filesystem::create_directories(dir);
    const std::string temp = settingsPath + ".tmp";
    {
        std::ofstream out(temp, std::ios::trunc);
        out << "# Live overlay preferences; separate from earned progress.\n" << CurrentGraphics().Serialize();
        out << "hd_assets=" << int(gt2::hd::Enabled()) << '\n';
        for(unsigned i=0;i<gt2::generated::Count;++i)
            out<<"generated_"<<gt2::generated::keys[i]<<'='<<int((gt2::generated::categories>>i)&1u)<<'\n';
        out << "generated_world=" << int(gt2::generated::enabled) << '\n';
        out << "vr_ps1_intro=" << int(playStationIntro) << '\n';
        out << "race_opponents=" << raceOpponents << '\n';
        out << "race_opponent_source=" << raceOpponentSource << '\n';
        out << "race_laps_multiplier=" << careerLapsMultiplier << '\n';
        out << "career_tyre_wear_scale=" << careerTyreWearScale << '\n';
        out << "ai_catch_up=" << int(aiCatchUp) << '\n';
        out << "cpu_variation=" << int(cpuVariation) << '\n';
        out << "gt4_model_set=" << int(gt4ModelSet) << '\n';
        if (raceView >= 0) out << "race_view=" << raceView << "\nrace_view_version=2\n";
        for(const auto& [key,height]:carSeatHeights) out << "cockpit_car_height_" << key << '=' << height << '\n';
        out << "cockpit=" << int(cockpitSettings.enabled) << "\ncockpit_wheel=" << int(cockpitSettings.steeringWheel)
            << "\ncockpit_seat_height=" << cockpitSettings.seatHeightCm << "\ncockpit_seat_back=" << cockpitSettings.seatBackCm
            << "\ncockpit_clear_glass=" << int(cockpitSettings.clearGlass) << "\ncockpit_side_mirrors=" << int(cockpitSettings.sideMirrors) << "\ncockpit_mirror=" << int(cockpitSettings.mirror) << "\ncockpit_mirror_scale=" << cockpitSettings.mirrorScalePercent << '\n';
        out << "adaptive=" << adaptive << "\nrumble=" << rumble << "\nunlock_courses=" << int(gt2::pc::unlockCourses)
            << "\nunlock_cars=" << int(gt2::pc::unlockCars) << "\n";
        if (metricUnits >= 0) out << "units=" << (metricUnits ? "kmh" : "mph") << '\n';
        if (vrScale >= 0) out << "vr_render_scale=" << vrScale << "\n";
        out << "vr_driving_mode=" << drivingSettings.mode << "\nvr_motion_hand=" << drivingSettings.motionHand
            << "\nvr_steering_sensitivity=" << drivingSettings.sensitivity
            << "\nvr_steering_dead_zone=" << drivingSettings.deadZonePercent
            << "\nvr_wheel_toggle_grip=" << int(drivingSettings.toggleGrip)
            << "\nvr_wheel_height=" << drivingSettings.wheelHeightCm << "\nvr_wheel_distance=" << drivingSettings.wheelDistanceCm
            << "\nvr_wheel_radius=" << drivingSettings.wheelRadiusCm << "\nvr_intro_lower_cm=" << introLowerCm << '\n';
        out << "pc_right_stick_pedals=" << int(rightStickPedals) << '\n';
        out << "pc_custom_bindings=" << int(desktopCustom) << "\npc_brake_reverse=" << int(desktopBindings.brakeReverse)
            << "\npc_steering_stick=" << desktopBindings.steeringStick << '\n';
        for (size_t i=0;i<desktopBindings.source.size();++i) out << "pc_binding_" << i << '=' << desktopBindings.source[i] << '\n';
        for (size_t i=0;i<keyboardBindings.key.size();++i) out << "kb_binding_" << i << '=' << keyboardBindings.key[i] << '\n';
        out << "vr_brake_reverse=" << int(controlBindings.brakeReverse) << "\nvr_steering_stick=" << controlBindings.steeringStick << '\n';
        for (size_t i=0;i<controlBindings.source.size();++i) out << "vr_binding_" << i << '=' << controlBindings.source[i] << '\n';
        for (const auto& setting : hudSettings) out << setting.key << '=' << int(hudVisibility.*setting.member) << '\n';
        out << "profiler=" << int(profiler) << "\n";
        out << "vr_foveation=" << foveation << "\n";
#ifdef __ANDROID__
        refreshProfiles.Save(out);
#else
        out << "vr_refresh=" << vrRefresh << '\n';
#endif
        out << "unlock_sim_events=" << int(gt2::pc::unlockSimulationEvents)
            << "\ngt4_music=" << int(gt2::audio::useGt4Music.load())
            << "\nengine_audio=" << engineAudioMode
            << "\nsimulation_damage=" << int(gt2::pc::simulationDamage)
            << "\nvisual_damage=" << int(gt2::pc::visualDamage)
            << "\nlamp_glow=" << int(gt2::pc::lampGlow)
            << "\nlamp_quality=" << gt2::pc::lampQuality
            << "\nlamp_volume=" << int(gt2::pc::lampVolume)
            << "\nlamp_shadows=" << int(gt2::pc::lampShadows)
            << "\nlamp_damage=" << int(gt2::pc::lampDamage)
            << "\ncar_sound_gain=" << int(gt2::pc::carSoundGain)
            << "\nexpanded_garage=" << int(gt2::pc::expandedGarage)
            << "\nskip_race_replays=" << int(gt2::pc::skipRaceReplays)
            << "\nturbo_section=" << int(gt2::pc::turboSectionFix) << "\n";
        out.flush();
        if (!out) throw std::runtime_error("cannot write overlay settings");
    }
#ifdef _WIN32
    if (!MoveFileExW(std::filesystem::path(temp).c_str(), std::filesystem::path(settingsPath).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("cannot replace overlay settings");
#else
    std::filesystem::rename(temp, settingsPath);
#endif
    if(!gt2::shell::sharedVrSettingsPath.empty())
        gt2::shell::WritePreferences(gt2::shell::sharedVrSettingsPath,
            baseVrSettings.Serialize()+gt2::shell::VrPreferences(gt2::shell::ReadPreferences(settingsPath)));
}
}

void LoadOverlaySettings(const std::string& basePath) {
    const auto wheelDirectory = gt2::shell::sharedVrSettingsPath.empty() ? std::filesystem::path(basePath).parent_path()
        : std::filesystem::path(gt2::shell::sharedVrSettingsPath).parent_path();
    gt2::input::wheel::LoadSettings((wheelDirectory / "wheel-settings.txt").string());
#ifdef __ANDROID__
    refreshProfiles = {};
#endif
    adaptive = 60; rumble = 50; vrScale = -1; vrRefresh = 72; profiler = false; foveation = 2;
    hudVisibility = kDefaultHudVisibility; drivingSettings = {}; controlBindings = {}; introLowerCm = 200;
    cockpitSettings = {};
    raceView = -1;
    bool legacyOpenView = false;
    carSeatHeights.clear();
    raceOpponents = 5;
    raceOpponentSource = 0;
    careerLapsMultiplier = 1;
    careerTyreWearScale = 0;
    aiCatchUp = true;
    cpuVariation = false;
    gt4ModelSet = gt2::Gt4ModelSetInstalled();
    desktopBindings = gt2::vr::DesktopBindings(); desktopCustom = false; rightStickPedals = false;
    keyboardBindings = {};
    metricUnits = -1;
    playStationIntro = true;
    const auto base=gt2::shell::PcSettings::Load(basePath);
    baseSettingsPath = basePath;
    baseMetricUnits = base.metric; baseVrSettings=base.vr;
    gt2::powerUnits = base.powerUnits; // Auto follows the disc (GT2+ shows PS)
    gt2::hd::SetEnabled(true);
    gt2::generated::SetEnabled(false);
    gt2::generated::categories=gt2::generated::allCategories;
    gt2::pc::SetUnlocks(false, false);
    gt2::pc::unlockSimulationEvents = false;
    gt2::audio::useGt4Music = false;
    engineAudioMode = 0;
    gt2::pc::simulationDamage = false;
    gt2::pc::visualDamage = true;
    gt2::pc::lampGlow = false;
    gt2::pc::lampVolume = false;
    gt2::pc::lampShadows = false;
    gt2::pc::lampDamage = true;
    gt2::pc::lampQuality = 0;
    gt2::pc::skipRaceReplays = false;
    gt2::pc::carSoundGain = false;
    gt2::pc::expandedGarage = false;
    gt2::pc::turboSectionFix = gt2::pc::TurboSectionFix::kAuto;
    settingsPath = basePath + ".overlay";
    std::istringstream in(gt2::shell::MigrateRaceViewPreferences(gt2::shell::ReadPreferences(settingsPath))+"\n"+
        gt2::shell::VrPreferences(gt2::shell::MigrateRaceViewPreferences(gt2::shell::ReadPreferences(gt2::shell::sharedVrSettingsPath))));
    auto graphics = CurrentGraphics();
    bool courses = false, cars = false;
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos || line.empty() || line[0] == '#') continue;
        const auto key = line.substr(0, eq), value = line.substr(eq + 1);
        if (key == "hd_assets") gt2::hd::SetEnabled(value != "0");
        for(unsigned i=0;i<gt2::generated::Count;++i) {
            if(key!="generated_"+std::string(gt2::generated::keys[i]))continue;
            if(value=="0")gt2::generated::categories&=~(1u<<i);
            else if(value=="1")gt2::generated::categories|=1u<<i;
        }
        if (key == "generated_world") gt2::generated::SetEnabled(value == "1");
        else if (key == "race_opponent_source") { const int source=std::atoi(value.c_str()); raceOpponentSource=source>=0 && source<=2 ? source : 0; }
        else if (key == "race_opponents") raceOpponents=gt2::shell::ValidOpponentCount(std::atoi(value.c_str()));
        else if (key == "race_laps_multiplier") careerLapsMultiplier=gt2::shell::ValidLapsMultiplier(std::atoi(value.c_str()));
        else if (key == "career_tyre_wear_scale") careerTyreWearScale=gt2::shell::ValidTyreWearScale(std::atoi(value.c_str()));
        else if (key == "ai_catch_up") aiCatchUp = value == "1";
        else if (key == "cpu_variation") cpuVariation = value == "1";
        else if (key == "gt4_model_set") gt4ModelSet = value == "1";
        else if (key == "cockpit") legacyOpenView = value == "0";
        else if (key == "race_view") {
            if (value.size()==1 && value[0]>='0' && value[0]<='4') raceView=value[0]-'0';
        }
        else if (key.starts_with("cockpit_car_height_")) {
            const auto id=key.substr(19);
            if ((id.starts_with("gt2_") || id.starts_with("gt4_")) && id.size()>4 && id.size()<128 &&
                id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")==std::string::npos)
                carSeatHeights[id]=std::clamp(std::atoi(value.c_str()),CockpitSettings::kMinHeightCm,CockpitSettings::kMaxHeightCm);
        }
        else if (key == "cockpit_wheel") cockpitSettings.steeringWheel = value == "1";
        else if (key == "cockpit_seat_height") cockpitSettings.seatHeightCm = std::clamp(std::atoi(value.c_str()), CockpitSettings::kMinHeightCm, CockpitSettings::kMaxHeightCm);
        else if (key == "cockpit_seat_back") cockpitSettings.seatBackCm = std::clamp(std::atoi(value.c_str()), CockpitSettings::kMinBackCm, CockpitSettings::kMaxBackCm);
        else if (key == "cockpit_clear_glass") cockpitSettings.clearGlass = value == "1";
        else if (key == "cockpit_side_mirrors") cockpitSettings.sideMirrors = value == "1";
        else if (key == "cockpit_mirror") cockpitSettings.mirror = value == "1";
        else if (key == "cockpit_mirror_scale") cockpitSettings.mirrorScalePercent = std::clamp(std::atoi(value.c_str()), CockpitSettings::kMinMirrorScalePercent, CockpitSettings::kMaxMirrorScalePercent);
        else if (key == "vr_ps1_intro") playStationIntro = value != "0";
        else if (key == "units" && (value == "kmh" || value == "mph")) metricUnits = value == "kmh";
        else if (key == "pc_right_stick_pedals") rightStickPedals = value == "1";
        else if (key == "pc_custom_bindings") desktopCustom = value == "1";
        else if (key == "pc_brake_reverse") desktopBindings.brakeReverse = value == "1";
        else if (key == "pc_steering_stick") desktopBindings.steeringStick = std::clamp(std::atoi(value.c_str()),0,1);
        else if (key == "vr_brake_reverse") controlBindings.brakeReverse = value == "1";
        else if (key == "vr_steering_stick") controlBindings.steeringStick = std::clamp(std::atoi(value.c_str()),0,1);
        else if (key.starts_with("pc_binding_") || key.starts_with("kb_binding_") || key.starts_with("vr_binding_")) {
            size_t index = 0;
            const auto end = key.data() + key.size();
            const auto parsed = std::from_chars(key.data() + 11, end, index);
            if (parsed.ec != std::errc{} || parsed.ptr != end) continue;
            const int binding = std::atoi(value.c_str());
            if (key.starts_with("kb_")) {
                if (index < keyboardBindings.key.size())
                    gt2::input::AssignKeyboardKey(keyboardBindings, gt2::input::KeyboardAction(index), binding);
            } else {
                const bool touch = key.starts_with("vr_");
                auto& bindings = touch ? controlBindings : desktopBindings;
                const int count = touch ? int(std::size(gt2::vr::controlSources)) : int(std::size(gt2::vr::desktopControlSources));
                if (index < bindings.source.size()) bindings.source[index] = std::clamp(binding, 0, count - 1);
            }
        }
        else if (key == "vr_driving_mode") drivingSettings.mode = std::clamp(std::atoi(value.c_str()),0,2);
        else if (key == "vr_motion_hand") drivingSettings.motionHand = std::clamp(std::atoi(value.c_str()),0,1);
        else if (key == "vr_steering_sensitivity") drivingSettings.sensitivity = std::clamp(std::atoi(value.c_str()),50,200);
        else if (key == "vr_steering_dead_zone") drivingSettings.deadZonePercent = std::clamp(std::atoi(value.c_str()),0,10);
        else if (key == "vr_wheel_toggle_grip") drivingSettings.toggleGrip = std::atoi(value.c_str()) != 0;
        else if (key == "vr_wheel_height") drivingSettings.wheelHeightCm = std::clamp(std::atoi(value.c_str()),-60,0);
        else if (key == "vr_wheel_distance") drivingSettings.wheelDistanceCm = std::clamp(std::atoi(value.c_str()),20,75);
        else if (key == "vr_wheel_radius") drivingSettings.wheelRadiusCm = std::clamp(std::atoi(value.c_str()),8,40);
        else if (key == "vr_intro_lower_cm") introLowerCm = std::clamp(std::atoi(value.c_str()),0,2000);
        else if (key == "adaptive") adaptive = std::clamp(std::atoi(value.c_str()), 0, 100);
        else if (key == "rumble") { const int v = std::atoi(value.c_str()); rumble = v < 0 ? 50 : std::clamp(v, 0, 100); }
        else if (key == "vr_foveation") foveation = std::clamp(std::atoi(value.c_str()), 0, 3);
        else if (key == "profiler") profiler = value == "1";
#ifdef __ANDROID__
        else if (key == "vr_refresh" || key == "vr_appsw_gt2" || key == "vr_appsw_gt4") {
            refreshProfiles.Load(key, value);
            vrRefresh = refreshProfiles.native;
        }
#else
        else if (key == "vr_refresh") vrRefresh = std::clamp(std::atoi(value.c_str()), 72, 120);
#endif
        else if (key == "vr_render_scale") vrScale = std::clamp(std::atoi(value.c_str()), 50, 200);
        else if (key == "unlock_sim_events") gt2::pc::unlockSimulationEvents = value == "1";
        else if (key == "gt4_music") gt2::audio::useGt4Music = value == "1";
        else if (key == "engine_audio") engineAudioMode = value == "1" ? 1 : value == "2" ? 2 : 0;
        else if (key == "simulation_damage") gt2::pc::simulationDamage = value == "1";
        else if (key == "visual_damage") gt2::pc::visualDamage = value == "1";
        else if (key == "lamp_glow") gt2::pc::lampGlow = value == "1";
        else if (key == "lamp_quality") gt2::pc::lampQuality = std::clamp(std::atoi(value.c_str()),0,2);
        else if (key == "lamp_volume") gt2::pc::lampVolume = value == "1";
        else if (key == "lamp_shadows") gt2::pc::lampShadows = value == "1";
        else if (key == "lamp_damage") gt2::pc::lampDamage = value == "1";
        else if (key == "car_sound_gain") gt2::pc::carSoundGain = value == "1";
        else if (key == "expanded_garage") gt2::pc::expandedGarage = value == "1";
        else if (key == "skip_race_replays") gt2::pc::skipRaceReplays = value == "1";
        else if (key == "turbo_section") gt2::pc::turboSectionFix = gt2::pc::TurboSectionFix(std::clamp(std::atoi(value.c_str()), 0, 2));
        else if (key == "unlock_courses") courses = value == "1";
        else if (key == "unlock_cars") cars = value == "1";
        else {
            bool hudKey = false;
            for (const auto& setting : hudSettings) if (key == setting.key) {
                hudVisibility.*setting.member = value == "1"; hudKey = true; break;
            }
            if (!hudKey) graphics.Parse(key, value);
        }
    }
    if (raceView < 0 && legacyOpenView) raceView = 4;
    // Dev override: GT2_VISUAL_DAMAGE=0 forces the dents off regardless of the saved preference.
    if (const char* off = std::getenv("GT2_VISUAL_DAMAGE"); off && off[0] == '0' && off[1] == '\0') gt2::pc::visualDamage = false;
    SetGraphicsFromOverlay(graphics);
    gt2::pc::SetUnlocks(courses, cars);
}
bool OverlayDesktopCustomBindings() { return desktopCustom; }
const gt2::vr::ControlBindings& OverlayDesktopBindings() { return desktopBindings; }
const gt2::input::KeyboardBindings& OverlayKeyboardBindings() { return keyboardBindings; }
const gt2::vr::ControlBindings& OverlayControlBindings() { return controlBindings; }
const gt2::vr::DrivingSettings& OverlayDrivingSettings() { return drivingSettings; }
float OverlayIntroLowering() { return introLowerCm*.01f; }
const CockpitSettings& OverlayCockpitSettings() { return cockpitSettings; }
CockpitSettings OverlayCockpitSettings(const std::string& car,bool gt4) {
    auto result=cockpitSettings;
    if(const auto found=carSeatHeights.find(CarSeatKey(car,gt4));found!=carSeatHeights.end()) result.seatHeightCm=found->second;
    return result;
}
void SetOverlayCockpitCar(const std::string& car,bool requiredGt4) {
    cockpitCar=car;cockpitCarRequiresGt4=requiredGt4;
    cockpitCarHasGt4=!car.empty() && gt2::ModelSet(gt2::gt4ModelSetRoot).Has(car);
}
int OverlayRaceView() { return raceView; }
void RememberRaceView(int view) {
    if (view < 0 || view > 4 || raceView == view) return;
    raceView = view;
    Save();
}
int RaceOpponentSource() { return raceOpponentSource; }
int RaceOpponentCount() { return raceOpponents; }
int CareerLapsMultiplier() { return careerLapsMultiplier; }
int CareerTyreWearScale() { return careerTyreWearScale; }
void SetRaceOpponentCount(int count,bool persist) { raceOpponents=gt2::shell::ValidOpponentCount(count);if(persist)Save(); }
bool OverlayGt4ModelSet() { return gt4ModelSet; }
const gt2view::HudVisibility& OverlayHudVisibility() { return hudVisibility; }
bool OverlayMetricUnits(bool fallback) { return metricUnits < 0 ? fallback : metricUnits != 0; }
int OverlayVrScale() { return vrScale; }
int OverlayFoveation() { return foveation; }
int OverlayRefreshRate() { return vrRefresh; }
#ifdef __ANDROID__
void SelectRaceRefresh(GameWindow& window, bool imported) {
    refreshProfiles.imported = imported;
    const auto rates = window.RefreshRates();
    const int rate = refreshProfiles.Rate(rates);
    if (rate && window.SetRefreshRate(rate)) vrRefresh = rate;
    else {
        // A rejected request must not carry the previous race's AppSW into this one.
        vrRefresh = refreshProfiles.native;
        window.SetRefreshRate(vrRefresh);
    }
}
#endif
bool OverlayRightStickPedals() { return rightStickPedals; }
int AdaptivePedalStrength() { return adaptive; }
int OverlayRumbleStrength() { return rumble; }

namespace {
constexpr char repositoryUrl[]="https://github.com/dubrovskiy-yevhen-stakelogic/gt-2-pc";
void OpenRepository() {
#if defined(__ANDROID__)
    auto* vm=static_cast<JavaVM*>(android::JavaVm());
    auto activity=static_cast<jobject>(android::Activity());
    JNIEnv* env=nullptr;
    if(!vm || !activity || vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK) return;
    auto cls=env->GetObjectClass(activity);
    auto open=cls?env->GetMethodID(cls,"openRepository","(Ljava/lang/String;)V"):nullptr;
    auto url=open?env->NewStringUTF(repositoryUrl):nullptr;
    if(url)env->CallVoidMethod(activity,open,url);
    if(env->ExceptionCheck())env->ExceptionClear();
    if(url)env->DeleteLocalRef(url);
    if(cls)env->DeleteLocalRef(cls);
#elif defined(_WIN32)
    ShellExecuteA(nullptr,"open",repositoryUrl,nullptr,nullptr,SW_SHOWNORMAL);
#elif !defined(__EMSCRIPTEN__)
    SDL_OpenURL(repositoryUrl);
#endif
}

struct NativeCanvas {
    std::vector<gt2view::SceneVertex> vertices;
    size_t stretched = 0; // the first vertices fill the whole window (panel backgrounds); the rest keep 4:3
    void Quad(float x, float y, float w, float h, uint32_t color, int glyph = -1) {
        const int cx[] = {0,1,1,0,1,0}, cy[] = {0,0,1,0,1,1};
        for (int k = 0; k < 6; ++k) {
            gt2view::SceneVertex v{};
            v.pos[0] = (x + float(cx[k]) * w) / 400 - 1;
            v.pos[1] = (y + float(cy[k]) * h) / 300 - 1;
            v.pos[2] = 1;
            v.color[0] = float((color >> 16) & 255) / 255;
            v.color[1] = float((color >> 8) & 255) / 255;
            v.color[2] = float(color & 255) / 255;
            if (glyph >= 0) {
                v.flags = gt2view::kTextured | (2u << 8); v.page = fontRow << 16;
                v.texel[0] = float(glyph % 16 * 16 + cx[k] * 16);
                v.texel[1] = float(glyph / 16 * 24 + cy[k] * 24);
            }
            vertices.push_back(v);
        }
    }
    void Text(float x, float y, const std::string& value, uint32_t color = 0xe2e8f0, float scale = 1) {
        for (unsigned char c : value) {
            if (c >= 32 && c < 128) Quad(x, y, 16 * scale, 24 * scale, color, int(c) - 32);
            x += 12 * scale;
        }
    }
    // The 800x600 canvas keeps its 4:3 shape inside the window; anchorX/anchorY (-1, 0, 1) pin it to an edge.
    void Append(gt2view::SceneRenderer& renderer, std::vector<gt2view::DrawItem>& items, uint32_t base = vertexBase,
                float anchorX = 0, float anchorY = 0) {
        const size_t limit = base == vertexBase ? gt2view::SceneRenderer::kNativeUiVertexLimit : 8192;
        if (vertices.size() > limit) throw std::runtime_error("Native overlay vertex range exceeded");
        renderer.SetVertices(base, vertices);
        if (stretched) {
            gt2view::DrawItem background; background.firstVertex = base; background.vertexCount = uint32_t(stretched);
            background.mvp[0] = background.mvp[5] = background.mvp[10] = background.mvp[15] = 1;
            items.push_back(background);
        }
        gt2view::DrawItem layer; layer.firstVertex = base + uint32_t(stretched); layer.vertexCount = uint32_t(vertices.size() - stretched);
        const float aspect = VrMode() ? 4.f / 3.f : renderer.AspectRatio();
        const float sx = std::min(1.f, 4.f / 3.f / aspect), sy = std::min(1.f, aspect * 3.f / 4.f);
        layer.mvp[0] = sx; layer.mvp[5] = sy; layer.mvp[10] = layer.mvp[15] = 1;
        layer.mvp[12] = anchorX * (1 - sx); layer.mvp[13] = anchorY * (1 - sy);
        items.push_back(layer);
    }
};
// A keyboard key (platform/os/keys.h) for the bindings page; unknown codes keep their number.
std::string KeyLabel(int key) {
    if (key == 0) return "Unbound";
    if (key >= 'A' && key <= 'Z') return std::string(1, char(key));
    if (key >= '0' && key <= '9') return std::string(1, char(key));
    if (key >= gt2::keys::kF1 && key <= gt2::keys::kF12) return "F" + std::to_string(key - gt2::keys::kF1 + 1);
    switch (key) {
    case gt2::keys::kBack: return "Backspace";
    case gt2::keys::kTab: return "Tab";
    case gt2::keys::kReturn: return "Enter";
    case gt2::keys::kShift: return "Shift";
    case gt2::keys::kControl: return "Ctrl";
    case gt2::keys::kAlt: return "Alt";
    case gt2::keys::kEscape: return "Esc";
    case gt2::keys::kSpace: return "Space";
    case gt2::keys::kPageUp: return "Page Up";
    case gt2::keys::kPageDown: return "Page Down";
    case gt2::keys::kEnd: return "End";
    case gt2::keys::kHome: return "Home";
    case gt2::keys::kLeft: return "Left";
    case gt2::keys::kUp: return "Up";
    case gt2::keys::kRight: return "Right";
    case gt2::keys::kDown: return "Down";
    case gt2::keys::kInsert: return "Insert";
    case gt2::keys::kDelete: return "Delete";
    default: return "Key " + std::to_string(key);
    }
}

#include "vr_panel.inl"
void Panel(GameWindow& window, const std::string& title, const std::vector<std::string>& rows, int selected,
           const std::string& status, const std::string& footer) {
    GamePanel panel;
    panel.Draw(title,rows,selected,status,footer);
    std::vector<gt2view::DrawItem> items;
    panel.Append(window.Renderer(),items);
    items.back().blend=gt2view::kBlendAlpha;
    window.EndFrame(items);
}
gt2::career::CareerSave* cheatSave = nullptr;
const gt2::career::CareerData* cheatData = nullptr;
std::string cheatPath;
std::function<std::string()> arcadeGarageCheat;
const gt2::career::NewGameDefaults* campaignDefaults = nullptr;
bool campaignChanged = false;
std::vector<size_t> catalogue;
bool catalogueGt4 = false;

std::string ApplySimulationCheat(int action, size_t carIndex = 0) {
    using namespace gt2::career;
    if (!cheatSave || !cheatData) return "Enter GT Mode first. Cheats are disabled in races.";
    if (cheatPath.empty()) return "No career save path. No changes made.";
    try {
        auto candidate = *cheatSave;
        ApplyCheat(candidate, cheatData, action == 0 ? Cheat::GoldLicences : action == 1 ? Cheat::MaxCredits : action == 3 ? Cheat::AddAllCars : Cheat::AddCar, carIndex);
        SaveCheat(cheatPath, *cheatSave, candidate);
        *cheatSave = std::move(candidate);
        if (action == 3) return "Missing catalogue cars added. Garage: " + std::to_string(cheatSave->state.garage.count) + " / 4096. Saved.";
        return action == 0 ? "All licences: GOLD. Saved." : action == 1 ? "99,999,999 credits. Saved." : "Car added to garage. Saved.";
    } catch (const std::exception& e) { return std::string("Cheat failed: ") + e.what(); }
}

bool ShowCampaignManager(GameWindow& window) {
    using namespace gt2::career;
    int selected = 2, operation = -1;
    bool changed = false;
    CampaignConfirmation hold;
    auto last = std::chrono::steady_clock::now();
    std::string message = "Simulation progress only. Other card files are kept.";
    while (!window.Closed()) {
        if (!window.BeginFrame()) break;
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - last).count(); last = now;
        if (window.MenuPressed() || window.SettingsPressed() || window.Pressed(gt2::keys::kF10)) break;
        const bool back = window.Pressed(gt2::keys::kBack) || window.Pressed(gt2::keys::kEscape) ||
            (!VrMode() && window.PadPressed(gt2::input::ps1::kCircle));
        if (back) {
            if (operation < 0 || changed) break;
            operation = -1; selected = 2; hold = {}; continue;
        }
        if (changed) {
            if (window.Pressed(gt2::keys::kReturn)) break;
            Panel(window, "GT2 / CAMPAIGN SAVED", {"Continue to title", "Backup kept on this device.", "Restore it from Campaign / saves in GT Mode."}, 0,
                message, "A / Enter / Back: continue");
            continue;
        }
        const int count = operation < 0 ? 3 : 2;
        if ((VrMode() && window.PadPressed(gt2::input::ps1::kSquare)) || window.Pressed(gt2::keys::kUp)) selected = (selected + count - 1) % count;
        if ((VrMode() && window.PadPressed(gt2::input::ps1::kR1)) || window.Pressed(gt2::keys::kDown)) selected = (selected + 1) % count;
        if (operation < 0) {
            if (window.Pressed(gt2::keys::kReturn)) {
                if (selected == 2) break;
                if (!cheatSave || !campaignDefaults || cheatPath.empty()) message = "Enter Simulation GT Mode first. Unavailable in races.";
                else {
                    try {
                        if (selected == 1) (void)campaign::ReadPrevious(cheatPath);
                        operation = selected; selected = 0; hold = {};
                        continue; // The press opening this dialog cannot confirm or cancel it.
                    } catch (const std::exception& e) { message = e.what(); }
                }
            }
            if (operation < 0) Panel(window, "GT2 / CAMPAIGN / SAVES", {"Start a new campaign...", "Restore previous campaign...", "Back"}, selected, message,
                "Up/down: choose   A / Enter: open   Back: cancel");
        }
        if (operation >= 0) {
            if (selected == 0 && window.Pressed(gt2::keys::kReturn)) { operation = -1; selected = 2; hold = {}; continue; }
            // Explicit --script runs use synthetic input even in the background,
            // matching GameWindow's menu shortcuts. Physical input needs focus.
            if (hold.Update(selected == 1, window.Held(gt2::keys::kReturn), window.Focused() || window.Scripted(), seconds)) {
                try {
                    auto candidate = operation == 1 ? campaign::ReadPrevious(cheatPath) : *cheatSave;
                    if (operation == 0) {
                        candidate.state = NewCareer(*campaignDefaults);
                    }
                    std::memcpy(candidate.state.options, cheatSave->state.options, sizeof(candidate.state.options));
                    campaign::Replace(cheatPath, *cheatSave, candidate);
                    *cheatSave = std::move(candidate);
                    campaignChanged = changed = true;
                    gt2::pc::unlockSimulationEvents = false;
                    message = operation == 0 ? "New campaign saved. Event unlock is OFF." : "Previous campaign restored. Current one backed up.";
                    try { Save(); } catch (...) { message = "Campaign saved. Check cheat settings on next launch."; }
                } catch (const std::exception& e) { message = e.what(); operation = -1; selected = 2; hold = {}; }
                continue;
            }
            Panel(window, operation == 0 ? "GT2 / START NEW CAMPAIGN?" : "GT2 / RESTORE PREVIOUS CAMPAIGN?",
                {"Cancel - keep playing", "Hold A / Enter for 3 seconds: " + std::to_string(hold.Percent()) + "%",
                 operation == 0 ? "Cars, credits, licences and records will reset." : "Progress before the last reset/restore will return.",
                 "Current progress will be backed up first.", "If backup fails, your campaign stays unchanged.",
                 "Controls and graphics settings are kept.", "Returns to title after saving."}, selected,
                "Select the hold row, release A, then hold to confirm.", "Up/down: choose   Release: stop   Back: cancel");
        }
    }
    return changed;
}

#ifdef _WIN32
void ShowWheelAdvanced(GameWindow& window) {
    using namespace gt2::input::wheel;
    auto& rig = window.Input().Wheel();
    auto& config = Config();
    int page = 0, selected = 0, axis = 0;
    int capture = -1;
    std::vector<DeviceState> baseline;
    std::string message;
    std::string saveError;
    gt2::vr::MenuTriggers wheelTriggers;
    wheelTriggers.Begin(window.Pad().pressureL2 / 255.f, window.Pad().pressureR2 / 255.f);
    rig.Stop();
    while (!window.Closed() && window.BeginFrame()) {
        rig.Stop();
        const auto& devices = rig.Devices();
        auto find = [&](const std::string& id) -> const DeviceState* {
            for (const auto& d : devices) if (d.id == id && d.online) return &d;
            return nullptr;
        };
        auto save = [&] {
            try { config.automatic = false; config.useClutch = config.axes[Clutch].Valid(false); SaveSettings(); saveError.clear(); message = "Saved. " + rig.Status(); }
            catch (const std::exception& e) { saveError = std::string("Not saved: ") + e.what(); }
        };
        if (capture >= 0) {
            if (window.KeyPressed(gt2::keys::kEscape)) { capture = -1; message = "Assignment cancelled"; }
            else {
                bool learned = false;
                for (const auto& d : devices) if (d.online) {
                    const auto old = std::find_if(baseline.begin(), baseline.end(), [&](const auto& b) { return b.id == d.id && b.online; });
                    if (old == baseline.end()) continue;
                    if (capture == ButtonCount) {
                        int best = -1, distance = 8000;
                        for (int a = 0; a < kAxes; ++a) if (d.available[a] && std::abs(d.axes[a] - old->axes[a]) > distance) {
                            best = a; distance = std::abs(d.axes[a] - old->axes[a]);
                        }
                        if (best >= 0) {
                            auto& a = config.axes[axis]; a = {}; a.device = d.id; a.axis = best; a.rest = old->axes[best];
                            a.end = d.axes[best] < a.rest ? -32768 : 32767;
                            a.right = a.end < a.rest ? 32767 : -32768;
                            learned = true;
                        }
                    } else {
                        for (int b = 0; b < kButtons; ++b) if (d.buttons[b] && !old->buttons[b]) {
                            for (auto& binding : config.buttons) if (binding.device == d.id && binding.button == b) binding = {};
                            config.buttons[capture] = {d.id, b}; learned = true; break;
                        }
                    }
                    if (learned) break;
                }
                if (learned) { capture = -1; save(); }
                else if (capture != ButtonCount) baseline = devices;
            }
            Panel(window, "GT2 / ASSIGN CONTROL", {capture == ButtonCount ? "Move ONLY the selected axis" : "Press the desired device button",
                "For steering: start centred, then turn LEFT", "For pedals: start released, then press fully", "Escape cancels the assignment"}, -1,
                capture < 0 ? "Assigned. Calibrate the endpoints." : "Keep other controls still. Waiting for input...", "Keyboard Escape: cancel");
            continue;
        }
        std::string title = "GT2 / RACING WHEEL";
        std::vector<std::string> rows;
        if (page == 0) {
            const char* modes[] = {"Race default", "Paddles", "H-pattern"};
            rows = {std::string("Wheel input: ") + (config.enabled ? "ON" : "OFF"), "Axes and calibration...", "Buttons and shifter...",
                std::string("MT controls: ") + modes[config.gearbox], std::string("Force feedback: ") + (config.feedback ? "ON" : "OFF"),
                "FFB strength: " + std::to_string(config.gain) + "%", "FFB damping: " + std::to_string(config.damping) + "%",
                std::string("Invert aligning force: ") + (config.invertForce ? "YES" : "NO"), "Connected devices...", "Back"};
        } else if (page == 1) {
            title = "GT2 / WHEEL AXES";
            for (int i = 0; i < AxisCount; ++i) rows.push_back(std::string(axisLabels[i]) + ": " + (config.axes[i].Valid(i == Steering) ? "Assigned" : "Not calibrated"));
            rows.push_back("Back");
        } else if (page == 2) {
            const auto& a = config.axes[axis]; const auto* d = find(a.device);
            title = std::string("GT2 / ") + axisLabels[axis];
            rows = {"Assign axis by movement...", "Record centre / released: " + std::to_string(a.rest),
                std::string(axis == Steering ? "Record full LEFT: " : "Record fully pressed: ") + std::to_string(a.end),
                std::string(axis == Steering ? "Record full RIGHT: " : "Opposite endpoint (unused): ") + std::to_string(a.right),
                "Dead zone: " + std::to_string(a.deadzone) + "%", "Saturation: " + std::to_string(a.saturation) + "%",
                "Response curve: " + std::to_string(a.curve) + "% (100 = linear)", "Invert axis", "Clear assignment", "Back"};
            if (d && a.axis >= 0) message = DeviceName(*d) + " / " + rawAxisLabels[a.axis] + ": " + std::to_string(d->axes[a.axis]) + " -> " + std::to_string(int(a.Map(d->axes[a.axis], axis == Steering) * 100)) + "%";
            else message = "No assigned device connected";
        } else if (page == 3) {
            title = "GT2 / WHEEL BUTTONS";
            for (int i = 0; i < ButtonCount; ++i) {
                const auto& b = config.buttons[i];
                rows.push_back(std::string(buttonLabels[i]) + ": " + (b.button < 0 ? "Unassigned" : "Button " + std::to_string(b.button + 1)));
            }
            rows.push_back("Back");
            message = "Enter: assign. Delete: clear selected binding.";
        } else if (page == 4) {
            title = "GT2 / CONNECTED DEVICES";
            for (const auto& d : devices) rows.push_back(DeviceName(d) + (FitsDeviceRole(d, DeviceRole::Any) ? "" : " [extended]")
                + (d.online ? " [OK]" : " [unavailable]") + (d.forceCapable ? " FFB" : ""));
            rows.push_back("Rescan devices"); rows.push_back("Back");
            message = "Use the manufacturer's Windows PC driver / mode.";
        }
        selected = std::clamp(selected, 0, int(rows.size()) - 1);
        const bool back = window.Pressed(gt2::keys::kEscape) || window.Pressed(gt2::keys::kBack);
        if (back) { if (page == 0) break; page = page == 2 ? 1 : 0; selected = 0; message.clear(); continue; }
        if (window.Pressed(gt2::keys::kUp) || (VrMode() && window.PadPressed(gt2::input::ps1::kSquare))) selected = (selected + int(rows.size()) - 1) % int(rows.size());
        if (window.Pressed(gt2::keys::kDown) || (VrMode() && window.PadPressed(gt2::input::ps1::kR1))) selected = (selected + 1) % int(rows.size());
        const bool accept = window.Pressed(gt2::keys::kReturn);
        int direction = window.Pressed(gt2::keys::kLeft) ? -1 : window.Pressed(gt2::keys::kRight) || accept ? 1 : 0;
        if (VrMode()) {
            const int trigger = wheelTriggers.Update(window.Pad().pressureL2 / 255.f, window.Pad().pressureR2 / 255.f);
            if (trigger) direction = trigger;
        }
        if (page == 3 && window.KeyPressed(0x2e) && selected < ButtonCount) { config.buttons[selected] = {}; save(); }
        if (direction) {
            if (page == 0) {
                if (selected == 0) config.enabled = !config.enabled;
                if (selected == 1 && accept) { page = 1; selected = 0; continue; }
                if (selected == 2 && accept) { page = 3; selected = 0; continue; }
                if (selected == 3) { config.gearbox = (config.gearbox + direction + 3) % 3; config.autoGearbox = false; }
                if (selected == 4) { config.feedback = !config.feedback; config.autoFeedback = false; }
                if (selected == 5) config.gain = std::clamp(config.gain + 5 * direction, 0, 100);
                if (selected == 6) config.damping = std::clamp(config.damping + 5 * direction, 0, 100);
                if (selected == 7) config.invertForce = !config.invertForce;
                if (selected == 8 && accept) { page = 4; selected = 0; continue; }
                if (selected == 9 && accept) break;
                save();
            } else if (page == 1 && accept) {
                if (selected == AxisCount) { page = 0; selected = 1; }
                else { axis = selected; page = 2; selected = 0; }
                continue;
            } else if (page == 2) {
                auto& a = config.axes[axis]; const auto* d = find(a.device);
                if (selected == 0 && accept) { capture = ButtonCount; baseline = devices; continue; }
                if (d && a.axis >= 0 && accept) {
                    if (selected == 1) a.rest = d->axes[a.axis];
                    if (selected == 2) a.end = d->axes[a.axis];
                    if (selected == 3 && axis == Steering) a.right = d->axes[a.axis];
                }
                if (selected == 4) a.deadzone = std::clamp(a.deadzone + direction, 0, 25);
                if (selected == 5) a.saturation = std::clamp(a.saturation + direction * 5, 50, 100);
                if (selected == 6) a.curve = std::clamp(a.curve + direction * 5, 50, 200);
                if (selected == 7) { if (axis == Steering) std::swap(a.end, a.right); else std::swap(a.rest, a.end); }
                if (selected == 8 && accept) a = {};
                if (selected == 9 && accept) { page = 1; selected = axis; continue; }
                save();
            } else if (page == 3 && accept) {
                if (selected < ButtonCount) { capture = selected; baseline = devices; continue; }
                else { page = 0; selected = 2; }
                continue;
            } else if (page == 4 && accept) {
                if (selected == int(rows.size()) - 2) { rig.Rescan(); message = "Rescanning..."; }
                if (selected == int(rows.size()) - 1) { page = 0; selected = 8; continue; }
            }
        }
        Panel(window, title, rows, selected, !saveError.empty() ? saveError : page == 0 ? rig.Status() : message,
            VrMode() ? "Stick: row  Triggers: value  A: assign  B: back" : "Arrows: select/change  Enter: assign  Esc: back");
    }
    rig.Stop();
}

bool WheelBack(GameWindow& w) { return w.Pressed(gt2::keys::kEscape) || w.Pressed(gt2::keys::kBack); }
int WheelValue(GameWindow& w, gt2::vr::MenuTriggers& triggers) {
    if (w.KeyPressed(gt2::keys::kLeft)) return -1;
    if (w.KeyPressed(gt2::keys::kRight)) return 1;
    if (!VrMode()) return w.Pressed(gt2::keys::kLeft) ? -1 : w.Pressed(gt2::keys::kRight) ? 1 : 0;
    const int trigger = triggers.Update(w.Pad().pressureL2 / 255.f, w.Pad().pressureR2 / 255.f);
    if (trigger) return trigger;
    const auto buttons = w.Input().Wheel().MenuButtons();
    if ((buttons & gt2::input::ps1::kLeft) && w.PadPressed(gt2::input::ps1::kLeft)) return -1;
    if ((buttons & gt2::input::ps1::kRight) && w.PadPressed(gt2::input::ps1::kRight)) return 1;
    return 0;
}
struct WheelCapture {
    gt2::input::wheel::Rig& rig;
    WheelCapture(GameWindow& w, const std::string& id) : rig(w.Input().Wheel()) { rig.CaptureDevice(id); }
    ~WheelCapture() { rig.CaptureDevice(""); }
};
void WheelSave(std::string& message) {
    try { gt2::input::wheel::SaveSettings(); message = "Saved"; }
    catch (const std::exception& e) { message = std::string("Not saved: ") + e.what(); }
}
bool CommitWheelSetup(const gt2::input::wheel::Settings& candidate, std::string& message) {
    auto& current = gt2::input::wheel::Config();
    const auto previous = current; current = candidate;
    WheelSave(message);
    if (message == "Saved") return true;
    current = previous; return false;
}
const gt2::input::wheel::DeviceState* WheelDevice(GameWindow& w, const std::string& id) {
    for (const auto& d : w.Input().Wheel().Devices()) if (d.id == id && d.online) return &d;
    return nullptr;
}
bool PickWheelDevice(GameWindow& w, const std::string& title, std::string& result, const std::string& automatic = "") {
    using namespace gt2::input::wheel;
    const auto role = automatic == "auto" ? DeviceRole::Wheel : automatic == "base" ? DeviceRole::Pedals
        : automatic == "none" ? DeviceRole::Shifter : DeviceRole::Any;
    int selected = 0;
    while (!w.Closed() && w.BeginFrame()) {
        w.Input().Wheel().Stop();
        std::vector<std::string> ids, names;
        if (!automatic.empty()) { ids.push_back(automatic); names.push_back(automatic == "base" ? "Pedals connected to wheel base" : automatic == "none" ? "Wheel paddles / no USB shifter" : "Automatic selection"); }
        const auto& devices = w.Input().Wheel().Devices();
        for (const auto& d : devices) if (d.online && FitsDeviceRole(d, role)) {
            auto name = DeviceName(d);
            const auto duplicates = std::count_if(devices.begin(), devices.end(), [&](const auto& other) {
                return other.online && FitsDeviceRole(other, role) && DeviceName(other) == name;
            });
            if (duplicates > 1) name += " [" + d.id.substr(0, 8) + "]";
            ids.push_back(d.id); names.push_back(name);
        }
        std::vector<std::string> rows = names;
        const int count = int(rows.size());
        rows.push_back("Back");
        selected = std::clamp(selected, 0, int(rows.size()) - 1);
        if (WheelBack(w)) return false;
        if (w.Pressed(gt2::keys::kUp)) selected = (selected + int(rows.size()) - 1) % int(rows.size());
        if (w.Pressed(gt2::keys::kDown)) selected = (selected + 1) % int(rows.size());
        if (w.Pressed(gt2::keys::kReturn)) {
            if (selected < count) { result = ids[size_t(selected)]; if (result == "auto") result.clear(); return true; }
            return false;
        }
        Panel(w, title, rows, selected, names.empty() ? "Connect the device to continue" : "Unlisted devices: use Guided setup", "D-pad: choose   Confirm: select   Back: cancel");
    }
    return false;
}
void WheelAxisGuide(GameWindow& w, int target) {
    using namespace gt2::input::wheel;
    std::string id;
    if (!PickWheelDevice(w, std::string("SET UP / ") + axisLabels[target], id)) return;
    WheelCapture capture(w, id);
    AxisBinding pending;
    DeviceState rest;
    int step = 0;
    std::string error;
    while (!w.Closed() && w.BeginFrame()) {
        w.Input().Wheel().Stop();
        if (WheelBack(w)) return;
        const auto* d = WheelDevice(w, id);
        const char* instructions[] = {target == Steering ? "Centre the wheel" : "Release the pedal completely",
            target == Steering ? "Turn fully LEFT and hold" : "Press the pedal fully and hold",
            "Turn fully RIGHT and hold", "Check the live movement, then confirm to save"};
        if (d && w.Pressed(gt2::keys::kReturn)) {
            if (step == 0) { rest = *d; step = 1; error.clear(); }
            else if (step == 1) {
                int best = -1, distance = 8192;
                for (int i = 0; i < kAxes; ++i) if (d->available[i] && std::abs(d->axes[i] - rest.axes[i]) > distance) {
                    best = i; distance = std::abs(d->axes[i] - rest.axes[i]);
                }
                if (best < 0) error = "No clear movement yet. Move only this control fully";
                else {
                    pending = {id, best, rest.axes[best], d->axes[best], 32767, target == Steering ? 0 : 2, 100, 100};
                    step = target == Steering ? 2 : 3; error.clear();
                }
            } else if (step == 2) {
                pending.right = d->axes[pending.axis];
                if (!pending.Valid(true)) error = "Left and right must be on opposite sides of centre";
                else { step = 3; error.clear(); }
            } else {
                auto next = Config(); next.axes[target] = pending; next.automatic = false; next.enabled = true;
                if (target == Clutch) next.useClutch = true;
                if (CommitWheelSetup(next, error)) return;
            }
        }
        std::vector<std::string> rows = {instructions[step], "Press Confirm when ready", "Back cancels without changing your setup"};
        if (step == 3 && d) rows.push_back("Position: " + std::to_string(int(pending.Map(d->axes[pending.axis], target == Steering) * 100)) + "%");
        Panel(w, std::string("GUIDED SETUP / ") + axisLabels[target], rows, -1,
            !d ? "Reconnect the selected device" : error.empty() ? "Move only the control shown above" : error, "Confirm: next / save   Back: cancel");
    }
}
void WheelShifterGuide(GameWindow& w) {
    using namespace gt2::input::wheel;
    std::string id;
    if (!PickWheelDevice(w, "SET UP / H-PATTERN SHIFTER", id)) return;
    WheelCapture capture(w, id);
    ShifterSetup setup;
    int gears = 6;
    bool started = false;
    std::string message;
    gt2::vr::MenuTriggers triggers;
    triggers.Begin(w.Pad().pressureL2 / 255.f, w.Pad().pressureR2 / 255.f);
    while (!w.Closed() && w.BeginFrame()) {
        w.Input().Wheel().Stop();
        if (WheelBack(w)) return;
        const auto* d = WheelDevice(w, id);
        if (!started) {
            gears = std::clamp(gears + WheelValue(w, triggers), 1, 7);
            if (d && w.Pressed(gt2::keys::kReturn)) { setup.Start(*d, gears); started = true; }
        } else if (!setup.Complete()) setup.Sample(d);
        else if (d && w.Pressed(gt2::keys::kReturn)) {
            auto next = Config(); setup.ApplyTo(next); if (CommitWheelSetup(next, message)) return;
        }
        NativeCanvas c;
        c.Quad(28, 24, 744, 552, 0x101c2a); c.Quad(28, 24, 744, 5, 0x42b6f5);
        c.Text(54, 48, "SET UP YOUR SHIFTER", 0xffffff);
        c.Text(54, 93, "Forward gears: " + std::to_string(gears) + (!started ? "  [Left / Right]" : ""), 0x8ed8f8);
        const std::string instruction = !started ? "Put the lever in NEUTRAL, then Confirm" : setup.Complete() ? "All gates learned. Confirm to save" : setup.WaitingForNeutral() ? "Return the lever to NEUTRAL" : "Select gear " + (setup.Gear() ? std::to_string(setup.Gear()) : "R");
        c.Text(54, 141, instruction, 0xffffff);
        c.Quad(220, 300, 360, 7, 0x637b90);
        for (int column = 0; column < 4; ++column) {
            const float x = 220.f + float(column) * 120.f;
            c.Quad(x, 225, 7, 150, 0x637b90);
            for (int row = 0; row < 2; ++row) {
                const int gear = column * 2 + row + 1;
                if (gear > gears && gear != 8) continue;
                const bool active = started && !setup.Complete() && !setup.WaitingForNeutral() && (gear == 8 ? setup.Gear() == 0 : setup.Gear() == gear);
                const float y = row == 0 ? 206.f : 366.f;
                c.Quad(x - 16, y - 5, 40, 38, active ? 0x2688b6 : 0x234050);
                c.Text(x - 7, y, gear == 8 ? "R" : std::to_string(gear), active ? 0xffffff : 0xb8c9d8);
            }
        }
        c.Text(383, 296, "N", 0xffffff);
        c.Text(54, 430, "Follow the gear labels on your shifter", 0xa8b7c8, .9f);
        const std::string status = !d ? "Reconnect the shifter" : !message.empty() ? message : setup.Error();
        c.Text(54, 479, status.substr(0, 57), 0xa8b7c8);
        c.Text(54, 520, "Confirm: start / save   Back: cancel", 0xffffff);
        std::vector<gt2view::DrawItem> items; c.Append(w.Renderer(), items); w.EndFrame(items);
    }
}
void WheelMenuButtons(GameWindow& w) {
    using namespace gt2::input::wheel;
    const int bits[] = {14,12,4,6,7,5,3,10,11,13,15,0,1,2,8,9};
    const char* labels[] = {"Confirm", "Back", "Up", "Down", "Left", "Right", "Open settings", "Previous tab", "Next tab", "Circle", "Square", "Select", "Left stick click", "Right stick click", "L2", "R2"};
    int selected = 0, capture = -1;
    std::vector<DeviceState> baseline;
    std::string message;
    while (!w.Closed() && w.BeginFrame()) {
        w.Input().Wheel().Stop();
        if (capture >= 0) {
            if (w.KeyPressed(gt2::keys::kEscape)) { capture = -1; continue; }
            for (const auto& d : w.Input().Wheel().Devices()) if (d.online) {
                const auto old = std::find_if(baseline.begin(), baseline.end(), [&](const auto& b) { return b.id == d.id; });
                if (old == baseline.end()) continue;
                for (int b = 0; b < kButtons; ++b) if (d.buttons[b] && !old->buttons[b]) {
                    const int bit = bits[capture];
                    for (auto& binding : Config().navigation) if (binding.device == d.id && binding.button == b) binding = {};
                    if (bit != 3 && Config().buttons[Menu].device == d.id && Config().buttons[Menu].button == b) Config().buttons[Menu] = {};
                    Config().navigation[bit] = {d.id, b};
                    if (bit == 3) Config().buttons[Menu] = {d.id, b};
                    Config().automatic = false; Config().enabled = true;
                    capture = -1; WheelSave(message); break;
                }
                if (capture < 0) break;
            }
            if (capture >= 0) baseline = w.Input().Wheel().Devices();
            Panel(w, "WHEEL / LEARN A BUTTON", {capture < 0 ? "Button learned" : std::string("Press the button for: ") + labels[capture],
                "Release buttons held when you opened this page"}, -1, message, "Escape: cancel");
            continue;
        }
        if (WheelBack(w)) return;
        std::vector<std::string> rows;
        for (int i = 0; i < int(std::size(labels)); ++i) rows.push_back(std::string(labels[i]) + (Config().navigation[bits[i]].button >= 0 ? "   [set]" : "   [not set]"));
        rows.push_back("Back");
        if (w.Pressed(gt2::keys::kUp)) selected = (selected + int(rows.size()) - 1) % int(rows.size());
        if (w.Pressed(gt2::keys::kDown)) selected = (selected + 1) % int(rows.size());
        if (w.Pressed(gt2::keys::kReturn)) {
            if (selected < int(std::size(labels))) { capture = selected; baseline = w.Input().Wheel().Devices(); }
            else return;
        }
        Panel(w, "WHEEL / MENU BUTTONS", rows, selected, message, "D-pad: choose   Confirm: learn   Back: return");
    }
}
void ShowWheelSettings(GameWindow& w) {
    using namespace gt2::input::wheel;
    auto& s = Config(); auto& rig = w.Input().Wheel();
    int selected = 0, page = 0;
    std::string message;
    gt2::vr::MenuTriggers triggers;
    triggers.Begin(w.Pad().pressureL2 / 255.f, w.Pad().pressureR2 / 255.f);
    while (!w.Closed() && w.BeginFrame()) {
        rig.Stop();
        if (WheelBack(w)) { if (!page) break; page = 0; selected = 0; continue; }
        const char* gearNames[] = {"Race default", "Paddles", "H-pattern"};
        std::vector<std::string> rows;
        if (!page) rows = {std::string("Input: ") + (s.automatic ? "Automatic" : s.enabled ? "Custom" : "Off"),
            std::string("MT controls: ") + gearNames[s.gearbox], std::string("Force feedback: ") + (s.feedback ? "On" : "Off"),
            "Force strength: " + std::to_string(s.gain) + "%", "Devices and clutch", "Guided setup / buttons", "Advanced settings", "Steering model...", "Driving assists...", "Back"};
        if (page == 1) {
            auto label = [&](const std::string& id, const char* fallback) { const auto* d = WheelDevice(w, id); return d ? DeviceName(*d) : std::string(fallback); };
            const auto& base = s.axes[Steering].device;
            const auto& pedal = s.axes[Throttle].device;
            const auto& gear = s.buttons[s.gearbox == 2 ? Gear1 : ShiftUp].device;
            const auto pedalName = !base.empty() && pedal == base ? std::string("Connected through wheel base") : label(pedal, "Auto / choose USB pedals");
            const auto gearName = !base.empty() && gear == base ? std::string(s.gearbox == 2 ? "Base H-pattern connection" : "Wheel paddles")
                : label(gear, "No USB shifter assigned");
            rows = {"Wheel: " + label(base, "Auto / choose"), "Pedals: " + pedalName,
                "Shifter: " + gearName, std::string("Clutch pedal fitted: ") + (s.useClutch ? "Yes" : "No"),
                "Wheel rim buttons...", "Find connected devices again", "Back"};
        }
        if (page == 2) rows = {"Steering", "Accelerator", "Brake", "Clutch", "H-pattern shifter", "Menu buttons", "Back"};
        if (page == 3) rows = {"Wheel rotation: " + std::to_string(s.steeringGeometry.wheelDegrees) + " deg",
            "Mechanical trail: " + std::to_string(s.steeringGeometry.mechanicalTrailMm) + " mm",
            "Contact half-length: " + std::to_string(s.steeringGeometry.patchHalfLengthMm) + " mm",
            "Torque reference: " + std::to_string(s.steeringGeometry.referenceTorqueNm) + " Nm", "Back"};
        if (page == 4) {
            const char* help[] = {"Off", "Weak", "Strong"};
            rows = {"Traction control: " + std::to_string(s.tractionControl) + " / 5",
                std::string("Countersteering assistance: ") + help[s.countersteer],
                std::string("Ignore gear-change speed: ") + (s.ignoreShiftSpeed ? "On" : "Off"), "Back"};
        }
        selected = std::clamp(selected, 0, int(rows.size()) - 1);
        if (w.Pressed(gt2::keys::kUp)) selected = (selected + int(rows.size()) - 1) % int(rows.size());
        if (w.Pressed(gt2::keys::kDown)) selected = (selected + 1) % int(rows.size());
        const bool accept = w.Pressed(gt2::keys::kReturn);
        const int valueChange = WheelValue(w, triggers);
        const int change = valueChange ? valueChange : accept ? 1 : 0;
        if (change) {
            if (!page) {
                if (selected == 0) {
                    const int mode = ((s.automatic ? 1 : s.enabled ? 2 : 0) + change + 3) % 3;
                    if (mode == 1) ResetAutomatic(s);
                    else { s.automatic = false; s.enabled = mode == 2; }
                }
                if (selected == 1) { s.gearbox = (s.gearbox + change + 3) % 3; s.autoGearbox = false; }
                if (selected == 2) { s.feedback = !s.feedback; s.autoFeedback = false; }
                if (selected == 3) s.gain = std::clamp(s.gain + change * 5, 0, 100);
                if (selected == 4 && accept) { page = 1; selected = 0; continue; }
                if (selected == 5 && accept) { page = 2; selected = 0; continue; }
                if (selected == 6 && accept) { ShowWheelAdvanced(w); continue; }
                if (selected == 7 && accept) { page = 3; selected = 0; continue; }
                if (selected == 8 && accept) { page = 4; selected = 0; continue; }
                if (selected == 9 && accept) break;
                WheelSave(message);
            } else if (page == 1) {
                if (selected < 3 && accept) {
                    std::string choice;
                    if (PickWheelDevice(w, selected == 0 ? "SELECT WHEEL" : selected == 1 ? "SELECT PEDALS" : "SELECT SHIFTER", choice, selected == 0 ? "auto" : selected == 1 ? "base" : "none")) {
                        (selected == 0 ? s.baseChoice : selected == 1 ? s.pedalChoice : s.shifterChoice) = choice;
                        s.automatic = true; s.profile.clear(); s.signature.clear(); s.axes = {}; s.buttons = {}; s.navigation = {};
                    }
                }
                if (selected == 3) {
                    if (!s.useClutch && !s.automatic) WheelAxisGuide(w, Clutch);
                    else { s.useClutch = !s.useClutch; if (!s.useClutch) s.axes[Clutch] = {}; }
                }
                if (selected == 4 && accept) {
                    const auto* d = WheelDevice(w, s.axes[Steering].device);
                    const auto* profile = d ? MatchProfile(*d) : nullptr;
                    if (!profile || !profile->rimSpecific) WheelMenuButtons(w);
                    else {
                        int item = 0;
                        const bool moza = d->vendor == 0x346e;
                        while (!w.Closed() && w.BeginFrame()) {
                            rig.Stop(); if (WheelBack(w)) break;
                            if (w.Pressed(gt2::keys::kUp) || w.Pressed(gt2::keys::kDown)) item = 1 - item;
                            if (w.Pressed(gt2::keys::kReturn)) {
                                if (!item) { s.rimButtons = true; s.signature.clear(); }
                                else WheelMenuButtons(w);
                                break;
                            }
                            Panel(w, "WHEEL RIM BUTTONS", {moza ? "Use MOZA CS V2 button layout" : "Use wireless rim / paddle button layout", "Learn buttons on my wheel"}, item,
                                "The button layout depends on the attached rim", "D-pad: choose   Confirm: select   Back: return");
                        }
                    }
                }
                if (selected == 5 && accept) rig.Rescan();
                if (selected == 6 && accept) { page = 0; selected = 4; continue; }
                WheelSave(message);
            } else if (page == 4) {
                if (selected == 0) s.tractionControl = std::clamp(s.tractionControl + change, 0, 5);
                if (selected == 1) s.countersteer = std::clamp(s.countersteer + change, 0, 2);
                if (selected == 2) s.ignoreShiftSpeed = !s.ignoreShiftSpeed;
                if (selected == 3 && accept) { page = 0; selected = 8; continue; }
                WheelSave(message);
            } else if (page == 3) {
                auto& g = s.steeringGeometry;
                if (selected == 0) g.wheelDegrees = std::clamp(g.wheelDegrees + change * 90, 180, 2520);
                if (selected == 1) g.mechanicalTrailMm = std::clamp(g.mechanicalTrailMm + change * 5, 0, 100);
                if (selected == 2) g.patchHalfLengthMm = std::clamp(g.patchHalfLengthMm + change * 5, 20, 150);
                if (selected == 3) g.referenceTorqueNm = std::clamp(g.referenceTorqueNm + change, 1, 100);
                if (selected == 4 && accept) { page = 0; selected = 7; continue; }
                WheelSave(message);
            } else if (page == 2 && accept) {
                if (selected < 4) WheelAxisGuide(w, selected);
                if (selected == 4) WheelShifterGuide(w);
                if (selected == 5) WheelMenuButtons(w);
                if (selected == 6) { page = 0; selected = 5; }
                continue;
            }
        }
        if (page == 4) {
            const char* hints[] = {"Reduces throttle during wheelspin; 0 disables help",
                "Adds steering correction when the rear slides out",
                "Allow forward/reverse changes while moving; default Off", "Return to wheel settings"};
            Panel(w, "WHEEL / DRIVING ASSISTS", rows, selected, hints[selected], "Left/right: adjust   Settings save automatically"); continue;
        }
        if (page == 3) {
            const char* hints[] = {"Match the total rotation set in your wheel driver",
                "Generic geometry: lever arm of the tyre force",
                "Generic tyre size: controls self-aligning torque",
                "Model torque at full FFB output; lower is stronger", "Return to wheel settings"};
            Panel(w, "WHEEL / STEERING MODEL", rows, selected, hints[selected], "Left/right: adjust   Settings save automatically"); continue;
        }
        if (page) { Panel(w, page == 1 ? "WHEEL / YOUR DEVICES" : "WHEEL / GUIDED SETUP", rows, selected, rig.Status(), "D-pad: choose   Confirm: select   Back: return"); continue; }
        NativeCanvas c;
        c.Quad(28, 24, 744, 552, 0x101c2a); c.Quad(28, 24, 744, 5, 0x42b6f5);
        c.Text(54, 45, "YOUR RACING WHEEL", 0xffffff);
        c.Text(54, 79, s.profile.empty() ? "Connect your wheel; known devices set up automatically" : s.profile.substr(0, 70), 0x8ed8f8, .8f);
        for (int i = 0; i < int(rows.size()); ++i) {
            const float y = 104.f + float(i) * 32.f;
            if (i == selected) c.Quad(44, y - 4, 711, 30, 0x234b68);
            c.Text(56, y, rows[i], i == selected ? 0x8ed8f8 : 0xe2e8f0);
        }
        for (int i = 0; i < 3; ++i) {
            const auto& a = s.axes[i]; const auto* d = WheelDevice(w, a.device);
            const float value = d && a.Valid(i == Steering) && d->available[a.axis] ? a.Map(d->axes[a.axis], i == Steering) : 0;
            const float x = 56.f + float(i) * 234.f;
            c.Text(x, 424, std::string(axisLabels[i]) + " " + std::to_string(int(value * 100)) + "%", 0xb8c9d8, .7f);
            c.Quad(x, 451, 204, 13, 0x283d50);
            if (i == Steering) { c.Quad(x + 102, 447, 2, 21, 0x728ca0); c.Quad(x + 100 + value * 100, 450, 5, 15, 0x42b6f5); }
            else c.Quad(x, 451, value * 204, 13, 0x42b6f5);
        }
        c.Text(54, 479, (message.starts_with("Not saved") ? message : rig.Status()).substr(0, 57), 0xa8b7c8);
        c.Text(54, 520, VrMode() ? "Up/down: row  Triggers: value  Confirm  Back" : "Up/down: row  Left/right: value  Confirm  Back", 0xffffff);
        std::vector<gt2view::DrawItem> items; c.Append(w.Renderer(), items); w.EndFrame(items);
    }
    rig.Stop();
}


#endif

// The main menu rows: explicit indices, so moving a page does not shift the handlers.
enum : int { kMainGraphics = 0, kMainOptions, kMainHud, kMainContent, kMainControls, kMainCockpit, kMainRace, kMainCampaign, kMainResume, kMainQuit };

// GT2+ stock-turbo Turbo section: Auto follows the disc, On applies it everywhere, Off keeps the retail menu.
const char* TurboSectionLabel() {
    switch (gt2::pc::turboSectionFix) {
    case gt2::pc::TurboSectionFix::kOn: return "ON (all discs)";
    case gt2::pc::TurboSectionFix::kOff: return "OFF (retail menu)";
    default: return "AUTO (GT2+ only)";
    }
}

// The status line on the main page: what the selected row opens.
std::string MainHint(int selected) {
    switch (selected) {
    case kMainGraphics: return "Resolution - quality and performance.";
    case kMainOptions: return "Cheats - unlocks and race behaviour.";
    case kMainHud: return "Which HUD elements are shown.";
    case kMainContent: return "The current game - packs and intro.";
    case kMainControls: return "Bindings - steering and vibration.";
    case kMainCockpit: return "Seat - wheel and mirror.";
    case kMainRace: return "Offline Arcade / GT Mode grid size; Arcade opponent catalogue; player car sound.";
    case kMainCampaign: return "Campaign saves and backups.";
    case kMainResume: return "Back to the game - Start opens the PS1 pause.";
    case kMainQuit: return "Close the game completely.";
    default: return {};
    }
}


const char* GraphicsPresetName(const gt2::shell::GraphicsSettings& g) {
    using gt2::shell::GraphicsSettings;
    if (g == GraphicsSettings::LowSpec()) return "Low spec";
    if (g == GraphicsSettings::Vanilla()) return "Vanilla";
    if (g == GraphicsSettings::Modern()) return "Modern";
    return "Custom";
}

// The presets the port menu cycles: Low spec, Vanilla, Modern. Custom is derived and only a starting point.
gt2::shell::GraphicsSettings CycleGraphicsPreset(gt2::shell::GraphicsSettings g, int direction) {
    using gt2::shell::GraphicsSettings;
    const bool custom = !(g == GraphicsSettings::LowSpec() || g == GraphicsSettings::Vanilla() || g == GraphicsSettings::Modern());
    int at = g == GraphicsSettings::LowSpec() ? 0 : g == GraphicsSettings::Vanilla() ? 1 : 2;
    if (custom) at = direction < 0 ? 1 : 2; // nearest preset in that direction
    else at = std::clamp(at + direction, 0, 2);
    const GraphicsSettings presets[] = {GraphicsSettings::LowSpec(), GraphicsSettings::Vanilla(), GraphicsSettings::Modern()};
    return presets[at];
}

// The port menu's graphics page, top to bottom: the preset first, so one row changes everything. The panel paginates
// the list, so every option fits on the page instead of a "More graphics" sub-page.
enum : int { kGfxPreset = 0, kGfxResolution, kGfxFrameLimit,
#if defined(__ANDROID__)
             kGfxAppSWGT2, kGfxAppSWGT4,
#endif
             kGfxMsaa, kGfxDistance, kGfxMirrorDistance, kGfxFilter, kGfxReflections,
             kGfxProfiler, kGfxVsync, kGfxPresentation, kGfxScenery, kGfxMapping, kGfxDistanceFade, kGfxSceneScale, kGfxStaticCache,
             kGfxDamage, kGfxHeadlights, kGfxEdgeSmoothing, kGfxBloom,
#ifndef __EMSCRIPTEN__
             kGfxDepthOfField,
#endif
             };

void ShowSettingsMenu(GameWindow& window) {
    const gt2::audio::ScopedMixPause pause;
    PrepareNativeUi(window.Renderer()); window.Input().StopFeedback();
    const bool vr = VrMode();
    if (vrScale < 0) vrScale = vr ? int(VrOptionsInUse().renderScale * 100 + 0.5f) : baseVrSettings.renderScale;
    int page = 0, selected = kMainResume, carPage = 0;
    int lastMainRow = -1, lastMainPage = -1; // the main page's status description
    int kbCapture = -1; // the keyboard action waiting for a key, -1 when not capturing
    gt2::vr::MenuTriggers triggers;
    triggers.Begin(window.Pad().pressureL2 / 255.f, window.Pad().pressureR2 / 255.f);
    bool first = true, done = false;
    std::printf("overlay: opened (%s) at field %d\n", vr ? "VR" : "desktop", window.Field());
    std::string status = "GAME PAUSED - settings save automatically.";
    const std::string neutralStatus = status;
    int lastPage = -1, lastSelected = -1, savedFrames = 0;
    while (!done && !window.Closed()) {
        if (page == 0 && (selected != lastMainRow || page != lastMainPage)) status = MainHint(selected);
        lastMainRow = selected; lastMainPage = page;
        auto graphics = CurrentGraphics();
        std::vector<std::string> rows;
        std::string title = "GT2 VR / MENU";
        if (page == 0) {
            rows = {"Graphics and performance", "Options and cheats", "HUD elements", "Content and media", "Controls", "Cockpit / driver view",
                    "Race settings", "Campaign / saves...", "Resume game", "Quit game"};
        }
        if (page == 11 || page == 12) {
            title = page == 11 ? "GT2 / IMPORT DISC" : "GT2 / QUIT";
            rows = {page == 11 ? "Close game and select disc image..." : "Quit game", "Back to current game"};
        }
        if (page == 10) {
            title = "GT2 / COCKPIT";
            rows = {"Default seat height: " + std::to_string(cockpitSettings.seatHeightCm) + " cm",
                "Seat forward / back: " + std::to_string(cockpitSettings.seatBackCm) + " cm",
                std::string("Steering wheel: ") + (cockpitSettings.steeringWheel ? "ON" : "OFF"),
                std::string("Rear-view mirror: ") + (cockpitSettings.mirror ? "ON" : "OFF"),
                "Mirror size: " + std::to_string(cockpitSettings.mirrorScalePercent) + "%",
                "Reset default cockpit settings",
                std::string("Side mirrors: ") + (cockpitSettings.sideMirrors ? "ON" : "OFF"),
                cockpitCar.empty() ? "This car seat height: enter a race" : std::string("This car seat height (") + (CockpitCarGt4()?"GT4): ":"GT2): ") + std::to_string(OverlayCockpitSettings(cockpitCar,CockpitCarGt4()).seatHeightCm) + " cm" + (carSeatHeights.contains(CarSeatKey(cockpitCar,CockpitCarGt4()))?"":" (default)"),
                "Reset this car height to default",
                std::string("Window glass: ") + (cockpitSettings.clearGlass ? "Clear" : "Original"), "Back"};
        }
        if (page == 9) {
            title = "GT2 VR / CHANGE GAME";
            rows = {"Return to disc selection", "Back to current game"};
        }
        if (page == 13) {
            title = "GT2 VR / CONTENT AND MEDIA";
            rows = {"Change game (Arcade / Simulation)..."};
            if (discImportAvailable) rows.push_back("Import another game disc...");
            rows.push_back(std::string("HD menus and movies: ") + (gt2::hd::Enabled() ? "ON" : "OFF"));
            rows.push_back(std::string("GT4 car models: ") + (gt4ModelSet ? "ON" : "OFF"));
            rows.push_back("PlayStation intro: " + std::string(playStationIntro ? "ON" : "OFF"));
            rows.push_back(std::string("HD texture pack: ") + (gt2::generated::Enabled() ? "ON..." : "OFF..."));
            rows.push_back("Back");
        }
        if (page == 1) {
            title = "GT2 VR / GRAPHICS";
            rows.push_back(std::string("Preset: ") + GraphicsPresetName(graphics));
#if defined(__ANDROID__)
            const auto rates = window.RefreshRates();
            rows.push_back("Eye resolution: " + std::to_string(vrScale) + "%");
            rows.push_back("Native refresh: " + std::to_string(refreshProfiles.native) + " Hz");
            auto modeName = [&](int mode) -> std::string {
                if (!mode) return "Off";
                if (std::find(rates.begin(), rates.end(), mode) == rates.end()) return "Unavailable";
                return std::to_string(mode) + " -> " + std::to_string(2 * mode);
            };
            rows.push_back("AppSW GT2: " + modeName(refreshProfiles.gt2));
            rows.push_back("AppSW GT4: " + modeName(refreshProfiles.gt4));
#else
            rows.push_back(vr ? std::string("Eye resolution: ") + std::to_string(vrScale) + "% (restart)"
                              : std::string("Resolution: ") + (graphics.outputHeight ? std::to_string(graphics.outputHeight) + "p" : std::string("Display")));
            rows.push_back(vr ? std::string("Refresh rate: ") + std::to_string(vrRefresh) + " Hz"
                              : std::string("Frame limit: ") + (graphics.frameCap ? std::to_string(graphics.frameCap) + " FPS" : std::string("Display")));
#endif
            rows.push_back("MSAA: " + std::to_string(graphics.msaa) + "x" +
                (vr && window.Renderer().EffectiveMsaa() != uint32_t(graphics.msaa) ?
                 " (active " + std::to_string(window.Renderer().EffectiveMsaa()) + "x)" : ""));
            rows.push_back("Draw distance: " + (graphics.drawDistance < 0 ? std::string("Entire course") : graphics.drawDistance == 0 ? std::string("Original") : std::to_string(graphics.drawDistance) + " m"));
            rows.push_back("Mirror distance: " + (graphics.mirrorDrawDistance < 0 ? std::string("Entire course") : graphics.mirrorDrawDistance == 0 ? std::string("Original") : std::to_string(graphics.mirrorDrawDistance) + " m"));
            rows.push_back("Texture filtering: " + std::string(graphics.smoothTextures ? "Smooth + mipmaps" : "Original"));
            rows.push_back("GT2 car reflections: " + std::string(!graphics.carReflections ? "Off" : graphics.modernCarReflections ? "Modern" : "Original"));
            rows.push_back("FPS profiler: " + std::string(profiler ? (window.ProfilerLogFailed() ? "LOG ERROR" : "ON + CSV") : "OFF"));
            rows.push_back("VSync: " + std::string(graphics.vsync ? "ON" : "OFF"));
            rows.push_back("Frame presentation: " + std::string(graphics.frameRate ? "Display rate" : "Original"));
            rows.push_back("Scenery detail: " + std::string(graphics.maxDetail ? "Max" : "Original"));
            rows.push_back("Texture mapping: " + std::string(graphics.affine ? "Affine PS1" : "Perspective"));
            rows.push_back("Distance Fade: " + std::string(graphics.distanceFade ? "ON" : "OFF"));
            if (vr) rows.push_back("Foveation: " + std::string(foveation == 0 ? "Off" : foveation == 1 ? "Low" : foveation == 2 ? "Balanced" : "High"));
            else rows.push_back("Scene scale: " + std::to_string(graphics.renderScale) + "%"); // advanced: the scene inside the output
            rows.push_back("Static course cache: " + std::string(graphics.staticCourseCache ? "ON" : "OFF"));
            rows.push_back(std::string("Visual car damage: ") + (gt2::pc::visualDamage ? "ON" : "OFF"));
            rows.push_back("Headlights...");
            if (!vr) {
                rows.push_back("Edge Smoothing: " + std::string(graphics.edgeSmoothing ? "ON" : "OFF"));
                rows.push_back("Bloom: " + std::string(graphics.bloom ? "ON" : "OFF"));
#ifndef __EMSCRIPTEN__
                rows.push_back("Depth of Field: " + std::string(graphics.depthOfField ? "ON" : "OFF"));
#endif
            }
            rows.push_back("Back");
        }
        if(page==15) {
            title="GT2 / HD TEXTURES";
            rows={std::string("HD texture pack: ")+std::string(gt2::generated::Enabled()?"ON":"OFF")};
            for(unsigned i=0;i<gt2::generated::Count;++i)
                rows.emplace_back(std::string(gt2::generated::labels[i])+": "+((gt2::generated::categories&(1u<<i))?"ON":"OFF"));
#if defined(_WIN32) || defined(__ANDROID__)
            rows.emplace_back("Download HD packs...");
#endif
            rows.emplace_back("Back");
        }
#if defined(_WIN32) || defined(__ANDROID__)
        if(page==18) {
            title="GT2 / DOWNLOAD HD PACKS";
            rows={"Download Arcade (1.32 GB)", "Download Simulation (1.32 GB)", "Download both (2.64 GB)", "Back"};
            status=packs::Status();
            if(status.empty())status="Existing packs are kept. Restart after installing.";
        }
#endif
        if (page == 2) {
            title = "GT2 VR / OPTIONS AND CHEATS";
            rows = {"Arcade - all tracks: " + std::string(gt2::pc::unlockCourses ? "ON" : "OFF"),
                "Arcade - all cars: " + std::string(gt2::pc::unlockCars ? "ON" : "OFF"),
                "Simulation - all licences GOLD", "Simulation - 99,999,999 credits", "Simulation - all cars catalogue...",
                "Simulation - event unlock: " + std::string(gt2::pc::unlockSimulationEvents ? "ON" : "OFF"), "Simulation - GT4 cars catalogue...", "Add all cars to garage",
                "Simulation - car damage: " + std::string(gt2::pc::simulationDamage ? "ON" : "OFF"),
                "Auto replay: " + std::string(gt2::pc::skipRaceReplays ? "OFF" : "ON"),
                "Turbo section fix: " + std::string(TurboSectionLabel()),
                "Expanded garage: " + std::string(gt2::pc::expandedGarage ? "ON" : "OFF"), "Back"};
        }
        if (page == 16) {
            title="GT2 VR / RACE SETTINGS";
            rows={"Cars on grid: "+std::to_string(raceOpponents+1),
                std::string("Opponent cars: ")+(raceOpponentSource==1 ? "GT2 only" : raceOpponentSource==2 ? "GT4 only" : "Mixed"),
                "Career laps: x"+std::to_string(careerLapsMultiplier),
                "Career tyre wear: "+(careerTyreWearScale ? "x"+std::to_string(careerTyreWearScale) : std::string("OFF")),
                "CPU Handicap: "+std::string(aiCatchUp ? "ON" : "OFF"),
                "CPU Skill: "+std::string(cpuVariation ? "Advanced" : "Original")};
            if(racePhysicsLabel)rows.push_back(racePhysicsLabel());
            rows.push_back(std::string("Engine sound: ") + (engineAudioMode == 1 ? "GT4" : engineAudioMode == 2 ? "Hybrid" : "GT2"));
            rows.push_back(gt2::audio::useGt4Music ? "Music: GT4" : "Music: GT2");
            rows.push_back(std::string("Car sound: ")+(gt2::pc::carSoundGain ? "Gain" : "Original"));
            rows.push_back("Back");
        }
        if (page == 17) {
            title = "GRAPHICS / HEADLIGHTS";
            rows.push_back(std::string("Headlight glow: ") + (gt2::pc::lampGlow ? "ON" : "OFF"));
            rows.push_back(std::string("Volumetric beams: ") + (gt2::pc::lampVolume ? "ON" : "OFF"));
            constexpr const char* quality[] = {"Standard", "High", "Ultra"};
            rows.push_back(std::string("Beam quality: ") + quality[gt2::pc::lampQuality]);
            rows.push_back(std::string("Headlight car shadows: ") + (gt2::pc::lampShadows ? "ON" : "OFF"));
            rows.push_back(std::string("Breakable headlights: ") + (!gt2::pc::visualDamage ? "Requires car damage" : gt2::pc::lampDamage ? "ON" : "OFF"));
            rows.push_back("Back");
        }
        if (page == 3) {
            title = std::string(catalogueGt4 ? "GT4 CARS / PAGE " : "ALL CARS / PAGE ") + std::to_string(carPage + 1);
            const size_t start = size_t(carPage) * 8;
            for (size_t i = start; i < std::min(start + 8, catalogue.size()); ++i)
                rows.push_back(cheatData->cars.At(catalogue[i]).name);
        }
        if (page == 6) {
            title = "GT2 VR / CONTROLS";
            rows = {"Steering and wheel...", "Controller buttons...", std::string("Brake to reverse (AT): ")+(controlBindings.brakeReverse ? "ON" : "OFF"),
                std::string("Steering stick: ")+(controlBindings.steeringStick ? "Right" : "Left"), "Reset controller and keyboard", "Vibration: " + std::to_string(rumble) + "%", "Back"};
        }
        if (page == 6 && !vr) {
            rows = {std::string("Controller layout: ") + (desktopCustom ? "Custom" : "Original game"), "Controller buttons...",
                std::string("Custom steering stick: ") + (desktopBindings.steeringStick ? "Right" : "Left"),
                "DualSense pedal resistance: " + std::to_string(adaptive) + "%", "Keyboard bindings...",
                std::string("Brake to reverse (AT): ") + (desktopBindings.brakeReverse ? "ON" : "OFF"),
                "Reset controller and keyboard", "Vibration: " + std::to_string(rumble) + "%", "Back"};
        }
        if (page == 7) {
            title = "GT2 VR / CONTROLLER BUTTONS";
            for (int i = 0; i < int(std::size(gt2::vr::controlNames)); ++i) rows.push_back(std::string(gt2::vr::controlNames[i])+": "+(vr ? gt2::vr::controlSources[controlBindings.source[i]] : gt2::vr::desktopControlSources[desktopBindings.source[i]]));
            rows.push_back("Back");
        }
        if (page == 14) {
            title = "GT2 / KEYBOARD BINDINGS";
            for (int i = 0; i < int(gt2::input::KeyboardAction::kCount); ++i)
                rows.push_back(std::string(gt2::input::kKeyboardActionNames[i]) + ": " + KeyLabel(keyboardBindings.key[size_t(i)]));
            rows.push_back("Reset keyboard defaults"); rows.push_back("Back");
        }
        if (page == 6) rows.insert(rows.end() - 1, std::string("Right stick: ") + (rightStickPedals ? "Throttle / brake" : "Original"));
#ifdef _WIN32
        if (page == 6) rows.insert(rows.end() - 1, "Racing wheel / pedals / shifter...");
#endif
        if (page == 5) {
            title = "GT2 VR / DRIVING";
            const char* modes[] = {"Stick", "Virtual wheel", "Motion"};
            rows = {std::string("Steering: ") + modes[drivingSettings.mode],
                std::string("Motion hand: ") + (drivingSettings.motionHand ? "Right" : "Left"),
                window.CockpitWheelAnchored() ? "Wheel height: fixed to dashboard" : "Wheel height: " + std::to_string(drivingSettings.wheelHeightCm) + " cm",
                window.CockpitWheelAnchored() ? "Wheel distance: fixed to dashboard" : "Wheel distance: " + std::to_string(drivingSettings.wheelDistanceCm) + " cm",
                "Wheel radius: " + std::to_string(drivingSettings.wheelRadiusCm) + " cm",
                "Intro camera lower: " + std::to_string(introLowerCm) + " cm",
                "Steering sensitivity: " + std::to_string(drivingSettings.sensitivity) + "%",
                "Steering dead zone: " + std::to_string(drivingSettings.deadZonePercent) + "%",
                std::string("Wheel grip: ") + (drivingSettings.toggleGrip ? "Toggle" : "Hold"), "Back"};
        }
        if (page == 4) {
            title = "GT2 VR / HUD";
            rows.push_back(std::string("Speed units: ") + (OverlayMetricUnits(baseMetricUnits) ? "km/h" : "mph"));
            for (const auto& setting : hudSettings)
                rows.push_back(std::string(setting.label) + ": " + (hudVisibility.*setting.member ? "ON" : "OFF"));
            rows.push_back(std::string("Power units: ") + (gt2::powerUnits == gt2::PowerUnits::kPs ? "PS" : gt2::powerUnits == gt2::PowerUnits::kHp ? "hp" : "Auto (GT2+ PS)"));
            rows.push_back("Back");
        }
        if (!vr && title.starts_with("GT2 VR")) title.replace(0, 6, "GT2");
        if (!first) {
            if (!window.BeginFrame()) break;
            if (page == 14 && kbCapture >= 0) {
                const int action = kbCapture;
                const std::string waiting = std::string("Press a key for ") + gt2::input::kKeyboardActionNames[action] + "...";
                if (window.KeyPressed(gt2::keys::kEscape)) { kbCapture = -1; status = "Assignment cancelled."; }
                else for (int key = 1; key < 256; ++key) if (window.KeyPressed(key)) {
                    if (!gt2::input::AssignKeyboardKey(keyboardBindings, gt2::input::KeyboardAction(action), key)) {
                        status = "Reserved or unsupported key; choose another key.";
                        break;
                    }
                    status = std::string("Saved: ") + gt2::input::kKeyboardActionNames[action] + " = " + KeyLabel(key) + ".";
                    kbCapture = -1;
                    try { Save(); } catch (const std::exception& e) { status = std::string("Not saved: ") + e.what(); }
                    break;
                }
                if (kbCapture < 0) continue;
                Panel(window, "GT2 / KEYBOARD BINDINGS", {waiting, "Escape cancels"}, -1, status, "Press one key");
                continue;
            }
            if (window.MenuPressed() || window.SettingsPressed() || window.Pressed(gt2::keys::kF10)) break;
            if (window.Pressed(gt2::keys::kBack) || window.Pressed(gt2::keys::kEscape) || (!vr && window.PadPressed(gt2::input::ps1::kCircle))) {
                if (page == 0) break;
                if (page == 17) { page = 1; selected = kGfxHeadlights; continue; }
                if(page==18){page=15;selected=int(gt2::generated::Count)+1;status.clear();continue;}
                if(page==15){page=13;selected=discImportAvailable?5:4;continue;}
                const int from = page;
                page = page == 3 ? 2 : (page == 5 || page == 7 || page == 14) ? 6 : (page == 9 || page == 11) ? 13 : 0;
                selected = from == 14 ? 4 : from == 13 ? kMainContent : from == 9 ? 0 : from == 11 ? 1 : from == 12 ? kMainQuit : 0;
                continue;
            }
            const int count = int(rows.size());
            if(page==0) {
                if(window.PadPressed(gt2::input::ps1::kL3) || window.KeyPressed(gt2::keys::kF7)) OpenRepository();
                constexpr int up[]={8,8,8,9,0,1,2,3,5,7}, down[]={4,5,6,7,8,8,8,9,1,3};
                if(window.Pressed(gt2::keys::kUp))selected=up[selected];
                else if(window.Pressed(gt2::keys::kDown))selected=down[selected];
                else if(window.Pressed(gt2::keys::kLeft))selected=selected>=8?17-selected:selected/4*4+(selected+3)%4;
                else if(window.Pressed(gt2::keys::kRight))selected=selected>=8?17-selected:selected/4*4+(selected+1)%4;
                else if(window.PadPressed(gt2::input::ps1::kSquare))selected=(selected+count-1)%count;
                else if(window.PadPressed(gt2::input::ps1::kR1))selected=(selected+1)%count;
            } else {
                if ((vr && window.PadPressed(gt2::input::ps1::kSquare)) || window.Pressed(gt2::keys::kUp)) selected = (selected + count - 1) % count;
                if ((vr && window.PadPressed(gt2::input::ps1::kR1)) || window.Pressed(gt2::keys::kDown)) selected = (selected + 1) % count;
            }
            const bool accept = window.Pressed(gt2::keys::kReturn);
            int direction = triggers.Update(window.Pad().pressureL2 / 255.f, window.Pad().pressureR2 / 255.f);
            if (!vr) {
                if (window.Pressed(gt2::keys::kLeft)) direction = -1;
                if (window.Pressed(gt2::keys::kRight) || accept) direction = 1;
            } else {
                const auto wheelButtons = window.Input().Wheel().MenuButtons();
                if ((wheelButtons & gt2::input::ps1::kLeft) && window.PadPressed(gt2::input::ps1::kLeft)) direction = -1;
                if ((wheelButtons & gt2::input::ps1::kRight) && window.PadPressed(gt2::input::ps1::kRight)) direction = 1;
            }
            if (direction || accept) {
                const std::string statusBeforeInput = status;
                if (page == 0 && accept) {
                    if (selected == kMainGraphics) { page = 1; selected = 0; }
                    else if (selected == kMainRace) { page=16; selected=0; }
                    else if (selected == kMainOptions) { page = 2; selected = 0; }
                    else if (selected == kMainHud) { page = 4; selected = 0; }
                    else if (selected == kMainContent) { page = 13; selected = 0; }
                    else if (selected == kMainControls) { page = 6; selected = 0; }
                    else if (selected == kMainCockpit) { page = 10; selected = 0; status = "Driver view settings."; }
                    else if (selected == kMainCampaign) { done = ShowCampaignManager(window); }
                    else if (selected == kMainResume) done = true;
                    else if (selected == kMainQuit) { page = 12; selected = 1; }
                }
                else if (page == 10) {
                    if (selected == 0 && direction) cockpitSettings.seatHeightCm = std::clamp(cockpitSettings.seatHeightCm + direction * 2, CockpitSettings::kMinHeightCm, CockpitSettings::kMaxHeightCm);
                    if (selected == 1 && direction) cockpitSettings.seatBackCm = std::clamp(cockpitSettings.seatBackCm + direction * 2, CockpitSettings::kMinBackCm, CockpitSettings::kMaxBackCm);
                    if (selected == 2 && direction) cockpitSettings.steeringWheel = !cockpitSettings.steeringWheel;
                    if (selected == 3 && direction) cockpitSettings.mirror = !cockpitSettings.mirror;
                    if (selected == 4 && direction) cockpitSettings.mirrorScalePercent = std::clamp(cockpitSettings.mirrorScalePercent + direction * 5, CockpitSettings::kMinMirrorScalePercent, CockpitSettings::kMaxMirrorScalePercent);
                    if (selected == 5 && accept) cockpitSettings = {};
                    if (selected == 7 && direction && !cockpitCar.empty()) {
                        const bool gt4=CockpitCarGt4();
                        carSeatHeights[CarSeatKey(cockpitCar,gt4)]=std::clamp(OverlayCockpitSettings(cockpitCar,gt4).seatHeightCm+direction*2,CockpitSettings::kMinHeightCm,CockpitSettings::kMaxHeightCm);
                    }
                    if (selected == 8 && accept && !cockpitCar.empty()) carSeatHeights.erase(CarSeatKey(cockpitCar,CockpitCarGt4()));
                    if (selected == 9 && direction) cockpitSettings.clearGlass = !cockpitSettings.clearGlass;
                    if (selected == 10 && accept) { page = 0; selected = kMainCockpit; }
                    if (selected == 6 && direction) cockpitSettings.sideMirrors = !cockpitSettings.sideMirrors;
                    status = "Saved. Applies to Driver camera when you resume.";
                    if (page == 10 && (selected == 3 || selected == 4) && cockpitSettings.mirror && !hudVisibility.mirror)
                        status = "Saved. Enable Rear-view mirror in HUD elements to show it.";
                }
                else if ((page == 11 || page == 12) && accept) {
                    if (selected == 0) {
                        discImportRequested = page == 11;
                        gameChangeRequested = false;
                        gameChangeDirect = false;
                        std::puts(discImportRequested ? "player: disc import requested" : "player: quit requested");
                        window.Close(); done = true;
                    } else if (page == 11) { page = 13; selected = 1; }
                    else { page = 0; selected = kMainQuit; }
                }
                else if (page == 9 && accept) {
                    if (selected == 0) {
                        std::puts("player: change game requested");
                        RequestGameChange();
                        window.Close(); done = true;
                    } else { page = 13; selected = 0; }
                }
                else if (page == 1 && selected == kGfxDamage) {
                    gt2::pc::visualDamage = !gt2::pc::visualDamage;
                    status = "Saved. Visual car damage applies from the next race.";
                } else if (page == 1 && selected == kGfxHeadlights) {
                    if (accept) { page = 17; selected = 0; }
                } else if (page == 17) {
                    bool* lights[] = {&gt2::pc::lampGlow, &gt2::pc::lampVolume, nullptr, &gt2::pc::lampShadows, &gt2::pc::lampDamage};
                    if (selected == count - 1) {
                        if (accept) { page = 1; selected = kGfxHeadlights; }
                    } else if (selected == 2) {
                        gt2::pc::lampQuality = (gt2::pc::lampQuality + (direction < 0 ? 2 : 1)) % 3;
                        status = gt2::pc::lampVolume ? "Saved. Beam quality applies immediately." : "Enable Volumetric beams to see this setting.";
                    } else if (selected == 4 && !gt2::pc::visualDamage) {
                        status = "Enable Visual car damage in Graphics first.";
                    } else if (direction || accept) {
                        auto& option = *lights[selected];
                        option = !option;
                        status = selected == 4 ? "Saved. Applies from the next race." : "Saved. Switch on headlights to see this effect.";
                    }
                } else if (page == 1 && (direction || selected == count - 1)) {
                    const int samples[] = {1,2,4,8}, distances[] = {0,250,500,1000,2000,-1};
                    const std::string prior = status;
                    const auto before = std::make_tuple(graphics, rumble, profiler, playStationIntro, gt4ModelSet, gt2::hd::Enabled(), vrScale, vrRefresh, foveation);
                    if (selected == kGfxPreset && direction) { graphics = CycleGraphicsPreset(graphics, direction); status = "Preset saved."; }
#if defined(__ANDROID__)
                    if (selected == kGfxResolution) {
                        const int scale = std::clamp(vrScale + direction * 5, 50, 200);
                        if (scale != vrScale) {
                            if (window.SetEyeScale(scale)) vrScale = scale;
                            else status = "Eye resolution unavailable. Previous size kept.";
                        }
                    }
                    if (selected == kGfxAppSWGT2 || selected == kGfxAppSWGT4 || selected == kGfxFrameLimit) {
                        const auto offered = window.RefreshRates();
                        auto next = refreshProfiles;
                        const bool native = selected == kGfxFrameLimit;
                        int& setting = native ? next.native : selected == kGfxAppSWGT4 ? next.gt4 : next.gt2;
                        if (!next.Cycle(setting, !native, offered, direction)) {
                            status = "Mode unavailable on this headset.";
                        } else {
                            const int rate = next.Rate(offered);
                            const bool active = native ? vrRefresh >= 72
                                                       : (selected == kGfxAppSWGT4) == next.imported;
                            if (active && (!rate || !window.SetRefreshRate(rate))) {
                                status = "Headset refused refresh rate. Previous mode kept.";
                            } else {
                                refreshProfiles = next;
                                if (active) vrRefresh = rate;
                                status = active ? "Saved." : native ? "Saved. Used when AppSW is off." : "Saved for that track type.";
                            }
                        }
                    }
#else
                    if (vr && selected == kGfxResolution) { vrScale = std::clamp(vrScale + direction * 5, 50, 200); status = "Eye resolution saved. Restart to apply."; }
                    if (vr && selected == kGfxFrameLimit) {
                        const auto rates = window.RefreshRates();
                        if (!rates.empty()) {
                            auto it = std::find(rates.begin(), rates.end(), vrRefresh);
                            const int index = it == rates.end() ? 0 : int(it - rates.begin());
                            const int rate = rates[size_t((index + direction + int(rates.size())) % int(rates.size()))];
                            if (window.SetRefreshRate(rate)) vrRefresh = rate; else status = "Headset refused refresh rate; unchanged.";
                        } else status = "Headset does not offer refresh-rate selection.";
                    }
#endif
                    if (!vr && selected == kGfxResolution) {
                        const int outputs[] = {720, 900, 1080, 0}; // output height; 0 = the display
                        graphics.outputHeight = Cycle(graphics.outputHeight, outputs, direction);
                    }
                    if (!vr && selected == kGfxFrameLimit) {
                        const int caps[] = {0,30,60,72,80,90,120,144,165,240};
                        graphics.frameCap = Cycle(graphics.frameCap, caps, direction);
                    }
                    if (selected == kGfxMsaa) graphics.msaa = Cycle(graphics.msaa, samples, direction);
                    if (selected == kGfxDistance) graphics.drawDistance = Cycle(graphics.drawDistance, distances, direction);
                    if (selected == kGfxMirrorDistance) graphics.mirrorDrawDistance = Cycle(graphics.mirrorDrawDistance, distances, direction);
                    if (selected == kGfxFilter) graphics.smoothTextures = !graphics.smoothTextures;
                    if (selected == kGfxProfiler) profiler = !profiler;
                    if (selected == kGfxReflections && direction) {
                        if (!graphics.carReflections) { graphics.carReflections = true; graphics.modernCarReflections = false; }
                        else if (!graphics.modernCarReflections) graphics.modernCarReflections = true;
                        else { graphics.carReflections = false; graphics.modernCarReflections = false; }
                    }
                    if (selected == kGfxVsync && direction) graphics.vsync = !graphics.vsync;
                    if (selected == kGfxPresentation && direction) graphics.frameRate = !graphics.frameRate;
                    if (selected == kGfxScenery && direction) graphics.maxDetail = !graphics.maxDetail;
                    if (selected == kGfxMapping && direction) graphics.affine = !graphics.affine;
                    if (selected == kGfxDistanceFade) graphics.distanceFade = !graphics.distanceFade;
                    if (!vr && selected == kGfxEdgeSmoothing) graphics.edgeSmoothing = !graphics.edgeSmoothing;
                    if (!vr && selected == kGfxBloom) graphics.bloom = !graphics.bloom;
#ifndef __EMSCRIPTEN__
                    if (!vr && selected == kGfxDepthOfField) graphics.depthOfField = !graphics.depthOfField;
#endif
                    if (vr && selected == kGfxSceneScale && direction) {
                        foveation = (foveation + direction + 4) % 4;
                        window.Renderer().SetFoveation(foveation);
                        status = "Saved. Centre and HUD stay full resolution.";
                    }
                    if (!vr && selected == kGfxSceneScale && direction) {
                        static constexpr int scales[] = {50, 75, 100, 125, 150, 200};
                        graphics.renderScale = Cycle(graphics.renderScale, scales, direction);
                    }
                    if (selected == kGfxStaticCache && direction) {
                        graphics.staticCourseCache = !graphics.staticCourseCache;
                        status = "Applied immediately. Compare FPS profiler in the same view.";
                        std::printf("graphics: static course cache %s\n",graphics.staticCourseCache?"ON":"OFF");
                    }
                    if (selected == count - 1) { page = 0; selected = 0; }
                    SetGraphicsFromOverlay(graphics); window.Renderer().SetOptions(RenderOptionsOf(graphics));
                    window.Input().SetRumbleScale(rumble);
                    const auto after = std::make_tuple(graphics, rumble, profiler, playStationIntro, gt4ModelSet, gt2::hd::Enabled(), vrScale, vrRefresh, foveation);
                    if (before != after) {
                        if (status == prior) status = "Saved.";
                    } else if (status == prior) {
                        status = neutralStatus; // a key press that changed nothing must not claim a save
                    }
#if defined(_WIN32) || defined(__ANDROID__)
                } else if(page==18) {
                    if(accept && selected==3){page=15;selected=int(gt2::generated::Count)+1;status.clear();}
                    else if(accept)packs::Start(selected);
#endif
                } else if(page==15) {
#if defined(_WIN32) || defined(__ANDROID__)
                    if(selected==int(gt2::generated::Count)+1) {
                        if(accept){page=18;selected=0;}
                    } else
#endif
                    if(selected==int(rows.size())-1) {
                        if(accept){page=13;selected=discImportAvailable?5:4;}
                    } else if(direction || accept) {
                        if(!selected)gt2::generated::SetEnabled(!gt2::generated::enabled);
                        else gt2::generated::categories^=1u<<unsigned(selected-1);
                        std::error_code ec;
                        if (!gt2::generated::enabled) status="Saved. HD texture pack is off.";
                        else if (!gt2::generated::allowed) status="HD packs disabled by the launch preset.";
                        else if (gt2::generated::root.empty() || !std::filesystem::is_directory(gt2::generated::root,ec))
                            status="Pack not found. Check the textures folder in your game data.";
                        else status="Saved. Applies on resume.";
                    }

                } else if (page == 2) {
                    if (selected == 0 && direction) gt2::pc::SetUnlocks(!gt2::pc::unlockCourses, gt2::pc::unlockCars);
                    if (selected == 1 && direction) gt2::pc::SetUnlocks(gt2::pc::unlockCourses, !gt2::pc::unlockCars);
                    if (selected == 2 && accept) status = ApplySimulationCheat(0);
                    if (selected == 3 && accept) status = ApplySimulationCheat(1);
                    if ((selected == 4 || selected == 6) && accept) {
                        if (!cheatData) status = "Enter GT Mode first. Catalogue unavailable in races.";
                        else {
                            catalogueGt4=selected==6;
                            catalogue = gt2::career::CheatCatalogue(*cheatData);
                            if (catalogueGt4) {
                                try {
                                    gt2::ModelSet modelSet(gt2::gt4ModelSetRoot);
                                    std::erase_if(catalogue,[&](size_t index) {return !modelSet.Has(gt2::UnpackCarId(cheatData->cars.At(index).carId));});
                                } catch (const std::exception& e) {catalogue.clear();status=e.what();}
                                if (catalogue.empty()) status="No matching GT4 pack installed.";
                            }
                            if (!catalogue.empty()) { page = 3; selected = carPage = 0; status = "Choose a car to add to the garage."; }
                        }
                    }
                    if (selected == 5 && page == 2 && direction) gt2::pc::unlockSimulationEvents = !gt2::pc::unlockSimulationEvents;
                    if (selected == 7 && accept) {
                        try {status=cheatSave ? ApplySimulationCheat(3) : arcadeGarageCheat ? arcadeGarageCheat() : "Available in Arcade or GT Mode menus. Cheats are disabled in races.";}
                        catch (const std::exception& e) {status=e.what();}
                    }
                    if (selected == 8 && page == 2 && direction) {
                        gt2::pc::simulationDamage = !gt2::pc::simulationDamage;
                        status = "Saved. Simulation car damage: " + std::string(gt2::pc::simulationDamage ? "ON. Applies when entering the next event." : "OFF. Applies when entering the next event.");
                    }
                    if (selected == 9 && page == 2 && direction) {
                        gt2::pc::skipRaceReplays = !gt2::pc::skipRaceReplays;
                        status = "Saved. Automatic replay: " + std::string(gt2::pc::skipRaceReplays ? "OFF." : "ON.");
                    }
                    if (selected == 10 && page == 2 && direction) {
                        gt2::pc::turboSectionFix = gt2::pc::TurboSectionFix((int(gt2::pc::turboSectionFix) + direction + 3) % 3);
                        status = std::string("Saved. Turbo section: ") + TurboSectionLabel() + ".";
                    }
                    if (selected == 11 && page == 2 && (direction || accept)) {
                        gt2::pc::expandedGarage = !gt2::pc::expandedGarage;
                        status = "Existing cars are always kept. OFF only limits new purchases to 100.";
                    }
                    if (selected == 12 && page == 2 && accept) { page = 0; selected = kMainOptions; }
                } else if (page == 16) {
                    const int physicsRow = racePhysicsLabel ? 6 : -1;
                    const int carSoundRow = int(rows.size()) - 2;
                    if (selected==0 && direction) raceOpponents=gt2::shell::StepOpponentCount(raceOpponents,direction);
                    if (selected==1 && direction) raceOpponentSource=(raceOpponentSource+direction+3)%3;
                    if (selected==2 && direction) careerLapsMultiplier=gt2::shell::StepLapsMultiplier(careerLapsMultiplier,direction);
                    if (selected==3 && direction) careerTyreWearScale=gt2::shell::StepTyreWearScale(careerTyreWearScale,direction);
                    if (selected==4 && direction) aiCatchUp=!aiCatchUp;
                    if (selected==5 && direction) cpuVariation=!cpuVariation;
                    if (selected==int(rows.size())-1 && accept) { page=0; selected=kMainRace; }
                    else if (selected == carSoundRow - 1 && direction) {
                        gt2::audio::useGt4Music = !gt2::audio::useGt4Music;
                        std::error_code error;
                        const bool available = !gt2::gt4ModelSetRoot.empty() &&
                            std::filesystem::is_regular_file(gt2::gt4ModelSetRoot / "music/0.ads", error);
                        status = gt2::audio::useGt4Music && !available
                            ? "GT2 music until you export GT4 USA v1.01 again." : "Music preference saved.";
                    }
                    else if (selected==carSoundRow) {
                        if (direction) {
                            gt2::pc::carSoundGain = !gt2::pc::carSoundGain;
                            status = std::string("Saved. Car sound: ") + (gt2::pc::carSoundGain ? "Gain." : "Original.") + " Live races only.";
                        }
                    }
                    else if (selected == carSoundRow - 2 && direction) {
                        engineAudioMode = (engineAudioMode + direction + 3) % 3;
                        status = "Saved. Cars without imported sounds use GT2 audio.";
                    }
                    else if(selected==physicsRow && direction && racePhysicsToggle) status=racePhysicsToggle(direction);
                    else status=selected==0 ? "Saved. Applies to the next Arcade race or GT Mode road event / championship."
                        : selected==1 ? "Saved. Opponent catalogue applies to offline Arcade races."
                        : selected==2 ? "Saved. Career laps apply to the next GT Mode event or championship race."
                        : selected==3 ? "Saved. Career tyre wear applies to the next GT Mode event or championship race."
                        : selected==4 ? "Saved. CPU Handicap applies to the next Arcade race or GT Mode race."
                        : "Saved. CPU Skill applies to the next offline Arcade race or GT Mode race. Network races always use the Original AI.";
                } else if (page == 13) {
                    const int importRow = discImportAvailable ? 1 : -1;
                    const int hdRow = discImportAvailable ? 2 : 1;
                    if (selected == 0 && accept) {
                        if (gameChangeAvailable) { page = 9; selected = 1; }
                        else status = "Launch from the disc picker with both discs installed.";
                    }
                    else if (selected == importRow && accept) { page = 11; selected = 1; }
                    else if (selected == hdRow && direction) { gt2::hd::SetEnabled(!gt2::hd::Enabled()); status = "Saved. Media changes apply on resume / next movie."; }
                    else if (selected == hdRow + 1 && direction) {
                        gt4ModelSet = !gt4ModelSet;
                        status = gt2::Gt4ModelSetInstalled() ? "Saved. GT4 models apply in all views." : "Pack not found. Using the original cars.";
                    }
                    else if (selected == hdRow + 2 && direction) { playStationIntro = !playStationIntro; status = "Saved. Applies on next launch."; }
                    else if (selected == hdRow + 3 && accept) { page = 15; selected = 0; status.clear(); }
                    else if (selected == hdRow + 4 && accept) { page = 0; selected = kMainContent; }
                } else if (page == 4) {
                    if (selected == count - 1) { page = 0; selected = 0; }
                    else if (selected == count - 2 && direction) {
                        gt2::powerUnits = gt2::PowerUnits((int(gt2::powerUnits) + direction + 3) % 3);
                        gt2::ApplyPowerUnits();
                        try {
                            gt2::shell::PcSettings settings = gt2::shell::PcSettings::Load(baseSettingsPath);
                            settings.powerUnits = gt2::powerUnits;
                            if (!baseSettingsPath.empty()) settings.Save(baseSettingsPath);
                            status = std::string("Saved. Power units: ") + (gt2::powerUnits == gt2::PowerUnits::kPs ? "PS" : gt2::powerUnits == gt2::PowerUnits::kHp ? "hp" : "Auto (GT2+ PS)") + ".";
                        } catch (const std::exception& e) { status = std::string("Not saved: ") + e.what(); }
                    }
                    else if (selected == 0 && direction) { metricUnits = !OverlayMetricUnits(baseMetricUnits); status = "Saved. Speed units apply on resume."; }
                    else if (direction) { hudVisibility.*hudSettings[size_t(selected - 1)].member ^= true; status = "Saved. HUD changes apply on resume."; }
                }
#ifdef _WIN32
                else if (page == 6 && accept && selected == (vr ? 7 : 9)) {
                    ShowWheelSettings(window);
                } else if (page == 6 && accept && selected == (vr ? 8 : 10)) { page = 0; selected = 0; }
#endif
                else if (page == 6 && selected == (vr ? 6 : 8) && direction) {
                    rightStickPedals = !rightStickPedals;
                    status = "Saved. Right stick up: throttle; down: brake.";
                } else if (page == 6 && !vr) {
                    if (selected == 0 && direction) desktopCustom = !desktopCustom;
                    else if (selected == 1 && accept) { page = 7; selected = 0; status = "Driving controls only; menu buttons stay fixed."; continue; }
                    else if (selected == 2 && direction) desktopBindings.steeringStick = 1 - desktopBindings.steeringStick;
                    else if (selected == 3 && direction) adaptive = std::clamp(adaptive + direction * 10, 0, 100);
                    else if (selected == 4 && accept) { page = 14; selected = 0; status = "Driving keys only; menu keys stay fixed."; continue; }
                    else if (selected == 5 && direction) desktopBindings.brakeReverse = !desktopBindings.brakeReverse;
                    else if (selected == 6 && accept) { desktopCustom = false; desktopBindings = gt2::vr::DesktopBindings(); keyboardBindings = {}; rightStickPedals = false; }
                    else if (selected == 7 && direction) { rumble = std::clamp(rumble + direction * 5, 0, 100); window.Input().SetRumbleScale(rumble); }
                    else if (selected == int(rows.size()) - 1 && accept) { page = 0; selected = 0; }
                    status = "Saved. Original game bindings remain available.";
                } else if (page == 6) {
                    if (selected==0 && accept) {page=5;selected=0;}
                    else if (selected==1 && accept) {page=7;selected=0;status="Driving controls only; menu buttons stay fixed.";continue;}
                    else if (selected==2 && direction) controlBindings.brakeReverse = !controlBindings.brakeReverse;
                    else if (selected==3 && direction) controlBindings.steeringStick = 1-controlBindings.steeringStick;
                    else if (selected==4 && accept) {controlBindings={};drivingSettings={};keyboardBindings={};rightStickPedals=false;status="Default controls restored.";}
                    else if (selected==5 && direction) {rumble = std::clamp(rumble + direction * 5, 0, 100); window.Input().SetRumbleScale(rumble); status="Saved. Vibration strength.";}
                    else if (selected==int(rows.size())-1 && accept) {page=0;selected=0;}
                } else if (page == 7) {
                    if (selected < int(std::size(gt2::vr::controlNames)) && direction) {
                        auto& binding=(vr ? controlBindings : desktopBindings).source[size_t(selected)];
                        const int sources = vr ? int(std::size(gt2::vr::controlSources)) : int(std::size(gt2::vr::desktopControlSources));
                        binding=(binding+direction+sources)%sources;
                        if (!vr && selected != gt2::vr::kHeadlights) desktopCustom = true;
                        status="Saved. Bindings affect driving; menu controls stay fixed.";
                    } else if (selected == int(std::size(gt2::vr::controlNames))) {page=6;selected=0;}
                } else if (page == 14) {
                    if (selected < int(gt2::input::KeyboardAction::kCount) && accept) {
                        kbCapture = selected;
                        status = "Press a key. Escape cancels.";
                        continue;
                    }
                    if (selected == int(rows.size()) - 2 && accept) {
                        keyboardBindings = {};
                        try { Save(); status = "Saved. Keyboard defaults restored."; }
                        catch (const std::exception& e) { status = std::string("Not saved: ") + e.what(); }
                    } else if (selected == int(rows.size()) - 1 && accept) { page = 6; selected = 4; }
                } else if (page == 5) {
                    if (selected == 0 && direction) drivingSettings.mode = (drivingSettings.mode + direction + 3) % 3;
                    if (selected == 1 && direction) drivingSettings.motionHand = 1-drivingSettings.motionHand;
                    if (selected == 2 && direction && !window.CockpitWheelAnchored()) drivingSettings.wheelHeightCm = std::clamp(drivingSettings.wheelHeightCm+direction*2,-60,0);
                    if (selected == 3 && direction && !window.CockpitWheelAnchored()) drivingSettings.wheelDistanceCm = std::clamp(drivingSettings.wheelDistanceCm+direction*2,20,75);
                    if (selected == 4 && direction) drivingSettings.wheelRadiusCm = std::clamp(drivingSettings.wheelRadiusCm+direction,8,40);
                    if (selected == 5 && direction) introLowerCm = std::clamp(introLowerCm+direction*50,0,2000);
                    if (selected == 6 && direction) drivingSettings.sensitivity = std::clamp(drivingSettings.sensitivity+direction*10,50,200);
                    if (selected == 7 && direction) drivingSettings.deadZonePercent = std::clamp(drivingSettings.deadZonePercent+direction,0,10);
                    if (selected == 8 && direction) drivingSettings.toggleGrip = !drivingSettings.toggleGrip;
                    status = window.CockpitWheelAnchored() && (selected == 2 || selected == 3) ? "Wheel stays on dashboard. Adjust your seat in Cockpit settings." :
                        selected == 6 ? "Below 100%: softer centre and slower wheel response; full turn stays available." :
                        selected == 7 ? "Lower dead zone: smaller movements steer. Zero may reveal tracking jitter." :
                        drivingSettings.toggleGrip ? "Wheel: press grip to grab, press again to release. Motion: hold grip." :
                        "Wheel: hold grip at rim. Motion: hold grip to steer.";
                    if (selected == 9 && accept) { page = 6; selected = 0; }
                } else if (page == 3) {
                    if (accept) status = ApplySimulationCheat(2, catalogue[size_t(carPage) * 8 + size_t(selected)]);
                    else { const int pages = int((catalogue.size() + 7) / 8); carPage = (carPage + direction + pages) % pages; selected = 0; }
                }
                try { Save(); } catch (const std::exception& e) { status = std::string("Settings not saved: ") + e.what(); }
                if (status != statusBeforeInput && status.find("Saved") != std::string::npos) savedFrames = 120;
                continue;
            }
        }
        // A "Saved" confirmation flashes for about two seconds, then the line returns to its normal text.
        const bool savedStatus = status.find("Saved") != std::string::npos;
        if ((page != lastPage || selected != lastSelected) && savedFrames > 0) {
            savedFrames = 0;
            if (savedStatus) status = neutralStatus;
        }
        lastPage = page; lastSelected = selected;
        if (savedFrames > 0 && --savedFrames == 0 && savedStatus) status = neutralStatus;
        first = false;
        window.Input().StopFeedback();
        Panel(window, title, rows, selected, (page == 9 || page == 11 || page == 12) ? "Unsaved progress will be lost. Save in the game first." : status,
              vr ? "Stick up/down: row   Triggers: value   A: open   B: back" : (NetworkControllerHints(window)?"D-pad: row/value  A: open  B: back  Menu: resume":"Arrows: row/value  Enter: open  Esc: back  F10: resume"));
    }
    window.Input().StopFeedback(); window.ResetPacing();
    std::printf("overlay: closed at field %d\n", window.Field());
}
}

bool TakeCampaignChangeRequest() { const bool changed = campaignChanged; campaignChanged = false; return changed; }
void SetRacePhysicsContext(std::function<std::string()> label, std::function<std::string(int)> toggle) {
    racePhysicsLabel=std::move(label);racePhysicsToggle=std::move(toggle);
}
void SetArcadeGarageCheatContext(std::function<std::string()> action) {arcadeGarageCheat=std::move(action);}

void SetSimulationCheatContext(gt2::career::CareerSave* save, const gt2::career::CareerData* data, const std::string& path, const gt2::career::NewGameDefaults* defaults) {
    cheatSave = save; cheatData = data; cheatPath = path;
    campaignDefaults = defaults;
}
void PrepareNativeUi(gt2view::SceneRenderer& renderer) { UploadFont(renderer); }
bool FrameProfilerEnabled() { return profiler; }
void AppendFrameProfiler(gt2view::SceneRenderer& renderer, std::vector<gt2view::DrawItem>& items, const FrameProfiler& stats) {
    NativeCanvas canvas;
    const float offsetY = VrMode() ? 128.f : 0.f;
    canvas.Quad(492, offsetY + 4, 284, 101, 0x101c2a);
    char fps[48], timing[64];
    if (stats.fps > 0) {
        std::snprintf(fps, sizeof(fps), "APP %.1f FPS", stats.fps);
        std::snprintf(timing, sizeof(timing), "%.1f MS / MAX %.1f MS", stats.frameMs, stats.maxMs);
    } else {
        std::snprintf(fps, sizeof(fps), "APP -- FPS");
        std::snprintf(timing, sizeof(timing), "-- MS / MAX -- MS");
    }
    canvas.Text(534, offsetY + 7, fps, 0x8ed8f8, 0.7f);
    canvas.Text(534, offsetY + 26, timing, 0xe2e8f0, 0.65f);
    const auto& cull = renderer.LastCulling();
    char geometry[64];
    std::snprintf(geometry, sizeof(geometry), "CULL %u / %u DRAWS", cull.culled, cull.tested);
    canvas.Text(534, offsetY + 45, geometry, 0xe2e8f0, 0.65f);
    char gpu[64];
    const uint32_t cached = renderer.CachedMaterials(), total = cached + renderer.UncachedMaterials();
    if (renderer.GpuMilliseconds() >= 0) std::snprintf(gpu, sizeof(gpu), "GPU %.2f MS / TEX %u%%", renderer.GpuMilliseconds(), total ? cached * 100 / total : 0);
    else std::snprintf(gpu, sizeof(gpu), "GPU -- MS");
    canvas.Text(534, offsetY + 64, gpu, 0x8ed8f8, 0.65f);
    char low[64];
    std::snprintf(low, sizeof(low), "1%% LOW %.0f / PEAK %.0f MS", stats.lowFps, stats.recentMaxMs);
    canvas.Text(534, offsetY + 83, low, stats.recentMaxMs > 22.3 ? 0xff9866 : 0xe2e8f0, 0.65f);
    canvas.Append(renderer, items, gt2view::SceneRenderer::kProfilerVertexBase, 1, -1);
}
void AppendSkipHint(gt2view::SceneRenderer& renderer, std::vector<gt2view::DrawItem>& items) {
    if (!hudVisibility.movieHint) return;
    NativeCanvas canvas; canvas.Quad(244, 550, 312, 34, 0x101c2a);
    canvas.Text(256, 555, VrMode() ? "A / B : SKIP MOVIE" : "START / ENTER : SKIP"); canvas.Append(renderer, items, vertexBase, 0, 1);
}
bool ConsoleStartupHandled() { return consoleStartupHandled; }
bool PlayStationIntroEnabled() { return playStationIntro; }
bool TakeGameChangeRequest() {
    const bool requested = gameChangeRequested;
    gameChangeRequested = false;
    return requested;
}
void RequestGameChange(const std::string& preferred, bool direct) {
    gameChangeRequested = true;
    gameChangePreference = preferred;
    gameChangeDirect = direct && !preferred.empty();
}
std::string TakeGameChangePreference() {
    std::string preferred = gameChangePreference;
    gameChangePreference.clear();
    return preferred;
}
bool TakeGameChangeDirect() {
    const bool direct = gameChangeDirect;
    gameChangeDirect = false;
    return direct;
}
void SetDiscImportAvailable(bool available) { discImportAvailable = available; }
bool TakeDiscImportRequest() {
    const bool requested = discImportRequested;
    discImportRequested = false;
    return requested;
}
struct InstalledDisc {
    std::string folder, label;
    bool combined = false;
};

// Installs are folders with disc.raw2352; disc.json (written by gt2install extract) names the dataset. Installs made
// before the manifest existed are the canonical mode folders and keep their old labels.
std::vector<InstalledDisc> ScanInstalledDiscs(const std::filesystem::path& root) {
    std::vector<InstalledDisc> found;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(root, error)) {
        if (!std::filesystem::is_regular_file(entry.path() / "disc.raw2352")) continue;
        const std::string folder = entry.path().filename().string();
        const std::string mode = InstallModeOf(folder);
        if (!IsDiscMode(mode)) continue;
        InstalledDisc disc{folder, "", mode == "combined"};
        if (std::ifstream in(entry.path() / "disc.json", std::ios::binary); in) {
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            try {
                disc.label = gt2::json::Parse(text).StringOr("label", "");
            } catch (...) {} // a broken manifest falls back to the folder/label defaults
        }
        found.push_back(std::move(disc));
    }
    auto rank = [](const std::string& folder) {
        return folder == "arcade" ? 0 : folder == "simulation" ? 1 : folder == "combined" ? 2 : 3;
    };
    std::sort(found.begin(), found.end(), [&](const InstalledDisc& a, const InstalledDisc& b) {
        return std::make_pair(rank(a.folder), a.folder) < std::make_pair(rank(b.folder), b.folder);
    });
    return found;
}

std::string UpperCase(std::string text) {
    for (char& c : text) c = char(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

void AddDiscRows(const InstalledDisc& disc, std::vector<std::string>& modes, std::vector<std::string>& rows) {
    const bool canonical = InstallSuffixOf(disc.folder).empty();
    if (disc.combined) {
        modes.push_back(disc.folder + ":arcade");
        modes.push_back(disc.folder + ":simulation");
        const std::string name = !canonical && !disc.label.empty() ? UpperCase(disc.label) : "COMBINED DISC";
        rows.push_back(name + " - Arcade Mode");
        rows.push_back(name + " - Simulation Mode");
        return;
    }
    modes.push_back(disc.folder);
    if (canonical)
        rows.push_back(disc.folder == "arcade" ? "ARCADE DISC - Quick races and time trials" : "SIMULATION DISC - GT Mode career");
    else
        rows.push_back(UpperCase(disc.label.empty() ? disc.folder : disc.label) +
                      (disc.folder.starts_with("arcade") ? " - Quick races and time trials" : " - GT Mode career"));
}

std::string SelectGameDisc(const std::string& root, const std::string& preferred, bool vrMode,
                          bool deterministic, const std::string& script, const std::string& shot, bool sound, bool playStartup) {
    // A row's key is what last-disc.txt keeps; a combined disc offers both flows from its one installed image.
    std::vector<std::string> modes, rows;
    for (const InstalledDisc& disc : ScanInstalledDiscs(root)) AddDiscRows(disc, modes, rows);
    if (modes.empty()) throw std::runtime_error("No installed GT2 disc found");
    gameChangeAvailable = modes.size() > 1;
    gameChangeRequested = false;
    SetVrMode(vrMode, deterministic); VrOptions vr; vr.stereo = false; SetVrOptions(vr);
    GameWindow window("Gran Turismo 2 - Choose disc", 1280, 960); window.EnableNativeMenu(false); PrepareNativeUi(window.Renderer());
    if (!script.empty()) window.AddScript(script);
    if (!shot.empty()) window.AddShot(2, shot);
    consoleStartupHandled = true;
    auto startup = std::filesystem::path(root) / "startup-hd.gtm";
    if(!gt2::hd::Enabled() || !std::filesystem::is_regular_file(startup)) startup=std::filesystem::path(root)/"startup.gtm";
    if (playStartup && playStationIntro && std::filesystem::is_regular_file(startup)) {
        MovieSpec spec; spec.skippable = false; spec.displayWidth = 640; spec.displayHeight = 480; spec.x = spec.y = 0;
        std::printf("player: PlayStation intro %s\n", startup.string().c_str());
        try { if (PlayPreparedMovie(window, startup.string(), spec, sound) == MovieResult::kClosed) return {}; }
        catch (const std::exception& e) { std::printf("BIOS intro unavailable: %s\n", e.what()); }
    }
    int selected = 0;
    const std::string wanted = NormalizeDiscSelection(preferred);
    for (size_t i = 0; i < modes.size(); i++) if (modes[i] == wanted) selected = int(i);
    std::printf("player: disc picker (%s), %zu installed disc(s)\n", vrMode ? "VR" : "desktop", modes.size());
    while (window.BeginFrame()) {
        if (window.Pressed(gt2::keys::kEscape) || window.Pressed(gt2::keys::kBack)) return {};
        if (window.PadPressed(gt2::input::ps1::kL3) || window.KeyPressed(gt2::keys::kF7)) OpenRepository();
        if (window.Pressed(gt2::keys::kUp)) selected = (selected + int(modes.size()) - 1) % int(modes.size());
        if (window.Pressed(gt2::keys::kDown)) selected = (selected + 1) % int(modes.size());
        if (window.Pressed(gt2::keys::kReturn)) {
            std::printf("player: selected %s\n", modes[size_t(selected)].c_str());
            const bool arcade = DescribeDiscSelection(modes[size_t(selected)]).saveMode == "arcade";
            Panel(window,"GRAN TURISMO 2",{arcade?"Loading Arcade...":"Loading Simulation..."},-1,"","");
            window.RetainBackendForNextWindow(); return modes[size_t(selected)];
        }
        Panel(window, "GRAN TURISMO 2 / SELECT DISC", rows, selected, "Choose your disc for this session.",
              vrMode ? "Left stick: select   A: start   B: exit" : (NetworkControllerHints(window)?"D-pad: select   A: start   B: exit":"Arrows: select   Enter: start   Esc: exit"));
    }
    return {};
}

void ShowPcOverlay(GameWindow& window, const std::vector<gt2view::DrawItem>& last, size_t scene) {
    pauseStrip.clear();
#ifndef __EMSCRIPTEN__
    if(scene && scene<=last.size() && (!VrMode() || window.Renderer().StereoReady())) {
        pauseStrip.resize(416*104);
        window.Renderer().CapturePauseStrip(last,scene,pauseStrip.data(),VrMode());
        if(!pauseStrip.front())pauseStrip.clear();
    }
#else
    (void)last; (void)scene;
#endif
    ShowSettingsMenu(window);
    pauseStrip.clear();
}
}
