// Car model relocation and colour patch (CORE.GT4 US 1.01): see car_model.h.
#include "game/race/car_model.h"

#include <algorithm>
#include <cstring>
#include <map>

#include "ee/fpu.h"

namespace gt4::game::setup {

namespace {

// Guest memory with writes either applied (Direct) or kept in an overlay (dry run for the Accepts check).
struct Direct {
    const GuestRam& g;
    uint8_t U8(uint32_t a) const { return g.U8(a); }
    void SetU8(uint32_t a, uint8_t v) const { g.SetU8(a, v); }
};
struct Overlay {
    const GuestRam& g;
    mutable std::map<uint32_t, uint8_t> w;
    uint8_t U8(uint32_t a) const {
        const auto it = w.find(a & 0x01ffffffu);
        return it == w.end() ? g.U8(a) : it->second;
    }
    void SetU8(uint32_t a, uint8_t v) const { w[a & 0x01ffffffu] = v; }
};

template <class M>
struct Reloc {
    const M& m;
    mutable bool ok = true;
    mutable std::string why;
    // Paths no model file of the disc takes (dry run over all 807 car/lod files, GT4_GATE_MODEL): ported, but refused
    // because no row can cover them.
    void Uncovered(const char* w) const { if (ok) { ok = false; why = w; } }
    mutable CarModelPaths paths;

    uint32_t W(uint32_t a) const {   // lw (little endian)
        return m.U8(a) | m.U8(a + 1) << 8 | m.U8(a + 2) << 16 | static_cast<uint32_t>(m.U8(a + 3)) << 24;
    }
    void SetW(uint32_t a, uint32_t v) const {
        for (uint32_t k = 0; k < 4; ++k) m.SetU8(a + k, static_cast<uint8_t>(v >> (8 * k)));
    }
    uint32_t H(uint32_t a) const { return m.U8(a) | m.U8(a + 1) << 8; }
    void SetH(uint32_t a, uint32_t v) const { m.SetU8(a, static_cast<uint8_t>(v)); m.SetU8(a + 1, static_cast<uint8_t>(v >> 8)); }
    void AddIfNonzero(uint32_t a, uint32_t d) const { if (W(a) != 0) SetW(a, W(a) + d); }

    // 0x0057a090: 1 / 2 / 4 byte big-endian varint.
    uint32_t Varint(uint32_t* p) const {
        const uint32_t b = m.U8(*p);
        if ((b & 0x80) == 0) { *p += 1; return b; }
        if ((b & 0x40) == 0) { const uint32_t v = ((b << 8) | m.U8(*p + 1)) & 0x7fffu; *p += 2; return v; }
        const uint32_t v = (b & 0x3fu) << 24 | static_cast<uint32_t>(m.U8(*p + 1)) << 16 | static_cast<uint32_t>(m.U8(*p + 2)) << 8 | m.U8(*p + 3);
        *p += 4;
        return v;
    }

