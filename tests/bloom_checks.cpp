// Bloom (RenderOptions::bloom): the scene -> window composite adds the LDR threshold glow of bloom.frag
// (bright-pass at luma 0.45 with a 0.10 soft knee, half-res separable Gaussian, strength 0.425). Offscreen
// pixel checks pin the untouched option-off path (exact black outside the source quad), the glow spreading
// within 12 px of a luma-0.85 quad (below the UNORM ceiling, so an overshoot cannot hide under it) within
// the analytic knee bound, the threshold being real (a luma-0.25 quad spreads nothing), and the
// GraphicsSettings mapping. The option off must keep the former output byte-exact.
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

// Column-major screen quad (the post_filter_checks shape): local x/y in [-1, 1] -> NDC scaled by
// xHalf / yHalf around (xCenter, yCenter), z = w so it sits at the front of the reversed-Z screen band.
std::array<float, 16> MvpRect(float xHalf, float yHalf, float xCenter, float yCenter) {
    std::array<float, 16> m{};
    m[0] = xHalf;
    m[5] = yHalf;
    m[12] = xCenter;
    m[13] = yCenter;
    m[14] = 1.0f;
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
} // namespace

int main() {
    std::unique_ptr<Device> device;
    try {
        device = std::make_unique<Device>();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "bloom_checks skipped: %s\n", e.what());
        return 0; // no Vulkan device on this machine
    }
    try {
        VkContext context(device->existing);
        VkSceneRenderer renderer(context, VkExtent2D{64, 64}, VK_FORMAT_R8G8B8A8_UNORM);
        renderer.EnableDecodedTextures(false);
        renderer.clearColor[0] = 0;
        renderer.clearColor[1] = 0;
        renderer.clearColor[2] = 0; // the bloom scenes' black background

        // The scene: a full-screen black quad and an 8x8 quad at the centre (NDC [-0.125, 0.125] in both
        // axes -> pixels 28..35), once at luma 0.85 (below the UNORM ceiling) and once at luma 0.25 (below
        // the 0.45 threshold's 0.35 cutoff).
        const float black[3] = {0, 0, 0};
        const float bright[3] = {0.85f, 0.85f, 0.85f};
        const float dim[3] = {0.25f, 0.25f, 0.25f};
        std::vector<SceneVertex> vertices;
        Quad(vertices, black);
        Quad(vertices, bright);
        Quad(vertices, dim);
        renderer.SetVertices(0, vertices);
        std::vector<DrawItem> scene(2), sceneDim(2);
        for (std::vector<DrawItem>* items : {&scene, &sceneDim})
            for (size_t i = 0; i < items->size(); ++i) {
                (*items)[i].firstVertex = uint32_t(i) * 6;
                (*items)[i].vertexCount = 6;
                (*items)[i].space = kSpaceScreen;
                (*items)[i].blend = kBlendOpaque;
            }
        {
            const auto m = MvpRect(1, 1, 0, 0); // the background
            std::copy(m.begin(), m.end(), scene[0].mvp);
            std::copy(m.begin(), m.end(), sceneDim[0].mvp);
        }
        {
            const auto m = MvpRect(0.125f, 0.125f, 0, 0); // the 8x8 centre quad
            std::copy(m.begin(), m.end(), scene[1].mvp);
            std::copy(m.begin(), m.end(), sceneDim[1].mvp);
        }
        scene[1].firstVertex = 6;
        sceneDim[1].firstVertex = 12;

        auto render = [&](const std::vector<DrawItem>& items, bool bloom) {
            RenderOptions options;
            options.sceneScale = 1.0f;
            options.msaa = 1;
            options.bloom = bloom;
            renderer.SetOptions(options);
            renderer.Draw(items, {}, items.size());
            return renderer.SceneForAudit();
        };
        const auto off = render(scene, false);
        const auto on = render(scene, true);
        const auto dimOn = render(sceneDim, true);

        // The quad's silhouette: pixels 28..35 in both axes; outside is the rest of the frame.
        const auto outside = [](int x, int y) { return x < 28 || x > 35 || y < 28 || y > 35; };

        // bloom off: pixels outside the bright quad's silhouette are exactly (0,0,0) (the untouched path).
        int offLit = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if (outside(x, y) && !Black(At(off, x, y))) ++offLit;
        Check(offLit == 0, "bloom off keeps every pixel outside the bright quad exactly (0,0,0)");

        // bloom on, luma-0.85 quad: the glow spreads within 12 px outside the silhouette and stays within
        // the analytic bound of bloom.frag's knee math. The bright-pass writes a uniform region's knee
        // contribution max(luma - (threshold - kKnee), 0.0) -- its rgb * knee / luma premultiply comes out
        // at exactly the knee for a uniform region -- = 0.85 - (0.45 - 0.10) = 0.50; the Gaussian's kWeights
        // sum to 1, so the blur never exceeds its source; the composite adds strength * glow = 0.425 * 0.50
        // = 0.2125 on top of the scene. Outside the silhouette the scene is black, so the glow bound alone
        // caps the spread; a pixel of the frame is capped by the source peak plus the same bound. The
        // UNORM8 stores round each stage to a byte, so the checks add one byte of rounding slack per store.
        const float glowBound = 0.425f * (0.85f - (0.45f - 0.10f)); // 0.2125
        const float quantSlack = 2.0f / 255.0f;
        float peak = 0;
        for (int y = 28; y <= 35; ++y)
            for (int x = 28; x <= 35; ++x) peak = std::max(peak, Luma(At(off, x, y)));
        int spread = 0;
        float spreadMax = 0, frameMax = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                const float luma = Luma(At(on, x, y));
                frameMax = std::max(frameMax, luma);
                if (outside(x, y) && x >= 16 && x <= 47 && y >= 16 && y <= 47) {
                    spreadMax = std::max(spreadMax, luma);
                    if (luma > 0) ++spread;
                }
            }
        std::printf("bloom peak %.4f, spread max %.4f, frame max %.4f (analytic glow bound %.4f)\n", peak, spreadMax, frameMax, glowBound);
        Check(spread > 0, "the bright quad's glow spreads within 12 px outside its silhouette");
        Check(spreadMax <= peak, "the spread never exceeds the quad's own peak luma");
        Check(spreadMax <= glowBound + quantSlack, "the spread stays within the analytic glow bound (0.2125)");
        Check(frameMax <= peak + glowBound + quantSlack, "no pixel exceeds the source peak plus the glow (no overshoot past the additive bound)");

        // bloom on, luma-0.25 quad (below the 0.45 threshold's 0.35 cutoff): outside pixels stay exactly (0,0,0)
        // (the threshold is real, not a generic blur).
        int dimLit = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x)
                if (outside(x, y) && !Black(At(dimOn, x, y))) ++dimLit;
        Check(dimLit == 0, "a luma-0.25 quad spreads nothing (the 0.45 threshold is real)");

        // The settings mapping stays direct.
        gt2::shell::GraphicsSettings settings;
        gt2game::vrPresentation = true;
        Check(!gt2game::RenderOptionsOf(gt2::shell::GraphicsSettings{}).bloom, "VR skips flat bloom");
        gt2game::vrPresentation = false;
        settings.bloom = false;
        Check(gt2game::RenderOptionsOf(settings).bloom == settings.bloom, "RenderOptionsOf maps bloom off");
        settings.bloom = true;
        Check(gt2game::RenderOptionsOf(settings).bloom == settings.bloom, "RenderOptionsOf maps bloom on");

        std::printf("%d bloom checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
}
