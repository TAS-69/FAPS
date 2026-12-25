#include "hkx.h"
#include "lang.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace faps::hkx {
namespace {

[[noreturn]] void fail(const char* why) { throw std::runtime_error(why); }

struct Ref {
    int section = -1;
    std::uint32_t offset = 0;
    explicit operator bool() const { return section >= 0; }
    Ref at(std::uint32_t more) const { return {section, offset + more}; }
};

// A packfile read where it lies: sections, the pointers its fixups describe, its objects by class. Every read is
// checked against the section's data, so a damaged file stops with a reason rather than reading past it.
class Packfile {
public:
    explicit Packfile(const Bytes& bytes) : d_(bytes) {
        if (d_.size() < 64 || u32(0) != 0x57E0E057u || u32(4) != 0x10C0C010u) fail(TR_MARK("This is not a Havok file."));
        const int version = i32(12);
        if (d_[16] != 8) fail(TR_MARK("This Havok file has 32-bit pointers, as Skyrim LE's do. Convert it for Skyrim Special Edition first."));
        if (d_[17] != 1) fail(TR_MARK("This Havok file is big-endian (a console file)."));
        const int count = i32(20);
        if (count < 1 || count > 16) fail(TR_MARK("The Havok file has an invalid section count."));
        const std::size_t extra = version >= 11 ? 16 : 0;
        for (int i = 0; i < count; ++i) {
            const std::size_t at = 64 + extra + std::size_t(i) * (48 + extra);
            need(at, 48);
            Section s;
            const auto* text = reinterpret_cast<const char*>(&d_[at]);
            s.tag.assign(text, strnlen(text, 19));
            s.start = u32(at + 20);
            s.local = u32(at + 24);
            s.global = u32(at + 28);
            s.virt = u32(at + 32);
            s.exports = u32(at + 36);
            s.imports = u32(at + 40);
            s.end = u32(at + 44);
            if (std::uint64_t(s.start) + s.end > d_.size() || s.local > s.global || s.global > s.virt || s.virt > s.exports ||
                s.exports > s.end || s.imports > s.end)
                fail(TR_MARK("The Havok file has an invalid section."));
            sections_.push_back(std::move(s));
        }
        const int names = section("__classnames__");
        if (names < 0 || section("__data__") < 0) fail(TR_MARK("The Havok file lacks its class names or its data."));
        for (int i = 0; i < count; ++i) {
            const auto& s = sections_[std::size_t(i)];
            for (std::uint32_t at = s.local; at + 8 <= s.global; at += 8) {
                const auto src = i32(s.start + at), dst = i32(s.start + at + 4);
                if (src < 0) continue;
                local_[key(i, std::uint32_t(src))] = {i, std::uint32_t(dst)};
            }
            for (std::uint32_t at = s.global; at + 12 <= s.virt; at += 12) {
                const auto src = i32(s.start + at), sec = i32(s.start + at + 4), dst = i32(s.start + at + 8);
                if (src < 0) continue;
                if (sec < 0 || sec >= count) fail(TR_MARK("The Havok file has a pointer into no section."));
                global_[key(i, std::uint32_t(src))] = {sec, std::uint32_t(dst)};
            }
            for (std::uint32_t at = s.virt; at + 12 <= s.exports; at += 12) {
                const auto src = i32(s.start + at), sec = i32(s.start + at + 4), name = i32(s.start + at + 8);
                if (src < 0) continue;
                if (sec != names || name < 0) fail(TR_MARK("The Havok file names an object's class wrongly."));
                const auto& n = sections_[std::size_t(names)];
                if (std::uint32_t(name) >= n.local) fail(TR_MARK("The Havok file names an object's class wrongly."));
                const auto* text = reinterpret_cast<const char*>(&d_[n.start + std::uint32_t(name)]);
                objects_.push_back({{i, std::uint32_t(src)}, std::string(text, strnlen(text, n.local - std::uint32_t(name)))});
            }
        }
    }

