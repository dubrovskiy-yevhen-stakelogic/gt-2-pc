// The wheel tables must come from the disc build's addresses: European builds move the maker list and the dish
// table (gt2formats/exe_profile.h). A relocation 0x1000 above the Simulation addresses proves the lookups follow it.
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>

#include "game/menu/menu_car.h"
#include "gt2formats/exe_profile.h"
#include "gt2formats/overlay_data.h"

namespace {

void Check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void Put16(gt2::GuestImage& exe, uint32_t address, uint16_t value) {
    std::memcpy(exe.bytes.data() + (address - exe.base), &value, sizeof value);
}

} // namespace

int main() {
    try {
        using namespace gt2;
        const ExeProfile* europe = nullptr;
        for (const ExeProfile& p : KnownProfiles())
            if (p.build == ExeBuild::kSimEu) europe = &p;
        Check(europe && europe->TryData(0x80033DD0u, -1) == 0x80032224u, "European maker list address");
        Check(europe && europe->TryData(0x80091A70u, -1) == 0x80091AB0u, "European rim dish table address");
        static const ProfileRange ranges[] = {
            {-1, ProfileRange::kFact, 0x80033DD0u, 0x80033DD1u, 0x1000}, // wheel maker list
            {-1, ProfileRange::kFact, 0x80091A70u, 0x80091A78u, 0x1000}, // rim dish depths
        };
        ExeProfile profile;
        profile.name = "relocated test build";
        profile.build = ExeBuild::kSimEu;
        profile.ranges = ranges;
        GuestImage exe;
        exe.base = 0x80010000u;
        exe.bytes.assign(0x83000, 0);
        exe.profile = &profile;
        const uint32_t makers = exe.Sim(0x80033DD0u), dishes = exe.Sim(0x80091A70u);
        const char* names[] = {"bb", "br", "du", "sp"};
        for (uint32_t i = 0; i < 4; i++) {
            Put16(exe, makers + i * 2, uint16_t(uint8_t(names[i][0]) | uint8_t(names[i][1]) << 8));
            Put16(exe, dishes + i * 2, uint16_t(i * 81));
        }
        Put16(exe, makers + 8, 0);
        Check(menu::MenuWheelIdOfName(exe, "bb003--s") == 0x00030073u, "maker 0 wheel id");
        Check(menu::MenuWheelIdOfName(exe, "br001-5s") == 0x10014073u, "maker 1 wheel id");
        Check(menu::MenuWheelIdOfName(exe, "du001-5w") == 0x20014077u, "maker 2 wheel id");
        Check(menu::MenuWheelIdOfName(exe, "sp013--v") == 0x300D0076u, "maker 3 wheel id");
        for (int i = 0; i < 4; i++) Check(menu::MenuWheelDish(exe, i) == i * 81, "dish of the build's table");
        std::cout << "Menu wheel profile checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
