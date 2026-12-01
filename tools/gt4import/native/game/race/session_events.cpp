#include "game/race/session_events.h"

#include <cstring>
#include <stdexcept>
#include "ee/fpu.h"

namespace gt4::game::race {

namespace {
constexpr uint32_t kTimeCap = 359999999u;   // 99:59.999 in ms

int32_t Clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : (hi < v ? hi : v); }

// Conductor of a race object: *(race + 0x84) + 0x70.
uint32_t RaceConductor(const GuestRam& ram, uint32_t race) { return ram.U32(ram.U32(race + 0x84) + 0x70); }
} // namespace

int32_t DisplayEventType(const GuestRam& ram, uint32_t event) {
    switch (ram.U32(ram.U32(event + 4) + 0xc)) {
    case 0x3a3328: return 13;
    case 0x3a3400: return 14;
    case 0x3a3658: return 16;
    case 0x3a35e8: return 17;
    case 0x3a3650: return 18;
    case 0x3a36d8: return 19;
    case 0x3a3808: return 20;
    case 0x3a38b8: return 21;
    default: throw std::logic_error("Unbound display event type virtual");
    }
}
void DecodeDisplayEvent(const GuestRam& ram, uint32_t event, uint32_t payload) {
    const uint32_t vt = ram.U32(event + 4);
    const uint32_t target = event + static_cast<uint32_t>(ram.S16(vt + 0x18));
    switch (ram.U32(vt + 0x1c)) {
    case 0x3a33b0:
        ram.W32(target, payload & 15);
        ram.W32(target + 8, (payload >> 8) & 1023);
        break;
    case 0x3a34c0:
        ram.W32(target + 8, (payload >> 8) & 1023);
        ram.W32(target, payload & 15);
        ram.W32(target + 12, (payload >> 4) & 15);
        break;
    case 0x3a35c8:
        ram.W32(target + 8, static_cast<uint32_t>(static_cast<int32_t>(payload) >> 6));
        ram.W32(target, payload & 15);
        ram.W32(target + 12, (payload >> 4) & 3);
        break;
    case 0x3a3778:
        ram.W32(target, payload & 15);
        ram.W32(target + 8, ee::FpuMul(ee::FpuCvtSW((payload >> 4) & 0x3fff), 0x3dcccccc, nullptr));
        break;
    case 0x3a3868:
        ram.W32(target, payload & 15);
        ram.W32(target + 8, (payload >> 4) & 15);
        break;
    case 0x3a38e8:
        ram.W32(target + 12, payload >> 4);
        ram.W32(target + 8, payload & 15);
        break;
    default: throw std::logic_error("Unbound display event payload virtual");
    }
}
bool ReadDisplayEventAt(const GuestRam& ram, uint32_t event, uint32_t organization, int32_t index, uint32_t sp) {
    const uint32_t scratch = sp - 48;
    if (!FindEventAt(ram, organization + kEventListOffset, DisplayEventType(ram, event), scratch, index))
        return false;
    const int32_t selected = ram.S32(event);
    DecodeDisplayEvent(ram, event, ram.U32(scratch));
    if (selected >= 0 && ram.S32(event) != selected) {
        ram.W32(event, static_cast<uint32_t>(selected));
        return false;
    }
    return true;
}

void RemoveEvent(const GuestRam& ram, uint32_t list, int32_t index, SessionExternals& ext) {
    ext.EventListLock();
    const uint32_t counter = list + 0x808 + static_cast<uint32_t>(ram.S16(list + 8 + 8 * static_cast<uint32_t>(index)));
    ram.W8(counter, static_cast<uint8_t>(ram.U8(counter) - 1));
    ram.W32(list + 0x824, ram.U32(list + 0x824) - 1);
    for (int32_t i = index; i < ram.S32(list + 0x824); ++i) {
        uint8_t entry[8];
        std::memcpy(entry, ram.Ptr(list + 16 + 8 * static_cast<uint32_t>(i)), sizeof entry);
        ram.WBlock(list + 8 + 8 * static_cast<uint32_t>(i), entry, sizeof entry);
    }
    ext.EventListUnlock();
}

void RemoveEventType(const GuestRam& ram, uint32_t list, int32_t type, SessionExternals& ext) {
    ext.EventListLock();
    const int32_t count = ram.S32(list + 0x824);
    uint32_t dst = list + 8;
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t src = list + 8 + 8 * static_cast<uint32_t>(i);
        if (ram.S16(src) == type) ram.W32(list + 0x824, ram.U32(list + 0x824) - 1);
        else {
            uint8_t entry[8];
            std::memcpy(entry, ram.Ptr(src), sizeof entry);
            ram.WBlock(dst, entry, sizeof entry);
            dst += 8;
        }
    }
    ram.W8(list + 0x808 + static_cast<uint32_t>(type), 0);
    ext.EventListUnlock();
}

