// Skyrim's data as F.A.P.S reads it for sounds (core/bsa.h, core/plugin.h, core/skydata.h): archives of versions 103,
// 104 and 105 built here byte by byte (zlib, and LZ4 frames of every kind: independent and linked blocks, stored
// blocks, checksums), damaged and cut-short archives and plugins that must be refused cleanly, crafted ones that would
// cost far more memory or time than their size (zip-bomb sound records, an archive of long repeated folder names), a
// plugin with sound records, and the data roots found around a scene in a folder tree made for the test (walking up,
// folders beside the packs, a loose file beating an archived one, Mod Organizer instances).
//
// With no files given, Skyrim Special Edition's Data folder is checked when skyrimData() finds it. Files and folders
// given add checks on real files, which are only read:
//   a .bsa, or a folder of them   every archive opens; every .wav, .xwm and .fuz in it reads and starts as its kind
//                                 says (OCW_Obscure's_CollegeofWinterhold.bsa has one known-bad .fuz, which must fail)
//   a plugin (.esm .esp .esl)     opens; SexLab.esm's and WindhelmSSE.esp's sounds resolve to their files
//   a folder of plugins           every plugin in it opens (a Data folder: archives and plugins both)
//   --all                         read every file in the archives, not only the sounds
//   --thorough                    cut test archives and plugins short at every length, and damage them 3000 times
#include "../core/skydata.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <process.h>
#include <string>
#include <thread>
#include <vector>

using namespace faps::skyrim;
using Bytes = std::vector<unsigned char>;
namespace fs = std::filesystem;

namespace {

int failures = 0;
bool thorough = false;  // every cut-short length and thousands of damaged files, not a sample
void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what.c_str());
    if (!ok) ++failures;
}

// ---- bytes ----------------------------------------------------------------------------------------------------------

void put16(Bytes& b, std::uint32_t v) {
    b.push_back(static_cast<unsigned char>(v));
    b.push_back(static_cast<unsigned char>(v >> 8));
}
void put32(Bytes& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<unsigned char>(v >> (8 * i)));
}
void put64(Bytes& b, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) b.push_back(static_cast<unsigned char>(v >> (8 * i)));
}
void putText(Bytes& b, std::string_view s) { b.insert(b.end(), s.begin(), s.end()); }
void append(Bytes& b, const Bytes& more) { b.insert(b.end(), more.begin(), more.end()); }
Bytes bytesOf(std::string_view s) { return Bytes(s.begin(), s.end()); }
std::string textOf(const Bytes& b) { return std::string(b.begin(), b.end()); }

// A little sound-like content: a RIFF header and a pattern, `size` bytes in all.
Bytes riff(std::size_t size, unsigned seed) {
    Bytes b = bytesOf("RIFF");
    put32(b, static_cast<std::uint32_t>(size - 8));
    putText(b, "WAVE");
    for (std::size_t i = b.size(); i < size; ++i) b.push_back(static_cast<unsigned char>((i * 31 + seed * 7 + (i >> 5)) & 0xFF));
    b.resize(size);
    return b;
}

// Deterministic noise for damaging files.
struct Noise {
    std::uint64_t state;
    std::uint32_t next() {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<std::uint32_t>(state >> 33);
    }
};

void writeFile(const fs::path& file, const Bytes& bytes) {
    std::error_code ignored;
    fs::create_directories(file.parent_path(), ignored);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
void writeText(const fs::path& file, std::string_view text) { writeFile(file, bytesOf(text)); }

// ---- zlib and LZ4, made by hand ---------------------------------------------------------------------------------------

// zlib's closing Adler-32 of the data, most significant byte first.
void putAdler(Bytes& out, const Bytes& data) {
    std::uint32_t a = 1, b = 0;
    for (const auto c : data) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    const std::uint32_t adler = (b << 16) | a;
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<unsigned char>(adler >> shift));
}

