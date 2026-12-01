#include "game/race/session_dispatch.h"
#include "ee/fpu.h"

namespace gt4::game::race {
namespace {
void Virtual(const GuestRam& ram, uint32_t object, uint32_t vptr, uint32_t slot, DisplayEventExternals& ext) {
    const uint32_t v = ram.U32(object + vptr) + slot;
    ext.Call(ram.U32(v + 4), {object + static_cast<uint32_t>(ram.S16(v))});
}
void Virtual1(const GuestRam& ram, uint32_t object, uint32_t vptr, uint32_t slot, uint32_t a1,
              DisplayEventExternals& ext) {
    const uint32_t v = ram.U32(object + vptr) + slot;
    ext.Call(ram.U32(v + 4), {object + static_cast<uint32_t>(ram.S16(v)), a1});
}
} // namespace

void InitializeArcadeEventState(const GuestRam& ram, uint32_t race) {
    ram.W32(race + 0xd68, 1);
}
void InitializeRaceEventState(const GuestRam& ram, uint32_t race) {
    ram.W32(race + 0xd38, 0);
    ram.W32(race + 0xd60, 10);
    ram.W32(race + 0xd3c, 0x3f800000);
    ram.W32(race + 0xd64, 11);
    for (uint32_t offset : {0xd6cu, 0xd40u, 0xd44u, 0xd4cu, 0xd68u}) ram.W32(race + offset, 0);
}

bool DispatchRaceEvents(const GuestRam& ram, uint32_t race, uint32_t sp, DisplayEventExternals& ext) {
    const uint32_t org = ram.U32(race + 0x6c), bgm = ram.U32(race + 0x74), list = org + kEventListOffset;
    const uint32_t scratch = sp - 64;
    AgeEvents(ram, list, ext);
    if (FindEvent(ram, list, 7, 0, true, ext)) Virtual(ram, race, 100, 0x148, ext);
    if (FindEvent(ram, list, 1, 0, true, ext)) {
        Virtual(ram, race, 100, 0x280, ext);
        return false;
    }
    if (ram.U8(org + 0x900)) Virtual1(ram, race, 100, 0x278, 4, ext);
    RemoveEventType(ram, list, 4, ext);
    if (FindEvent(ram, list, 0x18, scratch, true, ext)) {
        int32_t track = ram.S32(scratch);
        if (track >= -3 && track <= -1) {
            Virtual(ram, bgm, 4, track == -3 ? 0x38u : track == -2 ? 0x30u : 0x40u, ext);
        } else {
            if (track == 10 || track == 19) { track = ram.S32(race + 0xd60); ram.W32(scratch, static_cast<uint32_t>(track)); }
            else if (track == 11) { track = ram.S32(race + 0xd64); ram.W32(scratch, static_cast<uint32_t>(track)); }
            const uint32_t v = ram.U32(bgm + 4) + 0x28;
            ext.Call(ram.U32(v + 4), {bgm + static_cast<uint32_t>(ram.S16(v)), static_cast<uint32_t>(track), track == 12 ? 1u : 0u});
        }
    }
    for (int32_t i = 0; i < ram.U8(org + 0x901); ++i)
        if (FindEventAt(ram, list, 5, scratch + 4, i)) Virtual1(ram, race, 100, 0x150, ram.U32(scratch + 4), ext);
    return true;
}

void DisplayFinishEvent(const GuestRam& ram, uint32_t display, uint32_t org, int32_t entry, int32_t player,
                        DisplayEventExternals& ext) {
    if (entry != player || ram.U8(display + 0x34)) return;
    ram.W8(display + 0x34, 1);
    PushEvent(ram, org + kEventListOffset, 0x18, 11, 0, ext);
    PushEvent(ram, org + kEventListOffset, 8, 0, 0, ext);
    if (ram.U8(display + 0x3b)) Virtual(ram, display, 0, 0x148, ext);
}

void DispatchDisplayEvents(const GuestRam& ram, uint32_t display, uint32_t sp, DisplayEventExternals& ext) {
    const uint32_t org = ram.U32(display + 4), list = org + kEventListOffset, scratch = sp - 96;
    auto remaining = [&](int32_t player) {
        return ext.Call(0x0034c1c8u, {ram.U32(display + 16), static_cast<uint32_t>(player)});
    };
    const int64_t ticks = remaining(ram.S8(display + 0x2f));
    if (ticks > 0 && ram.S32(org + 0xb8) > 0 && ticks < 240 && ticks % 60 == 0) ram.W8(0x00621514u, 1);
    const uint32_t starts = ram.U8(org + 0x900);
    for (uint32_t i = 0; i < starts; ++i) {
        ram.W32(scratch, 0);
        if (!FindEventAt(ram, list, 4, scratch, static_cast<int32_t>(i))) continue;
        const int64_t left = remaining(ram.S8(display + 0x2f));
        if ((ram.S32(scratch) < 0 || ram.S32(scratch) == ram.S8(display + 0x2f)) && left <= 0) {
            Virtual(ram, display, 0, 0x140, ext);
            ram.W8(0x00621515u, 1);
        } else if (ext.Call(0x003a1628u, {display}) != 0) {
            int32_t entry = ram.S32(scratch);
            if (entry < 0) {
                int32_t count = 0, last = 0;
                for (int32_t k = 0; k < ram.S32(ram.U32(org + 0x60)); ++k)
                    if (remaining(k) <= 0) { ++count; last = k; }
                if (count == 1) entry = last;
                ram.W32(scratch, static_cast<uint32_t>(entry));
            }
            if (entry >= 0) ext.Call(0x003a13a0u, {display, static_cast<uint32_t>(entry)});
            ram.W8(0x00621516u, 1);
        }
    }
    if (ram.U8(display + 0x34) && !ram.U8(display + 0x45)) {
        ram.W8(display + 0x45, 1);
        if (ram.U8(display + 0x3b)) Virtual(ram, display, 0, 0x160, ext);
    }
    const uint32_t finishes = ram.U8(org + 0x901);
    for (uint32_t i = 0; i < finishes; ++i) {
        const int32_t player = ram.S8(display + 0x2f);
        if (!FindEventAt(ram, list, 5, scratch, static_cast<int32_t>(i))) continue;
        const uint32_t v = ram.U32(display) + 0x120;
        ext.Call(ram.U32(v + 4), {display + static_cast<uint32_t>(ram.S16(v)), org, ram.U32(scratch), static_cast<uint32_t>(player)});
    }
}
void StartRaceEvents(const GuestRam& ram, uint32_t org, DisplayEventExternals& ext) {
    if (ram.U32(org + 0xb0)) {
        ram.W32(org + 0xb0, 0);
        switch (ram.S32(org + 0xb4)) {
        case 1:
            ram.W32(org + 0xb8, 8);
            PushEvent(ram, org + kEventListOffset, 24, 19, 0, ext);
            break;
        case 2:
            ram.W32(org + 0xb8, 10);
            PushEvent(ram, org + kEventListOffset, 24, 10, 0, ext);
            break;
        case -1:
            PushEvent(ram, org + kEventListOffset, 24, 12, 0, ext);
            [[fallthrough]];
        case 3: ram.W32(org + 0xb8, 0); break;
        default: break;
        }
        const uint32_t seconds = ram.U32(org + 0xb8);
        ram.W32(org + 0xbc, seconds * 60u);
        const uint32_t course = ram.U32(ram.U32(ram.U32(ram.U32(org + 0x84) + 0x6c) + 0x80) + 4);
        ext.StartCountdown(course, ee::FpuCvtSW(seconds));
    }
    const uint32_t left = ram.U32(org + 0xbc);
    if (left) {
        ram.W32(org + 0xbc, left - 1);
        if (left == 1) PushEvent(ram, org + kEventListOffset, 4, 0xffffffffu, 0, ext);
    }
}

void UpdateRaceEvents(const GuestRam& ram, uint32_t org, uint32_t sp, DisplayEventExternals& ext) {
    ext.Call(0x003b6fd0u, {ram.U32(org + 0x60)});
    const uint32_t list = org + kEventListOffset, scratch = sp - 96, object = scratch + 16;
    if (FindEvent(ram, list, 8, 0, true, ext)) ram.W32(org + 0xc0, 0);
    ram.W32(org + 0xe8, 0);
    while (FindEvent(ram, list, 15, scratch, true, ext))
        if (ram.U32(scratch) == 0) ram.W32(org + 0xe8, 1);
    for (int32_t type = 17; type <= 18; ++type) {
        ram.W32(object, 0xffffffffu);
        ram.W32(object + 4, type == 17 ? 0x0067e758u : 0x0067e730u);
        ram.W32(object + 8, 0);
        ram.W32(object + 12, 0);
        for (int32_t i = 0; i < ram.U8(list + 0x808 + static_cast<uint32_t>(type)); ++i) {
            ram.W32(object, 0xffffffffu);
            if (!FindEventAt(ram, list, type, scratch - 48, i)) continue;
            const uint32_t payload = ram.U32(scratch - 48);
            const uint32_t value = static_cast<uint32_t>(static_cast<int32_t>(payload) >> 6);
            ram.W32(object, payload & 15);
            ram.W32(object + 8, value);
            ram.W32(object + 12, (payload >> 4) & 3);
            const uint32_t info = ram.U32(ram.U32(ram.U32(org + 0x60) + 8) + 4 * (payload & 15));
            if (!info) continue;
            if (type == 17) {
                ram.W32(info + 0x11ec, 0);
                ram.W32(info + 0x11e8, value + 0x1fffffeu < 0x3fffffdu ? value : 359999999u);
            } else {
                ram.W32(info + 0x11e8, 359999999u);
                ram.W32(info + 0x11ec, value);
            }
        }
    }
}
uint32_t ComputeRacePoints(const GuestRam& ram, uint32_t org, int32_t player, DisplayEventExternals& ext) {
    const uint32_t list = ram.U32(org + 0x60);
    const int32_t count = ram.S32(list);
    const auto info = [&](int32_t i) { return ram.U32(ram.U32(ram.U32(org + 0x60) + 8) + 4 * static_cast<uint32_t>(i)); };
    const auto rating = [&](int32_t i) { return ram.U32(ram.U32(ram.U32(info(i) + 0x18) + 0x10) + 0xfe0); };
    const uint32_t own = rating(player);
    if (count == 1) return 0;
    const uint32_t race = ram.U32(org + 0x84), vt = ram.U32(race + 100) + 0x2f8;
    if (ext.Call(ram.U32(vt + 4), {race + static_cast<uint32_t>(ram.S16(vt))}) == 10) return 250;
    uint32_t bias = 0x3cf5c28fu;
    if (ext.Call(0x00447550u, {ram.U32(org + 0x70)}) == 2 && ext.Call(0x00445e20u, {info(player) + 0x20}) != 2)
        bias = 0x3d8f5c28u;
    uint32_t sum = 0;
    for (int32_t i = 0; i < count; ++i)
        if (i != player) sum = ee::FpuAdd(sum, rating(i), nullptr);
    const uint32_t average = ee::FpuDiv(sum, ee::FpuCvtSW(static_cast<uint32_t>(count) - 1), nullptr);
    const uint32_t delta = ee::FpuSub(ee::FpuAdd(average, bias, nullptr), own, nullptr);
    uint32_t scale;
    if (ee::FpuLt(delta, 0)) {
        scale = ee::FpuAdd(ee::FpuMul(delta, 0x41200000u, nullptr), 0x3f800000u, nullptr);
        if (ee::FpuLt(scale, 0x3dccccccu)) scale = 0x3dccccccu;
    } else {
        scale = ee::FpuMul(delta, 0x43480000u, nullptr);
        if (ee::FpuLt(scale, 0x3f800000u)) scale = 0x3f800000u;
    }
    uint32_t points = ee::FpuMul(scale, 0x41200000u, nullptr);
    if (ee::FpuLt(0x43480000u, points)) points = 0x43480000u;
    points = ee::FpuAdd(points, 0x3f000000u, nullptr);
    if (ee::FpuLe(0x4f000000u, points)) points = ee::FpuSub(points, 0x4f000000u, nullptr);
    return ee::FpuCvtWS(points) & 255u;
}

void StoreRacePoints(const GuestRam& ram, uint32_t org, int32_t player, DisplayEventExternals& ext) {
    const uint32_t list = ram.U32(org + 0x60);
    if (ram.U32(list) == 1) return;
    const uint32_t car = ram.U32(ram.U32(ram.U32(list + 8) + 4 * static_cast<uint32_t>(player)) + 0x18);
    if (ram.U8(car + 0x5b3) >= 2 || ee::FpuLt(0, ram.U32(car + 0x7b0))) return;
    ram.W8(org + 0x96c, static_cast<uint8_t>(ComputeRacePoints(ram, org, player, ext)));
}
void NotifyRaceStarted(const GuestRam& ram, uint32_t race, DisplayEventExternals& ext) {
    if (ram.U32(race + 0xd4c)) return;
    ram.W32(race + 0xd4c, 1);
    const uint32_t org = ram.U32(race + 0x6c);
    if (ram.S32(org + 0xb4) != -1) PushEvent(ram, org + kEventListOffset, 24, 12, 0, ext);
}

void PauseRaceEvents(const GuestRam& ram, uint32_t race, DisplayEventExternals& ext) {
    const uint32_t org = ram.U32(race + 0x6c);
    for (int32_t i = 0; i < ram.S32(ram.U32(org + 0x60)); ++i) {
        const uint32_t entry = ram.U32(ram.U32(ram.U32(org + 0x60) + 8) + 4 * static_cast<uint32_t>(i));
        ext.Call(0x003924d0u, {entry + 0x2900});
    }
    PushEvent(ram, org + kEventListOffset, 24, 0xfffffffdu, 0, ext);
}

void ResumeRaceEvents(const GuestRam& ram, uint32_t race, DisplayEventExternals& ext) {
    const uint32_t org = ram.U32(race + 0x6c);
    for (int32_t i = 0; i < ram.S32(ram.U32(org + 0x60)); ++i) {
        const uint32_t entry = ram.U32(ram.U32(ram.U32(org + 0x60) + 8) + 4 * static_cast<uint32_t>(i));
        ext.Call(0x00392fc8u, {entry + 0x2900, 1});
    }
    PushEvent(ram, org + kEventListOffset, 24, 0xfffffffeu, 0, ext);
}
} // namespace gt4::game::race
