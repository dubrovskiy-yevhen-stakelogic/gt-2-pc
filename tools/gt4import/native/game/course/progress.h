#pragma once
// Native race-progress evaluation of CORE.GT4 US 1.01 (decision D2, bit for bit): the per-entry lap / sector /
// start-line / goal-line logic 0x00358608 and the course-side accessors it relies on (DynamicsConductor vf38 /
// vf39 / vf42 / vf43 -> 0x00395528 / 0x00395588 / 0x00395420 / 0x00395498). Format and field meanings:
// docs/formats/crs.md ("Race progress"). Verified in the oracle by gt4verify rows crs_progress / crs_sectors.
#include <cstdint>

#include "game/course/runway.h"

namespace gt4::game::course {

// Course queries with the RaceCourse event-layout selection (RaceCourse +0xb0; < 0 = main layout).
uint32_t CourseStartDistance(const Runway& r, int32_t layout);          // 0x00395528 (raw float)
uint32_t CourseGoalDistance(const Runway& r, int32_t layout);           // 0x00395588
uint32_t CourseSplitListCount(const Runway& r, int32_t layout, int32_t list);  // 0x00395420 (count of list)
uint32_t CourseSplit(const Runway& r, int32_t layout, int32_t index, int32_t list);  // 0x00395498 (raw float)
int32_t CourseSectorCount(const Runway& r, int32_t layout);             // DynamicsConductor vf42 0x0034c250
uint32_t CourseSectorSplit(const Runway& r, int32_t layout, int32_t sector);  // vf43 0x0034c288 (-1.0 past last)
uint32_t CourseLength(const Runway& r);                                 // 0x00395400

// The race-progress fields of one entry (offsets in the DynamicsConductor entry, stride 0x10a0 from
// conductor + 0x6698, see 0x0034c190).
struct RaceProgress {
    uint32_t distance;     // +0x5a8 f32 course distance this frame (input)
    int16_t lap;           // +0x5b0 laps started (0 = before the first crossing)
    uint8_t sector;        // +0x5b2 next sector split to cross
    uint8_t reverseLaps;   // +0x5b4 crossings of the line backwards still to undo (capped at 250)
    uint8_t frozen;        // +0x5b6 non-zero: no lap / sector events
    uint8_t ghostSplit;    // +0x5b8 next ghost split (list 1)
    uint32_t ghostMask;    // +0x568 FUN_00359af0 requires the high half to be 0
    uint8_t flag6c5;       // +0x6c5 cleared on every forward lap crossing
    int32_t timeOffset;    // +0x718 subtracted from event times
    uint32_t speed;        // +0x754 f32 (distance delta) * 60
    uint8_t startState;    // +0x75f 1 = waiting for the start line (event layout start), 2 = passed
    uint32_t odometer;     // +0x99c f32 accumulated lap lengths (+- course length per wrap)
};

// Everything 0x00358608 obtains through the DynamicsConductor vtable (+0x10140) or other objects.
class RaceProgressHost {
public:
    virtual ~RaceProgressHost() = default;
    virtual uint32_t SectorSplit(uint8_t sector) = 0;   // vt 0x15c (vf43)
    virtual uint32_t StartDistance() = 0;               // vt 0x134 (vf38)
    virtual uint32_t GoalDistance() = 0;                // vt 0x13c (vf39)
    virtual uint32_t Length() = 0;                      // 0x0034c230
    virtual int32_t FrameBase() = 0;                    // conductor +0xf898
    virtual int32_t Time(int entry) = 0;                // vt 0x84
    virtual uint32_t Query34() = 0;                     // vt 0x34
    virtual uint32_t Query3c() = 0;                     // vt 0x3c
    virtual uint32_t Query44() = 0;                     // vt 0x44
    virtual int32_t Index4c(int entry, int which) = 0;  // vt 0x4c (a1 = entry object)
    virtual void Checkpoint94(int entry, int32_t lap, uint32_t sector, int32_t time, int32_t delta) = 0;
    virtual void Sector9c(int entry, int32_t lap, uint32_t sector, int32_t sum, int32_t time, int32_t delta) = 0;
    virtual void FirstLineA4(uint32_t frac, int entry, int32_t time, int32_t rest) = 0;
    virtual void LapAc(uint32_t frac, int entry, int32_t lap, int32_t sum, int32_t time, int32_t delta,
                       int32_t rest) = 0;
    virtual void StartLineB4(uint32_t frac, int entry, int32_t time, int32_t rest) = 0;
    virtual uint32_t GoalLineBc(int entry, int32_t lap, int32_t sum, int32_t time, int32_t delta) = 0;
    // race object (*conductor) +0xe0 / +0xe4 and the ghost helpers 0x00359ad8 / 0x00359c10 / 0x00359b60
    virtual uint32_t GhostEnabled() = 0;    // +0xe0
    virtual uint32_t GhostRecording() = 0;  // +0xe4
    virtual uint32_t GhostSplit(uint8_t index) = 0;
    virtual void GhostMark(int entry, int32_t index, int32_t delta, uint32_t recording) = 0;
    virtual void GhostRecord(uint32_t f12, uint32_t f13, uint32_t f14, int entry, int32_t index, int32_t rest) = 0;
};

// 0x00358608(f12 = previous distance, a0 = conductor, a1 = entry). Returns v0 (1 = line wrapped / big jump).
uint32_t EvaluateProgress(uint32_t previous, int entry, RaceProgress* p, RaceProgressHost& host);

} // namespace gt4::game::course
