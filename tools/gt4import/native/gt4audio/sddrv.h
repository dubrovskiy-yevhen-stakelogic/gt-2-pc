#pragma once
// SDDRV: native port of the EE-side sound driver of CORE.GT4 US 1.01 (voice manager at 0x006518c8, SqSequencer for
// Ssqt/Sssq songs, SeSequencer for INST SE sequences, per-voice pitch/volume/LFO/fades, and the SPU2 register block
// the driver sends to the IOP every tick). Ported function by function from our disassembly; every function carries
// the address it reproduces. docs/formats/audio.md section 10.
//
// State layout: the driver's records (voices 0xe0 bytes, sequencers 0x260 / 0x70 bytes, bank slots 0x18 bytes, the
// register block 2 x 0x1d0 bytes) are kept in an SdMem arena at the addresses the original uses, and the driver
// tables (pitch 0x00654738, pan 0x006c8ac0, voice mask 0x006c8bd0) are read from the user's CORE image into the same
// arena. This keeps the port comparable byte for byte with the original run in the oracle (gt4verify rows
// sddrv_song / sddrv_se). Floats use gt4::ee::Fpu* (decision D2).
//
// IOP boundary (not ported, the native runtime replaces it): the per-voice "still playing" halfwords the IOP returns
// at 0x00873dc4 (read by 0x0055e678) are written by the host (SetVoicePlaying); the register block 0x0055e6d0 sends
// is handed to the host as `block` after Tick().
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "gt4audio/core_image.h"

namespace gt4::audio::sddrv {

constexpr uint32_t kMgr = 0x006518c8u;        // voice manager
constexpr uint32_t kSlots = 0x00650438u;      // 8 bank slots x 0x18
constexpr uint32_t kRate = 0x00654730u;       // driver rate (float, 60.0)
constexpr uint32_t kLfoDiv = 0x00654734u;     // rate * 127 (int)
constexpr uint32_t kPitchTable = 0x00654738u; // 192 x u32
constexpr uint32_t kPanTable = 0x006c8ac0u;   // 128 x {u8 L, u8 R}
constexpr uint32_t kAllVoices = 0x006c8bd0u;  // u64 0x3fffffffffff (46 voices)
constexpr uint32_t kVoiceStatus = 0x00873dc4u;// IOP reply: u16 [2][0x1a]
constexpr uint32_t kSqVtable = 0x00689a90u, kSeVtable = 0x00689ab8u, kSeqVtable = 0x00689ae0u;
constexpr uint32_t kRegBlock = kMgr + 0x2ab0u, kRegBlockSize = 0x3a0u;
constexpr uint32_t kHeap = 0x01000000u, kHeapSize = 0x00800000u;
constexpr uint32_t kOneShots = 0x00650500u, kEnginePlayers = 0x0064fbf8u;

// Arena: [0x00640000, 0x00700000) (driver globals + tables, initialised from the CORE image), [0x00873000,
// 0x00874000) (IOP reply area) and a heap at 0x01000000 for banks, sequences and sequencer objects.
class SdMem {
public:
    SdMem();
    // Borrow a complete 32 MiB native guest image. Loading and the standalone bump allocator are unavailable.
    explicit SdMem(uint8_t* guestRam);
    bool LoadImage(const CoreImage& image, std::string* error);
    uint8_t* Ptr(uint32_t a);
    uint8_t B(uint32_t a) { return *Ptr(a); }
    int8_t SB(uint32_t a) { return static_cast<int8_t>(*Ptr(a)); }
    uint16_t H(uint32_t a);
    int16_t SH(uint32_t a) { return static_cast<int16_t>(H(a)); }
    uint32_t W(uint32_t a);
    int32_t SW(uint32_t a) { return static_cast<int32_t>(W(a)); }
    uint64_t D(uint32_t a);
    void WB(uint32_t a, uint32_t v) { *Ptr(a) = static_cast<uint8_t>(v); }
    void WH(uint32_t a, uint32_t v);
    void WW(uint32_t a, uint32_t v);
    void WD(uint32_t a, uint64_t v);
    uint32_t Alloc(uint32_t size, uint32_t align = 16);   // heap bump allocator
    void Write(uint32_t a, const void* src, size_t n);
    void Read(uint32_t a, void* dst, size_t n);
    bool bad = false;   // set on an access outside the arena (a port or data bug)

private:
    uint8_t* guestRam_ = nullptr;
    std::vector<uint8_t> data_, iop_, heap_;
    uint32_t heapTop_ = kHeap;
    uint8_t dummy_[8] = {};
};

struct Query {   // 0x0055cfe8 (on the original's stack)
    uint32_t mgr = kMgr;
    uint64_t mask = 0;
    int32_t type = 0;        // +0x10 vs voice +0x30   (cond 0x01)
    uint32_t flagsZero = 0;  // +0x14 vs voice +0x1a  (cond 0x02: (flags & z) == 0)
    uint32_t flagsSet = 0;   // +0x18                   (cond 0x04: (flags & s) == s)
    int32_t bank = 0;        // +0x1c vs voice +0x38   (cond 0x08)
    int32_t seqId = -1;      // +0x20 vs voice +0x3c   (cond 0x10)
    int32_t group = -1;      // +0x24 vs voice +0x40   (cond 0x20)
    int32_t chan = -1;       // +0x28 vs voice +0x44   (cond 0x40)
    int32_t key = -1;        // +0x2c vs voice +0x7c>>4 (cond 0x80)
    uint32_t cond = 0;       // +0x30
};

class Driver {
public:
    explicit Driver(SdMem& mem) : m(mem) {}
    SdMem& m;
    std::array<uint8_t, kRegBlockSize> block{};   // last block "sent" by Tick (0x0055e6d0)
    uint32_t blocksSent = 0;
    uint32_t unknownCallbacks = 0;                 // release callbacks of voice categories not ported
    std::function<void(uint32_t owner, uint32_t voice)> engineRelease;   // set while an engine player ticks
    std::function<void(uint32_t callback,uint32_t mode)> outputModeCallback; //explicit category callback boundary

