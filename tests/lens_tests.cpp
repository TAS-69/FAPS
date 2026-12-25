// Keeping close characters drawn while the free camera has the view, on memory laid out as the game's: a camera in the
// game's "camera in use" slot, its manager under the world root with the scene node the renderer views from, the pose
// and scene updates the camera route hooks, and a lens composer that starts with the very bytes game build 6b2386b5's
// does and fills a camera description as it does, the "overlap character hide" flag last, at +0xBC. The real route and
// the real lens hook (game/camera.cpp, with MinHook) run against it.
// What has to hold: the flag is cleared only while F.A.P.S's camera has the view and the switch is on, and left as the
// game wrote it otherwise; every other byte and every argument passes through; the status says which it is; and a
// build without the composer, or with other first bytes in memory than its file has, is left unhooked.
// lens_tests.exe alone | other-first | own-lens | missing | changed | changed-start | changed-under-jump | unreachable | keys |
// characters - each a fresh start, since a hook stays for good. The exe sits in a folder of its own: the [Debug] keys
// are read from the FAPS.ini beside it.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>
#include <intrin.h>

#include "../game/addresses.h"
#include "../game/camera.h"
#include "../game/config.h"
#include "../game/world.h"

#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace faps;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

std::vector<std::string> logged;
bool saw(const std::string& text, std::size_t from = 0) {
    for (std::size_t i = from; i < logged.size(); ++i)
        if (logged[i].find(text) != std::string::npos) return true;
    return false;
}
int count(const std::string& text) {
    int n = 0;
    for (const auto& line : logged) n += line.find(text) != std::string::npos;
    return n;
}
bool starts(const std::string& text, const char* with) { return text.rfind(with, 0) == 0; }
bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

// ---- The pretend game's code ----------------------------------------------------------------------------------------
// In a section of the test's own, so hooks reach it. Each routine goes on in C++ after its first bytes.
using PoseFn = void* (*)(void*, const float*, const float*, const float*, const float*, const float*, void*);
using SceneFn = void (*)(void*, const float*, unsigned char, unsigned char);
using LensFn = std::uintptr_t (*)(void*, const void*, const void*, void*);

#pragma section(".lensgame", read, execute)
// The lens composer: its first 34 bytes are build 6b2386b5's own, up to and including sub rsp,frame. Then the frame and
// the four registers are given back and it jumps on, its arguments untouched.
constexpr std::size_t lensHead = 34, lensTarget = 48;
__declspec(allocate(".lensgame")) unsigned char lensCode[64]{
    0x48, 0x8b, 0xc4,                          // mov rax,rsp
    0x4c, 0x89, 0x40, 0x18,                    // mov [rax+18h],r8
    0x48, 0x89, 0x50, 0x10,                    // mov [rax+10h],rdx
    0x48, 0x89, 0x48, 0x08,                    // mov [rax+8],rcx
    0x55, 0x53, 0x57, 0x41, 0x56,              // push rbp; push rbx; push rdi; push r14
    0x48, 0x8d, 0xa8, 0x68, 0xfd, 0xff, 0xff,  // lea rbp,[rax-298h]
    0x48, 0x81, 0xec, 0x78, 0x03, 0x00, 0x00,  // sub rsp,378h
    0x48, 0x81, 0xc4, 0x78, 0x03, 0x00, 0x00,  // add rsp,378h
    0x41, 0x5e, 0x5f, 0x5b, 0x5d,              // pop r14; pop rdi; pop rbx; pop rbp
    0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0,        // mov rax,gameLens
    0xff, 0xe0,                                // jmp rax
    0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc};
// The pose and scene updates: mov rax,target; jmp rax.
__declspec(allocate(".lensgame")) unsigned char poseCode[16]{0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0, 0xcc, 0xcc, 0xcc, 0xcc};
__declspec(allocate(".lensgame")) unsigned char sceneCode[16]{0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0, 0xcc, 0xcc, 0xcc, 0xcc};
// Another mod's hook on the composer: the instructions it took from the start, then a jump back to what follows them.
__declspec(allocate(".lensgame")) unsigned char otherKept[32]{};
unsigned char headOnDisk[lensHead];  // the composer's first bytes as the game's file has them