    std::vector<Ref> objects(std::string_view type) const {
        std::vector<Ref> found;
        for (const auto& [where, name] : objects_) if (name == type) found.push_back(where);
        return found;
    }
    Ref pointer(Ref at) const {
        if (const auto it = local_.find(key(at.section, at.offset)); it != local_.end()) return it->second;
        if (const auto it = global_.find(key(at.section, at.offset)); it != global_.end()) return it->second;
        return {};
    }
    // An hkArray (pointer, size, capacity): where its items are and how many.
    std::pair<Ref, std::uint32_t> array(Ref at) const {
        const auto size = get<std::int32_t>(at.at(8));
        if (size < 0 || size > (1 << 26)) fail(TR_MARK("The Havok file holds an invalid array."));
        const auto items = pointer(at);
        if (size && !items) fail(TR_MARK("The Havok file holds an array without its items."));
        return {items, std::uint32_t(size)};
    }
    std::string text(Ref at) const {
        const auto where = pointer(at);
        if (!where) return {};
        const auto& s = sections_[std::size_t(where.section)];
        if (where.offset >= s.local) fail(TR_MARK("The Havok file holds a name outside its data."));
        const auto* chars = reinterpret_cast<const char*>(&d_[s.start + where.offset]);
        return std::string(chars, strnlen(chars, (std::min)(std::uint32_t(512), s.local - where.offset)));
    }
    template<class T> T get(Ref at) const {
        T value{};
        std::memcpy(&value, span(at, sizeof(T)), sizeof(T));
        return value;
    }
    // `count` bytes at `at`, inside its section's data.
    const unsigned char* span(Ref at, std::size_t count) const {
        if (at.section < 0 || std::size_t(at.section) >= sections_.size()) fail(TR_MARK("The Havok file points nowhere."));
        const auto& s = sections_[std::size_t(at.section)];
        if (std::uint64_t(at.offset) + count > s.local) fail(TR_MARK("The Havok file holds data past its section."));
        return &d_[s.start + at.offset];
    }

private:
    struct Section {
        std::string tag;
        std::uint32_t start = 0, local = 0, global = 0, virt = 0, exports = 0, imports = 0, end = 0;
    };
    static std::uint64_t key(int section, std::uint32_t offset) { return (std::uint64_t(std::uint32_t(section)) << 32) | offset; }
    void need(std::size_t at, std::size_t count) const {
        if (at + count > d_.size()) fail(TR_MARK("The Havok file is cut short."));
    }
    std::uint32_t u32(std::size_t at) const {
        need(at, 4);
        std::uint32_t v;
        std::memcpy(&v, &d_[at], 4);
        return v;
    }
    std::int32_t i32(std::size_t at) const { return std::int32_t(u32(at)); }
    int section(std::string_view tag) const {
        for (std::size_t i = 0; i < sections_.size(); ++i) if (sections_[i].tag == tag) return int(i);
        return -1;
    }

