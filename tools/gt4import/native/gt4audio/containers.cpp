#include "gt4audio/containers.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace gt4::audio {

namespace {

uint32_t U32(const std::vector<uint8_t>& d, size_t o) {
    if (o + 4 > d.size()) return 0;
    return static_cast<uint32_t>(d[o]) | static_cast<uint32_t>(d[o + 1]) << 8 | static_cast<uint32_t>(d[o + 2]) << 16 |
           static_cast<uint32_t>(d[o + 3]) << 24;
}
uint16_t U16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 2 > d.size()) return 0;
    return static_cast<uint16_t>(d[o] | d[o + 1] << 8);
}
float F32(const std::vector<uint8_t>& d, size_t o) {
    const uint32_t w = U32(d, o);
    float f;
    std::memcpy(&f, &w, 4);
    return f;
}
std::string CStr(const std::vector<uint8_t>& d, size_t o) {
    std::string s;
    while (o < d.size() && d[o] != 0 && s.size() < 256) s.push_back(static_cast<char>(d[o++]));
    return s;
}
bool Fail(std::string* error, const std::string& msg) {
    if (error) *error = msg;
    return false;
}
std::string Hex(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%x", v);
    return buf;
}
bool Magic(const std::vector<uint8_t>& d, const char* m) { return d.size() >= 4 && std::memcmp(d.data(), m, 4) == 0; }

bool ParseEngn(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    const uint32_t dataOff = U32(d, 8), dataSize = U32(d, 0x10), count = U32(d, 0x18), table = U32(d, 0x1c);
    if (U32(d, 0x14) != dataOff) return Fail(error, "ENGN data offset mismatch");
    if (static_cast<uint64_t>(dataOff) + dataSize != d.size()) return Fail(error, "ENGN size mismatch");
    if (static_cast<uint64_t>(table) + 16ull * count > dataOff) return Fail(error, "ENGN table overlaps data");
    for (uint32_t i = 0; i < count; ++i) {
        const size_t e = table + 16 * i;
        EngnEntry en;
        en.baseRpm = static_cast<int16_t>(U16(d, e));
        en.rpmLow = static_cast<int16_t>(U16(d, e + 2));
        en.rpmHigh = static_cast<int16_t>(U16(d, e + 4));
        en.volume = static_cast<int16_t>(U16(d, e + 6));
        en.pitch = U32(d, e + 8);
        en.offset = U32(d, e + 12);
        c->engine.push_back(en);
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t start = dataOff + c->engine[i].offset;
        const uint32_t limit = dataOff + (i + 1 < count ? c->engine[i + 1].offset : dataSize);
        if (c->engine[i].offset % 16 || start > limit) return Fail(error, "ENGN entry " + std::to_string(i) + " bad offset");
        const size_t end = start + AdpcmSampleEnd(d.data() + start, limit - start);
        if (end != limit) return Fail(error, "ENGN entry " + std::to_string(i) + " end flag before next sample");
        SampleRef s;
        char name[16];
        std::snprintf(name, sizeof name, "%02u", i);
        s.name = name;
        s.offset = start;
        s.size = limit - start;
        s.rate = PitchToRate(c->engine[i].pitch);
        s.loop = AdpcmLoopInfo(d.data() + start, s.size);
        c->samples.push_back(s);
    }
    return true;
}

