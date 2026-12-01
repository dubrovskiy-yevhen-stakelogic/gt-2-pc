#include "game/specdb_guest/specdb_guest.h"

namespace gt4::game::specdb_guest {

namespace {

// Output of a row: a guest address or a host buffer.
struct Sink {
    const GuestRam* g;
    uint32_t guest;
    uint8_t* host;
    void Put(uint32_t k, uint8_t v) const { if (host) host[k] = v; else g->SetU8(guest + k, v); }
    uint8_t Get(uint32_t k) const { return host ? host[k] : g->U8(guest + k); }
};

// Uncontended lock 0x00576788 + unlock 0x005767c0 of a recursive mutex (state they leave).
bool LockFree(const GuestRam& g, uint32_t l) { return g.U32(l + 32) == 0 && g.U32(l + 16) == 0 && g.U32(l) == 0; }
void LockUnlock(const GuestRam& g, uint32_t l) {
    g.SetU32(l + 32, 0);
    g.SetU32(l + 24, 0xffffffffu);
    g.SetU32(l + 16, 0);
    g.SetU32(l + 20, 0);
    g.SetU32(l + 4, 0);
    g.SetU32(l + 0, 0);
}

// cache entry field (0x0044a830 +0, 0x0044a860 +4, 0x0044a898 +8, 0x0044a8d0 +16); 0 when out of range
uint32_t Entry(const GuestRam& g, uint32_t c, int32_t i, uint32_t field) {
    if (!(i < static_cast<int32_t>(g.U32(c + 4))) || i < 0) return 0;
    return g.U32(c + 12) + g.U32(c + 8) * static_cast<uint32_t>(i) + field;
}


// 0x00449558: long Huffman codes (9..32 bits).
uint32_t LongCode(const GuestRam& g, uint32_t table, uint32_t code, uint8_t* dst) {
    const uint32_t codes = g.U32(table + 20), hdr = g.U32(table + 12);
    for (uint32_t len = 9; len < 33; ++len) {
        const uint32_t mask = (1u << (len & 31)) - 1;
        const uint64_t key = (static_cast<uint64_t>(len) << 32) | (code & mask);
        int32_t lo = -1, hi = static_cast<int32_t>(g.U32(hdr + 4));
        do {
            const int32_t mid = (lo + hi) >> 1;
            const uint32_t e = codes + static_cast<uint32_t>(mid) * 8;
            const uint64_t v = (static_cast<uint64_t>(g.U8(e)) << 32) + g.U32(e + 4);
            if (v == key) {
                *dst = g.U8(e + 1);
                return len;
            }
            if (v < key) lo = mid;
            else hi = mid;
        } while (lo + 1 != hi);
    }
    return 0;
}

// 0x00449510
uint32_t Code(const GuestRam& g, uint32_t table, uint32_t code, uint8_t* dst) {
    const uint32_t t = g.U32(table + 16) + (code & 0xffu) * 2;
    if (g.U8(t + 1) != 0) {
        *dst = g.U8(t);
        return g.U8(t + 1);
    }
    return LongCode(g, table, code, dst) & 0xffu;
}

// 0x00449600: row from the Huffman output (mode 0 template, 1 raw, 2 template + patch, 3 nothing).
void Patch(const GuestRam& g, uint32_t table, const uint8_t* src, const Sink& out) {
    const uint32_t b = src[0];
    ++src;
    const uint32_t mode = b >> 6, idx = b & 0x3fu;
    const int32_t size = static_cast<int32_t>(g.U32(g.U32(table) + 12));
    const uint32_t tmpl = g.U32(table + 28) + static_cast<uint32_t>(size) * idx;
    if (mode == 1) {
        for (int32_t k = 0; k < size; ++k) out.Put(static_cast<uint32_t>(k), src[k]);
    } else if (mode == 0) {
        for (int32_t k = 0; k < size; ++k) out.Put(static_cast<uint32_t>(k), g.U8(tmpl + static_cast<uint32_t>(k)));
    } else if (mode == 2) {
        for (int32_t k = 0; k < size; ++k) out.Put(static_cast<uint32_t>(k), g.U8(tmpl + static_cast<uint32_t>(k)));
        const uint8_t* val = src + (size < 0 ? (size + 7) >> 3 : size >> 3) + ((size & 7) ? 1 : 0);
        for (int32_t i = 0; i < size; ++i) {
            const int32_t byte = (i < 0 ? i + 7 : i) >> 3;
            if ((src[byte] >> (i - byte * 8)) & 1u) out.Put(static_cast<uint32_t>(i), *val++);
        }
    }
}

// 0x004493f8(table, src, out)
void Decompress(const GuestRam& g, uint32_t table, uint32_t src, const Sink& out) {
    uint8_t buf[512] = {};
    const uint32_t n = g.U8(src);
    const uint32_t bits = src + 1;
    int32_t pos = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const int32_t q = (pos < 0 ? pos + 7 : pos) >> 3;
        const uint32_t a = bits + static_cast<uint32_t>(q);
        const uint32_t w = g.U8(a) + (g.U8(a + 3) << 24) + ((g.U8(a + 2) << 16) + (g.U8(a + 1) << 8));
        pos += static_cast<int32_t>(Code(g, table, w >> ((pos - q * 8) & 31), &buf[i]));
    }
    Patch(g, table, buf, out);
}

} // namespace

