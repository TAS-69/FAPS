// Real Rigify exports from Blender (tests/samples/rigify, made by make_rigify.py there): each known pose must land on
// the right limb. rigify_tests.exe <file or folder>...
//   1.25 s: LEFT hand above the head, right hand below the chest
//   2.5 s:  RIGHT foot forward and up, left foot on the floor
//   3.75 s: head lower and forward of where it stood
#include "../core/motion.h"
#include <filesystem>
#include <vector>
#include <cmath>
#include <cstdio>
using namespace faps;

namespace {
int failures = 0;
void check(bool ok, const char* file, const char* what) {
    std::printf("  %s %s\n", ok ? "ok    " : "FAILED", what);
    if (!ok) ++failures;
    (void)file;
}
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
}

int wmain(int argc, wchar_t** argv) {
    std::vector<std::filesystem::path> files;
    for (int i = 1; i < argc; ++i) {
        std::error_code error;
        if (std::filesystem::is_directory(argv[i], error)) {
            for (const auto& entry : std::filesystem::directory_iterator(argv[i], error))
                if (entry.path().extension() == L".glb" || entry.path().extension() == L".gltf" || entry.path().extension() == L".fbx")
                    files.push_back(entry.path());
        } else {
            files.push_back(argv[i]);
        }
    }
    if (files.empty()) {
        std::printf("No Rigify files given.\n");
        return 1;
    }
    for (const auto& path : files) {
        const auto file = importMotion(path);
        std::printf("%ls: %zu motion(s)%s%s\n", path.filename().c_str(), file.motions.size(), file.error.empty() ? "" : ", error: ", file.error.c_str());
        if (file.motions.empty()) { ++failures; continue; }
        const auto& m = *file.motions[0];
        std::printf("  %s: %.2f s, %u frames at %.0f fps, %d joints, leg %.2f%s\n", m.name.c_str(), m.duration(), m.frames, m.fps, m.columns, m.leg,
                    m.travels ? ", travels" : "");
        MotionSample rest, up, kick, bend;
        sampleMotion(m, 0.f, rest);
        sampleMotion(m, 29.f / 24.f, up);
        sampleMotion(m, 59.f / 24.f, kick);
        sampleMotion(m, 89.f / 24.f, bend);
        for (const int s : {sPelvis, sHead, sLHand, sRHand, sLFoot, sRFoot})
            if (!rest.has[s]) std::printf("  missing %s\n", slotName(s));
        const auto& p = [](const MotionSample& x, int s) { return x.place[static_cast<std::size_t>(s)]; };
        // Body axes from the rest pose itself: up, the character's left, and forward (toes ahead of ankles).
        const Vec3 upAxis{0, 1, 0};
        Vec3 left = sub(p(rest, sLHand), p(rest, sRHand));
        const float ll = std::sqrt(dot(left, left));
        for (auto& c : left) c /= ll;
        Vec3 fwd = sub(p(rest, sLToe), p(rest, sLFoot));
        fwd[1] = 0;
        const float fl = std::sqrt(dot(fwd, fwd));
        for (auto& c : fwd) c /= fl;
        std::printf("  rest: left hand %.2f, right hand %.2f, head %.2f high (legs)\n", p(rest, sLHand)[1], p(rest, sRHand)[1], p(rest, sHead)[1]);
        std::printf("  1.25 s: left hand %.2f, right hand %.2f, head %.2f high\n", p(up, sLHand)[1], p(up, sRHand)[1], p(up, sHead)[1]);
        check(p(up, sLHand)[1] > p(up, sHead)[1] && p(up, sRHand)[1] < p(rest, sRHand)[1] - .2f, "", "1.25 s: the LEFT arm is the one raised, the right one is down");
        check(dot(sub(p(up, sLHand), p(up, sPelvis)), left) > 0, "", "1.25 s: the raised hand is on the character's left");
        const float kickAhead = dot(sub(p(kick, sRFoot), p(kick, sLFoot)), fwd);
        std::printf("  2.5 s: right foot %.2f ahead of the left and %.2f high (left %.2f)\n", kickAhead, p(kick, sRFoot)[1], p(kick, sLFoot)[1]);
        check(kickAhead > .5f && p(kick, sRFoot)[1] > p(kick, sLFoot)[1] + .3f, "", "2.5 s: the RIGHT foot is kicked forward and up");
        const float headDrop = p(rest, sHead)[1] - p(bend, sHead)[1], headAhead = dot(sub(p(bend, sHead), p(rest, sHead)), fwd);
        std::printf("  3.75 s: head %.2f lower and %.2f forward\n", headDrop, headAhead);
        check(headDrop > .2f && headAhead > .2f, "", "3.75 s: the trunk bends forward");
        (void)upAxis;
    }
    std::printf("%s\n", failures ? "Rigify checks FAILED" : "Rigify checks passed");
    return failures ? 1 : 0;
}
