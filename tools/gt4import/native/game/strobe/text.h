#pragma once
#include "game/strobe/storage.h"

namespace gt4::game::strobe {
// 0x004772a8. Refuses numeric text that would overflow the original 16-byte stack buffer,
// without changing memory. Literal/object conversions and ownership follow the original.
bool ValueText(const GuestRam &ram, uint32_t value, uint32_t sp, StorageExternals &ext, uint32_t *text);
bool ValueTextAccepts(const GuestRam &ram, uint32_t value);
bool ValueAdd(const GuestRam &ram, uint32_t left, uint32_t right, uint32_t sp, StorageExternals &ext); // 00477de0
enum class CompareOp { Equal, Less, TextGreater };
// 0x00478178 / 0x00477f28 / 0x004780f8. False means unsupported conversion, before any mutation.
bool ValueCompare(const GuestRam &ram, CompareOp op, uint32_t left, uint32_t right, uint32_t sp, StorageExternals &ext,
                  bool *result);
} // namespace gt4::game::strobe
