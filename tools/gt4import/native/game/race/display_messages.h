#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/session_ram.h"
#include <initializer_list>
#include <stdexcept>
namespace gt4::game::race {
struct DisplayFormatArgument {
    uint32_t value;
    bool stringArgument;
};
struct DisplayMessageExternals {
    virtual ~DisplayMessageExternals() = default;
    virtual uint32_t LookupPicture(uint32_t name) = 0; // 003a1e10, display asset database
};
struct DisplayNoticeExternals : DisplayMessageExternals {
    virtual void Format(uint32_t destination, uint32_t format, uint32_t argument, bool stringArgument) = 0;
    virtual void FormatFields(uint32_t, uint32_t, std::initializer_list<DisplayFormatArgument>) {
        throw std::logic_error("Display multiple-field formatting is not bound");
    }
};
void ConstructDisplayObject(const GuestRam &ram, uint32_t object);                                 // 003aeba8
void ConstructDisplayBlink(const GuestRam &ram, uint32_t object);                                  // 003a9608
void StepDisplayBlink(const GuestRam &ram, uint32_t object, uint32_t dt);                          // 003a9640
void SetDisplayBlinkPeriod(const GuestRam &ram, uint32_t object, uint32_t period, uint32_t duty);  // 003a96f8
void SetDisplayBlinkRates(const GuestRam &ram, uint32_t object, uint32_t rise, uint32_t fall);     // 003a9708
void SetDisplayBlinkRepeat(const GuestRam &ram, uint32_t object, uint32_t repeat, uint32_t on);    // 003a9738
void ConstructDisplayPanel(const GuestRam &ram, uint32_t panel, DisplayMessageExternals &ext);     // 003a49a0
void ConstructDisplayQueue(const GuestRam &ram, uint32_t queue, DisplayMessageExternals &ext);     // 003a4e68
void SetDisplayPanelStyle(const GuestRam &ram, uint32_t panel, uint32_t name, uint32_t flag);      // 003a4d80
void SetDisplayQueueStyle(const GuestRam &ram, uint32_t queue, uint32_t name, uint32_t flag);      // 003a5268
void ScheduleDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t duration, uint32_t delay); // 003a4e00
void ShowDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t text, uint32_t duration, uint32_t delay,
                      DisplayMessageExternals &ext);                                       // 003a4cf0
void ResetDisplayPanel(const GuestRam &ram, uint32_t panel, DisplayMessageExternals &ext); // 003a4da0
void FadeDisplayPanel(const GuestRam &ram, uint32_t panel, uint32_t duration);             // 003a4e48
void ClearDisplayQueue(const GuestRam &ram, uint32_t queue, uint32_t duration,
                       DisplayMessageExternals &ext); // 003a4f00
void QueueDisplayMessage(const GuestRam &ram, uint32_t queue, uint32_t text, uint32_t duration, uint32_t spacing,
                         uint32_t rise, uint32_t fall, DisplayMessageExternals &ext);            // 003a50d0
void StartDisplayTimer(const GuestRam &ram, uint32_t display, uint32_t duration);                // 003a0d10
void StartDisplayLapTimers(const GuestRam &ram, uint32_t display, uint32_t duration);            // 003a0d78
void ShowRaceStartMessage(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext);  // 003a1488
void ShowRaceFinishMessage(const GuestRam &ram, uint32_t display, DisplayMessageExternals &ext); // 003a1568
bool DisplayRacePointsEnabled(const GuestRam &ram, uint32_t display); // 0039c4c8, Arcade mode virtual bound
void ShowOtherRaceStartMessage(const GuestRam &ram, uint32_t display, uint32_t entry, uint32_t sp,
                               DisplayNoticeExternals &ext); // 003a13a0
void ShowRacePointsMessage(const GuestRam &ram, uint32_t display, uint32_t sp,
                           DisplayNoticeExternals &ext); // 0039c6d0
} // namespace gt4::game::race
