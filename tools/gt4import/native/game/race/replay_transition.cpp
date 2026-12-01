#include "game/race/replay_transition.h"
#include <array>
#include "ee/fpu.h"

namespace gt4::game::race {
uint32_t RaceClock(const GuestRam &ram, uint32_t conductor) {
    return ram.U32(conductor + 0xf898) / 3u;
}

void SetRaceMode(const GuestRam &ram, uint32_t race, uint32_t mode) {
    ram.W32(race + 0xcc0, mode);
    ram.W32(race + 0xcc8, mode);
    if (mode < 2)
        ram.W32(race + 0xcc4, mode);
    ram.W32(race + 0xccc, mode == 1 || mode == 3 ? 1u : 0u);
}

void StoreExitTime(const GuestRam &ram, uint32_t race) {
    if (ram.U32(race + 0xcc8) >= 2)
        return;
    const uint32_t org = ram.U32(race + 0x6c);
    const uint32_t entry = ram.U32(ram.U32(ram.U32(org + 0x60) + 8));
    const uint32_t car = ram.U32(entry + 0x18);
    ram.W32(race + 0xd1c, RaceClock(ram, ram.U32(car + 4)));
}

void RequestReplayExit(const GuestRam &ram, uint32_t race) {
    StoreExitTime(ram, race);
    ram.W32(race + 0xd80, 1);
}

bool RequestLicenseExit(const GuestRam &ram, uint32_t race) {
    if ((ram.U32(race + 0x24ee0) || ram.U32(race + 0xcd0)) && !ram.U32(race + 0xce0)) {
        const uint32_t slot = ram.U32(race + 100) + 0x2b8;
        if (ram.U32(slot + 4) != 0x38aab0) return false;
        return ArcadeScheduleExit(ram, race + static_cast<uint32_t>(ram.S16(slot)), 1, 0, 0);
    }
    RequestReplayExit(ram, race);
    return true;
}

void ScheduleRaceExit(const GuestRam &ram, uint32_t org, uint32_t delay, uint32_t fade) {
    if (!ee::FpuLt(ram.U32(org + 0xd4), 0))
        return;
    ram.W32(org + 0xd4, ee::FpuLe(delay, 0) ? 0x3c888888u : delay);
    ram.W32(org + 0xd8, fade);
}
uint32_t RemainingRaceExit(const GuestRam &ram, uint32_t org) {
    const uint32_t time = ram.U32(org + 0xd4);
    return ee::FpuLt(time, 0) ? ram.U32(0x6a29d4) : time;
}
uint32_t RaceExitFactor(const GuestRam &ram, uint32_t org) {
    return ee::FpuMin(ee::FpuDiv(RemainingRaceExit(ram, org), ram.U32(org + 0xd8), nullptr), 0x3f800000);
}
void ResetRaceFade(const GuestRam &ram, uint32_t race) {
    for (uint32_t off : {0xcf38u, 0xcf3cu, 0xcf40u, 0xcf50u, 0xcf54u, 0xcf64u}) ram.W32(race + off, 0);
    ram.W32(race + 0xcf48, 0x3f800000);
    ram.W32(race + 0xcf4c, 0x3f800000);
    ram.W8(race + 0xcf59, 0xff);
    ram.W8(race + 0xcf5a, 0);
    ram.W8(race + 0xcf5b, 0);
    ram.W32(race + 0xcf60, ram.U32(0x620200));
}
void TickRaceFade(const GuestRam &ram, uint32_t race, uint32_t dt) {
    for (uint32_t off : {0xcf48u, 0xcf4cu}) {
        const uint32_t value = ee::FpuAdd(ram.U32(race + off), ee::FpuMul(dt, ram.U32(race + off + 8), nullptr), nullptr);
        ram.W32(race + off, ee::FpuMin(ee::FpuMax(value, 0), 0x3f800000));
    }
}
bool RaceFadeFactor(const GuestRam &ram, uint32_t race, uint32_t *factor) {
    const uint32_t value = ee::FpuMul(RaceExitFactor(ram, ram.U32(race + 0x6c)), ram.U32(race + 0xcf48), nullptr);
    if (!ee::FpuLt(value, 0x3f800000)) return false;
    const uint32_t cube = ee::FpuMul(ee::FpuMul(value, value, nullptr), value, nullptr);
    *factor = ee::FpuSub(0x3f800000, ee::FpuSub(0x3f800000, cube, nullptr), nullptr);
    return true;
}
uint8_t RaceFadeFix(uint32_t factor) {
    return static_cast<uint8_t>(ee::FpuCvtWS(ee::FpuMin(ee::FpuMax(ee::FpuMul(factor, 0x43000000, nullptr), 0), 0x437f0000)));
}
void TickRaceExit(const GuestRam &ram, uint32_t org, uint32_t dt, ReplayExternals &ext) {
    if (ram.U32(org + 0xbc) == 0 && ram.U32(org + 0xc0) != 0) {
        const uint32_t car = ConductorEntry(ram.U32(ram.U32(org + 0x84) + 0x70), 0);
        if (!(ram.S16(car + 0x5b0) == 0 && ram.S8(car + 0x56b) == 1)) {
            const uint32_t timer = ee::FpuSub(ram.U32(org + 0xc8), ee::FpuMul(dt, 0x42700000u, nullptr), nullptr);
            ram.W32(org + 0xc8, timer);
            if (ee::FpuLe(timer, 0)) {
                ram.W32(org + 0xc0, 0);
                ext.Call(0x3b76f0, {org + 0xf4, 7, 0, 0});
            }
            if (!ee::FpuLt(0x43340000u, timer) && ram.U32(org + 0xcc) == 0) {
                ram.W32(org + 0xcc, 1);
                ext.Call(0x3b76f0, {org + 0xf4, 9, 0, 1});
            }
        }
    }
    const uint32_t timer = ram.U32(org + 0xd4);
    if (ee::FpuLt(0, timer)) {
        const uint32_t next = ee::FpuSub(timer, dt, nullptr);
        ram.W32(org + 0xd4, next);
        if (ee::FpuLe(next, 0)) {
            ram.W32(org + 0xd4, 0);
            ext.Call(0x3b76f0, {org + 0xf4, 1, 0, 0});
        }
    }
}
void ReplayExitCountdown(const GuestRam &ram, uint32_t race, ReplayExternals &ext) {
    const uint32_t count = ram.U32(race + 0xd58);
    if (static_cast<int32_t>(count) <= 0)
        return;
    ram.W32(race + 0xd58, count - 1);
    if (count == 2)
        ext.Call(0x3b76f0, {ram.U32(race + 0x6c) + 0xf4, 1, 0, 0});
}
void ReplayFrameProgress(const GuestRam &ram, uint32_t race, uint32_t controller, ReplayExternals &ext) {
    const uint32_t org = ram.U32(race + 0x6c);
    if (ram.U32(race + 0xcc8) - 2u < 2u) {
        const uint32_t frame = ram.U32(controller + 0x11c);
        ram.W32(race + 0xd28, frame);
        if (ee::FpuLt(ram.U32(org + 0xd4), 0) && ram.U32(org + 0xe0) == 0) {
            if (ram.U32(race + 0xd54))
                ReplayExitCountdown(ram, race, ext);
            else {
                const uint32_t remaining = ram.U32(race + 0xd2c) - frame;
                if (static_cast<int32_t>(remaining) <= 60)
                    ScheduleRaceExit(ram, org, ee::FpuMul(ee::FpuCvtSW(remaining), 0x3c888888u, nullptr), 0x3f800000u);
            }
        }
    }
    if (ram.U32(controller + 0x1cc) && (ram.S16(controller + 0x158) != 0 || ram.S16(controller + 0x15a) != 0))
        ram.W32(race + 0xd30, 0);
}

void FreeRunDisplayToggle(const GuestRam &ram, uint32_t race) {
    const bool alternate = ram.U32(race + 0xf054) || ram.U32(ram.U32(race + 0x6c) + 0xe0);
    const uint32_t input = race + (alternate ? 0xe84c : 0xe48c);
    const uint32_t pressed = ram.U32(input + 0x198) & 1 ?
        (ram.U32(input + 0x1c0) ^ ram.U32(input + 0x190)) & ram.U32(input + 0x190) : 0;
    if (pressed & 2) ram.W32(race + 0xf050, !ram.U32(race + 0xf050));
}

void FreeRunRecordEnd(const GuestRam &ram, uint32_t race, ReplayExternals &ext) {
    const uint32_t org = ram.U32(race + 0x6c), mode = ram.U32(race + 0xcc8);
    const bool alternate = ram.U32(race + 0xf054) || ram.U32(org + 0xe0);
    const uint32_t primary = race + (alternate ? 0xe84c : 0xe48c);
    if (!ram.U32(primary + 0x114)) return;
    if (mode < 2) ext.Call(0x3b76f0, {org + 0xf4, 26, 0, 2});
    else if (mode - 2u < 2u) {
        if (!ram.U32(org + 0xe0)) {
            if (!ram.U32(race + 0xd54)) ext.Call(0x3b76f0, {org + 0xf4, 1, 0, 0});
        } else {
            const uint32_t secondary = race + (alternate ? 0xea2c : 0xe66c);
            if (ram.U32(secondary + 0x1d0) || ram.U32(secondary + 0x114))
                ext.Call(0x3b76f0, {org + 0xf4, 1, 0, 0});
        }
    }
}

void ArcadeRecordEnd(const GuestRam &ram, uint32_t race, ReplayExternals &ext) {
    const uint32_t mode = ram.U32(race + 0xcc8);
    if (!ram.U32(race + 0x124e0)) return;
    if (mode < 2) ext.Call(0x3b76f0, {ram.U32(race + 0x6c) + 0xf4, 26, 0, 2});
    else if (mode - 2u < 2u) ext.Call(0x3b76f0, {ram.U32(race + 0x6c) + 0xf4, 1, 0, 0});
}

bool ArcadeScheduleExit(const GuestRam &ram, uint32_t race, uint32_t reason, uint32_t delay, uint32_t fade) {
    const uint32_t slot = ram.U32(race + 100) + 0x470;
    if (ram.S16(slot) != 0 || ram.U32(slot + 4) != 0x33cf08) return false;
    const uint32_t director = ram.U32(race + 0xe424);
    if (director && (ram.U32(director + 0x28) == 1 || ram.U32(director + 0x34) == 1)) return false;
    const bool immediate = ee::FpuEq(delay, 0) && ee::FpuEq(fade, 0);
    const uint32_t exitSlot = ram.U32(race + 100) + 0x280;
    const uint32_t exitFn = ram.U32(exitSlot + 4);
    if (immediate && (ram.S16(exitSlot) != 0 || (exitFn != 0x33ccf0 && exitFn != 0x3bc530))) return false;
    if (director) ram.W32(director + 0x24, 1);
    ram.W32(0x6186e4, 1);
    ram.W32(race + 0xce0, reason);
    if (immediate) {
        if (exitFn == 0x3bc530) return RequestLicenseExit(ram, race);
        RequestReplayExit(ram, race);
    }
    else ScheduleRaceExit(ram, ram.U32(race + 0x6c), delay, fade);
    return true;
}
bool ArcadeReplayExitButton(const GuestRam &ram, uint32_t race) {
    if (ram.U32(race + 0xcd0)) return true;
    const uint32_t mode = ram.U32(race + 0xcc8), vt = ram.U32(race + 100);
    if (mode < 2 || mode > 4) return false;
    const auto target = [&](uint32_t slot, uint32_t fn) {
        return ram.S16(vt + slot) == 0 && ram.U32(vt + slot + 4) == fn;
    };
    if (!target(0x230, 0x3d5eb0)) return false;
    const uint32_t ctl = race + 0x123cc;
    const uint32_t pressed = ram.U32(ctl + 0x198) & 1 ?
        (ram.U32(ctl + 0x1b8) ^ ram.U32(ctl + 0x188)) & ram.U32(ctl + 0x188) : 0;
    if (!(pressed & 0x40)) return true;
    if (!target(0x4c0, 0x38b788) || !target(0xb8, 0x38b778) ||
        !target(0x2b8, 0x38aab0) || !target(0x470, 0x33cf08)) return false;
    return ArcadeScheduleExit(ram, race, mode == 4 ? 1u : 2u, 0x3f000000, 0x3f000000);
}

namespace {
uint32_t Virtual(const GuestRam &ram, uint32_t object, uint32_t vptr, uint32_t slot,
                 std::initializer_list<uint32_t> tail, ReplayExternals &ext) {
    const uint32_t at = ram.U32(object + vptr) + slot;
    const uint32_t self = object + static_cast<uint32_t>(ram.S16(at));
    if (tail.size() == 0)
        return ext.Call(ram.U32(at + 4), {self});
    return ext.Call(ram.U32(at + 4), {self, *tail.begin()});
}
uint32_t Entry(const GuestRam &ram, uint32_t org, uint32_t index) {
    return ram.U32(ram.U32(ram.U32(org + 0x60) + 8) + 4 * index);
}
} // namespace

void PrepareReplay(const GuestRam &ram, uint32_t org, uint32_t mode, uint32_t save, ReplayExternals &ext) {
    if (save) {
        const uint32_t current = ram.U32(ram.U32(org + 0x84) + 0xcc8);
        if (current - 2u < 2u || !ram.U32(ram.U32(0x00622f4cu) + 0x39d7c))
            return;
    }
    const uint32_t list = ram.U32(org + 0x60), count = ram.U32(list);
    if (count == 0)
        return;
    if (count == 1) {
        const uint32_t created = Virtual(ram, list, 0x20, 0x10, {}, ext);
        Virtual(ram, ram.U32(org + 0x60), 0x20, 0x28, {created}, ext);
    }
    ram.W32(org + 0x94, 0);
    if (mode != 2)
        ext.Call(0x003b5070u, {Entry(ram, org, 1), Entry(ram, org, 0), save});
    if (mode == 0)
        ext.Call(0x00346708u, {1, 0});
    else if (mode == 1) {
        const uint32_t destination = ext.Call(0x003466d8u, {1, 0});
        const uint32_t source = ext.Call(0x003466d8u, {1, 2});
        // Original loads all four doublewords before each group of stores. Preserve forward block-copy
        // semantics even for overlapping buffers; neither memcpy nor memmove describes that case.
        std::array<uint8_t, 32> block;
        for (uint32_t offset = 0; offset < 0x10000; offset += 32) {
            for (uint32_t i = 0; i < 32; ++i)
                block[i] = ram.U8(source + offset + i);
            ram.WBlock(destination + offset, block.data(), 32);
        }
    }
    const uint32_t race = ram.U32(org + 0x84);
    const uint32_t record = Virtual(ram, race, 0x64, 0x240, {1}, ext);
    ram.W32(record + 0x1d0, 0);
    if (save) {
        const uint32_t info = Entry(ram, org, 1);
        ram.W32(info + 0x2888, 0);
        const uint32_t car = ConductorEntry(ram.U32(race + 0x70), 1);
        ext.Call(0x003b6ae8u, {info, car});
        ext.Call(0x003bba30u, {info + 0x1a0, 1});
        ram.W32(info + 0x343c, record);
        ext.Call(0x00346b70u, {record + 0xd4});
    }
}

void RestoreReplayEntry(const GuestRam &ram, uint32_t org, ReplayExternals &ext) {
    Virtual(ram, ram.U32(org + 0x84), 0x64, 0x218, {}, ext);
    ext.Call(0x003b4fa0u, {Entry(ram, org, 0)});
}
} // namespace gt4::game::race
