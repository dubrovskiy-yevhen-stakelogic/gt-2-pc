#include "game/race/race_carparams.h"

#include <cstring>

#include "game/specdb_guest/specdb_guest.h"

namespace gt4::game::setup {

namespace {
namespace sg = gt4::game::specdb_guest;
namespace cp = gt4::game::carparams;
constexpr uint32_t kStorage = 0x006235a8u;
int32_t TableOf(uint64_t key) { return static_cast<int32_t>(static_cast<int64_t>(key) >> 32); }
} // namespace

uint32_t GuestSpecSource::Fetch(uint64_t key, uint8_t* out) const {
    return sg::SpecLookupHost(g_, storage_, static_cast<uint32_t>(key), TableOf(key), out);
}

int32_t GuestSpecSource::Count(uint64_t key) const {
    const uint32_t t = sg::SpecTable(g_, storage_, TableOf(key));
    if (t == 0) return -1;
    return sg::SpecCount(g_, t, static_cast<uint32_t>(key));
}

int32_t GuestSpecSource::FirstIndex(uint32_t table, uint32_t id) const {
    return sg::SpecFirstIndex(g_, sg::SpecTable(g_, storage_, static_cast<int32_t>(table)), id);
}

uint32_t GuestSpecSource::RowAt(uint32_t table, uint32_t index, uint8_t* out) const {
    return sg::SpecRowByIndexHost(g_, sg::SpecTable(g_, storage_, static_cast<int32_t>(table)),
                                  static_cast<int32_t>(index), out);
}

bool GuestSpecSource::Exists(uint64_t key) const {
    const int32_t table = TableOf(key);
    if (!(static_cast<uint32_t>(table) < 43)) return false;
    const uint32_t t = sg::SpecTable(g_, storage_, table);
    return t != 0 && sg::SpecFind(g_, t, static_cast<uint32_t>(key)) != -1;
}

bool RaceCarParamsAccepts(const GuestRam& g) {
    if (sg::SpecTable(g, kStorage, static_cast<int32_t>(cp::kVariationTable)) == 0) return false;
    for (int32_t t = 0; t < 43; ++t) {
        const uint32_t tbl = sg::SpecTable(g, kStorage, t);
        if (tbl != 0 && !sg::SpecLockFree(g, tbl)) return false;
    }
    return true;
}

void RaceCarParams(const GuestRam& g, uint32_t cprm, uint32_t car, int32_t mode, uint32_t sp) {
    const uint32_t bsp = sp - 64 - 256;   // 0x004413c8's frame
    cp::BuildFrame frame;
    std::memcpy(frame.frame, g.At(bsp), sizeof frame.frame);
    std::memcpy(frame.sub, g.At(bsp - sizeof frame.sub), sizeof frame.sub);
    const cp::RaceGlobals globals = cp::ReadRaceGlobals(g.ram);
    const GuestSpecSource db(g, kStorage);
    cp::BuildRaceCarParams(g.At(cprm), g.At(car), mode, db, frame, globals);
    std::memcpy(g.At(bsp), frame.frame, sizeof frame.frame);
    std::memcpy(g.At(bsp - sizeof frame.sub), frame.sub, sizeof frame.sub);
}

} // namespace gt4::game::setup
