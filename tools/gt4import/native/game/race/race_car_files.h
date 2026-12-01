#pragma once
// Car file part of the race start (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2):
// 0x0035c4d8(cond), the first call of DynamicsConductor::vf27 0x0034cd60. Per car it loads the SpecDB car file
// "<SpecDB path>CARS/<car key %016lX>" (0x00449e10: PDISTD FileGroup 0x004ae230 on the loader thread, buffer from
// the main heap: memalign(128, TOC record size field) via 0x004ac430), reads the front / rear tyre categories (0x004462e0 /
// 0x00446320), stores the tyre-row keys of each category range (0x0044a048 tables 25 / 26) into the conductor and
// frees the buffer (0x0044a2a8). Natively the file comes from the disc image and the heap calls are replayed with
// the same sizes, alignment and order; every heap call is recorded in a journal. Verified by the machine-level row
// mach_setup_car_files (docs/research/game_shell.md).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "game/physics/ai_guest.h"

namespace gt4::game::setup {

using gt4::game::physics::GuestRam;

// Volume file reader: path inside GT4.VOL (as printed by the game, without device prefix) -> contents (inflated for
// PDI-deflated entries) and `entrySize`, the size field of the file's RoFS TOC record (+13 for kind 2 compressed,
// +9 for kind 1 plain; docs/formats/volumes.md). False when the file is absent. The original allocates exactly
// that field: 0x004b2a80 decodes the record (word 7 = +13 / +9), FileDeviceRo2 vf28 0x004b1f90 stores it as stat
// word 2, FileDevicePipe vf12 0x004b0b48 copies the stat to file object +0x84.., so +0x8c = the field, and
// 0x004ad048 passes file +0x8c (stream +0x34 is 0 after FileObjectDefault reset 0x004afdc8) to 0x004ac430 =
// memalign(0x80, size) (docs/research/game_shell.md section 5).
using VolReader = std::function<bool(const std::string& path, std::vector<uint8_t>* out, uint32_t* entrySize)>;

struct HeapEvent {
    bool alloc = false;
    uint32_t heap = 0, size = 0, align = 0, result = 0;   // free: result = the freed pointer
    uint32_t caller = 0;                                  // return address of the original's 0x005725a8 / 0x00572930 call
};
using HeapJournal = std::vector<HeapEvent>;

// Side-effect free: the whole call succeeds (files present, SpecDB rows present, heap lock free, allocations
// succeed - checked by a dry run on a copy of guest RAM).
bool CarFilesAccepts(const GuestRam& g, uint32_t cond, const VolReader& read, std::string* why = nullptr);
// 0x0035c4d8. Returns false (with guest RAM possibly written) only when CarFilesAccepts would have refused.
bool CarFiles(const GuestRam& g, uint32_t cond, const VolReader& read, HeapJournal* journal);

// Pieces shared with RaceArcade::vf92 (race_vf38.cpp): 0x0044a048(ctx, table, idx) on a loaded car file at `buf`
// (-1 when absent; table 31 -> 0x1f00000000) and the car file path of 0x00449e10 ("<SpecDB path>CARS/<key %016lX>").
uint64_t CarFileTyreKey(const GuestRam& g, uint32_t buf, int64_t table, int64_t idx);
std::string CarFilePath(const GuestRam& g, uint64_t key);

} // namespace gt4::game::setup
