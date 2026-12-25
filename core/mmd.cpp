#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "mmd.h"
#include "lang.h"

#include <DirectXMath.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace faps {
namespace {
using namespace DirectX;
using Bytes = std::vector<unsigned char>;
using B = MmdBone;
using J = MmdJoint;
constexpr unsigned maxMmdFrame = 108000;  // an hour at 30 a second

// ---- Reading -----------------------------------------------------------------------------

template<class T> T read(const Bytes& bytes, std::size_t offset) {
    if (offset > bytes.size() || sizeof(T) > bytes.size() - offset) throw std::runtime_error(TR_MARK("The MMD file is truncated."));
    T result;
    std::memcpy(&result, bytes.data() + offset, sizeof(result));
    return result;
}

std::wstring decode(std::string_view name, bool utf8 = false) {
    if (name.empty()) return {};
    const auto page = utf8 ? CP_UTF8 : 932;
    const auto count = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, name.data(), static_cast<int>(name.size()), nullptr, 0);
    if (!count) return {};
    std::wstring result(count, L'\0');
    MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, name.data(), static_cast<int>(name.size()), result.data(), count);
    return result;
}

// Names compared as MMD tools write them: half-width kana widened, full-width letters narrowed, case and spaces gone.
std::wstring normalName(std::string_view name, bool utf8 = false) {
    auto word = decode(name, utf8);
    if (word.find_first_of(L"ｧｨｩｪｫｱｲｳｴｵｯｨｼｸﾝｳﾞ") != word.npos) {
        std::wstring wide(word.size() * 2, L'\0');
        const auto count = LCMapStringEx(L"ja-JP", LCMAP_FULLWIDTH, word.data(), static_cast<int>(word.size()),
            wide.data(), static_cast<int>(wide.size()), nullptr, nullptr, 0);
        if (count > 0) word.assign(wide.data(), count);
    }
    for (auto& c : word) {
        if (c >= L'！' && c <= L'～') c -= 0xfee0;
        if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
    }
    word.erase(std::remove_if(word.begin(), word.end(), [](wchar_t c) {
        return c == L' ' || c == L'　' || c == L'_' || c == L'-' || c == L'\r' || c == L'\t';
    }), word.end());
    return word;
}

std::optional<MmdBone> targetBone(std::wstring_view word) {
    constexpr struct { std::wstring_view japanese, english; B target; } names[] = {
        {L"下半身", L"lowerbody", B::pelvis}, {L"上半身", L"upperbody", B::spine},
        {L"上半身2", L"upperbody2", B::spine1}, {L"上半身3", L"upperbody3", B::spine2},
        {L"首", L"neck", B::neck}, {L"頭", L"head", B::head},
        {L"左肩", L"leftshoulder", B::leftShoulder}, {L"右肩", L"rightshoulder", B::rightShoulder},
        {L"左腕", L"leftarm", B::leftArm}, {L"右腕", L"rightarm", B::rightArm},
        {L"左ひじ", L"leftelbow", B::leftElbow}, {L"右ひじ", L"rightelbow", B::rightElbow},
        {L"左手首", L"leftwrist", B::leftHand}, {L"右手首", L"rightwrist", B::rightHand},
        {L"左足", L"leftleg", B::leftHip}, {L"右足", L"rightleg", B::rightHip},
        {L"左ひざ", L"leftknee", B::leftKnee}, {L"右ひざ", L"rightknee", B::rightKnee},
        {L"左足首", L"leftankle", B::leftAnkle}, {L"右足首", L"rightankle", B::rightAnkle},
        {L"左つま先", L"lefttoe", B::leftToe}, {L"右つま先", L"righttoe", B::rightToe},
        {L"全ての親", L"motherbone", B::root}, {L"センター", L"center", B::center},
        {L"グルーブ", L"groove", B::groove}, {L"腰", L"waist", B::waist}, {L"左足ik", L"leftlegik", B::leftIk},
        {L"右足ik", L"rightlegik", B::rightIk}, {L"左足ik親", L"leftlegikparent", B::leftIkParent},
        {L"右足ik親", L"rightlegikparent", B::rightIkParent},
        {L"左つま先ik", L"lefttoeik", B::leftToeIk}, {L"右つま先ik", L"righttoeik", B::rightToeIk},
        {L"左腕捩", L"leftarmtwist", B::leftArmTwist}, {L"右腕捩", L"rightarmtwist", B::rightArmTwist},
        {L"左手捩", L"leftwristtwist", B::leftWristTwist}, {L"右手捩", L"rightwristtwist", B::rightWristTwist},
        {L"左肩p", L"leftshoulderp", B::leftShoulderP}, {L"右肩p", L"rightshoulderp", B::rightShoulderP},
        {L"両目", L"eyes", B::bothEyes}, {L"左目", L"lefteye", B::leftEye}, {L"右目", L"righteye", B::rightEye},
        {L"左足首d", L"leftankled", B::leftAnkleD}, {L"右足首d", L"rightankled", B::rightAnkleD}};
    const auto found = std::find_if(std::begin(names), std::end(names), [&](const auto& entry) {
        return entry.japanese == word || entry.english == word;
    });
    if (found != std::end(names)) return found->target;
    if (word == L"左肘") return B::leftElbow;
    if (word == L"右肘") return B::rightElbow;
    if (word == L"左膝") return B::leftKnee;
    if (word == L"右膝") return B::rightKnee;
    for (const bool left : {true, false}) {
        const std::wstring_view side = left ? L"左" : L"右";
        const std::wstring_view englishSide = left ? L"left" : L"right";
        constexpr std::wstring_view digits[]{L"親指", L"人指", L"中指", L"薬指", L"小指", L"人差指", L"人差し指"};
        constexpr std::wstring_view english[]{L"thumb", L"index", L"middle", L"ring", L"little", L"indexfinger", L"pinky"};
        for (unsigned i = 0; i < std::size(digits); ++i) {
            const auto prefix = std::wstring(side) + std::wstring(digits[i]);
            const auto en = std::wstring(englishSide) + std::wstring(english[i]);
            const bool japanese = word.size() == prefix.size() + 1 && word.compare(0, prefix.size(), prefix) == 0;
            if (!japanese && !(word.size() == en.size() + 1 && word.compare(0, en.size(), en) == 0)) continue;
            const auto digit = i == 5 || (i == 6 && japanese) ? 1u : i == 6 ? 4u : i;
            // PMX thumbs count from 0 (親指０), the other fingers from 1.
            const int joint = word.back() - (digit == 0 && japanese ? L'0' : L'1');
            if (joint >= 0 && joint < 3)
                return static_cast<B>(static_cast<unsigned>(left ? B::leftFingers : B::rightFingers) + digit * 3 + joint);
        }
    }
    return std::nullopt;
}

// Deform bones some models key in place of the usual ones.
std::optional<MmdBone> alternateBone(std::wstring_view name) {
    constexpr std::pair<std::wstring_view, B> deformBones[]{
        {L"左足d", B::leftHip}, {L"右足d", B::rightHip}, {L"左ひざd", B::leftKnee}, {L"右ひざd", B::rightKnee},
        {L"左膝d", B::leftKnee}, {L"右膝d", B::rightKnee}, {L"左足首d", B::leftAnkle}, {L"右足首d", B::rightAnkle},
        {L"左足先ex", B::leftToe}, {L"右足先ex", B::rightToe}};
    const auto found = std::find_if(std::begin(deformBones), std::end(deformBones), [name](const auto& bone) { return name == bone.first; });
    return found == std::end(deformBones) ? std::nullopt : std::optional{found->second};
}

// Bones some models add on top of the standard ones: adjustment bones (頭調整...), whose turn and move add to the bone
// they adjust, and grips (手握り, 人指握 or 人握り...), which curl the fingers.
struct ExtraBone {
    bool grip = false;
    std::size_t index = 0;  // the adjusted MmdBone, or the grip (see mmdGripCount)
};
std::optional<ExtraBone> extraBone(std::wstring_view word) {
    constexpr std::wstring_view adjust = L"調整";
    if (word.size() > adjust.size() && word.substr(word.size() - adjust.size()) == adjust) {
        const auto bone = targetBone(word.substr(0, word.size() - adjust.size()));
        if (bone) return ExtraBone{false, static_cast<std::size_t>(*bone)};
        return std::nullopt;
    }
    if (word.size() < 3 || (word[0] != L'左' && word[0] != L'右')) return std::nullopt;
    const std::size_t base = word[0] == L'左' ? 0 : 6;
    auto rest = word.substr(1);
    if (rest.back() == L'り') rest.remove_suffix(1);
    if (rest.empty() || rest.back() != L'握') return std::nullopt;
    rest.remove_suffix(1);
    if (rest == L"手") return ExtraBone{true, base};
    constexpr std::wstring_view digits[]{L"親指", L"人指", L"中指", L"薬指", L"小指"};
    constexpr std::wstring_view shortDigits[]{L"親", L"人", L"中", L"薬", L"小"};
    for (std::size_t digit = 0; digit < 5; ++digit)
        if (rest == digits[digit] || rest == shortDigits[digit] || (digit == 1 && (rest == L"人差指" || rest == L"人差し指")))
            return ExtraBone{true, base + 1 + digit};
    return std::nullopt;
}

bool hasTransform(const MmdTrack& track) {
    return std::any_of(track.begin(), track.end(), [](const MmdKey& key) {
        return std::any_of(key.offset.begin(), key.offset.end(), [](float value) { return std::abs(value) > 1e-5f; }) ||
            std::abs(key.rotation[0]) + std::abs(key.rotation[1]) + std::abs(key.rotation[2]) > 1e-5f;
    });
}

void useDeformTracks(MmdTracks& primary, MmdTracks& alternate) {
    for (std::size_t i = 0; i < primary.size(); ++i) {
        if (alternate[i].empty() || hasTransform(primary[i])) continue;
        if (primary[i].empty() || hasTransform(alternate[i])) primary[i] = std::move(alternate[i]);
    }
}

