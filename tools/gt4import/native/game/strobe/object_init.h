#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/actions.h"

namespace gt4::game::strobe {
// 0x00476d40: output = new object (tag 7) whose +24 holds a copy of constructor. Tag 15 (array marker) moves
// `count` stack values into members "0".."count-1" (0x0057da20 "%d" at 0x006ad5b0, 0x004812c8, 0x00476790);
// other tags drop `count` values (0x00480fa0). `sp` is the caller's stack pointer (the callee frame is sp - 144).
// Constructor tags 3/7/13 (0x004767e8 conversions and the 0x0047a5d8 constructor call) are refused before mutation.
ActionStatus ConstructObject(const GuestRam &ram, uint32_t output, uint32_t constructor, uint32_t count,
                             uint32_t runtime, uint32_t sp, StorageExternals &ext, std::string *error);
// Action opcode 0x42 (InitArray) / 0x43 (InitObject) bodies of 0x00481880. `sp` is the evaluator's frame
// (caller sp - 432); its locals at +160/+176/+192/+208 are the same slots the original uses.
ActionStatus InitArray(const GuestRam &ram, uint32_t runtime, uint32_t sp, StorageExternals &ext,
                       std::string *error);
ActionStatus InitObject(const GuestRam &ram, uint32_t runtime, uint32_t sp, PropertyExternals &ext,
                        std::string *error);
// 0x004855a8(output, object, count, stack): Array PUSH - the top stack value becomes member "<length>" when count != 0
// (0x0057da20 "%d" 0x006ae358, 0x004812c8, 0x00476790), count values dropped, output = number(new length). `sp` = the
// caller's stack pointer (frame sp - 96).
uint32_t ArrayPush(const GuestRam &ram, uint32_t output, uint32_t object, uint32_t count, uint32_t stack, uint32_t sp,
                   StorageExternals &ext);
// 0x004856f8(output, object, &name, stack, count): built-in method `name` (terminated in place) of the table
// 0x00624890 (one entry: PUSH -> ArrayPush); unknown names give an undefined value (tag 2).
uint32_t BuiltinMethod(const GuestRam &ram, uint32_t output, uint32_t object, uint32_t nameHolder, uint32_t stack,
                       uint32_t count, uint32_t sp, StorageExternals &ext);
// 0x0047c6a0(output, &name): the named integer constant of the table 0x00624750 (18 entries) as a number, else an
// undefined value after the diagnostic print 0x0057d9c0.
uint32_t NamedConstant(const GuestRam &ram, uint32_t output, uint32_t nameHolder, uint32_t sp, PropertyExternals &ext);
} // namespace gt4::game::strobe
