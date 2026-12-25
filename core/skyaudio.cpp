#include "skyaudio.h"
#include "lang.h"

#include <cstring>
#include <fstream>
#include <new>

// Layouts as found in Skyrim's own files and mods' (checked on some 3,000 of them): FUZE is "FUZE", version 1, the lip
// data's size, the lip data, then a RIFF to the end. xWMA is a RIFF form "XWMA" holding fmt (WMA tag 0x161, nothing
// after it), dpds (one u32 per packet: the PCM bytes decoded so far) and data (whole packets of nBlockAlign bytes).
namespace faps::skyrim {
namespace {

constexpr std::uint16_t pcmTag = 0x0001, extensibleTag = 0xFFFE, wmaTag = 0x0161, wmaProTag = 0x0162;

std::uint16_t u16(const unsigned char* p) { return std::uint16_t(p[0] | p[1] << 8); }
std::uint32_t u32(const unsigned char* p) {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}
bool is(const unsigned char* p, const char* tag) { return std::memcmp(p, tag, 4) == 0; }

struct Chunk {
    const unsigned char* data = nullptr;
    std::size_t size = 0;
    explicit operator bool() const { return data != nullptr; }
};

// A RIFF file's chunks, each checked to lie within the bytes. The size the RIFF header gives is not trusted (writers
// get it wrong); the chunks are. Walking stops at a chunk that runs past the end, keeping what came before it, so a
// damaged tag after the sound does not lose the sound.
struct Riff {
    bool wave = false, xwma = false;
    Chunk fmt, data, dpds;
    bool dataCut = false;  // a data chunk that runs past the end
};

bool readRiff(const unsigned char* b, std::size_t n, Riff& riff) {
    riff = {};
    if (n < 12 || !is(b, "RIFF")) return false;
    riff.wave = is(b + 8, "WAVE");
    riff.xwma = is(b + 8, "XWMA");
    if (!riff.wave && !riff.xwma) return false;
    for (std::size_t at = 12; n - at >= 8;) {
        const unsigned char* id = b + at;
        const std::size_t size = u32(b + at + 4);
        if (size > n - at - 8) {
            if (is(id, "data") && !riff.data) riff.dataCut = true;
            break;
        }
        const Chunk chunk{b + at + 8, size};
        if (is(id, "fmt ") && !riff.fmt) riff.fmt = chunk;
        else if (is(id, "data") && !riff.data) riff.data = chunk;
        else if (is(id, "dpds") && !riff.dpds) riff.dpds = chunk;
        at += 8 + size;
        if ((size & 1) && at < n) ++at;  // the pad byte after an odd chunk, when the file has it
    }
    return true;
}

// Integer PCM, plainly or as WAVE_FORMAT_EXTENSIBLE with the PCM sub-format.
bool isPcm(const Chunk& fmt) {
    if (fmt.size < 16) return false;
    const auto tag = u16(fmt.data);
    if (tag == pcmTag) return true;
    static const unsigned char pcmGuid[16]{1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71};
    return tag == extensibleTag && fmt.size >= 40 && u16(fmt.data + 16) >= 22 && std::memcmp(fmt.data + 24, pcmGuid, 16) == 0;
}

// The length of the MPEG-1/2/2.5 layer III or II frame whose 4-byte header is at `h`; 0 when the bytes are not one.
// Layer II is MP2, which Windows plays from an .mp3 as well.
std::size_t mp3Frame(const unsigned char* h) {
    if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return 0;
    const int version = (h[1] >> 3) & 3;  // 0 MPEG 2.5, 1 reserved, 2 MPEG 2, 3 MPEG 1
    const int layer = (h[1] >> 1) & 3;    // 1 layer III, 2 layer II (ADTS AAC has 0 here, so it is not taken for MP3)
    const int bitrate = h[2] >> 4, rateIndex = (h[2] >> 2) & 3, padding = (h[2] >> 1) & 1;
    if (version == 1 || (layer != 1 && layer != 2) || bitrate == 0 || bitrate == 15 || rateIndex == 3 || (h[3] & 3) == 2) return 0;
    static const int mpeg1Layer3[]{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static const int mpeg1Layer2[]{0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384};
    static const int mpeg2[]{0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static const int rates[]{44100, 48000, 32000};
    const int rate = rates[rateIndex] >> (version == 3 ? 0 : version == 2 ? 1 : 2);
    const int kbps = (version != 3 ? mpeg2 : layer == 1 ? mpeg1Layer3 : mpeg1Layer2)[bitrate];
    // 1152 samples a frame, but 576 in MPEG-2 and 2.5's layer III.
    const int perFrame = version != 3 && layer == 1 ? 72 : 144;
    return std::size_t(perFrame * 1000 * kbps / rate + padding);
}

// A frame at `at`, followed by another like it (or by the end): one header alone is too easily chance.
bool mp3FramesAt(const unsigned char* b, std::size_t n, std::size_t at) {
    if (n - at < 4) return false;
    const auto length = mp3Frame(b + at);
    if (!length || length > n - at) return false;
    const auto next = at + length;
    if (n - next < 4) return true;
    return mp3Frame(b + next) && (b[next + 1] & 0x1E) == (b[at + 1] & 0x1E) && (b[next + 2] & 0x0C) == (b[at + 2] & 0x0C);
}

bool isMp3(const unsigned char* b, std::size_t n) {
    if (n >= 10 && b[0] == 'I' && b[1] == 'D' && b[2] == '3') {
        // ID3v2: version 2 to 4, then a size in four 7-bit bytes; the frames follow it, maybe after padding.
        if (b[3] < 2 || b[3] > 4 || b[4] == 0xFF || ((b[6] | b[7] | b[8] | b[9]) & 0x80)) return false;
        const std::size_t tag = 10 + (std::size_t(b[6]) << 21 | std::size_t(b[7]) << 14 | std::size_t(b[8]) << 7 | b[9]) +
                                ((b[5] & 0x10) ? 10 : 0);
        if (tag >= n) return false;
        const std::size_t last = n - tag > 65536 ? tag + 65536 : n;
        for (std::size_t at = tag; at < last; ++at)
            if (b[at] == 0xFF && mp3FramesAt(b, n, at)) return true;
        return false;
    }
    return mp3FramesAt(b, n, 0);
}

bool channelsAndRateOk(std::uint16_t channels, std::uint32_t rate, std::uint16_t mostChannels, std::uint32_t highestRate,
                       std::string& error) {
    if (channels >= 1 && channels <= mostChannels && rate >= 8000 && rate <= highestRate) return true;
    error = TR_MARK("The sound's channel layout or rate is not supported.");
    return false;
}

void put(std::vector<unsigned char>& out, const void* bytes, std::size_t count) {
    const auto* p = static_cast<const unsigned char*>(bytes);
    out.insert(out.end(), p, p + count);
}
void put16(std::vector<unsigned char>& out, std::uint16_t v) {
    const unsigned char b[2]{static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8)};
    put(out, b, 2);
}
void put32(std::vector<unsigned char>& out, std::uint32_t v) {
    const unsigned char b[4]{static_cast<unsigned char>(v), static_cast<unsigned char>(v >> 8), static_cast<unsigned char>(v >> 16),
                             static_cast<unsigned char>(v >> 24)};
    put(out, b, 4);
}

// WMA packets (xWMA's, or a WAV's whose fmt lacks the decoder settings) as a RIFF WAVE that Windows' WMA decoder takes:
// the stored 16 bytes of fmt, then cbSize 10 and the settings xWMA leaves out. Of those only the encode options matter:
// without 0x08 or 0x10 in them the decoder takes the packets without complaint and makes noise of the wrong length,
// so they are 0x1F, which decodes every Skyrim file bit for bit as the decoder driven directly does.
bool rewriteWma(const Riff& riff, PlayableAudio& out, std::string& error) {
    const auto tag = u16(riff.fmt.data);
    if (tag == wmaProTag) {
        error = TR_MARK("This XWM sound is WMA Pro, which F.A.P.S cannot play yet. Convert it to WAV.");
        return false;
    }
    if (tag != wmaTag) {
        error = TR_MARK("The XWM sound's codec is not one F.A.P.S knows.");
        return false;
    }
    out.channels = u16(riff.fmt.data + 2);
    out.rate = u32(riff.fmt.data + 4);
    if (!channelsAndRateOk(out.channels, out.rate, 2, 96000, error)) return false;  // WMA 9 is mono or stereo
    const std::size_t packet = u16(riff.fmt.data + 12);
    if (!riff.data) {
        error = riff.dataCut ? TR_MARK("The XWM sound is cut short.") : TR_MARK("The XWM file holds no sound.");
        return false;
    }
    if (!packet || !riff.data.size) {
        error = packet ? TR_MARK("The XWM file holds no sound.") : TR_MARK("The XWM sound's format is damaged.");
        return false;
    }
    if (riff.data.size % packet) {
        error = TR_MARK("The XWM sound is cut short.");
        return false;
    }
    // dpds counts the PCM bytes (16-bit, every channel) decoded by the end of each packet. A list that is short or
    // goes backwards says nothing, which does not stop the sound playing: Windows does not read it.
    const std::size_t packets = riff.data.size / packet;
    if (riff.dpds && riff.dpds.size / 4 >= packets) {
        std::uint32_t last = 0;
        bool rising = true;
        for (std::size_t i = 0; i < packets && rising; ++i) {
            const auto v = u32(riff.dpds.data + i * 4);
            rising = v >= last;
            last = v;
        }
        if (rising) out.frames = last / (2u * out.channels);
    }
    auto& w = out.bytes;
    w.clear();
    w.reserve(12 + 8 + 28 + 8 + riff.data.size + 1);
    put(w, "RIFF", 4);
    put32(w, 0);
    put(w, "WAVE", 4);
    put(w, "fmt ", 4);
    put32(w, 28);
    put(w, riff.fmt.data, 16);
    put16(w, 10);      // cbSize
    put32(w, 2048);    // samples per block
    put16(w, 0x001F);  // encode options
    put32(w, 0);       // super block align
    put(w, "data", 4);
    put32(w, static_cast<std::uint32_t>(riff.data.size));
    put(w, riff.data.data, riff.data.size);
    if (riff.data.size & 1) w.push_back(0);
    const auto whole = static_cast<std::uint32_t>(w.size() - 8);
    for (int i = 0; i < 4; ++i) w[std::size_t(4 + i)] = static_cast<unsigned char>(whole >> (8 * i));
    out.kind = AudioKind::xwma;
    out.extension = L".wav";
    return true;
}

// A RIFF WAVE kept as it is, once it is a sound Media Foundation can find: a format it can play and data that is there.
bool checkWave(const unsigned char* b, std::size_t n, const Riff& riff, PlayableAudio& out, std::string& error) {
    if (!riff.fmt || riff.fmt.size < 16) {
        error = TR_MARK("The WAV file has no format.");
        return false;
    }
    if (!riff.data || !riff.data.size) {
        error = riff.dataCut ? TR_MARK("The WAV file is cut short.") : TR_MARK("The WAV file holds no sound.");
        return false;
    }
    const auto tag = u16(riff.fmt.data);
    // WMA in a WAV without the decoder settings: the xWMA fix makes it playable (with them, it plays as it is).
    if (tag == wmaTag && (riff.fmt.size < 18 || u16(riff.fmt.data + 16) < 10)) return rewriteWma(riff, out, error);
    out.channels = u16(riff.fmt.data + 2);
    out.rate = u32(riff.fmt.data + 4);
    if (!channelsAndRateOk(out.channels, out.rate, 8, 192000, error)) return false;
    const std::size_t block = u16(riff.fmt.data + 12), bits = u16(riff.fmt.data + 14);
    if (!block) {
        error = TR_MARK("The WAV file's format is damaged.");
        return false;
    }
    out.kind = AudioKind::waveOther;
    if (isPcm(riff.fmt)) {
        if ((bits != 8 && bits != 16 && bits != 24 && bits != 32) || block != out.channels * bits / 8) {
            error = TR_MARK("The WAV file's format is damaged.");
            return false;
        }
        out.kind = AudioKind::wavePcm;
        out.frames = riff.data.size / block;
    }
    out.bytes.assign(b, b + n);
    out.extension = L".wav";
    return true;
}

// The work of makePlayable, on bytes already within the size limit.
bool convert(const unsigned char* data, std::size_t size, PlayableAudio& out, std::string& error) {
    auto kind = sniffAudio(data, size);
    if (kind == AudioKind::fuz) {
        const std::size_t lip = u32(data + 8);
        if (u32(data + 4) != 1 || lip > size - 12) {
            error = TR_MARK("The FUZ file is damaged.");
            return false;
        }
        data += 12 + lip;
        size -= 12 + lip;
        out.fromFuz = true;
        kind = sniffAudio(data, size);
        if (kind != AudioKind::xwma && kind != AudioKind::wavePcm && kind != AudioKind::waveOther) {
            error = TR_MARK("The FUZ file holds no sound F.A.P.S can use.");
            return false;
        }
    }
    Riff riff;
    switch (kind) {
    case AudioKind::xwma:
        readRiff(data, size, riff);
        if (!riff.fmt || riff.fmt.size < 16) {
            error = TR_MARK("The XWM file has no format.");
            return false;
        }
        return rewriteWma(riff, out, error);
    case AudioKind::wavePcm:
    case AudioKind::waveOther:
        readRiff(data, size, riff);
        return checkWave(data, size, riff, out, error);
    case AudioKind::mp3:
        out.bytes.assign(data, data + size);
        out.kind = AudioKind::mp3;
        out.extension = L".mp3";
        return true;
    default:
        error = size >= 4 && is(data, "OggS") ? TR_MARK("OGG sounds are not supported yet. Convert it to WAV or MP3.")
                                              : TR_MARK("This is not a sound F.A.P.S can use (WAV, MP3, or Skyrim's XWM or FUZ).");
        return false;
    }
}

}  // namespace

AudioKind sniffAudio(const unsigned char* data, std::size_t size) {
    if (!data || size < 4) return AudioKind::unknown;
    if (size >= 12 && is(data, "FUZE")) return AudioKind::fuz;
    Riff riff;
    if (readRiff(data, size, riff)) {
        if (riff.xwma) return AudioKind::xwma;
        return isPcm(riff.fmt) ? AudioKind::wavePcm : AudioKind::waveOther;  // a WAV without a format fails its check later
    }
    return isMp3(data, size) ? AudioKind::mp3 : AudioKind::unknown;
}

const char* audioKindName(AudioKind kind) {
    switch (kind) {
    case AudioKind::wavePcm: return "PCM WAV";
    case AudioKind::waveOther: return "WAV";
    case AudioKind::xwma: return "xWMA";
    case AudioKind::fuz: return "FUZ";
    case AudioKind::mp3: return "MP3";
    default: return "unknown";
    }
}

bool makePlayable(const unsigned char* data, std::size_t size, PlayableAudio& out, std::string& error) {
    out = {};
    if (!data) size = 0;
    if (size > maxAudioBytes) {
        error = TR_MARK("The sound is larger than 256 MB.");
        return false;
    }
    bool ok = false;
    try {
        ok = convert(data, size, out, error);
    } catch (const std::bad_alloc&) {
        error = TR_MARK("There is not enough memory for the sound.");
    }
    if (!ok) out = {};  // nothing half made
    return ok;
}

bool makePlayable(const std::vector<unsigned char>& bytes, PlayableAudio& out, std::string& error) {
    return makePlayable(bytes.data(), bytes.size(), out, error);
}

bool readPlayable(const std::filesystem::path& file, PlayableAudio& out, std::string& error) {
    out = {};
    try {
        // Deep pack folders pass Windows' old 260-character limit (as core/motion.cpp's longPath).
        auto where = file;
        if (where.native().size() >= 240 && where.native().rfind(L"\\\\?\\", 0) != 0 && where.is_absolute())
            where = L"\\\\?\\" + where.lexically_normal().make_preferred().native();
        std::error_code failed;
        const auto size = std::filesystem::file_size(where, failed);
        if (failed) {
            error = TR_MARK("The sound could not be opened.");
            return false;
        }
        if (size > maxAudioBytes) {
            error = TR_MARK("The sound is larger than 256 MB.");
            return false;
        }
        std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
        std::ifstream in(where, std::ios::binary);
        if (!in || !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
            error = TR_MARK("The sound could not be read.");
            return false;
        }
        return makePlayable(bytes, out, error);
    } catch (const std::exception&) {
        out = {};
        error = TR_MARK("The sound could not be read.");
        return false;
    }
}

}  // namespace faps::skyrim