std::optional<MmdExpression> targetExpression(std::string_view name) {
    using E = MmdExpression;
    constexpr std::pair<std::wstring_view, E> names[]{
        {L"まばたき", E::blink}, {L"瞬き", E::blink}, {L"blink", E::blink},
        {L"ウィンク", E::leftBlink}, {L"ウィンク2", E::leftBlink}, {L"wink", E::leftBlink}, {L"winkl", E::leftBlink},
        {L"ウィンク右", E::rightBlink}, {L"ウィンク2右", E::rightBlink}, {L"winkr", E::rightBlink},
        {L"笑い", E::eyeSmile}, {L"笑顔", E::eyeSmile}, {L"eyesmile", E::eyeSmile}, {L"smileeyes", E::eyeSmile},
        {L"びっくり", E::wideEyes}, {L"surprised", E::wideEyes}, {L"wideeyes", E::wideEyes},
        {L"上", E::browUp}, {L"browup", E::browUp},
        {L"下", E::browDown}, {L"困る", E::browDown}, {L"真面目", E::browDown}, {L"browdown", E::browDown},
        {L"怒り", E::browAngry}, {L"angry", E::browAngry},
        {L"あ", E::mouthA}, {L"あ2", E::mouthA}, {L"a", E::mouthA}, {L"moutha", E::mouthA},
        {L"い", E::mouthI}, {L"i", E::mouthI}, {L"mouthi", E::mouthI},
        {L"う", E::mouthU}, {L"u", E::mouthU}, {L"mouthu", E::mouthU},
        {L"え", E::mouthE}, {L"e", E::mouthE}, {L"mouthe", E::mouthE},
        {L"お", E::mouthO}, {L"o", E::mouthO}, {L"moutho", E::mouthO},
        {L"にこり", E::browSmile}, {L"smile", E::smile}, {L"ω", E::smile},
        {L"∧", E::frown}, {L"への字", E::frown}, {L"frown", E::frown},
        {L"にやり", E::smirk}, {L"にやり2", E::smirk}, {L"smirk", E::smirk}};
    const auto word = normalName(name);
    const auto found = std::find_if(std::begin(names), std::end(names), [&](const auto& entry) { return entry.first == word; });
    return found == std::end(names) ? std::nullopt : std::optional{found->second};
}

void validate(MmdKey& key) {
    if (key.frame > maxMmdFrame || !std::all_of(key.offset.begin(), key.offset.end(), [](float coordinate) {
        return std::isfinite(coordinate) && std::abs(coordinate) <= 100000.f;
    })) throw std::runtime_error(TR_MARK("An MMD keyframe is outside the supported range."));
    float norm = 0;
    for (const auto value : key.rotation) norm += value * value;
    if (!std::isfinite(norm) || norm > 4.f) throw std::runtime_error(TR_MARK("An MMD bone rotation is invalid."));
    if (norm < .00001f) key.rotation = {0, 0, 0, 1};
}

