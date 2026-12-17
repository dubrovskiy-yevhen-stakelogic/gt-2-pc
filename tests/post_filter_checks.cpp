// Edge smoothing (RenderOptions::edgeSmoothing): the scene -> window blit becomes a composite pass
// (console-style FXAA plus AMD CAS sharpening when the scene target is upsampled). Offscreen pixel checks
// pin the untouched option-off path (pure edge pixels), the FXAA blend across a hard vertical boundary with
// flat regions still exact, CAS never eroding the line's saturated core on the upscale scene, the composite
// taps spanning scene texels at scene scale 0.5 (a diagonal staircase's band count), the effect reaching
// the direct path at scene scale 1.0 / MSAA 1, and the GraphicsSettings mapping. The option off must keep
// the former output byte-exact.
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

// Column-major screen quad: local x/y in [-1, 1] -> NDC scaled by xHalf / yHalf around (xCenter, yCenter),
// z = w so it sits at the front of the reversed-Z screen band.
std::array<float, 16> MvpRect(float xHalf, float xCenter, float yHalf = 1.0f, float yCenter = 0.0f) {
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

// Pure black or pure white.
bool Pure(const Pixel& p) {
    if (p.rgba[3] != 255 || p.rgba[0] != p.rgba[1] || p.rgba[1] != p.rgba[2]) return false;
    return p.rgba[0] == 0 || p.rgba[0] == 255;
}

bool White(const Pixel& p) {
    return p.rgba[0] == 255 && p.rgba[1] == 255 && p.rgba[2] == 255 && p.rgba[3] == 255;
}

// The intermediate-luma window of the brief: (0.05, 0.95).
bool Blended(const Pixel& p) {
    const float luma = Luma(p);
    return p.rgba[3] == 255 && luma > 0.05f && luma < 0.95f;
}
} // namespace