void AgeEvents(const GuestRam& ram, uint32_t list, SessionExternals& ext) {
    ext.EventListLock();
    for (int32_t i = 0; i < ram.S32(list + 0x824); ++i) {
        const uint32_t slot = list + 10 + 8 * static_cast<uint32_t>(i);
        const uint16_t lifetime = ram.U16(slot);
        if (!lifetime) continue;
        ram.W16(slot, static_cast<uint16_t>(lifetime - 1));
        if (lifetime == 1) { RemoveEvent(ram, list, i, ext); --i; }
    }
    ext.EventListUnlock();
}

bool FindEvent(const GuestRam& ram, uint32_t list, int32_t type, uint32_t output, bool remove,
               SessionExternals& ext) {
    if (!ram.U8(list + 0x808 + static_cast<uint32_t>(type))) return false;
    for (int32_t i = 0; i < ram.S32(list + 0x824); ++i) {
        const uint32_t slot = list + 8 + 8 * static_cast<uint32_t>(i);
        if (ram.S16(slot) != type) continue;
        if (output) ram.W32(output, ram.U32(slot + 4));
        if (remove) RemoveEvent(ram, list, i, ext);
        return true;
    }
    return false;
}

bool FindEventAt(const GuestRam& ram, uint32_t list, int32_t type, uint32_t output, int32_t index) {
    if (index >= ram.U8(list + 0x808 + static_cast<uint32_t>(type))) return false;
    for (int32_t i = 0; i < ram.S32(list + 0x824); ++i) {
        const uint32_t slot = list + 8 + 8 * static_cast<uint32_t>(i);
        if (ram.S16(slot) != type) continue;
        if (index == 0) {
            if (output) ram.W32(output, ram.U32(slot + 4));
            return true;
        }
        index = static_cast<int32_t>(static_cast<uint32_t>(index) - 1);
    }
    return false;
}

void PushEvent(const GuestRam& ram, uint32_t list, int32_t type, uint32_t payload, int32_t mode,
               SessionExternals& ext) {
    if (ram.S32(list + 0x824) == 0x100) {
        int32_t best = -1, at = 0;
        for (int32_t i = 0; i < 0x100; ++i) {
            const int32_t t = ram.S16(list + 8 + 8 * static_cast<uint32_t>(i));
            if (best < t) {
                best = t;
                at = i;
            }
        }
        if (best < type) return;
        RemoveEvent(ram, list, at, ext);
    }
    const uint32_t counter = static_cast<uint32_t>(type) + list + 0x808;
    ram.W8(counter, static_cast<uint8_t>(ram.U8(counter) + 1));
    const uint32_t slot = list + 8 * ram.U32(list + 0x824);
    ram.W16(slot + 8, static_cast<uint16_t>(type));
    ram.W16(slot + 10, static_cast<uint16_t>(mode));
    ram.W32(slot + 12, payload);
    ram.W32(list + 0x824, ram.U32(list + 0x824) + 1);
}

uint32_t PayloadLapTime(int32_t index, int32_t lap, uint32_t carry) {
    const uint32_t id = static_cast<uint32_t>(Clamp(index, 0, 15));
    const uint32_t t = static_cast<uint32_t>(Clamp(lap, 0, 999));
    uint32_t r = (carry & 0xfffffff0u) | (id & 0xf);
    return (r & 0xfffc00ffu) | ((t & 0x3ff) << 8);
}

uint32_t PayloadCheckPoint(int32_t index, int32_t value, int32_t extra, uint32_t carry) {
    const uint32_t id = static_cast<uint32_t>(Clamp(index, 0, 15));
    const uint32_t x = static_cast<uint32_t>(Clamp(extra, 0, 15));
    const uint32_t t = static_cast<uint32_t>(Clamp(value, 0, 999));
    uint32_t r = (carry & 0xfffffff0u) | (id & 0xf);
    r = (r & 0xffffff0fu) | ((x & 0xf) << 4);
    return (r & 0xfffc00ffu) | ((t & 0x3ff) << 8);
}

uint32_t PayloadDiff(int32_t index, int32_t value, uint32_t extra) {
    const uint32_t id = static_cast<uint32_t>(Clamp(index, 0, 15));
    const uint32_t v = static_cast<uint32_t>(Clamp(value, -0x1ffffff, 0x1ffffff));
    return (id & 0xf) | ((extra & 3) << 4) | (v << 6);
}

