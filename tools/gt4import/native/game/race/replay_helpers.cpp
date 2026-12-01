#include "game/race/replay_helpers.h"
#include <array>
#include <cstring>

namespace gt4::game::race {
namespace {
void CopyGroup(const GuestRam &ram, uint32_t destination, uint32_t source, uint32_t size) {
    std::array<uint8_t, 32> block{};
    for (uint32_t i = 0; i < size; ++i)
        block[i] = ram.U8(source + i);
    ram.WBlock(destination, block.data(), size);
}
void CopyGroups(const GuestRam &ram, uint32_t destination, uint32_t source, uint32_t size) {
    for (uint32_t i = 0; i < size; i += 32)
        CopyGroup(ram, destination + i, source + i, 32);
}
void CopyWords(const GuestRam &ram, uint32_t destination, uint32_t source, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i)
        ram.W32(destination + 4 * i, ram.U32(source + 4 * i));
}
} // namespace

uint32_t ReplayBuffer(const GuestRam &ram, uint32_t slot) {
    return ram.U32(0x00620238) + ram.U32(0x0062023c) * slot;
}
uint32_t ReplayPage(const GuestRam &ram, uint32_t slot, uint32_t page) {
    return ReplayBuffer(ram, slot) + (page << 16);
}
void CopyReplayBuffer(const GuestRam &ram, uint32_t destination, uint32_t source) {
    // Slots have equal size and do not partially overlap; the original calls memcpy 005a4724.
    const uint32_t dst = ReplayBuffer(ram, destination), src = ReplayBuffer(ram, source), size = ram.U32(0x0062023c);
    if (dst == src)
        return;
    ram.Note(dst, size);
    std::memcpy(ram.Ptr(dst), ram.Ptr(src), size);
}
void SelectReplayPage(const GuestRam &ram, uint32_t manager, uint32_t page) {
    const uint32_t buffer = ram.U32(manager + 0x5c) + (page << 16);
    ram.W32(manager + 0x60, buffer);
    ram.W32(manager + 8 + 0x4c, 0xeb04);
    ram.W32(manager + 8, buffer + 0x14fc);
    ram.W32(manager + 8 + 0x48, buffer + 0x14f4);
}
void ResetReplayStream(const GuestRam &ram, uint32_t stream) {
    const uint32_t buffer = ram.U32(stream);
    ram.W32(stream + 12, 0);
    ram.W32(stream + 4, buffer);
    ram.W8(stream + 8, 0);
    for (uint32_t offset : {60u, 56u, 64u, 68u, 20u})
        ram.W32(stream + offset, 0);
    const std::array<uint8_t, 32> zero{};
    ram.WBlock(stream + 24, zero.data(), 32);
    if (!ram.U32(stream + 72))
        ram.W32(stream + 56, 1);
}
void ResetReplayManager(const GuestRam &ram, uint32_t manager) {
    if (ram.U32(manager + 4) == 1) {
        ram.W32(manager + 100, 0);
        ram.W32(manager + 104, 0);
        SelectReplayPage(ram, manager, 0);
    }
    ResetReplayStream(ram, manager + 8);
}
void BindReplayCar(const GuestRam &ram, uint32_t info, uint32_t car) {
    ram.W32(info + 0x18, car);
    ram.W32(info + 0x2894, car);
    if (const uint32_t model = ram.U32(info + 0x2880))
        ram.W32(model + 4, car);
}
void InitReplayLaps(const GuestRam &ram, uint32_t history, uint32_t mode) {
    ram.W32(history, mode);
    ram.W32(history + 4, 0);
    if (mode)
        return;
    ram.W32(history + 8, 0);
    ram.W32(history + 12, 0);
    ram.W32(history + 16, 0);
    for (uint32_t i = 1000; i != 0; --i)
        ram.W32(history + 20 + 4 * (i - 1), 359999999);
}
void StoreReplayBestLap(const GuestRam &ram, uint32_t info) {
    ram.W32(info + 0x11e4, ram.U32(ram.U32(info + 0x18) + 0x71c));
}
uint32_t CopyReplayCurve(const GuestRam &ram, uint32_t dst, uint32_t src) {
    CopyGroups(ram, dst + 0x24, src + 0x24, 0x100);
    return dst;
}
uint32_t CopyReplaySound(const GuestRam &ram, uint32_t dst, uint32_t src, ReplayExternals &ext) {
    // 00462c50(dst, 0): stop either the backend voice or the virtual sound instance before assignment.
    if (!ram.U32(dst + 4)) {
        if (const uint32_t voice = ram.U32(dst + 24)) {
            ext.Call(0x0055a258, {voice, 0});
            ram.W32(dst + 24, 0);
        }
    } else if (const uint32_t instance = ram.U32(dst + 20)) {
        const uint32_t at = ram.U32(instance + 100) + 24;
        ext.Call(ram.U32(at + 4), {instance + static_cast<uint32_t>(ram.S16(at)), 0});
        ram.W32(dst + 20, 0);
    }
    CopyWords(ram, dst, src, 4);
    ram.W32(dst + 20, 0);
    ram.W32(dst + 24, 0);
    return dst;
}
uint32_t CopyReplayCarAudio(const GuestRam &ram, uint32_t dst, uint32_t src, ReplayExternals &ext) {
    const uint32_t saved[3] = {ram.U32(dst + 0x28), ram.U32(dst + 0x2c), ram.U32(dst + 0x2cc)};
    CopyGroup(ram, dst + 0x14, src + 0x14, 20);
    CopyWords(ram, dst + 0x28, src + 0x28, 2);
    for (uint32_t i = 0; i < 2; ++i)
        CopyReplayCurve(ram, dst + 0x30 + 0x124 * i, src + 0x30 + 0x124 * i);
    for (uint32_t i = 0; i < 2; ++i)
        CopyReplaySound(ram, dst + 0x278 + 32 * i, src + 0x278 + 32 * i, ext);
    CopyGroup(ram, dst + 0x2b8, src + 0x2b8, 20);
    ram.W32(dst + 0x2cc, ram.U32(src + 0x2cc));
    CopyReplayCurve(ram, dst + 0x2d0, src + 0x2d0);
    CopyGroup(ram, dst + 0x3f4, src + 0x3f4, 20);
    for (uint32_t i = 0; i < 3; ++i)
        CopyReplaySound(ram, dst + 0x408 + 32 * i, src + 0x408 + 32 * i, ext);
    CopyWords(ram, dst + 0x468, src + 0x468, 3);
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t offset = 0x1a0 * i;
        CopyGroup(ram, dst + offset + 0x474, src + offset + 0x474, 20);
        for (uint32_t j = 0; j < 11; ++j)
            CopyReplaySound(ram, dst + offset + 0x488 + 32 * j, src + offset + 0x488 + 32 * j, ext);
        CopyWords(ram, dst + offset + 0x5e8, src + offset + 0x5e8, 11);
    }
    ram.W32(dst + 0xb38, ram.U32(src + 0xb38));
    CopyGroup(ram, dst, src, 20);
    ram.W32(dst + 0x28, saved[0]);
    ram.W32(dst + 0x2c, saved[1]);
    ram.W32(dst + 0x2cc, saved[2]);
    return dst;
}
void CopyReplayEntry(const GuestRam &ram, uint32_t dst, uint32_t src, uint32_t save, ReplayExternals &ext) {
    const uint32_t savedId = ram.U32(dst + 0x19c);
    CopyGroups(ram, dst + 0x20, src + 0x20, 0x180);
    const uint32_t savedHistory = ram.U32(dst + 0x1154);
    ram.W32(dst + 0x19c, savedId);
    CopyGroups(ram, dst + 0x1a0, src + 0x1a0, 0xfa0);
    CopyGroup(ram, dst + 0x1140, src + 0x1140, 24);
    ram.W32(dst + 0x1154, savedHistory);
    ram.W32(dst + 0x198, 1);
    CopyWords(ram, dst + 0x3440, src + 0x3440, 8);
    CopyGroup(ram, dst + 0x3468, src + 0x3468, 32);
    if (!save)
        ext.Call(0x003b5020, {dst, ram.U32(src + 0x2880)});
    else
        ram.W32(dst + 0x2884, ram.U32(src + 0x2880));
    CopyReplayCarAudio(ram, dst + 0x2900, src + 0x2900, ext);
    ram.W32(dst + 0x28fc, 1);
}
uint32_t CloneReplayModel(const GuestRam &ram, uint32_t dst, uint32_t src, ReplayExternals &ext) {
    const auto dispatch = [&](uint32_t slot) {
        const uint32_t at = ram.U32(dst + 8) + slot;
        ext.Call(ram.U32(at + 4), {dst + static_cast<uint32_t>(ram.S16(at))});
    };
    dispatch(0x10);
    const uint32_t vtable = ram.U32(dst + 8);
    CopyGroup(ram, dst, src, 8);
    ram.W32(dst + 8, ram.U32(src + 8));
    ram.W32(dst + 8, vtable);
    ram.W32(dst + 0x1668, ram.U32(src + 0x1668));
    ram.W32(dst + 0x166c, ram.U32(src + 0x166c));
    const uint32_t buffer = ext.Call(0x003ed9f0, {});
    ext.Call(0x00450ae8, {dst + 0x18, src + 0x18, buffer});
    dispatch(0x80);
    ram.W32(dst + 0x1670, ram.U32(src + 0x1670));
    ram.W32(dst + 0x1674, ram.U32(src + 0x1674));
    ext.Call(0x003b1b88, {dst + 0x5e0, src + 0x5e0});
    ext.Call(0x003b1b88, {dst + 0xe20, src + 0xe20});
    return dst;
}

void CloneReplayEntryModel(const GuestRam &ram, uint32_t entry, uint32_t source, ReplayExternals &ext) {
    const uint32_t model = entry + 0x11f0;
    CloneReplayModel(ram, model, source, ext);
    ram.W32(entry + 0x2880, model);
    ram.W32(model, entry + 0x2890);
    ram.W32(ram.U32(entry + 0x2880) + 4, ram.U32(entry + 0x18));
}
} // namespace gt4::game::race
