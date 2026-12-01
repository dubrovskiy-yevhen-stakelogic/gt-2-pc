#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
// RaceLicense-owned objects: constructors 003bcc68 / 003e0768, not the Arcade layouts.
#include "game/race/display_construct.h"
#include "game/race/display_timing.h"
#include "game/race/display_options.h"
#include "game/race/license_judge.h"
#include "game/strobe/text.h"
#include "game/strobe/asset.h"
#include "ee/fpu.h"
#include "game/race/result_lifecycle.h"

namespace gt4::game::race {
constexpr uint32_t kLicenseDisplayVtable = 0x00680d00u;
constexpr uint32_t kLicenseResultVtable = 0x00683370u;

inline void ConstructLicenseDisplay(const GuestRam& ram, uint32_t display, DisplayConstructionExternals& ext) {
    ConstructRaceDisplay(ram, display, ext);
    ram.W32(display, kLicenseDisplayVtable);
    for (uint32_t i = 0; i < 3; ++i) {
        ConstructDisplayComponent(ram, 0x3a4360, display + 0x3f30 + 0x70 * i, ext);
        const uint32_t value = display + 0x4080 + 0x94 * i;
        ConstructDisplayComponent(ram, 0x3a4280, value, ext);
        ram.W32(value + 0x14, 0x67f000);
        ram.W32(value + 0x88, 0);
        ram.W32(value + 0x8c, 0);
        // 003aba60 -> strcpy(value + 0x68, 006a1460).
        for (uint32_t k = 0;; ++k) {
            const uint8_t ch = ram.U8(0x6a1460 + k);
            ram.W8(value + 0x68 + k, ch);
            if (!ch) break;
        }
    }
    for (uint32_t i = 0; i < 5; ++i) DisplayEnvelopeInit(ram, display + 0x423c + 0x1c * i);
    ConstructDisplayComponent(ram, 0x3aaee0, display + 0x42c8, ext);
    ConstructDisplayComponent(ram, 0x3a5288, display + 0x4360, ext);
}

inline void ConstructLicenseResult(const GuestRam& ram, uint32_t result) {
    ResultConstruct(ram, result);
    ram.W32(result + 12, kLicenseResultVtable);
    for (uint32_t off : {0x564u, 0x56cu, 0x570u, 0x574u, 0x578u, 0x57cu,
                         0x614u, 0x618u, 0x61cu, 0x620u, 0x540u}) ram.W32(result + off, 0);
    for (uint32_t off = 0x584; off < 0x614; off += 4) ram.W32(result + off, 0);
    ram.W8(result + 0x500, 0);
}

// Overrides below are composed around the base RaceDisplay operations by their dispatchers.
inline void SelectLicenseDisplayMask(const GuestRam& ram, uint32_t d, uint32_t choice) { // 003bd7a0
    if (!ram.U8(d + 0x41)) { SelectDisplayMask(ram, d, choice); return; }
    const uint32_t mode = ram.U32(d + 0x20);
    if (mode) {
        ram.W32(d + 0x64, choice);
        ram.W32(d + 0x60, 0x18);
        ApplyDisplayModeMask(ram, d, mode);
    }
}

inline void ResetLicenseDisplayMembers(const GuestRam& ram, uint32_t d, DisplayMessageExternals& ext) { // 003bd150 tail
    const uint32_t org = ram.U32(d + 4);
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t time = d + 0x3f30 + 0x70 * i, value = d + 0x4080 + 0x94 * i;
        ram.W32(time + 0x6c, static_cast<uint32_t>(LicenseMedalTime(ram, org, static_cast<int32_t>(i + 1))));
        ram.W8(time + 0x44, 0xf1); ram.W8(time + 0x45, 8);
        ram.W8(value + 0x44, 0xf1); ram.W8(value + 0x45, 11);
        const uint32_t picture = ext.LookupPicture(ram.U32(0x6a2810 + i * 8));
        ram.W32(time + 0x20, picture); ram.W32(value + 0x20, picture);
        const uint32_t page = ram.U32(0x621888);
        ram.W32(value + 0x88, page ? strobe::TextTableLookup(ram, page, ram.U32(0x6a2814 + i * 8)) : 0);
        ram.W32(value + 0x8c, 0x42200000); ram.W32(value + 0x90, 0);
        for (uint32_t k = 0;; ++k) {
            const uint8_t ch = ram.U8(0x6a2828 + k); ram.W8(value + 0x68 + k, ch); if (!ch) break;
        }
    }
    ram.W32(d + 0x42e0, 0x80c8c8c8);
    SetDisplayCountTotal(ram, d + 0x42c8, ram.U8(ram.U32(d + 0x10) + 0xf85e));
    SetDisplayPicture(ram, d + 0x4360, 0x6a2830, ext);
    // 003bd5a8 counts type 3 returned by 00366678: precisely entries with car +545 == 0.
    const uint32_t list = ram.U32(org + 0x60);
    uint32_t players = 0;
    for (int32_t i = 0; i < ram.S32(list); ++i)
        if (!ram.U8(ram.U32(ram.U32(ram.U32(list + 8) + static_cast<uint32_t>(i) * 4) + 0x18) + 0x545)) ++players;
    ram.W32(d + 0x437c, players >= 2); ram.W32(d + 0x4380, players < 4); ram.W32(d + 0x4384, 0);
    for (uint32_t i = 0; i < 5; ++i) {
        const uint32_t env = d + 0x423c + i * 0x1c;
        DisplayEnvelopeReset(ram, env);
        DisplayEnvelopeSchedule(ram, env, 0x3f000000, 0xbf800000, 0x3f000000, 0);
    }
}

