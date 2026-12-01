#include "game/race/display_construct.h"
#include "game/race/display_timing.h"
#include "game/race/display_options.h"
#include "ee/fpu.h"
#include <cstdio>
#include <stdexcept>
#include <string>
namespace gt4::game::race {
namespace {
void CopyText(const GuestRam &ram, uint32_t to, uint32_t from) {
    for (uint32_t k = 0;; ++k) {
        const uint8_t ch = ram.U8(from + k);
        ram.W8(to + k, ch);
        if (!ch)
            break;
    }
}
void Align(const GuestRam &ram, uint32_t object, uint8_t x, uint8_t y) {
    ram.W8(object + 2, y);
    ram.W8(object + 1, x);
}
void EmptyValueLabel(const GuestRam &ram, uint32_t object) {
    for (uint32_t k = 0; k < 32; ++k)
        ram.W8(object + 0x46 + k, 0);
    ram.W32(object + 0x24, 0);
}
void ValueBase(const GuestRam &ram, uint32_t object) {
    ConstructDisplayObject(ram, object);
    ram.W32(object + 0x14, 0x67f958);
    ram.W32(object + 0x1c, 0x80b3b3b3);
    ram.W32(object + 0x18, 0x80c8c8c8);
    ram.W32(object + 0x20, 0);
    ram.W32(object + 0x24, 0);
    DisplayEnvelopeInit(ram, object + 0x28);
    ram.W8(object + 0x44, 0);
    ram.W8(object + 0x45, 0);
    EmptyValueLabel(ram, object);
    DisplayEnvelopeRise(ram, object + 0x28, 0);
}
void RichCount(const GuestRam &ram, uint32_t object) {
    ValueBase(ram, object);
    ram.W32(object + 0x68, 0xffffffff);
    ram.W32(object + 0x14, 0x67f0b0);
    ram.W32(object + 0x70, 9999999);
    ram.W32(object + 0x6c, 0);
    ram.W32(object + 0x74, 0);
    ram.W8(object + 0x78, 0);
    ram.W8(object + 2, 0);
    ram.W8(object + 1, 1);
}
} // namespace
void ConstructRaceDisplay(const GuestRam &ram, uint32_t display, DisplayConstructionExternals &ext) {
    ram.W32(display, 0x67e278);
    ext.AcquireTextResources();
    DisplayEnvelopeInit(ram, display + 0xbc);
    // 00574d78 -> 005763b8, the 48-byte recursive mutex starts without an allocated kernel semaphore.
    for (uint32_t off = 0; off < 48; off += 4)
        ram.W32(display + 0xd8 + off, off == 24 || off == 28 || off == 36 ? 0xffffffff : 0);
    constexpr uint32_t members[][2] = {
        {0x108, 0x3a84f0},  {0xd58, 0x3a7538},  {0x10e4, 0x3a5cc8}, {0x1108, 0x3bec40}, {0x1170, 0x3a3900},
        {0x11b0, 0x3a49a0}, {0x1300, 0x3ab198}, {0x1398, 0x3a3ae0}, {0x13f0, 0x3a4600}, {0x1438, 0x3a4360},
        {0x14a8, 0x3a4360}, {0x1518, 0x3a4360}, {0x1588, 0x3a4360}, {0x15f8, 0x3a4360}, {0x1668, 0x3a5288},
        {0x1684, 0x3a5288}, {0x16a0, 0x3a5288}, {0x16bc, 0x3a5288}, {0x16d8, 0x3a6368}, {0x1748, 0x3a6368},
        {0x17b8, 0x3dd7c8}, {0x17bc, 0x3a4e68}, {0x228c, 0x3a49a0}, {0x23dc, 0x3a49a0}, {0x252c, 0x3a49a0},
        {0x267c, 0x3a49a0}, {0x27cc, 0x3a49a0}, {0x291c, 0x3a49a0}, {0x2a6c, 0x3a49a0}, {0x2bbc, 0x3ae5a8},
        {0x2d14, 0x3a65c0}, {0x2d78, 0x3a5998}, {0x2da0, 0x3adda8}, {0x39fc, 0x3a9d80}, {0x3c50, 0x3ac3e8},
        {0x3e30, 0x3ac818}, {0x3e60, 0x3ace18}, {0x3e98, 0x3ad4d8}, {0x3eec, 0x3ae2d8}};
    for (const auto &member : members) {
        if (member[1] == 0x3a49a0)
            ConstructDisplayPanel(ram, display + member[0], ext);
        else if (member[1] == 0x3a4e68)
            ConstructDisplayQueue(ram, display + member[0], ext);
        else if (!ConstructDisplayComponent(ram, member[1], display + member[0], ext))
            throw std::logic_error("Unbound display constructor member");
    }
    ram.W32(display + 4, 0);
    ram.W8(display + 0x30, 0);
    ram.W32(display + 0x44, ram.U32(display + 0x44) & 0xff000000);
    ram.W32(display + 0x24, 0xffffffff);
    ram.W32(display + 0x28, 0xfffffff6);
    ram.W32(display + 0x30, ram.U8(display + 0x30));
    ram.W32(display + 0x38, 0x1000000);
    ram.W32(display + 0x3c, 1);
    ram.W32(display + 0x40, ram.U8(display + 0x40));
    ram.W8(display + 0x48, 1);
    for (uint32_t off = 8; off <= 0x20; off += 4)
        ram.W32(display + off, 0);
    for (uint32_t off = 0x2c; off <= 0x2f; ++off)
        ram.W8(display + off, 0);
    ram.W32(display + 0x34, 0);
    ram.W8(display + 0x47, 0);
    for (uint32_t off = 0x4c; off <= 0x58; off += 4)
        ram.W32(display + off, 0);
    ram.W32(display + 0x64, 0);
    if (!ram.U32(0x621510))
        ext.LoadPictureResources();
    ram.W32(0x621510, ram.U32(0x621510) + 1);
}
bool ConstructDisplayComponent(const GuestRam &ram, uint32_t function, uint32_t object, DisplayMessageExternals &ext) {
    switch (function) {
    case 0x3a3900:
        ram.W32(object, 0);
        ConstructDisplayBlink(ram, object + 4);
        DisplayEnvelopeInit(ram, object + 0x24);
        return true;
    case 0x3a3ae0:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x14, 0x67fa60);
        ram.W32(object + 0x20, 0);
        DisplayEnvelopeInit(ram, object + 0x24);
        DisplayEnvelopeRise(ram, object + 0x24, 0);
        return true;
    case 0x3a4280:
        ValueBase(ram, object);
        return true;
    case 0x3a4360:
        ValueBase(ram, object);
        ram.W32(object + 0x18, 0x80c8c8c8);
        ram.W32(object + 0x14, 0x67f900);
        ram.W32(object + 0x6c, 0xffffffff);
        ram.W32(object + 0x68, 0);
        return true;
    case 0x3a4600:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67f8a8);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x20, 3);
        ram.W32(object + 0x44, 0x3f666666);
        return true;
    case 0x3a5288:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0x80ffffff);
        ram.W32(object + 0x14, 0x67f790);
        return true;
    case 0x3a5998:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x24, 0);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x14, 0x67f278);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x20, 0);
        return true;
    case 0x3a5cc8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67f738);
        ram.W32(object + 0x20, ram.U32(0x6a14c0));
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        return true;
    case 0x3a6368:
        ValueBase(ram, object);
        ram.W32(object + 0x6c, 0);
        ram.W32(object + 0x14, 0x67f688);
        ram.W32(object + 0x68, 0xbf800000);
        return true;
    case 0x3a65c0:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x14, 0x67f628);
        ram.W32(object + 0x20, 0);
        ram.W32(object + 0x24, 0);
        DisplayEnvelopeInit(ram, object + 0x28);
        ConstructDisplayBlink(ram, object + 0x44);
        return true;
    case 0x3aaee0:
        RichCount(ram, object);
        return true;
    case 0x3ab198:
        RichCount(ram, object);
        ram.W32(object + 0x14, 0x67f058);
        EmptyValueLabel(ram, object);
        ram.W32(object + 0x18, 0x80c8c8c8);
        ram.W32(object + 0x1c, 0x80b3b3b3);
        return true;
    case 0x3ac818:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x14, 0x67eee0);
        ram.W32(object + 0x20, 0);
        ram.W32(object + 0x24, 0);
        ram.W32(object + 0x2c, 0);
        ram.W32(object + 0x28, 0);
        return true;
    case 0x3ace18:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x14, 0x67ee80);
        for (uint32_t off = 0x20; off <= 0x30; off += 4)
            ram.W32(object + off, 0);
        return true;
    case 0x3ad4d8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67ee20);
        DisplayEnvelopeInit(ram, object + 0x20);
        ResetDisplayMtr(ram, object);
        return true;
    case 0x3adda8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67edc0);
        DisplayEnvelopeInit(ram, object + 0x20);
        ConstructDisplayPanel(ram, object + 0x3c, ext);
        ConstructDisplayQueue(ram, object + 0x18c, ext);
        ResetDisplayTooltip(ram, object, ext);
        return true;
    case 0x3ae2d8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x14, 0x67e880);
        ram.W32(object + 0x20, 0);
        ram.W32(object + 0x24, 0);
        DisplayEnvelopeInit(ram, object + 0x28);
        DisplayEnvelopeReset(ram, object + 0x28);
        return true;
    case 0x3ae5a8:
        ConstructDisplayPanel(ram, object, ext);
        ram.W32(object + 0x154, 0);
        ram.W32(object + 0x150, 0);
        ram.W32(object + 0x14, 0x67e820);
        return true;
    case 0x3bec40:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67e448);
        ConstructDisplayBlink(ram, object + 0x48);
        ram.W32(object + 0x18, 0);
        for (uint32_t i = 0; i < 6; ++i)
            ram.W32(object + 0x30 - i * 4, 0);
        ram.W32(object + 0x44, 0);
        ram.W32(object + 0x40, 0);
        return true;
    case 0x3dd7c8:
        ram.W32(object, 0);
        return true;
    case 0x3a3f10:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67fa08);
        ram.W32(object + 0x2c, 0x80e3b896);
        ram.W32(object + 0x28, 0);
        for (uint32_t k = 0; k < 11; ++k)
            ram.W8(object + 0x18 + k, ram.U8(0x6a1420 + k));
        for (uint32_t off = 0x30; off <= 0x36; off += 2)
            ram.W16(object + off, 0);
        return true;
    case 0x3a5760:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x1c, 0x80e3b896);
        ram.W32(object + 0x14, 0x67f2d0);
        ram.W32(object + 0x24, 0);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x20, 0);
        return true;
    case 0x3a5f70:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x14, 0x67f6e0);
        ram.W32(object + 0x1c, 0x80877b80);
        for (uint32_t off = 0x20; off <= 0x2c; off += 4)
            ram.W32(object + off, 0);
        return true;
    case 0x3a6b70:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67f570);
        ConstructDisplayBlink(ram, object + 0x18);
        ram.W8(object + 0x40, 0);
        ram.W32(object + 0x38, 0x80ffffff);
        ram.W32(object + 0x3c, 0);
        SetDisplayBlinkPeriod(ram, object + 0x18, 0x3e4ccccc, 0x3f000000);
        SetDisplayBlinkRates(ram, object + 0x18, 0, 0x3d8f5c28);
        SetDisplayBlinkRepeat(ram, object + 0x18, 0xffffffff, 0);
        return true;
    case 0x3a6ce0:
    case 0x3a6fa8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, function == 0x3a6ce0 ? 0x67f508 : 0x67f4a0);
        ConstructDisplayBlink(ram, object + 0x18);
        DisplayEnvelopeInit(ram, object + 0x38);
        ram.W32(object + 0x54, 0);
        if (function == 0x3a6fa8) {
            SetDisplayBlinkPeriod(ram, object + 0x18, 0x3e199999, 0x3ea8f5c2);
            SetDisplayBlinkRates(ram, object + 0x18, 0x3ca3d70a, 0x3d75c28f);
        }
        return true;
    case 0x3a7268:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67f438);
        ConstructDisplayBlink(ram, object + 0x1c);
        SetDisplayBlinkPeriod(ram, object + 0x1c, 0x3e199999, 0x3e4ccccc);
        SetDisplayBlinkRates(ram, object + 0x1c, 0x3ca3d70a, 0x3e199999);
        return true;
    case 0x3a73f8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x28, 0);
        ram.W32(object + 0x14, 0x67ec88);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W8(object + 0x20, 0);
        ram.W8(object + 0x21, 0);
        ram.W8(object + 0x22, 0);
        ram.W32(object + 0x24, 0);
        return true;
    case 0x3a99b8:
    case 0x3a9b58:
        ValueBase(ram, object);
        ram.W32(object + 0x68, 0);
        if (function == 0x3a9b58)
            ram.W32(object + 0x6c, 0);
        ram.W32(object + 0x14, function == 0x3a99b8 ? 0x67f220 : 0x67f1c8);
        return true;
    case 0x3aa268:
        ram.W32(object + 8, 0);
        ram.W32(object + 4, 0x40400000);
        ram.W32(object + 0x14, 0x3f800000);
        ram.W32(object + 0xc, 0x3f800000);
        ram.W32(object + 0x10, 0x3f800000);
        ram.W32(object + 0x20, 0);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        return true;
    case 0x3aa3f8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67f160);
        for (uint32_t i = 0; i < 5; ++i)
            ConstructDisplayComponent(ram, 0x3aa268, object + 0x28 + i * 0x24, ext);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W8(object + 0x24, 0);
        ram.W32(object + 0x20, 0);
        return true;
    case 0x3ab1f0:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67f3d8);
        ram.W32(object + 0x28, 0x80e3b896);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x20, 0x40000000);
        ram.W32(object + 0x24, 0x3f71a515);
        ram.W32(object + 0x1c, 0);
        return true;
    case 0x3ab3f8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x28, 0x80c0c0c0);
        ram.W32(object + 0x14, 0x67f380);
        ram.W32(object + 0x20, 1);
        ram.W32(object + 0x24, 0x40000000);
        ram.W32(object + 0x2c, 0);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        return true;
    case 0x3a53f0:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x14, 0x67f328);
        for (uint32_t i = 0; i < 2; ++i)
            ConstructDisplayComponent(ram, 0x3ab3f8, object + 0x20 + i * 0x30, ext);
        for (uint32_t i = 0; i < 2; ++i) {
            const uint32_t part = object + 0x20 + i * 0x30;
            ram.W8(part + 2, 0);
            ram.W8(part + 1, 0);
            ram.W32(part + 0x20, 0);
            ram.W32(part + 0x24, 0);
            ram.W32(part + 0x2c, 0);
        }
        ram.W32(object + 0x48, 0x80e3b896);
        ram.W32(object + 0x78, 0x800000f0);
        return true;
    case 0x3aba80:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67efa0);
        ConstructDisplayBlink(ram, object + 0x4c);
        for (uint32_t off = 0x18; off <= 0x44; off += 4)
            ram.W32(object + off, 0);
        ram.W32(object + 0x6c, 0);
        ram.W8(object + 0x48, 0);
        ram.W8(object + 0x49, 0);
        SetDisplayBlinkPeriod(ram, object + 0x4c, 0x3e4ccccc, 0x3f000000);
        SetDisplayBlinkRates(ram, object + 0x4c, 0x3d4ccccc, 0x3dcccccc);
        SetDisplayBlinkRepeat(ram, object + 0x4c, 0, 0);
        return true;
    case 0x3ac3e8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x14, 0x67ef40);
        for (uint32_t i = 0; i < 4; ++i)
            ConstructDisplayComponent(ram, 0x3aba80, object + 0x20 + i * 0x70, ext);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x18, 0);
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t part = object + 0x20 + i * 0x70;
            ram.W32(part + 0x6c, i);
            ram.W32(part + 0x18, 0);
            ram.W16(part + 6, 0);
            ram.W16(part + 4, 0);
            ram.W16(part + 10, 128);
            ram.W16(part + 8, 128);
            ram.W8(part + 2, 0);
            ram.W8(part + 1, 0);
        }
        return true;
    case 0x3a9d80:
        ConstructDisplayComponent(ram, 0x3a73f8, object, ext);
        ram.W32(object + 0x14, 0x67e8e0);
        ConstructDisplayComponent(ram, 0x3a3f10, object + 0x3c, ext);
        ConstructDisplayComponent(ram, 0x3a99b8, object + 0x74, ext);
        ConstructDisplayComponent(ram, 0x3a9b58, object + 0xe0, ext);
        ConstructDisplayComponent(ram, 0x3aa3f8, object + 0x150, ext);
        ConstructDisplayBlink(ram, object + 0x22c);
        ram.W32(object + 0x68, 0x80e3b896);
        for (uint32_t k = 0;; ++k) {
            const uint8_t ch = ram.U8(0x6a1638 + k);
            ram.W8(object + 0x54 + k, ch);
            if (!ch)
                break;
        }
        ram.W32(object + 0x8c, 0x80b58f43);
        ram.W32(object + 0xf8, 0x800363fd);
        SetDisplayBlinkPeriod(ram, object + 0x22c, 0x3e4ccccc, 0x3f000000);
        SetDisplayBlinkRates(ram, object + 0x22c, 0, 0x3d8f5c28);
        SetDisplayBlinkRepeat(ram, object + 0x22c, 0xffffffff, 0);
        return true;
    case 0x3be1d8:
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x14, 0x681580);
        ram.W8(object, 1);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x20, 0);
        return true;
    case 0x3be848:
    case 0x3ec900:
        ConstructDisplayComponent(ram, 0x3be1d8, object, ext);
        ram.W32(object + 0x14, function == 0x3be848 ? 0x681488 : 0x683a98);
        return true;
    case 0x3be238:
        ConstructDisplayComponent(ram, 0x3be1d8, object, ext);
        ram.W32(object + 0x14, 0x6814f0);
        ram.W32(object + 0x28, 0x80000000);
        ram.W32(object + 0x30, ram.U32(0x6a28a0));
        ram.W8(object + 0x34, 8);
        ram.W32(object + 0x2c, 0x80ffffff);
        ram.W32(object + 0x24, 0);
        ram.W32(object + 0x3c, 0x3f000000);
        ram.W32(object + 0x38, 0x3f000000);
        ram.W32(object + 0x44, 0x43160000);
        ram.W32(object + 0x40, ee::FpuMul(0x43160000, 0x3f800000, nullptr));
        ram.W32(object + 0x20, 0x3f800000);
        ram.W32(object + 0x1c, 0);
        ram.W32(object + 0x4c, ee::FpuAdd(0x43938000, 0x42b40000, nullptr));
        ram.W32(object + 0x48, ee::FpuAdd(0x42820000, 0x42b40000, nullptr));
        ram.W32(object + 0x50, 0xbdcccccc);
        ram.W32(object + 0x54, 0x3f733333);
        return true;
    case 0x3eb7a0:
    case 0x407568: {
        ConstructDisplayComponent(ram, 0x3be238, object, ext);
        const bool boost = function == 0x407568;
        ram.W32(object + 0x14, boost ? 0x686298 : 0x683a08);
        if (boost) {
            ram.W32(object + 0x20, 0x40199999);
            ram.W32(object + 0x1c, 0);
        }
        ram.W32(object + 0x3c, boost ? 0 : 0x41700000);
        ram.W32(object + 0x38, boost ? 0 : 0x3f800000);
        const uint32_t radius = boost ? 0x41d80000 : 0x42700000;
        ram.W32(object + 0x44, radius);
        ram.W32(object + 0x40, ee::FpuMul(radius, 0x3f800000, nullptr));
        ram.W32(object + 0x4c, ee::FpuAdd(boost ? 0x4357ffff : 0x438a0000, 0x42b40000, nullptr));
        ram.W32(object + 0x48, ee::FpuAdd(boost ? 0 : 0x42600000, 0x42b40000, nullptr));
        ram.W32(object + 0x2c, 0x80ffffff);
        ram.W32(object + 0x50, boost ? 0xbf000000 : 0xbe9e90ff);
        ram.W32(object + 0x54, boost ? 0x3f599999 : 0x3f7617c1);
        ram.W8(object + 0x34, 5);
        ram.W32(object + 0x28, 0x80000000);
        return true;
    }
    case 0x3ec330:
        ConstructDisplayComponent(ram, 0x3be238, object, ext);
        ram.W32(object + 0x14, 0x683b90);
        for (uint32_t off = 0x5c; off < 0x85c; ++off)
            ram.W8(object + off, 0);
        ram.W32(object + 0x85c, 0);
        ram.W32(object + 0x864, (object + 0x6b) & 0xfffffff0);
        ram.W32(object + 0x868, (object + 0x46b) & 0xfffffff0);
        ram.W32(object + 0x88c, 0x3f733333);
        ram.W32(object + 0x890, 0x3cf5c28f);
        ram.W32(object + 0x898, 0x80000099);
        ram.W32(object + 0x860, 0);
        ram.W32(object + 0x894, 0);
        CopyText(ram, object + 0x86c, 0x6a3ce8);
        ram.W32(object + 0x28, 0x80000000);
        ram.W32(object + 0x2c, 0x80ffffff);
        return true;
    case 0x3ec848:
        ConstructDisplayComponent(ram, 0x3ec330, object, ext);
        ram.W32(object + 0x14, 0x683b00);
        ram.W32(object + 0x3c, 0x41700000);
        ram.W32(object + 0x38, 0xbf800000);
        ram.W32(object + 0x44, 0x42700000);
        ram.W32(object + 0x40, ee::FpuMul(0x42700000, 0x3f800000, nullptr));
        ram.W32(object + 0x88c, 0x3f2eeeee);
        ram.W32(object + 0x4c, ee::FpuAdd(0x43980000, 0x42b40000, nullptr));
        ram.W32(object + 0x48, ee::FpuAdd(0x42a80000, 0x42b40000, nullptr));
        ram.W32(object + 0x50, 0xbe9e90ff);
        ram.W32(object + 0x54, 0x3f7617c1);
        CopyText(ram, object + 0x86c, 0x6a3dc8);
        return true;
    case 0x3a4118: {
        ConstructDisplayObject(ram, object);
        ram.W32(object + 0x18, 0);
        ram.W32(object + 0x14, 0x67f9b0);
        // 003a4248 formats the immutable CORE pattern with width=6, then clears the value.
        std::string pattern;
        for (uint32_t p = 0x6a1450; ram.U8(p); ++p)
            pattern.push_back(static_cast<char>(ram.U8(p)));
        char out[16];
        const int n = std::snprintf(out, sizeof out, pattern.c_str(), 6);
        if (n < 0 || n >= static_cast<int>(sizeof out))
            throw std::logic_error("Invalid CORE odometer pattern");
        ram.WBlock(object + 0x20, out, static_cast<uint32_t>(n) + 1);
        ram.W32(object + 0x1c, 0);
        return true;
    }
    case 0x3a7538: {
        ConstructDisplayComponent(ram, 0x3a73f8, object, ext);
        ram.W32(object + 0x14, 0x67eb50);
        constexpr uint32_t members[][2] = {{0x2c, 0x3a5288},  {0x48, 0x3a3f10},  {0x80, 0x3a5760},  {0xa8, 0x3a5760},
                                           {0xd0, 0x3a5f70},  {0x100, 0x3ec900}, {0x124, 0x3a6ce0}, {0x17c, 0x3a6fa8},
                                           {0x1d4, 0x3a7268}, {0x210, 0x3a53f0}, {0x290, 0x3ab1f0}, {0x2bc, 0x3a6b70},
                                           {0x300, 0x3a6b70}, {0x344, 0x3a6b70}};
        for (const auto &m : members)
            ConstructDisplayComponent(ram, m[1], object + m[0], ext);
        ram.W16(object + 0x10a, 24);
        ram.W16(object + 0x108, 48);
        Align(ram, object + 0x48, 1, 1);
        Align(ram, object + 0x80, 0, 1);
        Align(ram, object + 0xa8, 0, 1);
        ram.W32(object + 0xc4, 0x800000f0);
        Align(ram, object + 0xd0, 0, 1);
        Align(ram, object + 0x100, 1, 1);
        Align(ram, object + 0x124, 1, 0);
        ram.W8(object + 0x17c, 1);
        Align(ram, object + 0x17c, 1, 0);
        Align(ram, object + 0x1d4, 1, 0);
        Align(ram, object + 0x210, 0, 1);
        ram.W8(object + 0x290, 1);
        Align(ram, object + 0x290, 2, 1);
        Align(ram, object + 0x344, 2, 1);
        ram.W32(object + 0x37c, 0x800000c8);
        Align(ram, object + 0x2bc, 2, 1);
        ram.W32(object + 0x2f4, 0x80e3b896);
        Align(ram, object + 0x300, 2, 1);
        ram.W32(object + 0x338, 0x800000c8);
        ram.W8(object + 0x388, 0);
        return true;
    }
    case 0x3a84f0: {
        ConstructDisplayComponent(ram, 0x3a73f8, object, ext);
        ram.W32(object + 0x14, 0x67ea18);
        constexpr uint32_t members[][2] = {{0x50, 0x3a5288},  {0x6c, 0x3eb7a0},  {0xc8, 0x3ec848},  {0x964, 0x407568},
                                           {0x9c0, 0x3a4118}, {0x9e8, 0x3a3f10}, {0xa20, 0x3a6ce0}, {0xa78, 0x3a6fa8},
                                           {0xad0, 0x3a7268}, {0xb0c, 0x3a5f70}, {0xb3c, 0x3a6b70}, {0xb80, 0x3a6b70},
                                           {0xbc4, 0x3a6b70}, {0xc08, 0x3a5288}, {0xc24, 0x3ab1f0}};
        for (const auto &m : members)
            ConstructDisplayComponent(ram, m[1], object + m[0], ext);
        for (uint32_t off : {0x2cu, 0x4cu, 0x30u, 0x34u, 0x38u, 0x40u, 0x44u, 0x48u})
            ram.W32(object + off, 0);
        ram.W16(object + 0x3c, 0);
        ram.W32(object + 0xa14, 0x80e3b896);
        // Repeated 003a4248(width=6) preserves the constructor's already identical text/value.
        ram.W8(object + 0xa78, 1);
        ram.W8(object + 0xc24, 1);
        return true;
    }
    default:
        return false;
    }
}
} // namespace gt4::game::race
