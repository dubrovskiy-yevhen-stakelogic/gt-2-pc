#include "gt4audio/sddrv.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "ee/fpu.h"
#include "gt4audio/engine_sound.h"

namespace gt4::audio::sddrv {

namespace {
constexpr uint32_t kDataBase = 0x00640000u, kDataEnd = 0x00700000u;
constexpr uint32_t kIopBase = 0x00873000u, kIopEnd = 0x00874000u;
constexpr uint32_t kLock = 0x00655340u;   // mutex object of the driver (locking is not needed natively)

using gt4::ee::FpuFlags;
uint32_t FAdd(uint32_t a, uint32_t b) { FpuFlags f; return gt4::ee::FpuAdd(a, b, &f); }
uint32_t FSub(uint32_t a, uint32_t b) { FpuFlags f; return gt4::ee::FpuSub(a, b, &f); }
uint32_t FMul(uint32_t a, uint32_t b) { FpuFlags f; return gt4::ee::FpuMul(a, b, &f); }
uint32_t FDiv(uint32_t a, uint32_t b) { FpuFlags f; return gt4::ee::FpuDiv(a, b, &f); }
uint32_t CvtSW(int32_t i) { return gt4::ee::FpuCvtSW(static_cast<uint32_t>(i)); }
int32_t CvtWS(uint32_t f) { return static_cast<int32_t>(gt4::ee::FpuCvtWS(f)); }
bool FLt(uint32_t a, uint32_t b) { return gt4::ee::FpuLt(a, b); }
bool FLe(uint32_t a, uint32_t b) { return gt4::ee::FpuLe(a, b); }

// R5900 DIV / DIVU (LO / HI): INT_MIN / -1 = INT_MIN, remainder 0. Division by zero is preceded by `break 7`
// in every original call site, so it cannot occur; return 0 to stay defined.
int32_t Div(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return a;
    return a / b;
}
int32_t Mod(int32_t a, int32_t b) {
    if (b == 0) return 0;
    if (a == INT32_MIN && b == -1) return 0;
    return a % b;
}
uint32_t DivU(uint32_t a, uint32_t b) { return b ? a / b : 0; }
int32_t Mul(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }

constexpr uint32_t kZero = 0, k127 = 0x42fe0000u, kTwo31 = 0x4f000000u, k1000 = 0x447a0000u, k6e7 = 0x4c64e1c0u,
                   k1e6 = 0x49742400u, k4Thirds = 0x3faaaaaau, k120 = 0x42f00000u, k240 = 0x43700000u;
} // namespace

// ---------------------------------------------------------------------------------------------- SdMem

SdMem::SdMem() : data_(kDataEnd - kDataBase, 0), iop_(kIopEnd - kIopBase, 0), heap_(kHeapSize, 0) {}
SdMem::SdMem(uint8_t* guestRam) : guestRam_(guestRam) {
    if (!guestRam_) throw std::invalid_argument("SDDRV guest RAM is null");
}

bool SdMem::LoadImage(const CoreImage& image, std::string* error) {
    if (guestRam_) {
        if (error) *error = "SDDRV borrowed guest RAM is already initialized";
        return false;
    }
    if (!image.Read(kDataBase, data_.data(), 0x00617a80u + 0x000be37cu - kDataBase)) {
        if (error) *error = "CORE image does not cover the driver data area";
        return false;
    }
    return true;
}

uint8_t* SdMem::Ptr(uint32_t a) {
    if (guestRam_) return guestRam_ + (a & 0x01ffffffu);
    if (a >= kDataBase && a < kDataEnd) return &data_[a - kDataBase];
    if (a >= kHeap && a < kHeap + kHeapSize) return &heap_[a - kHeap];
    if (a >= kIopBase && a < kIopEnd) return &iop_[a - kIopBase];
    bad = true;
    std::memset(dummy_, 0, sizeof dummy_);
    return dummy_;
}

uint16_t SdMem::H(uint32_t a) { uint16_t v; std::memcpy(&v, Ptr(a), 2); return v; }
uint32_t SdMem::W(uint32_t a) { uint32_t v; std::memcpy(&v, Ptr(a), 4); return v; }
uint64_t SdMem::D(uint32_t a) { uint64_t v; std::memcpy(&v, Ptr(a), 8); return v; }
void SdMem::WH(uint32_t a, uint32_t v) { const uint16_t x = static_cast<uint16_t>(v); std::memcpy(Ptr(a), &x, 2); }
void SdMem::WW(uint32_t a, uint32_t v) { std::memcpy(Ptr(a), &v, 4); }
void SdMem::WD(uint32_t a, uint64_t v) { std::memcpy(Ptr(a), &v, 8); }
void SdMem::Write(uint32_t a, const void* src, size_t n) {
    for (size_t i = 0; i < n; ++i) *Ptr(a + static_cast<uint32_t>(i)) = static_cast<const uint8_t*>(src)[i];
}
void SdMem::Read(uint32_t a, void* dst, size_t n) {
    for (size_t i = 0; i < n; ++i) static_cast<uint8_t*>(dst)[i] = *Ptr(a + static_cast<uint32_t>(i));
}
uint32_t SdMem::Alloc(uint32_t size, uint32_t align) {
    if (guestRam_) throw std::logic_error("SDDRV borrowed guest RAM requires the game allocator");
    heapTop_ = (heapTop_ + align - 1) & ~(align - 1);
    const uint32_t a = heapTop_;
    heapTop_ += size;
    if (heapTop_ > kHeap + kHeapSize) bad = true;
    return a;
}

// ---------------------------------------------------------------------------------------------- setup

uint32_t Driver::SetRate(uint32_t rate) {
    const uint32_t f1 = FMul(rate, k127);
    const uint32_t old = m.W(kRate);
    m.WW(kRate, rate);
    uint32_t a0 = static_cast<uint32_t>(CvtWS(f1));
    if (FLe(kTwo31, f1)) a0 = static_cast<uint32_t>(CvtWS(FSub(f1, kTwo31))) | 0x80000000u;
    m.WW(kLfoDiv, a0);
    return old;
}

void Driver::SetOutputMode(uint32_t mode) {
    if (m.W(kMgr)==mode) return;
    m.WW(kMgr,mode);
    for (uint32_t i=0;i<48;++i) {const uint32_t voice=kMgr+0xa8+0xe0*i;if (m.W(voice+0x30)) m.WB(voice+0x1f,1);}
    for (uint32_t i=0;i<7;++i) {
        const uint32_t callback=m.W(kMgr+0x54+0xc*i);if (!callback) continue;
        if (!outputModeCallback) throw std::runtime_error("SDDRV output-mode category callback unavailable");
        outputModeCallback(callback,mode);
    }
}

void Driver::MgrInit() {
    const uint32_t mgr = kMgr;
    m.WW(mgr, 1);
    for (uint32_t k = 0; k < 2; ++k) {
        const uint32_t p = mgr + 4 + k * 0x24;   // 0x005681e8
        m.WW(p, 0);
        m.WH(p + 0x12, 0);
        m.WW(p + 0x18, 0xffffffffu);
        m.WW(p + 4, 0);
        m.WW(p + 8, 0);
        m.WW(p + 0xc, 0);
        m.WH(p + 0x14, 0);
        m.WH(p + 0x16, 0);
        m.WH(p + 0x10, 0);
        const uint32_t q = p + 0x1c;             // 0x00568230
        m.WW(q, 0);
        m.WH(q + 6, 0x3fff);
        m.WH(q + 4, 0x3fff);
    }
    for (uint32_t i = 0; i < 7; ++i) {           // 0x0055ce78
        const uint32_t p = mgr + 0x4c + i * 0xc;
        m.WW(p + 8, 0);
        m.WW(p, 0);
        m.WW(p + 4, 0);
    }
    m.WW(mgr + 0xa0, 0);
    m.WW(mgr + 0xa4, 0);
    for (uint32_t i = 0; i < 48; ++i) {          // 0x0055d528
        const uint32_t v = mgr + 0xa8 + i * 0xe0;
        m.WB(v + 0x1c, 0);
        VoiceReset(v, 0);
    }
    m.WW(mgr + 0x29f8, 6);
    m.WW(mgr + 0x2918, 6);
    for (uint32_t i = 0; i < 0x2e; ++i) {
        const uint32_t v = mgr + 0xa8 + i * 0xe0;
        m.WW(v + 8, mgr);
        m.WW(v + 0xc, i > 0x2e ? 0 : v + 0xe0);
        m.WH(v + 0x18, i);                       // 0x0055d6f0
        m.WD(v, 1ull << i);
    }
    m.WW(mgr + 0x2aa8, mgr + 0xa8);
    m.WW(mgr + 0x2aac, mgr + 0x2808);
    // 0x0055e948: register block defaults
    const uint32_t r = kRegBlock;
    for (uint32_t i = 0; i < 0x3b8; ++i) m.WB(r + i, 0);
    for (uint32_t c = 0; c < 2; ++c) {
        const uint32_t v1 = r + c * 0x1d0;
        for (uint32_t k = 0; k < 24; ++k) {
            const uint32_t e = v1 + 8 + k * 0x10;
            m.WW(e + 8, 0x5000);
            m.WH(e + 0xc, 0xf);
            m.WH(e + 0xe, 0x2000);
        }
        m.WW(v1 + 0x1a0, 0xffffff);
        m.WW(v1 + 0x1a8, 0xffffff);
        m.WH(v1 + 0x188, 0x3fff);
        m.WH(v1 + 0x18a, 0x3fff);
        m.WH(v1 + 0x18c, 0x7fff);
        m.WH(v1 + 0x18e, 0x7fff);
        m.WB(v1 + 0x1c1, 1);
        m.WB(v1 + 0x1c3, 4);
        if (c == 0) {
            m.WW(v1 + 0x1cc, 0x1dffff);
            m.WW(v1 + 0x1b0, 0xfc0);
        } else {
            m.WH(v1 + 0x192, 0x7fff);
            m.WW(v1 + 0x1cc, 0x1fffff);
            m.WW(v1 + 0x1b0, 0xfcc);
            m.WH(v1 + 0x190, 0x7fff);
        }
    }
}

void Driver::SetCategoryVolume(int kind, int32_t volume, bool apply) {
    m.WW(kMgr + static_cast<uint32_t>(kind) * 0xc + 0x4c, static_cast<uint32_t>(volume));
    if (apply) {
        Query q;
        QueryInit(&q, m.D(kAllVoices));
        q.cond |= 1;
        q.type = kind;
        ForEach(q, [&](uint32_t v) { m.WB(v + 0x1f, 1); });   // 0x0055cfa8
    }
}

void Driver::SetEffect(uint32_t core, const uint32_t words[6]) {
    const uint32_t p = kMgr + core * 0x24;
    for (uint32_t i = 0; i < 6; ++i) m.WW(p + 8 + 4 * i, words[i]);
    m.WW(p + 4, 1);
}

void Driver::SetMasterVolume(uint32_t core, uint32_t volumes) {
    const uint32_t p = kMgr + core * 0x24;
    m.WW(p + 0x24, volumes);
    m.WW(p + 0x20, 1);
}

uint32_t Driver::SlotAlloc() {
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t s = kSlots + i * 0x18;    // 0x00559970
        if (m.W(s) == 0) {
            m.WW(s, 1);
            return s;
        }
    }
    return 0;
}

