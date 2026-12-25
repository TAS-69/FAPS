// Skyrim's sounds made playable (core/skyaudio.h): an xWMA comes out as a WAV of the same packets with the decoder
// settings Windows needs, a .fuz gives up its sound, WAVs and MP3s pass as they are; damaged, cut and made-up files are
// refused with a reason and never read past. Pass .xwm, .fuz, .wav or .mp3 files, or folders of them, to convert every
// one as well (Skyrim's own sounds cannot ship with F.A.P.S, so the built-in cases are made here).
#include "../core/skyaudio.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <vector>

using namespace faps::skyrim;
using Bytes = std::vector<unsigned char>;

namespace {

int failures = 0, checks = 0;
void check(bool ok, const char* what) {
    ++checks;
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

void add(Bytes& b, const void* p, std::size_t n) {
    const auto* from = static_cast<const unsigned char*>(p);
    b.insert(b.end(), from, from + n);
}
void add16(Bytes& b, unsigned v) { add(b, &v, 2); }
void add32(Bytes& b, unsigned v) { add(b, &v, 4); }
unsigned get16(const Bytes& b, std::size_t at) { return unsigned(b[at] | b[at + 1] << 8); }
unsigned get32(const Bytes& b, std::size_t at) {
    return unsigned(b[at]) | unsigned(b[at + 1]) << 8 | unsigned(b[at + 2]) << 16 | unsigned(b[at + 3]) << 24;
}
void set32(Bytes& b, std::size_t at, unsigned v) { std::memcpy(b.data() + at, &v, 4); }

void chunk(Bytes& b, const char* id, const Bytes& body, bool pad = true) {
    add(b, id, 4);
    add32(b, unsigned(body.size()));
    add(b, body.data(), body.size());
    if (pad && (body.size() & 1)) b.push_back(0);
}
Bytes riff(const char* form, const Bytes& chunks) {
    Bytes b;
    add(b, "RIFF", 4);
    add32(b, unsigned(chunks.size() + 4));
    add(b, form, 4);
    add(b, chunks.data(), chunks.size());
    return b;
}
Bytes fmtOf(unsigned tag, unsigned channels, unsigned rate, unsigned avg, unsigned align, unsigned bits, int cbSize = -1) {
    Bytes f;
    add16(f, tag);
    add16(f, channels);
    add32(f, rate);
    add32(f, avg);
    add16(f, align);
    add16(f, bits);
    if (cbSize >= 0) add16(f, unsigned(cbSize));
    return f;
}
Bytes pattern(std::size_t n, unsigned seed) {
    Bytes b(n);
    for (std::size_t i = 0; i < n; ++i) b[i] = static_cast<unsigned char>((i * 131 + seed * 17) >> 1);
    return b;
}

// An xWMA as Skyrim's are: fmt of 18 bytes (cbSize 0), dpds, whole packets of data.
struct XwmaShape {
    unsigned tag = 0x161, channels = 1, rate = 44100, packet = 1487, packets = 5;
    bool dpds = true;
};
Bytes xwma(const XwmaShape& s, unsigned seed = 1) {
    Bytes chunks, d;
    chunk(chunks, "fmt ", fmtOf(s.tag, s.channels, s.rate, 20000, s.packet, 16, 0));
    if (s.dpds) {
        for (unsigned i = 1; i <= s.packets; ++i) add32(d, i * 2048 * 2 * s.channels);
        chunk(chunks, "dpds", d);
    }
    chunk(chunks, "data", pattern(std::size_t(s.packet) * s.packets, seed));
    return riff("XWMA", chunks);
}
Bytes pcmWave(unsigned channels, unsigned rate, unsigned bits, unsigned frames, bool list = false) {
    Bytes chunks;
    const unsigned align = channels * bits / 8;
    chunk(chunks, "fmt ", fmtOf(1, channels, rate, rate * align, align, bits));
    if (list) chunk(chunks, "LIST", pattern(25, 3));
    chunk(chunks, "data", pattern(std::size_t(frames) * align, 2));
    return riff("WAVE", chunks);
}
Bytes fuz(const Bytes& inner, unsigned lip = 37, unsigned version = 1) {
    Bytes b;
    add(b, "FUZE", 4);
    add32(b, version);
    add32(b, lip);
    const auto l = pattern(lip, 9);
    add(b, l.data(), l.size());
    add(b, inner.data(), inner.size());
    return b;
}
// MPEG-1 layer III, 128 kb/s, 44.1 kHz: 417-byte frames.
Bytes mp3(int frames, bool id3) {
    Bytes b;
    if (id3) {
        const unsigned char tag[]{'I', 'D', '3', 3, 0, 0, 0, 0, 1, 0};  // 128 bytes of tag after its header
        add(b, tag, sizeof tag);
        const auto body = pattern(128, 4);
        add(b, body.data(), body.size());
        b.insert(b.end(), 7, 0);  // padding before the first frame
    }
    for (int i = 0; i < frames; ++i) {
        const unsigned char header[]{0xFF, 0xFB, 0x90, 0x44};
        add(b, header, 4);
        const auto body = pattern(413, unsigned(i));
        add(b, body.data(), body.size());
    }
    return b;
}

// MPEG-1 layer II (MP2), 192 kb/s, 44.1 kHz: 626-byte frames.
Bytes mp2(int frames) {
    Bytes b;
    for (int i = 0; i < frames; ++i) {
        const unsigned char header[]{0xFF, 0xFD, 0xA0, 0x04};
        add(b, header, 4);
        const auto body = pattern(622, unsigned(i));
        add(b, body.data(), body.size());
    }
    return b;
}

bool refused(const Bytes& b, const char* expect = nullptr) {
    PlayableAudio out;
    std::string error;
    const bool ok = makePlayable(b, out, error);
    if (ok) return false;
    if (error.empty()) return false;
    if (expect && error.find(expect) == std::string::npos) {
        std::printf("  refused, but with \"%s\"\n", error.c_str());
        return false;
    }
    return out.bytes.empty();
}

// What any accepted result must be, whatever went in: bytes under a known extension, a WAV that reads back as itself.
bool sane(const PlayableAudio& out, std::size_t inputSize) {
    if (out.bytes.empty() || out.bytes.size() > inputSize + 64) return false;
    if (out.extension == L".mp3") return out.kind == AudioKind::mp3;
    if (out.extension != L".wav" || out.bytes.size() < 12 || std::memcmp(out.bytes.data(), "RIFF", 4) != 0) return false;
    PlayableAudio again;
    std::string error;
    if (!makePlayable(out.bytes, again, error) || again.bytes != out.bytes) return false;
    return again.channels == out.channels && again.rate == out.rate;
}

void syntheticCases() {
    // ---- sniffing
    {
        const auto x = xwma({});
        check(sniffAudio(x.data(), x.size()) == AudioKind::xwma, "an xWMA is seen as one");
        const auto f = fuz(x);
        check(sniffAudio(f.data(), f.size()) == AudioKind::fuz, "a FUZ is seen as one");
        const auto w = pcmWave(2, 44100, 16, 100);
        check(sniffAudio(w.data(), w.size()) == AudioKind::wavePcm, "a PCM WAV is seen as one");
        Bytes floats;
        chunk(floats, "fmt ", fmtOf(3, 1, 48000, 192000, 4, 32));
        chunk(floats, "data", pattern(400, 1));
        const auto fw = riff("WAVE", floats);
        check(sniffAudio(fw.data(), fw.size()) == AudioKind::waveOther, "a float WAV is another WAV");
        const auto m = mp3(3, false), mi = mp3(3, true);
        check(sniffAudio(m.data(), m.size()) == AudioKind::mp3, "MP3 frames are an MP3");
        check(sniffAudio(mi.data(), mi.size()) == AudioKind::mp3, "an ID3 tag then MP3 frames is an MP3");
        check(sniffAudio(nullptr, 100) == AudioKind::unknown && sniffAudio(m.data(), 0) == AudioKind::unknown &&
                  sniffAudio(m.data(), 3) == AudioKind::unknown,
              "nothing, or too little, is nothing known");
        // ADTS AAC: the same sync bits, layer 0.
        Bytes aac;
        for (int i = 0; i < 3; ++i) {
            const unsigned char h[]{0xFF, 0xF1, 0x50, 0x80, 0x10, 0x1F, 0xFC};
            add(aac, h, sizeof h);
            aac.resize(aac.size() + 121, 0);
        }
        check(sniffAudio(aac.data(), aac.size()) == AudioKind::unknown, "AAC is not taken for MP3");
        Bytes id3aac(mi.begin(), mi.begin() + 145);
        add(id3aac, aac.data(), aac.size());
        check(sniffAudio(id3aac.data(), id3aac.size()) == AudioKind::unknown, "an ID3 tag before AAC is not an MP3");
        // One MP3-like header whose frame is followed by something else.
        auto lone = m;
        lone[417] = 0x12;
        check(sniffAudio(lone.data(), lone.size()) == AudioKind::unknown, "a lone MP3-like header is not enough");
        const auto avi = riff("AVI ", Bytes(16, 0));
        check(sniffAudio(avi.data(), avi.size()) == AudioKind::unknown, "a RIFF of video is not a sound");
        const char ogg[] = "OggS\0\x02\0\0\0\0\0\0\0\0";
        Bytes o(ogg, ogg + sizeof ogg);
        check(sniffAudio(o.data(), o.size()) == AudioKind::unknown && refused(o, "OGG"), "OGG is refused by name");
    }

    // ---- xWMA rewritten as a WAVE
    // Packet sizes and formats as Skyrim's own files have them.
    const XwmaShape shapes[]{{}, {0x161, 2, 48000, 1008, 7}, {0x161, 2, 32000, 2304, 3}, {0x161, 1, 44100, 2230, 1}, {0x161, 2, 44100, 8917, 2}};
    for (const auto& s : shapes) {
        const auto in = xwma(s);
        PlayableAudio out;
        std::string error;
        const bool ok = makePlayable(in, out, error);
        check(ok, "an xWMA converts");
        if (!ok) {
            std::printf("  %s\n", error.c_str());
            continue;
        }
        const std::size_t data = std::size_t(s.packet) * s.packets;
        const auto& w = out.bytes;
        check(out.kind == AudioKind::xwma && out.extension == L".wav" && !out.fromFuz, "an xWMA becomes a WAV");
        check(w.size() == 56 + data + (data & 1), "the WAV is the header and the packets, padded to even");
        check(std::memcmp(w.data(), "RIFF", 4) == 0 && get32(w, 4) == w.size() - 8 && std::memcmp(w.data() + 8, "WAVEfmt ", 8) == 0,
              "the WAV's RIFF header is whole");
        check(get32(w, 16) == 28 && std::memcmp(w.data() + 20, in.data() + 20, 16) == 0, "the fmt keeps the 16 stored bytes");
        check(get16(w, 36) == 10 && get32(w, 38) == 2048 && get16(w, 42) == 0x1F && get32(w, 44) == 0,
              "the fmt carries the decoder settings, encode options 0x1F");
        check(std::memcmp(w.data() + 48, "data", 4) == 0 && get32(w, 52) == data, "the data chunk holds every packet");
        const auto packetsAt = in.size() - data - (data & 1);
        check(std::memcmp(w.data() + 56, in.data() + packetsAt, data) == 0, "the packets are copied as they are");
        check(out.channels == s.channels && out.rate == s.rate, "channels and rate come from the fmt");
        check(out.frames == std::uint64_t(s.packets) * 2048, "the frames come from the last dpds entry");
        check(sane(out, in.size()), "the WAV converts again as itself");
    }
    {
        XwmaShape s;
        s.dpds = false;
        PlayableAudio out;
        std::string error;
        check(makePlayable(xwma(s), out, error) && out.frames == 0, "an xWMA without dpds still converts, its length unknown");
        auto in = xwma({});
        set32(in, 12 + 26 + 8, 99999999);  // the first dpds entry above the later ones
        check(makePlayable(in, out, error) && out.frames == 0, "a dpds that goes backwards says nothing");
    }
    {
        XwmaShape pro;
        pro.tag = 0x162;
        check(refused(xwma(pro), "WMA Pro"), "WMA Pro xWMA is refused by name");
        XwmaShape pcm;
        pcm.tag = 1;
        check(refused(xwma(pcm)), "an xWMA of another codec is refused");
        for (unsigned channels : {0u, 3u, 6u}) {
            XwmaShape s;
            s.channels = channels;
            check(refused(xwma(s), "channel"), "an xWMA with no channels, or more than two, is refused");
        }
        for (unsigned rate : {0u, 7999u, 200000u}) {
            XwmaShape s;
            s.rate = rate;
            check(refused(xwma(s), "rate"), "an xWMA at an impossible rate is refused");
        }
        XwmaShape empty;
        empty.packets = 0;
        empty.dpds = false;
        check(refused(xwma(empty), "no sound"), "an xWMA with no packets is refused");
        auto zero = xwma({});
        zero[20 + 12] = zero[20 + 13] = 0;  // nBlockAlign
        check(refused(zero, "damaged"), "an xWMA with no packet size is refused");
        auto part = xwma({});
        part.pop_back();  // the pad byte after 5 odd-sized packets
        set32(part, 4, unsigned(part.size() - 8));
        const auto dataAt = part.size() - 1487 * 5 - 8;
        set32(part, dataAt + 4, 1487 * 5 - 1);
        check(refused(part, "cut short"), "an xWMA with part of a packet is refused");
        auto cut = xwma({});
        cut.resize(cut.size() - 100);
        check(refused(cut, "cut short"), "an xWMA cut short is refused");
        Bytes noFmt;
        chunk(noFmt, "data", pattern(1487, 1));
        check(refused(riff("XWMA", noFmt), "no format"), "an xWMA without fmt is refused");
        Bytes shortFmt;
        chunk(shortFmt, "fmt ", Bytes(14, 1));
        chunk(shortFmt, "data", pattern(1487, 1));
        check(refused(riff("XWMA", shortFmt), "no format"), "an xWMA with a short fmt is refused");
        Bytes noData;
        chunk(noData, "fmt ", fmtOf(0x161, 1, 44100, 20000, 1487, 16, 0));
        check(refused(riff("XWMA", noData), "no sound"), "an xWMA without data is refused");
    }

    // ---- FUZ
    {
        const auto inner = xwma({});
        PlayableAudio direct, wrapped;
        std::string error;
        makePlayable(inner, direct, error);
        check(makePlayable(fuz(inner), wrapped, error) && wrapped.fromFuz && wrapped.kind == AudioKind::xwma &&
                  wrapped.bytes == direct.bytes && wrapped.frames == direct.frames,
              "a FUZ gives up its xWMA, converted as any other");
        check(makePlayable(fuz(inner, 0), wrapped, error) && wrapped.bytes == direct.bytes, "a FUZ without lip data works");
        const auto wav = pcmWave(1, 44100, 16, 300);
        check(makePlayable(fuz(wav, 1552), wrapped, error) && wrapped.kind == AudioKind::wavePcm && wrapped.bytes == wav && wrapped.fromFuz,
              "a FUZ of a WAV gives the WAV as it is");
        check(refused(fuz(inner, 37, 2), "FUZ"), "a FUZ of another version is refused");
        auto beyond = fuz(inner);
        set32(beyond, 8, unsigned(beyond.size()));
        check(refused(beyond, "FUZ"), "a FUZ whose lip data runs past the end is refused");
        auto exact = fuz(inner);
        set32(exact, 8, unsigned(exact.size() - 12));
        check(refused(exact, "FUZ"), "a FUZ of lip data alone is refused");
        check(refused(fuz(pattern(3000, 5)), "FUZ"), "a FUZ of noise is refused");
        check(refused(fuz(fuz(inner)), "FUZ"), "a FUZ inside a FUZ is refused");
        check(refused(fuz(mp3(3, false)), "FUZ"), "a FUZ of an MP3 is refused");
        const unsigned char head[]{'F', 'U', 'Z', 'E', 1, 0, 0, 0};
        check(refused(Bytes(head, head + sizeof head)), "a FUZ header alone is refused");
    }

    // ---- WAV as it is
    {
        const struct { Bytes file; unsigned frames; } waves[]{
            {pcmWave(1, 44100, 16, 500), 500}, {pcmWave(2, 44100, 16, 500, true), 500}, {pcmWave(1, 48000, 24, 333), 333},
            {pcmWave(2, 22050, 8, 77), 77}};
        for (const auto& w : waves) {
            PlayableAudio out;
            std::string error;
            check(makePlayable(w.file, out, error) && out.bytes == w.file && out.kind == AudioKind::wavePcm && out.extension == L".wav",
                  "a PCM WAV passes as it is");
            check(out.frames == w.frames, "a PCM WAV's frames are its data over its block size");
        }
        // WAVE_FORMAT_EXTENSIBLE with the PCM sub-format.
        Bytes ext = fmtOf(0xFFFE, 2, 48000, 48000 * 6, 6, 24, 22);
        add16(ext, 24);
        add32(ext, 3);
        const unsigned char pcmGuid[]{1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71};
        add(ext, pcmGuid, 16);
        Bytes chunks;
        chunk(chunks, "fmt ", ext);
        chunk(chunks, "data", pattern(600, 1));
        PlayableAudio out;
        std::string error;
        check(makePlayable(riff("WAVE", chunks), out, error) && out.kind == AudioKind::wavePcm && out.frames == 100,
              "an extensible PCM WAV is PCM");
        Bytes floats;
        chunk(floats, "fmt ", fmtOf(3, 1, 48000, 192000, 4, 32));
        chunk(floats, "data", pattern(400, 1));
        const auto fw = riff("WAVE", floats);
        check(makePlayable(fw, out, error) && out.kind == AudioKind::waveOther && out.bytes == fw && out.frames == 0,
              "a WAV of another codec passes for Windows to decide");
        // Odd chunks before the data, with their pad byte; junk after it that runs past the end.
        Bytes odd;
        chunk(odd, "junk", pattern(3, 1));
        chunk(odd, "fmt ", fmtOf(1, 1, 44100, 88200, 2, 16));
        chunk(odd, "data", pattern(200, 1));
        odd.insert(odd.end(), {'L', 'I', 'S', 'T', 0xFF, 0xFF, 0, 0, 1, 2});
        check(makePlayable(riff("WAVE", odd), out, error) && out.frames == 100, "odd chunks and a broken tail do not hide the sound");
        // A RIFF size that is wrong does not matter; the chunks do.
        auto wrong = pcmWave(1, 44100, 16, 50);
        set32(wrong, 4, 0xFFFFFFF0u);
        check(makePlayable(wrong, out, error) && out.frames == 50, "a WAV with a wrong RIFF size still plays");

        check(refused(riff("WAVE", Bytes{}), "no format"), "a WAV without fmt is refused");
        Bytes noData;
        chunk(noData, "fmt ", fmtOf(1, 1, 44100, 88200, 2, 16));
        check(refused(riff("WAVE", noData), "no sound"), "a WAV without data is refused");
        Bytes emptyData = noData;
        chunk(emptyData, "data", Bytes{});
        check(refused(riff("WAVE", emptyData), "no sound"), "a WAV with empty data is refused");
        auto cut = pcmWave(1, 44100, 16, 500);
        cut.resize(cut.size() - 10);
        check(refused(cut, "cut short"), "a WAV cut short is refused");
        Bytes badAlign;
        chunk(badAlign, "fmt ", fmtOf(1, 2, 44100, 88200, 2, 16));
        chunk(badAlign, "data", pattern(100, 1));
        check(refused(riff("WAVE", badAlign), "damaged"), "a PCM WAV whose block size does not fit is refused");
        Bytes oddBits;
        chunk(oddBits, "fmt ", fmtOf(1, 1, 44100, 88200, 2, 12));
        chunk(oddBits, "data", pattern(100, 1));
        check(refused(riff("WAVE", oddBits), "damaged"), "a PCM WAV of 12 bits is refused");
        Bytes noBlock;
        chunk(noBlock, "fmt ", fmtOf(2, 1, 44100, 88200, 0, 4));
        chunk(noBlock, "data", pattern(100, 1));
        check(refused(riff("WAVE", noBlock), "damaged"), "a WAV with no block size is refused");
        const std::pair<unsigned, unsigned> impossible[]{{0, 44100}, {9, 44100}, {1, 0}, {1, 4000}, {1, 400000}};
        for (const auto& [channels, rate] : impossible) {
            Bytes b;
            chunk(b, "fmt ", fmtOf(1, channels, rate, rate * 2, 2 * channels, 16));
            chunk(b, "data", pattern(100, 1));
            check(refused(riff("WAVE", b), "channel"), "a WAV with impossible channels or rate is refused");
        }
        // WMA in a WAV without the decoder settings: fixed as an xWMA would be.
        Bytes wma;
        chunk(wma, "fmt ", fmtOf(0x161, 2, 44100, 16000, 2230, 16, 0));
        chunk(wma, "data", pattern(2230 * 2, 1));
        check(makePlayable(riff("WAVE", wma), out, error) && out.kind == AudioKind::xwma && get16(out.bytes, 42) == 0x1F && out.frames == 0,
              "WMA in a WAV without its settings gets them");
        Bytes wmaSet;
        chunk(wmaSet, "fmt ", [] {
            auto f = fmtOf(0x161, 2, 44100, 16000, 2230, 16, 10);
            add32(f, 2048);
            add16(f, 0x17);
            add32(f, 0);
            return f;
        }());
        chunk(wmaSet, "data", pattern(2230 * 2, 1));
        const auto ws = riff("WAVE", wmaSet);
        check(makePlayable(ws, out, error) && out.kind == AudioKind::waveOther && out.bytes == ws, "WMA in a WAV with its settings passes as it is");
    }

    // ---- MP3 as it is
    {
        for (const bool id3 : {false, true}) {
            const auto in = mp3(4, id3);
            PlayableAudio out;
            std::string error;
            check(makePlayable(in, out, error) && out.kind == AudioKind::mp3 && out.extension == L".mp3" && out.bytes == in && out.frames == 0,
                  "an MP3 passes as it is, stored as .mp3");
        }
        check(refused(mp3(1, true), nullptr) == false, "a one-frame MP3 is still an MP3");
        const auto two = mp2(3);
        PlayableAudio out;
        std::string error;
        check(sniffAudio(two.data(), two.size()) == AudioKind::mp3 && makePlayable(two, out, error) && out.extension == L".mp3" && out.bytes == two,
              "MP2 frames pass as an MP3, which Windows plays");
        auto mixed = mp3(2, false);
        const auto tail = mp2(2);
        mixed.resize(417);
        add(mixed, tail.data(), tail.size());
        check(sniffAudio(mixed.data(), mixed.size()) == AudioKind::unknown, "frames of two different layers are not taken for one stream");
        auto tagOnly = mp3(0, true);
        check(refused(tagOnly, "not a sound"), "an ID3 tag with no frames is refused");
        auto tagPast = mp3(3, true);
        tagPast[8] = 0x7F;  // a tag larger than the file
        check(refused(tagPast, "not a sound"), "an ID3 tag that runs past the end is refused");
    }

    // ---- garbage and limits
    {
        check(refused(Bytes{}, "not a sound"), "nothing is refused");
        PlayableAudio out;
        std::string error;
        check(!makePlayable(nullptr, 1000, out, error) && !error.empty(), "a null pointer is refused");
        Bytes huge(maxAudioBytes + 1, 0);
        std::memcpy(huge.data(), "FUZE", 4);
        check(refused(huge, "256 MB"), "a sound over the size limit is refused");
        huge = {};
        check(refused(pattern(5000, 3), "not a sound"), "noise is refused");
        check(!readPlayable(L"Z:\\no such folder\\nothing.xwm", out, error) && !error.empty(), "a missing file is refused");
    }
}

// Every prefix of each made file, and thousands of damaged copies: never a crash, never a result that is not sound.
void damagedCopies() {
    XwmaShape odd;
    odd.packets = 3;
    const std::vector<Bytes> samples{xwma(odd), fuz(xwma({}, 2)), fuz(pcmWave(1, 44100, 16, 64)), pcmWave(2, 48000, 24, 40, true), mp3(3, true),
                                     mp3(3, false)};
    int accepted = 0, tries = 0;
    for (const auto& sample : samples)
        for (std::size_t n = 0; n <= sample.size(); ++n) {
            PlayableAudio out;
            std::string error;
            ++tries;
            if (makePlayable(sample.data(), n, out, error)) {
                ++accepted;
                if (!sane(out, n)) {
                    check(false, "a cut copy gives a result that does not read back");
                    break;
                }
            } else if (error.empty() || !out.bytes.empty()) {
                check(false, "a refusal always has a reason and no bytes");
                break;
            }
        }
    std::mt19937 random(1234);
    for (int i = 0; i < 40000; ++i) {
        auto copy = samples[std::size_t(i) % samples.size()];
        const int edits = 1 + int(random() % 6);
        for (int e = 0; e < edits; ++e) {
            const auto at = random() % copy.size();
            switch (random() % 4) {
            case 0: copy[at] = static_cast<unsigned char>(random()); break;
            case 1: if (at + 4 <= copy.size()) set32(copy, at, unsigned(random())); break;  // sizes above all
            case 2: if (at + 4 <= copy.size()) set32(copy, at, unsigned(random() % 4096)); break;
            default: copy.resize(at); break;
            }
            if (copy.empty()) copy.push_back(0);
        }
        PlayableAudio out;
        std::string error;
        ++tries;
        if (makePlayable(copy, out, error)) {
            ++accepted;
            if (!sane(out, copy.size())) {
                check(false, "a damaged copy gives a result that does not read back");
                break;
            }
        } else if (error.empty()) {
            check(false, "a refusal always has a reason");
            break;
        }
    }
    // Noise behind each magic.
    const std::string heads[]{std::string("RIFF\x40\0\0\0WAVEfmt ", 16), std::string("RIFF\x40\0\0\0XWMAfmt ", 16),
                              std::string("FUZE\x01\0\0\0", 8), std::string("ID3\x03\0\0\0\0\0\x10", 10), "\xFF\xFB\x90\x44", ""};
    for (int i = 0; i < 20000; ++i) {
        Bytes b(random() % 600);
        for (auto& c : b) c = static_cast<unsigned char>(random());
        const auto& head = heads[i % 6];
        for (std::size_t k = 0; k < head.size() && k < b.size(); ++k) b[k] = static_cast<unsigned char>(head[k]);
        PlayableAudio out;
        std::string error;
        ++tries;
        sniffAudio(b.data(), b.size());
        if (makePlayable(b, out, error) && !sane(out, b.size())) {
            check(false, "noise gives a result that does not read back");
            break;
        }
    }
    std::printf("damaged and made-up files: %d tried, %d accepted, none read past or gave a bad result\n", tries, accepted);
}

// ---- real files: each one converted, its sizes checked against a reading of its own made here.
struct Expect {
    bool wellFormed = false;
    bool xwma = false, dpds = false;
    std::size_t inner = 0, innerSize = 0, dataSize = 0;
};
Expect inspect(const Bytes& b) {
    Expect e;
    std::size_t at = 0;
    if (b.size() >= 12 && std::memcmp(b.data(), "FUZE", 4) == 0) {
        const std::size_t lip = get32(b, 8);
        if (lip > b.size() - 12) return e;
        at = 12 + lip;
    }
    e.inner = at;
    e.innerSize = b.size() - at;
    if (b.size() - at < 12 || std::memcmp(b.data() + at, "RIFF", 4) != 0) {
        if (at == 0 && b.size() >= 3 && (std::memcmp(b.data(), "ID3", 3) == 0 || (b[0] == 0xFF && (b[1] & 0xE0) == 0xE0))) e.wellFormed = true;
        return e;
    }
    e.xwma = std::memcmp(b.data() + at + 8, "XWMA", 4) == 0;
    bool fmt = false, data = false;
    for (std::size_t p = at + 12; p + 8 <= b.size();) {
        const std::size_t size = get32(b, p + 4);
        if (size > b.size() - p - 8) break;
        if (std::memcmp(b.data() + p, "fmt ", 4) == 0) fmt = size >= 16;
        if (std::memcmp(b.data() + p, "dpds", 4) == 0) e.dpds = size >= 4;
        if (std::memcmp(b.data() + p, "data", 4) == 0 && !data) {
            data = size > 0;
            e.dataSize = size;
        }
        p += 8 + size + (size & 1);
    }
    e.wellFormed = fmt && data;
    return e;
}

void realFiles(const std::vector<std::filesystem::path>& where) {
    std::map<std::string, int> tally;
    int files = 0;
    const auto one = [&](const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        const Bytes bytes((std::istreambuf_iterator<char>(in)), {});
        ++files;
        PlayableAudio out;
        std::string error;
        const auto sniffed = sniffAudio(bytes.data(), bytes.size());
        const auto e = inspect(bytes);
        if (!readPlayable(file, out, error)) {
            ++tally[std::string("refused (") + audioKindName(sniffed) + ")"];
            std::printf("  refused %s: %s\n", file.filename().u8string().c_str(), error.c_str());
            if (e.wellFormed) check(false, "a well-formed real file is refused");
            return;
        }
        ++tally[std::string(audioKindName(out.kind)) + (out.fromFuz ? " from FUZ" : "")];
        bool ok = sane(out, bytes.size());
        if (out.kind == AudioKind::xwma)
            ok = ok && out.bytes.size() == 56 + e.dataSize + (e.dataSize & 1) && (out.frames > 0) == e.dpds && out.seconds() < 30 * 60;
        else if (out.kind == AudioKind::wavePcm || out.kind == AudioKind::waveOther)
            ok = ok && out.bytes.size() == e.innerSize && std::memcmp(out.bytes.data(), bytes.data() + e.inner, e.innerSize) == 0;
        else
            ok = ok && out.bytes == bytes;
        if (!ok) std::printf("  wrong result for %s\n", file.filename().u8string().c_str());
        check(ok, "a real file converts to the sizes its own layout gives");
        // Copies of it cut short, and with their headers damaged: refused or still sound, never read past.
        std::mt19937 random(unsigned(bytes.size()));
        for (int i = 1; i <= 16; ++i) {
            Bytes copy = bytes;
            if (i <= 8) copy.resize(copy.size() * std::size_t(i) / 9);
            else if (copy.size() >= 4) set32(copy, random() % (std::min<std::size_t>(copy.size(), 256) - 3), unsigned(random()));
            PlayableAudio damaged;
            if (makePlayable(copy, damaged, error) && !sane(damaged, copy.size())) {
                check(false, "a damaged real file gives a result that does not read back");
                break;
            }
        }
    };
    for (const auto& path : where) {
        std::error_code ignored;
        if (std::filesystem::is_regular_file(path, ignored)) {
            one(path);
            continue;
        }
        const std::filesystem::recursive_directory_iterator end;
        for (auto it = std::filesystem::recursive_directory_iterator(path, ignored); it != end; it.increment(ignored)) {
            if (ignored || !it->is_regular_file(ignored)) continue;
            const auto type = it->path().extension().wstring();
            for (const auto* known : {L".xwm", L".fuz", L".wav", L".mp3"})
                if (_wcsicmp(type.c_str(), known) == 0) one(it->path());
        }
    }
    std::printf("real files: %d\n", files);
    for (const auto& [what, count] : tally) std::printf("  %6d %s\n", count, what.c_str());
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    syntheticCases();
    damagedCopies();
    if (argc > 1) realFiles({argv + 1, argv + argc});
    if (failures) std::printf("%d of %d checks failed\n", failures, checks);
    else std::printf("all %d skyaudio checks passed\n", checks);
    return failures ? 1 : 0;
}
