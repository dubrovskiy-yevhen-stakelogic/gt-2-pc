#include "game/race/display_layout.h"
#include "game/race/display_options.h"
#include "game/race/license_display.h"
#include "ee/fpu.h"
#include <stdexcept>
namespace gt4::game::race {
namespace {
void LayoutVirtual(const GuestRam &ram, uint32_t object, uint32_t slot, uint32_t a, uint32_t b) {
    const uint32_t vt = ram.U32(object + 0x14), expected = slot == 0x38 ? 0x3aec80 : slot == 0x40 ? 0x3aec90 : 0x3aeca0;
    const uint32_t function = ram.U32(vt + slot + 4);
    const uint32_t target = object + static_cast<uint32_t>(ram.S16(vt + slot));
    if (slot == 0x38 && (function == 0x3a7ab8 || function == 0x3a9008 || function == 0x3a9f00)) {
        PositionDisplayInstrumentPanel(ram, function, target, a, b);
        return;
    }
    if (function != expected)
        throw std::logic_error("Unbound display layout virtual");
    if (slot == 0x48) {
        ram.W8(target + 2, static_cast<uint8_t>(b));
        ram.W8(target + 1, static_cast<uint8_t>(a));
    } else {
        const uint32_t offset = slot == 0x38 ? 4 : 8;
        ram.W16(target + offset + 2, static_cast<uint16_t>(b));
        ram.W16(target + offset, static_cast<uint16_t>(a));
    }
}
void Place(const GuestRam &ram, uint32_t object, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t horizontal,
           uint32_t vertical) {
    LayoutVirtual(ram, object, 0x48, horizontal, vertical);
    LayoutVirtual(ram, object, 0x40, static_cast<uint32_t>(w), static_cast<uint32_t>(h));
    LayoutVirtual(ram, object, 0x38, static_cast<uint32_t>(x), static_cast<uint32_t>(y));
    ram.W8(object, 1);
}
} // namespace
void PositionDisplayInstrumentPanel(const GuestRam &ram, uint32_t function, uint32_t object, uint32_t x, uint32_t y) {
    if (function != 0x3a7ab8 && function != 0x3a9008 && function != 0x3a9f00)
        throw std::logic_error("Unknown instrument position function");
    ram.W16(object + 6, static_cast<uint16_t>(y));
    ram.W16(object + 4, static_cast<uint16_t>(x));
    const auto aligned = [&](int32_t position, int32_t size, uint32_t flags) {
        if ((flags & 4) && ram.U32(0x6184f0))
            position += (flags & 8) ? 96 : -96;
        return position - ((flags & 3) == 0 ? 0 : (flags & 3) == 1 ? size : size >> 1);
    };
    const int32_t left = aligned(ram.S16(object + 4), ram.S16(object + 8), ram.U8(object + 1));
    const int32_t top = aligned(ram.S16(object + 6), ram.S16(object + 10), ram.U8(object + 2));
    const int32_t right = left + ram.S16(object + 8), bottom = top + ram.S16(object + 10),
                  center = left + ram.S16(object + 8) / 2;
    const auto child = [&](uint32_t offset, int32_t px, int32_t py, int32_t width, int32_t height, uint8_t h, uint8_t v,
                           bool size = true) {
        const uint32_t p = object + offset;
        ram.W16(p + 6, static_cast<uint16_t>(py));
        ram.W16(p + 4, static_cast<uint16_t>(px));
        if (size) {
            ram.W16(p + 10, static_cast<uint16_t>(height));
            ram.W16(p + 8, static_cast<uint16_t>(width));
        }
        ram.W8(p + 2, v);
        ram.W8(p + 1, h);
    };
    if (function == 0x3a9f00) {
        ram.W32(object + 0x30, ee::FpuCvtSW(static_cast<uint32_t>(top)));
        ram.W32(object + 0x2c, ee::FpuCvtSW(static_cast<uint32_t>(left)));
        ram.W32(object + 0x34, ee::FpuCvtSW(static_cast<uint32_t>(right)));
        ram.W32(object + 0x38, ee::FpuCvtSW(static_cast<uint32_t>(bottom)));
        child(0xe0, right - 36, bottom - 12, 0, 0, 1, 1, false);
        child(0x74, right - 145, bottom - 12, 0, 0, 1, 1, false);
        child(0x3c, right - 300, bottom - 12, 0, 0, 1, 1, false);
        child(0x150, 26, 455, 0, 0, 0, 1, false);
        return;
    }
    if (function == 0x3a9008) {
        child(0x50, center, bottom, 336, 102, 2, 1);
        child(0x6c, center - 168, bottom - 100, 130, 100, 0, 0);
        child(0xc8, center + 168, bottom - 100, 130, 100, 1, 0);
        ram.W16(object + 0x3c, static_cast<uint16_t>(center + 175));
        child(0x964, ram.S16(object + 0x3c), bottom - 21, 54, 54, 0, 1);
        child(0x9c0, center - 103, bottom - 45, 0, 0, 2, 1);
        child(0x9e8, center - 2, bottom - 41, 0, 0, 2, 1, false);
        child(0xa20, center, bottom - 64, 24, 26, 2, 1);
        child(0xad0, center + 103, bottom - 62, 8, 8, 2, 2);
        child(0xa78, center, bottom - 111, 44, 34, 2, 2);
        child(0xb0c, center - 294, bottom + 13, 40, 68, 0, 1);
        child(0xb3c, center - 199, bottom, 24, 24, 1, 2);
        ram.W32(object + 0xb74, 0x80e3b896);
        child(0xb80, center - 166, bottom, 24, 24, 1, 2);
        ram.W32(object + 0xbb8, 0x800000c8);
        child(0xbc4, center + 166, bottom, 24, 24, 0, 2);
        ram.W32(object + 0xbfc, 0x800000c8);
        child(0xc08, center, bottom - 24, 28, 9, 2, 1);
        child(0xc24, center, bottom, 214, 24, 2, 2);
        return;
    }
    const bool compact = ram.U8(object + 0x388) != 0;
    if (!compact && ram.U8(object + 0x18)) {
        child(0x2c, right - 26, bottom, 82, 28, 13, 1);
        child(0x48, right - 59, bottom - 8, 0, 0, 13, 1, false);
        child(0x80, left + 74, bottom, 86, 11, 4, 1);
        child(0xa8, left + 74, bottom - 12, 86, 11, 4, 1);
        child(0xd0, left + 26, bottom, 40, 68, 4, 1);
        return;
    }
    const uint8_t rightAlign = compact ? 1 : 13, leftAlign = compact ? 0 : 4;
    child(0x2c, right - 26, bottom - 44, 82, 26, rightAlign, 0);
    child(0x48, right - 59, bottom - 26, 0, 0, rightAlign, 1, false);
    child(0x100, right - 26, bottom, 160, 10, rightAlign, 1);
    child(0x124, right - 114, bottom - 44, 24, 26, rightAlign, 0);
    child(0x17c, right - 143, bottom - 45, 44, 32, rightAlign, 0);
    child(0x1d4, right - 142, bottom - 28, 8, 8, rightAlign, 0);
    child(0x210, left + (compact ? 0 : 26), bottom, 22, 66, leftAlign, 1);
    child(0xd0, left + (compact ? 32 : 58), bottom, 40, 68, leftAlign, 1);
    child(0x80, left + (compact ? 80 : 107), bottom - 30, 86, 11, leftAlign, 1);
    child(0xa8, left + (compact ? 80 : 107), bottom - 42, 86, 11, leftAlign, 1);
    if (compact) {
        ram.W8(object + 0x290, 0);
        child(0x2bc, left + 92, bottom, 24, 24, 2, 1);
        child(0x300, left + 120, bottom, 24, 24, 2, 1);
        child(0x344, left + 148, bottom, 24, 24, 2, 1);
    } else {
        child(0x290, center, bottom, 214, 24, 2, 1);
        child(0x344, left + 175, bottom, 24, 24, 6, 1);
        child(0x300, left + 147, bottom, 24, 24, 6, 1);
        child(0x2bc, left + 119, bottom, 24, 24, 6, 1);
    }
}
bool DisplayCompactInstruments(const GuestRam &ram, uint32_t display) {
    const uint32_t view = ram.U32(display + 0x1c), state = ram.U8(display + 0x48);
    return view != 8 && view != 9 && ram.U8(display + 0x46) && (state == 0 || state == 3) &&
           (ram.U32(display + 0x58) & 4);
}
uint32_t DisplayInstrumentKind(const GuestRam &ram, uint32_t display, uint32_t preferred) {
    const uint32_t view = ram.U32(display + 0x1c);
    if (view == 8)
        return 1;
    if (view == 9)
        return 3;
    if (ram.U32(display + 0x20) == 1)
        return 2;
    if (DisplayCompactInstruments(ram, display))
        preferred = 1;
    const uint32_t entries = ram.U32(ram.U32(ram.U32(display + 4) + 0x60) + 8);
    const uint32_t entry = ram.U32(entries + static_cast<uint32_t>(ram.S8(display + 0x2e)) * 4);
    const uint32_t physics = ram.U32(ram.U32(entry + 0x18) + 0x10);
    if (ram.U8(physics + 0x246) == 3)
        preferred = DisplayCompactInstruments(ram, display) ? 1 : 4;
    return ram.U8(physics + 0x32) == 2 ? 1 : preferred;
}
void ResetDisplayLayout(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext) {
    for (uint32_t off : {0x1108u, 0x1300u, 0x1398u, 0x13f0u, 0x1438u, 0x14a8u, 0x1518u, 0x1588u, 0x15f8u, 0x16d8u,
                         0x1748u, 0x17bcu, 0x228cu})
        ram.W8(display + off, 0);
    ResetDisplayPanel(ram, display + 0x228c, ext);
    ram.W8(display + 0x10e4, 0);
    ram.W32(display + 0x1104, ram.U32(0x6a14c4));
    for (uint32_t off : {0x23dcu, 0x291cu, 0x252cu, 0x2a6cu, 0x2bbcu, 0x108u, 0xd58u, 0x39fcu, 0x1668u, 0x1684u,
                         0x16a0u, 0x16bcu, 0x2d78u, 0x2da0u})
        ram.W8(display + off, 0);
}
void ApplyDisplayLayoutTable(const GuestRam &ram, uint32_t display, uint32_t table) {
    while (table) {
        // This original branch recurses on the same table forever. Refuse malformed/uncovered input.
        if (ram.U32(table + 4))
            throw std::logic_error("Nonterminating display layout table");
        if (!ram.U32(table))
            return;
        const uint32_t object = display + ram.U32(table) - 1;
        LayoutVirtual(ram, object, 0x48, ram.U8(table + 24), ram.U8(table + 28));
        LayoutVirtual(ram, object, 0x40, ram.U32(table + 16), ram.U32(table + 20));
        LayoutVirtual(ram, object, 0x38, ram.U32(table + 8), ram.U32(table + 12));
        ram.W8(object, 1);
        table += 36;
    }
}
void ApplyDisplayInstruments(const GuestRam &ram, uint32_t display, uint32_t preferred) {
    const uint32_t kind = DisplayInstrumentKind(ram, display, preferred);
    // Layout records built on the original stack, expressed as positions and sizes of native components.
    struct Item {
        uint32_t offset;
        int32_t x, y, w, h;
        uint32_t horizontal, vertical;
    };
    constexpr Item layouts[][4] = {
        {{0x108, 320, 452, 640, 0, 2, 1}, {0x228c, 320, 348, 0, 0, 2, 1}, {0x23dc, 24, 328, 280, 0, 4, 1}, {}},
        {{0xd58, 320, 464, 640, 0, 2, 1},
         {0x228c, 320, 430, 240, 0, 2, 1},
         {0x23dc, 320, 430, 240, 0, 2, 1},
         {0x10e4, 320, 450, 85, 85, 2, 2}},
        {{0xd58, 320, 463, 640, 0, 2, 1}, {0x228c, 320, 400, 0, 0, 2, 1}, {0x2da0, 0, 480, 640, 42, 0, 1}, {}},
        {{0xd58, 213, 464, 426, 0, 6, 1}, {0x228c, 203, 380, 0, 0, 6, 1}, {0x23dc, 203, 410, 240, 0, 6, 1}, {}},
        {{0x39fc, 617, 459, 406, 42, 1, 1}, {0x23dc, 24, 360, 280, 0, 4, 1}, {}, {}},
        {{}, {}, {}, {}}};
    if (kind > 5) {
        ram.W32(display + 0x14, 0);
        return;
    }
    ram.W32(display + 0x14, display + (kind == 0 ? 0x108 : kind == 4 ? 0x39fc : 0xd58));
    if (kind == 1 || kind == 3)
        ram.W8(display + 0x10e0, kind == 3 ? 1 : 0);
    for (const auto &item : layouts[kind])
        if (item.offset)
            Place(ram, display + item.offset, item.x, item.y, item.w, item.h, item.horizontal, item.vertical);
    // These two calls are direct, so they do not use the object's virtual delta.
    const bool wide = ram.U32(0x6184f0) != 0;
    ram.W16(display + 0x2da6, 480);
    ram.W16(display + 0x2da4, wide ? static_cast<uint16_t>(-107) : 0);
    ram.W16(display + 0x2daa, 42);
    ram.W16(display + 0x2da8, wide ? 854 : 640);
}
void ConfigureDisplayLayout(const GuestRam &ram, uint32_t display, uint32_t view, uint32_t mode, uint32_t preferred,
                            DisplayMessageExternals &ext) {
    if (view == 8 || view == 9) {
        ApplyDisplayLayoutTable(ram, display, view == 8 ? 0x6a0de0 : 0x6a0fd8);
        ApplyDisplayInstruments(ram, display, view == 8 ? 1 : 3);
        if (view == 8)
            ram.W32(display + 0x6c, 0x43700000);
        SetDisplayPicture(ram, display + 0x16a0, 0x6a11f8, ext);
        SetDisplayPicture(ram, display + 0x16bc, 0x6a1208, ext);
        return;
    }
    const bool alternate = view == 2 || ram.U8(display + 0x38);
    SetDisplayPicture(ram, display + 0x16a0, alternate ? 0x6a1218 : 0x6a11f8, ext);
    SetDisplayPicture(ram, display + 0x16bc, alternate ? 0x6a11f8 : 0x6a1208, ext);
    if (mode == 0 || mode == 2 || mode == 3) {
        ApplyDisplayLayoutTable(ram, display, 0x6a09a8);
        ApplyDisplayLayoutTable(ram, display, alternate ? 0x6a08f0 : 0x6a0838);
        if (mode == 0 || ram.U32(display + 0x64))
            ApplyDisplayInstruments(ram, display, preferred);
    } else if (mode == 1) {
        ApplyDisplayLayoutTable(ram, display, 0x6a0ba0);
        ApplyDisplayInstruments(ram, display, preferred);
        SetDisplayPicture(ram, display + 0x16a0, 0x6a1218, ext);
    } else if (mode == 4)
        ApplyDisplayLayoutTable(ram, display, 0x6a0d50);
}
void RefreshDisplayLayout(const GuestRam &ram, uint32_t display, uint32_t preferred, DisplayMessageExternals &ext) {
    uint32_t vt = ram.U32(display);
    const bool license = ram.U32(vt + 0x11c) == 0x3bd3b0;
    if (ram.U32(vt + 0x11c) != 0x3a16a8 && !license)
        throw std::logic_error("Unbound display layout reset virtual");
    ResetDisplayLayout(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x118)), ext);
    if (license) ResetLicenseDisplayLayoutMembers(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x118)));
    vt = ram.U32(display);
    if (ram.U32(vt + 0x114) != (license ? 0x3bd808u : 0x3a2360u))
        throw std::logic_error("Unbound display layout configuration virtual");
    ConfigureDisplayLayout(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x110)), ram.U32(display + 0x1c),
                           ram.U32(display + 0x20), preferred, ext);
    if (license) ConfigureLicenseDisplayLayoutMembers(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x110)));
}
} // namespace gt4::game::race
