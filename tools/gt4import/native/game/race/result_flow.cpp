#include "game/race/result_flow.h"
#include "game/race/session_events.h"
#include "ee/fpu.h"
namespace gt4::game::race {
namespace {
int64_t Virtual(const GuestRam &ram, uint32_t self, uint32_t slot, std::initializer_list<uint32_t> args,
                ResultExternals &ext, uint32_t frame = 0) {
    const uint32_t v = ram.U32(self + 12) + slot, object = self + static_cast<uint32_t>(ram.S16(v)),
                   fn = ram.U32(v + 4);
    if (frame && args.size() == 1)
        return ext.CallAt(frame, fn, {object, *args.begin()});
    if (frame)
        return ext.CallAt(frame, fn, {object, *args.begin(), *(args.begin() + 1)});
    if (args.size() == 1)
        return ext.Call(fn, {object, *args.begin()});
    return ext.Call(fn, {object, *args.begin(), *(args.begin() + 1)});
}
} // namespace
void ResultBaseEvents(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t sp, ResultExternals &ext) {
    const uint32_t list = org + kEventListOffset, scratch = sp - 64, count = ram.U8(org + 0x901);
    for (uint32_t i = 0; i < count; ++i) {
        ram.W32(scratch, 0);
        if (!FindEventAt(ram, list, 5, scratch, static_cast<int32_t>(i)))
            continue;
        Virtual(ram, self, 0x30, {org, ram.U32(scratch)}, ext, scratch);
        if (Virtual(ram, self, 0x40, {ram.U32(scratch)}, ext, scratch) && !ram.U32(self))
            Virtual(ram, self, 0x38, {org}, ext, scratch);
    }
    if (ram.U32(self + 8) && FindEventAt(ram, list, 9, 0, 0)) {
        Virtual(ram, self, 0x30, {org, 0}, ext, scratch);
        if (!ram.U32(self))
            Virtual(ram, self, 0x38, {org}, ext, scratch);
    }
}
void ResultEntryFinalized(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t entry, ResultExternals &ext) {
    if (!ram.U32(self + 0x10) || ram.U32(self + 0x48))
        return;
    ext.Call(0x3b6fd0, {ram.U32(org + 0x60)});
    uint32_t info = ram.U32(ram.U32(org + 0x60) + 0x14), row = 0;
    while (info) {
        const uint32_t current = ram.U32(info + 0x14);
        if (!ram.U32(self + 0x14 + 4 * current) && current == entry) {
            ram.W32(self + 0x14 + 4 * current, 1);
            ram.W32(self + 0x48, 1);
            for (int32_t i = 0; i < ram.S32(self + 0x4f4); ++i)
                if (!ram.U32(self + 0x14 + 4 * i)) {
                    ram.W32(self + 0x48, 0);
                    break;
                }
            ext.Call(0x3dfbc8, {self, row, info});
            ResultSetEntry(ram, self, row, current);
            Virtual(ram, self, 0x48, {row, info}, ext);
            if (ram.U32(info + 0x14) == ram.U32(self + 4))
                ResultSelect(ram, self, row);
            return;
        }
        info = ram.U32(info + 0x10);
        ++row;
    }
}
void ResultArcadeEvents(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t view, uint32_t sp,
                        ResultExternals &ext) {
    ResultBaseEvents(ram, self, org, sp - 96, ext);
    if (!ram.U32(self + 0x10))
        return;
    const uint32_t count = ram.U8(org + 0x908), scratch = sp - 96;
    for (uint32_t i = 0; i < count; ++i) {
        ram.W32(scratch, 0);
        if (FindEventAt(ram, org + kEventListOffset, 12, scratch, static_cast<int32_t>(i))) {
            const uint32_t finished = self + 0x2c + 4 * ram.U32(scratch);
            if (!ram.U32(finished))
                ram.W32(finished, 1);
        }
    }
    if (!ram.U32(self))
        return;
    if (ram.U32(self + 0x5c))
        ext.ScriptTick(ram.U32(self + 0x5c), 0x3c888888u);
    if (ram.U32(self + 0x54))
        ext.Call(0x003ebf40u, {ram.U32(self + 0x54), ram.U32(self + 0x5c), view});
    ext.Call(0x003dfae0u, {self, org});
}
void ResultSelect(const GuestRam &ram, uint32_t self, uint32_t index) {
    if (ram.U32(self + 0x4f0) == index)
        return;
    ram.W32(self + 0x11c + 0xc0 * ram.U32(self + 0x4f0), 1);
    ram.W32(self + 0x4f0, index);
    ram.W32(self + 0x11c + 0xc0 * index, 1);
}
void ResultSetEntry(const GuestRam &ram, uint32_t self, uint32_t index, uint32_t entry) {
    ram.W32(self + 0x68 + index * 0xc0, entry);
    ram.W32(self + 0x11c + index * 0xc0, 1);
}
void ResultRefreshRow(const GuestRam &ram, uint32_t self, uint32_t index, uint32_t info, ResultExternals &ext) {
    Virtual(ram, self, 0x50, {self + index * 0xc0 + 0x9c, info}, ext);
    ram.W32(self + index * 0xc0 + 0x11c, 1);
}
void ResultOrder(const GuestRam &ram, uint32_t self, uint32_t org, ResultExternals &ext) {
    if (ram.U32(self + 0x48) || !ram.U32(self))
        return;
    ext.Call(0x003b6fd0u, {ram.U32(org + 0x60)});
    uint32_t info = ram.U32(ram.U32(org + 0x60) + 0x14), index = 0;
    while (info) {
        uint32_t entry = ram.U32(info + 0x14);
        if (!ram.U32(self + 0x14 + 4 * entry)) {
            if (ram.U32(self + 0x68 + 0xc0 * index) != entry) {
                ResultSetEntry(ram, self, index, entry);
                ResultRefreshRow(ram, self, index, info, ext);
                entry = ram.U32(info + 0x14);
            }
            if (entry == ram.U32(self + 4))
                ResultSelect(ram, self, index);
        }
        info = ram.U32(info + 0x10);
        ++index;
    }
}
uint32_t ResultCommand(const GuestRam &ram, uint32_t output, uint32_t self, uint32_t method, uint32_t argc,
                       uint32_t stack, uint32_t sp, ResultExternals &ext) {
    const uint32_t name = ram.U32(method), length = ram.U32(name - 16), temporary = sp - 80;
    uint32_t kind = 9;
    // 0x005fbdd0 compares a requested substring; a longer method with the same prefix also matches.
    for (uint32_t i = 0; i < 9; ++i) {
        const uint32_t literal = 0x006a36f0u + i * 16;
        uint32_t n = 0;
        while (ram.U8(literal + n))
            ++n;
        if (length < n)
            continue;
        uint32_t j = 0;
        while (j < n && ram.U8(name + j) == ram.U8(literal + j))
            ++j;
        if (j == n) {
            kind = i;
            break;
        }
    }
    uint32_t index = 0;
    if (kind == 0 || kind == 2 || kind == 3 || kind == 4) {
        const uint32_t number = static_cast<uint32_t>(ext.Call(0x477460, {ram.U32(stack + 8) - 8}));
        index = ee::FpuCvtWS(number);
    }
    if (kind == 6)
        ext.Call(0x3b76f0, {ram.U32(self + 0x4f8) + 0xf4, 1, 0, 0});
    if (kind == 7) {
        const uint32_t sound = static_cast<uint32_t>(ext.Call(0x4772a8, {ram.U32(stack + 8) - 8}));
        ext.Call(0x4857c8, {sound});
    }
    if (kind == 9) {
        const uint32_t v = ram.U32(self + 12) + 0x88;
        ext.Call(ram.U32(v + 4),
                 {output, self + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(v))), method, argc, stack});
        return output;
    }
    ext.Call(0x480fa0, {stack, argc});
    if (kind == 1) {
        ram.W32(output, 6);
        ram.W32(output + 4, ee::FpuCvtSW(ram.U32(self + 0x4f0)));
        return output;
    }
    if (kind == 6 || kind == 7) {
        ram.W32(output, 1);
        return output;
    }
    ram.W32(temporary, 1);
    if (kind == 2 || kind == 3)
        ext.Call(0x476ae8, {temporary, self + 0xc0 * index + (kind == 2 ? 0x6cu : 0x9cu)});
    else {
        uint32_t value = 0;
        if (kind == 0)
            value = ram.U32(self + 0x11c + 0xc0 * index);
        else if (kind == 4)
            value = static_cast<int32_t>(index) < ram.S32(self + 0x4f4);
        else if (kind == 5)
            value = ram.U32(self + 0x4fc);
        else if (kind == 8) {
            const uint32_t v = ram.U32(self + 12) + 0x80;
            value = static_cast<uint32_t>(
                ext.Call(ram.U32(v + 4), {self + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(v)))}));
        }
        ext.Call(0x476b30, {temporary, value});
        if (kind == 0)
            ram.W32(self + 0x11c + 0xc0 * index, 0);
    }
    ext.Call(0x476768, {output, temporary});
    ext.Call(0x4768c0, {temporary});
    return output;
}
} // namespace gt4::game::race
