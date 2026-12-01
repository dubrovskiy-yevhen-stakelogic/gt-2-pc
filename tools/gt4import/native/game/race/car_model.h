#pragma once
// Car model files of the race start (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2), native
// ports of the in-place processing the original applies after loading them (docs/research/game_shell.md section 6,
// step 8). The file bytes come from the user's disc ("car/lod/<name>" and "car/lod/<name>.pat"); nothing here reads
// a file itself.
//   0x004583d0(model): old base = model +4, model +4 = model, then 0x00458400(model, 0, model - old): every nonzero
//     section pointer +0x10..+0x38 moves by the delta, then per section 0x00458f98 (+0x10), 0x00454410 (+0x18, +0x34,
//     and +0x20 / +0x28 / +0x2c / +0x30 when the object starts with "MDLS" 0x00454580), 0x00458238 (+0x1c, +0x24),
//     0x00498b28 (+0x38). 0x00454410: the object's own relocation stream (0x0057a070 / 0x0057a128 / 0x0057a680 with
//     the varint reader 0x0057a090 and the handlers 0x0057a5d0 word / 0x0057a598 halfword / 0x0057a580 byte /
//     0x0057a578 none), then 0x00498ae0 per entry of +0x3c, 0x00498b28 per entry of the +0x44 table, +0x2d = 0,
//     +0x40 default, *(+0x7c) = object. 0x00498b28 includes 0x00499418 / 0x00498df8 and the original's use of the
//     OLD +0x28 pointer for the inner table (kept: the writes go where the original's go).
//   0x0038ffc8(carModel, pat) colour patch, from RaceCarModel vf14 0x0038ff38: 0x00458238(pat) then 0x00452fa0
//     (carModel + 0x18, colour, pat): 0x00458290 copies the colour's patch records ({offset, size, bytes}) into the
//     model section +0x18 (and +0x24 -> +0x20 when carModel + 0xa0 is nonzero).
// Unsupported (refused before any write, by a dry run on an overlay): every path that no car/lod model of the disc
// takes (measured over all 807 files: halfword / byte / symbol relocations of 0x0057a680)
// - ported but not covered by a row - and a symbol relocation of type > 3
// in a first relocation (the original then calls a stale handler from its stack).
// Rows: tools/gt4hybrid GT4_GATE_MODEL (original on the oracle machine vs native, disc buffers, two deltas).
#include <cstdint>
#include <string>

#include "game/physics/ai_guest.h"

namespace gt4::game::setup {

using gt4::game::physics::GuestRam;

// 0x00498b28: shared texture preparation for models and HUD resources. Includes nested animation tables
// and the original old-pointer +0x28 path; verified independently by texture_relocation.
uint32_t TextureRelocate(const GuestRam& g, uint32_t texture);

// 0x004583d0(model) on guest RAM. Accepts is side-effect free; Relocate returns the model end (0x00458400's
// return value: model + model[+8]).
// Which original paths a dry run took (coverage of the rows; tools/gt4hybrid GT4_GATE_MODEL).
struct CarModelPaths { uint32_t half = 0, byte = 0, symbol = 0, obj498b28 = 0, obj498df8 = 0, oldPointer28 = 0; };
bool CarModelRelocateAccepts(const GuestRam& g, uint32_t model, std::string* why = nullptr, CarModelPaths* paths = nullptr);
uint32_t CarModelRelocate(const GuestRam& g, uint32_t model);

// 0x0038ffc8(carModel, pat) without the final store: 0x00458238(pat) (pat != 0) and 0x00452fa0(carModel + 0x18,
// colour, pat). `colour` = the value of RaceCarModel vf at +0x3c (caller's input). The caller sets carModel +0x166c.
void CarModelColourPatch(const GuestRam& g, uint32_t carModel, int32_t colour, uint32_t pat);

// 0x00454410(obj): relocation of one MDLS object (the same code CarModelRelocate runs per section); Accepts = dry run.
bool MdlsRelocateAccepts(const GuestRam& g, uint32_t obj, std::string* why = nullptr);
void MdlsRelocate(const GuestRam& g, uint32_t obj);
void BillboardRelocate(const GuestRam& g, uint32_t obj); // 00450310, BLBd course section
// 0x00454598(obj): instance size of a relocated MDLS object (cached at obj +0x36, signed halfword; computed and
// stored when <= 0): ((+0x20) + (+0x22) + n24) * 4 + 0x20 + 4 * max(+4 + +6 halfwords of the n24 / n26 entries of
// the tables +0x4c / +0x50), 16-bit arithmetic. Returned sign-extended.
uint32_t MdlsInstanceSize(const GuestRam& g, uint32_t obj);

}  // namespace gt4::game::setup
