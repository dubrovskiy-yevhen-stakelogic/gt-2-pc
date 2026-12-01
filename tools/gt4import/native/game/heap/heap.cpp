#include "game/heap/heap.h"

namespace gt4::game::heap {

namespace {

constexpr uint32_t kMinShift = 0x008744ccu;

// 0x00572438: free-list bin of a block size (bit length of size - 1, less the global shift, clamped to 0..15).
uint32_t Bin(const GuestRam& g, uint32_t size) {
    const uint32_t x = size - 1;
    // plzcw: leading bits equal to the sign bit, minus one
    uint32_t n = 0;
    const uint32_t sign = x >> 31;
    for (int b = 30; b >= 0 && ((x >> b) & 1u) == sign; --b) ++n;
    const uint32_t bl = (n & 0x1fu) ^ 0x1fu;
    const uint32_t shift = g.U32(kMinShift);
    uint32_t v = bl - shift;
    if (bl < shift) v = 0;
    if (!(v < 16)) v = 15;
    return v;
}

uint32_t Size(const GuestRam& g, uint32_t b) { return g.U32(b + 4) - b; }

// 0x005723d8
void Unlink(const GuestRam& g, uint32_t heap, uint32_t b) {
    const uint32_t bin = Bin(g, Size(g, b));
    const uint32_t prev = g.U32(b + 8), next = g.U32(b + 12);
    if (prev) g.SetU32(prev + 12, next);
    else g.SetU32(heap + 12 + 4 * bin, next);
    if (next) g.SetU32(next + 8, prev);
}

// 0x005722a8: splits b at b + n, returns the new block.
uint32_t Split(const GuestRam& g, uint32_t heap, uint32_t b, uint32_t n) {
    const uint32_t nb = b + n;
    const uint32_t next = g.U32(b + 4);
    if (next < g.U32(heap + 4)) g.SetU32(next + 0, nb);
    g.SetU32(nb + 4, next);
    g.SetU32(b + 4, nb);
    g.SetU32(nb + 0, b);
    return nb;
}

// 0x005722d8: a absorbs its successor b.
void Merge(const GuestRam& g, uint32_t heap, uint32_t a, uint32_t b) {
    const uint32_t next = g.U32(b + 4);
    g.SetU32(a + 4, next);
    if (next < g.U32(heap + 4)) g.SetU32(next + 0, a);
}

// 0x005722f8: inserts b into its bin, sorted by size (signed compare), equal sizes by address.
void Insert(const GuestRam& g, uint32_t heap, uint32_t b) {
    const int32_t sz = static_cast<int32_t>(Size(g, b));
    const uint32_t head = heap + 12 + 4 * Bin(g, static_cast<uint32_t>(sz));
    uint32_t prev = 0;
    uint32_t cur = g.U32(head);
    while (cur) {
        const int32_t cs = static_cast<int32_t>(Size(g, cur));
        if (sz < cs) break;
        if (sz == cs && b < cur) break;
        prev = cur;
        cur = g.U32(cur + 12);
    }
    if (!prev) g.SetU32(head, b);
    else g.SetU32(prev + 12, b);
    g.SetU32(b + 8, prev);
    g.SetU32(b + 12, cur);
    if (cur) g.SetU32(cur + 8, b);
}

// 0x005721b8: moves the block start so that its payload is aligned; returns the (new) block.
uint32_t AlignFix(const GuestRam& g, uint32_t heap, uint32_t b, uint32_t align) {
    const uint32_t m = align - 1;
    const uint32_t payload = b + 16;
    const uint32_t aligned = (payload + m) & ~m;
    if (payload == aligned) return b;
    const uint32_t pad = aligned - payload;
    if (pad >= 32) {
        const uint32_t nb = Split(g, heap, b, pad);
        Insert(g, heap, b);
        return nb;
    }
    const uint32_t nb = aligned - 16;
    const uint32_t next = g.U32(b + 4), prev = g.U32(b + 0);
    g.SetU32(nb + 4, next);
    g.SetU32(nb + 0, prev);
    if (prev) g.SetU32(prev + 4, nb);
    else g.SetU32(heap + 8, nb);
    if (next < g.U32(heap + 4)) g.SetU32(next + 0, nb);
    return nb;
}

// Lock 0x005769f0 + unlock 0x00576a28 of the heap mutex (uncontended): the state they leave.
void LockUnlock(const GuestRam& g, uint32_t heap) {
    const uint32_t l = heap + 76;
    g.SetU32(l + 32, 0);
    g.SetU32(l + 24, 0xffffffffu);
    g.SetU32(l + 16, 0);
    g.SetU32(l + 20, 0);
    g.SetU32(l + 4, 0);
    g.SetU32(l + 0, 0);
    g.SetU32(l + 36, 0xffffffffu);
    g.SetU32(l + 28, 0xffffffffu);
}

} // namespace

void HeapInsertFree(const GuestRam& g, uint32_t heap, uint32_t b) { Insert(g, heap, b); }

bool HeapLockFree(const GuestRam& g, uint32_t heap) {
    const uint32_t l = heap + 76;
    return g.U32(l + 32) == 0 && g.U32(l + 16) == 0 && g.U32(l) == 0 && static_cast<int32_t>(g.U32(l + 36)) < 0;
}

uint32_t HeapAlloc(const GuestRam& g, uint32_t heap, uint32_t size, uint32_t align) {
    const uint32_t al = align < 16 ? 16u : align;
    const uint32_t m = al - 1;
    const uint32_t need = (((size ? size : 1u) + m) & ~m) + 16;
    uint32_t found = 0;
    for (uint32_t bin = Bin(g, need); bin < 16 && !found; ++bin)
        for (uint32_t b = g.U32(heap + 12 + 4 * bin); b; b = g.U32(b + 12)) {
            const uint32_t p = b + 16;
            if (!(Size(g, b) < ((p + m) & ~m) - p + need)) { found = b; break; }
        }
    if (found) {
        Unlink(g, heap, found);
        found = AlignFix(g, heap, found, al);
        if (!(Size(g, found) < need + 32)) Insert(g, heap, Split(g, heap, found, need));
        g.SetU32(found + 12, 0xffffffffu);
        g.SetU32(found + 8, 0xffffffffu);
    }
    LockUnlock(g, heap);
    return found ? found + 16 : 0;
}

void HeapFree(const GuestRam& g, uint32_t heap, uint32_t p) {
    if (!p) return;
    uint32_t b = p - 16;
    if ((b & 15u) || b < g.U32(heap + 0) || !(b < g.U32(heap + 4)) || g.U32(b + 8) != 0xffffffffu ||
        g.U32(b + 12) != 0xffffffffu)
        return;
    const uint32_t prev = g.U32(b + 0);
    if (!prev) {
        // 0x00572278: the first block restarts at the heap start (b itself is inserted below, as the original)
        const uint32_t next = g.U32(b + 4);
        const uint32_t start = g.U32(heap + 0);
        g.SetU32(heap + 8, start);
        g.SetU32(start + 0, 0);
        g.SetU32(start + 4, next);
        if (next < g.U32(heap + 4)) g.SetU32(next + 0, start);
    } else if (g.U32(prev + 8) != 0xffffffffu) {
        Unlink(g, heap, prev);
        Merge(g, heap, prev, b);
        b = prev;
    }
    const uint32_t next = g.U32(b + 4);
    if (next < g.U32(heap + 4) && g.U32(next + 8) != 0xffffffffu) {
        Unlink(g, heap, next);
        Merge(g, heap, b, next);
    }
    Insert(g, heap, b);
    LockUnlock(g, heap);
}

} // namespace gt4::game::heap
