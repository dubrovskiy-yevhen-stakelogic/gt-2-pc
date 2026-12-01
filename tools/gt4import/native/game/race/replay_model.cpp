#include "game/race/replay_model.h"
#include <array>
#include <cstring>

namespace gt4::game::race {
namespace {
void Words(const GuestRam &r, uint32_t d, uint32_t s, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i)
        r.W32(d + i * 4, r.U32(s + i * 4));
}
void Quad(const GuestRam &r, uint32_t d, uint32_t s) {
    std::array<uint8_t, 16> value;
    std::memcpy(value.data(), r.Ptr(s), 16);
    r.WBlock(d, value.data(), 16);
}
} // namespace
uint32_t ModelPoolTake(const GuestRam &r, uint32_t pool) {
    const uint32_t block = r.U32(pool + 12), free = r.U32(pool + 20), used = r.U32(pool + 16);
    const uint32_t next = r.U32(block);
    r.W32(pool + 20, free - 1);
    r.W32(pool + 16, used + 1);
    r.W32(pool + 12, next);
    return block;
}
void InitHumanPose(const GuestRam &r, uint32_t pose) {
    const auto bone = [&](uint32_t at, uint32_t vtable) {
        for (uint32_t off : {0x10u, 0x14u, 0x18u, 0x40u, 0x44u})
            r.W32(pose + at + off, 0);
        r.W32(pose + at + 0x1c, 0x3f800000);
        r.W32(pose + at + 0x20, vtable);
    };
    bone(0, 0x686518);
    for (uint32_t at = 0x70; at <= 0x2a0; at += 0x50)
        bone(at, 0x686570);
    bone(0x2f0, 0x686518);
    for (uint32_t at = 0x360; at <= 0x630; at += 0x50)
        bone(at, 0x686570);
}
void InitHumanModel(const GuestRam &r, uint32_t h) {
    r.W32(h, 0);
    r.W32(h + 0x7dc, 0x67fb88);
    InitHumanPose(r, h + 0x10);
    r.W32(h + 0x690, 0x3f800000);
    r.W32(h + 0x694, 0x3f800000);
    r.W32(h + 0x698, 0);
    r.W32(h + 0x69c, 0);
    r.W32(h + 0x6a0, 0);
    for (uint32_t off : {0x6b0u, 0x6b4u, 0x6b8u, 0x6c4u, 0x7b4u, 0x7b8u, 0x7bcu, 0x7c0u})
        r.W32(h + off, 0);
    r.W32(h + 0x6bc, 1);
    r.W16(h + 0x6c0, 0xffff);
    r.W16(h + 0x6c2, 0xffff);
    r.W32(h + 0x708, 0x3f000000);
    r.W32(h + 0x70c, 0x3e800000);
    for (uint32_t i = 0; i < 20; ++i) {
        r.W16(h + 0x710 + i * 4, 0xffff);
        r.W16(h + 0x712 + i * 4, 0xffff);
        r.W32(h + 0x764 + i * 4, 0);
    }
    r.W16(h + 0x760, 0xffff);
    r.W16(h + 0x762, 0xffff);
    r.W32(h + 0x7b8, 1);
    for (uint32_t off = 0x7c4; off <= 0x7d8; off += 4)
        r.W32(h + off, 0);
}
void InitRaceDriverModel(const GuestRam &r, uint32_t h) {
    InitHumanModel(r, h);
    r.W32(h + 0x7dc, 0x67fb50);
    r.W32(h + 0x7e0, 0);
    r.W32(h + 0x7e8, 0);
    r.W32(h + 0x834, 0);
}
void InitRaceCrewModel(const GuestRam &r, uint32_t h) {
    InitRaceDriverModel(r, h);
    r.W32(h + 0x7dc, 0x67df68);
}
void InitCarModelHandle(const GuestRam &r, uint32_t h) {
    r.W32(h, 0);
    r.W32(h + 8, h);
    r.W32(h + 4, 0x688628);
    r.W32(h + 0x10, h);
    r.W32(h + 0x30, 0);
    r.W32(h + 0xc, 0x6885f0);
    for (uint32_t off = 0x14; off <= 0x2c; off += 4)
        r.W32(h + off, 0);
    for (uint32_t off : {0x38u, 0x3cu, 0x40u, 0x44u, 0x48u, 0x60u, 0x7cu, 0x80u, 0x84u})
        r.W32(h + off, 0);
    r.W32(h + 0x5c, 0x3f000000);
    r.W32(h + 0x88, 1);
    r.W32(h + 0x8c, 0xffffffff);
    r.W32(h + 0x90, 0x435c0000);
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t wheel = h + 0x94 + i * 0x38;
        for (uint32_t off : {0x2cu, 0xcu, 0x10u, 0x14u, 0x24u, 0x28u})
            r.W32(wheel + off, 0);
        r.W32(wheel + 0x1c, 0x3f800000);
        r.W32(wheel + 0x18, 0x3f800000);
    }
    r.W32(h + 0x174, 1);
    for (uint32_t off : {0x5b8u, 0x5bcu, 0x64u, 0x74u, 0x78u})
        r.W32(h + off, 0);
    for (uint32_t i = 0; i < 16; ++i)
        r.W32(h + 0x578 + i * 4, i % 5 == 0 ? 0x3f800000 : 0);
}
void ModelPoolReturn(const GuestRam &r, uint32_t pool, uint32_t block) {
    r.W32(block, r.U32(pool + 12));
    r.W32(pool + 12, block);
    const uint32_t free = r.U32(pool + 20), used = r.U32(pool + 16);
    r.W32(pool + 20, free + 1);
    r.W32(pool + 16, used - 1);
}
uint32_t ReleaseSharedModel(const GuestRam &r, uint32_t table, uint32_t part) {
    for (uint32_t i = 0; i < 6; ++i) {
        const uint32_t row = table + i * 12;
        for (uint32_t j = 0; j < 2; ++j) {
            if (r.U32(row + 4 + j * 4) != part)
                continue;
            r.W32(row + 4 + j * 4, 0);
            if (!r.U32(row + 4) && !r.U32(row + 8)) {
                r.W32(row + 8, 0);
                r.W32(row + 4, 0);
                const uint32_t block = r.U32(row);
                r.W32(row, 0);
                return block;
            }
            break;
        }
    }
    return 0;
}
uint32_t DetachCarModel(const GuestRam &r, uint32_t handle) {
    const uint32_t block = r.U32(handle);
    r.W32(handle + 0x5bc, 0);
    r.W32(handle, 0);
    r.W32(handle + 0x5b8, 0);
    return block;
}
void ReleaseRaceModel(const GuestRam &r, uint32_t model, ReplayExternals &ext) {
    ext.Call(0x3eda10, {DetachCarModel(r, model + 24)});
    if (const uint32_t p = r.U32(model + 16)) {
        ext.Call(0x3eda90, {p});
        r.W32(model + 16, 0);
    }
    if (r.U32(model + 12)) {
        ext.Call(0x44f4b0, {});
        ext.Call(0x3eda90, {r.U32(model + 12)});
        r.W32(model + 12, 0);
    }
    if (const uint32_t p = r.U32(model + 20)) {
        ext.Call(0x575da0, {p});
        r.W32(model + 20, 0);
    }
    r.W32(model + 0x1670, 0);
    r.W32(model + 0x1674, 0);
    ResetHumanInstance(r, model + 0x5e0, ext);
    ResetHumanInstance(r, model + 0xe20, ext);
}
uint32_t CopyHumanWeights(const GuestRam &r, uint32_t d, uint32_t s) {
    Words(r, d, s, 4);
    return d;
}
uint32_t CopyHumanChannels(const GuestRam &r, uint32_t d, uint32_t s) {
    Words(r, d, s, 24);
    return d;
}
uint32_t CopyHumanMotion(const GuestRam &r, uint32_t d, uint32_t s) {
    Words(r, d + 8, s + 8, 16);
    r.W32(d + 4, r.U32(s + 4));
    r.W16(d, r.U16(s));
    r.W16(d + 2, r.U16(s + 2));
    return d;
}
uint32_t CopyHumanPose(const GuestRam &r, uint32_t d, uint32_t s) {
    // Each pose record preserves the matrix padding and cached vector at +0x20.
    const auto pose = [&](uint32_t at) {
        for (uint32_t offset : {0u, 0x10u, 0x30u})
            Quad(r, d + at + offset, s + at + offset);
        Words(r, d + at + 0x40, s + at + 0x40, 2);
    };
    pose(0);
    Quad(r, d + 0x50, s + 0x50);
    Quad(r, d + 0x60, s + 0x60);
    for (uint32_t at = 0x70; at <= 0x2f0; at += 0x50)
        pose(at);
    Quad(r, d + 0x340, s + 0x340);
    Quad(r, d + 0x350, s + 0x350);
    for (uint32_t at = 0x360; at <= 0x630; at += 0x50)
        pose(at);
    return d;
}
uint32_t CopyHumanState(const GuestRam &r, uint32_t d, uint32_t s) {
    CopyHumanPose(r, d, s);
    CopyHumanWeights(r, d + 0x680, s + 0x680);
    r.W32(d + 0x690, r.U32(s + 0x690));
    return d;
}
void ResetHumanInstance(const GuestRam &r, uint32_t human, ReplayExternals &ext) {
    if (const uint32_t instance = r.U32(human + 0x6b0)) {
        ext.Call(0x5fa890, {r.U32(human), instance, 0x3b04b0});
        r.W32(human + 0x6b0, 0);
    }
}
void CreateHumanInstance(const GuestRam &r, uint32_t human, ReplayExternals &ext) {
    if (const uint32_t model = r.U32(human)) {
        const uint32_t instance = ext.Call(0x5fa820, {model, 0x3b0490});
        r.W32(human + 0x6b0, instance);
        if (instance)
            ext.Call(0x454698, {r.U32(human), instance, 0x6a2448, 4});
    }
}
uint32_t CopyHumanModel(const GuestRam &r, uint32_t d, uint32_t s, ReplayExternals &ext) {
    const uint32_t vt = r.U32(d + 0x7dc) + 0x20;
    ext.Call(r.U32(vt + 4), {d + static_cast<uint32_t>(r.S16(vt))});
    r.W32(d, r.U32(s));
    CopyHumanState(r, d + 0x10, s + 0x10);
    CreateHumanInstance(r, d, ext);
    Words(r, d + 0x6b4, s + 0x6b4, 2);
    CopyHumanMotion(r, d + 0x6c0, s + 0x6c0);
    Words(r, d + 0x708, s + 0x708, 2);
    for (uint32_t i = 0; i < 20; ++i) {
        r.W16(d + 0x710 + i * 4, r.U16(s + 0x710 + i * 4));
        r.W16(d + 0x712 + i * 4, r.U16(s + 0x712 + i * 4));
        r.W32(d + 0x764 + i * 4, r.U32(s + 0x764 + i * 4));
    }
    r.W16(d + 0x760, r.U16(s + 0x760));
    r.W16(d + 0x762, r.U16(s + 0x762));
    Words(r, d + 0x7b4, s + 0x7b4, 2);
    r.W32(d + 0x7c0, r.U32(s + 0x7c0));
    for (uint32_t i = 0; i < 3; ++i) {
        r.W32(d + 0x7c4 + i * 4, r.U32(s + 0x7c4 + i * 4));
        r.W32(d + 0x7d0 + i * 4, r.U32(s + 0x7d0 + i * 4));
    }
    r.W32(d + 0x7bc, 1);
    return d;
}
uint32_t CopyRaceHumanModel(const GuestRam &r, uint32_t d, uint32_t s, ReplayExternals &ext) {
    CopyHumanModel(r, d, s, ext);
    CopyHumanChannels(r, d + 0x7e0, s + 0x7e0);
    return d;
}
} // namespace gt4::game::race
