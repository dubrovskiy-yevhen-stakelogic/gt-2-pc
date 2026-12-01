#include "gt4audio/engine_sound.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "ee/fpu.h"
#include "gt4audio/core_image.h"

namespace gt4::audio {

namespace {

using gt4::ee::FpuFlags;

// R5900 DIV (signed 32-bit, LO): INT_MIN / -1 = INT_MIN. Division by zero never reaches here (the original
// executes `break 7` first; the selection logic only crossfades across non-empty gaps).
int32_t Div32(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == std::numeric_limits<int32_t>::min() && b == -1) return a;
    return a / b;
}

int32_t Wrap(int64_t v) { return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(v))); }

int32_t SlewLimit(int32_t value, int16_t old) {   // 0x00558f1c..0x00558fa0, one side
    const bool negative = value < 0;
    if (negative) value = -value;
    int32_t a = old;
    if (a < 0) a = -a;
    const int32_t lo = a - 0x1000, hi = a + 0x1000;
    const bool over = hi < value, under = value < lo;
    if (under) value = lo;
    if (over) value = hi;
    return negative ? -value : value;
}

const uint32_t kOne = 0x3f800000u, kTen = 0x41200000u, kHundred = 0x42c80000u, kKmhToMs = 0x4031c71bu,
               kTwo31 = 0x4f000000u, kZero = 0;

} // namespace

namespace {
std::vector<int16_t>& SineTable() {
    static std::vector<int16_t> table = [] {
        std::vector<int16_t> t(1025);
        const double pi = std::acos(-1.0);
        for (int i = 0; i <= 1024; ++i) t[static_cast<size_t>(i)] = static_cast<int16_t>(std::lround(4096.0 * std::sin(i / 1024.0 * pi / 2)));
        return t;
    }();
    return table;
}
} // namespace

const int16_t* EngineSineTable() { return SineTable().data(); }

bool LoadEngineTables(const CoreImage& image) {
    std::vector<int16_t> t(1025);
    if (!image.Read(0x0064d3f8u, t.data(), t.size() * 2)) return false;
    SineTable() = t;
    return true;
}

void EnginePitch(EnginePlayer& p, int slotIndex, int32_t rpm, bool keep) {
    EngineSlot& s = p.slot[slotIndex];
    const EngineEntry& e = p.entries[s.index];
    const uint32_t product = e.pitch * static_cast<uint32_t>(rpm);                  // mult: low 32 bits
    const uint32_t divisor = static_cast<uint32_t>(static_cast<int32_t>(e.baseRpm)); // lh: sign-extended
    int32_t q = divisor ? static_cast<int32_t>(product / divisor) : -1;             // divu
    if (!(q > 0)) q = 1;
    if (keep) {
        const int32_t half = s.pitch >> 1;
        const int32_t twice = Wrap(static_cast<int64_t>(static_cast<uint32_t>(s.pitch) << 1));
        const bool over = twice < q, under = q < half;
        if (under) q = half;
        if (over) q = twice;
    }
    s.pitch = q;
}

void EngineVolume(EnginePlayer& p, int slotIndex, int32_t rpm, bool keep) {
    EngineSlot& s = p.slot[slotIndex];
    const int32_t other = p.slot[1 - slotIndex].index;
    const EngineEntry& e = p.entries[s.index];
    int32_t f = 0x4000;
    if (other >= 0) {
        const EngineEntry& o = p.entries[other];
        int32_t num = 0, den = 0;
        bool fade = true;
        if (rpm < e.rpmLow) {
            num = Wrap(static_cast<int64_t>(rpm) - o.rpmHigh);
            den = e.rpmLow - o.rpmHigh;
        } else if (e.rpmHigh < rpm) {
            num = Wrap(static_cast<int64_t>(o.rpmLow) - rpm);
            den = o.rpmLow - e.rpmHigh;
        } else {
            fade = false;
        }
        if (fade) {
            f = Div32(Wrap(static_cast<int64_t>(static_cast<uint32_t>(num) << 14)), den);
            if (f < 0) f = 0;
        }
    }
    // Index (f >> 4) as the original's byte offset (f >> 3) & 0x1ffe; f <= 0x4000 whenever the slots hold the
    // selection's own pair (beyond entry 1024 the original would read past the table - clamped here).
    const uint32_t index = std::min<uint32_t>((static_cast<uint32_t>(f) >> 3 & 0x1ffe) / 2, 1024);
    const int32_t sn = EngineSineTable()[index];
    const int32_t a = Wrap(static_cast<int64_t>(static_cast<uint32_t>(sn) << 14) - sn) >> 12;
    const int32_t g = Wrap(static_cast<int64_t>(a) * e.volume) >> 14;
    int32_t right = Wrap(static_cast<int64_t>(p.masterRight) * g) >> 14;
    int32_t left = Wrap(static_cast<int64_t>(p.masterLeft) * g) >> 14;
    if (keep) {
        left = SlewLimit(left, s.volumeLeft);
        right = SlewLimit(right, s.volumeRight);
    }
    s.volumeRight = static_cast<int16_t>(right);
    s.volumeLeft = static_cast<int16_t>(left);
}

