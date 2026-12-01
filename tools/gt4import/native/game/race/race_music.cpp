#include "game/race/race_music.h"
#include "ee/fpu.h"
#include "game/menu/rng.h"

namespace gt4::game::race {
namespace {
uint32_t Owner(const GuestRam& ram, uint32_t bgm) { return ram.U32(ram.U32(bgm) + 0x84); }
void Virtual(const GuestRam& ram, uint32_t bgm, uint32_t slot, RaceMusicExternals& ext) {
    const uint32_t v = ram.U32(bgm + 4) + slot;
    ext.Call(ram.U32(v + 4), {bgm + static_cast<uint32_t>(ram.S16(v))});
}
}
uint32_t RaceMusicEnabled(const GuestRam& ram, uint32_t bgm) {
    const uint32_t options = ram.U32(0x00622f4cu);
    if (ram.U32(Owner(ram, bgm) + 0xcc8) < 2) return ram.U32(options + 0x38d1c);
    return ram.U32(options + 0x38d2c) ^ (ram.U32(bgm + 0x34) != 0 ? 1u : 0u);
}
uint32_t RaceMusicVolume(const GuestRam& ram, uint32_t bgm) {
    return RaceMusicEnabled(ram, bgm) ? ee::FpuMul(ram.U32(bgm + 0x1bc), ram.U32(bgm + 0x1c0), nullptr) : 0;
}
void RaceMusicFrame(const GuestRam& ram, uint32_t bgm, uint32_t scratchTop, RaceMusicExternals& ext) {
    if(!ram.U32(Owner(ram,bgm)+0xcd0))ext.Call(0x547a88,{},RaceMusicVolume(ram,bgm));
    const uint32_t sp=scratchTop-48;ram.W32(sp,0);ram.W32(sp+4,0);
    const uint32_t time=ee::FpuAdd(ext.Call(ram.U32(bgm+16),{sp,sp+4}),0x3d088888,nullptr);
    ram.W32(bgm+20,ext.Call(ram.U32(bgm+12),{}));
    const uint32_t iteration=ram.U32(sp);
    const auto asUnsigned=[](uint32_t n) {
        if(!(n&0x80000000))return ee::FpuCvtSW(n);
        const uint32_t half=ee::FpuCvtSW((n>>1)|(n&1));return ee::FpuAdd(half,half,nullptr);
    };
    for(uint32_t i=0;i<32;++i) {
        const uint32_t cursor=bgm+60+4*i;
        ram.W32(cursor+128,ram.U32(0x69f3b8));ram.W32(cursor+256,0);
        const uint32_t track=ram.U32(bgm+20);
        if(!track || !ram.U32(track+16+4*i))continue;
        const uint32_t count=ram.U32(track+16+4*i),markers=ram.U32(track+0x90+4*i),rate=ee::FpuCvtSW(ram.U32(track+8));
        const auto marker=[&](uint32_t index){return ee::FpuDiv(asUnsigned(ram.U32(markers+4*index)),rate,nullptr);};
        uint32_t next=ram.U32(0x69f3bc);
        if(ram.S32(cursor)<static_cast<int32_t>(count)) {
            next=marker(ram.U32(cursor));
            if(ee::FpuLt(next,time)) {
                ram.W32(cursor+256,1);const uint32_t n=ram.U32(cursor)+1;ram.W32(cursor,n);
                next=n==count?ram.U32(0x69f3bc):marker(n);
            }
        }
        if(ee::FpuLt(next,0))next=ee::FpuAdd(marker(0),ee::FpuDiv(asUnsigned(ram.U32(track+12)),rate,nullptr),nullptr);
        if(iteration!=ram.U32(bgm+56)){ram.W32(cursor+256,1);ram.W32(cursor,0);next=marker(0);}
        ram.W32(cursor+128,ee::FpuSub(next,time,nullptr));
    }
    if(ram.U32(sp+4) && ram.U32(bgm+48)) {
        const uint32_t slot=ram.U32(bgm+4)+0x28;
        ext.Call(ram.U32(slot+4),{bgm+static_cast<uint32_t>(ram.S16(slot)),12,0});
        ram.W32(sp,ram.U32(bgm+56));
    }
    ram.W32(bgm+56,ram.U32(sp));
}
void RaceMusicSetLevel(const GuestRam& ram, uint32_t bgm, uint32_t level) { ram.W32(bgm + 0x1c0, level); }
void RaceMusicReset(const GuestRam& ram, uint32_t bgm, uint32_t volume, RaceMusicExternals& ext) {
    ext.Call(ram.U32(bgm + 8), {});
    ram.W32(bgm + 0x1bc, volume);
    ram.W32(bgm + 0x38, 0);
    for (uint32_t i = 0; i < 32; ++i) {
        ram.W32(bgm + 0x3c + 4 * i, 0);
        ram.W32(bgm + 0xbc + 4 * i, 0);
        ram.W32(bgm + 0x13c + 4 * i, 0);
    }
}
void RaceMusicSelect(const GuestRam& ram, uint32_t bgm, int32_t track, uint32_t repeat, uint32_t sp,
                     RaceMusicExternals& ext) {
    const uint32_t org = ram.U32(bgm), race = ram.U32(org + 0x84);
    const uint32_t settings = ext.Call(0x00462868u, {});
    uint32_t volume = ext.Call(0x00462db0u, {settings, 0});
    if (ram.U32(race + 0xcd0)) return;
    // 0x0033d078 is an unconditional zero-return leaf in this image.
    if (track < 0) { Virtual(ram, bgm, 0x40, ext); return; }
    if (track == 12) {
        const uint32_t options = ram.U32(0x00622f4cu);
        const uint32_t setting = ram.U32(options + (ram.U32(ram.U32(org + 0x84) + 0xcc8) < 2 ? 0x38d20u : 0x38d30u));
        const uint32_t scale = ee::FpuMul(ee::FpuCvtSW(setting), 0x3c000000u, nullptr);
        volume = ee::FpuMul(volume, scale, nullptr);
    }
    const uint32_t scratch = sp - 144;
    ram.W32(scratch, 0xffffffffu);
    if (track == 12) {
        const uint32_t entry = ext.Call(0x00438170u, {bgm + 0x9d8});
        if (!entry) Virtual(ram, bgm, 0x40, ext);
        else {
            ext.Call(0x00462288u, {scratch + 16, entry, scratch});
            for (uint32_t i = 0; i < 24; ++i) ram.W8(scratch + 48 + i, ram.U8(scratch + 16 + i));
            for (uint32_t i = 0; i < 24; ++i) ram.W8(bgm + 24 + i, ram.U8(scratch + 48 + i));
            ext.Call(0x0033d810u, {bgm, ram.U32(scratch), 0}, volume);
        }
    } else {
        ext.Call(0x00462188u, {static_cast<uint32_t>(track), 0xffffffffu, repeat}, RaceMusicEnabled(ram, bgm) ? volume : 0);
        ram.W32(bgm + 0x14, 0);
        ram.W32(bgm + 0x30, 0);
        ext.Call(0x0033d110u, {bgm}, volume);
    }
    Virtual(ram, bgm, 0x10, ext);
}
void RaceMusicPlaylistStart(const GuestRam& ram, uint32_t bgm, uint32_t index, uint32_t repeat,
                            uint32_t volume, RaceMusicExternals& ext) {
    ext.Call(0x00462188u, {12, index, repeat}, RaceMusicEnabled(ram, bgm) ? volume : 0);
    ram.W32(bgm + 0x14, 0);
    ram.W32(bgm + 0x30, 1);
    ext.Call(0x0033d110u, {bgm}, volume);
}
void RaceMusicStop(const GuestRam& ram, uint32_t bgm, RaceMusicExternals& ext) {
    if (!ram.U32(Owner(ram, bgm) + 0xcd0)) ext.Call(0x00462200u, {});
    ram.W32(bgm + 0x14, 0);
    ext.Call(0x0033d110u, {bgm}, 0x3f800000u);
}
void RaceMusicPause(RaceMusicExternals& ext) { ext.Call(0x00547900u, {}); }
void RaceMusicResume(RaceMusicExternals& ext) { ext.Call(0x00547960u, {}); }
uint32_t MusicRandom(const GuestRam& ram, RaceMusicExternals& ext) {
    const bool local = ram.U32(0x00623a34u) != 0;
    if (local) ext.Call(0x00576100u, {0x00846948u});
    const uint32_t time = local ? 0 : ext.Call(0x005b8450u, {});
    const uint32_t address = local ? 0x00846950u : 0x00874d50u;
    uint32_t state = ram.U32(address);
    const uint32_t value = menu::RngNext(&state);
    ram.W32(address, state);
    if (local) ext.Call(0x00576140u, {0x00846948u});
    return value + time;
}
void MusicRandomMode(const GuestRam& ram, uint32_t mode) {
    ram.W32(0x00623a34u, mode == 1 ? 1u : 0u);
    ram.W32(0x00846950u, menu::kRngSeed);
}
uint32_t MusicCategory(const GuestRam& ram, uint32_t output, int32_t category) {
    const uint32_t list = ram.U32(0x00623998u);
    if (list && category == -1) {
        const uint32_t start = ram.U32(list + 0x14);
        ram.W32(output + 4, ram.U32(list + 0x10));
        ram.W32(output, start);
    } else if (list && category < ram.S32(list + 0xc)) {
        const uint32_t row = list + static_cast<uint32_t>(category) * 8;
        ram.W32(output, ram.U32(row + 0x14));
        ram.W32(output + 4, ram.U32(row + 0x18));
    } else { ram.W32(output, 0); ram.W32(output + 4, 0); }
    return output;
}
void MusicPlaylistReset(const GuestRam& ram, uint32_t playlist) {
    uint8_t empty = 1;
    for (uint32_t i = 0; i < ram.U32(playlist); ++i) {
        const uint32_t entry = playlist + 0x10 + 16 * i;
        const bool disabled = ram.U8(entry + 9) == 0;
        ram.W8(entry + 8, disabled ? 1u : 0u);
        if (!disabled) empty = 0;
    }
    ram.W8(playlist + 7, empty);
}
void MusicPlaylistSequential(const GuestRam& ram, uint32_t playlist) {
    MusicPlaylistReset(ram, playlist);
    ram.W16(playlist + 4, 0);
    uint8_t order = 0;
    for (uint32_t i = 0; i < ram.U32(playlist); ++i) {
        const uint32_t entry = playlist + 0x10 + 16 * i;
        ram.W8(entry + 10, ram.U8(entry + 9) ? order++ : 255u);
    }
}
uint32_t MusicPlaylistNext(const GuestRam& ram, uint32_t playlist) {
    uint32_t enabled = 0;
    for (uint32_t i = 0; i < ram.U32(playlist); ++i) enabled += ram.U8(playlist + 0x19 + 16 * i) != 0;
    if (!enabled) ram.W8(playlist + 7, 1);
    else ram.W16(playlist + 4, static_cast<uint16_t>(ram.U16(playlist + 4) % enabled));
    uint32_t cursor = ram.U16(playlist + 4);
    for (;;) {
        if (ram.U8(playlist + 7)) return 0;
        uint32_t index = 0;
        while (index < ram.U32(playlist)) {
            const uint32_t entry = playlist + 0x10 + 16 * index;
            if (static_cast<int64_t>(cursor) == ram.S8(entry + 10)) {
                if (!ram.U8(entry + 8)) {
                    ram.W8(entry + 8, 1);
                    cursor = (cursor + 1) % enabled;
                    if (!cursor) MusicPlaylistReset(ram, playlist);
                    ram.W16(playlist + 4, static_cast<uint16_t>(cursor));
                    return entry;
                }
                ++cursor;
                index = 1;
            } else ++index;
        }
    }
}
void MusicPlaylistShuffle(const GuestRam& ram, uint32_t playlist) {
    MusicPlaylistReset(ram, playlist);
    for (uint32_t i = 0; i < ram.U32(playlist); ++i) ram.W8(playlist + 0x1a + 16 * i, 255);
    uint32_t state = ram.U16(playlist + 8);
    ram.W16(playlist + 4, 0);
    uint8_t order = 0;
    for (uint32_t i = 0; i < ram.U32(playlist); ++i) {
        const uint32_t count = ram.U32(playlist);
        uint32_t countFloat = ee::FpuCvtSW(count);
        if (count & 0x80000000u) countFloat = ee::FpuAdd(countFloat, 0x4f800000u, nullptr);
        const uint32_t draw = ee::FpuMul(menu::RngFloat01(&state), countFloat, nullptr);
        uint32_t index = ee::FpuCvtWS(draw);
        if (ee::FpuLe(0x4f000000u, draw)) index = ee::FpuCvtWS(ee::FpuSub(draw, 0x4f000000u, nullptr)) | 0x80000000u;
        for (uint32_t checked = 0; checked < count; ++checked) {
            const uint32_t entry = playlist + 0x10 + 16 * index;
            if (ram.U8(entry + 9) && ram.S8(entry + 10) < 0) break;
            ++index;
            if (index >= count) index = 0;
        }
        const uint32_t entry = playlist + 0x10 + 16 * index;
        if (ram.S8(entry + 10) < 0) ram.W8(entry + 10, order++);
    }
    uint32_t next = ee::FpuMul(menu::RngFloat01(&state), 0x47000000u, nullptr);
    if (ee::FpuLe(0x4f000000u, next)) next = ee::FpuSub(next, 0x4f000000u, nullptr);
    ram.W16(playlist + 8, static_cast<uint16_t>(ee::FpuCvtWS(next)));
}
void MusicPlaylistReorder(const GuestRam& ram, uint32_t playlist) {
    if (ram.U8(playlist + 6)) MusicPlaylistShuffle(ram, playlist);
    else MusicPlaylistSequential(ram, playlist);
}
void MusicPlaylistMode(const GuestRam& ram, uint32_t playlist, uint8_t mode) {
    ram.W8(playlist + 6, mode);
    MusicPlaylistReorder(ram, playlist);
}
void MusicPlaylistSetCount(const GuestRam& ram, uint32_t playlist, uint32_t count) {
    ram.W32(playlist, count);
    ram.W16(playlist + 4, 0);
    ram.W8(playlist + 7, count == 0 ? 1 : 0);
}
} // namespace gt4::game::race
