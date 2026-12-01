#include "game/race/display_frame.h"
#include "game/race/display_instruments.h"
#include "game/race/display_options.h"
#include "game/race/display_reset.h"
#include "game/race/display_start.h"
#include "game/race/display_timing.h"
#include "game/race/display_update.h"
#include "game/race/license_display.h"
#include "game/race/car_audio_spatial.h"
#include "game/race/session_bindings.h"
#include "game/race/session_events.h"
#include "game/physics/drivetrain.h"
#include "game/physics/drivetrain_split.h"
#include "ee/fpu.h"
#include <algorithm>
#include <stdexcept>
namespace gt4::game::race {
void SyncRaceDisplayStatus(const GuestRam &ram, uint32_t race, const std::function<void()> &buttons) {
    const auto target = [&](uint32_t display, uint32_t slot, uint32_t expected) {
        const uint32_t at = ram.U32(display) + slot;
        if (ram.U32(at + 4) != expected)
            throw std::logic_error("Unbound race display status virtual");
        return display + static_cast<uint32_t>(ram.S16(at));
    };
    if (const uint32_t display = ram.U32(race + 0xe420)) {
        const uint32_t pit = ram.U32(race + 0xe40c), penalty = ram.U32(race + 0xe414);
        const uint32_t text = pit && ram.U32(pit + 0xdc)       ? ram.U32(ram.U32(0x621870) + 0x17c)
                              : penalty && ram.U8(penalty + 8) ? ram.U32(ram.U32(0x621870) + 0x180)
                                                               : 0;
        const uint32_t message = target(display, 0xb0, 0x3a2248);
        if (ram.U32(message + 0x4c) != text) {
            ram.W32(message + 0x4c, text);
            ram.W8(message + 0x44, 1);
        }
        const uint32_t getter = ram.U32(race + 100) + 0x420;
        if (ram.U32(getter + 4) != 0x33c450)
            throw std::logic_error("Unbound race music description getter");
        const uint32_t music = race + static_cast<uint32_t>(ram.S16(getter)) + 0xcfa0;
        const uint32_t notice = target(display, 0xc0, 0x3a22a0), track = ram.U32(music + 8);
        if (ram.U32(notice + 0x20) >= 2 && track != ram.U32(notice + 0x50)) {
            DisplayEnvelopeSchedule(ram, notice + 0x1194, 0, 0x41300000, 0x3f000000, 0x40400000);
            const auto active = [&](uint32_t panel) { return ram.U8(panel) && !ee::FpuLe(ram.U32(panel + 0x54), 0); };
            if (ee::FpuLe(0x3f800000, ram.U32(notice + 0xbc)) && !active(notice + 0x23dc) && !active(notice + 0x291c)) {
                ram.W32(notice + 0x50, track);
                ram.W32(notice + 0x3f04, track);
                ram.W32(notice + 0x3f08, ram.U32(music + 12));
                DisplayEnvelopeSchedule(ram, notice + 0x3f14, 0x3f000000, 0x41200000, ram.U32(notice + 0x3f0c),
                                        ram.U32(notice + 0x3f10));
            }
        }
    }
    if (buttons)
        buttons();
    if (const uint32_t display = ram.U32(race + 0xe420))
        ram.W8(target(display, 0x90, 0x5f7850) + 0x3c, static_cast<uint8_t>(ram.U32(0x621320) ^ 1));
}
namespace {
uint32_t DisplayTarget(const GuestRam &ram, uint32_t display, uint32_t slot, uint32_t expected) {
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + slot + 4) != expected)
        throw std::logic_error("Unbound full-frame display virtual");
    return display + static_cast<uint32_t>(ram.S16(vt + slot));
}
void ResetTransient(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext) {
    const uint32_t target = DisplayTarget(ram, display, 0x1b0, 0x39cd70);
    ClearDisplayQueue(ram, target + 0x17bc, 0, ext);
    ResetDisplayIcon(ram, target + 0x2d14);
}
uint32_t CameraTooltip(const GuestRam &ram, uint32_t renderer) {
    return !ram.U32(renderer + 0x40) && !ram.U32(renderer + 0x48) ? ram.U32(renderer + 0xa0) : 0;
}
void UpdateInstrumentValues(const GuestRam &ram, uint32_t display, uint32_t car, uint32_t dt,
                            DisplayMessageExternals &ext) {
    uint32_t panel = ram.U32(display + 0x14);
    if (!panel)
        return;
    const uint32_t vt = ram.U32(panel + 0x14), target = panel + static_cast<uint32_t>(ram.S16(vt + 0x50));
    if (!StepDisplayInstrument(ram, ram.U32(vt + 0x54), target, dt))
        throw std::logic_error("Unbound full-frame instrument step");
    const auto call = [&](uint32_t slot, uint32_t a1, uint32_t f12 = 0, uint32_t a2 = 0, uint32_t a3 = 0,
                          uint32_t a4 = 0) {
        const uint32_t p = ram.U32(display + 0x14), v = ram.U32(p + 0x14);
        if (!SetDisplayInstrumentProperty(ram, ram.U32(v + slot + 4), p + static_cast<uint32_t>(ram.S16(v + slot)), a1,
                                          a2, a3, a4, f12, 0, ext))
            throw std::logic_error("Unbound full-frame instrument property");
    };
    const uint32_t physics = ram.U32(car + 0x10), units = ram.U32(0x6244d8);
    call(0x78, 0, ee::FpuCvtSW(ee::FpuCvtWS(ram.U32(car + 0x738))));
    uint32_t speed = ram.U32(car + 0x6c8);
    if (units < 2) {
        speed = ee::FpuMul(speed, 0x40666666, nullptr);
        if (units == 1)
            speed = ee::FpuMul(speed, 0x3f1f136a, nullptr);
    }
    call(0x68, 0, speed);
    call(0x90, 0, ram.U32(car + 0x60c));
    call(0x98, ram.U8(car + 0x624));
    call(0xc0, ram.U8(car + 0x54));
    call(0xa0, ram.U8(car + 0x626) == 1);
    call(0xb0, static_cast<int32_t>(ram.U16(physics + 0x262)) < ram.S16(car + 0x5fe) || ram.U8(car + 0x625));
    call(0xc8, ram.U8(car + 0x55) != 0);
    call(0xd8, 0, ee::FpuMul(ee::FpuNeg(ram.U32(car + 0x664)), 0x3dd0fac7, nullptr));
    panel = ram.U32(display + 0x14);
    ram.W32(panel + 0x24, ram.U32(car + 0x58c));
    ram.W32(panel + 0x28, ram.U32(car + 0x590));
    const uint32_t distance =
        std::min(static_cast<uint32_t>(ram.S32(car + 0x6dc) / (units == 1 ? 160 : 100)), 999999999u);
    call(0xe0, std::min(distance / 10, 999999u));
    const uint32_t first = ram.U8(car + 0x6fc), second = ram.U8(car + 0x6fd);
    ram.W8(panel + 0x1f, static_cast<uint8_t>(ram.U32(0x6a0690 + first * 4)));
    ram.W8(panel + 0x1e, static_cast<uint8_t>(ram.U32(0x6a0690 + std::max(first, second) * 4)));
    ram.Note(0x620320, 36);
    ram.Note(0x620da4, 1);
    PhysLoadByteConstants(ram.Ptr(0x620320), ram.Ptr(0x620cd8));
    const bool worn = ee::FpuLe(ram.U32(0x620340), ram.U32(car + 0x6e4));
    ram.W8(panel + 0x20, static_cast<uint8_t>(ram.U32(0x6a06a0 + (worn ? 4 : 0))));
    const bool fuel = ee::FpuLt(0, ram.U32(car + 0x5d0));
    ram.W8(panel + 0x21, fuel && ee::FpuLe(ram.U32(car + 0x5d4), 0) ? 3 : 0);
    ram.W8(panel + 0x22,
           static_cast<uint8_t>(ram.U32(0x6a06a0 + (ee::FpuLt(0x3e800000, ram.U32(car + 0x594)) ? 4 : 0))));
    const uint32_t state = ram.U8(car + 0x56a);
    if (ram.U8(car + 0x545) || (state != 0 && state != 1 && state != 4)) {
        ram.W8(panel + 0x19, 0);
        call(0xe8, 0);
        ram.W8(panel + 0x1b, 0);
        ram.W8(panel + 0x1c, 0);
    } else {
        ram.W8(panel + 0x19, 1);
        const uint32_t conductor = ram.U32(display + 0x10);
        const bool tyres = ram.U8(conductor + 0x6c) || ram.U8(conductor + 0x6d);
        call(0xe8, tyres);
        if (tyres) {
            const uint32_t layout = ram.U8(0x620478 + ram.U8(physics + 0x30) * 84);
            if (layout < 4)
                for (uint32_t i = 0; i < 4; ++i) {
                    const uint32_t wheel = layout == 0   ? i
                                           : layout == 1 ? i / 2
                                           : layout == 2 ? (i < 2 ? 0 : i - 1)
                                                         : std::min(i, 2u);
                    const int32_t value = ram.S8(car + 0x215 + wheel * 0xec);
                    uint32_t r = 0, g = 0, b = 0;
                    if (value >= 64) {
                        r = 252;
                        g = static_cast<uint8_t>((127 - value) * 2);
                    } else if (value >= 32) {
                        r = 252;
                        g = static_cast<uint8_t>((95 - value) * 4);
                    } else if (value >= 0) {
                        r = static_cast<uint8_t>(value * 8);
                        g = 252;
                    } else if (value >= -63) {
                        g = static_cast<uint8_t>(value * 4 - 4);
                        b = static_cast<uint8_t>(-value * 4);
                    }
                    call(0xf0, i, 0, r, g, b);
                }
        }
        ram.W8(panel + 0x1b, fuel ? 1 : 0);
        if (fuel) {
            call(0xf8, 0, ram.U32(car + 0x5d4));
            call(0x100, 0, ram.U32(car + 0x5d0));
        }
        const uint32_t capacity = ram.U32(physics + 0x10d8);
        ram.W8(panel + 0x1c, ee::FpuLt(0, capacity) ? 1 : 0);
        if (ee::FpuLt(0, capacity)) {
            call(0x110, 0, capacity);
            call(0x108, 0, ram.U32(car + 0x5e4));
        }
    }
    const uint32_t economy =
        ram.U8(ram.U32(car + 4) + 0xf85d)
            ? static_cast<uint32_t>(PhysFuelEconomy(ram.Ptr(0x6244d8), ram.U32(car + 0x5cc), ram.U32(car + 0x5c8)))
            : ram.U16(car + 0x5c2);
    call(0x118, 0, ee::FpuMul(ee::FpuCvtSW(economy), 0x3dcccccc, nullptr));
    call(0x120, 0, PhysFuelUnits(ram.Ptr(0x6244d8), ram.U32(car + 0x5c4)));
}
} // namespace
void SyncRaceDisplayCamera(const GuestRam &ram, uint32_t race) {
    const uint32_t display = ram.U32(race + 0xe420);
    if (!display)
        return;
    const uint32_t rv = ram.U32(race + 0x64);
    if (ram.U32(rv + 0xd4) != 0x387e38)
        throw std::logic_error("Unknown HUD camera manager");
    const uint32_t manager = race + static_cast<uint32_t>(ram.S16(rv + 0xd0)) + 128;
    if (ram.U32(manager) != 0x67a078)
        throw std::logic_error("Unknown HUD camera manager class");
    const uint32_t view = ram.U32(manager + 0x9bc), camera = ram.U32(manager + view * 412 + 0x13c);
    SetDisplayPlayerIndex(ram, DisplayTarget(ram, display, 0x58, 0x39cdf0), ram.S16(manager + view * 412 + 28));
    int32_t type = -1;
    if (camera) {
        const uint32_t vt = ram.U32(camera), target = camera + static_cast<uint32_t>(ram.S16(vt + 0xb8));
        switch (ram.U32(vt + 0xbc)) {
        case 0x379330:
        case 0x37c9b0:
            type = -1;
            break;
        case 0x37bb20:
            type = ram.S32(target + 0x180);
            break;
        case 0x37cdd0:
        case 0x37e358:
        case 0x382c38:
        case 0x383c50:
        case 0x400e78:
            type = 1;
            break;
        case 0x3833d8:
            type = 0;
            break;
        default:
            throw std::logic_error("Unknown HUD camera type getter");
        }
    }
    SetDisplayCameraType(ram, DisplayTarget(ram, display, 0x60, 0x39ce60), type);
    SetDisplayCameraSuppressed(ram, DisplayTarget(ram, display, 0x70, 0x39cf60),
                               RaceAudioCameraAttenuation(ram, manager, 0));
    SelectDisplayMask(ram, DisplayTarget(ram, display, 0x78, 0x3a2008), ram.U32(manager + 0x148 + view * 412) == 0);
}
void StepRaceDisplay(const GuestRam &ram, uint32_t display, uint32_t dt, uint32_t sp, DisplayNoticeExternals &ext) {
    const uint32_t frame = sp - 144;
    const bool license = ram.U32(display) == kLicenseDisplayVtable;
    if (!ram.U8(display + 0x3e)) {
        ResetRaceDisplay(ram, DisplayTarget(ram, display, 0x48, license ? 0x3bd150 : 0x39b3e8), ext);
        if (license) ResetLicenseDisplayMembers(ram, display, ext);
    }
    else if (ram.U8(display + 0x3f))
        RefreshDisplayPlayer(ram, display, frame, ext);
    RefreshDisplayChanges(ram, display, frame, ext);
    if (!ram.U8(display + 0x40)) {
        ram.W8(display + 0x40, 1);
        StartRaceDisplay(ram, display, frame, ext);
    }
    uint32_t renderer = ram.U32(display + 0xc);
    if (renderer) {
        ram.W32(renderer + 0x84, ram.U32(display + 0xbc));
        const uint32_t state = ram.U32(renderer + 0x28);
        if (ram.U32(renderer + 0x30) && (state == 0 || state == 2)) {
            SetDisplayActive(ram, display, state == 2, 0x3e800000);
            ResetTransient(ram, display, ext);
            renderer = ram.U32(display + 0xc);
        }
        ram.W32(display + 0x2dac, ram.U32(renderer + 0x28) == 1 ? 0x3f800000 : ram.U32(renderer + 0x84));
    }
    if (ram.U8(display + 0x44)) {
        ram.W8(display + 0x44, 0);
        ClearDisplayQueue(ram, display + 0x2f2c, 0x3dcccccc, ext);
        ShowDisplayPanel(ram, display + 0x2ddc, ram.U32(display + 0x4c), 0, 0, ext);
        if (!ram.U32(display + 0x4c) && renderer)
            ShowDisplayPanel(ram, display + 0x2ddc, CameraTooltip(ram, renderer), 0, 0, ext);
    } else if (!ram.U32(display + 0x4c) && renderer && ram.U8(renderer + 0xa9)) {
        ram.W8(renderer + 0xa9, 0);
        ClearDisplayQueue(ram, display + 0x2f2c, 0x3dcccccc, ext);
        ShowDisplayPanel(ram, display + 0x2ddc, CameraTooltip(ram, renderer), 0, 0, ext);
    }
    const uint32_t org = ram.U32(display + 4), queue = org + kEventListOffset;
    const int32_t selected = ram.U8(display + 0x2e);
    ProcessDisplayLapTimeEvents(ram, display, org, selected, frame, ext);
    ram.W32(display + 0x1584, ram.U32(org + 0x968));
    ProcessDisplayCheckpointEvents(ram, display, org, selected, frame, ext);
    if (ram.U32(display + 0x20) < 2) {
        const uint8_t flags = static_cast<uint8_t>((ram.U8(display + 0x47) << 1) | (ram.U8(org + 0x916) ? 1 : 0));
        ram.W8(display + 0x47, flags);
        if (flags == 1)
            ShowDisplayFlagNotice(ram, display, ext);
    }
    ProcessDisplayLapGapEvents(ram, display, org, selected, frame, ext);
    ProcessDisplayTimeGapEvents(ram, display, org, selected, frame, ext);
    ProcessDisplaySpeedEvents(ram, display, org, selected, frame, ext);
    ProcessDisplayInformationEvents(ram, display, org, frame, ext);
    ProcessDisplayMessageEvents(ram, display, org, frame, ext);
    DispatchDisplayEventsNative(ram, display, frame, ext);
    const uint32_t count = ram.U8(org + 0x906);
    for (uint32_t i = 0; i < count; ++i)
        if (FindEventAt(ram, queue, 10, frame, static_cast<int32_t>(i))) {
            (void)DisplayTarget(ram, display, 0x128, license ? 0x3bd438 : 0x3a02c8);
            if (license) {
                DisplayEnvelopeFall(ram, display + 0xbc, 0x3e800000);
                for (uint32_t e = 0; e < 5; ++e) DisplayEnvelopeFall(ram, display + 0x423c + e * 0x1c, 0x3e800000);
            }
        }
    if (FindEventAt(ram, queue, 9, 0, 0))
        DisplayEnvelopeSchedule(ram, DisplayTarget(ram, display, 0x130, 0x3a02d0) + 0xbc, 0, 0x40800000, 0, 0x3e800000);
    if (ram.U8(display + 0x33) != ram.U32(ram.U32(0x622f4c) + 0x39df4))
        ResetDisplayViewFlags(ram, display);
    const uint32_t info = ram.U32(ram.U32(ram.U32(org + 0x60) + 8) + static_cast<uint32_t>(ram.S8(display + 0x2e)) * 4),
                   car = ram.U32(info + 0x18);
    if (!ram.U32(org + 0xc4) || static_cast<int32_t>(ee::FpuCvtWS(ram.U32(org + 0xc8))) > 59) {
        (void)DisplayTarget(ram, display, 0xd8, license ? 0x3bd638 : 0x39d6d8);
        const uint32_t conductor = ram.U32(display + 0x10);
        const int32_t hold = ram.S16(conductor + 0x1003e);
        const int32_t holdSeconds = hold && ram.U8(conductor + 0xf85c) ? ram.U8(conductor + 0xf85c) - hold / 60 : -1;
        if (license && holdSeconds > 0) {
            const uint32_t text = frame - 0xa0, source = ram.U32(ram.U32(0x621870) + 0x128);
            for (uint32_t k = 0;; ++k) { const uint8_t ch = ram.U8(source + k); ram.W8(text + k, ch); if (!ch) break; }
            ram.W32(display + 0x22ac, 0x80c8c8c8);
            SetDisplayBlinkRepeat(ram, display + 0x22c0, 0xffffffff, 1);
            SetDisplayBlinkPeriod(ram, display + 0x22c0, 0x3f800000, 0x3f800000);
            ShowDisplayPanel(ram, display + 0x228c, text, 0x3e4ccccc, 0, ext);
        } else UpdateDisplayPenaltyNotice(ram, display, car, frame, ext);
    }
    StepDisplayPanel(ram, display + 0x228c, dt);
    ram.W32(display + 0x2298, ram.U32(display + 0xbc));
    if (license) {
        (void)DisplayTarget(ram, display, 0xd0, 0x3bd4f0);
        const bool visible = ram.U8(display + 0x1398) && ram.U32(display + 0x437c);
        const uint32_t entry0 = ram.U32(ram.U32(ram.U32(org + 0x60) + 8));
        const int32_t rank = ram.S8(ram.U32(entry0 + 0x18) + 0x5b3);
        if (!ram.U32(display + 0x13b0)) ram.W32(display + 0x13b8, ee::FpuCvtSW(static_cast<uint32_t>(rank)));
        ram.W32(display + 0x13b0, static_cast<uint32_t>(rank));
        ram.W8(display + 0x1398, visible);
        DisplayEnvelopeStep(ram, display + 0x13bc, dt);
        ram.W8(display + 0x1668, visible);
    } else UpdateDisplayRank(ram, DisplayTarget(ram, display, 0xd0, 0x39ee10), org, dt);
    const uint32_t conductorVt = ram.U32(ram.U32(car + 4) + 0x10140), lapGetter = ram.U32(conductorVt + 0x12c);
    if (lapGetter != 0x3577f0 && lapGetter != 0x3f56f8 && lapGetter != 0x3f60d0)
        throw std::logic_error("Unbound display lap getter");
    const int32_t rawLap = ram.S16(car + 0x5b0), lap = rawLap < 1 ? 1 : rawLap - (ram.U8(car + 0x5b6) ? 1 : 0);
    SetDisplayCountCurrent(ram, display + 0x1300, static_cast<uint32_t>(lap));
    UpdateDisplayTimes(ram, display, info);
    DisplayEnvelopeStep(ram, display + 0xbc, dt);
    UpdateInstrumentValues(ram, display, car, dt, ext);
    const uint32_t speed = ram.U32(car + 0x6c8), maximum = ram.U32(display + 0x17b8);
    if (ee::FpuEq(maximum, ram.U32(0x6a3620)) || !ee::FpuLe(speed, maximum))
        ram.W32(display + 0x17b8, ee::FpuLt(0x4479f999, speed) ? 0x4479f999 : speed);
    ram.W32(display + 0x1740, ram.U32(org + 0x920));
    ram.W32(display + 0x17b0, ram.U32(display + 0x17b8));
    const bool fuelNotice = (ram.U16(car + 0x5bc) & 0x100) && static_cast<uint32_t>(ram.U16(car + 0x5be) - 90) <= 555;
    ram.W8(display + 0x2d78, fuelNotice ? 1 : 0);
    if (fuelNotice) {
        ram.W32(display + 0x2d98, ram.U32(car + 0x5d4));
        ram.W32(display + 0x2d9c, ram.U32(car + 0x5d0));
    }
    ram.W8(display + 0x48, ram.U8(car + 0x569));
    const uint32_t steering = ram.U32(car + 0x560);
    if (!ee::FpuEq(steering, 0))
        ram.W8(display + 0x46, 1);
    ram.W32(display + 0x1100, ee::FpuMul(steering, 0xc2b40000, nullptr));
    ram.W32(display + 0x10f0, ram.U32(display + 0xbc));
    if (ram.U8(ram.U32(car + 0x10) + 0x246) == 3) {
        ram.W8(display + 0x3b70, 1);
        const uint32_t flow = ram.U8(car + 0x790);
        ram.W8(frame + 16, static_cast<uint8_t>(flow & 1));
        ram.W8(frame + 17, static_cast<uint8_t>((flow >> 1) & 3));
        ram.W8(frame + 18, static_cast<uint8_t>((flow >> 3) & 1));
        ram.W8(frame + 19, static_cast<uint8_t>((flow >> 4) & 3));
        constexpr uint32_t methods[] = {0x3aa850, 0x3aa8d0, 0x3aa9b8, 0x3aaa38};
        for (uint32_t i = 0; i < 4; ++i)
            SetDisplayInstrumentProperty(ram, methods[i], display + 0x3b4c, ram.U8(frame + 16 + i), 0, 0, 0, 0, 0, ext);
        const uint32_t charge =
            ee::FpuCvtWS(ee::FpuAdd(ee::FpuMul(ram.U32(car + 0x78c), 0x41000000, nullptr), 0x3f000000, nullptr));
        ram.W32(display + 0x3b6c, ee::FpuMul(ee::FpuCvtSW(charge), 0x3e000000, nullptr));
    }
    StepDisplayPanel(ram, display + 0x23dc, dt);
    StepDisplayPanel(ram, display + 0x291c, dt);
    StepDisplayMinimap(ram, display + 0x1108, dt);
    if (ee::FpuLt(0, dt)) {
        StepDisplayIcon(ram, display + 0x2d14, dt);
        StepDisplayCountdown(ram, display + 0x1170);
        StepDisplayQueue(ram, display + 0x17bc, dt);
        for (uint32_t off : {0x252cu, 0x267cu, 0x27ccu, 0x2a6cu, 0x2bbcu, 0x11b0u})
            StepDisplayPanel(ram, display + off, dt);
    }
    StepDisplayTooltip(ram, display + 0x2da0, dt);
    StepDisplayMusic(ram, display + 0x3eec, dt);
    if (ram.U32(display + 0x20) > 1)
        UpdateDisplayReplayState(ram, display, ext);
    ram.W8(display + 0x30, static_cast<uint8_t>(FindDisplayCarType(ram, display, 1)));
    if (license) StepLicenseDisplayMembers(ram, display, dt);
}
} // namespace gt4::game::race