    const Bytes& d_;
    std::vector<Section> sections_;
    std::unordered_map<std::uint64_t, Ref> local_, global_;
    std::vector<std::pair<Ref, std::string>> objects_;
};

// Reading along a block of spline data, with Havok's alignment counted from the block's start.
struct Cursor {
    const unsigned char* data;
    std::size_t size, at, base;
    void need(std::size_t count) const {
        if (at + count > size) fail(TR_MARK("The animation's compressed data is cut short."));
    }
    unsigned u8() {
        need(1);
        return data[at++];
    }
    unsigned u16() {
        need(2);
        const unsigned v = data[at] | (unsigned(data[at + 1]) << 8);
        at += 2;
        return v;
    }
    float f32() {
        need(4);
        float v;
        std::memcpy(&v, data + at, 4);
        at += 4;
        return v;
    }
    void align(std::size_t n) { at = base + ((at - base + n - 1) / n) * n; }
};

constexpr std::size_t rotationSize[]{4, 5, 6, 3, 8, 16};
constexpr std::size_t rotationAlign[]{4, 1, 2, 1, 2, 4};

std::array<float, 4> quaternion(unsigned kind, Cursor& c) {
    c.need(rotationSize[kind]);
    const unsigned char* b = c.data + c.at;
    c.at += rotationSize[kind];
    float values[3];
    unsigned dropped = 0;
    bool negative = false;
    if (kind == 5) {
        std::array<float, 4> q;
        std::memcpy(q.data(), b, 16);
        for (const float v : q) if (!std::isfinite(v)) fail(TR_MARK("The animation holds an invalid turn."));
        return q;
    }
    if (kind == 1) {  // three components of 12 bits, which one was left out, and its sign: 40 bits
        std::uint64_t v = 0;
        for (int i = 4; i >= 0; --i) v = (v << 8) | b[i];
        constexpr float scale = 0.70710678f / 2047.f;
        for (int i = 0; i < 3; ++i) values[i] = (float((v >> (12 * i)) & 0xfff) - 2047.f) * scale;
        dropped = unsigned((v >> 36) & 3);
        negative = ((v >> 38) & 1) != 0;
    } else if (kind == 2) {  // three of 15 bits in 48
        const unsigned x = b[0] | (unsigned(b[1]) << 8), y = b[2] | (unsigned(b[3]) << 8), z = b[4] | (unsigned(b[5]) << 8);
        constexpr float scale = 0.70710678f / 16383.f;
        values[0] = (float(x & 0x7fff) - 16383.f) * scale;
        values[1] = (float(y & 0x7fff) - 16383.f) * scale;
        values[2] = (float(z & 0x7fff) - 16383.f) * scale;
        dropped = ((y >> 14) & 2) | ((x >> 15) & 1);
        negative = (z >> 15) != 0;
    } else {
        fail(TR_MARK("The animation turns its bones in a compressed form F.A.P.S does not read yet (polar, 24-bit or 16-bit)."));
    }
    float sum = 0.f;
    for (const float v : values) sum += v * v;
    float w = std::sqrt((std::max)(0.f, 1.f - sum));
    if (negative) w = -w;
    std::array<float, 4> q{};
    for (unsigned i = 0, next = 0; i < 4; ++i) q[i] = i == dropped ? w : values[next++];
    return q;
}

void check(const Curve& curve) {
    for (const auto& point : curve.points)
        for (const float v : point) if (!std::isfinite(v)) fail(TR_MARK("The animation holds an invalid number."));
}

// A place (or a scale, read past): splined, held or left at its default, per axis.
Curve readVector(Cursor& c, unsigned types, unsigned quantization, float fallback, bool strict = true) {
    Curve curve;
    const bool spline[3]{(types & 0x10) != 0, (types & 0x20) != 0, (types & 0x40) != 0};
    const bool held[3]{(types & 0x01) != 0, (types & 0x02) != 0, (types & 0x04) != 0};
    if (spline[0] || spline[1] || spline[2]) {
        const unsigned items = c.u16();
        curve.degree = int(c.u8());
        if (curve.degree > 8) fail(TR_MARK("The animation has a curve of too high a degree."));
        for (unsigned i = 0; i < items + unsigned(curve.degree) + 2; ++i) curve.knots.push_back(float(c.u8()));
        c.align(4);
        float low[3]{}, high[3]{};
        for (int axis = 0; axis < 3; ++axis) {
            if (spline[axis]) {
                low[axis] = c.f32();
                high[axis] = c.f32();
            } else
                low[axis] = high[axis] = held[axis] ? c.f32() : fallback;
        }
        for (unsigned i = 0; i <= items; ++i) {
            std::array<float, 4> point{0, 0, 0, 0};
            for (int axis = 0; axis < 3; ++axis) {
                if (!spline[axis]) {
                    point[std::size_t(axis)] = low[axis];
                    continue;
                }
                const float share = quantization == 0 ? float(c.u8()) / 255.f : float(c.u16()) / 65535.f;
                point[std::size_t(axis)] = low[axis] + (high[axis] - low[axis]) * share;
            }
            curve.points.push_back(point);
        }
        c.align(4);
        if (strict) check(curve);
        return curve;
    }
    std::array<float, 4> point{fallback, fallback, fallback, 0};
    for (int axis = 0; axis < 3; ++axis) if (held[axis]) point[std::size_t(axis)] = c.f32();
    curve.points.push_back(point);
    if (strict) check(curve);
    return curve;
}

Curve readTurn(Cursor& c, unsigned types, unsigned quantization) {
    if (quantization > 5) fail(TR_MARK("The animation names an unknown turn compression."));
    Curve curve;
    if (types & 0xf0) {
        const unsigned items = c.u16();
        curve.degree = int(c.u8());
        if (curve.degree > 8) fail(TR_MARK("The animation has a curve of too high a degree."));
        for (unsigned i = 0; i < items + unsigned(curve.degree) + 2; ++i) curve.knots.push_back(float(c.u8()));
        c.align(rotationAlign[quantization]);
        for (unsigned i = 0; i <= items; ++i) curve.points.push_back(quaternion(quantization, c));
        c.align(4);
        return curve;
    }
    if (types & 0x0f) {
        c.align(rotationAlign[quantization]);
        curve.points.push_back(quaternion(quantization, c));
        c.align(4);
        return curve;
    }
    curve.points.push_back({0, 0, 0, 1});
    return curve;
}

// The curve at `t` frames into its block: de Boor's B-spline, or the value it holds.
std::array<float, 4> evaluate(const Curve& curve, float t) {
    if (curve.points.size() == 1 || curve.knots.empty()) return curve.points.front();
    const int p = curve.degree, count = int(curve.points.size());
    const auto& u = curve.knots;
    t = std::clamp(t, u[std::size_t(p)], u[std::size_t(count)]);
    int k = count - 1;
    if (t < u[std::size_t(count)]) {
        int low = p, high = count;
        k = (low + high) / 2;
        for (int guard = 0; guard < 64 && (t < u[std::size_t(k)] || t >= u[std::size_t(k + 1)]); ++guard) {
            if (t < u[std::size_t(k)]) high = k;
            else low = k;
            k = (low + high) / 2;
        }
    }
    float basis[9]{1.f}, left[9]{}, right[9]{};
    for (int j = 1; j <= p; ++j) {
        left[j] = t - u[std::size_t(k + 1 - j)];
        right[j] = u[std::size_t(k + j)] - t;
        float saved = 0.f;
        for (int r = 0; r < j; ++r) {
            const float den = right[r + 1] + left[j - r];
            const float share = den != 0.f ? basis[r] / den : 0.f;
            basis[r] = saved + right[r + 1] * share;
            saved = left[j - r] * share;
        }
        basis[j] = saved;
    }
    std::array<float, 4> out{};
    for (int j = 0; j <= p; ++j) {
        const auto& point = curve.points[std::size_t(k - p + j)];
        for (int i = 0; i < 4; ++i) out[std::size_t(i)] += basis[j] * point[std::size_t(i)];
    }
    return out;
}

Quat normalised(const std::array<float, 4>& q) {
    const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(n > 1e-8f)) return {0, 0, 0, 1};
    return {q[0] / n, q[1] / n, q[2] / n, q[3] / n};
}

