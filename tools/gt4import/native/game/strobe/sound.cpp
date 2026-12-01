#include "game/strobe/sound.h"
#include <bit>
#include <stdexcept>
#include <cstring>
namespace gt4::game::strobe {
void ConstructSoundRegistry(const race::GuestRam &ram, uint32_t self, uint32_t table, uint32_t capacity) {
    for (uint32_t off = 0; off < 48; off += 4)
        ram.W32(self + off, 0);
    for (uint32_t off : {24u, 28u, 36u})
        ram.W32(self + off, 0xffffffff);
    ram.W32(self + 0x3c, 0x688b40);
    ram.W32(self + 0x30, table);
    ram.W32(self + 0x34, capacity);
    ram.W32(self + 0x38, 0);
}
bool RegisterSound(const race::GuestRam &ram, uint32_t registry, uint64_t key, uint64_t id) {
    const uint32_t table = ram.U32(registry + 0x30), count = ram.U32(registry + 0x38);
    uint32_t index = 0;
    for (; index < count; ++index) {
        const uint32_t at = table + 16 * index;
        const uint64_t candidate = ram.U32(at) | (static_cast<uint64_t>(ram.U32(at + 4)) << 32);
        if (candidate == key)
            return false;
        if (candidate < key)
            break;
    }
    if (count >= ram.U32(registry + 0x34))
        throw std::logic_error("Native sound registry capacity exhausted");
    const uint32_t at = table + 16 * index;
    if (index != count)
        std::memmove(ram.base + at + 16, ram.base + at, 16 * (count - index));
    ram.W32(at + 8, static_cast<uint32_t>(id));
    ram.W32(at + 12, static_cast<uint32_t>(id >> 32));
    ram.W32(at, static_cast<uint32_t>(key));
    ram.W32(at + 4, static_cast<uint32_t>(key >> 32));
    ram.W32(registry + 0x38, count + 1);
    return true;
}
uint64_t SoundNameHash(const race::GuestRam &ram, uint32_t text) {
    uint64_t sum = 0;
    uint32_t length = 0;
    while (const uint8_t byte = ram.U8(text + length++))
        sum += byte;
    --length;
    uint64_t hash = sum + (sum << 12) + (sum << 24) + (sum << 36) + (sum << 48);
    for (uint32_t i = 0; i < length; ++i)
        hash = std::rotl(hash, 7) + ram.U8(text + i);
    return hash;
}
bool RequestSound(const race::GuestRam &ram, uint32_t text, SoundTarget *target, uint32_t sp) {
    const uint64_t key = SoundNameHash(ram, text);
    const uint32_t registry = 0x624898, table = ram.U32(registry + 0x30);
    for (int32_t i = 0; i < ram.S32(registry + 0x38); ++i) {
        const uint32_t at = table + 16 * static_cast<uint32_t>(i);
        const uint64_t candidate = ram.U32(at) | (static_cast<uint64_t>(ram.U32(at + 4)) << 32);
        if (candidate == key) {
            if (!target)
                throw std::logic_error("Strobe sound requires an audio target");
            const uint64_t id = ram.U32(at + 8) | (static_cast<uint64_t>(ram.U32(at + 12)) << 32);
            if (sp) target->PlayAt(id, sp - 48);
            else target->Play(id);
            return true;
        }
        if (candidate < key)
            break; // 004859d8 continues while the table key is greater (descending order).
    }
    return false;
}
} // namespace gt4::game::strobe