void Driver::BankAttach(uint32_t slot, uint32_t base) {
    m.WW(slot, m.W(base + 0x7c) == 0 ? 4 : 3);
    for (uint32_t i = 0; i < 6; ++i) {
        const int32_t p = m.SW(base + 0x10 + 4 * i);
        m.WW(base + 0x30 + 4 * i, p == -1 ? 0 : static_cast<uint32_t>(p) + base);
    }
    m.WW(slot + 0x14, base);
    m.WW(slot + 8, m.W(base + 0x34) ? m.W(base + 0x34) + 2 : 0);
    m.WW(slot + 0xc, m.W(base + 0x38));
    m.WW(slot + 0x10, 0x7f);
}

void Driver::BankSetSpu(uint32_t slot, uint32_t spu) { m.WW(slot + 4, spu); }
void Driver::BankRelease(uint32_t slot) {for(uint32_t i=0;i<6;++i)m.WW(slot+4*i,0);}

void Driver::SeqBaseCtor(uint32_t s) {
    m.WW(s + 0x64, kSeqVtable);
    SeqParamsReset(s);
    m.WD(s + 0x28, 0);
    m.WW(s + 0x60, 0);
    m.WW(s + 0x5c, 0xffffffffu);
    for (uint32_t o = 0x30; o <= 0x58; o += 4) m.WW(s + o, 0);
}

void Driver::SeqParamsReset(uint32_t s) {
    m.WW(s + 0x20, 0x1000);                      // 0x0055a748
    m.WD(s + 8, m.D(0x006c8bd0u));
    m.WW(s + 0x10, 0xffffffffu);
    m.WH(s + 0x16, 0x3fff);
    m.WW(s + 0x18, 0x3fff);
    m.WW(s + 0x1c, 0x40);
    m.WW(s, 0);
    m.WW(s + 0x24, 0);
    m.WH(s + 0x14, 0x3fff);
}

void Driver::SequencePoolInit() {
    for (uint32_t i = 0; i < 12; ++i) SeCtor(0x650ec8 + 0x70 * i);
    SqCtor(0x650ec8 + 0x540);
    SqCtor(0x650ec8 + 0x7a0);
}

uint32_t Driver::SePoolAlloc(int32_t priority) {
    uint32_t result = 0;
    for (uint32_t i = 0; i < 12; ++i) {
        const uint32_t seq = 0x650ec8 + 0x70 * i;
        if (!m.W(seq + 0x60)) { result = seq; break; }
    }
    if (!result) {
        for (uint32_t i = 0; i < 12; ++i) {
            const uint32_t seq = 0x650ec8 + 0x70 * i;
            if (m.SW(seq + 0x10) < priority) { SeqStop(seq, 1); result = seq; break; }
        }
    }
    if (result) { SeqParamsReset(result); m.WW(result + 0x60, 1); }
    return result;
}

uint32_t Driver::SqPoolAlloc() {
    uint32_t result=0;
    for(uint32_t i=0;i<2;++i) {
        const uint32_t seq=0x650ec8+0x540+0x260*i;
        if(!m.W(seq+0x60)){result=seq;break;}
    }
    if(!result)for(uint32_t i=0;i<2;++i) {
        const uint32_t seq=0x650ec8+0x540+0x260*i;
        if(m.SW(seq+0x10)<-2){SeqStop(seq,1);result=seq;break;}
    }
    if(result){SeqParamsReset(result);m.WW(result+0x60,1);}
    return result;
}
uint32_t Driver::SqCurrentSong(uint32_t seq) {return m.W(seq+0x234)?m.W(seq+0x248):0;}
void Driver::SqStop(uint32_t seq,uint32_t hard) {m.WW(seq+0x234,0);SeqStop(seq,hard);}

void Driver::SqCtor(uint32_t s) {
    SeqBaseCtor(s);
    m.WW(s + 0x64, kSqVtable);
    for (uint32_t i = 0; i < 6; ++i) m.WW(s + 0x234 + 4 * i, 0);   // 0x0055bda0 + 0x0055bdd0
    m.WW(s + 0x24c, 0xffffffffu);                                     // 0x0055bfe0
    m.WW(s + 0x254, 0);
    m.WW(s + 0x250, 0);
    m.WW(s + 0x258, 0);                                               // 0x0055c008
    m.WW(s + 0x24c, 0xffffffffu);
    m.WW(s + 0x250, 0);
}

void Driver::SeCtor(uint32_t s) {
    SeqBaseCtor(s);
    m.WW(s + 0x64, kSeVtable);
}

void Driver::InitTime(uint32_t s, uint32_t data, uint32_t bank, uint32_t tpqn) {
    m.WW(s + 0x30, bank);
    m.WW(s + 0x54, data);
    m.WW(s + 0x58, data);
    m.WW(s + 0x40, tpqn);
    m.WW(s + 0x34, 0);
    m.WW(s + 0x4c, 0);
    m.WW(s + 0x44, 0);
    m.WW(s + 0x48, 0);
    m.WW(s + 0x50, 0);
    m.WD(s + 0x28, 0);
    SetTempo(s, k120);
    m.WW(s + 0x5c, NextSeqId(kMgr));
}

void Driver::SetTempo(uint32_t s, uint32_t bpm) {
    uint32_t f0 = FDiv(k6e7, bpm);
    m.WW(s + 0x3c, bpm);
    f0 = FDiv(k1e6, f0);
    f0 = FMul(f0, m.W(s + 0x40));
    f0 = FDiv(f0, m.W(kRate));
    m.WW(s + 0x48, f0);
}

void Driver::SqBegin(uint32_t s, uint32_t slot, uint32_t song) {
    m.WW(s + 0x228, 0);
    m.WW(s + 0x22c, 0);
    m.WW(s + 0x230, 0);
    for (uint32_t c = 0; c < 16; ++c) {          // 0x0055b2d8
        const uint32_t a = s + 0x68 + c * 0x1c;
        m.WB(a + 3, 0x7f);
        m.WB(a + 7, 0x40);
        m.WW(a + 0x10, 0x3fff);
        m.WW(a + 0x18, 0);
        m.WB(a, 0);
        m.WB(a + 1, 0);
        m.WB(a + 2, 0x7f);
        m.WB(a + 4, 0x40);
        m.WB(a + 5, 0);
        m.WB(a + 6, 0);
        m.WB(a + 8, 0);
        m.WB(a + 9, 0);
        m.WW(a + 0xc, 0x3fff);
        m.WW(a + 0x14, 0);
    }
    const uint32_t t = m.W(song + 4);
    uint32_t f;
    if (static_cast<int32_t>(t) >= 0) {
        f = CvtSW(static_cast<int32_t>(t));
    } else {
        f = CvtSW(static_cast<int32_t>((t >> 1) | (t & 1)));
        f = FAdd(f, f);
    }
    InitTime(s, song + 8, slot, f);
    for (uint32_t i = 0; i < 6; ++i) m.WW(s + 0x234 + 4 * i, 0);   // 0x0055bdd0
    m.WW(s + 0x258, 0);                                               // 0x0055c008
    m.WW(s + 0x24c, 0xffffffffu);
    m.WW(s + 0x250, 0);
    m.WW(s + 0x60, 2);
}

void Driver::StopFade(uint32_t s, uint32_t arg) {
    m.WW(s + 0x234, 0);
    SeqStop(s, arg);
}

void Driver::SqStart(uint32_t fade, uint32_t s, uint32_t slot, uint32_t ssqt, uint32_t song) {
    if (m.W(s + 0x234) != 0) StopFade(s, 1);
    if (m.W(ssqt + 4) < song) song = 0;
    SqBegin(s, slot, ssqt + m.W(ssqt + song * 4 + 8));   // 0x0055bb08
    m.WW(s + 0x238, slot);
    m.WW(s + 0x23c, ssqt);
    m.WW(s + 0x234, 1);
    m.WW(s + 0x248, song);
    m.WW(s + 0x240, fade);
    m.WW(s + 0x244, 0);
}

void Driver::SeStart(uint32_t s, uint32_t slot, uint32_t group, uint32_t index) {
    const uint32_t data = SeSequence(slot, group, index);
    if (data == 0) {
        m.WW(s + 0x60, 0);
    } else {
        InitTime(s, data, slot, k240);
        m.WW(s + 0x60, 2);
        m.WW(s + 0x68, 0);
    }
}

void Driver::SeqStop(uint32_t s, uint32_t hard) {
    if (m.W(s + 0x60) == 0) return;
    Query q;
    QueryInit(&q, m.D(s + 0x28));
    ForEach(q, [&](uint32_t v) { KeyOff(v, hard != 0); });   // 0x0055cf28
    m.WW(s + 0x60, m.W(s + 0x64) == kSeVtable ? 3 : 0);
}

// ---------------------------------------------------------------------------------------------- bank tables

uint32_t Driver::SampleAddress(uint32_t slot, uint32_t split) {
    const uint32_t a = static_cast<uint32_t>(m.B(split + 5)) << 16 | m.H(split + 6);
    return (a << (m.W(slot) & 31)) + m.W(slot + 4);
}

uint32_t Driver::VelocityMap(uint32_t slot, uint32_t vel) {
    const uint32_t t = m.W(slot + 8);
    return t ? m.B(t + vel) : vel;
}

uint32_t Driver::LfoTable(uint32_t slot, uint32_t index) {
    const uint32_t t = m.W(slot + 0xc);
    if (t && static_cast<int32_t>(index) <= static_cast<int32_t>(m.H(t))) return t + (m.H(t + 2 + 2 * index) & 0xfffe);
    return 0;
}

