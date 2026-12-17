// Checks for the three PC graphics toggles (distance fade, edge smoothing, bloom): the GraphicsSettings defaults and
// presets, the settings.txt Parse / Serialize keys, the SharedVrKey mirror, and the PC SETTINGS page keeping no effect
// rows (the toggles live in the port menu's graphics page) with the preset row last (kPcRowCount - 1).
#include "game/shell/shared_vr_settings.h"
#include "game/shell/title_options.h"
#include "game/shell/title_screens.h"

#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

static int checks = 0;
static void Check(bool value, const char* message) {
    checks++;
    if (!value) throw std::runtime_error(message);
}

int main() {
    try {
        using gt2::shell::GraphicsSettings;
        Check(!GraphicsSettings{}.distanceFade && !GraphicsSettings{}.edgeSmoothing && !GraphicsSettings{}.bloom,
              "the three effects default off");
        const GraphicsSettings vanilla = GraphicsSettings::Vanilla();
        Check(!vanilla.distanceFade && !vanilla.edgeSmoothing && !vanilla.bloom, "vanilla has no effects");
        const GraphicsSettings low = GraphicsSettings::LowSpec();
        Check(!low.distanceFade && !low.edgeSmoothing && !low.bloom, "low spec has no effects");
        Check(!GraphicsSettings::Modern().distanceFade && !GraphicsSettings::Modern().edgeSmoothing &&
              !GraphicsSettings::Modern().bloom, "modern keeps effects opt-in");
        // Parse / Serialize round-trip with exact keys and values
        GraphicsSettings g;
        Check(g.Parse("distance_fade", "0") && g.Parse("edge_smoothing", "0") && g.Parse("bloom", "0"), "keys parse");
        Check(!g.distanceFade && !g.edgeSmoothing && !g.bloom, "parse 0 turns off");
        const std::string text = g.Serialize();
        Check(text.find("distance_fade=0\n") != std::string::npos &&
              text.find("edge_smoothing=0\n") != std::string::npos &&
              text.find("bloom=0\n") != std::string::npos, "serialize emits the keys");
        GraphicsSettings back;
        std::istringstream in(text);
        for (std::string line; std::getline(in, line);) {
            const size_t eq = line.find('=');
            Check(eq != std::string::npos && back.Parse(line.substr(0, eq), line.substr(eq + 1)), "line parses");
        }
        Check(!back.distanceFade && !back.edgeSmoothing && !back.bloom, "round-trip preserves");
        Check(gt2::shell::SharedVrKey("distance_fade") && gt2::shell::SharedVrKey("edge_smoothing") &&
              gt2::shell::SharedVrKey("bloom"), "keys survive the VR settings mirror");
        Check(!GraphicsSettings{}.depthOfField, "depth of field defaults off");
        Check(!GraphicsSettings::Vanilla().depthOfField && !GraphicsSettings::LowSpec().depthOfField,
              "vanilla and low spec keep depth of field off");
        GraphicsSettings dof;
        Check(dof.Parse("depth_of_field", "1") && dof.depthOfField, "depth_of_field parses");
        Check(dof.Serialize().find("depth_of_field=1\n") != std::string::npos, "serialize emits depth_of_field");
        Check(gt2::shell::SharedVrKey("depth_of_field"), "depth_of_field survives the VR settings mirror");
        // The PC SETTINGS page keeps no effect rows (they live in the port menu); the preset row stays last
        gt2::shell::PcSettings pc;
        pc.graphics = GraphicsSettings::Modern();
        Check(gt2::shell::kPcRowCount == 13, "the PC SETTINGS page keeps no effect rows");
        for (int row = 0; row < gt2::shell::kPcRowCount - 1; row++) {
            const std::string label = gt2::shell::PcRowOf(pc, row).label;
            Check(label != "Distance Fade" && label != "Edge Smoothing" && label != "Bloom", "no effect row on the PC SETTINGS page");
        }
        Check(std::string(gt2::shell::PcRowOf(pc, gt2::shell::kPcRowCount - 1).label) == "Preset", "the preset row stays last");
        gt2::shell::StepPcRow(pc, 6, -1); // Textures: Smooth -> PS1 Nearest
        Check(!pc.graphics.smoothTextures, "row steps the field");
        Check(gt2::shell::PcRowOf(pc, gt2::shell::kPcRowCount - 1).index == 2, "flipping one graphics setting shows Custom");
        // The settings.txt writer / reader keeps the toggles across a save round trip.
        pc.graphics.distanceFade = false;
        pc.graphics.edgeSmoothing = true;
        pc.graphics.bloom = true;
        pc.graphics.depthOfField = true;
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt2-graphics-settings-checks";
        std::filesystem::create_directories(dir);
        const std::filesystem::path path = dir / "settings.txt";
        pc.Save(path.string());
        const gt2::shell::PcSettings loaded = gt2::shell::PcSettings::Load(path.string());
        Check(!loaded.graphics.distanceFade && loaded.graphics.edgeSmoothing && loaded.graphics.bloom && loaded.graphics.depthOfField &&
              !loaded.graphics.smoothTextures, "settings.txt keeps the toggles");
        std::filesystem::remove_all(dir);
        std::cout << checks << " graphics settings checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