int main() {
    std::unique_ptr<Device> device;
    try {
        device = std::make_unique<Device>();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "post_filter_checks skipped: %s\n", e.what());
        return 0; // no Vulkan device on this machine
    }
    try {
        VkContext context(device->existing);
        VkSceneRenderer renderer(context, VkExtent2D{64, 64}, VK_FORMAT_R8G8B8A8_UNORM);
        renderer.EnableDecodedTextures(false);
        renderer.clearColor[0] = 0;
        renderer.clearColor[1] = 0;
        renderer.clearColor[2] = 0; // the line scene's black background

        // Edge scene: left half white quad, right half black quad, hard vertical boundary at x = 32.
        const float white[3] = {1, 1, 1};
        const float black[3] = {0, 0, 0};
        std::vector<SceneVertex> vertices;
        Quad(vertices, white);
        Quad(vertices, black);
        renderer.SetVertices(0, vertices);
        std::vector<DrawItem> edge(2);
        for (size_t i = 0; i < edge.size(); ++i) {
            edge[i].firstVertex = uint32_t(i) * 6;
            edge[i].vertexCount = 6;
            edge[i].space = kSpaceScreen;
            edge[i].blend = kBlendOpaque;
        }
        {
            const auto m = MvpRect(1, -1); // NDC [-2, 0]: the left half
            std::copy(m.begin(), m.end(), edge[0].mvp);
        }
        {
            const auto m = MvpRect(1, 1); // NDC [0, 2]: the right half
            std::copy(m.begin(), m.end(), edge[1].mvp);
        }

        RenderOptions options;
        options.edgeSmoothing = false;
        renderer.SetOptions(options);
        renderer.Draw(edge, {}, edge.size());
        const auto off = renderer.SceneForAudit();
        int pure = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 31; x <= 33; ++x)
                pure += Pure(At(off, x, y)) ? 1 : 0;
        Check(pure == 64 * 3, "edge off keeps every pixel of columns 31..33 pure black or white");

        options.edgeSmoothing = true;
        renderer.SetOptions(options);
        renderer.Draw(edge, {}, edge.size());
        const auto on = renderer.SceneForAudit();
        int blended = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 30; x <= 34; ++x)
                blended += Blended(At(on, x, y)) ? 1 : 0;
        Check(blended >= 3, "FXAA blends across the boundary (intermediate luma in columns 30..34)");
        int flat = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 2; x <= 8; ++x)
                flat += White(At(on, x, y)) ? 1 : 0;
        Check(flat == 64 * 7, "flat white columns 2..8 stay exactly white");

        // Upscale scene: a 2-pixel white vertical line (NDC [-0.0625, 0.0625]) on black at sceneScale 0.5
        // (32x32 scene into the 64x64 window): CAS sharpening must never erode the line's saturated core.
        std::vector<SceneVertex> lineVertices;
        Quad(lineVertices, white);
        renderer.SetVertices(12, lineVertices);
        std::vector<DrawItem> line(1);
        line[0].firstVertex = 12;
        line[0].vertexCount = 6;
        line[0].space = kSpaceScreen;
        line[0].blend = kBlendOpaque;
        {
            const auto m = MvpRect(0.0625f, 0);
            std::copy(m.begin(), m.end(), line[0].mvp);
        }

        options = RenderOptions();
        options.sceneScale = 0.5f;
        options.edgeSmoothing = false;
        renderer.SetOptions(options);
        renderer.Draw(line, {}, line.size());
        const auto lineOff = renderer.SceneForAudit();
        options.edgeSmoothing = true;
        renderer.SetOptions(options);
        renderer.Draw(line, {}, line.size());
        const auto lineOn = renderer.SceneForAudit();
        // The invariant is the line's saturated core (columns 31..32): sharpening must never erode it. The
        // shoulder columns carry the FXAA sub-pixel blend's designed edge smoothing at the scene-texel taps
        // (printed below), so a whole-column mean would pin that smoothing instead of the sharpening.
        double meanOff = 0, meanOn = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 31; x <= 32; ++x) {
                meanOff += Luma(At(lineOff, x, y));
                meanOn += Luma(At(lineOn, x, y));
            }
        Check(meanOn >= meanOff, "CAS sharpening never reduces the line's saturated core when upsampled");
        std::printf("saturated line profile cols 29..34: off =");
        for (int x = 29; x <= 34; ++x) std::printf(" %d", At(lineOff, x, 32).rgba[0]);
        std::printf(", on =");
        for (int x = 29; x <= 34; ++x) std::printf(" %d", At(lineOn, x, 32).rgba[0]);
        std::printf("\n");

        // Non-saturated step edge at sceneScale 0.5 (left half rgb(0.25), right half rgb(0.75)): CAS
        // sharpening must strictly raise the edge contrast. The boundary falls between window columns 31
        // and 32, so the first interior pixel of each half is column 31 (dark) and column 32 (bright).
        const float dark[3] = {0.25f, 0.25f, 0.25f};
        const float bright[3] = {0.75f, 0.75f, 0.75f};
        std::vector<SceneVertex> stepVertices;
        Quad(stepVertices, dark);
        Quad(stepVertices, bright);
        renderer.SetVertices(18, stepVertices);
        std::vector<DrawItem> step(2);
        for (size_t i = 0; i < step.size(); ++i) {
            step[i].firstVertex = 18 + uint32_t(i) * 6;
            step[i].vertexCount = 6;
            step[i].space = kSpaceScreen;
            step[i].blend = kBlendOpaque;
        }
        {
            const auto m = MvpRect(1, -1);
            std::copy(m.begin(), m.end(), step[0].mvp);
        }
        {
            const auto m = MvpRect(1, 1);
            std::copy(m.begin(), m.end(), step[1].mvp);
        }
        options = RenderOptions();
        options.sceneScale = 0.5f;
        options.edgeSmoothing = false;
        renderer.SetOptions(options);
        renderer.Draw(step, {}, step.size());
        const auto stepOff = renderer.SceneForAudit();
        options.edgeSmoothing = true;
        renderer.SetOptions(options);
        renderer.Draw(step, {}, step.size());
        const auto stepOn = renderer.SceneForAudit();
        const int darkOff = At(stepOff, 31, 32).rgba[0], darkOn = At(stepOn, 31, 32).rgba[0];
        const int brightOff = At(stepOff, 32, 32).rgba[0], brightOn = At(stepOn, 32, 32).rgba[0];
        std::printf("CAS step scene pixels (byte values; sources: dark 64, bright 191): dark col 31 off=%d on=%d, bright col 32 off=%d on=%d\n",
                    darkOff, darkOn, brightOff, brightOn);
        std::printf("CAS step edge profile cols 29..34: off =");
        for (int x = 29; x <= 34; ++x) std::printf(" %d", At(stepOff, x, 32).rgba[0]);
        std::printf(", on =");
        for (int x = 29; x <= 34; ++x) std::printf(" %d", At(stepOn, x, 32).rgba[0]);
        std::printf("\n");
        Check(darkOn < darkOff, "CAS darkens the dark side of the upscaled edge");
        Check(brightOn > brightOff, "CAS brightens the bright side of the upscaled edge");
        Check(Luma(At(stepOn, 31, 32)) >= 0.25f, "CAS does not overshoot below the dark source value");
        Check(Luma(At(stepOn, 32, 32)) <= 0.75f, "CAS does not overshoot past the bright source value");

        // Diagonal staircase scene at sceneScale 0.5: a 1-scene-texel-step diagonal from corner to corner
        // between rgb(0.25) and rgb(0.75) (unsaturated greys, away from the UNORM ceilings). Smoothing a
        // staircase along a diagonal is FXAA's defining job; a degenerate FXAA that falls back to the raw
        // magnification (as the window-space taps did) leaves only the staircase's stepped mix band. The
        // count of pixels strictly between the two source greys separates the cases by whole pixels.
        const float stairDark[3] = {0.25f, 0.25f, 0.25f};
        const float stairBright[3] = {0.75f, 0.75f, 0.75f};
        std::vector<SceneVertex> stairVertices;
        Quad(stairVertices, stairDark); // the dark field the staircase cuts into
        for (int j = 0; j < 32; ++j) Quad(stairVertices, stairBright); // one strip per scene row
        renderer.SetVertices(32, stairVertices);
        std::vector<DrawItem> stair(33);
        for (size_t i = 0; i < stair.size(); ++i) {
            stair[i].firstVertex = 32 + uint32_t(i) * 6;
            stair[i].vertexCount = 6;
            stair[i].space = kSpaceScreen;
            stair[i].blend = kBlendOpaque;
        }
        {
            const auto m = MvpRect(1, 0); // the dark field
            std::copy(m.begin(), m.end(), stair[0].mvp);
        }
        for (int j = 0; j < 32; ++j) {
            // Strip j covers the two window rows of scene row j right of the staircase's scene column j
            // (NDC x [j/16 - 1, 1] = pixels [2j, 64), NDC y the 2-row band [1 - (j+1)/16, 1 - j/16]).
            const auto m = MvpRect(1.0f - j / 32.0f, j / 32.0f, 1.0f / 32.0f, 1.0f - (2 * j + 1) / 32.0f);
            std::copy(m.begin(), m.end(), stair[1 + j].mvp);
        }
        options = RenderOptions();
        options.sceneScale = 0.5f;
        options.edgeSmoothing = false;
        renderer.SetOptions(options);
        renderer.Draw(stair, {}, stair.size());
        const auto stairOff = renderer.SceneForAudit();
        options.edgeSmoothing = true;
        renderer.SetOptions(options);
        renderer.Draw(stair, {}, stair.size());
        const auto stairOn = renderer.SceneForAudit();
        int stairDarkByte = 255, stairBrightByte = 0; // the source greys as the frame quantized them
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                const int b = At(stairOff, x, y).rgba[0];
                if (b < stairDarkByte) stairDarkByte = b;
                if (b > stairBrightByte) stairBrightByte = b;
            }
        const auto stairBlend = [](const std::vector<uint8_t>& frame, int lo, int hi) {
            int count = 0;
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) {
                    const int b = At(frame, x, y).rgba[0];
                    if (b != lo && b != hi) ++count; // the diagonal's transition band: neither source grey
                }
            return count;
        };
        const int stairFlat = stairBlend(stairOff, stairDarkByte, stairBrightByte);
        const int stairSmoothed = stairBlend(stairOn, stairDarkByte, stairBrightByte);
        std::printf("diagonal staircase band pixels at scene scale 0.5: flat magnification = %d, FXAA on = %d (source bytes %d..%d)\n",
                    stairFlat, stairSmoothed, stairDarkByte, stairBrightByte);
        // The band count pins the composite's tap geometry: post.texel must be the scene texel. Measured
        // states on this scene (64x64, band = neither source grey): fixed scene taps + CAS = 497 (this
        // render), the old window-space taps + CAS = 435 (the tap-geometry regression this pins), FXAA
        // forced flat + CAS = 494 (the band widening is CAS's overshoot past the greys, not FXAA's blend),
        // blit magnification = 248 (the raw mix band). The 460 threshold sits ~7% from both tap states.
        Check(stairSmoothed >= 460, "the composite taps span scene texels at scene scale 0.5 (the diagonal's band stays at the fixed-tap level)");

        // The same scene at sceneScale 1.0 / MSAA 1 (the direct path): the blend must reach it.
        options = RenderOptions();
        options.edgeSmoothing = false;
        renderer.SetOptions(options);
        renderer.Draw(line, {}, line.size());
        const auto directOff = renderer.SceneForAudit();
        options.edgeSmoothing = true;
        renderer.SetOptions(options);
        renderer.Draw(line, {}, line.size());
        const auto directOn = renderer.SceneForAudit();
        int directBlended = 0, directPure = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 29; x <= 35; ++x) {
                directBlended += Blended(At(directOn, x, y)) ? 1 : 0;
                directPure += Pure(At(directOff, x, y)) ? 1 : 0;
            }
        Check(directPure == 64 * 7, "line off at scene scale 1.0 is pure black or white");
        Check(directBlended >= 3, "the blend reaches the direct path at scene scale 1.0 / MSAA 1");

        // The settings mapping stays direct.
        gt2::shell::GraphicsSettings settings;
        settings.edgeSmoothing = false;
        Check(gt2game::RenderOptionsOf(settings).edgeSmoothing == settings.edgeSmoothing, "RenderOptionsOf maps edgeSmoothing off");
        settings.edgeSmoothing = true;
        Check(gt2game::RenderOptionsOf(settings).edgeSmoothing == settings.edgeSmoothing, "RenderOptionsOf maps edgeSmoothing on");

        std::printf("%d post filter checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::printf("FAIL: %s\n", e.what());
        return 1;
    }
}