Transform qsTransform(const Packfile& file, Ref at) {
    float v[12];
    std::memcpy(v, file.span(at, 48), 48);
    for (const float x : v) if (!std::isfinite(x)) fail(TR_MARK("The file holds an invalid transform."));
    return {{v[0], v[1], v[2]}, normalised({v[4], v[5], v[6], v[7]})};
}

// Every block of spline data: per track its mask, then its place, turn and scale curves.
void decodeBlocks(Clip& clip, int tracks, int maskSize, const unsigned char* start, std::size_t dataSize,
                  const std::vector<std::uint32_t>& offsets) {
    for (const auto offset : offsets) {
        if (std::uint64_t(offset) + std::uint32_t(maskSize) > dataSize) fail(TR_MARK("An animation block lies outside its data."));
        Cursor c{start, dataSize, offset + std::size_t(maskSize), offset};
        std::vector<Clip::Track> block;
        for (int t = 0; t < tracks; ++t) {
            const unsigned char* mask = start + offset + 4 * std::size_t(t);
            const unsigned quantization = mask[0];
            Clip::Track track;
            track.place = readVector(c, mask[1], quantization & 3, 0.f);
            track.turn = readTurn(c, mask[2], (quantization >> 2) & 0xf);
            readVector(c, mask[3], (quantization >> 6) & 3, 1.f, false);  // scale: the game does not use it
            block.push_back(std::move(track));
        }
        clip.blocks.push_back(std::move(block));
    }
}

void checkHeader(const Clip& clip, int tracks) {
    if (tracks < 1 || tracks > 1024 || !std::isfinite(clip.duration) || clip.duration < 0.f || clip.duration > 7200.f)
        fail(TR_MARK("The animation's length or track count is invalid."));
}

void checkFrames(int frames, int blocks, int perBlock, int maskSize, int tracks, float frameTime) {
    if (frames < 1 || frames > 400000 || blocks < 1 || blocks > 20000 || perBlock < 2 || perBlock > 4096 || maskSize < 4 * tracks ||
        !std::isfinite(frameTime) || !(frameTime > 0.f) || frameTime > 10.f)
        fail(TR_MARK("The animation's frames or blocks are invalid."));
}