// zlib with stored (uncompressed) deflate blocks: the header, blocks of at most `block` bytes, then Adler-32.
Bytes zlibStored(const Bytes& data, std::size_t block = 65535) {
    Bytes out{0x78, 0x01};
    std::size_t at = 0;
    do {
        const auto n = std::min(block, data.size() - at);
        out.push_back(at + n == data.size() ? 1 : 0);
        put16(out, static_cast<std::uint32_t>(n));
        put16(out, static_cast<std::uint32_t>(~n & 0xFFFF));
        out.insert(out.end(), data.begin() + static_cast<std::ptrdiff_t>(at), data.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
    } while (at < data.size());
    putAdler(out, data);
    return out;
}

// zlib as a zip bomb packs it: one block of fixed Huffman codes, where every 258 bytes that repeat those `period` bytes
// before them are one match of 13 bits or a few more, and the rest are literals. Megabytes of a byte (period 1), or of
// a field over and over (its size), take a few KB.
Bytes zlibRepeats(const Bytes& data, std::uint32_t period = 1) {
    Bytes out{0x78, 0x01};
    std::uint32_t bits = 0;
    int count = 0;
    const auto put = [&](std::uint32_t value, int n) {  // deflate's bits go least significant first
        bits |= value << count;
        for (count += n; count >= 8; count -= 8, bits >>= 8) out.push_back(static_cast<unsigned char>(bits));
    };
    const auto code = [&](std::uint32_t value, int n) {  // but a Huffman code goes most significant bit first
        std::uint32_t turned = 0;
        for (int i = 0; i < n; ++i) turned |= ((value >> i) & 1u) << (n - 1 - i);
        put(turned, n);
    };
    const auto literal = [&](unsigned char c) {
        if (c < 144) code(0x30u + c, 8);
        else code(0x190u + c - 144, 9);
    };
    // The distance's code: 1 to 4 have their own, past them each code covers a range told apart by extra bits.
    std::uint32_t distance = period - 1, extra = 0;
    int extraBits = 0;
    if (period > 4) {
        int top = 1;
        while ((period - 1) >> (top + 1)) ++top;  // period - 1 lies from 2^top up to 2^(top + 1)
        extraBits = top - 1;
        distance = 2u * top + (((period - 1) >> extraBits) & 1u);
        extra = (period - 1) & ((1u << extraBits) - 1);
    }
    put(1, 1);  // the last block
    put(1, 2);  // of fixed codes
    for (std::size_t at = 0; at < data.size();) {
        const auto here = data.begin() + static_cast<std::ptrdiff_t>(at);
        if (at >= period && data.size() - at >= 258 && std::equal(here, here + 258, here - period)) {
            code(0xC5, 8);  // length 258
            code(distance, 5);
            put(extra, extraBits);
            at += 258;
        } else {
            literal(data[at++]);
        }
    }
    code(0, 7);  // the end of the block
    if (count) put(0, 8 - count);
    putAdler(out, data);
    return out;
}

// Python's zlib.compress(level 9) of the texts below: fixed and dynamic Huffman codes with back-references.
const Bytes fixedHuffman = {0x78, 0xda, 0x2b, 0x2e, 0x2c, 0xcd, 0x2c, 0xce, 0x50, 0x28, 0x46, 0xa6, 0x74, 0x14, 0x72, 0xf3,
                            0x13, 0xf3, 0x10, 0x84, 0x22, 0xaa, 0xf4, 0x90, 0x53, 0x05, 0x00, 0xa9, 0xeb, 0x53, 0x5f};
std::string fixedHuffmanText() {
    std::string s;
    for (int i = 0; i < 6; ++i) s += "squish squish squish, moan moan moan! ";
    return s;
}
const Bytes dynamicHuffman = {
    0x78, 0xda, 0xed, 0x8e, 0xd1, 0x0d, 0x80, 0x20, 0x0c, 0x44, 0x57, 0xe9, 0x08, 0x3a, 0x12, 0x51, 0x10, 0x22, 0xb5, 0xd1,
    0x8a, 0x61, 0x7c, 0x03, 0xa5, 0xce, 0xe0, 0x47, 0x7f, 0xda, 0xdc, 0xa5, 0x77, 0x7d, 0x7c, 0x96, 0xc4, 0x11, 0x30, 0xe5,
    0x55, 0x06, 0x8b, 0xc1, 0x65, 0xd9, 0x81, 0xae, 0xcd, 0x31, 0x42, 0xa4, 0x5b, 0xf4, 0x13, 0x3c, 0xba, 0xec, 0x01, 0xc9,
    0x1d, 0x72, 0xad, 0x4e, 0xa8, 0xec, 0xeb, 0x34, 0x6b, 0x62, 0x2c, 0x75, 0xbf, 0x5c, 0xff, 0xd2, 0xc2, 0xea, 0xf4, 0xda,
    0xd6, 0x3f, 0x12, 0x5d, 0xb3, 0x31, 0x19, 0x93, 0x31, 0x19, 0x93, 0x31, 0x19, 0xd3, 0x2f, 0x99, 0x5e, 0xa4, 0xe7, 0xa6,
    0x76};
std::string dynamicHuffmanText() {
    const char* words[] = {"squish", "suck", "moan", "orgasm", "fxsex01", "vfemale", "hot", "mild"};
    std::string s;
    for (int i = 0; i < 300; ++i) {
        if (i) s += ' ';
        s += words[(i * 7 + i * i / 3) % 8];
    }
    return s;
}

void lz4Length(Bytes& out, std::size_t rest) {
    for (; rest >= 255; rest -= 255) out.push_back(255);
    out.push_back(static_cast<unsigned char>(rest));
}
// One LZ4 sequence: literals, then (when `length` >= 4) a match `distance` back.
void lz4Sequence(Bytes& out, const Bytes& literals, std::size_t distance = 0, std::size_t length = 0) {
    const auto lit = literals.size();
    const auto match = length >= 4 ? length - 4 : 0;
    out.push_back(static_cast<unsigned char>((std::min<std::size_t>(lit, 15) << 4) | (length >= 4 ? std::min<std::size_t>(match, 15) : 0)));
    if (lit >= 15) lz4Length(out, lit - 15);
    append(out, literals);
    if (length < 4) return;
    put16(out, static_cast<std::uint32_t>(distance));
    if (match >= 15) lz4Length(out, match - 15);
}
Bytes lz4Literals(const Bytes& data) {
    Bytes out;
    lz4Sequence(out, data);
    return out;
}

struct Block {
    Bytes data;
    bool stored = false;
};
// An LZ4 frame of these blocks; `flags` is the FLG byte (0x40 linked, 0x60 independent, +0x10 block checksums, +0x08
// content size, +0x04 content checksum).
Bytes lz4Frame(const std::vector<Block>& blocks, unsigned flags, const Bytes& content, unsigned blockCode = 0x40) {
    Bytes out;
    put32(out, 0x184D2204u);
    out.push_back(static_cast<unsigned char>(flags));
    out.push_back(static_cast<unsigned char>(blockCode));
    if (flags & 0x08) put64(out, content.size());
    out.push_back(static_cast<unsigned char>((xxHash32(out.data() + 4, out.size() - 4) >> 8) & 0xFF));
    for (const auto& block : blocks) {
        put32(out, static_cast<std::uint32_t>(block.data.size()) | (block.stored ? 0x80000000u : 0));
        append(out, block.data);
        if (flags & 0x10) put32(out, xxHash32(block.data.data(), block.data.size()));
    }
    put32(out, 0);
    if (flags & 0x04) put32(out, xxHash32(content.data(), content.size()));
    return out;
}
// The plain way: independent blocks of literals, 64 KB at most each.
Bytes lz4Plain(const Bytes& content) {
    std::vector<Block> blocks;
    for (std::size_t at = 0; at < content.size(); at += 60000)
        blocks.push_back({lz4Literals(Bytes(content.begin() + static_cast<std::ptrdiff_t>(at),
                                            content.begin() + static_cast<std::ptrdiff_t>(std::min(content.size(), at + 60000))))});
    return lz4Frame(blocks, 0x60, content);
}

// ---- archives, made as the format says ------------------------------------------------------------------------------

struct TestFile {
    std::string folder, name;
    Bytes content;
    bool toggle = false;  // size bit 30: the other way from the archive's default
    Bytes packed;         // a compressed stream to use as it is (else made from the content)
    std::uint32_t original = 0xFFFFFFFF;  // the size word before the stream (else the content's size)
};

Bytes makeBsa(unsigned version, std::uint32_t flags, const std::vector<TestFile>& files) {
    std::vector<std::string> folders;
    for (const auto& file : files)
        if (std::find(folders.begin(), folders.end(), file.folder) == folders.end()) folders.push_back(file.folder);
    std::uint32_t folderNames = 0, fileNames = 0;
    for (const auto& folder : folders) folderNames += static_cast<std::uint32_t>(folder.size() + 1);
    for (const auto& file : files) fileNames += static_cast<std::uint32_t>(file.name.size() + 1);
    const std::size_t record = version == 105 ? 24 : 16;
    const std::size_t blocksStart = 36 + record * folders.size();
    std::size_t dataStart = blocksStart;
    for (const auto& folder : folders) {
        dataStart += 2 + folder.size();
        for (const auto& file : files) dataStart += file.folder == folder ? 16 : 0;
    }
    dataStart += fileNames;

    Bytes data, records, blocks, names;
    std::vector<std::size_t> blockAt;
    std::size_t offset = dataStart;
    for (const auto& folder : folders) {
        blockAt.push_back(blocksStart + blocks.size());
        blocks.push_back(static_cast<unsigned char>(folder.size() + 1));
        putText(blocks, folder);
        blocks.push_back(0);
        for (const auto& file : files) {
            if (file.folder != folder) continue;
            const bool compressed = ((flags & 4) != 0) != file.toggle;
            Bytes body;
            if (version >= 104 && (flags & 0x100)) {
                const auto full = folder + "\\" + file.name;
                body.push_back(static_cast<unsigned char>(full.size()));
                putText(body, full);
            }
            if (compressed) {
                put32(body, file.original != 0xFFFFFFFF ? file.original : static_cast<std::uint32_t>(file.content.size()));
                append(body, !file.packed.empty() ? file.packed : version == 105 ? lz4Plain(file.content) : zlibStored(file.content, 300));
            } else {
                append(body, file.content);
            }
            put64(blocks, 0x1234567890ull);  // the hash: this reader goes by names
            put32(blocks, static_cast<std::uint32_t>(body.size()) | (file.toggle ? 0x40000000u : 0));
            put32(blocks, static_cast<std::uint32_t>(offset));
            offset += body.size();
            append(data, body);
            putText(names, file.name);
            names.push_back(0);
        }
    }
    Bytes out = bytesOf(std::string("BSA\0", 4));
    put32(out, version);
    put32(out, 36);
    put32(out, flags);
    put32(out, static_cast<std::uint32_t>(folders.size()));
    put32(out, static_cast<std::uint32_t>(files.size()));
    put32(out, folderNames);
    put32(out, fileNames);
    put16(out, 0x18);
    put16(out, 0);
    for (std::size_t i = 0; i < folders.size(); ++i) {
        put64(out, 0xABCDEF00ull + i);
        std::uint32_t count = 0;
        for (const auto& file : files) count += file.folder == folders[i] ? 1 : 0;
        put32(out, count);
        if (version == 105) {
            put32(out, 0xDEADBEEF);  // padding: random bytes in real archives
            put64(out, blockAt[i] + fileNames);
        } else {
            put32(out, static_cast<std::uint32_t>(blockAt[i] + fileNames));
        }
    }
    append(out, blocks);
    append(out, names);
    append(out, data);
    return out;
}

bool readsAs(const Bsa& bsa, std::string_view path, const Bytes& expected) {
    Bytes out;
    std::string error;
    return bsa.read(path, out, error) && out == expected;
}
bool refuses(const Bsa& bsa, std::string_view path, std::string* why = nullptr) {
    Bytes out;
    std::string error;
    const bool refused = !bsa.read(path, out, error) && out.empty() && !error.empty();
    if (why) *why = error;
    return refused;
}

// ---- plugins, made as the format says -------------------------------------------------------------------------------

Bytes field(const char* type, const Bytes& data) {
    Bytes out;
    if (data.size() > 0xFFFF) {
        putText(out, "XXXX");
        put16(out, 4);
        put32(out, static_cast<std::uint32_t>(data.size()));
        putText(out, std::string_view(type, 4));
        put16(out, 0);
    } else {
        putText(out, std::string_view(type, 4));
        put16(out, static_cast<std::uint32_t>(data.size()));
    }
    append(out, data);
    return out;
}
Bytes zstring(std::string_view s) {
    Bytes b = bytesOf(s);
    b.push_back(0);
    return b;
}
Bytes u32(std::uint32_t v) {
    Bytes b;
    put32(b, v);
    return b;
}
// Compressed records (flag 0x40000) are packed in small stored blocks, or given a `period` as zlibRepeats packs them.
Bytes record(const char* type, std::uint32_t flags, std::uint32_t formId, const Bytes& fields, std::uint32_t period = 0) {
    Bytes body = fields;
    if (flags & 0x00040000) {
        body = u32(static_cast<std::uint32_t>(fields.size()));
        append(body, period ? zlibRepeats(fields, period) : zlibStored(fields, 40));
    }
    Bytes out = bytesOf(std::string_view(type, 4));
    put32(out, static_cast<std::uint32_t>(body.size()));
    put32(out, flags);
    put32(out, formId);
    put32(out, 0);
    put16(out, 44);
    put16(out, 0);
    append(out, body);
    return out;
}
Bytes group(const char* label, const Bytes& content, std::uint32_t type = 0) {
    Bytes out = bytesOf("GRUP");
    put32(out, static_cast<std::uint32_t>(content.size() + 24));
    putText(out, std::string_view(label, 4));
    put32(out, type);
    put32(out, 0);
    put32(out, 44);
    append(out, content);
    return out;
}
// `overrides`: the size of an ONAM field after the masters (USSEP's is 130 KB, sized by XXXX).
Bytes pluginHeader(const std::vector<std::string>& masters, std::uint32_t flags = 0, std::size_t overrides = 0) {
    Bytes fields = field("HEDR", Bytes{0xd7, 0xa3, 0xdb, 0x3f, 9, 0, 0, 0, 0x00, 0x08, 0, 0});
    append(fields, field("CNAM", zstring("F.A.P.S tests")));
    for (const auto& master : masters) {
        append(fields, field("MAST", zstring(master)));
        append(fields, field("DATA", Bytes(8, 0)));
    }
    if (overrides) append(fields, field("ONAM", Bytes(overrides, 0x11)));
    append(fields, field("INTV", u32(1)));
    return record("TES4", flags, 0, fields);
}
Bytes sndr(std::uint32_t formId, std::string_view editorId, const std::vector<std::string>& files, std::uint32_t flags = 0,
           bool looping = false) {
    Bytes fields = field("EDID", zstring(editorId));
    append(fields, field("CNAM", u32(0x1EEF540A)));
    for (const auto& file : files) append(fields, field("ANAM", zstring(file)));
    append(fields, field("LNAM", Bytes{0, static_cast<unsigned char>(looping ? 0x08 : 0), 0, 0}));
    append(fields, field("BNAM", Bytes{0, 5, 128, 2, 0x69, 0x02}));  // 6.17 dB
    return record("SNDR", flags, formId, fields);
}
Bytes soun(std::uint32_t formId, std::string_view editorId, std::uint32_t descriptor, std::uint32_t flags = 0) {
    Bytes fields = field("EDID", zstring(editorId));
    append(fields, field("OBND", Bytes(12, 0)));
    if (descriptor) append(fields, field("SDSC", u32(descriptor)));
    return record("SOUN", flags, formId, fields);
}

// Test.esp: masters Skyrim.esm and Update.esm, so its own records are 02xxxxxx. Without the big descriptor it is small
// enough to cut short at every length.
Bytes testPlugin(bool big = true) {
    Bytes out = pluginHeader({"Skyrim.esm", "Update.esm"});
    Noise noise{99};
    Bytes junk;
    for (int i = 0; i < 700; ++i) junk.push_back(static_cast<unsigned char>(noise.next()));
    append(out, group("WEAP", junk));  // never looked inside
    Bytes markers = soun(0x02000800, "TestSquishFX", 0x02000801);
    append(markers, soun(0x02000802, "TestMasterFX", 0x00012345));
    Bytes old = field("EDID", zstring("TestOldStyle"));
    append(old, field("FNAM", zstring("fx\\old\\boom.wav")));
    append(markers, record("SOUN", 0, 0x02000803, old));
    append(markers, soun(0x02000804, "TestDeleted", 0x02000801, 0x20));
    append(out, group("SOUN", markers));
    Bytes descriptors = sndr(0x02000801, "TestSquishDescriptor",
                             {"Data\\Sound\\FX\\Test\\a.wav", "fx/test/b.wav\"", "..\\..\\evil.wav", "c:\\windows\\win.ini"}, 0, true);
    append(descriptors, sndr(0x00012345, "MasterDescriptor", {"fx\\master.wav"}, 0x00040000));  // an override, compressed
    if (big) append(descriptors, sndr(0x02000805, "BigDescriptor", {"fx\\" + std::string(70000, 'a') + ".wav", "fx\\after.wav"}));
    append(out, group("SNDR", descriptors));
    append(out, group("CELL", group("abcd", record("REFR", 0, 0x02000900, field("EDID", zstring("SomeRef"))), 2)));
    return out;
}

// ---- the tests --------------------------------------------------------------------------------------------------------

void hashAndPaths() {
    std::printf("xxHash32 and paths\n");
    const Bytes empty, a = bytesOf("a"), abc = bytesOf("abc");
    Bytes all;
    for (int i = 0; i < 256; ++i) all.push_back(static_cast<unsigned char>(i));
    check(xxHash32(empty.data(), 0) == 0x02CC5D05u && xxHash32(a.data(), 1) == 0x550D7456u && xxHash32(abc.data(), 3) == 0x32D153FFu,
          "xxHash32 gives the reference values for \"\", \"a\" and \"abc\"");
    check(xxHash32(all.data(), all.size()) == 0x59441253u && xxHash32(all.data(), all.size(), 0x9747b28cu) == 0x2c4e7bd1u,
          "and for 256 bytes, with and without a seed");
    check(dataPath("Sound/FX//SexLab/X.WAV") == "sound\\fx\\sexlab\\x.wav" && dataPath(".\\a\\b\\") == "a\\b" && dataPath("\\\\x") == "x",
          "paths: lower case, backslashes, no doubled, leading or trailing ones");
    check(safeDataPath("sound\\fx\\a.wav") && !safeDataPath("") && !safeDataPath("..\\a") && !safeDataPath("a\\..\\..\\b") &&
              !safeDataPath("c:\\windows") && !safeDataPath("a\\. .\\b") && !safeDataPath("a\\...\\b") && !safeDataPath("a?.wav"),
          "paths that would leave the folder are refused");
    check(fromWindows1252("caf\xe9") == "caf\xc3\xa9" && fromWindows1252("plain") == "plain", "Windows-1252 names become UTF-8");
}

void compression() {
    std::printf("zlib and LZ4\n");
    Bytes out;
    std::string error;
    const auto fixed = bytesOf(fixedHuffmanText()), dynamic = bytesOf(dynamicHuffmanText());
    check(inflateZlib(fixedHuffman.data(), fixedHuffman.size(), fixed.size(), out) && out == fixed, "zlib with fixed Huffman codes");
    check(inflateZlib(dynamicHuffman.data(), dynamicHuffman.size(), dynamic.size(), out) && out == dynamic, "zlib with dynamic Huffman codes");
    const auto big = riff(200000, 3);
    const auto stored = zlibStored(big);
    check(inflateZlib(stored.data(), stored.size(), big.size(), out) && out == big, "zlib with stored blocks, 200 KB in four");
    check(!inflateZlib(fixedHuffman.data(), fixedHuffman.size(), fixed.size() + 1, out) && out.empty() &&
              !inflateZlib(fixedHuffman.data(), fixedHuffman.size(), fixed.size() - 1, out),
          "zlib refuses a stream that doesn't give exactly the size asked");
    auto damaged = fixedHuffman;
    damaged[damaged.size() - 1] ^= 1;
    check(!inflateZlib(damaged.data(), damaged.size(), fixed.size(), out), "zlib refuses a wrong Adler-32");
    bool cut = true;
    for (std::size_t n = 0; n < fixedHuffman.size(); ++n) cut = cut && !inflateZlib(fixedHuffman.data(), n, fixed.size(), out);
    check(cut, "zlib refuses every cut-short stream");
    check(!inflateZlib(fixedHuffman.data(), fixedHuffman.size(), 200u << 20, out), "zlib refuses a size its data can't make (nothing allocated)");

    // Linked blocks: the second block's match reaches back into the first.
    const auto first = bytesOf("0123456789abcdefghij");
    Bytes second;
    lz4Sequence(second, bytesOf("XY"), 22, 10);
    lz4Sequence(second, bytesOf("!"));
    const auto linkedText = bytesOf("0123456789abcdefghijXY0123456789!");
    const std::vector<Block> linkedBlocks = {{lz4Literals(first)}, {second}};
    const auto linked = lz4Frame(linkedBlocks, 0x40, linkedText);
    check(decodeLz4Frame(linked.data(), linked.size(), linkedText.size(), out, error) && out == linkedText,
          "LZ4 linked blocks: a match into the block before");
    const auto independent = lz4Frame(linkedBlocks, 0x60, linkedText);
    check(!decodeLz4Frame(independent.data(), independent.size(), linkedText.size(), out, error),
          "the same blocks marked independent are refused (the match reaches outside its block)");

    // Overlapping matches, long literal and match runs, a stored block, every checksum.
    Bytes run;
    lz4Sequence(run, bytesOf("ab"), 2, 300);                      // "abab..." 302 bytes, a long match
    lz4Sequence(run, Bytes(40, 'z'));                             // a long literal run
    Bytes runText = bytesOf("ab");
    for (int i = 0; i < 150; ++i) putText(runText, "ab");
    append(runText, Bytes(40, 'z'));
    const auto storedPart = riff(5000, 9);
    Bytes everything = runText;
    append(everything, storedPart);
    for (unsigned flags : {0x40u, 0x60u, 0x64u, 0x70u, 0x68u, 0x7Cu}) {
        const auto frame = lz4Frame({{run}, {storedPart, true}}, flags, everything);
        char what[96];
        std::snprintf(what, sizeof what, "LZ4 frame FLG 0x%02X: overlapping match, long runs, a stored block", flags);
        check(decodeLz4Frame(frame.data(), frame.size(), everything.size(), out, error) && out == everything, what);
    }
    const auto large = riff(100000, 4);
    const auto bigBlocks = lz4Frame({{lz4Literals(large)}}, 0x64, large, 0x70);
    check(decodeLz4Frame(bigBlocks.data(), bigBlocks.size(), large.size(), out, error) && out == large, "LZ4 with 4 MB blocks");
    const auto nothing = lz4Frame({}, 0x64, {});
    check(decodeLz4Frame(nothing.data(), nothing.size(), 0, out, error) && out.empty(), "LZ4: an empty file");

    const auto good = lz4Frame({{run}, {storedPart, true}}, 0x74, everything);
    const auto refused = [&](Bytes frame, std::size_t size, const char* what) {
        Bytes got;
        std::string why;
        check(!decodeLz4Frame(frame.data(), frame.size(), size, got, why) && got.empty() && !why.empty(), what);
    };
    auto bad = good;
    bad[6] ^= 0x55;
    refused(bad, everything.size(), "LZ4 refuses a damaged header checksum");
    bad = good;
    bad[bad.size() - 1] ^= 1;
    refused(bad, everything.size(), "LZ4 refuses a wrong content checksum");
    bad = good;
    bad[7 + 4 + run.size()] ^= 1;
    refused(bad, everything.size(), "LZ4 refuses a wrong block checksum");
    bad = good;
    bad[4] |= 0x01;
    refused(bad, everything.size(), "LZ4 refuses a frame that needs a dictionary");
    refused(good, everything.size() + 1, "LZ4 refuses a size larger than the frame gives");
    refused(good, everything.size() - 1, "LZ4 refuses a size smaller than the frame gives");
    refused(good, 300u << 20, "LZ4 refuses a size past 256 MB");
    refused(lz4Frame({{run}}, 0x68, runText), runText.size() + 7, "LZ4 refuses a frame whose own size disagrees");
    Bytes tooFar;
    lz4Sequence(tooFar, bytesOf("abc"), 9, 4);
    refused(lz4Frame({{tooFar}}, 0x60, Bytes(7, 0)), 7, "LZ4 refuses a match reaching before the start");
    bool everyCut = true;
    for (std::size_t n = 0; n < good.size(); ++n) everyCut = everyCut && !decodeLz4Frame(good.data(), n, everything.size(), out, error);
    check(everyCut, "LZ4 refuses every cut-short frame");
    Noise noise{7};
    int survived = 0;
    for (int round = 0; round < 3000; ++round) {
        auto damagedFrame = good;
        for (int k = 0, n = 1 + static_cast<int>(noise.next() % 3); k < n; ++k)
            damagedFrame[noise.next() % damagedFrame.size()] ^= static_cast<unsigned char>(1 + noise.next() % 255);
        if (decodeLz4Frame(damagedFrame.data(), damagedFrame.size(), everything.size(), out, error)) ++survived;
    }
    check(survived < 30, "3000 randomly damaged frames: checksums catch nearly all, none crash (" + std::to_string(survived) + " decoded)");
}

void archives(const fs::path& scratch) {
    std::printf("archives\n");
    const auto squish0 = riff(1000, 1), squish1 = riff(700, 2), big = riff(200000, 5);
    const auto fixed = bytesOf(fixedHuffmanText()), dynamic = bytesOf(dynamicHuffmanText());
    const std::vector<TestFile> sexlab = {
        {"sound\\fx\\sexlab\\fxsex01", "000.wav", squish0},
        {"sound\\fx\\sexlab\\fxsex01", "001.wav", squish1, true},
        {"Sound\\FX\\SexLab\\fxOral01", "Cyupa01.WAV", fixed, false, fixedHuffman},
        {"meshes\\x", "dynamic.txt", dynamic, false, dynamicHuffman},
        {"music", "big.wav", big},
    };
    Bsa bsa;
    std::string error;
    for (const unsigned version : {103u, 104u}) {
        for (const std::uint32_t flags : {0x7u, 0x107u}) {
            const auto file = scratch / ("v" + std::to_string(version) + "_" + std::to_string(flags) + ".bsa");
            writeFile(file, makeBsa(version, flags, sexlab));
            char what[128];
            std::snprintf(what, sizeof what, "v%u, flags 0x%03X (zlib%s): opens, every file reads back", version, flags,
                          flags & 0x100 ? (version >= 104 ? ", names embedded" : "; 0x100 means nothing here") : "");
            check(bsa.open(file, error) && bsa.version() == version && bsa.size() == 5 && readsAs(bsa, "sound\\fx\\sexlab\\fxsex01\\000.wav", squish0) &&
                      readsAs(bsa, "sound\\fx\\sexlab\\fxsex01\\001.wav", squish1) && readsAs(bsa, "sound\\fx\\sexlab\\fxoral01\\cyupa01.wav", fixed) &&
                      readsAs(bsa, "meshes\\x\\dynamic.txt", dynamic) && readsAs(bsa, "music\\big.wav", big),
                  what);
        }
    }
    check(bsa.contains("SOUND/FX/SEXLAB/FXORAL01/CYUPA01.wav") && !bsa.contains("sound\\fx\\sexlab\\fxoral01"),
          "files are found in any case, either slash; a folder isn't a file");
    check(bsa.hasFolder("Sound/FX/SexLab") && bsa.hasFolder("") && !bsa.hasFolder("sound\\fx\\sex") && !bsa.hasFolder("sound\\fx\\sexlab\\fxsex01\\000.wav"),
          "folders are whole names");
    const auto listed = bsa.list("sound\\fx\\sexlab");
    check(listed == std::vector<std::string>{"sound\\fx\\sexlab\\fxoral01\\cyupa01.wav", "sound\\fx\\sexlab\\fxsex01\\000.wav",
                                             "sound\\fx\\sexlab\\fxsex01\\001.wav"} &&
              bsa.list("").size() == 5,
          "a folder lists its files, recursively and sorted");
    check(refuses(bsa, "sound\\fx\\nothing.wav"), "a file it doesn't have is refused with a reason");

    // v105: LZ4 frames of every kind, the default off with a toggle, and the default on with names embedded.
    const auto quiet = riff(3000, 6);
    writeFile(scratch / "v105_3.bsa", makeBsa(105, 0x3, {{"sound\\a", "plain.wav", quiet}, {"sound\\a", "packed.wav", squish0, true}}));
    check(bsa.open(scratch / "v105_3.bsa", error) && readsAs(bsa, "sound\\a\\plain.wav", quiet) && readsAs(bsa, "sound\\a\\packed.wav", squish0),
          "v105 stored by default, one file toggled to LZ4");

    const auto first = bytesOf("0123456789abcdefghij");
    Bytes second;
    lz4Sequence(second, bytesOf("XY"), 22, 10);
    lz4Sequence(second, bytesOf("!"));
    const auto linkedText = bytesOf("0123456789abcdefghijXY0123456789!");
    const std::vector<Block> linkedBlocks = {{lz4Literals(first)}, {second}};
    Bytes withStored = linkedText;
    append(withStored, quiet);
    auto badSum = lz4Frame({{lz4Literals(quiet)}}, 0x64, quiet);
    badSum[badSum.size() - 2] ^= 0x10;
    const std::vector<TestFile> frames = {
        {"sound\\lz4", "independent.wav", big},
        {"sound\\lz4", "linked.wav", linkedText, false, lz4Frame(linkedBlocks, 0x40, linkedText)},
        {"sound\\lz4", "stored block.wav", withStored, false, lz4Frame({{lz4Literals(first)}, {second}, {quiet, true}}, 0x40, withStored)},
        {"sound\\lz4", "checksummed.wav", quiet, false, lz4Frame({{lz4Literals(quiet)}}, 0x74, quiet)},
        {"sound\\lz4", "sized.wav", quiet, false, lz4Frame({{lz4Literals(quiet)}}, 0x68, quiet)},
        {"sound\\lz4", "raw.wav", squish1, true},
        {"sound\\lz4", "empty.wav", {}, false, lz4Frame({}, 0x60, {})},
        {"sound\\broken", "linked as independent.wav", linkedText, false, lz4Frame(linkedBlocks, 0x60, linkedText)},
        {"sound\\broken", "bad checksum.wav", quiet, false, badSum},
        {"sound\\broken", "too big.wav", quiet, false, lz4Plain(quiet), 0x7FFFFFFF},
        {"sound\\broken", "short size.wav", quiet, false, lz4Plain(quiet), 2999},
        {"sound\\broken", "not lz4.wav", quiet, false, zlibStored(quiet)},
    };
    const auto v105 = makeBsa(105, 0x107, frames);
    writeFile(scratch / "v105_107.bsa", v105);
    check(bsa.open(scratch / "v105_107.bsa", error) && bsa.version() == 105 && bsa.size() == frames.size(), "v105 with names embedded opens");
    check(readsAs(bsa, "sound\\lz4\\independent.wav", big), "v105: independent blocks, 200 KB in four");
    check(readsAs(bsa, "sound\\lz4\\linked.wav", linkedText), "v105: linked blocks reaching into the block before");
    check(readsAs(bsa, "sound\\lz4\\stored block.wav", withStored), "v105: a stored block after linked ones");
    check(readsAs(bsa, "sound\\lz4\\checksummed.wav", quiet) && readsAs(bsa, "sound\\lz4\\sized.wav", quiet),
          "v105: block and content checksums, the content size field");
    check(readsAs(bsa, "sound\\lz4\\raw.wav", squish1) && readsAs(bsa, "sound\\lz4\\empty.wav", {}),
          "v105: a file toggled to stored, an empty file");
    bool allRefused = true;
    for (const char* name : {"linked as independent.wav", "bad checksum.wav", "too big.wav", "short size.wav", "not lz4.wav"}) {
        std::string why;
        const bool refusedOne = refuses(bsa, std::string("sound\\broken\\") + name, &why);
        std::printf("         %s: %s\n", name, why.c_str());
        allRefused = allRefused && refusedOne;
    }
    check(allRefused, "v105: damaged entries are refused with a reason");
    check(readsAs(bsa, "sound\\lz4\\linked.wav", linkedText), "and the archive still reads after them");

    // Cut short at every length: refused, or (past the index) only the files that are wholly there read, and right.
    int opened = 0, wrong = 0, lengths = 0;
    const auto cutFile = scratch / "cut.bsa";
    const auto few = makeBsa(105, 0x107, {frames[1], frames[3], frames[5], frames[6]});
    for (std::size_t n = 0; n < few.size(); n += thorough || n < 400 ? 1 : 37, ++lengths) {
        writeFile(cutFile, Bytes(few.begin(), few.begin() + static_cast<std::ptrdiff_t>(n)));
        Bsa cut;
        if (!cut.open(cutFile, error)) continue;
        ++opened;
        for (const auto& file : {frames[1], frames[3], frames[5], frames[6]}) {
            Bytes got;
            if (cut.read(file.folder + "\\" + file.name, got, error) && got != file.content) ++wrong;
        }
    }
    check(wrong == 0, "an archive cut short at " + std::to_string(lengths) + " lengths (every one through its index) never reads a wrong file (" +
                          std::to_string(opened) + " opened past the index)");

    // Random damage: never a crash or hang.
    Noise noise{2026};
    const auto damagedFile = scratch / "damaged.bsa";
    int damagedOpened = 0;
    const int rounds = thorough ? 3000 : 400;
    const auto start = std::chrono::steady_clock::now();
    for (int round = 0; round < rounds; ++round) {
        auto damaged = few;
        for (int k = 0, n = 1 + static_cast<int>(noise.next() % 4); k < n; ++k)
            damaged[noise.next() % (round % 2 ? damaged.size() : 300)] = static_cast<unsigned char>(noise.next());
        writeFile(damagedFile, damaged);
        Bsa hurt;
        if (!hurt.open(damagedFile, error)) continue;
        ++damagedOpened;
        for (const auto& path : hurt.list("")) {
            Bytes got;
            hurt.read(path, got, error);
        }
    }
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    check(seconds < 120, std::to_string(rounds) + " randomly damaged archives opened and read without a crash or hang (" + std::to_string(damagedOpened) +
                            " opened, " + std::to_string(seconds).substr(0, 4) + " s)");

    const auto refusedArchive = [&](const Bytes& bytes, const char* what) {
        writeFile(scratch / "refused.bsa", bytes);
        Bsa nope;
        std::string why;
        const bool ok = !nope.open(scratch / "refused.bsa", why) && !why.empty() && nope.size() == 0;
        std::printf("         %s\n", why.c_str());
        check(ok, what);
    };
    Noise garbage{5};
    Bytes random;
    for (int i = 0; i < 5000; ++i) random.push_back(static_cast<unsigned char>(garbage.next()));
    refusedArchive(random, "random bytes are not an archive");
    refusedArchive({}, "an empty file is not an archive");
    auto other = v105;
    other[4] = 106;
    refusedArchive(other, "an unknown version is refused");
    other = v105;
    other[12] |= 0x40;
    refusedArchive(other, "an Xbox 360 archive is refused");
    other = v105;
    other[12] &= ~0x2;
    refusedArchive(other, "an archive without file names is refused");
    other = v105;
    other[20] = other[21] = other[22] = other[23] = 0xFF;
    refusedArchive(other, "a header claiming four billion files is refused at once");
    other = v105;
    other[16] = 0xF0;
    refusedArchive(other, "a header claiming more folders than there are is refused");
    other = v105;
    other[36 + 16] ^= 0x7F;
    refusedArchive(other, "a folder record pointing elsewhere is refused");
    other = v105;
    other[28] += 3;
    refusedArchive(other, "a file-name length that doesn't add up is refused");

    // Offsets past the end of the archive: the file is refused, the rest read.
    auto shortened = v105;
    shortened.resize(shortened.size() - 10);
    writeFile(scratch / "shortened.bsa", shortened);
    check(bsa.open(scratch / "shortened.bsa", error) && refuses(bsa, "sound\\broken\\not lz4.wav") && readsAs(bsa, "sound\\lz4\\linked.wav", linkedText),
          "a file past the archive's end is refused, the others read");

    // Names that climb out of Data are never offered.
    writeFile(scratch / "climb.bsa", makeBsa(104, 0x3, {{"..\\..\\outside", "a.wav", quiet}, {"sound", "ok.wav", quiet}, {"c:", "x.wav", quiet}}));
    check(bsa.open(scratch / "climb.bsa", error) && bsa.list("") == std::vector<std::string>{"sound\\ok.wav"},
          "archived names climbing out of Data are left out");
}

void plugins(const fs::path& scratch) {
    std::printf("plugins\n");
    const auto bytes = testPlugin();
    writeFile(scratch / "Test.esp", bytes);
    Plugin plugin;
    std::string error;
    const bool openedTest = plugin.open(scratch / "Test.esp", error);
    check(openedTest, "a plugin with SOUN and SNDR groups opens" + (openedTest ? std::string() : ": " + error));
    check(plugin.name() == "Test.esp" && plugin.masters() == std::vector<std::string>{"Skyrim.esm", "Update.esm"} && !plugin.master(),
          "its name and masters");
    check(plugin.descriptors().size() == 3 && plugin.markers().size() == 3, "three descriptors, three markers (a deleted one left out)");
    const auto* squish = plugin.descriptor("testsquishfx");
    check(squish && squish->editorId == "TestSquishDescriptor" &&
              squish->files == std::vector<std::string>{"sound\\fx\\test\\a.wav", "sound\\fx\\test\\b.wav"},
          "a marker by editor id (any case) leads to its descriptor's files: \"Data\\Sound\\\" taken off, the stray quote gone, "
          "paths leaving Data dropped");
    check(squish && squish->looping && squish->attenuation > 6.16f && squish->attenuation < 6.18f, "looping (LNAM) and attenuation (BNAM)");
    check(plugin.descriptor("TESTSQUISHDESCRIPTOR") == squish && plugin.localDescriptor(0x801) == squish &&
              plugin.descriptor("test.ESP", 0xFF000801) == squish,
          "a descriptor by its own editor id, and by form id (only the low 24 bits count)");
    const auto* master = plugin.descriptor("Skyrim.esm", 0x12345);
    check(master && master->editorId == "MasterDescriptor" && master->files == std::vector<std::string>{"sound\\fx\\master.wav"},
          "a compressed record that overrides a master's descriptor");
    check(plugin.descriptor("TestMasterFX") == master, "a marker pointing at a master's descriptor finds the override here");
    check(!plugin.descriptor("Skyrim.esm", 0x99) && !plugin.descriptor("Other.esm", 0x801) && !plugin.descriptor("NoSuchSound"),
          "what isn't here is null");
    check(plugin.owner(0x00012345) == "Skyrim.esm" && plugin.owner(0x01000001) == "Update.esm" && plugin.owner(0x02000801) == "Test.esp" &&
              plugin.owner(0x7F000001) == "Test.esp",
          "the plugin each form id belongs to");
    const auto* marker = plugin.marker("Test.esp", 0x800);
    check(marker && marker->editorId == "TestSquishFX" && marker->descriptor == 0x02000801, "a marker by form id");
    check(plugin.marker("TestOldStyle") && plugin.marker("TestOldStyle")->file == "sound\\fx\\old\\boom.wav" && !plugin.marker("TestDeleted"),
          "an older marker's own file; a deleted record isn't there");
    const auto* bigOne = plugin.descriptor("BigDescriptor");
    check(bigOne && bigOne->files == std::vector<std::string>{"sound\\fx\\after.wav"},
          "a field past 64 KB, sized by XXXX, is read past: a path that long is passed over, the next one kept");
    Bytes patch = pluginHeader({"Skyrim.esm", "Update.esm", "Dawnguard.esm"}, 0x1, 133208);
    append(patch, group("SOUN", soun(0x03000800, "PatchMarker", 0x00000001)));
    writeFile(scratch / "Patch.esm", patch);
    Plugin big;
    check(big.open(scratch / "Patch.esm", error) && big.masters().size() == 3 && big.master() && big.marker("PatchMarker"),
          "a header with a 130 KB field sized by XXXX, as USSEP's");

    // Cut short: refused, or a plugin whose records are all right.
    int opened = 0, wrong = 0, lengths = 0;
    const auto smaller = testPlugin(false);
    for (std::size_t n = 0; n < smaller.size(); n += thorough || n < 200 ? 1 : 11, ++lengths) {
        writeFile(scratch / "Cut.esp", Bytes(smaller.begin(), smaller.begin() + static_cast<std::ptrdiff_t>(n)));
        Plugin cut;
        if (!cut.open(scratch / "Cut.esp", error)) continue;
        ++opened;
        for (const auto& d : cut.descriptors()) {
            const auto* full = plugin.descriptor(d.editorId);
            if (!full || full->files != d.files) ++wrong;
        }
    }
    check(wrong == 0, "a plugin cut short at " + std::to_string(lengths) + " lengths is refused or reads only right records (" +
                          std::to_string(opened) + " opened)");
    Noise noise{77};
    const int rounds = thorough ? 3000 : 400;
    const auto start = std::chrono::steady_clock::now();
    for (int round = 0; round < rounds; ++round) {
        auto damaged = smaller;
        for (int k = 0, n = 1 + static_cast<int>(noise.next() % 4); k < n; ++k)
            damaged[noise.next() % std::min<std::size_t>(damaged.size(), round % 2 ? damaged.size() : 2000)] = static_cast<unsigned char>(noise.next());
        writeFile(scratch / "Damaged.esp", damaged);
        Plugin hurt;
        if (hurt.open(scratch / "Damaged.esp", error)) hurt.descriptor("TestSquishFX");
    }
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    check(seconds < 120, std::to_string(rounds) + " randomly damaged plugins read without a crash or hang");

    const auto refusedPlugin = [&](const Bytes& damaged, const char* what) {
        writeFile(scratch / "Refused.esp", damaged);
        Plugin nope;
        std::string why;
        const bool ok = !nope.open(scratch / "Refused.esp", why) && !why.empty() && nope.descriptors().empty();
        std::printf("         %s\n", why.c_str());
        check(ok, what);
    };
    refusedPlugin(bytesOf("not a plugin at all, just some text that is long enough"), "a text file is not a plugin");
    Bytes oblivion = bytesOf("TES4");
    put32(oblivion, 18);
    put32(oblivion, 0);
    put32(oblivion, 0);
    put32(oblivion, 0);
    append(oblivion, field("HEDR", Bytes(12, 0)));
    refusedPlugin(oblivion, "an Oblivion plugin is refused");
    Bytes bomb = pluginHeader({});
    Bytes packed = u32(1u << 30);
    append(packed, zlibStored(bytesOf("EDID")));
    Bytes packedRecord = bytesOf("SNDR");
    put32(packedRecord, static_cast<std::uint32_t>(packed.size()));
    put32(packedRecord, 0x00040000);
    put32(packedRecord, 0x00000001);
    put32(packedRecord, 0);
    put32(packedRecord, 44);
    append(packedRecord, packed);
    append(bomb, group("SNDR", packedRecord));
    refusedPlugin(bomb, "a compressed record claiming 1 GB is refused (nothing allocated)");
    Bytes badZlib = pluginHeader({});
    auto broken = record("SNDR", 0x00040000, 1, field("EDID", zstring("Broken")));
    broken[broken.size() - 3] ^= 0xFF;
    append(badZlib, group("SNDR", broken));
    refusedPlugin(badZlib, "a compressed record that doesn't inflate is refused");
    Bytes deep = record("SNDR", 0, 1, field("EDID", zstring("Deep")));
    for (int i = 0; i < 40; ++i) deep = group("SNDR", deep, 1);
    Bytes deepPlugin = pluginHeader({});
    append(deepPlugin, group("SNDR", deep));
    refusedPlugin(deepPlugin, "groups nested forty deep are refused");
    Bytes shortGroup = pluginHeader({});
    append(shortGroup, bytesOf("GRUP"));
    put32(shortGroup, 10);
    append(shortGroup, Bytes(16, 0));
    refusedPlugin(shortGroup, "a group shorter than its own header is refused");
    Bytes overrun = pluginHeader({});
    append(overrun, group("SNDR", sndr(1, "Over", {"fx\\a.wav"})));
    overrun[overrun.size() - 8] = 0xFF;  // the BNAM field claims more than the record holds
    overrun[overrun.size() - 7] = 0xFF;
    refusedPlugin(overrun, "a field running past its record is refused");
    refusedPlugin(Bytes{}, "an empty file is refused");
}

// Crafted files meant to cost far more memory or time than their size: refused at once, keeping nothing. The limits
// that refuse them sit far above anything real files need.
void craftedFiles(const fs::path& scratch) {
    std::printf("crafted files\n");
    std::string why;
    double took = 0;
    const auto opens = [&](auto& item, const Bytes& bytes, const char* name) {
        writeFile(scratch / name, bytes);
        const auto start = std::chrono::steady_clock::now();
        const bool opened = item.open(scratch / name, why);
        took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("         %s, %zu KB: %s (%.2f s)\n", name, bytes.size() >> 10, opened ? "opened" : why.c_str(), took);
        return opened;
    };
    const auto pluginOf = [](const char* label, const Bytes& record, int count) {
        Bytes records;
        for (int i = 0; i < count; ++i) append(records, record);
        Bytes out = pluginHeader({});
        append(out, group(label, records));
        return out;
    };

    // A zip bomb: compressed descriptors of about 100 KB, each unpacking to one 16 MB path (128 MB kept for eight).
    Bytes path = bytesOf("fx\\");
    path.resize((16u << 20) - 64, 'a');
    putText(path, ".wav");
    path.push_back(0);
    Bytes fields = field("EDID", zstring("Bomb"));
    append(fields, field("ANAM", path));
    Plugin bomb;
    const bool bombOpened = opens(bomb, pluginOf("SNDR", record("SNDR", 0x00040000, 0x800, fields, 1), 8), "Bomb.esp");
    check(!bombOpened && why.find("larger than") != std::string::npos && bomb.descriptors().empty() && took < 1,
          "a zip bomb of sound records that each unpack to 16 MB is refused before one is unpacked");

    // Records as large as one may unpack to (64 KB), packed about ten to one so that the plugin's size allows more than
    // 64 MB: a plugin may unpack 64 MB of them in all and no more, so it can't keep the import busy unpacking gigabytes.
    Noise noise{5};
    Bytes filler;
    for (int i = 0; i < 6000; ++i) filler.push_back(static_cast<unsigned char>(noise.next()));
    Bytes junk = field("EDID", zstring("Junk"));
    filler.resize(65536 - junk.size() - 6, 'z');
    append(junk, field("ZZZZ", filler));
    const auto junkRecord = record("SNDR", 0x00040000, 0x900, junk, 1);
    Plugin full, over;
    const bool fullOpened = opens(full, pluginOf("SNDR", junkRecord, 1000), "Full.esp");
    check(fullOpened && full.descriptors().size() == 1000, "1000 compressed records of 64 KB, 62.5 MB in all, open from a 6.6 MB plugin");
    const bool overOpened = opens(over, pluginOf("SNDR", junkRecord, 1030), "Over.esp");
    check(!overOpened && why.find("more than") != std::string::npos && over.descriptors().empty() && took < 5,
          "1030 of them, past 64 MB, are refused, and nothing kept");

    // What compressed records cost, unpacked and then kept, is held to 16 times the plugin's own size as well. Each of
    // these records unpacks to 61 KB of short paths and would keep 290 KB from under 1 KB: 180 of them stay under 64 MB,
    // yet a folder of such plugins would keep gigabytes.
    Bytes paths = field("EDID", zstring("Paths"));
    for (int i = 0; i < 3700; ++i) append(paths, field("ANAM", zstring("abcdefghij")));
    const auto pathsRecord = record("SNDR", 0x00040000, 0x902, paths, 17);
    Plugin many;
    const bool manyOpened = opens(many, pluginOf("SNDR", pathsRecord, 180), "Many.esp");
    check(!manyOpened && why.find("more than") != std::string::npos && many.descriptors().empty() && took < 1,
          "180 compressed records of thousands of short paths, 62 MB to unpack and keep from a 130 KB plugin, are refused at once");
    // Four of them cost 1.4 MB: too much for a plugin of 2 KB, not for one of 131 KB (other records making up the rest).
    Plugin few, roomy;
    const bool fewOpened = opens(few, pluginOf("SNDR", pathsRecord, 4), "Few.esp");
    check(!fewOpened && why.find("more than") != std::string::npos && few.descriptors().empty(),
          "four such records are refused from a plugin of 2 KB");
    Bytes padded = pluginOf("SNDR", pathsRecord, 4);
    append(padded, group("WEAP", Bytes(128u << 10, 0x55)));
    const bool roomyOpened = opens(roomy, padded, "Roomy.esp");
    check(roomyOpened && roomy.descriptors().size() == 4 && roomy.descriptors().back().files.size() == 3700,
          "the same four are read from a plugin of 131 KB");
    Bytes larger = field("EDID", zstring("Junk"));
    append(larger, field("ZZZZ", Bytes(65537 - larger.size() - 6, 'z')));
    Plugin bigger;
    const bool biggerOpened = opens(bigger, pluginOf("SOUN", record("SOUN", 0x00040000, 0x901, larger, 1), 1), "Bigger.esp");
    check(!biggerOpened && why.find("larger than") != std::string::npos, "a record unpacking to a byte past 64 KB is refused");

    // Names and paths longer than any real one are passed over, not kept; the record itself still counts.
    const std::string longest = "fx\\" + std::string(1024 - 7, 'b') + ".wav";
    Bytes descriptor = field("EDID", zstring(std::string(2000, 'e')));
    append(descriptor, field("ANAM", zstring(longest)));
    append(descriptor, field("ANAM", zstring("fx\\" + std::string(1025 - 7, 'c') + ".wav")));
    append(descriptor, field("ANAM", zstring("fx\\kept.wav")));
    Bytes marker = field("EDID", zstring("LongFile"));
    append(marker, field("FNAM", zstring("fx\\" + std::string(5000, 'f') + ".wav")));
    Bytes named = pluginHeader({});
    append(named, group("SOUN", record("SOUN", 0, 0x700, marker)));
    append(named, group("SNDR", record("SNDR", 0x00040000, 0x701, descriptor, 1)));
    Plugin longNames;
    const bool longOpened = opens(longNames, named, "Long.esp");
    const auto* kept = longOpened ? longNames.localDescriptor(0x701) : nullptr;
    check(kept && kept->editorId.empty() && kept->files == std::vector<std::string>{"sound\\" + longest, "sound\\fx\\kept.wav"} &&
              longNames.marker("LongFile") && longNames.marker("LongFile")->file.empty(),
          "names and paths past 1 KB are passed over, their records kept: a 1024-byte path is kept, 1025 bytes isn't");

    // An archive of one folder named in 254 euro signs (762 bytes in UTF-8) and many files: every entry keeps the
    // folder's name, so its paths come to 30 times its index. Up to 16 MB of paths opens whatever the index.
    const auto wide = [](int count) {
        const std::string folder(254, '\x80');
        std::vector<TestFile> files;
        for (int i = 0; i < count; ++i) files.push_back({folder, std::to_string(i) + ".wav", {}});
        return makeBsa(105, 0x3, files);
    };
    Bsa narrow, broad;
    const bool narrowOpened = opens(narrow, wide(20000), "Narrow.bsa");
    check(narrowOpened && narrow.size() == 20000 && narrow.list("").front().size() == 762 + 1 + 5,
          "an archive of 20,000 files whose paths come to 15 MB opens");
    const bool broadOpened = opens(broad, wide(30000), "Broad.bsa");
    check(!broadOpened && why.find("names are longer") != std::string::npos && broad.size() == 0,
          "one of 30,000 such files (23 MB of paths from a 0.8 MB index) is refused, and nothing kept");
}

// A folder tree like a player's: packs side by side, SexLab Framework kept beside them, and folders around it that do
// or don't look like Skyrim's Data.
struct Tree {
    fs::path top, library, pack, sexlab, ostim, second, nearData, unreached, scene;
};
Tree makeTree(const fs::path& scratch) {
    Tree t;
    t.top = scratch / "tree";
    const auto z = t.top / "z";
    t.library = z / "a" / "b" / "c" / "library";
    t.pack = t.library / "PackA";
    t.scene = t.pack / "IMPORT THESE" / "Main" / "scene.json";
    writeText(t.scene, "{}");
    writeText(t.pack / "meshes" / "actors" / "character" / "animations" / "x.hkx", "hkx");
    t.sexlab = t.library / "SexLab Framework";
    writeText(t.sexlab / "Sound" / "fx" / "SexLab" / "fxSex01" / "000.wav", "LOOSE000");
    writeFile(t.sexlab / "SexLab.bsa", makeBsa(105, 0x107, {{"sound\\fx\\sexlab\\fxsex01", "000.wav", bytesOf("ARCHIVED000")},
                                                            {"sound\\fx\\sexlab\\fxsex01", "010.wav", bytesOf("ARCHIVED010")},
                                                            {"sound\\fx\\test", "a.wav", bytesOf("A")},
                                                            {"sound\\fx\\test", "c.xwm", bytesOf("XWM")}}));
    writeText(t.sexlab / "Broken.bsa", "BSA but not really");
    writeFile(t.sexlab / "Test.esp", testPlugin());
    writeText(t.library / "Not Data" / "readme.txt", "nothing");
    t.ostim = t.library / "OStim pack";
    writeText(t.ostim / "OSoundtracks_Test.ini", "[x]");
    writeText(t.ostim / "OSoundtracks_other.INI", "[y]");
    writeText(t.ostim / "notes.ini", "[z]");
    writeText(t.ostim / "Sound" / "OSoundtracks" / "song.wav", "SONG");
    t.second = t.library.parent_path() / "Second Data";
    writeText(t.second / "Sound" / "fx" / "SexLab" / "fxSex01" / "000.wav", "SECOND000");
    Bytes patch = pluginHeader({"Test.esp"});
    append(patch, group("SOUN", soun(0x01000800, "PatchFX", 0x00000801)));
    writeFile(t.second / "Patch.esp", patch);
    t.nearData = z / "Near Data";
    writeText(t.nearData / "Near.esm", "not even a plugin");
    t.unreached = t.top / "Unreached";
    writeText(t.unreached / "Sound" / "x.wav", "too far");
    return t;
}

void roots(const fs::path& scratch) {
    std::printf("data roots\n");
    const auto t = makeTree(scratch);
    check(looksLikeData(t.sexlab) && looksLikeData(t.ostim) && looksLikeData(t.pack) && looksLikeData(t.nearData) && !looksLikeData(t.library) &&
              !looksLikeData(t.library / "Not Data"),
          "what looks like Data: Sound, meshes, an archive, a plugin, an OSoundtracks ini");
    const auto nearby = nearbyRoots(t.pack / "meshes" / "actors" / "character" / "animations", t.scene);
    const std::vector<fs::path> expected = {t.pack, t.ostim, t.sexlab, t.second, t.nearData};
    bool same = nearby.size() == expected.size();
    for (std::size_t i = 0; same && i < nearby.size(); ++i) same = fs::equivalent(nearby[i], expected[i]);
    for (const auto& folder : nearby) std::printf("         %s\n", folder.u8string().c_str());
    check(same, "near a scene: the pack (from its animations folder), then walking up 8 folders, each folder's Data-like folders by name");
    check(nearbyRoots({}, t.scene).size() == 5 && nearbyRoots(t.pack, {}).size() == 1 && nearbyRoots({}, {}).empty(),
          "either path may be left out");

    const Data data(nearby);
    check(data.roots().size() == 5, "the roots, in order");
    const auto* framework = data.first("Sound\\FX\\SexLab");
    check(framework && fs::equivalent(framework->folder(), t.sexlab), "SexLab's sounds are taken from the first root that has them");
    check(framework && framework->list("sound/fx/sexlab") == std::vector<std::string>{"sound\\fx\\sexlab\\fxsex01\\000.wav", "sound\\fx\\sexlab\\fxsex01\\010.wav"},
          "a root lists loose and archived files together, each once");
    Bytes got;
    std::string error;
    check(framework && framework->read("sound\\fx\\sexlab\\fxsex01\\000.wav", got, error) && textOf(got) == "LOOSE000",
          "a loose file beats the archived one");
    check(framework && framework->read("SOUND/FX/SEXLAB/FXSEX01/010.WAV", got, error) && textOf(got) == "ARCHIVED010",
          "an archived file reads from the root, any case");
    check(framework && fs::equivalent(framework->origin("sound\\fx\\sexlab\\fxsex01\\000.wav"), t.sexlab / "Sound" / "fx" / "SexLab" / "fxSex01" / "000.wav") &&
              fs::equivalent(framework->origin("sound\\fx\\sexlab\\fxsex01\\010.wav"), t.sexlab / "SexLab.bsa") && framework->origin("nope.wav").empty(),
          "where each file is read from");
    check(framework && framework->has("sound\\fx\\test") && !framework->has("sound\\fx\\nothing") && framework->contains("sound\\fx\\test\\a.wav"),
          "a folder only archived is there too");
    check(framework && framework->soundFile("sound\\fx\\test\\c.wav") == "sound\\fx\\test\\c.xwm" && framework->soundFile("sound\\fx\\test\\a.wav") == "sound\\fx\\test\\a.wav" &&
              framework->soundFile("sound\\fx\\test\\none.wav").empty(),
          "a descriptor's .wav found as the .xwm Skyrim keeps");
    const bool leaving = framework && !framework->read("..\\Not Data\\readme.txt", got, error) && !framework->read("C:\\Windows\\win.ini", got, error) &&
                         !framework->read("sound\\..\\..\\Not Data\\readme.txt", got, error) && got.empty();
    check(leaving, "paths leaving the root are refused: " + error);
    bool brokenNamed = false;
    if (framework)
        for (const auto& problem : framework->problems()) brokenNamed = brokenNamed || problem.rfind("Broken.bsa: ", 0) == 0;
    check(brokenNamed && framework && framework->archives().size() == 1, "a damaged archive is passed over and named among the root's problems");
    const auto& ostim = data.roots()[1];
    check(ostim.top("OSoundtracks_*.ini") == std::vector<std::string>{"OSoundtracks_other.INI", "OSoundtracks_Test.ini"} && ostim.top("*.nothing").empty() &&
              ostim.top("notes.in?") == std::vector<std::string>{"notes.ini"},
          "files at a root's top by pattern, any case");
    check(ostim.read(ostim.top("OSoundtracks_*.ini")[1], got, error) && textOf(got) == "[x]", "and read by the name given");

    const auto squish = data.sound("TestSquishFX");
    check(squish && squish->editorId == "TestSquishDescriptor" && squish->plugin == "Test.esp" && squish->root == 2 &&
              squish->files == std::vector<std::string>{"sound\\fx\\test\\a.wav", "sound\\fx\\test\\b.wav"} && squish->looping,
          "a sound by its marker's editor id, through the plugins of every root");
    const auto byForm = data.sound("test.esp", 0x800);
    check(byForm && byForm->editorId == "TestSquishDescriptor", "a sound by plugin and form id");
    const auto master = data.sound("Skyrim.esm", 0x00012345);
    check(master && master->editorId == "MasterDescriptor", "a master's descriptor as a later plugin overrides it");
    const auto patched = data.sound("PatchFX");
    check(patched && patched->editorId == "TestSquishDescriptor" && patched->root == 2,
          "a marker in one root whose descriptor is in another root's plugin");
    check(!data.sound("NoSuchSound") && !data.sound("Skyrim.esm", 0x777) && !data.sound("Nothing.esp", 0x800), "what no plugin has is nothing");
    std::string found;
    check(data.holding("sound\\fx\\test\\c.wav", &found) == framework && found == "sound\\fx\\test\\c.xwm", "the root holding a sound file");
    check(data.holding("sound\\fx\\sexlab\\fxsex01\\000.wav", &found, &data.roots()[3]) == &data.roots()[3] && !data.holding("sound\\nothing.wav"),
          "a preferred root is asked first");

    // The same archive in another Data is the same one opened; changed on disk, it's opened again.
    const Data again({t.sexlab});
    check(again.roots().size() == 1 && framework && again.roots()[0].archives().size() == 1 &&
              again.roots()[0].archives()[0].get() == framework->archives()[0].get() &&
              again.roots()[0].plugins()[0].get() == framework->plugins()[0].get(),
          "archives and plugins are opened once for the session");
    check(Data({t.sexlab, t.sexlab / ".", t.top / "missing", fs::path()}).roots().size() == 1, "repeats and missing folders are left out");
    const auto around = Data::around(t.pack / "meshes" / "actors" / "character" / "animations", t.scene);
    const auto skyrim = skyrimData();
    bool aroundRight = around.roots().size() >= nearby.size() && around.roots().size() <= maxRoots;
    for (std::size_t i = 0; aroundRight && i < nearby.size(); ++i) aroundRight = fs::equivalent(around.roots()[i].folder(), nearby[i]);
    if (aroundRight && !skyrim.empty()) aroundRight = around.roots().size() > nearby.size() && fs::equivalent(around.roots()[nearby.size()].folder(), skyrim);
    check(aroundRight, "around a scene: the roots near it, then Skyrim's Data (" + (skyrim.empty() ? std::string("not installed") : skyrim.u8string()) +
                           "), then Mod Organizer's mods (" + std::to_string(around.roots().size()) + " roots)");

    // Many threads at once, on shared roots and fresh ones.
    std::atomic<int> bad{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i)
        threads.emplace_back([&, i] {
            for (int k = 0; k < 40; ++k) {
                Bytes bytes;
                std::string why;
                const Data fresh(nearbyRoots({}, t.scene));
                const auto& root = i % 2 ? data.roots()[2] : fresh.roots()[2];
                if (!root.read("sound\\fx\\sexlab\\fxsex01\\000.wav", bytes, why) || textOf(bytes) != "LOOSE000") ++bad;
                if (!root.read("sound\\fx\\test\\c.xwm", bytes, why) || textOf(bytes) != "XWM") ++bad;
                const auto sound = (i % 2 ? data : fresh).sound("PatchFX");
                if (!sound || sound->files.size() != 2) ++bad;
            }
        });
    for (auto& thread : threads) thread.join();
    check(bad == 0, "eight threads reading and resolving at once");

    writeFile(t.sexlab / "SexLab.bsa", makeBsa(105, 0x107, {{"sound\\fx\\sexlab\\fxsex01", "010.wav", bytesOf("CHANGED010!")}}));
    const Data changed({t.sexlab});
    check(changed.roots()[0].archives().size() == 1 && changed.roots()[0].archives()[0].get() != framework->archives()[0].get() &&
              changed.roots()[0].read("sound\\fx\\sexlab\\fxsex01\\010.wav", got, error) && textOf(got) == "CHANGED010!",
          "an archive changed on disk is opened again");
    const bool stale = !framework->read("sound\\fx\\sexlab\\fxsex01\\010.wav", got, error) && got.empty();
    check(stale, "one opened before the change refuses to read from it: " + error);
}

void modOrganizer(const fs::path& scratch) {
    std::printf("Mod Organizer 2\n");
    const auto instances = scratch / "mo2";
    const auto base = scratch / "mo2 base";
    std::string escaped;
    for (const char c : base.u8string()) escaped += c == '\\' ? std::string("\\\\") : std::string(1, c);
    writeText(instances / "Skyrim SE" / "ModOrganizer.ini",
              "[General]\r\ngameName=Skyrim Special Edition\r\nselected_profile=@ByteArray(Main Profile)\r\n\r\n[Settings]\r\nbase_directory=@ByteArray(" +
                  escaped + ")\r\nmod_directory=%BASE_DIR%/mods\r\n");
    writeText(base / "mods" / "A Meshes Only" / "meshes" / "x.nif", "nif");
    writeText(base / "mods" / "B Sounds" / "Sound" / "fx" / "y.wav", "wav");
    writeText(base / "mods" / "C Disabled" / "Sound" / "z.wav", "wav");
    writeText(base / "mods" / "D Not Data" / "readme.txt", "text");
    writeText(base / "overwrite" / "SKSE" / "Plugins" / "x.json", "{}");
    writeText(base / "profiles" / "Main Profile" / "modlist.txt",
              "# This file was automatically generated by Mod Organizer.\r\n+A Meshes Only\r\n-C Disabled\r\n+B Sounds\r\n+D Not Data\r\n*DLC: Dawnguard\r\n+..\\..\\escape\r\n");
    writeText(instances / "Fallout" / "ModOrganizer.ini", "[General]\ngameName=Fallout 4\n");
    writeText(instances / "Fallout" / "mods" / "F" / "Sound" / "f.wav", "wav");
    writeText(instances / "Odd" / "ModOrganizer.ini", "[[[\n=\nbase_directory\n[Settings]\nmod_directory=\nprofiles_directory=@ByteArray(\n");
    writeText(instances / "Odd" / "mods" / "E Plugin" / "E.esp", "esp");
    writeText(instances / "No Ini" / "mods" / "G" / "Sound" / "g.wav", "wav");
    const auto mods = modOrganizerMods(instances);
    for (const auto& folder : mods) std::printf("         %s\n", folder.u8string().c_str());
    const std::vector<fs::path> expected = {instances / "Odd" / "mods" / "E Plugin", base / "mods" / "B Sounds", base / "overwrite",
                                            base / "mods" / "A Meshes Only"};
    bool same = mods.size() == expected.size();
    for (std::size_t i = 0; same && i < mods.size(); ++i) same = fs::equivalent(mods[i], expected[i]);
    check(same, "each Skyrim instance's overwrite and enabled mods in priority order, those with sounds first; other games, "
                "disabled mods and odd settings handled");
    check(modOrganizerMods(scratch / "no such folder").empty(), "no instances, no mods");
}

// ---- real files ---------------------------------------------------------------------------------------------------------

std::string lowerName(const fs::path& path) {
    auto name = path.filename().u8string();
    for (auto& c : name) c = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
    return name;
}

// Whether a sound file starts as its kind says: RIFF WAVE or XWMA, or a FUZE wrapping one.
bool soundLooksRight(const std::string& path, const Bytes& b) {
    std::size_t at = 0;
    if (path.size() > 4 && path.compare(path.size() - 4, 4, ".fuz") == 0) {
        if (b.size() < 12 || std::memcmp(b.data(), "FUZE", 4) != 0) return false;
        std::uint32_t lip = 0;
        std::memcpy(&lip, b.data() + 8, 4);
        if (lip > b.size() - 12) return false;
        at = 12 + lip;
    }
    return b.size() - at >= 12 && std::memcmp(b.data() + at, "RIFF", 4) == 0 &&
           (std::memcmp(b.data() + at + 8, "WAVE", 4) == 0 || std::memcmp(b.data() + at + 8, "XWMA", 4) == 0);
}

void realArchives(const std::vector<fs::path>& files, bool everything) {
    std::printf("real archives (%zu)\n", files.size());
    const auto start = std::chrono::steady_clock::now();
    std::size_t opened = 0, entries = 0, sounds = 0, soundsOk = 0, read = 0, bytes = 0;
    std::vector<std::string> failed;
    for (const auto& file : files) {
        Bsa bsa;
        std::string error;
        if (!bsa.open(file, error)) {
            failed.push_back(file.filename().u8string() + ": " + error);
            continue;
        }
        ++opened;
        for (const auto& path : bsa.list("")) {
            ++entries;
            const auto dot = path.rfind('.');
            const auto type = dot == std::string::npos ? std::string() : path.substr(dot);
            const bool sound = type == ".wav" || type == ".xwm" || type == ".fuz";
            if (!sound && !everything) continue;
            Bytes got;
            if (!bsa.read(path, got, error)) {
                failed.push_back(file.filename().u8string() + " " + path + ": " + error);
                continue;
            }
            ++read;
            bytes += got.size();
            if (!sound) continue;
            ++sounds;
            if (soundLooksRight(path, got)) ++soundsOk;
            else failed.push_back(file.filename().u8string() + " " + path + ": doesn't start as a " + type + " does");
        }
    }
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("         %zu of %zu archives opened, %zu entries, %zu read (%.1f MB), %zu sounds of which %zu start right, %.1f s\n", opened,
                files.size(), entries, read, bytes / 1048576.0, sounds, soundsOk, seconds);
    const char* knownBad = "ocw_mgr20_ocw_mgr20decline_00f84e80_1.fuz";
    std::size_t unexpected = 0, known = 0;
    for (const auto& line : failed) {
        const bool isKnown = line.find(knownBad) != std::string::npos;
        std::printf("         %s %s\n", isKnown ? "(known bad)" : "FAILED", line.c_str());
        (isKnown ? known : unexpected) += 1;
    }
    check(opened == files.size(), "every real archive opens");
    check(unexpected == 0, "every real sound reads and starts as its kind says" + std::string(everything ? ", every other file reads" : ""));
    const bool hasOcw = std::any_of(files.begin(), files.end(), [](const fs::path& f) { return lowerName(f) == "ocw_obscure's_collegeofwinterhold.bsa"; });
    if (hasOcw) check(known == 1, "OCW's damaged .fuz is caught cleanly");
}

void realPlugins(const std::vector<fs::path>& files) {
    std::printf("real plugins (%zu)\n", files.size());
    std::size_t opened = 0, descriptors = 0, markers = 0;
    for (const auto& file : files) {
        Plugin plugin;
        std::string error;
        if (!plugin.open(file, error)) {
            std::printf("         FAILED %s: %s\n", file.filename().u8string().c_str(), error.c_str());
            continue;
        }
        ++opened;
        descriptors += plugin.descriptors().size();
        markers += plugin.markers().size();
        bool quotes = false;
        for (const auto& d : plugin.descriptors())
            for (const auto& f : d.files) quotes = quotes || f.find('"') != std::string::npos || f.rfind("sound\\", 0) != 0;
        if (quotes) check(false, file.filename().u8string() + ": every descriptor's file is under sound\\ with no quote");
        const auto name = lowerName(file);
        if (name == "sexlab.esm") {
            check(plugin.descriptors().size() == 97 && plugin.markers().size() == 96, "SexLab.esm: 97 descriptors, 96 markers");
            const auto* squish = plugin.descriptor("SexLabSquishingFX");
            std::vector<std::string> expected;
            for (const char* n : {"000", "001", "003", "004", "005", "006", "007", "008", "009"})
                expected.push_back(std::string("sound\\fx\\sexlab\\fxsex01\\") + n + ".wav");
            auto files_ = squish ? squish->files : std::vector<std::string>();
            std::sort(files_.begin(), files_.end());
            check(squish && squish->editorId == "SexLabSquishingDescriptor" && files_ == expected && !squish->looping,
                  "SexLab.esm: SexLabSquishingFX is the nine fxSex01 files (no 002)");
            check(plugin.marker("SexLab.esm", 0x065A31) && plugin.marker("SexLab.esm", 0x065A31)->editorId == "SexLabSquishingFX",
                  "SexLab.esm: SexLabSquishingFX is form 065A31");
            // The plugin's own folder as Data: SexLab P+ keeps its sounds loose beside it.
            const Data data({file.parent_path()});
            const auto sound = data.sound("SexLab.esm", 0x065A34);
            std::size_t readable = 0;
            if (sound)
                for (const auto& f : sound->files) {
                    Bytes b;
                    std::string why;
                    readable += data.roots()[sound->root].read(f, b, why) && soundLooksRight(f, b) ? 1 : 0;
                }
            check(sound && sound->editorId == "SexLabOrgasmDescriptor" && sound->files.size() == 2 && readable == 2,
                  "SexLab.esm beside its Sound folder: the orgasm effect's two files read from disk");
        } else if (name == "windhelmsse.esp") {
            check(plugin.descriptors().size() == 18 && plugin.markers().size() == 21 && plugin.masters().size() == 5,
                  "WindhelmSSE.esp: 18 descriptors, 21 markers, 5 masters");
            const Data data({file.parent_path()});
            const auto crowd = data.sound("00CrowdYeah");
            std::size_t readable = 0;
            if (crowd)
                for (const auto& f : crowd->files) {
                    std::string held;
                    const auto* root = data.holding(f, &held);
                    Bytes b;
                    std::string why;
                    readable += root && root->read(held, b, why) && soundLooksRight(held, b) ? 1 : 0;
                    std::printf("         %s -> %s\n", f.c_str(), held.c_str());
                }
            check(crowd && crowd->editorId == "00CrowdCheer" && crowd->files.size() == 2 && readable == 2,
                  "WindhelmSSE.esp: 00CrowdYeah's two files are read from WindhelmSSE.bsa");
            check(!data.sound("0WHDistantScreams"), "WindhelmSSE.esp: a marker whose descriptor is in the missing Skyrim.esm is nothing, cleanly");
        }
    }
    std::printf("         %zu of %zu plugins opened, %zu descriptors, %zu markers\n", opened, files.size(), descriptors, markers);
    check(opened == files.size(), "every real plugin opens");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const auto scratch = fs::temp_directory_path() / ("faps-skydata-tests-" + std::to_string(_getpid()));
    std::error_code ignored;
    fs::remove_all(scratch, ignored);
    fs::create_directories(scratch, ignored);

    std::vector<fs::path> archiveFiles, pluginFiles, given;
    bool everything = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wstring(argv[i]) == L"--all" || std::wstring(argv[i]) == L"--thorough") {
            (std::wstring(argv[i]) == L"--all" ? everything : thorough) = true;
            continue;
        }
        given.push_back(argv[i]);
    }
    if (given.empty()) {
        const auto skyrim = skyrimData();
        std::printf("Skyrim Special Edition's Data: %s\n", skyrim.empty() ? "not found, so no real files are checked" : skyrim.u8string().c_str());
        if (!skyrim.empty()) given.push_back(skyrim);
    }
    for (const auto& item : given) {
        const auto add = [&](const fs::path& file) {
            const auto name = lowerName(file);
            const auto type = name.size() > 4 ? name.substr(name.size() - 4) : std::string();
            if (type == ".bsa") archiveFiles.push_back(file);
            else if (type == ".esm" || type == ".esp" || type == ".esl") pluginFiles.push_back(file);
        };
        if (fs::is_directory(item, ignored)) {
            for (auto it = fs::directory_iterator(item, ignored); !ignored && it != fs::directory_iterator(); it.increment(ignored))
                if (it->is_regular_file(ignored)) add(it->path());
        } else if (fs::is_regular_file(item, ignored)) {
            add(item);
        } else {
            check(false, "the file or folder given is there: " + item.u8string());
        }
    }
    const auto timed = [](const char* what, auto&& run) {
        const auto start = std::chrono::steady_clock::now();
        run();
        std::printf("         (%s: %.1f s)\n", what, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    };
    timed("paths", [] { hashAndPaths(); });
    timed("compression", [] { compression(); });
    timed("archives", [&] { archives(scratch); });
    timed("plugins", [&] { plugins(scratch); });
    timed("crafted files", [&] { craftedFiles(scratch); });
    timed("roots", [&] { roots(scratch); });
    timed("mod organizer", [&] { modOrganizer(scratch); });
    if (!archiveFiles.empty()) realArchives(archiveFiles, everything);
    if (!pluginFiles.empty()) realPlugins(pluginFiles);

    fs::remove_all(scratch, ignored);
    std::printf("skydata: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
