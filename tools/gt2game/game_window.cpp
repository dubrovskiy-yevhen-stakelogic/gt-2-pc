// The one window of gt2game, above the operating system (see game_window.h): the key script, the input latching of a
// field, the controllers, the screenshots and the frame pacing. The window itself is a WindowBackend
// (game_window_win32.cpp).
#include "game_window.h"
#include "platform/xr/vr_input_merge.h"
#include "pc_overlay.h"
#include "graphics_options.h"
#include "gt2formats/hd_media.h"
#include "gt2formats/generated_world.h"
#include "platform/os/paths.h"
#include "platform/input/input_diagnostics.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <thread>

#include "platform/os/keys.h"

namespace gt2game {

namespace {
namespace ps1 = gt2::input::ps1;
namespace keys = gt2::keys;
// The pad's buttons as the keys of the menus' keyboard convention (game_window.h).
constexpr std::pair<uint16_t, int> kPadKeys[] = {
    {ps1::kUp, keys::kUp},       {ps1::kDown, keys::kDown},        {ps1::kLeft, keys::kLeft},    {ps1::kRight, keys::kRight}, {ps1::kCross, keys::kReturn}, {ps1::kCircle, keys::kSpace},
    {ps1::kTriangle, keys::kBack}, {ps1::kSquare, keys::kDelete}, {ps1::kSelect, keys::kTab}, {ps1::kStart, int('S')}, {ps1::kL1, int('Q')},     {ps1::kR1, int('W')},
};
std::string g_fakePad, g_fakePad2;
int g_rumbleScale = 100;
bool g_vrDeterministic = false;
bool g_noFocus = false;
bool g_windowed = false;
VrOptions g_vrOptions;
std::unique_ptr<WindowBackend> retainedBackend;
} // namespace

void SetVrOptions(const VrOptions& options) { g_vrOptions = options; }
const VrOptions& VrOptionsInUse() { return g_vrOptions; }

void SetWindowNoFocus(bool on) { g_noFocus = on; }
bool WindowNoFocus() { return g_noFocus; }
void SetWindowedMode(bool on) { g_windowed = on; }
bool WindowedMode() { return g_windowed; }

void SetVrMode(bool on, bool deterministic) {
    vrPresentation = on;
    g_vrDeterministic = deterministic;
}
bool VrMode() { return vrPresentation; }
bool VrDeterministic() { return g_vrDeterministic; }

void SetFakePadScript(const std::string& script) { g_fakePad = script; }
void SetFakePad2Script(const std::string& script) { g_fakePad2 = script; }
bool FakePadGiven() { return !g_fakePad.empty(); }
void SetRumbleScale(int percent) { g_rumbleScale = percent; }

int ScriptKeyCode(const std::string& raw) {
    std::string name = raw;
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    static const std::map<std::string, int> kNames = {
        {"up", keys::kUp}, {"down", keys::kDown}, {"left", keys::kLeft}, {"right", keys::kRight},
        {"enter", keys::kReturn}, {"cross", keys::kReturn}, {"space", keys::kSpace}, {"circle", keys::kSpace},
        {"backspace", keys::kBack}, {"back", keys::kBack}, {"triangle", keys::kBack}, {"delete", keys::kDelete}, {"square", keys::kDelete},
        {"esc", keys::kEscape}, {"escape", keys::kEscape}, {"start", 'S'}, {"shift", keys::kShift}, {"f5", keys::kF5}, {"f7", keys::kF7}, {"f8", keys::kF8}, {"f9", keys::kF9}, {"f10", keys::kF10},
    };
    const auto it = kNames.find(name);
    if (it != kNames.end()) return it->second;
    if (name.size() == 1 && std::isalnum(static_cast<unsigned char>(name[0]))) return std::toupper(static_cast<unsigned char>(name[0]));
    return 0;
}

std::vector<ScriptKey> ParseKeyScript(const std::string& s) {
    std::vector<ScriptKey> out;
    size_t at = 0;
    while (at < s.size()) {
        size_t end = s.find(',', at);
        if (end == std::string::npos) end = s.size();
        const std::string item = s.substr(at, end - at);
        at = end + 1;
        if (item.empty()) continue;
        const size_t c1 = item.find(':');
        if (c1 == std::string::npos) throw std::runtime_error("bad script item " + item);
        const size_t c2 = item.find(':', c1 + 1);
        ScriptKey k;
        k.field = std::atoi(item.substr(0, c1).c_str());
        const std::string key = item.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1);
        k.key = ScriptKeyCode(key);
        if (k.key == 0) throw std::runtime_error("bad script key " + key);
        if (c2 != std::string::npos) k.hold = std::max(1, std::atoi(item.substr(c2 + 1).c_str()));
        out.push_back(k);
    }
    return out;
}

