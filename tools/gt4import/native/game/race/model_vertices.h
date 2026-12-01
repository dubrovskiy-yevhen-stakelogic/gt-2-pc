#pragma once
// CORE.GT4 US 1.01 SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/race/session_ram.h"
#include <array>
namespace gt4::game::race {
bool MeasureModelWheel(const GuestRam& r, uint32_t model, uint32_t wheel, std::array<uint32_t,3>& dimensions); // 004588c0
void ScaleModelWheel(const GuestRam& r, uint32_t model, uint32_t wheel, uint32_t width, uint32_t radius,
                     uint32_t innerRadius, std::array<uint32_t,3>& dimensions); // 00458ab8
void FitModelWheel(const GuestRam& r, uint32_t model, uint32_t wheel, uint32_t width, uint32_t radius,
                   uint32_t innerRadius); // 00458a30
void ModelBounds(const GuestRam& r, uint32_t record, const std::array<uint32_t,3>& low,
                 const std::array<uint32_t,3>& high); // 004550b0
// Native state of the 00494f80 / 00494fc8 packet cursor. Words match the original 68-byte object.
struct ModelVertexCursor {
    std::array<uint32_t, 17> words{};
    void Init(const GuestRam& r, uint32_t mesh, uint32_t kind);
    bool Next(const GuestRam& r);
    uint32_t* Edit() { words[15] = 1; return words.data() + 10; } // 00495560
    bool Done() const { return words[16] != 0; }
};
}