bool ParseStream(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    const uint32_t hsize = U32(d, 4), codec = U32(d, 8);
    StreamRef st;
    st.rate = U32(d, 0xc);
    st.channels = U32(d, 0x10);
    st.interleave = U32(d, 0x14);
    st.loopStart = static_cast<int32_t>(U32(d, 0x18));
    st.loopEnd = static_cast<int32_t>(U32(d, 0x1c));
    if (hsize != 0x18) return Fail(error, "SShd header size " + Hex(hsize));
    if (d.size() < 0x28 || std::memcmp(d.data() + 0x20, "SSbd", 4) != 0) return Fail(error, "no SSbd");
    st.size = U32(d, 0x24);
    st.offset = 0x28;
    if (static_cast<uint64_t>(st.offset) + st.size != d.size()) return Fail(error, "SSbd size mismatch");
    if (codec != 0x10) return Fail(error, "SShd codec " + Hex(codec));
    if (st.channels == 0 || st.interleave == 0 || st.interleave % 16 || st.size % (st.interleave * st.channels))
        return Fail(error, "SSbd not whole interleave rows");
    c->streams.push_back(st);
    return true;
}

// --- sequences ---

bool Vlq(const std::vector<uint8_t>& d, size_t* pos, size_t end, uint32_t* value, std::string* error) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
        if (*pos >= end) return Fail(error, "VLQ past end");
        const uint8_t b = d[(*pos)++];
        v = v << 7 | (b & 0x7f);
        if (!(b & 0x80)) {
            *value = v;
            return true;
        }
    }
    return Fail(error, "VLQ longer than 4 bytes");
}

// Sssq song: 'Sssq', u32 tpqn, then (VLQ delta, event)* up to FF 2F. Data bytes per status: 8n 1, 9n 2, Bn 2,
// Cn 1, En 1 (dispatch 0x006c89f8); FF type len data.
bool ParseSssq(const std::vector<uint8_t>& d, size_t start, size_t end, Sequence* seq, std::string* error) {
    if (start + 8 > end || std::memcmp(d.data() + start, "Sssq", 4) != 0) return Fail(error, "no Sssq at " + Hex(static_cast<uint32_t>(start)));
    seq->tpqn = U32(d, start + 4);
    size_t pos = start + 8;
    uint8_t status = 0;
    uint32_t time = 0;
    for (;;) {
        uint32_t delta;
        if (!Vlq(d, &pos, end, &delta, error)) return false;
        time += delta;
        if (pos >= end) return Fail(error, "Sssq without end event");
        if (d[pos] & 0x80) status = d[pos++];
        if (!(status & 0x80)) return Fail(error, "Sssq data byte without running status");
        SeqEvent ev;
        ev.time = time;
        ev.status = status;
        if (status == 0xff) {
            if (pos + 2 > end) return Fail(error, "Sssq meta past end");
            ev.nargs = 1;
            ev.args[0] = d[pos];
            const uint8_t len = d[pos + 1];
            if (pos + 2 + len > end) return Fail(error, "Sssq meta past end");
            ev.meta.assign(d.begin() + static_cast<std::ptrdiff_t>(pos + 2), d.begin() + static_cast<std::ptrdiff_t>(pos + 2 + len));
            pos += 2 + len;
            const bool last = ev.args[0] == 0x2f;
            seq->events.push_back(std::move(ev));
            if (last) break;
            continue;
        }
        int n;
        switch (status & 0xf0) {
        case 0x80: case 0xc0: case 0xe0: n = 1; break;
        case 0x90: case 0xb0: n = 2; break;
        default: return Fail(error, "Sssq unsupported status " + Hex(status));
        }
        if (pos + static_cast<size_t>(n) > end) return Fail(error, "Sssq event past end");
        for (int k = 0; k < n; ++k) {
            if (d[pos] & 0x80) return Fail(error, "Sssq bad data byte");
            ev.args[ev.nargs++] = d[pos++];
        }
        seq->events.push_back(std::move(ev));
    }
    if (end - pos >= 16) return Fail(error, "Sssq trailing data after end event");
    return true;
}

