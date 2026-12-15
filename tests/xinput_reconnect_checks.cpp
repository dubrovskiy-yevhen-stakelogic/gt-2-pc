// Exercise the actual Windows adapter with a deterministic XInput transport.
#include "../src/platform/input/input_system_win32.cpp"
#include <stdexcept>

namespace {
struct TestPad final : gt2::input::Device {
    bool present = true;
    uint16_t buttons = 0;
    bool Poll(int, gt2::input::Ps1PadFrame& out) override {
        out = {};
        out.type = gt2::input::kTypeAnalog;
        out.buttons = buttons;
        return present;
    }
    void SetMotors(uint8_t, uint8_t, int) override {}
    bool HasMotors() const override { return false; }
    std::string Name() const override { return "DualSense Wireless Controller"; }
};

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
    InputSystem input;
    auto add = [&]() {
        auto device = std::make_unique<TestPad>();
        auto* result = device.get();
        input.AddDevice(std::move(device));
        return result;
    };
    auto* first = add();
    auto* second = add();
    input.Poll(0, true);
    first->buttons = ps1::kCross;
    input.Poll(1, true);
    {
        InputSystem::BattlePorts battle(input);
        first->buttons = 0;
        second->buttons = ps1::kSquare;
        input.Poll(2, true);
        Require(!input.Port1().buttons && input.Port2().buttons == ps1::kSquare, "P2 took over P1");
        first->buttons = ps1::kCross;
        input.Poll(3, true);
        Require(input.Port1().buttons == ps1::kCross && input.Port2().buttons == ps1::kSquare, "simultaneous controls");
        first->present = false;
        input.Poll(4, true);
        Require(input.Port1().type == kTypeNone && input.Port2().buttons == ps1::kSquare, "P1 disconnect moved P2");
        auto* replacement = add();
        input.Poll(5, true);
        replacement->buttons = ps1::kStart;
        input.Poll(6, true);
        Require(input.Port1().buttons == ps1::kStart && input.Port2().buttons == ps1::kSquare, "replacement port");
        replacement->buttons = 0;
    }
    input.Poll(7, true);
    Require(input.Port1().buttons == ps1::kSquare, "single-player auto selection remained locked");
    std::puts("PASS: independent Battle ports and single-player device selection");
    std::puts("PASS: wireless outages release controls and preserve Xbox layout, triggers and motors");
    return 0;
} catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; } }
