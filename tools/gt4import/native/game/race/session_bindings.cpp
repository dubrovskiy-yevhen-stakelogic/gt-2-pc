#include "game/race/session_bindings.h"
#include "game/race/session_dispatch.h"
#include "game/race/course_animation.h"
#include "game/race/display_messages.h"
#include "game/race/display_timing.h"
#include "game/physics/ai_driver.h"
#include "game/race/race_music.h"
#include "game/race/replay_transition.h"
#include "game/race/race_vf38.h"
#include <stdexcept>

namespace gt4::game::race {
namespace {
struct Bound final : DisplayEventExternals {
    GuestRam ram;
    uint32_t list;
    bool interrupts = true;
    RaceMusicExternals *music = nullptr;
    DisplayNoticeExternals *display = nullptr;
    uint32_t callSp = 0;
    Bound(GuestRam memory, uint32_t queue) : ram(memory), list(queue) {}
    void EventListLock() override {
        const bool saved = interrupts;
        interrupts = false;
        const uint32_t depth = ram.U32(list) + 1;
        ram.W32(list, depth);
        if (depth == 1)
            ram.W32(list + 4, saved ? 1 : 0);
    }
    void EventListUnlock() override {
        const uint32_t depth = ram.U32(list) - 1;
        ram.W32(list, depth);
        if (!depth && ram.U32(list + 4))
            interrupts = true;
    }
    void StartCountdown(uint32_t course, uint32_t seconds) override { StartCourseCountdown(ram, course, seconds); }
    [[noreturn]] static void Unexpected() { throw std::logic_error("Unbound race-start event callback"); }
    int64_t Call(uint32_t fn, std::initializer_list<uint32_t> args) override {
        const uint32_t *a = args.begin();
        switch (fn) {
        case 0x34c1c8:
            return static_cast<int32_t>(physics::ConductorGridOffset({ram.base}, a[0], static_cast<int32_t>(a[1])));
        case 0x3a1628:
            return ram.U32(a[0] + 0x20) < 2;
        case 0x3a0228:
            callSp -= 32;
            DisplayFinishEvent(ram, a[0], a[1], static_cast<int32_t>(a[2]), static_cast<int32_t>(a[3]), *this);
            callSp += 32;
            return 0;
        case 0x3bd330: // RaceLicenseDisplay::vf36: finish sound only in replay mode 2, then fade HUD
            if (ram.U32(a[0] + 0x20) == 2) PushEvent(ram, a[1] + kEventListOffset, 0x18, 0x14, 0, *this);
            PushEvent(ram, a[1] + kEventListOffset, 8, 0, 0, *this);
            DisplayEnvelopeFall(ram, a[0] + 0xbc, 0x3e800000);
            return 0;
        case 0x3bd4a0: // RaceLicenseDisplay::vf41 is empty.
        case 0x3bd498: // RaceLicenseDisplay::vf57 is empty.
        case 0x3bc528: // RaceLicense::vf79 is empty.
            return 0;
        case 0x3bd4a8:
            DisplayEnvelopeFall(ram, a[0] + 0x14d0, 0);
            DisplayEnvelopeFall(ram, a[0] + 0x15b0, 0);
            return 0;
        case 0x3a1488:
            if (!display)
                Unexpected();
            ShowRaceStartMessage(ram, a[0], *display);
            return 0;
        case 0x3a1568:
            if (!display)
                Unexpected();
            ShowRaceFinishMessage(ram, a[0], *display);
            return 0;
        case 0x3a13a0:
            if (!display)
                Unexpected();
            ShowOtherRaceStartMessage(ram, a[0], a[1], callSp, *display);
            return 0;
        case 0x39c6d0:
            if (!display)
                Unexpected();
            ShowRacePointsMessage(ram, a[0], callSp, *display);
            return 0;
        case 0x389d48:
            NotifyRaceStarted(ram, a[0], *this);
            return 0;
        case 0x33ccf0:
            RequestReplayExit(ram, a[0]);
            return 0;
        case 0x3bc530:
            if (!RequestLicenseExit(ram, a[0])) Unexpected();
            return 0;
        case 0x389d98:
            StoreExitTime(ram, a[0]);
            return 0;
        case 0x387328:
        case 0x38a1a8: {
            const uint32_t vt = ram.U32(a[0] + 100);
            if (ram.S16(vt + 0x2b8) || ram.U32(vt + 0x2bc) != 0x38aab0 || !ArcadeScheduleExit(ram, a[0], 6, 0, 0))
                Unexpected();
            return 0;
        }
        case 0x38a1e8: {
            const uint32_t vt = ram.U32(a[0] + 100), org = ram.U32(a[0] + 0x6c);
            if (ram.S16(vt + 0x310) || ram.U32(vt + 0x314) != 0x38a3a8)
                Unexpected();
            if (!ram.U8(org + 0x96c)) {
                if (!setup::RacePointsAccepts({ram.base}, org, 0, true))
                    Unexpected();
                setup::RacePoints({ram.base}, org, 0, true);
            }
            return 0;
        }
        case 0x33d568:
        case 0x33d890:
        case 0x33d8b0:
        case 0x33d8d0:
            if (!music)
                Unexpected();
            return music->Call(fn, args);
        case 0x3bbeb8: // License BGM ignores start requests during demonstration mode.
            if (ram.U32(a[0] + 0x11e8)) return 0;
            if (!music) Unexpected();
            if (a[1] == 12) {
                const uint32_t slot = ram.U32(a[0] + 4) + 0x40;
                if (ram.U32(slot + 4) != 0x33d8d0) Unexpected();
                return music->Call(0x33d8d0, {a[0] + static_cast<uint32_t>(ram.S16(slot))});
            }
            return music->Call(0x33d568, args);
        default:
            Unexpected();
        }
    }
    void CarStateRetire(uint32_t) override { Unexpected(); }
    void CarStateMode2(uint32_t) override { Unexpected(); }
    void CarStateFinish(uint32_t) override { Unexpected(); }
    void CarStateDefault(uint32_t) override { Unexpected(); }
    void CarControlReset(uint32_t) override { Unexpected(); }
    void CarControlSelect(uint32_t, uint32_t) override { Unexpected(); }
    void CarStartLine(uint32_t) override { Unexpected(); }
};
} // namespace
bool StartRaceEventsNative(const GuestRam &ram, uint32_t organization) {
    const uint32_t list = organization + kEventListOffset;
    if (ram.U32(list))
        return false;
    Bound ext(ram, list);
    StartRaceEvents(ram, organization, ext);
    return true;
}
void EndDisplayEventsNative(const GuestRam &ram, uint32_t organization, const std::function<void(uint32_t)> &sound) {
    const uint32_t list = organization + kEventListOffset;
    if (ram.U32(list)) throw std::logic_error("Contended display end-event queue");
    Bound ext(ram, list);
    for (uint32_t type : {10u, 13u, 14u, 15u, 16u, 17u, 18u, 19u, 20u, 21u, 25u, 26u})
        RemoveEventType(ram, list, static_cast<int32_t>(type), ext);
    constexpr uint32_t sounds[] = {0x27, 0x28, 0x30};
    for (uint32_t i = 0; i < 3; ++i)
        if (ram.U8(0x621514 + i)) {
            ram.W8(0x621514 + i, 0);
            sound(sounds[i]);
        }
}
bool DispatchRaceEventsNative(const GuestRam &ram, uint32_t race, uint32_t sp, RaceMusicExternals &music) {
    const uint32_t list = ram.U32(race + 0x6c) + kEventListOffset;
    if (ram.U32(list))
        throw std::logic_error("Contended native race event queue");
    Bound ext(ram, list);
    ext.music = &music;
    return DispatchRaceEvents(ram, race, sp, ext);
}
void DispatchDisplayEventsNative(const GuestRam &ram, uint32_t display, uint32_t sp,
                                 DisplayNoticeExternals &resources) {
    const uint32_t list = ram.U32(display + 4) + kEventListOffset;
    if (ram.U32(list))
        throw std::logic_error("Contended native display event queue");
    Bound ext(ram, list);
    ext.display = &resources;
    ext.callSp = sp - 96;
    DispatchDisplayEvents(ram, display, sp, ext);
}
void PushDisplayInformationNative(const GuestRam &ram, uint32_t display) {
    if (ram.U32(display + 0x20) >= 2 || !ram.U8(display + 0x37))
        return;
    const uint32_t org = ram.U32(display + 4), list = org + kEventListOffset;
    if (ram.U32(list))
        throw std::logic_error("Contended display information queue");
    // 003a3810 keeps the incoming a1 high bytes. Its caller 003a3148 still carries org there.
    Bound ext(ram, list);
    PushEvent(ram, list, 20, (org & 0xffffff00) | 0x40, 2, ext);
}
} // namespace gt4::game::race