// 'Ssqt', u32 last index, u32 song offsets from the file start (FUN_0055bb08).
bool ParseSsqt(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    const uint32_t last = U32(d, 4);
    if (8 + 4ull * (last + 1) > d.size()) return Fail(error, "Ssqt offset table out of range");
    std::vector<uint32_t> offs;
    for (uint32_t i = 0; i <= last; ++i) offs.push_back(U32(d, 8 + 4 * i));
    if (offs[0] != 8 + 4 * (last + 1)) return Fail(error, "Ssqt first song not after the table");
    for (size_t i = 0; i < offs.size(); ++i) {
        const size_t end = i + 1 < offs.size() ? offs[i + 1] : d.size();
        if (offs[i] > end) return Fail(error, "Ssqt song offsets not ascending");
        Sequence seq;
        seq.index = static_cast<uint32_t>(i);
        seq.offset = offs[i];
        if (!ParseSssq(d, offs[i], end, &seq, error)) return false;
        c->sequences.push_back(std::move(seq));
    }
    return true;
}

// SE sequence (INST ptr3): the tick loop (0x0055ac18) takes a byte >= 0x80 as new status (running status
// otherwise, initially 0), the handler (dispatch 0x006c8978) reads its data, then a VLQ delta follows.
bool ParseSeSequence(const std::vector<uint8_t>& d, size_t pos, size_t end, Sequence* seq, std::string* error) {
    uint8_t status = 0;
    uint32_t time = 0;
    for (;;) {
        if (pos >= end) return Fail(error, "SE sequence past end");
        if (d[pos] & 0x80) status = d[pos++];
        SeqEvent ev;
        ev.time = time;
        ev.status = status;
        if (status == 0xff) {
            if (pos >= end || d[pos] != 0x2f) return Fail(error, "SE sequence unsupported meta");
            ev.nargs = 1;
            ev.args[0] = 0x2f;
            seq->events.push_back(std::move(ev));
            return true;
        }
        size_t n = 0;
        if ((status & 0xf0) == 0xa0) n = 3;
        else if ((status & 0xf0) == 0xb0) n = (pos < end && d[pos] >= 3 && d[pos] != 0x60) ? 5 : 4;
        if (pos + n > end) return Fail(error, "SE event past end");
        for (size_t k = 0; k < n; ++k) ev.args[ev.nargs++] = d[pos++];
        seq->events.push_back(std::move(ev));
        uint32_t delta;
        if (!Vlq(d, &pos, end, &delta, error)) return false;
        time += delta;
    }
}

// --- INST bank tables (bank header = file + 0x20; FUN_00559b60) ---

constexpr size_t kInstBase = 0x20;

// u16 max index, u16 offsets[max + 1] relative to the table (& 0xfffe; 0xffff = none).
bool IndexTable(const std::vector<uint8_t>& d, size_t t, std::vector<int64_t>* out, std::string* error) {
    const uint32_t n = U16(d, t);
    if (t + 4 + 2ull * n > d.size()) return Fail(error, "index table out of range");
    out->clear();
    for (uint32_t i = 0; i <= n; ++i) {
        const uint16_t o = U16(d, t + 2 + 2 * i);
        out->push_back(o == 0xffff ? -1 : static_cast<int64_t>(t + (o & 0xfffe)));
    }
    return true;
}