GameWindow::GameWindow(const std::string& title, int clientWidth, int clientHeight) {
    if (retainedBackend) {
        backend_ = std::move(retainedBackend); backend_->ConfigureVr(); backend_->SetTitle(title);
    } else backend_ = VrMode() ? CreateXrWindowBackend(title, clientWidth, clientHeight) : CreateWindowBackend(title, clientWidth, clientHeight);
    PrepareNativeUi(backend_->Renderer());
    input_.AttachWindow(backend_->NativeHandle());
    vrInput_ = backend_->CreateInputDevice();
    input_.SetRumbleScale(g_rumbleScale);
    if (OverlayRumbleStrength() >= 0) input_.SetRumbleScale(OverlayRumbleStrength());
    if (!g_fakePad.empty()) input_.AddFakePad(g_fakePad);
    if (!g_fakePad2.empty()) input_.AddFakePad(g_fakePad2, 2);
    next_ = Clock::now();
}

GameWindow::~GameWindow() {
    if (vrInput_) { vrInput_->SetMotors(0,0); vrInput_->SetActive(false); }
}
void GameWindow::SetPadActuators(const gt2::input::Actuators& actuators) {
    input_.SetActuators(actuators);
    if (vrInput_) vrInput_->SetMotors(focused_ ? actuators.smallMotor : 0, focused_ ? actuators.largeMotor : 0,
        OverlayRumbleStrength() >= 0 ? OverlayRumbleStrength() : g_rumbleScale);
}
void GameWindow::RetainBackendForNextWindow() { input_.StopFeedback(); retainedBackend = std::move(backend_); }
void ReleaseRetainedWindow() { retainedBackend.reset(); }

void GameWindow::AddScript(const std::string& script) {
    const std::vector<ScriptKey> keys = ParseKeyScript(script);
    script_.insert(script_.end(), keys.begin(), keys.end());
}

int GameWindow::ScriptEnd() const {
    int end = 0;
    for (const ScriptKey& k : script_) end = std::max(end, k.field + k.hold);
    return end;
}

int GameWindow::LastShotField() const {
    int last = -1;
    for (const auto& s : shots_) last = std::max(last, s.first);
    return last;
}

