#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include <initializer_list>
#include "game/race/session_ram.h"
namespace gt4::game::race {
struct ResultExternals {
    virtual ~ResultExternals() = default;
    // 0x00477460 returns raw f0 bits; other boundaries return the integer v0.
    virtual int64_t Call(uint32_t function, std::initializer_list<uint32_t> args) = 0;
    virtual int64_t CallAt(uint32_t, uint32_t function, std::initializer_list<uint32_t> args) {
        return Call(function, args);
    }
    virtual void ScriptTick(uint32_t script, uint32_t dt) = 0; // 0x00475488(a0, f12)
};
void ResultBaseEvents(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t sp,
                      ResultExternals &ext); // 0x003e05a0
void ResultEntryFinalized(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t entry,
                          ResultExternals &ext); // 003dfcc8
void ResultArcadeEvents(const GuestRam &ram, uint32_t self, uint32_t org, uint32_t view, uint32_t sp,
                        ResultExternals &ext);                                           // 0x003df978
void ResultSelect(const GuestRam &ram, uint32_t self, uint32_t index);                   // 0x003dfa98
void ResultSetEntry(const GuestRam &ram, uint32_t self, uint32_t index, uint32_t entry); // 0x003dfc28
void ResultRefreshRow(const GuestRam &ram, uint32_t self, uint32_t index, uint32_t info,
                      ResultExternals &ext);                                              // 0x003dfbc8
void ResultOrder(const GuestRam &ram, uint32_t self, uint32_t org, ResultExternals &ext); // 0x003dfae0
uint32_t ResultCommand(const GuestRam &ram, uint32_t output, uint32_t self, uint32_t method, uint32_t argc,
                       uint32_t stack, uint32_t sp, ResultExternals &ext); // 0x003df3b8
} // namespace gt4::game::race
