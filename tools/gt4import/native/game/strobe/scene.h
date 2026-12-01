#pragma once
#include "game/strobe/properties.h"
namespace gt4::game::strobe {
void PlacementPoint(const GuestRam &ram, uint32_t object, uint32_t point, bool inverse,
                    bool parents = true); // 0047dc08 / 0047dc88
uint32_t SpriteHit(const GuestRam &ram, uint32_t sprite, uint32_t point, uint32_t scale, uint32_t sp,
                   PropertyExternals &ext);                                  // 004806b0
uint32_t PlacementHit(const GuestRam &ram, uint32_t object, uint32_t point); // 0047d870
void ButtonStep(const GuestRam &ram, uint32_t button, uint32_t runtime, uint32_t frame, uint32_t sp,
                PropertyExternals &ext);                                                     // 00484ff8
void PlacementStep(const GuestRam &ram, uint32_t object, uint32_t parentFrame);              // 0x0047d410
void InputStateStep(const GuestRam &ram, uint32_t input);                                    // 0x0047d1b8
void SpritePrune(const GuestRam &ram, uint32_t sprite, uint32_t sp, PropertyExternals &ext); // 0x004803b8
void SpritePlacements(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp,
                      PropertyExternals &ext); // 0x00480100
uint32_t SpritePlace(const GuestRam &ram, uint32_t output, uint32_t sprite, uint32_t placement, uint32_t runtime,
                     uint32_t sp, PropertyExternals &ext); // 0x004801c0
uint32_t PlacementEvent(const GuestRam &ram, uint32_t object, uint32_t runtime, uint32_t event, uint32_t sp,
                        PropertyExternals &ext); // 0x0047d968
uint32_t SpriteEvent(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t event, uint32_t sp,
                     PropertyExternals &ext); // 0x0047ff48
void SpriteFocus(const GuestRam &ram, uint32_t sprite, uint32_t runtime, uint32_t sp,
                 PropertyExternals &ext); // 0x00480060
} // namespace gt4::game::strobe