bool ParseInstTables(const std::vector<uint8_t>& d, uint32_t dataOff, Container* c, std::string* error) {
    int32_t ptr[6];
    for (int i = 0; i < 6; ++i) ptr[i] = static_cast<int32_t>(U32(d, kInstBase + 0x10 + 4 * i));
    c->addrShift = U32(d, kInstBase + 0x7c) == 0 ? 4 : 3;
    std::vector<int64_t> table;
    for (int which = 0; which < 2; ++which) {
        const int32_t p = ptr[which ? 5 : 0];
        if (p < 0) continue;
        if (!IndexTable(d, kInstBase + static_cast<uint32_t>(p), &table, error)) return false;
        for (size_t i = 0; i < table.size(); ++i) {
            if (table[i] < 0) continue;
            const size_t pp = static_cast<size_t>(table[i]);
            InstProgram prog;
            prog.se = which == 1;
            prog.index = static_cast<uint32_t>(i);
            prog.mode = d[pp];
            prog.volume = d[pp + 1];
            prog.p2 = d[pp + 2];
            prog.p3 = d[pp + 3];
            prog.altBend = d[pp + 4];
            prog.altLfo = d[pp + 5];
            prog.loKey = d[pp + 6];
            prog.hiKey = d[pp + 7];
            const int n = prog.mode == 0xff ? prog.hiKey - prog.loKey + 1 : (prog.mode & 0x7f) + 1;
            if (n <= 0 || pp + 8 + 16ull * static_cast<size_t>(n) > d.size()) return Fail(error, "INST program out of range");
            for (int k = 0; k < n; ++k) {
                const size_t s = pp + 8 + 16 * static_cast<size_t>(k);
                InstSplit sp;
                sp.loKey = d[s];
                sp.hiKey = d[s + 1];
                sp.rootKey = d[s + 2];
                sp.fine = static_cast<int8_t>(d[s + 3]);
                sp.flags = d[s + 4];
                sp.addr24 = static_cast<uint32_t>(d[s + 5]) << 16 | U16(d, s + 6);
                sp.offset = sp.addr24 << c->addrShift;
                sp.adsr1 = U16(d, s + 8);
                sp.adsr2 = U16(d, s + 10);
                sp.volume = d[s + 12];
                sp.pan = d[s + 13];
                sp.bendRange = d[s + 14];
                sp.lfo = d[s + 15];
                if (sp.addr24 != 0xffffff) {   // dummy split: note-on rejects addresses > 0x1fffff (FUN_00611cf0)
                    for (size_t si = 0; si < c->samples.size(); ++si)
                        if (c->samples[si].offset - dataOff == sp.offset) sp.sample = static_cast<int>(si);
                    if (sp.sample < 0) return Fail(error, "INST split address " + Hex(sp.offset) + " is not a sample start");
                }
                prog.splits.push_back(sp);
            }
            c->programs.push_back(std::move(prog));
        }
    }
    if (ptr[3] >= 0) {
        const size_t top = kInstBase + static_cast<uint32_t>(ptr[3]);
        std::vector<int64_t> subs;
        if (!IndexTable(d, top, &table, error)) return false;
        for (size_t i = 0; i < table.size(); ++i) {
            if (table[i] < 0) continue;
            const size_t sub = static_cast<size_t>(table[i]);
            const uint32_t n = U16(d, sub);
            for (uint32_t k = 0; k <= n; ++k) {
                const uint16_t o = U16(d, sub + 2 + 2 * k);
                if (o == 0xffff) continue;
                Sequence seq;
                seq.tpqn = 240;
                seq.group = static_cast<uint32_t>(i);
                seq.index = k;
                seq.oddOffset = (o & 1) != 0;   // FUN_00559a18 masks with 0xfffe (second level relative to top)
                seq.offset = static_cast<uint32_t>(top + (o & 0xfffe));
                if (!ParseSeSequence(d, top + (o & 0xfffe), dataOff, &seq, error)) return false;
                c->sequences.push_back(std::move(seq));
            }
        }
    }
    return true;
}

