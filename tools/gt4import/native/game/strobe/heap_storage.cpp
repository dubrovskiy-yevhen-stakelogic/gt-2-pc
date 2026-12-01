#include "game/strobe/heap_storage.h"
#include <stdexcept>

namespace gt4::game::strobe {
bool HeapStorage::Ready() const {
    return heap::HeapLockFree(heapRam_, heap::kMainHeap);
}
uint32_t HeapStorage::Allocate(uint32_t alignment, uint32_t bytes) {
    return heap::HeapAlloc(heapRam_, heap::kMainHeap, bytes, alignment);
}
void HeapStorage::Call(uint32_t function, std::initializer_list<uint32_t> args) {
    const uint32_t *a = args.begin();
    switch (function) {
    case 0x575da0:
    case 0x5c1628:
    case 0x5c1648:
        heap::HeapFree(heapRam_, heap::kMainHeap, a[0]);
        return;
    case 0x606258:
        ObjectTreeRelease(ram_, a[0], a[1], *this);
        return;
    case 0x6090e8:
        StackInsert(ram_, a[0], a[1], a[2], sp_ - 32, *this);
        return;
    default:
        throw std::logic_error("Unbound Strobe storage call");
    }
}
} // namespace gt4::game::strobe