// ---- Havok's XML forms -------------------------------------------------------------------
// Tagfile XML (<hktagfile>: <object type="..."> with <int name="...">, reals as x + their bits in hex) and packfile XML
// (<hkpackfile>: <hkobject class="..."> with <hkparam name="...">, reals in decimal). Packs ship either.

bool isXml(const Bytes& bytes) {
    const std::string_view head(reinterpret_cast<const char*>(bytes.data()), (std::min)(bytes.size(), std::size_t(1024)));
    return head.find("<hktagfile") != head.npos || head.find("<hkpackfile") != head.npos;
}

// The fields of the first object of a class: up to the next top-level object.
std::string_view xmlObject(std::string_view text, std::string_view type) {
    for (const std::string key : {"type=\"" + std::string(type) + "\"", "class=\"" + std::string(type) + "\""}) {
        for (auto at = text.find(key); at != text.npos; at = text.find(key, at + 1)) {
            const auto open = text.rfind('<', at);
            if (open == text.npos) break;
            const auto tag = text.substr(open, at - open);
            if (tag.rfind("<object", 0) != 0 && tag.rfind("<hkobject", 0) != 0) continue;
            const auto start = text.find('>', at);
            if (start == text.npos) fail(TR_MARK("The Havok XML is cut short."));
            auto end = (std::min)(text.find("<object ", start), text.find("<hkobject name=", start));
            if (end == text.npos) end = text.size();
            return text.substr(start + 1, end - start - 1);
        }
    }
    return {};
}

// A field's text: what its element holds up to the next tag (a number list, a value, a name).
bool xmlField(std::string_view body, std::string_view name, std::string_view& out) {
    const auto key = "name=\"" + std::string(name) + "\"";
    const auto at = body.find(key);
    if (at == body.npos) return false;
    const auto close = body.find('>', at);
    if (close == body.npos) return false;
    if (close > 0 && body[close - 1] == '/') {
        out = {};
        return true;
    }
    const auto end = body.find('<', close + 1);
    out = body.substr(close + 1, (end == body.npos ? body.size() : end) - close - 1);
    return true;
}

std::string trimmed(std::string_view text) {
    const auto a = text.find_first_not_of(" \t\r\n");
    if (a == text.npos) return {};
    const auto b = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(a, b - a + 1));
}

float xmlReal(std::string_view body, std::string_view name) {
    std::string_view text;
    if (!xmlField(body, name, text)) fail(TR_MARK("The Havok XML lacks a field F.A.P.S needs."));
    const auto value = trimmed(text);
    if (!value.empty() && value[0] == 'x') {
        const auto bits = std::uint32_t(std::strtoul(value.c_str() + 1, nullptr, 16));
        float f;
        std::memcpy(&f, &bits, 4);
        return f;
    }
    return std::strtof(value.c_str(), nullptr);
}

long xmlInt(std::string_view body, std::string_view name) {
    std::string_view text;
    if (!xmlField(body, name, text)) fail(TR_MARK("The Havok XML lacks a field F.A.P.S needs."));
    return std::strtol(trimmed(text).c_str(), nullptr, 10);
}

std::vector<long> xmlNumbers(std::string_view body, std::string_view name, std::size_t limit) {
    std::vector<long> out;
    std::string_view text;
    if (!xmlField(body, name, text)) return out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\n' || text[i] == '\r' || text[i] == '\t')) ++i;
        if (i >= text.size()) break;
        char* end = nullptr;
        const std::string piece(text.substr(i, (std::min)(std::size_t(24), text.size() - i)));
        const long v = std::strtol(piece.c_str(), &end, 10);
        if (end == piece.c_str()) fail(TR_MARK("The Havok XML holds an invalid number list."));
        out.push_back(v);
        if (out.size() > limit) fail(TR_MARK("The Havok XML holds too long a list."));
        i += std::size_t(end - piece.c_str());
    }
    return out;
}