void readVmdFooter(const Bytes& bytes, std::size_t at, MmdMotion& motion) {
    constexpr unsigned cameraSize = 61;
    if (at == bytes.size()) return;
    const auto cameras = read<std::uint32_t>(bytes, at);
    at += 4;
    if (cameras > (bytes.size() - at) / cameraSize) throw std::runtime_error(TR_MARK("The VMD camera table is truncated."));
    motion.camera.reserve(cameras);
    for (unsigned i = 0; i < cameras; ++i, at += cameraSize) {
        MmdCameraKey key;
        key.frame = read<std::uint32_t>(bytes, at);
        key.distance = read<float>(bytes, at + 4);
        key.target = read<decltype(key.target)>(bytes, at + 8);
        key.rotation = read<decltype(key.rotation)>(bytes, at + 20);
        for (std::size_t channel = 0; channel < key.curves.size(); ++channel) {
            const auto* points = bytes.data() + at + 32 + channel * 4;
            key.curves[channel] = {points[0], points[2], points[1], points[3]};
            for (auto& value : key.curves[channel]) value = (std::min)(value, std::uint8_t{127});
        }
        const auto fov = read<std::uint32_t>(bytes, at + 56);
        key.perspective = bytes[at + 60] == 0;
        const auto bounded = [](const auto& values) {
            return std::all_of(values.begin(), values.end(), [](float value) { return std::isfinite(value) && std::abs(value) <= 100000.f; });
        };
        if (key.frame > maxMmdFrame || !bounded(key.target) || !bounded(key.rotation) || !std::isfinite(key.distance) ||
            std::abs(key.distance) > 100000.f || fov > 180 || bytes[at + 60] > 1)
            continue;
        key.fieldOfView = std::clamp(static_cast<float>(fov), 1.f, 179.f);
        motion.camera.push_back(key);
    }
    std::stable_sort(motion.camera.begin(), motion.camera.end(), [](const auto& a, const auto& b) { return a.frame < b.frame; });
    motion.camera.erase(std::unique(motion.camera.begin(), motion.camera.end(), [](const auto& a, const auto& b) {
        return a.frame == b.frame;
    }), motion.camera.end());

    // Lights and self-shadow, then the IK switches.
    for (const unsigned size : {28u, 9u}) {
        if (at == bytes.size()) return;
        const auto count = read<std::uint32_t>(bytes, at);
        at += 4;
        if (count > (bytes.size() - at) / size) throw std::runtime_error(TR_MARK("The VMD footer is truncated."));
        at += std::size_t(count) * size;
    }
    if (at == bytes.size()) return;
    const auto keyCount = read<std::uint32_t>(bytes, at);
    at += 4;
    if (keyCount > (bytes.size() - at) / 9) throw std::runtime_error(TR_MARK("The VMD IK table is truncated."));
    for (unsigned k = 0; k < keyCount; ++k) {
        const auto frame = read<std::uint32_t>(bytes, at);
        const auto switches = read<std::uint32_t>(bytes, at + 5);
        at += 9;
        if (switches > (bytes.size() - at) / 21) throw std::runtime_error(TR_MARK("The VMD IK record is truncated."));
        for (unsigned j = 0; j < switches; ++j, at += 21) {
            auto name = std::string_view(reinterpret_cast<const char*>(bytes.data() + at), 20);
            name = name.substr(0, name.find('\0'));
            const auto bone = targetBone(normalName(name));
            if (frame > maxMmdFrame || !bone) continue;
            constexpr B controls[]{B::leftIk, B::rightIk, B::leftToeIk, B::rightToeIk};
            const auto control = std::find(std::begin(controls), std::end(controls), *bone);
            if (control != std::end(controls)) motion.ik[control - std::begin(controls)].emplace_back(frame, bytes[at + 20] != 0);
        }
    }
    for (auto& track : motion.ik)
        std::stable_sort(track.begin(), track.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
}

MmdMotion readVmd(const Bytes& bytes) {
    constexpr std::string_view v2 = "Vocaloid Motion Data 0002";
    constexpr std::string_view v1 = "Vocaloid Motion Data file";
    const std::string_view contents(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const auto modelSize = contents.substr(0, v2.size()) == v2 ? 20u : contents.substr(0, v1.size()) == v1 ? 10u : 0u;
    if (!modelSize) throw std::runtime_error(TR_MARK("The file does not have a recognised VMD header."));
    constexpr auto stride = 111u;
    const auto first = 30 + modelSize + 4;
    const auto keys = read<std::uint32_t>(bytes, first - 4);
    if (keys > (bytes.size() - first) / stride) throw std::runtime_error(TR_MARK("The VMD bone table is incomplete."));
    MmdMotion result;
    MmdTracks alternate;
    for (unsigned i = 0; i < keys; ++i) {
        const auto at = first + std::size_t(i) * stride;
        auto name = contents.substr(at, 15);
        name = name.substr(0, name.find('\0'));
        const auto word = normalName(name);
        const auto primary = targetBone(word);
        const auto bone = primary ? primary : alternateBone(word);
        const auto extra = bone ? std::nullopt : extraBone(word);
        if (!bone && !extra) continue;
        MmdKey key{};
        key.frame = read<std::uint32_t>(bytes, at + 15);
        key.offset = read<decltype(key.offset)>(bytes, at + 19);
        key.rotation = read<decltype(key.rotation)>(bytes, at + 31);
        for (std::size_t channel = 0; channel < key.curves.size(); ++channel)
            for (std::size_t control = 0; control < 4; ++control)
                key.curves[channel][control] = (std::min)(bytes[at + 47 + channel + control * 4], std::uint8_t{127});
        validate(key);
        if (extra) (extra->grip ? result.grips[extra->index] : result.adjust[extra->index]).push_back(key);
        else (primary ? result.tracks : alternate)[static_cast<unsigned>(*bone)].push_back(key);
    }
    useDeformTracks(result.tracks, alternate);
    const auto tidy = [](MmdTrack& track) {
        std::stable_sort(track.begin(), track.end(), [](const MmdKey& a, const MmdKey& b) { return a.frame < b.frame; });
        track.erase(std::unique(track.begin(), track.end(), [](const MmdKey& a, const MmdKey& b) { return a.frame == b.frame; }), track.end());
    };
    for (auto& track : result.tracks) tidy(track);
    for (auto& track : result.adjust) tidy(track);
    for (auto& track : result.grips) tidy(track);
    auto at = first + std::size_t(keys) * stride;
    if (at == bytes.size()) return result;
    const auto count = read<std::uint32_t>(bytes, at);
    at += 4;
    constexpr unsigned expressionSize = 23;
    if (count > (bytes.size() - at) / expressionSize) throw std::runtime_error(TR_MARK("The VMD expression table is truncated."));
    for (unsigned i = 0; i < count; ++i, at += expressionSize) {
        const auto name = contents.substr(at, 15);
        const auto expression = targetExpression(name.substr(0, name.find('\0')));
        if (!expression) continue;
        const auto frame = read<std::uint32_t>(bytes, at + 15);
        const auto weight = read<float>(bytes, at + 19);
        if (frame > maxMmdFrame || !std::isfinite(weight)) throw std::runtime_error(TR_MARK("A VMD expression is invalid."));
        result.expressions[static_cast<unsigned>(*expression)].emplace_back(frame, std::clamp(weight, 0.f, 1.f));
    }
    for (auto& track : result.expressions) {
        std::stable_sort(track.begin(), track.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        // Some models key aliases of the same expression in the same frame.
        auto out = track.begin();
        for (const auto& key : track) {
            if (out != track.begin() && std::prev(out)->first == key.first) std::prev(out)->second = (std::max)(std::prev(out)->second, key.second);
            else *out++ = key;
        }
        track.erase(out, track.end());
    }
    // A deform ankle (足首D) adds its own turn to the ankle it follows: folded into the ankle track, sampled every
    // frame so both keep their own curves.
    for (unsigned side = 0; side < 2; ++side) {
        auto& extra = result.tracks[static_cast<unsigned>(B::leftAnkleD) + side];
        auto& ankle = result.tracks[static_cast<unsigned>(B::leftAnkle) + side];
        if (extra.empty()) continue;
        const auto from = (std::min)(extra.front().frame, ankle.empty() ? extra.front().frame : ankle.front().frame);
        const auto to = (std::max)(extra.back().frame, ankle.empty() ? extra.back().frame : ankle.back().frame);
        if (to - from <= 40000) {
            MmdTrack merged;
            merged.reserve(to - from + 1);
            for (auto frame = from; frame <= to; ++frame) {
                const auto own = ankle.empty() ? MmdKey{} : sampleMmdTrack(ankle, static_cast<float>(frame));
                const auto added = sampleMmdTrack(extra, static_cast<float>(frame));
                MmdKey key;
                key.frame = frame;
                key.offset = own.offset;
                const auto load = [](const std::array<float, 4>& q) { return XMVectorSet(q[0], q[1], q[2], q[3]); };
                XMFLOAT4 q;
                XMStoreFloat4(&q, XMQuaternionNormalize(XMQuaternionMultiply(load(added.rotation), load(own.rotation))));
                key.rotation = {q.x, q.y, q.z, q.w};
                merged.push_back(key);
            }
            ankle = std::move(merged);
        }
        extra.clear();
    }
    readVmdFooter(bytes, at, result);
    return result;
}

template<class T> void readTuple(std::string_view contents, T& values) {
    std::istringstream input{std::string(contents)};
    input.imbue(std::locale::classic());
    for (std::size_t i = 0; i < values.size(); ++i) {
        char comma = 0;
        if (!(input >> values[i]) || (i + 1 < values.size() && (!(input >> comma) || comma != ',')))
            throw std::runtime_error(TR_MARK("A VPD transform is invalid."));
    }
}

MmdMotion readVpd(const Bytes& bytes) {
    constexpr std::string_view signature = "Vocaloid Pose Data file";
    std::string_view body(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const bool utf8 = body.substr(0, 3) == "\xef\xbb\xbf";
    if (utf8) body.remove_prefix(3);
    if (body.substr(0, signature.size()) != signature) throw std::runtime_error(TR_MARK("The file does not have a recognised VPD header."));
    MmdMotion result;
    result.pose = true;
    MmdTracks alternate;
    std::size_t cursor = signature.size();
    for (;;) {
        const auto start = body.find("Bone", cursor);
        if (start == body.npos) break;
        const auto brace = body.find('{', start + 4);
        if (brace == body.npos) throw std::runtime_error(TR_MARK("A VPD bone block is incomplete."));
        cursor = brace + 1;
        const auto label = body.substr(start + 4, brace - start - 4);
        if (label.empty() || label.find_first_not_of("0123456789 \t") != label.npos) continue;
        const auto end = body.find('}', cursor);
        const auto line = body.find('\n', cursor);
        if (end == body.npos || line == body.npos || line >= end) throw std::runtime_error(TR_MARK("A VPD bone block is incomplete."));
        const auto name = body.substr(cursor, line - cursor);
        const auto word = normalName(name, utf8);
        auto primary = targetBone(word);
        auto bone = primary ? primary : alternateBone(word);
        auto extra = bone ? std::nullopt : extraBone(word);
        if (!bone && !extra) {
            // The other encoding: a tool may mark a file UTF-8 and still write MMD's Shift-JIS names, or the reverse.
            const auto utfWord = normalName(name, !utf8);
            primary = targetBone(utfWord);
            bone = primary ? primary : alternateBone(utfWord);
            extra = bone ? std::nullopt : extraBone(utfWord);
        }
        cursor = end + 1;
        if (!bone && !extra) continue;
        const auto position = body.find(';', line + 1);
        const auto afterPosition = body.find('\n', line + 1);
        const auto rotation = afterPosition == body.npos ? body.npos : body.find(';', afterPosition + 1);
        if (position >= afterPosition || rotation == body.npos || rotation >= end) throw std::runtime_error(TR_MARK("A VPD transform is incomplete."));
        MmdKey key{};
        readTuple(body.substr(line + 1, position - line - 1), key.offset);
        readTuple(body.substr(afterPosition + 1, rotation - afterPosition - 1), key.rotation);
        validate(key);
        if (extra) (extra->grip ? result.grips[extra->index] : result.adjust[extra->index]) = {key};
        else (primary ? result.tracks : alternate)[static_cast<unsigned>(*bone)] = {key};
    }
    useDeformTracks(result.tracks, alternate);
    return result;
}

// ---- Math ---------------------------------------------------------------------------------

XMVECTOR v3(const std::array<float, 3>& v) { return XMVectorSet(v[0], v[1], v[2], 0.f); }
XMVECTOR q4(const std::array<float, 4>& q) {
    const auto value = XMVectorSet(q[0], q[1], q[2], q[3]);
    const float size = XMVectorGetX(XMVector4LengthSq(value));
    return std::isfinite(size) && size > 1e-8f ? XMQuaternionNormalize(value) : XMQuaternionIdentity();
}
std::array<float, 3> s3(FXMVECTOR v) { return {XMVectorGetX(v), XMVectorGetY(v), XMVectorGetZ(v)}; }
std::array<float, 4> s4(FXMVECTOR q) { return {XMVectorGetX(q), XMVectorGetY(q), XMVectorGetZ(q), XMVectorGetW(q)}; }
float lengthOf(FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); }
std::size_t at(J joint) { return static_cast<std::size_t>(joint); }
std::size_t at(B bone) { return static_cast<std::size_t>(bone); }

XMVECTOR shortestArc(FXMVECTOR from, FXMVECTOR to) {
    const auto a = XMVector3Normalize(from), b = XMVector3Normalize(to);
    const float d = XMVectorGetX(XMVector3Dot(a, b));
    if (d < -.9999f) {
        auto axis = XMVector3Cross(a, XMVectorSet(0, 1, 0, 0));
        if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-6f) axis = XMVector3Cross(a, XMVectorSet(1, 0, 0, 0));
        return XMQuaternionRotationAxis(axis, XM_PI);
    }
    return XMQuaternionNormalize(XMVectorSetW(XMVector3Cross(a, b), 1.f + d));
}

// The part of a turn about `axis` (its twist), without any swing away from it.
XMVECTOR twistAbout(FXMVECTOR turn, FXMVECTOR axis) {
    const auto unit = XMVector3Normalize(axis);
    const auto along = unit * XMVector3Dot(turn, unit);
    const auto twist = XMVectorSetW(along, XMVectorGetW(turn));
    const float size = XMVectorGetX(XMVector4LengthSq(twist));
    return size > 1e-10f ? XMQuaternionNormalize(twist) : XMQuaternionIdentity();
}

bool ikOn(const MmdMotion& motion, std::size_t control, float frame) {
    const auto& switches = motion.ik[control];
    const auto change = std::upper_bound(switches.begin(), switches.end(), frame, [](float time, const auto& entry) { return time < entry.first; });
    return change == switches.begin() || std::prev(change)->second;
}

// ---- The reference skeleton --------------------------------------------------------------

struct ReferenceJoint {
    std::string_view name;
    int models;
    float position[3];
    bool mirrored;
};

#include "mmd_reference.inc"

XMVECTOR reference(std::string_view name, std::size_t side = 0) {
    for (const auto& joint : referenceJoints) {
        if (joint.name != name) continue;
        const float x = joint.mirrored && side ? -joint.position[0] : joint.position[0];
        return XMVectorSet(x, joint.position[1], joint.position[2], 0.f);
    }
    throw std::logic_error("Missing MMD reference joint.");
}

XMMATRIX turnTowards(FXMVECTOR fromVector, FXMVECTOR toVector) {
    const auto from = XMVector3Normalize(fromVector), to = XMVector3Normalize(toVector);
    const auto cosine = std::clamp(XMVectorGetX(XMVector3Dot(from, to)), -1.f, 1.f);
    if (cosine > .99999f) return XMMatrixIdentity();
    return XMMatrixRotationAxis(cosine < -.99999f ? XMVector3Orthogonal(from) : XMVector3Cross(from, to), std::acos(cosine));
}

// The twist controls turn about the source model's limb, so their keyed axes reveal its rest angle.
std::optional<XMVECTOR> keyedTwistAxis(const MmdTrack& track, bool left) {
    auto axis = XMVectorZero();
    for (const auto& key : track) {
        const auto& q = key.rotation;
        if (std::abs(q[0]) < .08f) continue;
        const auto sign = (q[0] > 0.f) == left ? 1.f : -1.f;
        axis += XMVectorSet(q[0], q[1], q[2], 0.f) * sign;
    }
    if (XMVectorGetX(XMVector3LengthSq(axis)) < .001f) return std::nullopt;
    return XMVector3Normalize(axis);
}

bool descendsFrom(const MmdRest& rest, std::size_t joint, std::size_t ancestor) {
    for (auto up = rest.parent[joint]; up >= 0; up = rest.parent[up])
        if (static_cast<std::size_t>(up) == ancestor) return true;
    return false;
}

void rotateBranch(MmdRest& rest, J pivot, const XMMATRIX& turn) {
    const auto origin = v3(rest.position[at(pivot)]);
    for (std::size_t i = 0; i < mmdJointCount; ++i)
        if (descendsFrom(rest, i, at(pivot))) rest.position[i] = s3(origin + XMVector3TransformNormal(v3(rest.position[i]) - origin, turn));
}

// The VMD bone whose keys turn a joint, or MmdBone::count for joints that only follow their parent.
MmdBone driverOf(J joint) {
    const auto value = static_cast<unsigned>(joint);
    const auto paired = [&](J left, B bone) { return static_cast<B>(static_cast<unsigned>(bone) + (value - static_cast<unsigned>(left))); };
    switch (joint) {
    case J::root: return B::root;
    case J::center: return B::center;
    case J::groove: return B::groove;
    case J::waist: return B::waist;
    case J::lowerBody: return B::pelvis;
    case J::upperBody: return B::spine;
    case J::upperBody2: return B::spine1;
    case J::upperBody3: return B::spine2;
    case J::neck: return B::neck;
    case J::head: return B::head;
    case J::leftShoulder: case J::rightShoulder: return paired(J::leftShoulder, B::leftShoulder);
    case J::leftArm: case J::rightArm: return paired(J::leftArm, B::leftArm);
    case J::leftArmTwist: case J::rightArmTwist: return paired(J::leftArmTwist, B::leftArmTwist);
    case J::leftElbow: case J::rightElbow: return paired(J::leftElbow, B::leftElbow);
    case J::leftWristTwist: case J::rightWristTwist: return paired(J::leftWristTwist, B::leftWristTwist);
    case J::leftWrist: case J::rightWrist: return paired(J::leftWrist, B::leftHand);
    case J::leftHip: case J::rightHip: return paired(J::leftHip, B::leftHip);
    case J::leftKnee: case J::rightKnee: return paired(J::leftKnee, B::leftKnee);
    case J::leftAnkle: case J::rightAnkle: return paired(J::leftAnkle, B::leftAnkle);
    case J::leftToe: case J::rightToe: return paired(J::leftToe, B::leftToe);
    default: break;
    }
    if (value >= static_cast<unsigned>(J::leftFingers) && value < static_cast<unsigned>(J::count)) {
        const bool right = value >= static_cast<unsigned>(J::rightFingers);
        const auto offset = value - static_cast<unsigned>(right ? J::rightFingers : J::leftFingers);
        const auto digit = offset / 4, segment = offset % 4;
        if (segment < 3) return static_cast<B>(static_cast<unsigned>(right ? B::rightFingers : B::leftFingers) + digit * 3 + segment);
    }
    return B::count;
}

// ---- Faces ----------------------------------------------------------------------------------

float sampleWeight(const MmdExpressionTrack& track, float frame) {
    if (track.empty()) return 0.f;
    const auto after = std::upper_bound(track.begin(), track.end(), frame, [](float time, const auto& key) { return time < key.first; });
    if (after == track.begin()) return track.front().second;
    const auto& before = *std::prev(after);
    if (after == track.end()) return before.second;
    const float t = (frame - before.first) / (std::max)(1.f, float(after->first - before.first));
    return before.second + (after->second - before.second) * t;
}

}

// ---- Public ---------------------------------------------------------------------------------

MmdMotion readMmd(const std::vector<unsigned char>& data, bool pose) { return pose ? readVpd(data) : readVmd(data); }

float sampleMmdCurve(const MmdCurve& curve, float fraction) {
    if (fraction <= 0.f || fraction >= 1.f || (curve[0] == curve[1] && curve[2] == curve[3])) return fraction;
    const auto cubic = [](float t, std::uint8_t a, std::uint8_t b) {
        const float u = 1.f - t;
        return (3.f / 127.f) * (u * u * t * a + u * t * t * b) + t * t * t;
    };
    float lo = 0.f, hi = 1.f;
    for (unsigned i = 0; i < 12; ++i) {
        const float middle = (lo + hi) * .5f;
        if (cubic(middle, curve[0], curve[2]) < fraction) lo = middle;
        else hi = middle;
    }
    return cubic((lo + hi) * .5f, curve[1], curve[3]);
}

MmdKey sampleMmdTrack(const MmdTrack& track, float frame) {
    if (track.empty()) return {};
    const auto end = std::upper_bound(track.begin(), track.end(), frame, [](float time, const MmdKey& key) { return time < key.frame; });
    if (end == track.begin()) return *end;
    const auto& start = *std::prev(end);
    if (end == track.end()) return start;
    const float fraction = (frame - start.frame) / (end->frame - start.frame);
    MmdKey result;
    result.frame = start.frame;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const auto t = sampleMmdCurve(end->curves[axis], fraction);
        result.offset[axis] = start.offset[axis] + (end->offset[axis] - start.offset[axis]) * t;
    }
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionSlerp(q4(start.rotation), q4(end->rotation), sampleMmdCurve(end->curves[3], fraction)));
    result.rotation = {q.x, q.y, q.z, q.w};
    return result;
}

