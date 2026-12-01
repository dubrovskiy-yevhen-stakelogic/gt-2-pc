#pragma once
// Game data from the user's own image: loads the CORE.GT4 executable image (the signed deflate container, see
// docs/formats/core_gt4.md) or the unpacked work\core\CORE.elf (scripts/gt4_core.py) and gives read access to its
// initialised segments by EE address. Used for driver tables the port must not re-derive (pitch table 0x00654738,
// pan table 0x006c8ac0, crossfade table 0x0064d3f8, ...). Accepts only US 1.01 (SHA-1 of CORE.GT4, or the code word
// at 0x00558db0 of an ELF). Contains its own raw-DEFLATE decoder (RFC 1951).
#include <cstdint>
#include <string>
#include <vector>

namespace gt4::audio {

class CoreImage {
public:
    bool Load(const std::string& path, std::string* error);
    // The same from the bytes of CORE.GT4 (e.g. read from the disc image) or of an unpacked ELF.
    bool LoadBytes(const std::vector<uint8_t>& file, std::string* error);
    bool loaded() const { return !segments_.empty(); }
    // Copies `size` bytes at EE address `address`; false if any byte is outside the initialised segments.
    bool Read(uint32_t address, void* out, size_t size) const;
    uint32_t Word(uint32_t address) const;   // 0 when unmapped

    struct Segment {
        uint32_t address = 0;
        std::vector<uint8_t> bytes;
    };
    const std::vector<Segment>& segments() const { return segments_; }

    // Finds the image: explicit path, else work\core\CORE.elf, else work\disc\CORE.GT4 under `root`.
    static std::string DefaultPath(const std::string& root);

private:
    bool LoadGt4(const std::vector<uint8_t>& file, std::string* error);
    bool LoadElf(const std::vector<uint8_t>& file, std::string* error);
    std::vector<Segment> segments_;
};

// SHA-1 (hex) of a byte buffer, for identity checks of user files.
std::string Sha1Hex(const std::vector<uint8_t>& data);

// Raw DEFLATE decoder; false on malformed input.
bool Inflate(const uint8_t* data, size_t size, std::vector<uint8_t>* out, size_t sizeHint = 0);

} // namespace gt4::audio
