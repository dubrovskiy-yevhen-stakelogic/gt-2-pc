#pragma once
// Shared machinery of the native race camera port (CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2;
// docs/research/game_shell.md section 6, "race camera"). The ports work on guest memory (GuestRam: EE RAM +
// scratchpad) and the native VU0 register image, transcribed from the R5900 code with EE FPU semantics (src/ee/fpu.h).
// Unsupported paths (code the oracle runs never reached, unported callees, unknown classes) throw CamRefusal; the
// entry point catches it and restores everything the port wrote (RAM journal, scratchpad and VU0 copies), so a
// refused call leaves no trace.
#include <cstdint>
#include <cstring>
#include <vector>

#include "ee/fpu.h"
#include "game/math/vu0_regs.h"
#include "game/physics/ai_guest.h"

namespace gt4::game::camera {

using gt4::game::physics::GuestRam;

struct CamRefusal {
    const char* why;
};

[[noreturn]] inline void Refuse(const char* why) { throw CamRefusal{why}; }

class Cam {
public:
    // tid: what GetThreadId returns for the calling thread (the race frame thread). vuData: VU0 data memory (4 KiB).
    Cam(const GuestRam& g, Vu0Regs& vu, uint8_t* vuData, uint32_t tid) : g_(g), vu_(vu), vuData_(vuData), tid_(tid) {}
    Cam(const Cam&) = delete;
    Cam& operator=(const Cam&) = delete;

    const GuestRam& g() const { return g_; }
    Vu0Regs& vu() { return vu_; }
    uint32_t tid() const { return tid_; }
    uint8_t* spr() const { return g_.spr; }
    uint8_t* vuData() const { return vuData_; }

    uint32_t L(uint32_t a) const { return g_.U32(a); }
    int32_t Ls(uint32_t a) const { return static_cast<int32_t>(g_.U32(a)); }
    uint8_t Lbu(uint32_t a) const { return g_.U8(a); }
    int8_t Lb(uint32_t a) const { return static_cast<int8_t>(g_.U8(a)); }
    uint16_t Lhu(uint32_t a) const { return g_.U16(a); }
    int16_t Lh(uint32_t a) const { return g_.S16(a); }
    uint64_t Ld(uint32_t a) const { return static_cast<uint64_t>(L(a)) | (static_cast<uint64_t>(L(a + 4)) << 32); }

    void S(uint32_t a, uint32_t v) { Journal(a); g_.SetU32(a, v); }
    void Sb(uint32_t a, uint8_t v) { Journal(a & ~3u); g_.SetU8(a, v); }
    void Sh(uint32_t a, uint16_t v) { Journal(a & ~3u); g_.SetU16(a, v); }
    void Sd(uint32_t a, uint64_t v) { S(a, static_cast<uint32_t>(v)); S(a + 4, static_cast<uint32_t>(v >> 32)); }
    // For calls into other native ports that write guest memory directly: journal [a, a + len) beforehand.
    void JournalRange(uint32_t a, uint32_t len) {
        for (uint32_t w = a & ~3u; w < a + len; w += 4) Journal(w);
    }

    // Rollback support: scratchpad and VU0 are copied whole at Begin, RAM words are journaled on first write.
    void Begin() {
        sprCopy_.assign(g_.spr, g_.spr + 16384);
        vuDataCopy_.assign(vuData_, vuData_ + 4096);
        vuCopy_ = vu_;
        journal_.clear();
    }
    void Rollback() {
        for (size_t i = journal_.size(); i-- > 0;) g_.SetU32(journal_[i].first, journal_[i].second);
        std::memcpy(g_.spr, sprCopy_.data(), sprCopy_.size());
        std::memcpy(vuData_, vuDataCopy_.data(), vuDataCopy_.size());
        vu_ = vuCopy_;
        journal_.clear();
    }

private:
    void Journal(uint32_t a) {
        if ((a >> 28) == 7) return;   // scratchpad: restored from the copy
        journal_.emplace_back(a, g_.U32(a));
    }
    const GuestRam& g_;
    Vu0Regs& vu_;
    uint8_t* vuData_;
    uint32_t tid_;
    std::vector<uint8_t> sprCopy_, vuDataCopy_;
    Vu0Regs vuCopy_;
    std::vector<std::pair<uint32_t, uint32_t>> journal_;
};

// EE FPU (COP1) operations on raw float patterns.
namespace fpu {
inline uint32_t Add(uint32_t a, uint32_t b) { return ee::FpuAdd(a, b, nullptr); }
inline uint32_t Sub(uint32_t a, uint32_t b) { return ee::FpuSub(a, b, nullptr); }
inline uint32_t Mul(uint32_t a, uint32_t b) { return ee::FpuMul(a, b, nullptr); }
inline uint32_t Div(uint32_t a, uint32_t b) { return ee::FpuDiv(a, b, nullptr); }
inline uint32_t Neg(uint32_t a) { return ee::FpuNeg(a); }
inline uint32_t Abs(uint32_t a) { return ee::FpuAbs(a); }
inline bool Lt(uint32_t a, uint32_t b) { return ee::FpuLt(a, b); }
inline bool Le(uint32_t a, uint32_t b) { return ee::FpuLe(a, b); }
inline bool Eq(uint32_t a, uint32_t b) { return ee::FpuEq(a, b); }
inline uint32_t CvtSW(int32_t v) { return ee::FpuCvtSW(static_cast<uint32_t>(v)); }
inline int32_t CvtWS(uint32_t a) { return static_cast<int32_t>(ee::FpuCvtWS(a)); }
constexpr uint32_t kZero = 0, kOne = 0x3f800000u, kHalf = 0x3f000000u;
constexpr uint32_t kSixtieth = 0x3c888888u;   // 1/60 as the code spells it (lui 0x3c88 / ori 0x8888)
} // namespace fpu

// GCC 2.x virtual call: entry at vtable + off = {int16 this delta, ..., +4 function}. Returns the function and the
// adjusted this.
struct VCall {
    uint32_t fn, self;
};
inline VCall Virtual(const Cam& c, uint32_t obj, uint32_t vtableField, uint32_t off) {
    const uint32_t vt = c.L(obj + vtableField);
    return {c.L(vt + off + 4), obj + static_cast<uint32_t>(static_cast<int32_t>(c.Lh(vt + off)))};
}

} // namespace gt4::game::camera
