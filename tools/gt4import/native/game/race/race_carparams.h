#pragma once
// The race car parameter block 0x003f3b68 (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2) on guest
// memory: carparams::BuildRaceCarParams with a SpecDB source over the in-memory SpecDB (specdb_guest, row cache
// included) and the builder's stack residue taken from the guest stack. Verified by gt4verify row cap_setup_cprm.
#include <cstdint>

#include "game/physics/ai_guest.h"
#include "game/physics/carparams.h"

namespace gt4::game::setup {

using gt4::game::physics::GuestRam;

// SpecSource over the SpecDB storage object in guest memory (0x006235a8: table pointers at +308).
class GuestSpecSource : public gt4::game::carparams::SpecSource {
public:
    explicit GuestSpecSource(const GuestRam& g, uint32_t storage = 0x006235a8u) : g_(g), storage_(storage) {}
    uint32_t Fetch(uint64_t key, uint8_t* out) const override;               // 0x00443ed0
    int32_t Count(uint64_t key) const override;                              // 0x00443fb8 -> 0x00449770
    int32_t FirstIndex(uint32_t table, uint32_t id) const override;          // 0x00449210
    uint32_t RowAt(uint32_t table, uint32_t index, uint8_t* out) const override;   // 0x004492d8
    bool Exists(uint64_t key) const override;                                // 0x00443f40

private:
    GuestRam g_;
    uint32_t storage_;
};

// 0x003f3b68(cprm, car, -, mode) called with the stack pointer `sp` (its own frame is sp - 64, the builder 0x004413c8
// runs at sp - 320). Refused when a loaded table's row cache is locked or table 42 (VARIATION) is not loaded.
bool RaceCarParamsAccepts(const GuestRam& g);
void RaceCarParams(const GuestRam& g, uint32_t cprm, uint32_t car, int32_t mode, uint32_t sp);

} // namespace gt4::game::setup
