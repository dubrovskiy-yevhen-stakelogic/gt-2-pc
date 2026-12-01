#include "game/race/pause_flow.h"
#include "game/strobe/construct.h"
#include "game/race/replay_transition.h"
#include "game/race/display_options.h"
#include "ee/fpu.h"

namespace gt4::game::race {
bool RacePauseButtons(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext) {
    if (ram.U32(race + 0xcd0)) return true;
    const uint32_t mode = ram.U32(race + 0xcc8);
    if (mode >= 2) return ReplayPauseButtons(ram, race, sp, ext);
    const uint32_t vt = ram.U32(race + 100);
    const auto target = [&](uint32_t slot, uint32_t fn) { return ram.S16(vt + slot) == 0 && ram.U32(vt + slot + 4) == fn; };
    const bool solitaire = target(0x230, 0x3ea948);
    if ((!target(0x230, 0x3d5eb0) && !solitaire) || !target(0x4c0, 0x38b788) || !target(0xb8, 0x38b778) ||
        !target(0x4b0, 0x38b428) || !target(0x2b8, 0x38aab0)) return false;
    const uint32_t controller = race + (solitaire ? (ram.U32(ram.U32(race + 0x6c) + 0xe0) ? 0xe84c : 0xe48c) : 0x123cc);
    const uint32_t pressed = ram.U32(controller + 0x198) & 1 ?
        (ram.U32(controller + 0x1b8) ^ ram.U32(controller + 0x188)) & ram.U32(controller + 0x188) : 0;
    const uint32_t org = ram.U32(race + 0x6c);
    if (pressed & 0x40) {
        if (ram.U32(race + 0xcdc)) {
            if (!ArcadeScheduleExit(ram, race, 2, 0x3f000000, 0x3f000000)) return false;
        } else if (ee::FpuLt(ram.U32(org + 0xd4), 0))
            ext.InvokeAt(sp - 16, 0x38b428, {race, ram.U32(race + 0xe400)});
    }
    if ((pressed & 0x80) && mode == 1 && ee::FpuLt(ram.U32(org + 0xd4), 0))
        ext.InvokeAt(sp - 16, 0x38b428, {race, ram.U32(race + 0xe404)});
    return true;
}
bool TogglePausedRaceHud(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext) {
    if (ram.U32(race + 0xcc8)) return true;
    const uint32_t vt = ram.U32(race + 100);
    const uint32_t getter = ram.U32(vt + 0x234);
    if (ram.S16(vt + 0xa8) || ram.U32(vt + 0xac) != 0x387ed0 ||
        ram.S16(vt + 0x230) || (getter != 0x3d5eb0 && getter != 0x3ea948)) return false;
    const uint32_t controller = race + (getter == 0x3ea948 ? (ram.U32(ram.U32(race + 0x6c) + 0xe0) ? 0xe84c : 0xe48c) : 0x123cc);
    const uint32_t held = ram.U32(controller + 0x188);
    if (held != 0x80 || !(ram.U32(controller + 0x198) & 1) || (ram.U32(controller + 0x1b8) & 0x80)) return true;
    const uint32_t display = ram.U32(race + 0xe420);
    if (!display) return true;
    // The original dynamic_cast accepts RaceDisplay. Unknown subclasses require their own binding.
    if (ram.U32(display) != 0x67e278 && ram.U32(display) != 0x680d00) return false;
    // Lazy GCC type_info objects touched by the original dynamic_cast (005f6a70/005f76f8).
    if (!ram.U32(0x6d5f98)) { ram.W32(0x6d5f98, 0x6a00c8); ram.W32(0x6d5f9c, 0x68a288); }
    if (!ram.U32(0x88f330)) { ram.W32(0x88f338, 0x6d5f98); ram.W32(0x88f330, 0x6a1258); ram.W32(0x88f334, 0x68a258); }
    ram.W32(display + 0x5c, ram.U32(display + 0x5c) ^ 4);
    ApplyDisplayModeMask(ram, display, ram.U32(display + 0x20));
    ram.W8(display + 0x31, 1);
    const uint32_t step = ram.U32(display) + 0x10;
    ext.InvokeAt(sp - 48, ram.U32(step + 4), {display + static_cast<uint32_t>(ram.S16(step)), 0}); // raw f12 dt=0
    return true;
}
void DrawSimplePause(const GuestRam &ram,uint32_t viewport,PauseDrawTarget &target) {
    target.Invoke(0x4aa168,{0x80000000});
    target.Invoke(0x4a1638,{6});
    target.Invoke(0x4a2808,{0x44,0x3f800000});
    const uint32_t height=ram.U32(viewport+12)<<(ram.U32(viewport+0x38)?1:0);
    const int32_t top=static_cast<int32_t>(height*438u)/480;
    target.Invoke(0x4a6140,{0,static_cast<uint32_t>(top),ram.U32(viewport+8),height});
    uint32_t font=ram.U32(0x624980);
    ram.W32(font+0x1c,0x44200000);ram.W32(font+0x20,0x43e00000);
    // 00490700 integer rectangle setter, including the original 448-line font coordinate space.
    ram.W32(font+0x5c,ee::FpuCvtSW(640));ram.W32(font+0x60,ee::FpuCvtSW(448));
    ram.W32(font+0x54,0);ram.W32(font+0x58,ee::FpuCvtSW(408));
    target.Invoke(0x490290,{font,0x6a2b48});
    font=ram.U32(0x624980);
    ram.W32(font+0x44,0x80a7a5a5);ram.W32(font+0x4c,1);ram.W32(font+0x64,5);
    const uint32_t text=target.Invoke(0x3aeae8,{0x6a2b58});
    target.Invoke(0x4909e0,{ram.U32(0x624980),text?text:0x6a2b70});
}
bool ReplayPauseButtons(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext) {
    if (!ArcadeReplayExitButton(ram, race))
        return false;
    if (ram.U32(race + 0xcd0))
        return true;
    const uint32_t ctl = race + 0x123cc;
    const uint32_t pressed =
        ram.U32(ctl + 0x198) & 1 ? (ram.U32(ctl + 0x1b8) ^ ram.U32(ctl + 0x188)) & ram.U32(ctl + 0x188) : 0;
    if ((pressed & 0x80) && !ee::FpuLe(0, ram.U32(ram.U32(race + 0x6c) + 0xd4))) {
        const uint32_t slot = ram.U32(race + 100) + 0x4b0;
        ext.InvokeAt(sp - 16, ram.U32(slot + 4), {race + static_cast<uint32_t>(ram.S16(slot)), ram.U32(race + 0xe404)});
    }
    return true;
}
void PausedRaceFrame(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext) {
    if (!ram.U32(race + 0xe418))
        return;
    const auto invoke = [&](uint32_t slot, std::initializer_list<uint32_t> tail) {
        const uint32_t at = ram.U32(race + 100) + slot, self = race + static_cast<uint32_t>(ram.S16(at));
        if (tail.size() == 0)
            return ext.InvokeAt(sp - 16, ram.U32(at + 4), {self});
        return ext.InvokeAt(sp - 16, ram.U32(at + 4), {self, *tail.begin()});
    };
    const uint32_t controller = invoke(0x238, {}), pause = ram.U32(race + 0xe418);
    const uint32_t slot = ram.U32(pause + 8) + 0x20;
    const uint32_t result = ext.InvokeAt(
        sp - 16, ram.U32(slot + 4), {pause + static_cast<uint32_t>(ram.S16(slot)), controller, ram.U32(race + 0x6c)});
    if (result == 3)
        invoke(0x4b8, {});
    else if (result >= 2 && result <= 5) {
        const uint32_t at = ram.U32(race + 100) + 0x2b8;
        // Last two raw words represent f12/f13 (delay and fade) for this native ABI.
        ext.InvokeAt(sp - 16, ram.U32(at + 4),
                     {race + static_cast<uint32_t>(ram.S16(at)),
                      result == 2   ? 3u
                      : result == 4 ? 2u
                                    : 4u,
                      0, 0});
    }
    if (const uint32_t director = ram.U32(race + 0xe424)) {
        ram.W32(director + 0x7c, 1);
        invoke(0x470, {1});
    }
    ext.InvokeAt(sp - 16, 0x38bb60, {race});
}
bool SetCoursePaused(const GuestRam &ram, uint32_t pack, bool paused) {
    if (!paused) {
        ram.W32(0x6214dc, 0x3c888888);
        return true;
    }
    for (const uint32_t offset : {4u, 0x54u, 0x58u, 0x14u, 0x24u}) {
        if (const uint32_t model = ram.U32(pack + offset)) {
            const uint32_t instance = ram.U32(model + 0x7c);
            for (uint32_t i = 0; i < ram.U16(model + 0x24); ++i) {
                const uint32_t fn = ram.U32(ram.U32(instance + 0x10) + 4 * i);
                if (fn && fn != 0x396278 && fn != 0x396288)
                    return false;
            }
        }
    }
    ram.W32(0x6214dc, 0);
    for (const uint32_t offset : {4u, 0x54u, 0x58u, 0x14u, 0x24u}) {
        if (const uint32_t model = ram.U32(pack + offset)) {
            const uint32_t instance = ram.U32(model + 0x7c);
            for (uint32_t i = 0; i < ram.U16(model + 0x24); ++i) {
                const uint32_t fn = ram.U32(ram.U32(instance + 0x10) + 4 * i);
                if (fn) {
                    const uint32_t state = ram.U32(instance + 0xc) + 4u * ram.U16(ram.U32(model + 0x4c) + 8 * i + 6);
                    ram.W32(state, ram.U32(fn == 0x396278 ? 0x6214d8 : 0x6214dc));
                }
            }
        }
    }
    return true;
}
void EnterRacePause(const GuestRam &ram, uint32_t race, uint32_t pause, uint32_t sp, strobe::PropertyExternals &ext) {
    if (!pause)
        pause = ram.U32(race + 0xe400);
    ram.W32(race + 0xe418, pause);
    if (!pause)
        return;
    PauseLimit(ram, pause, ram.U32(ram.U32(race + 0x6c) + 0xd0));
    ram.W32(race + 0xcd8, 1); // 0038b798 -> 00389d30, selected pause is nonzero.
    const uint32_t slot = ram.U32(race + 100) + 0x2d0;
    ext.InvokeAt(sp - 16, ram.U32(slot + 4), {race + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot)))});
    ext.InvokeAt(sp - 16, 0x396a90, {ram.U32(ram.U32(ram.U32(race + 0x6c) + 0x80) + 4), 1});
}
void LeaveRacePause(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext) {
    ram.W32(race + 0xd30, 0);
    ram.W32(race + 0xcd8, 0);
    const uint32_t slot = ram.U32(race + 100) + 0x2c8;
    ext.InvokeAt(sp - 16, ram.U32(slot + 4), {race + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(slot)))});
    ext.InvokeAt(sp - 16, 0x396a90, {ram.U32(ram.U32(ram.U32(race + 0x6c) + 0x80) + 4), 0});
    ram.W32(race + 0xe418, 0);
}
void SimplePauseConstruct(const GuestRam &ram, uint32_t self) {
    ram.W32(self, 0);
    ram.W32(self + 4, 0);
    ram.W32(self + 8, 0x681b60);
}
uint32_t SimplePauseFrame(const GuestRam &ram, uint32_t self, uint32_t controller) {
    const uint32_t pressed =
        ram.U32(controller + 0x198) & 1
            ? (ram.U32(controller + 0x1b8) ^ ram.U32(controller + 0x188)) & ram.U32(controller + 0x188)
            : 0;
    if (pressed & 0xa0) {
        ram.W32(self, 0);
        return 3;
    }
    return PauseTimedOut(ram, self) ? 2u : 0u;
}
void PauseConstruct(const GuestRam &ram, uint32_t self) {
    for (uint32_t off = 0; off <= 0x34; off += 4)
        ram.W32(self + off, 0);
    ram.W32(self + 8, 0x681b28);
    ram.W32(self + 0x1c, 1);
    ram.W32(self + 0x30, 1);
}
void PauseLimit(const GuestRam &ram, uint32_t self, uint32_t seconds) {
    ram.W32(self + 4, seconds * 60u);
}
bool PauseTimedOut(const GuestRam &ram, uint32_t self) {
    if (!ram.U32(self + 4))
        return false;
    const uint32_t next = ram.U32(self) + 1;
    ram.W32(self, next);
    return static_cast<int32_t>(next) > ram.S32(self + 4);
}
void PauseInitialize(const GuestRam &ram, uint32_t self, uint32_t sp, strobe::PropertyExternals &ext) {
    for (uint32_t off : {0u, 0xcu, 0x20u, 0x24u})
        ram.W32(self + off, 0);
    if (!ram.U32(self + 0x10))
        return;
    const uint32_t runtime = ext.Allocate(16, 0x19c);
    strobe::RuntimeConstruct(ram, runtime, ram.U32(self + 0x10), 0, ram.U32(self + 0x18), sp - 32, ext);
    ram.W32(self + 0x14, runtime);
    ram.W32(runtime + 0x30, 0x3c2f98);
    ram.W32(runtime + 0x34, self);
    ram.W32(runtime + 0x10, 1);
}
void PauseStop(const GuestRam &ram, uint32_t self, uint32_t sp, strobe::PropertyExternals &ext) {
    if (const uint32_t runtime = ram.U32(self + 0x14))
        strobe::RuntimeDestroy(ram, runtime, sp - 48, ext);
    ram.W32(self + 0x14, 0);
}
uint32_t PauseFrame(const GuestRam &ram, uint32_t self, uint32_t controller, uint32_t org, uint32_t sp,
                    strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 48;
    if (org) {
        if (ext.InvokeAt(frame, 0x3b7668, {org + 0xf4, 22, 0, 1}))
            ram.W32(self + 0x20, 1);
        if (ext.InvokeAt(frame, 0x3b7668, {org + 0xf4, 23, 0, 1}))
            ram.W32(self + 0x24, 1);
    }
    if (ram.U32(self + 0x20))
        return 3;
    if (ram.U32(self + 0x24))
        return 4;
    if (!ram.U32(self + 0xc)) {
        ram.W32(self + 0xc, 1);
        if (ram.U32(self + 0x14) && ram.U32(self + 0x18))
            ext.InvokeAt(frame, 0x4751d0, {ram.U32(self + 0x14), 0});
    }
    ram.W32(self + 0x1c, 1);
    if (ram.U32(self + 0x14))
        ext.InvokeAt(frame, 0x475488, {ram.U32(self + 0x14), 0x3c888888});
    uint32_t input = 0;
    if (ram.U32(self + 0x18)) {
        input = ext.InvokeAt(frame, 0x3ebf40, {ram.U32(self + 0x18), ram.U32(self + 0x14), controller});
        if (ram.U32(self + 0x18) && ram.U32(ram.U32(self + 0x18) + 0x18)) {
            ram.W32(self, 0);
            ram.W32(self + 0xc, 0);
            return 3;
        }
    }
    const uint32_t result = ram.U32(self + 0x1c);
    if (input)
        ram.W32(self, 0);
    else if (PauseTimedOut(ram, self)) {
        ram.W32(self + 0xc, 0);
        return 2;
    }
    return result;
}
uint32_t PauseCommand(const GuestRam &ram, uint32_t output, uint32_t self, uint32_t method, uint32_t argc,
                      uint32_t stack, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 80, name = ram.U32(method), length = ram.U32(name - 16);
    const auto prefix = [&](uint32_t literal) {
        uint32_t n = 0;
        while (ram.U8(literal + n)) {
            if (n >= length || ram.U8(name + n) != ram.U8(literal + n))
                return false;
            ++n;
        }
        return true;
    };
    const auto same = [&](uint32_t a, uint32_t b) {
        for (uint32_t n = 0;; ++n) {
            if (ram.U8(a + n) != ram.U8(b + n))
                return false;
            if (!ram.U8(a + n))
                return true;
        }
    };
    const auto topText = [&] { return ext.InvokeAt(frame, 0x4772a8, {ram.U32(stack + 8) - 8}); };
    const auto drop = [&](uint32_t count) { ext.InvokeAt(frame, 0x480fa0, {stack, count}); };
    uint32_t type = 1;
    if (prefix(0x6a2a80))
        ext.InvokeAt(frame, 0x4857c8, {topText()});
    else if (prefix(0x6a2a90)) {
        const uint32_t channel = same(topText(), 0x6a2a70) ? 0u : 1u;
        ext.InvokeAt(frame, 0x480f78, {stack});
        const uint32_t value = ext.InvokeAt(frame, 0x477460, {ram.U32(stack + 8) - 8});
        drop(argc - 1);
        const uint32_t options = ram.U32(0x622f4c) + (ram.U32(self + 0x34) ? 0x39e44u : 0x39e34u);
        ram.W32(options + channel * 4, ee::FpuCvtWS(value));
        ram.W32(output, type);
        return output;
    } else if (prefix(0x6a2a98)) {
        const uint32_t channel = same(topText(), 0x6a2a70) ? 0u : 1u;
        drop(argc);
        const uint32_t options = ram.U32(0x622f4c) + (ram.U32(self + 0x34) ? 0x39e44u : 0x39e34u);
        ram.W32(output + 4, ee::FpuCvtSW(ram.U32(options + channel * 4)));
        ram.W32(output, 6);
        return output;
    } else if (prefix(0x6a2aa8)) {
        const uint32_t text = topText();
        if (same(text, 0x6a2ab8))
            ram.W32(self + 0x1c, 4);
        else if (same(text, 0x6a2ac0))
            ram.W32(self + 0x1c, 5);
        else if (same(text, 0x6a2ac8))
            ram.W32(self + 0x1c, 3);
        if (ram.U32(self + 0x1c) != 4)
            ram.W32(self + 0xc, 0);
    } else {
        uint32_t flag = 0;
        if (prefix(0x6a2ad8))
            flag = 0x28;
        else if (prefix(0x6a2ae8))
            flag = 0x30;
        else if (prefix(0x6a2b00))
            flag = 0x2c;
        if (flag) {
            drop(argc);
            ram.W32(output + 4, ram.U32(self + flag) ? 0x3f800000 : 0);
            ram.W32(output, 6);
            return output;
        }
        if (prefix(0x6a2b10)) {
            if (const uint32_t runtime = ram.U32(self + 0x14)) {
                ram.W32(runtime + 0x14, 0);
                ram.W32(runtime + 0x18, 1);
            }
        } else if (prefix(0x6a2b28)) {
            if (const uint32_t runtime = ram.U32(self + 0x14)) {
                ram.W32(runtime + 0x18, 1);
                ram.W32(runtime + 0x14, 1);
            }
        }
    }
    drop(argc);
    ram.W32(output, type);
    return output;
}
} // namespace gt4::game::race