bool GameWindow::BeginFrame() {
    backend_->Pump();
    if (backend_->TakeTimingReset()) { ResetPacing(); frameProfiler_.Reset(); ++clockRevision_; }
    if (backend_->TakeDevicesChanged()) input_.DevicesChanged(); // a controller plugged in / out
    focused_ = backend_->Focused();
    pressedNow_.clear();
    const std::vector<int> keyDowns = backend_->TakeKeyDowns();
    if (focused_) pressedNow_ = keyDowns;
    scriptHeldBefore_.swap(scriptHeld_);
    scriptHeld_.clear();
    for (const ScriptKey& k : script_)
        if (field_ >= k.field && field_ < k.field + k.hold) scriptHeld_.push_back(k.key);
    for (int key : scriptHeld_)
        if (std::find(scriptHeldBefore_.begin(), scriptHeldBefore_.end(), key) == scriptHeldBefore_.end() &&
            std::find(pressedNow_.begin(), pressedNow_.end(), key) == pressedNow_.end())
            pressedNow_.push_back(key);
    for(int key=1;key<256;++key) {
        const bool held=(focused_ && backend_->KeyDown(key)) ||
            std::find(scriptHeld_.begin(),scriptHeld_.end(),key)!=scriptHeld_.end();
        menuRelease_.UpdateKey(key,held);
    }
    std::erase_if(pressedNow_,[&](int key){return menuRelease_.KeyBlocked(key);});
    keyPressedNow_ = pressedNow_;
    // The controllers: port 1 of this field; its newly pressed buttons also press the menus' keys.
    input_.Poll(field_, focused_);
    for (const std::string& line : input_.TakeLog()) std::printf("input: %s\n", line.c_str());
    rawVrPad_ = {};
    if (vrInput_) {
        vrInput_->SetActive(focused_);
        vrInput_->SetMotors(0,0); // one field of haptics, refreshed by the race
        if (!vrInput_->Poll(field_,rawVrPad_) || !focused_) rawVrPad_ = {};
    }
    desktopPad_=menuRelease_.Filter(input_.Port1(),0);
    vrPad_=vrMenuRelease_.Filter(rawVrPad_,0);
    pad_=gt2::vr::MergeMenuPads(desktopPad_,vrPad_);
    const uint16_t buttons = pad_.buttons;
    padPressed_ = uint16_t(buttons & ~padPrevious_);
    padPrevious_ = buttons;
    menuShortcuts_.Update(buttons, KeyHeld(keys::kEscape), KeyPressed(keys::kEscape), focused_ || !script_.empty() || FakePadGiven(),DisplayTime());
    for (const auto& [bit, key] : kPadKeys)
        if ((padPressed_ & bit) && std::find(pressedNow_.begin(), pressedNow_.end(), key) == pressedNow_.end()) pressedNow_.push_back(key);
    // Port 2: the second controller and player 2's keys (a digital pad when no controller is there).
    pad2_ = input_.Port2();
    uint16_t keys2 = 0;
    for (const auto& [bit, key] : kPlayer2Keys)
        if (KeyHeld(key)) keys2 = uint16_t(keys2 | bit);
    if (keys2 && pad2_.type == gt2::input::kTypeNone) pad2_.type = gt2::input::kTypeDigital;
    pad2_.buttons = uint16_t(pad2_.buttons | keys2);
    pad2_=menuRelease_.Filter(pad2_,1);
    if (pad2_.type == gt2::input::kTypeNone) pad2_.type = gt2::input::kTypeDigital; // the keyboard is always there
    pad2Pressed_ = uint16_t(pad2_.buttons & ~pad2Previous_);
    pad2Previous_ = pad2_.buttons;
    if (onlineEmotes_ && !overlayActive_ && !(buttons & ps1::kStart)) {
        auto consumeEmote=[](gt2::input::Ps1PadFrame& p,bool touch) {
            if(p.buttons & ps1::kL3) p.buttons &= ~(ps1::kL3 | (touch?ps1::kSelect:0));
        };
#if defined(__ANDROID__)
        consumeEmote(pad_,true);consumeEmote(desktopPad_,true);
#else
        consumeEmote(pad_,bool(vrInput_));consumeEmote(desktopPad_,false);
#endif
        consumeEmote(vrPad_,true);
    }
    if (nativeMenuEnabled_ && !overlayActive_ && (input_.Wheel().Pressed(gt2::input::wheel::Menu) || Pressed(gt2::keys::kF10) || SettingsPressed())) {
        overlayActive_ = true;
        backend_->SetVrMenuActive(true);
        ShowPcOverlay(*this, lastItems_, VrMode() && !lastWasStereo_ ? 0 : lastScene_);
        overlayActive_ = false;
        backend_->SetVrMenuActive(false);
        BlockMenuInputUntilRelease();
        if (gamePauseRequested_) {
            gamePauseRequested_ = false;
            menuShortcuts_.pause = true;
            padPressed_ = ps1::kStart;
            pressedNow_.push_back('S');
        }
    }
    return !backend_->Closed();
}

void GameWindow::BlockMenuInputUntilRelease() {
    menuRelease_.Block(input_.Port1(),0);menuRelease_.Block(pad2_,1);
    vrMenuRelease_.Block(rawVrPad_,0);
    for(int key=1;key<256;++key)
        menuRelease_.keys[size_t(key)]=(focused_ && backend_->KeyDown(key)) ||
            std::find(scriptHeld_.begin(),scriptHeld_.end(),key)!=scriptHeld_.end();
    desktopPad_=menuRelease_.Filter(input_.Port1(),0);
    vrPad_=vrMenuRelease_.Filter(rawVrPad_,0);
    pad_=gt2::vr::MergeMenuPads(desktopPad_,vrPad_);pad2_=menuRelease_.Filter(pad2_,1);
    padPrevious_=pad_.buttons;pad2Previous_=pad2_.buttons;
    pressedNow_.clear();keyPressedNow_.clear();scriptHeld_.clear();
    padPressed_=pad2Pressed_=0;
    menuShortcuts_.pause=menuShortcuts_.settings=menuShortcuts_.menu=false;
}

