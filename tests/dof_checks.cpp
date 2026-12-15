// Depth of field (RenderOptions::depthOfField): the half-resolution dof.frag pass computes the circle of
// confusion from the scene depth against the followed car's distance and blurs outside the focus band; the
// composite mixes that blurred colour over the sharp FXAA/CAS result. Offscreen pixel checks pin the option-off
// path (exact black outside the quads), the focused distance staying pixel-identical, a far quad losing luma
// to the blur, the foreground gate keeping a near surface from bleeding, the GraphicsSettings mapping, and the
// sampler2DMS variant when the device supports 4x.
#include "offscreen_car_audit.h"
#include "gt2view/vk_scene_renderer.h"
#include "gt2game/graphics_options.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>

using namespace gt2view;

namespace {
int checks = 0;
void Check(bool value, const char* message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

// Column-major screen quad with an explicit reversed-Z depth: local x/y in [-1, 1] -> NDC scaled by
// xHalf / yHalf around (cx, cy), clip z = zNdc (the renderer's z_ndc = zNear / distance).
std::array<float, 16> MvpRectDepth(float xHalf, float yHalf, float cx, float cy, float zNdc) {
    std::array<float, 16> m{};
    m[0] = xHalf;
    m[5] = yHalf;
    m[12] = cx;
    m[13] = cy;
    m[14] = zNdc;
    m[15] = 1.0f;
    return m;
}

void Quad(std::vector<SceneVertex>& vertices, const float rgb[3]) {
    for (const auto& corner : std::array<std::array<float, 2>, 6>{{{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}}}) {
        SceneVertex vertex{};
        vertex.pos[0] = corner[0];
        vertex.pos[1] = corner[1];
        std::copy_n(rgb, 3, vertex.color);
        vertices.push_back(vertex);
    }
}

// RGBA bytes of one pixel of the 64x64 audit frame.
struct Pixel { int rgba[4]; };
Pixel At(const std::vector<uint8_t>& rgba, int x, int y) {
    const size_t at = (size_t(y) * 64 + size_t(x)) * 4;
    return {{rgba[at], rgba[at + 1], rgba[at + 2], rgba[at + 3]}};
}

float Luma(const Pixel& p) {
    return (0.2126f * p.rgba[0] + 0.7152f * p.rgba[1] + 0.0722f * p.rgba[2]) / 255.0f;
}

bool Black(const Pixel& p) {
    return p.rgba[0] == 0 && p.rgba[1] == 0 && p.rgba[2] == 0;
}

bool Same(const Pixel& a, const Pixel& b) {
    return std::equal(std::begin(a.rgba), std::end(a.rgba), std::begin(b.rgba));
}
} // namespace

int main() {
    std::unique_ptr<Device> device;
    try {
        device = std::make_unique<Device>();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "dof_checks skipped: %s\n", e.what());
        return 0; // no Vulkan device on this machine
    }
    try {
        VkContext context(device->existing);
        VkSceneRenderer renderer(context, VkExtent2D{64, 64}, VK_FORMAT_R8G8B8A8_UNORM);
        renderer.EnableDecodedTextures(false);
        renderer.clearColor[0] = 0;
        renderer.clearColor[1] = 0;
        renderer.clearColor[2] = 0; // the depth of field scenes' black background

        // The scene: a near 8x8 quad at 5 m (pixels 20..27 x 28..35) and a far 8x8 quad at 60 m
        // (pixels 40..47 x 28..35), both luma 0.85. The renderer's near plane is 0.1, so the reversed-Z
        // clip z that decodes to `metres` is 0.1 / metres.
        const float bright[3] = {0.85f, 0.85f, 0.85f};
        std::vector<SceneVertex> vertices;
        Quad(vertices, bright);
        Quad(vertices, bright);
        renderer.SetVertices(0, vertices);
        std::vector<DrawItem> items(2);
        for (size_t i = 0; i < items.size(); ++i) {
            items[i].firstVertex = uint32_t(i) * 6;
            items[i].vertexCount = 6;
            items[i].space = kSpaceWorld;
            items[i].blend = kBlendOpaque;
        }
        {
            const auto m = MvpRectDepth(0.125f, 0.125f, -0.25f, 0, 0.1f / 5.0f);
            std::copy(m.begin(), m.end(), items[0].mvp);
        }
        {
            const auto m = MvpRectDepth(0.125f, 0.125f, 0.25f, 0, 0.1f / 60.0f);
            std::copy(m.begin(), m.end(), items[1].mvp);
        }

        auto render = [&](bool dof, float focus, uint32_t msaa) {
            RenderOptions options;
            options.sceneScale = 1.0f;
            options.msaa = msaa;
            options.depthOfField = dof;
            renderer.SetOptions(options);
            renderer.SetDepthOfFieldFocus(dof ? focus : 0.0f, 0.1f);
            renderer.Draw(items, {}, items.size());
            return renderer.SceneForAudit();
        };

        const auto off = render(false, 0, 1);
        // focus 5 m: the near quad is in focus (CoC 0), the far quad gathers the black around it.
        const auto inFocus = render(true, 5.0f, 1);

        const auto nearPixel = [](int x, int y) { return x >= 20 && x <= 27 && y >= 28 && y <= 35; };
        const auto farPixel = [](int x, int y) { return x >= 36 && x <= 43 && y >= 28 && y <= 35; };
        const auto outside = [&](int x, int y) { return !nearPixel(x, y) && !farPixel(x, y); };

        // The focused quad stays pixel-identical inside it. The outermost output pixels sit under the half-res
        // circle-of-confusion mask's bilinear transition (the spec's documented ~1 px edge softening), so the
        // exactness is asserted on the interior, away from that transition.
        for (int y = 29; y <= 34; ++y)
            for (int x = 21; x <= 26; ++x)
                Check(Same(At(off, x, y), At(inFocus, x, y)), "the focused quad interior is pixel-identical with depth of field on");
        int offLit = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if (outside(x, y) && !Black(At(off, x, y))) ++offLit;
        Check(offLit == 0, "depth of field off keeps every pixel outside the quads exactly (0,0,0)");
        // The blur runs at half resolution with a linear colour sampler over a nearest depth sampler, so a
        // quad's edge texels can leak a fraction of a pixel into the background; the foreground gate keeps the
        // surface bleed out (pinned 4 px from the near quad below). Assert no pixel outside the quads rises
        // above a quarter of the full luma.
        int lit = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                if (!outside(x, y)) continue;
                const Pixel p = At(inFocus, x, y);
                const int peak = std::max({p.rgba[0], p.rgba[1], p.rgba[2]});
                if (peak > 64) ++lit;
            }
        Check(lit == 0, "the out-of-focus background stays dark next to the bright quads (no surface bleed)");

