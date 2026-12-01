#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/session_ram.h"
#include <initializer_list>

namespace gt4::game::strobe {
using race::GuestRam;
int32_t FrameAction(const GuestRam &ram, uint32_t timeline, int32_t frame); // 0x004749b8
uint32_t LabelFrame(const GuestRam &ram, uint32_t timeline, uint32_t name); // 0x00474a40
uint32_t Read16(const GuestRam &ram, uint32_t cursor);                      // 0x00481698
uint32_t Read32(const GuestRam &ram, uint32_t cursor);                      // 0x004816c0
void SpriteSeek(const GuestRam &ram, uint32_t sprite, uint32_t frame);      // 0x00480638
void RuntimeSeek(const GuestRam &ram, uint32_t runtime, uint32_t frame);    // 0x00475738
void RuntimeStop(const GuestRam &ram, uint32_t runtime);                    // 0x004757c0
struct Externals {
    virtual ~Externals() = default;
    // 0x004765b0 takes raw f12/f13 bits; the other boundaries use integer arguments.
    virtual void Call(uint32_t function, std::initializer_list<uint32_t> args) = 0;
};
void ApplySeek(const GuestRam &ram, uint32_t sprite);                                        // 0x0047fce0
void SpriteDispatch(const GuestRam &ram, uint32_t sprite, uint32_t runtime, Externals &ext); // 0x0047fcf8
void ResetFocus(const GuestRam &ram, uint32_t runtime, Externals &ext);                      // 0x004756f8
void Advance(const GuestRam &ram, uint32_t runtime, Externals &ext);                         // 0x004756c0
void SelectFocus(const GuestRam &ram, uint32_t runtime, uint32_t selected, Externals &ext);  // 0x00475870
void SpriteStep(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t parentFrame,
                Externals &ext);                                                                         // 0x0047fd60
void SpriteActions(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp, Externals &ext); // 0x0047fec0
} // namespace gt4::game::strobe
