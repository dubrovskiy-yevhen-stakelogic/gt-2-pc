#pragma once
#include "game/strobe/heap_storage.h"
#include "game/strobe/properties.h"
#include "game/strobe/sound.h"

namespace gt4::game::race {
struct DisplayNoticeExternals;
// Native bindings for the verified results-script route. Unbound calls fail explicitly.
// The development oracle may override Unbound; product code must never execute EE instructions.
class ResultBindings : public strobe::PropertyExternals {
  public:
    ResultBindings(uint8_t *memory, uint32_t actionFrame, strobe::SoundTarget *sound = nullptr,
                   DisplayNoticeExternals *display = nullptr)
        : ram_{memory}, storage_(memory, actionFrame), frame_(actionFrame), sound_(sound), display_(display) {}
    bool Ready() const { return storage_.Ready(); }
    uint32_t Allocate(uint32_t alignment, uint32_t bytes) override { return storage_.Allocate(alignment, bytes); }
    void Call(uint32_t function, std::initializer_list<uint32_t> args) override { storage_.Call(function, args); }
    uint32_t Invoke(uint32_t function, std::initializer_list<uint32_t> args) override {
        return InvokeAt(frame_, function, args);
    }
    uint32_t InvokeAt(uint32_t sp, uint32_t function, std::initializer_list<uint32_t> args) override;

  protected:
    virtual uint32_t Unbound(uint32_t sp, uint32_t function, std::initializer_list<uint32_t> args);

  private:
    GuestRam ram_;
    strobe::HeapStorage storage_;
    uint32_t frame_;
    strobe::SoundTarget *sound_;
    DisplayNoticeExternals *display_;
};
} // namespace gt4::game::race
