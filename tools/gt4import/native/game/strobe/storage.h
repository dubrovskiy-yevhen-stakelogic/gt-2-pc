#pragma once
// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2.
#include "game/strobe/value.h"

namespace gt4::game::strobe {
// COW strings store length/capacity/owners/mutable at data-16/-12/-8/-4.
// These owners differ from Value's additional-owner counters.
void StringReserve(const GuestRam &ram, uint32_t string, uint32_t length, bool preserve,
                   StorageExternals &ext);                                                 // 0x00605a98
void StringNormalize(const GuestRam &ram, uint32_t string, StorageExternals &ext);         // 0x00480fe8
void ObjectTreeRelease(const GuestRam &ram, uint32_t tree, uint32_t node, Externals &ext); // 0x00606258
uint32_t StringClone(const GuestRam &ram, uint32_t header, StorageExternals &ext);         // 0x005d2b58
uint32_t StringReplace(const GuestRam &ram, uint32_t string, uint32_t offset, uint32_t removed, uint32_t source,
                       uint32_t count, StorageExternals &ext); // 0x005d2c20
int32_t StringCompare(const GuestRam &ram, uint32_t left, uint32_t right, uint32_t offset,
                      uint32_t count); // 0x00608d98, compares explicit lengths including NUL
uint32_t ObjectLowerBound(const GuestRam &ram, uint32_t tree, uint32_t name); // 0x00609360, node
uint32_t ObjectFindNode(const GuestRam &ram, uint32_t tree, uint32_t name);   // 0x00609298, node or sentinel
uint32_t ObjectFindOwn(const GuestRam &ram, uint32_t tree, uint32_t name);    // 0x00481280, value or zero
uint32_t ObjectFind(const GuestRam &ram, uint32_t tree, uint32_t name);       // 0x00481230, follows prototype at +16
uint32_t ObjectInsertAt(const GuestRam &ram, uint32_t tree, uint32_t leftHint, uint32_t parent, uint32_t pair,
                        StorageExternals &ext); // 0x00609618, pair = string/value
uint32_t ObjectInsert(const GuestRam &ram, uint32_t tree, uint32_t pair, bool *inserted,
                      StorageExternals &ext); // 0x00609a08
uint32_t ObjectInsertHint(const GuestRam &ram, uint32_t tree, uint32_t hint, uint32_t pair,
                          StorageExternals &ext); // 0x006093e0
uint32_t ObjectSlot(const GuestRam &ram, uint32_t tree, uint32_t name, bool followPrototype, uint32_t sp,
                    StorageExternals &ext); // 0x004812c8 (follow) / 0x00481410 (own)
uint32_t OwnedStringCopy(const GuestRam &ram, uint32_t text, StorageExternals &ext);                 // 0x00476650
void ValueSetOwnedString(const GuestRam &ram, uint32_t value, uint32_t text, StorageExternals &ext); // 0x00476a98
void ValueCreateObject(const GuestRam &ram, uint32_t value, StorageExternals &ext);                  // 0x00476fb8
uint32_t CallablePrototype(const GuestRam &ram, uint32_t callable, StorageExternals &ext);           // 0x0047a890
void ValueCreateFunction(const GuestRam &ram, uint32_t value, uint32_t body, uint16_t size, uint16_t count,
                         uint32_t names, uint32_t locals, uint32_t pool, StorageExternals &ext); // 0x00476be8
// COW temporary construction/destruction used inline by the action evaluator.
void StringInitText(const GuestRam &ram, uint32_t string, uint32_t text, bool normalize, StorageExternals &ext);
void StringInitRange(const GuestRam &ram, uint32_t string, uint32_t text, uint32_t length, bool normalize,
                     StorageExternals &ext);
void StringRelease(const GuestRam &ram, uint32_t string, StorageExternals &ext);
} // namespace gt4::game::strobe