uint32_t Driver::SeProgram(uint32_t slot, uint32_t prog) {
    const uint32_t t = m.W(m.W(slot + 0x14) + 0x44);
    if (t == 0 || (t & 1)) return 0;
    if (prog > m.H(t)) return 0;
    const uint32_t o = m.H(t + 2 + 2 * prog);
    return o == 0xffff ? 0 : t + o;
}

uint32_t Driver::MusicProgram(uint32_t slot, uint32_t prog) {
    const uint32_t t = m.W(m.W(slot + 0x14) + 0x30);
    if (t == 0 || (t & 1)) return 0;
    if (prog > m.H(t)) return 0;
    const uint32_t o = m.H(t + 2 + 2 * prog);
    return o == 0xffff ? 0 : t + o;
}

uint32_t Driver::SeSequence(uint32_t slot, uint32_t group, uint32_t index) {
    const uint32_t t = m.W(m.W(slot + 0x14) + 0x3c);
    if (t == 0 || static_cast<int32_t>(group) > static_cast<int32_t>(m.H(t))) return 0;
    const uint32_t o = m.H(t + 2 + 2 * group);
    if (o == 0xffff) return 0;
    const uint32_t sub = t + (o & 0xfffe);
    if (static_cast<int32_t>(index) > static_cast<int32_t>(m.H(sub))) return 0;
    return t + (m.H(sub + 2 + 2 * index) & 0xfffe);
}

// ---------------------------------------------------------------------------------------------- voice manager

uint32_t Driver::Counter(uint32_t mgr) {
    const int32_t s1 = m.SW(mgr + 0xa0);
    m.WW(mgr + 0xa0, static_cast<uint32_t>(s1) + 1);
    return s1 == 0x7fffffff ? 0 : static_cast<uint32_t>(s1);
}

uint32_t Driver::NextSeqId(uint32_t mgr) {
    const uint32_t s1 = m.W(mgr + 0xa4);
    uint32_t v = s1 + 1;
    if (v == 0x7fffffff) v = 0;
    m.WW(mgr + 0xa4, v);
    return s1;
}

uint32_t Driver::PopFree(uint32_t mgr, uint64_t mask) {
    uint32_t prev = 0;
    for (uint32_t s = m.W(mgr + 0x2aa8); s; s = m.W(s + 0xc)) {
        if (m.D(s) & mask) {
            const uint32_t next = m.W(s + 0xc);
            if (prev == 0) m.WW(mgr + 0x2aa8, next);
            else m.WW(prev + 0xc, next);
            m.WW(s + 0xc, 0);
            m.WW(s + 0x30, 6);
            m.WW(s + 0x48, Counter(m.W(s + 8)));
            return s;
        }
        prev = s;
    }
    return 0;
}

void Driver::PushFree(uint32_t mgr, uint32_t v) {
    m.WW(v + 0xc, m.W(mgr + 0x2aa8));
    m.WW(mgr + 0x2aa8, v);
}

void Driver::ReleaseToPool(uint32_t mgr, uint32_t v, bool push) {
    const uint32_t cb = m.W(mgr + m.W(v + 0x30) * 0xc + 0x50);
    const uint32_t owner = m.W(v + 0x10);
    switch (cb) {   // registered release callbacks (RegisterCategories)
    case 0: break;
    case 0x0055c268u:   // music / SE sequencer: 0x0055acc8 clears the voice from the sequencer's mask
        if (m.W(owner + 0x60) != 0) m.WD(owner + 0x28, m.D(owner + 0x28) & ~m.D(v));
        break;
    case 0x0055a498u:   // one-shot: 0x0055a1d0
        if (m.W(owner) == v) {
            m.WW(owner, 0);
            if (m.W(owner + 0x10) != 0) m.WW(owner + 0x14, 0);
        }
        break;
    case 0x005596d8u: {   // engine player: 0x00558fb0
        if (engineRelease) engineRelease(owner, v);
        const uint32_t slot = owner + m.W(v + 0x44) * 0x18;
        if (m.W(slot) == v) m.WW(slot, 0);
        break;
    }
    default: ++unknownCallbacks; break;
    }
    if (push) PushFree(mgr, v);
}

void Driver::QueryInit(Query* q, uint64_t mask) {
    *q = Query();
    q->mgr = kMgr;
    q->mask = mask;
}

void Driver::ForEach(const Query& q, const std::function<void(uint32_t)>& fn, const std::function<void()>& post) {
    const uint64_t mask = q.mask;
    if (mask == 0) return;
    uint32_t v = q.mgr + 0xa8;
    if (q.cond == 0) {
        for (int i = 0; i < 48; ++i, v += 0xe0)
            if (m.D(v) & mask) fn(v);
    } else {
        for (int i = 0; i < 48; ++i, v += 0xe0) {
            if (!(m.D(v) & mask)) continue;
            uint32_t bits = m.SW(v + 0x30) == q.type ? 1u : 0u;
            const uint32_t flags = m.H(v + 0x1a);
            if ((flags & q.flagsZero) == 0) bits |= 2;
            if ((flags & q.flagsSet) == q.flagsSet) bits |= 4;
            if (m.SW(v + 0x38) == q.bank) bits |= 8;
            if (m.SW(v + 0x3c) == q.seqId) bits |= 0x10;
            if (m.SW(v + 0x40) == q.group) bits |= 0x20;
            if (m.SW(v + 0x44) == q.chan) bits |= 0x40;
            if ((m.SW(v + 0x7c) >> 4) == q.key) bits |= 0x80;
            if ((q.cond & bits) == q.cond) fn(v);
        }
    }
    if (post) post();
}

uint32_t Driver::Steal(const Query& q, bool reset) {
    uint32_t best = 0;
    int32_t minAge = 0x7fffffff;
    auto pick = [&](uint32_t v) {   // 0x0055d120
        const int32_t age = m.SW(v + 0x48);
        if (age < minAge) {
            minAge = age;
            best = v;
        }
    };
    auto post = [&]() {             // 0x0055d028
        if (best) {
            VoiceRelease(best, 6);
            m.WW(best + 0x48, Counter(m.W(best + 8)));
        }
    };
    if (reset) ForEach(q, pick, post);
    else ForEach(q, pick);
    return best;
}

uint32_t Driver::Alloc(const Query& q) {
    const uint32_t v = PopFree(q.mgr, q.mask);
    return v ? v : Steal(q, true);
}

uint32_t Driver::AllocPriority(const Query& q, int32_t priority) {
    uint32_t best = PopFree(q.mgr, q.mask);
    if (best) return best;
    int32_t bestPrio = priority, bestAge = 0;
    ForEach(
        q,
        [&](uint32_t v) {   // 0x0055d070
            const int32_t p = m.SW(v + 0x34);
            const int32_t age = m.SW(v + 0x14);
            if (p < bestPrio || (p == bestPrio && !(age < bestAge))) {
                bestAge = age;
                best = v;
                bestPrio = p;
            }
        },
        [&]() {             // 0x0055d028
            if (best) {
                VoiceRelease(best, 6);
                m.WW(best + 0x48, Counter(m.W(best + 8)));
            }
        });
    return best;
}

void Driver::VoiceRelease(uint32_t v, uint32_t mode) {
    ReleaseToPool(m.W(v + 8), v, mode == 0);
    VoiceReset(v, m.B(v + 0x1c) ? m.W(v + 0x30) : mode);
}

void Driver::VoiceReset(uint32_t v, uint32_t type) {
    m.WW(v + 0x30, type);
    m.WW(v + 0x34, 0x80000000u);
    m.WW(v + 0x40, 0xffffffffu);
    m.WW(v + 0x60, 0x7f);
    m.WH(v + 0x66, 0x3fff);
    m.WW(v + 0x3c, 0xffffffffu);
    m.WW(v + 0x44, 0xffffffffu);
    m.WW(v + 0x4c, 0x3fff);
    m.WW(v + 0x50, 0x7f);
    m.WW(v + 0x54, 0x3fff);
    m.WW(v + 0x58, 0x7f);
    m.WW(v + 0x5c, 0x7f);
    m.WH(v + 0x64, 0x3fff);
    m.WH(v + 0x1a, 0);
    for (uint32_t o = 0x1d; o <= 0x2e; ++o) m.WB(v + o, 0);
    m.WW(v + 0x68, 0x40);
    m.WW(v + 0x74, 0x1000);
    m.WW(v + 0x88, 0x40);
    m.WW(v + 0x6c, 0x40);
    m.WW(v + 0x70, 0x40);
    m.WW(v + 0x10, 0);
    m.WW(v + 0x78, 0);
    m.WW(v + 0x7c, 0);
    m.WW(v + 0x80, 0);
    m.WW(v + 0x84, 0);
    m.WH(v + 0x96, 0);
    m.WH(v + 0x98, 0);
    for (uint32_t f : {0x9cu, 0xacu, 0xbcu}) {   // 0x0055d408
        m.WW(v + f + 8, 0);
        m.WW(v + f + 12, 1);
        m.WW(v + f + 4, 0);
        m.WW(v + f, 0);
    }
    m.WW(v + 0xcc, 0);
    m.WW(v + 0xd0, 0);
    m.WW(v + 0xd4, 0);
    m.WW(v + 0xdc, 0);
    m.WW(v + 0xd8, 0);
}

void Driver::KeyOff(uint32_t v, bool hard) {
    if (m.B(v + 0x28) == 0) m.WB(v + 0x27, 1);
    else m.WB(v + 0x29, 1);
    if (hard) {
        m.WH(v + 0x94, 1);
        m.WB(v + 0x2e, 1);
    }
    m.WH(v + 0x1a, ((m.H(v + 0x1a) | 10) - 8) & 0xffff);
}

void Driver::KeyOn(uint32_t v) {
    m.WB(v + 0x28, 1);
    m.WW(v + 0x14, 0);
    m.WH(v + 0x1a, ((m.H(v + 0x1a) | 3) - 2) & 0xffff);
}

void Driver::LfoDepth(uint32_t v, int32_t d) {
    if (m.SW(v + 0x30) == 1) d = static_cast<int32_t>(static_cast<uint32_t>(d) << 1);
    m.WW(v + 0xd0, static_cast<uint32_t>(d));
    m.WB(v + 0x24, d != 0 && m.W(v + 0xd4) != 0 && m.W(v + 0xcc) != 0);
}

void Driver::LfoRate(uint32_t v, int32_t r) {
    const int32_t i = r ? Mul(r, 0x708) : 0;
    m.WW(v + 0xd4, static_cast<uint32_t>(i));
    m.WW(v + 0xdc, 0);
    m.WW(v + 0xd8, 0);
    m.WB(v + 0x24, m.W(v + 0xd0) != 0 && i != 0 && m.W(v + 0xcc) != 0);
}

