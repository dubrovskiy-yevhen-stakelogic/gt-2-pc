#include "game/race/course_animation.h"
#include "game/race/model_update.h"
#include "game/race/car_model.h"
#include "ee/fpu.h"

namespace gt4::game::race {
void RelocateCourseMinimap(const GuestRam &ram, uint32_t map) {
    ram.W32(map + 0x28, ram.U32(map + 0x28) + map);
    if (ram.U32(map + 0x2c))
        ram.W32(map + 0x30, ram.U32(map + 0x30) + map);
    setup::TextureRelocate({ram.base}, ram.U32(map + 0x28));
}
void ReleaseTextureAnimationHold(const GuestRam &ram, uint32_t texture, int32_t selector) {
    const uint32_t header = ram.U32(texture + 0x24);
    if (!header || !ram.U32(header + 4))
        return;
    for (uint32_t i = 0; i < ram.U16(header); ++i) {
        const uint32_t record = ram.U32(header + 4) + 32 * i;
        if (selector < 0 || ram.U16(record) == static_cast<uint32_t>(selector))
            ram.W16(record + 0x1c, static_cast<uint16_t>(ram.U16(record + 0x1c) - 1));
    }
}
namespace {
template <class F> void Textures(const GuestRam &ram, uint32_t model, F visit) {
    for (uint32_t i = 0; i < ram.U16(model + 0x1e); ++i) {
        if (!ram.U32(ram.U32(model + 0x44) + 4 * i))
            continue;
        for (uint32_t j = 0; j < ram.U16(model + 0x1c); ++j)
            visit(ram.U32(ram.U32(ram.U32(model + 0x44) + 4 * i) + 4 * j));
    }
}
constexpr uint32_t offsets[] = {4, 0x54, 0x58, 0x14, 0x24};
} // namespace
void AdvanceModelTextureAnimations(const GuestRam &ram, uint32_t model, int32_t selector, uint32_t dt) {
    Textures(ram, model, [&](uint32_t texture) { UpdateTextureAnimation(ram, texture, selector, dt); });
}
void ReleaseModelTextureHolds(const GuestRam &ram, uint32_t model, int32_t selector) {
    Textures(ram, model, [&](uint32_t texture) { ReleaseTextureAnimationHold(ram, texture, selector); });
}
void AdvanceSingleModelTexture(const GuestRam &ram, uint32_t model, int32_t selector, uint32_t dt) {
    if (model && ram.U32(model + 0x1c))
        UpdateTextureAnimation(ram, ram.U32(model + 0x1c), selector, dt);
}
void ReleaseSingleModelTextureHold(const GuestRam &ram, uint32_t model, int32_t selector) {
    if (model && ram.U32(model + 0x1c))
        ReleaseTextureAnimationHold(ram, ram.U32(model + 0x1c), selector);
}
void AdvanceCourseTextureAnimations(const GuestRam &ram, uint32_t course, int32_t selector, uint32_t dt) {
    for (uint32_t offset : offsets)
        if (const uint32_t model = ram.U32(course + offset))
            AdvanceModelTextureAnimations(ram, model, selector, dt);
    AdvanceSingleModelTexture(ram, ram.U32(course + 0x78), selector, dt);
}
void ReleaseCourseTextureHolds(const GuestRam &ram, uint32_t course, int32_t selector) {
    for (uint32_t offset : offsets)
        if (const uint32_t model = ram.U32(course + offset))
            ReleaseModelTextureHolds(ram, model, selector);
    ReleaseSingleModelTextureHold(ram, ram.U32(course + 0x78), selector);
}
void StartCourseCountdown(const GuestRam &ram, uint32_t course, uint32_t seconds) {
    AdvanceCourseTextureAnimations(ram, course, 1, 0x42c80000);
    ReleaseCourseTextureHolds(ram, course, 1);
    AdvanceCourseTextureAnimations(ram, course, 1, ee::FpuNeg(seconds));
    ReleaseCourseTextureHolds(ram, course, 1);
}
} // namespace gt4::game::race
