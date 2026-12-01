// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/construct.h"
#include "game/strobe/input.h"
#include <algorithm>
namespace gt4::game::strobe {
namespace {
void Identity(const GuestRam &ram, uint32_t at) {
    for (uint32_t k = 0; k < 36; k += 4)
        ram.W32(at + k, 0);
    ram.W32(at + 8, 0x3f800000);
    ram.W32(at + 12, 0x3f800000);
    ram.W32(at + 24, 0x80808080);
}
void EmptyString(const GuestRam &ram, uint32_t at, StorageExternals &ext) {
    if (ram.U32(0x659e2c))
        ram.W32(at, StringClone(ram, 0x659e20, ext));
    else {
        ram.W32(0x659e28, ram.U32(0x659e28) + 1);
        ram.W32(at, 0x659e30);
    }
}
void ReferenceRelease(const GuestRam &ram, uint32_t reference, uint32_t sp, PropertyExternals &ext) {
    if (ram.U32(reference + 4) == ram.U32(reference + 8)) {
        if (const uint32_t object = ram.U32(reference)) {
            const uint32_t slot = ram.U32(object + 0x5c) + 8;
            ext.InvokeAt(sp, ram.U32(slot + 4),
                         {object + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot))), 3});
        }
    } else {
        ram.W32(ram.U32(reference + 8) + 4, ram.U32(reference + 4));
        ram.W32(ram.U32(reference + 4) + 8, ram.U32(reference + 8));
    }
}
} // namespace
void RuntimeDestroy(const GuestRam &ram, uint32_t runtime, uint32_t frame, PropertyExternals &ext) {
    ValueRelease(ram, runtime + 0x18c, ext);
    const uint32_t begin = ram.U32(runtime + 0x180), bytes = ram.U32(runtime + 0x188) - begin;
    ram.W32(frame, begin);
    if (bytes) {
        if (bytes > 128)
            ext.Call(0x575da0, {begin});
        else {
            const uint32_t head = 0x659e2c + 4 * ((bytes + 7) >> 3);
            ram.W32(begin, ram.U32(head));
            ram.W32(head, begin);
        }
    }
    StringRelease(ram, runtime + 0x17c, ext);
    ValueRelease(ram, runtime + 0x174, ext);
    StringRelease(ram, runtime + 0x168, ext);
    ReferenceRelease(ram, runtime, frame, ext);
    ext.Call(0x5c1628, {runtime});
}
void PlacementDestroy(const GuestRam &ram, uint32_t object, uint32_t flags, uint32_t sp, uint32_t function,
                      PropertyExternals &ext) {
    if (function == 0x6065c0) {
        ram.W32(object + 0x5c, 0x6889c0);
        StringRelease(ram, object + 0x60, ext);
    } else if (function == 0x608e38) {
        ram.W32(object + 0x5c, 0x688a80);
        const uint32_t head = ram.U32(object + 0xa8);
        uint32_t node = ram.U32(head);
        while (node != head) {
            const uint32_t next = ram.U32(node);
            ReferenceRelease(ram, node + 8, sp - 48 - 32, ext);
            ext.Call(0x575da0, {node});
            node = next;
        }
        ram.W32(head, head);
        ram.W32(head + 4, head);
        ext.Call(0x575da0, {head});
        if (ram.U32(object + 0x94)) {
            ObjectTreeRelease(ram, object + 0x8c, ram.U32(ram.U32(object + 0x90) + 4), ext);
            const uint32_t tree = ram.U32(object + 0x90);
            ram.W32(tree + 8, tree);
            ram.W32(tree + 4, 0);
            ram.W32(tree + 12, tree);
            ram.W32(object + 0x94, 0);
        }
        ext.Call(0x575da0, {ram.U32(object + 0x90)});
    } else if (function == 0x609e40) {
        ram.W32(object + 0x5c, 0x688ae0);
        ReferenceRelease(ram, object + 0x80, sp - 32, ext);
        ReferenceRelease(ram, object + 0x74, sp - 32, ext);
    }
    ram.W32(object + 0x5c, 0x688a20);
    StringRelease(ram, object + 0x54, ext);
    if (flags & 1u)
        ext.Call(0x5c1628, {object});
}
void RuntimeReset(const GuestRam &ram, uint32_t runtime, uint32_t initialFrame, uint32_t sp, PropertyExternals &ext) {
    const uint32_t frame = sp - 80, name = runtime + 0x168;
    ram.W32(runtime + 0x1c, 0);
    ram.W32(runtime + 0x20, 0);
    ram.W32(runtime + 0x2c, 0);
    ram.W32(runtime + 0x16c, 0);
    ram.W32(runtime + 0x184, ram.U32(runtime + 0x180));
    auto writable = [&]() {
        uint32_t data = ram.U32(name);
        if (ram.U32(data - 8) > 1) {
            StringReserve(ram, name, ram.U32(data - 16), true, ext);
            data = ram.U32(name);
        }
        ram.W32(data - 4, 1);
    };
    writable();
    writable();
    const uint32_t begin = ram.U32(name);
    writable();
    const uint32_t length = ram.U32(ram.U32(name) - 16);
    writable();
    const uint32_t data = ram.U32(name);
    StringReplace(ram, name, begin - data, data + length - begin, 0, 0, ext);
    writable();
    ValueRelease(ram, runtime + 0x174, ext);
    ValueRelease(ram, runtime + 0x18c, ext);
    if (ram.U8(runtime + 0x40 + 0x1d) & 1u)
        InputKey(ram, runtime + 0x40, 1, false);
    ReferenceRelease(ram, runtime, frame, ext);
    ram.W32(runtime, 0);
    ram.W32(runtime + 4, runtime);
    ram.W32(runtime + 8, runtime);
    const uint32_t object = ext.Allocate(16, 0xac), asset = ram.U32(runtime + 12);
    SpriteConstruct(ram, object, asset, ram.U32(asset + 0x30), runtime, initialFrame, 0, true, frame, ext);
    ReferenceRelease(ram, runtime, frame, ext);
    ram.W32(runtime, object);
    ram.W32(runtime + 4, runtime);
    ram.W32(runtime + 8, runtime);
    ext.InvokeAt(frame, 0x4756c0, {runtime});
}
void RuntimeConstruct(const GuestRam &ram, uint32_t runtime, uint32_t asset, uint32_t initialFrame, uint32_t stack,
                      uint32_t sp, PropertyExternals &ext) {
    ram.W32(runtime, 0);
    ram.W32(runtime + 4, runtime);
    ram.W32(runtime + 8, runtime);
    ram.W32(runtime + 12, asset);
    ram.W32(runtime + 0x10, 0);
    ram.W32(runtime + 0x14, 1);
    ram.W32(runtime + 0x18, 1);
    for (uint32_t k : {0x24u, 0x28u, 0x30u, 0x34u, 0x38u, 0x3cu})
        ram.W32(runtime + k, 0);
    const uint32_t input = runtime + 0x40;
    ram.W32(input, 0xffffffffu);
    ram.W32(input + 4, 0);
    ram.W32(input + 8, 1);
    for (uint32_t k = 12; k <= 24; k += 4)
        ram.W32(input + k, 0);
    for (uint32_t k = 0; k < 128; ++k)
        ram.W8(input + 0x1c + k, 0);
    ram.W32(input + 0x11c, 0);
    ram.W32(input + 0x120, 0);
    ram.W32(runtime + 0x164, stack);
    EmptyString(ram, runtime + 0x168, ext);
    ram.W32(runtime + 0x174, 1);
    ram.W32(runtime + 0x16c, 0);
    EmptyString(ram, runtime + 0x17c, ext);
    for (uint32_t k : {0x180u, 0x184u, 0x188u, 0x194u, 0x198u})
        ram.W32(runtime + k, 0);
    ram.W32(runtime + 0x18c, 1);
    RuntimeReset(ram, runtime, initialFrame, sp - 80, ext);
}
void ButtonInitialize(const GuestRam &ram, uint32_t button, uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    const uint32_t asset = ram.U32(button),
                   definition = ram.U32(asset + 0xa0) +
                                20 * static_cast<uint32_t>(static_cast<int32_t>(ram.S16(ram.U32(button + 4) + 6)));
    const int32_t hit = ram.S16(definition + 6), visual = ram.S16(definition + 2 * ram.U32(button + 0x60));
    const uint32_t frame = sp - 64, hitref = button + 0x80, visualref = button + 0x74;
    auto create = [&](int32_t index) {
        const uint32_t object = ext.Allocate(16, 0xac);
        SpriteConstruct(ram, object, asset, ram.U32(asset + 0x30) + 36 * static_cast<uint32_t>(index), runtime, 0,
                        ram.U32(button + 0x58), true, frame, ext);
        return object;
    };
    auto assign = [&](uint32_t reference, uint32_t object) {
        ReferenceRelease(ram, reference, frame, ext);
        ram.W32(reference, object);
        ram.W32(reference + 4, reference);
        ram.W32(reference + 8, reference);
    };
    if (!ram.U32(hitref) && hit >= 0)
        assign(hitref, create(hit));
    if (hit != visual) {
        if (visual >= 0)
            assign(visualref, create(visual));
        return;
    }
    ReferenceRelease(ram, visualref, frame, ext);
    ram.W32(visualref, ram.U32(hitref));
    ram.W32(visualref + 4, hitref);
    ram.W32(visualref + 8, ram.U32(hitref + 8));
    ram.W32(hitref + 8, visualref);
}
void ButtonConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placement, uint32_t runtime,
                     uint32_t frame, uint32_t parent, uint32_t sp, PropertyExternals &ext) {
    PlacementConstruct(ram, output, asset, placement, frame, parent, sp - 32, ext);
    ram.W32(output + 0x5c, 0x688ae0);
    for (uint32_t k = 0x60; k <= 0x70; k += 4)
        ram.W32(output + k, 0);
    for (uint32_t k : {0x74u, 0x80u}) {
        ram.W32(output + k, 0);
        ram.W32(output + k + 4, output + k);
        ram.W32(output + k + 8, output + k);
    }
    ram.W32(output + 0x8c, 0);
    ram.W32(output + 0x98, 0);
    ButtonInitialize(ram, output, runtime, sp, ext);
}
void PlacementConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placement, uint32_t frame,
                        uint32_t parent, uint32_t sp, PropertyExternals &ext) {
    ram.W32(output, asset);
    ram.W32(output + 4, placement);
    ram.W32(output + 0x5c, 0x688a20);
    ram.W32(sp - 48, frame);
    EmptyString(ram, output + 0x54, ext);
    ram.W32(output + 0x58, parent);
    if (!placement) {
        ram.W32(output + 0x50, 0);
        Identity(ram, output + 8);
        Identity(ram, output + 0x2c);
        return;
    }
    if (ram.U32(placement + 0x24)) {
        const uint32_t text = ram.U32(placement + 0x20);
        uint32_t length = 0;
        while (ram.U8(text + length))
            ++length;
        StringReplace(ram, output + 0x54, 0, 0xffffffffu, text, length, ext);
    }
    ram.W32(output + 0x50, ram.U16(placement + 8));
    const uint32_t index = frame - static_cast<uint32_t>(static_cast<int32_t>(ram.S16(placement + 2)));
    ram.W32(sp - 48, index);
    if (const uint32_t count = ram.U32(placement + 0x1c)) {
        ram.W32(sp - 44, count - 1);
        const int32_t selected = std::min(static_cast<int32_t>(index), static_cast<int32_t>(count - 1));
        const uint32_t source = ram.U32(placement + 0x18) + 36 * static_cast<uint32_t>(selected);
        for (uint32_t k = 0; k < 36; ++k)
            ram.W8(output + 0x2c + k, ram.U8(source + k));
    } else
        Identity(ram, output + 0x2c);
}
void ScopeConstruct(const GuestRam &ram, uint32_t scope, uint32_t sprite, uint32_t sp, PropertyExternals &ext) {
    const uint32_t value = sp - 64, name = sp - 48;
    ram.W32(scope + 20, sprite);
    ram.W32(value, 10);
    ram.W32(value + 4, sprite);
    StringInitText(ram, name, 0x6adf30, false, ext);
    const uint32_t slot = ObjectSlot(ram, scope, name, false, sp - 64, ext);
    ValueAssign(ram, slot, value, ext);
    StringRelease(ram, name, ext);
    ValueRelease(ram, value, ext);
}
void SpriteInitialize(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp, PropertyExternals &ext) {
    ScopeConstruct(ram, sprite + 0x8c, sprite, sp - 32, ext);
    ram.W32(sprite + 0x6c, 0);
    ram.W32(sprite + 0x74, 1);
    ram.W32(sprite + 0x70, 0);
    ram.W32(sprite + 0x78, 0);
    ext.InvokeAt(sp - 32, 0x480100, {sprite, runtime});
    ext.InvokeAt(sp - 32, 0x47fec0, {sprite, runtime});
}
void SpriteConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placementOrDefinition,
                     uint32_t runtime, uint32_t frame, uint32_t parent, bool root, uint32_t sp,
                     PropertyExternals &ext) {
    PlacementConstruct(ram, output, asset, root ? 0 : placementOrDefinition, root ? 0 : frame, parent, sp - 96, ext);
    ram.W32(output + 0x5c, 0x688a80);
    ram.W32(output + 0x60, root ? placementOrDefinition
                                : ram.U32(asset + 0x30) + 36 * static_cast<uint32_t>(static_cast<int32_t>(
                                                                   ram.S16(placementOrDefinition + 6))));
    ram.W32(output + 0x64, root ? frame : 0);
    ram.W32(output + 0x68, 0xffffffffu);
    ram.W8(sp - 80, 0);
    ram.W32(output + 0x90, 0);
    const uint32_t tree = ext.Allocate(16, 28);
    ram.W32(output + 0x94, 0);
    ram.W32(output + 0x90, tree);
    ram.W8(output + 0x98, 0);
    ram.W32(tree, 0);
    ram.W32(tree + 4, 0);
    ram.W32(tree + 8, tree);
    ram.W32(tree + 12, tree);
    ram.W32(output + 0x9c, 0);
    const uint32_t children = ext.Allocate(16, 20);
    ram.W32(output + 0xa8, children);
    ram.W32(children, children);
    ram.W32(children + 4, children);
    SpriteInitialize(ram, output, runtime, sp - 96, ext);
}
void EditTextConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placement, uint32_t frame,
                       uint32_t parent, uint32_t sp, PropertyExternals &ext) {
    PlacementConstruct(ram, output, asset, placement, frame, parent, sp - 64, ext);
    ram.W32(output + 0x5c, 0x6889c0);
    const uint32_t definition =
        ram.U32(asset + 0x60) + 52 * static_cast<uint32_t>(static_cast<int32_t>(ram.S16(placement + 6)));
    StringInitText(ram, output + 0x60, ram.U32(definition + 0x30) ? ram.U32(definition + 0x2c) : 0x6ad800, false, ext);
    ram.W32(output + 0x64, 0);
    if (!ram.U32(ram.U32(output + 0x54) - 16) && ram.U32(definition + 0x28)) {
        StringInitText(ram, sp - 64, ram.U32(definition + 0x24), false, ext);
        StringRelease(ram, output + 0x54, ext);
        const uint32_t data = ram.U32(sp - 64);
        if (ram.U32(data - 4))
            ram.W32(output + 0x54, StringClone(ram, data - 16, ext));
        else {
            ram.W32(data - 8, ram.U32(data - 8) + 1);
            ram.W32(output + 0x54, data);
        }
        StringRelease(ram, sp - 64, ext);
        ram.W32(output + 0x64, 1);
    }
}
uint32_t PlacementCreate(const GuestRam &ram, uint32_t asset, uint32_t placement, uint32_t runtime, uint32_t frame,
                         uint32_t parent, uint32_t sp, PropertyExternals &ext) {
    const int32_t type = ram.S16(placement);
    const uint32_t bytes = type == 2 ? 0xac : (type == 5 ? 0x68 : (type == 6 ? 0x9c : 0x60));
    const uint32_t object = ext.Allocate(16, bytes);
    if (type == 2)
        SpriteConstruct(ram, object, asset, placement, runtime, frame, parent, false, sp - 64, ext);
    else if (type == 5)
        EditTextConstruct(ram, object, asset, placement, frame, parent, sp - 64, ext);
    else if (type == 6)
        ButtonConstruct(ram, object, asset, placement, runtime, frame, parent, sp - 64, ext);
    else
        PlacementConstruct(ram, object, asset, placement, frame, parent, sp - 64, ext);
    return object;
}
} // namespace gt4::game::strobe
