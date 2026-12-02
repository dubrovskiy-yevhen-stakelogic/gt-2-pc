#include "gt2vfs/disc_image.h"
#include "gt2vfs/gtfs.h"
#include "gt2formats/dataset.h"
#include "gt2formats/exe_profile.h"
#include "gt2formats/overlay_data.h"
#include "gt2formats/save_ids.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

// Existence only: RecompLauncher lists it as `prepare.done`. A run that is cut short never reaches this file.
constexpr const char* kDoneName = ".recomplauncher-prepared";
// The launcher ends the whole process tree on Cancel, so a leftover run is removed when the next one starts.
constexpr const char* kTempName = ".recomplauncher-prepare-tmp";

struct DiscInfo {
    std::string mode;
    std::string suffix;
    std::string folder;
    std::string label;
    std::string save;
    std::string replay;
    std::string mod;
    std::string profile;
    bool combined = false;
    std::string exeSha1;
    size_t assets = 0;
};

std::string SafePath(const fs::path& root, const std::string& name) {
    const fs::path relative(name);
    if (relative.empty() || relative.is_absolute() || relative.has_root_name() || name.find(':') != std::string::npos || name.find('\\') != std::string::npos)
        throw std::runtime_error("unsafe asset path");
    for (const auto& part : relative) if (part == ".." || part == ".") throw std::runtime_error("unsafe asset traversal");
    return (root / relative).string();
}

std::string JsonString(const std::string& text) {
    std::string out;
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) out += ' '; else out += c;
        }
    }
    return out;
}