bool GameWindow::KeyHeld(int key) const {
    if (key <= 0) return false; // zero is an unbound driving action, not an unknown SDL key
    if(menuRelease_.KeyBlocked(key))return false;
    if (std::find(scriptHeld_.begin(), scriptHeld_.end(), key) != scriptHeld_.end()) return true;
    return focused_ && backend_->KeyDown(key);
}

bool GameWindow::KeyPressed(int key) const { return key > 0 && std::find(keyPressedNow_.begin(), keyPressedNow_.end(), key) != keyPressedNow_.end(); }

bool GameWindow::Held(int key) const {
    if (KeyHeld(key)) return true;
    const uint16_t buttons = pad_.buttons;
    for (const auto& [bit, k] : kPadKeys)
        if (k == key && (buttons & bit)) return true;
    return false;
}

bool GameWindow::Pressed(int key) const { return std::find(pressedNow_.begin(), pressedNow_.end(), key) != pressedNow_.end(); }

void GameWindow::SleepUntil(Clock::time_point t) { backend_->SleepUntil(t); }

bool GameWindow::VBlankTiming(Clock::time_point& vblank, Clock::duration& period) const { return backend_->VBlankTiming(vblank, period); }

void GameWindow::SkipFrame(std::chrono::nanoseconds frameTime, std::chrono::nanoseconds maxLag) {
    field_++;
    if (!pacing_) return;
    next_ += frameTime;
    const auto now = Clock::now();
    if (next_ + maxLag < now) next_ = now;
}

bool GameWindow::WillPresent(const std::string& shotPath) const {
    std::string path = shotPath;
    for (const auto& s : shots_)
        if (s.first == field_ && path.empty()) path = s.second;
    return pacing_ || !path.empty() || field_ % 60 == 0;
}

void GameWindow::FinishPresent(const std::vector<gt2view::DrawItem>& items, size_t sceneItems) {
    if (!overlayActive_) { lastItems_ = items; lastScene_ = sceneItems; lastWasStereo_ = stereo_; }
    DrawFrame(items, sceneItems, {});
}

void GameWindow::BeginPresent() {
    const auto start = Clock::now();
    backend_->BeginRenderFrame();
    frameBuildStart_ = Clock::now();
    frameBeginWaitMs_ = std::chrono::duration<double,std::milli>(frameBuildStart_-start).count();
    frameBuildTimed_ = true;
}

