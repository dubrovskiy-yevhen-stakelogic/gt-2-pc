#include "game/strobe/storage.h"
#include <algorithm>

namespace gt4::game::strobe {
namespace {
void CopyBytes(const GuestRam &ram, uint32_t output, uint32_t source, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i)
        ram.W8(output + i, ram.U8(source + i));
}
void MoveBytes(const GuestRam &ram, uint32_t output, uint32_t source, uint32_t count) {
    if (source < output && output < source + count) {
        for (uint32_t i = count; i; --i)
            ram.W8(output + i - 1, ram.U8(source + i - 1));
    } else
        CopyBytes(ram, output, source, count);
}
uint32_t AllocateString(const GuestRam &ram, uint32_t length, StorageExternals &ext) {
    uint32_t capacity = 16;
    while (capacity < length + 1)
        capacity *= 2;
    const uint32_t allocation = ext.Allocate(16, capacity + 16);
    ram.W32(allocation + 4, capacity);
    ram.W32(allocation + 8, 1);
    ram.W32(allocation + 12, 0);
    return allocation;
}
} // namespace
void StringReserve(const GuestRam &ram, uint32_t string, uint32_t length, bool preserve, StorageExternals &ext) {
    uint32_t data = ram.U32(string);
    ram.W32(data - 4, 0);
    const uint32_t required = length + 1, capacity = ram.U32(data - 12);
    if (ram.U32(data - 8) < 2 && capacity >= required && capacity <= 2 * std::max(16u, required))
        return;
    uint32_t newCapacity = 16;
    while (newCapacity < required)
        newCapacity *= 2;
    const uint32_t allocation = ext.Allocate(16, newCapacity + 16);
    ram.W32(allocation + 4, newCapacity);
    ram.W32(allocation + 8, 1);
    ram.W32(allocation + 12, 0);
    data = ram.U32(string);
    if (preserve) {
        const uint32_t oldLength = ram.U32(data - 16);
        for (uint32_t i = 0; i < oldLength; ++i)
            ram.W8(allocation + 16 + i, ram.U8(data + i));
        ram.W32(allocation, ram.U32(ram.U32(string) - 16));
    } else
        ram.W32(allocation, 0);
    data = ram.U32(string);
    const uint32_t owners = ram.U32(data - 8) - 1;
    ram.W32(data - 8, owners);
    if (!owners)
        ext.Call(0x575da0, {data - 16});
    ram.W32(string, allocation + 16);
}
void StringNormalize(const GuestRam &ram, uint32_t string, StorageExternals &ext) {
    auto writable = [&]() {
        uint32_t data = ram.U32(string);
        if (ram.U32(data - 8) > 1) {
            StringReserve(ram, string, ram.U32(data - 16), true, ext);
            data = ram.U32(string);
        }
        ram.W32(data - 4, 1);
    };
    writable();
    writable();
    uint32_t cursor = ram.U32(string);
    for (;;) {
        writable();
        const uint32_t length = ram.U32(ram.U32(string) - 16);
        writable();
        if (cursor == ram.U32(string) + length)
            break;
        const uint8_t ch = ram.U8(cursor);
        if ((ch & 0xe0u) == 0x60u)
            ram.W8(cursor, static_cast<uint8_t>(ch - 0x20));
        ++cursor;
    }
}
void ObjectTreeRelease(const GuestRam &ram, uint32_t tree, uint32_t node, Externals &ext) {
    while (node) {
        ObjectTreeRelease(ram, tree, ram.U32(node + 12), ext);
        const uint32_t left = ram.U32(node + 8);
        ValueRelease(ram, node + 20, ext);
        const uint32_t text = ram.U32(node + 16), owners = ram.U32(text - 8) - 1;
        ram.W32(text - 8, owners);
        if (!owners)
            ext.Call(0x575da0, {text - 16});
        ext.Call(0x575da0, {node});
        node = left;
    }
}
uint32_t StringClone(const GuestRam &ram, uint32_t header, StorageExternals &ext) {
    const uint32_t allocation = AllocateString(ram, ram.U32(header), ext);
    CopyBytes(ram, allocation + 16, header + 16, ram.U32(header));
    ram.W32(allocation, ram.U32(header));
    return allocation + 16;
}
uint32_t StringReplace(const GuestRam &ram, uint32_t string, uint32_t offset, uint32_t removed, uint32_t source,
                       uint32_t count, StorageExternals &ext) {
    uint32_t data = ram.U32(string);
    ram.W32(data - 4, 0);
    const uint32_t oldLength = ram.U32(data - 16);
    removed = std::min(removed, oldLength - offset);
    const uint32_t newLength = oldLength - removed + count, required = newLength + 1, capacity = ram.U32(data - 12);
    if (ram.U32(data - 8) >= 2 || capacity < required || capacity > 2 * std::max(16u, required)) {
        const uint32_t next = AllocateString(ram, newLength, ext) + 16;
        CopyBytes(ram, next, ram.U32(string), offset);
        CopyBytes(ram, next + offset + count, ram.U32(string) + offset + removed, oldLength - offset - removed);
        CopyBytes(ram, next + offset, source, count);
        data = ram.U32(string);
        const uint32_t owners = ram.U32(data - 8) - 1;
        ram.W32(data - 8, owners);
        if (!owners)
            ext.Call(0x575da0, {data - 16});
        ram.W32(string, next);
        data = next;
    } else {
        MoveBytes(ram, data + offset + count, data + offset + removed, oldLength - offset - removed);
        data = ram.U32(string);
        CopyBytes(ram, data + offset, source, count);
        data = ram.U32(string);
    }
    ram.W32(data - 16, newLength);
    return string;
}
int32_t StringCompare(const GuestRam &ram, uint32_t left, uint32_t right, uint32_t offset, uint32_t count) {
    const uint32_t a = ram.U32(left), b = ram.U32(right), na = ram.U32(a - 16) - offset, nb = ram.U32(b - 16);
    const uint32_t n = std::min({na, nb, count});
    for (uint32_t i = 0; i < n; ++i) {
        const int32_t d = static_cast<int32_t>(ram.U8(a + offset + i)) - ram.U8(b + i);
        if (d)
            return d;
    }
    return n == count ? 0 : static_cast<int32_t>(na - nb);
}
uint32_t ObjectLowerBound(const GuestRam &ram, uint32_t tree, uint32_t name) {
    uint32_t result = ram.U32(tree + 4), node = ram.U32(result + 4);
    while (node) {
        if (StringCompare(ram, node + 16, name, 0, 0xffffffffu) < 0)
            node = ram.U32(node + 12);
        else {
            result = node;
            node = ram.U32(node + 8);
        }
    }
    return result;
}
uint32_t ObjectFindNode(const GuestRam &ram, uint32_t tree, uint32_t name) {
    const uint32_t node = ObjectLowerBound(ram, tree, name), sentinel = ram.U32(tree + 4);
    return node != sentinel && StringCompare(ram, name, node + 16, 0, 0xffffffffu) >= 0 ? node : sentinel;
}
uint32_t ObjectFindOwn(const GuestRam &ram, uint32_t tree, uint32_t name) {
    const uint32_t node = ObjectFindNode(ram, tree, name);
    return node == ram.U32(tree + 4) ? 0 : node + 20;
}
uint32_t ObjectFind(const GuestRam &ram, uint32_t tree, uint32_t name) {
    do {
        const uint32_t value = ObjectFindOwn(ram, tree, name);
        if (value)
            return value;
        tree = ram.U32(tree + 16);
    } while (tree);
    return 0;
}
namespace {
void Rotate(const GuestRam &ram, uint32_t root, uint32_t node, bool left) {
    const uint32_t near = left ? 8u : 12u, far = left ? 12u : 8u, child = ram.U32(node + far),
                   middle = ram.U32(child + near);
    ram.W32(node + far, middle);
    if (middle)
        ram.W32(middle + 4, node);
    const uint32_t parent = ram.U32(node + 4);
    ram.W32(child + 4, parent);
    if (node == ram.U32(root))
        ram.W32(root, child);
    else
        ram.W32(parent + (node == ram.U32(parent + 8) ? 8u : 12u), child);
    ram.W32(child + near, node);
    ram.W32(node + 4, child);
}
uint32_t Previous(const GuestRam &ram, uint32_t node) {
    uint32_t parent = ram.U32(node + 4);
    if (ram.U32(node) == 0 && ram.U32(parent + 4) == node)
        return ram.U32(node + 12);
    uint32_t result = ram.U32(node + 8);
    if (result) {
        while (ram.U32(result + 12))
            result = ram.U32(result + 12);
        return result;
    }
    while (node == ram.U32(parent + 8)) {
        node = parent;
        parent = ram.U32(parent + 4);
    }
    return parent;
}
} // namespace
uint32_t ObjectInsertAt(const GuestRam &ram, uint32_t tree, uint32_t leftHint, uint32_t parent, uint32_t pair,
                        StorageExternals &ext) {
    const uint32_t head = ram.U32(tree + 4);
    const bool left = parent == head || leftHint || StringCompare(ram, pair, parent + 16, 0, 0xffffffffu) < 0;
    const uint32_t node = ext.Allocate(16, 28);
    uint32_t text = ram.U32(pair);
    if (ram.U32(text - 4) == 0)
        ram.W32(text - 8, ram.U32(text - 8) + 1);
    else
        text = StringClone(ram, text - 16, ext);
    ram.W32(node + 16, text);
    ValueCopy(ram, node + 20, pair + 4);
    ram.W32(parent + (left ? 8u : 12u), node);
    if (left) {
        if (parent == head) {
            ram.W32(head + 4, node);
            ram.W32(head + 12, node);
        } else if (parent == ram.U32(head + 8))
            ram.W32(head + 8, node);
    } else if (parent == ram.U32(head + 12))
        ram.W32(head + 12, node);
    ram.W32(node + 4, parent);
    ram.W32(node + 8, 0);
    ram.W32(node + 12, 0);
    ram.W32(node, 0);
    const uint32_t root = head + 4;
    uint32_t current = node;
    while (current != ram.U32(root) && ram.U32(ram.U32(current + 4)) == 0) {
        uint32_t p = ram.U32(current + 4), grand = ram.U32(p + 4);
        const bool pLeft = p == ram.U32(grand + 8);
        const uint32_t uncle = ram.U32(grand + (pLeft ? 12u : 8u));
        if (uncle && ram.U32(uncle) == 0) {
            ram.W32(p, 1);
            ram.W32(uncle, 1);
            ram.W32(grand, 0);
            current = grand;
        } else {
            if (current == ram.U32(p + (pLeft ? 12u : 8u))) {
                current = p;
                Rotate(ram, root, current, pLeft);
            }
            p = ram.U32(current + 4);
            grand = ram.U32(p + 4);
            ram.W32(p, 1);
            ram.W32(grand, 0);
            Rotate(ram, root, grand, !pLeft);
        }
    }
    ram.W32(ram.U32(root), 1);
    ram.W32(tree + 8, ram.U32(tree + 8) + 1);
    return node;
}
uint32_t ObjectInsert(const GuestRam &ram, uint32_t tree, uint32_t pair, bool *inserted, StorageExternals &ext) {
    const uint32_t head = ram.U32(tree + 4);
    uint32_t parent = head, node = ram.U32(head + 4);
    bool left = true;
    while (node) {
        left = StringCompare(ram, pair, node + 16, 0, 0xffffffffu) < 0;
        parent = node;
        node = ram.U32(node + (left ? 8u : 12u));
    }
    uint32_t previous = parent;
    if (left) {
        if (parent == ram.U32(head + 8)) {
            *inserted = true;
            return ObjectInsertAt(ram, tree, 0, parent, pair, ext);
        }
        previous = Previous(ram, parent);
    }
    if (StringCompare(ram, previous + 16, pair, 0, 0xffffffffu) >= 0) {
        *inserted = false;
        return previous;
    }
    *inserted = true;
    return ObjectInsertAt(ram, tree, 0, parent, pair, ext);
}
uint32_t ObjectInsertHint(const GuestRam &ram, uint32_t tree, uint32_t hint, uint32_t pair, StorageExternals &ext) {
    const uint32_t head = ram.U32(tree + 4);
    if (hint == ram.U32(head + 8)) {
        if (ram.U32(tree + 8) && StringCompare(ram, pair, hint + 16, 0, 0xffffffffu) < 0)
            return ObjectInsertAt(ram, tree, hint, hint, pair, ext);
    } else if (hint == head) {
        const uint32_t last = ram.U32(head + 12);
        if (StringCompare(ram, last + 16, pair, 0, 0xffffffffu) < 0)
            return ObjectInsertAt(ram, tree, 0, last, pair, ext);
    } else {
        const uint32_t previous = Previous(ram, hint);
        if (StringCompare(ram, previous + 16, pair, 0, 0xffffffffu) < 0 &&
            StringCompare(ram, pair, hint + 16, 0, 0xffffffffu) < 0) {
            if (!ram.U32(previous + 12))
                return ObjectInsertAt(ram, tree, 0, previous, pair, ext);
            return ObjectInsertAt(ram, tree, hint, hint, pair, ext);
        }
    }
    bool inserted = false;
    return ObjectInsert(ram, tree, pair, &inserted, ext);
}
uint32_t ObjectSlot(const GuestRam &ram, uint32_t tree, uint32_t name, bool followPrototype, uint32_t sp,
                    StorageExternals &ext) {
    if (followPrototype) {
        const uint32_t existing = ObjectFind(ram, tree, name);
        if (existing)
            return existing;
    }
    uint32_t node = ObjectLowerBound(ram, tree, name);
    if (node != ram.U32(tree + 4) && StringCompare(ram, name, node + 16, 0, 0xffffffffu) >= 0)
        return node + 20;
    const uint32_t pair = sp - 96, temporary = sp - 80;
    uint32_t text = ram.U32(name);
    ram.W32(pair, text);
    ram.W32(temporary, 1);
    if (!ram.U32(text - 4))
        ram.W32(text - 8, ram.U32(text - 8) + 1);
    else {
        text = StringClone(ram, text - 16, ext);
        ram.W32(pair, text);
    }
    ValueCopy(ram, pair + 4, temporary);
    node = ObjectInsertHint(ram, tree, node, pair, ext);
    ValueRelease(ram, pair + 4, ext);
    text = ram.U32(pair);
    const uint32_t owners = ram.U32(text - 8) - 1;
    ram.W32(text - 8, owners);
    if (!owners)
        ext.Call(0x575da0, {text - 16});
    ValueRelease(ram, temporary, ext);
    return node + 20;
}
uint32_t OwnedStringCopy(const GuestRam &ram, uint32_t text, StorageExternals &ext) {
    uint32_t length = 0;
    while (ram.U8(text + length))
        ++length;
    const uint32_t owned = ext.Allocate(16, length + 4);
    ram.W16(owned, 0);
    CopyBytes(ram, owned + 2, text, length + 1);
    return owned;
}
void ValueSetOwnedString(const GuestRam &ram, uint32_t value, uint32_t text, StorageExternals &ext) {
    ValueRelease(ram, value, ext);
    ram.W32(value, 3);
    ram.W32(value + 4, OwnedStringCopy(ram, text, ext));
}
void ValueCreateObject(const GuestRam &ram, uint32_t value, StorageExternals &ext) {
    ValueRelease(ram, value, ext);
    ram.W32(value, 7);
    const uint32_t object = ext.Allocate(16, 32);
    ram.W32(object, 0);
    ram.W32(object + 8, 0);
    const uint32_t head = ext.Allocate(16, 28);
    ram.W32(object + 12, 0);
    ram.W32(object + 8, head);
    ram.W8(object + 16, 0);
    ram.W32(head, 0);
    ram.W32(head + 4, 0);
    ram.W32(head + 8, head);
    ram.W32(head + 12, head);
    ram.W32(object + 20, 0);
    ram.W32(object + 24, 1);
    ram.W32(value + 4, object);
}
uint32_t CallablePrototype(const GuestRam &ram, uint32_t callable, StorageExternals &ext) {
    const uint32_t value = callable + 20;
    if (ram.U32(value) != 7)
        ValueCreateObject(ram, value, ext);
    return value;
}
void ValueCreateFunction(const GuestRam &ram, uint32_t value, uint32_t body, uint16_t size, uint16_t count,
                         uint32_t names, uint32_t locals, uint32_t pool, StorageExternals &ext) {
    ValueRelease(ram, value, ext);
    ram.W32(value, 13);
    const uint32_t callable = ext.Allocate(16, 32);
    ram.W32(callable, 0);
    ram.W32(callable + 4, body);
    ram.W16(callable + 8, size);
    ram.W16(callable + 10, count);
    ram.W32(callable + 12, names);
    ram.W32(callable + 16, locals);
    ram.W32(callable + 20, 1);
    ram.W32(callable + 28, ram.U32(pool + 16));
    ram.W32(value + 4, callable);
}
void StringInitText(const GuestRam &ram, uint32_t string, uint32_t text, bool normalize, StorageExternals &ext) {
    uint32_t length = 0;
    while (ram.U8(text + length))
        ++length;
    StringInitRange(ram, string, text, length, normalize, ext);
}
void StringInitRange(const GuestRam &ram, uint32_t string, uint32_t text, uint32_t length, bool normalize,
                     StorageExternals &ext) {
    uint32_t initial = 0x659e30;
    if (ram.U32(0x659e2c))
        initial = StringClone(ram, 0x659e20, ext);
    else
        ram.W32(0x659e28, ram.U32(0x659e28) + 1);
    ram.W32(string, initial);
    StringReplace(ram, string, 0, 0xffffffffu, text, length, ext);
    if (normalize)
        StringNormalize(ram, string, ext);
}
void StringRelease(const GuestRam &ram, uint32_t string, StorageExternals &ext) {
    const uint32_t data = ram.U32(string), owners = ram.U32(data - 8) - 1;
    ram.W32(data - 8, owners);
    if (!owners)
        ext.Call(0x575da0, {data - 16});
}
} // namespace gt4::game::strobe
