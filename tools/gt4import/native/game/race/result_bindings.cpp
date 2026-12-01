// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/result_bindings.h"
#include "game/race/pit_menu.h"
#include "game/strobe/object_init.h"
#include "game/race/result_flow.h"
#include "game/race/result_lifecycle.h"
#include "game/race/license_result.h"
#include "game/race/license_display.h"
#include "game/race/pause_flow.h"
#include "game/race/display_frame.h"
#include "game/race/replay_bindings.h"
#include "game/race/session_events.h"
#include "game/race/race_vf38.h"
#include "game/strobe/sprite_members.h"
#include "game/strobe/text.h"
#include "game/strobe/actions.h"
#include "game/strobe/runtime.h"
#include "game/strobe/scene.h"
#include "game/strobe/input.h"
#include "game/strobe/construct.h"
#include "game/strobe/asset.h"
#include "game/strobe/sound.h"
#include "ee/fpu.h"
#include <stdexcept>
#include <string>

namespace gt4::game::race {
namespace {
struct QueueOnly : SessionExternals {
    const GuestRam &ram;
    uint32_t list;
    QueueOnly(const GuestRam &memory, uint32_t address) : ram(memory), list(address) {}
    void EventListLock() override {
        if (ram.U32(list)) throw std::logic_error("Contended native UI event queue");
        ram.W32(list, 1);
        ram.W32(list + 4, 1); // Single-threaded native frame enters with interrupts enabled.
    }
    void EventListUnlock() override { ram.W32(list, ram.U32(list) - 1); }
    [[noreturn]] static void Invalid() { throw std::logic_error("Car operation in results event queue"); }
    void CarStateRetire(uint32_t) override { Invalid(); }
    void CarStateMode2(uint32_t) override { Invalid(); }
    void CarStateFinish(uint32_t) override { Invalid(); }
    void CarStateDefault(uint32_t) override { Invalid(); }
    void CarControlReset(uint32_t) override { Invalid(); }
    void CarControlSelect(uint32_t, uint32_t) override { Invalid(); }
    void CarStartLine(uint32_t) override { Invalid(); }
};
struct ResultBridge : ResultExternals {
    ResultBindings &bindings;
    uint32_t frame;
    ResultBridge(ResultBindings &b, uint32_t sp) : bindings(b), frame(sp) {}
    int64_t Call(uint32_t fn, std::initializer_list<uint32_t> args) override {
        return bindings.InvokeAt(frame, fn, args);
    }
    int64_t CallAt(uint32_t sp, uint32_t fn, std::initializer_list<uint32_t> args) override {
        return bindings.InvokeAt(sp, fn, args);
    }
    void ScriptTick(uint32_t script, uint32_t dt) override { bindings.InvokeAt(frame, 0x475488, {script, dt}); }
};
struct ActionFrame : strobe::PropertyExternals {
    ResultBindings &parent;
    strobe::HeapStorage storage;
    ActionFrame(ResultBindings &b, uint8_t *memory, uint32_t sp) : parent(b), storage(memory, sp) {}
    uint32_t Allocate(uint32_t a, uint32_t n) override { return storage.Allocate(a, n); }
    void Call(uint32_t fn, std::initializer_list<uint32_t> args) override { storage.Call(fn, args); }
    uint32_t Invoke(uint32_t fn, std::initializer_list<uint32_t> args) override { return parent.Invoke(fn, args); }
    uint32_t InvokeAt(uint32_t sp, uint32_t fn, std::initializer_list<uint32_t> args) override {
        return parent.InvokeAt(sp, fn, args);
    }
};
struct TimelineFrame : strobe::Externals {
    ResultBindings &parent;
    uint32_t frame;
    TimelineFrame(ResultBindings &b, uint32_t sp) : parent(b), frame(sp) {}
    void Call(uint32_t fn, std::initializer_list<uint32_t> args) override { parent.InvokeAt(frame, fn, args); }
};
} // namespace
uint32_t ResultBindings::Unbound(uint32_t, uint32_t function, std::initializer_list<uint32_t>) {
    throw std::logic_error("Unbound native results function " + std::to_string(function));
}
uint32_t ResultBindings::InvokeAt(uint32_t sp, uint32_t function, std::initializer_list<uint32_t> args) {
    namespace st = strobe;
    const uint32_t *a = args.begin();
    switch (function) {
    case 0x3e0768:
        ConstructLicenseResult(ram_, a[0]); return a[0];
    case 0x3e08d0: {
        ActionFrame ext(*this, ram_.base, sp - 80);
        LicenseResultInitialize(ram_, a[0], a[1], a[2], sp, ext); return 0;
    }
    case 0x3e09a8:
        LicenseResultResetRace(ram_, a[0]); return 0;
    case 0x3e09d8:
        ram_.W32(a[0] + 0x564, a[1]); LicenseResultResetRace(ram_, a[0]); return 0;
    case 0x3e09f8:
        InvokeAt(sp - 16, 0x3df210, {a[0]}); LicenseResultResetRace(ram_, a[0]); return 0;
    case 0x3e1c28:
        LicenseResultFrame(ram_, a[0], a[1], a[2], sp, *this); return 0;
    case 0x3e1c80:
        LicenseResultSuccess(ram_, a[0], a[1], sp, *this); return 0;
    case 0x3e1ea0:
        LicenseResultFailure(ram_, a[0], a[1], sp, *this); return 0;
    case 0x3e0a28:
    case 0x3e0a50:
        return LicenseResultCommand(ram_, a[0], a[1], a[2], a[3], a[4],
                                    sp - (function == 0x3e0a28 ? 16 : 0), *this);
    case 0x3e1c08: return 0x3e0a28;
    case 0x3e1c18: return 0x3e0e18;
    case 0x3e1bf8: return 0x6a3908;
    case 0x3e20a0: return 0; // original empty ResultLicense vf11
    case 0x387e38: return a[0] + 0x80;
    case 0x3bcb38: return LicenseRaceClass(ram_, a[0], a[1]);
    case 0x38b0e0:
        if (!RacePauseButtons(ram_, a[0], sp, *this)) return Unbound(sp, function, args);
        return 0;
    case 0x38b2b0:
        PausedRaceFrame(ram_, a[0], sp, *this); return 0;
    case 0x47c6a0:   // Strobe named constant (object_init.h)
        return st::NamedConstant(ram_, a[0], a[1], sp, *this);
    case 0x4856f8:   // Strobe built-in method (PUSH) of an object without that member (object_init.h)
        return st::BuiltinMethod(ram_, a[0], a[1], a[2], a[3], a[4], sp, *this);
    case 0x3dcc28:   // pit menu page callback (0x00475d78 of 0x003dcc50) -> 0x003dcfb0 (pit_menu.h)
        return PitMenuCommand(ram_, a[0], a[1], a[2], a[3], a[4], sp - 16, *this);
    case 0x38bb60:
        if (!TogglePausedRaceHud(ram_, a[0], sp, *this)) return Unbound(sp, function, args);
        return 0;
    case 0x39dbb8:
    case 0x3bce70:
        if (!display_) return Unbound(sp, function, args);
        StepRaceDisplay(ram_, a[0], a[1], sp, *display_); return 0;
    case 0x33cf08:
        ram_.W32(0x6186e4, a[1]); return 0;
    case 0x38aab0:
        if (!ArcadeScheduleExit(ram_, a[0], a[1], a[2], a[3])) return Unbound(sp, function, args);
        return 0;
    case 0x3895f8: {
        const uint32_t slot = ram_.U32(a[0] + 100) + 0x230;
        return InvokeAt(sp - 16, ram_.U32(slot + 4), {a[0] + static_cast<uint32_t>(ram_.S16(slot))});
    }
    case 0x3d5eb0:
        return a[0] + 0x123cc;
    case 0x3ea948:
        return a[0] + (ram_.U32(ram_.U32(a[0] + 0x6c) + 0xe0) ? 0xe84c : 0xe48c);
    case 0x38b428:
        EnterRacePause(ram_, a[0], a[1], sp, *this); return 0;
    case 0x38b4b8:
        LeaveRacePause(ram_, a[0], sp, *this); return 0;
    case 0x33c3e8:
    case 0x33c3b0: {
        ReplayBindings audio(ram_.base,sp);
        return audio.Call(function, args);
    }
    case 0x396a90:
        if (!SetCoursePaused(ram_, a[0], a[1] != 0)) return Unbound(sp, function, args);
        return 0;
    case 0x3c39d0:
        SimplePauseConstruct(ram_, a[0]); return 0;
    case 0x3c3a70:
    case 0x3c65d0:
        ram_.W32(a[0], 0); return 0;
    case 0x3c3a90:
        return SimplePauseFrame(ram_, a[0], a[1]);
    case 0x4787b8: {
        const uint32_t tag = ram_.U32(a[0]);
        uint32_t number = st::ValueNumber(ram_, a[0]);
        if (tag == 3 || tag == 4) {
            uint32_t text = 0;
            if (!st::ValueText(ram_, a[0], sp - 48, *this, &text)) return Unbound(sp, function, args);
            uint32_t c = ram_.U8(text);
            while (c == 32 || (c >= 9 && c <= 13)) c = ram_.U8(++text);
            // The original scanf rejects a nonnumeric label. Numeric text conversion remains
            // an explicit boundary until the EE libc scanner is ported and verified.
            const bool hex = a[1] == 16;
            if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.' ||
                c == 'i' || c == 'I' || c == 'n' || c == 'N' ||
                (hex && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))))
                return Unbound(sp, function, args);
            number = 0x7fc00000;
        }
        st::ValueSetNumber(ram_, a[0], number, *this);
        return 0;
    }
    case 0x478968: {
        const uint32_t temporary = sp - 32;
        st::ValueCopy(ram_, temporary, a[0]);
        InvokeAt(temporary, 0x4787b8, {temporary, 10});
        const uint32_t result = ram_.U32(temporary + 4) == 0x7fc00000;
        st::ValueRelease(ram_, temporary, *this);
        return result;
    }
    case 0x3c2d80:
        PauseConstruct(ram_, a[0]); return 0;
    case 0x3c6570:
        PauseLimit(ram_, a[0], a[1]); return 0;
    case 0x3c6598:
        return PauseTimedOut(ram_, a[0]);
    case 0x3c2fc0:
        PauseInitialize(ram_, a[0], sp, *this); return 0;
    case 0x3c3048:
        PauseStop(ram_, a[0], sp, *this); return 0;
    case 0x3c3820:
        return PauseFrame(ram_, a[0], a[1], a[2], sp, *this);
    case 0x3c2f98:
    case 0x3c3260:
        return PauseCommand(ram_, a[0], a[1], a[2], a[3], a[4], sp - (function == 0x3c2f98 ? 16 : 0), *this);
    case 0x480f78:
        st::StackPop(ram_, a[0], *this); return 0;
    case 0x3b7668: {
        QueueOnly queue(ram_, a[0]);
        return FindEvent(ram_, a[0], static_cast<int32_t>(a[1]), a[2], a[3] != 0, queue);
    }
    case 0x4857c8:
        return st::RequestSound(ram_, a[0], sound_, sp);
    case 0x480db8:
        st::StackConstruct(ram_, a[0], a[1], *this);
        return 0;
    case 0x3ae9a0:
        for (uint32_t i = 0; i < 102; ++i) {
            const uint32_t record = 0x621540 + 8 * i, page = ram_.U32(0x621888);
            ram_.W32(ram_.U32(0x621870) + 4 * ram_.U32(record),
                     page ? st::TextTableLookup(ram_, page, ram_.U32(record + 4)) : 0);
        }
        return 0;
    case 0x3e0198:
        ResultClockText(ram_, a[0], static_cast<int32_t>(a[1]));
        return 0;
    case 0x3e0278:
        ResultRowTime(ram_, a[0], static_cast<int32_t>(a[1]), a[2] != 0);
        return 0;
    case 0x3e0348:
        ResultRowLaps(ram_, a[0], static_cast<int32_t>(a[1]), a[2] != 0);
        return 0;
    case 0x3e0030:
    case 0x3e00b0:
        ResultFinishTime(ram_, a[0], a[1], a[2], a[3], function == 0x3e00b0);
        return 0;
    case 0x343b50: {
        const uint32_t conductor = ram_.U32(a[0] + 4), slot = ram_.U32(conductor + 0x10140) + 0x128;
        const int32_t lap = ram_.S16(a[0] + 0x5b0);
        InvokeAt(sp - 32, ram_.U32(slot + 4),
                 {conductor + static_cast<uint32_t>(static_cast<int32_t>(ram_.S16(slot)))});
        return static_cast<uint32_t>(lap > 0 ? lap - (ram_.U8(a[0] + 0x5b6) != 0) : 1);
    }
    case 0x3577f0:
        return ram_.U32(ram_.U32(a[0]));
    case 0x3dfeb0: {
        if (ram_.U32(a[0] + 0x2c + 4 * ram_.U32(a[2] + 0x14))) return 0;
        const uint32_t car = ram_.U32(a[2] + 0x18), mode = ram_.U32(a[0] + 0x50);
        if (mode == 2 || mode == 3 || mode == 4)
            return Unbound(sp, function, args);
        const uint32_t laps = InvokeAt(sp - 48, 0x343b50, {car});
        if (mode == 0 || mode == 1 || mode == 5)
            ResultFinishTime(ram_, a[0], a[1], ram_.U32(mode == 5 ? a[2] + 0x1b0 : car + 0x718), laps, mode == 1);
        return 0;
    }
    case 0x3dfcc8: {
        ResultBridge bridge(*this, sp - 48);
        ResultEntryFinalized(ram_, a[0], a[1], a[2], bridge);
        return 0;
    }
    case 0x3dfbc8: {
        ResultBridge bridge(*this, sp - 48);
        ResultRefreshRow(ram_, a[0], a[1], a[2], bridge);
        return 0;
    }
    case 0x3df1b8:
        return a[1] == ram_.U32(a[0] + 4) || a[1] == ram_.U32(a[0] + 0x64);
    case 0x3dfe20:
        if (ram_.U32(a[0] + 0x10)) {
            ram_.W32(a[0] + 0x4fc, 1);
            ram_.W32(a[0], 1);
            st::RuntimeReset(ram_, ram_.U32(a[0] + 0x5c), 0, sp - 32, *this);
            const uint32_t slot = ram_.U32(a[0] + 12) + 0x58;
            InvokeAt(sp - 32, ram_.U32(slot + 4),
                     {a[0] + static_cast<uint32_t>(static_cast<int32_t>(ram_.S16(slot))), a[1]});
        }
        return 0;
    case 0x3dfe88:
        return InvokeAt(sp - 16, 0x3b76f0, {a[1] + 0xf4, 23, 0, 0});
    case 0x3dee70:
        ResultConstruct(ram_, a[0]);
        return 0;
    case 0x3e0530:
        ResultRowInitialize(ram_, a[0]);
        return 0;
    case 0x3df050: {
        ActionFrame ext(*this, ram_.base, sp - 48);
        ResultInitialize(ram_, a[0], a[1], a[2], sp, ext);
        return 0;
    }
    case 0x3df210: {
        ActionFrame ext(*this, ram_.base, sp - 48);
        ResultStop(ram_, a[0], sp, ext);
        return 0;
    }
    case 0x3df950:
        return 0x3df390;
    case 0x3df960:
        return 0x3df800;
    case 0x3df7c8:
        st::StackDrop(ram_, a[4], static_cast<int32_t>(a[3]), *this);
        ram_.W32(a[0], 1);
        return a[0];
    case 0x485d68:
        st::TextTableRelocate(ram_, a[0], a[1]);
        return 0;
    case 0x485f48:
        return st::TextTablePage(ram_, a[0], a[1]);
    case 0x485fa0:
        return st::TextTableLookup(ram_, a[0], a[1]);
    case 0x3ebe28: {
        const uint32_t page = ram_.U32(0x621888), text = page ? st::TextTableLookup(ram_, page, a[1]) : 0;
        return text ? text : a[1];
    }
    case 0x479be8:
        st::EditTextLocalize(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x474130:
        st::AssetLocalize(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x3ebe80:
        if (a[0]) {
            ram_.W32(sp - 32, 0x3ebe28);
            ram_.W32(sp - 28, 0);
            st::AssetLocalize(ram_, a[0], sp - 32, sp - 32, *this);
        }
        return 0;
    case 0x47d938: {
        const uint32_t parent = ram_.U32(a[0] + 0x58), slot = ram_.U32(parent + 0x5c) + 0x18;
        return InvokeAt(sp - 16, ram_.U32(slot + 4),
                        {parent + static_cast<uint32_t>(static_cast<int32_t>(ram_.S16(slot)))});
    }
    case 0x4807e8:
        if (ram_.U32(a[0] + 0x78)) {
            const uint32_t point = sp - 32;
            ram_.W32(point, ee::FpuSub(ram_.U32(a[1] + 0x4c), ram_.U32(a[1] + 0x54), nullptr));
            ram_.W32(point + 4, ee::FpuSub(ram_.U32(a[1] + 0x50), ram_.U32(a[1] + 0x58), nullptr));
            st::PlacementPoint(ram_, a[0], point, true);
            ram_.W32(a[0] + 0x3c, ee::FpuAdd(ram_.U32(a[0] + 0x3c), ram_.U32(point), nullptr));
            ram_.W32(a[0] + 0x40, ee::FpuAdd(ram_.U32(a[0] + 0x40), ram_.U32(point + 4), nullptr));
            ram_.W32(a[0] + 0x18, ram_.U32(a[0] + 0x3c));
            ram_.W32(a[0] + 0x1c, ram_.U32(a[0] + 0x40));
        }
        return 0;
    case 0x4757d0: {
        const uint32_t head = ram_.U32(a[0] + 0x24);
        if (!head)
            return 0;
        uint32_t selected = head, length = 0;
        if (a[1]) {
            while (ram_.U8(a[1] + length))
                ++length;
            for (uint32_t node = head; node; node = ram_.U32(node + 0x8c)) {
                uint32_t named = node;
                while (!ram_.U32(ram_.U32(named + 0x54) - 16) && ram_.U32(named + 0x58))
                    named = ram_.U32(named + 0x58);
                const uint32_t data = ram_.U32(named + 0x54);
                bool match = ram_.U32(data - 16) >= length;
                for (uint32_t k = 0; match && k < length; ++k)
                    match = ram_.U8(data + k) == ram_.U8(a[1] + k);
                if (match) {
                    selected = node;
                    break;
                }
            }
        }
        st::RuntimeSelectFocus(ram_, a[0], selected, sp - 48, *this);
        return 0;
    }
    case 0x4759b0:
        return st::FocusCandidate(ram_, a[0], a[1], a[2]);
    case 0x475af0:
        return st::FocusNext(ram_, a[0], a[1], a[2], sp);
    case 0x475870:
        st::RuntimeSelectFocus(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x4765b0:
        return st::RuntimePointer(ram_, a[0], a[1], a[2], sp, *this);
    case 0x607448:
    case 0x6065c0:
    case 0x608e38:
    case 0x609e40:
        st::PlacementDestroy(ram_, a[0], a[1], sp, function, *this);
        return 0;
    case 0x4809d8: {
        const uint32_t head = ram_.U32(a[0] + 0xa8);
        uint32_t node = ram_.U32(head);
        while (node != head && st::StringCompare(ram_, ram_.U32(node + 8) + 0x54, a[1], 0, 0xffffffffu))
            node = ram_.U32(node);
        if (node == head)
            return 0;
        const uint32_t child = ram_.U32(node + 8), slot = ram_.U32(child + 0x5c) + 0x48;
        InvokeAt(sp - 16, ram_.U32(slot + 4),
                 {child + static_cast<uint32_t>(static_cast<int32_t>(ram_.S16(slot))), a[2]});
        return 1;
    }
    case 0x47d870:
        return st::PlacementHit(ram_, a[0], a[1]);
    case 0x4806b0:
        return st::SpriteHit(ram_, a[0], a[1], a[2], sp, *this);
    case 0x484ff8:
        st::ButtonStep(ram_, a[0], a[1], a[2], sp, *this);
        return 0;
    case 0x4852f8:
        if (!ram_.U32(a[0] + 0x98)) {
            ram_.W32(a[0] + 0x8c, ram_.U32(a[1] + 0x24));
            ram_.W32(a[1] + 0x24, a[0]);
            if (ram_.U32(a[0] + 0x64))
                ram_.W32(a[1] + 0x28, a[0]);
        }
        return 0;
    case 0x474f38:
        st::RuntimeConstruct(ram_, a[0], a[1], a[2], a[3], sp, *this);
        return 0;
    case 0x4751d0:
        st::RuntimeReset(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x47aa78:
        ram_.W32(a[0] + 0x74, st::ValueBoolean(ram_, a[1]));
        return 0;
    case 0x484a90:
        st::ButtonConstruct(ram_, a[0], a[1], a[2], a[3], a[4], a[5], sp, *this);
        return 0;
    case 0x484b10:
        st::ButtonInitialize(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x4850f0:
        return st::ButtonEvent(ram_, a[0], a[1], a[2], sp, *this);
    case 0x5fe178:
        return 0; // Original virtual query returns zero.
    case 0x47b640:
        return st::SpriteMemberSet(ram_, a[0], a[1], a[2], a[3], sp, *this);
    case 0x47d510:
        return st::PlacementCreate(ram_, a[0], a[1], a[2], a[3], a[4], sp, *this);
    case 0x47fb80:
    case 0x47fa78:
        st::SpriteConstruct(ram_, a[0], a[1], a[2], a[3], a[4], a[5], function == 0x47fb80, sp, *this);
        return 0;
    case 0x4792f8:
        st::EditTextConstruct(ram_, a[0], a[1], a[2], a[4], a[5], sp, *this);
        return 0;
    case 0x47d280:
        st::PlacementConstruct(ram_, a[0], a[1], a[2], a[4], a[5], sp, *this);
        return 0;
    case 0x4816f8:
        st::ScopeConstruct(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x47fc78:
        st::SpriteInitialize(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x475bb0:
        return st::RuntimeFocusKey(ram_, a[0], a[1], sp, *this);
    case 0x3dfc50: {
        uint32_t offset = 0;
        do {
            ram_.W8(a[1] + offset, ram_.U8(a[2] + 0x350c + offset));
        } while (ram_.U8(a[2] + 0x350c + offset++));
        return 0;
    }
    case 0x3ebf40:
        return st::ResultInput(ram_, a[0], a[1], a[2], sp, *this);
    case 0x476500:
    case 0x476558:
        return st::RuntimeButton(ram_, a[0], function == 0x476500, sp, *this);
    case 0x476380:
    case 0x476478:
        return st::RuntimeKey(ram_, a[0], a[1], function == 0x476380, sp, *this);
    case 0x3df978: {
        ResultBridge bridge(*this, sp - 96);
        ResultArcadeEvents(ram_, a[0], a[1], a[2], sp, bridge);
        return 0;
    }
    case 0x3dfae0: {
        ResultBridge bridge(*this, sp - 48);
        ResultOrder(ram_, a[0], a[1], bridge);
        return 0;
    }
    case 0x3b6fd0:
        setup::CarOrderList({ram_.base}, a[0]);
        return 0;
    case 0x475488:
        if (!st::RuntimeTick(ram_, a[0], a[1], sp, *this))
            throw std::logic_error("Strobe tick budget exhausted");
        return 0;
    case 0x4756c0: {
        TimelineFrame timeline(*this, sp - 16);
        st::Advance(ram_, a[0], timeline);
        return 0;
    }
    case 0x4756f8: {
        TimelineFrame timeline(*this, sp - 16);
        st::ResetFocus(ram_, a[0], timeline);
        return 0;
    }
    case 0x47fcf8: {
        TimelineFrame timeline(*this, sp - 32);
        st::SpriteDispatch(ram_, a[0], a[1], timeline);
        return 0;
    }
    case 0x47fd60: {
        TimelineFrame timeline(*this, sp - 128);
        st::SpriteStep(ram_, a[0], a[1], a[2], timeline);
        return 0;
    }
    case 0x47d410:
        st::PlacementStep(ram_, a[0], a[2]);
        return 0;
    case 0x47d1b8:
        st::InputStateStep(ram_, a[0]);
        return 0;
    case 0x480100:
        st::SpritePlacements(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x4801c0:
        return st::SpritePlace(ram_, a[0], a[1], a[2], a[3], sp, *this);
    case 0x4803b8:
        st::SpritePrune(ram_, a[0], sp, *this);
        return 0;
    case 0x47ff48:
        return st::SpriteEvent(ram_, a[0], a[1], a[2], sp, *this);
    case 0x47d968:
        return st::PlacementEvent(ram_, a[0], a[1], a[2], sp, *this);
    case 0x480060:
        st::SpriteFocus(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x47da70:
        return 0; // Original leaf is an empty virtual focus handler.
    case 0x477890:
        if (ram_.U32(a[1]) != 13) return Unbound(sp, function, args);
        return InvokeAt(sp - 96, 0x47a400, {a[0], ram_.U32(a[1] + 4), a[2], a[3], a[4], a[5]});
    case 0x484988: {
        const uint32_t member = st::ObjectFind(ram_, a[1] + 4, a[2]);
        if (member && ram_.U32(member) == 13)
            return InvokeAt(sp - 80, 0x47a5d8, {a[0], ram_.U32(member + 4), a[3], a[4], a[5], a[6], a[7]});
        return InvokeAt(sp - 80, 0x4856f8, {a[0], a[1], a[2], ram_.U32(a[7] + 0x164), a[5]});
    }
    case 0x47a400:
    case 0x47a5d8: {
        const bool method = function == 0x47a5d8;
        const uint32_t frame = sp - (method ? 192u : 176u), callable = a[1];
        const uint32_t count = a[method ? 4 : 3], pool = a[method ? 5 : 4], runtime = a[method ? 6 : 5];
        const uint32_t stack = ram_.U32(runtime + 0x164);
        if (count > (ram_.U32(stack + 8) - ram_.U32(stack + 4)) / 8)
            throw std::logic_error("Strobe function arguments underflow");
        ActionFrame storage(*this, ram_.base, frame);
        ram_.W32(frame + 4, 0);
        const uint32_t head = storage.Allocate(16, 28);
        ram_.W32(frame + 4, head);
        ram_.W32(frame + 8, 0);
        ram_.W8(frame + 12, 0);
        ram_.W32(head, 0);
        ram_.W32(head + 4, 0);
        ram_.W32(head + 8, head);
        ram_.W32(head + 12, head);
        ram_.W32(frame + 16, ram_.U32(callable + 16));
        uint32_t name = ram_.U32(callable + 12);
        for (uint32_t n = 0; n < count; ++n) {
            if (n < ram_.U16(callable + 10)) {
                const uint32_t text = frame - 96;
                st::StringInitText(ram_, text, name, true, storage);
                const uint32_t slot = st::ObjectSlot(ram_, frame, text, false, frame - 96, storage);
                st::ValueAssign(ram_, slot, ram_.U32(stack + 8) - 8, storage);
                while (ram_.U8(name++)) {}
                st::StringRelease(ram_, text, storage);
            }
            st::StackPop(ram_, stack, storage);
        }
        if (method) {
            st::StringInitText(ram_, frame + 48, 0x6ad830, false, storage);
            st::ValueAssign(ram_, st::ObjectSlot(ram_, frame, frame + 48, false, frame, storage), a[3], storage);
            st::StringRelease(ram_, frame + 48, storage);
        }
        uint32_t selectedPool = pool;
        if (ram_.U32(pool + 16) != ram_.U32(callable + 28)) {
            selectedPool = frame + (method ? 64u : 48u);
            for (uint32_t k = 4; k <= 16; k += 4) ram_.W32(selectedPool + k, 0);
            st::ConstantPoolSet(ram_, selectedPool, ram_.U32(callable + 28), storage);
        }
        InvokeAt(frame, 0x481880, {a[0], a[2], ram_.U32(callable + 4), ram_.U16(callable + 8),
                                 selectedPool, frame, runtime});
        if (selectedPool != pool && ram_.U32(selectedPool + 4))
            storage.Call(0x575da0, {ram_.U32(selectedPool + 4)});
        if (ram_.U32(frame + 8)) {
            st::ObjectTreeRelease(ram_, frame, ram_.U32(head + 4), storage);
            ram_.W32(head + 8, head);
            ram_.W32(head + 4, 0);
            ram_.W32(head + 12, head);
            ram_.W32(frame + 8, 0);
        }
        storage.Call(0x575da0, {head});
        return a[0];
    }
    case 0x481880: {
        const st::ActionRequest request{a[0], a[1], a[2], a[3], a[4], a[5], a[6], sp};
        ActionFrame action(*this, ram_.base, sp - 432);
        std::string error;
        if (st::EvaluateCore(ram_, request, action, 100000, &error, &action) != st::ActionStatus::Complete)
            throw std::logic_error("Function action: " + error);
        return a[0];
    }
    case 0x4817e8: {
        const uint32_t pool = sp - 112;
        for (uint32_t k = 4; k <= 16; k += 4)
            ram_.W32(pool + k, 0);
        st::StackClear(ram_, ram_.U32(a[3] + 0x164), *this);
        const st::ActionRequest request{a[0], a[1], ram_.U32(a[2]), ram_.U32(a[2] + 4), pool, a[1], a[3], sp - 112};
        ActionFrame action(*this, ram_.base, sp - 112 - 432);
        std::string error;
        if (st::EvaluateCore(ram_, request, action, 100000, &error, &action) != st::ActionStatus::Complete)
            throw std::logic_error("Result action: " + error);
        ram_.W32(sp - 64, ram_.U32(pool + 4));
        if (ram_.U32(pool + 4))
            Call(0x575da0, {ram_.U32(pool + 4)});
        return a[0];
    }
    case 0x47fec0: {
        TimelineFrame timeline(*this, sp - 48);
        st::SpriteActions(ram_, a[0], a[1], sp, timeline);
        return 0;
    }
    case 0x47b728:
        return st::SpriteBuiltinGet(ram_, a[0], a[1], a[2], sp, *this);
    case 0x47b7c0:
        return st::SpriteMemberGet(ram_, a[0], a[1], a[2], sp, *this);
    case 0x47b8b0:
        return st::SpriteMethod(ram_, a[0], a[1], a[2], a[3], a[4], a[5], sp, *this);
    case 0x47c778:
        return st::KeyMethod(ram_, a[0], a[1], a[2], a[3], a[4], sp, *this);
    case 0x47c4c8:
    case 0x47c528:
        // 0047c4e0/0047c540 save the 64-bit return address at sp-16.
        // Its zero high word survives into SpriteMethod's undefined result
        // payload when an action function subsequently falls through.
        ram_.W32(sp - 12, 0);
        st::StackDrop(ram_, a[3], static_cast<int32_t>(a[2]), *this);
        ram_.W32(a[0], 6);
        ram_.W32(a[0] + 4, a[1] ? ee::FpuCvtSW(ram_.U32(a[1] + (function == 0x47c528 ? 4u : 0u))) : 0xbf800000);
        return a[0];
    case 0x47c590:
    case 0x47c648: {
        const bool down = function == 0x47c590;
        const uint32_t key = down && a[2] ? ee::FpuCvtWS(st::ValueNumber(ram_, ram_.U32(a[3] + 8) - 8)) : 0;
        st::StackDrop(ram_, a[3], static_cast<int32_t>(a[2]), *this);
        const uint32_t temporary = sp - (down ? 64u : 32u);
        ram_.W32(temporary, 1);
        const uint32_t result = down && a[1] && key < 128 ? ram_.U8(a[1] + 0x1c + key) & 1u : 0;
        st::ValueSetBoolean(ram_, temporary, result, *this);
        st::ValueCopy(ram_, a[0], temporary);
        st::ValueRelease(ram_, temporary, *this);
        return a[0];
    }
    case 0x4800f8:
        return a[0] + 0x8c;
    case 0x47af80:
        return st::SpriteParent(ram_, a[0], a[1], sp, *this);
    case 0x47af18: {
        uint32_t root = a[1];
        while (ram_.U32(root + 0x58)) root = ram_.U32(root + 0x58); // 00608fb0
        return st::SpriteValue(ram_, a[0], root, sp, *this);
    }
    case 0x47aaa8:
        return st::SpriteVisible(ram_, a[0], a[1], sp, *this);
    case 0x47aeb0:
        ram_.W32(a[0], 6);
        ram_.W32(a[0] + 4, ee::FpuAdd(ee::FpuCvtSW(ram_.U32(a[1] + 0x64)), 0x3f800000, nullptr));
        return a[0];
    case 0x47aa00: {
        uint32_t text = ram_.U32(a[1] + 0x54);
        const uint32_t length = ram_.U32(text - 16), temporary = sp - 32;
        ram_.W32(temporary, 1);
        if (length) ram_.W8(text + length, 0);
        else text = 0x6ad838;
        st::ValueSetOwnedString(ram_, temporary, text, *this);
        st::ValueCopy(ram_, a[0], temporary);
        st::ValueRelease(ram_, temporary, *this);
        return a[0];
    }
    case 0x47afd8:
    case 0x47b020:
        return st::SpritePlayStop(ram_, a[0], a[1], a[2], a[3], function == 0x47b020, *this);
    case 0x47b1d8:
    case 0x47b208:
        return st::SpriteGoto(ram_, a[0], a[1], a[2], a[3], function == 0x47b208, sp, *this);
    case 0x47b5e0: {
        // Disable the sprite's input through each placement's vf10.
        st::StackDrop(ram_, a[3], static_cast<int32_t>(a[2]), *this);
        const uint32_t slot = ram_.U32(a[1] + 0x5c) + 0x50;
        InvokeAt(sp - 32, ram_.U32(slot + 4), {a[1] + static_cast<uint32_t>(static_cast<int32_t>(ram_.S16(slot)))});
        ram_.W32(a[0], 1);
        return a[0];
    }
    case 0x480d28: {
        uint32_t node = ram_.U32(ram_.U32(a[0] + 0xa8));
        while (node != ram_.U32(a[0] + 0xa8)) {
            const uint32_t child = ram_.U32(node + 8), slot = ram_.U32(child + 0x5c) + 0x50;
            InvokeAt(sp - 64, ram_.U32(slot + 4), {child + static_cast<uint32_t>(static_cast<int32_t>(ram_.S16(slot)))});
            node = ram_.U32(node);
        }
        return 0;
    }
    case 0x47dd10:
        return 0; // Original EditText vf10 is jr ra / nop.
    case 0x485358:
        ram_.W32(a[0] + 0x98, 1); return 0;
    case 0x480970:
        return st::SpriteChildGet(ram_, a[0], a[1], a[2], sp, *this);
    case 0x480a28:
        return st::SpriteValue(ram_, a[0], a[1], sp, *this);
    case 0x479590:
        return st::EditTextValue(ram_, a[0], a[1], sp, *this);
    case 0x479620:
        st::EditTextAssign(ram_, a[0], a[1], sp, *this);
        return 0;
    case 0x47c970:
        return st::TextMemberSet(ram_, a[0], a[1], a[2], sp, *this);
    case 0x47c878: {
        const uint32_t slot = ram_.U32(a[0] + 0x5c) + 0x48;
        return InvokeAt(sp - 16, ram_.U32(slot + 4),
                        {a[0] + static_cast<uint32_t>(static_cast<int32_t>(ram_.S16(slot))), a[1]});
    }
    case 0x3df390:
    case 0x3df3b8: {
        const uint32_t entry = sp - (function == 0x3df390 ? 16u : 0u);
        ResultBridge bridge(*this, entry - 80);
        return ResultCommand(ram_, a[0], a[1], a[2], a[3], a[4], entry, bridge);
    }
    case 0x477460:
        return st::ValueNumber(ram_, a[0]);
    case 0x4772a8: {
        uint32_t text = 0;
        if (!st::ValueText(ram_, a[0], sp, *this, &text))
            throw std::logic_error("Unsupported result text");
        return text;
    }
    case 0x476b30:
        st::ValueSetBoolean(ram_, a[0], a[1], *this);
        return 0;
    case 0x476ae8:
        st::ValueSetString(ram_, a[0], a[1], *this);
        return 0;
    case 0x476768:
        st::ValueCopy(ram_, a[0], a[1]);
        return 0;
    case 0x4768c0:
        st::ValueRelease(ram_, a[0], *this);
        return 0;
    case 0x480fa0:
        st::StackDrop(ram_, a[0], static_cast<int32_t>(a[1]), *this);
        return 0;
    case 0x3b76f0: {
        QueueOnly queue(ram_, a[0]);
        PushEvent(ram_, a[0], static_cast<int32_t>(a[1]), a[2], static_cast<int32_t>(a[3]), queue);
        return 0;
    }
    default:
        return Unbound(sp, function, args);
    }
}
} // namespace gt4::game::race
