#pragma once
#include "game/strobe/storage.h"
#include "game/heap/heap.h"

namespace gt4::game::strobe {
// Full 32 MiB guest image. Call Ready before mutation: contended heap locks remain unsupported.
class HeapStorage final : public StorageExternals {
  public:
    explicit HeapStorage(uint8_t *memory, uint32_t sp) : ram_{memory}, heapRam_{memory, nullptr}, sp_(sp) {}
    bool Ready() const;
    uint32_t Allocate(uint32_t alignment, uint32_t bytes) override;
    void Call(uint32_t function, std::initializer_list<uint32_t> args) override;

  private:
    GuestRam ram_;
    heap::GuestRam heapRam_;
    uint32_t sp_;
};
} // namespace gt4::game::strobe
