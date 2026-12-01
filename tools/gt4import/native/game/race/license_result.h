#pragma once
// Native ResultLicense lifecycle and Strobe commands, CORE.GT4 US 1.01
// SHA-1 30031137ce494323816bb707b90d3ec0d07937d2. Rendering remains a separate Strobe draw callback.
#include "game/race/result_flow.h"
#include "game/race/result_lifecycle.h"
#include "game/race/license_judge.h"
#include "game/race/car_audio_spatial.h"
#include "game/strobe/value.h"
#include "game/strobe/input.h"
#include "game/strobe/asset.h"
#include "ee/fpu.h"
#include <cstdio>
#include <iterator>
#include <utility>
#include <stdexcept>

namespace gt4::game::race {
inline void LicenseMedalAdvance(const GuestRam& ram, uint32_t self, uint32_t dt) { // 003e1a80 / 003e2058
    const auto step = [&](uint32_t at) {
        const uint32_t delta = ee::FpuSub(ram.U32(at + 4), ram.U32(at), nullptr);
        const uint32_t force = ee::FpuAdd(ee::FpuMul(delta, ram.U32(at + 8), nullptr), ram.U32(at + 12), nullptr);
        ram.W32(at, ee::FpuAdd(ram.U32(at), ee::FpuMul(force, dt, nullptr), nullptr));
    };
    for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t at = self + 16 * k;
        step(at + 0x5e4);
        ram.W32(at + 0x5c0, ram.U32(at + 0x5e4));
        step(at + 0x584);
        step(at + 0x5b4);
    }
    step(self + 0x614);
}
inline void LicenseResultTitle(const GuestRam& ram, uint32_t self, uint32_t cls, int32_t test, uint32_t lecture) {
    ram.W32(self + 0x540, lecture); // 003e0940
    uint32_t text = 0;
    const uint32_t pairs = ram.U32(0x844340), count = ram.U32(0x844344);
    for (uint32_t i = 0; i < count; ++i)
        if (ram.U32(pairs + 8 * i) == cls) { text = ram.U32(pairs + 8 * i + 4); break; }
    if (!text) throw std::runtime_error("license result: race class title missing");
    if (const uint32_t page = ram.U32(0x621888))
        if (const uint32_t localized = strobe::TextTableLookup(ram, page, text)) text = localized;
    char title[64];
    const int n = std::snprintf(title, sizeof title, "%s%d\n", reinterpret_cast<const char*>(ram.Ptr(text)), test);
    if (n < 0 || n >= static_cast<int>(sizeof title)) throw std::runtime_error("license result: title too long");
    ram.WBlock(self + 0x500, title, static_cast<uint32_t>(n + 1));
}
inline void LicenseResultResetTextures(const GuestRam& ram, uint32_t model) { // 00454b90(model, -1)
    for (uint32_t i = 0; i < ram.U16(model + 0x1e); ++i) {
        const uint32_t textures = ram.U32(ram.U32(model + 0x44) + 4 * i);
        if (!textures) continue;
        for (uint32_t j = 0; j < ram.U16(model + 0x1c); ++j) {
            const uint32_t texture = ram.U32(textures + 4 * j), header = ram.U32(texture + 0x24);
            if (!header || !ram.U32(header + 4)) continue;
            for (uint32_t k = 0; k < ram.U16(header); ++k) {
                const uint32_t rec = ram.U32(header + 4) + 32 * k;
                ram.W32(rec + 0x14, 0); ram.W16(rec + 0x12, ram.U16(rec + 6) != 0);
                ram.W32(rec + 0x18, 0x3f800000); ram.W8(rec + 0x1e, 1);
                ram.W16(rec + 0x1c, 0); ram.W16(rec + 0x10, 0);
                if (ee::FpuLt(ram.U32(ram.U32(rec + 12)), 0)) ram.W16(rec + 0x1c, 1);
                ram.W8(rec + 0x1f, 1);
            }
        }
    }
}
inline void LicenseResultResetRace(const GuestRam& ram, uint32_t self) { // 003e09a8
    if (const uint32_t race = ram.U32(self + 0x564)) {
        ram.W32(race + 0xe304, 0); ram.W32(race + 0xe320, 0);
    }
}
inline void LicenseResultInitialize(const GuestRam& ram, uint32_t self, uint32_t org, uint32_t mode,
                                    uint32_t sp, strobe::PropertyExternals& ext) { // 003e08d0
    ResultInitialize(ram, self, org, mode, sp - 32, ext);
    ram.W32(self + 0x56c, 0); // 003e0760 is empty, returns 0
    ram.W32(self + 0x570, 0); ram.W32(self + 0x574, 0);
    ResultClockText(ram, self + 0x6c, 359999999);
    ram.W8(self + 0x544, 0); ram.W32(self + 0x568, 0x3f800000);
    LicenseResultResetRace(ram, self);
}
inline uint32_t LicenseRaceClass(const GuestRam& ram, uint32_t race, uint32_t testOut) { // 003bcb38
    ram.W32(testOut, 0xffffffffu);
    const uint32_t mode = ram.U32(race + 0xd68);
    if (mode != 3) return mode;
    const uint32_t spec = ram.U32(ram.U32(race + 0x6c) + 0x70);
    const uint32_t id = ram.U32(spec + 0x98), table = ram.U32(spec + 0x9c);
    const uint32_t names = ram.U32(0x6235a8 + 0x88 + 4 * table);
    uint32_t label = 0;
    if (names) { // 00443e90 / 00449af8
        const uint32_t header = ram.U32(names), count = ram.U32(header + 4);
        for (uint32_t i = 0; i < count; ++i)
            if (ram.U32(header + 0x14 + 8 * i) == id) {
                label = header + 0x10 + 8 * count + ram.U32(header + 0x10 + 8 * i) + 2;
                break;
            }
    }
    if (!label) throw std::runtime_error("license result: race code label missing");
    uint32_t cls = 0;
    if (ram.U8(label + 2) == 'l') {
        const uint8_t c = ram.U8(label + 4);
        if (c == 'b') cls = ram.U8(label + 3) == 'i' ? 6 : 4;
        else if (c == 'a') cls = ram.U8(label + 3) == 'i' ? 7 : 5;
        else if (c == 'c') cls = 9;
        else if (c == 's') cls = 8;
    }
    if (!cls) return mode;
    uint32_t number = 0, at = label + 5;
    while (ram.U8(at) >= '0' && ram.U8(at) <= '9') number = number * 10 + ram.U8(at++) - '0';
    ram.W32(testOut, number);
    return cls;
}
inline void LicenseResultMedalMotion(const GuestRam& ram, uint32_t self, int32_t medal,
                                     uint32_t, strobe::PropertyExternals&) { // 003e18d0
    ram.W32(self + 0x57c, 1);
    for (uint32_t off = 0x584; off < 0x614; off += 4) ram.W32(self + off, 0);
    for (const auto& pair : {std::pair{0x5a4u,0xbf000000u}, {0x5a8u,0xc0200000u}, {0x5acu,0x3f000000u},
                            {0x5fcu,0x3f000000u}, {0x5f8u,0x42700000u}, {0x61cu,0x3f800000u},
                            {0x614u,0u}, {0x618u,0x3f800000u}}) ram.W32(self + pair.first, pair.second);
    if (medal > 0 && medal < 3) { ram.W32(self + 0x5c4, 0xc1b40000); ram.W32(self + 0x5ac, 0x3eb33333); }
    else if (medal == 3) {
        ram.W32(self + 0x5c4, 0x43340000); ram.W32(self + 0x5fc, 0x3f999999); ram.W32(self + 0x5f4, 0x447a0000);
    } else {
        ram.W32(self + 0x5c4, 0x43870000); ram.W32(self + 0x5bc, 0x3fc00000);
        ram.W32(self + 0x5b4, 0xc3340000); ram.W32(self + 0x5fc, 0x40400000);
    }
    if (const uint32_t model = ram.U32(self + 0x578)) {
        LicenseResultResetTextures(ram, model);
        const int32_t desired = ram.S8(0x6a38f0 + ram.U32(self + 0x570));
        const int32_t count = ram.U16(model + 0x1a);
        ram.W16(ram.U32(model + 0x7c) + 0x18, static_cast<uint16_t>(desired < count ? desired : count));
    }
}
inline void LicenseResultOpen(const GuestRam& ram, uint32_t self, uint32_t org, uint32_t sp,
                              strobe::PropertyExternals& ext) {
    const uint32_t slot = ram.U32(self + 12) + 0x38;
    ext.InvokeAt(sp, ram.U32(slot + 4), {self + static_cast<uint32_t>(ram.S16(slot)), org});
}
inline void LicenseResultSuccess(const GuestRam& ram, uint32_t self, uint32_t org, uint32_t sp,
                                 strobe::PropertyExternals& ext) { // 003e1c80
    if (ram.U32(self + 0x574) || ram.S32(org + 0x88) < 1) return;
    FadeRaceAudioOut(ram, 0x3f800000);
    const uint32_t medal = ram.U32(org + 0x88);
    ram.W32(self + 0x570, medal); ram.W32(self + 0x574, 1);
    ResultClockText(ram, self + 0x6c, ram.S32(org + 0x8c));
    const uint32_t cls = LicenseRaceClass(ram, ram.U32(self + 0x564), sp - 48);
    uint32_t sound = 0;
    if (cls >= 9 && cls < 11) sound = 11;
    else if (medal == 1 || medal == 2) sound = 21;
    else if (medal == 3) sound = 22;
    else if (medal == 4 || medal == 5) sound = 23;
    if (sound) ext.InvokeAt(sp - 48, 0x3b76f0, {org + 0xf4, 24, sound, 0});
    ext.InvokeAt(sp - 48, 0x3b76f0, {org + 0xf4, 22, 0, 0});
    LicenseResultOpen(ram, self, org, sp - 48, ext);
    LicenseResultMedalMotion(ram, self, static_cast<int32_t>(medal), sp - 48, ext);
}
inline void LicenseResultFailure(const GuestRam& ram, uint32_t self, uint32_t org, uint32_t sp,
                                 strobe::PropertyExternals& ext) { // 003e1ea0
    if (ram.U32(self + 0x574)) return;
    FadeRaceAudioOut(ram, 0x3f800000);
    ext.InvokeAt(sp - 32, 0x3b76f0, {org + 0xf4, 24, 24, 0});
    ram.W32(self + 0x570, ram.U32(org + 0x88)); ram.W32(self + 0x574, 1);
    ResultClockText(ram, self + 0x6c, ram.S32(org + 0x8c));
    if (ram.U32(org + 0x8c) != 359999999u) {
        ram.W8(self + 0x544, '+');
        ResultClockText(ram, self + 0x545, static_cast<int32_t>(ram.U32(org + 0x8c) - LicenseMedalTime(ram, org, 3)));
    }
    LicenseResultOpen(ram, self, org, sp - 32, ext);
    ext.InvokeAt(sp - 32, 0x3b76f0, {org + 0xf4, 22, 0, 0});
    if (ram.U32(org + 0x88)) { // 003e1fb0 -> RaceBase vf26, 003720a0(controller, 0)
        const uint32_t race = ram.U32(org + 0x84), slot = ram.U32(race + 100) + 0xd0;
        const uint32_t controller = ext.InvokeAt(sp - 64, ram.U32(slot + 4), {race + static_cast<uint32_t>(ram.S16(slot)), 0});
        ram.W32(controller + 0x144, 6);
    }
}
inline void LicenseResultFrame(const GuestRam& ram, uint32_t self, uint32_t org, uint32_t view, uint32_t sp,
                               strobe::PropertyExternals& ext) { // 003e1c28
    ext.InvokeAt(sp - 32, 0x3df978, {self, org, view});
    LicenseResultSuccess(ram, self, org, sp - 32, ext);
    const uint32_t count = ram.U8(org + 0x906);
    for (uint32_t i = 0; i < count; ++i)
        if (FindEventAt(ram, org + 0xf4, 10, sp - 96, static_cast<int32_t>(i)))
            LicenseResultFailure(ram, self, org, sp - 96, ext);
    ram.W32(self + 0x580, 0x3c888888);
}
inline uint32_t LicenseResultCommand(const GuestRam& ram, uint32_t out, uint32_t self, uint32_t method,
                                     uint32_t argc, uint32_t stack, uint32_t sp, strobe::PropertyExternals& ext) {
    const uint32_t literals[] = {0x6a3838,0x6a3848,0x6a3860,0x6a3870,0x6a3880,0x6a3888,0x6a3898,0x6a38a8};
    const uint32_t name = ram.U32(method), length = ram.U32(name - 16), temp = sp - 80;
    size_t kind = std::size(literals);
    for (size_t i = 0; i < std::size(literals); ++i) {
        uint32_t k = 0;
        while (ram.U8(literals[i] + k) && k < length && ram.U8(name + k) == ram.U8(literals[i] + k)) ++k;
        if (!ram.U8(literals[i] + k)) { kind = i; break; }
    }
    if (kind == 0) {
        const uint32_t sound = ext.InvokeAt(temp, 0x4772a8, {ram.U32(stack + 8) - 8});
        ext.InvokeAt(temp, 0x4857c8, {sound});
    } else if (kind == 1 && argc) {
        const uint32_t text = ext.InvokeAt(temp, 0x4772a8, {ram.U32(stack + 8) - 8});
        uint32_t k = 0;
        while (ram.U8(text + k) == ram.U8(0x6a3858 + k) && ram.U8(text + k)) ++k;
        const uint32_t org = ram.U32(self + 0x4f8);
        if (ram.U8(text + k) == ram.U8(0x6a3858 + k)) {
            const uint32_t race = ram.U32(org + 0x84), slot = ram.U32(race + 100) + 0x2b8;
            ext.InvokeAt(temp, ram.U32(slot + 4), {race + static_cast<uint32_t>(ram.S16(slot)), 4, 0, 0});
        } else ext.InvokeAt(temp, 0x3b76f0, {org + 0xf4, 1, 0, 0});
    } else if (kind == 5) ext.InvokeAt(temp, 0x3b76f0, {ram.U32(self + 0x4f8) + 0xf4, 22, 0, 0});
    // PRIZELEVEL constructs the numeric temporary before dropping arguments; the string getters construct
    // theirs afterward (003e0a50). Preserve this order when a caller supplies reference-valued arguments.
    if (kind == 2) {
        ram.W32(temp, 1);
        const int32_t medal = ram.S32(self + 0x570);
        const uint32_t number = medal == 1 || medal == 2 ? 0 : medal == 3 ? 0x3f800000u :
            medal == 4 || medal == 5 ? 0x40000000u : 0x40400000u;
        strobe::ValueSetNumber(ram, temp, number, ext);
    }
    strobe::StackDrop(ram, stack, static_cast<int32_t>(argc), ext);
    if (kind == 2 || kind == 3 || kind == 4 || kind == 6 || kind == 7) {
        if (kind != 2) {
            ram.W32(temp, 1);
            const uint32_t text = kind == 3 ? self + 0x544 : kind == 4 ? self + 0x6c : kind == 6 ? self + 0x500 :
                ram.U32(self + 0x540) ? ram.U32(self + 0x540) : 0x6a38b8u;
            strobe::ValueSetString(ram, temp, text, ext);
        }
        strobe::ValueCopy(ram, out, temp); strobe::ValueRelease(ram, temp, ext);
    } else ram.W32(out, 1);
    return out;
}
} // namespace gt4::game::race