    // --- setup (the game's init order) ---
    uint32_t SetRate(uint32_t rateBits);           // 0x0055c5f0
    void MgrInit();                                // 0x0055de50
    void SetOutputMode(uint32_t mode);             //0x0055c860, marks48 voices and notifies7 registered categories
    void SetCategoryVolume(int kind, int32_t volume, bool apply);   // 0x0055c928
    // 0x0055cc10: effect settings of a core {u32 x6} -> mgr + 8 + core * 0x24, dirty flag mgr + 4 + core * 0x24.
    // The game's music init (0x00460ed8) passes {1, 0, 4 (mode), 0x0fff0fff (depth L/R), 0, end address}.
    void SetEffect(uint32_t core, const uint32_t words[6]);
    void SetMasterVolume(uint32_t core, uint32_t volumes);   // 0x0055cb48: u16 L | u16 R << 16
    uint32_t SlotAlloc();                          // 0x00559cc8
    void BankAttach(uint32_t slot, uint32_t bankBase);   // 0x00559b60 (bankBase = INST + 0x20)
    void BankSetSpu(uint32_t slot, uint32_t spuBase);    // 0x00559c30
    void BankRelease(uint32_t slot);                // 0x00559c80 -> 0x00559918
    void SqCtor(uint32_t seq);                     // 0x0055b320
    void SeCtor(uint32_t seq);                     // 0x0055ad88
    void SeqParamsReset(uint32_t seq);              // 0x0055a748; deliberately retains +4
    void SequencePoolInit();                       // 0x0055c0b8, global pool 0x00650ec8
    uint32_t SePoolAlloc(int32_t priority = -1);    // 0x0055c488 -> 0x006113c8
    uint32_t SqPoolAlloc();                        // 0x0055c4a8 -> 0x006114c8; priority -2
    uint32_t SqCurrentSong(uint32_t seq);           // 0x0055bec0
    void SqStop(uint32_t seq,uint32_t hard);        // 0x0055bf18; clears pending-song flag
    void SqStart(uint32_t fadeBits, uint32_t seq, uint32_t slot, uint32_t ssqt, uint32_t song);   // 0x0055bdf0
    void SeStart(uint32_t seq, uint32_t slot, uint32_t group, uint32_t index);                   // 0x0055b1e0
    void SeqStop(uint32_t seq, uint32_t hard);     // vtable slot 3: 0x0055bb30 / 0x0055b250

    // --- per tick ---
    void Update(uint32_t seq);                     // 0x0055ab98
    void Tick();                                   // 0x0055df70 (0x0055d890 for every voice, then the block)
    void SetVoicePlaying(int voice, bool playing); // IOP reply halfword for 0x0055e678

