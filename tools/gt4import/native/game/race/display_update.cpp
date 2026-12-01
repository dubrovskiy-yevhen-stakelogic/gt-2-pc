#include "game/race/display_update.h"
#include "game/race/display_options.h"
#include "game/race/display_layout.h"
#include "game/race/display_instruments.h"
#include "game/race/session_events.h"
#include "game/race/display_timing.h"
#include "game/race/replay_transition.h"
#include "ee/fpu.h"
#include <algorithm>
#include <stdexcept>
namespace gt4::game::race {
namespace {
void NoticeTimer(const GuestRam &ram, uint32_t display, bool lapTimers) {
    const uint32_t vt = ram.U32(display), slot = lapTimers ? 0x188 : 0x190;
    if (ram.U32(vt + slot + 4) != (lapTimers ? 0x3a0d78u : 0x3a0d10u))
        throw std::logic_error("Unbound display notice timer virtual");
    const uint32_t target = display + static_cast<uint32_t>(ram.S16(vt + slot));
    if (lapTimers)
        StartDisplayLapTimers(ram, target, 0x41000000);
    else
        StartDisplayTimer(ram, target, 0x40366666);
}
void InitDiff(const GuestRam &ram, uint32_t event, uint32_t vt, uint32_t entry) {
    ram.W32(event, entry);
    ram.W32(event + 4, vt);
    ram.W32(event + 8, 0);
    ram.W32(event + 12, 0);
}
uint32_t GeneralTime(const GuestRam &ram, uint32_t event) {
    const uint32_t value = ram.U32(event + 8);
    return value > 0x3fffffe ? 359999999 : value;
}
void AddLapTime(const GuestRam &ram, uint32_t object, uint32_t time) {
    int32_t count = ram.S32(object + 0x1c);
    if (count > 7) {
        for (uint32_t i = 0; i < 7; ++i)
            ram.W32(object + 0x24 + i * 4, ram.U32(object + 0x28 + i * 4));
        --count;
        ram.W32(object + 0x1c, static_cast<uint32_t>(count));
    }
    ram.W32(object + 0x24 + static_cast<uint32_t>(count) * 4, time);
    ram.W32(object + 0x1c, ram.U32(object + 0x1c) + 1);
    ram.W32(object + 0x18, ram.U32(object + 0x18) + 1);
}
bool GapIcon(const GuestRam &ram, uint32_t display, int32_t other, int32_t xOffset) {
    const uint32_t labels = ram.U32(display + 8), list = ram.U32(ram.U32(display + 4) + 0x60);
    const bool valid = labels && other >= 0 && other < ram.S32(list);
    uint32_t indent = 0;
    if (valid) {
        const uint32_t entry = ram.U32(ram.U32(list + 8) + static_cast<uint32_t>(other) * 4);
        // 00366678 returns 3 only when the entry's +545 byte is zero; other branches are read-only.
        if (!ram.U8(ram.U32(entry + 0x18) + 0x545)) {
            const uint32_t icon = display + 0x2d14;
            ram.W32(icon + 0x18, labels + static_cast<uint32_t>(other) * 8);
            indent = 32;
            ram.W16(icon + 4, static_cast<uint16_t>(ram.S16(display + 0x17c0) + xOffset));
            ram.W16(icon + 6, static_cast<uint16_t>(ram.S16(display + 0x17c2) + 22));
            ram.W32(icon + 0x24, 0);
            SetDisplayBlinkPeriod(ram, icon + 0x44, 0x3f000000, 0x3f000000);
            SetDisplayBlinkRates(ram, icon + 0x44, 0x3d4ccccc, 0x3d4ccccc);
            ram.W32(icon + 0x20, 0x3e199999);
            ram.W32(icon + 0x1c, 0x3e199999);
            ram.W8(icon + 2, 2);
            ram.W8(icon + 1, 0);
            ram.W8(icon, ram.U8(display + 0x17bc));
        }
    }
    ram.W32(display + 0x17d4, indent);
    ram.W32(display + 0x17d8, 25);
    SetDisplayQueueStyle(ram, display + 0x17bc, 0x6a0470, 0);
    return valid;
}
void ShowGapIcon(const GuestRam &ram, uint32_t display) {
    const uint32_t icon = display + 0x2d14;
    DisplayEnvelopeSchedule(ram, icon + 0x28, ram.U32(display + 0x17e0), 0x40366666, ram.U32(icon + 0x1c),
                            ram.U32(icon + 0x20));
    ram.W32(icon + 0x48, 0);
    SetDisplayBlinkRepeat(ram, icon + 0x44, ram.U32(icon + 0x24), 1);
}
} // namespace
void ShowDisplayDrivingNotice(const GuestRam &ram, uint32_t display, uint32_t state, DisplayMessageExternals &ext) {
    if (state == 0 || state >= 16)
        return;
    const uint32_t panel = display + 0x228c, blink = panel + 0x34;
    if (state <= 3 || state == 13 || state == 14) {
        ram.W32(panel + 0x20, 0x80ffffff);
        SetDisplayBlinkRepeat(ram, blink, 5, 0);
        SetDisplayBlinkPeriod(ram, blink, 0x3e4ccccc, 0x3e999999);
        SetDisplayBlinkRates(ram, blink, 0x3d4ccccc, 0x3dcccccc);
        ShowDisplayPanel(ram, panel, 0x6a0628, 0x3e4ccccc, 0, ext);
        return;
    }
    const uint32_t text = ram.U32(ram.U32(0x621870) + (state == 15 ? 5 : state + 80) * 4);
    SetDisplayPanelStyle(ram, panel, 0x6a0470, state == 7 || state == 8 || state == 9 || state == 11 || state == 12);
    ram.W32(panel + 0x20, 0x80c8c8c8);
    SetDisplayBlinkRepeat(ram, blink, 0xffffffff, 1);
    SetDisplayBlinkPeriod(ram, blink, 0x3f800000, 0x3f800000);
    ShowDisplayPanel(ram, panel, text, 0x3d23d70a, 0, ext);
}
void UpdateDisplayPenaltyNotice(const GuestRam &ram, uint32_t display, uint32_t car, uint32_t sp,
                                DisplayNoticeExternals &ext) {
    const uint32_t seconds = ram.U8(car + 0x5b6) ? 0 : (ram.U16(car + 0x712) + 59u) / 60u;
    if (!seconds) {
        const uint32_t vt = ram.U32(display), target = display + static_cast<uint32_t>(ram.S16(vt + 0xe0));
        const uint32_t fn = ram.U32(vt + 0xe4), notice = ram.U8(car + 0x6fe);
        if (fn == 0x3bd740 && ram.U8(ram.U32(display + 0x10) + 0xf85e) > 0 && notice >= 1 && notice <= 2) return;
        if (fn != 0x39d7c8 && fn != 0x3bd740)
            throw std::logic_error("Unbound display driving-notice virtual");
        ShowDisplayDrivingNotice(ram, target, ram.U8(car + 0x6fe), ext);
        return;
    }
    const uint32_t panel = display + 0x228c, blink = panel + 0x34, text = sp - 176;
    ext.Format(text, ram.U32(ram.U32(0x621870) + 0x124), seconds, false);
    SetDisplayPanelStyle(ram, panel, 0x6a0470, 1);
    ram.W32(panel + 0x20, 0x800000c8);
    SetDisplayBlinkRepeat(ram, blink, 0xffffffff, 1);
    SetDisplayBlinkPeriod(ram, blink, 0x3f800000, 0x3f800000);
    ShowDisplayPanel(ram, panel, text, 0x3e4ccccc, 0, ext);
}
void ShowDisplaySystemNotice(const GuestRam &ram, uint32_t display, uint32_t text, uint32_t background,
                             uint32_t foreground, uint32_t duration, DisplayMessageExternals &ext) {
    FadeDisplayPanel(ram, display + 0x2a6c, 0x3e199999);
    SetDisplayPanelStyle(ram, display + 0x2bbc, 0x6a06b0, 0);
    ram.W32(display + 0x2bdc, background);
    ram.W32(display + 0x2bd8, 0x3e800000);
    ram.W32(display + 0x2d10, foreground);
    ram.W32(display + 0x2bd4, 0x3e800000);
    ShowDisplayPanel(ram, display + 0x2bbc, text, duration, 0, ext);
}
void UpdateDisplayReplayState(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext) {
    const uint32_t org = ram.U32(display + 4), shell = ram.U32(org + 0x84);
    if (!shell)
        return;
    const uint32_t shellVt = ram.U32(shell + 0x64);
    if (ram.U32(shellVt + 0xd4) != 0x387e38)
        throw std::logic_error("Unbound display camera-manager accessor");
    const uint32_t camera = shell + static_cast<uint32_t>(ram.S16(shellVt + 0xd0)) + 0x80,
                   selected = ram.S32(display + 0x1c) > 7 && ram.S32(display + 0x1c) < 10 ? ram.U8(display + 0x2f) : 0;
    ram.W32(camera + 0x9bc, selected);
    uint32_t state = 0;
    if (ram.U32(camera + 0x148 + selected * 0x19c) == 2)
        state = 2;
    else {
        const uint32_t vt = ram.U32(camera), target = camera + static_cast<uint32_t>(ram.S16(vt + 0x1b0));
        if (ram.U32(vt + 0x1b4) != 0x373ef8)
            throw std::logic_error("Unbound display replay camera-state virtual");
        if (!ram.U32(target + 0x148 + ram.U32(target + 0x9bc) * 0x19c) && ram.U32(display + 0x20) != 4)
            state = ram.U32(org + 0xf0) == 0 ? 1 : 0;
    }
    const int32_t old = ram.S8(display + 0x2c);
    if (old == static_cast<int32_t>(state))
        return;
    ram.W8(display + 0x2c, static_cast<uint8_t>(state));
    if (old < 0)
        return;
    const uint32_t vt = ram.U32(display), target = display + static_cast<uint32_t>(ram.S16(vt + 0xa8));
    if (ram.U32(vt + 0xac) != 0x39efe0)
        throw std::logic_error("Unbound display replay notice virtual");
    const uint32_t text = ram.U32(ram.U32(0x621870) + (state == 1 ? 30 : state == 2 ? 27 : 29) * 4);
    ShowDisplaySystemNotice(ram, target, text, 0x80000000, 0x800086e6, 0x40400000, ext);
    ResetDisplayPanel(ram, display + 0x23dc, ext);
    ResetDisplayPanel(ram, display + 0x291c, ext);
}
void RefreshDisplayPlayer(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayMessageExternals &ext) {
    ram.W8(display + 0x3f, 0);
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + 0x5c) != 0x39cdf0)
        throw std::logic_error("Unbound display player-index virtual");
    SetDisplayPlayerIndex(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x58)), ram.U8(display + 0x2f));
    ConfigureDisplayInstrumentLimits(ram, display, ram.U8(display + 0x2f), sp - 32, ext);
    RefreshDisplayLayout(ram, display, 0, ext);
    ResetDisplayViewFlags(ram, display);
    const bool race = ram.U32(display + 0x20) == 1;
    SetDisplayVerticalOffset(ram, display, race ? 0x42280000 : 0);
    ram.W8(display + 0xd70, race ? 1 : 0);
    ram.W8(display + 0x44, 1);
}
void RefreshDisplayChanges(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayMessageExternals &ext) {
    if (!ram.U8(display + 0x31))
        return;
    ram.W8(display + 0x31, 0);
    RefreshDisplayLayout(ram, display, ram.U32(display + 0x24), ext);
    ConfigureDisplayInstrumentLimits(ram, display, ram.U8(display + 0x2e), sp - 16, ext);
    if (!ram.U8(display + 0x32))
        return;
    ram.W8(display + 0x32, 0);
    const uint32_t vt = ram.U32(display), target = display + static_cast<uint32_t>(ram.S16(vt + 0x1b0));
    if (ram.U32(vt + 0x1b4) != 0x39cd70)
        throw std::logic_error("Unbound display change-reset virtual");
    ClearDisplayQueue(ram, target + 0x17bc, 0, ext);
    ResetDisplayIcon(ram, target + 0x2d14);
    ShowDisplaySelectedCar(ram, display, sp - 16, ext);
}
void StepDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t dt) {
    StepDisplayBlink(ram, panel + 0x34, dt);
    DisplayEnvelopeStep(ram, panel + 0x54, dt);
}
void StepDisplayQueue(const GuestRam &ram, uint32_t queue, uint32_t dt) {
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t panel = queue + 0x50 + i * 0x150, vt = ram.U32(panel + 0x14);
        if (ram.U32(vt + 0x54) != 0x3a4aa8)
            throw std::logic_error("Unbound message queue step virtual");
        StepDisplayPanel(ram, panel + static_cast<uint32_t>(ram.S16(vt + 0x50)), dt);
    }
    for (uint32_t off : {0x24u, 0x28u}) {
        const uint32_t value = ee::FpuSub(ram.U32(queue + off), dt, nullptr);
        ram.W32(queue + off, ee::FpuLt(0, value) ? value : 0);
    }
}
void StepDisplayIcon(const GuestRam &ram, uint32_t icon, uint32_t dt) {
    DisplayEnvelopeStep(ram, icon + 0x28, dt);
    StepDisplayBlink(ram, icon + 0x44, dt);
}
void StepDisplayTooltip(const GuestRam &ram, uint32_t tooltip, uint32_t dt) {
    const uint32_t current = ram.U32(tooltip + 0x1c), delta = ee::FpuSub(ram.U32(tooltip + 0x18), current, nullptr);
    if (!ee::FpuEq(delta, 0)) {
        uint32_t step = ee::FpuMul(ee::FpuMul(delta, 0x41200000, nullptr), dt, nullptr);
        if (ee::FpuLt(ee::FpuAbs(step), 0x3c23d70a))
            step = ee::FpuLe(0, step) ? ee::FpuMin(delta, 0x3c23d70a) : ee::FpuMax(delta, 0xbc23d70a);
        ram.W32(tooltip + 0x1c, ee::FpuAdd(current, step, nullptr));
    }
    DisplayEnvelopeStep(ram, tooltip + 0x20, dt);
    StepDisplayPanel(ram, tooltip + 0x3c, dt);
    StepDisplayQueue(ram, tooltip + 0x18c, dt);
    if (ee::FpuEq(ram.U32(tooltip + 0x1b4), 0))
        DisplayEnvelopeRise(ram, tooltip + 0x20, 0x3e4ccccc);
    else
        DisplayEnvelopeFall(ram, tooltip + 0x20, 0x3dcccccc);
}
void StepDisplayCountdown(const GuestRam &ram, uint32_t countdown) {
    StepDisplayBlink(ram, countdown + 4, 0x3c888888);
    DisplayEnvelopeStep(ram, countdown + 0x24, 0x3c888888);
}
void StepDisplayMusic(const GuestRam &ram, uint32_t music, uint32_t dt) {
    DisplayEnvelopeStep(ram, music + 0x28, dt);
}
void StepDisplayMinimap(const GuestRam &ram, uint32_t minimap, uint32_t dt) {
    StepDisplayBlink(ram, minimap + 0x48, dt);
}
uint32_t DisplayBestLapTime(const GuestRam &ram, uint32_t display, uint32_t entry) {
    const uint32_t organization = ram.U32(display + 4), race = ram.U32(organization + 0x84);
    if (race) {
        const uint32_t vt = ram.U32(race + 100);
        if (ram.U32(vt + 0x2fc) != 0x5f6980)
            throw std::logic_error("Unbound best-lap race kind virtual");
        const uint32_t mode = ram.U32(race + static_cast<uint32_t>(ram.S16(vt + 0x2f8)) + 0xd68);
        if ((mode >= 3 && mode <= 11) || (mode >= 15 && mode <= 18))
            return ram.U32(organization + 0x968);
    }
    return ram.U32(ram.U32(entry + 0x18) + 0x71c);
}
void UpdateDisplayTimes(const GuestRam &ram, uint32_t display, uint32_t entry) {
    const uint32_t car = ram.U32(entry + 0x18), conductor = ram.U32(car + 4), cv = ram.U32(conductor + 0x10140);
    const uint32_t clockFn = ram.U32(cv + 0x114);
    if (clockFn != 0x357898 && clockFn != 0x3f61f8)
        throw std::logic_error("Unbound lap clock conductor virtual");
    uint32_t lapClock =
        RaceClock(ram, conductor + static_cast<uint32_t>(ram.S16(cv + 0x110))) - ram.U32(car + 0x718);
    if (clockFn == 0x3f61f8) {
        if (ram.U8(car + 0x5b6)) lapClock = ram.U32(car + 0x71c);
        else if (ram.U8(conductor + 0xf866) && (!ram.U16(car + 0x5b0) || ram.U8(car + 0x75f) == 1)) lapClock = 0;
    }
    const auto value = [&](uint32_t object, uint32_t time) {
        ram.W32(object + 0x6c, time);
        ram.W32(object + 0xc, ram.U32(display + 0xbc));
        DisplayEnvelopeStep(ram, object + 0x28, 0x3c888888);
    };
    value(display + 0x15f8, lapClock);
    value(display + 0x1438, RaceClock(ram, ram.U32(display + 16)));
    if (ram.U8(display + 0x15f8) && (ram.U8(display + 0x13f0) || ram.U8(display + 0x1588)))
        ram.W8(display + 0x15f8, ram.U8(display + 0x34) ^ 1);
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + 0x1a4) != 0x39f160)
        throw std::logic_error("Unbound display best-lap virtual");
    value(display + 0x14a8, DisplayBestLapTime(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x1a0)), entry));
    value(display + 0x1588, ram.U32(entry + 0x11dc));
    ram.W32(display + 0x13fc, ram.U32(display + 0xbc));
}
void UpdateDisplayRank(const GuestRam &ram, uint32_t display, uint32_t organization, uint32_t dt) {
    const uint32_t list = ram.U32(ram.U32(organization + 0x60) + 8);
    const uint32_t entry = ram.U32(list + static_cast<uint32_t>(ram.S8(display + 0x2e)) * 4);
    const int32_t rank = ram.S8(ram.U32(entry + 0x18) + 0x5b3);
    const uint32_t object = display + 0x1398;
    if (!ram.U32(object + 0x18))
        ram.W32(object + 0x20, ee::FpuCvtSW(static_cast<uint32_t>(rank)));
    ram.W32(object + 0x18, static_cast<uint32_t>(rank));
    DisplayEnvelopeStep(ram, object + 0x24, dt);
}
void SetDisplayActive(const GuestRam &ram, uint32_t display, uint32_t active, uint32_t duration) {
    if (ram.U8(display + 0x34))
        return;
    if (active)
        DisplayEnvelopeRise(ram, display + 0xbc, duration);
    else
        DisplayEnvelopeFall(ram, display + 0xbc, duration);
}
void ShowDisplayFlagNotice(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext) {
    ram.W32(display + 0x17dc, 0x80c8c8c8);
    SetDisplayQueueStyle(ram, display + 0x17bc, 0x6a0718, 1);
    QueueDisplayMessage(ram, display + 0x17bc, ram.U32(ram.U32(0x621870) + 0x34), 0x40400000, 0, 0x3e199999, 0x3e199999,
                        ext);
}
void ShowDisplaySelectedCar(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayMessageExternals &ext) {
    if (!ram.U32(display + 0x20) || ram.U8(display + 0x43) || !ee::FpuLe(0x3f800000, ram.U32(display + 0xbc)) ||
        ram.U32(display + 0x3f2c) != 2 || !ee::FpuLe(ram.U32(display + 0x3f14), 0))
        return;
    const uint32_t list = ram.U32(ram.U32(ram.U32(display + 4) + 0x60) + 8);
    const uint32_t entry = ram.U32(list + static_cast<uint32_t>(ram.S8(display + 0x2e)) * 4), text = sp - 0xb0;
    const uint32_t source = entry + 0x350c;
    if (source) {
        bool ended = false;
        for (uint32_t i = 0; i < 127; ++i) {
            const uint8_t ch = ended ? 0 : ram.U8(source + i);
            ram.W8(text + i, ch);
            ended = ended || ch == 0;
        }
        ram.W8(text + 127, 0);
    }
    const uint32_t panel = display + 0x23dc;
    ResetDisplayPanel(ram, panel, ext);
    ShowDisplayPanel(ram, panel, text, 0, 0, ext);
    ram.W32(panel + 0x1c, 0x3e800000);
    ram.W32(panel + 0x18, 0x3e800000);
    ScheduleDisplayPanel(ram, panel, 0x40a00000, 0);
    if (!ram.U32(display + 0x4c)) {
        ClearDisplayQueue(ram, display + 0x2f2c, 0x3dcccccc, ext);
        QueueDisplayMessage(ram, display + 0x2f2c, text, 0x40a00000, 0x3dcccccc, 0x3e4ccccc, 0x3e4ccccc, ext);
    }
}
void ShowDisplayLapGap(const GuestRam &ram, uint32_t display, int32_t gap, int32_t other, uint32_t sp,
                       DisplayNoticeExternals &ext) {
    const bool valid = GapIcon(ram, display, other, -82);
    ram.W32(display + 0x17dc, gap < 0 ? 0x80ff8080 : 0x800000c8);
    const uint32_t text = sp - 0x60, magnitude = gap < 0 ? 0u - static_cast<uint32_t>(gap) : static_cast<uint32_t>(gap);
    ram.W8(text, gap < 0 ? 0x7f : '+');
    ext.FormatFields(text + 1, 0x6a2368,
                     {{magnitude, false}, {ram.U32(ram.U32(0x621870) + (magnitude == 1 ? 0x138 : 0x13c)), true}});
    QueueDisplayMessage(ram, display + 0x17bc, text, 0x40400000, 0xc0400000, 0x3e199999, 0x3e199999, ext);
    if (valid)
        ShowGapIcon(ram, display);
}
void ShowDisplayTimeGap(const GuestRam &ram, uint32_t display, int32_t gap, int32_t other, uint32_t color, uint32_t sp,
                        DisplayMessageExternals &ext) {
    const bool valid = GapIcon(ram, display, other, -89);
    ram.W32(display + 0x17dc, color);
    const uint32_t text = sp - 0x70, magnitude = gap < 0 ? 0u - static_cast<uint32_t>(gap) : static_cast<uint32_t>(gap);
    ram.W8(text, gap < 0 ? 0x7f : '+');
    ram.W8(text + 1, ' ');
    FormatDisplayTime(ram, text + 2, magnitude);
    QueueDisplayMessage(ram, display + 0x17bc, text, 0x40400000, 0xc0400000, 0x3e199999, 0x3e199999, ext);
    if (valid)
        ShowGapIcon(ram, display);
}
void ProcessDisplayLapGapEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                uint32_t sp, DisplayNoticeExternals &ext) {
    if (!ee::FpuLe(0x3f800000, ram.U32(display + 0xbc)))
        return;
    const uint32_t event = sp - 0x50;
    InitDiff(ram, event, 0x67e730, 0xffffffff);
    if (!ram.U8(organization + 0x90e))
        return;
    const uint32_t list = ram.U32(ram.U32(ram.U32(display + 4) + 0x60) + 8);
    const uint32_t car = ram.U32(ram.U32(list + static_cast<uint32_t>(selected) * 4) + 0x18);
    const bool leader = ram.U8(car + 0x5b3) == 1;
    const int32_t target = leader ? FindDisplayCarType(ram, display, 2) : selected;
    for (int32_t index = 0; index < ram.U8(organization + 0x8fc + DisplayEventType(ram, event)); ++index) {
        ram.W32(event, static_cast<uint32_t>(target));
        if (ReadDisplayEventAt(ram, event, organization, index, event)) {
            const uint32_t value = ram.U32(event + 8);
            ShowDisplayLapGap(ram, display, static_cast<int32_t>(leader ? 0u - value : value),
                              leader ? target : FindDisplayCarType(ram, display, 1), event, ext);
        }
    }
}
void ProcessDisplayTimeGapEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                 uint32_t sp, DisplayMessageExternals &ext) {
    if (!ee::FpuLe(0x3f800000, ram.U32(display + 0xbc)))
        return;
    const uint32_t event = sp - 0x50;
    InitDiff(ram, event, 0x67e758, 0xffffffff);
    for (int32_t index = 0; index < ram.U8(organization + 0x8fc + DisplayEventType(ram, event)); ++index) {
        ram.W32(event, static_cast<uint32_t>(selected));
        if (!ReadDisplayEventAt(ram, event, organization, index, event))
            continue;
        const uint32_t value = ram.U32(event + 8);
        const int32_t gap = value + 0x1fffffe < 0x3fffffd ? static_cast<int32_t>(value) : 359999999;
        const uint32_t vt = ram.U32(display);
        if (ram.U32(vt + 0x19c) != 0x3a1030)
            throw std::logic_error("Unbound display time-gap car virtual");
        const uint32_t target = display + static_cast<uint32_t>(ram.S16(vt + 0x198)), view = ram.U32(target + 0x1c);
        const int32_t other =
            view == 1 || view == 2 || view == 17 || view == 18 ? FindDisplayCarType(ram, target, gap < 0 ? 2 : 1) : -1;
        const uint32_t kind = ram.U32(event + 12);
        const uint32_t color = kind == 1 || (kind != 2 && gap < 1) ? 0x80e3b896 : 0x800000c8;
        ShowDisplayTimeGap(ram, display, gap, other, color, event, ext);
    }
}
void ShowDisplayLapTime(const GuestRam &ram, uint32_t display, uint32_t lap, uint32_t time, uint32_t sp,
                        DisplayNoticeExternals &ext) {
    const uint32_t queue = display + 0x17bc, shortText = sp - 0x50, longText = sp - 0x90;
    ram.W32(queue + 0x20, 0x80c8c8c8);
    SetDisplayQueueStyle(ram, queue, 0x6a0470, 0);
    FormatDisplayTime(ram, shortText, time);
    uint32_t text = shortText;
    if ((ram.U32(display + 0x58) & 0x400) || ram.U32(display + 0x1c) - 8 < 2) {
        const uint32_t conductor = ram.U32(display + 16), vt = ram.U32(conductor + 0x10140);
        const uint32_t function = ram.U32(vt + 0x12c), target = conductor + static_cast<uint32_t>(ram.S16(vt + 0x128));
        int32_t laps;
        if (function == 0x3577f0 || function == 0x3f60d0)
            laps = ram.S32(ram.U32(target));
        else if (function == 0x3f56f8)
            laps = 0;
        else
            throw std::logic_error("Unbound display lap count virtual");
        const uint32_t label = ram.U32(ram.U32(0x621870) + 0x140);
        if (laps < 1)
            ext.FormatFields(longText, 0x6a0770, {{label, true}, {lap, false}, {shortText, true}});
        else
            ext.FormatFields(longText, 0x6a0760,
                             {{label, true}, {lap, false}, {static_cast<uint32_t>(laps), false}, {shortText, true}});
        text = longText;
    }
    QueueDisplayMessage(ram, queue, text, 0x40400000, 0, 0x3e199999, 0x3e199999, ext);
    NoticeTimer(ram, display, true);
    NoticeTimer(ram, display, false);
}
void ShowDisplayCheckpointTime(const GuestRam &ram, uint32_t display, uint32_t checkpoint, uint32_t time, uint32_t sp,
                               DisplayNoticeExternals &ext) {
    const uint32_t shortText = sp - 0x50, longText = sp - 0x90;
    FormatDisplayTime(ram, shortText, time);
    ext.FormatFields(longText, 0x6a0770,
                     {{ram.U32(ram.U32(0x621870) + 0x144), true}, {checkpoint, false}, {shortText, true}});
    ram.W32(display + 0x17dc, 0x80c8c8c8);
    SetDisplayQueueStyle(ram, display + 0x17bc, 0x6a0470, 0);
    QueueDisplayMessage(ram, display + 0x17bc, longText, 0x40400000, 0, 0x3e199999, 0x3e199999, ext);
    NoticeTimer(ram, display, false);
}
void ProcessDisplayLapTimeEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                 uint32_t sp, DisplayNoticeExternals &ext) {
    const uint32_t event = sp - 0x70, general = event + 16;
    ram.W32(event, 0xffffffff);
    ram.W32(event + 4, 0x67e7d0);
    ram.W32(event + 8, 0);
    for (int32_t index = 0; index < ram.U8(organization + 0x8fc + DisplayEventType(ram, event)); ++index) {
        if (!ReadDisplayEventAt(ram, event, organization, index, event))
            continue;
        const int32_t entry = ram.S32(event);
        const uint32_t lap = ram.U32(event + 8);
        InitDiff(ram, general, 0x67e708, static_cast<uint32_t>(entry));
        if (!ReadDisplayEventAt(ram, general, organization, 0, event))
            continue;
        const uint32_t time = GeneralTime(ram, general);
        if (entry == ram.S8(display + 0x2f))
            AddLapTime(ram, display + 0x13f0, time);
        if (entry == selected) {
            const uint32_t vt = ram.U32(display);
            if (ram.U32(vt + 0x17c) != 0x3a0a78)
                throw std::logic_error("Unbound display lap notice virtual");
            ShowDisplayLapTime(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x178)), lap, time, event, ext);
        }
    }
}
void ProcessDisplayCheckpointEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                                    uint32_t sp, DisplayNoticeExternals &ext) {
    const uint32_t event = sp - 0x60, general = event + 16;
    InitDiff(ram, event, 0x67e7a8, 0xffffffff);
    for (int32_t index = 0; index < ram.U8(organization + 0x8fc + DisplayEventType(ram, event)); ++index) {
        if (!ReadDisplayEventAt(ram, event, organization, index, event) || ram.S32(event) != selected)
            continue;
        const uint32_t checkpoint = ram.U32(event + 12);
        InitDiff(ram, general, 0x67e708, static_cast<uint32_t>(selected));
        if (!ReadDisplayEventAt(ram, general, organization, 0, event))
            continue;
        const uint32_t vt = ram.U32(display);
        if (ram.U32(vt + 0x184) != 0x3a0c30)
            throw std::logic_error("Unbound display checkpoint notice virtual");
        ShowDisplayCheckpointTime(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x180)), checkpoint + 1,
                                  GeneralTime(ram, general), event, ext);
    }
}
void FormatDisplayTime(const GuestRam &ram, uint32_t output, uint32_t milliseconds) {
    if (milliseconds > 359999998) {
        uint8_t bytes[9];
        std::memcpy(bytes, ram.Ptr(0x6a2348), sizeof bytes);
        ram.WBlock(output, bytes, sizeof bytes);
        return;
    }
    milliseconds = std::min(milliseconds, 59999999u);
    const uint32_t size = milliseconds > 5999999 ? 10 : milliseconds > 599999 ? 9 : 8;
    uint8_t text[11];
    text[size] = 0;
    uint32_t value = milliseconds;
    for (uint32_t i = 1; i <= 3; ++i) {
        text[size - i] = static_cast<uint8_t>('0' + value % 10);
        value /= 10;
    }
    text[size - 4] = '.';
    text[size - 5] = static_cast<uint8_t>('0' + value % 10);
    value /= 10;
    text[size - 6] = static_cast<uint8_t>('0' + value % 6);
    value /= 6;
    text[size - 7] = '\'';
    for (uint32_t i = 8; i <= size; ++i) {
        text[size - i] = static_cast<uint8_t>('0' + value % 10);
        value /= 10;
    }
    ram.WBlock(output, text, size + 1);
}
void FormatDisplayLongTime(const GuestRam& ram, uint32_t output, uint32_t milliseconds) {
    if (milliseconds>=359999999) {
        uint8_t bytes[12];
        std::memcpy(bytes,ram.Ptr(0x6a2358),sizeof bytes);
        ram.WBlock(output,bytes,sizeof bytes);
        return;
    }
    uint8_t text[13];
    const uint32_t hours=milliseconds/3600000, minutes=milliseconds/60000%60, seconds=milliseconds/1000%60;
    uint32_t p=0;
    if(hours>=10) text[p++]=static_cast<uint8_t>('0'+hours/10);
    text[p++]=static_cast<uint8_t>('0'+hours%10);
    text[p++]=':';
    text[p++]=static_cast<uint8_t>('0'+minutes/10);
    text[p++]=static_cast<uint8_t>('0'+minutes%10);
    text[p++]='\'';
    text[p++]=static_cast<uint8_t>('0'+seconds/10);
    text[p++]=static_cast<uint8_t>('0'+seconds%10);
    text[p++]='.';
    text[p++]=static_cast<uint8_t>('0'+milliseconds/100%10);
    text[p++]=static_cast<uint8_t>('0'+milliseconds/10%10);
    text[p++]=static_cast<uint8_t>('0'+milliseconds%10);
    text[p++]=0;
    ram.WBlock(output,text,p);
}
void FormatDisplaySpeed(const GuestRam &ram, uint32_t output, uint32_t speed) {
    uint8_t text[6] = {0x7f, 0x7f, 0x7f, '.', 0x7f, 0};
    if (!ee::FpuLe(speed, 0) && !ee::FpuEq(speed, ram.U32(0x6a2364))) {
        const uint32_t clamped = ee::FpuMin(ee::FpuMax(speed, 0), 0x4479f999);
        const uint32_t value = ee::FpuCvtWS(ee::FpuAdd(ee::FpuMul(clamped, 0x41200000, nullptr), 0x3f000000, nullptr));
        text[0] = static_cast<uint8_t>('0' + value / 1000);
        text[1] = static_cast<uint8_t>('0' + value / 100 % 10);
        text[2] = static_cast<uint8_t>('0' + value / 10 % 10);
        text[4] = static_cast<uint8_t>('0' + value % 10);
    }
    ram.WBlock(output, text, sizeof text);
}
void ShowDisplaySpeed(const GuestRam &ram, uint32_t display, uint32_t speed, uint32_t sp,
                      DisplayMessageExternals &ext) {
    const uint32_t text = sp - 48;
    FormatDisplaySpeed(ram, text, speed);
    const uint32_t unit = ram.U32(0x6244d8), name = unit == 0 ? 0x6ad358 : unit == 1 ? 0x6ad360 : 0x6ad368;
    uint32_t n = 0;
    do {
        ram.W8(text + 5 + n, ram.U8(name + n));
    } while (ram.U8(name + n++));
    ram.W32(display + 0x17dc, 0x80c8c8c8);
    SetDisplayQueueStyle(ram, display + 0x17bc, 0x6a0470, 0);
    QueueDisplayMessage(ram, display + 0x17bc, text, 0x40400000, 0, 0x3e199999, 0x3e199999, ext);
}
void ProcessDisplaySpeedEvents(const GuestRam &ram, uint32_t display, uint32_t organization, int32_t selected,
                               uint32_t sp, DisplayMessageExternals &ext) {
    const uint32_t event = sp - 64;
    ram.W32(event, 0xffffffff);
    ram.W32(event + 4, 0x67e6e0);
    ram.W32(event + 8, 0);
    for (int32_t index = 0; index < ram.U8(organization + 0x8fc + DisplayEventType(ram, event)); ++index) {
        ram.W32(event, static_cast<uint32_t>(selected));
        if (ReadDisplayEventAt(ram, event, organization, index, event))
            ShowDisplaySpeed(ram, display, ram.U32(event + 8), event, ext);
    }
}
void ProcessDisplayMessageEvents(const GuestRam &ram, uint32_t display, uint32_t organization, uint32_t sp,
                                 DisplayMessageExternals &ext) {
    const uint32_t event = sp - 64;
    ram.W32(event, 0xffffffff);
    ram.W32(event + 4, 0x67e690);
    ram.W32(event + 8, 0);
    ram.W32(event + 12, 0);
    for (int32_t index = 0; index < ram.U8(organization + 0x8fc + DisplayEventType(ram, event)); ++index) {
        ram.W32(event, 0xffffffff);
        if (!ReadDisplayEventAt(ram, event, organization, index, event))
            break;
        SetDisplayQueueStyle(ram, display + 0x17bc, 0x6a0718, 1);
        ram.W32(display + 0x17dc, 0x80c8c8c8);
        QueueDisplayMessage(ram, display + 0x17bc, ram.U32(event + 12), 0x40400000, 0, 0, 0, ext);
    }
}
void ProcessDisplayInformationEvents(const GuestRam &ram, uint32_t display, uint32_t organization, uint32_t sp,
                                     DisplayNoticeExternals &ext) {
    const uint32_t event = sp - 0x150, text = event + 16;
    ram.W32(event, 0xffffffff);
    ram.W32(event + 4, 0x67e6b8);
    ram.W32(event + 8, 0);
    for (int32_t index = 0; index < ram.U8(organization + 0x8fc + DisplayEventType(ram, event)); ++index) {
        ram.W32(event, 0xffffffff);
        if (!ReadDisplayEventAt(ram, event, organization, index, event))
            return;
        const int32_t selected = ram.S32(event);
        const uint32_t entry = ram.U32(ram.U32(ram.U32(organization + 0x60) + 8) + static_cast<uint32_t>(selected) * 4);
        ram.W8(text, 0);
        switch (ram.U32(event + 8)) {
        case 1:
            ext.Format(text, ram.U32(ram.U32(0x621870) + 0x24), entry + 0x348c, true);
            break;
        case 2:
            SelectDisplayAILabel(ram, display, selected);
            break;
        case 3:
        case 4:
        case 5:
            break;
        case 6:
            if (selected < 0 || (selected == ram.S8(display + 0x2e) && selected == ram.S8(display + 0x2f))) {
                const uint32_t vt = ram.U32(display);
                if (ram.U32(vt + 0x144) != 0x3a1488)
                    throw std::logic_error("Unbound information-event start virtual");
                ShowRaceStartMessage(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x140)), ext);
                ram.W8(0x621515, 1);
            }
            break;
        case 7:
            if (selected == ram.S8(display + 0x2f)) {
                ram.W32(display + 0x22ac, 0x80ff8080);
                SetDisplayBlinkRepeat(ram, display + 0x22c0, 0, 0);
                ShowDisplayPanel(ram, display + 0x228c, ram.U32(ram.U32(0x621870) + 0x10c), 0x40000000, 0, ext);
                ram.W8(0x621515, 1);
            }
            return;
        case 10: {
            const uint32_t source = ram.U32(ram.U32(0x621870) + 12);
            bool ended = false;
            for (uint32_t i = 0; i < 255; ++i) {
                const uint8_t ch = ended ? 0 : ram.U8(source + i);
                ram.W8(text + i, ch);
                ended = ended || ch == 0;
            }
            ram.W8(text + 255, 0);
            break;
        }
        default:
            return;
        }
        SetDisplayQueueStyle(ram, display + 0x17bc, 0x6a0718, 1);
        ram.W32(display + 0x17dc, 0x80c8c8c8);
        QueueDisplayMessage(ram, display + 0x17bc, text, 0x40400000, 0, 0, 0, ext);
    }
}
} // namespace gt4::game::race
