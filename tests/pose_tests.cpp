// The game's two pose steps on memory laid out as the game's: a character's skeleton, the reference that holds it and
// its joints, a model and its upload. F.A.P.S writes a character's pose into the joints the game keeps for them; it must
// never write past them - when the game lets a skeleton go and builds another in its place with fewer joints, or lets
// a reference go and uses its memory for another's - since what lies after them is the game's own (floats written where
// the game's allocator keeps its links crash it, seconds later).
// pose_tests.exe <game folder>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../core/archive.h"
#include "../core/fit.h"
#include "../core/rig.h"
#include "../game/addresses.h"
#include "../game/pose.h"
#include "../game/routes.h"
#include "../game/world.h"

#include <DirectXMath.h>
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

using namespace faps;
using namespace DirectX;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

// Memory as the game's: zeroed blocks that stay put.
std::vector<std::unique_ptr<std::uint8_t[]>> blocks;
std::uintptr_t block(std::size_t bytes, std::uint8_t fill = 0) {
    blocks.push_back(std::make_unique<std::uint8_t[]>(bytes));
    std::memset(blocks.back().get(), fill, bytes);
    return reinterpret_cast<std::uintptr_t>(blocks.back().get());
}
template<class T> void put(std::uintptr_t at, T value) { std::memcpy(reinterpret_cast<void*>(at), &value, sizeof value); }

constexpr std::uintptr_t actor = 0x5000, owner = 0x6000;
std::uintptr_t model = 0;
std::uint32_t standing = 0;  // the game's key for whoever is at that address (0: it cannot be read)
}

// The game, as far as the pose steps ask it.
// The watch on F.A.P.S's hooks (game/outsiders.cpp) has its own tests.
namespace faps::outsiders {
void watchHook(const char*, const void*, const void*) {}
}

namespace ml::Log {
void Write(const char*, const char* format, ...) {
    if (!std::getenv("FAPS_TEST_LOG")) return;
    va_list values;
    va_start(values, format);
    std::vprintf(format, values);
    va_end(values);
    std::printf("\n");
}
}
extern "C" {
void* FapsFrameNext0 = nullptr;
void* FapsFrameNext1 = nullptr;
void FapsFrameEntry0() {}
void FapsFrameEntry1() {}
}
namespace faps {
const Addresses* addresses() { return nullptr; }
std::string addressStatus() { return {}; }
bool installRoutes(Route*, std::size_t, std::string& detail, bool& again) { detail = "tests"; again = false; return false; }
std::uintptr_t actorOfModel(std::uintptr_t m) { return m == model ? owner : 0; }
std::uintptr_t drawnAs(std::uintptr_t a) { return a == owner ? actor : 0; }
bool readDrawnPlacement(std::uintptr_t, Placement&) { return false; }
bool readPlacement(std::uintptr_t, Placement&) { return false; }
std::uint32_t characterKey(std::uintptr_t a) { return a == actor ? standing : 0; }
const char* playableName(std::uint32_t) { return nullptr; }
std::uintptr_t playerActor() { return 0; }
}

