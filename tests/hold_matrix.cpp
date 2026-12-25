// Every hold, every way round: the scene runtime with a pretend game, driven by a pretend clock, through every pair of
// body spots - one hold and two at once - with the follower standing, sitting, kneeling, bent over, leaning back and
// lying on their front, back and either side, turned four ways, while the leader's hand lifts, pulls, pushes or sweeps.
// Each frame is checked: the held parts stay together, nothing leaps, nothing breaks.
//
// hold_matrix.exe <game folder> <walk animation> [every]   (every: run 1 scenario in N, default 1)
#include "pretend_game.h"

#include <array>
#include <functional>
#include <string>

namespace {
double now = 0.;
double pretendClock() { return now; }

// ---- Poses, made from a source body's own rest stance -----------------------------------------------------------

int parentOf(int s) {
    switch (s) {
    case sPelvis: return -1;
    case sLClavicle: case sRClavicle: case sNeck: return sSpine2;
    case sLThigh: case sRThigh: return sPelvis;
    default: return s - 1;
    }
}

XMVECTOR arcOf(FXMVECTOR a, FXMVECTOR b) {
    const auto x = XMVector3Normalize(a), y = XMVector3Normalize(b);
    const float d = XMVectorGetX(XMVector3Dot(x, y));
    if (d > .99999f) return XMQuaternionIdentity();
    auto axis = XMVector3Cross(x, y);
    if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-10f) axis = XMVectorSet(0, 0, 1, 0);
    return XMQuaternionRotationAxis(XMVector3Normalize(axis), std::acos(std::clamp(d, -1.f, 1.f)));
}
XMVECTOR rx(float degrees) { return XMQuaternionRotationAxis(XMVectorSet(1, 0, 0, 0), XMConvertToRadians(degrees)); }
XMVECTOR rz(float degrees) { return XMQuaternionRotationAxis(XMVectorSet(0, 0, 1, 0), XMConvertToRadians(degrees)); }
// `a` in the body, then the body turned by `b`.
XMVECTOR then(FXMVECTOR a, FXMVECTOR b) { return XMQuaternionMultiply(a, b); }

using Turns = std::array<XMVECTOR, sFingers>;

// The reference stance: arms straight out, legs straight down, from the rest's own lengths.
std::array<XMVECTOR, sFingers> stanceOf(const Motion& m) {
    std::array<XMVECTOR, sFingers> p;
    for (int s = 0; s < sFingers; ++s) p[s] = v(m.rest[s]);
    for (int side = 0; side < 2; ++side) {
        const int arm = side ? sRUpperArm : sLUpperArm, leg = side ? sRThigh : sLThigh;
        const auto out = XMVectorSet(side ? -1.f : 1.f, 0, 0, 0), down = XMVectorSet(0, -1, 0, 0);
        const float upper = length(v(m.rest[arm + 1]) - v(m.rest[arm])), lower = length(v(m.rest[arm + 2]) - v(m.rest[arm + 1]));
        p[arm + 1] = p[arm] + out * upper;
        p[arm + 2] = p[arm + 1] + out * lower;
        const float thigh = length(v(m.rest[leg + 1]) - v(m.rest[leg])), shin = length(v(m.rest[leg + 2]) - v(m.rest[leg + 1]));
        p[leg + 1] = p[leg] + down * thigh;
        p[leg + 2] = p[leg + 1] + down * shin;
        p[leg + 3] = p[leg + 2] + (v(m.rest[leg + 3]) - v(m.rest[leg + 2]));
    }
    return p;
}

// A motion from a pose at each moment. `floor`: how high the lowest joint sits; below zero, as the stance has it.
std::shared_ptr<Motion> motionOf(const Motion& base, const char* name, float seconds, float floor,
                                 const std::function<void(float, Turns&)>& pose) {
    auto m = std::make_shared<Motion>(base);
    m->name = name;
    m->fps = 30.f;
    m->travels = false;
    m->yaw = 0.f;
    const auto stance = stanceOf(base);
    float stanceLow = 1e9f;
    for (int s = 0; s < sFingers; ++s) if (base.has[s]) stanceLow = (std::min)(stanceLow, XMVectorGetY(stance[s]));
    const int frames = static_cast<int>(seconds * m->fps) + 1;
    m->frames = static_cast<unsigned>(frames);
    m->turns.clear();
    m->places.clear();
    for (int f = 0; f < frames; ++f) {
        Turns turn;
        turn.fill(XMQuaternionIdentity());
        pose(f / m->fps, turn);
        std::array<XMVECTOR, sFingers> place;
        float low = 1e9f;
        for (int s = 0; s < sFingers; ++s) {
            const int parent = parentOf(s);
            place[s] = parent < 0 ? XMVector3Rotate(stance[sPelvis], turn[sPelvis])
                                  : place[parent] + XMVector3Rotate(stance[s] - stance[parent], turn[parent]);
            if (base.has[s]) low = (std::min)(low, XMVectorGetY(place[s]));
        }
        const float lift = (floor < 0.f ? stanceLow : floor) - low;
        for (int s = 0; s < sFingers; ++s) m->places.push_back(store(place[s] + XMVectorSet(0, lift, 0, 0)));
        for (int s = 0; s < sCount; ++s) {
            if (!base.has[s]) continue;
            const int from = s < sFingers ? s : (s < sFingers + 15 ? sLHand : sRHand);
            XMFLOAT4 q4;
            XMStoreFloat4(&q4, XMQuaternionNormalize(turn[from]));
            m->turns.push_back({q4.x, q4.y, q4.z, q4.w});
        }
    }
    return m;
}

void setLimb(Turns& t, int first, int count, FXMVECTOR turn) { for (int s = first; s < first + count; ++s) t[s] = turn; }
// Arms hanging, in the body's own axes.
void armsDown(Turns& t, FXMVECTOR body) {
    setLimb(t, sLUpperArm, 3, then(rz(-80.f), body));
    setLimb(t, sRUpperArm, 3, then(rz(80.f), body));
}
void wholeBody(Turns& t, FXMVECTOR body) { for (auto& q : t) q = body; }

