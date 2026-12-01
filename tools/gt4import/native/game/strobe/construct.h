#pragma once
#include "game/strobe/properties.h"
namespace gt4::game::strobe {
void RuntimeDestroy(const GuestRam &ram, uint32_t runtime, uint32_t frame, PropertyExternals &ext);
void PlacementDestroy(const GuestRam &ram, uint32_t object, uint32_t flags, uint32_t sp, uint32_t function,
                      PropertyExternals &ext); // 00607448 / 006065c0 / 00608e38 / 00609e40
void RuntimeConstruct(const GuestRam &ram, uint32_t runtime, uint32_t asset, uint32_t initialFrame, uint32_t stack,
                      uint32_t sp, PropertyExternals &ext); // 00474f38
void RuntimeReset(const GuestRam &ram, uint32_t runtime, uint32_t initialFrame, uint32_t sp,
                  PropertyExternals &ext); // 004751d0
void ButtonConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placement, uint32_t runtime,
                     uint32_t frame, uint32_t parent, uint32_t sp, PropertyExternals &ext); // 00484a90
void ButtonInitialize(const GuestRam &ram, uint32_t button, uint32_t runtime, uint32_t sp,
                      PropertyExternals &ext); // 00484b10
void PlacementConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placement, uint32_t frame,
                        uint32_t parent, uint32_t sp, PropertyExternals &ext); // 0047d280
void ScopeConstruct(const GuestRam &ram, uint32_t scope, uint32_t sprite, uint32_t sp,
                    PropertyExternals &ext); // 004816f8
void SpriteInitialize(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp,
                      PropertyExternals &ext); // 0047fc78
void SpriteConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placementOrDefinition,
                     uint32_t runtime, uint32_t frame, uint32_t parent, bool root, uint32_t sp,
                     PropertyExternals &ext); // 0047fa78 / 0047fb80
void EditTextConstruct(const GuestRam &ram, uint32_t output, uint32_t asset, uint32_t placement, uint32_t frame,
                       uint32_t parent, uint32_t sp, PropertyExternals &ext); // 004792f8
uint32_t PlacementCreate(const GuestRam &ram, uint32_t asset, uint32_t placement, uint32_t runtime, uint32_t frame,
                         uint32_t parent, uint32_t sp, PropertyExternals &ext); // 0047d510
} // namespace gt4::game::strobe
