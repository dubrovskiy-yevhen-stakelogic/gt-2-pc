#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <span>

namespace gt4::game {
// CORE.GT4 US1.01 SHA1 30031137ce494323816bb707b90d3ec0d07937d2.
uint64_t ExtendFloatForText(uint32_t raw); //57fb50,exponent-zero flushes to signed zero
uint32_t NarrowDoubleForScript(uint64_t raw); //57fa48,truncates mantissa and clamps exponent
// Original table is data from the user's CORE image; mathematical powers differ.
std::string FloatFixedSixText(uint32_t raw,std::span<const uint64_t,633> powers); //57de48 fixed %f path
}
