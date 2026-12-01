// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/result_lifecycle.h"
#include "game/strobe/construct.h"
#include <cstdio>
namespace gt4::game::race {
void ResultClockText(const GuestRam &ram, uint32_t output, int32_t milliseconds) {
    if (milliseconds == 359999999) {
        for (uint32_t i = 0; i < 10; ++i)
            ram.W8(output + i, ram.U8(0x6a37a8 + i));
        return;
    }
    // The original uses DIVU at each step, including when a time difference wrapped below zero.
    const uint32_t raw = static_cast<uint32_t>(milliseconds);
    const int32_t seconds = static_cast<int32_t>(raw / 1000), minutes = seconds / 60, hours = minutes / 60;
    char text[64];
    const int length = hours ? std::snprintf(text, sizeof text, "%d:%02d'%02d.%03d", hours, minutes % 60, seconds % 60,
                                            static_cast<int32_t>(raw % 1000))
                             : std::snprintf(text, sizeof text, "%d'%02d.%03d", minutes % 60, seconds % 60,
                                             static_cast<int32_t>(raw % 1000));
    ram.WBlock(output, text, static_cast<uint32_t>(length + 1));
}
void ResultRowTime(const GuestRam &ram, uint32_t row, int32_t milliseconds, bool difference) {
    ResultClockText(ram, row + 5, milliseconds);
    ram.W8(row + 4, difference ? '+' : ' ');
    ram.W32(row + 0xb4, 1);
}
void ResultRowLaps(const GuestRam &ram, uint32_t row, int32_t laps, bool difference) {
    char text[32];
    const int length = std::snprintf(text, sizeof text, "%c%d", difference ? '+' : ' ', laps);
    ram.WBlock(row + 4, text, static_cast<uint32_t>(length + 1));
    const uint32_t source = ram.U32(ram.U32(0x621870) + (laps < 2 ? 0x138 : 0x13c));
    uint32_t i = 0;
    uint8_t byte;
    do {
        byte = ram.U8(source + i);
        ram.W8(row + 4 + static_cast<uint32_t>(length) + i++, byte);
    } while (byte);
    ram.W32(row + 0xb4, 1);
}
void ResultFinishTime(const GuestRam &ram, uint32_t self, uint32_t index, uint32_t time, uint32_t laps, bool timedRace) {
    const uint32_t row = self + 0x68 + 0xc0 * index;
    if (!index) {
        ram.W32(self + 0x4e8, time);
        ram.W32(self + 0x4ec, laps);
    }
    if (timedRace && (!index || ram.U32(self + 0x4ec) != laps))
        ResultRowLaps(ram, row, static_cast<int32_t>(laps), false);
    else if (ram.U32(self + 0x4ec) == laps)
        ResultRowTime(ram, row, static_cast<int32_t>(index ? time - ram.U32(self + 0x4e8) : time), index != 0);
    else
        ResultRowLaps(ram, row, static_cast<int32_t>(ram.U32(self + 0x4ec) - laps), true);
}
void ResultConstruct(const GuestRam &ram, uint32_t self) {
    ram.W32(self + 0x64, 0xffffffffu);
    ram.W32(self + 12, 0x683288);
    for (uint32_t offset : {0u, 4u, 8u, 0x54u, 0x58u, 0x5cu})
        ram.W32(self + offset, 0);
}
void ResultRowInitialize(const GuestRam &ram, uint32_t row) {
    const uint32_t source = ram.U32(ram.U32(0x621870) + 0x134);
    uint32_t offset = 0;
    uint8_t byte;
    do {
        byte = ram.U8(source + offset);
        ram.W8(row + 4 + offset++, byte);
    } while (byte);
    ram.W32(row, 0xffffffffu);
    ram.W8(row + 0x24, ram.U8(0x6a3800));
    ram.W8(row + 0x34, ram.U8(0x6a3800));
    ram.W32(row + 0xbc, 0xbf800000);
    ram.W32(row + 0xb4, 1);
    ram.W32(row + 0xb8, 0xffffffffu);
}
void ResultInitialize(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t mode, uint32_t sp,
                      strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 48;
    ram.W32(self, 0);
    ram.W32(self + 0x4f8, org);
    ram.W32(self + 0x4f0, 0);
    ram.W32(self + 0x4f4, ram.U32(ram.U32(org + 0x60)));
    ram.W32(self + 0x10, mode < 2);
    ram.W32(self + 0x4fc, 0);
    ram.W32(self + 0x50, 0);
    // 0034c140: the race time limit is a u16 number of minutes, returned in milliseconds.
    if (ram.U16(ram.U32(ram.U32(org + 0x84) + 0x70) + 0xf850))
        ram.W32(self + 0x50, 1);
    for (int32_t i = 0; i < ram.S32(self + 0x4f4); ++i) {
        ram.W32(self + 0x14 + 4 * i, 0);
        ram.W32(self + 0x2c + 4 * i, 0);
        ResultRowInitialize(ram, self + 0x68 + 0xc0 * i);
    }
    ram.W32(self + 0x44, 0);
    ram.W32(self + 0x48, 0);
    if (ram.U32(self + 0x58)) {
        const uint32_t runtime = ext.Allocate(16, 0x19c);
        strobe::RuntimeConstruct(ram, runtime, ram.U32(self + 0x58), 0, ram.U32(self + 0x54), frame, ext);
        ram.W32(self + 0x5c, runtime);
        for (uint32_t slotOffset : {0x70u, 0x78u}) {
            const uint32_t slot = ram.U32(self + 12) + slotOffset;
            const uint32_t callback = ext.InvokeAt(frame, ram.U32(slot + 4),
                                                   {self + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot)))});
            const uint32_t at = ram.U32(self + 0x5c) + slotOffset - 0x40;
            ram.W32(at, callback);
            ram.W32(at + 4, self);
        }
        ram.W32(ram.U32(self + 0x5c) + 0x10, 1);
    }
}
void ResultStop(const GuestRam &ram, uint32_t self, uint32_t sp, strobe::PropertyExternals &ext) {
    if (const uint32_t runtime = ram.U32(self + 0x5c))
        strobe::RuntimeDestroy(ram, runtime, sp - 48, ext);
    ram.W32(self + 0x5c, 0);
}
} // namespace gt4::game::race