namespace {
void ProgramVoice(EngineVoice* v, const EnginePlayer& p, const EngineSlot& s) {   // 0x00559174.. / 0x0055929c..
    v->b2c = 1;
    v->pitch = static_cast<uint16_t>(s.pitch);
    v->pitchScale = static_cast<uint32_t>(p.pitchScale);
    v->volumeLeft = s.volumeLeft;
    v->volumeRight = s.volumeRight;
    v->b1f = 1;
    v->priority = static_cast<uint32_t>(p.priority);
    v->b25 = static_cast<uint8_t>(p.flag ^ 1);
}
} // namespace

void EngineTick(EnginePlayer& p, EngineVoiceHost& host) {
    int32_t r = p.rpm;
    if (r < 200) r = 200;
    if (p.count > 0) {   // selection 0x0055902c..0x005590d4
        const EngineEntry* e = p.entries;
        if (!(r < e[0].rpmLow) && !(e[0].rpmHigh < r)) {
            p.slot[0].index = 0;
            p.slot[1].index = -1;
        } else {
            const EngineEntry* prev = nullptr;
            const EngineEntry* cur = e;
            int32_t i = 0;
            for (;;) {
                if (prev && prev->rpmHigh < r && r < cur->rpmLow) {
                    p.slot[1].index = i;
                    p.slot[0].index = i - 1;
                    goto reorder;
                }
                ++i;
                prev = cur;
                if (!(i < p.count)) goto reorder;   // nothing matched: keep the old selection
                ++cur;
                if (r < cur->rpmLow || cur->rpmHigh < r) continue;
                p.slot[0].index = i;
                p.slot[1].index = -1;
                break;
            }
        }
    }
reorder:   // 0x005590d8: an entry that already sounds keeps its slot
    {
        const int32_t a = p.slot[0].index, b = p.slot[1].index;
        if (a == p.slot[1].previous || b == p.slot[0].previous) {
            p.slot[0].index = b;
            p.slot[1].index = a;
        }
    }
    for (int k = 0; k < 2; ++k) {
        EngineSlot& s = p.slot[k];
        int32_t idx = s.index;
        if (idx == s.previous) {
            if (s.voice != 0) {
                if (idx < 0) continue;
                EnginePitch(p, k, r, true);
                EngineVolume(p, k, r, true);
                if (s.voice != 0) ProgramVoice(host.Voice(s.voice), p, s);
                continue;
            }
        } else if (s.voice != 0) {
            host.KeyOff(s.voice);
            s.voice = 0;
            idx = s.index;
        }
        if (idx >= 0) {   // 0x005591d8: start a voice for the entry
            EnginePitch(p, k, r, false);
            EngineVolume(p, k, r, false);
            s.address3 = p.entries[s.index].address >> 3;
            const uint32_t v = host.Allocate(p.priority);
            s.voice = v;
            if (v != 0) {
                EngineVoice* rec = host.Voice(v);
                rec->owner = p.self;
                rec->w30 = 4;
                rec->h92 = 3;
                rec->w3c = p.field38;
                rec->h94 = 10;
                rec->slot = static_cast<uint32_t>(k);
                rec->b2d = 1;
                rec->b2e = 1;
                rec->b2a = 1;
                rec->address = s.address3 << 3;
                ProgramVoice(rec, p, s);
                host.KeyOn(v);
            }
            idx = s.index;
        }
        s.previous = idx;
    }
}

uint32_t EngineFileIndex(const uint8_t* mufflerRow, const uint8_t* turbineRow) {
    uint32_t i = mufflerRow ? mufflerRow[6] : 0;
    if (turbineRow && turbineRow[9] != 0) i += 4;
    return i;
}

const char* EngineFileDirectory(uint32_t index) {
    static const char* const kNames[8] = {"normal0", "normal1", "normal2", "normal3", "turbo0", "turbo1", "turbo2", "turbo3"};
    return index < 8 ? kNames[index] : nullptr;
}

RoadNoiseParams MakeRoadNoiseParams(const uint8_t* b) {
    using namespace gt4::ee;
    FpuFlags fl;
    RoadNoiseParams k;
    uint32_t f1 = FpuDiv(FpuCvtSW(b[0x1ef]), kTen, &fl);
    const uint32_t f2 = FpuDiv(FpuCvtSW(b[0x1ee]), kTen, &fl);
    f1 = FpuDiv(f1, kHundred, &fl);
    k.gain = FpuMul(FpuMul(f2, f1, &fl), f1, &fl);
    k.speedLow = FpuMul(FpuCvtSW(b[0x1f0]), kKmhToMs, &fl);
    k.speedHigh = FpuMul(FpuCvtSW(b[0x1f1]), kKmhToMs, &fl);
    k.rpmLow = FpuCvtSW(static_cast<uint32_t>(b[0x1f2]) * 100);
    k.rpmHigh = FpuCvtSW(static_cast<uint32_t>(b[0x1f3]) * 100);
    k.volumeMax = FpuDiv(FpuCvtSW(b[0x1f4]), kTen, &fl);
    return k;
}

