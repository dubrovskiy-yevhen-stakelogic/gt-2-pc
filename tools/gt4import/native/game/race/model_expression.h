#pragma once
// MDLS expression bytecode, CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/replay_transition.h"
#include <array>
namespace gt4::game::race {
// 004569f0. Three variable-bank pointers at banks; code offsets are relative to codeBase.
// Callback return values and libm boundary arguments are raw EE float words.
// Undefined stack reads and unsupported external calls are refused.
void ModelExpression(const GuestRam &ram, uint32_t banks, uint32_t codeBase, uint32_t offset, uint32_t callback,
                     ReplayExternals &ext);
void ModelExpression(const GuestRam &ram, const std::array<uint32_t, 3> &banks, uint32_t codeBase, uint32_t offset,
                     uint32_t callback, ReplayExternals &ext);
} // namespace gt4::game::race
