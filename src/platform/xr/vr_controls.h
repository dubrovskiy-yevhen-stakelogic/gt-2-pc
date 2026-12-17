#pragma once
#include "gt2formats/replay.h"
#include "platform/input/ps1_pad.h"
#include <algorithm>
#include <cmath>
#include <array>
namespace gt2::vr {
class TouchMenuShoulder {
    uint16_t held_ = 0;
public:
    void Apply(input::Ps1PadFrame& pad, float leftGrip, bool inMenu) {
        using namespace input::ps1;
        if (!inMenu || !(pad.buttons & kR1)) {
            held_ = 0;
            return;
        }
        // Latch the choice until Y is released, even if the grip is released first.
        if (!held_) held_ = leftGrip > 0.7f ? kL1 : kR1;
        pad.buttons = uint16_t((pad.buttons & ~kR1) | held_);
    }
};


// Menu/system buttons and grips remain reserved; these bindings affect driving only.
inline constexpr const char* controlSources[] = {"Off", "Right trigger", "Left trigger", "A", "B", "X", "Y", "Left stick click", "Right stick click"};
inline constexpr const char* controlNames[] = {"Accelerator", "Brake", "Handbrake", "Reverse", "Shift up", "Shift down", "Camera", "Look back",
    "Steer left", "Steer right", "Headlights"};
inline constexpr int kHeadlights = 10;
inline constexpr int kDrivingActions = 8; // the first eight map to held bits 2..9
struct ControlBindings {
    std::array<int,std::size(controlNames)> source{1,2,8,4,3,5,6,7,0,0};
    bool brakeReverse = true;
    int steeringStick = 0; // left / right
};
inline constexpr const char* desktopControlSources[] = {"Off", "R2 / RT", "L2 / LT", "Cross / A", "Circle / B",
    "Square / X", "Triangle / Y", "L3", "R3", "L1 / LB", "R1 / RB", "D-pad up", "D-pad down", "D-pad left", "D-pad right"};
inline ControlBindings DesktopBindings() {
    ControlBindings bindings;
    bindings.source = {1,2,4,6,10,9,8,7,0,0};
    return bindings;
}
// A steering action held digitally overrides the analog stick: the original pad reads the D-pad / left / right bits
// only when its steering analog flag is clear (PadOfFrame).
inline void ApplySteeringActions(LogicalPad& logical, uint32_t& held, uint16_t left, uint16_t right) {
    if (left <= 30 && right <= 30) return;
    held = (held & ~(kPadLeft | kPadRight)) | (left > 30 ? kPadLeft : 0u) | (right > 30 ? kPadRight : 0u);
    logical.buttons = (logical.buttons & ~(kPadLeft | kPadRight)) | (held & (kPadLeft | kPadRight));
    logical.analog &= ~1u;
}
// The key table can leave the D-pad out (analogue steering) or keep the previous D-pad direction in its tracker (digital
// or D-pad steering). A held D-pad overrides either, as the custom bindings' steer actions do.
inline void ApplyDpadSteering(LogicalPad& logical, const input::Ps1PadFrame& raw) {
    if (raw.type != input::kTypeAnalog && raw.type != input::kTypeAnalogJoystick && raw.type != input::kTypeDigital) return;
    const bool left = (raw.buttons & input::ps1::kLeft) != 0, right = (raw.buttons & input::ps1::kRight) != 0;
    if (!left && !right) return;
    logical.buttons = (logical.buttons & ~(kPadLeft | kPadRight)) | (left ? kPadLeft : 0u) | (right ? kPadRight : 0u);
    PreferDigitalSteering(logical);
}
inline uint16_t ControlValue(const input::Ps1PadFrame& pad, int source) {
    constexpr uint16_t buttons[] = {0,0,0,input::ps1::kCross,input::ps1::kTriangle,input::ps1::kSquare,input::ps1::kR1,input::ps1::kSelect,input::ps1::kCircle};
    if (source == 1) return pad.pressureR2;
    if (source == 2) return pad.pressureL2;
    return source > 2 && source < int(std::size(buttons)) && (pad.buttons & buttons[source]) ? 255 : 0;
}
inline void ApplyControlBindings(LogicalPad& logical, uint32_t& held, const input::Ps1PadFrame& raw, const ControlBindings& bindings) {
    held &= ~0x3fcu;
    logical.buttons &= ~0x3fcu;
    logical.analog |= 4|8;
    logical.throttle = ControlValue(raw, bindings.source[0]);
    logical.brake = ControlValue(raw, bindings.source[1]);
    for (int i=0;i<kDrivingActions;++i) if (ControlValue(raw,bindings.source[i]) > 30) held |= 1u << (i+2);
    logical.buttons |= held & 0x3fcu;
    ApplySteeringActions(logical, held, ControlValue(raw, bindings.source[8]), ControlValue(raw, bindings.source[9]));
}
inline uint16_t DesktopControlValue(const input::Ps1PadFrame& raw, int source) {
    constexpr uint16_t buttons[] = {0,input::ps1::kR2,input::ps1::kL2,input::ps1::kCross,input::ps1::kCircle,
        input::ps1::kSquare,input::ps1::kTriangle,input::ps1::kL3,input::ps1::kR3,input::ps1::kL1,input::ps1::kR1,
        input::ps1::kUp,input::ps1::kDown,input::ps1::kLeft,input::ps1::kRight};
    if (raw.pressure && source == 1) return raw.pressureR2;
    if (raw.pressure && source == 2) return raw.pressureL2;
    return source > 0 && source < int(std::size(buttons)) && (raw.buttons & buttons[source]) ? 255 : 0;
}
inline void ApplyDesktopControlBindings(LogicalPad& logical, uint32_t& held, const input::Ps1PadFrame& raw, const ControlBindings& bindings) {
    auto value = [&](int source) { return DesktopControlValue(raw, source); };
    held &= ~(0x3fcu | kPadLeft | kPadRight);
    logical.buttons &= ~(0x3fcu | kPadLeft | kPadRight);
    logical.analog |= 1|4|8;
    logical.steerAxis = raw.analog[bindings.steeringStick ? 0 : 2];
    logical.throttle = value(bindings.source[0]);
    logical.brake = value(bindings.source[1]);
    for (int i=0;i<kDrivingActions;++i) if (value(bindings.source[i]) > 30) held |= 1u << (i+2);
    logical.buttons |= held & 0x3fcu;
    ApplySteeringActions(logical, held, value(bindings.source[8]), value(bindings.source[9]));
}
inline void ApplyRightStickPedals(LogicalPad& pad, const input::Ps1PadFrame& raw) {
    if (raw.type != input::kTypeAnalog && raw.type != input::kTypeAnalogJoystick) return;
    constexpr int deadzone = 12;
    const int y = int(raw.analog[1]) - 128;
    const uint16_t gas = uint16_t(std::max(0, -y - deadzone) * 255 / (128 - deadzone));
    const uint16_t brake = uint16_t(std::max(0, y - deadzone) * 255 / (127 - deadzone));
    const auto merge = [&](uint16_t value, unsigned flag, uint32_t button, uint16_t& axis) {
        if (!value) return;
        const uint16_t previous = (pad.analog & flag) ? axis : (pad.buttons & button) ? 255 : 0;
        axis = std::max(previous, value);
        pad.analog |= flag;
        pad.buttons |= button;
    };
    merge(gas, 4, kPadThrottle, pad.throttle);
    merge(brake, 8, kPadBrake, pad.brake);
}
// Stop before selecting reverse; throttle brakes a reversing car before selecting forward.
// State survives pedal release, but is reset by leaving driving or selecting manual transmission.
class BrakeReverse {
public:
    void Reset() { reverse_ = false; }
    void Apply(LogicalPad& pad, float speed, bool automatic) {
        if (!automatic) { Reset(); return; }
        if (pad.buttons & kPadReverse) { reverse_ = true; return; }
        // Keyboard/replay buttons are digital; stale axis values are ignored
        // whenever their analog flag is clear.
        const uint16_t throttle = (pad.analog & 4) ? pad.throttle : ((pad.buttons & kPadThrottle) ? 255 : 0);
        const uint16_t braking = (pad.analog & 8) ? pad.brake : ((pad.buttons & kPadBrake) ? 255 : 0);
        const bool gas = throttle > 30, brake = braking > 30;
        if (!reverse_ && brake && !gas && std::abs(speed) < .30f) reverse_ = true;
        if (reverse_ && gas && speed > -.30f) reverse_ = false;
        if (!reverse_) return;
        pad.analog |= 4|8;
        pad.buttons &= ~(kPadThrottle|kPadBrake|kPadReverse);
        if (gas) { pad.brake = throttle; pad.throttle = 0; pad.buttons |= kPadBrake; }
        else {
            pad.throttle = 0; pad.brake = 0;
            if (brake) pad.buttons |= kPadReverse;
        }
    }
private:
    bool reverse_ = false;
};
}
