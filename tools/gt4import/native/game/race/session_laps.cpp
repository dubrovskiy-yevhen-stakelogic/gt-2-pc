#include "game/race/session_laps.h"

namespace gt4::game::race {

void RecordCheckpoint(const GuestRam& ram, uint32_t conductor, int32_t entry, int32_t lap, int32_t sector,
                      uint32_t time, SessionEvents& events) {
    const uint32_t c12 = conductor + 12;
    const uint32_t e = static_cast<uint32_t>(entry), s = static_cast<uint32_t>(sector);
    const uint32_t lastAddr = c12 + 0xd600u + 4 * e;
    const uint32_t delta = time - ram.U32(lastAddr);
    const uint32_t t5 = e * 16 + s;
    ram.W32(conductor + 4 + 0xd620u + t5 * 4, delta);
    ram.W32(lastAddr, time);
    const uint32_t bestAddr = conductor + 4 + 0xd7a0u + t5 * 4;
    if (delta < ram.U32(bestAddr)) {
        ram.W32(bestAddr, delta);
        ram.W16(conductor + 4 + 0xd920u + t5 * 2, static_cast<uint16_t>(lap));
    }
    const uint32_t leadAddr = c12 + 0xd3e0u + 2 * s;
    const int32_t lead = ram.S16(leadAddr);
    if (lead < lap) {
        ram.W16(leadAddr, static_cast<uint16_t>(lap));
        ram.W8(c12 + 0xd400u + s, 1);
        ram.W8(c12 + 0xd440u + s, 0);
        ram.W32(c12 + 0xcde0u + 24 * s, time);
        ram.W8(c12 + 0xd480u + 6 * s, static_cast<uint8_t>(entry));
        return;
    }
    if (lap != lead) {
        events.LapDiff(entry, lead - lap);
        return;
    }
    auto timeAt = [&](int32_t k) { return c12 + 0xcde0u + static_cast<uint32_t>(6 * sector + k) * 4; };
    const int32_t count = ram.S8(c12 + 0xd400u + s);
    const int32_t reported = ram.S8(c12 + 0xd440u + s);
    int32_t pos = count;
    if (count != reported) {
        if (reported < count && time < ram.U32(timeAt(count - 1))) {
            pos = count - 1;
            while (reported < pos && time < ram.U32(timeAt(pos - 1))) --pos;
        }
        const int32_t count2 = ram.S8(c12 + 0xd400u + s);
        for (int32_t k = count2; pos < k; --k) ram.W32(timeAt(k), ram.U32(timeAt(k - 1)));
    }
    ram.W32(timeAt(pos), time);
    ram.W8(c12 + 0xd480u + static_cast<uint32_t>(6 * sector + pos), static_cast<uint8_t>(entry));
    ram.W8(c12 + 0xd400u + s, static_cast<uint8_t>(ram.U8(c12 + 0xd400u + s) + 1));
}

void LapReport(const GuestRam& ram, uint32_t conductor, SessionEvents& events) {
    const uint32_t c12 = conductor + 12;
    for (int32_t sector = 0; sector < events.SectorCount(); ++sector) {
        const uint32_t s = static_cast<uint32_t>(sector);
        const uint32_t countAddr = c12 + 0xd400u + s;
        const int32_t reported = ram.S8(c12 + 0xd440u + s);
        int32_t k = reported;
        if (reported == ram.S8(countAddr)) continue;
        if (reported < ram.S8(countAddr)) {
            const uint32_t times = c12 + 0xcde0u + 24 * s;
            while (true) {
                const int32_t e = ram.S8(c12 + 0xd480u + 6 * s + static_cast<uint32_t>(k));
                if (k != 0) {
                    const uint32_t t = ram.U32(times + static_cast<uint32_t>(k) * 4);
                    const uint32_t ent = ConductorEntry(conductor, e);
                    if (!(k + 1 < ram.S8(ent + 0x5b3))) events.TimeDiffToLeader(e, static_cast<int32_t>(t - ram.U32(times)));
                    // 0x0035e8b0 and 0x0035e8a0 / 0x0035e8a8 are empty in US 1.01
                    if (k == 1 && ram.S8(ent + 0x5b3) == 2)
                        events.TimeDiffToSecond(ram.S8(c12 + 0xd480u + 6 * s), static_cast<int32_t>(ram.U32(times) - t));
                }
                ++k;
                if (!(k < ram.S8(countAddr))) break;
            }
        }
        ram.W8(c12 + 0xd440u + s, ram.U8(countAddr));
    }
}

} // namespace gt4::game::race