MmdCameraKey sampleMmdCamera(const MmdCameraTrack& track, float frame) {
    if (track.empty() || !std::isfinite(frame)) return {};
    const auto after = std::upper_bound(track.begin(), track.end(), frame, [](float time, const MmdCameraKey& key) { return time < key.frame; });
    if (after == track.begin()) return track.front();
    const auto& before = *std::prev(after);
    if (after == track.end() || after->frame - before.frame <= 1) return before;
    const auto fraction = (frame - before.frame) / (after->frame - before.frame);
    // As for bones, the curve stored on a key shapes the way to it from the key before.
    const auto between = [&](float a, float b, std::size_t curve) { return a + (b - a) * sampleMmdCurve(after->curves[curve], fraction); };
    auto result = before;
    for (unsigned axis = 0; axis < 3; ++axis) {
        result.target[axis] = between(before.target[axis], after->target[axis], axis);
        result.rotation[axis] = between(before.rotation[axis], after->rotation[axis], 3);
    }
    result.distance = between(before.distance, after->distance, 4);
    result.fieldOfView = between(before.fieldOfView, after->fieldOfView, 5);
    return result;
}

std::size_t mmdShotAt(const MmdCameraTrack& track, float frame) {
    std::size_t cuts = 0;
    for (std::size_t i = 1; i < track.size() && track[i].frame <= frame; ++i)
        if (track[i].frame - track[i - 1].frame <= 1) ++cuts;
    return cuts;
}

MmdView mmdCameraView(const MmdCameraKey& key) {
    // An MMD camera looks along +z of its own frame: roll first, then pitch, then heading (Direct3D's yaw-pitch-roll
    // order, as MMD uses). With the signs VMD stores, a positive heading moves the camera to the model's left (+x) and
    // a positive pitch moves it below the target. The eye sits `distance` along the view from the target: MMD distances
    // are usually negative, with the camera in front of the target.
    const auto turn = [&](std::array<float, 3> v) {
        const auto rotate = [](float angle, float& a, float& b) {
            const float c = std::cos(angle), s = std::sin(angle), x = a, y = b;
            a = x * c - y * s;
            b = x * s + y * c;
        };
        rotate(-key.rotation[2], v[0], v[1]);  // roll about z
        rotate(-key.rotation[0], v[1], v[2]);  // pitch about x
        rotate(-key.rotation[1], v[2], v[0]);  // heading about y
        return v;
    };
    MmdView view;
    view.forward = turn({0.f, 0.f, 1.f});
    view.up = turn({0.f, 1.f, 0.f});
    view.target = key.target;
    for (int i = 0; i < 3; ++i) view.eye[i] = key.target[i] + view.forward[i] * key.distance;
    view.fieldOfView = key.fieldOfView;
    return view;
}

float mmdGroundOffset(const Motion& motion) {
    // An MMD motion's rest stance is the reference skeleton's, 8 cm a unit, its heights from the rest stance's floor.
    static const auto reference = [] {
        const auto rest = mmdRest(MmdMotion{});
        const auto& l = rest.position[at(J::leftHip)];
        const auto& r = rest.position[at(J::rightHip)];
        const float hips = (l[1] + r[1]) * .5f * .08f, head = rest.position[at(J::head)][1] * .08f;
        const float leg = lengthOf(v3(rest.position[at(J::leftHip)]) - v3(rest.position[at(J::leftKnee)])) * .08f +
                          lengthOf(v3(rest.position[at(J::leftKnee)]) - v3(rest.position[at(J::leftAnkle)])) * .08f;
        return std::array<float, 3>{hips, head, leg};
    }();
    if (!motion.has[sPelvis] || !motion.has[sHead] || std::abs(motion.leg - reference[2]) > 2e-3f) return 0.f;
    const float hips = motion.rest[sPelvis][1], head = motion.rest[sHead][1];
    if (std::abs((head - hips) - (reference[1] - reference[0])) > 2e-3f) return 0.f;
    return reference[1] - head;
}

bool mmdShotOnBody(const MmdCameraKey& key, const std::vector<MmdMark>& marks, float gameFieldOfView, float distance,
                   MmdView& view) {
    return mmdShotOnBody(key, marks, gameFieldOfView, distance, view, mmdNearestShot);
}