    // --- ported internals (public for the verify rows) ---
    uint64_t Vlq(uint32_t seq);                    // 0x0055a810
    void SetTempo(uint32_t seq, uint32_t bpmBits); // 0x0055a858
    void InitTime(uint32_t seq, uint32_t data, uint32_t bank, uint32_t tpqnBits);   // 0x0055ad20
    void QueryInit(Query* q, uint64_t mask);       // 0x0055cfe8
    void ForEach(const Query& q, const std::function<void(uint32_t)>& fn, const std::function<void()>& post = {});   // 0x0055c9a0
    uint32_t Counter(uint32_t mgr);                // 0x0055c520
    uint32_t NextSeqId(uint32_t mgr);              // 0x0055c588
    uint32_t PopFree(uint32_t mgr, uint64_t mask); // 0x0055c758
    void PushFree(uint32_t mgr, uint32_t v);       // 0x0055c808
    void ReleaseToPool(uint32_t mgr, uint32_t v, bool push);   // 0x0055c648
    uint32_t Alloc(const Query& q);                // 0x0055d1c0
    uint32_t AllocPriority(const Query& q, int32_t priority);  // 0x0055d0b0
    uint32_t Steal(const Query& q, bool reset);    // 0x0055d148
    void VoiceRelease(uint32_t v, uint32_t mode);  // 0x0055d708
    void VoiceReset(uint32_t v, uint32_t type);    // 0x0055d778
    void KeyOff(uint32_t v, bool hard);            // 0x0055d688
    void KeyOn(uint32_t v);                        // 0x0055d6d0
    void LfoDepth(uint32_t v, int32_t d);          // 0x0055d5f0
    void LfoRate(uint32_t v, int32_t r);           // 0x0055d630
    void FadeSet(uint32_t f, int32_t ms, int32_t target, int32_t current);   // 0x0055d420
    bool FadeStep(uint32_t f, uint32_t value);     // 0x0055d470
    void VoiceParams(uint32_t v);                  // 0x0055d890
    void SetupVoice(uint32_t seq, uint32_t v, uint32_t chan, uint32_t key, uint32_t vel, uint32_t prog, uint32_t split);   // 0x0055a8b0
    void SqNoteOn(uint32_t seq, uint32_t chan, uint32_t key, uint32_t vel);   // 0x00611cf0
    void SeNoteOn(uint32_t seq, uint32_t prog, uint32_t key, uint32_t vel);   // 0x00611aa0
    void NoteOff(uint32_t seq, uint64_t mask, uint32_t chan, uint32_t key, bool single);   // 0x0055aa28
    uint32_t SampleAddress(uint32_t slot, uint32_t split);   // 0x005599d0
    uint32_t VelocityMap(uint32_t slot, uint32_t vel);       // 0x005599f8
    uint32_t LfoTable(uint32_t slot, uint32_t index);        // 0x00559a88
    uint32_t SeProgram(uint32_t slot, uint32_t prog);        // 0x00559ac0
    uint32_t MusicProgram(uint32_t slot, uint32_t prog);     // 0x00559b10
    uint32_t SeSequence(uint32_t slot, uint32_t group, uint32_t index);   // 0x00559a18

    // --- category registrations of the sound init 0x00559db0 (release callbacks + volumes) ---
    void RegisterCategories();   // 0x0055c2a8 (music/SE), 0x0055a4d8 (one-shot), 0x00559790 (engine)

    // --- SE one-shots (GTSE type 0): 48 objects of 0x34 bytes at kOneShots, ticked by 0x0055a430 ---
    void OneShotPoolInit();                                       // 0x0055a3d8
    uint32_t OneShotAlloc(int32_t priority);                      // 0x0055a5f0
    void OneShotInit(uint32_t obj, uint32_t slot, uint32_t prog, uint32_t unused, uint32_t autoFree);   // 0x0055a1f8
    void OneShotSetParams(uint32_t obj, const uint32_t words[6]); // 0x0055a2b8 {volL, volR, prio, pitch scale, pan, rev}
    void OneShotStop(uint32_t obj, uint32_t hard);                // 0x0055a258
    void OneShotTick(uint32_t obj);                               // 0x00559eb0
    void OneShotTickAll();                                        // 0x0055a430(0x00650500)

    // --- engine players (24 x 0x58 at kEnginePlayers) on this voice manager ---
    void EngnRelocate(uint32_t header, uint32_t spuBase);         // 0x005595c8
    uint32_t EnginePlayerAlloc();                                 // 0x00559808
    void EnginePlayerInit(uint32_t player, uint32_t header, uint32_t table, int32_t priority);   // 0x00559470
    void EnginePlayerStart(uint32_t player);                      // 0x00559330
    void EnginePlayerStop(uint32_t player);                       // 0x00559378
    void EngineTickAll();                                         // 0x005596f8 (0x00558fd8 per playing slot)

    // --- music category volume from the options (0x00461620) ---
    // volume (float bits) * SDVL[mode][1] * option/128 * 16383, truncated, applied to category 1 (0x0055c458).
    // sdvl = arena address of the loaded sdvol.dat (0 = no table: factor 1.0), option = options music volume.
    int32_t MusicVolume(uint32_t volumeBits, uint32_t sdvl, int32_t option);

private:
    bool Vf01(uint32_t seq);                       // 0x0055b360 / 0x0055adb8
    void Vf02(uint32_t seq);                       // 0x0055bc70 / 0x0055ab90
    void SqEvent(uint32_t seq, uint32_t status);   // dispatch 0x006c89f8
    void SeEvent(uint32_t seq, uint32_t status);   // dispatch 0x006c8978
    void SqCc(uint32_t seq);                       // 0x0055b528
    void SeCtl(uint32_t seq);                      // 0x0055af48
    void SeqBaseCtor(uint32_t seq);                // 0x0055a790
    void SqBegin(uint32_t seq, uint32_t slot, uint32_t song);   // 0x0055ba28
    void StopFade(uint32_t seq, uint32_t arg);     // 0x0055bf18
    uint32_t ToFloat(uint64_t v);                  // 0x0057f480
    void ApplySeqParams(uint32_t v, uint32_t seq); // 0x0055ab00
};

} // namespace gt4::audio::sddrv
