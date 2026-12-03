#pragma once
#include "scene_types.h"

namespace gt2view {
inline bool SupportsMenuShader(uint32_t flags) {
    if (flags & kExternalTexture)
        return (flags & ~(kTextured | kRawTexture | kExternalTexture)) == 0;
    constexpr uint32_t allowed = kTextured | kRawTexture | kOverlay | kSemiTransparent |
        kCullBack | (3u << kNearTierShift) | kIntegerModulate | kClampTextureRect |
        kHdUi | kSmoothUi | kUiMap | kReconstructedUi | kNearestUi | (3u << 8);
    return (flags & ~allowed) == 0;
}
}
