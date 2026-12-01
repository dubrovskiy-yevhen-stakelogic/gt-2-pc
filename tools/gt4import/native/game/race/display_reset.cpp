#include "game/race/display_reset.h"
#include "game/race/display_options.h"
#include "game/race/display_layout.h"
#include "game/race/display_timing.h"
#include "game/race/license_display.h"
#include "game/race/car_setup_host.h"
#include "game/specdb_guest/specdb_guest.h"
#include <stdexcept>
namespace gt4::game::race {
namespace {
uint32_t Target(const GuestRam &ram, uint32_t display, uint32_t slot, uint32_t expected) {
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + slot + 4) != expected)
        throw std::logic_error("Unbound race display reset virtual");
    return display + static_cast<uint32_t>(ram.S16(vt + slot));
}
int32_t Laps(const GuestRam &ram, uint32_t conductor) {
    const uint32_t vt = ram.U32(conductor + 0x10140), function = ram.U32(vt + 0x12c);
    const uint32_t target = conductor + static_cast<uint32_t>(ram.S16(vt + 0x128));
    if (function == 0x3577f0 || function == 0x3f60d0)
        return ram.S32(ram.U32(target));
    if (function == 0x3f56f8)
        return 0;
    throw std::logic_error("Unbound display lap-count virtual");
}
void Align(const GuestRam &ram, uint32_t object, uint8_t h, uint8_t v) {
    ram.W8(object + 2, v);
    ram.W8(object + 1, h);
}
void Position(const GuestRam &ram, uint32_t object, uint16_t x, uint16_t y) {
    ram.W16(object + 6, y);
    ram.W16(object + 4, x);
}
void Size(const GuestRam &ram, uint32_t object, uint16_t w, uint16_t h) {
    ram.W16(object + 10, h);
    ram.W16(object + 8, w);
}
} // namespace
void ResetRaceDisplay(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext) {
    if (ram.origin || ram.size != 0x2000000 || ram.journal)
        throw std::logic_error("Display reset requires full unjournaled RAM");
    const physics::GuestRam physical{ram.base, nullptr};
    const uint32_t org = ram.U32(display + 4), entries = ram.U32(ram.U32(org + 0x60) + 8);
    ram.W32(display + 0x10, ram.U32(ram.U32(ram.U32(entries) + 0x18) + 4));
    if (!ram.U8(display + 0x41) && ram.U32(org + 0xf0) && ram.U32(display + 0x20) - 2 < 2)
        SetDisplayMode(ram, Target(ram, display, 0x40, 0x39b3c0), 4);
    ram.W8(display + 0x30, 0xff);
    ram.W8(display + 0x34, 0);
    ram.W8(display + 0x2c, 0xff);
    ram.W32(display + 0x28, 0xfffffff6);
    ram.W32(display + 0x14, 0);
    ram.W32(display + 0x24, 0);
    ram.W8(display + 0x2e, 0);
    const uint32_t options = ram.U32(0x622f4c);
    ram.W32(display + 0x44, ram.U32(display + 0x44) & 0xff000000);
    ram.W32(display + 0x3c, (ram.U32(display + 0x3c) & 0xff00ffff) | 0x10000);
    ram.W32(display + 0x40, ram.U32(display + 0x40) & 0xffff00);
    ram.W32(display + 0x38, 0x1000000);
    ram.W8(display + 0x33, ram.U8(options + 0x39df4));
    ram.W8(display + 0x48, 1);
    ram.W8(display + 0x47, 0);
    ram.W8(0x621514, 0);
    ram.W8(0x621515, 0);
    ram.W8(0x621516, 0);
    for (uint32_t off : {0x68u, 0x4cu, 0x50u, 0x6cu})
        ram.W32(display + off, 0);
    DisplayEnvelopeReset(ram, display + 0xbc);
    ConfigureDisplayMask(ram, display, 0, ram.U32(options + 0x39df0));
    ConfigureDisplayMask(ram, display, 2, 0);
    ram.W32(display + 0x64, 0xffffffff);
    if (ram.U32(ram.U32(display) + 0x1c4) == 0x3bd7a0)
        SelectLicenseDisplayMask(ram, Target(ram, display, 0x1c0, 0x3bd7a0), ram.U32(options + 0x39df0) & 1);
    else SelectDisplayMask(ram, Target(ram, display, 0x1c0, 0x3a2040), ram.U32(options + 0x39df0) & 1);
    const uint32_t conductor = ram.U32(display + 0x10);
    const int32_t laps = Laps(ram, conductor);
    ram.W8(display + 0x37, 0);
    ram.W8(display + 0x38, static_cast<uint8_t>(laps >= 10 || ram.U16(conductor + 0xf850) != 0));
    ResetDisplayPanel(ram, display + 0x252c, ext);
    for (uint32_t off : {0x267cu, 0x27ccu})
        ResetDisplayPanel(ram, display + off, ext);
    for (uint32_t off : {0x267cu, 0x27ccu}) {
        Align(ram, display + off, 2, 2);
        Size(ram, display + off, 560, 0);
    }
    Position(ram, display + 0x267c, 320, 264);
    Position(ram, display + 0x27cc, 320, 304);
    ram.W8(display + 0x267c, 1);
    ram.W8(display + 0x27cc, 1);
    ResetDisplayPanel(ram, display + 0x2a6c, ext);
    ResetDisplayPanel(ram, display + 0x2bbc, ext);
    ram.W32(display + 0x2d0c, ext.LookupPicture(0x6a0460));
    ResetDisplayCountdown(ram, display + 0x1170);
    InitializeDisplayMinimap(ram, display + 0x1108, org);
    if (ram.U32(display + 0x1c) - 8 < 2) {
        ram.W32(display + 0x1140, 0x3f400000);
        ram.W32(display + 0x113c, 0x3f400000);
    }
    DisplayEnvelopeRise(ram, display + 0x13bc, 0);
    SetDisplayPanelStyle(ram, display + 0x228c, 0x6a0470, 0);
    ResetDisplayIcon(ram, display + 0x2d14);
    ResetDisplayLapTimes(ram, display + 0x13f0);
    ram.W32(display + 0x14a0, 1);
    ram.W32(display + 0x14c0, 0x80c8c8c8);
    DisplayEnvelopeRise(ram, display + 0x14d0, 0);
    ram.W32(display + 0x1514, 0xffffffff);
    SetDisplayValueLabel(ram, display + 0x1518, ram.U32(ram.U32(0x621870) + 0x88));
    ram.W32(display + 0x1584, 0xffffffff);
    ram.W32(display + 0x15f4, 0xffffffff);
    ram.W32(display + 0x15a0, 0x80c8c8c8);
    DisplayEnvelopeRise(ram, display + 0x15b0, 0);
    ram.W32(display + 0x1618, ext.LookupPicture(0x6a0478));
    ram.W8(display + 0x163c, 0xf8);
    ram.W32(display + 0x1664, 0xffffffff);
    ram.W8(display + 0x163d, 7);
    SetDisplayPicture(ram, display + 0x1668, 0x6a0498, ext);
    SetDisplayPicture(ram, display + 0x1684, 0x6a04a8, ext);
    ram.W32(display + 0x17b8, ram.U32(org + 0x924));
    const int32_t total = Laps(ram, ram.U32(display + 0x10));
    ram.W32(display + 0x1410, static_cast<uint32_t>(total > 3 || total == 0 ? 3 : total));
    ram.W32(display + 0x1370, 999);
    SetDisplayCountTotal(ram, display + 0x1300, static_cast<uint32_t>(total));
    uint8_t reversed = 1;
    if (!setup::GoalInside(physical, ram.U32(display + 0x10))) {
        namespace sg = specdb_guest;
        const uint32_t table = sg::SpecTable(physical, 0x6235a8, 34);
        if (table && !sg::SpecLockFree(physical, table))
            throw std::logic_error("Display course SpecDB table locked");
        if (table && ram.U32(ram.U32(table) + 12) > 4096)
            throw std::logic_error("Invalid display course row size");
        uint8_t row[4096]{};
        reversed = static_cast<uint8_t>(sg::SpecLookupHost(physical, 0x6235a8, ram.U32(org + 0x78), 34, row) != 0 &&
                                        row[18] != 0);
    }
    ram.W8(display + 0x3a, reversed);
    // 0039bbe0 in the reset path. +0x14 was cleared above: 0039d218 only computes unused
    // stack-local meter limits in this branch, so it has no live-memory effect here.
    ram.W8(display + 0x3f, 0);
    SetDisplayPlayerIndex(ram, Target(ram, display, 0x58, 0x39cdf0), ram.U8(display + 0x2f));
    if (ram.U32(display + 0x14))
        throw std::logic_error("Unexpected active meter during display reset");
    RefreshDisplayLayout(ram, display, 0, ext);
    ResetDisplayViewFlags(ram, display);
    const bool raceMode = ram.U32(display + 0x20) == 1;
    SetDisplayVerticalOffset(ram, display, raceMode ? 0x42280000 : 0);
    ram.W8(display + 0xd70, raceMode ? 1 : 0);
    ram.W8(display + 0x44, 1);
    InitializeDisplayAILabel(ram, display);
    ClearDisplayQueue(ram, display + 0x17bc, 0, ext);
    if (ram.U32(display + 0x20) - 2 < 2 && !ram.U32(org + 0xf0) && !ram.U8(display + 0x36)) {
        ShowDisplayPanel(ram, display + 0x2a6c, 0x6a04b0, 0, 0, ext);
        ram.W32(display + 0x2a8c, 0x80ffffff);
    }
    for (uint32_t off : {0x23dcu, 0x291cu}) {
        SetDisplayPanelStyle(ram, display + off, 0x6a04c0, 1);
        ram.W32(display + off + 0x20, 0x80c8c8c8);
        ram.W32(display + off + 12, 0x3f800000);
        ResetDisplayPanel(ram, display + off, ext);
    }
    const uint32_t panel = display + 0x11b0;
    ResetDisplayPanel(ram, panel, ext);
    uint32_t image = ram.U32(display + 0x18);
    if (!image)
        image = ram.U32(ram.U32(ram.U32(org + 0x80) + 4) + 0xc4);
    ram.W32(panel + 0x30, image);
    ram.W32(panel + 0x20, 0x80ffffff);
    Position(ram, panel, 604, 441);
    Align(ram, panel, 13, 1);
    ram.W32(panel + 12, 0x3f800000);
    const bool wide = ram.U32(0x6184f0) != 0;
    SetDisplayProjection(ram, display, wide ? 0xc2d55554 : 0, wide ? 0x443aaaaa : 0x44200000, 0x43f00000, 0);
    ram.W32(display + 0xb0, 640);
    ram.W32(display + 0xb4, 448);
    if (ram.U32(display + 12)) {
        const uint32_t picture = ext.LookupPicture(0x6a04d0);
        ram.W32(ram.U32(display + 12) + 0x12b4, picture);
        const uint32_t next = ext.LookupPicture(0x6a04e0);
        ram.W32(ram.U32(display + 12) + 0x12b8, next);
    }
    ResetDisplayTooltip(ram, display + 0x2da0, ext);
    ram.W32(display + 0x2f4c, 0x80a7a5a5);
    ram.W32(display + 0x2dfc, 0x80a7a5a5);
    SetDisplayTooltipVisible(ram, display + 0x2da0, 1);
    ram.W32(display + 0x3f04, 0);
    ram.W32(display + 0x3f10, 0x3f800000);
    ram.W32(display + 0x3f0c, 0x3f800000);
    ram.W32(display + 0x3f08, 0);
    Position(ram, display + 0x3eec, 41, 432);
    Size(ram, display + 0x3eec, 0, 0);
    DisplayEnvelopeReset(ram, display + 0x3f14);
}
} // namespace gt4::game::race