bool SpecLockFree(const GuestRam& g, uint32_t table) {
    return LockFree(g, table + 36 + 16) && static_cast<int32_t>(g.U32(table + 36 + 4)) > 0;
}

int32_t SpecFind(const GuestRam& g, uint32_t table, uint32_t id) {
    const uint32_t hdr = g.U32(table);
    int32_t hi = static_cast<int32_t>(g.U32(hdr + 8));
    if (hi <= 0) return -1;
    int32_t lo = -1;
    for (;;) {
        const int32_t mid = (lo + hi) >> 1;
        uint32_t v = 0xffffffffu;
        if (mid >= 0 && mid < static_cast<int32_t>(g.U32(hdr + 8))) v = g.U32(hdr + 16 + 8 * static_cast<uint32_t>(mid));
        if (v == id) return mid;
        if (v < id) lo = mid;
        else hi = mid;
        if (lo + 1 == hi) return -1;
    }
}

namespace {
uint32_t RowId(const GuestRam& g, uint32_t hdr, int32_t i) {   // -1 outside the table
    if (i < 0 || !(i < static_cast<int32_t>(g.U32(hdr + 8)))) return 0xffffffffu;
    return g.U32(hdr + 16 + 8 * static_cast<uint32_t>(i));
}
} // namespace

int32_t SpecFirstIndex(const GuestRam& g, uint32_t table, uint32_t id) {
    int32_t a1 = SpecFind(g, table, id);
    if (a1 == -1) return -1;
    for (;;) {
        const int32_t v1 = a1 - 1;
        if (id != RowId(g, g.U32(table), v1)) return a1;
        if (a1 == 0) return 0;
        a1 = v1;
    }
}

int32_t SpecCount(const GuestRam& g, uint32_t table, uint32_t id) {
    int32_t a1 = SpecFirstIndex(g, table, id);
    if (a1 == -1) return -1;
    int32_t n = 1, a0 = a1 + 1;
    for (;;) {
        if (id != RowId(g, g.U32(table), a0)) return n;
        if (!(a1 < static_cast<int32_t>(g.U32(g.U32(table) + 8)))) return n;
        a1 = a0;
        ++n;
        a0 = a1 + 1;
    }
}

