#pragma once
// Race display events and lap records of CORE.GT4 US 1.01 (decision D2, bit for bit). The race object keeps an
// event list at race + 0xf4 that the display code consumes; the session code pushes typed, packed events into it.
//   0x003b76f0 push (evicting the highest type when the 256-entry list is full, 0x003b7498)
//   RaceDisplay*Event payload getters (vf02): LapTime 0x003a3330, CheckPoint 0x003a3408, Diff family 0x003a3520
//   0x0035df80 typed push (event id + entry), 0x0035e078 time-difference event, 0x0035e8e8 lap-difference event
//   0x003bba80 lap-time history, 0x003dd788 best-lap store, 0x0035e3c8 entry best lap.
// docs/research/race_session.md; verified by gt4verify rows session_*.
#include <cstdint>

#include "game/race/session_ram.h"

namespace gt4::game::race {

// Event list (at race + 0xf4): +0x8 + 8i {s16 type, s16 mode, u32 payload} x 256, +0x808 + type u8 count per
// type, +0x824 s32 used entries.
constexpr uint32_t kEventListOffset = 0xf4;

// Calls the original makes into code outside the session layer (interrupt guard, car state machine, replay
// recorder, ghost recorder). The natives call these at the same points; their implementations are other work.
struct SessionExternals {
    virtual ~SessionExternals() = default;
    virtual void EventListLock() {}                              // 0x00576100 (around 0x003b7498)
    virtual void EventListUnlock() {}                            // 0x00576140
    virtual void CarStateRetire(uint32_t entry) = 0;             // 0x00345520 (mode 1)
    virtual void CarStateMode2(uint32_t entry) = 0;              // 0x00345598 (mode 2)
    virtual void CarStateFinish(uint32_t entry) = 0;             // 0x003454a8 (mode 3)
    virtual void CarStateDefault(uint32_t entry) = 0;            // 0x003452f0 (other modes)
    virtual void CarControlReset(uint32_t entry) = 0;            // 0x003673d0-family: 0x004673d0(entry+0x14)
    virtual void CarControlSelect(uint32_t entry, uint32_t value) = 0;   // 0x00467148(entry+0x14, value)
    virtual void CarStartLine(uint32_t entry) = 0;               // 0x00345228 (first crossing, state 1)
};

// 0x003b76f0(list, type, payload, mode).
void PushEvent(const GuestRam& ram, uint32_t list, int32_t type, uint32_t payload, int32_t mode,
               SessionExternals& ext);

// Queue consumers. Output is a guest address (zero means no payload write).
// Entries beyond the new used count are deliberately left untouched, as in the original.
void RemoveEvent(const GuestRam& ram, uint32_t list, int32_t index, SessionExternals& ext); // 0x003b7498
void RemoveEventType(const GuestRam& ram, uint32_t list, int32_t type, SessionExternals& ext); // 0x003b7538
void AgeEvents(const GuestRam& ram, uint32_t list, SessionExternals& ext); // 0x003b75d8; zero lifetime persists
bool FindEvent(const GuestRam& ram, uint32_t list, int32_t type, uint32_t output, bool remove,
               SessionExternals& ext); // 0x003b7668
bool FindEventAt(const GuestRam& ram, uint32_t list, int32_t type, uint32_t output, int32_t index); // 0x003b77e0
// Typed HUD event virtuals and 003a3248. A mismatched selected entry restores only the entry field;
// decoded value fields remain changed, exactly as in the original.
int32_t DisplayEventType(const GuestRam& ram, uint32_t event);
void DecodeDisplayEvent(const GuestRam& ram, uint32_t event, uint32_t payload);
bool ReadDisplayEventAt(const GuestRam& ram, uint32_t event, uint32_t organization, int32_t index, uint32_t sp);

// Payload getters. `carry` = the caller's a2 register, merged by the original (it is the entry address at both
// call sites, 0x0035e428 and 0x0035e550).
uint32_t PayloadLapTime(int32_t index, int32_t lap, uint32_t carry);                         // 0x003a3330
uint32_t PayloadCheckPoint(int32_t index, int32_t value, int32_t extra, uint32_t carry);     // 0x003a3408
uint32_t PayloadDiff(int32_t index, int32_t value, uint32_t extra);                          // 0x003a3520
int32_t ClampTimeDiff(int32_t v);        // 0x003a35f0
uint32_t ClampGeneralTime(uint32_t v);   // 0x003a3660

// 0x0035df80(race, type, entry, mode): pushes {type, mode, payload = entry} unless race +0xdc (replay) is set or
// the entry (of conductor *(race+0x84)+0x70) has +0x736 set.
void PushTyped(const GuestRam& ram, uint32_t race, int32_t type, int32_t entry, int32_t mode, SessionExternals& ext);
// 0x0035e078(race, entry, delta): RaceDisplayTimeDiffEvent (type 0x11).
void PushTimeDiff(const GuestRam& ram, uint32_t race, int32_t entry, int32_t delta, SessionExternals& ext);
// 0x0035e8e8(conductor, entry, laps): RaceDisplayLapDiffEvent (type 0x12).
void PushLapDiff(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t laps, SessionExternals& ext);

void LapHistoryAdd(const GuestRam& ram, uint32_t history, uint32_t time);   // 0x003bba80
uint32_t BestLapStore(const GuestRam& ram, uint32_t slot, uint32_t time);   // 0x003dd788 (returns v0)
bool EntryBestLap(const GuestRam& ram, uint32_t entry, uint32_t time);      // 0x0035e3c8

// Split-time records in the entry-info object (info = (*(race+0x60)+8)[e]): +0x119c current splits (16 x u32) with
// the lap total at +0x11dc, +0x1158 the entry's best set (+0x1198 total); race +0x928 the session best set.
// 0x003c0c60(race, e, sector, time): current split; 0x003c0cc8(race, e, time, flag): lap total, best set of the
// entry (0x003b6a30 -> 0x003bb8c8) and, when flag, of the session. Returns are unused by the callers.
void SplitRecordSector(const GuestRam& ram, uint32_t race, int32_t entry, uint32_t sector, uint32_t time);
void SplitRecordLap(const GuestRam& ram, uint32_t race, int32_t entry, uint32_t time, uint32_t flag);

} // namespace gt4::game::race
