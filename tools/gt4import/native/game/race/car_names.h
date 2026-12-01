#pragma once
#include "game/physics/ai_guest.h"
#include <string>
namespace gt4::game::race {
// 003b4d80 and display-name lookups 00445370/00445450. A refusal after a lookup
// may have changed the SpecDB cache; the caller must discard the image.
bool CarNames(const physics::GuestRam &ram, uint32_t entry, std::string *error);
} // namespace gt4::game::race
