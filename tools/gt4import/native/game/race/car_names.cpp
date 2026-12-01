// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/car_names.h"
#include "game/specdb_guest/specdb_guest.h"
#include <array>
#include <cstring>
namespace gt4::game::race {
bool CarNames(const physics::GuestRam &ram, uint32_t entry, std::string *error) {
    namespace sg = specdb_guest;
    const uint32_t table = sg::SpecTable(ram, 0x6235a8, 0x27);
    if (table && !sg::SpecLockFree(ram, table)) {
        if (error)
            *error = "car names: SpecDB cache locked";
        return false;
    }
    std::array<uint8_t, 65536> row{};
    for (uint32_t variant = 0; variant < 2; ++variant) {
        const uint32_t destination = entry + (variant ? 0x350c : 0x348c);
        for (uint32_t i = 0; i < 128; ++i)
            ram.SetU8(destination + i, 0);
        uint32_t text = 0x6a6dd0;
        if (sg::SpecLookupHost(ram, 0x6235a8, ram.U32(entry + 0x20), 0x27, row.data())) {
            uint32_t index;
            std::memcpy(&index, row.data() + variant * 8, sizeof index);
            const uint32_t base = ram.U32(ram.U32(0x62378c)), count = ram.U32(base + 4), offsets = base + 16;
            if (index >= count) {
                if (error)
                    *error = "car names: string index out of range";
                return false;
            }
            text = offsets + count * 4 + ram.U32(offsets + index * 4) + 2;
        }
        for (uint32_t i = 0; i < 127 && ram.U8(text + i); ++i)
            ram.SetU8(destination + i, ram.U8(text + i));
    }
    if (const uint32_t model = ram.U32(entry + 0x2880))
        ram.SetU32(model, entry + 0x2890);
    ram.SetU32(entry + 0x3488, 1);
    return true;
}
} // namespace gt4::game::race