void writeCode(unsigned char* at, const void* bytes, std::size_t size) {
    DWORD old = 0;
    VirtualProtect(at, size, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(at, bytes, size);
    VirtualProtect(at, size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, size);
}

// ---- The pretend game's memory --------------------------------------------------------------------------------------
void* cameraClass[2]{};   // classes: only where they are matters
void* managerClass[2]{};
struct Camera {
    void* type = cameraClass;
    unsigned char rest[0x200]{};
};
Camera filmed, another;            // the game's own camera, and one more (a menu's, a cutscene's)
void* cameraInUse = &filmed;       // the game's "camera in use" slot
unsigned char sceneNode[0x100]{};  // the node the renderer views from: only where it is matters
struct Manager {
    void* type = managerClass;
    unsigned char rest[0x38]{};
    void* scene = sceneNode;  // + 0x40
} manager;
void* roots[0x100]{nullptr, nullptr, nullptr, &manager};
void* worldRoot = roots;

// Where the game's camera stands: its position, the same against its tile, and the eye its view matrix is built from.
const float gameAt[3]{10.f, 2.f, 20.f}, tileOff[3]{5.f, 0.f, 7.f}, eyeOff[3]{0.f, .1f, 0.f}, nodeOff[3]{.25f, .5f, -.75f};

struct PoseSeen {
    void* object = nullptr;
    float rotation[16]{}, position[3]{}, tile[3]{}, eye[3]{};
    const float* third = nullptr;
    void* tail = nullptr;
    int calls = 0;
} posed;
void* gamePose(void* object, const float* rotation, const float* position, const float* third, const float* tile, const float* eye, void* tail) {
    posed.object = object;
    std::memcpy(posed.rotation, rotation, sizeof posed.rotation);
    std::memcpy(posed.position, position, sizeof posed.position);
    std::memcpy(posed.tile, tile, sizeof posed.tile);
    std::memcpy(posed.eye, eye, sizeof posed.eye);
    posed.third = third;
    posed.tail = tail;
    ++posed.calls;
    return object;
}
struct SceneSeen {
    void* object = nullptr;
    float transform[12]{};
    int calls = 0;
} noded;
void gameScene(void* object, const float* transform, unsigned char, unsigned char) {
    noded.object = object;
    std::memcpy(noded.transform, transform, 44);
    ++noded.calls;
}

// A camera description as the composer fills it: every byte written, field of view, depth of field, clip planes, and
// the "overlap character hide" flag last. Kept between guard bytes.
constexpr std::size_t described = 0x140, hideFlag = 0xbc;
struct Description {
    unsigned char before[32];
    unsigned char bytes[described];
    unsigned char after[32];
    Description() { std::memset(this, 0xee, sizeof *this); }
};
float filledLens = 40.f, filledNear = .2f;  // what the game's routine fills in: its own field of view, and the near clip
void fill(unsigned char* d, unsigned seed, bool flag) {
    for (std::size_t i = 0; i < described; ++i) d[i] = static_cast<unsigned char>(seed * 31 + i * 7 + 1);
    const float fieldOfView = filledLens, nearClip = filledNear, farClip = 100000.f;
    std::memcpy(d + 0x9c, &fieldOfView, 4);
    d[0xa0] = 1;
    std::memcpy(d + 0xb4, &nearClip, 4);
    std::memcpy(d + 0xb8, &farClip, 4);
    d[hideFlag] = flag ? 1 : 0;
}
// The projection matrix the routine hands back with it (its third argument), made of the same field of view: what the
// picture is drawn with. `drawnLens`, where a test has the two differ; `noCamera`, where the routine had nothing to go by
// and leaves the identity it was handed.
float drawnLens = 0.f;
bool noCamera = false;
void project(float* m, float degrees) {
    const float grown = 1.f / std::tan(degrees * .5f * 3.14159265f / 180.f);
    std::memset(m, 0, 64);
    if (noCamera) {
        m[0] = m[5] = m[10] = m[15] = 1.f;
        return;
    }
    m[0] = grown / (3440.f / 1440.f);
    m[5] = grown;
    m[11] = 1.f;
    m[14] = filledNear;
}
struct LensSeen {
    void* camera = nullptr;
    const void* first = nullptr;
    const void* second = nullptr;
    void* description = nullptr;
    void* returnsTo = nullptr;
    int calls = 0;
} composed;
bool gameHides = true;  // what the game's routine decides this call: its camera is close to a character
bool gameFills = true;  // off for a description the test has made unwritable
unsigned frameNumber = 0;
std::uintptr_t resultFor(const void* description) { return 0x5eed0000c0ffee00ull ^ reinterpret_cast<std::uintptr_t>(description); }
std::uintptr_t gameLens(void* camera, const void* first, const void* second, void* description) {
    composed = {camera, first, second, description, _ReturnAddress(), composed.calls + 1};
    if (gameFills) fill(static_cast<unsigned char*>(description), frameNumber, gameHides);
    if (second) project(static_cast<float*>(const_cast<void*>(second)), drawnLens > 0.f ? drawnLens : filledLens);
    return resultFor(description);
}

// The game's own calls to them. The composer's from one place, so its return address is one address.
volatile std::uintptr_t lastResult = 0;
__declspec(noinline) std::uintptr_t callLens(void* camera, const void* first, const void* second, void* description) {
    lastResult = reinterpret_cast<LensFn>(static_cast<void*>(lensCode))(camera, first, second, description);
    return lastResult;
}

unsigned char firstBuffer[64];
alignas(16) unsigned char secondBuffer[64];
bool otherHooked = false;  // another mod's hook is on the composer too, and sets the depth-of-field byte (below)
// One call of the composer for `camera` with the game deciding `hides`. True when everything the game's routine was
// handed and everything it wrote came through as it was, but for the flag, which has to read `flagAfter`, and with
// `lensAfter` the field of view, which has to read that, in the description and in the matrix.
bool composes(Camera& camera, bool hides, int flagAfter, float lensAfter = 0.f) {
    std::memset(firstBuffer, 0x11, sizeof firstBuffer);
    std::memset(secondBuffer, 0x22, sizeof secondBuffer);
    Description got, expected;
    const auto cameraBefore = camera;
    gameHides = hides;
    ++frameNumber;
    const int callsBefore = composed.calls;
    const auto result = callLens(&camera, firstBuffer, secondBuffer, got.bytes);
    fill(expected.bytes, frameNumber, hides);
    if (otherHooked) expected.bytes[0xa0] = 7;
    expected.bytes[hideFlag] = static_cast<unsigned char>(flagAfter);
    if (lensAfter > 0.f) std::memcpy(expected.bytes + 0x9c, &lensAfter, 4);
    bool same = std::memcmp(&got, &expected, sizeof got) == 0;
    same = same && composed.calls == callsBefore + 1 && composed.camera == &camera && composed.first == firstBuffer &&
           composed.second == secondBuffer && composed.description == got.bytes && result == resultFor(got.bytes);
    same = same && std::memcmp(&camera, &cameraBefore, sizeof camera) == 0;
    for (const auto byte : firstBuffer) same = same && byte == 0x11;
    float drawn[16], should[16];
    std::memcpy(drawn, secondBuffer, sizeof drawn);
    project(should, lensAfter > 0.f ? lensAfter : drawnLens > 0.f ? drawnLens : filledLens);
    for (int i = 0; i < 16; ++i) same = same && (lensAfter > 0.f ? std::abs(drawn[i] - should[i]) <= 2e-5f * std::abs(should[i]) : drawn[i] == should[i]);
    return same;
}

// One frame of the pretend game's camera: its scene node, then its pose, as the game's own camera has them.
void frame() {
    float transform[12]{};
    transform[6] = 1.f;  // no turn: the quaternion at [3..6]
    for (int i = 0; i < 3; ++i) transform[7 + i] = gameAt[i] + nodeOff[i];
    reinterpret_cast<SceneFn>(static_cast<void*>(sceneCode))(sceneNode, transform, 1, 0);
    float rotation[16]{}, position[3], tile[3], eye[3], third[3]{};
    rotation[0] = rotation[5] = rotation[10] = rotation[15] = 1.f;
    for (int i = 0; i < 3; ++i) {
        position[i] = gameAt[i];
        tile[i] = gameAt[i] - tileOff[i];
        eye[i] = gameAt[i] + eyeOff[i];
    }
    static int tail = 0;
    reinterpret_cast<PoseFn>(static_cast<void*>(poseCode))(&filmed, rotation, position, third, tile, eye, &tail);
}
// A scene starts with the free camera: three frames and the view is F.A.P.S's.
bool takeView() {
    if (!camera::start()) return false;
    for (int i = 0; i < 3; ++i) frame();
    return camera::active();
}
bool near3(const float* got, float x, float y, float z) {
    return std::abs(got[0] - x) < 1e-3f && std::abs(got[1] - y) < 1e-3f && std::abs(got[2] - z) < 1e-3f;
}

// The composer's code as it stands in memory now. Read through a pointer the compiler cannot see through: the section
// is not writable, so it takes the bytes for the ones it was built with, which a hook has since changed.
const unsigned char* lensNow() {
    static const unsigned char* volatile code = lensCode;
    return code;
}
bool headAsOnDisk() { return std::memcmp(lensNow(), headOnDisk, lensHead) == 0; }

// Another mod hooks the composer first, as Kliffhanger does for depth of field: a jump over its first two instructions,
// which it keeps to run before going back. It sets the depth-of-field byte once the game's routine is done.
int otherCalls = 0;
std::uintptr_t otherLens(void* camera, const void* first, const void* second, void* description) {
    ++otherCalls;
    const auto result = reinterpret_cast<LensFn>(static_cast<void*>(otherKept))(camera, first, second, description);
    if (gameFills) static_cast<unsigned char*>(description)[0xa0] = 7;
    return result;
}
void otherHooksFirst() {
    unsigned char kept[32]{};
    std::memcpy(kept, lensNow(), 7);
    kept[7] = 0xff, kept[8] = 0x25;  // jmp [rip+0]
    const auto back = reinterpret_cast<std::uintptr_t>(lensCode) + 7;
    std::memcpy(kept + 13, &back, 8);
    writeCode(otherKept, kept, sizeof kept);
    unsigned char jump[7]{0xe9, 0, 0, 0, 0, 0x90, 0x90};
    const auto offset = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(&otherLens) - reinterpret_cast<std::intptr_t>(lensCode + 5));
    std::memcpy(jump + 1, &offset, 4);
    writeCode(lensCode, jump, sizeof jump);
    otherHooked = true;
}

