#include "game/race/car_audio_state.h"
#include "game/strobe/sound.h"
#include "game/race/replay_bindings.h"
#include "ee/fpu.h"
#include <cstring>
#include <stdexcept>

namespace gt4::game::race {
void RaceSoundTarget::PlayAt(uint64_t id, uint32_t sp) {
    ReplayBindings ext(ram_.base);
    PlayUiSound(ram_, static_cast<uint32_t>(id), sp, ext);
    ++requests_;
}
void RaceSoundTarget::Play(uint64_t id) {
    ReplayBindings ext(ram_.base);
    PlayUiSound(ram_, static_cast<uint32_t>(id), scratchTop_, ext);
    ++requests_;
}
void InitializeSoundOptionDefaults(const GuestRam &ram, uint32_t option) {
    for (uint32_t off : {0x60u, 0x68u, 0x70u, 0x78u, 0x80u, 0x88u, 0x8cu})
        ram.W32(option + off, 115);
    for (uint32_t off : {0x20u, 0x5cu, 0x64u, 0x6cu, 0x74u, 0x7cu, 0x84u})
        ram.W32(option + off, 1);
    ram.W32(option + 0x10c0, 2);
}
uint32_t SoundVolume(const GuestRam &ram, uint32_t mode, uint32_t category) {
    if (static_cast<int32_t>(mode) < 3 && static_cast<int32_t>(category) < 4) {
        if (const uint32_t table = ram.U32(0x623a48))
            return ram.U32(table + 20 + 4 * (ram.U32(table + 16) * mode + category));
    }
    return 0x3f800000;
}
void PlaySoundEvent(const GuestRam &ram, uint32_t id, uint32_t pan, uint32_t priority, uint32_t volume, uint32_t pitch,
                    uint32_t scratchTop, ReplayExternals &ext) {
    const uint32_t packed = ram.U32(ram.U32(0x623a74) + 20 + 8 * ram.U32(0x623a7c + 8 * id));
    const uint32_t sp = scratchTop - 112, sound = sp + 16;
    const uint32_t descriptor[] = {ram.U32(0x8485c0 + 0x24 * (packed >> 24) + 0x20), (packed >> 16) & 255,
                                   (packed >> 8) & 255, packed & 255};
    for (uint32_t i = 0; i < 4; ++i) {
        ram.W32(sp + 4 * i, descriptor[i]);
        ram.W32(sound + 4 * i, descriptor[i]);
    }
    ram.W32(sound + 16, 1);
    ram.W32(sound + 20, 0);
    ram.W32(sound + 24, 0);
    ram.W32(sound + 28, ~0u);
    PlayRaceSound(ram, sound, priority, 0, pan, volume, volume, pitch, sp, ext);
}
void PlayUiSound(const GuestRam &ram, uint32_t id, uint32_t scratchTop, ReplayExternals &ext) {
    const uint32_t option = ram.U32(ram.U32(0x622f4c) + 0x38d18);
    const uint32_t volume = ee::FpuMul(ee::FpuMul(ee::FpuCvtSW(option), 0x3c000000, nullptr),
                                       SoundVolume(ram, ram.U32(0x6518c8), 3), nullptr);
    PlaySoundEvent(ram, id, 0x40, 0x7fffffff, volume, 0x3f800000, scratchTop - 32, ext);
}
void PlayPersistentSoundEvent(const GuestRam &ram, uint32_t sound, uint32_t id, uint32_t pan, uint32_t priority,
                              uint32_t volume, uint32_t pitch, uint32_t scratchTop, ReplayExternals &ext) {
    const uint32_t sp = scratchTop - 80;
    const uint32_t packed = ram.U32(ram.U32(0x623a74) + 20 + 8 * ram.U32(0x623a7c + 8 * id));
    const uint32_t descriptor[] = {ram.U32(0x8485c0 + 0x24 * (packed >> 24) + 0x20), (packed >> 16) & 255,
                                   (packed >> 8) & 255, packed & 255};
    for (uint32_t i = 0; i < 4; ++i)
        ram.W32(sp + 4 * i, descriptor[i]);
    // Stopping a live sequence builds the 0055cfe8 channel mask in the old call stack.
    // Its +20 zero aliases the otherwise unwritten SeqParams +4 in the following play.
    if (ram.U32(sound + 4) && ram.U32(sound + 20) && ram.U32(ram.U32(sound + 20) + 0x60))
        ram.W32(sp - 108, 0);
    StopRaceSound(ram, sound, 1, ext);
    ram.W32(sound + 16, 1);
    ram.W32(sound + 24, 0);
    ram.W32(sound + 20, 0);
    for (uint32_t i = 0; i < 4; ++i)
        ram.W32(sound + 4 * i, descriptor[i]);
    ram.W32(sound + 28, ~0u);
    PlayRaceSound(ram, sound, priority, 0, pan, volume, volume, pitch, sp, ext);
}
void PlayPitSound(const GuestRam &ram, uint32_t sound, uint32_t id, uint32_t pan, uint32_t volume, uint32_t pitch,
                  uint32_t scratchTop, ReplayExternals &ext) {
    if (ram.U32(0x6213e8))
        return;
    const auto mul = [](uint32_t a, uint32_t b) { return ee::FpuMul(a, b, nullptr); };
    const uint32_t gain =
        mul(mul(mul(ram.U32(0x6213d8), ram.U32(0x6213dc)), ram.U32(0x88f2d0)), SoundVolume(ram, ram.U32(0x6518c8), 2));
    PlayPersistentSoundEvent(ram, sound, id, pan, 0x7fffffff, mul(volume, gain), pitch, scratchTop - 48, ext);
}
void PlayRaceSound(const GuestRam &ram, uint32_t sound, uint32_t priority, uint32_t reverb, uint32_t pan, uint32_t left,
                   uint32_t right, uint32_t pitch, uint32_t scratchTop, ReplayExternals &ext) {
    if (!ram.U32(sound))
        return;
    const uint32_t l = ee::FpuCvtWS(ee::FpuMul(left, 0x467ffc00, nullptr));
    const uint32_t r = ee::FpuCvtWS(ee::FpuMul(right, 0x467ffc00, nullptr));
    const uint32_t p = ee::FpuCvtWS(ee::FpuMul(pitch, 0x45800000, nullptr));
    const uint32_t sp = scratchTop - 144;
    if (!ram.U32(sound + 4)) {
        uint32_t voice = ram.U32(sound + 0x18);
        if (voice && ram.U32(sound + 0x1c) != ram.U32(voice + 0x18)) {
            voice = 0;
            ram.W32(sound + 0x18, 0);
        }
        if (!voice) {
            voice = ext.Call(0x55a5f0, {priority});
            ram.W32(sound + 0x18, voice);
            if (!voice)
                return;
            ext.Call(0x55a1f8, {voice, ram.U32(sound), ram.U32(sound + 8), ram.U32(sound + 12), ram.U32(sound + 16)});
            ram.W32(sound + 0x1c, ram.U32(voice + 0x18));
        }
        const uint32_t words[] = {l, r, priority, p, pan, reverb};
        for (uint32_t i = 0; i < 6; ++i)
            ram.W32(sp + 4 * i, words[i]);
        ext.Call(0x55a2b8, {voice, sp});
    } else {
        uint32_t seq = ram.U32(sound + 0x14);
        if (seq && ram.U32(sound + 0x1c) != ram.U32(seq + 0x5c)) {
            seq = 0;
            ram.W32(sound + 0x14, 0);
        }
        if (!seq) {
            seq = ext.Call(0x55c488, {});
            ram.W32(sound + 0x14, seq);
            if (!seq)
                return;
            ram.W32(sound + 0x1c, ram.U32(seq + 0x5c));
        }
        const uint32_t params = sp + 32;
        ext.Call(0x55a730, {params});
        ram.W32(params, 0x1e);
        ram.W32(params + 0x10, priority);
        ram.W16(params + 0x14, static_cast<uint16_t>(l));
        ram.W16(params + 0x16, static_cast<uint16_t>(r));
        ram.W32(params + 0x1c, pan);
        ram.W32(params + 0x20, p);
        ext.Call(0x55acf0, {seq, params});
        if (ram.U32(seq + 0x60) == 1)
            ext.Call(0x55b1e0, {seq, ram.U32(sound), ram.U32(sound + 8), ram.U32(sound + 12)});
    }
}
void BindSoundIndex(const GuestRam &ram, uint32_t table, ReplayExternals &ext) {
    const uint32_t delta = table - ram.U32(table + 8);
    ram.W32(table + 8, table);
    for (uint32_t i = 0; i < ram.U32(table + 12); ++i) {
        const uint32_t at = table + 16 + 8 * i;
        ram.W32(at, ram.U32(at) + delta);
    }
    ram.W32(0x623a74, table);
    for (uint32_t i = 0; i < 3; ++i)
        RegisterSoundBank(ram, 0x8485c0 + 0x24 * i, ext);
    for (uint32_t i = 0; i < ram.U32(table + 12); ++i) {
        const uint32_t name = ram.U32(table + 16 + 8 * i);
        for (uint32_t j = 0; j < 73; ++j) {
            const uint32_t known = ram.U32(0x623a78 + 8 * j);
            uint32_t at = 0;
            while (ram.U8(name + at) && ram.U8(name + at) == ram.U8(known + at))
                ++at;
            if (ram.U8(name + at) != ram.U8(known + at))
                continue;
            ram.W32(0x623a7c + 8 * j, i);
            strobe::RegisterSound(ram, 0x624898, strobe::SoundNameHash(ram, known), i);
            break;
        }
    }
}
void ConstructSoundBank(const GuestRam &ram, uint32_t self) {
    for (uint32_t off = 0; off <= 0x20; off += 4)
        ram.W32(self + off, 0);
    ram.W32(self + 0x1c, 0x688868);
}
void RegisterSoundBank(const GuestRam &ram, uint32_t self, ReplayExternals &ext) {
    if (ram.U32(self + 0x20))
        return;
    const uint32_t bank = ram.U32(self + 4) + 0x20;
    ram.W32(self + 0x20, ext.Call(0x559cc8, {}));
    ext.Call(0x559b60, {ram.U32(self + 0x20), bank});
    ext.Call(0x559c30, {ram.U32(self + 0x20), ram.U32(self + 0x10)});
}
void LoadSoundInstrument(const GuestRam &ram, uint32_t self, uint32_t buffer, bool relocate, ReplayExternals &ext) {
    const bool fixed = ram.U32(self) != 0;
    if (!fixed) {
        ram.W32(self + 4, ram.U32(0x623a3c));
        ram.W32(self + 12, ram.U32(0x623a40));
        ram.W32(self + 24, 0);
        ram.W32(self + 16, ram.U32(0x623a38));
    }
    if (relocate)
        ext.Call(0x5595c8, {buffer, ram.U32(self + 16)});
    const uint32_t bytes = ram.U32(buffer + 8), dataBytes = ram.U32(buffer + 16), target = ram.U32(self + 4);
    if (bytes > 0x2000000 || buffer > 0x2000000 - bytes || target > 0x2000000 - bytes ||
        (target < buffer + bytes && buffer < target + bytes))
        throw std::logic_error("Invalid or overlapping native sound instrument buffer");
    std::memcpy(ram.base + target, ram.base + buffer, bytes);
    if (relocate)
        ext.Call(0x5595c8, {target, ram.U32(self + 16)});
    ram.W32(self + 8, bytes);
    ram.W32(self + 20, dataBytes);
    ext.Call(0x575da0, {buffer});
    const uint32_t slot = ram.U32(self + 28) + 16;
    ext.Call(ram.U32(slot + 4), {self + static_cast<uint32_t>(ram.S16(slot))});
    if (!fixed) {
        ram.W32(0x623a3c, ram.U32(self + 4) + ram.U32(self + 8));
        ram.W32(0x623a40, ram.U32(0x623a40) - ram.U32(self + 8));
        ram.W32(0x623a38, ram.U32(0x623a38) + ram.U32(self + 20));
    }
}
void ConstructCarAudio(const GuestRam &ram, uint32_t self) {
    for (uint32_t offset : {0x30u, 0x154u, 0x2d0u}) {
        const uint32_t engine = self + offset;
        for (uint32_t at = 0; at <= 0x20; at += 4)
            ram.W32(engine + at, 0);
        ram.W32(engine, 1);
        ram.W32(engine + 4, engine + 0x24);
        ram.W32(engine + 0xc, 0x100);
        ram.W32(engine + 0x1c, 0x67e120);
    }
    const auto sound = [&](uint32_t at) {
        for (uint32_t i = 0; i < 7; ++i)
            ram.W32(at + 4 * i, 0);
        ram.W32(at + 0x1c, 0xffffffff);
    };
    for (uint32_t offset : {0x278u, 0x298u, 0x408u, 0x428u, 0x448u})
        sound(self + offset);
    for (uint32_t group = 0; group < 4; ++group)
        for (uint32_t i = 0; i < 11; ++i)
            sound(self + 0x488 + 0x1a0 * group + 0x20 * i);
    ram.W32(self + 0xb38, 0);
}
void BindCarAudioSounds(const GuestRam &ram, uint32_t self) {
    const auto bind = [&](uint32_t sound, uint32_t id) {
        const uint32_t index = ram.U32(0x623a7c + id * 8);
        const uint32_t packed = ram.U32(ram.U32(0x623a74) + index * 8 + 0x14);
        ram.W32(sound + 0x10, 0);
        ram.W32(sound + 0x18, 0);
        ram.W32(sound + 0x14, 0);
        ram.W32(sound, ram.U32(0x8485c0 + (packed >> 24) * 0x24 + 0x20));
        ram.W32(sound + 4, (packed >> 16) & 0xff);
        ram.W32(sound + 8, (packed >> 8) & 0xff);
        ram.W32(sound + 12, packed & 0xff);
        ram.W32(sound + 0x1c, 0xffffffff);
    };
    bind(self + 0x278, 0x1c);
    bind(self + 0x298, 0x1d);
    bind(self + 0x408, 0x13);
    bind(self + 0x428, 0xc);
    bind(self + 0x448, 0x47);
    constexpr uint32_t offsets[] = {0x488, 0x4e8, 0x568, 0x508, 0x4a8, 0x4c8, 0x588, 0x5a8, 0x5c8, 0x528, 0x548};
    constexpr uint32_t ids[] = {0x19, 0x15, 0x1b, 0x16, 0x18, 0x1a, 0x39, 0x3a, 0x3a, 0x37, 0x3b};
    for (uint32_t group = 0; group < 4; ++group)
        for (uint32_t i = 0; i < 11; ++i)
            bind(self + 0x1a0 * group + offsets[i], ids[i]);
}
void StopCourseAudio(const GuestRam &ram, uint32_t self, uint32_t hard, ReplayExternals &ext) {
    if (!ram.U32(self))
        return;
    ram.W32(self, 0);
    for (uint32_t i = 0; i < 5; ++i)
        StopRaceSound(ram, self + 4 + 0x24 * i, hard, ext);
    for (uint32_t offset : {0xb8u, 0xdcu, 0x100u, 0x124u})
        StopRaceSound(ram, self + offset, hard, ext);
    ram.W32(self + 0x16c, 0x3e000000);
    ext.Call(0x55cd18, {0x6518c8, 2, 0xfff, 0xfff});
    StopRaceSound(ram, self + 0x148, hard, ext);
}
void SetRaceAudioPaused(const GuestRam &ram, uint32_t race, bool paused, ReplayExternals &ext, uint32_t scratchTop) {
    const uint32_t org = ram.U32(race + 0x6c);
    for (int32_t i = 0; i < ram.S32(ram.U32(org + 0x60)); ++i) {
        const uint32_t entry = ram.U32(ram.U32(ram.U32(org + 0x60) + 8) + 4 * static_cast<uint32_t>(i));
        if (paused)
            StopCarAudio(ram, entry + 0x2900, 1, ext);
        else
            StartCarAudio(ram, entry + 0x2900, ext);
    }
    ext.Call(0x3b76f0, {org + 0xf4, 24, paused ? 0xfffffffeu : 0xfffffffdu, 0});
    if (paused) {
        StopCourseAudio(ram, race + 0xe170, 0, ext);
        StopRaceSound(ram, race + 0x3628 + 0x98e8, 1, ext);
    } else {
        if (!ram.U32(race + 0xe170))
            ram.W32(race + 0xe170, 1);
        for (uint32_t i = 0; i < 6; ++i) {
            if (ram.U32(race + 0x3628 + 0x98b8 + 8 * i)) {
                if (!scratchTop)
                    throw std::runtime_error("Pit resume needs a dedicated native sound stack");
                // Original 0033c3b0 and 003d3358 each reserve 16 bytes before 003934a0.
                PlayPitSound(ram, race + 0x3628 + 0x98e8, 0x46, 0x40, 0x3f800000, 0x3f800000, scratchTop - 32, ext);
                break;
            }
        }
    }
}
void StopRaceSound(const GuestRam &ram, uint32_t sound, uint32_t hard, ReplayExternals &ext) {
    if (!ram.U32(sound + 4)) {
        if (const uint32_t voice = ram.U32(sound + 0x18)) {
            ext.Call(0x55a258, {voice, hard});
            ram.W32(sound + 0x18, 0);
        }
    } else if (const uint32_t instance = ram.U32(sound + 0x14)) {
        const uint32_t slot = ram.U32(instance + 100) + 0x18;
        ext.Call(ram.U32(slot + 4), {instance + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot))), hard});
        ram.W32(sound + 0x14, 0);
    }
}
void StartCarAudio(const GuestRam &ram, uint32_t self, ReplayExternals &ext) {
    if (ram.U32(self + 0xb38))
        return;
    ram.W32(self + 0xb38, 1);
    const auto reset = [&](uint32_t at) { // 00391eb0: bytes 2/3 are retained.
        ram.W8(at, 0);
        ram.W32(at + 4, 0);
        ram.W8(at + 1, 0);
        ram.W32(at + 0x10, 0);
        ram.W32(at + 0xc, 0);
        ram.W32(at + 8, 0);
    };
    reset(self + 0x14);
    for (uint32_t i = 0; i < 2; ++i) {
        const uint32_t player = ext.Call(0x559808, {});
        ram.W32(self + 0x28 + 4 * i, player);
        ext.Call(0x559470, {player, ram.U32(self + 0x34 + 0x124 * i), 0, 0});
        ext.Call(0x559330, {ram.U32(self + 0x28 + 4 * i)});
    }
    reset(self + 0x2b8);
    ram.W32(self + 0x2cc, ext.Call(0x559808, {}));
    ext.Call(0x559470, {ram.U32(self + 0x2cc), ram.U32(self + 0x2d4), 0, 0});
    ext.Call(0x559330, {ram.U32(self + 0x2cc)});
    reset(self + 0x3f4);
    for (uint32_t i = 0; i < 3; ++i)
        ram.W32(self + 0x470 - 4 * i, 0);
    for (uint32_t group = 0; group < 4; ++group) {
        reset(self + 0x474 + 0x1a0 * group);
        for (uint32_t i = 0; i < 11; ++i)
            ram.W32(self + 0x610 + 0x1a0 * group - 4 * i, 0);
    }
}
void StopCarAudio(const GuestRam &ram, uint32_t self, uint32_t hard, ReplayExternals &ext) {
    if (!ram.U32(self + 0xb38))
        return;
    ram.W32(self + 0xb38, 0);
    for (uint32_t i = 0; i < 2; ++i)
        ext.Call(0x559378, {ram.U32(self + 0x28 + 4 * i)});
    for (uint32_t i = 0; i < 2; ++i)
        StopRaceSound(ram, self + 0x278 + 32 * i, hard, ext);
    ext.Call(0x559378, {ram.U32(self + 0x2cc)});
    for (uint32_t i = 0; i < 3; ++i)
        StopRaceSound(ram, self + 0x408 + 32 * i, hard, ext);
    for (uint32_t group = 0; group < 4; ++group)
        for (uint32_t i = 0; i < 11; ++i)
            StopRaceSound(ram, self + 0x488 + 0x1a0 * group + 32 * i, hard, ext);
}
} // namespace gt4::game::race