namespace {

uint32_t RowByIndex(const GuestRam& g, uint32_t table, int32_t row, const Sink& out) {
    const uint32_t hdr = g.U32(table);
    const uint32_t count = g.U32(hdr + 8);
    if (!(static_cast<uint32_t>(row) < count)) return 0;
    const uint32_t size = g.U32(hdr + 12);
    uint32_t id = 0xffffffffu;
    if (row >= 0 && row < static_cast<int32_t>(count)) id = g.U32(hdr + 16 + 8 * static_cast<uint32_t>(row));
    const uint32_t c = table + 36;
    // 0x0044ab20: cache lookup
    int32_t hit = -1;
    for (int32_t i = 0; i < static_cast<int32_t>(g.U32(c + 4)); ++i) {
        if (g.U32(Entry(g, c, i, 4)) == 0xffffffffu) continue;
        if (g.U32(Entry(g, c, i, 0)) != id) continue;
        if (g.U32(Entry(g, c, i, 8)) != static_cast<uint32_t>(row)) continue;
        hit = i;
        break;
    }
    if (hit != -1) {
        for (uint32_t k = 0; k < g.U32(c + 0); ++k) out.Put(k, g.U8(Entry(g, c, hit, 16) + k));
        const uint32_t u = Entry(g, c, hit, 4);
        if (!(static_cast<int32_t>(g.U32(u)) > 0x7ffffffe)) g.SetU32(u, g.U32(u) + 1);
        LockUnlock(g, c + 16);
        return size;
    }
    LockUnlock(g, c + 16);
    const uint32_t src = g.U32(table + 32) + g.U32(hdr + 8 * static_cast<uint32_t>(row) + 20);
    if (g.U16(hdr + 4) & 1u) Decompress(g, table, src, out);
    else for (uint32_t k = 0; k < size; ++k) out.Put(k, g.U8(src + k));
    // 0x0044a908: insert (victim 0x0044a9c0 = least used, a free entry first)
    int32_t victim = -1;
    int32_t least = 0x7fffffff;
    for (int32_t i = 0; i < static_cast<int32_t>(g.U32(c + 4)); ++i) {
        const int32_t u = static_cast<int32_t>(g.U32(Entry(g, c, i, 4)));
        if (u < least) {
            least = u;
            victim = i;
        }
        if (least == -1) break;
    }
    g.SetU32(Entry(g, c, victim, 0), id);
    g.SetU32(Entry(g, c, victim, 8), static_cast<uint32_t>(row));
    g.SetU32(Entry(g, c, victim, 4), 1);
    for (uint32_t k = 0; k < g.U32(c + 0); ++k) g.SetU8(Entry(g, c, victim, 16) + k, out.Get(k));
    LockUnlock(g, c + 16);
    return size;
}

} // namespace

uint32_t SpecRowByIndex(const GuestRam& g, uint32_t table, int32_t row, uint32_t out) {
    return RowByIndex(g, table, row, Sink{&g, out, nullptr});
}
uint32_t SpecRowByIndexHost(const GuestRam& g, uint32_t table, int32_t row, uint8_t* out) {
    return RowByIndex(g, table, row, Sink{&g, 0, out});
}
uint32_t SpecLookupHost(const GuestRam& g, uint32_t storage, uint32_t id, int32_t table, uint8_t* out) {
    const uint32_t t = SpecTable(g, storage, table);
    return t ? SpecRowByIndexHost(g, t, SpecFind(g, t, id), out) : 0;
}

uint32_t SpecRowById(const GuestRam& g, uint32_t table, uint32_t id, uint32_t out) {
    return SpecRowByIndex(g, table, SpecFind(g, table, id), out);
}

uint32_t SpecLookup(const GuestRam& g, uint32_t storage, uint32_t id, int32_t table, uint32_t out) {
    const uint32_t t = SpecTable(g, storage, table);
    return t ? SpecRowById(g, t, id, out) : 0;
}

uint32_t SpecLookupKey(const GuestRam& g, uint32_t storage, uint64_t key, uint32_t out) {
    return SpecLookup(g, storage, static_cast<uint32_t>(key), static_cast<int32_t>(static_cast<int64_t>(key) >> 32), out);
}

} // namespace gt4::game::specdb_guest
