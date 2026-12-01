#include "gt4audio/core_image.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace gt4::audio {

namespace {

// ---- RFC 1951 inflate (own implementation) ----
struct BitReader {
    const uint8_t* p;
    size_t n, pos = 0;
    uint32_t bitbuf = 0;
    int bitcnt = 0;
    bool error = false;
    int Bits(int need) {
        while (bitcnt < need) {
            if (pos >= n) { error = true; return 0; }
            bitbuf |= static_cast<uint32_t>(p[pos++]) << bitcnt;
            bitcnt += 8;
        }
        const int v = static_cast<int>(bitbuf & ((1u << need) - 1));
        bitbuf >>= need;
        bitcnt -= need;
        return v;
    }
};

struct Huffman {
    uint16_t count[16] = {};
    uint16_t symbol[320] = {};
    bool Build(const uint8_t* lengths, int n) {
        uint16_t offs[16];
        std::memset(count, 0, sizeof count);
        for (int i = 0; i < n; ++i) count[lengths[i]]++;
        count[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left <<= 1;
            left -= count[len];
            if (left < 0) return false;
        }
        offs[1] = 0;
        for (int len = 1; len < 15; ++len) offs[len + 1] = static_cast<uint16_t>(offs[len] + count[len]);
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[offs[lengths[i]]++] = static_cast<uint16_t>(i);
        return true;
    }
    int Decode(BitReader& br) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= br.Bits(1);
            if (br.error) return -1;
            const int c = count[len];
            if (code - c < first) return symbol[index + (code - first)];
            index += c;
            first += c;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

constexpr uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool Codes(BitReader& br, const Huffman& lit, const Huffman& dist, std::vector<uint8_t>* out) {
    for (;;) {
        int sym = lit.Decode(br);
        if (sym < 0) return false;
        if (sym < 256) { out->push_back(static_cast<uint8_t>(sym)); continue; }
        if (sym == 256) return true;
        sym -= 257;
        if (sym >= 29) return false;
        const size_t len = kLenBase[sym] + static_cast<size_t>(br.Bits(kLenExtra[sym]));
        const int ds = dist.Decode(br);
        if (ds < 0 || ds >= 30) return false;
        const size_t d = kDistBase[ds] + static_cast<size_t>(br.Bits(kDistExtra[ds]));
        if (br.error || d > out->size()) return false;
        const size_t from = out->size() - d;
        for (size_t i = 0; i < len; ++i) out->push_back((*out)[from + i]);
    }
}

std::vector<uint8_t> ReadAll(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

uint32_t U32(const std::vector<uint8_t>& d, size_t o) {
    return o + 4 <= d.size() ? static_cast<uint32_t>(d[o] | d[o + 1] << 8 | d[o + 2] << 16 | static_cast<uint32_t>(d[o + 3]) << 24) : 0;
}
uint16_t U16(const std::vector<uint8_t>& d, size_t o) { return o + 2 <= d.size() ? static_cast<uint16_t>(d[o] | d[o + 1] << 8) : 0; }

} // namespace

// SHA-1 for identity checks (CORE.GT4, LIBSD.IRX).
std::string Sha1Hex(const std::vector<uint8_t>& data) {
    uint32_t h[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    std::vector<uint8_t> m(data);
    const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<uint8_t>(bits >> (8 * i)));
    auto rol = [](uint32_t v, int s) { return v << s | v >> (32 - s); };
    for (size_t b = 0; b < m.size(); b += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = static_cast<uint32_t>(m[b + 4 * i]) << 24 | static_cast<uint32_t>(m[b + 4 * i + 1]) << 16 |
                   static_cast<uint32_t>(m[b + 4 * i + 2]) << 8 | m[b + 4 * i + 3];
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (bb & c) | (~bb & d); k = 0x5a827999; }
            else if (i < 40) { f = bb ^ c ^ d; k = 0x6ed9eba1; }
            else if (i < 60) { f = (bb & c) | (bb & d) | (c & d); k = 0x8f1bbcdc; }
            else { f = bb ^ c ^ d; k = 0xca62c1d6; }
            const uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(bb, 30); bb = a; a = t;
        }
        h[0] += a; h[1] += bb; h[2] += c; h[3] += d; h[4] += e;
    }
    char out[41];
    for (int i = 0; i < 5; ++i) std::snprintf(out + 8 * i, 9, "%08x", h[i]);
    return out;
}

namespace {
constexpr const char* kCoreSha1 = "30031137ce494323816bb707b90d3ec0d07937d2";   // CORE.GT4 US 1.01

} // namespace

