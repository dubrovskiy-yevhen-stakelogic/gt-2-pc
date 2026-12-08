// Checks for the three PC graphics toggles (distance fade, edge smoothing, bloom): the GraphicsSettings defaults and
// presets, the settings.txt Parse / Serialize keys, the SharedVrKey mirror and the PC SETTINGS rows 12..14 with the
// preset row last (kPcRowCount - 1).
#include "game/shell/shared_vr_settings.h"
#include "game/shell/title_options.h"
#include "game/shell/title_screens.h"

#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

static int checks = 0;
static void Check(bool value, const char* message) {
    checks++;
    if (!value) throw std::runtime_error(message);
}

int main() {
    try {
        using gt2::shell::GraphicsSettings;
        Check(GraphicsSettings{}.distanceFade && GraphicsSettings{}.edgeSmoothing && GraphicsSettings{}.bloom,
              "the three effects default on");
        const GraphicsSettings vanilla = GraphicsSettings::Vanilla();
        Check(!vanilla.distanceFade && !vanilla.edgeSmoothing && !vanilla.bloom, "vanilla has no effects");
        const GraphicsSettings low = GraphicsSettings::LowSpec();
        Check(!low.distanceFade && !low.edgeSmoothing && !low.bloom, "low spec has no effects");
        Check(GraphicsSettings::Modern().distanceFade && GraphicsSettings::Modern().edgeSmoothing &&
              GraphicsSettings::Modern().bloom, "modern keeps the effects");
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
        // PC SETTINGS rows 12..14 and the preset row at kPcRowCount - 1
        gt2::shell::PcSettings pc;
        pc.graphics = GraphicsSettings::Modern(); // all three effects on
        const gt2::shell::PcRow fade = gt2::shell::PcRowOf(pc, 12);
        Check(fade.values == std::vector<std::string>({"Off", "On"}) && fade.index == 1, "distance fade row on by default");
        Check(std::string(fade.label) == "Distance Fade", "distance fade row label");
        const gt2::shell::PcRow edge = gt2::shell::PcRowOf(pc, 13);
        const gt2::shell::PcRow bloom = gt2::shell::PcRowOf(pc, 14);
        Check(edge.values == std::vector<std::string>({"Off", "On"}) &&
              bloom.values == std::vector<std::string>({"Off", "On"}), "effect rows exist");
        Check(edge.index == 1 && bloom.index == 1, "effect rows on by default");
        Check(std::string(edge.label) == "Edge Smoothing" && std::string(bloom.label) == "Bloom", "effect row labels");
        Check(std::string(gt2::shell::PcRowOf(pc, gt2::shell::kPcRowCount - 1).label) == "Preset", "the preset row is last");
        gt2::shell::StepPcRow(pc, 12, -1); // index 1 (On) -> 0 (Off); +1 would clamp at the max
        Check(!pc.graphics.distanceFade, "row steps the field");
        Check(gt2::shell::PcRowOf(pc, gt2::shell::kPcRowCount - 1).index == 2, "flipping one effect shows Custom");
        // The settings.txt writer / reader keeps the toggles across a save round trip.
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "gt2-graphics-settings-checks";
        std::filesystem::create_directories(dir);
        const std::filesystem::path path = dir / "settings.txt";
        pc.Save(path.string());
        const gt2::shell::PcSettings loaded = gt2::shell::PcSettings::Load(path.string());
        Check(!loaded.graphics.distanceFade && loaded.graphics.edgeSmoothing && loaded.graphics.bloom,
              "settings.txt keeps the toggles");
        std::filesystem::remove_all(dir);
        std::cout << checks << " graphics settings checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cout << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
