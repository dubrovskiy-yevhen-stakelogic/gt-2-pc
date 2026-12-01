#pragma once
// RaceBase::vf38 0x00387fb0(race, mode) of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2): the
// race-state part of the race start, composed natively from the disassembly (body order kept). Ported: the body
// stores, 0x003dec40, 0x00387cf0, 0x00387e28, 0x00389d30, 0x003c0190 (0x003c12b0, 0x003b7470, 0x003c00b8),
// vf70 0x003d5eb0 + 0x00426bc0, 0x0034d418 (0x0035e108 with 0x00447778 / 0x004477d0 / 0x00447828), RaceArcade vf92
// 0x00387348 (0x00447550, tyre categories 0x004462e0 / 0x00446320, PartsInformation 0x00449d58 / 0x00449d78), per car
// 0x003b6ae8, course 0x00394ed8 (resident pack only) and 0x00395078 (RaceSpec 0x00446f90 / 0x00447238 / 0x00447730,
// path 0x00397868, file 0x00407348 = free 0x00407470 + FileGroup load + relocation 0x004074f0), vf52 0x00388e00
// (0x004486d8), 0x00397c38, vf39 0x00388790 (0x003c0770, vf28 0x0034d490 = CondVf28, 0x003c0310, vf72 0x003d5ec0 /
// 0x00389628, 0x003481c8), conductor vf10 0x003475b8, 0x00360458 + 0x003922b0.
// Skipped (display / model / loader-flush code, kVf38Skipped): their stores are not race state; the read check in
// docs/research/game_shell.md section 5 shows that no native port reads them. Their SpecDB accesses change the row
// caches that native ports read later, so those accesses are replayed in place: 0x003b5358 / 0x003b5988
// (0x004454d0 -> 0x004458d0 row search), 0x003b5c08
// (0x003b5a20: tyre category + 0x00447550). Heap calls (free 0x00575da0, loader allocation 0x00578cf0) are replayed
// with the original's sizes and journaled.
// Car models (step 8, docs/research/game_shell.md section 6): 0x003b5358 and 0x003b5988 are ported (model file into a
// chunk of the pool 0x00621f58 + relocation, .pat colour patch; car_model.h); at a later start they find the model
// loaded (+0x18 / +0x166c set) and store only entry +0x288c. The loader flush 0x0044ce00 (0x004af3e8: lock + unlock
// of the loader object 0x008463b0 through its vtable +0x14 / +0x24, i.e. a wait for the loader thread) has no native
// counterpart: the native loads are synchronous. CarNames 0x003b4d80 is fully native, including both table-39
// lookups, localized display names and the model/ready fields (car_names.h; 216 full RAM oracle cases).
// The list below is the remaining set of callees the original-side setup tool masks.
// The whole call runs on a copy of guest RAM; any refused step leaves guest RAM untouched.
#include <cstdint>
#include <string>

#include "game/race/race_car_files.h"

namespace gt4::game::setup {

// Display / model / loader-flush callees whose stores the original-side setup gate masks.
inline constexpr uint32_t kVf38Skipped[] = {
    0x003b4e88u, 0x005f6fe8u, 0x003b5358u, 0x00391e50u, 0x00391e80u, 0x00391ca8u, 0x003b5d90u,
    0x0044ce00u, 0x00462e18u, 0x003b53d8u, 0x003b5ca0u, 0x003b5c08u, 0x003b5d00u, 0x003b5438u,
    0x003b5988u, 0x00394d48u, 0x00391a60u, 0x00391d28u, 0x00391d98u, 0x003921a8u};

// Pieces (each has capture / synthetic rows in gt4verify, cap_vf38_* / syn_vf38_*):
// 0x0035e108(dst, row): 128-byte race-settings record from the race spec row (0x00447778 / 0x004477d0 / 0x00447828).
void RaceSettingsRecord(const GuestRam& g, uint32_t dst, uint32_t row);
// 0x003c0190(info): lap clock 0x003c12b0 (+0x88), event queue 0x003b7470 (+0xf4), start fields, 0x003c00b8 countdown.
void RaceInfoReset(const GuestRam& g, uint32_t info);
// 0x003b6fd0(list): cars into the doubly linked list list +0x14 / +0x18 ordered by the signed byte +0x5b3 of their
// conductor car entry (word car +0x18); links car +0xc (previous) / +0x10 (next).
void CarOrderList(const GuestRam& g, uint32_t list);
// 0x003c0310(org): order list, consume result/reset events, update time/lap gaps.
// Single-threaded native binding; refuses an already locked queue before writing.
bool RaceEventUpdate(const GuestRam& g, uint32_t org, uint32_t sp);
// Difficulty points with native SpecDB lookups and RaceBase mode query; rejects unknown virtual targets
// or unavailable car rows before any mutation. Store applies the original winner/distance gates.
bool RacePointsAccepts(const GuestRam& g, uint32_t org, uint32_t player, bool store);
uint32_t RacePoints(const GuestRam& g, uint32_t org, uint32_t player, bool store);
// 0x003922b0(flags): display flag bytes 0x0088f2c0..0x0088f2ca.
void DisplayFlags(const GuestRam& g, uint32_t flags);
// 0x00397c38(p): default 1.0 for the zero scale floats p +6048 / +6068.. and p +3744 = 1.0 (EE compares).
void CourseScaleDefaults(const GuestRam& g, uint32_t p);
// 0x004454d0(p): variant byte p +0x18 (-1 -> 0) and the row search 0x004458d0 (SpecDB row cache accesses).
void SpecVariantSearch(const GuestRam& g, uint32_t p);
// The same search; true when 0x004458d0 found the row (returns 1), `word8` = its word +8 (0x004454d0's result, the
// model name index). False: the original returns a word of an uninitialised stack buffer.
bool SpecVariantRow(const GuestRam& g, uint32_t p, uint32_t* word8);
// The race's vf92 (vtable +0x2e0): RaceArcade::vf92 0x00387348(race): tyre categories per car; the tyre parts file
// branch (car +0x165 set, e.g. the first race start, or a course kind override) needs `read` (car files from the disc).
// RaceGTmode::vf92 0x003ee3c8: only the course kind override (dirt / snow), without the +0x165 flag.
bool RaceArcadeVf92Accepts(const GuestRam& g, uint32_t race, const VolReader* read = nullptr);
void RaceArcadeVf92(const GuestRam& g, uint32_t race, HeapJournal* journal, const VolReader* read = nullptr);
// 0x003c0770(info, race): per car word +0x343c = RaceArcade::vf72(race, word +0x198) and the 0x00346b70 reset.
bool RaceInfoCarsAccepts(const GuestRam& g, uint32_t info, uint32_t race);
void RaceInfoCars(const GuestRam& g, uint32_t info, uint32_t race);

// 0x00387fb0(race, mode) with the entry stack pointer `sp`. False (guest RAM unchanged, `why` set) when a step is not
// supported; heap calls are appended to `journal` only on success.
bool RaceVf38(const GuestRam& g, uint32_t race, uint32_t mode, uint32_t sp, const VolReader& read, HeapJournal* journal,
              std::string* why);

// The race model file of a car entry as 0x003b5358 builds it ("car/lod/<label>" or "car/open/..." when entry
// +0x288c): variation row search (SpecDB row cache accesses: run it on a scratch copy) + 0x004541e0 label.
bool EntryCarModelPath(const GuestRam& g, uint32_t entry, std::string* path);

} // namespace gt4::game::setup