        // The far quad at the near quad's focus: its centre luma drops when it gathers the black around it.
        const auto farFocused = render(true, 5.0f, 1);
        Check(Luma(At(farFocused, 40, 32)) < 0.6f * Luma(At(off, 40, 32)),
              "an out-of-focus far quad loses peak luma to the blur");
        // The gate is proven at 4 px from the in-focus near quad: a gate failure would spread its 0.85 luma
        // across the blur radius (6 half-res px); the half-res edge transition is confined to the first pixel.
        const auto peak = [](const Pixel& p) { return std::max({p.rgba[0], p.rgba[1], p.rgba[2]}); };
        Check(peak(At(farFocused, 16, 32)) <= 64 && peak(At(farFocused, 31, 32)) <= 64 &&
              peak(At(farFocused, 24, 24)) <= 64 && peak(At(farFocused, 24, 39)) <= 64,
              "the foreground gate keeps the blurred background dark next to a nearer surface");

        // The far quad at its own focus is pixel-identical to the off path inside it (same 1 px edge transition).
        const auto farAtFocus = render(true, 60.0f, 1);
        for (int y = 29; y <= 34; ++y)
            for (int x = 37; x <= 42; ++x)
                Check(Same(At(off, x, y), At(farAtFocus, x, y)), "the far quad interior is pixel-identical at its own focus");

        // The settings mapping stays direct.
        gt2::shell::GraphicsSettings settings;
        Check(!gt2game::RenderOptionsOf(settings).depthOfField, "RenderOptionsOf maps depth of field off");
        settings.depthOfField = true;
        Check(gt2game::RenderOptionsOf(settings).depthOfField, "RenderOptionsOf maps depth of field on");

        // The option off must not allocate the depth of field target, even when another effect forces the
        // offscreen scene target, and it must not cost the scene pass a depth store.
        RenderOptions offTargets;
        offTargets.sceneScale = 1.0f;
        offTargets.bloom = true; // forces the offscreen scene target
        renderer.SetOptions(offTargets);
        renderer.Draw(items, {}, items.size());
        Check(!renderer.DepthOfFieldTargetForAudit(), "no depth of field target while the option is off");

        // The scene depth is stored only while the pass actually runs (the focus guard disables it otherwise).
        RenderOptions onTargets;
        onTargets.sceneScale = 1.0f;
        onTargets.depthOfField = true;
        renderer.SetOptions(onTargets);
        renderer.SetDepthOfFieldFocus(0.0f, 0.1f); // a car-attached eye: the guard turns the pass off
        renderer.Draw(items, {}, items.size());
        Check(!renderer.SceneDepthStoreForAudit(), "the scene depth is stored only while the depth of field pass runs");
        renderer.SetDepthOfFieldFocus(5.0f, 0.1f);
        renderer.Draw(items, {}, items.size());
        Check(renderer.SceneDepthStoreForAudit(), "the scene depth is stored while the depth of field pass runs");

        // The MSAA variant reads the stored multisampled depth (sampler2DMS); only when the device has 4x.
        const auto msFocused = render(true, 5.0f, 4);
        const uint32_t samples = renderer.EffectiveMsaa();
        if (samples > 1) {
            Check(Luma(At(msFocused, 40, 32)) < 0.6f * Luma(At(off, 40, 32)),
                  "the far quad blurs through sampler2DMS under MSAA");
        } else {
            std::printf("MSAA unavailable, the sampler2DMS variant was not exercised\n");
        }

        std::printf("%d depth of field checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
}