    // Handlers: 0x0057a5d0 word, 0x0057a598 halfword (sign-extended add), 0x0057a580 byte, 0x0057a578 none.
    enum Kind { kWord, kHalf, kByte, kNone, kStale };
    void Apply(Kind k, uint32_t data, uint32_t off, uint32_t v) const {
        const uint32_t a = data + off;
        if (k == kHalf) { ++paths.half; Uncovered("0x0057a598 halfword relocation (no disc model uses it)"); }
        if (k == kByte) { ++paths.byte; Uncovered("0x0057a580 byte relocation (no disc model uses it)"); }
        if (k == kWord) SetW(a, W(a) + v);
        else if (k == kHalf) SetH(a, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(H(a)))) + v);
        else if (k == kByte) m.SetU8(a, static_cast<uint8_t>(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(m.U8(a)))) + v));
    }

    // 0x0057a070 / 0x0057a128 / 0x0057a680 on the object `data`.
    void Stream(uint32_t data) {
        // 0x0057a128: p = data + LE32(data + 4); q = p + LE32(p); symbols = q when LE32(q) != 0 and q[4..7] != 0.
        const uint32_t p = data + W(data + 4);
        const uint32_t q = p + W(p);
        uint32_t syms = 0;
        if (W(q) != 0 && W(q + 4) != 0) syms = q;   // the following loop only calls the empty vf 0x0057a120
        // 0x0057a680
        const uint32_t cur = W(data + 0xc);   // 0x0057ab48
        if (cur == data) return;
        const bool first = cur == 0;
        const uint32_t symTab = syms ? syms + 10 : 0;
        uint32_t s = p + 8;
        Kind stale = kStale;
        for (;;) {
            const uint32_t type = Varint(&s);
            if (type == 0) break;
            const uint32_t sym = Varint(&s), count = Varint(&s);
            uint32_t off = Varint(&s);
            Kind k;
            uint32_t value;
            if (sym == 0) {
                k = kWord;
                value = data - cur;
            } else {
                ++paths.symbol;
                Uncovered("0x0057a680 symbol relocation (no disc model uses it)");
                const uint32_t at = data + W(symTab + sym * 4) - 5;
                value = W(at);
                if (!first) k = kNone;
                else if (type == 1) k = kByte;
                else if (type == 2) k = kHalf;
                else if (type == 3) k = kWord;
                else k = stale;
            }
            if (k == kStale) { ok = false; why = "0x0057a680: symbol relocation of type > 3 (stale handler)"; return; }
            stale = k;
            Apply(k, data, off, value);
            int32_t left = static_cast<int32_t>(count) - 1;
            while (left > 0) {
                const uint32_t b = m.U8(s);
                s += 1;
                if (b < 0x80) {
                    const int32_t n = static_cast<int32_t>(b) + 1;
                    left -= n;
                    for (int32_t i = 0; i < n; ++i) { off += Varint(&s); Apply(k, data, off, value); }
                } else {
                    const int32_t n = static_cast<int32_t>(b) - 0x7f;
                    const uint32_t d = Varint(&s);
                    left -= n;
                    for (int32_t i = 0; i < n; ++i) { off += d; Apply(k, data, off, value); }
                }
            }
        }
        SetW(data + 0xc, data);   // 0x0057ab80
    }

    // 0x00498ae0
    void Obj498ae0(uint32_t o) const {
        const uint32_t old = W(o);
        SetW(o, o);
        for (uint32_t i = 0; i < H(o + 10); ++i) SetW(o + 16 + 8 * i, o + (W(o + 16 + 8 * i) - old));
    }

    // 0x00498df8
    void Obj498df8(uint32_t e) const {
        ++paths.obj498df8;
        const uint32_t nz = H(e + 6) != 0 ? 1u : 0u;
        SetW(e + 20, 0);
        SetH(e + 18, nz);
        SetW(e + 24, 0x3f800000u);
        m.SetU8(e + 30, 1);
        SetH(e + 28, 0);
        SetH(e + 16, 0);
        if (gt4::ee::FpuLt(W(W(e + 12)), W(e + 20))) SetH(e + 28, 1);
    }

    // 0x00499418(p, delta)
    void Obj499418(uint32_t p, uint32_t d) const {
        if (W(p + 4) == 0) return;
        SetW(p + 4, W(p + 4) + d);
        for (uint32_t i = 0; i < H(p); ++i) {
            const uint32_t e = W(p + 4) + 32 * i;
            AddIfNonzero(e + 8, d);
            if (W(e + 12) != 0) {
                SetW(e + 12, W(e + 12) + d);
                for (uint32_t j = 0; j < H(e + 6); ++j) AddIfNonzero(W(e + 12) + 8 * j + 4, d);
            }
            Obj498df8(W(p + 4) + 32 * i);
            m.SetU8(W(p + 4) + 32 * i + 31, 0);
        }
    }

    // 0x00498b28
    void Obj498b28(uint32_t o) const {
        const uint32_t d = o - W(o + 4);
        if (d == 0) return;
        ++paths.obj498b28;
        SetW(o + 4, o);
        AddIfNonzero(o + 8, d);
        AddIfNonzero(o + 24, d);
        if (W(o + 28) != 0) {
            SetW(o + 28, W(o + 28) + d);
            for (uint32_t i = 0; i < H(o + 22); ++i) SetW(W(o + 28) + 12 * i, W(W(o + 28) + 12 * i) + d);
        }
        if (W(o + 32) != 0) {
            const uint32_t t = W(o + 32) + d;
            SetW(o + 32, t);
            uint32_t q = t;
            for (uint32_t n = W(t) - 1; n != 0xffffffffu; --n) { q += 4; AddIfNonzero(q, d); }
        }
        if (W(o + 36) != 0) {
            SetW(o + 36, W(o + 36) + d);
            Obj499418(W(o + 36), d);
        }
        const uint32_t a1 = W(o + 40);   // the OLD pointer: the original keeps using it below
        if (a1 != 0) {
            ++paths.oldPointer28;
            SetW(o + 40, a1 + d);
            if (W(a1 + 12) != 0) {
                SetW(a1 + 12, W(a1 + 12) + d);
                for (uint32_t i = 0; i < H(a1); ++i) AddIfNonzero(W(a1 + 12) + 4 * i, d);
            }
        }
    }

    // 0x00454410
    void Obj454410(uint32_t o) {
        Stream(o);
        if (!ok) return;
        if (W(o + 60) != 0)
            for (uint32_t i = 0; i < H(o + 24); ++i)
                if (W(W(o + 60) + 4 * i) != 0) Obj498ae0(W(W(o + 60) + 4 * i));
        if (W(o + 68) != 0)
            for (uint32_t i = 0; i < H(o + 30); ++i) {
                if (W(W(o + 68) + 4 * i) == 0) continue;
                for (uint32_t j = 0; j < H(o + 28); ++j) {
                    const uint32_t x = W(W(W(o + 68) + 4 * i) + 4 * j);
                    if (x != 0) Obj498b28(x);
                }
            }
        m.SetU8(o + 45, 0);
        if (W(o + 64) == 0) SetW(o + 64, W(W(o + 96)));
        SetW(W(o + 124), o);
    }

    // 0x00450310, course billboards and their texture/shape tables.
    void Billboard(uint32_t o) const {
        if (!o) return;
        const uint32_t delta = o - W(o + 4);
        SetW(o + 4, o);
        AddIfNonzero(o + 8, delta);
        if (W(o + 0x18)) {
            AddIfNonzero(o + 0x18, delta);
            for (uint32_t i = 0; i < H(o + 0x10); ++i) AddIfNonzero(W(o + 0x18) + i * 4, delta);
        }
        if (W(o + 0x1c)) {
            AddIfNonzero(o + 0x1c, delta);
            Obj498b28(W(o + 0x1c));
        }
        AddIfNonzero(o + 0x20, delta);
        if (W(o + 0x24)) {
            AddIfNonzero(o + 0x24, delta);
            for (uint32_t i = 0; i < H(o + 0x14); ++i) {
                AddIfNonzero(W(o + 0x24) + i * 16 + 8, delta);
                AddIfNonzero(W(o + 0x24) + i * 16 + 12, delta);
            }
        }
        if (W(o + 0x28)) {
            AddIfNonzero(o + 0x28, delta);
            for (uint32_t i = 0; i < H(o + 0x16); ++i) {
                const uint32_t at = W(o + 0x28) + i * 4;
                if (W(at)) { AddIfNonzero(at, delta); Obj498ae0(W(at)); }
            }
        }
    }

    // 0x00458238
    void Obj458238(uint32_t p) const {
        const uint32_t old = W(p + 4);
        if (p == old) return;
        const uint32_t n = H(p + 0x10) * H(p + 0x12);
        SetW(p + 4, p);
        for (uint32_t i = 0; i < n; ++i) AddIfNonzero(p + 0x20 + 4 * i, p - old);
    }

    // 0x00458f98(p, delta, 0)
    void Obj458f98(uint32_t p, uint32_t d) const {
        for (uint32_t k = 0; k < 4; ++k) AddIfNonzero(p + 8 + 4 * k, d);
        for (uint32_t off : {0x1cu, 0x24u, 0x2cu, 0x34u, 0x3cu, 0x44u, 0x4cu, 0x50u, 0x54u}) AddIfNonzero(p + off, d);
    }

    bool Mdls(uint32_t p) const { return W(p) == 0x534c444du; }   // 0x00454580

    // 0x00458400(model, 0, d)
    uint32_t Model(uint32_t b, uint32_t d) {
        const auto sec = [&](uint32_t off) {   // relocate the section pointer, return it
            if (W(b + off) != 0) SetW(b + off, W(b + off) + d);
            return W(b + off);
        };
        if (uint32_t s = sec(0x10)) Obj458f98(s, d);
        sec(0x14);
        if (uint32_t s = sec(0x18)) { Obj454410(s); if (!ok) return 0; }
        if (uint32_t s = sec(0x1c)) Obj458238(s);
        if (uint32_t s = sec(0x20)) if (Mdls(s)) { Obj454410(W(b + 0x20)); if (!ok) return 0; }
        if (uint32_t s = sec(0x24)) Obj458238(s);
        if (uint32_t s = sec(0x28)) if (Mdls(s)) { Obj454410(W(b + 0x28)); if (!ok) return 0; }
        for (uint32_t off : {0x2cu, 0x30u})
            if (uint32_t s = sec(off)) if (Mdls(s)) { Obj454410(W(b + off)); if (!ok) return 0; }
        if (uint32_t s = sec(0x34)) { Obj454410(s); if (!ok) return 0; }
        if (uint32_t s = sec(0x38)) Obj498b28(s);
        return b + W(b + 8);
    }

    // 0x004583d0
    uint32_t Run(uint32_t b) {
        const uint32_t old = W(b + 4);
        SetW(b + 4, b);
        return Model(b, b - old);
    }
};

