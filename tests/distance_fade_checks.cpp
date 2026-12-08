// Distance fade (RenderOptions::distanceFade): scene geometry fades into the sky colour in the outer
// quarter of the draw distance. Offscreen pixel checks pin the fade band (0.75 * farClip .. farClip),
// the exact vanilla output with the option off, the mirror passes staying unfaded, and the
// GraphicsSettings mapping. The option off must keep the former output byte-exact.
#include "offscreen_car_audit.h"
#include "gt2view/vk_scene_renderer.h"
#include "gt2game/graphics_options.h"
#include <cstdio>
#include <memory>

using namespace gt2view;

namespace {
int checks = 0;
void Check(bool value, const char* message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

// Column-major perspective x translate: the quad lands at view depth `depth` (clip w = inScreen.z),
// at x centre `xCenter`, with z = w so it sits at the front of the reversed-Z screen band.
std::array<float, 16> MvpAtDepth(float depth, float xCenter) {
    std::array<float, 16> m{};
    m[0] = .20f * depth;  // local x in [-1,1] -> NDC half width .2
    m[5] = .15f * depth;  // local y in [-1,1] -> NDC half height .15
    m[12] = xCenter * depth;
    m[14] = depth;        // z = w
    m[15] = depth;        // w = depth for the quad at z = 0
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

// RGBA bytes of one pixel of the 64x64 audit frame (NDC -> pixels: x = (ndc + 1) * .5 * w).
struct Pixel { int rgba[4]; };
Pixel At(const std::vector<uint8_t>& rgba, int x, int y) {
    const size_t at = (size_t(y) * 64 + size_t(x)) * 4;
    return {{rgba[at], rgba[at + 1], rgba[at + 2], rgba[at + 3]}};
}

bool Same(const Pixel& p, const float rgb[3]) {
    for (int c = 0; c < 3; ++c)
        if (std::abs(p.rgba[c] - std::lround(rgb[c] * 255.0f)) > 0) return false;
    return p.rgba[3] == 255;
}

double Distance(const Pixel& p, const float rgb[3]) {
    double sum = 0;
    for (int c = 0; c < 3; ++c) {
        const double d = p.rgba[c] - rgb[c] * 255.0;
        sum += d * d;
    }
    return std::sqrt(sum);
}

float SmoothStep(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
} // namespace

int main() {
    std::unique_ptr<Device> device;
    try {
        device = std::make_unique<Device>();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "distance_fade_checks skipped: %s\n", e.what());
        return 0; // no Vulkan device on this machine
    }
    try {
        VkContext context(device->existing);
        VkSceneRenderer renderer(context, VkExtent2D{64, 64}, VK_FORMAT_R8G8B8A8_UNORM);
        renderer.EnableDecodedTextures(false);
        renderer.clearColor[0] = 0;
        renderer.clearColor[1] = 0;
        renderer.clearColor[2] = 1; // the sky the fade mixes toward

        // Four flat screen-space quads at view depths 50, 80, 95 and a mirror-mode quad at 95.
        const float k50[3] = {200 / 255.0f, 100 / 255.0f, 50 / 255.0f};
        const float k80[3] = {50 / 255.0f, 200 / 255.0f, 100 / 255.0f};
        const float k95[3] = {100 / 255.0f, 50 / 255.0f, 200 / 255.0f};
        const float kMirror[3] = {240 / 255.0f, 200 / 255.0f, 40 / 255.0f};
        const float sky[3] = {0, 0, 1};
        std::vector<SceneVertex> vertices;
        Quad(vertices, k50);
        Quad(vertices, k80);
        Quad(vertices, k95);
        Quad(vertices, kMirror);
        renderer.SetVertices(0, vertices);
        std::vector<DrawItem> items(4);
        const float depths[4] = {50, 80, 95, 95};
        const float centres[4] = {-.75f, -.25f, .25f, .75f};
        for (size_t i = 0; i < items.size(); ++i) {
            items[i].firstVertex = uint32_t(i) * 6;
            items[i].vertexCount = 6;
            items[i].space = kSpaceScreen;
            items[i].blend = kBlendOpaque;
            const auto mvp = MvpAtDepth(depths[i], centres[i]);
            std::copy(mvp.begin(), mvp.end(), items[i].mvp);
        }
        items[3].mirrorView = 2; // the mirror-mode options bits; the fade must skip these passes

        RenderOptions options;
        options.farClip = 100;        // the fade band is the outer quarter: 75 .. 100
        options.mirrorFarClip = 100;  // the mirror quad carries its own draw distance; the skip must still apply

        const int px[4] = {8, 24, 40, 56};
        constexpr int py = 32;

        // off == vanilla: the exact base colour everywhere.
        options.distanceFade = false;
        renderer.SetOptions(options);
        renderer.Draw(items, {}, items.size());
        const auto off = renderer.SceneForAudit();
        const float* bases[4] = {k50, k80, k95, kMirror};
        for (size_t i = 0; i < 4; ++i)
            Check(Same(At(off, px[i], py), bases[i]), "fade off keeps the base colour exactly");

        // on: before the band the fade is a no-op, in the band it mixes toward the sky.
        options.distanceFade = true;
        renderer.SetOptions(options);
        renderer.Draw(items, {}, items.size());
        const auto on = renderer.SceneForAudit();
        Check(Same(At(on, px[0], py), k50), "depth 50 stays at the base colour");
        Check(Same(At(on, px[3], py), kMirror), "the mirror-mode quad keeps its base colour");
        const Pixel near = At(on, px[1], py);
        const Pixel far = At(on, px[2], py);
        Check(far.rgba[3] == 255, "the faded pixel keeps its alpha");
        for (int c = 0; c < 3; ++c) {
            const int value = far.rgba[c];
            const int lo = std::min(int(std::lround(k95[c] * 255.0f)), int(std::lround(sky[c] * 255.0f)));
            const int hi = std::max(int(std::lround(k95[c] * 255.0f)), int(std::lround(sky[c] * 255.0f)));
            Check(value > lo && value < hi, "the depth 95 pixel lies strictly between base and sky");
        }
        Check(Distance(far, sky) < Distance(near, sky), "depth 95 is closer to the sky than depth 80");
        const float mix = SmoothStep(75, 100, 95); // pins the band start at 0.75 * farClip
        for (int c = 0; c < 3; ++c) {
            const double expected = k95[c] * 255.0 + (sky[c] * 255.0 - k95[c] * 255.0) * mix;
            Check(std::abs(far.rgba[c] - expected) <= 2.0, "depth 95 equals mix(base, sky, smoothstep(75, 100, 95)) within 2/255");
        }

        // The settings mapping stays direct.
        gt2::shell::GraphicsSettings settings;
        settings.distanceFade = false;
        Check(gt2game::RenderOptionsOf(settings).distanceFade == settings.distanceFade, "RenderOptionsOf maps distanceFade off");
        settings.distanceFade = true;
        Check(gt2game::RenderOptionsOf(settings).distanceFade == settings.distanceFade, "RenderOptionsOf maps distanceFade on");

        std::printf("%d distance fade checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
}