std::string Lower(std::string text) {
    for (char& c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string Trim(std::string text) {
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

// RecompLauncher passes a .cue sheet when the input's label names it. Its single FILE line names the BIN.
std::string ResolveGameInput(const std::string& path) {
    const fs::path given(path);
    if (Lower(given.extension().string()) != ".cue") return path;
    std::ifstream in(given);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::string line, track;
    int tracks = 0;
    while (std::getline(in, line)) {
        const std::string trimmed = Trim(line);
        if (Lower(trimmed).rfind("file ", 0) != 0) continue;
        ++tracks;
        const auto first = trimmed.find('"');
        const auto last = trimmed.rfind('"');
        if (first == std::string::npos || last <= first) throw std::runtime_error("the .cue has no quoted BIN file name");
        track = trimmed.substr(first + 1, last - first - 1);
    }
    if (tracks != 1 || track.empty()) throw std::runtime_error("use a single data-track BIN/CUE dump");
    return (given.parent_path() / track).string();
}

DiscInfo InspectDisc(const std::string& source) {
    gt2::DiscImage disc(source);
    const gt2::GuestImage exe = gt2::LoadExeImage(disc);
    const auto& profile = gt2::ProfileOf(exe); // rejects unsupported executables by SHA-1
    const auto saveIds = gt2::ReadSaveFileIds(exe);
    gt2::GtfsVolume volume(disc, gt2::GtfsVolume::Source::DiscOnly);
    const gt2::DiscDataset dataset = gt2::IdentifyDataset(volume);
    const bool combined = gt2::IsCombinedDisc(disc);
    DiscInfo info;
    info.mode = profile.arcade ? "arcade" : "simulation";
    info.suffix = dataset.suffix;
    info.folder = gt2::InstallFolder(combined ? "combined" : info.mode, dataset.suffix);
    info.label = dataset.label.empty() ? fs::path(source).stem().string() : dataset.label;
    info.save = saveIds.game;
    info.replay = saveIds.replay;
    info.mod = exe.modName ? exe.modName : "";
    info.profile = profile.name;
    info.combined = combined;
    info.exeSha1 = exe.fileSha1;
    info.assets = volume.Files().size();
    return info;
}

// `progress <0..1> <text>` lines are what RecompLauncher shows under the setup step.
void Progress(int percent, const std::string& text) {
    std::cout << "progress ";
    if (percent >= 100) std::cout << '1';
    else std::cout << '0' << '.' << (percent < 10 ? "0" : "") << percent;
    std::cout << ' ' << text << '\n';
    std::cout.flush();
}

void ExtractDisc(const std::string& source, const fs::path& target, const DiscInfo& info, bool progress) {
    gt2::DiscImage disc(source);
    gt2::GtfsVolume volume(disc, gt2::GtfsVolume::Source::DiscOnly);
    // Preflight every archive name before creating any files.
    for (const auto& e : volume.Files()) (void)SafePath(target / "assets", e.path);
    fs::create_directories(target / "assets");
    if (progress) Progress(5, "Copying your disc");
    fs::copy_file(source, target / "disc.raw2352"); // preserves XA sectors and movie data exactly
    if (progress) Progress(10, "Extracting game files");
    const size_t total = volume.Files().size();
    const size_t step = std::max<size_t>(1, total / 50);
    size_t count = 0;
    for (const auto& e : volume.Files()) {
        const auto path = SafePath(target / "assets", e.path);
        fs::create_directories(fs::path(path).parent_path());
        std::vector<uint8_t> bytes;
        try { bytes = volume.Read(e); }
        catch (const std::exception& ex) { throw std::runtime_error(e.path + ": " + ex.what()); }
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())); out.flush();
        if (!out) throw std::runtime_error("cannot extract " + e.path);
        ++count;
        if (progress && (count % step == 0 || count == total))
            Progress(10 + int(85 * count / std::max<size_t>(1, total)),
                     "Extracting game files (" + std::to_string(count) + "/" + std::to_string(total) + ")");
    }
    // The launcher lists installs by this manifest; installs without one stay the canonical mode folders.
    std::ofstream manifest(target / "disc.json", std::ios::binary);
    manifest << "{\"mode\":\"" << info.mode << "\",\"combined\":" << (info.combined ? "true" : "false")
             << ",\"suffix\":\"" << JsonString(info.suffix) << "\",\"folder\":\"" << JsonString(info.folder) << "\""
             << ",\"save\":\"" << JsonString(info.save) << "\",\"replay\":\"" << JsonString(info.replay) << "\""
             << ",\"label\":\"" << JsonString(info.label) << "\"}\n";
    manifest.flush();
    if (!manifest) throw std::runtime_error("cannot write disc.json");
}

bool PreparedAt(const fs::path& folder) {
    std::error_code error;
    if (!fs::is_regular_file(folder / "disc.raw2352", error) || !fs::is_regular_file(folder / "disc.json", error)) return false;
    try {
        const auto source = (folder / "disc.raw2352").string();
        (void)InspectDisc(source);
        gt2::DiscImage disc(source);
        gt2::GtfsVolume volume(disc, gt2::GtfsVolume::Source::DiscOnly);
        for (const auto& entry : volume.Files()) {
            const fs::path asset(SafePath(folder / "assets", entry.path));
            if (!fs::is_regular_file(asset) || (entry.size != 0 && fs::file_size(asset) == 0)) return false;
        }
        return !volume.Files().empty();
    } catch (const std::exception&) {
        return false;
    }
}

bool HasPreparedDisc(const fs::path& data) {
    std::error_code error;
    for (fs::directory_iterator entry(data, error), end; !error && entry != end; entry.increment(error)) {
        if (entry->is_directory(error) && PreparedAt(entry->path())) return true;
        error.clear();
    }
    return false;
}

void WriteDone(const fs::path& done) {
    std::ofstream out(done, std::ios::binary | std::ios::trunc);
    out << "format=1\n";
    out.flush();
    if (!out) throw std::runtime_error("cannot write " + done.string());
}

// RecompLauncher's setup step: build into the game's data folder, with no window and no prompts.
int Prepare(const std::string& gameArg, std::string dataRootArg) {
    if (dataRootArg.empty()) {
        if (const char* env = std::getenv("RECOMPLAUNCHER_DATA"); env && *env) dataRootArg = env;
    }
    if (dataRootArg.empty()) throw std::runtime_error("prepare needs --data-root or RECOMPLAUNCHER_DATA");
    const fs::path data = fs::absolute(dataRootArg);
    std::error_code error;
    fs::create_directories(data, error);
    if (error) throw std::runtime_error("cannot make " + data.string() + ": " + error.message());
    const fs::path done = data / kDoneName;
    const fs::path temp = data / kTempName;
    fs::remove_all(temp, error);
    if (error) throw std::runtime_error("cannot clean " + temp.string() + ": " + error.message());
    fs::remove(done, error);
    if (error) throw std::runtime_error("cannot reset " + done.string() + ": " + error.message());

    if (gameArg.empty()) {
        // A new release runs the step again without the copy (`keeps_copy`): the extracted folders are
        // version-independent, so what is there is already built.
        if (HasPreparedDisc(data)) {
            WriteDone(done);
            Progress(100, "Already built");
            return 0;
        }
        std::cout << "wrong-input game No prepared GT2 disc was found. Choose your disc again.\n";
        return 1;
    }

    std::string source;
    DiscInfo info;
    try {
        source = ResolveGameInput(gameArg);
        info = InspectDisc(source);
    } catch (const std::exception& e) {
        std::cout << "wrong-input game " << e.what() << '\n';
        return 1;
    }
    Progress(2, "Checked " + info.label);
    const fs::path target = data / info.folder;
    if (PreparedAt(target)) {
        WriteDone(done);
        Progress(100, "Already built");
        return 0;
    }
    if (fs::exists(target))
        throw std::runtime_error(target.string() + " exists but is not a GT2 disc folder; move it away and run Set Up again");
    try {
        ExtractDisc(source, temp, info, true);
        fs::rename(temp, target);
    } catch (...) {
        fs::remove_all(temp, error);
        throw;
    }
    fs::create_directories(data / "saves" / info.mode, error);
    WriteDone(done);
    Progress(100, "Ready");
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2) {
            std::cerr << "usage: gt2install inspect <disc> | extract <disc> <new-directory> | prepare --game=<disc> --data-root=<folder>\n";
            return 2;
        }
        const std::string command = argv[1];
        if (command == "prepare") {
            std::string game, dataRoot;
            for (int i = 2; i < argc; ++i) {
                const std::string arg = argv[i];
                if (arg.rfind("--game=", 0) == 0) game = arg.substr(7);
                else if (arg.rfind("--data-root=", 0) == 0) dataRoot = arg.substr(12);
                else throw std::runtime_error("unknown prepare option: " + arg);
            }
            return Prepare(game, dataRoot);
        }
        if (argc < 3 || (command != "inspect" && command != "extract")) {
            std::cerr << "usage: gt2install inspect <disc> | extract <disc> <new-directory> | prepare --game=<disc> --data-root=<folder>\n";
            return 2;
        }
        if (command == "extract" && argc != 4) throw std::runtime_error("extract requires a new destination directory");
        const std::string source = argv[2];
        const DiscInfo info = InspectDisc(source);
        if (command == "inspect") {
            std::cout << "{\"mode\":\"" << info.mode << "\",\"combined\":" << (info.combined ? "true" : "false")
                      << ",\"exeSha1\":\"" << info.exeSha1 << "\",\"profile\":\"" << JsonString(info.profile) << "\",\"assets\":" << info.assets
                      << ",\"save\":\"" << info.save << "\",\"replay\":\"" << info.replay << "\""
                      << ",\"mod\":\"" << JsonString(info.mod) << "\""
                      << ",\"suffix\":\"" << JsonString(info.suffix) << "\",\"folder\":\"" << info.folder << "\""
                      << ",\"label\":\"" << JsonString(info.label) << "\"}\n";
            return 0;
        }
        const fs::path target = fs::absolute(argv[3]);
        if (fs::exists(target)) throw std::runtime_error("destination already exists; refusing to overwrite");
        ExtractDisc(source, target, info, false);
        std::cout << "Extracted " << info.assets << " assets for " << info.mode << "; original media retained for XA/audio/video.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "gt2install: " << e.what() << '\n';
        return 1;
    }
}
