// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/asset.h"
namespace gt4::game::strobe {
namespace {
uint32_t FindText(const GuestRam &ram, uint32_t name, uint32_t rows, uint32_t count, uint32_t stride) {
    while (count) {
        const uint32_t half = count / 2, pivot = rows + half * stride, text = ram.U32(pivot);
        uint32_t offset = 0;
        while (ram.U8(name + offset) && ram.U8(name + offset) == ram.U8(text + offset))
            ++offset;
        const int comparison = static_cast<int>(ram.U8(name + offset)) - static_cast<int>(ram.U8(text + offset));
        if (!comparison)
            return pivot;
        if (comparison < 0)
            count = half;
        else {
            rows = pivot + stride;
            count -= half + 1;
        }
    }
    return 0;
}
} // namespace
uint32_t AssetGroupLookupV1(const GuestRam &ram, uint32_t group, uint32_t name) {
    const uint32_t pair = FindText(ram, name, group + 16, ram.U32(group + 12), 8);
    return pair ? ram.U32(pair + 4) : 0;
}
void AssetGroupRelocate(const GuestRam &ram, uint32_t group, uint32_t address, bool version2) {
    if (ram.U32(group) != (version2 ? 0x32627067u : 0x31627067u))
        return;
    const uint32_t delta = address - ram.U32(group + 4);
    ram.W32(group + 4, delta);
    if (!delta)
        return;
    for (int32_t i = 0; i < ram.S32(group + 12); ++i) {
        const uint32_t row = group + 16 + static_cast<uint32_t>(i) * (version2 ? 16 : 8);
        if (ram.U32(row))
            ram.W32(row, ram.U32(row) + delta);
        if (ram.U32(row + 4))
            ram.W32(row + 4, ram.U32(row + 4) + delta);
    }
}
uint32_t AssetGroupLookupV2(const GuestRam &ram, uint32_t group, uint32_t name, uint32_t sizeOut) {
    const uint32_t pair = FindText(ram, name, group + 16, ram.U32(group + 12), 16);
    if (!pair)
        return 0;
    if (sizeOut)
        ram.W32(sizeOut, ram.U32(pair + 8));
    return ram.U32(pair + 4);
}
uint32_t AssetGroupLookup(const GuestRam &ram, uint32_t owner, uint32_t name, uint32_t sizeOut) {
    if (ram.U32(owner))
        return AssetGroupLookupV1(ram, ram.U32(owner), name);
    if (ram.U32(owner + 4))
        return AssetGroupLookupV2(ram, ram.U32(owner + 4), name, sizeOut);
    return 0;
}
bool AssetGroupCompressed(const GuestRam &ram, uint32_t data) {
    return ram.U32(data) == 0xfff7eec5;
}
uint32_t AssetGroupLoad(const GuestRam &ram, uint32_t owner, uint32_t name, uint32_t allocatedFlag, uint32_t sizeOut,
                        uint32_t sp, AssetGroupExternals &ext) {
    const uint32_t data = AssetGroupLookup(ram, owner, name, sizeOut);
    if (!data)
        return 0;
    if (!AssetGroupCompressed(ram, data)) {
        ram.W32(allocatedFlag, 0);
        return data;
    }
    const uint32_t bytes = 0u - ram.U32(data + 4), destination = ext.AllocateAsset(bytes), context = sp - 0x3080;
    ext.InflateAsset(context, destination, data, 1);
    ext.DestroyInflator(context, 2);
    ram.W32(allocatedFlag, 1);
    if (sizeOut)
        ram.W32(sizeOut, bytes);
    return destination;
}
void AssetGroupFree(const GuestRam &ram, uint32_t owner, AssetGroupFileExternals &ext) {
    for (uint32_t offset : {0u, 4u}) {
        const uint32_t data = ram.U32(owner + offset);
        if (data) {
            ram.W32(owner + offset, 0);
            ext.FreeAsset(data);
        }
    }
}
namespace {
void SetGroup(const GuestRam &ram, uint32_t owner, uint32_t data) {
    if (ram.U32(data) == 0x31627067) {
        AssetGroupRelocate(ram, data, data, false);
        ram.W32(owner + 4, 0);
        ram.W32(owner, data);
    }
    if (ram.U32(data) == 0x32627067) {
        AssetGroupRelocate(ram, data, data, true);
        ram.W32(owner, 0);
        ram.W32(owner + 4, data);
    }
}
} // namespace
void AssetGroupAttach(const GuestRam &ram, uint32_t owner, uint32_t data, AssetGroupFileExternals &ext) {
    AssetGroupFree(ram, owner, ext);
    if (data)
        SetGroup(ram, owner, data);
}
void AssetGroupRead(const GuestRam &ram, uint32_t owner, uint32_t path, uint32_t sp, AssetGroupFileExternals &ext) {
    AssetGroupFree(ram, owner, ext);
    const uint32_t result = sp - 64;
    ext.ReadAssetFile(result, path, 1);
    if (!ram.U32(result))
        SetGroup(ram, owner, ram.U32(result + 16));
}
void AssetGroupVisitTable(const GuestRam &ram, uint32_t group, bool version2, AssetGroupVisitor *visitor) {
    if (!visitor)
        return;
    const int32_t count = ram.S32(group + 12);
    for (int32_t i = 0; i < count; ++i)
        visitor->VisitAsset(ram.U32(group + 20 + static_cast<uint32_t>(i) * (version2 ? 16 : 8)));
}
void AssetGroupVisit(const GuestRam &ram, uint32_t owner, AssetGroupVisitor *visitor) {
    if (!visitor)
        return;
    if (ram.U32(owner))
        AssetGroupVisitTable(ram, ram.U32(owner), false, visitor);
    if (ram.U32(owner + 4))
        AssetGroupVisitTable(ram, ram.U32(owner + 4), true, visitor);
}
void TextTableRelocate(const GuestRam &ram, uint32_t table, uint32_t address) {
    if (ram.U32(table) != 0x33305452)
        return;
    const uint32_t delta = address - ram.U32(table + 4);
    // The original stores the delta, not the destination address. Preserve this
    // observable distinction when a caller relocates an already relocated table.
    ram.W32(table + 4, delta);
    if (!delta)
        return;
    auto adjust = [&](uint32_t field) {
        if (ram.U32(field))
            ram.W32(field, ram.U32(field) + delta);
    };
    for (int32_t page = 0; page < ram.S32(table + 12); ++page) {
        const uint32_t row = table + 16 + 16 * static_cast<uint32_t>(page);
        adjust(row);
        adjust(row + 8);
        for (int32_t key = 0; key < ram.S32(row + 4); ++key) {
            const uint32_t pair = ram.U32(row + 8) + 8 * static_cast<uint32_t>(key);
            adjust(pair);
            adjust(pair + 4);
        }
    }
}
uint32_t TextTablePage(const GuestRam &ram, uint32_t owner, uint32_t name) {
    const uint32_t table = ram.U32(owner);
    return table ? FindText(ram, name, table + 16, ram.U32(table + 12), 16) : 0;
}
uint32_t TextTableLookup(const GuestRam &ram, uint32_t page, uint32_t name) {
    if (!name || !ram.U8(name))
        return 0;
    const uint32_t pair = FindText(ram, name, ram.U32(page + 8), ram.U32(page + 4), 8);
    return pair ? ram.U32(pair + 4) : 0;
}
void EditTextLocalize(const GuestRam &ram, uint32_t definition, uint32_t callback, uint32_t sp,
                      PropertyExternals &ext) {
    if (!ram.U32(definition + 0x30) || (ram.U8(definition + 0x1a) & 0x80u))
        return;
    uint32_t text = ram.U32(definition + 0x2c);
    if (const uint32_t function = ram.U32(callback))
        text = ext.InvokeAt(sp - 32 - 16, function, {ram.U32(callback + 4), text});
    if (text) {
        uint32_t length = 0;
        while (ram.U8(text + length))
            ++length;
        ram.W32(definition + 0x2c, text);
        ram.W32(definition + 0x30, length + 1);
    }
    ram.W8(definition + 0x1a, static_cast<uint8_t>(ram.U8(definition + 0x1a) | 0x80u));
}
void AssetLocalize(const GuestRam &ram, uint32_t asset, uint32_t callback, uint32_t sp, PropertyExternals &ext) {
    for (int32_t k = 0; k < ram.S32(asset + 0x64); ++k)
        EditTextLocalize(ram, ram.U32(asset + 0x60) + 52 * static_cast<uint32_t>(k), callback, sp - 48, ext);
}
} // namespace gt4::game::strobe
