// Stress for the MMD reader and importer: a long full-body dance, corrupted and truncated files, hostile values, and
// VPD layouts as different tools write them. Every file must import or be refused with a reason; nothing may crash,
// hang or hand back a non-finite pose.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../core/mmd.h"
#include "../core/motion.h"
#include "vmd_writer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

using namespace faps;
using namespace vmdtest;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}
double since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}
bool finite(const Motion& m) {
    for (const auto& q : m.turns)
        for (const float v : q) if (!std::isfinite(v)) return false;
    for (const auto& p : m.places)
        for (const float v : p) if (!std::isfinite(v)) return false;
    return true;
}
bool finitePose(const MmdMotion& motion, float frame) {
    MmdPose pose;
    poseMmd(motion, mmdRest(motion), frame, pose);
    for (const auto& p : pose.place)
        for (const float v : p) if (!std::isfinite(v)) return false;
    return true;
}

const wchar_t* bodyBones[] = {L"センター", L"グルーブ", L"下半身", L"上半身", L"上半身2", L"首", L"頭", L"左肩", L"左腕", L"左ひじ", L"左手首",
                              L"右肩", L"右腕", L"右ひじ", L"右手首", L"左足", L"左ひざ", L"左足首", L"右足", L"右ひざ", L"右足首", L"左足ＩＫ",
                              L"右足ＩＫ", L"左つま先ＩＫ", L"右つま先ＩＫ", L"左腕捩", L"右腕捩", L"左手捩", L"右手捩", L"両目", L"腰"};
const wchar_t* fingerBones[] = {L"親指０", L"親指１", L"親指２", L"人差指１", L"人差指２", L"人差指３", L"中指１", L"中指２", L"中指３",
                                L"薬指１", L"薬指２", L"薬指３", L"小指１", L"小指２", L"小指３"};
const wchar_t* morphNames[] = {L"あ", L"い", L"う", L"え", L"お", L"まばたき", L"笑い", L"にこり", L"怒り"};

// A dance: every bone keyed every `step` frames for `seconds`, turning and swaying on sines.
Vmd dance(float seconds, unsigned step) {
    Vmd v;
    const auto last = static_cast<std::uint32_t>(seconds * 30.f);
    std::vector<std::wstring> names(std::begin(bodyBones), std::end(bodyBones));
    for (const auto* side : {L"左", L"右"})
        for (const auto* f : fingerBones) names.push_back(std::wstring(side) + f);
    for (std::uint32_t frame = 0; frame <= last; frame += step) {
        const float t = frame / 30.f;
        for (std::size_t b = 0; b < names.size(); ++b) {
            const float phase = t * (1.f + .13f * b) + b;
            Vmd::Bone bone{names[b], frame, {0, 0, 0}, axisTurn(std::sin(phase), 1.f, std::cos(phase), 25.f * std::sin(phase * .7f))};
            if (names[b] == L"センター") bone.offset = {3.f * std::sin(t * .5f), 1.f * std::sin(t * 2.f), 3.f * std::cos(t * .5f)};
            if (names[b].find(L"ＩＫ") != std::wstring::npos) {
                bone.offset = {.8f * std::sin(t * 2.f + b), std::max(0.f, 1.f * std::sin(t * 3.f + b)), .8f * std::cos(t * 2.f + b)};
                bone.turn = axisTurn(0, 1, 0, 10.f * std::sin(t));
            }
            v.bones.push_back(bone);
        }
        if (frame % (step * 2) == 0)
            for (std::size_t m = 0; m < std::size(morphNames); ++m) v.morphs.push_back({morphNames[m], frame, .5f + .5f * std::sin(t * (2.f + m))});
        if (frame % 15 == 0)
            v.shots.push_back({frame, -40.f + 10.f * std::sin(t * .3f), {0, 10, 0}, {.1f * std::sin(t), t * .2f, 0}, 30});
    }
    v.switches.push_back({0, L"左足ＩＫ", true});
    return v;
}

std::filesystem::path folder() {
    static const auto f = [] {
        auto p = std::filesystem::temp_directory_path() / L"faps-mmd-stress";
        std::error_code ignored;
        std::filesystem::remove_all(p, ignored);
        std::filesystem::create_directories(p, ignored);
        return p;
    }();
    return f;
}

