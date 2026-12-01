#include "game/race/display_options.h"
#include "game/race/display_messages.h"
#include "game/race/display_timing.h"
#include "ee/fpu.h"
#include <stdexcept>
#include <cstdio>
#include <string>
namespace gt4::game::race {
namespace {
void Apply(const GuestRam &ram, uint32_t display) {
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + 0x10c) != 0x39ccf0)
        throw std::logic_error("Unbound display mask virtual");
    ApplyDisplayModeMask(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x108)), ram.U32(display + 0x20));
}
} // namespace
void SetDisplayCameraType(const GuestRam &ram, uint32_t display, int32_t type) {
    if (ram.S32(display + 0x28) == type) return;
    ram.W32(display + 0x28, static_cast<uint32_t>(type));
    if (type == 0 || type == 6) ram.W32(display + 0x24, 0);
    else {
        if (type == -1 && ram.U32(display + 0x20) < 2) return;
        ram.W32(display + 0x24, 1);
    }
    ram.W32(display + 0x30, (ram.U32(display + 0x30) & 0xffff00ff) | 0x100);
}
void SetDisplayCameraSuppressed(const GuestRam &ram, uint32_t display, uint32_t suppressed) {
    const int32_t mode = ram.S32(display + 0x20);
    if (mode >= 2 && mode < 5 && ram.U8(display + 0x43) != suppressed) {
        ram.W32(display + 0x40, (ram.U32(display + 0x40) & 0xffffff) | suppressed << 24);
        Apply(ram, display);
    }
}
void SetDisplayPlayerIndex(const GuestRam &ram, uint32_t display, int32_t index) {
    if (ram.S8(display + 0x2e) == index)
        return;
    ram.W8(display + 0x2e, static_cast<uint8_t>(index));
    ram.W32(display + 0x30, (ram.U32(display + 0x30) & 0xff0000ff) | 0x10100);
}
void SetDisplayVerticalOffset(const GuestRam &ram, uint32_t display, uint32_t offset) {
    ram.W32(display + 0x6c,
            ee::FpuSub(offset, ee::FpuMin(ee::FpuMul(offset, 0x3e999999, nullptr), 0x41400000), nullptr));
}
void ResetDisplayLapTimes(const GuestRam &ram, uint32_t object) {
    ram.W32(object + 0x1c, 0);
    ram.W32(object + 0x18, 0);
}
void ResetDisplayMtr(const GuestRam &ram, uint32_t object) {
    ram.W32(object + 0x18, 0);
    ram.W32(object + 0x1c, 0);
    DisplayEnvelopeReset(ram, object + 0x20);
    for (uint32_t off = 0x3c; off <= 0x4c; off += 4)
        ram.W32(object + off, 0);
    ram.W16(object + 0x50, 1);
}
void ResetDisplayTooltip(const GuestRam &ram, uint32_t object, DisplayMessageExternals &ext) {
    ram.W32(object + 0x18, 0);
    ram.W32(object + 0x1c, 0);
    DisplayEnvelopeReset(ram, object + 0x20);
    ResetDisplayPanel(ram, object + 0x3c, ext);
    ScheduleDisplayPanel(ram, object + 0x3c, 0, 0);
    ram.W8(object + 0x3c, 1);
    SetDisplayPanelStyle(ram, object + 0x3c, 0x6a1860, 0);
    ram.W8(object + 0x3e, 1);
    ram.W8(object + 0x3d, 2);
    ClearDisplayQueue(ram, object + 0x18c, 0, ext);
    SetDisplayQueueStyle(ram, object + 0x18c, 0x6a1860, 0);
    ram.W8(object + 0x18e, 1);
    ram.W8(object + 0x18d, 2);
}
void SetDisplayTooltipVisible(const GuestRam &ram, uint32_t object, uint32_t visible) {
    ram.W32(object + 0x18, visible ? 0x3f800000 : 0);
}
void SetDisplayPicture(const GuestRam &ram, uint32_t object, uint32_t name, DisplayMessageExternals &ext) {
    ram.W32(object + 0x10, ext.LookupPicture(name));
}
int32_t FindDisplayCarType(const GuestRam &ram, uint32_t display, int32_t type) {
    const uint32_t list = ram.U32(ram.U32(display + 4) + 0x60), entries = ram.U32(list + 8);
    const int32_t count = ram.S32(list);
    for (int32_t i = 0; i < count; ++i)
        if (ram.S8(ram.U32(ram.U32(entries + static_cast<uint32_t>(i) * 4) + 0x18) + 0x5b3) == type)
            return i;
    return -1;
}
void SelectDisplayAILabel(const GuestRam &ram, uint32_t display, int32_t index) {
    if (ram.U32(display + 8) && index >= 0 && index < ram.S32(ram.U32(ram.U32(display + 4) + 0x60)))
        SetDisplayValueLabel(ram, display + 0x1518, 0x6a0508);
}
void InitializeDisplayAILabel(const GuestRam &ram, uint32_t display) {
    SelectDisplayAILabel(ram, display, FindDisplayCarType(ram, display, 1));
}
void ApplyDisplayModeMask(const GuestRam &ram, uint32_t display, uint32_t mode) {
    uint32_t mask = 0x80;
    if (mode <= 1)
        mask = ram.U32(display + 0x5c);
    else if (mode == 2 || mode == 3) {
        mask = ram.U8(display + 0x43) ? 0 : ram.U32(display + 0x60);
        if (mode == 3)
            mask &= 0xfffffffbu;
    }
    ram.W32(display + 0x58, mask);
}
void ConfigureDisplayMask(const GuestRam &ram, uint32_t display, uint32_t type, uint32_t mask) {
    if (!type)
        ram.W32(display + 0x5c, mask);
    else if (type == 2)
        ram.W32(display + 0x60, mask);
    Apply(ram, display);
}
void SelectDisplayMask(const GuestRam &ram, uint32_t display, uint32_t choice) {
    if (ram.U32(display + 0x64) == choice)
        return;
    ram.W32(display + 0x64, choice);
    if (choice == 0 || choice == 1) {
        uint32_t mask = ram.U32(ram.U32(0x622f4c) + 0x39df0);
        ram.W32(display + 0x60, choice ? mask : mask & 0x80);
    } else if (choice == 2)
        ram.W32(display + 0x60, 0x800003fe);
    if (ram.U32(display + 0x20) - 2 < 2) {
        Apply(ram, display);
        ram.W8(display + 0x31, 1);
    }
}
void ResetDisplayViewFlags(const GuestRam &ram, uint32_t display) {
    const uint32_t option = ram.U8(ram.U32(0x622f4c) + 0x39df4);
    ram.W32(display + 0x28, 0xfffffff6);
    ram.W32(display + 0x30, (ram.U32(display + 0x30) & 255) | (option << 24) | 0x10100);
    if (ram.U32(display + 0x20) == 2 || ram.U32(display + 0x20) == 3)
        ram.W8(display + 0x3a, 0);
}
void SetDisplayView(const GuestRam &ram, uint32_t display, uint32_t view) {
    ram.W32(display + 0x1c, view);
    ram.W8(display + 0x3e, 0);
}
void SetDisplayMode(const GuestRam &ram, uint32_t display, uint32_t mode) {
    ram.W32(display + 0x20, mode);
    ram.W8(display + 0x3f, 1);
}
void SetDisplayProjection(const GuestRam &ram, uint32_t display, uint32_t left, uint32_t right, uint32_t bottom,
                          uint32_t top) {
    for (uint32_t off = 0x70; off <= 0xac; off += 4)
        ram.W32(display + off, 0);
    ram.W32(display + 0xac, 0x3f800000);
    ram.W32(display + 0x98, 0xbf800000);
    ram.W32(display + 0x70, ee::FpuDiv(0x40000000, ee::FpuSub(right, left, nullptr), nullptr));
    ram.W32(display + 0x84, ee::FpuDiv(0x40000000, ee::FpuSub(top, bottom, nullptr), nullptr));
    ram.W32(display + 0xa0, ee::FpuDiv(ee::FpuAdd(left, right, nullptr), ee::FpuSub(left, right, nullptr), nullptr));
    ram.W32(display + 0xa4, ee::FpuDiv(ee::FpuAdd(bottom, top, nullptr), ee::FpuSub(bottom, top, nullptr), nullptr));
}
void ResetDisplayCountdown(const GuestRam &ram, uint32_t object) {
    SetDisplayBlinkPeriod(ram, object + 4, 0x42700000, 0x3f000000);
    SetDisplayBlinkRates(ram, object + 4, 0x40400000, 0x40400000);
    SetDisplayBlinkRepeat(ram, object + 4, 0xffffffff, 0);
    ram.W32(object + 4, 0);
    ram.W32(object + 8, 0x42580000);
    DisplayEnvelopeReset(ram, object + 0x24);
}
void ResetDisplayIcon(const GuestRam &ram, uint32_t object) {
    DisplayEnvelopeReset(ram, object + 0x28);
}
void InitializeDisplayMinimap(const GuestRam &ram, uint32_t object, uint32_t organization) {
    ram.W32(object + 0x38, 0x3f800000);
    ram.W32(object + 0x34, 0x3f800000);
    const uint32_t map = ram.U32(ram.U32(ram.U32(organization + 0x80) + 4) + 0x84);
    ram.W32(object + 0x18, map);
    const uint32_t descriptor = ram.U32(ram.U32(map + 0x28) + 0x18) + 0x20;
    const uint64_t bits = ram.U32(descriptor) | (static_cast<uint64_t>(ram.U32(descriptor + 4)) << 32);
    ram.W16(object + 0x3c, static_cast<uint16_t>(((bits >> 14) & 1023) + 1));
    ram.W16(object + 0x3e, static_cast<uint16_t>(((bits >> 34) & 1023) + 1));
    ram.W32(object + 0x40, 0);
    ram.W32(object + 0x44, 0);
    SetDisplayBlinkPeriod(ram, object + 0x48, 0x3f000000, 0x3f000000);
    SetDisplayBlinkRates(ram, object + 0x48, 0x3dcccccc, 0x3e999999);
    SetDisplayBlinkRepeat(ram, object + 0x48, 0xffffffff, 0);
}
void SetDisplayValueLabel(const GuestRam &ram, uint32_t object, uint32_t text) {
    if (!text)
        text = 0x6a2388;
    bool end = false;
    for (uint32_t k = 0; k < 31; ++k) {
        const uint8_t ch = end ? 0 : ram.U8(text + k);
        ram.W8(object + 0x46 + k, ch);
        end |= ch == 0;
    }
    ram.W8(object + 0x65, 0);
    ram.W32(object + 0x24, 0);
}
void FormatDisplayCount(const GuestRam &ram, uint32_t object) {
    const int32_t limit = ram.S32(object + 0x70), total = ram.S32(object + 0x6c), current = ram.S32(object + 0x68);
    const int32_t a = limit < current ? limit : current, b = total <= limit ? total : limit;
    std::string format;
    for (uint32_t p = total ? 0x6a1488 : 0x6a1468; ram.U8(p); ++p)
        format.push_back(static_cast<char>(ram.U8(p)));
    char out[32];
    const int size = std::snprintf(out, sizeof out, format.c_str(), a, b);
    if (size < 0 || size >= static_cast<int>(sizeof out))
        throw std::logic_error("Invalid CORE display count format");
    ram.WBlock(object + 0x78, out, static_cast<uint32_t>(size) + 1);
    ram.W32(object + 0x74, 0);
}
void SetDisplayCountCurrent(const GuestRam &ram, uint32_t object, uint32_t count) {
    if (ram.U32(object + 0x68) == count)
        return;
    ram.W32(object + 0x68, count);
    FormatDisplayCount(ram, object);
}
void SetDisplayCountTotal(const GuestRam &ram, uint32_t object, uint32_t count) {
    if (ram.U32(object + 0x6c) == count)
        return;
    ram.W32(object + 0x6c, count);
    FormatDisplayCount(ram, object);
}
} // namespace gt4::game::race
