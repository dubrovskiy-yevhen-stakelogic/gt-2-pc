#pragma once
// RaceProgressHost implementations of the arcade single race (DynamicsConductorSinglePlayer, vtable 0x00679ce8)
// and of the time trial (DynamicsConductorFreeRun, vtable 0x00685890), so that the progress evaluation 0x00358608
// (game/course/progress) runs natively against the original object graph: course queries through RaceCourse
// (conductor +0xcbd8), lap / sector / finish handlers (session_laps, session_finish), the ghost helpers
// 0x00359ad8 / 0x00359c10 / 0x00359b60 and the FreeRun sector handler 0x003f5780 (+0x0035e6b0).
// docs/research/race_session.md; verified end to end by gt4verify rows session_progress_sp / _freerun.
#include <cstdint>

#include "game/course/progress.h"
#include "game/race/session_finish.h"
#include "game/race/session_laps.h"

namespace gt4::game::race {

enum class ConductorKind { SinglePlayer, FreeRun, License };

// Calls the session host does not port (FreeRun first-crossing / lap handlers, ghost frame snapshot).
struct SessionHostExternals : SessionExternals {
    virtual void GhostSnapshot(uint32_t conductor, uint32_t record, uint32_t carIndex) = 0;   // 0x0035ab08
    virtual void FreeRunFirstCrossing(int32_t entry, int32_t time, int32_t rest, uint32_t frac) = 0;   // 0x003f59f8
    virtual void FreeRunLap(int32_t entry, int32_t lap, int32_t sum, int32_t time, int32_t delta, int32_t rest,
                            uint32_t frac) = 0;   // 0x003f5b80
};

// Entry fields read / written by 0x00358608.
course::RaceProgress LoadProgress(const GuestRam& ram, uint32_t entry);
void StoreProgress(const GuestRam& ram, uint32_t entry, const course::RaceProgress& p);

class SessionHost final : public course::RaceProgressHost, public FinishHost, public SessionEvents {
public:
    SessionHost(const GuestRam& ram, uint32_t conductor, ConductorKind kind, SessionHostExternals& ext);
    // The progress fields EvaluateProgress keeps in `p` live in the entry object in the original; every host call
    // that reads or writes the entry sees the current values (stored before, reloaded after the call).
    void Bind(course::RaceProgress* p, int entry) { live_ = p; liveEntry_ = ConductorEntry(conductor_, entry); }

    // course::RaceProgressHost
    uint32_t SectorSplit(uint8_t sector) override;
    uint32_t StartDistance() override;
    uint32_t GoalDistance() override;
    uint32_t Length() override;
    int32_t FrameBase() override;
    int32_t Time(int entry) override;
    uint32_t Query34() override;
    uint32_t Query3c() override;
    uint32_t Query44() override;
    int32_t Index4c(int entry, int which) override;
    void Checkpoint94(int entry, int32_t lap, uint32_t sector, int32_t time, int32_t delta) override;
    void Sector9c(int entry, int32_t lap, uint32_t sector, int32_t sum, int32_t time, int32_t delta) override;
    void FirstLineA4(uint32_t frac, int entry, int32_t time, int32_t rest) override;
    void LapAc(uint32_t frac, int entry, int32_t lap, int32_t sum, int32_t time, int32_t delta, int32_t rest) override;
    void StartLineB4(uint32_t frac, int entry, int32_t time, int32_t rest) override;
    uint32_t GoalLineBc(int entry, int32_t lap, int32_t sum, int32_t time, int32_t delta) override;
    uint32_t GhostEnabled() override;
    uint32_t GhostRecording() override;
    uint32_t GhostSplit(uint8_t index) override;
    void GhostMark(int entry, int32_t index, int32_t delta, uint32_t recording) override;
    void GhostRecord(uint32_t f12, uint32_t f13, uint32_t f14, int entry, int32_t index, int32_t rest) override;

    // FinishHost
    int32_t TotalLaps() override;
    // SessionEvents (used by RecordCheckpoint)
    void LapDiff(int entry, int32_t laps) override;
    void TimeDiffToLeader(int entry, int32_t delta) override;
    void TimeDiffToSecond(int leader, int32_t delta) override;
    int32_t SectorCount() override;

private:
    course::Runway CourseRunway(int32_t* layout) const;
    GuestRam ram_;
    uint32_t conductor_;
    ConductorKind kind_;
    SessionHostExternals& ext_;
    course::RaceProgress* live_ = nullptr;
    uint32_t liveEntry_ = 0;
    struct Sync {
        SessionHost& h;
        explicit Sync(SessionHost& host) : h(host) { if (h.live_) StoreProgress(h.ram_, h.liveEntry_, *h.live_); }
        ~Sync() { if (h.live_) *h.live_ = LoadProgress(h.ram_, h.liveEntry_); }
    };
};

} // namespace gt4::game::race
