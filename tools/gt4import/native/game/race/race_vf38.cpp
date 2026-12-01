#include "game/race/race_vf38.h"

#include <cstring>
#include "game/race/car_names.h"
#include <vector>
#include <stdexcept>

#include "ee/fpu.h"
#include "game/heap/heap.h"
#include "game/physics/dynamics_step.h"
#include "game/race/car_afterfire.h"
#include "game/race/car_model.h"
#include "game/race/race_carparams.h"
#include "game/race/race_vf27.h"
#include "game/race/race_vf28.h"
#include "game/race/session_dispatch.h"
#include "game/race/replay_transition.h"
#include "game/race/replay_helpers.h"
#include "game/race/replay_bindings.h"
#include "game/specdb_guest/specdb_guest.h"

namespace gt4::game::setup {

namespace {

namespace hp = gt4::game::heap;
namespace sg = gt4::game::specdb_guest;
using gt4::game::physics::CondVirtualIs;

constexpr uint32_t kStorage = 0x006235a8u;
constexpr uint32_t kFreeCaller = 0x00575db8u;    // 0x00575da0 -> 0x00572930
constexpr uint32_t kAllocCaller = 0x00578d24u;   // 0x00578cf0 -> 0x00575e60 -> 0x005725a8 (loader thread)
constexpr uint32_t kNewCaller = 0x005c14c0u;    // operator new 0x005c1498 -> 0x00575dc8 -> 0x005725a8 (ra)
constexpr uint32_t kPatAlign = 128u;            // loader buffer of a .pat file (0x00578cf0, as the course .ad)
constexpr uint32_t kOne = 0x3f800000u;

uint64_t U64(const GuestRam& g, uint32_t a) { return g.U32(a) | (static_cast<uint64_t>(g.U32(a + 4)) << 32); }
uint32_t Car(uint32_t cond, uint32_t i) { return cond + i * 0x10a0u + 0x6698u; }   // 0x0034c190

// Virtual call target of an object whose vtable pointer is at obj + vtOff: true when slot `off` is (target, adj 0).
bool VirtualIs(const GuestRam& g, uint32_t obj, uint32_t vtOff, uint32_t off, uint32_t target) {
    const uint32_t vt = g.U32(obj + vtOff);
    return g.U32(vt + off + 4) == target && g.S16(vt + off) == 0;
}

void Memset(const GuestRam& g, uint32_t a, uint8_t v, uint32_t n) { std::memset(g.At(a), v, n); }   // 0x005a48d8

constexpr uint32_t kVtRaceFreeRun = 0x00680140u;   // RaceFreeRun (time trial), ctor 0x003b9a18

bool IsFreeRun(const GuestRam& g, uint32_t race) { return g.U32(race + 100) == kVtRaceFreeRun; }
bool IsLicense(const GuestRam& g, uint32_t race) { return g.U32(race + 100) == 0x006807a8u; }

// RaceArcade::vf72 0x003d5ec0(race, n): race +0x123cc for n == 0x100, else RaceBase::vf72 0x00389628 = 0x00622b60.
// RaceFreeRun::vf72 0x003ea970: n == 0x100 -> 0x003ea8c8 (+0xe48c, or +0xe84c while race +0xf054 / organisation
// +0xe0), n == 1 -> 0x003ea908 (+0xe66c / +0xea2c), else RaceBase::vf72.
uint32_t RaceVf72(const GuestRam& g, uint32_t race, uint32_t n) {
    if (IsFreeRun(g, race) || IsLicense(g, race)) {
        const bool alt = g.U32(race + 0xf054) != 0 || g.U32(g.U32(race + 0x6c) + 0xe0) != 0;
        if (n == 0x100u) return race + (alt ? 0xe84cu : 0xe48cu);
        if (n == 1u) return race + (alt ? 0xea2cu : 0xe66cu);
        return 0x00622b60u;
    }
    return n == 0x100u ? race + 0x123ccu : 0x00622b60u;
}

// 0x00426bf8(input, mode): +0x1c4 = mode, +0xd4 = +0x1c8 = (mode >= 2).
void InputMode(const GuestRam& g, uint32_t input, uint32_t mode) {
    const uint32_t on = mode < 2 ? 0u : 1u;
    g.SetU32(input + 0x1c4, mode);
    g.SetU32(input + 0xd4, on);
    g.SetU32(input + 0x1c8, on);
}

// 0x00395420(course, i): word 0 of entry i of the sector table (0x00396800(pack) = runway, pack +0xdc): layout
// course +0xb0 < 0 -> 0x003e6bf0 (runway +0x38 count, +0x58 table), else 0x003e6db8 on the layout record runway
// +0x9c + 0x20 * layout (+8 count, +0x14 table); 0 past the count. False when the runway is outside RAM.
bool CourseSectorWord(const GuestRam& g, uint32_t course, uint32_t i, uint32_t* out) {
    const uint32_t runway = g.U32(g.U32(course + 4) + 0xdc);
    if (runway == 0 || runway >= 0x02000000u - 0xa0u) return false;
    const int32_t layout = static_cast<int32_t>(g.U32(course + 0xb0));
    uint32_t count, table;
    if (layout < 0) {
        count = g.U16(runway + 0x38);
        table = g.U32(runway + 0x58);
    } else {
        const uint32_t rec = g.U32(runway + 0x9c) + 0x20u * static_cast<uint32_t>(layout);
        if (rec >= 0x02000000u - 0x20u) return false;
        count = g.U16(rec + 8);
        table = g.U32(rec + 0x14);
    }
    if (i >= count) { *out = 0; return true; }
    if (table >= 0x02000000u - 8u * count) return false;
    *out = g.U32(table + 8 * i);
    return true;
}

uint32_t ListInfo(const GuestRam& g, uint32_t i1, uint32_t k) { return g.U32(g.U32(g.U32(i1 + 0x60) + 8) + 4 * k); }

void Free(const GuestRam& g, uint32_t p, HeapJournal* j) {   // 0x00575da0
    hp::HeapFree(g, hp::kMainHeap, p);
    j->push_back({false, hp::kMainHeap, 0, 0, p, kFreeCaller});
}

std::string CString(const GuestRam& g, uint32_t a) {
    std::string s;
    for (; s.size() < 256; ++a) {
        const char c = static_cast<char>(g.U8(a));
        if (!c) break;
        s += c;
    }
    return s;
}

// 0x00449cd8(p, idx): string idx of the string table at word p; false when idx is out of range (the original then
// returns an undefined register).
bool StringAt(const GuestRam& g, uint32_t p, uint32_t idx, uint32_t* out) {
    const uint32_t base = g.U32(p), n = g.U32(base + 4), t = base + 0x10;
    if (idx >= n) return false;
    *out = t + n * 4 + g.U32(t + idx * 4) + 2;
    return true;
}

// 0x00447550(row): byte 16 of the table-34 row with the id at row +0xa0 (0x00443f00), -1 when absent.
int32_t SpecTable34Byte16(const GuestRam& g, uint32_t row) {
    std::vector<uint8_t> buf(0x10000);
    if (sg::SpecLookupHost(g, kStorage, g.U32(row + 0xa0), 0x22, buf.data()) == 0) return -1;
    return buf[16];
}

// 0x004462e0 (byte 58 of the row of key p +0x60) / 0x00446320 (byte 56, key p +0x68) with p = info +0x20: one
// 0x00443ed0 fetch unless the key is -1. False when the row is absent (the original reads its stack residue).
bool TyreCategory(const GuestRam& g, uint32_t p, bool front, int32_t* out) {
    const uint64_t key = U64(g, p + (front ? 0x60u : 0x68u));
    if (key == ~0ull) {
        *out = -1;
        return true;
    }
    const GuestSpecSource db(g, kStorage);
    if (!db.Exists(key)) return false;
    std::vector<uint8_t> row(0x10000);
    const uint32_t size = db.Fetch(key, row.data());
    const uint32_t byte = front ? 58u : 56u;
    if (size <= byte) return false;
    *out = row[byte];
    return true;
}

} // namespace

void SpecVariantSearch(const GuestRam& g, uint32_t p) { SpecVariantRow(g, p, nullptr); }

bool SpecVariantRow(const GuestRam& g, uint32_t p, uint32_t* word8) {
    int32_t b = static_cast<int8_t>(g.U8(p + 0x18));
    if (b == -1) {
        g.SetU8(p + 0x18, 0);
        b = 0;
    }
    const GuestSpecSource db(g, kStorage);
    const int32_t count = db.Count(U64(g, p + 0x10));
    if (!(b < count)) return false;
    const uint32_t table = g.U32(0x00623784u);
    const int32_t first = sg::SpecFirstIndex(g, table, g.U32(p + 0x10));
    if (first == -1) return false;
    std::vector<uint8_t> row(0x10000);
    for (int32_t k = 0; k < count; ++k) {
        sg::SpecRowByIndexHost(g, table, first + k, row.data());
        uint32_t w1;
        std::memcpy(&w1, row.data() + 4, 4);
        if (static_cast<int32_t>(w1) == b + 1) {
            if (word8) std::memcpy(word8, row.data() + 8, 4);
            return true;
        }
    }
    return false;
}

void RaceSettingsRecord(const GuestRam& g, uint32_t d, uint32_t s) {
    Memset(g, d, 0, 0x80);
    static constexpr uint8_t kCopy[][2] = {   // {source byte, destination byte} in the original's order
        {67, 1},  {68, 2},  {75, 4},  {76, 5},  {77, 6},  {78, 7},  {79, 8},  {80, 9},  {81, 10}, {82, 11},
        {95, 12}, {96, 13}, {97, 14}, {98, 15}, {91, 16}, {92, 17}, {93, 18}, {94, 19}, {87, 20}, {88, 21},
        {89, 22}, {90, 23}, {83, 24}, {84, 25}, {85, 26}, {86, 27}, {99, 32}, {100, 34}, {101, 36}, {102, 37},
        {103, 38}, {104, 40}, {105, 41}, {106, 42}, {107, 44}, {108, 45}, {109, 46}, {110, 47}, {111, 48},
        {112, 51}, {113, 52}, {114, 49}, {115, 50}};
    for (const auto& c : kCopy) g.SetU8(d + c[1], g.U8(s + c[0]));
    g.SetU8(d + 3, 0);
    g.SetU16(d + 56, g.U16(s + 24));
    if (g.U8(s + 107) != 0 && g.U8(s + 114) == 0) g.SetU8(d + 49, 4);
    g.SetU8(d + 73, g.U8(s + 138));
    g.SetU8(d + 72, g.U8(s + 139));
    g.SetU8(d + 75, 50);
    g.SetU8(d + 74, g.U8(s + 136));
    g.SetU8(d + 0, g.U8(s + 133));
    g.SetU8(d + 68, g.U8(s + 135));
    g.SetU8(d + 70, g.U8(s + 117));
    g.SetU8(d + 64, static_cast<uint8_t>(g.U8(s + 62) - 1));
    g.SetU8(d + 78, g.U8(s + 66));
    g.SetU16(d + 84, static_cast<uint16_t>(g.U32(s + 20)));
    for (uint32_t k = 1; k < 6; ++k) {
        g.SetU8(d + 79 + (k - 1), g.U8(s + 128 + (k - 1)));                // 0x00447778
        g.SetU16(d + 86 + 2 * (k - 1), g.U16(s + 0x2e + 2 * (k - 1)));   // 0x004477d0
    }
    static constexpr uint8_t kPick[6] = {145, 140, 141, 142, 143, 144};    // 0x00447828 jump table 0x006a6f60
    for (uint32_t k = 0; k < 6; ++k) g.SetU16(d + 96 + 2 * k, g.U8(s + kPick[k]));
    g.SetU8(d + 65, g.U8(s + 134));
    g.SetU8(d + 76, 80);
    const int8_t c = static_cast<int8_t>(g.U8(s + 137));
    g.SetU8(d + 33, static_cast<uint8_t>(c < -1 ? -1 : c));
}

void RaceInfoReset(const GuestRam& g, uint32_t i1) {
    LapClockReset(g, i1 + 0x88);
    const uint32_t ev = i1 + 0xf4;   // 0x003b7470
    g.SetU32(ev + 0x824, 0);
    Memset(g, ev + 0x808, 0, 0x1c);
    const uint32_t rs = g.U32(i1 + 0x70);
    g.SetU32(i1 + 0xb4, g.U8(rs + 0x40));
    g.SetU32(i1 + 0xb0, 1);
    g.SetU32(i1 + 0xb8, g.U8(rs + 0x41));
    g.SetU32(i1 + 200, 0);   // 0x003c00b8
    g.SetU32(i1 + 204, 0);
    const uint32_t n = g.U32(i1 + 196);
    if (n != 0) g.SetU32(i1 + 200, gt4::ee::FpuCvtSW(n * 60u + 180u));
    g.SetU32(i1 + 192, gt4::ee::FpuLt(0, g.U32(i1 + 200)) ? 1u : 0u);
    g.SetU32(i1 + 0xd4, 0xbf800000u);
    g.SetU32(i1 + 0xd8, kOne);
    g.SetU8(i1 + 0x96c, 0);
    g.SetU32(i1 + 0xe8, 0);
}

void CarOrderList(const GuestRam& g, uint32_t l) {
    g.SetU32(l + 20, 0);
    g.SetU32(l + 24, 0);
    for (uint32_t k = 0; k < g.U32(l); ++k) {
        const uint32_t c = g.U32(g.U32(l + 8) + 4 * k);
        uint32_t prev = 0, at = g.U32(l + 20);
        while (at != 0 && static_cast<int8_t>(g.U8(g.U32(at + 0x18) + 0x5b3)) <=
                              static_cast<int8_t>(g.U8(g.U32(c + 0x18) + 0x5b3))) {
            prev = at;
            at = g.U32(at + 16);
        }
        if (prev == 0) g.SetU32(l + 20, c);
        else g.SetU32(prev + 16, c);
        if (at == 0) g.SetU32(l + 24, c);
        else g.SetU32(at + 12, c);
        g.SetU32(c + 16, at);
        g.SetU32(c + 12, prev);
    }
}

void DisplayFlags(const GuestRam& g, uint32_t f) {
    Memset(g, 0x0088f2c0u, 0, 0xb);
    static constexpr uint8_t kBit[11] = {0, 1, 2, 3, 7, 4, 8, 9, 10, 5, 6};   // flag bit k -> byte
    for (uint32_t k = 0; k < 11; ++k)
        if (f & (1u << k)) g.SetU8(0x0088f2c0u + kBit[k], 1);
}

bool RaceEventUpdate(const GuestRam& g, uint32_t org, uint32_t sp) {
    namespace events = gt4::game::race;
    const uint32_t list = org + events::kEventListOffset;
    if (g.U32(list) != 0) return false;
    struct Ext final : events::DisplayEventExternals {
        const GuestRam& g;
        uint32_t list;
        bool interrupts = true;
        Ext(const GuestRam& memory, uint32_t queue) : g(memory), list(queue) {}
        void EventListLock() override {
            const bool saved = interrupts;
            interrupts = false;
            const uint32_t depth = g.U32(list) + 1;
            g.SetU32(list, depth);
            if (depth == 1) g.SetU32(list + 4, saved ? 1u : 0u);
        }
        void EventListUnlock() override {
            const uint32_t depth = g.U32(list) - 1;
            g.SetU32(list, depth);
            if (depth == 0 && g.U32(list + 4)) interrupts = true;
        }
        int64_t Call(uint32_t function, std::initializer_list<uint32_t> args) override {
            if (function != 0x003b6fd0u || args.size() != 1) Unexpected();
            CarOrderList(g, *args.begin());
            return 0;
        }
        [[noreturn]] static void Unexpected() { throw std::logic_error("unexpected external in RaceEventUpdate"); }
        void StartCountdown(uint32_t, uint32_t) override { Unexpected(); }
        void CarStateRetire(uint32_t) override { Unexpected(); }
        void CarStateMode2(uint32_t) override { Unexpected(); }
        void CarStateFinish(uint32_t) override { Unexpected(); }
        void CarStateDefault(uint32_t) override { Unexpected(); }
        void CarControlReset(uint32_t) override { Unexpected(); }
        void CarControlSelect(uint32_t, uint32_t) override { Unexpected(); }
        void CarStartLine(uint32_t) override { Unexpected(); }
    } ext(g, list);
    events::UpdateRaceEvents(events::GuestRam{g.ram}, org, sp, ext);
    return true;
}

bool RacePointsAccepts(const GuestRam& g, uint32_t org, uint32_t player, bool store) {
    const uint32_t count = g.U32(g.U32(org + 0x60));
    if (count == 0 || count > 16 || player >= count) return false;
    if (count == 1) return true;
    const uint32_t info = ListInfo(g, org, player), car = g.U32(info + 0x18);
    if (store && (g.U8(car + 0x5b3) >= 2 || ee::FpuLt(0, g.U32(car + 0x7b0)))) return true;
    const uint32_t race = g.U32(org + 0x84);
    if (!VirtualIs(g, race, 100, 0x2f8, 0x005f6980u)) return false;
    if (g.U32(race + 0xd68) == 10) return true;
    const GuestSpecSource db(g, kStorage);
    const uint64_t key = U64(g, info + 0x60);
    if (!db.Exists(key)) return false;
    const uint32_t courseTable = sg::SpecTable(g, kStorage, 0x22);
    const uint32_t carTable = sg::SpecTable(g, kStorage, static_cast<int32_t>(key >> 32));
    const uint32_t carBytes = g.U32(g.U32(carTable) + 12);
    if (carBytes <= 16 || carBytes > 0x10000) return false;
    if (courseTable && (g.U32(g.U32(courseTable) + 12) <= 16 || g.U32(g.U32(courseTable) + 12) > 0x10000)) return false;
    return (!courseTable || sg::SpecLockFree(g, courseTable)) && sg::SpecLockFree(g, carTable);
}

uint32_t RacePoints(const GuestRam& g, uint32_t org, uint32_t player, bool store) {
    namespace events = gt4::game::race;
    struct Ext final : events::DisplayEventExternals {
        const GuestRam& g;
        explicit Ext(const GuestRam& memory) : g(memory) {}
        int64_t Call(uint32_t function, std::initializer_list<uint32_t> args) override {
            if (args.size() != 1) Unexpected();
            const uint32_t p = *args.begin();
            if (function == 0x005f6980u) return static_cast<int32_t>(g.U32(p + 0xd68));
            if (function == 0x00447550u) return SpecTable34Byte16(g, p);
            if (function == 0x00445e20u) {
                const GuestSpecSource db(g, kStorage);
                std::vector<uint8_t> row(0x10000);
                if (db.Fetch(U64(g, p + 0x40), row.data()) <= 16) Unexpected();
                return row[16];
            }
            Unexpected();
        }
        [[noreturn]] static void Unexpected() { throw std::logic_error("unexpected external in RacePoints"); }
        void EventListLock() override { Unexpected(); }
        void EventListUnlock() override { Unexpected(); }
        void StartCountdown(uint32_t, uint32_t) override { Unexpected(); }
        void CarStateRetire(uint32_t) override { Unexpected(); }
        void CarStateMode2(uint32_t) override { Unexpected(); }
        void CarStateFinish(uint32_t) override { Unexpected(); }
        void CarStateDefault(uint32_t) override { Unexpected(); }
        void CarControlReset(uint32_t) override { Unexpected(); }
        void CarControlSelect(uint32_t, uint32_t) override { Unexpected(); }
        void CarStartLine(uint32_t) override { Unexpected(); }
    } ext(g);
    if (store) {
        events::StoreRacePoints({g.ram}, org, static_cast<int32_t>(player), ext);
        return 0;
    }
    return events::ComputeRacePoints({g.ram}, org, static_cast<int32_t>(player), ext);
}

void CourseScaleDefaults(const GuestRam& g, uint32_t p) {
    if (gt4::ee::FpuEq(g.U32(p + 6068), 0) && gt4::ee::FpuEq(g.U32(p + 6072), 0) && gt4::ee::FpuEq(g.U32(p + 6076), 0) &&
        gt4::ee::FpuEq(g.U32(p + 6080), 0)) {
        for (uint32_t o : {6088u, 6068u, 6072u, 6076u, 6080u, 6084u}) g.SetU32(p + o, kOne);
    }
    if (gt4::ee::FpuEq(g.U32(p + 6048), 0)) g.SetU32(p + 6048, kOne);
    g.SetU32(p + 3744, kOne);
}

namespace {

// RaceArcade::vf92 0x00387348 body; false when a tyre row is absent, or the tyre parts file branch would run without
// a reader / with a missing car file. The branch (car +0x165 set, or the categories differ from the course kind's
// override): +0x165 = 0, 0x00449e10(ctx, car key) (key table 0x26: nothing; the same key as the open file: kept;
// else free the open buffer, load "<SpecDB path>CARS/<key>" from the disc into a 128-aligned loader buffer), then
// 0x0044a048 tables 25 / 26 with the wanted categories -> 0x004468f8 (car +0x60 / +0x68 = the tyre keys). At the end
// 0x00449d78(ctx, 2) -> 0x0044a2a8 frees the open buffer.
bool Vf92(const GuestRam& g, uint32_t race, const VolReader* read, HeapJournal* j) {
    if (IsLicense(g, race)) return true; // RaceBase::vf92 0038a268 is empty
    const uint32_t i1 = g.U32(race + 0x6c);
    const int32_t kind = SpecTable34Byte16(g, g.U32(i1 + 0x70));
    const int32_t over = kind == 2 ? 11 : kind == 3 ? 12 : -1;
    // RaceFreeRun::vf92 0x003ba500 is the same body for entry 0 only (its loop ends after one pass, count unread)
    const int32_t cars = IsFreeRun(g, race) ? 1 : static_cast<int32_t>(g.U32(g.U32(i1 + 0x60)));
    uint64_t ctxKey = ~0ull;   // PartsInformation 0x00449d58 on the stack: +0 key, +8 buffer
    uint32_t ctxBuf = 0;
    const auto free = [&](uint32_t p) {
        if (j) Free(g, p, j);
        else hp::HeapFree(g, hp::kMainHeap, p);
    };
    for (int32_t k = 0; k < cars; ++k) {
        const uint32_t p = ListInfo(g, i1, static_cast<uint32_t>(k)) + 32;
        int32_t front, rear;
        if (g.U8(p + 357) != 0) {
            front = g.U8(p + 352);
            rear = g.U8(p + 353);
        } else if (!TyreCategory(g, p, true, &front) || !TyreCategory(g, p, false, &rear)) {
            return false;
        }
        const int32_t wf = over != -1 ? over : front, wr = over != -1 ? over : rear;
        if (front == wf && rear == wr && g.U8(p + 357) == 0) continue;
        if (!read) return false;
        g.SetU8(p + 357, 0);
        const uint64_t key = U64(g, p);
        if (static_cast<int64_t>(key) >> 32 == 0x26) continue;   // 0x00449e10 returns 0
        if (key != ctxKey) {
            ctxKey = ~0ull;   // 0x0044a2a8
            free(ctxBuf);
            ctxBuf = 0;
            std::vector<uint8_t> file;
            uint32_t size = 0;
            if (!(*read)(CarFilePath(g, key), &file, &size) || file.size() < 8 || file.size() != size) return false;
            const uint32_t buf = hp::HeapAlloc(g, hp::kMainHeap, size, 128);   // 0x004ae230 load (as CarFiles)
            if (j) j->push_back({true, hp::kMainHeap, size, 128, buf, kAllocCaller});
            if (buf == 0) return false;
            std::memcpy(g.At(buf), file.data(), size);
            ctxKey = key;
            ctxBuf = buf;
        }
        const uint64_t t25 = CarFileTyreKey(g, ctxBuf, 25, wf);
        if (t25 != ~0ull) { g.SetU32(p + 0x60, static_cast<uint32_t>(t25)); g.SetU32(p + 0x64, static_cast<uint32_t>(t25 >> 32)); }
        const uint64_t t26 = CarFileTyreKey(g, ctxBuf, 26, wr);
        if (t26 != ~0ull) { g.SetU32(p + 0x68, static_cast<uint32_t>(t26)); g.SetU32(p + 0x6c, static_cast<uint32_t>(t26 >> 32)); }
    }
    free(ctxBuf);   // 0x00449d78(ctx, 2) -> 0x0044a2a8
    return true;
}

// RaceGTmode::vf92 0x003ee3c8 body: only a course kind 2 / 3 (0x00447550: dirt 11 / snow 12) changes tyres; per car
// whose front or rear category differs from it, 0x00449e10(ctx, car key) and tables 25 / 26 -> 0x004468f8 (car +0x60 /
// +0x68). Unlike RaceArcade::vf92 it never reads or clears car +0x165 / +0x160 / +0x161. False as Vf92.
bool GtVf92(const GuestRam& g, uint32_t race, const VolReader* read, HeapJournal* j) {
    const uint32_t i1 = g.U32(race + 0x6c);
    const int32_t kind = SpecTable34Byte16(g, g.U32(i1 + 0x70));
    if (kind != 2 && kind != 3) return true;   // 0 / other kinds: no PartsInformation at all
    const int32_t over = kind == 2 ? 11 : 12;
    const int32_t cars = static_cast<int32_t>(g.U32(g.U32(i1 + 0x60)));
    uint64_t ctxKey = ~0ull;   // PartsInformation 0x00449d58 on the stack: +0 key, +8 buffer
    uint32_t ctxBuf = 0;
    const auto free = [&](uint32_t p) {
        if (j) Free(g, p, j);
        else hp::HeapFree(g, hp::kMainHeap, p);
    };
    for (int32_t k = 0; k < cars; ++k) {
        const uint32_t p = ListInfo(g, i1, static_cast<uint32_t>(k)) + 32;
        int32_t front, rear;
        if (!TyreCategory(g, p, true, &front) || !TyreCategory(g, p, false, &rear)) return false;
        if (front == over && rear == over) continue;
        if (!read) return false;
        const uint64_t key = U64(g, p);
        if (static_cast<int64_t>(key) >> 32 == 0x26) continue;   // 0x00449e10 returns 0
        if (key != ctxKey) {
            ctxKey = ~0ull;   // 0x0044a2a8
            free(ctxBuf);
            ctxBuf = 0;
            std::vector<uint8_t> file;
            uint32_t size = 0;
            if (!(*read)(CarFilePath(g, key), &file, &size) || file.size() < 8 || file.size() != size) return false;
            const uint32_t buf = hp::HeapAlloc(g, hp::kMainHeap, size, 128);   // 0x004ae230 load (as CarFiles)
            if (j) j->push_back({true, hp::kMainHeap, size, 128, buf, kAllocCaller});
            if (buf == 0) return false;
            std::memcpy(g.At(buf), file.data(), size);
            ctxKey = key;
            ctxBuf = buf;
        }
        const uint64_t t25 = CarFileTyreKey(g, ctxBuf, 25, over);
        if (t25 != ~0ull) { g.SetU32(p + 0x60, static_cast<uint32_t>(t25)); g.SetU32(p + 0x64, static_cast<uint32_t>(t25 >> 32)); }
        const uint64_t t26 = CarFileTyreKey(g, ctxBuf, 26, over);
        if (t26 != ~0ull) { g.SetU32(p + 0x68, static_cast<uint32_t>(t26)); g.SetU32(p + 0x6c, static_cast<uint32_t>(t26 >> 32)); }
    }
    free(ctxBuf);   // 0x00449d78(ctx, 2) -> 0x0044a2a8
    return true;
}

// The race's own vf92 (vtable +0x2e0): RaceArcade 0x00387348 or RaceGTmode 0x003ee3c8.
bool RaceVf92(const GuestRam& g, uint32_t race, const VolReader* read, HeapJournal* j) {
    return VirtualIs(g, race, 100, 0x2e0, 0x003ee3c8u) ? GtVf92(g, race, read, j) : Vf92(g, race, read, j);
}

} // namespace

bool RaceArcadeVf92Accepts(const GuestRam& g, uint32_t race, const VolReader* read) {
    if (!hp::HeapLockFree(g, hp::kMainHeap) || !RaceCarParamsAccepts(g)) return false;
    std::vector<uint8_t> ram(g.ram, g.ram + 0x02000000u), spr(g.spr, g.spr + 0x4000u);
    GuestRam copy;
    copy.ram = ram.data();
    copy.spr = spr.data();
    return RaceVf92(copy, race, read, nullptr);
}

void RaceArcadeVf92(const GuestRam& g, uint32_t race, HeapJournal* journal, const VolReader* read) {
    HeapJournal j;
    RaceVf92(g, race, read, &j);
    if (journal) journal->insert(journal->end(), j.begin(), j.end());
}

bool RaceInfoCarsAccepts(const GuestRam& g, uint32_t i1, uint32_t race) {
    (void)i1;
    return VirtualIs(g, race, 100, 0x240, 0x003d5ec0u) || VirtualIs(g, race, 100, 0x240, 0x003ea970u);
}

void RaceInfoCars(const GuestRam& g, uint32_t i1, uint32_t race) {
    const uint32_t l = g.U32(i1 + 0x60);
    for (uint32_t k = 0; k < g.U32(l); ++k) {
        const uint32_t c = ListInfo(g, i1, k);
        const uint32_t obj = RaceVf72(g, race, g.U32(c + 0x198));
        g.SetU32(c + 13372, obj);
        if (g.U32(obj + 460) != 0)
            gt4::game::race::ResetReplayManager({g.At(0)},obj+212);
    }
}

namespace {

// 0x00395078(course, key): race spec of the course, file "crs/<name>.ad" into the handle course +0x8c.
bool CourseSpecFile(const GuestRam& g, uint32_t course, uint64_t key, const VolReader& read, HeapJournal* j,
                    std::string* why) {
    const auto no = [&](const char* w) { if (why) *why = w; return false; };
    const GuestSpecSource db(g, kStorage);
    if (!db.Exists(key)) return no("0x00447238: race spec row absent");   // 0x00443f40, no cache access
    std::vector<uint8_t> row(0x10000);
    if (sg::SpecLookupHost(g, kStorage, static_cast<uint32_t>(key), 0x22, row.data()) == 0)   // 0x00447730
        return no("0x00447730: table 34 row absent");
    uint32_t nameIdx;
    std::memcpy(&nameIdx, row.data(), 4);
    uint32_t name;
    if (!StringAt(g, g.U32(0x00623788u), nameIdx, &name)) return no("0x00449cd8: name index out of range");
    // 0x00397868: strcpy(dir table 0x006214e8 [word 0x006214fc]), strcat "/" 0x006a03a8, name; strcat 0x006a0340
    std::string path = CString(g, g.U32(0x006214e8u + 4 * g.U32(0x006214fcu))) + CString(g, 0x006a03a8u) +
                       CString(g, name) + CString(g, 0x006a0340u);
    const size_t colon = path.find(':');   // device prefix, not part of the volume path
    if (colon != std::string::npos) path = path.substr(colon + 1);
    while (!path.empty() && (path[0] == '/' || path[0] == '\\')) path.erase(0, 1);
    std::vector<uint8_t> file;
    uint32_t size = 0;
    if (!read(path, &file, &size) || file.size() < 24) {
        if (why) *why = "course file missing: " + path;
        return false;
    }
    if (file.size() != size) return no("course file contents differ from the TOC size");
    const uint32_t h = course + 0x8c;
    if (g.U32(h + 4) != 0) {   // 0x00407470
        Free(g, g.U32(h + 4), j);
        g.SetU32(h + 4, 0);
    }
    const uint32_t buf = hp::HeapAlloc(g, hp::kMainHeap, size, 128);   // FileGroup 0x004ae230 load (as the car files)
    j->push_back({true, hp::kMainHeap, size, 128, buf, kAllocCaller});
    if (buf == 0) return no("allocation failed");   // the original's loader retries forever
    std::memcpy(g.At(buf), file.data(), size);
    g.SetU32(h + 4, buf);
    g.SetU32(h, buf);
    const uint32_t old = g.U32(buf);   // 0x004074f0
    if (old != buf) {
        g.SetU32(buf, buf);
        for (uint32_t k = 1; k <= 5; ++k) g.SetU32(buf + 4 * k, buf + (g.U32(buf + 4 * k) - old));
    }
    for (uint32_t k = 0; k < 5; ++k) g.SetU32(course + 0x9c + 4 * k, g.U32(buf + 4 + 4 * k));
    return true;   // RaceSpec dtor 0x00447378: no buffer (+0xa8 stays 0), no free
}

constexpr uint32_t kModelPool = 0x00621f58u;   // UnitArena of the car models (0x0044ca98 -> 0x003ed948)

// 0x004541e0(nameIdx, buf, menu, open) (+ 0x005a5dc8 suffix): "car/lod/" 0x006aa9f8, "car/open/" 0x006aa9e8 (open),
// "car/menu/" 0x006aa9d8 (menu) + label 0x00447d18 (table 0x0062378c when 0x00443dc0(0x2a) finds 0x2a among the four
// words 0x00623570.., else 0x00623788; 0x00449cd8). False when the label is out of range (the original then builds
// an empty name and loads nothing useful).
bool CarModelPath(const GuestRam& g, uint32_t nameIdx, bool menu, bool open, uint32_t suffix, std::string* path) {
    bool has2a = false;
    for (uint32_t k = 0; k < 4; ++k) has2a |= g.U32(0x00623570u + 4 * k) == 0x2au;
    uint32_t label;
    if (!StringAt(g, g.U32(has2a ? 0x0062378cu : 0x00623788u), nameIdx, &label)) return false;
    std::string p = CString(g, menu ? 0x006aa9d8u : open ? 0x006aa9e8u : 0x006aa9f8u) + CString(g, label);
    if (suffix) p += CString(g, suffix);
    const size_t colon = p.find(':');   // device prefix, not part of the volume path
    if (colon != std::string::npos) p = p.substr(colon + 1);
    while (!p.empty() && (p[0] == '/' || p[0] == '\\')) p.erase(0, 1);
    *path = p;
    return true;
}

// 0x003b5358(entry, mode, open): entry +0x288c = open, model name, RaceCarModel vf12 0x0038fbf0 (model object =
// entry +0x2880): when its +0x18 is 0, a chunk of the pool (0x003ed9f0 -> 0x004638d8 pop) receives "car/..." from the
// disc through the loader job 0x0044cc18; the job's callback 0x0038f8a0 -> 0x0038feb0 -> 0x00450ab0 stores the chunk at
// +0x18 and relocates it (0x004583d0). The loader thread finishes before the flush 0x0044ce00 returns and nothing in
// between reads the model, so the native load is synchronous. Refused: no variation row, label out of range, file
// missing (the original's failure callback reads job +0x94 of a null job), larger than a chunk, empty pool, model
// relocation unsupported.
bool LoadCarModel(const GuestRam& g, uint32_t c, uint32_t mode, bool open, const VolReader& read, std::string* why) {
    const auto no = [&](const std::string& w) { if (why) *why = w; return false; };
    g.SetU32(c + 0x288c, open ? 1u : 0u);
    uint32_t nameIdx;
    if (!SpecVariantRow(g, c + 0x20, &nameIdx)) return no("0x004458d0: no variation row (stack garbage name)");
    std::string path;
    if (!CarModelPath(g, nameIdx, mode == 2, open, 0, &path)) return no("0x00449cd8: model label out of range");
    const uint32_t m = g.U32(c + 0x2880);
    if (!VirtualIs(g, m, 8, 0x60, 0x0038fbf0u)) return no("RaceCarModel vtable +0x60");
    if (g.U32(m + 0x18) != 0) return true;   // model already loaded
    std::vector<uint8_t> file;
    uint32_t size = 0;
    if (!read(path, &file, &size) || file.size() != size) return no("car model file missing: " + path);
    const uint32_t head = g.U32(kModelPool + 0xc);
    if (head == 0) return no("car model pool empty");
    if (size > g.U32(kModelPool + 8)) return no("car model larger than a pool chunk: " + path);
    g.SetU32(kModelPool + 0xc, g.U32(head));   // 0x004638d8
    g.SetU32(kModelPool + 0x14, g.U32(kModelPool + 0x14) - 1);
    g.SetU32(kModelPool + 0x10, g.U32(kModelPool + 0x10) + 1);
    std::memcpy(g.At(head), file.data(), size);
    std::string w;
    if (!CarModelRelocateAccepts(g, head, &w)) return no("car model relocation: " + w);
    g.SetU32(m + 0x18, head);   // 0x00450ab0
    CarModelRelocate(g, head);
    return true;
}

// 0x003b5988(entry, mode): name + ".pat" 0x006a2570, RaceCarModel vf14 0x0038ff38: once per model (+0x166c), the
// colour patch 0x0038ffc8 with the colour of vf07 0x00390518 (+0x1668); mode 2: no patch file, at once; otherwise
// vf14 allocates the name object (new(0x104)) and queues the loader job 0x0044cbe8; the loader allocates the file
// buffer and the callback 0x0038fef0 patches, frees the buffer and deletes the object. In the original the loader
// thread and the callbacks interleave with the queueing (heap log of the preview start: the six objects first, then
// buffers / callbacks); the native runs vf14 for every car first (CarPatchQueue), then the jobs in queue order
// (CarPatchRun). Every block is freed again and they coalesce, so the heap's final state does not depend on the order.
struct CarPatchJob { uint32_t model = 0, obj = 0; int32_t colour = 0; std::vector<uint8_t> file; };

bool CarPatchQueue(const GuestRam& g, uint32_t c, uint32_t mode, const VolReader& read, HeapJournal* j, CarPatchJob* job,
                   std::string* why) {
    const auto no = [&](const std::string& w) { if (why) *why = w; return false; };
    uint32_t nameIdx;
    if (!SpecVariantRow(g, c + 0x20, &nameIdx)) return no("0x004458d0: no variation row (stack garbage name)");
    std::string path;
    if (!CarModelPath(g, nameIdx, mode == 2, g.U32(c + 0x288c) != 0, 0x006a2570u, &path))
        return no("0x00449cd8: model label out of range");
    const uint32_t m = g.U32(c + 0x2880);
    if (!VirtualIs(g, m, 8, 0x70, 0x0038ff38u) || !VirtualIs(g, m, 8, 0x38, 0x00390518u)) return no("RaceCarModel vtable +0x70 / +0x38");
    if (g.U32(m + 0x166c) != 0) return true;
    const int32_t colour = static_cast<int32_t>(g.U32(m + 0x1668));
    if (mode == 2) {
        CarModelColourPatch(g, m, colour, 0);
        g.SetU32(m + 0x166c, 1);
        return true;
    }
    uint32_t size = 0;
    if (!read(path, &job->file, &size) || job->file.size() != size) return no("car patch file missing: " + path);
    job->obj = hp::HeapAlloc(g, hp::kMainHeap, 0x104, 16);   // 0x005c1498 -> 0x00575dc8
    j->push_back({true, hp::kMainHeap, 0x104, 16, job->obj, kNewCaller});
    if (job->obj == 0) return no("allocation failed");
    job->model = m;
    job->colour = colour;
    return true;
}

bool CarPatchRun(const GuestRam& g, const CarPatchJob& job, HeapJournal* j, std::string* why) {
    if (job.obj == 0) return true;
    const uint32_t size = static_cast<uint32_t>(job.file.size());
    const uint32_t buf = hp::HeapAlloc(g, hp::kMainHeap, size, kPatAlign);   // loader buffer 0x00578cf0
    j->push_back({true, hp::kMainHeap, size, kPatAlign, buf, kAllocCaller});
    if (buf == 0) { if (why) *why = "allocation failed"; return false; }
    std::memcpy(g.At(buf), job.file.data(), size);
    CarModelColourPatch(g, job.model, job.colour, buf);   // 0x0038fef0 -> 0x0038ffc8
    g.SetU32(job.model + 0x166c, 1);
    Free(g, buf, j);                                      // 0x00575da0
    Free(g, job.obj, j);                                  // 0x005c1628 -> 0x00575da0
    return true;
}

bool Run(const GuestRam& g, uint32_t race, uint32_t mode, uint32_t sp, const VolReader& read, HeapJournal* j,
         std::string* why) {
    const auto no = [&](const char* w) { if (why) *why = w; return false; };
    if (!hp::HeapLockFree(g, hp::kMainHeap)) return no("heap locked");
    if (!RaceCarParamsAccepts(g)) return no("SpecDB cache locked");
    const uint32_t vtOff = 100;
    // RaceArcade(Single) / RaceGTmode: vf70 0x003d5eb0, vf92 0x00387348 (GT Mode 0x003ee3c8), vf39 RaceBase 0x00388790,
    // vf72 0x003d5ec0; RaceFreeRun (time trial): vf70 0x003ea948, vf92 0x003ba500, vf39 0x003eaac0, vf72 0x003ea970,
    // vf18 0x003ea088.
    const bool license = IsLicense(g, race), freeRun = IsFreeRun(g, race) || license;
    if (freeRun) {
        if (!VirtualIs(g, race, vtOff, 0x230, 0x003ea948u) || !VirtualIs(g, race, vtOff, 0x2e0, license ? 0x0038a268u : 0x003ba500u) ||
            !VirtualIs(g, race, vtOff, 0x1a0, 0x00388e00u) || !VirtualIs(g, race, vtOff, 0x138, 0x003eaac0u) ||
            !VirtualIs(g, race, vtOff, 0x240, 0x003ea970u) || !VirtualIs(g, race, vtOff, 0xc8, license ? 0x003bc1b8u : 0x00387ee8u) ||
            !VirtualIs(g, race, vtOff, 0x90, 0x003ea088u))
            return no("race vtable (RaceFreeRun)");
    } else if (!VirtualIs(g, race, vtOff, 0x230, 0x003d5eb0u) ||
               !(VirtualIs(g, race, vtOff, 0x2e0, 0x00387348u) || VirtualIs(g, race, vtOff, 0x2e0, 0x003ee3c8u)) ||
               !VirtualIs(g, race, vtOff, 0x1a0, 0x00388e00u) || !VirtualIs(g, race, vtOff, 0x138, 0x00388790u) ||
               !VirtualIs(g, race, vtOff, 0x240, 0x003d5ec0u) || !VirtualIs(g, race, vtOff, 0xc8, 0x00387ee8u)) {
        return no("race vtable");
    }
    g.SetU32(race + 0xd14, 0);
    g.SetU32(race + 0xd2c, 0x7fffffffu);
    g.SetU32(race + 0xce0, 0);
    g.SetU32(race + 0xd18, 0);
    g.SetU32(race + 0xd28, 0);
    g.SetU32(race + 0xd30, 0);
    if (g.U32(race + 0xcc8) < 2) {   // previous mode 0 / 1 (first start: ctor 0): vtable +0xa4
        if (!VirtualIs(g, race, vtOff, 0xa0, 0x00387e10u)) return no("race vtable +0xa4");
        g.SetU32(race + 0xd34, 0x3c888888u);   // RaceBase::vf20 0x00387e10
    } else {
        g.SetU32(race + 0xd34, 0);
    }
    const uint32_t i1 = g.U32(race + 0x6c);
    g.SetU32(race + 0xd3c, kOne);
    for (uint32_t o : {0xd38u, 0xd40u, 0xd44u, 0xd4cu, 0xd50u, 0xd54u, 0xd58u, 0xd5cu}) g.SetU32(race + o, 0);
    g.SetU32(0x00621cb4u, i1);   // 0x003dec40
    g.SetU32(g.U32(race + 0x74), i1);
    gt4::game::race::SetRaceMode({g.At(0)}, race, mode);
    const uint32_t flag = (g.U32(i1 + 0xe0) != 0 || g.U32(i1 + 0xdc) != 0) ? 1u : 0u;
    g.SetU32(race + 0xcd0, flag);   // 0x00387e28
    g.SetU32(0x006213e8u, flag);
    g.SetU32(race + 0xcd8, 0);   // 0x00389d30(race, 0)
    RaceInfoReset(g, i1);   // 0x003c0190
    g.SetU32(i1 + 0x84, race);
    // vf70 -> 0x00426bc0 (+0x198 = 0): RaceArcade 0x003d5eb0 = race +0x123cc; RaceFreeRun 0x003ea948 = +0xe48c, or
    // +0xe84c while organisation +0xe0 is set
    g.SetU32(race + (freeRun ? (g.U32(i1 + 0xe0) != 0 ? 0xe84cu : 0xe48cu) : 0x123ccu) + 0x198, 0);
    const uint32_t cond = g.U32(race + 0x70);
    {   // 0x0034d418(cond, i1)
        g.SetU32(cond, i1);
        RaceSettingsRecord(g, cond + 0xf818, g.U32(i1 + 0x70));
        if (g.U32(i1 + 0xec) != 0 || g.U32(i1 + 0xdc) != 0) {
            g.SetU16(cond + 0xf850, 0);
            g.SetU8(cond + 0xf819, 0);
        }
    }
    const uint32_t list = g.U32(i1 + 0x60);
    const int32_t cars = static_cast<int32_t>(g.U32(list));
    const auto info = [&](int32_t k) { return g.U32(g.U32(g.U32(i1 + 0x60) + 8) + 4 * static_cast<uint32_t>(k)); };
    if (!RaceArcadeVf92Accepts(g, race, &read)) return no("race vf92: tyre row absent or car file missing");
    RaceArcadeVf92(g, race, j, &read);
    g.SetU32(cond + 0xf8a0, static_cast<uint32_t>(cars));
    for (int32_t k = 0; k < cars; ++k) {
        const uint32_t c = info(k), car = Car(cond, static_cast<uint32_t>(k));
        g.SetU32(c + 0x18, car);   // 0x003b6ae8
        g.SetU32(c + 0x2894, car);
        if (g.U32(c + 0x2880) != 0) g.SetU32(g.U32(c + 0x2880) + 4, car);
        if (!gt4::game::race::CarNames(g, c, why)) return false;
    }
    const uint32_t course = g.U32(i1 + 0x80);
    if (g.U32(course + 4) == 0) return no("0x00394ed8: course pack not resident");
    if (!CourseSpecFile(g, course, U64(g, i1 + 0x78), read, j, why)) return false;
    {   // vf52 0x00388e00 -> 0x004486d8
        const GuestSpecSource db(g, kStorage);
        const uint64_t key = U64(g, i1 + 0x68);
        std::vector<uint8_t> row(0x10000);
        if (db.Exists(key)) db.Fetch(key, row.data());
    }
    for (int32_t k = 0; k < cars; ++k) {
        const uint32_t c = info(k);
        const GuestSpecSource db(g, kStorage);
        std::vector<uint8_t> row(0x10000);
        uint64_t key = U64(g, c + 0x20);   // 0x00448820 -> 0x00448a58
        bool ok = true;
        if (static_cast<int64_t>(key) >> 32 == 0x26) {
            if (db.Fetch(key, row.data()) == 0) ok = false;
            else std::memcpy(&key, row.data(), 8);
        }
        if (ok) ok = db.Fetch(key, row.data()) != 0;
        const int32_t kind = SpecTable34Byte16(g, g.U32(i1 + 0x70));   // 0x00447550; 0x00447ca0 / 0x0057f238 read only
        // open = 0x00448968 (row byte 0x14) > 1, or == 1 with fewer than 3 cars when the course kind is not 2 (race
        // vf25 0x00387ee8 returns 0: vtable checked above). Without the row the original reads a stack buffer.
        if (!ok) return no("0x00448820: car row absent (0x003b5358 open flag from a stack buffer)");
        const uint32_t b14 = row[0x14];
        const bool open = b14 > 1 || (kind != 2 && b14 == 1 && cars < 3);
        if (!LoadCarModel(g, c, mode, open, read, why)) return false;   // 0x003b5358
    }
    g.SetU32(0x006213dcu, kOne);
    CourseScaleDefaults(g, g.U32(g.U32(g.U32(g.U32(race + 0x6c) + 0x80) + 4) + 0x80));   // 0x00397c38
    if (freeRun) {   // RaceFreeRun::vf39 0x003eaac0 before RaceBase::vf39
        const uint32_t m = g.U32(race + 0xcc8);
        InputMode(g, race + 0xe48c, m);
        InputMode(g, race + 0xe84c, m);
        const uint32_t replay = race + 0xf058;   // vf18 0x003ea088
        uint32_t sector = 0;
        if (!CourseSectorWord(g, g.U32(i1 + 0x80), 1, &sector)) return no("0x003c0078: runway outside RAM");
        g.SetU32(replay + 0x90, sector);         // 0x003c0078 -> 0x00395420(course, 1)
        if (m < 2) g.SetU32(info(0) + 0x3440, m);
        g.SetU32(RaceVf72(g, race, 0x100) + 0x14c, g.U32(replay + 0x84));   // 0x003ea8c8
        const uint32_t ghostMode = cars > 1 && g.U32(info(1) + 0x3440) == 1 ? 3u : 2u;
        const uint32_t ghost = RaceVf72(g, race, 1);                        // 0x003ea908
        InputMode(g, ghost, ghostMode);
        g.SetU32(ghost + 0x14c, g.U32(replay + 0x8c));
    }
    {   // RaceBase::vf39 0x00388790(race)
        if (!RaceInfoCarsAccepts(g, i1, race)) return no("0x003c0770: 0x00346890 branch");
        RaceInfoCars(g, i1, race);   // 0x003c0770
        if (!CondVirtualIs(g, cond, 0xe0, license ? 0x003f5fa8u : 0x0034d490u)) return no("conductor vtable +0xe0");
        if (!CondVf28(g, cond, g.U32(race + 0xcc8), sp - 208 - 64, read, j, why)) return false;
        if (license) { // DynamicsConductorLicense::vf28 -> base then initial result / hold clock
            g.SetU32(i1 + 0x8c, 359999999u);
            g.SetU32(i1 + 0x88, 0xfffffffeu);
            g.SetU16(cond + 0x1003e, 0);
        }
        if (!RaceEventUpdate(g, i1, sp - 208 - 64)) return no("0x003c0310: event queue locked");
        for (int32_t k = 0; k < cars; ++k) {
            const uint32_t obj = RaceVf72(g, race, 0x100u + static_cast<uint32_t>(k));
            g.SetU32(obj + 0x1d4, g.U8(g.U32(info(k) + 0x18) + 0x546) == 6 ? 1u : 0u);   // 0x003481c8
        }
    }
    // RaceFreeRun::vf39 tail: conductor vf08 0x00358258 returns 0 (vf37 not called)
    if (freeRun && !CondVirtualIs(g, cond, 0x40, license ? 0x003f6110u : 0x00358258u)) return no("conductor vtable +0x40");
    if (license && g.U8(cond + 0xf81a) == 3 && g.U8(cond + 0xf819) != 1)
        g.SetU32(race + 0xf058 + 0x90, g.U32(i1));
    if (license) {
        if (!CondVirtualIs(g, cond, 0x50, 0x003f6090u)) return no("license conductor vtable +0x50");
        if (g.U8(cond + 0xf866) != 0) g.SetU32(i1 + 0xb4, 0xffffffffu);
    } else if (CondVirtualIs(g, cond, 0x50, 0x003f5528u)) {   // DynamicsConductorFreeRun::vf10 returns 2 -> i1 +0xb4 = 3
        g.SetU32(i1 + 0xb4, 3);
    } else {   // conductor vf10 0x003475b8 -> i1 +0xb4
        if (!CondVirtualIs(g, cond, 0x50, 0x003475b8u)) return no("conductor vtable +0x50");
        uint32_t r = g.U8(cond + 0xf866) == 0 ? 1u : 0u;   // 0x0034c1b0
        if (r == 1 && g.S16(cond + 0xf884) < 0) r = g.U8(cond + 0xf886) == 0 ? 1u : 0u;
        if (r == 0) g.SetU32(i1 + 0xb4, 0xffffffffu);
    }
    for (int32_t k = 0; k < cars; ++k) {   // 0x003b5c08 -> 0x003b5a20 (front, then rear)
        const uint32_t c = info(k);
        for (int side = 0; side < 2; ++side) {
            if (g.U8(c + (side == 0 ? 0x358cu : 0x359cu)) != 0) continue;   // strcpy only
            int32_t cat;
            if (!TyreCategory(g, c + 0x20, side == 0, &cat)) return no("0x003b5a20: tyre row absent");
            SpecTable34Byte16(g, g.U32(i1 + 0x70));
        }
    }
    for (int32_t k = 0; k < cars; ++k) {   // RaceCarModel vf16 reset and vf09 distance setter
        const uint32_t e = info(k), model = g.U32(e + 0x2880);
        if (!model || g.U32(model + 8) != 0x0067de00u) return no("RaceCarModel vf16: model of an unknown class");
        if (g.U32(model) != e + 0x2890 || g.U32(e + 0x2890) != 0x00682f98u) return no("RaceCarModel vf16: afterfire object");
        try {
            gt4::game::race::ReplayBindings models(g.ram);
            models.Call(0x00390478, {model});
            models.Call(0x003904e8, {model, 0x43480000}); // original vf09 argument: 200.0
        } catch (const std::exception& error) { return no(error.what()); }
    }
    {   // 0x003b5988 (0x004454d0 -> RaceCarModel vf14), then the loader jobs (flush 0x0044ce00)
        std::vector<CarPatchJob> jobs(static_cast<size_t>(cars > 0 ? cars : 0));
        for (int32_t k = 0; k < cars; ++k)
            if (!CarPatchQueue(g, info(k), mode, read, j, &jobs[static_cast<size_t>(k)], why)) return false;
        for (const CarPatchJob& job : jobs)
            if (!CarPatchRun(g, job, j, why)) return false;
    }
    if (g.U32(race + 0xcc8) - 2u < 2u) {
        const uint32_t stream=RaceVf72(g,race,0x100)+0xdc, header=g.U32(stream+0x48);
        if(header && g.U32(header)) g.SetU32(race+0xd2c,g.U32(header));
    }
    g.SetU32(0x006213e0u, kOne);
    DisplayFlags(g, g.U32(cond + 0xcbf0));   // 0x003922b0
    return true;
}

} // namespace

bool RaceVf38(const GuestRam& g, uint32_t race, uint32_t mode, uint32_t sp, const VolReader& read, HeapJournal* journal,
              std::string* why) {
    std::vector<uint8_t> ram(g.ram, g.ram + 0x02000000u), spr(g.spr, g.spr + 0x4000u);
    GuestRam copy;
    copy.ram = ram.data();
    copy.spr = spr.data();
    HeapJournal j;
    if (!Run(copy, race, mode, sp, read, &j, why)) return false;
    std::memcpy(g.ram, ram.data(), ram.size());
    std::memcpy(g.spr, spr.data(), spr.size());
    if (journal) journal->insert(journal->end(), j.begin(), j.end());
    return true;
}

bool EntryCarModelPath(const GuestRam& g, uint32_t entry, std::string* path) {
    uint32_t nameIdx;
    return SpecVariantRow(g, entry + 0x20, &nameIdx) && CarModelPath(g, nameIdx, false, g.U32(entry + 0x288c) != 0, 0, path);
}

} // namespace gt4::game::setup