// Imports a file of these bytes: true when it came back with a body or a reason; `body` says which.
bool importBytes(const std::vector<unsigned char>& bytes, const wchar_t* name, bool* body = nullptr, std::string* reason = nullptr) {
    const auto path = folder() / name;
    write(path, bytes);
    const auto file = importMotion(path);
    if (body) *body = !file.motions.empty();
    if (reason) *reason = file.error;
    for (const auto& m : file.motions)
        if (!finite(*m)) return false;
    return !file.motions.empty() || !file.error.empty() || file.camera || !file.faces.empty();
}
}

int main() {
    std::printf("A five-minute full-body dance, every bone keyed every other frame\n");
    {
        const auto v = dance(300.f, 2);
        const auto bytes = v.bytes();
        std::printf("  %zu bone keys, %zu morph keys, %zu camera keys, %.1f MB\n", v.bones.size(), v.morphs.size(), v.shots.size(), bytes.size() / 1048576.);
        auto start = std::chrono::steady_clock::now();
        const auto motion = readMmd(bytes, false);
        const double read = since(start);
        std::printf("  read in %.2f s, last frame %u\n", read, mmdLastFrame(motion));
        check(mmdLastFrame(motion) == 9000 && mmdHasBody(motion), "every key is read");
        check(read < 5., "a big dance reads in seconds");
        bool fine = true;
        for (float frame = 0; frame <= 9000; frame += 97.3f) fine = fine && finitePose(motion, frame);
        check(fine, "the dance poses finitely all the way through");
        start = std::chrono::steady_clock::now();
        const auto path = folder() / L"dance.vmd";
        write(path, bytes);
        const auto file = importMotion(path);
        const double imported = since(start);
        std::printf("  imported in %.2f s: %zu motion(s), %zu face blocks, camera %s, error '%s'\n", imported, file.motions.size(), file.faces.size(),
                    file.camera ? "yes" : "no", file.error.c_str());
        check(file.motions.size() == 1 && file.error.empty(), "the dance imports as one character");
        check(imported < 60., "and within a minute");
        if (!file.motions.empty()) {
            const auto& m = *file.motions[0];
            std::printf("  %.1f s at %.0f fps, %u frames, %d columns, %.1f MB baked\n", m.duration(), m.fps, m.frames, m.columns,
                        (m.turns.size() * sizeof(Quat) + m.places.size() * sizeof(Vec3)) / 1048576.);
            check(std::abs(m.duration() - 300.f) < .1f, "it lasts the five minutes");
            check(finite(m), "every baked frame is finite");
            check(m.has[sPelvis] && m.has[sHead] && m.has[sLFoot] && m.has[sRHand] && m.has[finger(1, 4, 2)], "trunk, limbs and fingers all map");
        }
        check(file.camera && !file.faces.empty() && file.faces.size() <= 1500, "its camera and faces come along, within what a pack holds");
    }

    std::printf("Corrupted and truncated motions\n");
    {
        Vmd base = dance(4.f, 3);
        base.switches.push_back({30, L"右足ＩＫ", false});
        const auto good = base.bytes();
        std::printf("  base file %zu bytes\n", good.size());
        int refused = 0, read = 0, unfinite = 0;
        const auto attempt = [&](const std::vector<unsigned char>& bytes) {
            try {
                const auto motion = readMmd(bytes, false);
                ++read;
                const auto last = static_cast<float>(std::min<std::uint32_t>(mmdLastFrame(motion), 100000));
                if (!finitePose(motion, 0) || !finitePose(motion, last * .5f) || !finitePose(motion, last)) ++unfinite;
            } catch (const std::exception&) {
                ++refused;
            }
        };
        auto start = std::chrono::steady_clock::now();
        for (std::size_t cut = 0; cut < good.size(); cut += 3) attempt(std::vector<unsigned char>(good.begin(), good.begin() + cut));
        std::printf("  every truncation: %d read, %d refused, %d with a non-finite pose (%.2f s)\n", read, refused, unfinite, since(start));
        check(unfinite == 0, "no truncation poses non-finitely");
        std::mt19937 random(1234);
        read = refused = unfinite = 0;
        start = std::chrono::steady_clock::now();
        for (int round = 0; round < 3000; ++round) {
            auto bytes = good;
            const int changes = 1 + static_cast<int>(random() % 8);
            for (int c = 0; c < changes; ++c) {
                const auto at = random() % bytes.size();
                switch (random() % 4) {
                case 0: bytes[at] = static_cast<unsigned char>(random()); break;
                case 1: bytes[at] ^= static_cast<unsigned char>(1u << (random() % 8)); break;
                case 2: if (at + 4 <= bytes.size()) { const std::uint32_t big = 0x7fffffffu - (random() % 16); std::memcpy(&bytes[at], &big, 4); } break;
                default: if (at + 4 <= bytes.size()) { const float odd[] = {NAN, INFINITY, -INFINITY, 1e30f, -1e30f, 0.f}; std::memcpy(&bytes[at], &odd[random() % 6], 4); } break;
                }
            }
            attempt(bytes);
        }
        std::printf("  3000 corruptions: %d read, %d refused, %d with a non-finite pose (%.2f s)\n", read, refused, unfinite, since(start));
        check(unfinite == 0, "no corruption poses non-finitely");
        // A count far beyond the file: refused quickly, not allocated.
        auto huge = good;
        const std::uint32_t count = 0xfffffff0u;
        std::memcpy(&huge[50], &count, 4);
        start = std::chrono::steady_clock::now();
        bool threw = false;
        try { readMmd(huge, false); } catch (const std::exception&) { threw = true; }
        check(threw && since(start) < 1., "a key count beyond the file is refused at once");
    }

    std::printf("Hostile values through the importer\n");
    {
        const auto zero = V3{0, 0, 0};
        const auto still = axisTurn(0, 1, 0, 0);
        struct Case { const wchar_t* file; Vmd vmd; const char* what; };
        std::vector<Case> cases;
        {
            Vmd v = dance(2.f, 5);
            for (auto& b : v.bones) if (b.name == L"左腕") b.turn = {NAN, 0, 0, 1};
            cases.push_back({L"nan.vmd", v, "a NaN turn"});
        }
        {
            Vmd v = dance(2.f, 5);
            for (auto& b : v.bones) if (b.name == L"センター") b.offset = {INFINITY, 0, 0};
            cases.push_back({L"inf.vmd", v, "an infinite centre"});
        }
        {
            Vmd v = dance(2.f, 5);
            for (auto& b : v.bones) if (b.name == L"上半身") b.turn = {0, 0, 0, 0};
            cases.push_back({L"zeroturn.vmd", v, "a zero quaternion"});
        }
        {
            Vmd v = dance(2.f, 5);
            for (auto& b : v.bones) for (auto& q : b.turn) q *= 1000.f;
            cases.push_back({L"unnormal.vmd", v, "unnormalised quaternions"});
        }
        {
            Vmd v = dance(2.f, 5);
            std::reverse(v.bones.begin(), v.bones.end());
            for (std::size_t i = 0; i + 1 < v.bones.size(); i += 7) v.bones.push_back(v.bones[i]);
            cases.push_back({L"order.vmd", v, "keys out of order and doubled"});
        }
        {
            Vmd v = dance(2.f, 5);
            v.bones.push_back({L"左腕", 10'000'000u, zero, still});
            cases.push_back({L"stray.vmd", v, "one stray key days later"});
        }
        {
            Vmd v = dance(2.f, 5);
            v.bones.push_back({L"左腕", 0xffffffffu, zero, still});
            cases.push_back({L"lastframe.vmd", v, "a key at the last possible frame"});
        }
        {
            Vmd v;
            v.bones.push_back({L"センター", 0, {1e30f, -1e30f, 1e30f}, still});
            v.bones.push_back({L"左足ＩＫ", 0, {1e20f, 0, 0}, still});
            cases.push_back({L"far.vmd", v, "a body flung to 1e30"});
        }
        {
            Vmd v;
            v.bones.push_back({L"UnknownBone", 0, zero, still});
            v.bones.push_back({L"左腕ダミー", 0, zero, still});
            cases.push_back({L"unknown.vmd", v, "only bones F.A.P.S does not know"});
        }
        {
            Vmd v;
            cases.push_back({L"empty.vmd", v, "no keys at all"});
        }
        for (const auto& c : cases) {
            bool body = false;
            std::string reason;
            const auto start = std::chrono::steady_clock::now();
            const bool ok = importBytes(c.vmd.bytes(), c.file, &body, &reason);
            const double took = since(start);
            std::printf("  %-34s -> %s%s%s (%.2f s)\n", c.what, body ? "imports" : "refused", reason.empty() ? "" : ": ", reason.c_str(), took);
            char line[160];
            std::snprintf(line, sizeof line, "%s: finite or refused with a reason, in time", c.what);
            check(ok && took < 30., line);
        }
    }

    std::printf("Poses as different tools write them\n");
    {
        const std::string arm = sjis(L"左腕"), elbow = sjis(L"右ひじ");
        const auto bone = [](int i, const std::string& name, const char* place, const char* turn, const char* nl) {
            return "Bone" + std::to_string(i) + "{" + name + nl + "  " + place + ";" + nl + "  " + turn + ";" + nl + "}" + nl;
        };
        const auto pose = [&](const char* nl, const char* header, const char* count) {
            return std::string(header) + nl + nl + "model.pmx;" + nl + count + ";" + nl + nl + bone(0, arm, "0.0,0.0,0.0", "0,0,0.258819,0.965926", nl) +
                   nl + bone(1, elbow, "0,0,0", "0.000000,0.500000,0.000000,0.866025", nl);
        };
        struct Case { std::string text; const char* what; bool body; };
        std::vector<Case> cases{
            {pose("\r\n", "Vocaloid Pose Data file", "2"), "MMD's own layout", true},
            {pose("\n", "Vocaloid Pose Data file", "2"), "Unix line ends", true},
            {"\xEF\xBB\xBF" + pose("\r\n", "Vocaloid Pose Data file", "2"), "a UTF-8 byte order mark", true},
            {pose("\r\n", "Vocaloid Pose Data file", "5"), "a bone count larger than the bones", true},
            {pose("\r\n", "Vocaloid Pose Data file", "1"), "a bone count smaller than the bones", true},
            {pose("\r\n", "Vocaloid Pose Data file", "2") + "Morph0{" + sjis(L"あ") + "\r\n  0.500000;\r\n}\r\n", "morphs after the bones", true},
            {"// exported by a tool\r\n" + pose("\r\n", "Vocaloid Pose Data file", "2"), "a comment before the header", false},
            {"Vocaloid Pose Data file\r\n\r\nmodel.pmx;\r\n1;\r\n\r\nBone0{" + arm + "\r\n  0,0,0;\r\n  0,0,0,1;\r\n}\r\n", "every bone at rest", false},
            {pose("\r\n", "Vocaloid Pose Data file", "2").substr(0, 120), "cut off midway", false},
            {"Vocaloid Pose Data file\r\n\r\nmodel.pmx;\r\n1;\r\n\r\nBone0{" + arm + "\r\n  1e-3,-0.0,2E2;\r\n  0,0,0,1;\r\n}\r\n", "exponents and negative zero", true},
            {"Vocaloid Pose Data file\r\n\r\nmodel.pmx;\r\n1;\r\n\r\nBone0{" + arm + "\r\n  nan,inf,0;\r\n  nan,0,0,1;\r\n}\r\n", "nan and inf words", false},
            {"Vocaloid Pose Data file\r\n\r\nmodel.pmx;\r\n1;\r\n\r\nBone0{" + arm + "\r\n  0,0;\r\n  0,0,0,1;\r\n}\r\n", "a place with two numbers", false},
            {std::string("not a pose at all"), "not a pose at all", false},
            {std::string(), "an empty file", false},
        };
        std::string many = "Vocaloid Pose Data file\r\n\r\nmodel.pmx;\r\n20000;\r\n\r\n";
        for (int i = 0; i < 20000; ++i) many += bone(i, i % 2 ? arm : sjis((L"ボーン" + std::to_wstring(i)).c_str()), "0,0,0", "0,0,0.258819,0.965926", "\r\n");
        cases.push_back({many, "twenty thousand bones", true});
        int n = 0;
        for (const auto& c : cases) {
            const auto start = std::chrono::steady_clock::now();
            bool body = false;
            std::string reason;
            const std::wstring name = L"pose" + std::to_wstring(n++) + L".vpd";
            const bool ok = importBytes(std::vector<unsigned char>(c.text.begin(), c.text.end()), name.c_str(), &body, &reason);
            std::printf("  %-36s -> %s%s%s (%.2f s)\n", c.what, body ? "imports" : "refused", reason.empty() ? "" : ": ", reason.c_str(), since(start));
            char line[160];
            std::snprintf(line, sizeof line, "%s: %s", c.what, c.body ? "imports" : "finite or refused with a reason");
            check(ok && (!c.body || body), line);
        }
    }

    std::printf("%s\n", failures ? "MMD stress FAILED" : "MMD stress passed");
    return failures ? 1 : 0;
}
