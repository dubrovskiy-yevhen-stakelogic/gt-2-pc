#pragma once
#include "game/strobe/properties.h"
namespace gt4::game::strobe {
uint32_t FocusCandidate(const GuestRam &ram, uint32_t origin, uint32_t first, uint32_t second);             // 004759b0
uint32_t FocusNext(const GuestRam &ram, uint32_t direction, uint32_t head, uint32_t selected, uint32_t sp); // 00475af0
void RuntimeSelectFocus(const GuestRam &ram, uint32_t runtime, uint32_t selected, uint32_t sp,
                        PropertyExternals &ext); // 00475870
uint32_t RuntimePointer(const GuestRam &ram, uint32_t runtime, uint32_t x, uint32_t y, uint32_t sp,
                        PropertyExternals &ext); // 004765b0
uint32_t ButtonEvent(const GuestRam &ram, uint32_t button, uint32_t runtime, uint32_t event, uint32_t sp,
                     PropertyExternals &ext);                                // 004850f0
void InputKey(const GuestRam &ram, uint32_t input, uint32_t key, bool down); // 0047d080 / 0047d0b8
uint32_t RuntimeButton(const GuestRam &ram, uint32_t runtime, bool down, uint32_t sp,
                       PropertyExternals &ext); // 00476500 / 00476558
uint32_t RuntimeKey(const GuestRam &ram, uint32_t runtime, uint32_t key, bool down, uint32_t sp,
                    PropertyExternals &ext); // 00476380 / 00476478
uint32_t ResultInput(const GuestRam &ram, uint32_t self, uint32_t runtime, uint32_t pad, uint32_t sp,
                     PropertyExternals &ext); // 003ebf40
uint32_t RuntimeFocusKey(const GuestRam &ram, uint32_t runtime, uint32_t key, uint32_t sp,
                         PropertyExternals &ext); // 00475bb0
} // namespace gt4::game::strobe
