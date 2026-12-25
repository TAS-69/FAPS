// The Hold Hands example (FAPS Examples\Hold Hands) walking on F.A.P.S's own runtime: its Session and Follower, as they
// ship, handed an SDK table that calls F.A.P.S's real scene runtime (as api.cpp does) in a pretend game. The player
// takes an NPC by the hand, walks off, turns, and lets go; the partner follows on F.A.P.S's steps, hand in hand.
// holdhands_tests.exe <game folder> <animation>
#include "pretend_game.h"

#include "session.h"

#include <cstring>

namespace {
double steadyNow = 1000.;
double steadyClock() { return steadyNow; }

std::map<std::string, std::shared_ptr<const Pack>> library;
std::shared_ptr<const std::filesystem::path> packFolder;

template <std::size_t N> void put(char (&out)[N], const std::string& text) {
    std::memset(out, 0, N);
    std::memcpy(out, text.c_str(), (std::min)(text.size(), N - 1));
}

// ---- The SDK, as api.cpp answers it, on the scene runtime ----
int FAPS_CALL getState(FapsState* state) {
    if (!state || state->size < sizeof(FapsState)) return 0;
    triggers::describe(stage::status(), *state);
    return 1;
}
void* FAPS_CALL player() { return reinterpret_cast<void*>(playerActor()); }
void FAPS_CALL stop() { stage::close(); }
std::uint32_t FAPS_CALL nearby(float metres, FapsCharacter* out, std::uint32_t capacity) {
    std::uint32_t count = 0;
    Placement self;
    if (!readPlacement(playerActor(), self)) return 0;
    for (const auto& [actor, p] : people) {
        const float d = std::hypot(p.place.position[0] - self.position[0], p.place.position[2] - self.position[2]);
        if (!p.alive || d > metres || count >= capacity) continue;
        FapsCharacter c{};
        c.actor = reinterpret_cast<void*>(actor);
        put(c.id, p.id);
        put(c.name, p.id);
        c.distance = d;
        c.player = actor == playerActor();
        out[count++] = c;
    }
    return count;
}
int FAPS_CALL playPackEx(const char* name, void* const* actors, std::uint32_t count, const FapsPlayOptions* options) {
    const auto found = library.find(name ? name : "");
    if (found == library.end()) return 0;
    std::vector<stage::Cast> cast(found->second->roles.size());
    for (std::size_t i = 0; i < cast.size() && i < count; ++i) cast[i].actor = reinterpret_cast<std::uintptr_t>(actors[i]);
    stage::PlayFlags flags;
    if (options && options->size >= sizeof(FapsPlayOptions)) {
        flags.playerFree = (options->flags & FAPS_PLAY_PLAYER_FREE) != 0;
        flags.walkAlong = (options->flags & FAPS_PLAY_WALK_ALONG) != 0;
    }
    stage::open(found->second, packFolder, cast, flags);
    stage::play();
    return 1;
}
int FAPS_CALL goToSection(const char* name) { return name && stage::goToSection(name) ? 1 : 0; }
int FAPS_CALL setRate(double rate) { return stage::setRate(rate) ? 1 : 0; }
std::uint32_t FAPS_CALL holdCharacter(std::uint32_t role, const char* spot, void* actor, const char* actorSpot, float blendIn, float seconds,
                                      float strength, std::uint32_t flags) {
    return stage::holdFromOutside(static_cast<int>(role), spot ? spot : "", reinterpret_cast<std::uintptr_t>(actor), actorSpot ? actorSpot : "",
                                  blendIn, seconds, strength, (flags & FAPS_HOLD_REACH) != 0);
}
int FAPS_CALL castable(void* actor) { return stage::castable(reinterpret_cast<std::uintptr_t>(actor)); }
// As api.cpp's.
int FAPS_CALL characterPlace(void* actor, float place[3], float* yaw) {
    Vec3 at{};
    float turned = 0.f;
    if (!place || !actor || !stage::characterPlace(reinterpret_cast<std::uintptr_t>(actor), at, turned)) return 0;
    for (int i = 0; i < 3; ++i) place[i] = at[static_cast<std::size_t>(i)];
    if (yaw) *yaw = turned;
    return 1;
}
int FAPS_CALL stepCharacter(void* actor, const float place[3], float yaw) {
    return place && stage::stepCharacter(reinterpret_cast<std::uintptr_t>(actor), {place[0], place[1], place[2]}, yaw) ? 1 : 0;
}
int FAPS_CALL addFrameListener(FapsFrame callback, void* user) {
    return stage::addFrameListener(reinterpret_cast<stage::FrameListener>(callback), user) ? 1 : 0;
}
int FAPS_CALL removeFrameListener(FapsFrame callback, void* user) {
    return stage::removeFrameListener(reinterpret_cast<stage::FrameListener>(callback), user) ? 1 : 0;
}
std::uint32_t FAPS_CALL holdCount() { return static_cast<std::uint32_t>(stage::holds().size()); }
int FAPS_CALL holdInfo(std::uint32_t index, FapsHoldInfo* info) {
    if (!info || info->size < sizeof(FapsHoldInfo)) return 0;
    const auto all = stage::holds();
    if (index >= all.size()) return 0;
    const auto& h = all[index];
    *info = {};
    info->size = sizeof(FapsHoldInfo);
    info->id = h.id;
    info->added = h.live;
    info->holder_role = static_cast<std::uint32_t>(h.holderRole);
    info->held_role = static_cast<std::uint32_t>(h.heldRole);
    put(info->holder_spot, h.holderSpot);
    put(info->held_spot, h.heldSpot);
    put(info->label, h.label);
    info->share = h.share;
    info->gap = h.gap;
    return 1;
}
int FAPS_CALL releaseHold(std::uint32_t id, float blendOut) { return stage::releaseHold(id, blendOut) ? 1 : 0; }

void FAPS_CALL onFrame(void* user, float seconds) { static_cast<hh::Session*>(user)->frame(seconds); }
void FAPS_CALL onEvent(void* user, std::uint32_t event, std::uint32_t, const FapsState* state) { static_cast<hh::Session*>(user)->heard(event, state); }

std::vector<Matrix> posedLocals(const Person& p) {
    auto locals = p.build;
    if (!p.pose) return locals;
    const auto set = [&](int bone, const Quat& turn, const Vec3* place) {
        auto m = XMMatrixRotationQuaternion(q(turn));
        m.r[3] = place ? XMVectorSet((*place)[0], (*place)[1], (*place)[2], 1) : matrix(locals[bone]).r[3];
        locals[bone] = matrix(m);
    };
    if (!p.pose->jointsOnly) set(p.pose->fit.root, p.pose->fit.rootTurn, &p.pose->fit.rootPlace);
    for (const auto& joint : p.pose->fit.joints) set(joint.bone, joint.local, joint.placed ? &joint.place : nullptr);
    return locals;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    const auto index = archive::scan(argv[1], {".pab"}, [](std::string_view path) {
        return path == "character/model/1_pc/2_phw/phw_01.pab" || path == "character/model/1_pc/1_phm/phm_01.pab";
    });
    std::map<std::string, std::shared_ptr<const Binding>> bindings;
    for (const auto& [path, entry] : index) {
        std::string error;
        bindings[path] = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error);
    }
    const auto woman = bindings["character/model/1_pc/2_phw/phw_01.pab"], man = bindings["character/model/1_pc/1_phm/phm_01.pab"];
    check(woman && man, "the game's skeletons read");
    const auto file = importMotion(argv[2]);
    if (file.motions.empty() || !woman || !man) return 1;