bool mmdShotOnBody(const MmdCameraKey& key, const std::vector<MmdMark>& marks, float gameFieldOfView, float distance,
                   MmdView& view, float nearest) {
    using V = std::array<float, 3>;
    const auto finite = [](const V& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); };
    const auto add = [](const V& a, const V& b) { return V{a[0] + b[0], a[1] + b[1], a[2] + b[2]}; };
    const auto sub = [](const V& a, const V& b) { return V{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
    const auto mul = [](const V& a, float s) { return V{a[0] * s, a[1] * s, a[2] * s}; };
    const auto dot = [](const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    if (marks.empty() || !finite(key.target) || !finite(key.rotation) || !std::isfinite(key.distance) ||
        !std::isfinite(key.fieldOfView) || !std::isfinite(gameFieldOfView) || !std::isfinite(distance))
        return false;
    for (const auto& mark : marks)
        if (!finite(mark.source) || !finite(mark.body) || !std::isfinite(mark.scale) || mark.scale <= 0.f) return false;

    // A point near the source body, carried onto the character along the body's chain of landmarks: the nearest spot on
    // the chain, the same spot on theirs, and what is left over at their size there. Landmarks can sit close together
    // (MMD's neck and head joints are 4 cm apart), so each segment answers for the points nearest it; segments nearly
    // as near share, so a point moving past the body is carried smoothly.
    struct Carried { V point{}; float scale = 0.f; };
    const auto carry = [&](const V& point) {
        Carried result;
        if (marks.size() == 1) {
            result.point = add(marks[0].body, mul(sub(point, marks[0].source), marks[0].scale));
            result.scale = marks[0].scale;
            return result;
        }
        struct Answer { V point; float scale, away; };
        std::vector<Answer> answers;
        float nearest = std::numeric_limits<float>::infinity();
        for (std::size_t i = 0; i + 1 < marks.size(); ++i) {
            const auto& a = marks[i];
            const auto& b = marks[i + 1];
            const auto along = sub(b.source, a.source);
            const float size = dot(along, along);
            const float t = size > 1e-8f ? std::clamp(dot(sub(point, a.source), along) / size, 0.f, 1.f) : 0.f;
            const auto spot = add(a.source, mul(along, t));
            const auto left = sub(point, spot);
            const float scale = a.scale + (b.scale - a.scale) * t;
            const auto on = add(a.body, mul(sub(b.body, a.body), t));
            answers.push_back({add(on, mul(left, scale)), scale, std::sqrt(dot(left, left))});
            nearest = (std::min)(nearest, answers.back().away);
        }
        constexpr float share = .3f;  // MMD units: how much further a segment may be and still share
        float total = 0.f;
        for (const auto& answer : answers) {
            const float lag = (answer.away - nearest) / share;
            const float weight = std::exp(-lag * lag);
            result.point = add(result.point, mul(answer.point, weight));
            result.scale += answer.scale * weight;
            total += weight;
        }
        result.point = mul(result.point, 1.f / total);
        result.scale /= total;
        return result;
    };

    const auto shot = mmdCameraView(key);
    // How deep the shot sees the source body: its landmarks, those near the middle of the frame counting most.
    float weights = 0.f, depths = 0.f;
    for (const auto& mark : marks) {
        const auto relative = sub(mark.source, shot.eye);
        const float depth = dot(relative, shot.forward);
        if (depth < .5f) continue;
        const float spread = (std::max)(0.f, dot(relative, relative) - depth * depth) / (depth * depth);
        const float weight = 1.f / (spread + .01f);
        weights += weight;
        depths += weight * depth;
    }
    const float depth = weights > 0.f ? depths / weights : -key.distance;
    const auto pivot = carry(add(shot.eye, mul(shot.forward, depth)));

    // The game draws through its own field of view; the subject keeps its size by the camera moving along its view.
    const auto halfTan = [](float degrees) { return std::tan(std::clamp(degrees, 1.f, 150.f) * XM_PI / 360.f); };
    const float zoom = halfTan(key.fieldOfView) / halfTan(std::clamp(gameFieldOfView, mmdLensLeast, mmdLensMost));
    float back = depth * pivot.scale * zoom * std::clamp(distance, .25f, 4.f);
    // A very narrow MMD lens close up (6 degrees on a face) would bring the game's wider lens up to the face, where the
    // game fades the character out; such a shot stays this far off, wider than in MMD. Nearer only when told the game
    // is kept from fading them (`nearest`), and never nearer than a lens can stand to a face.
    constexpr float farthest = 60.f;
    if (!(nearest >= .05f && nearest <= farthest)) nearest = mmdNearestShot;
    if (std::abs(back) < nearest) back = back < 0.f ? -nearest : nearest;
    back = std::clamp(back, -farthest, farthest);
    const auto eye = sub(pivot.point, mul(shot.forward, back));
    if (!finite(eye) || dot(eye, eye) > 80.f * 80.f) return false;
    view = {};
    view.eye = eye;
    view.forward = shot.forward;
    view.up = shot.up;
    view.target = carry(shot.target).point;
    view.fieldOfView = shot.fieldOfView;
    return finite(view.target);
}

float mmdShotShare(const MmdCameraKey& key, const std::vector<MmdMark>& marks) {
    const auto shot = mmdCameraView(key);
    const float half = std::tan(std::clamp(key.fieldOfView, 1.f, 150.f) * XM_PI / 360.f);
    float share = 0.f;
    // Not the first: the ground under them.
    for (std::size_t i = 1; i < marks.size(); ++i) {
        float depth = 0.f, away2 = 0.f;
        for (int axis = 0; axis < 3; ++axis) {
            const float to = marks[i].source[axis] - shot.eye[axis];
            depth += to * shot.forward[axis];
            away2 += to * to;
        }
        if (!(depth > .1f)) continue;
        // How far from the middle, in halves of the picture's height.
        const float off2 = (std::max)(0.f, away2 - depth * depth) / (depth * depth * half * half);
        share += 1.f / ((off2 + .02f) * (off2 + .02f));
    }
    return std::isfinite(share) ? share : 0.f;
}

float mmdOwnLens(const MmdCameraKey& key, float metres, float farthest) {
    const float half = std::tan(std::clamp(std::isfinite(key.fieldOfView) ? key.fieldOfView : 30.f, 1.f, 150.f) * XM_PI / 360.f);
    metres = std::isfinite(metres) ? (std::max)(std::abs(metres), .01f) : .01f;
    const float times = (std::min)(key.perspective ? 1.f : 4.f, farthest / metres);
    return std::clamp(std::atan(half / times) * 360.f / XM_PI, mmdLensLeast, mmdLensMost);
}

float mmdGroundOf(const Motion& motion) {
    const float constant = mmdGroundOffset(motion);
    if (constant == 0.f || !motion.frames || motion.places.size() / sFingers < motion.frames) return constant;
    static const float ankleRest = mmdRest(MmdMotion{}).position[at(J::leftAnkle)][1] * .08f;
    // Both ankles' heights through the motion, counted in steps of 5 mm from two metres under its floor to four above
    // (a height outside that is no planted foot's).
    constexpr float step = .005f, lowest = -2.f;
    constexpr int steps = 1200;
    const auto stepOf = [&](float height) {
        return std::isfinite(height) && height >= lowest && height < lowest + steps * step ? static_cast<int>((height - lowest) / step) : -1;
    };
    const auto ankle = [&](unsigned frame, int slot) { return motion.places[std::size_t(frame) * sFingers + slot][1]; };
    // A long dance is read at frames spread evenly through it, some 8,000 at the most (over two minutes at the 60 a
    // second a dance is kept at): planted feet are as common among those as among all, and this is done in a frame of
    // the game.
    constexpr unsigned mostFrames = 8000;
    const unsigned every = (motion.frames - 1) / mostFrames + 1, looked = (motion.frames - 1) / every + 1;
    std::vector<unsigned> counts(steps, 0u);
    for (unsigned frame = 0; frame < motion.frames; frame += every)
        for (const int slot : {sLFoot, sRFoot})
            if (const int index = stepOf(ankle(frame, slot)); index >= 0) ++counts[static_cast<std::size_t>(index)];
    const int most = static_cast<int>(std::max_element(counts.begin(), counts.end()) - counts.begin());
    // The height feet are planted at: the middle of what lies in the fullest step and the one either side of it.
    double sum = 0.;
    unsigned counted = 0;
    for (unsigned frame = 0; frame < motion.frames; frame += every)
        for (const int slot : {sLFoot, sRFoot}) {
            const float height = ankle(frame, slot);
            const int index = stepOf(height);
            if (index < 0 || std::abs(index - most) > 1) continue;
            sum += height;
            ++counted;
        }
    // A fifth of the two feet's samples, at the least: fewer, and nothing says the feet were standing there.
    if (!counted || counted < looked * 2u / 5u) return constant;
    const float ground = ankleRest - static_cast<float>(sum / counted);
    // Never more than half a metre under the motion's floor, nor more than a quarter of a leg over the rest stance's:
    // the importer puts no floor further than that from where planted feet stand.
    return std::isfinite(ground) && ground > -.5f && ground < constant + .25f * motion.leg ? ground : constant;
}

std::vector<MmdMark> mmdBodyMarks(const Motion& source, const std::array<Vec3, sFingers>& from, const std::array<Vec3, sFingers>& to,
                                  float bodyLeg, float ground, bool matched) {
    constexpr float unit = .08f;  // metres in an MMD unit
    const auto span = [](const Vec3& a, const Vec3& b) { return lengthOf(v3(a) - v3(b)); };
    // Their legs set their size; above the hips their trunk may be longer or shorter than the source's, within reason.
    const float lower = unit * bodyLeg / source.leg;
    const float sourceTrunk = span(from[sNeck], from[sPelvis]), bodyTrunk = span(to[sNeck], to[sPelvis]);
    const float upper = sourceTrunk > .05f && bodyTrunk > .05f ? std::clamp(unit * bodyTrunk / sourceTrunk, lower * .6f, lower * 1.6f) : lower;
    std::vector<MmdMark> marks;
    // Heights from MMD's own ground, where the camera's space has it.
    const auto mark = [&](const Vec3& at, const Vec3& on, float scale) {
        marks.push_back({{at[0] / unit, (at[1] + ground) / unit, at[2] / unit}, on, scale});
    };
    mark({from[sPelvis][0], -ground, from[sPelvis][2]}, {to[sPelvis][0], 0.f, to[sPelvis][2]}, lower);
    mark(from[sPelvis], to[sPelvis], lower);
    // Not the neck: skeletons put that joint at different heights up the neck (MMD's sits just under the head), so a
    // point near the head would be stretched along a neck of another length.
    if (source.has[sSpine2]) {
        Vec3 chest = to[sSpine2];
        if (matched) {
            // As far up the character's spine as the source's chest is up its own, at rest: the share of the way from
            // the hips to the head, along the hips, the chest, the neck and the head as the character has them now.
            const float under = span(source.rest[sSpine2], source.rest[sPelvis]), over = span(source.rest[sHead], source.rest[sSpine2]);
            // A skeleton without a neck joint has it at the hips (as the trunk's measure above allows for): left out.
            const Vec3* spine[4]{&to[sPelvis], &to[sSpine2], &to[sNeck], &to[sHead]};
            int joints = 4;
            if (!(bodyTrunk > .05f)) {
                spine[2] = spine[3];
                joints = 3;
            }
            float lengths[3]{}, whole = 0.f;
            for (int i = 0; i + 1 < joints; ++i) whole += lengths[i] = span(*spine[i + 1], *spine[i]);
            if (source.has[sHead] && under + over > .05f && std::isfinite(whole) && whole > .05f) {
                float left = whole * under / (under + over);
                for (int i = 0; i + 1 < joints; ++i) {
                    if (left > lengths[i] && i + 2 < joints) {
                        left -= lengths[i];
                        continue;
                    }
                    const float t = lengths[i] > 1e-5f ? std::clamp(left / lengths[i], 0.f, 1.f) : 0.f;
                    for (int axis = 0; axis < 3; ++axis) chest[axis] = (*spine[i])[axis] + ((*spine[i + 1])[axis] - (*spine[i])[axis]) * t;
                    break;
                }
            }
        }
        mark(from[sSpine2], chest, upper);
    }
    if (source.has[sHead]) mark(from[sHead], to[sHead], upper);
    return marks;
}

std::uint32_t mmdLastFrame(const MmdMotion& motion) {
    std::uint32_t last = 0;
    for (const auto* group : {&motion.tracks, &motion.adjust})
        for (const auto& track : *group)
            if (!track.empty()) last = (std::max)(last, track.back().frame);
    for (const auto& track : motion.grips)
        if (!track.empty()) last = (std::max)(last, track.back().frame);
    for (const auto& track : motion.expressions)
        if (!track.empty()) last = (std::max)(last, track.back().first);
    return last;
}

namespace {
// Whether `keyed` holds for a bone of the body proper. Props (a book, a chair, a globe) key only the root or centre
// bones every model has; eyes, twists and grips alone move no body part.
template<class Keyed> bool anyBodyBone(const MmdMotion& motion, Keyed keyed) {
    for (std::size_t i = 0; i < motion.tracks.size(); ++i) {
        const auto bone = static_cast<B>(i);
        if (bone == B::root || bone == B::center || bone == B::groove || bone == B::waist || bone == B::bothEyes ||
            bone == B::leftEye || bone == B::rightEye || bone == B::leftArmTwist || bone == B::rightArmTwist ||
            bone == B::leftWristTwist || bone == B::rightWristTwist)
            continue;
        if (keyed(motion.tracks[i]) || keyed(motion.adjust[i])) return true;
    }
    return false;
}
}

bool mmdHasBody(const MmdMotion& motion) {
    // A file that keys every bone at rest beside its morphs (a mouth's lip sync, saved from a full model) moves nothing,
    // or only a twist or a grip: it is faces, made to go with a dance.
    return anyBodyBone(motion, hasTransform);
}

bool mmdKeysBodyAtRest(const MmdMotion& motion) {
    return !mmdHasBody(motion) && anyBodyBone(motion, [](const MmdTrack& track) { return !track.empty(); });
}

std::array<bool, sCount> mmdOverlayParts(const MmdMotion& motion) {
    const auto keyed = [&](B bone) { return hasTransform(motion.tracks[at(bone)]) || hasTransform(motion.adjust[at(bone)]); };
    // The trunk, or anything that carries the whole body: a motion of the whole body.
    for (const auto bone : {B::root, B::center, B::groove, B::waist, B::pelvis, B::spine, B::spine1, B::spine2, B::leftHip,
                            B::rightHip, B::leftKnee, B::rightKnee, B::leftAnkle, B::rightAnkle, B::leftToe, B::rightToe,
                            B::leftIk, B::rightIk, B::leftIkParent, B::rightIkParent, B::leftToeIk, B::rightToeIk,
                            B::leftAnkleD, B::rightAnkleD})
        if (keyed(bone)) return {};
    std::array<bool, sCount> parts{};
    const auto mark = [&](int slot, std::initializer_list<B> bones) {
        for (const auto bone : bones) parts[static_cast<std::size_t>(slot)] = parts[static_cast<std::size_t>(slot)] || keyed(bone);
    };
    mark(sNeck, {B::neck});
    mark(sHead, {B::head});
    for (int side = 0; side < 2; ++side) {
        // Each left bone's right one follows it; a side's arm slots are four on from the other's.
        const auto bone = [side](B left) { return static_cast<B>(static_cast<unsigned>(left) + static_cast<unsigned>(side)); };
        const int arm = side * 4;
        mark(sLClavicle + arm, {bone(B::leftShoulder), bone(B::leftShoulderP)});
        mark(sLUpperArm + arm, {bone(B::leftArm), bone(B::leftArmTwist)});
        mark(sLForearm + arm, {bone(B::leftElbow), bone(B::leftWristTwist)});
        mark(sLHand + arm, {bone(B::leftHand)});
        const auto fingers = static_cast<unsigned>(side ? B::rightFingers : B::leftFingers);
        for (int digit = 0; digit < 5; ++digit) {
            // A finger's own grip, and for all but the thumb the hand's grip, curl it.
            const bool gripped = hasTransform(motion.grips[static_cast<std::size_t>(side * 6 + 1 + digit)]) ||
                                 (digit > 0 && hasTransform(motion.grips[static_cast<std::size_t>(side * 6)]));
            for (int joint = 0; joint < 3; ++joint) {
                const auto slot = static_cast<std::size_t>(finger(side, digit, joint));
                parts[slot] = gripped || keyed(static_cast<B>(fingers + static_cast<unsigned>(digit * 3 + joint)));
            }
        }
    }
    return parts;
}

MmdRest mmdRest(const MmdMotion& motion) {
    MmdRest rest;
    rest.parent.fill(-1);
    const auto set = [&](J joint, FXMVECTOR position, J parent) {
        rest.position[at(joint)] = s3(position);
        rest.parent[at(joint)] = joint == J::root ? -1 : static_cast<int>(at(parent));
    };
    const auto upperBody = reference("upperBody"), neck = reference("neck");
    set(J::root, XMVectorZero(), J::root);
    set(J::center, reference("center"), J::root);
    set(J::groove, reference("center"), J::center);
    set(J::waist, upperBody, J::groove);
    set(J::lowerBody, reference("lowerBody"), J::waist);
    set(J::upperBody, upperBody, J::waist);
    // Older PMD models have no upper body 2 or 3. Standard PMX models place them up the spine.
    set(J::upperBody2, XMVectorLerp(upperBody, neck, .4f), J::upperBody);
    set(J::upperBody3, XMVectorLerp(upperBody, neck, .7f), J::upperBody2);
    set(J::neck, neck, J::upperBody3);
    set(J::head, reference("head"), J::neck);
    set(J::headTip, reference("headTip"), J::head);
    for (std::size_t side = 0; side < 2; ++side) {
        const auto pick = [side](J left) { return mmdSide(left, side); };
        set(pick(J::leftEye), reference("eye", side), J::head);
        set(pick(J::leftShoulder), reference("shoulder", side), J::upperBody3);
        set(pick(J::leftArm), reference("arm", side), pick(J::leftShoulder));
        set(pick(J::leftArmTwist), XMVectorLerp(reference("arm", side), reference("elbow", side), .5f), pick(J::leftArm));
        set(pick(J::leftElbow), reference("elbow", side), pick(J::leftArmTwist));
        set(pick(J::leftWristTwist), XMVectorLerp(reference("elbow", side), reference("wrist", side), .5f), pick(J::leftElbow));
        set(pick(J::leftWrist), reference("wrist", side), pick(J::leftWristTwist));
        set(pick(J::leftHip), reference("hip", side), J::lowerBody);
        set(pick(J::leftKnee), reference("knee", side), pick(J::leftHip));
        set(pick(J::leftAnkle), reference("ankle", side), pick(J::leftKnee));
        set(pick(J::leftToe), reference("toe", side), pick(J::leftAnkle));
        // PMD thumbs start at the base joint, which PMX models call thumb 0.
        const std::array<std::array<XMVECTOR, 4>, 5> digits{{
            {reference("thumb1", side), reference("thumb2", side), XMVectorLerp(reference("thumb2", side), reference("thumbTip", side), .5f),
             reference("thumbTip", side)},
            {reference("index1", side), reference("index2", side), reference("index3", side), reference("indexTip", side)},
            {reference("middle1", side), reference("middle2", side), reference("middle3", side), reference("middleTip", side)},
            {reference("ring1", side), reference("ring2", side), reference("ring3", side), reference("ringTip", side)},
            {reference("little1", side), reference("little2", side), reference("little3", side), reference("littleTip", side)}}};
        for (unsigned digit = 0; digit < 5; ++digit)
            for (unsigned joint = 0; joint < 4; ++joint)
                set(mmdFinger(side, digit, joint), digits[digit][joint], joint ? mmdFinger(side, digit, joint - 1) : pick(J::leftWrist));

        // Fit the arm and forearm to the source model when its twist controls reveal their axes.
        const bool left = side == 0;
        const auto direction = left ? 1.f : -1.f;
        const auto& tracks = motion.tracks;
        const auto armTwist = keyedTwistAxis(tracks[at(B::leftArmTwist) + side], left);
        const auto armDirection = [&] { return v3(rest.at(pick(J::leftElbow))) - v3(rest.at(pick(J::leftArm))); };
        if (armTwist && XMVectorGetY(*armTwist) < .24f && XMVectorGetX(*armTwist) * direction > .44f)
            rotateBranch(rest, pick(J::leftArm), turnTowards(armDirection(), *armTwist));
        const auto forearmTwist = keyedTwistAxis(tracks[at(B::leftWristTwist) + side], left);
        const auto forearmDirection = [&] { return v3(rest.at(pick(J::leftWrist))) - v3(rest.at(pick(J::leftElbow))); };
        if (forearmTwist && XMVectorGetX(XMVector3Dot(XMVector3Normalize(forearmDirection()), *forearmTwist)) > .87f)
            rotateBranch(rest, pick(J::leftElbow), turnTowards(forearmDirection(), *forearmTwist));
    }
    return rest;
}

void poseMmd(const MmdMotion& motion, const MmdRest& rest, float frame, MmdPose& pose, const MmdOptions& options) {
    const auto& tracks = motion.tracks;
    const auto key = [&](B bone) { return sampleMmdTrack(tracks[at(bone)], frame); };
    std::array<XMVECTOR, mmdJointCount> turn{}, place{};
    // Shoulder P lifts a shoulder; the cancel bone under it keeps the arm's own direction.
    const std::array shoulderP{q4(key(B::leftShoulderP).rotation), q4(key(B::rightShoulderP).rotation)};
    // Grips curl fingers: a hand's grip every finger but the thumb, a finger's own grip that finger.
    std::array<XMVECTOR, mmdGripCount> grips{};
    for (std::size_t g = 0; g < mmdGripCount; ++g) grips[g] = q4(sampleMmdTrack(motion.grips[g], frame).rotation);
    auto waist = XMQuaternionIdentity();

    // Forward kinematics: each joint's key in its parent's frame (MMD bones have no axes of their own at rest).
    for (std::size_t i = 0; i < mmdJointCount; ++i) {
        const auto joint = static_cast<J>(i);
        const auto driver = driverOf(joint);
        auto k = driver == B::count ? MmdKey{} : key(driver);
        auto local = q4(k.rotation);
        // An adjustment bone's turn comes first, then the bone's own; its move adds to the bone's.
        if (driver != B::count && !motion.adjust[at(driver)].empty()) {
            const auto added = sampleMmdTrack(motion.adjust[at(driver)], frame);
            local = XMQuaternionNormalize(XMQuaternionMultiply(q4(added.rotation), local));
            for (int axis = 0; axis < 3; ++axis) k.offset[axis] += added.offset[axis];
        }
        if (joint == J::waist) waist = local;
        for (std::size_t side = 0; side < 2; ++side) {
            if (joint == mmdSide(J::leftShoulder, side)) local = XMQuaternionMultiply(local, shoulderP[side]);
            if (joint == mmdSide(J::leftArm, side)) local = XMQuaternionMultiply(local, XMQuaternionInverse(shoulderP[side]));
            // The waist (腰) turns the body above the legs; the waist cancel above each leg keeps the leg's own way.
            if (joint == mmdSide(J::leftHip, side)) local = XMQuaternionMultiply(local, XMQuaternionInverse(waist));
            // Twist bones turn only about their limb (a model locks their axis), so only that part of a key counts.
            if (options.twistLock && joint == mmdSide(J::leftArmTwist, side))
                local = twistAbout(local, v3(rest.at(mmdSide(J::leftElbow, side))) - v3(rest.at(mmdSide(J::leftArm, side))));
            if (options.twistLock && joint == mmdSide(J::leftWristTwist, side))
                local = twistAbout(local, v3(rest.at(mmdSide(J::leftWrist, side))) - v3(rest.at(mmdSide(J::leftElbow, side))));
        }
        if (i >= at(J::leftFingers) && i < at(J::count)) {
            const std::size_t side = i >= at(J::rightFingers) ? 1 : 0;
            const auto offset = i - at(side ? J::rightFingers : J::leftFingers);
            const auto digit = offset / 4, segment = offset % 4;
            // The thumb's grip bends its two outer joints; the hand's grip leaves the thumb alone.
            if (segment < 3 && (digit > 0 || segment > 0)) {
                auto grip = grips[side * 6 + 1 + digit];
                if (digit > 0) grip = XMQuaternionMultiply(grips[side * 6], grip);
                local = XMQuaternionNormalize(XMQuaternionMultiply(grip, local));
            }
        }
        // On a standard model only the root, centre and groove move; every other bone only turns, and MMD ignores
        // a position key on it (some motions carry them, from a model with stretchy bones).
        const bool moves = joint == J::root || joint == J::center || joint == J::groove;
        const bool carries = options.centre != 1.f && (joint == J::center || joint == J::groove);
        const auto offset = moves ? (carries ? v3(k.offset) * options.centre : v3(k.offset)) : XMVectorZero();
        const auto parent = rest.parent[i];
        if (parent < 0) {
            turn[i] = local;
            place[i] = v3(rest.position[i]) + offset;
        } else {
            turn[i] = XMQuaternionNormalize(XMQuaternionMultiply(local, turn[parent]));
            place[i] = place[parent] + XMVector3Rotate(v3(rest.position[i]) - v3(rest.position[parent]) + offset, turn[parent]);
        }
    }

    // The leg IK controls live under the root, apart from the body: the feet stay where they are put while the
    // body above them moves. A leg follows its IK when the motion keys it, or when nothing keys the leg itself.
    const auto rootTurn = turn[at(J::root)], rootPlace = place[at(J::root)];
    for (std::size_t side = 0; side < 2; ++side) {
        const auto pick = [side](J left) { return at(mmdSide(left, side)); };
        const auto bone = [side](B left) { return static_cast<B>(static_cast<unsigned>(left) + side); };
        const bool legKeyed = !tracks[at(bone(B::leftHip))].empty() || !tracks[at(bone(B::leftKnee))].empty() ||
            !tracks[at(bone(B::leftAnkle))].empty();
        const bool ikKeyed = !tracks[at(bone(B::leftIk))].empty() || !tracks[at(bone(B::leftIkParent))].empty();
        if (!options.legIk || !ikOn(motion, side, frame) || (!ikKeyed && legKeyed)) continue;

        const auto hipRest = v3(rest.position[pick(J::leftHip)]), kneeRest = v3(rest.position[pick(J::leftKnee)]);
        const auto ankleRest = v3(rest.position[pick(J::leftAnkle)]), toeRest = v3(rest.position[pick(J::leftToe)]);
        const auto ikParentRest = XMVectorSetY(ankleRest, 0.f);
        const auto parentKey = key(bone(B::leftIkParent));
        const auto parentTurn = XMQuaternionNormalize(XMQuaternionMultiply(q4(parentKey.rotation), rootTurn));
        const auto parentPlace = rootPlace + XMVector3Rotate(ikParentRest + v3(parentKey.offset), rootTurn);
        const auto ikKey = key(bone(B::leftIk));
        const auto ikTurn = XMQuaternionNormalize(XMQuaternionMultiply(q4(ikKey.rotation), parentTurn));
        const auto goal = parentPlace + XMVector3Rotate(ankleRest - ikParentRest + v3(ikKey.offset), parentTurn);
        const auto toeKey = key(bone(B::leftToeIk));
        const auto toeGoal = goal + XMVector3Rotate(toeRest - ankleRest + v3(toeKey.offset), ikTurn);

        // Hip and knee, as MMD's solver leaves them: the knee only hinges about its own X axis, forward, by as much as
        // the goal's distance needs; then the hip turns the leg onto the goal by the shortest arc from where forward
        // kinematics put it, so nothing twists the knee aside. A goal already in reach leaves the leg as it was.
        const auto hip = place[pick(J::leftHip)];
        const auto thighRest = kneeRest - hipRest, shinRest = ankleRest - kneeRest;
        XMFLOAT3 a, b;
        XMStoreFloat3(&a, thighRest);
        XMStoreFloat3(&b, shinRest);
        // |thigh + hinge(bend) shin|^2 = |thigh|^2 + |shin|^2 + 2 (ax bx + P cos bend + Q sin bend), the hinge turning
        // the shin back about X by `bend`.
        const float along = a.y * b.y + a.z * b.z, aside = a.y * b.z - a.z * b.y;
        const float spread = std::sqrt(along * along + aside * aside), offset = std::atan2(aside, along);
        const float goalDistance = lengthOf(goal - hip);
        const float lengthSum = XMVectorGetX(XMVector3LengthSq(thighRest)) + XMVectorGetX(XMVector3LengthSq(shinRest));
        const float reachCosine = spread > 1e-6f ? ((goalDistance * goalDistance - lengthSum) * .5f - a.x * b.x) / spread : 1.f;
        const float bend = std::clamp(offset + std::acos(std::clamp(reachCosine, -1.f, 1.f)), 0.f, XM_PI * .97f);
        const auto hinge = XMQuaternionRotationAxis(XMVectorSet(1, 0, 0, 0), -bend);
        const auto start = turn[pick(J::leftHip)];
        const auto leg = XMVector3Rotate(thighRest + XMVector3Rotate(shinRest, hinge), start);
        const auto swing = XMVectorGetX(XMVector3LengthSq(goal - hip)) > 1e-10f ? shortestArc(leg, goal - hip) : XMQuaternionIdentity();
        const auto thighTurn = XMQuaternionNormalize(XMQuaternionMultiply(start, swing));
        const auto shinTurn = XMQuaternionNormalize(XMQuaternionMultiply(hinge, thighTurn));
        const auto knee = hip + XMVector3Rotate(thighRest, thighTurn);
        const auto ankle = knee + XMVector3Rotate(shinRest, shinTurn);
        turn[pick(J::leftHip)] = thighTurn;
        turn[pick(J::leftKnee)] = shinTurn;
        place[pick(J::leftKnee)] = knee;
        place[pick(J::leftAnkle)] = ankle;

        // The ankle: its own key on the shin, then turned so the toe meets the toe IK.
        auto footTurn = XMQuaternionNormalize(XMQuaternionMultiply(q4(key(bone(B::leftAnkle)).rotation), shinTurn));
        if (ikOn(motion, side + 2, frame)) {
            const auto toes = XMVector3Rotate(toeRest - ankleRest, footTurn);
            const auto wanted = toeGoal - ankle;
            if (XMVectorGetX(XMVector3LengthSq(wanted)) > 1e-8f && XMVectorGetX(XMVector3LengthSq(toes)) > 1e-8f)
                footTurn = XMQuaternionNormalize(XMQuaternionMultiply(footTurn, shortestArc(toes, wanted)));
        }
        turn[pick(J::leftAnkle)] = footTurn;
        turn[pick(J::leftToe)] = XMQuaternionNormalize(XMQuaternionMultiply(q4(key(bone(B::leftToe)).rotation), footTurn));
        place[pick(J::leftToe)] = ankle + XMVector3Rotate(toeRest - ankleRest, footTurn);
    }

    for (std::size_t i = 0; i < mmdJointCount; ++i) {
        pose.turn[i] = s4(turn[i]);
        pose.place[i] = s3(place[i]);
    }
}

std::vector<FaceCue> mmdFaces(const MmdMotion& motion) {
    using E = MmdExpression;
    const auto& tracks = motion.expressions;
    const auto weight = [&](E e, float frame) { return sampleWeight(tracks[static_cast<std::size_t>(e)], frame); };
    struct Channel {
        const char* face;
        const char* part;  // the part of the face its morphs move; empty for the whole face
        std::vector<std::pair<E, float>> morphs;  // a morph, and how much of the face it makes
    };
    // Each face from the morphs that make it. An MMD morph moves one part of the face - the brows, the eyes or the mouth
    // - and the game's expressions move the whole face, brows, lids, cheeks and lips together. So a morph takes its own
    // part of the game's expression and leaves the rest of the face be: a smirk (にやり, a mouth morph) the smug face's
    // mouth, the brows of a smile (にこり) the happy face's brows. Whole, a mouth morph held through a dance would put the
    // game's strongest smug face, cheeks pushed up and brows drawn in, on the dancer from start to end.
    // Eyes closed is a blink alone: an eye smile (笑い) is the happy face's eyes, not closed eyes.
    const Channel channels[]{
        {"mouth open", "", {{E::mouthA, 1.f}, {E::mouthO, .9f}, {E::mouthE, .65f}, {E::mouthU, .55f}, {E::mouthI, .45f}}},
        {"eyes closed", "", {{E::blink, 1.f}}},
        {"happy", "eyes", {{E::eyeSmile, 1.f}}},
        {"happy", "mouth", {{E::smile, 1.f}}},
        {"happy", "brows", {{E::browSmile, 1.f}}},
        {"anger", "brows", {{E::browAngry, 1.f}}},
        {"smug", "mouth", {{E::smirk, 1.f}}},
    };
    // A morph moves in straight lines between its keys, so each face's curve is a line through points. A block that
    // fades in to a point and straight out to the next, with no hold, is a triangle, and triangles on every point add up
    // to the line through them exactly. So each point (after dropping those the line hardly bends at) is one block, and
    // points in a row at one strength are one block held between them.
    struct Curve {
        const char* face;
        const char* part;
        std::uint32_t first;
        std::vector<float> values;  // a frame each from `first`
    };
    std::vector<Curve> curves;
    const auto end = mmdLastFrame(motion);
    for (const auto& channel : channels) {
        std::uint32_t first = UINT32_MAX;
        for (const auto& [morph, share] : channel.morphs) {
            const auto& track = tracks[static_cast<std::size_t>(morph)];
            if (!track.empty()) first = (std::min)(first, track.front().first);
        }
        if (first == UINT32_MAX || first > end) continue;
        Curve curve{channel.face, channel.part, first, {}};
        curve.values.reserve(end - first + 1);
        bool any = false;
        for (auto frame = first; frame <= end; ++frame) {
            float value = 0.f;
            for (const auto& [morph, share] : channel.morphs) value = (std::max)(value, weight(morph, float(frame)) * share);
            value = std::clamp(value, 0.f, 1.f);
            any = any || value > .02f;
            curve.values.push_back(value);
        }
        if (any) curves.push_back(std::move(curve));
    }
    // The points a curve bends at, within `tolerance` (Ramer-Douglas-Peucker), as indices into its values.
    const auto bends = [](const std::vector<float>& values, float tolerance) {
        std::vector<bool> keep(values.size(), false);
        keep.front() = keep.back() = true;
        std::vector<std::pair<std::size_t, std::size_t>> spans{{0, values.size() - 1}};
        while (!spans.empty()) {
            const auto [a, b] = spans.back();
            spans.pop_back();
            float widest = 0.f;
            std::size_t at = a;
            for (std::size_t i = a + 1; i < b; ++i) {
                const float line = values[a] + (values[b] - values[a]) * float(i - a) / float(b - a);
                if (const float off = std::abs(values[i] - line); off > widest) widest = off, at = i;
            }
            if (widest > tolerance) {
                keep[at] = true;
                spans.push_back({a, at});
                spans.push_back({at, b});
            }
        }
        std::vector<std::size_t> points;
        for (std::size_t i = 0; i < keep.size(); ++i)
            if (keep[i]) points.push_back(i);
        return points;
    };
    // A long song's lip sync can bend more often than a pack holds blocks: then smaller bends are let go until it fits.
    constexpr std::size_t budget = 1500;
    std::vector<FaceCue> cues;
    for (float tolerance = .02f; tolerance < 2.f; tolerance *= 1.5f) {
        cues.clear();
        for (const auto& curve : curves) {
            const auto points = bends(curve.values, tolerance);
            const auto seconds = [&](std::size_t k) { return float(curve.first + points[k]) / 30.f; };
            for (std::size_t k = 0, next = 0; k < points.size(); k = next) {
                const float level = curve.values[points[k]];
                // The points that follow at the same strength: the fades of a held stretch add up to it as the
                // crossing fades of its points would, so a morph held through a dance is one block, not two.
                std::size_t last = k;
                while (last + 1 < points.size() && std::abs(curve.values[points[last + 1]] - level) < .01f) ++last;
                next = last + 1;
                if (level < .02f) continue;
                // The first point holds from the motion's start, the last to its end, as MMD holds a morph.
                const float from = k ? seconds(k - 1) : 0.f;
                const float to = next < points.size() ? seconds(next) : float(end) / 30.f + 1.f / 30.f;
                FaceCue cue;
                cue.face = curve.face;
                cue.part = curve.part;
                cue.start = from;
                cue.length = (std::max)(1.f / 30.f, to - from);
                cue.strength = level;
                cue.fadeIn = k ? seconds(k) - from : 0.f;
                cue.fadeOut = next < points.size() ? to - seconds(last) : 0.f;
                cues.push_back(cue);
            }
        }
        if (cues.size() <= budget) break;
    }
    std::stable_sort(cues.begin(), cues.end(), [](const FaceCue& a, const FaceCue& b) { return a.start < b.start; });
    return cues;
}

namespace {

// Japanese text garbled through a Western code page, read back; or empty when the text is not that.
std::wstring ungarbled(const std::wstring& text) {
    if (std::none_of(text.begin(), text.end(), [](wchar_t c) { return c >= 0x80; })) return {};
    // The code pages unzipping tools fall back on: the DOS ones (American, then Western European) and Windows' own.
    for (const UINT page : {437u, 850u, 1252u}) {
        BOOL lost = FALSE;
        const int size = WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, &lost);
        if (size <= 0 || lost) continue;
        std::string bytes(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, text.data(), static_cast<int>(text.size()), bytes.data(), size, nullptr, &lost);
        const int length = MultiByteToWideChar(932, MB_ERR_INVALID_CHARS, bytes.data(), size, nullptr, 0);
        if (lost || length <= 0) continue;
        std::wstring read(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(932, MB_ERR_INVALID_CHARS, bytes.data(), size, read.data(), length);
        // Japanese, and not a Western name that happens to read as some ("Château" holds a katakana that way): kana
        // in it, at least two Japanese characters, and they make up a good part of the name.
        int japanese = 0, other = 0;
        bool kana = false, odd = false;
        for (const auto c : read) {
            if (c >= 0x3040 && c <= 0x30ff) kana = true;
            if ((c >= 0x3000 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xff00 && c <= 0xffef)) ++japanese;
            else if ((c >= 0x80 && c < 0xa0) || (c >= 0xe000 && c <= 0xf8ff)) odd = true;
            else if (c != L' ') ++other;
        }
        if (kana && !odd && japanese >= 2 && japanese * 3 >= other) return read;
    }
    return {};
}

}

std::string mmdName(const std::filesystem::path& path, bool whole) {
    const auto stem = path.stem().wstring();
    const auto fixed = ungarbled(stem);
    if (fixed.empty()) return whole ? path.filename().u8string() : path.stem().u8string();
    return std::filesystem::path(fixed + (whole ? path.extension().wstring() : std::wstring{})).u8string();
}

}
