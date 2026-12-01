#include "game/race/display_start.h"
#include "game/race/display_timing.h"
#include "game/race/session_bindings.h"
#include "game/race/race_vf38.h"
#include "game/strobe/asset.h"
#include "game/race/race_carparams.h"
#include "game/physics/carparams_init.h"
#include "game/heap/heap.h"
#include "ee/fpu.h"
#include <stdexcept>
namespace gt4::game::race {
namespace {
uint64_t Key(const GuestRam &ram, uint32_t address) {
    return uint64_t(ram.U32(address)) | (uint64_t(ram.U32(address + 4)) << 32);
}
uint32_t TyreDescription(const GuestRam &ram, uint32_t category, uint32_t sp, DisplayNoticeExternals &ext) {
    if (static_cast<int32_t>(category) < 0 || category >= 13)
        return 0x6a2370;
    ext.Format(sp - 0x30, 0x6a2378, category, false);
    const uint32_t page = ram.U32(0x621888);
    const uint32_t text = page ? strobe::TextTableLookup(ram, page, sp - 0x30) : 0;
    return text ? text : 0x6a2388;
}
uint32_t RaceDescriptionKey(const GuestRam &ram, uint32_t race, uint32_t output) {
    const uint32_t vt = ram.U32(race + 100);
    if (ram.U32(vt + 0x30c) != 0x38a328)
        throw std::logic_error("Unbound vehicle preview race description virtual");
    race += static_cast<uint32_t>(ram.S16(vt + 0x308));
    ram.W32(output, 0xffffffff);
    const uint32_t inner = ram.U32(race + 100);
    if (ram.U32(inner + 0x2fc) != 0x5f6980)
        throw std::logic_error("Unbound vehicle preview race kind virtual");
    const uint32_t kind = ram.U32(race + static_cast<uint32_t>(ram.S16(inner + 0x2f8)) + 0xd68);
    const uint32_t data = ram.U32(0x844340), count = ram.U32(0x844344);
    for (uint32_t i = 0; i < count; ++i)
        if (ram.U32(data + i * 8) == kind)
            return ram.U32(data + i * 8 + 4);
    return 0;
}
} // namespace
void ShowDisplayVehiclePreview(const GuestRam &ram, uint32_t display, uint32_t sp, uint32_t delay, uint32_t duration,
                               uint32_t rise, uint32_t fall, DisplayNoticeExternals &ext) {
    if (ram.origin || ram.journal || !setup::RaceCarParamsAccepts({ram.base}) ||
        !heap::HeapLockFree({ram.base}, heap::kMainHeap))
        throw std::logic_error("Unsupported vehicle preview memory/SpecDB/heap state");
    const uint32_t frame = sp - 0x1f0, org = ram.U32(display + 4), list = ram.U32(org + 0x60);
    const uint32_t entry = ram.U32(ram.U32(list + 8) + static_cast<uint32_t>(ram.S8(display + 0x2f)) * 4),
                   car = entry + 0x20, race = ram.U32(org + 0x84);
    const auto panel = [&](uint32_t address, uint32_t style, uint32_t y, uint32_t text) {
        SetDisplayPanelStyle(ram, address, style, 1);
        ram.W32(address + 0x18, rise);
        ram.W32(address + 0x1c, fall);
        ram.W32(address + 0x20, 0x80c8c8c8);
        ram.W16(address + 4, 320);
        ram.W16(address + 6, static_cast<uint16_t>(y));
        ShowDisplayPanel(ram, address, text, duration, delay, ext);
    };
    panel(display + 0x267c, 0x6a0540, 220, entry + 0x348c);
    ram.W8(frame, 0);
    const setup::GuestSpecSource db({ram.base});
    std::vector<uint8_t> row(0x10000);
    uint64_t key = Key(ram, car);
    bool found = true;
    if (static_cast<int64_t>(key) >> 32 == 0x26) {
        found = db.Fetch(key, row.data()) != 0;
        if (found)
            std::memcpy(&key, row.data(), sizeof key);
    }
    if (!found || !db.Fetch(key, row.data()))
        throw std::logic_error("Vehicle preview car row absent; stack-residue path not bound");
    ram.WBlock(frame + 0x80, row.data(), 24);
    const uint32_t object = frame + 0xa0;
    ram.W32(object + 8, 0x67a048);
    const uint32_t work = heap::HeapAlloc({ram.base}, heap::kMainHeap, 0x1800, 16);
    if (!work)
        throw std::runtime_error("Vehicle preview heap exhausted");
    ram.W8(object + 4, 0);
    ram.W32(object, work);
    carparams::BuildFrame build;
    const uint32_t bsp = frame - 64 - 64 - 256;
    std::memcpy(build.frame, ram.Ptr(bsp), sizeof build.frame);
    std::memcpy(build.sub, ram.Ptr(bsp - sizeof build.sub), sizeof build.sub);
    carparams::SetupCar({ram.base}, work, ram.Ptr(car), db, build, 0);
    std::memcpy(ram.Ptr(bsp), build.frame, sizeof build.frame);
    std::memcpy(ram.Ptr(bsp - sizeof build.sub), build.sub, sizeof build.sub);
    uint32_t power = 0;
    const uint32_t unit = ram.U32(0x6244dc);
    if (!(ram.U8(frame + 0x92) & 8)) {
        ram.W32(frame + 0xb0, ram.U16(work + 0x1708));
        power = ram.U32(work + 0x1700);
        if (unit == 1 || unit == 2)
            power = ee::FpuMul(power, 0x3f7c76f2, nullptr);
        else if (unit == 4)
            power = ee::FpuMul(power, 0x3f3c49ba, nullptr);
    }
    constexpr uint32_t unitNames[] = {0x6ad370, 0x6ad378, 0x6ad380, 0x6ad388, 0x6ad398, 0x6ad390, 0x6ad3a0};
    const uint32_t unitName = unit < 7 ? unitNames[unit] : 0x6ad3a8;
    if (ee::FpuLt(0, power))
        ext.FormatFields(frame + 0xc0, 0x6a0580, {{ee::FpuCvtWS(power), false}, {unitName, true}});
    else
        ext.Format(frame + 0xc0, 0x6a0588, unitName, true);
    uint32_t tyres[2];
    for (uint32_t i = 0; i < 2; ++i) {
        const uint64_t tyreKey = Key(ram, car + (i ? 0x68 : 0x60));
        uint32_t category = 0xffffffff;
        if (tyreKey != ~uint64_t(0)) {
            if (!db.Fetch(tyreKey, row.data()))
                throw std::logic_error("Vehicle preview tyre row absent; stack-residue path not bound");
            category = row[i ? 56 : 58];
        }
        tyres[i] = TyreDescription(ram, category, frame, ext);
    }
    ext.FormatFields(frame + 0xe0, 0x6a0590, {{tyres[0], true}, {tyres[1], true}});
    ram.W32(frame + 0xb0, 0xffffffff);
    ram.W16(frame + 0x100, ram.U16(0x6a0598));
    const uint32_t description = RaceDescriptionKey(ram, race, frame + 0xb0), page = ram.U32(0x621888);
    const uint32_t text = description && page ? strobe::TextTableLookup(ram, page, description) : 0;
    if (text) {
        if (ram.S32(frame + 0xb0) < 1) {
            uint32_t n = 0;
            do {
                ram.W8(frame + 0x100 + n, ram.U8(text + n));
            } while (ram.U8(text + n++));
        } else
            ext.FormatFields(frame + 0x100, 0x6a05a0, {{text, true}, {ram.U32(frame + 0xb0), false}});
    }
    const uint32_t format = page ? strobe::TextTableLookup(ram, page, 0x6a05a8) : 0;
    if (format)
        ext.FormatFields(frame, format, {{frame + 0xc0, true}, {frame + 0xe0, true}, {frame + 0x100, true}});
    ram.W32(object + 8, 0x67a048);
    heap::HeapFree({ram.base}, heap::kMainHeap, work);
    ram.W8(object + 4, 0);
    panel(display + 0x27cc, 0x6a05b8, 260, frame);
}
void ShowDisplayNotification(const GuestRam &ram, uint32_t display, uint32_t text, uint32_t duration,
                             DisplayMessageExternals &ext) {
    if (!text)
        return;
    const uint32_t panel = display + 0x291c;
    ResetDisplayPanel(ram, panel, ext);
    ShowDisplayPanel(ram, panel, text, 0, 0, ext);
    ram.W32(panel + 0x1c, 0x3e800000);
    ram.W32(panel + 0x18, 0x3e800000);
    ScheduleDisplayPanel(ram, panel, duration, 0);
    if (!ram.U32(display + 0x4c)) {
        ClearDisplayQueue(ram, display + 0x2f2c, 0x3dcccccc, ext);
        QueueDisplayMessage(ram, display + 0x2f2c, text, duration, 0x3dcccccc, 0x3e4ccccc, 0x3e4ccccc, ext);
    }
}
void StartRaceDisplay(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayNoticeExternals &ext) {
    const uint32_t mode = ram.U32(display + 0x20);
    uint32_t vt = ram.U32(display), slot = !mode ? 0xe8 : mode == 1 ? 0xf8 : mode == 4 ? 0x100 : 0xf0;
    const uint32_t firstFrameFunction = !mode ? 0x39be08 : mode == 1 ? 0x39bea8 : mode == 4 ? 0x39c028 : 0x39bec8;
    if (ram.U32(vt + slot + 4) != firstFrameFunction)
        throw std::logic_error("Unbound first display frame virtual");
    const uint32_t target = display + static_cast<uint32_t>(ram.S16(vt + slot));
    bool longIntro = false;
    if (!mode) {
        const uint32_t conductor = ram.U32(target + 0x10), cv = ram.U32(conductor + 0x10140);
        const uint32_t function = ram.U32(cv + 0x54), c = conductor + static_cast<uint32_t>(ram.S16(cv + 0x50));
        uint32_t startMode;
        if (function == 0x3475b8 || function == 0x34c1b0) {
            startMode = ram.U8(c + 0xf866) == 0 ? 1 : 0;
            if (function == 0x3475b8 && startMode == 1 && ram.S16(c + 0xf884) < 0)
                startMode = ram.U8(c + 0xf886) == 0 ? 1 : 0;
        } else if (function == 0x3f6090)
            startMode = ram.U8(c + 0xf866) == 0 ? 1 : 0;
        else if (function == 0x3f4ef0)
            startMode = 3;
        else if (function == 0x3f5528)
            startMode = 2;
        else
            throw std::logic_error("Unbound display start conductor mode");
        longIntro = startMode == 1;
    }
    if (mode < 2) {
        // vf e8 restores its frame before a tail jump; vf f8 retains its frame around jal.
        ShowDisplayCountdownNotice(ram, target, sp - (mode ? 32 : 16), longIntro, ext);
    } else
        ShowDisplayFreeRunNotice(ram, target, sp - 16, ext);
    vt = ram.U32(display);
    if (ram.U32(vt + 0x13c) != 0x39cc98)
        throw std::logic_error("Unbound display information virtual");
    PushDisplayInformationNative(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x138)));
}
void ShowDisplayFreeRunNotice(const GuestRam &ram, uint32_t display, uint32_t sp, DisplayNoticeExternals &ext) {
    const uint32_t panel = display + 0x11b0;
    ram.W32(panel + 0x18, 0x3f800000);
    ram.W32(panel + 0x1c, 0x3f800000);
    ScheduleDisplayPanel(ram, panel, 0x40c00000, 0x3dcccccc);
    ram.W8(panel, 1);
    QueueDisplayMessage(ram, display + 0x17bc, 0x6a0508, 0x40c00000, 0, 0, 0, ext);
    DisplayEnvelopeReset(ram, display + 0xbc);
    DisplayEnvelopeSchedule(ram, display + 0xbc, 0x40c33333, 0xbf800000, 0x3f000000, 0);
    const uint32_t text = ram.U32(display + 0x54);
    if (text) {
        const uint32_t vt = ram.U32(display);
        if (ram.U32(vt + 0xa4) != 0x39d138)
            throw std::logic_error("Unbound first-frame notification virtual");
        ShowDisplayNotification(ram, display + static_cast<uint32_t>(ram.S16(vt + 0xa0)), text, 0x40900000, ext);
        ram.W32(display + 0x54, 0);
    }
    if (ram.U32(display + 0x1c) - 8 >= 2) {
        const uint32_t vt = ram.U32(display);
        if (ram.U32(vt + 0x16c) != 0x39c838)
            throw std::logic_error("Unbound first-frame vehicle preview virtual");
        ShowDisplayVehiclePreview(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x168)), sp - 64, 0x3dcccccc,
                                  0x40c00000, 0x3f800000, 0x3f800000, ext);
    }
}
void ShowDisplayPointsPreview(const GuestRam &ram, uint32_t display, uint32_t sp, uint32_t delay, uint32_t duration,
                              uint32_t rise, uint32_t fall, DisplayNoticeExternals &ext) {
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + 0x154) != 0x39c4c8)
        throw std::logic_error("Unbound display points preview predicate");
    if (!DisplayRacePointsEnabled(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x150))) || !ee::FpuLt(0, duration))
        return;
    const uint32_t page = ram.U32(0x621888);
    const uint32_t title = page ? strobe::TextTableLookup(ram, page, 0x6a0510) : 0,
                   format = page ? strobe::TextTableLookup(ram, page, 0x6a0528) : 0;
    if (!title || !format)
        return;
    const uint32_t org = ram.U32(display + 4), player = ram.U8(display + 0x2f), text = sp - 0xd0;
    if (ram.origin || !setup::RacePointsAccepts({ram.base}, org, player, false))
        throw std::logic_error("Unsupported race points preview");
    const uint32_t points = setup::RacePoints({ram.base}, org, player, false);
    ext.Format(text, format, points, false);
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t panel = display + (i ? 0x27cc : 0x267c);
        SetDisplayPanelStyle(ram, panel, i ? 0x6a0548 : 0x6a0540, 1);
        ram.W32(panel + 0x18, rise);
        ram.W32(panel + 0x20, i ? 0x800086e6 : 0x80c8c8c8);
        ram.W32(panel + 0x1c, fall);
        ShowDisplayPanel(ram, panel, i ? text : title, duration, delay, ext);
    }
}
void ShowDisplayCountdownNotice(const GuestRam &ram, uint32_t display, uint32_t sp, bool longIntro,
                                DisplayNoticeExternals &ext) {
    const uint32_t total = ee::FpuCvtSW(ram.U32(ram.U32(display + 4) + 0xb8));
    const auto clamp = [](uint32_t value, uint32_t low, uint32_t high) {
        return ee::FpuMin(ee::FpuMax(value, low), high);
    };
    const uint32_t hold =
        longIntro ? clamp(ee::FpuSub(total, 0x40a00000, nullptr), 0, 0x40a00000) : clamp(total, 0, 0x40000000);
    const uint32_t main = display + 0x252c, panel = display + 0x11b0;
    ram.W32(main + 0x18, longIntro ? 0x3e999999 : 0x3dcccccc);
    ram.W32(main + 0x1c, longIntro ? 0x3f800000 : 0x3e999999);
    ScheduleDisplayPanel(ram, main, longIntro ? 0x40800000 : ee::FpuMax(hold, 0x40400000),
                         longIntro ? 0x3f800000 : 0x3e800000);
    const uint32_t duration = clamp(ee::FpuSub(total, longIntro ? 0x40600000 : 0x3f000000, nullptr), 0x40000000,
                                    longIntro ? 0x40a00000 : 0x40600000);
    const uint32_t delay = longIntro ? 0x3f000000 : 0x3e4ccccc, rise = longIntro ? 0x3f000000 : 0x3dcccccc,
                   fall = longIntro ? 0x3f800000 : 0x3e999999;
    const uint32_t vt = ram.U32(display);
    if (ram.U32(vt + 0x15c) != 0x39c570)
        throw std::logic_error("Unbound display points preview virtual");
    ShowDisplayPointsPreview(ram, display + static_cast<uint32_t>(ram.S16(vt + 0x158)), sp - (longIntro ? 80 : 96),
                             delay, duration, rise, fall, ext);
    ram.W32(panel + 0x18, rise);
    ram.W32(panel + 0x1c, fall);
    ScheduleDisplayPanel(ram, panel, hold, delay);
    ram.W8(panel, ee::FpuLt(0, hold) ? 1 : 0);
    QueueDisplayMessage(ram, display + 0x17bc, 0x6a0508, longIntro ? 0x40a00000 : ee::FpuAdd(hold, 0x3f800000, nullptr),
                        0, 0, 0, ext);
    DisplayEnvelopeReset(ram, display + 0xbc);
    DisplayEnvelopeSchedule(ram, display + 0xbc, longIntro ? ee::FpuSub(total, 0x40900000, nullptr) : hold, 0xbf800000,
                            0x3f000000, 0);
}
} // namespace gt4::game::race