// 0x00458290(pat, target, colour)
void Patch458290(const GuestRam& g, uint32_t pat, uint32_t target, int32_t colour) {
    if (pat != g.U32(pat + 4) || colour < 0 || colour >= static_cast<int32_t>(g.U16(pat + 0x10))) return;
    const uint32_t n = g.U16(pat + 0x12);
    uint32_t e = pat + static_cast<uint32_t>(colour) * n * 4 + 0x20;
    for (uint32_t i = 0; i < n; ++i, e += 4) {
        const uint32_t r = g.U32(e);
        if (r != 0) std::memmove(g.At(target + g.U32(r)), g.At(r + 8), g.U32(r + 4));   // 0x005a4724 memcpy
    }
}

}  // namespace

uint32_t TextureRelocate(const GuestRam& g, uint32_t texture) {
    const Direct direct{g};
    Reloc<Direct> reloc{direct};
    reloc.Obj498b28(texture);
    return texture;
}

bool CarModelRelocateAccepts(const GuestRam& g, uint32_t model, std::string* why, CarModelPaths* paths) {
    Overlay o{g, {}};
    Reloc<Overlay> r{o};
    r.Run(model);
    if (paths) *paths = r.paths;
    if (!r.ok && why) *why = r.why;
    return r.ok;
}

