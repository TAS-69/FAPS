#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "addresses.h"
#include "../overlay/core/log.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <sstream>
#include <vector>

// The scanner follows Hex Appeal's game_signatures.cpp (by TAS-69): each pattern must match exactly once in the
// executable on disk, where other mods' changes cannot be seen.
namespace faps {
namespace {

struct Section { std::uint32_t rva, size; bool code, readOnly, writable; };

struct Image {
    const unsigned char* base = nullptr;
    std::uintptr_t preferred = 0;
    std::uint32_t stamp = 0, size = 0, checksum = 0;
    std::vector<Section> sections;

    const Section* at(std::uint32_t rva) const {
        for (const auto& s : sections) if (rva >= s.rva && rva - s.rva < s.size) return &s;
        return nullptr;
    }
};

bool copyRaw(void* to, const unsigned char* from, std::size_t size) {
    __try {
        std::memcpy(to, from, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readImage(const unsigned char* base, Image& image) {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!base || !copyRaw(&dos, base, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 || dos.e_lfanew > 0xf00 ||
        !copyRaw(&nt, base + dos.e_lfanew, sizeof nt) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 || nt.FileHeader.NumberOfSections > 96) return false;
    image.base = base;
    image.preferred = nt.OptionalHeader.ImageBase;
    image.stamp = nt.FileHeader.TimeDateStamp;
    image.size = nt.OptionalHeader.SizeOfImage;
    image.checksum = nt.OptionalHeader.CheckSum;
    const auto first = std::size_t(dos.e_lfanew) + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    for (unsigned i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER section{};
        if (!copyRaw(&section, base + first + i * sizeof section, sizeof section)) return false;
        const auto c = section.Characteristics;
        const bool x = (c & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_CNT_CODE)) != 0, w = (c & IMAGE_SCN_MEM_WRITE) != 0, r = (c & IMAGE_SCN_MEM_READ) != 0;
        if (section.VirtualAddress > image.size || section.Misc.VirtualSize > image.size - section.VirtualAddress) return false;
        image.sections.push_back({section.VirtualAddress, section.Misc.VirtualSize, x && !w, r && !w && !x, w && !x});
    }
    return true;
}

struct Pattern {
    unsigned char bytes[128]{};
    bool any[128]{};
    std::size_t length = 0, key = 0;
};

bool parse(const char* text, Pattern& p) {
    std::istringstream in(text);
    std::string token;
    while (in >> token) {
        if (p.length >= sizeof p.bytes) return false;
        unsigned value = 0;
        if (token == "??") p.any[p.length] = true;
        else if (std::sscanf(token.c_str(), "%2x", &value) == 1) p.bytes[p.length] = static_cast<unsigned char>(value);
        else return false;
        ++p.length;
    }
    return p.length > 0;
}

// Matches in one section, up to `limit`.
int scan(const unsigned char* begin, std::size_t size, const Pattern* p, std::size_t* found, int limit) {
    __try {
        if (size < p->length) return 0;
        int count = 0;
        const auto key = p->bytes[p->key];
        const unsigned char* cursor = begin + p->key;
        const unsigned char* last = begin + (size - p->length) + p->key;
        while (cursor <= last) {
            cursor = static_cast<const unsigned char*>(std::memchr(cursor, key, static_cast<std::size_t>(last - cursor) + 1));
            if (!cursor) break;
            const auto* start = cursor - p->key;
            bool same = true;
            for (std::size_t i = 0; i < p->length && same; ++i) same = p->any[i] || start[i] == p->bytes[i];
            if (same) {
                found[count] = static_cast<std::size_t>(start - begin);
                if (++count >= limit) return count;
            }
            ++cursor;
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool countBytes(const unsigned char* begin, std::size_t size, std::uint32_t* frequency) {
    __try {
        for (std::size_t i = 0; i < size; ++i) ++frequency[begin[i]];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Direct calls (E8 rel32) to `target` in one section, up to `limit`; -1 on a fault, `limit + 1` when there are more.
int findCalls(const unsigned char* begin, std::uint32_t rva, std::size_t size, std::uint32_t target, std::uint32_t* found, int limit) {
    __try {
        int count = 0;
        if (size < 5) return 0;
        const unsigned char* cursor = begin;
        const unsigned char* last = begin + size - 5;
        while (cursor <= last) {
            cursor = static_cast<const unsigned char*>(std::memchr(cursor, 0xe8, static_cast<std::size_t>(last - cursor) + 1));
            if (!cursor) break;
            std::int32_t offset = 0;
            std::memcpy(&offset, cursor + 1, 4);
            const auto at = rva + static_cast<std::uint32_t>(cursor - begin);
            if (std::int64_t(at) + 5 + offset == std::int64_t(target)) {
                if (count == limit) return limit + 1;
                found[count++] = at;
            }
            ++cursor;
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int findLocator(const unsigned char* begin, std::uint32_t rva, std::size_t size, std::uint32_t descriptor, std::uint32_t* found) {
    __try {
        int count = 0;
        for (std::size_t i = 0; i + 24 <= size; i += 4) {
            std::uint32_t v[6];
            std::memcpy(v, begin + i, sizeof v);
            if (v[3] == descriptor && v[0] == 1 && v[1] == 0 && v[5] == rva + static_cast<std::uint32_t>(i)) {
                *found = rva + static_cast<std::uint32_t>(i);
                if (++count > 1) return count;
            }
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int findPointer(const unsigned char* begin, std::uint32_t rva, std::size_t size, std::uint64_t value, std::uint32_t* found) {
    __try {
        int count = 0;
        for (std::size_t i = 0; i + 8 <= size; i += 8) {
            std::uint64_t v;
            std::memcpy(&v, begin + i, 8);
            if (v == value) {
                *found = rva + static_cast<std::uint32_t>(i);
                if (++count > 1) return count;
            }
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

class Finder {
public:
    explicit Finder(const Image& image) : image_(image) {
        for (const auto& s : image.sections) if (s.code) countBytes(image.base + s.rva, s.size, frequency_.data());
    }

    // Exactly one match in the game's code.
    std::uint32_t one(const char* text) {
        Pattern p;
        if (!prepare(text, p)) return 0;
        std::uint32_t result = 0;
        int total = 0;
        for (const auto& s : image_.sections) {
            if (!s.code) continue;
            std::size_t at[2];
            const int n = scan(image_.base + s.rva, s.size, &p, at, 2);
            if (n < 0) return 0;
            if (n > 0) result = s.rva + static_cast<std::uint32_t>(at[0]);
            total += n;
        }
        return total == 1 ? result : 0;
    }

    std::uint32_t reference(const char* text, unsigned displacement, unsigned end) {
        const auto match = one(text);
        std::int32_t offset = 0;
        if (!match || !copyRaw(&offset, image_.base + match + displacement, 4)) return 0;
        const auto target = static_cast<std::uint32_t>(std::int64_t(match) + end + offset);
        const auto* section = image_.at(target);
        return section && !section->code ? target : 0;
    }

    std::uint32_t call(std::uint32_t site) const {
        unsigned char code[5]{};
        if (!site || !copyRaw(code, image_.base + site, 5) || code[0] != 0xe8) return 0;
        std::int32_t offset = 0;
        std::memcpy(&offset, code + 1, 4);
        const auto target = static_cast<std::uint32_t>(std::int64_t(site) + 5 + offset);
        const auto* section = image_.at(target);
        return section && section->code ? target : 0;
    }

    // The first match of a signature inside [from, from + length) of the game's code.
    std::uint32_t inside(const char* text, std::uint32_t from, std::uint32_t length) {
        Pattern p;
        const auto* section = image_.at(from);
        if (!prepare(text, p) || !section || !section->code) return 0;
        length = (std::min)(length, section->rva + section->size - from);
        std::size_t at = 0;
        return scan(image_.base + from, length, &p, &at, 1) == 1 ? from + static_cast<std::uint32_t>(at) : 0;
    }

    // Every direct call to `target` in the game's code: how many, or 0 when there are none, more than `limit` or the
    // code could not be read.
    std::uint32_t callers(std::uint32_t target, std::uint32_t* found, int limit) const {
        int total = 0;
        for (const auto& s : image_.sections) {
            if (!s.code) continue;
            const int n = findCalls(image_.base + s.rva, s.rva, s.size, target, found + total, limit - total);
            if (n < 0 || n > limit - total) return 0;
            total += n;
        }
        return static_cast<std::uint32_t>(total);
    }

    std::uint32_t rtti(const char* name) {
        Pattern p;
        p.length = std::strlen(name) + 1;
        if (p.length > sizeof p.bytes) return 0;
        std::memcpy(p.bytes, name, p.length);
        std::uint32_t descriptor = 0;
        int count = 0;
        for (const auto& s : image_.sections) {
            if (!s.readOnly && !s.writable) continue;
            for (std::size_t from = 0; from < s.size;) {
                std::size_t at = 0;
                if (scan(image_.base + s.rva + from, s.size - from, &p, &at, 1) <= 0) break;
                const auto candidate = s.rva + static_cast<std::uint32_t>(from + at);
                std::uint64_t vtable = 0;
                if (candidate >= 16 && copyRaw(&vtable, image_.base + candidate - 16, 8) && vtable - image_.preferred < image_.size) {
                    descriptor = candidate - 16;
                    ++count;
                }
                from += at + 1;
            }
        }
        if (count != 1) return 0;
        std::uint32_t locator = 0, slot = 0;
        count = 0;
        for (const auto& s : image_.sections)
            if (s.readOnly) {
                std::uint32_t found = 0;
                const int n = findLocator(image_.base + s.rva, s.rva, s.size, descriptor, &found);
                if (n > 0) { count += n; locator = found; }
            }
        if (count != 1) return 0;
        count = 0;
        for (const auto& s : image_.sections)
            if (s.readOnly) {
                std::uint32_t found = 0;
                const int n = findPointer(image_.base + s.rva, s.rva, s.size, image_.preferred + locator, &found);
                if (n > 0) { count += n; slot = found; }
            }
        return count == 1 ? slot + 8 : 0;
    }

private:
    bool prepare(const char* text, Pattern& p) {
        if (!parse(text, p)) return false;
        std::uint32_t best = 0xffffffffu;
        for (std::size_t i = 0; i < p.length; ++i)
            if (!p.any[i] && frequency_[p.bytes[i]] < best) {
                best = frequency_[p.bytes[i]];
                p.key = i;
            }
        return true;
    }

    const Image& image_;
    std::array<std::uint32_t, 256> frequency_{};
};

Addresses resolve(const Image& image) {
    Addresses a;
    a.stamp = image.stamp;
    Finder find(image);
    std::string lost;
    const auto need = [&](const char* name, std::uintptr_t& slot, std::uintptr_t value) {
        slot = value;
        if (!value) lost += (lost.empty() ? "" : ", ") + std::string(name);
    };
    // The classes F.A.P.S checks the game's objects against, by their RTTI names. Game build 6b196c20 dropped RTTI from
    // exactly these, so one not found here is learned from the live game instead (world.cpp, camera.cpp): by its place
    // in the structures and the back-pointers round it, the first time it is seen.
    a.size = image.size;
    const auto learnable = [&](const char* name, std::uintptr_t& slot, std::uintptr_t value) {
        slot = value;
        if (!value) a.learned += (a.learned.empty() ? "" : ", ") + std::string(name);
    };
    learnable("character control", a.control, find.rtti(".?AVClientCharacterControlActorComponent@pa@@"));
    learnable("actor manager class", a.manager, find.rtti(".?AVClientActorManager@pa@@"));
    learnable("actor container", a.container, find.rtti(".?AVClientActorContainer@pa@@"));
    learnable("player class", a.player, find.rtti(".?AVClientChildOnlyInGameActor@pa@@"));
    learnable("character class", a.actor, find.rtti(".?AVClientNormalInGameActor@pa@@"));
    learnable("scene owner", a.owner, find.rtti(".?AVSceneObjectActorInfoContainer@pa@@"));
    need("actor manager", a.managerGlobal, find.reference("48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B D8 48 8B 4D 97 48 8B 41 10", 3, 7));
    // On 6b196c20 the code that reads the character table is not found either: the table is then found in the game's
    // data by what it holds, once the game has loaded it (world.cpp).
    learnable("character table", a.characterTable, find.reference(
        "BE FF FF FF FF 45 8B 4E 04 4C 8B 15 ?? ?? ?? ?? 41 83 7A 4C 00 74 4A 41 8B 4A 48 85 C9 74 42 33 D2", 12, 16));

    if (const auto match = find.one("C5 FA 10 49 6C 48 8B 4E 18 E8 ?? ?? ?? ?? 48 8B 4E 38")) a.frameSites[0] = match + 9;
    if (const auto match = find.one("C5 FA 10 4A 6C 48 8B 4D 18 E8 ?? ?? ?? ?? 48 8B 4D 38")) a.frameSites[1] = match + 9;
    const auto frame = find.call(static_cast<std::uint32_t>(a.frameSites[0]));
    need("frame update", a.frame, frame && frame == find.call(static_cast<std::uint32_t>(a.frameSites[1])) ? frame : 0);

    if (const auto match = find.one("44 38 69 15 74 08 48 8B D6 E8 ?? ?? ?? ?? 41 80 7C 24 1D 00")) a.helperSites[0] = match + 9;
    if (const auto match = find.one("44 38 69 15 74 08 48 8B D6 E8 ?? ?? ?? ?? 48 8B 8E A8 00 00 00 E8")) a.helperSites[1] = match + 9;
    const auto helpers = find.call(static_cast<std::uint32_t>(a.helperSites[0]));
    need("helper bones", a.helpers, helpers && helpers == find.call(static_cast<std::uint32_t>(a.helperSites[1])) ? helpers : 0);

    const auto upload = find.one("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 41 54 41 55 41 56 41 57 48 83 EC 30 48 8B 9A 90 01 00 00");
    if (const auto match = find.one("80 78 15 00 75 0B 48 8B CF C5 F8 77 E8 ?? ?? ?? ?? 48 83 C3 08 48 3B DE 75 D1")) a.uploadSite = match + 12;
    need("pose upload", a.upload, upload && find.call(static_cast<std::uint32_t>(a.uploadSite)) == upload ? upload : 0);
    // What the upload reads a model's parts with, out of its own first instructions where they are as on 6b196c20:
    // movsx esi,byte [rdx+palette]; mov r10,[r13+stream]; imul edx,[r8+30h],meshRecord; imul ecx,[r9+30h],partRecord.
    // Where an instruction is not there as such, build 6b0d18e9's value stays (addresses.h).
    if (a.upload) {
        const auto start = static_cast<std::uint32_t>(a.upload);
        const auto value = [&](const char* text, std::uint32_t skip, std::uint32_t size, std::uint32_t& slot) {
            const auto at = find.inside(text, start, 0x100);
            std::uint32_t read = 0;
            if (at && copyRaw(&read, image.base + at + skip, size) && read && read < 0x1000) slot = read;
        };
        value("0F BE B2 ?? ?? ?? ??", 3, 4, a.modelPalette);
        value("4D 8B 95 ?? ?? ?? ??", 3, 4, a.uploadStream);
        value("41 69 50 30 ?? ?? ?? ??", 4, 4, a.meshRecord);
        value("41 6B 49 30 ??", 4, 1, a.partRecord);
    }

    // Everything below is optional.
    std::string optional;
    const auto want = [&](const char* name, std::initializer_list<std::uintptr_t> values) {
        for (const auto v : values) if (!v) {
            optional += (optional.empty() ? "" : ", ") + std::string(name);
            return false;
        }
        return true;
    };
    a.buildAiEvent = find.one("40 53 48 83 EC 30 C7 01 FF FF 00 00 48 8B D9 8B 42 08 89 41 08 8B 42 04 89 41 04 48 83 C1 0C 8B 42 08");
    a.partSet = find.one("48 83 EC 68 8B 02 4C 8D 44 24 40 45 33 D2");
    a.partGet = find.one("48 83 EC 28 48 8B 01 4C 8B 40 08 B8 D8 00 00 00");
    a.intern = find.one("48 89 5C 24 20 44 89 44 24 18 48 89 54 24 10 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 D9");
    if (!want("outfit parts", {a.partSet, a.partGet, a.intern})) a.partSet = a.partGet = a.intern = 0;
    if (a.partSet) {
        // partSet ends by handing its one key to the switch: lea rdx,[rsp+48h]; mov rcx,[rcx]; call; add rsp,68h; ret.
        const auto handOver = find.inside("48 8D 54 24 48 48 8B 09 E8 ?? ?? ?? ?? 48 83 C4 68 C3", static_cast<std::uint32_t>(a.partSet), 0x100);
        const auto partSwitch = handOver ? find.call(handOver + 8) : 0;
        std::uint32_t sites[Addresses::maxSwitchSites]{};
        const auto count = partSwitch ? find.callers(partSwitch, sites, Addresses::maxSwitchSites) : 0;
        // partSet's own call has to be among them, or this is not the switch it looks like.
        const bool sure = count && std::find(sites, sites + count, handOver + 8) != sites + count;
        if (want("held parts", {sure ? std::uintptr_t(partSwitch) : 0})) {
            a.partSwitch = partSwitch;
            a.partSwitchSiteCount = count;
            for (std::uint32_t i = 0; i < count; ++i) a.partSwitchSites[i] = sites[i];
        }
    }
    a.internTable = find.reference("48 83 3D ?? ?? ?? ?? 00 75 11 0F 1F 44 00 00 F3 90 48 83 3D ?? ?? ?? ?? 00 74 F4 49 8B F5", 3, 8);
    if (!want("part names", {a.internTable})) a.internTable = 0;
    a.cameraPose = find.one("48 81 EC 88 00 00 00 C5 FC 10 02 C5 FC 11 41 48 C5 FC 10 4A 20 C5 FA 10 2D ?? ?? ?? ?? 48 8B 84 24 B8 00 00");
    a.cameraScene = find.one("48 8B C4 48 89 58 08 48 89 68 10 48 89 70 18 57 48 81 EC E0 00 00 00 C5 F8 29 70 E8 C5 F8 29 78 D8 C5 78 29 40 C8 41 0F");
    a.cameraCurrent = find.reference("48 8B 05 ?? ?? ?? ?? C5 FB 10 B0 C8 00 00 00", 3, 7);
    a.worldRoot = find.reference("48 8B 0D ?? ?? ?? ?? 48 8B 49 10 E8 ?? ?? ?? ?? 90 40 38 74 24 38 0F 84", 3, 7);
    // The camera manager's class: learned in game where the build has no RTTI for it (camera.cpp).
    a.cameraManager = find.rtti(".?AVCameraManager@pa@@");
    if (!a.cameraManager && a.cameraPose && a.cameraScene && a.cameraCurrent && a.worldRoot)
        a.learned += (a.learned.empty() ? "" : ", ") + std::string("camera manager");
    if (!want("free camera", {a.cameraPose, a.cameraScene, a.cameraCurrent, a.worldRoot}))
        a.cameraPose = a.cameraScene = a.cameraCurrent = a.worldRoot = a.cameraManager = 0;
    // Its prologue, its ten saved vector registers and its first three moves: the update keeps the component in r14
    // and the incoming transform in rsi.
    a.itemTransform = find.one("48 8B C4 48 89 58 18 48 89 50 10 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 58 FD FF FF 48 81 EC 70 03 00 00 "
                               "C5 F8 29 70 B8 C5 F8 29 78 A8 C5 78 29 40 98 C5 78 29 48 88 C5 78 29 90 78 FF FF FF C5 78 29 98 68 FF FF FF "
                               "C5 78 29 A0 58 FF FF FF C5 78 29 A8 48 FF FF FF C5 78 29 B0 38 FF FF FF C5 78 29 B8 28 FF FF FF "
                               "49 8B F0 4C 8B F1 32 DB 48 8B 41 08");
    // Game build 6b196c20 compiled it anew: rbx pushed as well, a bigger frame, the transform kept in rbx and the flag in
    // dil, the component still in r14. The same function: the transform sync's vtable[0x1d8], taking the same arguments
    // and keeping the same copy at sync + 0x658.
    if (!a.itemTransform)
        a.itemTransform = find.one("48 8B C4 4C 89 40 18 48 89 50 10 55 53 56 57 41 54 41 55 41 56 41 57 48 8D A8 ?? ?? FF FF 48 81 EC ?? ?? 00 00 "
                                   "C5 F8 29 70 A8 C5 F8 29 78 98 C5 78 29 40 88 C5 78 29 88 78 FF FF FF C5 78 29 90 68 FF FF FF "
                                   "C5 78 29 98 58 FF FF FF C5 78 29 A0 48 FF FF FF C5 78 29 A8 38 FF FF FF C5 78 29 B0 28 FF FF FF "
                                   "C5 78 29 B8 18 FF FF FF 49 8B D8 4C 8B F1 40 32 FF 48 8B 41 08");
    a.nodeWorld = find.one("4C 8B DC 55 41 56 41 57 48 81 EC 90 00 00 00 48 8B 81 80 00 00 00 4C 8B F2 48 8B E9 48 85 C0 74 74 48 8B 40 08 "
                           "48 85 C0 74 6B 80 78 15 00 75 65");
    a.nodeWorldCache = find.one("4C 8B DC 49 89 73 10 49 89 7B 18 55 49 8D 6B A1 48 81 EC 90 00 00 00 83 B9 44 02 00 00 00 41 0F B6 F0 48 8B FA");
    if (!want("carried items", {a.itemTransform, a.nodeWorld, a.nodeWorldCache})) a.itemTransform = a.nodeWorld = a.nodeWorldCache = 0;
    // renderHud starts by comparing its range: cmp r8d,r9d; je (nothing to draw), then keeps first and last (r14d, r13d).
    // The game calls it from one place; with any other number of callers it is left alone.
    a.renderHud = find.one("45 3B C1 0F 84 ?? ?? ?? ?? 48 89 5C 24 10 44 89 44 24 18 48 89 4C 24 08 55 56 57 41 54 41 55 41 56 41 57 "
                           "48 81 EC ?? ?? ?? ?? 45 8B E9 45 8B F0");
    {
        std::uint32_t sites[2]{};
        const auto count = a.renderHud ? find.callers(static_cast<std::uint32_t>(a.renderHud), sites, 2) : 0;
        a.hudSite = count == 1 ? sites[0] : 0;
    }
    if (!want("HUD hiding", {a.renderHud, a.hudSite})) a.renderHud = a.hudSite = 0;
    // The lens composer starts by keeping its arguments and four registers and making its frame: mov rax,rsp; three
    // moves; push rbp, rbx, rdi, r14; lea rbp,[rax-..]; sub rsp,frame. No other function in the game starts so
    // (Kliffhanger finds it by the same head). It ends by storing the "overlap character hide" flag in the description
    // it fills: seta al; mov [rbx+flag],al; vzeroupper; add rsp,frame; pop r14, rdi, rbx, rbp; ret.
    // To be taken for it, that ending has to be the only one of its kind in the game, to lie inside the function the
    // head starts and to give back the very frame the head made; and the function has to stand with the camera's own
    // code, by its pose update (0x7E0 after it on every build seen). Anything else and nothing of the lens is routed.
    {
        const auto lens = find.one("48 8B C4 4C 89 40 18 48 89 50 10 48 89 48 08 55 53 57 41 56 48 8D A8");
        const auto store = find.one("0F 97 C0 88 83 ?? ?? 00 00 C5 F8 77 48 81 C4 ?? ?? 00 00 41 5E 5F 5B 5D C3");
        // The head kept is everything up to and including sub rsp,frame (48 81 EC, then the frame's four bytes).
        unsigned char head[Addresses::lensHeadSize]{};
        std::uint32_t made = 0, given = 0, flag = 0;
        const bool whole = lens && store > lens && store - lens < 0x4000 && copyRaw(head, image.base + lens, sizeof head) &&
                           head[27] == 0x48 && head[28] == 0x81 && head[29] == 0xec && copyRaw(&flag, image.base + store + 5, 4) &&
                           copyRaw(&given, image.base + store + 15, 4);
        std::memcpy(&made, head + 30, 4);
        const auto pose = static_cast<std::uint32_t>(a.cameraPose);
        const bool byCamera = pose && lens && (lens > pose ? lens - pose : pose - lens) < 0x10000;
        const bool sure = whole && byCamera && made && given == made && flag && flag < 0x400;
        if (want("keeping close characters", {sure ? std::uintptr_t(lens) : 0})) {
            a.lensComposer = lens;
            a.lensHideFlag = flag;
            std::memcpy(a.lensHead, head, sizeof head);
            // Its callers are for the log alone: with more of them than there is room for, none are listed.
            std::uint32_t sites[Addresses::maxLensSites]{};
            a.lensSiteCount = find.callers(lens, sites, Addresses::maxLensSites);
            for (std::uint32_t i = 0; i < a.lensSiteCount; ++i) a.lensSites[i] = sites[i];
        }
    }

    // The game registers its AI events by name, and each registration ends by filling that event's 16-byte record:
    // lea r14,[name] ... lea rcx,[record]; mov r8b,1; call. All the names wanted are looked up in one pass over the code.
    const auto records = [&](const std::vector<const char*>& names) {
        std::vector<std::uintptr_t> found(names.size(), 0);
        std::vector<std::uint32_t> texts(names.size(), 0);
        for (std::size_t k = 0; k < names.size(); ++k) {
            Pattern p;
            p.length = std::strlen(names[k]) + 1;
            std::memcpy(p.bytes, names[k], p.length);
            int count = 0;
            for (const auto& s : image.sections) {
                if (!s.readOnly) continue;
                std::size_t at[2];
                const int n = scan(image.base + s.rva, s.size, &p, at, 2);
                if (n > 0) {
                    texts[k] = s.rva + static_cast<std::uint32_t>(at[0]);
                    count += n;
                }
            }
            if (count != 1) texts[k] = 0;
        }
        for (const auto& s : image.sections) {
            if (!s.code) continue;
            std::vector<unsigned char> code(s.size);
            if (!copyRaw(code.data(), image.base + s.rva, s.size)) continue;
            for (std::size_t i = 3; i + 4 <= code.size(); ++i) {
                if (code[i - 3] != 0x4c || code[i - 2] != 0x8d || code[i - 1] != 0x35) continue;
                std::int32_t offset = 0;
                std::memcpy(&offset, code.data() + i, 4);
                const auto text = static_cast<std::uint32_t>(std::int64_t(s.rva) + std::int64_t(i) + 4 + offset);
                const auto which = std::find(texts.begin(), texts.end(), text);
                if (!text || which == texts.end()) continue;
                const auto k = static_cast<std::size_t>(which - texts.begin());
                if (found[k]) continue;
                for (std::size_t j = i + 4; j + 11 <= code.size() && j < i + 0x140; ++j) {
                    constexpr unsigned char after[]{0x41, 0xb0, 0x01, 0xe8};
                    if (code[j] != 0x48 || code[j + 1] != 0x8d || code[j + 2] != 0x0d || std::memcmp(&code[j + 7], after, 4) != 0) continue;
                    std::memcpy(&offset, code.data() + j + 3, 4);
                    const auto target = static_cast<std::uint32_t>(std::int64_t(s.rva) + std::int64_t(j) + 7 + offset);
                    const auto* section = image.at(target);
                    found[k] = section && section->writable ? target : 0;
                    break;
                }
            }
        }
        return found;
    };
    std::vector<const char*> wanted{"OnStartWaitForInteraction", "OnEndWaitForInteraction"};
    for (const auto* name : Addresses::aiEventNames) wanted.push_back(name);
    const auto events = records(wanted);
    for (std::size_t k = 0; k < Addresses::aiEventCount; ++k) a.aiEvents[k] = events[k + 2];
    a.waitStart = events[0];
    a.waitEnd = events[1];
    // Two 16-byte records, one after the other.
    if (!a.buildAiEvent || !a.waitStart || a.waitEnd != a.waitStart + 16) {
        a.buildAiEvent = a.waitStart = a.waitEnd = 0;
        want("character hold", {0});
    }
    a.missing = optional;
    a.ready = lost.empty();
    a.detail = a.ready ? "" : "could not find " + lost;
    return a;
}

std::atomic<const Addresses*> published{nullptr};
std::mutex statusLock;
std::string statusText = "Checking the game...";

void status(std::string text) {
    std::lock_guard lock(statusLock);
    statusText = std::move(text);
}

DWORD WINAPI worker(LPVOID) {
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
    static Addresses found;
    const auto started = GetTickCount64();
    try {
        if (length && length < std::size(path)) found = resolveAddresses(path);
        Image loaded;
        if (!readImage(reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)), loaded) || loaded.stamp != found.stamp) {
            found.ready = false;
            found.detail = "the game on disk is not the one running";
        }
    } catch (...) {
        found.ready = false;
        found.detail = "the game could not be read";
    }
    found.base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!found.ready) {
        LOG_ERR("This game build (%08x) is not supported: %s. Nothing in the game is changed.", found.stamp, found.detail.c_str());
        status("This game version is not supported yet (" + found.detail + ").");
        return 0;
    }
    LOG("Game build %08x: all addresses found in %.1f s%s%s.", found.stamp, (GetTickCount64() - started) / 1000.,
        found.missing.empty() ? "" : "; unavailable: ", found.missing.c_str());
    if (!found.learned.empty())
        LOG("This build has no RTTI or code to find these by, so each is learned from the live game when it first shows: %s.",
            found.learned.c_str());
    status({});
    published.store(&found, std::memory_order_release);
    return 0;
}

}

Addresses resolveAddresses(const wchar_t* executable) {
    Addresses result;
    const HANDLE file = CreateFileW(executable, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        result.detail = "the game executable could not be opened";
        return result;
    }
    constexpr DWORD imageNoExecute = 0x11000000;
    HANDLE section = CreateFileMappingW(file, nullptr, PAGE_READONLY | imageNoExecute, 0, 0, nullptr);
    if (!section) section = CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
    const auto* view = section ? static_cast<const unsigned char*>(MapViewOfFile(section, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    Image image;
    if (!readImage(view, image)) result.detail = "the game executable could not be mapped";
    else {
        try { result = resolve(image); }
        catch (...) { result = {}; result.detail = "the game executable could not be scanned"; }
    }
    if (view) UnmapViewOfFile(view);
    if (section) CloseHandle(section);
    CloseHandle(file);
    return result;
}

void startAddresses() {
    static std::once_flag once;
    std::call_once(once, [] {
        if (const auto thread = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr)) CloseHandle(thread);
    });
}

const Addresses* addresses() { return published.load(std::memory_order_acquire); }

std::string addressStatus() {
    std::lock_guard lock(statusLock);
    return statusText;
}

}
