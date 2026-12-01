#include "game/race/model_instance.h"
#include "game/race/model_expression.h"

namespace gt4::game::race {
uint32_t FindModelTag(const GuestRam& r, uint32_t model, uint32_t tag) {
    uint32_t p = r.U32(model + 0x68);
    if (p) {
        while (r.U32(p) & 0xffffff00u) {
            if ((r.U32(p) >> 8) == tag) return p;
            p += r.U8(p) == 0xff ? 8 : r.U8(p) * 4 + 4;
        }
    }
    return 0;
}
uint32_t FindModelPartName(const GuestRam& r, uint32_t model, uint32_t part) {
    if (const uint32_t table = r.U32(model + 0x58))
        for (uint32_t i = 0; i < r.U16(model + 0x2a); ++i)
            if (r.U32(table + i * 8 + 4) == part) return r.U32(table + i * 8);
    return 0;
}
void InitCarModelDisplay(const GuestRam& r, uint32_t handle, ReplayExternals& ext) {
    const auto section = [&](uint32_t offset) { const uint32_t model = r.U32(handle); return model ? r.U32(model + offset) : 0; };
    const auto instance = [&](uint32_t model) { return model ? r.U32(model + 0x7c) : 0; };
    const auto init = [&](uint32_t p, uint32_t names, uint32_t count) {
        if (p) InitModelInstance(r, r.U32(p), p, names, count, ext);
    };
    r.W32(handle + 0x34, 0); r.W32(handle + 0x44, 0);
    if (const uint32_t p = instance(section(0x18))) {
        init(p, 0x6aab70, 11); r.W32(p + 20, handle + 4);
    }
    const auto overrideModel = [&](uint32_t offset, uint32_t overrideOffset) {
        if (!r.U32(handle)) return 0u;
        const uint32_t overridden = r.U32(handle + overrideOffset);
        return overridden ? overridden : section(offset);
    };
    if (const uint32_t p = instance(overrideModel(0x20, 0x5b8))) {
        init(p, 0, 0); r.W32(p + 20, handle + 12);
    }
    init(instance(section(0x2c)), 0, 0);
    init(instance(section(0x30)), 0, 0);
    init(instance(overrideModel(0x28, 0x5bc)), 0, 0);
    const uint32_t tag = FindModelTag(r, section(0x20), 0x800000);
    if (!tag) r.W32(handle + 0x84, 0);
    else if (r.U8(tag)) r.W32(handle + 0x84, r.U32(tag + 4));
    if (const uint32_t wheels = section(0x20)) {
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t name = FindModelPartName(r, wheels, i);
            uint32_t same = 0;
            if (name) {
                uint32_t k = 0;
                while (r.U8(name + k) && r.U8(name + k) == r.U8(0x6aa8a8 + k)) ++k;
                same = r.U8(name + k) == r.U8(0x6aa8a8 + k);
            }
            r.W32(handle + 0xc0 + i * 0x38, same);
        }
    }
    for (uint32_t i = 0; i < 4; ++i) { r.W32(handle + 0xc4 + i * 0x38, 0); r.W32(handle + 0xc8 + i * 0x38, 0); }
}
uint32_t LayoutModelInstance(const GuestRam &r, uint32_t model, uint32_t instance) {
    const uint32_t first = instance + 32;
    r.W32(instance + 4, first);
    const uint32_t second = first + 4 * r.U16(model + 0x20);
    r.W32(instance + 8, second);
    const uint32_t third = second + 4 * r.U16(model + 0x22);
    r.W32(instance + 16, third);
    const uint32_t count = r.U16(model + 0x24);
    r.W32(instance, model);
    r.W32(instance + 12, third + 4 * count);
    return instance;
}
void BindModelChannels(const GuestRam &r, uint32_t model, uint32_t instance, uint32_t names, uint32_t count) {
    if (!names)
        return;
    if (!count)
        while (r.U32(names + count * 8))
            ++count;
    const auto compare = [&](uint32_t left, uint32_t right) {
        for (;;) {
            const uint32_t a = r.U8(left++), b = r.U8(right++);
            if (a != b)
                return static_cast<int32_t>(a) - static_cast<int32_t>(b);
            if (!a)
                return 0;
        }
    };
    for (uint32_t i = 0; i < r.U16(model + 0x24); ++i) {
        const uint32_t key = r.U32(r.U32(model + 0x4c) + i * 8);
        uint32_t low = 0, high = count;
        while (low < high) {
            const uint32_t middle = low + (high - low) / 2;
            if (compare(r.U32(names + middle * 8), key) < 0)
                low = middle + 1;
            else
                high = middle;
        }
        if (low < count && !compare(r.U32(names + low * 8), key))
            r.W32(r.U32(instance + 16) + i * 4, r.U32(names + low * 8 + 4));
    }
}
void RunModelPhase(const GuestRam &r, uint32_t model, uint32_t phase, uint32_t instance, ReplayExternals &ext) {
    if (!instance)
        return;
    const std::array<uint32_t, 3> banks{r.U32(instance + 4), r.U32(instance + 8), r.U32(instance + 12)};
    for (uint32_t i = 0; i < r.U16(model + 0x16); ++i) {
        const int32_t offset = r.S32(r.U32(model + 0x38) + i * 0x28 + phase * 4 + 0x1c);
        if (offset >= 0)
            ModelExpression(r, banks, r.U32(model + 0x5c), static_cast<uint32_t>(offset), r.U32(instance + 0x14), ext);
    }
}
void InitModelInstance(const GuestRam &r, uint32_t model, uint32_t instance, uint32_t names, uint32_t count,
                       ReplayExternals &ext) {
    r.W32(instance + 0x14, 0);
    r.W16(instance + 0x18, 0);
    for (uint32_t i = 0; i < r.U16(model + 0x24); ++i) {
        const uint32_t record = r.U32(model + 0x4c) + i * 8;
        const uint32_t destination = r.U32(instance + 12) + 4 * r.U16(record + 6);
        for (uint32_t k = 0; k < r.U16(record + 4) * 4u; ++k)
            r.W8(destination + k, 0);
    }
    RunModelPhase(r, model, 0, instance, ext);
    for (uint32_t k = 0; k < r.U16(model + 0x24) * 4u; ++k)
        r.W8(r.U32(instance + 16) + k, 0);
    BindModelChannels(r, model, instance, names, count);
}
} // namespace gt4::game::race
