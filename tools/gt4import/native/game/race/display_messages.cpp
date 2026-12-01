#include "game/race/display_messages.h"
#include "game/race/display_timing.h"
#include "game/strobe/asset.h"
#include "ee/fpu.h"
#include <stdexcept>
namespace gt4::game::race {
namespace {
void CopyString(const GuestRam &ram, uint32_t to, uint32_t from) {
    uint8_t c;
    do {
        c = ram.U8(from++);
        ram.W8(to++, c);
    } while (c);
}
} // namespace
void ConstructDisplayObject(const GuestRam &ram, uint32_t object) {
    ram.W8(object, 0);
    ram.W32(object + 0x14, 0x67fac0);
    ram.W8(object + 2, 2);
    ram.W32(object + 0xc, 0x3f800000);
    ram.W32(object + 0x10, 0);
    ram.W8(object + 1, 2);
    for (uint32_t off = 4; off < 12; off += 2)
        ram.W16(object + off, 0);
}
void ConstructDisplayBlink(const GuestRam &ram, uint32_t object) {
    ram.W32(object, 0);
    ram.W32(object + 24, 0xffffffff);
    ram.W8(object + 28, 0);
    for (uint32_t off = 4; off < 24; off += 4)
        ram.W32(object + off, 0);
}
void StepDisplayBlink(const GuestRam &ram, uint32_t object, uint32_t dt) {
    const int32_t repeats = ram.S32(object + 24);
    bool on;
    if (!repeats)
        on = ram.U8(object + 28) != 0;
    else {
        uint32_t timer = ee::FpuAdd(ram.U32(object + 4), dt, nullptr), period = ram.U32(object + 8);
        ram.W32(object + 4, timer);
        if (ee::FpuLt(period, timer)) {
            const uint32_t cycles = ee::FpuCvtWS(ee::FpuDiv(timer, period, nullptr));
            timer = ee::FpuSub(timer, ee::FpuMul(ee::FpuCvtSW(cycles), period, nullptr), nullptr);
            ram.W32(object + 4, timer);
            if (repeats > 0)
                ram.W32(object + 24, static_cast<uint32_t>(repeats) - 1);
        }
        on = ee::FpuLt(timer, ee::FpuMul(ram.U32(object + 12), period, nullptr));
    }
    const uint32_t rate = on ? ram.U32(object + 16) : ee::FpuNeg(ram.U32(object + 20));
    const uint32_t value = ee::FpuAdd(ram.U32(object), ee::FpuMul(dt, rate, nullptr), nullptr);
    ram.W32(object, ee::FpuMin(ee::FpuMax(value, 0), 0x3f800000));
}
void SetDisplayBlinkPeriod(const GuestRam &ram, uint32_t object, uint32_t period, uint32_t duty) {
    ram.W32(object + 12, duty);
    ram.W32(object + 8, period);
}
void SetDisplayBlinkRates(const GuestRam &ram, uint32_t object, uint32_t rise, uint32_t fall) {
    ram.W32(object + 20, ee::FpuDiv(0x3f800000, fall, nullptr));
    ram.W32(object + 16, ee::FpuDiv(0x3f800000, rise, nullptr));
}
void SetDisplayBlinkRepeat(const GuestRam &ram, uint32_t object, uint32_t repeat, uint32_t on) {
    ram.W32(object + 24, repeat);
    ram.W8(object + 28, static_cast<uint8_t>(on));
}
void ConstructDisplayPanel(const GuestRam &ram, uint32_t panel, DisplayMessageExternals &ext) {
    ConstructDisplayObject(ram, panel);
    ram.W32(panel + 0x18, 0);
    ram.W32(panel + 0x1c, 0);
    ram.W32(panel + 0x14, 0x67f848);
    ram.W32(panel + 0x30, 0);
    ConstructDisplayBlink(ram, panel + 0x34);
    DisplayEnvelopeInit(ram, panel + 0x54);
    ram.W8(panel, 0);
    ResetDisplayPanel(ram, panel, ext);
    ram.W32(panel + 0x20, 0x80c8c8c8);
    SetDisplayPanelStyle(ram, panel, 0x6a1460, 0);
    SetDisplayBlinkPeriod(ram, panel + 0x34, 0x3f800000, 0x3f800000);
    SetDisplayBlinkRepeat(ram, panel + 0x34, 0xffffffff, 1);
    SetDisplayBlinkRates(ram, panel + 0x34, 0, 0);
    DisplayEnvelopeReset(ram, panel + 0x54);
}
void ConstructDisplayQueue(const GuestRam &ram, uint32_t queue, DisplayMessageExternals &ext) {
    ConstructDisplayObject(ram, queue);
    ram.W32(queue + 0x14, 0x67f7e8);
    for (uint32_t i = 0; i < 8; ++i)
        ConstructDisplayPanel(ram, queue + 0x50 + i * 0x150, ext);
    ClearDisplayQueue(ram, queue, 0, ext);
    ram.W32(queue + 0x20, 0x80c8c8c8);
    SetDisplayQueueStyle(ram, queue, 0x6a1460, 0);
}
void SetDisplayPanelStyle(const GuestRam &ram, uint32_t panel, uint32_t name, uint32_t flag) {
    ram.W32(panel + 0x24, flag);
    CopyString(ram, panel + 0x70, name);
}
void SetDisplayQueueStyle(const GuestRam &ram, uint32_t queue, uint32_t name, uint32_t flag) {
    ram.W32(queue + 0x2c, flag);
    CopyString(ram, queue + 0x30, name);
}
void ScheduleDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t duration, uint32_t delay) {
    if (ee::FpuEq(duration, 0))
        duration = 0xbf800000;
    DisplayEnvelopeSchedule(ram, panel + 0x54, delay, ee::FpuSub(duration, ram.U32(panel + 0x1c), nullptr),
                            ram.U32(panel + 0x18), ram.U32(panel + 0x1c));
}
void ShowDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t text, uint32_t duration, uint32_t delay,
                      DisplayMessageExternals &ext) {
    if (ee::FpuLt(0, duration))
        ScheduleDisplayPanel(ram, panel, duration, delay);
    if (!text) {
        ram.W8(panel + 0x90, 0);
        ram.W32(panel + 0x30, 0);
    } else if (ram.U8(text) == '@') {
        const uint32_t picture = ext.LookupPicture(text + 1);
        ram.W8(panel + 0x90, 0);
        ram.W32(panel + 0x30, picture);
    } else {
        // 003b0428 -> strncpy(buffer,text,191), followed by the explicit last zero.
        bool end = false;
        for (uint32_t i = 0; i < 191; ++i) {
            const uint8_t ch = end ? 0 : ram.U8(text + i);
            ram.W8(panel + 0x90 + i, ch);
            end |= ch == 0;
        }
        ram.W8(panel + 0x90 + 191, 0);
        ram.W32(panel + 0x30, 0);
    }
    ram.W32(panel + 0x28, 0);
}
void ResetDisplayPanel(const GuestRam &ram, uint32_t panel, DisplayMessageExternals &ext) {
    ShowDisplayPanel(ram, panel, 0x6a1458, 0, 0, ext);
    ScheduleDisplayPanel(ram, panel, 0xbf800000, 0);
    DisplayEnvelopeReset(ram, panel + 0x54);
}
void FadeDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t duration) {
    DisplayEnvelopeFall(ram, panel + 0x54, duration);
}
void ClearDisplayQueue(const GuestRam &ram, uint32_t queue, uint32_t duration, DisplayMessageExternals &ext) {
    ram.W32(queue + 0x18, 0);
    ram.W32(queue + 0x1c, 0);
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t panel = queue + 0x50 + 0x150 * i;
        if (ee::FpuLe(duration, 0))
            ResetDisplayPanel(ram, panel, ext);
        else
            FadeDisplayPanel(ram, panel, duration);
    }
    const uint32_t time = ram.U32(queue + 0x28);
    ram.W32(queue + 0x28, ee::FpuMin(time, duration));
    ram.W32(queue + 0x24, 0);
}
void QueueDisplayMessage(const GuestRam &ram, uint32_t queue, uint32_t text, uint32_t duration, uint32_t spacing,
                         uint32_t rise, uint32_t fall, DisplayMessageExternals &ext) {
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t panel = queue + 0x50 + i * 0x150;
        if (ram.U32(panel + 0x6c) != 2 || !ee::FpuLe(ram.U32(panel + 0x54), 0))
            continue;
        const uint32_t vt = ram.U32(panel + 0x14);
        if (ram.U32(vt + 0x3c) != 0x3aec80 || ram.U32(vt + 0x44) != 0x3aec90 || ram.U32(vt + 0x4c) != 0x3aeca0)
            throw std::logic_error("Unbound display panel layout virtual");
        ram.W32(panel + 0x18, rise);
        ram.W32(panel + 0x1c, fall);
        ram.W8(panel, 1);
        ram.W32(panel + 0x20, ram.U32(queue + 0x20));
        SetDisplayPanelStyle(ram, panel, queue + 0x30, ram.U32(queue + 0x2c));
        uint32_t target = panel + static_cast<uint32_t>(ram.S16(vt + 0x38));
        ram.W16(target + 6, static_cast<uint16_t>(static_cast<uint32_t>(ram.S16(queue + 6)) + ram.U32(queue + 0x1c)));
        ram.W16(target + 4, static_cast<uint16_t>(static_cast<uint32_t>(ram.S16(queue + 4)) + ram.U32(queue + 0x18)));
        target = panel + static_cast<uint32_t>(ram.S16(vt + 0x40));
        ram.W16(target + 10, ram.U16(queue + 10));
        ram.W16(target + 8, ram.U16(queue + 8));
        target = panel + static_cast<uint32_t>(ram.S16(vt + 0x48));
        ram.W8(target + 2, ram.U8(queue + 2));
        ram.W8(target + 1, ram.U8(queue + 1));
        uint32_t delay;
        if (ee::FpuEq(spacing, 0)) {
            delay = ram.U32(queue + 0x28);
            ram.W32(queue + 0x28, ee::FpuAdd(delay, duration, nullptr));
        } else {
            delay = ee::FpuAdd(ee::FpuMax(spacing, 0), ram.U32(queue + 0x24), nullptr);
            ram.W32(queue + 0x28, ee::FpuMax(ram.U32(queue + 0x28), ee::FpuAdd(delay, duration, nullptr)));
        }
        ram.W32(queue + 0x24, delay);
        ShowDisplayPanel(ram, panel, text, duration, delay, ext);
        break;
    }
    ram.W32(queue + 0x1c, 0);
    ram.W32(queue + 0x18, 0);
}
void StartDisplayTimer(const GuestRam &ram, uint32_t display, uint32_t duration) {
    if (ram.U32(display + 0x58) & 0x400)
        DisplayEnvelopeSchedule(ram, display + 0x13bc, 0, duration, 0x3e199999, 0x3e199999);
    else
        DisplayEnvelopeRise(ram, display + 0x13bc, 0x3e199999);
}
void StartDisplayLapTimers(const GuestRam &ram, uint32_t display, uint32_t duration) {
    for (uint32_t off : {0x14d0u, 0x15b0u}) {
        if (ram.U32(display + 0x58) & 0x400)
            DisplayEnvelopeSchedule(ram, display + off, 0, duration, 0x3e199999, 0x3e199999);
        else
            DisplayEnvelopeRise(ram, display + off, 0x3e199999);
    }
}
void ShowRaceStartMessage(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext) {
    if (ram.U32(display + 0x20) < 2) {
        const uint32_t panel = display + 0x252c, style = ram.U32(display + 0x1c) - 8 > 1 ? 0x6a07d8 : 0x6a07c8;
        SetDisplayPanelStyle(ram, panel, style, 0);
        ram.W32(panel + 0x20, 0x80c8c8c8);
        ram.W32(panel + 0x1c, 0x3e199999);
        ram.W32(panel + 0x18, 0);
        ShowDisplayPanel(ram, panel, ram.U32(ram.U32(0x621870) + 0x12c), 0x3f800000, 0, ext);
    }
    uint32_t vt = ram.U32(display);
    if (ram.U32(vt + 0x18c) != 0x3a0d78)
        throw std::logic_error("Unbound display lap timer virtual");
    StartDisplayLapTimers(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x188)), 0x41000000);
    vt = ram.U32(display);
    if (ram.U32(vt + 0x194) != 0x3a0d10)
        throw std::logic_error("Unbound display timer virtual");
    StartDisplayTimer(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x190)), 0x41000000);
}
void ShowRaceFinishMessage(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext) {
    if (ram.U32(display + 0x20) >= 2)
        return;
    const uint32_t panel = display + 0x252c, style = ram.U32(display + 0x1c) - 8 > 1 ? 0x6a07d8 : 0x6a07c8;
    SetDisplayPanelStyle(ram, panel, style, 0);
    ram.W32(panel + 0x20, 0x80c8c8c8);
    ram.W32(panel + 0x1c, 0x3e999999);
    ram.W32(panel + 0x18, 0);
    ShowDisplayPanel(ram, panel, ram.U32(ram.U32(0x621870) + 0x130), 0x406ccccc, 0, ext);
    DisplayEnvelopeSchedule(ram, display + 0xbc, 0, 0x3f800000, 0, 0x3e800000);
}
bool DisplayRacePointsEnabled(const GuestRam &ram, uint32_t display) {
    if (ram.U32(display + 0x20) || ram.S32(ram.U32(ram.U32(display + 4) + 0x60)) <= 1)
        return false;
    const uint32_t race = ram.U32(ram.U32(display + 4) + 0x84);
    if (!race)
        return false;
    const uint32_t vt = ram.U32(race + 100);
    if (ram.U32(vt + 0x2fc) != 0x5f6980)
        throw std::logic_error("Unbound display race-mode query");
    const int32_t mode = ram.S32(race + static_cast<uint32_t>(ram.S16(vt + 0x2f8)) + 0xd68);
    return mode == 1 || mode == 10 || mode == 13 || mode == 14;
}
void ShowOtherRaceStartMessage(const GuestRam &ram, uint32_t display, uint32_t entry, uint32_t sp,
                               DisplayNoticeExternals &ext) {
    const uint32_t format = ram.U32(ram.U32(0x621870) + 0x188);
    if (!format)
        return;
    const uint32_t text = sp - 0x120, queue = display + 0x17bc;
    const uint32_t name = ram.U32(ram.U32(ram.U32(ram.U32(display + 4) + 0x60) + 8) + entry * 4) + 0x348c;
    ext.Format(text, format, name, true);
    ClearDisplayQueue(ram, queue, 0, ext);
    ram.W32(queue + 0x20, 0x80c8c8c8);
    SetDisplayQueueStyle(ram, queue, 0x6a0718, 1);
    QueueDisplayMessage(ram, queue, text, 0x40400000, 0, 0x3e199999, 0x3e199999, ext);
}
void ShowRacePointsMessage(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayNoticeExternals &ext) {
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + 0x154) != 0x39c4c8)
        throw std::logic_error("Unbound display points predicate");
    if (!DisplayRacePointsEnabled(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x150))))
        return;
    const uint32_t page = ram.U32(0x621888);
    const uint32_t title = page ? strobe::TextTableLookup(ram, page, 0x6a0558) : 0;
    const uint32_t format = page ? strobe::TextTableLookup(ram, page, 0x6a0568) : 0;
    if (!title || !format)
        return;
    const uint32_t text = sp - 0xd0;
    ext.Format(text, format, ram.U8(ram.U32(display + 4) + 0x96c), false);
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t panel = display + (i ? 0x27cc : 0x267c);
        SetDisplayPanelStyle(ram, panel, i ? 0x6a0548 : 0x6a0540, 1);
        ram.W32(panel + 0x18, 0x3dcccccc);
        ram.W32(panel + 0x1c, 0x3e999999);
        ram.W32(panel + 0x20, i ? 0x800086e6 : 0x80c8c8c8);
        ShowDisplayPanel(ram, panel, i ? text : title, 0x402ccccc, 0x3f800000, ext);
    }
}
} // namespace gt4::game::race