// ---- The pretend game's characters ([Debug] LogCharacterHide) -------------------------------------------------------
// An actor's components hold its character component, which carries its row in the character table; the row holds the
// record with its key, its index and, at +0x30, the byte the game's reader names _useHideCameraOverlap.
struct Record {
    std::uint32_t key = 0, index = 0;
    unsigned char rest[0x58]{};  // record + 8 on
};
struct Label {
    const char* chars = nullptr;
    std::uint32_t length = 0;
};
struct Row {
    std::uint32_t key = 0, pad = 0;
    Label* label = nullptr;
    unsigned char rest[0x10]{};
    Record* record = nullptr;  // + 0x20
    unsigned char more[8]{};
};
struct Table {
    unsigned char head[0x18]{};
    Row* rows = nullptr;       // + 0x18
    std::uint32_t count = 0;   // + 0x20
};
struct CharacterPart {
    unsigned char head[0x30]{};
    std::uint16_t index = 0xffff;  // + 0x30
};
struct Components {
    unsigned char head[0x20]{};
    CharacterPart* character = nullptr;  // + 0x20
};
struct Actor {
    unsigned char head[0x68]{};
    Components* components = nullptr;  // + 0x68
};
static_assert(offsetof(Row, record) == 0x20 && sizeof(Row) == 0x30 && offsetof(Table, rows) == 0x18 && offsetof(Table, count) == 0x20,
              "the table's layout");
static_assert(offsetof(Actor, components) == 0x68 && offsetof(Components, character) == 0x20 && offsetof(CharacterPart, index) == 0x30,
              "an actor's layout");