uint32_t RoadNoise(const RoadNoiseParams& k, uint32_t v, uint32_t surface, uint32_t damp, int16_t* rpm) {
    using namespace gt4::ee;
    FpuFlags fl;
    uint32_t f0 = FpuMul(k.gain, surface, &fl);
    const uint32_t f1 = FpuSub(kOne, damp, &fl);
    f0 = FpuMul(f0, v, &fl);
    uint32_t f6 = FpuMul(f0, v, &fl);
    f6 = FpuMul(f6, f1, &fl);
    uint32_t speed = v;
    if (FpuLt(speed, kZero)) speed = FpuNeg(speed);
    uint32_t r;
    if (FpuLt(speed, k.speedLow)) {
        r = k.rpmLow;
    } else if (FpuLt(k.speedHigh, speed)) {
        r = k.rpmHigh;
    } else {
        uint32_t t = FpuSub(speed, k.speedLow, &fl);
        t = FpuMul(t, FpuSub(k.rpmHigh, k.rpmLow, &fl), &fl);
        t = FpuDiv(t, FpuSub(k.speedHigh, k.speedLow, &fl), &fl);
        r = FpuAdd(k.rpmLow, t, &fl);
    }
    uint32_t w = FpuCvtWS(r);
    if (FpuLe(kTwo31, r)) w = FpuCvtWS(FpuSub(r, kTwo31, &fl)) | 0x80000000u;
    *rpm = static_cast<int16_t>(w);
    if (FpuLt(k.volumeMax, f6)) f6 = k.volumeMax;
    return f6;
}

// --- runtime glue ---

bool EngineSoundSet::Load(const std::vector<uint8_t>& file, Spu& spu, uint32_t spuAddress, std::string* error) {
    Container c;
    if (!ParseContainer(file, &c, error)) return false;
    if (c.kind != "ENGN") {
        if (error) *error = "not an ENGN file";
        return false;
    }
    const uint32_t dataOff = file[8] | file[9] << 8 | file[10] << 16 | static_cast<uint32_t>(file[11]) << 24;
    if (!spu.Upload(spuAddress, file.data() + dataOff, file.size() - dataOff)) {
        if (error) *error = "ENGN data does not fit SPU RAM";
        return false;
    }
    entries_.clear();
    for (const auto& e : c.engine) {
        EngineEntry x;
        x.baseRpm = e.baseRpm;
        x.rpmLow = e.rpmLow;
        x.rpmHigh = e.rpmHigh;
        x.volume = e.volume;
        x.pitch = e.pitch;
        x.address = spuAddress + e.offset;   // relocation 0x005595c8
        entries_.push_back(x);
    }
    spuEnd_ = spuAddress + static_cast<uint32_t>(file.size() - dataOff);
    return true;
}

void EngineSoundHost::KeyOff(uint32_t voice) {
    if (voice == 0 || voice > 48) return;
    Rec& r = recs_[voice - 1];
    spu_.KeyOff(r.handle);
    r = Rec();
}

uint32_t EngineSoundHost::Allocate(int32_t) {
    for (uint32_t i = 0; i < 48; ++i)
        if (!recs_[i].used) {
            recs_[i] = Rec();
            recs_[i].used = true;
            return i + 1;
        }
    return 0;
}

EngineVoice* EngineSoundHost::Voice(uint32_t voice) { return &recs_[voice - 1].v; }

void EngineSoundHost::KeyOn(uint32_t voice) {
    Rec& r = recs_[voice - 1];
    VoiceParams vp;
    vp.address = r.v.address;
    vp.pitch = static_cast<uint32_t>(r.v.pitch) * r.v.pitchScale >> 12;   // FUN_0055df70
    vp.volumeLeft = r.v.volumeLeft;
    vp.volumeRight = r.v.volumeRight;
    vp.adsr1 = 0x00ff;   // the original's +0x92/+0x94 (3/10) envelope meaning is not traced: fast attack,
    vp.adsr2 = 0x1fc8;   // full sustain, short release
    vp.priority = static_cast<int>(r.v.priority >> 24);
    r.handle = spu_.KeyOn(vp);
}

void EngineSoundHost::Tick() {
    for (EnginePlayer* p : players_) EngineTick(*p, *this);
    for (Rec& r : recs_) {
        if (!r.used || r.handle < 0) continue;
        spu_.SetPitch(r.handle, static_cast<uint32_t>(r.v.pitch) * r.v.pitchScale >> 12);
        spu_.SetVolume(r.handle, r.v.volumeLeft, r.v.volumeRight);
    }
}

} // namespace gt4::audio
