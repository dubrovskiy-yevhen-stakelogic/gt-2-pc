#include "game/race/race_car_files.h"

#include <cstdio>
#include <cstring>

#include "game/heap/heap.h"
#include "game/race/race_carparams.h"

namespace gt4::game::setup {

namespace {

namespace hp = gt4::game::heap;

constexpr uint32_t kStorage = 0x006235a8u;
constexpr uint32_t kFreeCaller = 0x00575db8u;    // 0x00575da0 -> 0x00572930
constexpr uint32_t kAllocCaller = 0x00578d24u;   // 0x00578cf0 -> 0x00575e60 -> 0x005725a8 (loader thread)

void Free(const GuestRam& g, uint32_t p, HeapJournal* j) {   // 0x0044a2a8 -> 0x00575da0
    hp::HeapFree(g, hp::kMainHeap, p);
    if (j) j->push_back({false, hp::kMainHeap, 0, 0, p, kFreeCaller});
}

// tyre category byte of a SpecDB key (0x004462e0 byte 58 / 0x00446320 byte 56); -1 for key -1; false when absent
bool TyreCategory(const GuestSpecSource& db, uint64_t key, uint32_t byte, int64_t* out) {
    if (key == ~0ull) {
        *out = -1;
        return true;
    }
    uint8_t row[1024];
    if (!db.Exists(key)) return false;
    const uint32_t size = db.Fetch(key, row);
    if (size == 0 || size > sizeof row || byte >= size) return false;
    *out = row[byte];
    return true;
}

// 0x0044a048(ctx, table, idx) on the loaded car file at `buf`: {u64 count, count x {u64 key, u8 idx, pad}}
uint64_t TyreKey(const GuestRam& g, uint32_t buf, int64_t table, int64_t idx) {
    if (table == 31) return 0x0000001f00000000ull;
    const int64_t n = static_cast<int32_t>(g.U32(buf));
    uint64_t s2 = ~0ull;
    for (int64_t i = 0; i < n; ++i) {
        const uint32_t e = buf + 8 + 16 * static_cast<uint32_t>(i);
        s2 = g.U32(e) | (static_cast<uint64_t>(g.U32(e + 4)) << 32);
        const int64_t t = static_cast<int32_t>(g.U32(e + 4));
        const int64_t b = g.U8(e + 8);
        if (table == t && idx == b) return s2;
        s2 = ~0ull;
        if (static_cast<uint64_t>(table) < static_cast<uint64_t>(t)) return s2;
    }
    return s2;
}

std::string CarPath(const GuestRam& g, uint64_t key) {
    std::string base;
    for (uint32_t a = kStorage + 8; base.size() < 256; ++a) {
        const char c = static_cast<char>(g.U8(a));
        if (!c) break;
        base += c;
    }
    char hex[24];
    std::snprintf(hex, sizeof hex, "%016llX", static_cast<unsigned long long>(key));
    std::string p = base + "CARS/" + hex;
    const size_t colon = p.find(':');   // device prefix ("cdrom0:" style), not part of the volume path
    if (colon != std::string::npos) p = p.substr(colon + 1);
    while (!p.empty() && (p[0] == '/' || p[0] == '\\')) p.erase(0, 1);
    return p;
}

bool Run(const GuestRam& g, uint32_t cond, const VolReader& read, HeapJournal* j, std::string* why) {
    const auto no = [&](const char* w) { if (why) *why = w; return false; };
    if (!hp::HeapLockFree(g, hp::kMainHeap)) return no("heap locked");
    if (!RaceCarParamsAccepts(g)) return no("SpecDB cache locked");
    const GuestSpecSource db(g, kStorage);
    const int32_t cars = static_cast<int32_t>(g.U32(cond + 0xf8a0u));
    for (int32_t i = 0; i < cars; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        const uint32_t info = g.U32(g.U32(g.U32(g.U32(cond) + 96) + 8) + 4 * ui) + 32;
        const uint64_t key = g.U32(info) | (static_cast<uint64_t>(g.U32(info + 4)) << 32);
        if (static_cast<int64_t>(key) >> 32 == 38) return no("car key table 38");   // no file loaded: the original reads a null buffer
        // 0x00449e10: close the previous file (none), load the new one
        Free(g, 0, j);
        std::vector<uint8_t> file;
        uint32_t size = 0;   // file object +0x8c = TOC record size field (0x004b2a80 -> 0x004b1f90 -> 0x004b0b48)
        if (!read(CarPath(g, key), &file, &size) || file.size() < 8) {
            if (why) *why = "car file missing: " + CarPath(g, key);
            return false;
        }
        if (file.size() != size) return no("car file contents differ from the TOC size");
        const uint32_t buf = hp::HeapAlloc(g, hp::kMainHeap, size, 128);   // 0x004ad048 -> 0x004ac430(size, 1)
        if (j) j->push_back({true, hp::kMainHeap, size, 128, buf, kAllocCaller});
        if (buf == 0) return no("allocation failed");   // the original's loader retries forever
        std::memcpy(g.At(buf), file.data(), size);
        int64_t front, rear;
        const uint64_t fk = g.U32(info + 96) | (static_cast<uint64_t>(g.U32(info + 100)) << 32);
        const uint64_t rk = g.U32(info + 104) | (static_cast<uint64_t>(g.U32(info + 108)) << 32);
        if (!TyreCategory(db, fk, 58, &front)) return no("front tyre row missing");
        if (!TyreCategory(db, rk, 56, &rear)) return no("rear tyre row missing");
        g.SetU8(cond + 0xfb20u + 2 * ui, static_cast<uint8_t>(front));
        g.SetU8(cond + 0xfb21u + 2 * ui, static_cast<uint8_t>(rear));
        const struct { int64_t cat; uint32_t bytes, keys; int64_t table; } sides[2] = {
            {front, 0xf928u, 0xf940u, 25}, {rear, 0xf92au, 0xf968u, 26}};
        for (const auto& s : sides) {
            const uint32_t lo = g.U8(static_cast<uint32_t>(0x00620860 + s.cat));
            const uint32_t hi = g.U8(static_cast<uint32_t>(0x00620870 + s.cat));
            g.SetU8(cond + s.bytes + 4 * ui, static_cast<uint8_t>(lo));
            g.SetU8(cond + s.bytes + 1 + 4 * ui, static_cast<uint8_t>(hi));
            uint32_t dst = cond + s.keys + 80 * ui;
            for (int32_t k = static_cast<int32_t>(lo); !(static_cast<int32_t>(hi) < k); ++k, dst += 8) {
                const uint64_t v = TyreKey(g, buf, s.table, k);
                g.SetU32(dst, static_cast<uint32_t>(v));
                g.SetU32(dst + 4, static_cast<uint32_t>(v >> 32));
            }
        }
        Free(g, buf, j);   // 0x0044a2a8
    }
    Free(g, 0, j);   // 0x00449d78(ctx, 2) -> 0x0044a2a8
    return true;
}

} // namespace

bool CarFilesAccepts(const GuestRam& g, uint32_t cond, const VolReader& read, std::string* why) {
    std::vector<uint8_t> ram(g.ram, g.ram + 0x02000000u), spr(g.spr, g.spr + 0x4000u);
    GuestRam copy;
    copy.ram = ram.data();
    copy.spr = spr.data();
    return Run(copy, cond, read, nullptr, why);
}

bool CarFiles(const GuestRam& g, uint32_t cond, const VolReader& read, HeapJournal* journal) {
    return Run(g, cond, read, journal, nullptr);
}

uint64_t CarFileTyreKey(const GuestRam& g, uint32_t buf, int64_t table, int64_t idx) { return TyreKey(g, buf, table, idx); }

std::string CarFilePath(const GuestRam& g, uint64_t key) { return CarPath(g, key); }

} // namespace gt4::game::setup
