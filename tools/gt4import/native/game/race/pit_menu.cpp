// CORE.GT4 US 1.01, SHA-1 30031137ce494323816bb707b90d3ec0d07937d2. Transcribed from the disassembly.
#include "game/race/pit_menu.h"
#include "game/guest/bytes.h"
#include "game/physics/pit_stop.h"
#include "game/specdb_guest/specdb_guest.h"
#include "game/strobe/asset.h"
#include "game/strobe/construct.h"
#include "ee/fpu.h"
#include <cstdio>
#include <stdexcept>
#include <string>

namespace gt4::game::race {
namespace {
constexpr uint32_t kSpecStorage = 0x006235a8u;
constexpr uint32_t kNoText = 0x00621c94u; // word holding the empty item text
constexpr uint32_t kTextPage = 0x00621888u;

[[noreturn]] void Refuse(uint32_t address, const std::string &what) {
    char at[16];
    std::snprintf(at, sizeof at, "0x%08x", address);
    throw std::logic_error(std::string("Pit menu ") + at + ": " + what);
}
uint64_t U64(const GuestRam &ram, uint32_t a) { return ram.U32(a) | (static_cast<uint64_t>(ram.U32(a + 4)) << 32); }
void W64(const GuestRam &ram, uint32_t a, uint64_t v) {
    ram.W32(a, static_cast<uint32_t>(v));
    ram.W32(a + 4, static_cast<uint32_t>(v >> 32));
}
physics::GuestRam Whole(const GuestRam &ram, uint32_t address) {
    if (ram.origin || ram.base2 || ram.size != 0x02000000u)
        Refuse(address, "needs the full 32 MiB guest image");
    return physics::GuestRam{ram.base, nullptr};
}
std::string Text(const GuestRam &ram, uint32_t a, uint32_t function) {
    std::string s;
    for (uint32_t n = 0; n < 256; ++n) {
        const uint8_t c = ram.U8(a + n);
        if (!c)
            return s;
        s.push_back(static_cast<char>(c));
    }
    Refuse(function, "guest string longer than 255 bytes");
}
void PutText(const GuestRam &ram, uint32_t a, const std::string &s) {
    ram.WBlock(a, s.c_str(), static_cast<uint32_t>(s.size() + 1));
}
bool Same(const GuestRam &ram, uint32_t a, uint32_t b) { // 0x0057f238 == 0
    for (uint32_t n = 0;; ++n) {
        if (ram.U8(a + n) != ram.U8(b + n))
            return false;
        if (!ram.U8(a + n))
            return true;
    }
}
// 0x003aeae8 -> 0x00485ff0(0x00621880, *(0x00621888), key).
uint32_t Localize(const GuestRam &ram, uint32_t key) {
    const uint32_t page = ram.U32(kTextPage);
    return page ? strobe::TextTableLookup(ram, page, key) : 0;
}
// 0x003dcf88: localized key, or the key itself.
uint32_t LocalizeOrKey(const GuestRam &ram, uint32_t key) {
    const uint32_t text = Localize(ram, key);
    return text ? text : key;
}
// 0x003dcf10: FTIRE 0, RTIRE 1, FEED 2, other 3.
uint32_t ItemKind(const GuestRam &ram, uint32_t text) {
    if (Same(ram, text, 0x6a3560))
        return 0;
    if (Same(ram, text, 0x6a3568))
        return 1;
    return Same(ram, text, 0x6a3570) ? 2u : 3u;
}
uint32_t MaskWord(uint32_t list, bool rear, int32_t bit) { // (list +8 or +0x54) + (bit >> 5) * 4 + 0x40
    return list + (rear ? 0x94u : 0x48u) + static_cast<uint32_t>(bit >> 5) * 4u;
}
uint32_t MaskBit(int32_t bit) { return 1u << (static_cast<uint32_t>(bit) & 31u); }
// 0x0043f3a8(garage, 25 / 26, i): owned-part bit (0x0043f270 base 64 / 77, 0x0043f4a8 garage +0x494 bitmap).
bool PartOwned(const GuestRam &ram, uint32_t garage, bool rear, int32_t i) {
    const int32_t bit = (rear ? 77 : 64) + i;
    const uint32_t byte = ram.U8(garage + 0x494 + static_cast<uint32_t>(bit >> 3));
    return ((byte >> (static_cast<uint32_t>(bit) & 7u)) & 1u) != 0;
}
// Race virtual through the vtable at race +100. Leaf targets of RaceArcade are inlined; others go to ext.
uint32_t RaceVirtual(const GuestRam &ram, uint32_t race, uint32_t slot, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t at = ram.U32(race + 100) + slot;
    const uint32_t self = race + static_cast<uint32_t>(static_cast<int32_t>(ram.S16(at)));
    const uint32_t function = ram.U32(at + 4);
    if (function == 0x38a3a8) // RaceBase vf98: player 0
        return 0;
    if (function == 0x5f6980) // race mode word +0xd68
        return ram.U32(self + 0xd68);
    return ext.InvokeAt(sp, function, {self});
}
// 0x003d3208 / 0x003d3228 / 0x003d3248 over the six crew slots (0x003d3080 / 0x003d30d0 / 0x003d3120).
void CrewMark(const GuestRam &ram, uint32_t crew, uint32_t first, uint32_t second) {
    for (uint32_t i = 0; i < 6; ++i) {
        ram.W32(crew + i * 0x8d0 + first, 1);
        if (second)
            ram.W32(crew + i * 0x8d0 + second, 1);
    }
}
// 0x00472de8: texture settings block and font object +0x2c = 1.
void TextureSettings(const GuestRam &ram, uint32_t settings) {
    for (uint32_t off = 0; off <= 0x14; off += 4)
        ram.W32(settings + off, 0);
    ram.W32(settings + 0x18, 1);
    ram.W32(settings + 0x1c, 0);
    ram.W32(settings + 0x20, 2);
    ram.W32(settings + 0x24, 128);
    const uint32_t font = ram.U32(0x624980);
    if (!font)
        Refuse(0x472de8, "font object 0x00624980 is not built");
    ram.W32(font + 0x2c, 1);
}
// 0x004741b0(asset, settings) -> 0x004790e8 per texture definition (asset +0xb0 table of 16-byte records).
void AssetTextures(const GuestRam &ram, uint32_t asset, uint32_t settings, uint32_t sp,
                   strobe::PropertyExternals &ext) {
    const uint32_t table = asset + 0xb0, frame = sp - 48;
    for (int32_t i = 0; i < ram.S32(table + 4); ++i) {
        const uint32_t record = ram.U32(table) + 16u * static_cast<uint32_t>(i);
        if (!ram.U32(record + 12))
            ram.W32(record + 12,
                    ext.InvokeAt(frame - 16, 0x473718, {settings, ram.U32(record), ram.U32(record + 4)}));
    }
}
// 0x003ec2b8(result, name, common): "menu/<common | language>/<name>" through 0x004ae230(result, path, 1).
void StrobeFileLoad(const GuestRam &ram, uint32_t result, uint32_t name, uint32_t common, uint32_t sp,
                    strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 96;
    if (!common)
        Refuse(0x48eda0, "language directory name not ported");
    PutText(ram, frame, "menu/" + Text(ram, 0x6a3ce0, 0x3ec2b8) + "/" + Text(ram, name, 0x3ec2b8));
    ext.InvokeAt(frame, 0x4ae230, {result, frame, 1});
}
} // namespace

uint32_t CarPitMenuOptions(const GuestRam &ram, uint32_t car) {
    const uint32_t flipped = ram.U16(car + 0x5bc) ^ 1u, next = flipped | 0x10u;
    if (flipped & 1u)
        return 0;
    ram.W16(car + 0x5bc, static_cast<uint16_t>(next));
    uint32_t options = (next & 4u) ? 7u : 1u;
    options |= next & 8u;
    if (ram.S8(car + 0x56a) == 1)
        options |= 0x10u;
    return options;
}
uint32_t CarPitWorkDone(const GuestRam &ram, uint32_t car) {
    if (!(ram.U8(car + 0x5b5) & 0x10))
        return 1;
    return ram.S16(car + 0x750) == 1 ? 1u : 0u;
}
void CarPitMenuDone(const GuestRam &ram, uint32_t car) {
    ram.W16(car + 0x750, ram.S16(car + 0x750) > 0 ? uint16_t{0} : uint16_t{0xffff});
}
uint32_t OrganizationPitFlag(const GuestRam &ram, uint32_t organization) { return ram.U32(organization + 0x970); }

int32_t PitTyreClass(uint32_t category) {
    if (category >= 13)
        return -1;
    return category <= 5 ? 0 : category <= 10 ? 1 : category == 11 ? 2 : 3;
}
int32_t PitTyreCategory(const GuestRam &ram, uint32_t info, bool front, uint32_t sp) {
    const uint32_t function = front ? 0x4462e0u : 0x446320u;
    const uint64_t key = U64(ram, info + (front ? 0x60u : 0x68u));
    if (key == ~0ull)
        return -1;
    const physics::GuestRam g = Whole(ram, function);
    const uint32_t table =
        specdb_guest::SpecTable(g, kSpecStorage, static_cast<int32_t>(static_cast<int64_t>(key) >> 32));
    if (!table)
        Refuse(function, "SpecDB table not loaded (0x00443ed0 would read a stack residue)");
    if (!specdb_guest::SpecLockFree(g, table))
        Refuse(function, "SpecDB row cache is locked");
    const uint32_t row = sp - 80, byte = front ? 58u : 56u;
    const uint32_t size = specdb_guest::SpecLookupKey(g, kSpecStorage, key, row);
    if (size <= byte)
        Refuse(function, "SpecDB tyre row absent or short (the original reads a stack residue)");
    return ram.U8(row + byte);
}
void PitPartsClose(const GuestRam &ram, uint32_t parts, strobe::PropertyExternals &ext) {
    W64(ram, parts, ~0ull);
    ext.Call(0x575da0, {ram.U32(parts + 8)});
    ram.W32(parts + 8, 0);
    ram.W32(parts + 12, 0);
}
uint32_t PitPartsOpen(const GuestRam &ram, uint32_t parts, uint64_t key, uint32_t sp, strobe::PropertyExternals &ext) {
    if (static_cast<int64_t>(key) >> 32 == 0x26)
        return 0;
    if (key == U64(ram, parts))
        return 1;
    const uint32_t frame = sp - 112, directory = 0x6235b0;
    const std::string prefix = Text(ram, directory, 0x449e10);
    const uint32_t length = static_cast<uint32_t>(prefix.size());
    const uint32_t path = frame - (((length + 37u) >> 4) << 4); // alloca of 0x00449e10
    char name[24];
    std::snprintf(name, sizeof name, "%016llX", static_cast<unsigned long long>(key)); // 0x005a5a30 "%016lX"
    PutText(ram, path, prefix + "CARS/" + name);
    PitPartsClose(ram, parts, ext);
    ext.InvokeAt(path, 0x4ae230, {frame, path, 1});
    if (ram.U32(frame) == 9)
        return 0;
    W64(ram, parts, key);
    ram.W32(parts + 8, ram.U32(frame + 16));
    ram.W32(parts + 12, ram.U32(frame + 8));
    return 1;
}
void PitItemsReset(const GuestRam &ram, uint32_t list) {
    for (const uint32_t off : {0u, 0x44u, 0x48u, 0x90u, 0x4cu, 0x94u, 0xa8u})
        ram.W32(list + off, 0);
    const uint32_t parts = list + 0xb0; // 0x00449d58
    W64(ram, parts, ~0ull);
    ram.W32(parts + 16, 0x688338);   // lui 0x69 / addiu -0x7cc8 (0x00449d58): SPEC_DATABASE::PartsInformation
    ram.W32(parts + 12, 0);
    ram.W32(parts + 8, 0);
}
void PitItemsBuild(const GuestRam &ram, uint32_t list, uint32_t info, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 80;
    for (const uint32_t off : {0u, 0x44u, 0x48u, 0x90u, 0x4cu, 0x94u})
        ram.W32(list + off, 0);
    const int32_t front = PitTyreCategory(ram, info, true, frame);
    const int32_t rear = PitTyreCategory(ram, info, false, frame);
    const auto fill = [&](int32_t category, bool isRear) {
        const int32_t wanted = PitTyreClass(static_cast<uint32_t>(category));
        const uint32_t count = list + (isRear ? 0x90u : 0x44u);
        for (int32_t i = 0; i < 13; ++i) {
            if (PitTyreClass(static_cast<uint32_t>(i)) != wanted)
                continue;
            const uint32_t word = MaskWord(list, isRear, i), bit = MaskBit(i), value = ram.U32(word);
            if (value & bit)
                continue;
            ram.W32(word, value | bit);
            ram.W32(count, ram.U32(count) + 1);
        }
    };
    fill(front, false);
    fill(rear, true);
    if (ram.U32(list + 0xa8))
        return;
    PitPartsOpen(ram, list + 0xb0, U64(ram, info), frame, ext); // 0x004454c0 = info +0 key
    ram.W32(list + 0xa8, 1);
    W64(ram, list + 0x98, U64(ram, info + 0x60));
    W64(ram, list + 0xa0, U64(ram, info + 0x68));
}
void PitItemsOwned(const GuestRam &ram, uint32_t list, uint32_t info, uint32_t garage, uint32_t sp,
                   strobe::PropertyExternals &) {
    if (!garage)
        return;
    const uint32_t frame = sp - 80;
    const int32_t front = PitTyreCategory(ram, info, true, frame);
    const int32_t rear = PitTyreCategory(ram, info, false, frame);
    const auto prune = [&](int32_t keep, bool isRear) {
        const uint32_t count = list + (isRear ? 0x90u : 0x44u);
        for (int32_t i = 0; i < 13; ++i) {
            if (i == keep || PartOwned(ram, garage, isRear, i))
                continue;
            const uint32_t word = MaskWord(list, isRear, i), bit = MaskBit(i), value = ram.U32(word);
            if (!(value & bit))
                continue;
            ram.W32(word, value & ~bit);
            ram.W32(count, ram.U32(count) - 1);
        }
    };
    prune(front, false);
    prune(rear, true);
}
void PitItemsRelease(const GuestRam &ram, uint32_t list, strobe::PropertyExternals &ext) {
    PitPartsClose(ram, list + 0xb0, ext);
    ram.W32(list + 0xa8, 0);
}
int32_t PitItemAt(const GuestRam &ram, uint32_t list, int32_t rank, bool rear) {
    int32_t seen = 0;
    for (int32_t i = 0; i < 13; ++i) {
        if (ram.U32(MaskWord(list, rear, i)) & MaskBit(i))
            ++seen;
        if (rank < seen)
            return i;
    }
    return -1;
}
int32_t PitItemRank(const GuestRam &ram, uint32_t list, int32_t category, bool rear) {
    if (!(ram.U32(MaskWord(list, rear, category)) & MaskBit(category)))
        return -1;
    int32_t rank = 0;
    for (int32_t i = 0; i < category; ++i)
        if (ram.U32(MaskWord(list, rear, i)) & MaskBit(i))
            ++rank;
    return rank;
}
uint32_t PitItemName(const GuestRam &ram, uint32_t list, int32_t rank, bool rear, uint32_t sp) {
    const int32_t index = PitItemAt(ram, list, rank, rear);
    if (index < 0)
        return 0;
    const uint32_t buffer = sp - 32;
    char name[16];
    std::snprintf(name, sizeof name, "Tire_%02d", index % 13); // 0x00407a40 -> 0x0057da20
    PutText(ram, buffer, name);
    return Localize(ram, buffer);
}

void PitMenuConstruct(const GuestRam &ram, uint32_t menu) {
    ram.W32(menu, 0);
    ram.W32(menu + 4, 0);
    ram.W32(menu + 8, 0);
    PitItemsReset(ram, menu + 0x10);
    for (const uint32_t off : {0xd8u, 0x100u, 0xdcu, 0xe0u, 0xe4u, 0xe8u, 0xecu, 0xfcu})
        ram.W32(menu + off, 0);
}
void PitMenuLoad(const GuestRam &ram, uint32_t menu, uint32_t stack, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 112;
    ram.W32(menu + 8, stack);
    if (ram.U32(menu) || ram.U32(menu + 4))
        return;
    StrobeFileLoad(ram, frame, 0x6a3610, 1, frame, ext);
    const uint32_t asset = ram.U32(frame + 16);
    ram.W32(menu, asset);
    ext.InvokeAt(frame, 0x473cc0, {asset});
    ext.InvokeAt(frame, 0x3ebe80, {ram.U32(menu)});
    TextureSettings(ram, frame + 32);
    AssetTextures(ram, ram.U32(menu), frame + 32, frame, ext);
}
void PitMenuStart(const GuestRam &ram, uint32_t menu, uint32_t entry, uint32_t flag, uint32_t sp,
                  strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 48, info = entry + 32, list = menu + 16;
    ram.W32(menu + 0xd8, entry);
    ram.W32(menu + 0xe0, 0);
    ram.W32(menu + 0xdc, 0);
    ram.W32(menu + 0xe4, 0);
    PitItemsBuild(ram, list, info, frame, ext);
    if (flag)
        PitItemsOwned(ram, list, info, ram.U32(0x622f4c) + 0x13938u, frame, ext);
    ram.W32(menu + 0xf0, static_cast<uint32_t>(PitItemRank(ram, list, PitTyreCategory(ram, info, true, frame), false)));
    ram.W32(menu + 0xf4, static_cast<uint32_t>(PitItemRank(ram, list, PitTyreCategory(ram, info, false, frame), true)));
    if (ram.S32(menu + 0xf0) < 0)
        ram.W32(menu + 0xf0, ram.U32(list + 0x44));
    if (ram.S32(menu + 0xf4) < 0)
        ram.W32(menu + 0xf4, ram.U32(menu + 0xa0));
    ram.W32(menu + 0xf8, 1);
    const uint32_t asset = ram.U32(menu);
    if (!asset)
        return;
    const uint32_t runtime = ext.Allocate(16, 0x19c); // 0x005c1498 -> 0x00575dc8 success path
    if (!runtime)
        Refuse(0x5c1498, "allocation failed (new-handler loop not ported)");
    strobe::RuntimeConstruct(ram, runtime, asset, 0, ram.U32(menu + 8), frame, ext);
    ram.W32(menu + 4, runtime);
    ram.W32(runtime + 0x34, menu); // 0x00475d78
    ram.W32(runtime + 0x30, 0x3dcc28);
    ram.W32(ram.U32(menu + 4) + 0x10, 1);
    const uint32_t active = ram.U32(menu + 4);
    ram.W32(active + 0x18, 1);
    ram.W32(active + 0x14, 0);
}
void PitMenuStop(const GuestRam &ram, uint32_t menu, uint32_t sp, strobe::PropertyExternals &ext) {
    if (const uint32_t runtime = ram.U32(menu + 4))
        strobe::RuntimeDestroy(ram, runtime, sp - 48, ext);
    ram.W32(menu + 4, 0);
    PitItemsRelease(ram, menu + 16, ext);
}
void PitMenuSelect(const GuestRam &ram, uint32_t race, uint32_t menu, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 48;
    if (ram.U32(race + 0xcd0))
        return;
    if (const uint32_t old = ram.U32(race + 0xe40c))
        PitMenuStop(ram, old, frame, ext);
    ram.W32(race + 0xe40c, menu);
    if (!menu)
        return;
    const uint32_t organization = ram.U32(race + 0x6c);
    const uint32_t player = RaceVirtual(ram, race, 0x310, frame, ext);
    const uint32_t entry = ram.U32(ram.U32(ram.U32(organization + 0x60) + 8) + player * 4);
    const uint32_t mode = RaceVirtual(ram, race, 0x2f8, frame, ext);
    ram.W32(frame, mode);
    const uint32_t flag = static_cast<int32_t>(mode) >= 3 && static_cast<int32_t>(mode) < 19 ? 1u : 0u;
    PitMenuStart(ram, ram.U32(race + 0xe40c), entry, flag, frame, ext);
}
void PitMenuOpen(const GuestRam &ram, uint32_t menu, uint32_t tyre, uint32_t fuel, uint32_t organizationFlag,
                 uint32_t sp, strobe::PropertyExternals &ext) {
    if (ram.U32(menu + 0xdc))
        return;
    ram.W32(menu + 0xec, fuel);
    ram.W32(menu + 0x100, organizationFlag);
    ram.W32(menu + 0xe4, 0);
    ram.W32(menu + 0xe8, tyre);
    if (!tyre) {
        ram.W32(menu + 0xf0, ram.U32(menu + 0x54));
        ram.W32(menu + 0xf4, ram.U32(menu + 0xa0));
    }
    ram.W32(menu + 0xf8, ram.U32(menu + 0xec) ? 1u : 0u);
    const uint32_t runtime = ram.U32(menu + 4);
    ram.W32(menu + 0xe0, 1);
    ram.W32(menu + 0xdc, 1);
    if (runtime && ram.U32(menu + 8))
        ext.InvokeAt(sp - 16, 0x4751d0, {runtime, 0});
}
void PitMenuClose(const GuestRam &ram, uint32_t menu) {
    ram.W32(menu + 0xe4, 0);
    ram.W32(menu + 0xdc, 0);
    ram.W32(menu + 0xe0, 0);
}
void PitMenuTick(const GuestRam &ram, uint32_t menu, uint32_t controller, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 32;
    if (!ram.U32(menu + 0xdc))
        return;
    if (const uint32_t runtime = ram.U32(menu + 4))
        ext.InvokeAt(frame, 0x475488, {runtime, 0x3c888888}); // raw f12 = 1/60
    uint32_t input = 0;
    if (const uint32_t stack = ram.U32(menu + 8))
        input = ext.InvokeAt(frame, 0x3ebf40, {stack, ram.U32(menu + 4), controller});
    uint32_t done = ram.U32(menu + 0xe4);
    if (ram.U32(menu + 0xdc) && !done && input) {
        CarPitMenuDone(ram, ram.U32(ram.U32(menu + 0xd8) + 0x18));
        done = ram.U32(menu + 0xe4);
    }
    ram.W32(menu + 0xe4, done != 0 || input != 0 ? 1u : 0u);
}
uint32_t PitMenuCommand(const GuestRam &ram, uint32_t output, uint32_t menu, uint32_t method, uint32_t argc,
                        uint32_t stack, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 80, name = ram.U32(method), length = ram.U32(name - 16), list = menu + 16;
    const auto prefix = [&](uint32_t literal) { // 0x005fbdd0(method, literal, 0, strlen) == 0
        uint32_t n = 0;
        while (ram.U8(literal + n)) {
            if (n >= length || ram.U8(name + n) != ram.U8(literal + n))
                return false;
            ++n;
        }
        return true;
    };
    const auto top = [&] { return ram.U32(stack + 8) - 8; };
    const auto text = [&] { return ext.InvokeAt(frame, 0x4772a8, {top()}); };
    const auto integer = [&] { return ee::FpuCvtWS(ext.InvokeAt(frame, 0x477460, {top()})); }; // trunc.w.s
    const auto pop = [&] { ext.InvokeAt(frame, 0x480f78, {stack}); };
    const auto finish = [&](uint32_t count) {
        ext.InvokeAt(frame, 0x480fa0, {stack, count});
        ram.W32(output, 1);
        return output;
    };
    const auto number = [&](uint32_t value) {
        ram.W32(output, 6);
        ram.W32(output + 4, ee::FpuCvtSW(value));
        return output;
    };
    if (prefix(0x6a3578)) { // PLAY_SOUND
        ext.InvokeAt(frame, 0x4857c8, {text()});
        return finish(argc);
    }
    if (prefix(0x6a3588)) { // PROGRESS
        ram.W32(menu + 0xe0, 0);
        return finish(argc);
    }
    if (prefix(0x6a3598)) { // EXIT
        const int32_t front = ram.S32(menu + 0xf0) < ram.S32(list + 0x44) ? PitItemAt(ram, list, ram.S32(menu + 0xf0), false)
                                                                           : -1; // 0x003dd6d8
        const int32_t rear = ram.S32(menu + 0xf4) < ram.S32(menu + 0xa0) ? PitItemAt(ram, list, ram.S32(menu + 0xf4), true)
                                                                          : -1; // 0x003dd720
        uint32_t mode = 255;
        if (ram.U32(menu + 0x100))
            mode = ram.U32(menu + 0xfc) ? 1u : 0u;
        const uint32_t car = ram.U32(ram.U32(menu + 0xd8) + 0x18);
        const GuestBytes bytes(&ram, [](const void *context, uint32_t address, uint32_t count) -> uint8_t * {
            const GuestRam &memory = *static_cast<const GuestRam *>(context);
            memory.Note(address, count);
            return memory.Ptr(address);
        });
        Whole(ram, 0x35bf08);
        PhysPitRequest(bytes, car, front < 0 ? uint8_t{255} : static_cast<uint8_t>(front),
                       rear < 0 ? uint8_t{255} : static_cast<uint8_t>(rear), static_cast<uint8_t>(ram.U32(menu + 0xf8)),
                       static_cast<uint8_t>(mode));
        if (bytes.missing())
            Refuse(0x35bf08, "pit request outside guest RAM");
        ram.W32(menu + 0xdc, 0);
        return finish(argc);
    }
    if (prefix(0x6a35a0)) { // ITEM
        const uint32_t kind = ItemKind(ram, text());
        pop();
        const uint32_t index = integer();
        ext.InvokeAt(frame, 0x480fa0, {stack, argc - 1});
        const uint32_t temporary = frame;
        ram.W32(temporary, 1);
        uint32_t value;
        if (kind == 0)
            value = !ram.U32(menu + 0xe8)                 ? ram.U32(kNoText)
                    : index == ram.U32(list + 0x44)       ? Localize(ram, 0x6a4368) // 0x00407d00 "Tire_NoChange"
                                                          : PitItemName(ram, list, static_cast<int32_t>(index), false, frame);
        else if (kind == 1)
            value = !ram.U32(menu + 0xe8)                 ? ram.U32(kNoText)
                    : index != ram.U32(menu + 0xa0)       ? PitItemName(ram, list, static_cast<int32_t>(index), true, frame)
                                                          : Localize(ram, 0x6a4368);
        else if (kind == 2)
            value = !ram.U32(menu + 0xec) ? ram.U32(kNoText) : LocalizeOrKey(ram, index == 1 ? 0x6a35b0u : 0x6a35b8u);
        else
            value = !ram.U32(menu + 0x100) ? ram.U32(kNoText) : LocalizeOrKey(ram, index == 1 ? 0x6a35c8u : 0x6a35d8u);
        ext.InvokeAt(frame, 0x476ae8, {temporary, value});
        ext.InvokeAt(frame, 0x476768, {output, temporary});
        ext.InvokeAt(frame, 0x4768c0, {temporary});
        return output;
    }
    if (prefix(0x6a35e8)) { // NITEM
        const uint32_t kind = ItemKind(ram, text());
        ext.InvokeAt(frame, 0x480fa0, {stack, argc});
        if (kind == 0)
            return number(ram.U32(menu + 0xe8) ? ram.U32(menu + 0x54) + 1 : 1);
        if (kind == 1)
            return number(ram.U32(menu + 0xe8) ? ram.U32(menu + 0xa0) + 1 : 1);
        if (kind == 2)
            return number(ram.U32(menu + 0xec) ? 2u : 1u);
        return number(ram.U32(menu + 0x100) ? 2u : 1u);
    }
    if (prefix(0x6a35f0)) { // DEFAULTVAL
        const uint32_t kind = ItemKind(ram, text());
        ext.InvokeAt(frame, 0x480fa0, {stack, argc});
        if (kind < 2)
            return number(ram.U32(menu + 0xf0 + 4 * kind));
        if (kind == 2)
            return number(ram.U32(menu + 0xf8) ? 1u : 0u);
        return number(ram.U32(menu + 0x100) && ram.U32(menu + 0xfc) ? 1u : 0u);
    }
    if (prefix(0x6a3600)) { // RETURNVAL
        const uint32_t which = integer();
        pop();
        const uint32_t value = integer();
        if (which < 2)
            ram.W32(menu + 0xf0 + 4 * which, value);
        else if (which == 2)
            ram.W32(menu + 0xf8, value ? 1u : 0u);
        else
            ram.W32(menu + 0xfc, value ? 1u : 0u);
        return finish(argc - 1);
    }
    return finish(argc);
}
void PitMenuFrame(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 48;
    if (!ram.U32(race + 0xe40c))
        return;
    const uint32_t player = RaceVirtual(ram, race, 0x310, frame, ext);
    const uint32_t car = ConductorEntry(ram.U32(race + 0x70), static_cast<int32_t>(player));
    const uint32_t options = CarPitMenuOptions(ram, car);
    if (options & 1u) {
        const uint32_t fuel = (options >> 3) & 1u, tyre = (options >> 1) & 1u;
        const uint32_t flag = OrganizationPitFlag(ram, ram.U32(race + 0x6c));
        const uint32_t mode = ram.U32(race + 0xcc8);
        ram.W32(ram.U32(race + 0xe40c) + 0xfc, mode == 1 || mode == 3 ? 1u : 0u);
        PitMenuOpen(ram, ram.U32(race + 0xe40c), tyre, fuel, flag, frame, ext);
        const uint32_t crew = race + 0x3628;
        if (!tyre) {
            CrewMark(ram, crew, 0x6d0, 0x558); // 0x003d3080
            CrewMark(ram, crew, 0x9c0, 0x848); // 0x003d30d0
        }
        if (!fuel)
            CrewMark(ram, crew, 0xb38, 0); // 0x003d3120
    }
    if (ram.U32(ram.U32(race + 0xe40c) + 0xdc) && CarPitWorkDone(ram, car))
        PitMenuClose(ram, ram.U32(race + 0xe40c));
    const uint32_t controller = RaceVirtual(ram, race, 0x230, frame, ext);
    PitMenuTick(ram, ram.U32(race + 0xe40c), controller, frame, ext);
}

void RefuelPromptConstruct(const GuestRam &ram, uint32_t prompt) {
    ram.W32(prompt + 16, 0xffffffffu);
    ram.W32(prompt, 0);
    ram.W32(prompt + 8, ram.U32(prompt + 8) & 0xffff0000u);
    ram.W32(prompt + 4, 0);
    ram.W32(prompt + 12, 0);
}

void RefuelPromptFrame(const GuestRam &ram, uint32_t race, uint32_t sp, strobe::PropertyExternals &ext) {
    const uint32_t frame = sp - 48;
    const uint32_t prompt = ram.U32(race + 0xe414);
    if (!prompt)
        return;
    const uint32_t player = RaceVirtual(ram, race, 0x310, frame, ext);
    const uint32_t car = ConductorEntry(ram.U32(race + 0x70), static_cast<int32_t>(player));
    const uint16_t work = static_cast<uint16_t>(ram.U32(car + 0x5bc) & 0xffffu);
    if (work & 0x20) { // 0x0035be10 -> 0x003babf8
        ram.W32(car + 0x5bc, (ram.U32(car + 0x5bc) & 0xffff0000u) | static_cast<uint16_t>(work ^ 0x20));
        if (ram.U8(prompt + 8) == 0)
            ram.W32(prompt + 8, (ram.U32(prompt + 8) & 0xffffff00u) | 1u);
    }
    if (ram.U8(prompt + 8) != 0) { // 0x0035beb0 -> 0x003bac20
        const uint32_t fl = ram.U32(car + 0x5bc);
        const bool refuel = (fl & 0x100u) && ((fl >> 16) & 0xffffu) - 90u < 556u;
        if (!refuel)
            ram.W32(prompt + 8, ram.U32(prompt + 8) & 0xffffff00u);
    }
    const uint32_t pad = RaceVirtual(ram, race, 0x230, frame, ext);
    if (ram.U8(prompt + 8) != 0 && ram.U32(prompt + 12) < 2) { // 0x003bac40 -> 0x003bac80
        uint32_t pressed = 0; // 0x00426a08
        if (ram.U32(pad + 408) & 1u)
            pressed = (ram.U32(pad + 440) ^ ram.U32(pad + 392)) & ram.U32(pad + 392);
        if (pressed & 0x30u) {
            ram.W32(prompt + 8, ram.U32(prompt + 8) & 0xffffff00u);
            ram.W32(prompt + 16, 6);
            ram.W32(prompt + 8, (ram.U32(prompt + 8) & 0xffff00ffu) | 0x100u);
        }
    }
    const uint32_t pressedFlag = ram.U8(prompt + 9); // 0x003bace0(prompt, 1)
    ram.W32(prompt + 8, ram.U32(prompt + 8) & 0xffff00ffu);
    if (pressedFlag) { // 0x0035bfc0(car): conductor request slot +0xf910 + 4 idx = 2
        const uint32_t cond = ram.U32(car + 4);
        ram.W8(cond + 0xf910u + 4u * ram.U8(car + 0x544), 2);
    }
}
} // namespace gt4::game::race