Table* tableByCode = nullptr;  // the global the build's code reads the table from, where a signature finds it
Table* tableInData = nullptr;  // the same global where it has to be found in the game's data
std::vector<Character> people;
Label kliffLabel{"Kliff", 5};
Table* makeTable(std::vector<Record*>& records) {
    auto* table = new Table;
    table->rows = new Row[16];
    table->count = 600;  // as many as the game's has, the first sixteen real
    for (std::uint32_t i = 0; i < 16; ++i) {
        auto* record = new Record;
        record->key = i ? 5000 + i : 1;
        record->index = i;
        for (std::size_t b = 0; b < sizeof record->rest; ++b) record->rest[b] = static_cast<unsigned char>((b + i) % 2);
        table->rows[i].key = record->key;
        table->rows[i].record = record;
        records.push_back(record);
    }
    table->rows[0].label = &kliffLabel;
    return table;
}
std::uintptr_t makeActor(std::uint16_t index) {
    auto* actor = new Actor;
    actor->components = new Components;
    actor->components->character = new CharacterPart;
    actor->components->character->index = index;
    return reinterpret_cast<std::uintptr_t>(actor);
}
void addPerson(const char* name, const char* id, std::uint32_t key, std::uint16_t index) {
    Character c;
    c.actor = makeActor(index);
    c.key = key;
    c.name = name;
    c.id = id;
    people.push_back(c);
}

Addresses known;
std::uintptr_t rva(const void* address) { return reinterpret_cast<std::uintptr_t>(address) - known.base; }

void setKey(const wchar_t* key, const wchar_t* value) { config::writeTo(config::shipped(), L"Debug", key, value); }
// The keys are read again at most once a second.
void keysTakeHold() {
    Sleep(1100);
    camera::prepare();
}
}

// The watch on F.A.P.S's hooks (game/outsiders.cpp) has its own tests.
namespace faps::outsiders {
void watchHook(const char*, const void*, const void*) {}
}

namespace ml::Log {
void Write(const char*, const char* format, ...) {
    char text[1024]{};
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof text, format, values);
    va_end(values);
    logged.push_back(text);
    if (std::getenv("FAPS_TEST_LOG")) std::printf("%s\n", text);
}
}

namespace faps {
const Addresses* addresses() { return &known; }
std::vector<Character> nearbyCharacters(float) { return people; }
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "alone";
    // The keys of a run before this one are not this run's.
    DeleteFileW(config::shipped().c_str());
    DeleteFileW(config::own().c_str());

    const auto leadsTo = [](unsigned char* code, std::size_t at, const void* target) { writeCode(code + at, &target, sizeof target); };
    leadsTo(lensCode, lensTarget, &gameLens);
    leadsTo(poseCode, 2, &gamePose);
    leadsTo(sceneCode, 2, &gameScene);
    std::memcpy(headOnDisk, lensNow(), lensHead);
    check(MH_Initialize() == MH_OK, "MinHook starts");

    // The addresses as game/addresses.cpp gives them for a build that has everything.
    known.base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(known.base);
    known.size = reinterpret_cast<const IMAGE_NT_HEADERS64*>(known.base + dos->e_lfanew)->OptionalHeader.SizeOfImage;
    known.cameraPose = rva(poseCode);
    known.cameraScene = rva(sceneCode);
    known.cameraCurrent = rva(&cameraInUse);
    known.worldRoot = rva(&worldRoot);
    known.cameraManager = rva(managerClass);
    known.lensComposer = rva(lensCode);
    known.lensHideFlag = hideFlag;
    std::memcpy(known.lensHead, headOnDisk, lensHead);
    known.ready = true;
    static_assert(Addresses::lensHeadSize == lensHead, "the head kept is the composer's first 34 bytes");

    // What the modes that leave the lens unhooked have in common.
    const auto standsDown = [&](const char* why) {
        camera::keepCloseCharacters(true);
        camera::prepare();
        check(takeView(), "the free camera takes the view all the same: the route does not wait on the lens");
        camera::prepare();
        const auto status = camera::keepCloseStatus();
        check(starts(status, "unavailable: ") && has(status, why), "Settings says keeping is unavailable, and why");
        check(saw("the game's lens can't be reached here") && saw(why), "the log says so too");
        check(composes(filmed, true, 1), "the game's flag stays as the game wrote it");
        check(composes(filmed, false, 0), "set or clear");
        for (int i = 0; i < 3; ++i) camera::prepare();
        check(count("the game's lens can't be reached here") == 1, "asked again every frame, it is told once and not tried again");
    };

