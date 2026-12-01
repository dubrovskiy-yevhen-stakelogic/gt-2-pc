#pragma once
// Native port of the game heap of CORE.GT4 US 1.01 (SHA-1 30031137ce494323816bb707b90d3ec0d07937d2), so that a
// native race setup gets the same guest addresses as the original:
//   0x005725a8 alloc(heap, size, align), 0x00572930 free(heap, p) and their helpers 0x00572438 (bin of a size),
//   0x005723d8 (unlink), 0x005721b8 (alignment fix-up), 0x005722a8 (split), 0x005722f8 (sorted insert),
//   0x005722d8 (merge), 0x00572278 (first-block move). The wrappers on the main heap 0x008744d0 are thin: malloc
//   0x00575dc8 = alloc(size, 16), memalign 0x00575e60, free 0x00575da0, operator new 0x005c1498 (success path).
// Heap object: +0 first address, +4 end, +8 first block, +12 16 free-list heads (sorted by size, then address),
// +76 recursive mutex (0x00576418 / 0x00576640 with the priority boost, a1 = 1). Global 0x008744cc: smallest bin
// shift. Block header: +0 previous block, +4 next block (= end), +8 / +12 free-list links (-1 / -1 = in use).
// Only the uncontended mutex is supported (checked by the *Accepts predicates before anything is written).
// Verified by gt4verify rows cap_heap_* (docs/research/game_shell.md).
#include <cstdint>

#include "game/physics/ai_guest.h"

namespace gt4::game::heap {

using gt4::game::physics::GuestRam;

constexpr uint32_t kMainHeap = 0x008744d0u;

bool HeapLockFree(const GuestRam& g, uint32_t heap);
// 0x005725a8: returns the payload address or 0 (no block large enough).
uint32_t HeapAlloc(const GuestRam& g, uint32_t heap, uint32_t size, uint32_t align);
// 0x00572930: frees p (ignored when p is not a live block of this heap, as the original).
void HeapFree(const GuestRam& g, uint32_t heap, uint32_t p);
// 0x005722f8: links free block b into its bin (sorted by size, equal sizes by address); used to build a heap state.
void HeapInsertFree(const GuestRam& g, uint32_t heap, uint32_t b);

} // namespace gt4::game::heap