// --- PSS (MPEG-2 PS movie): private stream 1 packets, payload = BE u32 0xFFA0nnnn/0xFFA1nnnn + SShd stream bytes ---
bool ParsePss(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    c->kind = "PSS";
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> tracks;
    size_t pos = 0;
    while (pos + 4 <= d.size()) {
        if (d[pos] != 0 || d[pos + 1] != 0 || d[pos + 2] != 1) return Fail(error, "PSS: no start code at " + Hex(static_cast<uint32_t>(pos)));
        const uint8_t sid = d[pos + 3];
        if (sid == 0xba) {
            if (pos + 14 > d.size() || (d[pos + 4] >> 6) != 1) return Fail(error, "PSS: not an MPEG-2 pack header");
            pos += 14 + (d[pos + 13] & 7);
            continue;
        }
        if (sid == 0xb9) break;
        if (pos + 6 > d.size()) return Fail(error, "PSS: truncated packet");
        const size_t n = static_cast<size_t>(d[pos + 4]) << 8 | d[pos + 5];
        if (pos + 6 + n > d.size()) return Fail(error, "PSS: packet past end");
        if (sid == 0xbd && n >= 3) {
            const size_t pay = pos + 6 + 3 + d[pos + 8];
            if (pay + 4 <= pos + 6 + n) {
                const uint32_t tag = static_cast<uint32_t>(d[pay]) << 24 | static_cast<uint32_t>(d[pay + 1]) << 16 |
                                     static_cast<uint32_t>(d[pay + 2]) << 8 | d[pay + 3];
                if ((tag >> 17) == (0xffa0u >> 1)) {
                    auto it = std::find_if(tracks.begin(), tracks.end(), [&](const auto& t) { return t.first == tag; });
                    if (it == tracks.end()) it = tracks.insert(tracks.end(), {tag, {}});
                    it->second.insert(it->second.end(), d.begin() + static_cast<std::ptrdiff_t>(pay + 4),
                                      d.begin() + static_cast<std::ptrdiff_t>(pos + 6 + n));
                }
            }
        }
        pos += 6 + n;
    }
    std::sort(tracks.begin(), tracks.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& [tag, bytes] : tracks) {
        Container sub;
        if (bytes.size() < 0x10 || std::memcmp(bytes.data(), "SShd", 4) != 0 || !ParseStream(bytes, &sub, error))
            return Fail(error, "PSS track " + Hex(tag) + ": " + (error ? *error : std::string("no SShd")));
        StreamRef st = sub.streams[0];
        char name[24];
        std::snprintf(name, sizeof name, "track%08x", tag);
        st.name = name;
        st.track = static_cast<int>(c->tracks.size());
        c->tracks.push_back(std::move(bytes));
        c->streams.push_back(st);
    }
    return true;
}

bool ParseInst(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    const uint32_t dataOff = U32(d, 8), dataSize = U32(d, 0x10);
    if (U32(d, 0x14) != dataOff || U32(d, 0x24) != dataSize) return Fail(error, "INST header mismatch");
    if (static_cast<uint64_t>(dataOff) + dataSize != d.size()) return Fail(error, "INST size mismatch");
    if (d.size() < 0x30 || std::memcmp(d.data() + 0x2c, "SShd", 4) != 0) return Fail(error, "INST without SShd chunk");
    uint32_t pos = dataOff;
    const uint32_t end = dataOff + dataSize;
    for (uint32_t i = 0; pos < end; ++i) {
        const uint32_t e = pos + static_cast<uint32_t>(AdpcmSampleEnd(d.data() + pos, end - pos));
        if (e == end && !(d[end - 16 + 1] & kFlagLoopEnd)) {
            for (uint32_t k = pos; k < end; ++k)
                if (d[k]) return Fail(error, "INST trailing data without end flag at " + Hex(pos - dataOff));
            break;
        }
        SampleRef s;
        char name[8];
        std::snprintf(name, sizeof name, "%03u", i);
        s.name = name;
        s.offset = pos;
        s.size = e - pos;
        s.rate = 44100;
        s.loop = AdpcmLoopInfo(d.data() + pos, s.size);
        c->samples.push_back(s);
        pos = e;
    }
    return ParseInstTables(d, dataOff, c, error);
}

