#pragma once
#include "game/race/replay_helpers.h"

namespace gt4::game::race {
// Native-only replay bindings. Unknown model/audio/list operations fail explicitly.
// A failed call leaves the image unusable; callers must discard it, as for native race-start failure.
class ReplayBindings final : public ReplayExternals {
  public:
    explicit ReplayBindings(uint8_t *memory,uint32_t scratchTop=0) : ram_{memory},scratchTop_(scratchTop) {}
    uint32_t Call(uint32_t function, std::initializer_list<uint32_t> args) override;

  private:
    GuestRam ram_;
    uint32_t scratchTop_=0;
};
} // namespace gt4::game::race
