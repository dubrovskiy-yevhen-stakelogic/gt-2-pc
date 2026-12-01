#pragma once
#include "game/strobe/storage.h"

namespace gt4::game::strobe {
struct PropertyExternals : StorageExternals {
    // Sprite, edit-text and built-in objects retain their own member handlers.
    virtual uint32_t Invoke(uint32_t function, std::initializer_list<uint32_t> args) = 0;
    virtual uint32_t InvokeAt(uint32_t, uint32_t function, std::initializer_list<uint32_t> args) {
        return Invoke(function, args);
    }
};
uint32_t BuiltinLookup(const GuestRam &ram, uint32_t output, uint32_t name, uint32_t runtime, uint32_t sp,
                       StorageExternals &ext); // 0x00476698
uint32_t ScopeLookup(const GuestRam &ram, uint32_t output, uint32_t scope, uint32_t name, uint32_t locals,
                     uint32_t scopes, uint32_t runtime, uint32_t sp, PropertyExternals &ext); // 0x00484530
void ResolvePath(const GuestRam &ram, uint32_t scope, uint32_t text, uint32_t locals, uint32_t scopes, uint32_t runtime,
                 uint32_t remaining, uint32_t output, uint32_t sp, PropertyExternals &ext); // 0x00484748
uint32_t RuntimeCallback(const GuestRam &ram, uint32_t output, uint32_t callback, uint32_t name, uint32_t count,
                         uint32_t stack, uint32_t sp, PropertyExternals &ext); // 0x00481190
uint32_t ScopeSelf(const GuestRam &ram, uint32_t output, uint32_t scope, uint32_t sp,
                   StorageExternals &ext); // 0x00484308
uint32_t ValueCallMethod(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, uint32_t scope,
                         uint32_t count, uint32_t pool, uint32_t runtime, uint32_t sp,
                         PropertyExternals &ext); // 0x00477c40
uint32_t ValueGetMember(const GuestRam &ram, uint32_t output, uint32_t value, uint32_t name, PropertyExternals &ext,
                        uint32_t sp = 0); // 0x004774f8
uint32_t ValueSetMember(const GuestRam &ram, uint32_t value, uint32_t name, uint32_t input, uint32_t create,
                        uint32_t sp, PropertyExternals &ext); // 0x00477738
} // namespace gt4::game::strobe