bool ParsePtrTable(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    const uint32_t n = U32(d, 0xc), total = U32(d, 0x10);
    c->version = U32(d, 4);
    const uint32_t ptrs = c->version >= 2 ? 5 : 4, recSize = c->version >= 2 ? 0x18 : 0x14;
    if (U32(d, 0x14) != 0x14 + 8 * n) return Fail(error, c->kind + " records do not follow the group table");
    uint32_t sum = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t p = U32(d, 0x14 + 8 * i), cnt = U32(d, 0x18 + 8 * i);
        if (static_cast<uint64_t>(p) + static_cast<uint64_t>(cnt) * recSize > d.size()) return Fail(error, c->kind + " group out of range");
        std::vector<TableRecord> recs;
        for (uint32_t k = 0; k < cnt; ++k) {
            const uint32_t r = p + k * recSize;
            TableRecord rec;
            for (uint32_t j = 0; j < ptrs; ++j) {
                const uint32_t sp = U32(d, r + 4 * j);
                if (sp >= d.size()) return Fail(error, c->kind + " string out of range");
                rec.strings.push_back(sp ? CStr(d, sp) : std::string());
            }
            rec.value = U32(d, r + 4 * ptrs);
            recs.push_back(rec);
        }
        sum += cnt;
        c->groups.push_back(recs);
    }
    if (sum != total) return Fail(error, c->kind + " record total mismatch");
    return true;
}

bool ParseGtse(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    c->version = U32(d, 4);
    const uint32_t n = U32(d, 0xc);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t p = U32(d, 0x10 + 8 * i);
        if (p >= d.size()) return Fail(error, "GTSE name out of range");
        c->named.emplace_back(CStr(d, p), U32(d, 0x14 + 8 * i));
    }
    return true;
}

bool ParseSdvl(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    c->version = U32(d, 4);
    const uint32_t n = U32(d, 0xc), stride = U32(d, 0x10);
    if (stride == 0 || stride > 256 || n > 256) return Fail(error, "SDVL bad dimensions");
    for (uint32_t r = 0; r < n; ++r) {
        std::vector<float> row;
        for (uint32_t k = 0; k < stride; ++k) {
            const size_t o = 0x14 + 4 * (static_cast<size_t>(r) * stride + k);
            if (o + 4 <= d.size()) row.push_back(F32(d, o));
        }
        c->rows.push_back(row);
    }
    return true;
}

} // namespace

bool ParseContainer(const std::vector<uint8_t>& d, Container* c, std::string* error) {
    *c = Container();
    if (d.size() < 0x10) return Fail(error, "file too small");
    c->kind.assign(reinterpret_cast<const char*>(d.data()), 4);
    if (Magic(d, "ENGN")) return ParseEngn(d, c, error);
    if (Magic(d, "SShd")) return ParseStream(d, c, error);
    if (Magic(d, "INST")) return ParseInst(d, c, error);
    if (Magic(d, "MADS") || Magic(d, "MSEQ")) return ParsePtrTable(d, c, error);
    if (Magic(d, "GTSE")) return ParseGtse(d, c, error);
    if (Magic(d, "SDVL")) return ParseSdvl(d, c, error);
    if (Magic(d, "BMRK")) {   // 'BMRK', base, rate, samples, u32 count[32] @0x10, u32 offset[32] @0x90
        if (d.size() < 0x110) return Fail(error, "BMRK too short");
        c->markerRate = U32(d, 8);
        c->markerSamples = U32(d, 0xc);
        for (uint32_t i = 0; i < 32; ++i) {
            const uint32_t n = U32(d, 0x10 + 4 * i), o = U32(d, 0x90 + 4 * i);
            if (static_cast<uint64_t>(o) + 4ull * n > d.size()) return Fail(error, "BMRK track out of range");
            std::vector<uint32_t> t;
            for (uint32_t k = 0; k < n; ++k) t.push_back(U32(d, o + 4 * k));
            c->markers.push_back(std::move(t));
        }
        return true;
    }
    if (Magic(d, "NARR")) {
        for (size_t o = 4; o + 4 <= d.size(); o += 4) c->words.push_back(U32(d, o));
        return true;
    }
    if (Magic(d, "Ssqt")) return ParseSsqt(d, c, error);
    if (d[0] == 0 && d[1] == 0 && d[2] == 1 && d[3] == 0xba) return ParsePss(d, c, error);
    return Fail(error, "unknown magic");
}

