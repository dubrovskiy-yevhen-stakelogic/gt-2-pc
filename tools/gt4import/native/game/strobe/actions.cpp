// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/actions.h"
#include "game/strobe/object_init.h"
#include "ee/fpu.h"
#include <algorithm>
#include <vector>

namespace gt4::game::strobe {
namespace {
struct Instruction {
    uint32_t address, payload, end;
    uint8_t opcode;
    uint32_t body = 0;
};
bool Supported(uint8_t op) {
    switch (op) {
    case 0:
    case 4:
    case 5:
    case 6:
    case 7:
    case 0x0b:
    case 0x0c:
    case 0x0d:
    case 0x0e:
    case 0x10:
    case 0x12:
    case 0x17:
    case 0x1c:
    case 0x1d:
    case 0x22:
    case 0x23:
    case 0x3d:
    case 0x3e:
    case 0x3f:
    case 0x42:
    case 0x43:
    case 0x47:
    case 0x48:
    case 0x49:
    case 0x4c:
    case 0x4d:
    case 0x4e:
    case 0x4f:
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x60:
    case 0x61:
    case 0x62:
    case 0x63:
    case 0x64:
    case 0x65:
    case 0x66:
    case 0x67:
    case 0x68:
    case 0x81:
    case 0x87:
    case 0x88:
    case 0x96:
    case 0x99:
    case 0x9b:
    case 0x9d:
        return true;
    default:
        return false;
    }
}
} // namespace
ActionStatus EvaluateCore(const GuestRam &ram, const ActionRequest &r, StorageExternals &ext, uint32_t instructionLimit,
                          std::string *error, PropertyExternals *properties) {
    auto fail = [&](ActionStatus status, const char *message) {
        if (error)
            *error = message;
        return status;
    };
    if (r.data > 0x02000000u || r.size > 0x02000000u - r.data)
        return fail(ActionStatus::InvalidProgram, "Action bytes outside RAM");
    const uint32_t end = r.data + r.size;
    std::vector<Instruction> program;
    for (uint32_t cursor = r.data; cursor < end;) {
        const uint32_t address = cursor;
        const uint8_t op = ram.U8(cursor++);
        if (!Supported(op) || (((op >= 4 && op <= 7) || op == 0x81 || op == 0x1c || op == 0x1d || op == 0x3d ||
                                op == 0x22 || op == 0x23 || op == 0x4e || op == 0x4f || op == 0x52 || op == 0x67 || op == 0x43) &&
                               !properties)) {
            if (error)
                *error = "Unbound action opcode " + std::to_string(op) + " at " + std::to_string(address) + " in " +
                         std::to_string(r.data) + " size " + std::to_string(r.size);
            return ActionStatus::UnsupportedOpcode;
        }
        uint32_t next = cursor;
        if (op & 0x80u) {
            if (end - cursor < 2)
                return fail(ActionStatus::InvalidProgram, "Truncated action length");
            const uint32_t size = ram.U16(cursor);
            cursor += 2;
            if (size > end - cursor)
                return fail(ActionStatus::InvalidProgram, "Truncated action payload");
            next = cursor + size;
        }
        const uint32_t payload = cursor;
        uint32_t body = 0;
        if (op == 0x9b) {
            auto name = [&]() {
                while (cursor < next && ram.U8(cursor))
                    ++cursor;
                if (cursor == next)
                    return false;
                ++cursor;
                return true;
            };
            if (!name() || next - cursor < 2)
                return fail(ActionStatus::InvalidProgram, "Truncated function name/count");
            const uint32_t count = ram.U16(cursor);
            cursor += 2;
            for (uint32_t n = 0; n < count; ++n)
                if (!name())
                    return fail(ActionStatus::InvalidProgram, "Truncated function parameter");
            if (next - cursor != 2)
                return fail(ActionStatus::InvalidProgram, "Invalid function header");
            const uint32_t size = ram.U16(cursor);
            body = next;
            if (size > end - next)
                return fail(ActionStatus::InvalidProgram, "Truncated function body");
            next += size;
        }
        if (op == 0x81 && next - cursor < 2)
            return fail(ActionStatus::InvalidProgram, "Truncated goto frame");
        if (op == 0x87 && (next - cursor < 1 || ram.U8(cursor) >= 4))
            return fail(ActionStatus::InvalidProgram, "Invalid register");
        if ((op == 0x99 || op == 0x9d) && next - cursor < 2)
            return fail(ActionStatus::InvalidProgram, "Truncated branch");
        if (op == 0x88) {
            if (next - cursor < 2)
                return fail(ActionStatus::InvalidProgram, "Truncated constant count");
            const uint32_t count = ram.U16(cursor);
            cursor += 2;
            for (uint32_t i = 0; i < count; ++i) {
                while (cursor < next && ram.U8(cursor))
                    ++cursor;
                if (cursor == next)
                    return fail(ActionStatus::InvalidProgram, "Unterminated constant");
                ++cursor;
            }
        }
        if (op == 0x96)
            while (cursor < next) {
                const uint8_t type = ram.U8(cursor++);
                uint32_t bytes = 0;
                switch (type) {
                case 0:
                    while (cursor < next && ram.U8(cursor))
                        ++cursor;
                    if (cursor == next)
                        return fail(ActionStatus::InvalidProgram, "Unterminated push string");
                    bytes = 1;
                    break;
                case 1:
                case 7:
                    bytes = 4;
                    break;
                case 2:
                case 3:
                    break;
                case 4:
                    if (cursor == next || ram.U8(cursor) >= 4)
                        return fail(ActionStatus::InvalidProgram, "Invalid push register");
                    bytes = 1;
                    break;
                case 5:
                case 8:
                    bytes = 1;
                    break;
                case 6:
                    bytes = 8;
                    break;
                case 9:
                    bytes = 2;
                    break;
                default:
                    return fail(ActionStatus::InvalidProgram, "Unknown push type");
                }
                if (bytes > next - cursor)
                    return fail(ActionStatus::InvalidProgram, "Truncated push value");
                cursor += bytes;
            }
        program.push_back({address, payload, next, op, body});
        cursor = next;
    }
    auto locate = [&](uint32_t address) {
        return std::lower_bound(program.begin(), program.end(), address,
                                [](const Instruction &i, uint32_t a) { return i.address < a; });
    };
    for (const auto &i : program)
        if (i.opcode == 0x99 || i.opcode == 0x9d) {
            const int64_t target = static_cast<int64_t>(i.end) + ram.S16(i.payload);
            if (target < r.data || target > end)
                return fail(ActionStatus::InvalidProgram, "Branch outside action block");
            if (target != end) {
                const auto it = locate(static_cast<uint32_t>(target));
                if (it == program.end() || it->address != target)
                    return fail(ActionStatus::InvalidProgram, "Branch inside payload");
            }
        }
    const uint32_t registers = r.sp - 416, scopes = r.sp - 384, temporary = r.sp - 272, other = r.sp - 256,
                   frame = r.sp - 432;
    const uint32_t stack = ram.U32(r.runtime + 0x164);
    for (uint32_t i = 0; i < 4; ++i)
        ram.W32(registers + i * 8, 1);
    for (uint32_t i = 0; i < 8; ++i)
        ram.W32(scopes + i * 12, 1);
    ram.W32(scopes + 96, 0xffffffffu);
    auto cleanup = [&]() {
        for (int32_t i = 7; i >= 0; --i)
            ValueRelease(ram, scopes + static_cast<uint32_t>(i) * 12, ext);
        for (int32_t i = 3; i >= 0; --i)
            ValueRelease(ram, registers + static_cast<uint32_t>(i) * 8, ext);
    };
    auto top = [&]() { return ram.U32(stack + 8) - 8; };
    uint32_t pc = r.data;
    while (pc < end) {
        if (!instructionLimit--)
            return fail(ActionStatus::InstructionLimit, "Action instruction limit");
        const Instruction &i = *locate(pc);
        const uint8_t op = i.opcode;
        pc = i.end;
        uint32_t needed = 0;
        if (op == 0x12 || op == 0x17 || op == 0x1c || op == 0x3e || op == 0x4c || op == 0x50 || op == 0x51 ||
            op == 0x87 || op == 0x9d || op == 0x42 || op == 0x43)
            needed = 1;
        else if (op != 0 && op != 0x88 && op != 0x96 && op != 0x99 && op != 0x9b)
            needed = 2;
        if (op == 0x4f || op == 0x23)
            needed = 3;
        if ((op >= 4 && op <= 7) || op == 0x81)
            needed = 0;
        if (op == 0x52)
            needed = 3;
        if ((ram.U32(stack + 8) - ram.U32(stack + 4)) / 8 < needed)
            return fail(ActionStatus::StackUnderflow, "Action stack underflow");
        if (!op) {
            ram.W32(r.output, 1);
            cleanup();
            return ActionStatus::Complete;
        }
        if (op >= 4 && op <= 7) {
            const uint32_t object = op == 7 ? r.sp - 224 : other;
            const uint32_t name = r.sp - (op == 4 ? 192u : op == 5 ? 176u : op == 6 ? 240u : 208u);
            const uint32_t literal = op == 4 ? 0x6adf48u : op == 5 ? 0x6adf58u : op == 6 ? 0x6adf38u : 0x6adf40u;
            ScopeSelf(ram, object, r.scope, frame, ext);
            StringInitText(ram, name, literal, false, ext);
            if (ram.U32(object) == 10) {
                // 0047b8cc spills the evaluator's s4 (the result temporary).
                // 00476698 later reuses this slot as an undefined-value payload.
                ram.W32(frame - 64, temporary);
                ram.W32(frame - 60, static_cast<int32_t>(temporary) < 0 ? 0xffffffffu : 0);
            }
            ValueCallMethod(ram, temporary, object, name, r.scope, 0, r.pool, r.runtime, frame, *properties);
            ValueRelease(ram, temporary, ext);
            StringRelease(ram, name, ext);
            ValueRelease(ram, object, ext);
            continue;
        }
        if (op == 0x81) {
            const uint32_t object = r.sp - 240, name = r.sp - 224, output = r.sp - 256;
            ram.W32(temporary, 6);
            ram.W32(temporary + 4, ee::FpuCvtSW(ram.U16(i.payload) + 1));
            StackPush(ram, stack, temporary, ext);
            ScopeSelf(ram, object, r.scope, frame, ext);
            StringInitText(ram, name, 0x6ae070, false, ext);
            if (ram.U32(object) == 10) {
                ram.W32(frame - 64, temporary);
                ram.W32(frame - 60, static_cast<int32_t>(temporary) < 0 ? 0xffffffffu : 0);
            }
            ValueCallMethod(ram, output, object, name, r.scope, 1, r.pool, r.runtime, frame, *properties);
            ValueRelease(ram, output, ext);
            StringRelease(ram, name, ext);
            ValueRelease(ram, object, ext);
            ValueRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x88) {
            ConstantPoolSet(ram, r.pool, i.payload, ext);
            continue;
        }
        if (op == 0x9b) {
            const bool named = ram.U8(i.payload) != 0;
            StringInitText(ram, temporary, i.payload, true, ext);
            const uint32_t existing = named ? ObjectFindOwn(ram, r.locals, temporary) : 0;
            if (!existing) {
                uint32_t cursor = i.payload;
                while (ram.U8(cursor++)) {
                }
                const uint16_t count = ram.U16(cursor);
                ram.W32(other, 1);
                ValueCreateFunction(ram, other, i.body, static_cast<uint16_t>(i.end - i.body), count, cursor + 2,
                                    r.locals, r.pool, ext);
                if (named)
                    ValueAssign(ram, ObjectSlot(ram, r.locals, temporary, false, frame, ext), other, ext);
                else
                    StackPush(ram, stack, other, ext);
                ValueRelease(ram, other, ext);
            } else {
                pc = i.body + ram.U16(ram.U32(existing + 4) + 8);
                if (pc != end && (locate(pc) == program.end() || locate(pc)->address != pc))
                    return fail(ActionStatus::InvalidProgram, "Existing function skips outside instruction boundary");
            }
            StringRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x87) {
            ValueAssign(ram, registers + ram.U8(i.payload) * 8, top(), ext);
            continue;
        }
        if (op == 0x99) {
            pc = i.end + static_cast<uint32_t>(ram.S16(i.payload));
            continue;
        }
        if (op == 0x9d) {
            const bool taken = ValueBoolean(ram, top()) != 0;
            StackPop(ram, stack, ext);
            if (taken)
                pc = i.end + static_cast<uint32_t>(ram.S16(i.payload));
            continue;
        }
        if (op == 0x96) {
            uint32_t cursor = i.payload;
            while (cursor < i.end) {
                const uint8_t type = ram.U8(cursor++);
                ram.W32(temporary, 1);
                switch (type) {
                case 0:
                    ValueSetString(ram, temporary, cursor, ext);
                    while (ram.U8(cursor++)) {
                    }
                    break;
                case 1:
                    ValueSetNumber(ram, temporary, ram.U32(cursor), ext);
                    cursor += 4;
                    break;
                case 2:
                    ValueSetTag(ram, temporary, 0, ext);
                    break;
                case 3:
                    ValueRelease(ram, temporary, ext);
                    break;
                case 4:
                    ValueAssign(ram, temporary, registers + ram.U8(cursor++) * 8, ext);
                    break;
                case 5:
                    ValueSetBoolean(ram, temporary, ram.U8(cursor++) != 0, ext);
                    break;
                case 6: {
                    const uint32_t b0 = ram.U8(cursor), b1 = ram.U8(cursor + 1), b2 = ram.U8(cursor + 2),
                                   b3 = ram.U8(cursor + 3);
                    const uint32_t bits = ((b0 << 3) | (ram.U8(cursor + 7) >> 5)) & 255u;
                    const uint32_t word = bits | (((b0 >> 5) | (b1 << 3)) & 255u) << 8 |
                                          (((b1 >> 5) | (b2 << 3)) & 255u) << 16 |
                                          ((b2 >> 5) | (b3 & 0xc0u) | ((b3 & 7u) << 3)) << 24;
                    ValueSetNumber(ram, temporary, word, ext);
                    cursor += 8;
                    break;
                }
                case 7:
                    ValueSetInteger(ram, temporary, ram.U32(cursor), ext);
                    cursor += 4;
                    break;
                case 8:
                    ValueSetString(ram, temporary, ConstantPoolGet(ram, r.pool, ram.U8(cursor++)), ext);
                    break;
                case 9:
                    ValueSetString(ram, temporary, ConstantPoolGet(ram, r.pool, ram.U16(cursor)), ext);
                    cursor += 2;
                    break;
                }
                StackPush(ram, stack, temporary, ext);
                ValueRelease(ram, temporary, ext);
            }
            continue;
        }
        if (op == 0x17) {
            StackPop(ram, stack, ext);
            continue;
        }
        if (op == 0x4c) {
            StackPush(ram, stack, top(), ext);
            continue;
        }
        if (op == 0x12 || op == 0x50 || op == 0x51) {
            ValueNumeric(ram, op == 0x12 ? NumericOp::Not : (op == 0x50 ? NumericOp::Increment : NumericOp::Decrement),
                         top(), 0, ext);
            continue;
        }
        if (op == 0x22 || op == 0x23) {
            const bool set = op == 0x23;
            if (set) {
                ValueCopy(ram, temporary, top());
                StackPop(ram, stack, ext);
            }
            const uint32_t index = ee::FpuCvtWS(ValueNumber(ram, top()));
            StackPop(ram, stack, ext);
            const uint32_t target = set ? other : temporary, object = set ? r.sp - 240 : other;
            const uint32_t result = r.sp - 240, name = r.sp - 224;
            ValueCopy(ram, target, top());
            StackPop(ram, stack, ext);
            ram.W32(object, 1);
            uint32_t text = 0;
            if (!ValueText(ram, target, frame, ext, &text))
                return fail(ActionStatus::UnsupportedValue, "Property target exceeds original text buffer");
            if (!ram.U8(text)) {
                const uint32_t self = set ? name : result;
                ScopeSelf(ram, self, r.scope, frame, ext);
                ValueAssign(ram, object, self, ext);
                ValueRelease(ram, self, ext);
            } else
                properties->InvokeAt(frame, 0x57d9c0, {set ? 0x6ae000u : 0x6adfc8u});
            if (index < 22) {
                StringInitText(ram, name, ram.U32(0x624838 + index * 4), false, ext);
                if (set)
                    ValueSetMember(ram, object, name, temporary, 0, frame, *properties);
                else {
                    ValueGetMember(ram, result, object, name, *properties, frame);
                    StackPush(ram, stack, result, ext);
                    ValueRelease(ram, result, ext);
                }
                StringRelease(ram, name, ext);
            } else if (!set) {
                ram.W32(result, 1);
                StackPush(ram, stack, result, ext);
                ValueRelease(ram, result, ext);
            }
            ValueRelease(ram, object, ext);
            ValueRelease(ram, target, ext);
            if (set)
                ValueRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x1d) {
            ValueCopy(ram, temporary, top());
            StackPop(ram, stack, ext);
            ram.W32(other, 1);
            uint32_t text = 0;
            if (!ValueText(ram, top(), frame, ext, &text))
                return fail(ActionStatus::UnsupportedValue, "Variable path exceeds original text buffer");
            ResolvePath(ram, r.scope, text, r.locals, scopes, r.runtime, r.sp - 112, other, frame, *properties);
            StackPop(ram, stack, ext);
            const uint32_t name = r.sp - 240;
            StringInitText(ram, name, ram.U32(r.sp - 112), true, ext);
            if (ram.U32(other) == 1) {
                bool assigned = false;
                for (int32_t scopeIndex = ram.S32(scopes + 96); scopeIndex >= 0; --scopeIndex) {
                    if (ValueSetMember(ram, scopes + 12 * static_cast<uint32_t>(scopeIndex), name, temporary, 0, frame,
                                       *properties)) {
                        assigned = true;
                        break;
                    }
                }
                if (!assigned) {
                    const uint32_t local = ObjectFind(ram, r.locals, name);
                    if (local)
                        ValueAssign(ram, local, temporary, ext);
                    else if (!properties->InvokeAt(frame, 0x4809d8, {ram.U32(r.scope + 20), name, temporary}))
                        ValueAssign(ram, ObjectSlot(ram, r.scope, name, false, frame, ext), temporary, ext);
                }
            } else
                ValueSetMember(ram, other, name, temporary, 1, frame, *properties);
            StringRelease(ram, name, ext);
            ValueRelease(ram, other, ext);
            ValueRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x1c) {
            ram.W32(temporary, 1);
            uint32_t text = 0;
            if (!ValueText(ram, top(), frame, ext, &text))
                return fail(ActionStatus::UnsupportedValue, "Variable path exceeds original text buffer");
            ResolvePath(ram, r.scope, text, r.locals, scopes, r.runtime, r.sp - 112, temporary, frame, *properties);
            StackPop(ram, stack, ext);
            StringInitText(ram, other, ram.U32(r.sp - 112), true, ext);
            const uint32_t result = r.sp - 240;
            if (ram.U32(temporary) == 1)
                ScopeLookup(ram, result, r.scope, other, r.locals, scopes, r.runtime, frame, *properties);
            else
                ValueGetMember(ram, result, temporary, other, *properties, frame);
            StackPush(ram, stack, result, ext);
            ValueRelease(ram, result, ext);
            StringRelease(ram, other, ext);
            ValueRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x3d) {
            uint32_t text = 0;
            if (!ValueText(ram, top(), frame, ext, &text))
                return fail(ActionStatus::UnsupportedValue, "Function name exceeds original text buffer");
            StringInitText(ram, temporary, text, true, ext);
            StackPop(ram, stack, ext);
            const uint32_t number = ValueNumber(ram, top());
            const uint32_t count = ee::FpuLe(0x4f000000, number)
                                       ? ee::FpuCvtWS(ee::FpuSub(number, 0x4f000000, nullptr)) | 0x80000000u
                                       : ee::FpuCvtWS(number);
            StackPop(ram, stack, ext);
            const uint32_t result = r.sp - 240, object = r.sp - 128;
            const uint32_t local = ObjectFind(ram, r.locals, temporary);
            if (local && ram.U32(local) == 13) {
                properties->InvokeAt(frame, 0x477890, {other, local, r.scope, count, r.pool, r.runtime});
                StackPush(ram, stack, other, ext);
                ValueRelease(ram, other, ext);
            } else {
                ram.W32(other, 1);
                ScopeSelf(ram, object, r.scope, frame, ext);
                // SpriteMethod's sd s4 at 0047b8cc overlaps the later BuiltinLookup
                // temporary payload. Supported result callers carry a guest pointer
                // or an event/opcode word in s4, with a zero upper word. The lower
                // word is replaced by the lookup tag before the value is copied.
                if (ram.U32(object) == 10)
                    ram.W32(frame - 60, 0);
                ValueCallMethod(ram, result, object, temporary, r.scope, count, r.pool, r.runtime, frame, *properties);
                ValueAssign(ram, other, result, ext);
                ValueRelease(ram, result, ext);
                ValueRelease(ram, object, ext);
                if (ram.U32(other) == 2) {
                    BuiltinLookup(ram, result, temporary, r.runtime, frame, ext);
                    ValueAssign(ram, other, result, ext);
                    ValueRelease(ram, result, ext);
                    if (ram.U32(other) == 1)
                        RuntimeCallback(ram, result, r.runtime + 0x30, temporary, count, stack, frame, *properties);
                    else
                        properties->InvokeAt(frame, 0x477890, {result, other, r.scope, count, r.pool, r.runtime});
                    StackPush(ram, stack, result, ext);
                    ValueRelease(ram, result, ext);
                } else
                    StackPush(ram, stack, other, ext);
                ValueRelease(ram, other, ext);
            }
            StringRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x52) {
            uint32_t text = 0;
            if (!ValueText(ram, top(), frame, ext, &text))
                return fail(ActionStatus::UnsupportedValue, "Method name exceeds original text buffer");
            StringInitText(ram, temporary, text, true, ext);
            StackPop(ram, stack, ext);
            ValueCopy(ram, other, top());
            StackPop(ram, stack, ext);
            const uint32_t number = ValueNumber(ram, top());
            const uint32_t count = ee::FpuLe(0x4f000000, number)
                                       ? ee::FpuCvtWS(ee::FpuSub(number, 0x4f000000, nullptr)) | 0x80000000u
                                       : ee::FpuCvtWS(number);
            StackPop(ram, stack, ext);
            const uint32_t result = r.sp - 240;
            ValueCallMethod(ram, result, other, temporary, r.scope, count, r.pool, r.runtime, frame, *properties);
            StackPush(ram, stack, result, ext);
            ValueRelease(ram, result, ext);
            ValueRelease(ram, other, ext);
            StringRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x4e || op == 0x4f) {
            const uint32_t name = op == 0x4e ? temporary : other, object = op == 0x4e ? other : r.sp - 240;
            if (op == 0x4f) {
                ValueCopy(ram, temporary, top());
                StackPop(ram, stack, ext);
            }
            uint32_t text = 0;
            if (!ValueText(ram, top(), frame, ext, &text))
                return fail(ActionStatus::UnsupportedValue, "Member name exceeds original text buffer");
            StringInitText(ram, name, text, true, ext);
            StackPop(ram, stack, ext);
            ValueCopy(ram, object, top());
            StackPop(ram, stack, ext);
            if (op == 0x4e) {
                const uint32_t result = r.sp - 240;
                ValueGetMember(ram, result, object, name, *properties, frame);
                StackPush(ram, stack, result, ext);
                ValueRelease(ram, result, ext);
            } else
                ValueSetMember(ram, object, name, temporary, 1, frame, *properties);
            ValueRelease(ram, object, ext);
            StringRelease(ram, name, ext);
            if (op == 0x4f)
                ValueRelease(ram, temporary, ext);
            continue;
        }
        if (op == 0x42 || op == 0x43) {
            const ActionStatus status = op == 0x42 ? InitArray(ram, r.runtime, frame, ext, error)
                                                   : InitObject(ram, r.runtime, frame, *properties, error);
            if (status != ActionStatus::Complete)
                return status;
            continue;
        }
        ValueCopy(ram, temporary, top());
        StackPop(ram, stack, ext);
        if (op == 0x3e) {
            ValueCopy(ram, r.output, temporary);
            ValueRelease(ram, temporary, ext);
            cleanup();
            return ActionStatus::Complete;
        }
        if (op == 0x4d) {
            ValueCopy(ram, other, top());
            StackPop(ram, stack, ext);
            StackPush(ram, stack, temporary, ext);
            StackPush(ram, stack, other, ext);
            ValueRelease(ram, other, ext);
        } else if (op == 0x47) {
            if (!ValueAdd(ram, top(), temporary, frame, ext))
                return fail(ActionStatus::UnsupportedValue, "Addition text exceeds original buffer");
        } else if (op == 0x67) {
            bool result;
            if (ram.U32(top()) - 3u < 2 || ram.U32(temporary) - 3u < 2) {
                const uint32_t a = frame - 64, b = frame - 48;
                ValueCopy(ram, a, top());
                ValueCopy(ram, b, temporary);
                properties->InvokeAt(frame - 64, 0x4787b8, {a, 10});
                properties->InvokeAt(frame - 64, 0x4787b8, {b, 10});
                result = ee::FpuLt(ValueNumber(ram, b), ValueNumber(ram, a));
                ValueRelease(ram, b, ext);
                ValueRelease(ram, a, ext);
            } else
                result = !ee::FpuLe(ValueNumber(ram, top()), ValueNumber(ram, temporary));
            ValueSetBoolean(ram, top(), result, ext);
        } else if (op == 0x0e || op == 0x48 || op == 0x49 || op == 0x66 || op == 0x68) {
            bool result = ValueEqualBits(ram, top(), temporary);
            if (op != 0x66 && !ValueCompare(ram,
                                            op == 0x48   ? CompareOp::Less
                                            : op == 0x68 ? CompareOp::TextGreater
                                                         : CompareOp::Equal,
                                            top(), temporary, frame, ext, &result))
                return fail(ActionStatus::UnsupportedValue, "Numeric text exceeds original buffer");
            ValueSetBoolean(ram, top(), result, ext);
        } else {
            NumericOp numeric = NumericOp::Subtract;
            switch (op) {
            case 0x0c:
                numeric = NumericOp::Multiply;
                break;
            case 0x0d:
                numeric = NumericOp::Divide;
                break;
            case 0x10:
                numeric = NumericOp::LogicalAnd;
                break;
            case 0x3f:
                numeric = NumericOp::Remainder;
                break;
            case 0x60:
                numeric = NumericOp::BitAnd;
                break;
            case 0x61:
                numeric = NumericOp::BitOr;
                break;
            case 0x62:
                numeric = NumericOp::BitXor;
                break;
            case 0x63:
                numeric = NumericOp::ShiftLeft;
                break;
            case 0x64:
                numeric = NumericOp::ShiftRight;
                break;
            case 0x65:
                numeric = NumericOp::ShiftUnsigned;
                break;
            }
            ValueNumeric(ram, numeric, top(), temporary, ext);
        }
        ValueRelease(ram, temporary, ext);
    }
    ram.W32(r.output, 1);
    cleanup();
    return ActionStatus::Complete;
}
} // namespace gt4::game::strobe
