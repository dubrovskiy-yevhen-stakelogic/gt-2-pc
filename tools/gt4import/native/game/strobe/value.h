#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/timeline.h"

namespace gt4::game::strobe {
// Values occupy two guest words. Reference counts represent additional owners: zero is the last owner.
void ValueRetain(const GuestRam &ram, uint32_t value);                  // 0x00476870
void ValueRelease(const GuestRam &ram, uint32_t value, Externals &ext); // 0x004768c0
void ValueCopy(const GuestRam &ram, uint32_t output, uint32_t source);  // 0x00476768, uninitialized output
uint32_t ValueAssign(const GuestRam &ram, uint32_t output, uint32_t source, Externals &ext); // 0x00476790
void ValueSetTag(const GuestRam &ram, uint32_t value, uint32_t tag, Externals &ext); // 4769e0/476a08/476a38/476a68
void ValueSetString(const GuestRam &ram, uint32_t value, uint32_t borrowedText, Externals &ext); // 0x00476ae8
void ValueSetBoolean(const GuestRam &ram, uint32_t value, uint32_t rawBoolean, Externals &ext);  // 0x00476b30
void ValueSetNumber(const GuestRam &ram, uint32_t value, uint32_t rawFloat, Externals &ext);     // 0x00476b78
void ValueSetInteger(const GuestRam &ram, uint32_t value, uint32_t integer, Externals &ext);     // 0x00476bc0
uint32_t ValueNumber(const GuestRam &ram, uint32_t value);                                       // 0x00477460, raw f0
uint32_t ValueBoolean(const GuestRam &ram, uint32_t value);           // 0x004774a8, integer v0
void StackClear(const GuestRam &ram, uint32_t stack, Externals &ext); // 0x00480ea0
void StackPush(const GuestRam &ram, uint32_t stack, uint32_t value,
               Externals &ext);                                     // 0x00480f20; growth 0x006090e8 external
void StackPop(const GuestRam &ram, uint32_t stack, Externals &ext); // 0x00480f78
void StackDrop(const GuestRam &ram, uint32_t stack, int32_t count, Externals &ext); // 0x00480fa0
enum class NumericOp {
    Subtract,
    Multiply,
    Divide,
    Remainder,
    Not,
    BitAnd,
    LogicalAnd,
    BitOr,
    BitXor,
    ShiftLeft,
    ShiftRight,
    ShiftUnsigned,
    Increment,
    Decrement
};
// 0x00478280..0x00478780; all float operations use EE semantics, including integer conversion.
void ValueNumeric(const GuestRam &ram, NumericOp op, uint32_t left, uint32_t right, Externals &ext);
bool ValueEqualBits(const GuestRam &ram, uint32_t left, uint32_t right); // 0x00478250
struct StorageExternals : Externals {
    virtual uint32_t Allocate(uint32_t alignment, uint32_t bytes) = 0; // 0x00575e60
};
uint32_t ValueCopyRange(const GuestRam &ram, uint32_t begin, uint32_t end, uint32_t output); // 0x00609088
void StackConstruct(const GuestRam &ram, uint32_t stack, uint32_t bytes, StorageExternals &ext); // 00480db8
void StackInsert(const GuestRam &ram, uint32_t stack, uint32_t position, uint32_t value, uint32_t sp,
                 StorageExternals &ext); // 0x006090e8; allocator/free remain external
} // namespace gt4::game::strobe
