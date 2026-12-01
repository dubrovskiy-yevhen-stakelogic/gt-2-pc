#pragma once
// Native port of the in-memory SpecDB table access of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2)
// on guest memory, including the row cache, so that callers that run in the race setup leave the same memory:
//   0x00443ed0(storage, key, out) / 0x00443f00(storage, id, table, out): table pointer storage +308 + 4 table;
//   0x00449298(table, id, out) = binary search 0x00449190 + row fetch 0x004492d8 (cache 0x0044ab20 / 0x0044a908
//   with victim choice 0x0044a9c0, compressed rows 0x004493f8 = Huffman stage 0x00449440 / 0x00449510 /
//   0x00449558 + row patch 0x00449600).
// Table object: +0 header {+4 u16 flags (bit 0 = compressed), +8 row count, +12 row size, +16 {id, offset} rows},
// +12 Huffman header (+4 long-code count), +16 short-code table (2 bytes per 8-bit code), +20 long-code table
// (8 bytes: u8 length, u8 value, u32 code), +28 template rows, +32 data base, +36 row cache {+0 row size,
// +4 entries, +8 stride, +12 base, +16 lock; entry: +0 id, +4 use count (-1 = free), +8 row index, +16 data}.
// The cache lock must be free (SpecLockFree); the callers check it before writing anything.
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::specdb_guest {

using gt4::game::physics::GuestRam;

bool SpecLockFree(const GuestRam& g, uint32_t table);
// 0x00449190: row index of id, -1 when absent.
int32_t SpecFind(const GuestRam& g, uint32_t table, uint32_t id);
// 0x00449210: index of the first row with that id, -1 when absent. 0x00449770: number of consecutive rows with that
// id, -1 when absent. Both read the header only (no cache).
int32_t SpecFirstIndex(const GuestRam& g, uint32_t table, uint32_t id);
int32_t SpecCount(const GuestRam& g, uint32_t table, uint32_t id);
// 0x004492d8: copies row `row` into out; returns the row size (0 when row >= count).
uint32_t SpecRowByIndex(const GuestRam& g, uint32_t table, int32_t row, uint32_t out);
// The same into a host buffer (the original's callers keep the row in their stack frame).
uint32_t SpecRowByIndexHost(const GuestRam& g, uint32_t table, int32_t row, uint8_t* out);
uint32_t SpecLookupHost(const GuestRam& g, uint32_t storage, uint32_t id, int32_t table, uint8_t* out);
// 0x00449298
uint32_t SpecRowById(const GuestRam& g, uint32_t table, uint32_t id, uint32_t out);
// 0x00443f00 / 0x00443ed0 (key = table << 32 | id)
uint32_t SpecLookup(const GuestRam& g, uint32_t storage, uint32_t id, int32_t table, uint32_t out);
uint32_t SpecLookupKey(const GuestRam& g, uint32_t storage, uint64_t key, uint32_t out);
// Table pointer of a storage (0 when the table is not loaded).
inline uint32_t SpecTable(const GuestRam& g, uint32_t storage, int32_t table) {
    return g.U32(storage + 308 + 4 * static_cast<uint32_t>(table));
}

} // namespace gt4::game::specdb_guest
