// Exercise the actual Windows adapter with a deterministic XInput transport.
#include "../src/platform/input/input_system_win32.cpp"
#include <stdexcept>

namespace {
bool connected = true;
XINPUT_STATE state{};
XINPUT_VIBRATION motors{};
DWORD WINAPI ReadPad(DWORD, XINPUT_STATE* out) {
    if (!connected) return ERROR_DEVICE_NOT_CONNECTED;
    *out = state;
    return ERROR_SUCCESS;
}
DWORD WINAPI WriteMotors(DWORD, XINPUT_VIBRATION* out) { motors = *out; return ERROR_SUCCESS; }
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main() { try {
    using namespace gt2::input;
    XInput().getState = ReadPad;
    XInput().setState = WriteMotors;
    XInputDevice pad(0);
    Ps1PadFrame frame;
    state.Gamepad.wButtons = XINPUT_GAMEPAD_START;
    state.Gamepad.bLeftTrigger = 64;
    state.Gamepad.bRightTrigger = 192;
    Require(pad.Poll(0, frame) && (frame.buttons & ps1::kStart) && frame.pressureR2 == 192, "initial Xbox layout");
    for (int cycle = 0; cycle < 2; ++cycle) {
        connected = false;
        for (int i = 0; i < 119; ++i) {
            Require(pad.Poll(i, frame), "short wireless outage removed slot");
            Require(frame.type == kTypeAnalog && frame.buttons == 0 && frame.pressureL2 == 0 && frame.pressureR2 == 0,
                    "outage left a button or trigger held");
            Require(frame.analog == std::array<uint8_t,4>{128,128,128,128}, "outage left steering active");
        }
        connected = true;
        Require(pad.Poll(120, frame) && frame.buttons == (ps1::kStart | ps1::kL2 | ps1::kR2) &&
                frame.pressureL2 == 64 && frame.pressureR2 == 192, "reconnect changed layout or trigger axes");
        pad.SetMotors(1, 128, 100);
        Require(motors.wRightMotorSpeed == 65535 && motors.wLeftMotorSpeed == 32896, "reconnect lost vibration");
    }
    connected = false;
    for (int i = 0; i < 119; ++i) Require(pad.Poll(i, frame), "long outage dropped too early");
    Require(!pad.Poll(120, frame), "permanent disconnect never releases slot");
    Require(IsXInputPad(0x045e, 0x02fd, nullptr, true), "Xbox duplicate not filtered");
    Require(!IsXInputPad(0x045e, 0x02fd, nullptr, false), "DirectInput-only Bluetooth pad removed");
    Require(IsXInputPad(0x1234, 1, L"HID#IG_00", true), "third-party XInput marker ignored");
    Require(!IsXInputPad(0x054c, 0x0ce6, nullptr, true), "Sony DirectInput pad removed");
    std::puts("PASS: wireless outages release controls and preserve Xbox layout, triggers and motors");
    return 0;
} catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; } }