void GameWindow::DrawFrame(const std::vector<gt2view::DrawItem>& items, size_t sceneItems, const std::string& path) {
    const auto start = Clock::now();
    const bool profiling = FrameProfilerEnabled(), wasStereo = stereo_;
    if (profiling != profilerLog_.Enabled())
        profilerLog_.SetEnabled(profiling, profiling ? gt2::os::DataRoot()/"logs" : std::filesystem::path{});
    gt2::input::InputCallTimer timer("renderer and GPU submission", 50);
    const auto* draw = &items;
    std::vector<gt2view::DrawItem> withProfiler;
    if (profiling) {
        frameProfiler_.Record(std::chrono::duration<double>(Clock::now().time_since_epoch()).count());
        withProfiler = items;
        AppendFrameProfiler(backend_->Renderer(), withProfiler, frameProfiler_);
        draw = &withProfiler;
    } else frameProfiler_.Reset();
    if (stereo_) {
        backend_->DrawStereoScene(*draw, sceneItems, path);
        stereo_ = false;
    } else backend_->Renderer().Draw(*draw, path, sceneItems);
    const auto submitted = Clock::now();
    // Copy paths may wait for this frame in EndRenderFrame. Capture the prior
    // submission's timestamp before that wait so the CSV column keeps one meaning.
    const double previousGpuMs = wasStereo ? backend_->Renderer().GpuMilliseconds() : -1;
    const double previousEnvironmentGpuMs = wasStereo ? backend_->Renderer().EnvironmentGpuMilliseconds() : -1;
    const double previousMirrorGpuMs = wasStereo ? backend_->Renderer().MirrorGpuMilliseconds() : -1;
    backend_->EndRenderFrame();
    const auto ended = Clock::now();
    if (!wasStereo && ended-start > std::chrono::milliseconds(100)) {
        std::printf("render: slow mono frame %d, %zu draws, submit %.1f ms, XR end %.1f ms\n", field_, items.size(),
            std::chrono::duration<double,std::milli>(submitted-start).count(),
            std::chrono::duration<double,std::milli>(ended-submitted).count());
    }
    if (profiling) {
        const auto& renderer = backend_->Renderer();
        const auto extent = wasStereo ? renderer.StereoExtent() : renderer.Extent();
        ProfilerFrame f;
        f.now = std::chrono::duration<double>(start.time_since_epoch()).count();
        if (frameBuildTimed_) {
            f.waitMs = frameBeginWaitMs_;
            f.buildMs = std::chrono::duration<double,std::milli>(start-frameBuildStart_).count();
        }
        f.submitMs = std::chrono::duration<double,std::milli>(submitted-start).count();
        f.endMs = std::chrono::duration<double,std::milli>(ended-submitted).count();
        f.previousGpuMs = previousGpuMs;
        f.previousEnvironmentGpuMs = previousEnvironmentGpuMs;
        f.previousMirrorGpuMs = previousMirrorGpuMs;
        f.foveationActive = wasStereo && renderer.FoveationActive();
        f.dynamicRendering = renderer.UsesDynamicRendering();
        f.staticCourseCache = CurrentGraphics().staticCourseCache;
        f.draws = unsigned(items.size()); f.sceneDraws = unsigned(sceneItems);
        for (const auto& item : items) {
            f.vertices += item.vertexCount;
            if (item.space == gt2view::kSpaceMirrorSource) ++f.mirrorDraws;
        }
        f.cached = renderer.CachedMaterials(); f.uncached = renderer.UncachedMaterials();
        f.tested = wasStereo ? renderer.LastCulling().tested : 0;
        f.culled = wasStereo ? renderer.LastCulling().culled : 0;
        f.width = extent.width; f.height = extent.height; f.msaa = renderer.EffectiveMsaa(); f.requestedMsaa = unsigned(CurrentGraphics().msaa);
        f.stereo = wasStereo; f.overlay = overlayActive_; f.foveation = renderer.Foveation();
        f.refresh = OverlayRefreshRate(); f.drawDistance = CurrentGraphics().drawDistance;
        f.cockpit = OverlayCockpitSettings().enabled; f.mirror = OverlayHudVisibility().mirror;
        f.cockpitMirror = OverlayCockpitSettings().mirror;
        f.cockpitMirrorScale = OverlayCockpitSettings().mirrorScalePercent;
        f.smooth = renderer.Options().smoothTextures; f.hd = gt2::hd::Enabled();
        f.generatedMask = gt2::generated::ActiveMask();
        profilerLog_.Record(f, frameProfiler_);
    }
    frameBuildTimed_ = false;
}

void GameWindow::EndFrame(const std::vector<gt2view::DrawItem>& items, const std::string& shotPath, std::chrono::nanoseconds frameTime, size_t sceneItems) {
    if (!overlayActive_) { lastItems_ = items; lastScene_ = sceneItems; lastWasStereo_ = stereo_; }
    std::string path = shotPath;
    for (const auto& s : shots_)
        if (s.first == field_ && path.empty()) path = s.second;
    // --fast: only the frames that are saved (and one per second, to keep the window alive) are presented - with the
    // display off or the window hidden, the compositor throttles presentation to a few frames per second.
    if (pacing_ || !path.empty() || field_ % 60 == 0) {
        // Deterministic stereo already began the frame before constructing its
        // draw list. Keep that start time instead of replacing it at submission.
        if (!frameBuildTimed_) BeginPresent();
        DrawFrame(items, sceneItems, path);
    } else {
        CancelStereoScene();
    }
    if (!path.empty()) std::printf("frame %d -> %s\n", field_, path.c_str());
    field_++;
    if (!pacing_) return;
    next_ += frameTime;
    const auto now = Clock::now();
    if (next_ > now) backend_->SleepUntil(next_);
    else next_ = now;
}

} // namespace gt2game
