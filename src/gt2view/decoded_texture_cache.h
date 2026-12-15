#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace gt2view {
// Palette expansion for hardware filtering. RGB expands five-bit channels
// to eight bits; zero-alpha texels are black for premultiplied mip filtering. Mixed STP pages use two
// layers so hardware filtering never blends opaque and semitransparent classes.
class DecodedTextureCache {
public:
    static constexpr uint32_t kLayers = 512, kTableSize = 4096, kTexels = 256 * 256;
    // The real cache size: layers of 256x256 texels, sized from the video memory the frame left over (the full
    // kLayers is for a GPU with room to spare; the renderer decides before the first frame that uses the cache).
    uint32_t layers = kLayers;
    struct Entry { uint32_t page = 0, clutDepth = 0, slot = 0; bool dirty = true, prepared = false; };
    std::array<std::array<uint32_t, 4>, kTableSize> table{};
    std::vector<uint32_t> pixels;
    std::vector<uint32_t> uploads;
    uint32_t hits = 0, misses = 0;
    // Fold high address bits before reducing to the GPU table size. Palette
    // rows and texture depth live above bit 15 and must affect the bucket.
    static uint32_t Bucket(uint32_t page, uint32_t clutDepth) {
        uint32_t hash = (page * 73856093u) ^ (clutDepth * 19349663u);
        hash ^= hash >> 16;
        hash *= 0x7feb352du;
        return (hash ^ (hash >> 15)) & (kTableSize - 1);
    }
    // One decoded layer request: page, palette/depth, and the paint/soften variants. Renderers dedupe draws by
    // this key, so the variant bits must stay clear of the clut and depth fields (bits 0-29).
    static uint64_t MaterialKey(uint32_t page, uint32_t clutDepth, bool carPaint, bool soften) {
        return uint64_t(page) | (uint64_t(clutDepth) << 32) |
            (carPaint ? uint64_t(1) << 63 : 0) | (soften ? uint64_t(1) << 62 : 0);
    }
    // The palette key a renderer looks up (environment capture) and decodes with. Bit 30 keeps the softened
    // variant of one page separate; clut Y stops at bit 24 and the depth field at bit 29, so it is free.
    static uint32_t Soften(uint32_t clutDepth, bool softenLines) {
        return softenLines ? clutDepth | kSoftenKey : clutDepth;
    }
    void Begin() {
        uploads.clear(); hits = misses = 0; protected_.clear(); priority_.clear();
        for (auto& [key, entry] : entries_) { (void)key; entry.prepared = false; }
    }
    // Reserve every material of this submission before decoding any of them.
    // Slots used by earlier menus or courses may then be reused safely.
    void Protect(uint32_t page, uint32_t clutDepth, bool priority = false, bool softenLines = false) {
        const auto key = Key(page, Soften(clutDepth, softenLines));
        protected_.insert(key);
        if (priority) priority_.insert(key);
    }
    void Invalidate(uint32_t row, uint32_t count) {
        if (!count) return;
        if (row == 0 && count >= 512) { entries_.clear(); table = {}; uploads.clear(); return; }
        for (auto& [key, entry] : entries_) {
            (void)key;
            const uint32_t imageRow = entry.page >> 16, paletteRow = (entry.clutDepth & 0x0fffffffu) >> 16;
            if ((row < imageRow + 257 && row + count > imageRow) || (row <= paletteRow && row + count > paletteRow)) entry.dirty = true;
        }
    }
    template<class Word>
    void Prepare(uint32_t page, uint32_t clutDepth, const Word* vram, uint32_t rows, bool priority = false, bool softenLines = false) {
        if (pixels.empty()) pixels.resize(size_t(layers) * kTexels);
        clutDepth = Soften(clutDepth, softenLines);
        const uint64_t key = Key(page, clutDepth);
        protected_.insert(key);
        auto it = entries_.find(key);
        if (it == entries_.end()) {
            uint32_t slot = uint32_t(entries_.size()) * 2;
            if (entries_.size() >= layers / 2) {
                auto victim = entries_.begin();
                // Priority admission happens before ordinary draws are prepared.
                // Never invalidate a slot already referenced by this submission.
                while (victim != entries_.end() && (victim->second.prepared ||
                       (protected_.contains(victim->first) && (!priority || priority_.contains(victim->first))))) ++victim;
                if (victim == entries_.end()) { ++misses; return; }
                slot = victim->second.slot;
                // Keep a tombstone: shader lookup must still reach later keys
                // in the same probe chain. Its zero slot means cache fallback.
                for (auto& target : table)
                    if (target[3] == 1 && Key(target[0], target[1]) == victim->first) { target[2] = 0; target[3] = 2; }
                entries_.erase(victim);
            }
            it = entries_.emplace(key, Entry{page, clutDepth, slot, true}).first;
        }
        auto& entry = it->second;
        entry.prepared = true;
        uint32_t bucket = Bucket(page, clutDepth);
        uint32_t available = kTableSize;
        for (uint32_t probe = 0; probe < 16; ++probe, bucket = (bucket + 1) & (kTableSize - 1)) {
            const auto& candidate = table[bucket];
            if (candidate[3] == 1 && candidate[0] == page && candidate[1] == clutDepth) { available = bucket; break; }
            if (candidate[3] != 1 && available == kTableSize) available = bucket;
        }
        if (available != kTableSize) {
            auto& target = table[available];
            if (entry.dirty) {
                uint32_t classes = 0;
                const uint32_t px = page & 65535, py = page >> 16;
                const uint32_t cx = clutDepth & 65535, cy = (clutDepth & 0x0fffffffu) >> 16, depth = (clutDepth >> 28) & 3u;
                const auto word = [&](uint32_t x, uint32_t y) { const uint64_t at = uint64_t(y) * 1024 + x; return at < uint64_t(rows) * 1024 ? vram[at] : 0u; };
                const size_t base = size_t(entry.slot) * kTexels;
                auto* dst = pixels.data() + base;
                const auto rgba = [](uint32_t t) {
                    return t ? Expand(t & 31) | (Expand((t >> 5) & 31) << 8) |
                        (Expand((t >> 10) & 31) << 16) | 0xff000000u : 0u;
                };
                if (depth < 2) {
                    uint32_t opaque[256], semi[256], kind[256];
                    const auto decode = [&]<unsigned bits>() {
                        constexpr unsigned count = 1u << bits;
                        constexpr unsigned perWord = 16 / bits;
                        for (unsigned i = 0; i < count; ++i) {
                            const uint32_t t = word(cx + i, cy);
                            kind[i] = !t ? 0 : (t & 32768) ? 2 : 1;
                            opaque[i] = (t & 32768) ? 0 : rgba(t);
                            semi[i] = (t & 32768) ? rgba(t) : 0;
                        }
                        for (unsigned y = 0; y < 256; ++y) {
                            for (unsigned x = 0; x < 256; x += perWord) {
                                const auto packed = word(px + x / perWord, py + y);
                                for (unsigned j = 0; j < perWord; ++j) {
                                    const unsigned i = (packed >> (j * bits)) & (count - 1);
                                    classes |= kind[i];
                                    dst[y * 256 + x + j] = opaque[i];
                                    dst[kTexels + y * 256 + x + j] = semi[i];
                                }
                            }
                        }
                    };
                    if (depth == 0) decode.template operator()<4>();
                    else decode.template operator()<8>();
                } else {
                    for (unsigned y = 0; y < 256; ++y) for (unsigned x = 0; x < 256; ++x) {
                        const uint32_t t = word(px + x, py + y);
                        if (t) classes |= (t & 32768) ? 2 : 1;
                        dst[y * 256 + x] = (t & 32768) ? 0 : rgba(t);
                        dst[kTexels + y * 256 + x] = (t & 32768) ? rgba(t) : 0;
                    }
                }
                if (classes == 2) std::copy_n(dst + kTexels, kTexels, dst);
                if (softenLines) {
                    const std::vector<uint32_t> source(pixels.begin() + base, pixels.begin() + base + kTexels);
                    const auto painted = [](uint32_t p) {
                        if ((p >> 24) != 0xff) return false;
                        const int r = p & 255, g = (p >> 8) & 255, b = (p >> 16) & 255;
                        const int lo = std::min({r, g, b}), hi = std::max({r, g, b});
                        return hi - lo > 24 || lo > 0x80;
                    };
                    for (uint32_t y = 0; y < 256; ++y) for (uint32_t x = 0; x < 256; ++x) {
                        const size_t at = y * 256 + x;
                        const uint32_t center = source[at];
                        if ((center >> 24) != 0xff) continue;
                        bool nearPaint = painted(center);
                        for (int dy = -1; dy <= 1 && !nearPaint; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = int(x) + dx, ny = int(y) + dy;
                            if (nx >= 0 && nx < 256 && ny >= 0 && ny < 256 && painted(source[size_t(ny) * 256 + nx])) { nearPaint = true; break; }
                        }
                        if (!nearPaint) continue;
                        uint32_t r = 0, g = 0, b = 0, count = 0;
                        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = int(x) + dx, ny = int(y) + dy;
                            if (nx < 0 || nx >= 256 || ny < 0 || ny >= 256) continue;
                            const uint32_t p = source[size_t(ny) * 256 + nx];
                            if ((p >> 24) != 0xff) continue;
                            r += p & 255; g += (p >> 8) & 255; b += (p >> 16) & 255; ++count;
                        }
                        if (count) pixels[base + at] = (r / count) | ((g / count) << 8) | ((b / count) << 16) | 0xff000000u;
                    }
                }
                target = {page, clutDepth, (entry.slot + 1) | (classes == 2 ? 65536u : 0u) | (classes == 3 ? 131072u : 0u), 1};
                uploads.push_back(entry.slot);
                if (classes == 3) uploads.push_back(entry.slot + 1);
                entry.dirty = false;
            }
            if (target[2]) ++hits; else ++misses;
            return;
        }
        ++misses;
    }
private:
    static constexpr uint32_t kSoftenKey = 1u << 30;
    static uint32_t Expand(uint32_t v) { return (v << 3) | (v >> 2); }
    static uint64_t Key(uint32_t page, uint32_t clutDepth) { return (uint64_t(page) << 32) | clutDepth; }
    std::unordered_map<uint64_t, Entry> entries_;
    std::unordered_set<uint64_t> protected_, priority_;
};
}
