#pragma once
#include "race_options.h"
#include <functional>

#include "platform/input/keyboard_bindings.h"
#include "platform/xr/vr_controls.h"
#include <string>
#include <vector>
#include "gt2view/scene_renderer.h"
#include "gt2view/hud_visibility.h"
#include "platform/xr/vr_driving.h"
#include "cockpit_camera.h"
namespace gt2::career { struct CareerSave; struct CareerData; struct NewGameDefaults; }
namespace gt2game {
inline int engineAudioMode = 0;
class GameWindow;
class FrameProfiler;
bool FrameProfilerEnabled();
void AppendFrameProfiler(gt2view::SceneRenderer& renderer, std::vector<gt2view::DrawItem>& items, const FrameProfiler& stats);
void LoadOverlaySettings(const std::string& baseSettingsPath);
bool OverlayRightStickPedals();
int AdaptivePedalStrength();
int OverlayRefreshRate();
#ifdef __ANDROID__
void SelectRaceRefresh(GameWindow& window, bool imported);
#endif
int OverlayFoveation();
const gt2::vr::DrivingSettings& OverlayDrivingSettings();
const gt2::vr::ControlBindings& OverlayControlBindings();
const gt2::vr::ControlBindings& OverlayDesktopBindings();
const gt2::input::KeyboardBindings& OverlayKeyboardBindings();
bool OverlayDesktopCustomBindings();
float OverlayIntroLowering();
const CockpitSettings& OverlayCockpitSettings();
CockpitSettings OverlayCockpitSettings(const std::string& car, bool gt4);
void SetOverlayCockpitCar(const std::string& car, bool requiredGt4 = false);
int RaceOpponentSource(); // 0 mixed (default), 1 original GT2 catalogue, 2 imported GT4 catalogue
int RaceOpponentCount();
int CareerLapsMultiplier(); // GT Mode laps multiplier: 1 (default), 2, 4 or 8
int CareerTyreWearScale(); // GT Mode tyre-wear scale: 0 off (default), 1, 2, 4 or 8 (the endurance pace x N)
void SetRaceOpponentCount(int count, bool persist = false);
int OverlayRaceView(); // -1 before the player has selected a view; 0 cockpit, 1 hood, 2/3 chase, 4 hidden car.
void RememberRaceView(int view);
bool OverlayGt4ModelSet();
const gt2view::HudVisibility& OverlayHudVisibility();
bool OverlayMetricUnits(bool fallback);
int OverlayVrScale(); // -1 unless the player saved an eye scale
int OverlayRumbleStrength(); // 0..100 percent
void ShowPcOverlay(GameWindow& window, const std::vector<gt2view::DrawItem>& background, size_t sceneCount);
void SetRacePhysicsContext(std::function<std::string()> label, std::function<std::string(int)> toggle);
void SetArcadeGarageCheatContext(std::function<std::string()> action);
void SetSimulationCheatContext(gt2::career::CareerSave* save, const gt2::career::CareerData* data, const std::string& path = {}, const gt2::career::NewGameDefaults* defaults = nullptr);
bool TakeCampaignChangeRequest();
std::string SelectGameDisc(const std::string& root, const std::string& preferred, bool vr = true,
                           bool deterministic = false, const std::string& script = {}, const std::string& shot = {}, bool sound = true,
                           bool playStartup = true);
bool TakeGameChangeRequest();
// The title's combined Arcade Mode row returns to the launcher with that picker row selected; `direct` starts it without
// showing the picker again (the combined title <-> Arcade menus transition).
void RequestGameChange(const std::string& preferred = {}, bool direct = false);
std::string TakeGameChangePreference();
bool TakeGameChangeDirect();
void SetDiscImportAvailable(bool available);
bool TakeDiscImportRequest();
bool ConsoleStartupHandled();
bool PlayStationIntroEnabled();
void PrepareNativeUi(gt2view::SceneRenderer& renderer);
void AppendSkipHint(gt2view::SceneRenderer& renderer, std::vector<gt2view::DrawItem>& items);
}