uint32_t CarModelRelocate(const GuestRam& g, uint32_t model) {
    Direct d{g};
    Reloc<Direct> r{d};
    return r.Run(model);
}

bool MdlsRelocateAccepts(const GuestRam& g, uint32_t obj, std::string* why) {
    Overlay o{g, {}};
    Reloc<Overlay> r{o};
    r.Obj454410(obj);
    if (!r.ok && why) *why = r.why;
    return r.ok;
}

void MdlsRelocate(const GuestRam& g, uint32_t obj) {
    Direct d{g};
    Reloc<Direct> r{d};
    r.Obj454410(obj);
}
void BillboardRelocate(const GuestRam& g, uint32_t obj) {
    Direct d{g};
    Reloc<Direct>{d}.Billboard(obj);
}

uint32_t MdlsInstanceSize(const GuestRam& g, uint32_t obj) {
    int32_t s = g.S16(obj + 0x36);
    if (s < 1) {
        uint32_t mx = 0;
        const uint32_t n24 = g.U16(obj + 0x24), n26 = g.U16(obj + 0x26);
        for (uint32_t i = 0; i < n24; ++i) mx = std::max<uint32_t>(mx, g.U16(g.U32(obj + 0x4c) + 8 * i + 6) + g.U16(g.U32(obj + 0x4c) + 8 * i + 4));
        for (uint32_t i = 0; i < n26; ++i) mx = std::max<uint32_t>(mx, g.U16(g.U32(obj + 0x50) + 8 * i + 6) + g.U16(g.U32(obj + 0x50) + 8 * i + 4));
        s = static_cast<int16_t>(static_cast<uint16_t>((g.S16(obj + 0x20) + g.S16(obj + 0x22) + static_cast<int32_t>(n24)) * 4 + 0x20 +
                                                       static_cast<int16_t>(static_cast<uint16_t>(mx)) * 4));
        g.SetU16(obj + 0x36, static_cast<uint16_t>(s));
    }
    return static_cast<uint32_t>(s);
}

void CarModelColourPatch(const GuestRam& g, uint32_t carModel, int32_t colour, uint32_t pat) {
    if (pat != 0) {   // 0x00458238(pat)
        Direct d{g};
        Reloc<Direct>{d}.Obj458238(pat);
    }
    // 0x00452fa0(carModel + 0x18, colour, pat)
    const uint32_t p1 = carModel + 0x18;
    const uint32_t base = g.U32(p1);
    if (base == 0) return;
    if (pat == 0) pat = g.U32(base + 0x1c);
    if (pat != 0 && g.U32(base + 0x18) != 0) Patch458290(g, pat, g.U32(base + 0x18), colour);
    if (g.U32(p1 + 0x88) != 0) {
        const uint32_t a = g.U32(g.U32(p1) + 0x24), t = g.U32(g.U32(p1) + 0x20);
        if (a != 0 && t != 0) Patch458290(g, a, t, colour);
    }
}

}  // namespace gt4::game::setup