void Driver::FadeSet(uint32_t f, int32_t ms, int32_t target, int32_t current) {
    const uint32_t f4 = CvtSW(ms);
    const uint32_t f2 = FMul(m.W(kRate), f4);
    const uint32_t f1 = CvtSW(static_cast<int32_t>(static_cast<uint32_t>(target) - static_cast<uint32_t>(current)));
    m.WW(f + 12, 0);
    const uint32_t f0 = FAdd(m.W(f), f1);
    const uint32_t f3 = FDiv(k1000, f2);
    m.WW(f, f0);
    m.WW(f + 4, FMul(f1, f3));
}

bool Driver::FadeStep(uint32_t f, uint32_t value) {
    if (m.W(f + 12) != 0) return false;
    const int32_t before = CvtWS(m.W(f + 8));
    const uint32_t sum = FAdd(m.W(f + 8), m.W(f + 4));
    const int32_t after = CvtWS(sum);
    m.WW(f + 8, sum);
    if (after == before) return false;
    m.WW(value, m.W(value) + static_cast<uint32_t>(after));
    const uint32_t frac = FSub(m.W(f + 8), CvtSW(after));
    const uint32_t step = m.W(f + 4);
    const int32_t target = CvtWS(m.W(f));
    m.WW(f + 8, frac);
    bool done = false;
    if (FLt(kZero, step)) {
        if (!(m.SW(value) < target)) done = true;
    }
    if (!done && FLt(step, kZero)) {
        if (!(target < m.SW(value))) done = true;
    }
    if (done) {
        m.WW(f + 4, 0);
        m.WW(value, static_cast<uint32_t>(target));
        m.WW(f + 12, 1);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------- notes

void Driver::SetupVoice(uint32_t seq, uint32_t v, uint32_t chan, uint32_t key, uint32_t vel, uint32_t prog, uint32_t split) {
    m.WW(v + 0x10, seq);
    m.WW(v + 0x3c, m.W(seq + 0x5c));
    m.WW(v + 0x44, chan);
    m.WW(v + 0x38, m.W(seq + 0x30));
    m.WB(v + 0x2c, 1);
    m.WW(v + 0x74, m.W(seq + 0x20));
    const uint32_t sv = m.B(split + 12), pv = m.B(prog + 1);
    m.WB(v + 0x1f, 1);
    m.WW(v + 0x4c, m.W(seq + 0x18));
    m.WW(v + 0x54, static_cast<uint32_t>(Mul(static_cast<int32_t>(pv), static_cast<int32_t>(sv))));
    const uint32_t vm = VelocityMap(m.W(seq + 0x30), vel);
    m.WB(v + 0x1f, 1);
    m.WW(v + 0x60, vm);
    m.WW(v + 0x68, m.W(seq + 0x1c));
    m.WW(v + 0x7c, key << 4);
    m.WW(v + 0x80, static_cast<uint32_t>(static_cast<int32_t>(m.SB(split + 3))));
    m.WW(v + 0x78, static_cast<uint32_t>(m.B(split + 2)) << 4);
    m.WB(v + 0x20, 1);
    m.WW(v + 0x8c, SampleAddress(m.W(seq + 0x30), split));
    m.WB(v + 0x2a, 1);
    m.WH(v + 0x92, m.H(split + 8));
    m.WB(v + 0x2d, 1);
    m.WH(v + 0x94, m.H(split + 10));
    m.WB(v + 0x2e, 1);
    uint32_t fl = m.B(split + 4);
    const uint32_t lfo = (fl & 0x40) ? m.B(prog + 5) : m.B(split + 15);
    if (lfo != 0x7f) {
        const uint32_t t = LfoTable(m.W(seq + 0x30), lfo);
        if (t) m.WW(v + 0xcc, t);   // 0x0055d680
        fl = m.B(split + 4);
    }
    const uint32_t bend = (fl & 0x10) ? m.B(prog + 4) : m.B(split + 14);
    m.WB(v + 0x20, 1);
    m.WW(v + 0x84, bend);
    KeyOn(v);
    m.WD(seq + 0x28, m.D(seq + 0x28) | m.D(v));
}

void Driver::SqNoteOn(uint32_t seq, uint32_t chan, uint32_t key, uint32_t vel) {
    const uint32_t c = seq + 0x68 + chan * 0x1c;
    const uint32_t prog = m.W(c + 0x14);
    uint32_t split = m.W(c + 0x18);
    if (prog == 0 || m.SB(c + 2) == 0 || m.SB(c + 3) == 0 || m.SB(c + 9) != 0) return;
    const int32_t rel = static_cast<int32_t>(key) - m.B(prog + 6);
    if (rel < 0) return;
    int32_t first, last;
    bool layer = false;
    const uint32_t mode = m.B(prog);
    if (mode == 0xff) {
        if (static_cast<int32_t>(m.B(prog + 7)) < static_cast<int32_t>(key)) return;
        last = rel;
        first = rel;
    } else if (mode & 0x80) {
        layer = true;
        last = static_cast<int32_t>(mode) - 0x80;
        first = 0;
    } else {
        last = static_cast<int32_t>(mode);
        first = 0;
    }
    split += static_cast<uint32_t>(first) << 4;
    for (int32_t i = first; i <= last; ++i, split += 16) {
        const bool inRange = !(static_cast<int32_t>(key) < m.B(split)) && !(m.B(split + 1) < static_cast<int32_t>(key));
        if (!inRange && m.B(prog) != 0xff) continue;
        if (SampleAddress(m.W(seq + 0x30), split) > 0x1fffff) return;
        Query q;
        QueryInit(&q, m.D(seq + 8));
        const uint32_t v = Alloc(q);
        if (v == 0) return;
        m.WW(v + 0x30, 1);
        m.WW(v + 0x40, 0);
        m.WW(v + 0x34, 0);
        m.WB(v + 0x1f, 1);
        m.WW(v + 0x58, static_cast<uint32_t>(static_cast<int32_t>(m.SB(c + 2))));
        m.WW(v + 0x5c, static_cast<uint32_t>(static_cast<int32_t>(m.SB(c + 3))));
        m.WH(v + 0x64, m.W(c + 0xc));
        m.WH(v + 0x66, m.W(c + 0x10));
        m.WW(v + 0x6c, m.B(split + 13));
        m.WW(v + 0x70, static_cast<uint32_t>(static_cast<int32_t>(m.SB(c + 4))));
        const uint32_t fl = m.B(split + 4);
        if ((fl & 0x80) || m.SB(c + 8) != 0 || m.W(seq + 0x24) != 0) m.WB(v + 0x25, 1);
        if ((m.B(split + 4) & 0x20) || (m.W(c + 4) & 0xffff00u)) {
            LfoRate(v, m.SB(c + 5));
            LfoDepth(v, m.SB(c + 6));
        }
        m.WB(v + 0x20, 1);
        m.WW(v + 0x88, static_cast<uint32_t>(static_cast<int32_t>(m.SB(c + 7))));
        SetupVoice(seq, v, chan, key, vel, prog, split);
        if (!layer) return;
    }
}

void Driver::SeNoteOn(uint32_t seq, uint32_t progNo, uint32_t key, uint32_t vel) {
    const uint32_t prog = SeProgram(m.W(seq + 0x30), progNo);
    if (prog == 0 || prog + 8 == 0) return;
    const int32_t rel = static_cast<int32_t>(key) - m.B(prog + 6);
    if (rel < 0) return;
    const uint32_t split = prog + 8 + (static_cast<uint32_t>(rel) << 4);
    const int32_t seqPrio = m.SW(seq + 0x10);
    uint32_t v = 0, group = 0, prio;
    if (seqPrio != -1) {
        prio = static_cast<uint32_t>(seqPrio);
        Query q;
        QueryInit(&q, m.D(seq + 8));
        v = AllocPriority(q, seqPrio);
        if (v == 0) return;
        group = 0;
    } else {
        group = m.B(split);
        prio = m.B(split + 1);
        if (group) {
            Query q;
            QueryInit(&q, m.D(kAllVoices));
            q.group = static_cast<int32_t>(group);
            q.cond |= 0x20;
            v = Alloc(q);
        }
        if (v == 0) {
            Query q;
            QueryInit(&q, m.D(seq + 8));
            q.flagsZero = 4;
            q.cond |= 2;
            v = Alloc(q);
            if (v == 0) return;
        }
    }
    m.WW(v + 0x40, group);
    m.WW(v + 0x30, 2);
    m.WW(v + 0x34, prio);
    m.WB(v + 0x1f, 1);
    m.WW(v + 0x50, m.W(m.W(seq + 0x30) + 0x10));
    m.WH(v + 0x64, static_cast<uint32_t>(static_cast<int32_t>(m.SH(seq + 0x14))));
    m.WH(v + 0x66, static_cast<uint32_t>(static_cast<int32_t>(m.SH(seq + 0x16))));
    m.WW(v + 0x70, m.B(split + 13));
    if ((m.B(split + 4) & 0x80) || m.W(seq + 0x24) != 0) m.WB(v + 0x25, 1);
    if (m.B(split + 4) & 0x20) {
        LfoRate(v, 10);
        LfoDepth(v, 127);
    }
    if (m.B(split + 4) & 2) {   // noise: 0x0055dd88 -> 0x0055cdc8 -> 0x0055de18
        const uint32_t core = m.H(v + 0x18) > 0x17 ? 1u : 0u;
        const uint32_t mgr = m.W(v + 8);
        m.WW(mgr + core * 0x1d0 + 0x2ab0, m.W(mgr + core * 0x1d0 + 0x2ab0) | 0x2000);
        m.WW(mgr + core * 0x1d0 + 0x2c6c, m.B(split + 2));
        m.WB(v + 0x26, 1);
    }
    if (m.SW(seq + 0x10) != -1 && (m.B(split + 4) & 1)) m.WH(v + 0x1a, m.H(v + 0x1a) | 4);
    SetupVoice(seq, v, progNo, key, vel, prog, split);
}

void Driver::NoteOff(uint32_t seq, uint64_t mask, uint32_t chan, uint32_t key, bool single) {
    Query q;
    QueryInit(&q, mask);
    q.bank = m.SW(seq + 0x30);
    q.cond |= 0xc8;
    q.chan = static_cast<int32_t>(chan);
    q.key = static_cast<int32_t>(key);
    if (!single) {
        ForEach(q, [&](uint32_t v) { KeyOff(v, false); });
    } else {
        const uint32_t v = Steal(q, false);
        if (v) KeyOff(v, false);
    }
}

// ---------------------------------------------------------------------------------------------- sequencers

uint64_t Driver::Vlq(uint32_t s) {
    uint64_t v = 0;
    for (;;) {
        const uint32_t p = m.W(s + 0x58);
        const uint8_t b = m.B(p);
        m.WW(s + 0x58, p + 1);
        v = (v << 7) + (b & 0x7f);
        if (!(b & 0x80)) return v;
    }
}

uint32_t Driver::ToFloat(uint64_t v) {   // 0x0057f480 -> 0x0057f4f8 for a non-negative argument
    if ((v >> 31) == 0) return CvtSW(static_cast<int32_t>(v));
    int n = 0;
    while (!((v << n) & 0x8000000000000000ull)) ++n;
    const uint64_t a3 = (v << n) << 1;
    return static_cast<uint32_t>((190u - static_cast<uint32_t>(n)) << 23) | static_cast<uint32_t>(a3 >> 41);
}

void Driver::ApplySeqParams(uint32_t v, uint32_t s) {   // 0x0055ab00
    const uint32_t fl = m.W(s);
    if (fl & 1) {
        m.WB(v + 0x1f, 1);
        m.WW(v + 0x4c, m.W(s + 0x18));
    }
    if (fl & 2) {
        m.WH(v + 0x64, m.H(s + 0x14));
        m.WH(v + 0x66, m.H(s + 0x16));
        m.WB(v + 0x1f, 1);
    }
    if (fl & 4) {
        m.WB(v + 0x1f, 1);
        m.WW(v + 0x68, m.W(s + 0x1c));
    }
    if (fl & 8) {
        m.WB(v + 0x2c, 1);
        m.WW(v + 0x74, m.W(s + 0x20));
    }
    if (fl & 0x10) m.WW(v + 0x34, m.W(s + 0x10));
}

void Driver::Update(uint32_t s) {
    if (m.W(s) != 0) {
        Query q;
        QueryInit(&q, m.D(s + 0x28));
        ForEach(q, [&](uint32_t v) { ApplySeqParams(v, s); });
        m.WW(s, 0);
    }
    if (m.W(s + 0x60) == 2) {
        m.WW(s + 0x44, FAdd(m.W(s + 0x44), m.W(s + 0x48)));
        for (;;) {
            const uint32_t f1 = FSub(m.W(s + 0x44), m.W(s + 0x4c));
            if (!FLe(kZero, f1)) break;
            const uint32_t p = m.W(s + 0x58);
            if (m.SB(p) < 0) {
                m.WW(s + 0x34, m.B(p));
                m.WW(s + 0x58, p + 1);
            }
            if (Vf01(s)) break;
        }
    }
    if (m.W(s + 0x60) == 3 && m.D(s + 0x28) == 0) m.WW(s + 0x60, 0);
    Vf02(s);
}

bool Driver::Vf01(uint32_t s) {
    const uint32_t status = m.W(s + 0x34);
    const bool se = m.W(s + 0x64) == kSeVtable;
    if (se) SeEvent(s, status);
    else SqEvent(s, status);
    if (m.W(s + 0x60) == 3) return true;
    if (se && m.W(s + 0x68) != 0) {
        m.WW(s + 0x68, 0);
        return false;
    }
    m.WW(s + 0x4c, FAdd(m.W(s + 0x4c), ToFloat(Vlq(s))));
    return false;
}

void Driver::SqEvent(uint32_t s, uint32_t status) {
    const uint32_t ch = status & 0xf;
    auto next = [&]() {
        const uint32_t p = m.W(s + 0x58);
        m.WW(s + 0x58, p + 1);
        return static_cast<uint32_t>(m.B(p));
    };
    switch (static_cast<int32_t>(status) >> 4) {
    case 8: {   // 0x0055b478
        const uint32_t key = next();
        NoteOff(s, m.D(s + 0x28), ch, key, false);
        break;
    }
    case 9: {   // 0x0055b4b8
        const uint32_t key = next(), vel = next();
        if (vel) SqNoteOn(s, ch, key, vel);
        else NoteOff(s, m.D(s + 0x28), ch, key, false);
        break;
    }
    case 0xb: SqCc(s); break;
    case 0xc: {   // 0x0055b828
        const uint32_t c = s + 0x68 + ch * 0x1c;
        const uint32_t p = next();
        m.WB(c, p);
        const uint32_t r = MusicProgram(m.W(s + 0x30), p);
        m.WW(c + 0x14, r);
        m.WW(c + 0x18, r ? r + 8 : 0);
        break;
    }
    case 0xe: {   // 0x0055b898
        const uint32_t b = next();
        m.WB(s + 0x68 + ch * 0x1c + 7, b);
        Query q;
        QueryInit(&q, m.D(s + 0x28));
        q.chan = static_cast<int32_t>(ch);
        q.cond |= 0x40;
        ForEach(q, [&](uint32_t v) {   // 0x0055cfd8
            m.WW(v + 0x88, b);
            m.WB(v + 0x20, 1);
        });
        break;
    }
    case 0xf:   // 0x0055b948
        if (status == 0xff) {
            const uint32_t type = next(), len = next();
            if (type == 0x2f) {
                m.WW(s + 0x60, 3);
                m.WW(s + 0x58, 0);
            } else if (type == 0x51) {
                const uint32_t a = next(), b = next(), c = next();
                const uint32_t us = a << 16 | b << 8 | c;
                SetTempo(s, FDiv(k6e7, CvtSW(static_cast<int32_t>(us))));
            } else {
                m.WW(s + 0x58, m.W(s + 0x58) + len);
            }
        }
        break;
    default: break;   // 0x0055b470
    }
}

void Driver::SqCc(uint32_t s) {
    const uint32_t p = m.W(s + 0x58);
    const uint32_t cc = m.B(p), val = m.B(p + 1);
    m.WW(s + 0x58, p + 2);
    const uint32_t ch = m.W(s + 0x34) & 0xf;
    if (cc < 98) {
        const uint32_t c = s + 0x68 + ch * 0x1c;
        Query q;
        QueryInit(&q, m.D(s + 0x28));
        q.chan = static_cast<int32_t>(ch);
        q.cond |= 0x40;
        auto setIdx = [&](uint32_t base, uint32_t idx, uint32_t value) {   // 0x0055cf68 / 0x0055cfb8
            ForEach(q, [&](uint32_t v) {
                m.WW(v + base + 4 * idx, value);
                m.WB(v + 0x1f, 1);
            });
        };
        switch (cc) {
        case 10: m.WB(c + 4, val); setIdx(0x68, 2, val); break;
        case 2: m.WB(c + 6, val); ForEach(q, [&](uint32_t v) { LfoDepth(v, static_cast<int32_t>(val)); }); break;
        case 1: m.WB(c + 5, val); ForEach(q, [&](uint32_t v) { LfoRate(v, static_cast<int32_t>(val)); }); break;
        case 7: m.WB(c + 2, val); setIdx(0x4c, 3, val); break;
        case 11: m.WB(c + 3, val); setIdx(0x4c, 4, val); break;
        case 64:
            m.WB(c + 1, val);
            if (val == 0) ForEach(q, [&](uint32_t v) { KeyOff(v, false); });
            break;
        case 91: m.WB(c + 8, val); break;
        case 94: {
            const int32_t r = Mod(static_cast<int32_t>(val), 3);
            const int32_t a3 = r == 1 ? -16383 : 0x3fff;
            const int32_t a2 = r == 1 ? 0x3fff : (r == 2 ? -16383 : 0x3fff);
            m.WW(c + 0x10, static_cast<uint32_t>(a2));
            m.WW(c + 0xc, static_cast<uint32_t>(a3));
            ForEach(q, [&](uint32_t v) {   // 0x0055cf88
                m.WB(v + 0x1f, 1);
                m.WH(v + 0x64, static_cast<uint32_t>(a3));
                m.WH(v + 0x66, static_cast<uint32_t>(a2));
            });
            break;
        }
        default: break;
        }
        return;
    }
    if (cc == 99) {
        if (val == 20) {        // loop start
            m.WW(s + 0x230, p + 2);
            m.WW(s + 0x38, m.W(s + 0x34));
            m.WW(s + 0x228, m.W(s + 0x44));
            m.WW(s + 0x22c, m.W(s + 0x4c));
        } else if (val == 30) { // loop end
            uint32_t n = m.W(s + 0x50);
            if (n != 0x7f) {
                --n;
                m.WW(s + 0x50, n);
            }
            if (n != 0) {
                m.WW(s + 0x34, m.W(s + 0x38));
                m.WW(s + 0x58, m.W(s + 0x230));
                m.WW(s + 0x44, m.W(s + 0x228));
                m.WW(s + 0x4c, m.W(s + 0x22c));
            }
        }
    } else if (cc == 102) {
        m.WW(s + 0x50, val);
    }
}

void Driver::SeEvent(uint32_t s, uint32_t status) {
    switch (static_cast<int32_t>(status) >> 4) {
    case 0xa: {   // 0x0055aed8
        const uint32_t p = m.W(s + 0x58);
        const uint32_t key = m.B(p), vel = m.B(p + 1), prog = m.B(p + 2);
        m.WW(s + 0x58, p + 3);
        if (vel) SeNoteOn(s, prog, key, vel);
        else NoteOff(s, m.D(kAllVoices), prog, key, true);
        break;
    }
    case 0xb: SeCtl(s); break;
    case 0xf:     // 0x0055b1a0
        if (status == 0xff) {
            const uint32_t p = m.W(s + 0x58);
            const uint32_t b = m.B(p);
            m.WW(s + 0x58, p + 2);
            if (b == 0x2f) {
                m.WW(s + 0x60, 3);
                m.WW(s + 0x58, 0);
            }
        }
        break;
    default: break;   // 0x0055aed0
    }
}

void Driver::SeCtl(uint32_t s) {
    const uint32_t p = m.W(s + 0x58);
    const uint32_t ctl = m.B(p), p1 = m.B(p + 1), p2 = m.B(p + 2), p3 = m.B(p + 3);
    m.WW(s + 0x58, p + 4);
    if (ctl == 0x60) {
        if (p3 != 0) {
            if (m.W(s + 0x50) == p3) {
                m.WW(s + 0x50, 0);
                return;
            }
            m.WW(s + 0x50, m.W(s + 0x50) + 1);
        }
        m.WW(s + 0x44, 0);
        m.WW(s + 0x68, 1);
        m.WW(s + 0x4c, 0);
        const uint32_t d = ToFloat(Vlq(s));
        m.WW(s + 0x58, m.W(s + 0x54) + (p2 << 8 | p1));
        m.WW(s + 0x4c, FAdd(m.W(s + 0x4c), d));
        return;
    }
    Query q;
    QueryInit(&q, m.D(s + 0x28));
    if (ctl < 3) {
        q.chan = static_cast<int32_t>(p2);
        q.key = static_cast<int32_t>(p3);
        q.cond |= 0xc0;
        if (ctl == 1) ForEach(q, [&](uint32_t v) { LfoDepth(v, static_cast<int32_t>(p1)); });
        else ForEach(q, [&](uint32_t v) { LfoRate(v, static_cast<int32_t>(p1)); });
        return;
    }
    const uint32_t pp = m.W(s + 0x58);
    const uint32_t p4 = m.B(pp);
    m.WW(s + 0x58, pp + 1);
    const int32_t ms = Div(static_cast<int32_t>(p1 * 1000), 15);
    q.bank = m.SW(s + 0x30);
    q.chan = static_cast<int32_t>(p3);
    q.key = static_cast<int32_t>(p4);
    q.cond |= 0xc8;
    if (ctl == 7) {
        ForEach(q, [&](uint32_t v) { FadeSet(v + 0xbc, ms, static_cast<int32_t>(p2), m.SW(v + 0x60)); m.WB(v + 0x23, 1); });   // 0x0055d5b8
    } else if (ctl == 10) {
        ForEach(q, [&](uint32_t v) { FadeSet(v + 0x9c, ms, static_cast<int32_t>(p2), m.SW(v + 0x70)); m.WB(v + 0x21, 1); });   // 0x0055d548
    } else {
        const int32_t target = Div(Mul(static_cast<int8_t>(p2), 0x124f80), 1000000);
        ForEach(q, [&](uint32_t v) { FadeSet(v + 0xac, ms, target, 0); m.WB(v + 0x22, 1); });   // 0x0055d580
    }
}

void Driver::Vf02(uint32_t s) {
    if (m.W(s + 0x64) != kSqVtable) return;   // SeSequencer vf02 = 0x0055ab90 (empty)
    if (m.W(s + 0x60) == 0) return;
    const uint32_t f = s + 0x24c;
    const uint32_t mode = m.W(f);
    if (mode == 0xffffffffu) return;
    int32_t cur = m.SW(f + 0xc);
    const int32_t target = m.SW(f + 4), step = m.SW(f + 8);
    int32_t v = cur;
    if (mode == 1 || mode == 0) {
        v = mode == 1 ? static_cast<int32_t>(static_cast<uint32_t>(cur) - static_cast<uint32_t>(step))
                      : static_cast<int32_t>(static_cast<uint32_t>(cur) + static_cast<uint32_t>(step));
        const bool going = mode == 1 ? target < v : v < target;
        if (!going) {
            m.WW(f, 0xffffffffu);
            v = target;
        }
    } else if (mode == 2) {
        v = static_cast<int32_t>(static_cast<uint32_t>(cur) - static_cast<uint32_t>(step));
        if (!(target < v)) {
            m.WW(f, 0xffffffffu);
            if (m.W(s + 0x234) != 0) StopFade(s, 1);
            else SeqStop(s, 1);
        }
    }
    m.WW(f + 0xc, static_cast<uint32_t>(v));
    m.WW(s + 0x18, static_cast<uint32_t>(v));
    m.WW(s, m.W(s) | 1);
}

// ---------------------------------------------------------------------------------------------- tick

void Driver::SetVoicePlaying(int voice, bool playing) {
    const int core = voice > 0x17 ? 1 : 0, index = voice > 0x17 ? voice - 0x18 : voice;
    m.WH(kVoiceStatus + static_cast<uint32_t>(core * 0x1a + index) * 2, playing ? 1 : 0);
}

void Driver::VoiceParams(uint32_t v) {
    if (!(m.H(v + 0x1a) & 1)) return;
    auto status = [&]() {   // 0x0055e6a8 -> 0x0055e678
        const uint32_t i = m.H(v + 0x18);
        const uint32_t core = i > 0x17 ? 1u : 0u, idx = i > 0x17 ? i - 0x18 : i;
        return m.H(kVoiceStatus + (core * 0x1a + idx) * 2) != 0;
    };
    if (m.W(v + 0x30) != 0) {
        if (m.W(v + 0x14) == 0) {
            if (status()) m.WW(v + 0x14, m.W(v + 0x14) + 1);
        } else {
            m.WW(v + 0x14, m.W(v + 0x14) + 1);
            if (!status()) VoiceRelease(v, 0);
        }
    }
    bool changed = m.B(v + 0x1f) != 0;
    m.WB(v + 0x1f, 0);
    if (m.B(v + 0x23)) {
        if (FadeStep(v + 0xbc, v + 0x60)) changed = true;
        m.WB(v + 0x23, m.W(v + 0xbc + 12) ^ 1);
    }
    if (m.B(v + 0x21)) {
        if (FadeStep(v + 0x9c, v + 0x70)) changed = true;
        m.WB(v + 0x21, m.W(v + 0x9c + 12) ^ 1);
    }
    if (changed) {
        const uint32_t t6 = m.B(v + 0x1d);
        if (t6 != 0) {
            m.WH(v + 0x96, 0);
            m.WB(v + 0x2b, 1);
            m.WH(v + 0x98, 0);
        } else {
            const uint32_t mgr = m.W(v + 8);
            const int32_t a0 = Mul(m.SW(v + 0x54), m.SW(v + 0x4c)) >> 14;
            const int32_t a1 = Mul(a0, m.SW(mgr + m.W(v + 0x30) * 0xc + 0x4c)) >> 14;
            int32_t pan = static_cast<int32_t>(m.W(v + 0x68) + m.W(v + 0x6c) + m.W(v + 0x70)) - 0x80;
            const bool hi = 0x7f < pan;
            if (pan < 0) pan = 0;
            if (hi) pan = 0x7f;
            int32_t vol = Div(Mul(a1, m.SW(v + 0x58)), 0x7f);
            vol = Div(Mul(vol, m.SW(v + 0x5c)), 0x7f);
            vol = Div(Mul(vol, m.SW(v + 0x60)), 0x7f);
            if (m.SW(v + 0x30) == 2) vol = Div(Mul(vol, m.SW(v + 0x50)), 0x7f);
            const uint32_t pt = kPanTable + static_cast<uint32_t>(pan) * 2;
            const int32_t r0 = Div(Mul(vol, m.B(pt + 1)), 0x7f);
            const int32_t l0 = Div(Mul(vol, m.B(pt)), 0x7f);
            const int32_t l = Mul(l0, m.SH(v + 0x64)) >> 14;
            const int32_t r = Mul(r0, m.SH(v + 0x66)) >> 14;
            int32_t t0 = l < -0x4000 ? -0x4000 : l;
            int32_t t1 = r < -0x4000 ? -0x4000 : r;
            if (0x3fff < r) t1 = 0x3fff;
            if (0x3fff < l) t0 = 0x3fff;
            m.WH(v + 0x98, static_cast<uint32_t>(t1));
            m.WH(v + 0x96, static_cast<uint32_t>(t0));
            if (m.W(mgr) == 0) {   // mono output: both sides = (|L| + |R|) / 2
                int32_t a = static_cast<int16_t>(t0), b = static_cast<int16_t>(t1);
                if (a < 0) a = -a;
                if (b < 0) b = -b;
                const int32_t sum = a + b;
                const int32_t mono = (sum + static_cast<int32_t>(static_cast<uint32_t>(sum) >> 31)) >> 1;
                m.WH(v + 0x98, static_cast<uint32_t>(mono));
                m.WH(v + 0x96, static_cast<uint32_t>(mono));
            }
            m.WB(v + 0x2b, 1);
        }
    }
    bool pitch = false;
    int32_t t5 = m.SW(v + 0x7c);
    int32_t a1 = m.SW(v + 0x88);
    if (m.B(v + 0x1e) == 0) {
        if (m.B(v + 0x22)) {
            const uint32_t f = v + 0xac;
            uint32_t flag;
            if (m.W(f + 12) == 0) {
                const uint32_t step = m.W(f + 4);
                const uint32_t acc = FAdd(m.W(f + 8), step);
                m.WW(f + 8, acc);
                bool done = false;
                if (FLt(kZero, step) && FLe(m.W(f), acc)) done = true;
                else if (FLt(step, kZero) && FLe(acc, m.W(f))) done = true;
                if (done) {
                    m.WW(f + 8, m.W(f));
                    m.WW(f + 12, 1);
                    m.WW(f + 4, 0);
                    flag = 0;
                } else {
                    flag = 1;
                }
            } else {
                flag = m.W(f + 12) ^ 1;
            }
            m.WB(v + 0x22, flag);
            pitch = true;
            t5 += CvtWS(FMul(m.W(f + 8), k4Thirds));
        }
        if (m.B(v + 0x24)) {
            const uint32_t l = v + 0xcc;
            const uint32_t div = m.W(kLfoDiv);
            pitch = true;
            const uint32_t acc = m.W(l + 0xc) + m.W(l + 8);
            const uint32_t q = DivU(acc, div);
            uint32_t idx = m.W(l + 0x10) + q;
            if (!(idx < 60)) idx -= 60;
            m.WW(l + 0x10, idx);
            m.WW(l + 0xc, acc - q * div);
            const uint32_t depth = m.W(l + 4);
            a1 = static_cast<int32_t>(0x40u - ((depth + 1) >> 1) + DivU(static_cast<uint32_t>(m.B(m.W(l) + idx)) * depth, 0xff));
        }
    }
    if (m.B(v + 0x20)) {
        m.WB(v + 0x20, 0);
        pitch = true;
    }
    if (!pitch) return;
    int32_t range = m.SW(v + 0x84);
    if (m.SW(v + 0x30) == 1) {
        int32_t b = Mul(m.SW(v + 0x88) - 0x40, range);
        if (b < 0) b += 3;
        t5 += b >> 2;
        a1 = 0x40;
        range = 1;
    }
    const int32_t p = static_cast<int32_t>(static_cast<uint32_t>(t5) + m.W(v + 0x80) - m.W(v + 0x78)) + (Mul(a1 - 0x40, range) >> 2);
    int32_t shift = 12 - Div(p, 0xc0);
    int32_t rem = Mod(p, 0xc0);
    if (rem < 0) {
        shift += 1;
        rem += 0xc0;
    }
    uint32_t value = m.W(kPitchTable + static_cast<uint32_t>(rem) * 4) >> (static_cast<uint32_t>(shift) & 31);
    if (!(value < 0x3fff)) value = 0x3fff;
    m.WB(v + 0x2c, 1);
    m.WH(v + 0x90, value);
}

void Driver::Tick() {
    const uint32_t mgr = kMgr;
    for (uint32_t i = 0; i < 46; ++i) VoiceParams(mgr + 0xa8 + i * 0xe0);
    for (uint32_t core = 0; core < 2; ++core) {
        const uint32_t blk = kRegBlock + core * 0x1d0;
        const uint32_t t3 = mgr + 4 + core * 0x24;
        uint32_t noise = 0, rev1 = 0, rev2 = 0, kon = 0, koff = 0, changedMask = 0, bit = 1;
        for (uint32_t k = 0; k < 24; ++k, bit <<= 1) {
            const uint32_t v = mgr + 0xa8 + (core * 24 + k) * 0xe0;
            const uint32_t rec = blk + 8 + k * 0x10;
            uint32_t fl = 0;
            if (m.B(v + 0x26)) noise |= bit;
            if (m.B(v + 0x25)) {
                rev1 |= bit;
                rev2 |= bit;
            }
            if (m.B(v + 0x27)) {
                m.WB(v + 0x27, 0);
                koff |= bit;
            }
            if (m.B(v + 0x28)) {
                m.WB(v + 0x28, 0);
                kon |= bit;
                fl = 0x40;
            }
            if (m.B(v + 0x29)) {
                m.WB(v + 0x29, 0);
                m.WB(v + 0x27, 1);
            }
            if (m.B(v + 0x2c)) {
                uint32_t pv = 0;
                m.WB(v + 0x2c, 0);
                if (m.B(v + 0x1e) == 0) pv = static_cast<uint32_t>(Mul(static_cast<int32_t>(m.H(v + 0x90)), m.SW(v + 0x74)) >> 12);
                m.WH(rec + 2, pv);
                fl |= 1;
            }
            if (m.B(v + 0x2b)) {
                fl |= 6;
                m.WB(v + 0x2b, 0);
                m.WH(rec + 4, m.H(v + 0x96) & 0x7fff);
                m.WH(rec + 6, m.H(v + 0x98) & 0x7fff);
            }
            if (m.B(v + 0x2a)) {
                fl |= 8;
                m.WB(v + 0x2a, 0);
                m.WW(rec + 8, m.W(v + 0x8c));
            }
            if (m.B(v + 0x2d)) {
                fl |= 0x10;
                m.WB(v + 0x2d, 0);
                m.WH(rec + 0xc, m.H(v + 0x92));
            }
            if (m.B(v + 0x2e)) {
                fl |= 0x20;
                m.WB(v + 0x2e, 0);
                m.WH(rec + 0xe, m.H(v + 0x94));
            }
            m.WH(rec, fl);
            if (fl) changedMask |= bit;
        }
        m.WW(blk + 4, changedMask);
        uint32_t a1 = m.W(blk);
        if (m.W(blk + 0x198) != 0) {
            m.WW(blk + 0x198, 0);
            a1 |= 0x10;
        }
        if (m.W(blk + 0x19c) != noise) {
            m.WW(blk + 0x19c, noise);
            a1 |= 0x20;
        }
        if (m.W(blk + 0x1a4) != rev1) {
            m.WW(blk + 0x1a4, rev1);
            a1 |= 0x80;
        }
        if (m.W(blk + 0x1ac) != rev2) {
            m.WW(blk + 0x1ac, rev2);
            a1 |= 0x200;
        }
        m.WW(blk + 0x1b4, kon);
        m.WW(blk + 0x1b8, koff);
        if (kon) a1 |= 0x800;
        if (koff) a1 |= 0x1000;
        if (m.W(t3 + 0x1c) != 0) {
            m.WW(t3 + 0x1c, 0);
            a1 |= 1;
            m.WH(blk + 0x188, m.H(t3 + 0x20) & 0x7fff);
            m.WH(blk + 0x18a, m.H(t3 + 0x22) & 0x7fff);
        }
        m.WW(blk, a1);
        const uint32_t w = m.W(t3);
        m.WW(t3, 0);
        m.WB(blk + 0x1c0, w);
        if (w & 0xff) {
            m.WB(blk + 0x1c1, m.B(t3 + 4));
            m.WB(blk + 0x1c2, m.B(t3 + 8));
            m.WW(blk + 0x1c4, m.W(t3 + 0x10));
            m.WB(blk + 0x1c3, m.B(t3 + 0xc));
            m.WH(blk + 0x1c8, m.H(t3 + 0x14));
            m.WH(blk + 0x1ca, m.H(t3 + 0x16));
            if (m.SW(t3 + 0x18) >= 0) m.WW(blk + 0x1cc, m.W(t3 + 0x18));
        }
    }
    m.Read(kRegBlock, block.data(), block.size());
    m.WW(kMgr + 0x2c80, 0);
    m.WW(kMgr + 0x2ab0, 0);
    ++blocksSent;
}


// ---------------------------------------------------------------------------------------------- categories

void Driver::RegisterCategories() {
    SetCategoryVolume(2, 0x3fff, false);   // 0x0055c2a8: 0x0055c398(0x3fff, 0, 0), 0x0055c458(0x3fff, 0)
    SetCategoryVolume(1, 0x3fff, false);
    m.WW(kMgr + 0x5c, 0x0055c268u);        // release callbacks of types 1 and 2
    m.WW(kMgr + 0x68, 0x0055c268u);
    SetCategoryVolume(5, 0x3fff, false);   // 0x0055a4d8
    m.WW(kMgr + 0x8c, 0x0055a498u);
    SetCategoryVolume(4, 0x3fff, false);   // 0x00559790
    m.WW(kMgr + 0x80, 0x005596d8u);
}

// ---------------------------------------------------------------------------------------------- SE one-shots

void Driver::OneShotPoolInit() {
    for (uint32_t i = 0; i < 48; ++i) {     // 0x00559e58 + 0x00559e88
        const uint32_t o = kOneShots + i * 0x34;
        for (uint32_t off : {0x1cu, 0x30u, 0x20u, 0x24u, 0x28u, 0x2cu}) m.WW(o + off, 0);
        m.WW(o + 0x14, 0);
        m.WW(o + 0x18, 0xffffffffu);
        for (uint32_t off : {0u, 4u, 8u, 0xcu, 0x10u}) m.WW(o + off, 0);
    }
}

uint32_t Driver::OneShotAlloc(int32_t priority) {
    auto start = [&](uint32_t o) {   // 0x0055a3a0
        m.WW(o + 0x14, 1);
        m.WW(o + 0x18, NextSeqId(kMgr));
    };
    for (uint32_t i = 0; i < 48; ++i) {
        const uint32_t o = kOneShots + i * 0x34;
        if (m.W(o + 0x14) == 0) {
            start(o);
            return o;
        }
    }
    uint32_t best = 0;
    int32_t limit = priority;
    for (uint32_t i = 0; i < 48; ++i) {
        const uint32_t o = kOneShots + i * 0x34;
        if (m.SW(o + 0x24) < limit) {
            limit = m.SW(o + 0x24);
            best = o;
        }
    }
    if (best) {
        if (m.W(best)) KeyOff(m.W(best), false);   // 0x0055a340(obj, 0) -> 0x0055a1a8
        m.WW(best, 0);
        start(best);
    }
    return best;
}

void Driver::OneShotInit(uint32_t o, uint32_t slot, uint32_t prog, uint32_t, uint32_t autoFree) {
    m.WW(o + 4, slot);
    m.WW(o, 0);
    const uint32_t p = MusicProgram(slot, prog);
    m.WW(o + 0x10, autoFree);
    m.WW(o + 0x14, 2);
    m.WW(o + 0xc, p ? p + 8 : 0);
    m.WW(o + 8, p);
}

void Driver::OneShotSetParams(uint32_t o, const uint32_t w[6]) {
    for (uint32_t i = 0; i < 6; ++i) m.WW(o + 0x1c + 4 * i, w[i]);
    m.WW(o + 0x14, 3);
}

void Driver::OneShotStop(uint32_t o, uint32_t hard) {   // 0x0055a258 = 0x0055a340 + 0x00559e88
    if (m.W(o)) KeyOff(m.W(o), hard != 0);
    m.WW(o, 0);
    m.WW(o + 0x14, 0);
    m.WW(o + 0x18, 0xffffffffu);
    for (uint32_t off : {0u, 4u, 8u, 0xcu, 0x10u}) m.WW(o + off, 0);
}

void Driver::OneShotTick(uint32_t o) {
    if (m.W(o + 0x14) != 3) return;
    uint32_t v = m.W(o);
    if (v == 0) {
        if (m.W(o + 8) == 0 || m.W(o + 0xc) == 0) return;
        Query q;
        QueryInit(&q, m.D(kAllVoices));
        v = AllocPriority(q, m.SW(o + 0x24));
        m.WW(o, v);
        if (v == 0) return;
        m.WW(v + 0x10, o);
        m.WW(v + 0x3c, m.W(o + 0x18));
        m.WW(v + 0x30, 5);
        m.WW(v + 0x34, m.W(o + 0x24));
        const uint32_t split = m.W(o + 0xc), prog = m.W(o + 8);
        if (m.B(split + 4) & 0x80) m.WB(v + 0x25, 1);
        if (m.B(split + 4) & 0x20) {
            LfoRate(v, 10);
            LfoDepth(v, 127);
        }
        m.WW(v + 0x38, m.W(o + 4));
        m.WW(v + 0x7c, 0x3c0);
        m.WW(v + 0x78, static_cast<uint32_t>(m.B(split + 2)) << 4);
        m.WW(v + 0x80, static_cast<uint32_t>(static_cast<int32_t>(m.SB(split + 3))));
        m.WB(v + 0x20, 1);
        m.WW(v + 0x8c, SampleAddress(m.W(o + 4), split));
        m.WB(v + 0x2a, 1);
        m.WB(v + 0x2d, 1);
        m.WH(v + 0x92, m.H(split + 8));
        m.WB(v + 0x2e, 1);
        m.WH(v + 0x94, m.H(split + 10));
        const uint32_t lfo = (m.B(split + 4) & 0x40) ? m.B(prog + 5) : m.B(split + 15);
        if (lfo != 0x7f) {
            const uint32_t t = LfoTable(m.W(o + 4), lfo);
            if (t) m.WW(v + 0xcc, t);
        }
        if (m.B(split + 4) & 0x10) {
            m.WB(v + 0x20, 1);
            m.WW(v + 0x84, m.B(prog + 4));
        } else {
            m.WB(v + 0x20, 1);
            m.WW(v + 0x84, m.B(split + 14));
        }
        m.WB(v + 0x1f, 1);
        m.WW(v + 0x54, static_cast<uint32_t>(Mul(m.B(prog + 1), m.B(split + 12))));
        m.WB(v + 0x1f, 1);
        m.WW(v + 0x70, m.B(split + 13));
        KeyOn(v);
    }
    m.WH(v + 0x64, m.W(o + 0x1c));
    m.WH(v + 0x66, m.W(o + 0x20));
    m.WB(v + 0x1f, 1);
    m.WW(v + 0x34, m.W(o + 0x24));
    m.WB(v + 0x2c, 1);
    m.WW(v + 0x74, m.W(o + 0x28));
    m.WB(v + 0x1f, 1);
    m.WW(v + 0x68, m.W(o + 0x2c));
    // reverb: the whole flags byte (not bit 7) decides, unless the caller overrides with +0x30
    m.WB(v + 0x25, (m.B(m.W(o + 0xc) + 4) != 0 && m.W(o + 0x30) == 0) ? 1 : 0);
}

void Driver::OneShotTickAll() {
    for (uint32_t i = 0; i < 48; ++i) OneShotTick(kOneShots + i * 0x34);
}

// ---------------------------------------------------------------------------------------------- engine players

void Driver::EngnRelocate(uint32_t h, uint32_t spu) {
    const uint32_t d = h - m.W(h + 4);
    m.WW(h + 4, h);
    m.WW(h + 0x14, m.W(h + 0x14) + d);
    for (uint32_t k = 0; k < 2; ++k)
        if (m.W(h + 0x1c + 8 * k) != 0) m.WW(h + 0x1c + 8 * k, m.W(h + 0x1c + 8 * k) + d);
    if (spu) {
        const uint32_t old = m.W(h + 0xc);
        m.WW(h + 0xc, spu);
        for (uint32_t k = 0; k < 2; ++k) {
            const int32_t n = m.SW(h + 0x18 + 8 * k);
            uint32_t e = m.W(h + 0x1c + 8 * k);
            for (int32_t i = 0; i < n; ++i, e += 0x10) m.WW(e + 0xc, m.W(e + 0xc) + (spu - old));
        }
    }
}

namespace {
void PlayerDefaults(SdMem& m, uint32_t p, uint32_t prio) {   // 0x005593f8
    m.WW(p + 0x3c, prio);
    m.WW(p + 0x40, 0x1000);
    m.WW(p + 0x44, 0x3fff);
    m.WW(p + 0x48, 200);
    m.WW(p + 0x50, 0);
    m.WH(p + 0x4c, 0);
    m.WH(p + 0x4e, 0);
}
} // namespace

uint32_t Driver::EnginePlayerAlloc() {
    for (uint32_t i = 0; i < 24; ++i) {
        const uint32_t p = kEnginePlayers + i * 0x58;
        if (m.W(p + 0x54) == 0) {
            m.WW(p + 0x54, 1);
            PlayerDefaults(m, p, 0);
            return p;
        }
    }
    return 0;
}

void Driver::EnginePlayerInit(uint32_t p, uint32_t h, uint32_t table, int32_t prio) {
    const uint32_t t = h + table * 8 + 0x10;
    m.WW(p + 0x34, m.W(t + 8));
    m.WW(p + 0x30, m.W(t + 0xc));
    for (uint32_t k = 0; k < 2; ++k) {
        m.WW(p + k * 0x18, 0);
        m.WW(p + 8 + k * 0x18, 0xffffffffu);
        m.WW(p + 4 + k * 0x18, 0xffffffffu);
    }
    m.WW(p + 0x38, NextSeqId(kMgr));
    PlayerDefaults(m, p, static_cast<uint32_t>(prio));
}

void Driver::EnginePlayerStart(uint32_t p) { m.WW(p + 0x54, 2); }

void Driver::EnginePlayerStop(uint32_t p) {
    for (uint32_t k = 0; k < 2; ++k)
        if (m.W(p + k * 0x18)) {
            KeyOff(m.W(p + k * 0x18), false);
            m.WW(p + k * 0x18, 0);
        }
    m.WW(p + 0x54, 0);
}

namespace {
// The engine player (engine_sound.cpp, bit-exact rows engine_*) on this voice manager: allocation 0x0055d0b0 with
// the all-voices mask, key-on 0x0055d6d0, key-off 0x0055d688(v, 0); the voice fields the tick writes go to the
// arena before anything else reads them.
class ArenaEngineHost : public EngineVoiceHost {
public:
    ArenaEngineHost(Driver& d, SdMem& m) : d_(d), m_(m) {}
    struct Rec {
        uint32_t v = 0;
        EngineVoice e;
        bool full = false;
    };
    std::vector<Rec> recs;
    void Flush() {
        for (Rec& r : recs) {
            const EngineVoice& e = r.e;
            const uint32_t v = r.v;
            if (r.full) {
                m_.WW(v + 0x10, e.owner);
                m_.WW(v + 0x30, e.w30);
                m_.WH(v + 0x92, e.h92);
                m_.WW(v + 0x3c, e.w3c);
                m_.WH(v + 0x94, e.h94);
                m_.WW(v + 0x44, e.slot);
                m_.WB(v + 0x2d, e.b2d);
                m_.WB(v + 0x2e, e.b2e);
                m_.WB(v + 0x2a, e.b2a);
                m_.WW(v + 0x8c, e.address);
            }
            m_.WB(v + 0x2c, e.b2c);
            m_.WH(v + 0x90, e.pitch);
            m_.WW(v + 0x74, e.pitchScale);
            m_.WH(v + 0x64, static_cast<uint16_t>(e.volumeLeft));
            m_.WH(v + 0x66, static_cast<uint16_t>(e.volumeRight));
            m_.WB(v + 0x1f, e.b1f);
            m_.WW(v + 0x34, e.priority);
            m_.WB(v + 0x25, e.b25);
        }
        recs.clear();
    }
    void KeyOff(uint32_t v) override {
        Flush();
        d_.KeyOff(v, false);
    }
    uint32_t Allocate(int32_t priority) override {
        Flush();
        Query q;
        d_.QueryInit(&q, m_.D(kAllVoices));
        const uint32_t v = d_.AllocPriority(q, priority);
        if (v) {
            recs.push_back({});
            recs.back().v = v;
            recs.back().full = true;
        }
        return v;
    }
    EngineVoice* Voice(uint32_t v) override {
        for (Rec& r : recs)
            if (r.v == v) return &r.e;
        recs.push_back({});
        recs.back().v = v;
        return &recs.back().e;
    }
    void KeyOn(uint32_t v) override {
        Flush();
        d_.KeyOn(v);
    }

private:
    Driver& d_;
    SdMem& m_;
};
} // namespace

void Driver::EngineTickAll() {
    for (uint32_t i = 0; i < 24; ++i) {
        const uint32_t pa = kEnginePlayers + i * 0x58;
        if (m.W(pa + 0x54) != 2) continue;
        EnginePlayer p;
        for (int k = 0; k < 2; ++k) {
            const uint32_t s = pa + static_cast<uint32_t>(k) * 0x18;
            p.slot[k].voice = m.W(s);
            p.slot[k].index = m.SW(s + 4);
            p.slot[k].previous = m.SW(s + 8);
            p.slot[k].volumeLeft = m.SH(s + 0xc);
            p.slot[k].volumeRight = m.SH(s + 0xe);
            p.slot[k].pitch = m.SW(s + 0x10);
            p.slot[k].address3 = m.W(s + 0x14);
        }
        std::vector<EngineEntry> entries(static_cast<size_t>(std::max(m.SW(pa + 0x34), 0)));
        for (size_t k = 0; k < entries.size(); ++k) {
            const uint32_t e = m.W(pa + 0x30) + static_cast<uint32_t>(k) * 16;
            entries[k] = {m.SH(e), m.SH(e + 2), m.SH(e + 4), m.SH(e + 6), m.W(e + 8), m.W(e + 12)};
        }
        p.entries = entries.data();
        p.count = m.SW(pa + 0x34);
        p.field38 = m.W(pa + 0x38);
        p.priority = m.SW(pa + 0x3c);
        p.pitchScale = m.SW(pa + 0x40);
        p.rpm = m.SW(pa + 0x48);
        p.masterLeft = m.SH(pa + 0x4c);
        p.masterRight = m.SH(pa + 0x4e);
        p.flag = m.W(pa + 0x50);
        p.self = pa;
        engineRelease = [&](uint32_t owner, uint32_t v) {   // a voice of this player stolen during the tick
            if (owner != pa) return;
            const uint32_t k = m.W(v + 0x44);
            if (k < 2 && p.slot[k].voice == v) p.slot[k].voice = 0;
        };
        ArenaEngineHost host(*this, m);
        EngineTick(p, host);
        host.Flush();
        engineRelease = nullptr;
        for (int k = 0; k < 2; ++k) {
            const uint32_t s = pa + static_cast<uint32_t>(k) * 0x18;
            m.WW(s, p.slot[k].voice);
            m.WW(s + 4, static_cast<uint32_t>(p.slot[k].index));
            m.WW(s + 8, static_cast<uint32_t>(p.slot[k].previous));
            m.WH(s + 0xc, static_cast<uint16_t>(p.slot[k].volumeLeft));
            m.WH(s + 0xe, static_cast<uint16_t>(p.slot[k].volumeRight));
            m.WW(s + 0x10, static_cast<uint32_t>(p.slot[k].pitch));
            m.WW(s + 0x14, p.slot[k].address3);
        }
    }
}

// ---------------------------------------------------------------------------------------------- music volume

int32_t Driver::MusicVolume(uint32_t vol, uint32_t sdvl, int32_t option) {
    const int32_t mode = m.SW(kMgr);   // 0x00462868
    uint32_t factor = 0x3f800000u;     // 0x00462db0(mode, 1)
    if (mode < 3 && sdvl != 0) factor = m.W(sdvl + static_cast<uint32_t>(Mul(m.SW(sdvl + 0x10), mode) + 1) * 4 + 0x14);
    uint32_t f20 = FMul(vol, factor);
    const uint32_t f0 = FMul(CvtSW(option), 0x3c000000u);
    f20 = FMul(f20, f0);
    f20 = FMul(f20, 0x467ffc00u);
    const int32_t v = CvtWS(f20);
    SetCategoryVolume(1, v, true);   // 0x0055c458(v, 1)
    return v;
}

} // namespace gt4::audio::sddrv