Clip readXmlClip(const Bytes& bytes) {
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    Clip clip;
    std::vector<int> bound;
    if (const auto binding = xmlObject(text, "hkaAnimationBinding"); !binding.empty()) {
        std::string_view name;
        if (xmlField(binding, "originalSkeletonName", name)) clip.skeleton = trimmed(name);
        for (const auto v : xmlNumbers(binding, "transformTrackToBoneIndices", 4096)) bound.push_back(int(v));
    }
    const auto body = xmlObject(text, "hkaSplineCompressedAnimation");
    if (body.empty()) {
        if (!xmlObject(text, "hkaInterleavedUncompressedAnimation").empty())
            fail(TR_MARK("This uncompressed animation is in Havok's XML form, which F.A.P.S does not read yet. Convert it to the binary form."));
        if (!xmlObject(text, "hkaSkeleton").empty()) fail(TR_MARK("This is a skeleton, not an animation."));
        if (!xmlObject(text, "hkbBehaviorGraph").empty() || !xmlObject(text, "hkbCharacterData").empty())
            fail(TR_MARK("This is a behaviour file, not an animation."));
        fail(TR_MARK("The file holds no animation F.A.P.S reads (spline-compressed or uncompressed)."));
    }
    clip.duration = xmlReal(body, "duration");
    const int tracks = int(xmlInt(body, "numberOfTransformTracks"));
    checkHeader(clip, tracks);
    if (bound.empty())
        for (int i = 0; i < tracks; ++i) bound.push_back(i);
    if (int(bound.size()) != tracks) fail(TR_MARK("The animation's binding does not match its tracks."));
    clip.trackBones = std::move(bound);
    const int frames = int(xmlInt(body, "numFrames")), blocks = int(xmlInt(body, "numBlocks"));
    const int perBlock = int(xmlInt(body, "maxFramesPerBlock")), maskSize = int(xmlInt(body, "maskAndQuantizationSize"));
    clip.frameTime = xmlReal(body, "frameDuration");
    checkFrames(frames, blocks, perBlock, maskSize, tracks, clip.frameTime);
    clip.frames = unsigned(frames);
    clip.framesPerBlock = unsigned(perBlock);
    std::vector<std::uint32_t> starts;
    for (const auto v : xmlNumbers(body, "blockOffsets", 20000)) {
        if (v < 0) fail(TR_MARK("The animation's blocks do not match its data."));
        starts.push_back(std::uint32_t(v));
    }
    Bytes data;
    for (const auto v : xmlNumbers(body, "data", 64u << 20)) {
        if (v < 0 || v > 255) fail(TR_MARK("The animation's compressed data holds an invalid byte."));
        data.push_back(static_cast<unsigned char>(v));
    }
    if (starts.size() != std::size_t(blocks) || data.empty()) fail(TR_MARK("The animation's blocks do not match its data."));
    decodeBlocks(clip, tracks, maskSize, data.data(), data.size(), starts);
    return clip;
}

}  // namespace

bool isPackfile(const Bytes& bytes) {
    std::uint32_t a = 0, b = 0;
    if (bytes.size() < 8) return false;
    std::memcpy(&a, bytes.data(), 4);
    std::memcpy(&b, bytes.data() + 4, 4);
    return a == 0x57E0E057u && b == 0x10C0C010u;
}

std::vector<Skeleton> readSkeletons(const Bytes& bytes) {
    const Packfile file(bytes);
    std::vector<Skeleton> found;
    for (const auto at : file.objects("hkaSkeleton")) {
        Skeleton s;
        s.name = file.text(at.at(16));
        const auto [parents, parentCount] = file.array(at.at(24));
        const auto [bones, boneCount] = file.array(at.at(40));
        const auto [rest, restCount] = file.array(at.at(56));
        if (!boneCount || boneCount > 4096 || parentCount != boneCount || restCount != boneCount)
            fail(TR_MARK("The skeleton's bones, parents and rest pose do not agree."));
        for (std::uint32_t i = 0; i < boneCount; ++i) {
            const int parent = file.get<std::int16_t>(parents.at(2 * i));
            if (parent < -1 || parent >= int(i)) fail(TR_MARK("The skeleton's hierarchy is invalid."));
            s.parents.push_back(parent);
            s.bones.push_back(file.text(bones.at(16 * i)));
            s.rest.push_back(qsTransform(file, rest.at(48 * i)));
        }
        found.push_back(std::move(s));
    }
    if (found.empty()) fail(TR_MARK("The file holds no skeleton."));
    // The body's skeleton first; a ragdoll's after it.
    std::stable_sort(found.begin(), found.end(), [](const Skeleton& a, const Skeleton& b) {
        const bool ragA = a.name.rfind("Ragdoll", 0) == 0, ragB = b.name.rfind("Ragdoll", 0) == 0;
        return ragA != ragB ? !ragA : a.bones.size() > b.bones.size();
    });
    return found;
}

