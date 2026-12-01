#pragma once
#include "game/strobe/properties.h"

namespace gt4::game::strobe {
uint32_t KeyMethod(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t stack, uint32_t count,
                   uint32_t sp, PropertyExternals &ext); // 0047c778
uint32_t SpriteMemberSet(const GuestRam &ram, uint32_t value, uint32_t name, uint32_t input, uint32_t create,
                         uint32_t sp, PropertyExternals &ext); // 0047b640
uint32_t SpriteBuiltinGet(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t name, uint32_t sp,
                          PropertyExternals &ext); // 0x0047b728
uint32_t SpriteMemberGet(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t sp,
                         PropertyExternals &ext); // 0x0047b7c0
uint32_t SpriteMethod(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t count,
                      uint32_t pool, uint32_t runtime, uint32_t sp, PropertyExternals &ext); // 0x0047b8b0
uint32_t ScopeCall(const GuestRam &ram, uint32_t output, uint32_t scope, uint32_t name, uint32_t count, uint32_t pool,
                   uint32_t runtime, uint32_t sp, PropertyExternals &ext); // 0x00484460
uint32_t SpriteParent(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t sp,
                      StorageExternals &ext); // 0x0047af80
uint32_t SpriteVisible(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t sp,
                       StorageExternals &ext); // 0x0047aaa8
uint32_t SpritePlayStop(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t count, uint32_t stack,
                        bool stop, StorageExternals &ext); // 0x0047afd8 / 0x0047b020
uint32_t SpriteChildGet(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t name, uint32_t sp,
                        PropertyExternals &ext); // 0x00480970
uint32_t SpriteValue(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t sp,
                     StorageExternals &ext); // 0x00480a28
uint32_t EditTextValue(const GuestRam &ram, uint32_t output, uint32_t text, uint32_t sp,
                       StorageExternals &ext); // 0x00479590
void EditTextAssign(const GuestRam &ram, uint32_t text, uint32_t input, uint32_t sp,
                    StorageExternals &ext); // 0x00479620
uint32_t TextMemberSet(const GuestRam &ram, uint32_t value, uint32_t name, uint32_t input, uint32_t sp,
                       PropertyExternals &ext); // 0x0047c970
uint32_t SpriteGoto(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t count, uint32_t stack, bool stop,
                    uint32_t sp, PropertyExternals &ext); // 0x0047b1d8 / 0x0047b208
} // namespace gt4::game::strobe