struct PoseKind { const char* name; float floor; std::function<void(Turns&)> pose; };
std::vector<PoseKind> followerPoses() {
    return {
        {"standing", -1.f, [](Turns& t) { armsDown(t, XMQuaternionIdentity()); }},
        {"sitting", .1f, [](Turns& t) {
            armsDown(t, XMQuaternionIdentity());
            for (const int leg : {sLThigh, sRThigh}) setLimb(t, leg, 4, rx(90.f));
        }},
        {"kneeling", .07f, [](Turns& t) {
            armsDown(t, XMQuaternionIdentity());
            for (const int leg : {sLThigh, sRThigh}) setLimb(t, leg + 1, 3, rx(-90.f));
        }},
        {"bent over", -1.f, [](Turns& t) {
            for (const int s : {sSpine, sSpine1, sSpine2, sNeck, sHead, sLClavicle, sRClavicle}) t[s] = rx(-85.f);
            setLimb(t, sLUpperArm, 3, rz(-85.f));
            setLimb(t, sRUpperArm, 3, rz(85.f));
        }},
        {"leaning back", -1.f, [](Turns& t) {
            t[sSpine] = rx(15.f);
            t[sSpine1] = rx(30.f);
            for (const int s : {sSpine2, sNeck, sHead, sLClavicle, sRClavicle}) t[s] = rx(45.f);
            setLimb(t, sLUpperArm, 3, then(rz(-70.f), rx(40.f)));
            setLimb(t, sRUpperArm, 3, then(rz(70.f), rx(40.f)));
        }},
        {"lying face down", .09f, [](Turns& t) { wholeBody(t, rx(-90.f)); armsDown(t, rx(-90.f)); }},
        {"lying on the back", .09f, [](Turns& t) { wholeBody(t, rx(90.f)); armsDown(t, rx(90.f)); }},
        {"lying on the left side", .09f, [](Turns& t) { wholeBody(t, rz(-90.f)); armsDown(t, rz(-90.f)); }},
        {"lying on the right side", .09f, [](Turns& t) { wholeBody(t, rz(90.f)); armsDown(t, rz(90.f)); }},
    };
}

// The leader stands; their right hand (and, for two holds, the left as its mirror) travels from one way to another.
struct Path { const char* name; XMFLOAT3 from, to; };
const Path paths[]{
    {"lifts", {-.3f, -.8f, -.5f}, {-.2f, .9f, -.35f}},
    {"pulls in", {-.15f, -.1f, -1.f}, {-.55f, -.6f, -.2f}},
    {"pushes away", {-.3f, -.7f, -.35f}, {-.1f, .1f, -1.f}},
    {"sweeps across", {-.9f, -.2f, -.4f}, {.4f, -.1f, -.9f}},
};
constexpr float clipSeconds = 3.f;

std::shared_ptr<Motion> leaderMotion(const Motion& base, const Path& path, bool both, float seconds = clipSeconds) {
    return motionOf(base, path.name, seconds, -1.f, [&, seconds](float t, Turns& turn) {
        float u = std::clamp((t - .2f * seconds) / (.6f * seconds), 0.f, 1.f);
        u = u * u * (3.f - 2.f * u);
        const auto from = XMVector3Normalize(XMLoadFloat3(&path.from)), to = XMVector3Normalize(XMLoadFloat3(&path.to));
        const auto way = XMVector3Normalize(XMVectorLerp(from, to, u) + XMVectorSet(0, 0, -.2f * std::sin(u * XM_PI), 0));
        armsDown(turn, XMQuaternionIdentity());
        setLimb(turn, sRUpperArm, 3, arcOf(XMVectorSet(-1, 0, 0, 0), way));
        if (both) setLimb(turn, sLUpperArm, 3, arcOf(XMVectorSet(1, 0, 0, 0), XMVectorMultiply(way, XMVectorSet(-1, 1, 1, 0))));
    });
}

// Each bone's turn in the world, as drawn.
std::vector<XMVECTOR> drawnTurns(const Person& p) {
    auto locals = p.build;
    if (p.pose) {
        const auto set = [&](int bone, const Quat& turn, const Vec3* place) {
            auto m = XMMatrixRotationQuaternion(q(turn));
            m.r[3] = place ? XMVectorSet((*place)[0], (*place)[1], (*place)[2], 1) : matrix(locals[bone]).r[3];
            locals[bone] = matrix(m);
        };
        set(p.pose->fit.root, p.pose->fit.rootTurn, &p.pose->fit.rootPlace);
        for (const auto& joint : p.pose->fit.joints) set(joint.bone, joint.local, nullptr);
    }
    std::vector<XMMATRIX> model;
    std::vector<XMVECTOR> out;
    const auto& bones = p.binding->rig->bones;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        model.push_back(bones[i].parent < 0 ? matrix(locals[i]) : matrix(locals[i]) * model[bones[i].parent]);
        XMVECTOR scale, turn, place;
        XMMatrixDecompose(&scale, &turn, &place, model[i]);
        out.push_back(XMQuaternionMultiply(turn, q(p.place.rotation)));
    }
    return out;
}
// The bone a closed hand holds: the hand for a hand, the forearm's end for a wrist (the hand still bends at it), the
// shin's end for an ankle, the foot, the head, the neck.
int fusedBone(int spot) {
    switch (spot) {
    case spLHand: return sLHand;
    case spRHand: return sRHand;
    case spLWrist: return sLForearm;
    case spRWrist: return sRForearm;
    case spLFoot: return sLFoot;
    case spRFoot: return sRFoot;
    case spLAnkle: return sLCalf;
    case spRAnkle: return sRCalf;
    case spHead: return sHead;
    case spNeck: return sNeck;
    default: return -1;
    }
}

// ---- Scenarios ---------------------------------------------------------------------------------------------------

struct Scenario {
    int pose, yaw, path;
    std::vector<std::pair<int, int>> holds;  // leader spot, follower spot
};

struct Result {
    float worstGap = 0.f, worstJerk = 0.f, worstBlendJerk = 0.f, stretch = 0.f, spin = 0.f, overlap = 0.f, contorted = 0.f;
    // Her limbs, the worst of the run: a knee or elbow bent sideways or the wrong way, a thigh or upper arm twisted from
    // how her animation had it, a hip or shoulder past its range (as a share of it). Degrees but the range.
    float sideways = 0.f, over = 0.f, twist = 0.f, range = 0.f;
    std::string limbWorst;
    double limbAt = 0.;
    double gapAt = 0., jerkAt = 0.;
    std::string jerkPart;
    bool broken = false;
};