inline void ResetLicenseDisplayLayoutMembers(const GuestRam& ram, uint32_t d) { // 003bd3b0 tail
    for (uint32_t i = 0; i < 3; ++i) { ram.W8(d + 0x3f30 + 0x70 * i, 0); ram.W8(d + 0x4080 + 0x94 * i, 0); }
    ram.W8(d + 0x42c8, 0); ram.W8(d + 0x4360, 0);
}
inline void ConfigureLicenseDisplayLayoutMembers(const GuestRam& ram, uint32_t d) { // 003bd808 tail
    for (uint32_t off : {0x1588u, 0x16bcu, 0x2d78u}) ram.W8(d + off, 0);
    for (uint32_t i = 0; i < 3; ++i) {
        for (uint32_t kind = 0; kind < 2; ++kind) {
            const uint32_t obj = d + (kind ? 0x4080 + 0x94 * i : 0x3f30 + 0x70 * i);
            ram.W8(obj + 1, kind ? 14 : 13); ram.W8(obj + 2, 0);
            ram.W16(obj + 8, 0); ram.W16(obj + 10, 0);
            ram.W16(obj + 4, kind ? 0x248 : 0x260); ram.W16(obj + 6, static_cast<uint16_t>(0x6e + 0x1c * i));
            ram.W8(obj, 1);
        }
    }
    const uint32_t count = d + 0x42c8, picture = d + 0x4360;
    ram.W8(count + 1, 6); ram.W8(count + 2, 1);
    ram.W16(count + 8, 100); ram.W16(count + 10, 0); ram.W16(count + 4, 0x87); ram.W16(count + 6, 0x4a);
    ram.W8(picture + 1, 6); ram.W8(picture + 2, 0);
    ram.W16(picture + 8, 0x1e); ram.W16(picture + 10, 0x23); ram.W16(picture + 4, 0x87); ram.W16(picture + 6, 0x14);
}

inline void StepLicenseDisplayMembers(const GuestRam& ram, uint32_t d, uint32_t dt) { // 003bce70 tail
    for (uint32_t i = 0; i < 5; ++i) DisplayEnvelopeStep(ram, d + 0x423c + i * 0x1c, dt);
    for (uint32_t i = 0; i < 3; ++i) {
        const uint32_t opacity = ram.U32(d + 0x4258 + i * 0x1c);
        for (uint32_t obj : {d + 0x3f30 + 0x70 * i, d + 0x4080 + 0x94 * i}) {
            ram.W32(obj + 12, opacity);
            DisplayEnvelopeStep(ram, obj + 0x28, 0x3c888888); // RaceValueDisplayBase::vf04
        }
    }
    const uint32_t c = ram.U32(d + 0x10);
    if (ram.U8(c + 0xf85e) > 0) {
        SetDisplayCountCurrent(ram, d + 0x42c8, static_cast<uint32_t>(ram.S16(c + 0x1003c)));
        ram.W32(d + 0x42d4, ram.U32(d + 0xbc)); ram.W8(d + 0x42c8, 1);
        ram.W32(d + 0x436c, ram.U32(d + 0xbc)); ram.W8(d + 0x4360, 1); ram.W8(d + 0x3a, 1);
    }
    DisplayEnvelopeStep(ram, d + 0x42c8 + 0x28, 0x3c888888);
    const int32_t medal = ram.S32(ram.U32(d + 4) + 0x88);
    if (ram.S32(d + 0x4384) < 1 && medal > 0) {
        ram.W32(d + 0x4384, static_cast<uint32_t>(medal)); DisplayEnvelopeFall(ram, d + 0xbc, 0x3e800000);
    }
}
} // namespace gt4::game::race