    if (mode == "alone" || mode == "other-first") {
        check(camera::keepCloseStatus() == "off", "before anything, keeping is off");
        check(composes(filmed, true, 1), "before anything, the game's composer fills the description, its flag set");
        if (mode == "other-first") {
            otherHooksFirst();
            check(!headAsOnDisk(), "another mod's jump stands at the composer's start");
        }
        const auto head = [&] { return std::string(reinterpret_cast<const char*>(lensNow()), lensHead); };
        const auto headBefore = head();
        camera::prepare();
        check(takeView(), "a scene starts and the free camera has the view");
        check(head() == headBefore, "with keeping off and nobody logging, the composer is not hooked at all");
        check(near3(posed.position, gameAt[0], gameAt[1], gameAt[2]) && near3(posed.tile, 5.f, 2.f, 13.f) && near3(posed.eye, 10.f, 2.1f, 20.f) &&
                  near3(noded.transform + 7, 10.25f, 2.5f, 19.25f),
              "with no split asked for, the view starts from exactly what the game shows, position, tile position, eye and scene node");
        check(composes(filmed, true, 1), "off: the flag stays set under F.A.P.S's view");

        camera::keepCloseCharacters(true);
        check(starts(camera::keepCloseStatus(), "on: "), "switched on, Settings says on");
        camera::prepare();
        check(head() != headBefore && lensNow()[0] == 0xe9, "the composer is hooked the first time keeping is wanted");
        check(saw("the lens step is routed"), "and the log says so");
        check(camera::keepCloseStatus() == "on: waiting for the free camera to have the view", "nothing seen yet");
        frame();
        check(composes(filmed, true, 0), "on, F.A.P.S's view: the flag the game set is cleared, and nothing else is touched");
        auto status = camera::keepCloseStatus();
        check(starts(status, "on and working: ") && has(status, "cleared it 1 time") && !has(status, "already clear"),
              "Settings says on and working, cleared once");
        check(composes(filmed, false, 0), "on, F.A.P.S's view, the game's flag clear already: left clear");
        status = camera::keepCloseStatus();
        check(starts(status, "on and working: ") && has(status, "cleared it 1 time") && has(status, "already clear 1 time"),
              "and counted as found clear");
        if (mode == "other-first") {
            check(otherCalls > 0, "the other mod's hook still runs, after F.A.P.S's");
            Description got;
            ++frameNumber;
            gameHides = true;
            callLens(&filmed, firstBuffer, secondBuffer, got.bytes);
            check(got.bytes[0xa0] == 7 && got.bytes[hideFlag] == 0, "what the other mod wrote stands beside what F.A.P.S cleared");
        }
        if (mode == "alone") {
            check(composes(another, true, 1), "another camera's description is left alone");
            cameraInUse = &another;
            check(composes(filmed, true, 1), "the filmed camera is no longer the one the game uses: left alone");
            check(composes(another, true, 1), "nor is the game's new camera touched: F.A.P.S never had its view");
            cameraInUse = &filmed;
            check(composes(filmed, true, 0), "the game's camera in use again and still F.A.P.S's view: cleared");

            camera::keepCloseCharacters(false);
            check(camera::keepCloseStatus() == "off", "switched off, Settings says off");
            check(saw("close characters are left to the game again"), "and the log says the game has them back");
            check(head() != headBefore, "the hook stays");
            check(composes(filmed, true, 1), "off again: the flag stays as the game wrote it, everything passing through");
            check(composes(filmed, false, 0), "set or clear");

            camera::keepCloseCharacters(true);
            check(composes(filmed, true, 0), "on again: cleared again");
            check(has(camera::keepCloseStatus(), "cleared it 1 time"), "counted from when it was switched on");
            camera::stop();
            check(composes(filmed, true, 1), "the scene stopped, the game has its camera back: its flag is never written");
            frame();
            frame();
            check(composes(filmed, true, 1), "nor frames later");
            check(composes(filmed, false, 0), "set or clear");
            check(has(camera::keepCloseStatus(), "cleared it 1 time"), "nothing more was counted");

            check(takeView(), "the next scene: the free camera has the view again");
            check(composes(filmed, true, 0), "and the flag is cleared again");
            // The game puts another camera in use (a cutscene): the pose step stops replacing, and so does the lens step.
            cameraInUse = &another;
            frame();
            check(composes(filmed, true, 1), "the game took the view for a camera of its own: left alone");
            cameraInUse = &filmed;
            check(composes(filmed, true, 1), "back in use, but its pose not yet F.A.P.S's again: still left alone");
            frame();
            check(composes(filmed, true, 0), "F.A.P.S's again from the next frame: cleared");

            gameFills = false;
            callLens(&filmed, firstBuffer, secondBuffer, nullptr);
            callLens(nullptr, firstBuffer, secondBuffer, nullptr);
            check(true, "a call with no description or no camera passes through");
            gameFills = true;
        }
    } else if (mode == "missing") {
        // A game version whose lens code game/addresses.cpp did not find.
        known.lensComposer = known.lensHideFlag = 0;
        std::memset(known.lensHead, 0, sizeof known.lensHead);
        standsDown("this game version's lens code was not found");
        check(headAsOnDisk(), "nothing is hooked");
    } else if (mode == "changed") {
        // The running code differs from the file's past where any detour would reach.
        known.lensHead[20] ^= 0xff;
        standsDown("the game's lens code in memory is not what its file on disk has");
        check(headAsOnDisk(), "nothing is hooked");
    } else if (mode == "changed-start") {
        // It differs at its very start, and not by a jump another mod would have put there.
        known.lensHead[3] ^= 0xff;
        standsDown("the game's lens code in memory is not what its file on disk has");
        check(headAsOnDisk(), "nothing is hooked");
    } else if (mode == "changed-under-jump") {
        // Another mod's jump at the start, but what follows it is not the file's either.
        otherHooksFirst();
        known.lensHead[20] ^= 0xff;
        unsigned char before[lensHead];
        std::memcpy(before, lensNow(), lensHead);
        check(before[0] == 0xe9, "the other mod's jump is there");
        standsDown("the game's lens code in memory is not what its file on disk has");
        check(std::memcmp(before, lensNow(), lensHead) == 0, "nothing more is hooked");
        check(otherCalls > 0, "and the other mod's hook goes on working");
    } else if (mode == "unreachable") {
        // The description is not where it is taken to be: the flag cannot be written, or not even read. No harm done.
        camera::keepCloseCharacters(true);
        camera::prepare();
        check(takeView(), "the free camera has the view");
        camera::prepare();
        auto* page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        fill(page, 1, true);
        DWORD old = 0;
        VirtualProtect(page, 0x1000, PAGE_READONLY, &old);
        gameFills = false;
        callLens(&filmed, firstBuffer, secondBuffer, page);
        check(page[hideFlag] == 1, "a flag that cannot be written stays, and the game goes on");
        VirtualProtect(page, 0x1000, PAGE_NOACCESS, &old);
        callLens(&filmed, firstBuffer, secondBuffer, page);
        check(true, "a description that cannot be read is passed by");
        check(camera::keepCloseStatus() == "on, but the game's hide flag could not be reached (2 times)",
              "Settings says the flag could not be reached");
        gameFills = true;
        check(composes(filmed, true, 0), "a description that is there is cleared as ever");
    } else if (mode == "own-lens") {
        // A view with a lens of its own (an MMD camera's): the game's field of view is written over for the camera
        // F.A.P.S films through, in the same frame its view is taken up, and is the game's again as soon as nobody asks.
        const std::array<float, 3> eye{12.f, 3.f, 21.f}, ahead{0.f, 0.f, 1.f}, up{0.f, 1.f, 0.f};
        const auto head = [&] { return std::string(reinterpret_cast<const char*>(lensNow()), lensHead); };
        const auto headBefore = head();
        camera::prepare();
        check(takeView(), "the free camera has the view");
        camera::aim(eye, ahead, up, 12.f);
        frame();
        camera::prepare();
        check(head() == headBefore && !camera::lensSettable() && composes(filmed, true, 1), "with nobody let to, no lens is touched, nor the game's code");
        camera::stop();

        camera::letLens(true);
        check(camera::start(), "the next scene starts");
        camera::prepare();
        check(head() != headBefore && saw("the lens step is routed"), "the composer is hooked once a view may have a lens of its own");
        check(!camera::lensSettable() && camera::gameLens() == 0.f, "the game's own has not been read yet");
        check(composes(another, true, 1) && camera::gameLens() == 0.f, "nor is it read from a camera that is not the game's current one");
        check(composes(filmed, true, 1) && camera::gameLens() == 40.f && camera::lensSettable(), "it is read before the view is F.A.P.S's, so the first shot has its lens from its first frame");
        for (int i = 0; i < 3; ++i) frame();
        check(camera::active() && composes(filmed, true, 1) && camera::filmedLens() == 40.f, "a view that asks for none has the game's");
        camera::aim(eye, ahead, up, 12.f);
        check(composes(filmed, true, 1), "a lens asked for is not taken up before its view is");
        frame();
        check(near3(posed.position, 12.f, 3.f, 21.f) && composes(filmed, true, 1, 12.f) && composes(filmed, false, 0, 12.f) && camera::filmedLens() == 12.f,
              "and then both are, in one frame; the hide flag is left alone, as keeping is off");
        check(camera::gameLens() == 40.f, "the game's own is still known");
        check(composes(another, true, 1), "another camera keeps its own");
        cameraInUse = &another;
        check(composes(filmed, true, 1) && composes(another, true, 1), "and so do both once the game uses another");
        cameraInUse = &filmed;
        filledLens = 55.f;
        check(composes(filmed, true, 1, 12.f) && camera::gameLens() == 55.f, "the player changes the game's meanwhile: it is that one that is known");
        camera::keepCloseCharacters(true);
        check(composes(filmed, true, 0, 12.f), "with close characters kept, both are written");
        camera::keepCloseCharacters(false);
        check(composes(filmed, true, 1, 12.f) && camera::lensSettable(), "keeping switched off leaves the lens");
        camera::ride(eye, ahead, up);
        frame();
        check(composes(filmed, true, 1, 12.f), "a view that is ridden keeps the lens it has");
        camera::setLens(30.f);
        frame();
        check(composes(filmed, true, 1, 30.f), "until it is given another");
        for (const float none : {0.f, -5.f, std::nanf("")}) {
            camera::aim(eye, ahead, up, 12.f);
            frame();
            camera::aim(eye, ahead, up, none);
            frame();
            check(composes(filmed, true, 1), "asked for none, or for what is no lens, the game's is back");
        }
        camera::aim(eye, ahead, up, 12.f);
        frame();
        check(composes(filmed, true, 1, 12.f), "a lens again");
        camera::stop();
        check(composes(filmed, true, 1), "the scene stopped: the game's own at once");
        check(takeView() && composes(filmed, true, 1), "the next scene starts with the game's own");

        // Another game version that keeps something else there: nothing is written, and it is said.
        camera::aim(eye, ahead, up, 12.f);
        frame();
        const auto often = [&] {
            bool same = true;
            for (int i = 0; i < 10; ++i) same = composes(filmed, true, 1) && same;
            return same;
        };
        filledNear = 4096.f;
        check(composes(filmed, true, 1) && camera::lensSettable() && camera::lensWhyNot().empty(), "where the lens is not what it should be, nothing is written; once says nothing yet");
        check(often() && !camera::lensSettable() && !camera::lensWhyNot().empty(), "time after time it does, and Settings can say so");
        filledNear = .2f;
        filledLens = 3000.f;
        check(composes(filmed, true, 1) && camera::gameLens() == 55.f, "nor what cannot be a field of view");
        filledLens = 55.f;
        check(composes(filmed, true, 1, 12.f) && camera::lensSettable(), "back where it should be, it is taken up again");
        drawnLens = 40.f;
        check(often() && !camera::lensSettable(), "a matrix that is not that field of view's is left alone, and so is the field of view");
        // Told that it cannot be, the stage asks for no lens: it can be again all the same, and the next shot has its own.
        camera::aim(eye, ahead, up, 0.f);
        frame();
        check(composes(filmed, true, 1) && !camera::lensSettable(), "for as long as it is so");
        drawnLens = 0.f;
        check(composes(filmed, true, 1) && camera::lensSettable() && camera::lensWhyNot().empty(), "as it should be again, it is seen without a lens being asked for");
        camera::aim(eye, ahead, up, 12.f);
        frame();
        check(composes(filmed, true, 1, 12.f), "and the next one is written");
        noCamera = true;
        filledLens = 100.f;
        check(often() && camera::lensSettable() && camera::gameLens() == 55.f, "calls the game's routine made nothing of are passed by: nothing is wrong with the lens, and what they say of the game's is not believed");
        noCamera = false;
        filledLens = 55.f;
        camera::stop();
        check(takeView() && camera::lensSettable() && camera::lensWhyNot().empty(), "the next scene tries again");
        camera::letLens(false);
        camera::aim(eye, ahead, up, 12.f);
        frame();
        check(composes(filmed, true, 1) && !camera::lensSettable(), "switched off, no lens is touched");
    } else if (mode == "keys") {
        // FAPS.ini [Debug], dev builds: the switch, the log and the split view, read again while the game runs.
        check(composes(filmed, true, 1), "before anything");
        const auto site = rva(composed.returnsTo);
        setKey(L"KeepCloseCharacters", L"1");
        setKey(L"LogLens", L"1");
        setKey(L"SplitViewCm", L"50");
        camera::prepare();
        check(saw("[lens] FAPS.ini [Debug]: KeepCloseCharacters=1, LogLens=1, SplitViewCm=50 for the pose (position and eye), LogCharacterHide=0"),
              "the keys read are told");
        check(saw("Camera: close characters are kept drawn while the free camera has the view"), "KeepCloseCharacters=1 switches keeping on");
        char text[160]{};
        std::snprintf(text, sizeof text, "[lens] logging the lens composer: game+%llx, its hide flag at +0xbc",
                      static_cast<unsigned long long>(known.lensComposer));
        check(saw(text), "LogLens=1 tells where the composer is");
        check(starts(camera::keepCloseStatus(), "on: starts with the first scene"), "Settings says it starts with the first scene");
        check(headAsOnDisk(), "not hooked before the camera route is there");
        check(takeView(), "a scene starts and the free camera has the view");
        check(lensNow()[0] == 0xe9, "the lens hook went in with the route");
        // A director aims the view two metres on from the game's own.
        camera::aim({12.f, 3.f, 22.f}, {0.f, 0.f, 1.f}, {0.f, 1.f, 0.f});
        frame();
        check(near3(posed.position, 12.f, 3.f, 21.5f) && near3(posed.eye, 12.f, 3.1f, 21.5f) && near3(posed.tile, 7.f, 3.f, 14.5f),
              "SplitViewWhich=pose (as without it): the pose's position, tile position and eye stand 50 cm back along the view");
        check(near3(noded.transform + 7, 12.25f, 3.5f, 21.25f), "and the scene node keeps the near eye");
        std::array<float, 3> eye{}, forward{}, up{};
        check(camera::view(eye, forward, up) && near3(eye.data(), 12.f, 3.f, 22.f), "the view F.A.P.S reports is the near eye");

        auto from = logged.size();
        check(composes(filmed, true, 0), "the key alone keeps close characters: the flag is cleared");
        std::snprintf(text, sizeof text, "[lens] game+%llx: 1 call; camera %llx has F.A.P.S's view (aimed by a director",
                      static_cast<unsigned long long>(site), static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(&filmed)));
        check(saw(text, from), "the log names the composer's caller as game+RVA, the camera, and whose view it has");
        check(saw("(on the caller's stack); field of view 40.00, drawn through 40.00, near 0.200, far 100000, depth of field 1; hide flag 1 -> 0 (the game set it 1 time, "
                  "F.A.P.S cleared it 1)",
                  from),
              "and what the composer filled in, the flag before and after, and the counts");
        from = logged.size();
        check(composes(another, true, 1), "another camera is left alone");
        check(saw("is not the game's current camera", from) && saw("hide flag 1 -> 1", from),
              "and logged as not the game's current one, its flag untouched");
        from = logged.size();
        camera::prepare();
        std::snprintf(text, sizeof text,
                      "through the game's camera %llx; eye (12.00, 3.00, 22.00) looking (0.00, 0.00, 1.00), 3.00 m from the game's own",
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(&filmed)));
        check(saw("[lens] view: F.A.P.S's, aimed by a director", from) && saw(text, from),
              "once a second the log says who has the view, through which camera and where it is");
        check(saw("[split] 50 cm back for the pose (position and eye): the pose step was handed position (12.00, 3.00, 21.50) and eye "
                  "(12.00, 3.10, 21.50), the scene node (12.25, 3.50, 21.25)",
                  from),
              "and what the split view handed the game");

        // Changed while the game runs: taken up within a second or so.
        setKey(L"KeepCloseCharacters", L"0");
        setKey(L"SplitViewWhich", L"scene");
        keysTakeHold();
        check(camera::keepCloseStatus() == "off", "KeepCloseCharacters=0 switches keeping off again, live");
        frame();
        check(near3(posed.position, 12.f, 3.f, 22.f) && near3(posed.eye, 12.f, 3.1f, 22.f), "SplitViewWhich=scene: the pose keeps the near eye");
        check(near3(noded.transform + 7, 12.25f, 3.5f, 20.75f), "and the scene node stands 50 cm back");
        from = logged.size();
        check(composes(filmed, true, 1), "off by the key: the flag stays");
        check(saw("hide flag 1 -> 1", from), "and the log says it was left");
        camera::keepCloseCharacters(true);
        Sleep(250);
        from = logged.size();
        check(composes(filmed, true, 0), "Settings' own switch keeps them with the key at 0");
        check(saw("hide flag 1 -> 0", from), "a change in what became of the flag is logged without waiting the second out");
        from = logged.size();
        check(composes(filmed, true, 0), "the same again at once");
        check(!saw("[lens] game+", from), "is not logged again until a second has passed or something changes");
        camera::keepCloseCharacters(false);
        camera::fly({}, .016f);

        setKey(L"SplitViewWhich", L"position");
        keysTakeHold();
        frame();
        check(near3(posed.position, 12.f, 3.f, 21.5f) && near3(posed.tile, 7.f, 3.f, 14.5f) && near3(posed.eye, 12.f, 3.1f, 22.f),
              "SplitViewWhich=position: the pose's position stands back, its eye keeps the near eye");
        check(near3(noded.transform + 7, 12.25f, 3.5f, 21.25f), "and so does the scene node");
        check(saw("[lens] view: F.A.P.S's, flown by hand"), "the log says when the user has flown the view");

        setKey(L"SplitViewWhich", L"eye");
        keysTakeHold();
        frame();
        check(near3(posed.position, 12.f, 3.f, 22.f) && near3(posed.eye, 12.f, 3.1f, 21.5f),
              "SplitViewWhich=eye: the pose's eye stands back, its position stays");

        // KeepCloseCharacters=2: every camera the composer fills while F.A.P.S has the view - and none once it has not.
        setKey(L"SplitViewWhich", L"sideways");
        setKey(L"KeepCloseCharacters", L"2");
        keysTakeHold();
        check(saw("SplitViewWhich that is none of pose, position, eye, scene"), "a side that is none of the four is told");
        frame();
        check(composes(filmed, true, 0) && composes(another, true, 0),
              "KeepCloseCharacters=2: another camera's flag is cleared too while F.A.P.S has the view");
        cameraInUse = &another;
        check(composes(filmed, true, 1) && composes(another, true, 1), "but none while the game uses a camera F.A.P.S does not film through");
        cameraInUse = &filmed;
        camera::stop();
        check(composes(filmed, true, 1) && composes(another, true, 1), "and none once the game has its camera back");
        check(takeView(), "the free camera takes the view again");
        camera::aim({12.f, 3.f, 22.f}, {0.f, 0.f, 1.f}, {0.f, 1.f, 0.f});

        setKey(L"KeepCloseCharacters", L"0");
        setKey(L"LogLens", L"0");
        keysTakeHold();
        frame();
        check(near3(posed.position, 12.f, 3.f, 22.f) && near3(posed.eye, 12.f, 3.1f, 22.f) && near3(noded.transform + 7, 12.25f, 3.5f, 21.25f),
              "with a side that is none of the four, nothing is split");
        from = logged.size();
        check(composes(filmed, true, 1), "LogLens=0, keeping off: everything passes through");
        Sleep(1100);
        check(composes(filmed, true, 1), "a second later too");
        camera::prepare();
        check(!saw("[lens] game+", from) && !saw("[lens] view", from), "and nothing more is logged");
    } else if (mode == "characters") {
        // [Debug] LogCharacterHide=1: the bytes round +0x30 of each kind of character's record, read and never written.
        std::vector<Record*> records;
        auto* table = makeTable(records);
        records[0]->rest[0x30 - 8] = 1;  // Kliff's hides by camera overlap
        records[7]->rest[0x30 - 8] = 0;  // the innkeeper's does not
        records[9]->rest[0x30 - 8] = 1;
        std::vector<Record> before;
        for (const auto* record : records) before.push_back(*record);
        addPerson("Player", "Kliff", 1, 0);
        addPerson("Innkeeper", "NHW_Adult_Innkeeper", 5007, 7);
        addPerson("Innkeeper", "NHW_Adult_Innkeeper", 5007, 7);  // two of a kind
        addPerson("Stranger", "NHM_Adult_Stranger", 4242, 7);    // not the character their row says: nothing is told
        // First where the build's code gives the table's global.
        tableByCode = table;
        known.characterTable = rva(&tableByCode);
        camera::prepare();
        check(!saw("[hide]"), "without the key nothing is looked at");
        setKey(L"LogCharacterHide", L"1");
        keysTakeHold();
        check(saw("[hide] Player (Kliff, key 1): record ") && saw("\"_useHideCameraOverlap\" if this is the record the game's reader fills: 1."),
              "the player's record is told, its byte at +0x30 last");
        check(saw("[hide] Innkeeper (NHW_Adult_Innkeeper, key 5007): record ") && count("[hide] Innkeeper") == 1, "a kind of character is told once");
        check(saw("+0x18 to +0x37: 00 01 00 01 00 01 00 01 00 01 00 01 00 01 00 01 00 01 00 01 00 01 00 01 01 01 00 01 00 01 00 01; +0x30"),
              "with the bytes from +0x18 to +0x37 as they are");
        check(!saw("[hide] Stranger"), "someone whose record is not theirs is not told");
        // Then where it has to be found in the game's data, as on build 6b2386b5.
        known.characterTable = 0;
        tableByCode = nullptr;
        tableInData = table;
        addPerson("Guard", "NHM_Adult_Guard", 5009, 9);
        for (int i = 0; i < 80 && !saw("[hide] Guard"); ++i) {
            Sleep(100);
            camera::prepare();
        }
        char text[96]{};
        std::snprintf(text, sizeof text, "[hide] the character table's global is game+%llx.", static_cast<unsigned long long>(rva(&tableInData)));
        check(saw(text), "the table is found in the game's data by what it holds");
        check(saw("[hide] Guard (NHM_Adult_Guard, key 5009): record "), "and a kind of character first seen then is told");
        bool untouched = true;
        for (std::size_t i = 0; i < records.size(); ++i) untouched = untouched && std::memcmp(records[i], &before[i], sizeof(Record)) == 0;
        check(untouched, "nothing was written to any record");
    } else {
        std::printf("unknown mode %s\n", mode.c_str());
        return 2;
    }
    // Nothing of this run's keys is left for the next.
    DeleteFileW(config::shipped().c_str());
    std::printf("%s (%s): %s\n", "Close characters", mode.c_str(), failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}