const struct { int who; int slot; const char* name; } watched[]{
    {1, sRHand, "his right hand"}, {1, sLHand, "his left hand"}, {1, sRForearm, "his right elbow"}, {1, sSpine2, "his chest"},
    {1, sHead, "his head"}, {1, sPelvis, "his hips"},
    {2, sLFoot, "her left foot"}, {2, sRFoot, "her right foot"}, {2, sLCalf, "her left knee"}, {2, sRCalf, "her right knee"},
    {2, sLHand, "her left hand"}, {2, sRHand, "her right hand"}, {2, sPelvis, "her hips"}, {2, sSpine2, "her chest"}, {2, sHead, "her head"},
};
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    const int every = argc > 3 ? (std::max)(1, _wtoi(argv[3])) : 1;
    // A scenario's number traces it frame by frame.
    const int only = argc > 4 ? _wtoi(argv[4]) : -1;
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
    const Motion& base = *file.motions[0];

    // The tour: a pack to watch in the game, a few of every kind one after another.
    if (argc > 4 && std::wstring(argv[3]) == L"tour") {
        constexpr float seconds = 4.f;
        const auto poses = followerPoses();
        const auto tourFolder = std::filesystem::temp_directory_path() / (L"faps-hold-tour-" + std::to_wstring(GetCurrentProcessId()));
        struct Gone {  // however it ends
            std::filesystem::path folder;
            void clear() const {
                std::error_code ignored;
                std::filesystem::remove_all(folder, ignored);
            }
            ~Gone() { clear(); }
        } const gone{tourFolder};
        gone.clear();
        std::vector<std::shared_ptr<Motion>> poseMotions, single, both;
        for (std::size_t i = 0; i < poses.size(); ++i) {
            poseMotions.push_back(motionOf(base, poses[i].name, seconds, poses[i].floor, [&](float, Turns& t) { poses[i].pose(t); }));
            writeMotion(tourFolder / L"motions" / (L"pose" + std::to_wstring(i) + L".motion"), *poseMotions.back());
        }
        for (std::size_t i = 0; i < std::size(paths); ++i) {
            single.push_back(leaderMotion(base, paths[i], false, seconds));
            both.push_back(leaderMotion(base, paths[i], true, seconds));
            writeMotion(tourFolder / L"motions" / (L"lead" + std::to_wstring(i) + L".motion"), *single.back());
            writeMotion(tourFolder / L"motions" / (L"both" + std::to_wstring(i) + L".motion"), *both.back());
        }
        struct Stop { int pose, yaw, path; std::vector<std::pair<int, int>> holds; };
        const Stop stops[]{
            {0, 0, 0, {{spRHand, spLWrist}}},          {0, 1, 1, {{spRHand, spRAnkle}}},
            {1, 0, 0, {{spRHand, spLWrist}}},          {1, 2, 1, {{spRHand, spRAnkle}}},
            {2, 0, 0, {{spRHand, spLUpperArm}}},       {2, 3, 3, {{spRHand, spNeck}}},
            {3, 0, 1, {{spRHand, spHips}}},            {3, 1, 0, {{spRHand, spRWrist}}},
            {4, 0, 2, {{spRHand, spChest}}},           {4, 2, 1, {{spRHand, spLHand}}},
            {5, 0, 0, {{spRHand, spLAnkle}}},          {5, 1, 0, {{spRHand, spRWrist}}},
            {6, 0, 0, {{spRHand, spLAnkle}}},          {6, 3, 1, {{spRHand, spHead}}},
            {7, 0, 0, {{spRHand, spRKnee}}},           {7, 1, 3, {{spRHand, spRUpperArm}}},
            {8, 0, 0, {{spRHand, spLFoot}}},           {8, 2, 2, {{spRHand, spLThigh}}},
            {0, 0, 0, {{spLHand, spRWrist}, {spRHand, spLWrist}}},
            {1, 0, 0, {{spLHand, spLAnkle}, {spRHand, spRAnkle}}},
            {5, 0, 0, {{spLHand, spLAnkle}, {spRHand, spRAnkle}}},
            {6, 0, 1, {{spLHand, spLWrist}, {spRHand, spRWrist}}},
            {2, 1, 0, {{spLHand, spNeck}, {spRHand, spHips}}},
            {3, 0, 1, {{spLHand, spLWrist}, {spRHand, spHips}}},
        };
        Pack tour;
        tour.id = "3f9b0c1d7e2a4c58a6d4e8f0b2c4d6e8";
        tour.name = "Hold tour";
        tour.about = "Every way of holding, one after another: standing, sitting, kneeling, bent over, leaning back and lying "
                     "on the front, the back and either side, turned four ways; one hold and two.";
        tour.roles = {{"Holder"}, {"Held"}};
        const auto spotAt = [&](const std::shared_ptr<const Binding>& binding, const Motion& motion, int spot) {
            Fit fit(binding);
            fit.measure(build(*binding->rig, 1, 1, 1));
            MotionSample sample;
            sampleMotion(motion, 0.f, sample);
            fit.solve(sample, motion.leg, motion.rest, {});
            return v(fit.spot(spot).centre);
        };
        float at = 0.f;
        for (const auto& stop : stops) {
            const bool two = stop.holds.size() > 1;
            const auto& lead = two ? *both[static_cast<std::size_t>(stop.path)] : *single[static_cast<std::size_t>(stop.path)];
            const float yaw = XMConvertToRadians(90.f * stop.yaw);
            const auto leaderAt = spotAt(man, lead, stop.holds[0].first);
            const auto followerAt = XMVector3Rotate(spotAt(woman, *poseMotions[static_cast<std::size_t>(stop.pose)], stop.holds[0].second),
                                                    XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), yaw));
            for (int role = 0; role < 2; ++role) {
                Clip clip;
                clip.role = role;
                clip.motion = role ? "pose" + std::to_string(stop.pose) + ".motion" : (two ? "both" : "lead") + std::to_string(stop.path) + ".motion";
                clip.name = role ? poses[static_cast<std::size_t>(stop.pose)].name : paths[stop.path].name;
                clip.start = at;
                clip.length = seconds;
                clip.blendIn = clip.blendOut = .35f;
                if (role) {
                    clip.x = XMVectorGetX(leaderAt) - XMVectorGetX(followerAt);
                    clip.z = XMVectorGetZ(leaderAt) - XMVectorGetZ(followerAt);
                    clip.yaw = 90.f * stop.yaw;
                }
                tour.clips.push_back(clip);
            }
            for (const auto& [a, b] : stop.holds) {
                Lock lock;
                lock.part = spotInfo(a).id;
                lock.otherPart = spotInfo(b).id;
                // Held to the end of its stop, letting go only as the next one begins.
                lock.start = at + .3f;
                lock.length = seconds - .3f;
                lock.blendIn = .5f;
                lock.blendOut = .25f;
                lock.spacing = .5f;
                lock.label = std::string(poses[static_cast<std::size_t>(stop.pose)].name) + ", " + spotInfo(b).label;
                tour.locks.push_back(lock);
            }
            // A face on each of them through the stop, a different one each time, so expressions show in the game too.
            {
                static const char* const faces[]{"happy", "mouth open", "fear", "smug", "pain", "sadness", "eyes closed", "embarrassed", "shout", "anger",
                                                 "worry", "calm"};
                const auto stopIndex = static_cast<std::size_t>(&stop - &stops[0]);
                for (int role = 0; role < 2; ++role) {
                    Expression face;
                    face.role = role;
                    face.face = faces[(stopIndex + static_cast<std::size_t>(role) * 5) % std::size(faces)];
                    face.start = at + .2f;
                    face.length = seconds - .4f;
                    face.fadeIn = .6f;
                    face.fadeOut = .5f;
                    face.play = role == 1 && stopIndex % 2 == 0;
                    tour.expressions.push_back(face);
                }
            }
            at += seconds;
        }
        tour.tidy();
        std::string error;
        if (!savePack(tourFolder, tour, error) || !exportPack(tourFolder, tour, argv[4], error)) {
            std::printf("the tour was not written: %s\n", error.c_str());
            return 1;
        }
        std::printf("tour: %zu stops, %.0f s, written\n", std::size(stops), at);
        // FAPS_TOUR_PLAY: the tour played through here as the game plays it, one stop after another, and each hold's
        // largest gap while fully on reported - what carries over from one stop to the next shows only so.
        if (std::getenv("FAPS_TOUR_PLAY")) {
            stage::setClockForTests(pretendClock);
            stage::setPartnerContacts(false);
            people.clear();
            // FAPS_TOUR_HIS and FAPS_TOUR_HERS: "legs,arms,trunk", each a multiple of the rig's own (body sliders and
            // body mods). FAPS_TOUR_LEGS alone still sets her legs.
            const auto parts = [](const char* name, float legs) {
                std::array<float, 3> out{legs, 1.f, 1.f};
                if (const char* text = std::getenv(name)) std::sscanf(text, "%f,%f,%f", &out[0], &out[1], &out[2]);
                return out;
            };
            const auto his = parts("FAPS_TOUR_HIS", 1.f);
            const auto hers = parts("FAPS_TOUR_HERS", std::getenv("FAPS_TOUR_LEGS") ? static_cast<float>(std::atof(std::getenv("FAPS_TOUR_LEGS"))) : 1.f);
            // FAPS_TOUR_WOMEN: both of them women's skeletons, as two witches are in the game.
            const auto holder = std::getenv("FAPS_TOUR_WOMEN") ? woman : man;
            people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, holder, build(*holder->rig, his[0], his[1], his[2])};
            people[2] = {{{.8f, 0, -.6f}, {1, 1, 1}, yawed(XM_PI)}, woman, build(*woman->rig, hers[0], hers[1], hers[2])};
            std::vector<stage::Cast> cast(2);
            cast[0].actor = 1;
            cast[1].actor = 2;
            // FAPS_TOUR_STUCK_TURN, FAPS_TOUR_STUCK_GAP: lower stuck thresholds, so holds the joints cannot quite close
            // count as stuck - a held body must be started again at most once for the same holds.
            if (const char* turn = std::getenv("FAPS_TOUR_STUCK_TURN")) stage::setSimulationSetting("StuckTurn", static_cast<float>(std::atof(turn)), false);
            if (const char* gap = std::getenv("FAPS_TOUR_STUCK_GAP")) stage::setSimulationSetting("StuckGap", static_cast<float>(std::atof(gap)), false);
            // FAPS_TOUR_SET: any settings by name, "Key=value;Key=value" (Advanced rotation limits and the rest).
            if (const char* set = std::getenv("FAPS_TOUR_SET")) {
                std::string all = set;
                for (std::size_t at = 0; at < all.size();) {
                    const auto end = (std::min)(all.find(';', at), all.size());
                    const auto item = all.substr(at, end - at);
                    const auto eq = item.find('=');
                    if (eq != std::string::npos && !stage::setSimulationSetting(item.substr(0, eq), static_cast<float>(std::atof(item.c_str() + eq + 1)), false))
                        std::printf("no setting %s\n", item.substr(0, eq).c_str());
                    at = end + 1;
                }
            }
            stuckRestarts = keptUnreachable = 0;
            stage::open(std::make_shared<const Pack>(tour), std::make_shared<const std::filesystem::path>(tourFolder), cast);
            stage::play();
            std::vector<float> worst(tour.locks.size(), 0.f), jump(tour.locks.size(), 0.f), last(tour.locks.size(), NAN);
            std::vector<int> jumps(tour.locks.size(), 0);  // frames its gap jumped over 2 cm
            for (int frame = 0; frame < static_cast<int>(at * 60.f) + 30 && !stage::status().finished; ++frame) {
                now += 1. / 60.;
                stage::tick();
                const double t = stage::status().time;
                const auto gaps = stage::status().lockGaps;
                for (std::size_t i = 0; i < gaps.size() && i < tour.locks.size(); ++i) {
                    const auto& lock = tour.locks[i];
                    if (!std::isfinite(gaps[i]) || t < lock.start + lock.blendIn || t > lock.start + lock.length - lock.blendOut) {
                        last[i] = NAN;
                        continue;
                    }
                    worst[i] = (std::max)(worst[i], std::abs(gaps[i]));
                    // How far its gap jumps from one frame to the next: a held body snapping back and forth.
                    if (std::isfinite(last[i])) {
                        jump[i] = (std::max)(jump[i], std::abs(gaps[i] - last[i]));
                        if (std::abs(gaps[i] - last[i]) > .02f) ++jumps[i];
                    }
                    last[i] = gaps[i];
                }
            }
            stage::close();
            stage::tick();
            int bad = 0;
            for (std::size_t i = 0; i < worst.size(); ++i) {
                const auto& lock = tour.locks[i];
                if (worst[i] > .01f) ++bad;
                std::printf("  stop at %3.0f s, hold %2zu (%s): worst gap %.1f mm, largest jump a frame %.1f mm, %d jumps over 2 cm%s\n", lock.start - .3f, i + 1, lock.label.c_str(),
                            worst[i] * 1000.f, jump[i] * 1000.f, jumps[i], worst[i] > .01f ? "  <-- apart" : "");
            }
            std::printf("tour played: %d of %zu holds apart while fully on; held body started again %d times for being stuck, %d holds kept as close as the joints allow\n",
                        bad, worst.size(), stuckRestarts, keptUnreachable);
            return bad ? 1 : 0;
        }
        return 0;
    }

    const auto folder = std::filesystem::temp_directory_path() / (L"faps-hold-matrix-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
    const auto poses = followerPoses();
    std::vector<std::shared_ptr<Motion>> poseMotions, leadSingle, leadDouble;
    for (std::size_t i = 0; i < poses.size(); ++i) {
        poseMotions.push_back(motionOf(base, poses[i].name, clipSeconds, poses[i].floor, [&](float, Turns& t) { poses[i].pose(t); }));
        writeMotion(folder / L"motions" / (L"pose" + std::to_wstring(i) + L".motion"), *poseMotions.back());
    }
    for (std::size_t i = 0; i < std::size(paths); ++i) {
        leadSingle.push_back(leaderMotion(base, paths[i], false));
        leadDouble.push_back(leaderMotion(base, paths[i], true));
        writeMotion(folder / L"motions" / (L"lead" + std::to_wstring(i) + L".motion"), *leadSingle.back());
        writeMotion(folder / L"motions" / (L"both" + std::to_wstring(i) + L".motion"), *leadDouble.back());
    }

    // Where a spot is at the start, on each body, model space: so the follower can be placed with the held part at the
    // leader's reach.
    const auto spotAtStart = [&](const std::shared_ptr<const Binding>& binding, const Motion& motion, int spot) {
        Fit fit(binding);
        fit.measure(build(*binding->rig, 1, 1, 1));
        MotionSample sample;
        sampleMotion(motion, 0.f, sample);
        fit.solve(sample, motion.leg, motion.rest, {});
        return v(fit.spot(spot).centre);
    };

    std::vector<Scenario> scenarios;
    // Every leader spot with every follower spot, one hold; the pose, turn and path change from one pair to the next.
    for (int a = 0; a < spCount; ++a)
        for (int b = 0; b < spCount; ++b)
            scenarios.push_back({(a * 7 + b * 3) % static_cast<int>(poses.size()), (a + b) % 4, (a * 3 + b) % 4, {{a, b}}});
    // A hand on every follower spot in every pose, every way round.
    for (int b = 0; b < spCount; ++b)
        for (int pose = 0; pose < static_cast<int>(poses.size()); ++pose)
            for (int yaw = 0; yaw < 4; ++yaw) scenarios.push_back({pose, yaw, (b + pose + yaw) % 4, {{spRHand, b}}});
    // Two holds at once: his left hand on one spot, his right on another, every pair.
    for (int b = 0; b < spCount; ++b)
        for (int c = 0; c < spCount; ++c)
            if (b != c) scenarios.push_back({(b * 5 + c) % static_cast<int>(poses.size()), (b + c * 3) % 4, (b + c) % 4, {{spLHand, b}, {spRHand, c}}});
    // FAPS_SCENARIO="pose,yaw,path,his_spot:her_spot,..." appends one scenario of one's own, last (as a tour's stop is).
    if (const char* own = std::getenv("FAPS_SCENARIO")) {
        Scenario s{};
        std::string text = own;
        std::vector<std::string> parts;
        for (std::size_t from = 0;;) {
            const auto comma = text.find(',', from);
            parts.push_back(text.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
            if (comma == std::string::npos) break;
            from = comma + 1;
        }
        if (parts.size() >= 4) {
            s.pose = std::atoi(parts[0].c_str());
            s.yaw = std::atoi(parts[1].c_str());
            s.path = std::atoi(parts[2].c_str());
            for (std::size_t i = 3; i < parts.size(); ++i) {
                const auto colon = parts[i].find(':');
                if (colon != std::string::npos) s.holds.push_back({spotIndex(parts[i].substr(0, colon)), spotIndex(parts[i].substr(colon + 1))});
            }
            scenarios.push_back(s);
            std::printf("own scenario is #%zu\n", scenarios.size() - 1);
        }
    }

    stage::setClockForTests(pretendClock);
    stage::setPartnerContacts(false);
    int run = 0, gapFailures = 0, jerkFailures = 0, limbFailures = 0, broken = 0;
    struct Bad { std::size_t index; Result result; };
    std::vector<float> contortions;
    std::vector<Bad> bad;
    const auto describe = [&](const Scenario& s) {
        std::string text = std::string(poses[s.pose].name) + ", turned " + std::to_string(s.yaw * 90) + ", his hand " + paths[s.path].name + ":";
        for (const auto& [a, b] : s.holds) text += std::string(" his ") + spotInfo(a).id + " holds her " + spotInfo(b).id + ";";
        return text;
    };
    for (std::size_t n = only >= 0 ? static_cast<std::size_t>(only) : 0; n < scenarios.size(); n += static_cast<std::size_t>(every)) {
        if (only >= 0 && n != static_cast<std::size_t>(only)) break;
        const auto& s = scenarios[n];
        const bool both = s.holds.size() > 1;
        const auto& lead = both ? *leadDouble[static_cast<std::size_t>(s.path)] : *leadSingle[static_cast<std::size_t>(s.path)];
        // The follower turned, and placed so the first held part starts at the leader's part.
        const float yaw = XMConvertToRadians(90.f * s.yaw);
        const auto leaderAt = spotAtStart(man, lead, s.holds[0].first);
        const auto followerAt = XMVector3Rotate(spotAtStart(woman, *poseMotions[static_cast<std::size_t>(s.pose)], s.holds[0].second),
                                                XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), yaw));
        const float x = XMVectorGetX(leaderAt) - XMVectorGetX(followerAt), z = XMVectorGetZ(leaderAt) - XMVectorGetZ(followerAt);
        Pack pack;
        pack.id = "matrix";
        pack.name = "Matrix";
        pack.roles = {{"Leader"}, {"Follower", x, z, 90.f * s.yaw}};
        for (int role = 0; role < 2; ++role) {
            Clip clip;
            clip.role = role;
            clip.motion = role ? "pose" + std::to_string(s.pose) + ".motion" : (both ? "both" : "lead") + std::to_string(s.path) + ".motion";
            clip.length = clipSeconds;
            clip.blendIn = clip.blendOut = 0.f;
            pack.clips.push_back(clip);
        }
        for (const auto& [a, b] : s.holds) {
            Lock lock;
            lock.part = spotInfo(a).id;
            lock.otherPart = spotInfo(b).id;
            lock.start = .2f;
            lock.length = 2.6f;
            lock.blendIn = lock.blendOut = .5f;
            lock.spacing = .5f;
            pack.locks.push_back(lock);
        }
        pack.tidy();
        people.clear();
        people[1] = {{{0, 0, 0}, {1, 1, 1}, yawed(0.f)}, man, build(*man->rig, 1, 1, 1)};
        people[2] = {{{x, 0, z}, {1, 1, 1}, yawed(yaw)}, woman, build(*woman->rig, 1, 1, 1)};
        std::vector<stage::Cast> cast(2);
        cast[0].actor = 1;
        cast[1].actor = 2;
        stage::open(std::make_shared<const Pack>(pack), std::make_shared<const std::filesystem::path>(folder), cast);
        stage::play();
        Result result;
        std::vector<XMVECTOR> last(std::size(watched)), velocity(std::size(watched), XMVectorZero());
        // The held spots as drawn: each body's drawn pose, put back on a body of its build.
        Fit drawnLeadFit(man), drawnFollowFit(woman);
        drawnLeadFit.measure(build(*man->rig, 1, 1, 1));
        drawnFollowFit.measure(build(*woman->rig, 1, 1, 1));
        XMVECTOR leadChest = XMVectorZero(), leadHips = XMVectorZero();
        bool leadSeen = false;
        std::array<Fit::LimbState, 4> limbStart{};
        std::vector<XMVECTOR> spinStart(s.holds.size());
        std::vector<bool> spinHave(s.holds.size(), false);
        const auto spotDrawn = [&](Fit& fit, const Person& who, int spot, float& radius) {
            fit.adopt(who.pose->fit);
            const auto ball = fit.spot(spot);
            radius = ball.radius;
            return XMVector3Rotate(v(ball.centre) * v(who.place.scale), q(who.place.rotation)) + v(who.place.position);
        };
        int seen = 0;
        for (int frame = 0; frame < static_cast<int>(clipSeconds * 30.f) - 2 && !stage::status().finished; ++frame) {
            now += 1. / 30.;
            stage::tick();
            if (!people[1].pose || !people[2].pose) continue;
            const double t = stage::status().time;
            const auto drawnLead = drawn(people[1]), drawnFollow = drawn(people[2]);
            for (std::size_t k = 0; k < std::size(watched); ++k) {
                const auto& who = people[static_cast<std::uintptr_t>(watched[k].who)];
                const auto at = (watched[k].who == 1 ? drawnLead : drawnFollow)[static_cast<std::size_t>(who.binding->bone[watched[k].slot])];
                if (!std::isfinite(XMVectorGetX(at)) || !std::isfinite(XMVectorGetY(at)) || !std::isfinite(XMVectorGetZ(at))) result.broken = true;
                if (seen >= 1) {
                    const auto moved = at - last[k];
                    if (seen >= 2) {
                        const float jerk = length(moved - velocity[k]);
                        // While a hold comes in or goes out the body moves to it or away, fast when it is far.
                        const bool blending = t < .75 || t > 2.25;
                        if (blending) result.worstBlendJerk = (std::max)(result.worstBlendJerk, jerk);
                        else if (jerk > result.worstJerk) {
                            result.worstJerk = jerk;
                            result.jerkAt = t;
                            result.jerkPart = watched[k].name;
                        }
                    }
                    velocity[k] = moved;
                }
                last[k] = at;
            }
            ++seen;
            if (only >= 0) {
                std::printf("  %.3f", t);
                for (std::size_t k = 0; k < std::size(watched); ++k) {
                    const auto& who = people[static_cast<std::uintptr_t>(watched[k].who)];
                    const auto at = (watched[k].who == 1 ? drawnLead : drawnFollow)[static_cast<std::size_t>(who.binding->bone[watched[k].slot])];
                    std::printf(" | %s %.2f %.2f %.2f", watched[k].name, XMVectorGetX(at), XMVectorGetY(at), XMVectorGetZ(at));
                }
                for (const float gap : stage::status().lockGaps) std::printf(" | gap %.0f mm", gap * 1000.f);
                for (const int slot : {sRThigh, sRCalf, sRFoot})
                    for (const auto& j : people[2].pose->fit.joints)
                        if (j.bone == people[2].binding->bone[slot]) std::printf(" | slot %d turn %.3f %.3f %.3f %.3f", slot, j.local[0], j.local[1], j.local[2], j.local[3]);
                std::printf("\n");
            }
            if (t > .75 && t < 2.25)
                for (std::size_t h = 0; h < s.holds.size(); ++h) {
                    float ra = 0.f, rb = 0.f;
                    const auto a = spotDrawn(drawnLeadFit, people[1], s.holds[h].first, ra);
                    const auto b = spotDrawn(drawnFollowFit, people[2], s.holds[h].second, rb);
                    result.stretch = (std::max)(result.stretch, std::abs(length(a - b) - ra - rb));
                    // A part held in a hand turns with the hand and no other way.
                    const int leadBone = s.holds[h].first == spLHand ? sLHand : s.holds[h].first == spRHand ? sRHand : -1;
                    const int heldBone = fusedBone(s.holds[h].second);
                    if (leadBone >= 0 && heldBone >= 0) {
                        const auto hTurn = drawnTurns(people[1])[static_cast<std::size_t>(people[1].binding->bone[leadBone])];
                        const auto bTurn = drawnTurns(people[2])[static_cast<std::size_t>(people[2].binding->bone[heldBone])];
                        const auto rel = XMQuaternionMultiply(bTurn, XMQuaternionInverse(hTurn));
                        if (!spinHave[h]) {
                            spinStart[h] = rel;
                            spinHave[h] = true;
                        } else {
                            const float dot = std::abs(XMVectorGetX(XMQuaternionDot(XMQuaternionNormalize(rel), XMQuaternionNormalize(spinStart[h]))));
                            result.spin = (std::max)(result.spin, 2.f * std::acos(std::clamp(dot, 0.f, 1.f)));
                            if (only >= 0) std::printf("    spin %.3f hold %zu: %.1f deg\n", t, h, XMConvertToDegrees(2.f * std::acos(std::clamp(dot, 0.f, 1.f))));
                        }
                    }
                }
            // Her limbs, every frame: as her animation has them before the holds, and then against that.
            {
                drawnFollowFit.adopt(people[2].pose->fit);
                static const char* const limbNames[4] = {"left arm", "right arm", "left leg", "right leg"};
                for (int limb = 0; limb < 4; ++limb) {
                    const auto state = drawnFollowFit.limbState(limb);
                    if (!state.have) continue;
                    // Before the holds begin (at 0.2 s), as her animation has them.
                    if (t < .15) {
                        limbStart[static_cast<std::size_t>(limb)] = state;
                        continue;
                    }
                    static const bool limbTrace = std::getenv("FAPS_LIMB_TRACE") != nullptr;
                    if (limbTrace && only >= 0)
                        std::printf("    limb %.3f %-9s range %.2f bend %.0f sideways %.0f over %.0f twisted %.0f\n", t, limbNames[limb], state.range, state.bend,
                                    state.sideways, state.over, Fit::twistFrom(state, limbStart[static_cast<std::size_t>(limb)]));
                    const auto& was = limbStart[static_cast<std::size_t>(limb)];
                    const float turned = std::abs(Fit::twistFrom(state, was));
                    // Knees only: an elbow's hinge axes are not known well enough from the rig's reference stance to judge.
                    const bool leg = limb >= 2;
                    const float sideways = leg ? (std::max)(0.f, state.sideways - was.sideways) : 0.f, over = leg ? (std::max)(0.f, state.over - was.over) : 0.f;
                    const float score = (std::max)({sideways / 25.f, over / 15.f, turned / 50.f, state.range / 1.3f});
                    const float worst = (std::max)({result.sideways / 25.f, result.over / 15.f, result.twist / 50.f, result.range / 1.3f});
                    result.sideways = (std::max)(result.sideways, sideways);
                    result.over = (std::max)(result.over, over);
                    result.twist = (std::max)(result.twist, turned);
                    result.range = (std::max)(result.range, state.range);
                    if (score > worst) {
                        result.limbWorst = limbNames[limb];
                        result.limbAt = t;
                    }
                }
            }
            // The holder's trunk stays as their animation has it: it neither bends nor moves for the hold.
            {
                const auto chest = drawnLead[static_cast<std::size_t>(people[1].binding->bone[sSpine2])];
                const auto hips = drawnLead[static_cast<std::size_t>(people[1].binding->bone[sPelvis])];
                if (!leadSeen && t < .15) {
                    leadChest = chest;
                    leadHips = hips;
                    leadSeen = true;
                } else if (leadSeen)
                    result.contorted = (std::max)(result.contorted, (std::max)(length(chest - leadChest), length(hips - leadHips)));
            }
            // The two trunks never pass through each other.
            if (t > .75 && t < 2.25) {
                const auto trunk = [&](const std::vector<XMVECTOR>& d, const Person& p, XMVECTOR& a, XMVECTOR& b) {
                    a = d[static_cast<std::size_t>(p.binding->bone[sPelvis])];
                    b = d[static_cast<std::size_t>(p.binding->bone[sHead])];
                };
                XMVECTOR la, lb, fa, fb;
                trunk(drawnLead, people[1], la, lb);
                trunk(drawnFollow, people[2], fa, fb);
                float closest = 1e9f;
                for (int k = 0; k <= 10; ++k)
                    for (int m = 0; m <= 10; ++m)
                        closest = (std::min)(closest, length(XMVectorLerp(la, lb, k / 10.f) - XMVectorLerp(fa, fb, m / 10.f)));
                result.overlap = (std::max)(result.overlap, .2f - closest);
            }
            // While every hold is fully on, the held parts stay together.
            if (t > .75 && t < 2.25)
                for (const float gap : stage::status().lockGaps)
                    if (std::isfinite(gap) && std::abs(gap) > result.worstGap) {
                        result.worstGap = std::abs(gap);
                        result.gapAt = t;
                    }
        }
        stage::close();
        stage::tick();
        ++run;
        const bool gapBad = result.worstGap > .006f || result.stretch > .01f || result.spin > .05f || result.overlap > .03f, jerkBad = result.worstJerk > .03f || result.worstBlendJerk > .08f;
        const bool limbBad = result.sideways > 25.f || result.over > 15.f || result.twist > 50.f || result.range > 1.3f;
        gapFailures += gapBad;
        jerkFailures += jerkBad;
        limbFailures += limbBad;
        broken += result.broken;
        if (gapBad || jerkBad || limbBad || result.broken) bad.push_back({n, result});
        contortions.push_back(result.contorted);
    }
    std::printf("hold matrix: %d scenarios (%zu in all), %d with held parts apart, %d with a jerk, %d with a limb turned as no body turns, %d broken\n",
                run, scenarios.size(), gapFailures, jerkFailures, limbFailures, broken);
    if (!contortions.empty()) {
        std::sort(contortions.begin(), contortions.end());
        std::printf("  the holder's chest or hips moved for the hold: half the runs under %.0f mm, 95%% under %.0f mm, at most %.0f mm\n",
                    contortions[contortions.size() / 2] * 1000.f, contortions[contortions.size() * 95 / 100] * 1000.f, contortions.back() * 1000.f);
    }
    std::sort(bad.begin(), bad.end(), [](const Bad& a, const Bad& b) {
        return (std::max)(a.result.worstGap * 5.f, a.result.worstJerk) > (std::max)(b.result.worstGap * 5.f, b.result.worstJerk);
    });
    int singleBad = 0, singleRun = 0;
    for (std::size_t n = 0; n < scenarios.size(); n += static_cast<std::size_t>(every)) singleRun += scenarios[n].holds.size() == 1;
    for (const auto& b : bad) singleBad += scenarios[b.index].holds.size() == 1;
    std::printf("  one hold: %d of %d fail; two holds: %d of %d fail\n", singleBad, singleRun, static_cast<int>(bad.size()) - singleBad, run - singleRun);
    // The worst of each kind first.
    std::stable_partition(bad.begin(), bad.end(), [&](const Bad& b) { return scenarios[b.index].holds.size() == 1; });
    const auto allBad = bad;
    // FAPS_ONLY_FUSED lists only holds where every hand holds a part it closes on.
    if (std::getenv("FAPS_ONLY_FUSED"))
        bad.erase(std::remove_if(bad.begin(), bad.end(), [&](const Bad& b) {
            for (const auto& [a, c] : scenarios[b.index].holds)
                if ((a != spLHand && a != spRHand) || fusedBone(c) < 0) return true;
            return false;
        }), bad.end());
    if (std::getenv("FAPS_ONLY_TWO"))
        bad.erase(std::remove_if(bad.begin(), bad.end(), [&](const Bad& b) { return scenarios[b.index].holds.size() < 2; }), bad.end());
    for (std::size_t i = 0; i < bad.size() && i < 40; ++i) {
        const auto& r = bad[i].result;
        std::printf("  #%zu %s\n      apart %.0f mm at %.2f s, drawn surfaces apart %.0f mm, spun %.0f deg in the hand, trunks %.0f mm too close, jerk %.0f mm (%s) at %.2f s, %.0f mm while blending%s\n",
                    bad[i].index, describe(scenarios[bad[i].index]).c_str(), r.worstGap * 1000.f, r.gapAt, r.stretch * 1000.f, r.spin * 57.3f, (std::max)(0.f, r.overlap) * 1000.f, r.worstJerk * 1000.f,
                    r.jerkPart.c_str(), r.jerkAt, r.worstBlendJerk * 1000.f, r.broken ? ", BROKEN" : "");
        std::printf("      her limbs at worst: bent sideways %.0f deg, the wrong way %.0f deg, twisted %.0f deg, range %.2f (%s at %.2f s)\n", r.sideways, r.over,
                    r.twist, r.range, r.limbWorst.c_str(), r.limbAt);
    }
    // A summary by follower pose and by spot, so a pattern shows.
    std::map<std::string, int> byPose, bySpot;
    for (const auto& b : bad) {
        const auto& s = scenarios[b.index];
        ++byPose[poses[s.pose].name];
        for (const auto& [a, c] : s.holds) ++bySpot[std::string(spotInfo(c).id)];
    }
    // By kind of hold: a hand fused to a hand, wrist, foot, ankle, head or neck; a hand resting on the body; anything else.
    {
        struct Count { int runs = 0, apart = 0, spin = 0, overlap = 0, jerk = 0, held = 0, limbs = 0; float contorted = 0.f; };
        std::map<std::string, Count> kinds;
        const auto kindOf = [&](const Scenario& sc) {
            std::string kind = "fused";
            for (const auto& [a, b] : sc.holds) {
                const bool hand = a == spLHand || a == spRHand;
                if (!hand) return std::string("not a hand");
                if (fusedBone(b) < 0) kind = "hand on body";
            }
            return kind;
        };
        for (std::size_t n = 0; n < scenarios.size(); n += static_cast<std::size_t>(every)) ++kinds[kindOf(scenarios[n]) + (scenarios[n].holds.size() > 1 ? ", two" : ", one")].runs;
        for (const auto& b : allBad) {
            auto& k = kinds[kindOf(scenarios[b.index]) + (scenarios[b.index].holds.size() > 1 ? ", two" : ", one")];
            k.apart += b.result.worstGap > .006f || b.result.stretch > .01f;
            k.spin += b.result.spin > .05f;
            k.overlap += b.result.overlap > .03f;
            k.held += b.result.worstJerk > .03f;
            k.jerk += b.result.worstBlendJerk > .08f;
            k.limbs += b.result.sideways > 25.f || b.result.over > 15.f || b.result.twist > 50.f || b.result.range > 1.3f;
        }
        for (const auto& [name, k] : kinds)
            std::printf("  %-22s %4d runs: apart %d, spun %d, trunks too close %d, jerk while held %d, jerk while blending %d, limbs turned as no body turns %d\n",
                        name.c_str(), k.runs, k.apart, k.spin, k.overlap, k.held, k.jerk, k.limbs);
    }
    {
        int sideways = 0, over = 0, twist = 0, range = 0;
        for (const auto& b : allBad) {
            sideways += b.result.sideways > 25.f;
            over += b.result.over > 15.f;
            twist += b.result.twist > 50.f;
            range += b.result.range > 1.3f;
        }
        std::printf("  limbs: a knee or elbow bent sideways %d, the wrong way %d; a thigh or upper arm twisted %d; a hip or shoulder past its range %d\n",
                    sideways, over, twist, range);
    }
    std::printf("  failing by pose:");
    for (const auto& [name, count] : byPose) std::printf(" %s %d;", name.c_str(), count);
    std::printf("\n  failing by held spot:");
    for (const auto& [name, count] : bySpot) std::printf(" %s %d;", name.c_str(), count);
    std::printf("\n");
    check(bad.empty(), "every hold holds, smoothly");
    if (failures) std::printf("%d checks failed\n", failures);
    std::filesystem::remove_all(folder, ignored);
    return failures ? 1 : 0;
}