namespace {
std::uintptr_t helpersCalled(void*, void*) { return 0; }
void uploadCalled(void*, void*) {}

// A skeleton as the game keeps it: joint count, joints (their parent 0x84 in), hashes; `count` of the rig's first joints.
// `foreign`: hashes no skeleton of the game's has (a part F.A.P.S knows nothing of, never to be written).
void layOut(std::uintptr_t skeleton, const Rig& rig, std::uint32_t count, bool foreign = false) {
    const auto joints = block(count * 0xb0), hashes = block(count * 8);
    for (std::uint32_t i = 0; i < count; ++i) {
        put<std::int32_t>(joints + i * 0xb0 + 0x84, rig.bones[i].parent);
        put<std::uint32_t>(hashes + i * 8, i);
        put<std::uint32_t>(hashes + i * 8 + 4, ((foreign ? rig.bones[i].hash ^ 0x5a5a5au : rig.bones[i].hash) & 0xffffffu) << 8);
    }
    put<std::uint32_t>(skeleton + 0x50, count);
    put<std::uintptr_t>(skeleton + 0x58, joints);
    put<std::uintptr_t>(skeleton + 0xa8, hashes);
    put<std::uint32_t>(skeleton + 0xb0, count);
}

// The joints' matrices at rest: locals, or the whole body's in model space.
std::vector<Matrix> rest(const Rig& rig, std::uint32_t count, bool inModel) {
    std::vector<XMMATRIX> m(count);
    std::vector<Matrix> out(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto& b = rig.bones[i];
        auto local = XMMatrixRotationQuaternion(XMQuaternionNormalize(XMVectorSet(b.bind[0], b.bind[1], b.bind[2], b.bind[3])));
        local.r[3] = XMVectorSet(b.rest[0], b.rest[1], b.rest[2], 1);
        m[i] = inModel && b.parent >= 0 ? local * m[static_cast<std::size_t>(b.parent)] : local;
        XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4*>(out[i].data()), m[i]);
    }
    return out;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    const auto index = archive::scan(argv[1], {".pab"}, [](std::string_view path) { return path == "character/model/1_pc/2_phw/phw_01.pab"; });
    if (index.empty()) {
        std::printf("FAILED: the game's women's skeleton is not found\n");
        return 1;
    }
    std::string error;
    const auto& [path, entry] = *index.begin();
    const auto woman = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error);
    check(woman != nullptr, "the women's skeleton binds");
    if (!woman) return 1;
    const auto& rig = *woman->rig;
    const auto n = static_cast<std::uint32_t>(rig.bones.size());
    bool ordered = true;
    for (std::uint32_t i = 0; i < n; ++i) ordered = ordered && rig.bones[i].parent < static_cast<int>(i);
    check(ordered, "the skeleton's joints come after their parents, as the game keeps them");
    setBindings({woman});
    watchActor(actor, true);

    // The character: a skeleton, the reference holding it and their joints' locals, a model with one part (their body)
    // and its upload, each joint's matrix where the part's palette puts it.
    const auto skeleton = block(0x100);
    layOut(skeleton, rig, n);
    const auto holder = block(0x100), reference = block(0x100), joints = block(sizeof(void*)), instance = block(0x100);
    put<std::uintptr_t>(holder + 0x68, skeleton);
    put<std::uint8_t>(reference + 0x28, 0);
    put<std::uintptr_t>(reference + 0x18, holder);
    put<std::uintptr_t>(reference + 0x88, joints);
    put<std::uintptr_t>(instance + 0xa8, reference);
    // After a character's joints, the game's own memory: what is there looks like joints too (matrices of a skeleton
    // just let go, or another's), so nothing that reads it can tell. Kept as it was laid, to see it is never written.
    const std::size_t guard = n;
    constexpr std::uint8_t mark = 0xcd;
    std::map<std::uintptr_t, std::vector<std::uint8_t>> after;
    const auto lay = [&](std::uint32_t count) {
        const auto locals = block((count + guard) * sizeof(Matrix), mark);
        const auto at = rest(rig, n, false);
        std::memcpy(reinterpret_cast<void*>(locals), at.data(), n * sizeof(Matrix));
        const auto* p = reinterpret_cast<const std::uint8_t*>(locals) + count * sizeof(Matrix);
        after[locals].assign(p, p + guard * sizeof(Matrix));
        put<std::uintptr_t>(joints, locals);
        return locals;
    };
    auto locals = lay(n);
    const auto untouched = [&](std::uintptr_t from, std::uint32_t count) {
        const auto& kept = after[from];
        return std::memcmp(reinterpret_cast<const std::uint8_t*>(from) + count * sizeof(Matrix), kept.data(), kept.size()) == 0;
    };
    model = block(0x300);
    const auto part = block(0x100), parts = block(sizeof(void*));
    put<std::uintptr_t>(parts, part);
    put<std::uintptr_t>(model + 0x190, parts);
    put<std::uint32_t>(model + 0x198, 1);
    put<std::uint8_t>(model + 0x2bc, 0);
    // The mesh's record: flags and where its palette starts.
    const auto descriptorAt = [&](std::uintptr_t description) {
        const auto record = block(0x40), outer = block(0x40);
        put<std::uintptr_t>(outer + 0x30, description);
        put<std::uintptr_t>(record + 0x20, outer);
        put<std::uint32_t>(record + 0x30, 0);
        return record;
    };
    // model 0x40 -> 0x30 -> the mesh's record; part 0xb8 -> 0xc0 -> its palette's record.
    const auto chain = [&](std::uintptr_t from, std::size_t offset, std::uintptr_t record) {
        const auto first = block(0x100), second = block(sizeof(void*));
        put<std::uintptr_t>(second, record);
        put<std::uintptr_t>(first + offset, second);
        put<std::uintptr_t>(from, first);
    };
    const auto mesh = block(0x80), meshRecord = descriptorAt(mesh);
    chain(model + 0x40, 0x30, meshRecord);
    put<std::uint32_t>(mesh + 0x10, 0);
    put<std::uint32_t>(mesh + 0x38, 0);
    const auto info = block(0x80), infoRecord = descriptorAt(info);
    put<std::uint32_t>(info + 0x20, 0);
    chain(part + 0xb8, 0xc0, infoRecord);
    put<std::uintptr_t>(part + 0xa8, reference);
    const auto upload = block(0x400), stream = block(0x40), buffers = block(16 * sizeof(void*)), buffer = block(0x40);
    const auto palette = block((n + guard) * sizeof(Matrix), mark);
    {
        const auto* p = reinterpret_cast<const std::uint8_t*>(palette) + n * sizeof(Matrix);
        after[palette].assign(p, p + guard * sizeof(Matrix));
    }
    put<std::uintptr_t>(upload + 0x3e8, stream);
    put<std::uint32_t>(stream + 0x10, sizeof(Matrix));
    put<std::uintptr_t>(stream + 0x28, buffers);
    put<std::uintptr_t>(buffers, buffer);
    put<std::uintptr_t>(buffer + 0x38, palette);
    const auto drawRest = [&] {
        const auto at = rest(rig, n, true);
        std::memcpy(reinterpret_cast<void*>(palette), at.data(), n * sizeof(Matrix));
    };

    // A pose that turns every joint the fit drives: thirty degrees about each joint's own x.
    auto pose = std::make_shared<BodyPose>();
    pose->binding = woman;
    pose->fit.root = woman->root;
    pose->fit.rootTurn = {0, 0, 0, 1};
    for (std::size_t c = 0; c < woman->core.size(); ++c) {
        const int bone = woman->core[c];
        const auto& b = rig.bones[static_cast<std::size_t>(bone)];
        XMFLOAT4 q;
        XMStoreFloat4(&q, XMQuaternionMultiply(XMQuaternionRotationAxis(XMVectorSet(1, 0, 0, 0), .52f),
                                               XMQuaternionNormalize(XMVectorSet(b.bind[0], b.bind[1], b.bind[2], b.bind[3]))));
        pose->fit.joints.push_back({bone, {q.x, q.y, q.z, q.w}});
    }
    const auto posed = [&] { setPose(actor, pose); };
    const auto frame = [&] {
        posed();
        drawRest();
        helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
        uploadForTests(reinterpret_cast<void*>(upload), reinterpret_cast<void*>(model), &uploadCalled);
    };
    const auto changedLocals = [&](std::uintptr_t from, std::uint32_t count) {
        const auto at = rest(rig, count, false);
        return std::memcmp(reinterpret_cast<const void*>(from), at.data(), count * sizeof(Matrix)) != 0;
    };

    // Drawn a few frames: the pose goes into their joints, and nowhere else.
    for (int i = 0; i < 4; ++i) frame();
    std::memcpy(reinterpret_cast<void*>(locals), rest(rig, n, false).data(), n * sizeof(Matrix));
    posed();
    helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
    check(changedLocals(locals, n), "the pose goes into the character's joints before the helper bones");
    check(untouched(locals, n) && untouched(palette, n), "and into nothing after them");

    // The game lets the skeleton go and builds a smaller one in its place - its joints and hashes kept elsewhere - and
    // the reference's joints with it, before any upload shows it: nothing may be written past the new joints.
    const std::uint32_t fewer = n / 3;
    layOut(skeleton, rig, fewer);
    const auto smaller = lay(fewer);
    posed();
    helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
    check(untouched(smaller, fewer), "a skeleton built again in its place with fewer joints is not written past its end");
    std::printf("rebuilt with %u of %u joints: %s\n", fewer, n, untouched(smaller, fewer) ? "nothing written past them" : "WRITTEN PAST THEM");

    // Built again whole, it is learnt again from the next upload and posed once more.
    layOut(skeleton, rig, n);
    locals = lay(n);
    for (int i = 0; i < 3; ++i) frame();
    std::memcpy(reinterpret_cast<void*>(locals), rest(rig, n, false).data(), n * sizeof(Matrix));
    posed();
    helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
    check(changedLocals(locals, n) && untouched(locals, n), "a skeleton built again is learnt again and posed");

    // No upload has shown the reference for over a second (let go, its memory perhaps another's): not written through.
    Sleep(1100);
    std::memcpy(reinterpret_cast<void*>(locals), rest(rig, n, false).data(), n * sizeof(Matrix));
    posed();
    helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
    check(!changedLocals(locals, n), "a reference no upload has shown for a second is not written through");
    frame();
    std::memcpy(reinterpret_cast<void*>(locals), rest(rig, n, false).data(), n * sizeof(Matrix));
    posed();
    helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
    check(changedLocals(locals, n), "and is again once an upload shows it");

    // The game gives them another local pose buffer after it last drew them (away from the camera, it keeps a pose
    // elsewhere, or lets it go): it is not written until an upload shows it with that one. And a character the game has
    // not drawn for 200 ms is not posed: posed into once the camera had left them, NPCs crashed the game.
    {
        locals = lay(n);
        posed();
        helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
        check(!changedLocals(locals, n), "a local pose buffer other than the one last drawn with is not written");
        frame();
        std::memcpy(reinterpret_cast<void*>(locals), rest(rig, n, false).data(), n * sizeof(Matrix));
        posed();
        helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
        check(changedLocals(locals, n), "and it is once an upload shows it");
        Sleep(200);
        std::memcpy(reinterpret_cast<void*>(locals), rest(rig, n, false).data(), n * sizeof(Matrix));
        posed();
        helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
        check(!changedLocals(locals, n), "a character the game has not drawn for 200 ms is not posed");
        frame();
    }

    // The model wears two more parts: one with a skeleton of its own of 75 joints (clothing, say) whose palette has room
    // for only 20 matrices before the next part's starts, and that next part, of a skeleton F.A.P.S knows nothing of.
    // The upload is written for the body and for the parts that follow it, joint by joint: never past a part's room,
    // into the next part's matrices (or, for the last, past them all).
    {
        const auto partOf = [&](std::uint32_t joints, bool foreign, std::uint32_t start) {
            const auto made = block(0x100), heldBy = block(0x100), itsReference = block(0x100), itsSkeleton = block(0x100), itsJoints = block(8);
            layOut(itsSkeleton, rig, joints, foreign);
            put<std::uintptr_t>(heldBy + 0x68, itsSkeleton);
            put<std::uintptr_t>(itsReference + 0x18, heldBy);
            put<std::uintptr_t>(itsReference + 0x88, itsJoints);
            put<std::uintptr_t>(itsJoints, block((joints + 8) * sizeof(Matrix)));
            put<std::uintptr_t>(made + 0xa8, itsReference);
            const auto itsInfo = block(0x80);
            put<std::uint32_t>(itsInfo + 0x20, start);
            chain(made + 0xb8, 0xc0, descriptorAt(itsInfo));
            return made;
        };
        const std::uint32_t clothing = 75, room = 20, foreignJoints = 40;
        const auto three = block(3 * sizeof(void*));
        put<std::uintptr_t>(three, part);
        put<std::uintptr_t>(three + 8, partOf(clothing, false, n));
        put<std::uintptr_t>(three + 16, partOf(foreignJoints, true, n + room));
        put<std::uintptr_t>(model + 0x190, three);
        put<std::uint32_t>(model + 0x198, 3);
        const std::size_t total = n + room + foreignJoints + guard;
        const auto wide = block(total * sizeof(Matrix), mark);
        put<std::uintptr_t>(buffer + 0x38, wide);
        const auto body = rest(rig, n, true), worn = rest(rig, clothing, true);
        std::memcpy(reinterpret_cast<void*>(wide + (n + room) * sizeof(Matrix)), worn.data(), foreignJoints * sizeof(Matrix));
        const auto* tail = reinterpret_cast<const std::uint8_t*>(wide) + (n + room) * sizeof(Matrix);
        const std::vector<std::uint8_t> kept(tail, tail + (total - n - room) * sizeof(Matrix));
        bool posedBody = false;
        for (int i = 0; i < 4; ++i) {
            posed();
            std::memcpy(reinterpret_cast<void*>(wide), body.data(), n * sizeof(Matrix));
            std::memcpy(reinterpret_cast<void*>(wide + n * sizeof(Matrix)), worn.data(), room * sizeof(Matrix));
            uploadForTests(reinterpret_cast<void*>(upload), reinterpret_cast<void*>(model), &uploadCalled);
            posedBody = posedBody || std::memcmp(reinterpret_cast<const void*>(wide), body.data(), n * sizeof(Matrix)) != 0;
        }
        const bool intact = std::memcmp(tail, kept.data(), kept.size()) == 0;
        std::printf("a part of %u joints with room for %u: the next part's matrices %s\n", clothing, room, intact ? "untouched" : "WRITTEN OVER");
        check(posedBody, "the body is posed in the upload");
        check(intact, "a part with less room than its skeleton's joints is not written past it, over the next part's matrices");
        // Back to the one part.
        put<std::uintptr_t>(model + 0x190, parts);
        put<std::uint32_t>(model + 0x198, 1);
        put<std::uintptr_t>(buffer + 0x38, palette);
    }

    // The game lets a character go and gives their address to another, who was watched already: nothing read of the first
    // is taken for the second's - whether they are grown is read from it - and no pose made for the first is put on them.
    {
        const auto legs = [&] {
            std::shared_ptr<const Binding> binding;
            std::vector<Matrix> build;
            if (!actorBuild(actor, binding, build) || !binding) return -1.f;
            Fit fit(binding);
            return fit.measure(build) ? fit.leg() : -2.f;
        };
        const auto upload_ = [&] { uploadForTests(reinterpret_cast<void*>(upload), reinterpret_cast<void*>(model), &uploadCalled); };
        const auto draw = [&](float size) {  // the whole body that size, as the game draws a child
            auto at = rest(rig, n, true);
            for (auto& m : at)
                for (const int k : {12, 13, 14}) m[static_cast<std::size_t>(k)] *= size;
            std::memcpy(reinterpret_cast<void*>(palette), at.data(), n * sizeof(Matrix));
            const auto before = at;
            upload_();
            return std::memcmp(reinterpret_cast<const void*>(palette), before.data(), n * sizeof(Matrix)) != 0;  // posed
        };
        watchActor(actor, false);
        standing = 11;
        watchActor(actor, true);
        check(legs() < 0.f, "of somebody watched and not drawn yet nothing is known");
        draw(1.f);
        const float hers = legs();
        check(hers > .85f, "a woman drawn is measured");
        wantOwnPose(actor, true);
        for (int i = 0; i < 3; ++i) frame();
        posed();
        check(draw(1.f), "and posed");
        standing = 12;
        check(legs() < 0.f, "another at her address, not drawn yet: nothing is known of them");
        watchActor(actor, true);
        check(legs() < 0.f, "nor when they are asked about");
        std::memcpy(reinterpret_cast<void*>(locals), rest(rig, n, false).data(), n * sizeof(Matrix));
        helpersForTests(nullptr, reinterpret_cast<void*>(instance), &helpersCalled);
        check(!changedLocals(locals, n), "her pose is not put on them before the helper bones");
        check(!draw(.65f), "nor as they are drawn");
        const float theirs = legs();
        std::printf("a woman's legs %.2f m; another at her address %.2f m\n", hers, theirs);
        check(theirs > .5f && theirs < .65f, "drawn a moment after her, they are measured as they are");
        posed();
        draw(.65f);
        check(draw(.65f), "a pose of their own is theirs");
        standing = 0;
        check(legs() < 0.f, "while who they are cannot be read, nothing is known");
        standing = 12;
        check(legs() > .5f, "and is again after it");
        standing = 0;
    }

    watchActor(actor, false);
    std::printf(failures ? "%d pose check(s) failed\n" : "Pose checks passed\n", failures);
    return failures ? 1 : 0;
}
