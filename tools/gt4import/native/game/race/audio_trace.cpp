#include "game/race/audio_trace.h"

#include <cstdlib>

namespace gt4::game::race {

namespace {
constexpr uint32_t kOneShots = 0x00650500u, kOneShotCount = 48, kOneShotSize = 0x34;
constexpr uint32_t kSePool = 0x00650ec8u, kSeCount = 12, kSeSize = 0x70;
constexpr uint32_t kPlayers = 0x0064fbf8u, kPlayerCount = 24, kPlayerSize = 0x58;

std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}

std::string Obj(uint32_t a) {
    if (a >= kOneShots && a < kOneShots + kOneShotCount * kOneShotSize && (a - kOneShots) % kOneShotSize == 0) return "os";
    if (a >= kSePool && a < kSePool + kSeCount * kSeSize && (a - kSePool) % kSeSize == 0) return "se";
    if (a >= kPlayers && a < kPlayers + kPlayerCount * kPlayerSize && (a - kPlayers) % kPlayerSize == 0)
        return "P" + std::to_string((a - kPlayers) / kPlayerSize);
    return Hex(a);
}

std::string Words(const AudioTraceRead& read, uint32_t at, uint32_t n) {
    std::string s;
    for (uint32_t i = 0; i < n; ++i) s += (i ? "," : "") + Hex(read(at + 4 * i));
    return s;
}
} // namespace

bool IsSddrvCode(uint32_t pc) {
    return (pc >= 0x00558d00u && pc < 0x0055ed00u) || (pc >= 0x00611000u && pc < 0x00612000u);
}

std::string FormatSddrvCall(uint32_t fn, const uint32_t* a, size_t n, const AudioTraceRead& read) {
    auto arg = [&](size_t i) { return i < n ? a[i] : 0u; };
    switch (fn) {
    // IOP reply latch (copies the SPUP status reply 0x00873dc0 -> 0x00873e40 when client +0x3f8 is set): an input
    // from the IOP, not a command; the native runtime writes the voice status directly (sddrv.h kVoiceStatus).
    case 0x0055e4e0: return {};
    case 0x0055a5f0: return "oneshot_alloc prio=" + Hex(arg(0));
    case 0x0055a1f8:
        return "oneshot_init " + Obj(arg(0)) + " bank=" + Hex(arg(1)) + " prog=" + Hex(arg(2)) + " x=" + Hex(arg(3)) +
               " free=" + Hex(arg(4));
    case 0x0055a2b8: return "oneshot_params " + Obj(arg(0)) + " w=" + Words(read, arg(1), 6);
    case 0x0055a258: return "oneshot_stop " + Obj(arg(0)) + " hard=" + Hex(arg(1));
    case 0x0055c488: return "se_alloc";
    case 0x0055c4a8: return "sq_alloc";
    case 0x0055a730: return "seqparams_reset";
    case 0x0055acf0: return "seqparams_set " + Obj(arg(0)) + " p=" + Words(read, arg(1), 10);
    case 0x0055b1e0:
        return "se_start " + Obj(arg(0)) + " bank=" + Hex(arg(1)) + " group=" + Hex(arg(2)) + " index=" + Hex(arg(3));
    case 0x0055bb30: case 0x0055b250: return "seq_stop " + Obj(arg(0)) + " hard=" + Hex(arg(1));
    case 0x00559808: return "engine_alloc";
    case 0x00559470:
        return "engine_init " + Obj(arg(0)) + " hdr=" + Hex(arg(1)) + " table=" + Hex(arg(2)) + " prio=" + Hex(arg(3));
    case 0x00559330: return "engine_start " + Obj(arg(0));
    case 0x00559378: return "engine_stop " + Obj(arg(0));
    case 0x005595c8: return "engn_relocate " + Hex(arg(0)) + " spu=" + Hex(arg(1));
    // block +0x18c / +0x18e with core flag 2: PDISPU2 .text 0x15b8 -> libsd param 0x0b80 / 0x0c80 (effect return)
    case 0x0055cd18: return "evol mgr=" + Hex(arg(0)) + " core=" + Hex(arg(1)) + " l=" + Hex(arg(2)) + " r=" + Hex(arg(3));
    default: {
        std::string s = "call " + Hex(fn);
        for (size_t i = 0; i < 4; ++i) s += " " + Hex(arg(i));
        return s;
    }
    }
}

std::string FormatEnginePlayers(const AudioTraceRead& read) {
    std::string s = "players";
    for (uint32_t i = 0; i < kPlayerCount; ++i) {
        const uint32_t p = kPlayers + i * kPlayerSize;
        const uint32_t st = read(p + 0x54);
        if (!st) continue;
        s += " P" + std::to_string(i) + ":" + Hex(st) + "," + Hex(read(p + 0x30)) + "," + Hex(read(p + 0x40)) + "," +
             Hex(read(p + 0x44)) + "," + Hex(read(p + 0x48)) + "," + Hex(read(p + 0x4c)) + "," + Hex(read(p + 0x50));
    }
    return s;
}

std::string FormatCarAudioParams(const AudioTraceRead& read, uint32_t params) {
    return "carparams " + Words(read, params, 0x2cc / 4);
}

std::string FormatCarAudioInputs(const AudioTraceRead& read, uint32_t entry, uint32_t manager) {
    const uint32_t car = read(entry + 0x18);
    std::string s = "carin pos " + Words(read, car + 0x888, 12) + " set " + Words(read, read(car + 4) + 0xcbf8, 8);
    if (manager) {
        const uint32_t view = manager + 412 * read(manager + 0x9bc), cam = read(view + 316);
        s += " view " + Hex(read(manager + 0x9bc)) + " cam " + Hex(cam);
        if (cam) {
            const uint32_t vt = read(cam);
            for (uint32_t axis = 0; axis < 3; ++axis) {
                const uint32_t obj = cam + static_cast<uint32_t>(static_cast<int16_t>(read(vt + 0x20 + 8 * axis) & 0xffff));
                s += " " + Hex(read(obj + 16 + 4 * axis)) + "," + Hex(read(obj + 124 + 4 * axis));
            }
        }
        if (std::getenv("GT4_AUDIO_TRACE_CAMDUMP"))
            s += " mgrdump " + Words(read, manager, 3120 / 4) + " camdump " + (cam ? Words(read, cam, 1300 / 4) : std::string());
    }
    return s;
}

std::string FormatAudioGlobals(const AudioTraceRead& read) {
    return "gain " + Words(read, 0x006213d4u, 8) + " fade " + Words(read, 0x0088f2d0u, 4) + " mode " + Hex(read(0x006518c8u));
}

void AudioTrace::Line(const std::string& text) const {
    if (!file || text.empty()) return;
    std::fprintf(file, "%llu %s\n", static_cast<unsigned long long>(step ? *step : 0), text.c_str());
}

AudioTrace*& ActiveAudioTrace() {
    static AudioTrace* active = nullptr;
    return active;
}

} // namespace gt4::game::race