int32_t ClampTimeDiff(int32_t v) {
    return 0x3fffffdu < static_cast<uint32_t>(v) + 0x1fffffeu ? 0x1ffffff : v;
}

uint32_t ClampGeneralTime(uint32_t v) { return 0x3fffffeu < v ? 0x3ffffffu : v; }

void PushTyped(const GuestRam& ram, uint32_t race, int32_t type, int32_t entry, int32_t mode, SessionExternals& ext) {
    const uint32_t ent = ConductorEntry(RaceConductor(ram, race), entry);
    if (ram.U32(race + 0xdc) != 0 || ram.U8(ent + 0x736) != 0) return;
    PushEvent(ram, race + kEventListOffset, type, static_cast<uint32_t>(entry), mode, ext);
}

void PushTimeDiff(const GuestRam& ram, uint32_t race, int32_t entry, int32_t delta, SessionExternals& ext) {
    const uint32_t ent = ConductorEntry(RaceConductor(ram, race), entry);
    if (ram.U8(ent + 0x736) != 0 || ram.U32(race + 0xdc) != 0) return;
    PushEvent(ram, race + kEventListOffset, 0x11, PayloadDiff(entry, ClampTimeDiff(delta), 0), 2, ext);
}

void PushLapDiff(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t laps, SessionExternals& ext) {
    if (ram.U8(ConductorEntry(conductor, entry) + 0x736) != 0) return;
    const uint32_t race = ram.U32(conductor);
    if (ram.U32(race + 0xdc) != 0) return;
    PushEvent(ram, race + kEventListOffset, 0x12, PayloadDiff(entry, laps, 0), 2, ext);
}

void LapHistoryAdd(const GuestRam& ram, uint32_t p, uint32_t time) {
    ram.W32(p + 4, ram.U32(p + 4) + 1);
    if (ram.U32(p) != 0) return;
    ram.W32(p + 16, ram.U32(p + 16) + time);
    if (ram.U32(p + 12) == 1000) {
        ram.W32(p + 8, ram.U32(p + 8) + 1);
        for (uint32_t i = 0; i < 999; ++i) ram.W32(p + 20 + 4 * i, ram.U32(p + 24 + 4 * i));   // forward copy
        ram.W32(p + 12, ram.U32(p + 12) - 1);
    }
    const uint32_t n = ram.U32(p + 12);
    ram.W32(p + 20 + 4 * n, time);
    ram.W32(p + 12, n + 1);
}

uint32_t BestLapStore(const GuestRam& ram, uint32_t slot, uint32_t time) {
    const uint32_t capped = kTimeCap < time ? kTimeCap : time;
    const uint32_t old = ram.U32(slot);
    if (old != kTimeCap && old <= time) return 0;
    ram.W32(slot, capped);
    return 1;
}

bool EntryBestLap(const GuestRam& ram, uint32_t entry, uint32_t time) {
    if (!(time < ram.U32(entry + 0x71c))) return false;
    ram.W32(entry + 0x71c, time);
    return true;
}

namespace {
// 0x003bb8c8(best, current): copies the 16 splits and the total when best is unset or current is faster.
void KeepBestSplits(const GuestRam& ram, uint32_t best, uint32_t current) {
    const uint32_t b = ram.U32(best + 0x40);
    if (b != kTimeCap && !(ram.U32(current + 0x40) < b)) return;
    for (uint32_t k = 0; k < 16; ++k) ram.W32(best + 4 * k, ram.U32(current + 4 * k));
    ram.W32(best + 0x40, ram.U32(current + 0x40));
}
uint32_t Info(const GuestRam& ram, uint32_t race, int32_t e) {
    return ram.U32(ram.U32(ram.U32(race + 0x60) + 8) + 4 * static_cast<uint32_t>(e));
}
} // namespace

void SplitRecordSector(const GuestRam& ram, uint32_t race, int32_t entry, uint32_t sector, uint32_t time) {
    ram.W32(Info(ram, race, entry) + 0x119c + 4 * sector, time);
}

void SplitRecordLap(const GuestRam& ram, uint32_t race, int32_t entry, uint32_t time, uint32_t flag) {
    const uint32_t info = Info(ram, race, entry);
    ram.W32(info + 0x119c + 0x40, time);
    KeepBestSplits(ram, info + 0x1158, info + 0x119c);
    if (flag != 0) KeepBestSplits(ram, race + 0x928, info + 0x119c);
}

} // namespace gt4::game::race