bool Inflate(const uint8_t* data, size_t size, std::vector<uint8_t>* out, size_t sizeHint) {
    BitReader br{data, size};
    out->clear();
    out->reserve(sizeHint);
    for (;;) {
        const int last = br.Bits(1);
        const int type = br.Bits(2);
        if (br.error) return false;
        if (type == 0) {
            br.bitbuf = 0;
            br.bitcnt = 0;
            if (br.pos + 4 > size) return false;
            const size_t len = static_cast<size_t>(data[br.pos] | data[br.pos + 1] << 8);
            br.pos += 4;
            if (br.pos + len > size) return false;
            out->insert(out->end(), data + br.pos, data + br.pos + len);
            br.pos += len;
        } else if (type == 1 || type == 2) {
            Huffman lit, dist;
            uint8_t lengths[320];
            if (type == 1) {
                int i = 0;
                for (; i < 144; ++i) lengths[i] = 8;
                for (; i < 256; ++i) lengths[i] = 9;
                for (; i < 280; ++i) lengths[i] = 7;
                for (; i < 288; ++i) lengths[i] = 8;
                lit.Build(lengths, 288);
                for (i = 0; i < 30; ++i) lengths[i] = 5;
                dist.Build(lengths, 30);
            } else {
                const int nlen = br.Bits(5) + 257, ndist = br.Bits(5) + 1, ncode = br.Bits(4) + 4;
                static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
                std::memset(lengths, 0, sizeof lengths);
                for (int i = 0; i < ncode; ++i) lengths[kOrder[i]] = static_cast<uint8_t>(br.Bits(3));
                Huffman lencode;
                if (br.error || !lencode.Build(lengths, 19)) return false;
                int i = 0;
                while (i < nlen + ndist) {
                    int sym = lencode.Decode(br);
                    if (sym < 0) return false;
                    if (sym < 16) { lengths[i++] = static_cast<uint8_t>(sym); continue; }
                    int len = 0, rep;
                    if (sym == 16) {
                        if (i == 0) return false;
                        len = lengths[i - 1];
                        rep = 3 + br.Bits(2);
                    } else if (sym == 17) {
                        rep = 3 + br.Bits(3);
                    } else {
                        rep = 11 + br.Bits(7);
                    }
                    if (i + rep > nlen + ndist) return false;
                    while (rep--) lengths[i++] = static_cast<uint8_t>(len);
                }
                if (!lit.Build(lengths, nlen) || !dist.Build(lengths + nlen, ndist)) return false;
            }
            if (!Codes(br, lit, dist, out)) return false;
        } else {
            return false;
        }
        if (last) return true;
    }
}

bool CoreImage::LoadGt4(const std::vector<uint8_t>& file, std::string* error) {
    if (Sha1Hex(file) != kCoreSha1) {
        if (error) *error = "CORE.GT4 is not the US 1.01 image (SHA-1 mismatch)";
        return false;
    }
    if (file.size() < 6 || file[0] != 1 || file[1] != 1) {
        if (error) *error = "not a CORE.GT4 container";
        return false;
    }
    std::vector<uint8_t> img;
    if (!Inflate(file.data() + 6, file.size() - 6, &img, U32(file, 2))) {
        if (error) *error = "CORE.GT4 inflate failed";
        return false;
    }
    size_t p = 0;
    for (int i = 0; i < 2; ++i) p += 2 + U16(img, p);   // signature blocks
    const uint32_t count = U32(img, p);
    p += 8;
    for (uint32_t i = 0; i < count; ++i) {
        Segment s;
        s.address = U32(img, p);
        const uint32_t size = U32(img, p + 4);
        p += 8;
        if (p + size > img.size()) {
            if (error) *error = "CORE.GT4 segment out of range";
            return false;
        }
        s.bytes.assign(img.begin() + static_cast<std::ptrdiff_t>(p), img.begin() + static_cast<std::ptrdiff_t>(p + size));
        p += size;
        segments_.push_back(std::move(s));
    }
    return true;
}

bool CoreImage::LoadElf(const std::vector<uint8_t>& file, std::string* error) {
    const uint32_t phoff = U32(file, 0x1c);
    const uint16_t phnum = U16(file, 0x2c), phentsize = U16(file, 0x2a);
    for (uint16_t i = 0; i < phnum; ++i) {
        const size_t ph = phoff + static_cast<size_t>(i) * phentsize;
        if (U32(file, ph) != 1) continue;   // PT_LOAD
        const uint32_t off = U32(file, ph + 4), vaddr = U32(file, ph + 8), filesz = U32(file, ph + 16);
        if (static_cast<uint64_t>(off) + filesz > file.size()) {
            if (error) *error = "ELF segment out of range";
            return false;
        }
        Segment s;
        s.address = vaddr;
        s.bytes.assign(file.begin() + off, file.begin() + off + filesz);
        segments_.push_back(std::move(s));
    }
    if (Word(0x00558db0) != 0x00051840u) {   // first word of the engine pitch function in US 1.01
        segments_.clear();
        if (error) *error = "ELF is not the unpacked CORE.GT4 US 1.01";
        return false;
    }
    return true;
}

bool CoreImage::Load(const std::string& path, std::string* error) {
    segments_.clear();
    const std::vector<uint8_t> file = ReadAll(path);
    if (file.empty()) {
        if (error) *error = "cannot read " + path;
        return false;
    }
    return LoadBytes(file, error);
}

bool CoreImage::LoadBytes(const std::vector<uint8_t>& file, std::string* error) {
    segments_.clear();
    if (file.size() > 4 && std::memcmp(file.data(), "\x7f" "ELF", 4) == 0) return LoadElf(file, error);
    return LoadGt4(file, error);
}

bool CoreImage::Read(uint32_t address, void* out, size_t size) const {
    uint8_t* o = static_cast<uint8_t*>(out);
    for (size_t i = 0; i < size; ++i) {
        const uint32_t a = address + static_cast<uint32_t>(i);
        bool found = false;
        // later segments win (the .reginfo overlay duplicates bytes of the text segment)
        for (auto it = segments_.rbegin(); it != segments_.rend(); ++it) {
            if (a >= it->address && a - it->address < it->bytes.size()) {
                o[i] = it->bytes[a - it->address];
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

uint32_t CoreImage::Word(uint32_t address) const {
    uint32_t w = 0;
    return Read(address, &w, 4) ? w : 0;
}

std::string CoreImage::DefaultPath(const std::string& root) {
    namespace fs = std::filesystem;
    const fs::path r(root);
    for (const fs::path& p : {r / "work" / "core" / "CORE.elf", r / "work" / "disc" / "CORE.GT4"})
        if (fs::exists(p)) return p.string();
    return {};
}

} // namespace gt4::audio