bool DecodeSample(const std::vector<uint8_t>& d, const SampleRef& s, std::vector<int16_t>* pcm, std::string* error) {
    pcm->clear();
    if (s.size % kAdpcmBlockBytes || static_cast<uint64_t>(s.offset) + s.size > d.size()) return Fail(error, "sample out of range");
    AdpcmState st;
    if (!DecodeAdpcm(d.data() + s.offset, s.size / kAdpcmBlockBytes, &st, pcm)) return Fail(error, "bad ADPCM block header");
    return true;
}

bool DecodeStream(const std::vector<uint8_t>& d, const StreamRef& s, std::vector<int16_t>* pcm, std::string* error) {
    pcm->clear();
    if (static_cast<uint64_t>(s.offset) + s.size > d.size() || s.channels == 0) return Fail(error, "stream out of range");
    const size_t row = static_cast<size_t>(s.interleave) * s.channels;
    const size_t perChunk = s.interleave / kAdpcmBlockBytes * kAdpcmBlockSamples;
    const size_t rows = s.size / row;
    std::vector<AdpcmState> state(s.channels);
    std::vector<int16_t> chunk;
    pcm->assign(rows * perChunk * s.channels, 0);
    for (size_t r = 0; r < rows; ++r) {
        for (uint32_t ch = 0; ch < s.channels; ++ch) {
            chunk.clear();
            const uint8_t* src = d.data() + s.offset + r * row + static_cast<size_t>(ch) * s.interleave;
            if (!DecodeAdpcm(src, s.interleave / kAdpcmBlockBytes, &state[ch], &chunk)) return Fail(error, "bad ADPCM block header");
            int16_t* dst = pcm->data() + r * perChunk * s.channels + ch;
            for (size_t i = 0; i < perChunk; ++i) dst[i * s.channels] = chunk[i];
        }
    }
    return true;
}

bool WriteWav(const std::string& path, const std::vector<int16_t>& pcm, uint32_t rate, uint32_t channels,
              int64_t loopStart, int64_t loopEnd) {
    std::vector<uint8_t> out;
    auto put32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i))); };
    auto put16 = [&](uint32_t v) { out.push_back(static_cast<uint8_t>(v)); out.push_back(static_cast<uint8_t>(v >> 8)); };
    auto tag = [&](const char* t) { out.insert(out.end(), t, t + 4); };
    const uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * 2);
    const bool loop = loopEnd > loopStart;
    tag("RIFF");
    put32(0);
    tag("WAVE");
    tag("fmt ");
    put32(16);
    put16(1);
    put16(channels);
    put32(rate);
    put32(rate * 2 * channels);
    put16(2 * channels);
    put16(16);
    if (loop) {
        tag("smpl");
        put32(60);
        put32(0); put32(0); put32(rate ? 1000000000u / rate : 0); put32(60); put32(0); put32(0); put32(0); put32(1); put32(0);
        put32(0); put32(0); put32(static_cast<uint32_t>(loopStart)); put32(static_cast<uint32_t>(loopEnd - 1)); put32(0); put32(0);
    }
    tag("data");
    put32(dataBytes);
    const size_t head = out.size();
    out.resize(head + dataBytes);
    for (size_t i = 0; i < pcm.size(); ++i) {
        const uint16_t v = static_cast<uint16_t>(pcm[i]);
        out[head + 2 * i] = static_cast<uint8_t>(v);
        out[head + 2 * i + 1] = static_cast<uint8_t>(v >> 8);
    }
    const uint32_t riff = static_cast<uint32_t>(out.size() - 8);
    for (int i = 0; i < 4; ++i) out[4 + i] = static_cast<uint8_t>(riff >> (8 * i));
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    return std::fclose(f) == 0 && ok;
}

} // namespace gt4::audio
