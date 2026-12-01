#pragma once
// Race-session lap / sector bookkeeping of CORE.GT4 US 1.01, ported bit for bit (decision D2):
//   0x003578b0 DynamicsConductor*::vf18 (SinglePlayer / Battle / Mission slot 0x94): checkpoint (sector line)
//              crossing record - sector times, bests, per-sector crossing order;
//   0x00359238 per-frame lap report (DynamicsConductor*::vf01 SinglePlayer / Battle / Mission): walks the new
//              crossings and emits the time-difference events.
// Layout and meaning: docs/research/race_session.md. Verified by gt4verify rows session_checkpoint /
// session_lap_report.
#include <cstdint>

#include "game/race/session_ram.h"

namespace gt4::game::race {

// Conductor tables (offsets from the conductor):
//   +0xd60c + 4e        u32 time of entry e's previous crossing
//   +0xd624 + 4(16e+s)  u32 time since the previous crossing, entry e, sector s
//   +0xd7a4 + 4(16e+s)  u32 best such time;  +0xd924 + 2(16e+s) s16 lap of that best
//   +0xd3ec + 2s        s16 leading lap at sector line s
//   +0xd40c + s         s8 crossings recorded at sector s in the leading lap;  +0xd44c + s s8 already reported
//   +0xcdec + 4(6s+k)   u32 k-th crossing time at sector s (sorted);  +0xd48c + 6s + k u8 entry of that crossing
struct SessionEvents {
    virtual ~SessionEvents() = default;
    virtual void LapDiff(int entry, int32_t laps) = 0;                     // 0x0035e8e8 (RaceDisplayLapDiffEvent)
    virtual void TimeDiffToLeader(int entry, int32_t delta) = 0;          // 0x0035e8d0 -> 0x0035e078
    virtual void TimeDiffToSecond(int leader, int32_t delta) = 0;         // 0x0035e8b8 -> 0x0035e078
    virtual int32_t SectorCount() = 0;                                    // vt 0x154 (vf42)
};

// 0x003578b0(conductor, entry, lap, sector, time).
void RecordCheckpoint(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t sector,
                      uint32_t time, SessionEvents& events);

// 0x00359238(conductor).
void LapReport(const GuestRam& ram, uint32_t conductor, SessionEvents& events);

} // namespace gt4::game::race