Clip readClip(const Bytes& bytes) {
    if (isXml(bytes)) return readXmlClip(bytes);
    const Packfile file(bytes);
    Clip clip;
    std::vector<int> bound;
    if (const auto bindings = file.objects("hkaAnimationBinding"); !bindings.empty()) {
        clip.skeleton = file.text(bindings.front().at(16));
        // The blend hint (Havok 2010: after the two track arrays, at 64): 1 is additive.
        clip.additive = file.get<std::int8_t>(bindings.front().at(64)) == 1;
        const auto [items, count] = file.array(bindings.front().at(32));
        for (std::uint32_t i = 0; i < count; ++i) bound.push_back(file.get<std::int16_t>(items.at(2 * i)));
    }
    const auto splines = file.objects("hkaSplineCompressedAnimation");
    const auto plain = file.objects("hkaInterleavedUncompressedAnimation");
    if (splines.empty() && plain.empty()) {
        if (!file.objects("hkaSkeleton").empty()) fail(TR_MARK("This is a skeleton, not an animation."));
        if (!file.objects("hkbBehaviorGraph").empty() || !file.objects("hkbCharacterData").empty())
            fail(TR_MARK("This is a behaviour file, not an animation."));
        fail(TR_MARK("The file holds no animation F.A.P.S reads (spline-compressed or uncompressed)."));
    }
    const auto at = splines.empty() ? plain.front() : splines.front();
    clip.duration = file.get<float>(at.at(20));
    const int tracks = file.get<std::int32_t>(at.at(24));
    checkHeader(clip, tracks);
    if (bound.empty())
        for (int i = 0; i < tracks; ++i) bound.push_back(i);
    if (int(bound.size()) != tracks) fail(TR_MARK("The animation's binding does not match its tracks."));
    clip.trackBones = std::move(bound);
    if (!splines.empty()) {
        const auto frames = file.get<std::int32_t>(at.at(56)), blocks = file.get<std::int32_t>(at.at(60));
        const auto perBlock = file.get<std::int32_t>(at.at(64)), maskSize = file.get<std::int32_t>(at.at(68));
        clip.frameTime = file.get<float>(at.at(80));
        checkFrames(frames, blocks, perBlock, maskSize, tracks, clip.frameTime);
        clip.frames = unsigned(frames);
        clip.framesPerBlock = unsigned(perBlock);
        const auto [offsets, offsetCount] = file.array(at.at(88));
        const auto [data, dataSize] = file.array(at.at(152));
        if (offsetCount != unsigned(blocks) || !dataSize) fail(TR_MARK("The animation's blocks do not match its data."));
        std::vector<std::uint32_t> starts;
        for (std::uint32_t b = 0; b < offsetCount; ++b) starts.push_back(file.get<std::uint32_t>(offsets.at(4 * b)));
        decodeBlocks(clip, tracks, maskSize, file.span(data, dataSize), dataSize, starts);
    } else {
        const auto [items, count] = file.array(at.at(56));
        if (!count || count % std::uint32_t(tracks)) fail(TR_MARK("The animation's frames do not match its tracks."));
        clip.sampled = true;
        clip.frames = count / std::uint32_t(tracks);
        clip.frameTime = clip.frames > 1 ? clip.duration / float(clip.frames - 1) : 1.f / 30.f;
        if (!(clip.frameTime > 0.f)) clip.frameTime = 1.f / 30.f;
        clip.raw.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) clip.raw.push_back(qsTransform(file, items.at(48 * i)));
    }
    // The character's own travel (hkaDefaultAnimatedReferenceFrame: up and forward vectors at 16 and 32, the duration at
    // 48, the samples at 56), when the animation has one (its extracted motion, at 32) and it goes somewhere.
    if (const auto frames = file.objects("hkaDefaultAnimatedReferenceFrame"); !frames.empty() && file.pointer(at.at(32))) {
        const auto frame = frames.front();
        const auto up = file.get<std::array<float, 4>>(frame.at(16));
        const auto [samples, count] = file.array(frame.at(56));
        if (std::abs(up[2]) > .9f && count >= 1 && count <= (1u << 20)) {
            std::vector<std::array<float, 4>> travel(count);
            bool moves = false, sane = true;
            for (std::uint32_t i = 0; i < count; ++i) {
                travel[i] = file.get<std::array<float, 4>>(samples.at(16 * i));
                for (const float v : travel[i]) sane = sane && std::isfinite(v) && std::abs(v) < 1e6f;
                moves = moves || std::abs(travel[i][0]) > .01f || std::abs(travel[i][1]) > .01f || std::abs(travel[i][2]) > .01f ||
                        std::abs(travel[i][3]) > 1e-4f;
            }
            if (sane && moves) clip.travel = std::move(travel);
        }
    }
    // Also used by sound descriptors in Skyrim. Read optional events separately from the skeletal tracks.
    try {
        const auto [tracksAt, trackCount] = file.array(at.at(40));
        constexpr std::uint32_t maxKeys = 16384;
        std::set<std::pair<float, std::string>> seen;
        std::uint32_t total = 0;
        for (std::uint32_t track = 0; track < trackCount && track < 4096 && total < maxKeys; ++track) {
            const auto [keys, count] = file.array(tracksAt.at(track * 24 + 8));
            const auto take = (std::min)(count, maxKeys - total);
            total += take;
            for (std::uint32_t i = 0; i < take; ++i) {
                const auto key = keys.at(i * 16);
                const auto start = file.get<float>(key);
                if (!std::isfinite(start) || start < 0.f || start > clip.duration) continue;
                const auto event = file.text(key.at(8));
                constexpr std::string_view prefix = "soundplay.";
                if (event.size() <= prefix.size() || !std::equal(prefix.begin(), prefix.end(), event.begin(), [](char a, char b) {
                    return a == (b >= 'A' && b <= 'Z' ? char(b - 'A' + 'a') : b);
                })) continue;
                seen.emplace(start, event.substr(prefix.size()));
            }
        }
        for (const auto& [start, id] : seen) clip.sounds.push_back({start, id});
    } catch (const std::runtime_error&) { }
    return clip;
}

