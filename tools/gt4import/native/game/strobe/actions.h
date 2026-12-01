#pragma once
#include "game/strobe/text.h"
#include "game/strobe/constants.h"
#include "game/strobe/properties.h"
#include <string>

namespace gt4::game::strobe {
struct ActionRequest {
    uint32_t output = 0, scope = 0, data = 0, size = 0, pool = 0, locals = 0, runtime = 0, sp = 0;
};
enum class ActionStatus {
    Complete,
    UnsupportedOpcode,
    InvalidProgram,
    StackUnderflow,
    UnsupportedValue,
    InstructionLimit
};
// Native core of 0x00481880: stack/registers, constants, operators, branches, variables and calls.
// Unsupported opcodes and malformed records are rejected before mutation. Runtime errors retain
// partial state; callers must restore their snapshot before retrying elsewhere. Object/call bindings are explicit.
ActionStatus EvaluateCore(const GuestRam &ram, const ActionRequest &request, StorageExternals &ext,
                          uint32_t instructionLimit, std::string *error, PropertyExternals *properties = nullptr);
} // namespace gt4::game::strobe