    // The walking pack as the example's recipe lays it out: Idle, Walk, Brisk and Run, back to back, each going round.
    const auto folder = std::filesystem::temp_directory_path() / (L"faps-holdhands-test-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    std::filesystem::create_directories(folder / L"motions", ignored);
    auto still = std::make_shared<Motion>(*file.motions[0]);
    for (unsigned f = 1; f < still->frames; ++f) {
        std::copy_n(still->turns.begin(), still->columns, still->turns.begin() + std::ptrdiff_t(f) * still->columns);
        std::copy_n(still->places.begin(), int(sFingers), still->places.begin() + std::ptrdiff_t(f) * sFingers);
    }
    writeMotion(folder / L"motions" / L"walk.motion", *file.motions[0]);
    writeMotion(folder / L"motions" / L"idle.motion", *still);
    for (const char* name : {"Hold Hands (her walk)", "Hold Hands (his walk)"}) {
        Pack pack;
        pack.id = name;
        pack.name = name;
        pack.roles = {{"Partner"}};
        const char* sections[]{"Idle", "Walk", "Brisk", "Run"};
        for (int i = 0; i < 4; ++i) {
            Clip clip;
            clip.motion = i ? "walk.motion" : "idle.motion";
            clip.start = 2.f * static_cast<float>(i);
            clip.length = 2.f;
            clip.loop = true;
            clip.inPlace = true;
            pack.clips.push_back(clip);
            Section section;
            section.name = sections[i];
            section.start = 2.f * static_cast<float>(i);
            section.end = section.start + 2.f;
            section.mode = Section::Mode::loop;
            pack.sections.push_back(section);
        }
        pack.tidy();
        library[name] = std::make_shared<const Pack>(pack);
    }
    packFolder = std::make_shared<const std::filesystem::path>(folder);

    FapsApi api{};
    api.size = sizeof(FapsApi);
    api.version = 4;
    api.get_state = &getState;
    api.player = &player;
    api.stop = &stop;
    api.nearby = &nearby;
    api.go_to_section = &goToSection;
    api.hold_count = &holdCount;
    api.hold_info = &holdInfo;
    api.release_hold = &releaseHold;
    api.play_pack_ex = &playPackEx;
    api.set_rate = &setRate;
    api.hold_character = &holdCharacter;
    api.castable = &castable;
    api.character_place = &characterPlace;
    api.step_character = &stepCharacter;
    api.add_frame_listener = &addFrameListener;
    api.remove_frame_listener = &removeFrameListener;
    std::string why;
    check(hh::sdkUsable(&api, why), "Hold Hands finds every call it uses in F.A.P.S's SDK 4");

    stage::setClockForTests(&steadyClock);
    // The player stands as people do, arms down (the game's own pose of him here is the still moment of the walk).
    people.clear();
    people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
    people[1].id = "Player";
    {
        std::vector<stage::Cast> cast(1);
        cast[0].actor = 1;
        stage::open(library["Hold Hands (her walk)"], packFolder, cast);
        stage::play();
        for (int i = 0; i < 10; ++i) {
            steadyNow += 1. / 60.;
            stage::tick();
        }
        people[1].build = posedLocals(people[1]);
        stage::close();
        steadyNow += 1. / 60.;
        stage::tick();
        people[1].pose = nullptr;
    }
    people[2] = {{{.6f, 0, -1.4f}, {1, 1, 1}, yawed(2.6f)}, woman, build(*woman->rig, 1, 1, 1)};
    people[2].id = "NHW_Adult_Citizen_01";

    hh::Session session;
    session.attach(&api, hh::Settings{});
    session.setPacks(hh::PackChoice{"Hold Hands (her walk)"}, hh::PackChoice{"Hold Hands (his walk)"});
    stage::addFrameListener(reinterpret_cast<stage::FrameListener>(&onFrame), &session);
    triggers::listenEvents(&onEvent, &session, ~0u);

    float worstGap = 0.f, farthest = 0.f, nearest = 99.f;
    int framesHolding = 0;
    const auto frame = [&](float dx, float dz, float yaw, bool measure) {
        steadyNow += 1. / 60.;
        people[1].place.position[0] += dx / 60.f;
        people[1].place.position[2] += dz / 60.f;
        people[1].place.rotation = yawed(yaw);
        stage::tick();
        if (!measure) return;
        const float apart = flat(v(people[2].place.position) - v(people[1].place.position));
        farthest = (std::max)(farthest, apart);
        nearest = (std::min)(nearest, apart);
        for (const auto& h : stage::holds())
            if (h.holderRole == -1 && h.share >= .999f && h.gap == h.gap) {
                worstGap = (std::max)(worstGap, h.gap);
                ++framesHolding;
            }
    };

    std::puts("Taking her hand");
    session.picked(reinterpret_cast<void*>(2));
    int took = -1;
    for (int i = 0; i < 300 && took < 0; ++i) {
        frame(0, 0, 0, false);
        for (const auto& h : stage::holds())
            if (h.holderRole == -1 && h.share >= .999f) took = i;
    }
    std::printf("    hands joined %.2f s after she was picked; %s\n", took / 60.f, session.status().c_str());
    check(took > 0 && session.walking(), "the partner comes to their place and the hands join");
    const auto state = stage::status();
    check(state.open && state.flags.playerFree && state.flags.walkAlong, "F.A.P.S plays the walk leaving the player free, walking along");

    std::puts("Walking off at 1.4 m/s, then turning");
    bool reaching = false;
    for (int i = 0; i < 360; ++i) {
        frame(0, -1.4f, 0, i > 60);
        if (i == 120) reaching = people[1].pose != nullptr && people[1].pose->jointsOnly;
    }
    check(reaching, "the player's arm reaches back as they walk (only that arm is posed)");
    const std::string gait = stage::status().sectionName;
    for (int i = 0; i < 180; ++i) frame(-1.4f, 0, 1.5708f, i > 90);
    std::printf("    she kept %.2f to %.2f m from him; hands %.1f mm apart at most over %d frames held; walking as \"%s\"\n", nearest, farthest,
                worstGap * 1000.f, framesHolding, gait.c_str());
    check(session.walking(), "they're still walking hand in hand");
    check(gait == "Walk", "her walk is the Walk section at his pace");
    check(nearest > .3f && farthest < 1.8f, "she follows a step behind and never falls far back");
    check(framesHolding > 300 && worstGap < .005f, "the hands stay joined (within 5 mm) as they walk and turn");
    const int stepsWhileWalking = people[2].moves;
    check(stepsWhileWalking > 300, "she's carried along by F.A.P.S's steps");

    std::puts("Letting go");
    session.askLetGo();
    for (int i = 0; i < 90; ++i) frame(0, 0, 1.5708f, false);
    const auto where = people[2].place.position;
    for (int i = 0; i < 30; ++i) frame(0, 0, 1.5708f, false);
    check(!session.walking() && !stage::status().open, "the walk ends and the scene closes");
    check(people[1].pose == nullptr, "nothing of F.A.P.S's stays on the player");
    check(where == people[2].place.position && !people[2].held, "she stays where she was let go, her AI her own again");

    stage::removeFrameListener(reinterpret_cast<stage::FrameListener>(&onFrame), &session);
    std::filesystem::remove_all(folder, ignored);
    std::printf(failures ? "%d checks failed\n" : "Hold Hands checks passed\n", failures);
    return failures ? 1 : 0;
}