std::array<float, 4> Clip::travelAt(double seconds) const {
    if (travel.empty()) return {};
    if (travel.size() == 1 || !(duration > 0.f)) return travel.front();
    const double along = std::clamp(std::isfinite(seconds) ? seconds / double(duration) : 0., 0., 1.) * double(travel.size() - 1);
    const auto a = (std::min)(std::size_t(along), travel.size() - 2);
    const float t = float(along - double(a));
    std::array<float, 4> out{};
    for (std::size_t k = 0; k < 4; ++k) out[k] = travel[a][k] + (travel[a + 1][k] - travel[a][k]) * t;
    return out;
}

Transform Clip::at(std::size_t track, double seconds) const {
    if (track >= tracks() || !frames) return {};
    const double last = double(frames - 1);
    const double frame = std::clamp(std::isfinite(seconds) ? seconds / double(frameTime) : 0., 0., last);
    if (sampled) {
        const auto a = std::size_t(frame), b = (std::min)(a + 1, std::size_t(frames - 1));
        const float t = float(frame - double(a));
        const auto& p = raw[a * tracks() + track];
        const auto& q = raw[b * tracks() + track];
        Transform out;
        for (int i = 0; i < 3; ++i) out.place[std::size_t(i)] = p.place[std::size_t(i)] + (q.place[std::size_t(i)] - p.place[std::size_t(i)]) * t;
        const float dot = p.turn[0] * q.turn[0] + p.turn[1] * q.turn[1] + p.turn[2] * q.turn[2] + p.turn[3] * q.turn[3];
        const float sign = dot < 0.f ? -1.f : 1.f;
        std::array<float, 4> mix{};
        for (int i = 0; i < 4; ++i) mix[std::size_t(i)] = p.turn[std::size_t(i)] * (1.f - t) + q.turn[std::size_t(i)] * sign * t;
        out.turn = normalised(mix);
        return out;
    }
    const unsigned span = framesPerBlock - 1;
    const auto block = (std::min)(std::size_t(frame / span), blocks.size() - 1);
    const float local = float(frame - double(block) * span);
    const auto& t = blocks[block][track];
    const auto place = evaluate(t.place, local);
    return {{place[0], place[1], place[2]}, normalised(evaluate(t.turn, local))};
}

}
