#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "stage.h"

#include "actions.h"
#include "addresses.h"
#include "config.h"
#include "objects.h"
#include "pose.h"
#include "sound.h"
#include "triggers.h"
#include "../core/archive.h"
#include "../core/cast.h"
#include "../core/children.h"
#include "../core/lang.h"
#include "../core/mmd.h"
#include "../core/motion.h"
#include "../core/sim.h"
#include "../core/tuning.h"
#include "../overlay/core/log.h"

#include <DirectXMath.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <thread>

namespace faps::stage {
namespace {
using namespace DirectX;

double (*testClock)() = nullptr;

double clockSeconds() {
    if (testClock) return testClock();
    static const double frequency = [] {
        LARGE_INTEGER v;
        QueryPerformanceFrequency(&v);
        return double(v.QuadPart);
    }();
    LARGE_INTEGER v;
    QueryPerformanceCounter(&v);
    return double(v.QuadPart) / frequency;
}

// Milliseconds for the waits kept in real time (a mark taken, a move sent again, a character lost a moment): the
// system's, or the tests' clock when they set one. Mixed with the system's, a test's steady frames met waits that
// lasted however long the machine's sleeps did that day, and the same test came out differently from hour to hour.
std::uint64_t ticks() {
    if (testClock) return 1000000 + static_cast<std::uint64_t>((std::max)(0., testClock()) * 1000.);
    return GetTickCount64();
}

XMVECTOR load(const Quat& q) { return XMVectorSet(q[0], q[1], q[2], q[3]); }
XMVECTOR load(const Vec3& v) { return XMVectorSet(v[0], v[1], v[2], 0.f); }
Quat storeQuat(FXMVECTOR q) {
    XMFLOAT4 v;
    XMStoreFloat4(&v, XMQuaternionNormalize(q));
    return {v.x, v.y, v.z, v.w};
}
Vec3 storeVec(FXMVECTOR q) {
    XMFLOAT3 v;
    XMStoreFloat3(&v, q);
    return {v.x, v.y, v.z};
}

// An action of a pack's, or one asked for from outside a scene, on its way to the game's thread.
struct Due {
    std::string action, value, extra;
    std::uintptr_t actor = 0;
    bool restore = false;
    std::uint64_t since = 0;  // when it was asked for (runNow)
};

struct Spot { float x, z, yaw; };  // scene space

struct Performer {
    Cast cast;
    // Whether they may be cast at all (castable), found out before anything is done with them: 1 the player or a grown
    // person, 0 never (`child` then), -1 not known yet - till it is they are neither held, moved, undressed nor posed.
    int grown = -1;
    std::vector<Due> owed;  // what the pack has had done to them meanwhile: done once they are seen to be (seenGrown)
    // Their animation begins away from where they stand (standingSpot): drawn where it has them from the first frame, only
    // the pose blending in, till it first has them whole.
    bool cutIn = false;
    // Whose own face clips the character has (Damiane's and Kliff's), or empty for their family's; and for which actor.
    std::string ownFaces;
    std::uintptr_t ownFacesOf = 0;
    std::shared_ptr<const Binding> binding;
    std::unique_ptr<Fit> fit;
    int measureIn = 0;
    // Which measuring of a body theirs is, counted over everyone's (0: not measured): what was worked out for a cast
    // (an MMD camera's automatic correction) looks at their build again once this is another.
    unsigned measuredAs = 0;
    std::string refused;  // why the build was last refused, as logged
    bool child = false;   // no one to cast (castable): never posed, held, moved or undressed, whoever chose them
    // Where their part has them stand (standingSpot), and where that is in the world: they were moved there at the start,
    // and it is watched that the game keeps them there.
    std::optional<Spot> stand;
    // What that was worked out from. It is their whole part looked through, and somebody the game has yet to bring is asked
    // about in every frame: a cast of six waited for was that five times over in each.
    struct StandsBy {
        const Pack* pack = nullptr;
        std::uintptr_t actor = 0;
        bool first = false;
        float x = 0.f, z = 0.f, yaw = 0.f, leg = 0.f, scale = 0.f;
        bool operator==(const StandsBy& o) const {
            return pack == o.pack && actor == o.actor && first == o.first && x == o.x && z == o.z && yaw == o.yaw && leg == o.leg && scale == o.scale;
        }
    } standsBy;
    Vec3 markSpot{};
    float markYaw = 0.f;
    unsigned long long markAt = 0;     // last moved there; 0 once they are there, or given up on
    unsigned long long markSince = 0;  // first moved there
    bool markReached = false;          // drawn there: the scene need not wait, though they are watched a moment longer
    float markOff = -1.f;              // how far from it the game draws them, as last read; -1 when it cannot be read
    int markTries = 0;
    bool markDrawn = false;            // the game has drawn them, somewhere, since they were moved
    // One who walks on though held (keepHeld): when they were last looked at and where they were then, how many looks in a
    // row they had gone on, and how often they were held again and brought back.
    struct Stray {
        unsigned long long at = 0;
        Vec3 from{};
        int steps = 0, holds = 0, moves = 0;
    } stray;
    unsigned long long setAsideSince = 0;  // first found near the scene but not drawn by the game: moved once, a moment later
    RoleSample sample;
    bool sampled = false;
    Placement home;        // where they stood before the scene
    bool moved = false, held = false;
    Fit::Output shown, from;  // last output, and the one a jump blends from
    Fit::Output blendFirst;   // the blend's first frame: the way round each joint turns from `from`, kept for the blend
    bool hasShown = false;
    bool everShown = false;  // `shown` holds a pose from this scene, even while nothing plays on them now
    unsigned long long driftAt = 0;  // dev: when their drift from the mark was last logged, and where they were drawn then
    Vec3 driftFrom{};
    SeamCarry carry;         // over the seams of the player's own Loop
    float mild = 0.f;        // how far in their mild face is, 0 to 1: the player's, for one the scene gives none (faceOf)
    double blendFrom = -1.;
    float blendSeconds = .3f, blendEase = 1.f;  // the blend under way: how long, and its curve
    // Exact alignment turned on or off in play (turnedOver): since when, how far the pose they were last seen in lay
    // from the plain animation of that moment, each joint and the hips, the plain animation of this one, and which way
    // round each joint goes over.
    struct Turned {
        double since = -1.;
        Fit::Output off, plain;
        std::vector<XMFLOAT4> ways;
    } turned;
    std::uint64_t lostAt = 0, waitingSince = 0;
    float nearX = 0.f, nearZ = 0.f;  // How far this character has come to meet a shorter reach, scene metres.
    float lockX = 0.f, lockZ = 0.f;  // How far locks have brought them, scene metres.
    bool walked = false;   // stayed where the animation ended: not taken back home
    std::array<bool, 2> lockedArm{};  // An arm a lock drives this moment, which partners' contacts leave alone.
    Fit::Output unlocked;   // this moment's pose before any hold took it over
    std::array<Fit::LimbState, 4> animLimbs{};  // diagnostics: its limbs as the animation alone has them this frame
    float lockShare = 0.f;  // how far this moment's holds have it, 0 to 1
    // Last frame's held pose and the animated pose under it: this frame's holds start from there, so they go on from
    // where they were instead of finding a new answer - a knee bent the other way, a body on the other side - each frame.
    Fit::Output heldBefore, unlockedBefore;
    // The frame before that, so a start that swings one way and back on alternate frames is evened out.
    Fit::Output heldEarlier, unlockedEarlier;
    // What the holds do to each joint, on a spring: the held pose eases from one frame's answer to the next and never
    // jumps; a last exact pass then closes what the easing left, so the hold stays welded.
    struct Smooth {
        bool have = false;
        double at = 0.;
        std::vector<XMFLOAT3> turn, spin;
        XMFLOAT3 rootTurn{}, rootSpin{}, move{}, speed{};
    } smooth;
    // Its weight: how far its holds have lifted the lowest of it off where the animation has it on the floor (last
    // frame), and its body swinging about the pivot its holds hang it from, on a lightly damped spring - it sways.
    float animLowest = 0.f, lift = 0.f;
    struct Hang {
        bool have = false;
        double at = 0.;
        XMFLOAT3 turn{}, spin{};
    } hang;
    // The simulated skeleton (core/sim.h): this character's body there while holds join them to others, the fit it was
    // built from, and whether this frame's pose - and last frame's - is the simulated body's.
    SimBody sim;
    const Fit* simFit = nullptr;
    bool simulated = false, wasSimulated = false;
    float simLetGo = 0.f;  // seconds since its last hold let go of it, while it falls or comes back to its animation
    float simDrift = 0.f;  // how far the simulated body is from its animation (its furthest joint), metres
    int simStuck = 0;      // frames running its holds, fully on, have been left apart or its grips turned
    // The holds (by number) fully on when its body last started again for being stuck. While those same holds stay on,
    // it is not started again: a hold its joints cannot close at all is left as close as they let it come, rather than
    // the body snapping back to its animation every few frames.
    std::vector<std::size_t> simRestartedFor;
    bool simToldUnreachable = false;
    // A walk-along scene's role (PlayFlags::walkAlong): where the game has them this frame in the scene's space, facing,
    // and the height of the ground under them; and where they were stepped to this frame (stepCharacter), drawn there.
    bool walk = false;
    float walkX = 0.f, walkZ = 0.f, walkYaw = 0.f, walkY = 0.f;
    bool stepped = false;
    Vec3 stepPlace{};
    float stepYaw = 0.f;
    unsigned stepFrame = 0;
    Vec3 stepBefore{};  // the step before that, to see whether the game took it
    unsigned stepFrameBefore = 0;
    float outsideShare = 0.f;  // how far a hold from outside the scene has them this frame
    // A first-person view through their eyes (povHead): where the eye point sits from the head joint, in the head's own
    // axes at rest (a model's), metres at the size the rig is made - measured once for the skeleton they have.
    const Binding* eyeOf = nullptr;
    Vec3 eyeFromHead{};
    bool eyeballs = false;  // from the rig's two eyeball joints; false: the Fit's head ball stands in
    float drawnSize = 1.f;  // the size the game last drew them at, kept for a frame their place can't be read in
    // Their head as drawn, as such a view has seen it recorded (povHead), by the scene's clock in seconds: whose it
    // was, and the frame of the recording last seen; when a view last asked, when a new recording was last seen, and
    // since when new ones have come without a gap; whether the drawn head was served last time, and whether it has
    // gone stale since it was.
    std::uintptr_t povOf = 0;
    unsigned povFrame = 0;
    double povAsked = -1e9, povRecorded = -1e9, povSteady = -1e9;
    bool povServed = false, povLapsed = false;
    // How often their head has been put elsewhere at once (a scrub, a stage going round as its pack has it or moved on
    // from, the pack starting again): a view riding it takes each as a cut. Not a seam the player's Loop carries them
    // over, which their head goes over as it moves anyway.
    unsigned viewCuts = 0;
    // How many of those their pose last made was made after (a scrub is asked between two frames, and posed in the
    // next), and the game's frame the first pose after the last of them was made in: a head drawn in that frame or
    // later, or the scene's own pose from then on, is of the moment the clock was put to.
    unsigned viewPosed = 0, viewPosedFrame = 0;
};

struct Scene {
    std::shared_ptr<const Pack> pack;      // as it plays: its kind's settings on (core/tuning.h)
    std::shared_ptr<const Pack> original;  // as it came, for those settings changing while it plays
    std::shared_ptr<const std::filesystem::path> folder;
    Motions motions;
    Timeline timeline;
    std::vector<Performer> people;
    bool anchored = false;
    bool begun = false;  // the clock has started: it waited for everyone to be laid out and on their marks
    Vec3 anchor{};
    float anchorYaw = 0.f;
    double last = 0.;
    bool scrubbed = false;
    std::map<std::size_t, bool> sounding;
    // Each sound's voice, by its place in the pack: 1000 + that place as the scene opens. An edit that takes out or puts
    // back a block before a sound moves it in the list; it keeps its voice (carryVoices), so a song playing on is not cut.
    std::vector<std::uint64_t> voices;
    std::uint64_t nextVoice = 1000;  // the next voice for a sound an edit adds
    // Where each sound playing through its laps was in its file when the scene paused: it carries on from there.
    std::map<std::size_t, double> resumeAt;
    // The sounds played through to their end since the clock was last put anywhere by hand (a seek, a start partway):
    // a lap-patterned one is not started again, midway, on the stages after its own (dueOnLap).
    std::set<std::size_t> playedOut;
    // Heard while the playhead is dragged (scrub): a moment of what sounds where it was last put. By the clock's seconds,
    // the soonest the next may start, and when this one stops.
    bool grainDue = false;
    double grainNext = 0., grainEnds = 0.;
    std::string message;
    float sharedScale = 1.f;
    // The pack's MMD cameras by file.
    std::map<std::string, MmdCameraTrack> cameras;
    // MMD's ground against each motion's own floor (core/mmd.h, mmdGroundOf), found once for a motion and kept.
    std::map<const Motion*, float> cameraGrounds;
    unsigned serial = 0, triggers = 0;
    // How often the clock has been put elsewhere at once (a scrub, a stage going round or moved on from, the pack
    // starting again): an MMD camera cuts there.
    unsigned cuts = 0;
    std::vector<float> lockGaps;
    // Diagnostics: for each held pair this tick, the joints and where the scene meant them to be in the world.
    struct HoldProbe {
        std::uintptr_t actorA, actorB;
        int boneA, boneB;
        Vec3 meantA, meantB;
        float meantGap;
        // The held body's hips and the two joints above the held one, where meant, for finding where drawn departs.
        std::array<int, 3> chain{-1, -1, -1};
        std::array<Vec3, 3> chainMeant{};
    };
    std::vector<HoldProbe> holdProbes;
    // Each lock's fusing, while it is on: where the held bone sits in the holding hand, and how it is turned there,
    // fixed when the hold begins and kept to the end, so the held part neither slips nor turns in the hand.
    struct Fused {
        bool have = false;
        XMFLOAT4 turn{0, 0, 0, 1};
        // How the holder's hand turned at its wrist to take hold, against how the animation had it: the grip it keeps.
        XMFLOAT4 wrist{0, 0, 0, 1};
        XMFLOAT3 place{}, away{};
        // Where the two meet - the holding hand's frame - followed on a spring, so it never jumps however the two
        // bodies' reach changes between frames; both are then put on it exactly.
        bool meeting = false;
        double at = 0.;
        XMFLOAT3 meet{}, speed{}, spin{};
        XMFLOAT4 meetTurn{0, 0, 0, 1};
    };
    std::vector<Fused> fused;
    // Each resting hold's side, while it is on: which way the held part lies from the holding part, in the holding
    // part's own frame, taken when the hold begins. Found afresh each frame from where the held body last was, it swung
    // with it and the held part rocked from one side of the hand to the other every frame.
    struct Rested {
        bool have = false;
        XMFLOAT3 side{};
    };
    std::vector<Rested> rested;
    int holdLogged = 0;
    // Each hold on the simulated skeleton, fixed when it begins: the bone each part rides on and where on it, how the
    // held bone sits in the hand, and how the holding hand turned at its wrist to take hold (-1 side: no hand closes).
    struct SimGrip {
        bool have = false;
        int slotA = sPelvis, slotB = sPelvis, side = -1;
        float radius = 0.f;
        SimPoint pointA, pointB;
        Quat turnB{0, 0, 0, 1}, wrist{0, 0, 0, 1};
        bool turns = false;
    };
    std::vector<SimGrip> simGrips;
    double simAt = -1.;
    // Exact alignment (stage.h, setExactAlignment), as this frame has it, and whether it was turned on or off in it.
    bool exact = false, exactTurned = false;
    // The player's own Loop (setLooping): the clock went round a lap in this frame, and how much of the frame was play.
    bool seam = false;
    float played = 0.f;
    // The full-gear toggle (hideGear): for everyone cast, and those for whom it was turned the other way since.
    bool gearHidden = false;
    std::map<std::uintptr_t, bool> gearOf;
    // How much of the scene's own expressions shows, by the player's choice of faces: 1 all of it; below 0 before the
    // first frame.
    float faceSoft = -1.f;
    // Holds and faces added while the scene plays (the SDK), after the pack's own, each with its id.
    std::vector<Lock> liveLocks;
    std::vector<std::uint32_t> liveLockIds;
    // The clock added holds and faces keep: real seconds while the scene's clock runs (neither paused nor waiting to
    // start), so a stage going round or a change of speed neither cuts nor stretches them.
    double liveClock = 0.;
    double leftAt = -1e9;  // when a character last left (the scene's clock, real seconds): said for a few seconds
    PlayFlags flags;
    // Holds whose holder is a character outside the scene (holdFromOutside), each with its id, on the live clock.
    struct Outside {
        std::uint32_t id = 0;
        int role = 0, spot = -1, actorSpot = -1;
        std::string spotName, actorSpotName;
        std::uintptr_t actor = 0;
        double start = 0.;
        float length = 1e6f, blendIn = 0.f, blendOut = .3f, strength = 1.f;
        bool reach = false, began = false, ended = false, posed = false, toldWaiting = false;
        float share = 0.f, gap = std::numeric_limits<float>::quiet_NaN();
        double waitingSince = -1.;  // live clock: since when the holder's own pose can't be read
    };
    std::vector<Outside> outside;
    // Their bodies: measured once, then stood each frame in the game's own pose.
    struct OutsideBody {
        std::string who;  // the game's id for them, as Performer::cast has it
        std::shared_ptr<const Binding> binding;
        std::unique_ptr<Fit> fit;
    };
    std::map<std::uintptr_t, OutsideBody> outsideBodies;
    std::vector<Expression> liveFaces;
    std::vector<std::uint32_t> liveFaceIds;
    std::vector<Attachment> liveAttachments;
    std::vector<std::uint32_t> liveAttachmentIds;
    // Carried objects with their physics off, by carrier and carrying bone ("2:hip_l"): the game's item hanging there,
    // and where it sits against the bone - found the first time, then drawn exactly so wherever the bone goes.
    // A carried object with its physics off, kept for the scene: the game's item hanging on its bone, and how it hangs
    // there, found once.
    struct FixedObject {
        std::uintptr_t sync = 0;
        XMFLOAT4 turn{0, 0, 0, 1};  // against the bone
        XMFLOAT3 place{};
        int looked = 0;  // frames spent looking for it
        bool used = false, pinned = false;
    };
    mutable std::map<std::string, FixedObject> fixedObjects;
    std::vector<Effect> liveEffects;
    std::vector<std::uint32_t> liveEffectIds;
    std::uint32_t nextLive = 1;
    // What happened, for listeners, till the next tick takes it.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> events;
    std::string simLine;  // diagnostics: this frame's solves
};

unsigned serials = 0;  // guarded by the lock
unsigned measures = 0;  // bodies measured so far, for Performer::measuredAs; guarded by the lock
std::mutex lock;  // guards the scene and the wishes; held briefly by both threads
std::unique_ptr<Scene> scene;
// The screen effects of the frame now, for the render thread: their own lock, so drawing never waits on a scene.
std::mutex lookLock;
ScreenLook shownLook;
std::atomic<bool> screenEffectsOn{true};
bool shownLookUsed = false;  // game thread: the look last shown changed something
std::vector<std::unique_ptr<Scene>> leaving;  // Ended scenes, given back on the game's thread.
// What ended scenes had happen and not yet told - a trigger pressed, holds letting go - in the frame they were stopped.
std::vector<std::pair<std::uint32_t, std::uint32_t>> endedEvents;
// A scene put aside: its untold events are kept to be told before it is heard to close.
// Where the first character stood when a scene was laid out round them, and where they stood when it ended, kept from
// scene to scene. Played again without walking off, a scene is laid out round that same first place: within half a
// metre and 15 degrees of it (the bodies placed round them nudge them a little), or within 0.3 m and 15 degrees of where
// the last play left them (a dance carries the player along with it: Roly Poly a metre a play). Laid out afresh each
// time, the marks crept 0.14 m a play in the first case, and a metre a play, always the same way, in the second.
struct Origin {
    std::uintptr_t actor = 0;
    Vec3 place{};
    float facing = 0.f;
    bool ended = false;  // the end below is this layout's
    Vec3 end{};
    float endFacing = 0.f;
};
Origin laidAt;
constexpr float sameOriginWithin = .5f;   // m
constexpr float leftThereWithin = .3f;    // m
constexpr float sameOriginTurn = .2618f;  // radians: 15 degrees

// Somebody is in the role, and not one who is left out of the scene.
bool filled(const Performer& p) { return p.cast.actor != 0 && !p.child; }

// A scene put away: where it left its first character, for the next play's layout.
void noteWhereLeft(const Scene& s) {
    if (!s.anchored) return;
    const auto first = std::find_if(s.people.begin(), s.people.end(), filled);
    Placement place;
    if (first == s.people.end() || first->cast.actor != laidAt.actor || !readPlacement(first->cast.actor, place)) return;
    laidAt.ended = true;
    laidAt.end = place.position;
    laidAt.endFacing = facingOf(place.rotation);
}

void retire(std::unique_ptr<Scene>& old) {
    if (!old) return;
    noteWhereLeft(*old);
    endedEvents.insert(endedEvents.end(), old->events.begin(), old->events.end());
    old->events.clear();
    leaving.push_back(std::move(old));
}
// Actions run on the game's thread with nothing held, since other mods may call back.
std::vector<Due> due;
std::vector<Due> soon;  // runNow, from any thread
std::atomic<bool> partnerContacts{true};
std::atomic<bool> exactOn{false};
std::atomic<bool> loopOn{false};
std::atomic<float> paceOn{1.f};
std::atomic<int> movesOnLaps{0};
std::atomic<float> movesOnSeconds{0.f};
std::atomic<float> audioOffset{0.f};

// ---- Who may be cast (the SDK's castable) ---------------------------------------------------------------------------

// Each character asked about: the answer once known, when last asked, and whether they're watched for it (their build
// is known only once they're watched and drawn). Its own lock: asked from any thread, and never waiting on a scene.
struct CastCheck {
    std::string id;
    int answer = -1;
    std::uint64_t askedAt = 0, answeredAt = 0;
    bool watching = false;
    std::uint64_t watchedAt = 0;
    bool measured = false;     // `answer` is by their body as the game drew it
    bool childs = false;       // and that is a child's: a no for good
    int looks = 0;             // how many moments they were measured at so far, of those one look is not enough for
    std::uint64_t lookedAt = 0;
    float leg = 0.f;
};
constexpr int looksNeeded = 5;
constexpr std::uint64_t betweenLooks = 2000;  // ms
std::mutex castLock;
std::map<std::uintptr_t, CastCheck> castChecks;
// Whether a character is watched for castable now (so a scene ending leaves them watched).
bool castChecking(std::uintptr_t actor) {
    std::lock_guard held(castLock);
    const auto found = castChecks.find(actor);
    return found != castChecks.end() && found->second.watching;
}
// Done with somebody of a scene; whoever is still being looked at to be cast is watched on (forgetCastChecks).
void stopWatching(std::uintptr_t actor) {
    if (!castChecking(actor)) watchActor(actor, false);
}

// ---- Frames for other mods (the SDK's frame listeners) --------------------------------------------------------------

std::mutex listenLock;
std::vector<std::pair<FrameListener, void*>> frameListeners;
std::atomic<DWORD> gameThread{0};
std::atomic<unsigned> listenFrame{0};  // a count of the game's frames, for one step per character per frame

// ---- Placing -----------------------------------------------------------------------------

XMVECTOR sceneToWorld(const Scene& s, FXMVECTOR place) {
    return XMVector3Rotate(place, XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), s.anchorYaw)) + load(s.anchor);
}

// Where the pack puts a character, and where they stand once they have come close enough to be reached.
Spot authoredSpot(const Performer& p) { return {p.sample.x, p.sample.z, p.sample.yaw}; }
// Exact alignment turned on or off: the pose is blended over so long, and someone a hold or a reach had drawn away from
// their place is this near it again (a third of the way off, in e-fold time), seconds.
constexpr float exactBlend = .5f, exactReturn = .12f;

// The clock put elsewhere at once: a cut for the camera, and for a view riding anyone's head.
void clockPut(Scene& s) {
    ++s.cuts;
    for (auto& p : s.people) ++p.viewCuts;
}

Spot spotOf(const Performer& p) {
    // Walking along: where the game has them this frame, whatever the pack would put them.
    if (p.walk) return {p.walkX + p.nearX + p.lockX, p.walkZ + p.nearZ + p.lockZ, p.walkYaw};
    return {p.sample.x + p.nearX + p.lockX, p.sample.z + p.nearZ + p.lockZ, p.sample.yaw};
}

XMVECTOR modelToScene(const Performer& p, FXMVECTOR place) {
    const auto spot = spotOf(p);
    return XMVector3Rotate(place, XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), spot.yaw)) + XMVectorSet(spot.x, 0, spot.z, 0);
}
XMVECTOR sceneToModel(const Performer& p, FXMVECTOR place) {
    const auto spot = spotOf(p);
    return XMVector3Rotate(place - XMVectorSet(spot.x, 0, spot.z, 0), XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), -spot.yaw));
}

// A scene still open when its first character goes elsewhere - a finished scene played again after a ride or a fast
// travel - is laid out again where they stand now. Its marks stayed where it had been played, and everyone cast at the
// new place was sent there: 615 m off, far outside what the game had loaded, again and again for 12 s, and NPCs moved
// that far came apart (their body there, the rest of them here; one could no longer be read at all).
constexpr float sceneLeft = 40.f;  // m
void followFirst(Scene& s) {
    if (!s.anchored) return;
    const auto first = std::find_if(s.people.begin(), s.people.end(), filled);
    Placement here;
    if (first == s.people.end() || !readPlacement(first->cast.actor, here)) return;
    const auto spot = spotOf(*first);
    const auto laid = sceneToWorld(s, XMVectorSet(spot.x, 0, spot.z, 0));
    const float dx = here.position[0] - XMVectorGetX(laid), dz = here.position[2] - XMVectorGetZ(laid);
    const float away = std::sqrt(dx * dx + dz * dz);
    if (!(away > sceneLeft)) return;
    LOG("The scene's first character is %.0f m from where it was laid out; it is laid out again where they stand.", away);
    s.anchored = false;
    for (auto& p : s.people) {
        p.moved = false;
        p.stand.reset();
        p.markAt = 0;
        p.markReached = false;
    }
}

// The scene is laid out so its first character plays where they stand, facing the way they face.
void anchor(Scene& s) {
    if (s.anchored) return;
    const auto first = std::find_if(s.people.begin(), s.people.end(), filled);
    Placement place;
    // Where the pack puts them depends on their build, so it waits until that is known.
    if (first == s.people.end() || !first->fit || !first->fit->measured()) return;
    if (!readPlacement(first->cast.actor, place)) {
        static std::uint64_t said = 0;
        if (ticks() - said > 10000) LOG("The first character's place in the world cannot be read.");
        said = ticks();
        return;
    }
    if (s.flags.walkAlong) {
        // Walking along: round the first character where they stand; every role is then drawn where the game has its
        // character, frame by frame (walkSpots). The layout kept for plays again is neither used nor changed.
        for (auto& p : s.people) if (p.cast.actor && !p.moved) readPlacement(p.cast.actor, p.home);
        s.anchor = place.position;
        s.anchorYaw = facingOf(place.rotation);
        s.anchored = true;
        return;
    }
    const auto& home = s.pack->roles[static_cast<std::size_t>(first - s.people.begin())];
    const auto spot = first->sampled ? authoredSpot(*first) : Spot{home.x, home.z, XMConvertToRadians(home.yaw)};
    for (auto& p : s.people) if (p.cast.actor && !p.moved) readPlacement(p.cast.actor, p.home);
    auto origin = place.position;
    float facing = facingOf(place.rotation);
    const auto apart = [](const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); };
    const auto turned = [](float a, float b) { return std::abs(std::remainder(a - b, XM_2PI)); };
    const bool mine = laidAt.actor == first->cast.actor;
    const float fromFirst = apart(origin, laidAt.place);
    const bool atFirst = mine && fromFirst <= sameOriginWithin && turned(facing, laidAt.facing) <= sameOriginTurn;
    const bool whereLeft = mine && laidAt.ended && apart(origin, laidAt.end) <= leftThereWithin &&
                           turned(facing, laidAt.endFacing) <= sameOriginTurn;
    if (atFirst || whereLeft) {
        LOG("The scene is laid out where it was first played: its first character stands %.2f m from there%s.", fromFirst,
            atFirst ? "" : ", where the last play left them");
        origin = laidAt.place;
        facing = laidAt.facing;
    } else {
        if (mine) LOG("The scene is laid out round its first character anew: %.2f m from where it was first played, and %s.", fromFirst,
                      laidAt.ended ? "they have walked off from where the last play left them" : "the last play's end is not known");
        laidAt = {first->cast.actor, origin, facing};
    }
    laidAt.ended = false;
    s.anchorYaw = facing - spot.yaw;
    const auto offset = XMVector3Rotate(XMVectorSet(spot.x, 0, spot.z, 0), XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), s.anchorYaw));
    s.anchor = storeVec(load(origin) - offset);
    s.anchored = true;
}

// ---- Carried objects ----------------------------------------------------------------------------

// A bone of the rig as a frame in the character's model space, from the fit: one of the body's own joints, or a bone
// hanging straight from one (a carrying bone), at its rest place and turn against it.
bool boneFrame(const Performer& p, int bone, XMVECTOR& place, XMVECTOR& turn) {
    if (!p.fit || !p.binding || !p.binding->rig || bone < 0 || bone >= static_cast<int>(p.binding->rig->bones.size())) return false;
    const auto slotOfBone = [&](int b) {
        for (int slot = 0; slot < sCount; ++slot) if (p.binding->bone[static_cast<std::size_t>(slot)] == b) return slot;
        return -1;
    };
    if (const int slot = slotOfBone(bone); slot >= 0) {
        const auto f = p.fit->frame(slot);
        place = load(f.place);
        turn = XMQuaternionNormalize(load(f.turn));
        return true;
    }
    const auto& b = p.binding->rig->bones[static_cast<std::size_t>(bone)];
    const int slot = slotOfBone(b.parent);
    if (slot < 0) return false;
    const auto f = p.fit->frame(slot);
    const auto parentTurn = XMQuaternionNormalize(load(f.turn));
    turn = XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionNormalize(load(b.bind)), parentTurn));
    place = load(f.place) + XMVector3Rotate(load(b.rest), parentTurn);
    return true;
}

int carryBone(const Performer& p, const std::string& id) {
    const int index = carryIndex(id);
    if (index < 0 || !p.binding || !p.binding->rig) return -1;
    return p.binding->rig->find(carryInfo(index).bone);
}

// The part an object goes to - a carrying bone of theirs or a body spot - as a frame in their model space.
bool partFrame(const Performer& q, const std::string& to, XMVECTOR& place, XMVECTOR& turn) {
    if (const int target = carryBone(q, to); target >= 0) return boneFrame(q, target, place, turn);
    const int spot = spotIndex(to);
    if (spot < 0 || !q.fit) return false;
    place = load(q.fit->spot(spot).centre);
    turn = XMQuaternionNormalize(load(q.fit->frame(q.fit->spotFrame(spot).turn).turn));
    return true;
}

// A carried object with its physics off: the game's item hanging on the carrying bone is drawn exactly where the bone is
// put, every frame, with no sway (game/objects.h). Found once, as the item drawn nearest the bone where the game last
// drew it, and kept as it hung there then: true once found, false while still looking. Any block of the object, playing
// or not, looks, so it is found before the bone is moved.
bool findFixed(const Scene& s, const Performer& p, int role, const std::string& object, int bone) {
    auto& fixed = s.fixedObjects[std::to_string(role) + ":" + object];
    if (fixed.sync) return true;
    if (!objects::ready() || !p.cast.actor) fixed.looked = 46;  // items cannot be pinned here: the bone moves as it would
    if (fixed.looked > 45) return false;
    if (fixed.looked++ == 45) {
        DEV_LOG("[objects] %s: no item was found hanging on its bone; it moves as the game has it.", object.c_str());
        return false;
    }
    probeJoint(p.cast.actor, bone);
    Vec3 at;
    Quat turn;
    unsigned frame = 0;
    if (!drawnBone(p.cast.actor, bone, at, turn, frame)) return false;
    const auto boneTurn = XMQuaternionNormalize(load(turn));
    const double where[3]{at[0], at[1], at[2]};
    for (const auto& item : objects::itemsNear(where, .6f)) {
        bool taken = false;
        for (const auto& [key, other] : s.fixedObjects) taken |= other.sync == item.sync;
        if (taken) continue;
        const auto itemPlace = XMVectorSet(static_cast<float>(item.place[0] - where[0]), static_cast<float>(item.place[1] - where[1]),
                                           static_cast<float>(item.place[2] - where[2]), 0.f);
        const auto itemTurn = XMQuaternionNormalize(XMVectorSet(item.turn[0], item.turn[1], item.turn[2], item.turn[3]));
        if (XMVector4IsNaN(boneTurn) || XMVector4IsNaN(itemTurn)) return false;
        XMStoreFloat4(&fixed.turn, XMQuaternionNormalize(XMQuaternionMultiply(itemTurn, XMQuaternionInverse(boneTurn))));
        XMStoreFloat3(&fixed.place, XMVector3InverseRotate(itemPlace, boneTurn));
        fixed.sync = item.sync;
        DEV_LOG("[objects] %s: the item drawn %.2f m from its bone (sync %llx) is fixed to it.", object.c_str(),
            XMVectorGetX(XMVector3Length(itemPlace)), static_cast<unsigned long long>(item.sync));
        return true;
    }
    return false;
}

// Pins a found fixed object's item to its bone as it is put this frame (`turn`, `place`: in the carrier's model space).
void fixObject(const Scene& s, const Performer& p, int role, const std::string& object, FXMVECTOR nowTurn, FXMVECTOR nowPlace) {
    Placement at;
    auto& fixed = s.fixedObjects[std::to_string(role) + ":" + object];
    fixed.used = true;
    if (!fixed.sync || !objects::ready() || !p.cast.actor || !readPlacement(p.cast.actor, at)) return;
    const auto rotation = XMQuaternionNormalize(load(at.rotation));
    const auto boneTurn = XMQuaternionNormalize(XMQuaternionMultiply(nowTurn, rotation));
    const auto bonePlace = XMVector3Rotate(XMVectorMultiply(nowPlace, load(at.scale)), rotation) + load(at.position);
    const auto turn = XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&fixed.turn), boneTurn));
    const auto place = bonePlace + XMVector3Rotate(XMLoadFloat3(&fixed.place), boneTurn);
    if (XMVector4IsNaN(turn) || XMVector3IsNaN(place)) return;
    const double where[3]{XMVectorGetX(place), XMVectorGetY(place), XMVectorGetZ(place)};
    float t[4];
    XMStoreFloat4(reinterpret_cast<XMFLOAT4*>(t), turn);
    fixed.pinned = objects::pinAt(fixed.sync, where, t);
}

// How far a carried object is in its place now. Over the seam of a lap the player's Loop carries over, one put there on
// both sides of it stays there. (Those added while the scene plays go by the live clock and know no seam.)
Attachment carriedAttachment(const Scene& s, const Attachment& a, const Lap& lap) {
    return carriedBlock(s.pack->attachments, a, lap, &Attachment::blendIn, &Attachment::blendOut, [&](const Attachment& other) {
        return other.role == a.role && other.object == a.object && other.other == a.other && other.to == a.to;
    });
}
float carriedWeight(const Scene& s, const Attachment& a, float now) {
    const auto& own = s.pack->attachments;
    const bool ours = std::any_of(own.begin(), own.end(), [&](const Attachment& x) { return &x == &a; });
    const auto lap = s.timeline.lap();
    return ours && lap.carries() ? carriedAttachment(s, a, lap).weightAt(now) : a.weightAt(now);
}

// What role `role` carries, put where each object goes this moment: the bone it hangs on turned and placed against its
// parent so it sits on the other character's part. One object's blocks are taken in the order they start, each moving
// it on from where the ones before put it, so blocks in a row carry it from place to place. Joints added to `out`, the
// pose the game is given. The bones moved go in `bones`; `pin` is set when one of them has its physics off.
void attachObjects(const Scene& s, const Performer& p, int role, double now, Fit::Output& out, std::vector<int>* bones = nullptr,
                   bool* pin = nullptr) {
    std::vector<const Attachment*> all;
    for (const auto& a : s.pack->attachments) if (a.role == role) all.push_back(&a);
    for (const auto& a : s.liveAttachments) if (a.role == role) all.push_back(&a);
    if (all.empty() || !p.fit || !p.binding || !p.binding->rig) return;
    std::stable_sort(all.begin(), all.end(), [](const Attachment* a, const Attachment* b) { return a->start < b->start; });
    const auto& rig = *p.binding->rig;
    const auto yaw = [](const Performer& who) { return XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), spotOf(who).yaw); };
    const std::size_t ours = out.joints.size();
    for (const auto* a : all) {
        const int bone = carryBone(p, a->object);
        if (bone < 0) continue;
        // A fixed object is found first, where the game hangs it; its bone is not moved until then.
        const bool found = a->physics || findFixed(s, p, role, a->object, bone);
        const float w = carriedWeight(s, *a, static_cast<float>(now));
        if (w <= 0.f || a->other < 0 || a->other >= static_cast<int>(s.people.size())) continue;
        if (!found && s.fixedObjects[std::to_string(role) + ":" + a->object].looked <= 45) continue;
        const int parent = rig.bones[static_cast<std::size_t>(bone)].parent;
        XMVECTOR parentPlace, parentTurn;
        if (parent < 0 || !boneFrame(p, parent, parentPlace, parentTurn)) continue;
        // Where it goes, on the other character, in their model space.
        const auto& q = s.people[static_cast<std::size_t>(a->other)];
        if (&q != &p && (!q.cast.actor || !q.hasShown || !q.fit || !q.fit->measured())) continue;
        XMVECTOR place, turn;
        if (!partFrame(q, a->to, place, turn)) continue;
        place += XMVector3Rotate(XMVectorSet(a->x, a->y, a->z, 0), turn);
        turn = XMQuaternionNormalize(XMQuaternionMultiply(
            XMQuaternionRotationRollPitchYaw(XMConvertToRadians(a->pitch), XMConvertToRadians(a->yaw), XMConvertToRadians(a->roll)), turn));
        // Into this character's model space, through the scene.
        place = sceneToModel(p, modelToScene(q, place));
        turn = XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionMultiply(turn, yaw(q)), XMQuaternionInverse(yaw(p))));
        // Against its parent, as the game poses a bone; by how far it is put there, from where an earlier block of the
        // same object has it, or else from its own rest.
        const auto& own = rig.bones[static_cast<std::size_t>(bone)];
        auto local = XMQuaternionNormalize(XMQuaternionMultiply(turn, XMQuaternionInverse(parentTurn)));
        auto from = XMVector3InverseRotate(place - parentPlace, parentTurn);
        Fit::Output::Joint* earlier = nullptr;
        for (std::size_t i = ours; i < out.joints.size(); ++i) if (out.joints[i].bone == bone) earlier = &out.joints[i];
        const auto baseTurn = earlier ? XMQuaternionNormalize(load(earlier->local)) : XMQuaternionNormalize(load(own.bind));
        const auto basePlace = earlier ? load(earlier->place) : load(own.rest);
        const float baseSize = earlier ? earlier->size : 1.f;
        if (XMVectorGetX(XMVector4Dot(local, baseTurn)) < 0.f) local = -local;
        local = XMQuaternionNormalize(XMQuaternionSlerp(baseTurn, local, w));
        from = XMVectorLerp(basePlace, from, w);
        const float size = baseSize + ((std::isfinite(a->size) ? std::clamp(a->size, .1f, 5.f) : 1.f) - baseSize) * w;
        if (XMVector4IsNaN(local) || XMVector3IsNaN(from) || XMVectorGetX(XMVector3Length(from)) > 50.f) continue;
        if (earlier) {
            earlier->local = storeQuat(local);
            earlier->place = storeVec(from);
            earlier->size = size;
        } else {
            out.joints.push_back({bone, storeQuat(local), storeVec(from), true, size});
            if (bones) bones->push_back(bone);
        }
        if (pin && !a->physics) *pin = true;
        if (!a->physics)
            fixObject(s, p, role, a->object, XMQuaternionNormalize(XMQuaternionMultiply(local, parentTurn)), parentPlace + XMVector3Rotate(from, parentTurn));
    }
    // Fixed objects whose blocks are over for now are the game's again (and kept, found, for their next block).
    const auto prefix = std::to_string(role) + ":";
    for (auto& [key, fixed] : s.fixedObjects) {
        if (key.rfind(prefix, 0) != 0) continue;
        if (!fixed.used && fixed.pinned) {
            objects::unpin(fixed.sync);
            fixed.pinned = false;
        }
        fixed.used = false;
    }
}

// Whether this role gives or takes an object fixed to another character's part (its physics off) this moment.
bool pinnedByObjects(const Scene& s, int role) {
    const float now = static_cast<float>(s.timeline.time());
    const auto pins = [&](const Attachment& a) {
        return !a.physics && a.other != a.role && (a.role == role || a.other == role) && carriedWeight(s, a, now) > 0.f;
    };
    return std::any_of(s.pack->attachments.begin(), s.pack->attachments.end(), pins) ||
           std::any_of(s.liveAttachments.begin(), s.liveAttachments.end(), pins);
}

// ---- Screen effects ----

// The picture the scene asks for this moment: its effects and those added, in the order they start, and where the
// strongest focus is in the world.
ScreenLook lookOf(const Scene& s) {
    ScreenLook look;
    const float now = static_cast<float>(s.timeline.time());
    std::vector<const Effect*> all;
    for (const auto& e : s.pack->effects) all.push_back(&e);
    for (const auto& e : s.liveEffects) all.push_back(&e);
    std::stable_sort(all.begin(), all.end(), [](const Effect* a, const Effect* b) { return a->start < b->start; });
    for (const auto* e : all) addEffect(look, *e, e->weightAt(now));
    if (look.focusBlur > 0.f && s.anchored && look.focusRole >= 0 && look.focusRole < static_cast<int>(s.people.size())) {
        const auto& p = s.people[static_cast<std::size_t>(look.focusRole)];
        const int spot = spotIndex(look.focusSpot);
        if (spot >= 0 && p.fit && p.fit->measured() && (p.hasShown || p.sampled)) {
            const auto place = sceneToWorld(s, modelToScene(p, load(p.fit->spot(spot).centre)));
            if (!XMVector3IsNaN(place)) {
                look.focusPlace = storeVec(place);
                look.focusPlaced = true;
            }
        }
    }
    return look;
}

// ---- Solving -------------------------------------------------------------------------------

const Motion* motionOf(Scene& s, const std::string& name) { return s.motions.get(name); }

// Someone goes on from the pose they were last shown in, over so many seconds, along one of the easings (core/pack.h).
void blendFromShown(Performer& p, double now, float seconds, float ease) {
    if (!p.hasShown) return;
    p.from = p.shown;
    p.blendFrom = now;
    p.blendFirst = {};
    p.blendSeconds = seconds;
    p.blendEase = ease;
}

void sampleEveryone(Scene& s) {
    const double now = s.timeline.time();
    const auto lap = s.timeline.lap();
    const auto motion = [&](const std::string& name) { return motionOf(s, name); };
    // Characters animated together share one scale, the mean of theirs, so the distance between them stays right.
    float scale = 0.f;
    int counted = 0;
    std::vector<std::vector<RoleLayer>> layers;
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        layers.push_back(roleAt(*s.pack, static_cast<int>(i), now, motion, &lap));
        auto& p = s.people[i];
        for (const auto& layer : layers.back()) {
            const auto* source = motion(layer.clip->motion);
            if (!layer.clip->shared || !source || !p.fit || !p.fit->measured()) continue;
            scale += p.fit->leg() / source->leg;
            ++counted;
        }
    }
    s.sharedScale = scale = counted && simSettings().sharedScale ? scale / counted : 1.f;
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        auto& p = s.people[i];
        p.sampled = sampleRole(*s.pack, static_cast<int>(i), layers[i], scale, motion, p.sample);
        // With the player's own Loop, a lap goes on from the last. Before anything else sees the sample: the fit, the
        // partners' hands, the holds and the simulated bodies all follow it as one animation that never broke off.
        if (!p.sampled || !(lap.loops || p.carry.carrying())) p.carry.clear();
        else if (p.carry.over(p.sample, s.played, s.seam, lap.wraps ? lap.end - lap.start : lap.finish)) blendFromShown(p, clockSeconds(), .2f, 1.f);
        if (p.carry.putBack()) ++p.viewCuts;
    }
}

// Whether a body measured is to be taken for a child's (core/children.h).
bool childsBody(const std::string& id, const Fit& fit) { return fit.childs() || (fit.childsLimbs() && seenOftenFirst(id, fit.leg())); }
bool saysChild(const std::string& id, const Fit& fit) { return mayBeChild(id, childsBody(id, fit), fit.leg()); }
// The same of the player's character: whose the game's three are is known, whatever they were made to look like. A later
// update's may be anyone, and is one by a child's body alone, never by their height or face.
bool saysPlayedChild(const std::string& id, const Fit& fit) { return !id.empty() && !listedGrown(id) && fit.childs(); }
const char* whyChild(const std::string& id, const Fit& fit) {
    return childsBody(id, fit) ? "a child's body" : countedAs(id) ? "small, and the game's files don't agree that they are grown" : "small, and in none of the game's files";
}
bool isPlayedChild(std::uintptr_t actor) {
    std::string id;
    return characterId(actor, id) && playedChild(id);
}
// Whether something may be done to somebody of the scene besides posing them: they are grown, and their body was seen to be.
// (The game's three are known without.)
bool playsKnown(std::uintptr_t actor) {
    std::string id;
    return actor == playerActor() && characterId(actor, id) && listedGrown(id);
}
bool seenGrown(const Performer& p) { return p.grown == 1 && !p.child && ((p.fit && p.fit->measured()) || playsKnown(p.cast.actor)); }

// Somebody cast who is no one to cast after all: left out of the scene, and given back to the game.
void leaveOut(Performer& p) {
    p.child = true;
    p.grown = 0;
    p.owed.clear();
    due.erase(std::remove_if(due.begin(), due.end(), [&](const Due& one) { return one.actor == p.cast.actor; }), due.end());
    if (p.held) holdCharacter(p.cast.actor, false);
    p.held = false;
    setPose(p.cast.actor, nullptr);
    if (p.moved && !p.walked && actorAlive(p.cast.actor)) moveCharacter(p.cast.actor, p.home.position, facingOf(p.home.rotation));
    p.moved = true;
    p.walked = true;
}

// Finds out whether somebody cast may be (Performer::grown): the player unless they play a child, anyone else as castable says. Once
// known it stays so for as long as they are who they were (knowCast).
void knowGrown(Performer& p) {
    const auto actor = p.cast.actor;
    std::string id;
    if (!actor || p.grown >= 0) return;
    if (actor == playerActor()) p.grown = isPlayedChild(actor) ? 0 : 1;
    else if (actorAlive(actor) && characterId(actor, id)) p.grown = castable(actor);
    if (!p.grown) {
        LOG("A character who may not be cast was chosen; they are left out of the scene.");
        leaveOut(p);
    }
}

bool ready(Performer& p) {
    if (!p.cast.actor || p.child) return false;
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> locals;
    if (!p.fit || p.measureIn-- <= 0) {
        if (p.grown != 1 || !actorBuild(p.cast.actor, binding, locals)) {
            if (p.refused.empty() && p.waitingSince && ticks() - p.waitingSince > 2000) {
                p.refused = "not drawn";
                LOG("A character has not been drawn since they were chosen, so their build is not known.");
            }
            if (!p.waitingSince) p.waitingSince = ticks();
            return false;
        }
        if (binding != p.binding) {
            p.binding = binding;
            p.fit = std::make_unique<Fit>(binding);
        }
        // The body's own fullness as drawn - widened by a shaping mod - and then the player's adjustment for them: the
        // parts a hand closes round or rests on are as thick as they look, and a grip opens to fit them.
        Girth drawnGirth;
        const bool measured = simSettings().measureGirth && actorGirth(p.cast.actor, drawnGirth);
        p.fit->girth(measured ? combined(drawnGirth, p.cast.girth) : p.cast.girth);
        if (measured)
            LOG("[cast] actor %llx drawn fuller than its skeleton by chest %.2f, waist %.2f, hips %.2f, thighs %.2f, arms %.2f, calves %.2f",
                static_cast<unsigned long long>(p.cast.actor), drawnGirth.chest, drawnGirth.waist, drawnGirth.hips, drawnGirth.thighs, drawnGirth.arms,
                drawnGirth.calves);
        bool good = p.fit->measure(locals);
        // Never a child, however they were chosen. They were asked about before this (knowCast); here it is once more
        // by the very build the scene would pose.
        if (good && (p.cast.actor == playerActor() ? saysPlayedChild(p.cast.id, *p.fit) : saysChild(p.cast.id, *p.fit))) {
            good = false;
            LOG("A character who can't be told to be an adult (%s, legs %.2f m) was chosen; they are left out of the scene.",
                whyChild(p.cast.id, *p.fit), p.fit->leg());
            {
                std::lock_guard held(castLock);  // nor offered for the next one
                auto& c = castChecks[p.cast.actor];
                c.id = p.cast.id;
                c.answer = 0;
                c.measured = true;
                c.childs = childsBody(p.cast.id, *p.fit);
                c.askedAt = c.answeredAt = ticks();
            }
            leaveOut(p);
        }
        if (!good && !p.child && p.refused != p.fit->problem()) {
            p.refused = p.fit->problem();
            LOG("A character's build cannot be used: %s.", p.refused.c_str());
        }
        // A body is measured once a scene, unless asked again (a new character, a Body change): measured again from
        // frames it is drawn in mid-step, its legs read a little differently each time, and every metre it has walked
        // grows or shrinks with them - a leap every time.
        p.measureIn = good ? std::numeric_limits<int>::max() : 20;
        p.measuredAs = good ? ++measures : 0;
        // Which skeleton the character has, and which of the standard joints it lacks, for the log.
        if (good) {
            std::string missing;
            for (int slot = 0; slot < sFingers; ++slot)
                if (!binding->has[static_cast<std::size_t>(slot)] || binding->at[static_cast<std::size_t>(slot)] < 0) missing += " " + std::to_string(slot);
            LOG("[cast] actor %llx: skeleton %s, %zu bones, legs %.2f m, standard joints missing:%s", static_cast<unsigned long long>(p.cast.actor),
                binding->rig->path.c_str(), binding->rig->bones.size(), p.fit->leg(), missing.empty() ? " none" : missing.c_str());
        }
    }
    return p.fit && p.fit->measured() && !p.child;
}

// ---- Locks ---------------------------------------------------------------------------------------

// The curve holds come in and let go along, as the settings have it.
Expression::Ease holdEase() {
    return static_cast<Expression::Ease>(std::clamp(static_cast<int>(std::lround(simSettings().holdEase)), 0, 4));
}

// A hold's coming in (0 to its strength) and its letting go (1 to 0), apart.
void lockPhases(const Lock& hold, double now, float& in, float& out) {
    const double into = now - hold.start, left = hold.start + hold.length - now;
    const auto ease = [](double t) { return faps::ease(holdEase(), static_cast<float>(t)); };
    in = hold.strength * (hold.blendIn > 0.f ? ease(into / hold.blendIn) : 1.f);
    out = hold.blendOut > 0.f ? ease(left / hold.blendOut) : 1.f;
}

float lockWeight(const Lock& hold, double now) {
    const double into = now - hold.start, left = hold.start + hold.length - now;
    if (into < 0. || left < 0.) return 0.f;
    const auto ease = [](double t) { return faps::ease(holdEase(), static_cast<float>(t)); };
    float w = hold.strength;
    if (hold.blendIn > 0.f) w *= ease(into / hold.blendIn);
    if (hold.blendOut > 0.f) w *= ease(left / hold.blendOut);
    return w;
}

// The same for a hold of the pack's in the scene as it plays. Over the seam of a lap the player's Loop carries over, one
// that lies on both sides of it neither lets go nor takes hold again.
Lock carriedLock(const Scene& s, const Lock& hold, const Lap& lap) {
    return carriedBlock(s.pack->locks, hold, lap, &Lock::blendIn, &Lock::blendOut, [&](const Lock& other) {
        return other.role == hold.role && other.other == hold.other && other.part == hold.part && other.otherPart == hold.otherPart &&
               other.mover == hold.mover;
    });
}
float packLockWeight(const Scene& s, const Lock& hold, double now) {
    const auto lap = s.timeline.lap();
    return lap.carries() ? lockWeight(carriedLock(s, hold, lap), now) : lockWeight(hold, now);
}

// The joint a spot sits on or ends at, for diagnostics.
int jointOfSpot(int spot) {
    switch (spot) {
    case spLHand: case spLWrist: return sLHand;
    case spRHand: case spRWrist: return sRHand;
    case spLAnkle: case spLFoot: return sLFoot;
    case spRAnkle: case spRFoot: return sRFoot;
    case spLKnee: case spLCalf: return sLCalf;
    case spRKnee: case spRCalf: return sRCalf;
    case spLElbow: case spLForearm: return sLForearm;
    case spRElbow: case spRForearm: return sRForearm;
    case spHead: return sHead;
    case spNeck: return sNeck;
    default: return sPelvis;
    }
}

void startFromBefore(Performer& p);

// The turn of a character's place in the scene.
XMVECTOR yawTurn(const Performer& p) { return XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), spotOf(p).yaw); }

// Parts a hand closes around rather than lies flat on.
bool gripsAround(int spot) {
    switch (spot) {
    case spLWrist: case spRWrist: case spLForearm: case spRForearm: case spLUpperArm: case spRUpperArm: case spLElbow: case spRElbow:
    case spLAnkle: case spRAnkle: case spLCalf: case spRCalf: case spLKnee: case spRKnee: case spLThigh: case spRThigh:
    case spNeck: case spLHand: case spRHand:
        return true;
    default:
        return false;
    }
}

XMVECTOR turnVector(FXMVECTOR q);
XMVECTOR turnOfVector(FXMVECTOR v);
// The shortest turn taking one direction to another.
XMVECTOR arc(FXMVECTOR from, FXMVECTOR to) {
    const auto a = XMVector3Normalize(from), b = XMVector3Normalize(to);
    const float d = XMVectorGetX(XMVector3Dot(a, b));
    if (d < -.9999f) {
        auto axis = XMVector3Cross(a, XMVectorSet(1, 0, 0, 0));
        if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-6f) axis = XMVector3Cross(a, XMVectorSet(0, 0, 1, 0));
        return XMQuaternionRotationAxis(XMVector3Normalize(axis), XM_PI);
    }
    return XMQuaternionNormalize(XMVectorSetW(XMVector3Cross(a, b), 1.f + d));
}

// The bone a hand fuses to when it holds a spot: the hand for a hand or wrist, the foot for a foot or ankle, the head
// for the head or neck. -1 for the rest, which the hand rests on.
int fusedSlot(int spot) {
    switch (spot) {
    case spLHand: case spLWrist: return sLHand;
    case spRHand: case spRWrist: return sRHand;
    case spLFoot: case spLAnkle: return sLFoot;
    case spRFoot: case spRAnkle: return sRFoot;
    case spHead: return sHead;
    case spNeck: return sNeck;
    default: return -1;
    }
}

// The nearest points of two segments.
void nearestPoints(FXMVECTOR a0, FXMVECTOR a1, FXMVECTOR b0, XMVECTOR b1, XMVECTOR& pa, XMVECTOR& pb) {
    const auto d1 = a1 - a0, d2 = b1 - b0, r = a0 - b0;
    const float a = XMVectorGetX(XMVector3Dot(d1, d1)), e = XMVectorGetX(XMVector3Dot(d2, d2)), f = XMVectorGetX(XMVector3Dot(d2, r));
    float u = 0.f, t = 0.f;
    if (a < 1e-8f && e < 1e-8f) { pa = a0; pb = b0; return; }
    if (a < 1e-8f) t = std::clamp(f / e, 0.f, 1.f);
    else {
        const float c = XMVectorGetX(XMVector3Dot(d1, r));
        if (e < 1e-8f) u = std::clamp(-c / a, 0.f, 1.f);
        else {
            const float bb = XMVectorGetX(XMVector3Dot(d1, d2)), denom = a * e - bb * bb;
            u = denom > 1e-8f ? std::clamp((bb * f - c * e) / denom, 0.f, 1.f) : 0.f;
            t = (bb * u + f) / e;
            if (t < 0.f) { t = 0.f; u = std::clamp(-c / a, 0.f, 1.f); }
            else if (t > 1.f) { t = 1.f; u = std::clamp((bb - c) / a, 0.f, 1.f); }
        }
    }
    pa = a0 + d1 * u;
    pb = b0 + d2 * t;
}

// Holds every lock of this moment. Each pass brings the parts together with whatever moves them; what an arm or a leg
// cannot reach, the scene makes up by moving the character that reaches, slowly and no further than the lock allows.
// The held body as a weighted body hanging from its holds, its held limbs within hard limits (Debug HeldBody=1, or
// FAPS_HELD_BODY in the tests); otherwise held limbs are closed onto the hand exactly, as before.
bool heldBody() {
    static const bool on = std::getenv("FAPS_HELD_BODY") != nullptr || config::number(L"Debug", L"HeldBody", 0) != 0;
    return on;
}

void holdLocks(Scene& s, float passed) {
    for (auto& p : s.people) {
        p.lockedArm = {};
        p.lockShare = 0.f;
    }
    s.lockGaps.assign(s.pack->locks.size(), std::numeric_limits<float>::quiet_NaN());
    const double now = s.timeline.time();
    const auto up = XMVectorSet(0, 1, 0, 0);
    struct Active { const Lock* lock; int a, b, first, second; float weight; };
    std::vector<Active> active;
    for (const auto& held : s.pack->locks) {
        if (s.exact) break;  // this solver knows the pack's own holds only
        const float w = packLockWeight(s, held, now);
        const int a = spotIndex(held.part), b = spotIndex(held.otherPart);
        if (w <= 1e-3f || a < 0 || b < 0 || held.role >= static_cast<int>(s.people.size()) || held.other >= static_cast<int>(s.people.size())) continue;
        auto& first = s.people[static_cast<std::size_t>(held.role)];
        auto& second = s.people[static_cast<std::size_t>(held.other)];
        if (!first.sampled || !second.sampled || !first.fit || !second.fit || !first.fit->measured() || !second.fit->measured()) continue;
        if (held.role == held.other && a == b) continue;
        active.push_back({&held, a, b, held.role, held.other, w});
        // Each hold is solved in full; the finished pose is then blended with the one without it, once, by the hold's
        // weight - so a hold coming in or going out moves the body evenly, never in a rush.
        for (auto* who : {&first, &second})
            if (who->lockShare <= 0.f) {
                who->fit->finish(who->unlocked);
                who->fit->noteStart();
                startFromBefore(*who);
                who->lockShare = w;
            } else who->lockShare = (std::max)(who->lockShare, w);
        const bool firstMoves = held.mover == Lock::Mover::first || held.mover == Lock::Mover::both;
        const bool secondMoves = held.mover == Lock::Mover::second || held.mover == Lock::Mover::both;
        if (firstMoves && Fit::armOf(a) >= 0) first.lockedArm[static_cast<std::size_t>(Fit::armOf(a))] = true;
        if (secondMoves && Fit::armOf(b) >= 0) second.lockedArm[static_cast<std::size_t>(Fit::armOf(b))] = true;
    }
    // Resting holds no longer on let go of their side.
    if (s.rested.size() != s.pack->locks.size()) s.rested.assign(s.pack->locks.size(), {});
    {
        std::vector<bool> on(s.rested.size(), false);
        for (const auto& x : active) on[static_cast<std::size_t>(x.lock - s.pack->locks.data())] = true;
        for (std::size_t i = 0; i < on.size(); ++i) if (!on[i]) s.rested[i].have = false;
    }
    std::vector<XMVECTOR> pull(s.people.size(), XMVectorZero());
    std::vector<float> total(s.people.size(), 0.f), reach(s.people.size(), 3.f);
    // Where each lock wants its parts, both ways, in the scene.
    const auto goals = [&](const Active& x, XMVECTOR& firstGoal, XMVECTOR& secondGoal, XMVECTOR& firstAt, XMVECTOR& secondAt) {
        auto& p = s.people[static_cast<std::size_t>(x.first)];
        auto& q = s.people[static_cast<std::size_t>(x.second)];
        const auto ballA = p.fit->spot(x.a), ballB = q.fit->spot(x.b);
        firstAt = modelToScene(p, load(ballA.centre));
        secondAt = modelToScene(q, load(ballB.centre));
        auto apart = firstAt - secondAt;
        const auto facing = XMQuaternionRotationAxis(up, spotOf(q).yaw);
        if (XMVectorGetX(XMVector3Length(apart)) < 1e-4f) apart = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), facing);
        auto direction = XMVector3Normalize(apart);
        // The side the two meet on is kept from the hold's start, in the leading part's frame: it follows the holder,
        // never the held body's own last place.
        if (x.lock->mover != Lock::Mover::neither && x.first != x.second) {
            const bool firstLeads = x.lock->mover != Lock::Mover::first;
            const auto& lead = firstLeads ? p : q;
            const int slot = jointOfSpot(firstLeads ? x.a : x.b);
            if (slot >= 0 && lead.binding && lead.binding->bone[slot] >= 0) {
                const auto leadTurn = XMQuaternionMultiply(load(lead.fit->frame(slot).turn), yawTurn(lead));
                auto& kept = s.rested[static_cast<std::size_t>(x.lock - s.pack->locks.data())];
                // Kept as the way from the held part to the leading one.
                const auto fromHeld = firstLeads ? direction : XMVectorNegate(direction);
                if (!kept.have) {
                    XMStoreFloat3(&kept.side, XMVector3InverseRotate(fromHeld, leadTurn));
                    kept.have = true;
                }
                const auto side = XMVector3Normalize(XMVector3Rotate(XMLoadFloat3(&kept.side), leadTurn));
                direction = firstLeads ? side : XMVectorNegate(side);
            }
        }
        const auto nudge = XMVector3Rotate(XMVectorSet(x.lock->x, x.lock->y, -x.lock->z, 0), facing);
        // Surfaces meet: each part's own size, from its own body, and the gap asked for.
        const float distance = ballA.radius + ballB.radius + x.lock->gap;
        firstGoal = secondAt + direction * distance + nudge;
        secondGoal = firstAt - direction * distance - nudge;
    };
    // A hand closing around a part holds it at one place only: in front of its palm, one palm and one part thick away.
    // That place comes from the hand alone, so it never flips from one side of the hand to the other.
    const auto handOf = [](const Active& x, bool firstLeads) {
        const int spot = firstLeads ? x.a : x.b, held = firstLeads ? x.b : x.a;
        const int side = spot == spLHand ? 0 : spot == spRHand ? 1 : -1;
        return side >= 0 && gripsAround(held) ? side : -1;
    };
    const auto gripAt = [&](const Active& x, bool firstLeads, int side) {
        auto& lead = s.people[static_cast<std::size_t>(firstLeads ? x.first : x.second)];
        auto& follow = s.people[static_cast<std::size_t>(firstLeads ? x.second : x.first)];
        const auto ball = follow.fit->spot(firstLeads ? x.b : x.a);
        return modelToScene(lead, load(lead.fit->gripPoint(side, ball.radius + x.lock->gap)));
    };
    // Holds where a hand holds a hand, wrist, foot, ankle, head or neck are fused below; the rest are brought together here.
    const auto fusable = [&](const Active& x) {
        if (x.lock->mover == Lock::Mover::neither || x.first == x.second) return false;
        const bool firstLeads = x.lock->mover != Lock::Mover::first;
        const int leadSpot = firstLeads ? x.a : x.b, followSpot = firstLeads ? x.b : x.a;
        return (leadSpot == spLHand || leadSpot == spRHand) && fusedSlot(followSpot) >= 0;
    };
    for (int pass = 0; pass < 4; ++pass)
        for (const auto& x : active) {
            if (fusable(x)) continue;
            XMVECTOR firstGoal, secondGoal, firstAt, secondAt;
            goals(x, firstGoal, secondGoal, firstAt, secondAt);
            auto& p = s.people[static_cast<std::size_t>(x.first)];
            auto& q = s.people[static_cast<std::size_t>(x.second)];
            if (x.lock->mover == Lock::Mover::second && handOf(x, true) >= 0) secondGoal = gripAt(x, true, handOf(x, true));
            if (x.lock->mover == Lock::Mover::first && handOf(x, false) >= 0) firstGoal = gripAt(x, false, handOf(x, false));
            // Both reaching: the first goes half way, the second all of what is left; then each takes whatever the other
            // could not, so a short arm on one side is made up by the other.
            const bool both = x.lock->mover == Lock::Mover::both;
            if (x.lock->mover == Lock::Mover::first || both)
                p.fit->drive(x.a, storeVec(sceneToModel(p, XMVectorLerp(firstAt, firstGoal, both && pass == 0 ? .5f : 1.f))), 1.f, x.lock->give);
            if (x.lock->mover == Lock::Mover::second || both) {
                if (both) goals(x, firstGoal, secondGoal, firstAt, secondAt);
                q.fit->drive(x.b, storeVec(sceneToModel(q, secondGoal)), 1.f, x.lock->give);
            }
        }
    // Holds a hand rests in, or one body part rests on another, are carried with the closed hands' below.
    // ---- Fused holds -------------------------------------------------------------------------------------------
    // A hand that holds a hand, wrist, foot, ankle, head or neck is fused to it: the held bone sits in the closed hand at
    // one place and one turn, fixed when the hold begins. Each frame the held body goes as far as its joints let it to
    // the hand; what it cannot, the holder's arm and back take; and the last of it is closed exactly - the held bone
    // put in the hand, the bodies moved if a limb cannot reach - so the two never come apart and the part never turns.
    if (s.fused.size() != s.pack->locks.size()) s.fused.assign(s.pack->locks.size(), {});
    struct Join { Performer* lead; Performer* follow; int side, hand, bone, spot; float give, gap; Scene::Fused* state; };
    std::vector<Join> joins;
    {
        std::vector<bool> on(s.fused.size(), false);
        for (const auto& x : active) {
            if (!fusable(x)) continue;
            const bool firstLeads = x.lock->mover != Lock::Mover::first;
            auto& lead = s.people[static_cast<std::size_t>(firstLeads ? x.first : x.second)];
            auto& follow = s.people[static_cast<std::size_t>(firstLeads ? x.second : x.first)];
            const int leadSpot = firstLeads ? x.a : x.b, followSpot = firstLeads ? x.b : x.a;
            const int side = leadSpot == spRHand ? 1 : 0, hand = side ? sRHand : sLHand, bone = fusedSlot(followSpot);
            if (!lead.binding || !follow.binding || lead.binding->bone[hand] < 0 || follow.binding->bone[bone] < 0) continue;
            const auto index = static_cast<std::size_t>(x.lock - s.pack->locks.data());
            on[index] = true;
            joins.push_back({&lead, &follow, side, hand, bone, followSpot, x.lock->give, x.lock->gap, &s.fused[index]});
        }
        for (std::size_t i = 0; i < on.size(); ++i) if (!on[i]) s.fused[i].have = false;
    }
    const auto sceneTurn = [](const Performer& p, const Fit::Frame& f) { return XMQuaternionMultiply(load(f.turn), yawTurn(p)); };
    static const bool fuseTrace = std::getenv("FAPS_FUSE_TRACE") != nullptr;
    const auto trace = [&](const char* step) {
        if (!fuseTrace || joins.empty()) return;
        const auto& j = joins[0];
        const auto hips = modelToScene(*j.follow, load(j.follow->fit->place(sPelvis)));
        const auto hand = modelToScene(*j.lead, load(j.lead->fit->place(j.hand)));
        const auto bone = modelToScene(*j.follow, load(j.follow->fit->place(j.bone)));
        const int limb = j.bone == sLFoot ? 2 : j.bone == sRFoot ? 3 : j.bone == sLHand ? 0 : j.bone == sRHand ? 1 : -1;
        const auto state = limb >= 0 ? j.follow->fit->limbState(limb) : Fit::LimbState{};
        std::printf("    fuse %.3f %-12s her hips %.2f %.2f %.2f | his hand %.2f %.2f %.2f | her bone %.2f %.2f %.2f | limb range %.2f bend %.0f twist %.0f (anim %.0f)\n",
                    s.timeline.time(), step, XMVectorGetX(hips), XMVectorGetY(hips), XMVectorGetZ(hips), XMVectorGetX(hand), XMVectorGetY(hand),
                    XMVectorGetZ(hand), XMVectorGetX(bone), XMVectorGetY(bone), XMVectorGetZ(bone), state.range, state.bend, state.twist,
                    limb >= 0 ? j.follow->animLimbs[static_cast<std::size_t>(limb)].twist : 0.f);
    };
    const auto inModel = [](const Performer& p, FXMVECTOR place, FXMVECTOR turn) {
        Fit::Frame f;
        f.place = storeVec(sceneToModel(p, place));
        f.turn = storeQuat(XMQuaternionNormalize(XMQuaternionMultiply(turn, XMQuaternionInverse(yawTurn(p)))));
        return f;
    };
    // Where the hand puts the held bone, and where the held bone puts the hand, scene space.
    const auto boneGoal = [&](const Join& j, XMVECTOR& place, XMVECTOR& turn) {
        const auto h = j.lead->fit->frame(j.hand);
        const auto hTurn = sceneTurn(*j.lead, h);
        turn = XMQuaternionMultiply(XMLoadFloat4(&j.state->turn), hTurn);
        place = modelToScene(*j.lead, load(h.place)) + XMVector3Rotate(XMLoadFloat3(&j.state->place), hTurn);
    };
    const auto handGoal = [&](const Join& j, XMVECTOR& place, XMVECTOR& turn) {
        const auto b = j.follow->fit->frame(j.bone);
        turn = XMQuaternionMultiply(XMQuaternionInverse(XMLoadFloat4(&j.state->turn)), sceneTurn(*j.follow, b));
        place = modelToScene(*j.follow, load(b.place)) - XMVector3Rotate(XMLoadFloat3(&j.state->place), turn);
    };
    // Bodies held together do not pass through each other: their trunks keep their own girth apart.
    const auto separate = [&] {
    for (const auto& j : joins) {
        auto& lead = *j.lead;
        auto& follow = *j.follow;
        const auto la = modelToScene(lead, load(lead.fit->place(sPelvis))), lb = modelToScene(lead, load(lead.fit->place(sHead)));
        const auto fa = modelToScene(follow, load(follow.fit->place(sPelvis))), fb = modelToScene(follow, load(follow.fit->place(sHead)));
        XMVECTOR pl, pf;
        nearestPoints(la, lb, fa, fb, pl, pf);
        // Which way the held one stands from the holder is taken when the hold begins and kept: pushed apart always the
        // same way, the body never flips from one side to the other.
        if (!j.state->have) {
            auto away = XMVectorSetY(fa - la, 0.f);
            if (XMVectorGetX(XMVector3Length(away)) < 1e-3f) away = XMVectorSetY(pf - pl, 0.f);
            if (XMVectorGetX(XMVector3Length(away)) < 1e-3f) away = XMVector3Rotate(XMVectorSet(0, 0, -1, 0), yawTurn(lead));
            XMStoreFloat3(&j.state->away, XMVector3Normalize(away));
        }
        const float need = .14f * (lead.fit->leg() + follow.fit->leg());
        const float apart = XMVectorGetX(XMVector3Length(pf - pl));
        if (apart >= need) continue;
        const auto away = XMLoadFloat3(&j.state->away) * (need - apart);
        follow.fit->move(storeVec(XMVector3InverseRotate(away, yawTurn(follow))));
    }
    };
    trace("start");
    separate();
    // A hold beginning: the hand closes around the part, and where the part's bone sits in it is fixed.
    for (auto& j : joins) {
        if (j.state->have) continue;
        auto& lead = *j.lead;
        auto& follow = *j.follow;
        const auto ball = follow.fit->spot(j.spot);
        const bool around = gripsAround(j.spot);
        const auto axisScene = XMVector3Rotate(load(follow.fit->spotAxis(j.spot)), yawTurn(follow));
        // The hand takes hold as a hand would of that part: palm onto it, fingers round it, the thumb whichever way the
        // animation's hand was nearer; the wrist keeps that grip for the rest of the hold.
        const auto before = lead.fit->localTurn(j.hand);
        if (around) {
            const auto centre = sceneToModel(lead, modelToScene(follow, load(ball.centre)));
            lead.fit->grip(j.side, storeVec(centre), storeVec(XMVector3InverseRotate(axisScene, yawTurn(lead))), ball.radius, 1.f, true);
        }
        XMStoreFloat4(&j.state->wrist, XMQuaternionNormalize(XMQuaternionMultiply(load(lead.fit->localTurn(j.hand)), XMQuaternionInverse(load(before)))));
        const auto h = lead.fit->frame(j.hand), b = follow.fit->frame(j.bone);
        const auto hTurn = sceneTurn(lead, h), hPlace = modelToScene(lead, load(h.place));
        const auto bTurn = sceneTurn(follow, b);
        const auto bPlace = modelToScene(follow, load(b.place));
        const auto offset = modelToScene(follow, load(ball.centre)) - bPlace;
        const auto grip = modelToScene(lead, load(lead.fit->gripPoint(j.side, ball.radius + j.gap)));
        XMStoreFloat4(&j.state->turn, XMQuaternionNormalize(XMQuaternionMultiply(bTurn, XMQuaternionInverse(hTurn))));
        XMStoreFloat3(&j.state->place, XMVector3InverseRotate(grip - offset - hPlace, hTurn));
        j.state->have = true;
    }
    // Each frame the holder's hand keeps the grip it took: its animated turn at the wrist, turned as it was to take hold.
    for (const auto& j : joins) {
            const int bone = j.lead->binding ? j.lead->binding->bone[j.hand] : -1;
            for (const auto& joint : j.lead->unlocked.joints)
                if (joint.bone == bone) {
                    j.lead->fit->setLocalTurn(j.hand, storeQuat(XMQuaternionMultiply(XMLoadFloat4(&j.state->wrist), load(joint.local))));
                    break;
                }
        }
    // The holder leads: their animation plays as it is and their hand goes where it goes. The held body follows it -
    // the held limb first, its range easing out past its usual end as it nears it, then the back, and what is left of
    // the way by the whole body, carried: lifted off the ground if it must be, its other limbs still playing their
    // own animation wherever it is taken.
    for (int round = 0; round < 3; ++round)
        for (const auto& j : joins) {
            XMVECTOR place, turn;
            boneGoal(j, place, turn);
            j.follow->fit->fuse(j.bone, inModel(*j.follow, place, turn), j.give, true);
        }
    trace("bounded");
    // What a held body's limbs and back left, its whole body takes: the average of what its holds ask, so two holds on
    // one body are kept together; then each held limb closes the little that differs between them.
    // Holds a hand rests in rather than closes on are carried together with these, so no hold is left behind.
    struct Rest { const Active* x; Performer* lead; Performer* follow; int leadSpot, followSpot; bool firstLeads; };
    std::vector<Rest> rests;
    for (const auto& x : active) {
        if (x.lock->mover == Lock::Mover::neither || fusable(x)) continue;
        const bool firstLeads = x.lock->mover != Lock::Mover::first;
        auto& lead = s.people[static_cast<std::size_t>(firstLeads ? x.first : x.second)];
        auto& follow = s.people[static_cast<std::size_t>(firstLeads ? x.second : x.first)];
        if (&lead == &follow) continue;
        rests.push_back({&x, &lead, &follow, firstLeads ? x.a : x.b, firstLeads ? x.b : x.a, firstLeads});
    }
    const auto restGoal = [&](const Rest& r, XMVECTOR& followGoal, XMVECTOR& followAt, XMVECTOR& leadGoal) {
        XMVECTOR firstGoal, secondGoal, firstAt, secondAt;
        goals(*r.x, firstGoal, secondGoal, firstAt, secondAt);
        followGoal = r.firstLeads ? secondGoal : firstGoal;
        followAt = r.firstLeads ? secondAt : firstAt;
        leadGoal = r.firstLeads ? firstGoal : secondGoal;
    };
    static const bool restTrace = std::getenv("FAPS_REST_TRACE") != nullptr;
    const auto restAt = [&](const char* step) {
        if (!restTrace || rests.empty()) return;
        const auto& r = rests[0];
        const int slot = jointOfSpot(r.followSpot);
        const auto hips = modelToScene(*r.follow, load(r.follow->fit->place(sPelvis)));
        const auto part = modelToScene(*r.follow, load(r.follow->fit->place(slot >= 0 ? slot : sPelvis)));
        const auto below = modelToScene(*r.follow, load(r.follow->fit->place(slot >= 0 && slot + 2 < sCount ? slot + 2 : sPelvis)));
        XMVECTOR goal, at, leadGoal;
        restGoal(r, goal, at, leadGoal);
        std::printf("    rest %.3f %-8s hips %.2f %.2f %.2f | joint %.2f %.2f %.2f | two down %.2f %.2f %.2f | spot %.2f %.2f %.2f goal %.2f %.2f %.2f\n",
                    s.timeline.time(), step, XMVectorGetX(hips), XMVectorGetY(hips), XMVectorGetZ(hips), XMVectorGetX(part), XMVectorGetY(part),
                    XMVectorGetZ(part), XMVectorGetX(below), XMVectorGetY(below), XMVectorGetZ(below), XMVectorGetX(at), XMVectorGetY(at),
                    XMVectorGetZ(at), XMVectorGetX(goal), XMVectorGetY(goal), XMVectorGetZ(goal));
    };
    restAt("bounded");
    const auto carryHeld = [&](bool restingLimbs) {
        for (int pass = 0; pass < 3; ++pass) {
            std::map<Performer*, std::pair<XMVECTOR, int>> miss;
            for (const auto& j : joins) {
                XMVECTOR place, turn;
                boneGoal(j, place, turn);
                auto& m = miss.try_emplace(j.follow, XMVectorZero(), 0).first->second;
                m.first += place - modelToScene(*j.follow, load(j.follow->fit->place(j.bone)));
                ++m.second;
            }
            for (const auto& r : rests) {
                XMVECTOR goal, at, leadGoal;
                restGoal(r, goal, at, leadGoal);
                auto& m = miss.try_emplace(r.follow, XMVectorZero(), 0).first->second;
                m.first += goal - at;
                ++m.second;
            }
            bool moved = false;
            for (auto& [who, m] : miss) {
                const auto average = m.first / static_cast<float>(m.second);
                if (XMVectorGetX(XMVector3Length(average)) < 2e-4f) continue;
                who->fit->move(storeVec(XMVector3InverseRotate(average, yawTurn(*who))));
                moved = true;
            }
            // Each held part then by its own limb: the resting ones first, the closed hands' last, so nothing turns them after.
            for (const auto& r : rests) {
                if (!restingLimbs) break;
                XMVECTOR goal, at, leadGoal;
                restGoal(r, goal, at, leadGoal);
                r.follow->fit->drive(r.followSpot, storeVec(sceneToModel(*r.follow, goal)), 1.f, r.x->lock->give, true, false);
            }
            // A held hand, foot or head goes as far as its limb, wrist, ankle or neck goes within their hard limits -
            // from the pivot to the hand the hold has the limb entirely - and the whole body is moved for the rest.
            for (const auto& j : joins) {
                XMVECTOR place, turn;
                boneGoal(j, place, turn);
                if (!heldBody()) {
                    j.follow->fit->settle(j.bone, inModel(*j.follow, place, turn));
                    continue;
                }
                j.follow->fit->reachWithin(j.bone, inModel(*j.follow, place, turn));
                // What the held part could not be turned to, the holder's wrist gives first - his hand turned toward
                // where her part can be, no further than a wrist turns from the grip it took - and what is left her
                // whole body turns, about the held joint: the part never turns in the hand, no joint goes past its limit.
                const auto part = sceneTurn(*j.follow, j.follow->fit->frame(j.bone));
                const auto gripTurn = XMLoadFloat4(&j.state->turn);
                const auto handNow = sceneTurn(*j.lead, j.lead->fit->frame(j.hand));
                const auto handWanted = XMQuaternionMultiply(XMQuaternionInverse(gripTurn), part);
                auto give = turnVector(XMQuaternionMultiply(XMQuaternionInverse(handNow), handWanted));
                constexpr float wristGives = 1.f;
                const float angle = XMVectorGetX(XMVector3Length(give));
                if (angle > wristGives) give = give * (wristGives / angle);
                if (angle > 1e-4f) {
                    const auto handTurn = XMQuaternionMultiply(handNow, turnOfVector(give));
                    j.lead->fit->setModelTurn(j.hand, inModel(*j.lead, XMVectorZero(), handTurn).turn);
                }
                const auto holds = std::count_if(joins.begin(), joins.end(), [&](const Join& o) { return o.follow == j.follow; }) +
                                   std::count_if(rests.begin(), rests.end(), [&](const Rest& r) { return r.follow == j.follow; });
                if (holds == 1) {
                    boneGoal(j, place, turn);
                    const auto wanted = inModel(*j.follow, place, turn).turn;
                    const auto has = j.follow->fit->frame(j.bone).turn;
                    j.follow->fit->turnBody(j.bone, storeQuat(XMQuaternionMultiply(XMQuaternionInverse(load(has)), load(wanted))));
                }
            }
            if (!moved) break;
        }
        if (heldBody()) {
            std::map<Performer*, std::pair<XMVECTOR, int>> miss;
            for (const auto& j : joins) {
                XMVECTOR place, turn;
                boneGoal(j, place, turn);
                auto& m = miss.try_emplace(j.follow, XMVectorZero(), 0).first->second;
                m.first += place - modelToScene(*j.follow, load(j.follow->fit->place(j.bone)));
                ++m.second;
            }
            for (auto& [who, m] : miss) {
                const auto average = m.first / static_cast<float>(m.second);
                if (XMVectorGetX(XMVector3Length(average)) >= 2e-4f) who->fit->move(storeVec(XMVector3InverseRotate(average, yawTurn(*who))));
            }
        }
        // Holds further apart than the held limbs can make up: the holder's arms - only the arms - reach the rest.
        for (const auto& r : rests) {
            XMVECTOR goal, at, leadGoal;
            restGoal(r, goal, at, leadGoal);
            if (XMVectorGetX(XMVector3Length(goal - at)) < 2e-3f) continue;
            // Only a holding hand or wrist reaches; a holder's trunk, legs or head keep their animation.
            if (r.leadSpot != spLHand && r.leadSpot != spRHand && r.leadSpot != spLWrist && r.leadSpot != spRWrist) continue;
            r.lead->fit->drive(r.leadSpot, storeVec(sceneToModel(*r.lead, leadGoal)), 1.f, 1.f, false, false);
        }
        for (const auto& j : joins) {
            XMVECTOR place, turn;
            boneGoal(j, place, turn);
            if (XMVectorGetX(XMVector3Length(place - modelToScene(*j.follow, load(j.follow->fit->place(j.bone))))) < 2e-3f) continue;
            handGoal(j, place, turn);
            j.lead->fit->settle(j.hand, inModel(*j.lead, place, turn));
        }
    };
    // ---- Weight and gravity ---------------------------------------------------------------------------------
    if (heldBody())
    // A held body carries its own weight while it is on the floor: its animation places it. As its holds lift it off,
    // that weight goes over to the holds and the body hangs from them: it swings about its pivot - the hip of a held
    // foot, ankle, knee or thigh, the shoulder of a held hand, wrist or arm, the base of the neck of a held head - till
    // its weight is under it, and sways there. Its other limbs go on with their animation wherever it hangs.
    {
        const auto pivotSlot = [](int spot) {
            switch (spot) {
            case spLHand: case spLWrist: case spLForearm: case spLElbow: case spLUpperArm: case spLShoulder: return static_cast<int>(sLUpperArm);
            case spRHand: case spRWrist: case spRForearm: case spRElbow: case spRUpperArm: case spRShoulder: return static_cast<int>(sRUpperArm);
            case spLFoot: case spLAnkle: case spLCalf: case spLKnee: case spLThigh: return static_cast<int>(sLThigh);
            case spRFoot: case spRAnkle: case spRCalf: case spRKnee: case spRThigh: return static_cast<int>(sRThigh);
            case spHead: case spNeck: return static_cast<int>(sNeck);
            default: return -1;
            }
        };
        std::vector<Performer*> carried;
        for (const auto& j : joins) if (std::find(carried.begin(), carried.end(), j.follow) == carried.end()) carried.push_back(j.follow);
        for (const auto& r : rests) if (std::find(carried.begin(), carried.end(), r.follow) == carried.end()) carried.push_back(r.follow);
        for (auto* who : carried) {
            XMVECTOR pivot = XMVectorZero();
            int count = 0;
            // It hangs from where it is held: its whole body turns about that point till its weight is under it; its
            // hip or shoulder is the joint its trunk then folds at, away from the held limb, within that joint's range.
            const auto add = [&](int spot) {
                pivot += load(who->fit->spot(spot).centre);
                ++count;
            };
            (void)pivotSlot;
            for (const auto& j : joins) if (j.follow == who) add(j.spot);
            for (const auto& r : rests) if (r.follow == who) add(r.followSpot);
            if (!count) continue;
            pivot /= static_cast<float>(count);
            const auto weight = load(who->fit->place(sPelvis)) * .35f + load(who->fit->place(sSpine1)) * .25f + load(who->fit->place(sSpine2)) * .25f +
                                load(who->fit->place(sHead)) * .15f;
            // On the floor while the lowest of it is where the animation has it; off it a few centimetres up, fully
            // hanging a hand's breadth further.
            float onFloor = std::clamp(1.f - (who->lift - .03f) / .12f, 0.f, 1.f);
            onFloor = onFloor * onFloor * (3.f - 2.f * onFloor);
            const auto below = weight - pivot;
            const float drop = XMVectorGetX(XMVector3Length(below));
            XMVECTOR goal = XMVectorZero();
            if (drop > 1e-3f) goal = turnVector(arc(below, XMVectorSet(0, -drop, 0, 0))) * ((1.f - onFloor) * (std::min)(1.f, drop / .15f));
            auto& h = who->hang;
            const double dt = s.timeline.flow() - h.at;  // a loop going round carries on
            if (!h.have || dt < -1e-6 || dt > .25) {
                h.have = true;
                XMStoreFloat3(&h.turn, goal);
                h.spin = {};
            } else if (dt > 1e-6) {
                // A pendulum's own pace for a body this size, lightly damped.
                constexpr float pace = 3.5f, damping = .3f;
                const int steps = (std::max)(1, static_cast<int>(std::ceil(dt * 240.)));
                const float h1 = static_cast<float>(dt) / steps;
                auto x = XMLoadFloat3(&h.turn), v = XMLoadFloat3(&h.spin);
                for (int k = 0; k < steps; ++k) {
                    v += ((goal - x) * (pace * pace) - v * (2.f * damping * pace)) * h1;
                    x += v * h1;
                }
                XMStoreFloat3(&h.turn, x);
                XMStoreFloat3(&h.spin, v);
            }
            h.at = s.timeline.flow();
            const auto swing = XMLoadFloat3(&h.turn);
            if (XMVectorGetX(XMVector3Length(swing)) > 1e-4f) who->fit->turnBodyAt(storeVec(pivot), storeQuat(turnOfVector(swing)));
            // Off the floor, the limbs no hold has hang toward it as far as their joints let them, in the measure the body
            // is off it; they keep the rest of their animation.
            const float fall = (1.f - onFloor) * .85f;
            if (fall > 1e-3f) {
                bool held[4]{};
                const auto mark = [&](int spot) {
                    const int arm = Fit::armOf(spot);
                    if (arm >= 0) held[arm] = true;
                    else if (spot >= spLThigh && spot <= spRFoot) held[(spot - spLThigh) % 2 == 0 ? 2 : 3] = true;
                };
                for (const auto& j : joins) if (j.follow == who) mark(j.spot);
                for (const auto& r : rests) if (r.follow == who) mark(r.followSpot);
                for (int limb = 0; limb < 4; ++limb)
                    if (!held[limb]) who->fit->dangle(limb, fall);
            }
        }
        for (auto& p : s.people)
            if (std::find(carried.begin(), carried.end(), &p) == carried.end()) p.hang.have = false;
    }
    trace("hung");
    // Kept apart where their trunks would meet, then carried to the hand again.
    separate();
    carryHeld(true);
    trace("carried");
    restAt("carried");
    // The held poses on their springs, then closed exactly once more.
    {
        constexpr float stiff = 16.f;
        const double now = s.timeline.flow();  // a loop going round carries on
        std::vector<Performer*> held;
        for (const auto& j : joins)
            for (auto* who : {j.lead, j.follow})
                if (std::find(held.begin(), held.end(), who) == held.end()) held.push_back(who);
        // Bodies a hand only rests on are eased the same way: left out, one that found another way to meet the hand
        // went there in a single frame.
        for (const auto& r : rests)
            for (auto* who : {r.lead, r.follow})
                if (std::find(held.begin(), held.end(), who) == held.end()) held.push_back(who);
        // The rotation vector nearest `near` for the same turn: past half a turn the short way round flips sides.
        const auto nearest = [](FXMVECTOR t, FXMVECTOR close) {
            const float angle = XMVectorGetX(XMVector3Length(t));
            if (angle < 1e-5f) return t;
            const auto other = t * (1.f - XM_2PI / angle);
            return XMVectorGetX(XMVector3LengthSq(other - close)) < XMVectorGetX(XMVector3LengthSq(t - close)) ? other : t;
        };
        for (auto* who : held) {
            auto& m = who->smooth;
            Fit::Output pose;
            who->fit->finish(pose);
            const auto& base = who->unlocked;
            if (pose.joints.size() != base.joints.size() || base.joints.empty()) continue;
            const std::size_t count = pose.joints.size();
            std::vector<XMVECTOR> goal(count);
            for (std::size_t i = 0; i < count; ++i)
                goal[i] = turnVector(XMQuaternionMultiply(XMQuaternionInverse(load(base.joints[i].local)), load(pose.joints[i].local)));
            auto rootGoal = turnVector(XMQuaternionMultiply(XMQuaternionInverse(load(base.rootTurn)), load(pose.rootTurn)));
            const auto moveGoal = load(pose.rootPlace) - load(base.rootPlace);
            const double dt = now - m.at;
            if (!m.have || m.turn.size() != count || dt < -1e-6 || dt > .25) {
                m.have = true;
                m.turn.resize(count);
                m.spin.assign(count, {});
                for (std::size_t i = 0; i < count; ++i) XMStoreFloat3(&m.turn[i], goal[i]);
                XMStoreFloat3(&m.rootTurn, rootGoal);
                XMStoreFloat3(&m.move, moveGoal);
                m.rootSpin = m.speed = {};
            } else if (dt > 1e-6) {
                const int steps = (std::max)(1, static_cast<int>(std::ceil(dt * 240.)));
                const float h1 = static_cast<float>(dt) / steps;
                const auto spring = [&](XMFLOAT3& valueStored, XMFLOAT3& speedStored, FXMVECTOR target) {
                    auto x = XMLoadFloat3(&valueStored), v = XMLoadFloat3(&speedStored);
                    for (int k = 0; k < steps; ++k) {
                        v += ((target - x) * (stiff * stiff) - v * (2.f * stiff)) * h1;
                        x += v * h1;
                    }
                    XMStoreFloat3(&valueStored, x);
                    XMStoreFloat3(&speedStored, v);
                };
                for (std::size_t i = 0; i < count; ++i) spring(m.turn[i], m.spin[i], nearest(goal[i], XMLoadFloat3(&m.turn[i])));
                spring(m.rootTurn, m.rootSpin, nearest(rootGoal, XMLoadFloat3(&m.rootTurn)));
                spring(m.move, m.speed, moveGoal);
            }
            m.at = now;
            Fit::Output eased = base;
            for (std::size_t i = 0; i < count; ++i)
                eased.joints[i].local = storeQuat(XMQuaternionMultiply(load(base.joints[i].local), turnOfVector(XMLoadFloat3(&m.turn[i]))));
            eased.rootTurn = storeQuat(XMQuaternionMultiply(load(base.rootTurn), turnOfVector(XMLoadFloat3(&m.rootTurn))));
            eased.rootPlace = storeVec(load(base.rootPlace) + XMLoadFloat3(&m.move));
            who->fit->adopt(eased);
        }
        // Exact again from the eased poses, by the short ways only - the hand's arm, the held foot's or hand's limb, or
        // the held body for a head or neck - since what is left is small: what the easing left.
        // From the eased poses, the held body is carried onto the holder's hand exactly once more: the little the easing
        // left, so small and smooth. A limb a hand only rests on keeps its eased swing: closed again exactly, a limb
        // pulled past the end of its range could swing to the far side of it in one frame, where it eases there instead;
        // the body and the holder's arm take up the difference.
        carryHeld(false);
    }
    // A held neck's contact sits on the top of the chest rather than on the neck bone itself; the little that leaves
    // between it and the closed hand is closed by the held body.
    for (const auto& j : joins) {
        if (j.spot != spNeck) continue;
        const auto ball = j.follow->fit->spot(j.spot);
        const auto grip = modelToScene(*j.lead, load(j.lead->fit->gripPoint(j.side, ball.radius + j.gap)));
        const auto miss = grip - modelToScene(*j.follow, load(ball.centre));
        if (XMVectorGetX(XMVector3Length(miss)) > 5e-4f) j.follow->fit->move(storeVec(XMVector3InverseRotate(miss, yawTurn(*j.follow))));
    }
    trace("eased");
    restAt("eased");
    // The fingers close around what the hand holds, resting holds too.
    for (const auto& r : rests) {
        const int side = r.leadSpot == spLHand ? 0 : r.leadSpot == spRHand ? 1 : -1;
        if (side < 0 || !gripsAround(r.followSpot)) continue;
        const auto ball = r.follow->fit->spot(r.followSpot);
        r.lead->fit->grip(side, r.lead->fit->palm(side), r.lead->fit->palmAcross(side), ball.radius, 1.f, false);
    }
    for (const auto& j : joins)
        if (gripsAround(j.spot)) {
            const auto ball = j.follow->fit->spot(j.spot);
            j.lead->fit->grip(j.side, j.lead->fit->palm(j.side), j.lead->fit->palmAcross(j.side), ball.radius, 1.f, false);
        }

    // How far the holds have lifted each held body off the floor, for its weight next frame.
    for (auto& p : s.people) p.lift = 0.f;
    for (const auto& j : joins) j.follow->lift = (std::max)(0.f, j.follow->fit->lowest() - j.follow->animLowest);
    for (const auto& r : rests) r.follow->lift = (std::max)(0.f, r.follow->fit->lowest() - r.follow->animLowest);
    s.holdProbes.clear();
    for (const auto& x : active) {
        auto& p = s.people[static_cast<std::size_t>(x.first)];
        auto& q = s.people[static_cast<std::size_t>(x.second)];
        const int slotA = jointOfSpot(x.a), slotB = jointOfSpot(x.b);
        if (!p.binding || !q.binding || p.binding->bone[slotA] < 0 || q.binding->bone[slotB] < 0) continue;
        const auto worldA = sceneToWorld(s, modelToScene(p, load(p.fit->place(slotA))));
        const auto worldB = sceneToWorld(s, modelToScene(q, load(q.fit->place(slotB))));
        Scene::HoldProbe probe{p.cast.actor, q.cast.actor, p.binding->bone[slotA], q.binding->bone[slotB], storeVec(worldA), storeVec(worldB),
                               XMVectorGetX(XMVector3Length(worldA - worldB))};
        const bool limbB = (slotB >= sLUpperArm && slotB <= sRHand && slotB != sRClavicle) || (slotB >= sLThigh && slotB <= sRToe);
        const std::array<int, 3> chainSlots{sPelvis, limbB ? slotB - 2 : sSpine2, limbB ? slotB - 1 : sNeck};
        for (std::size_t k = 0; k < 3; ++k) {
            const int slot = chainSlots[k];
            if (slot < 0 || q.binding->bone[slot] < 0) continue;
            probe.chain[k] = q.binding->bone[slot];
            probe.chainMeant[k] = storeVec(sceneToWorld(s, modelToScene(q, load(q.fit->place(slot)))));
        }
        s.holdProbes.push_back(probe);
    }
    for (const auto& x : active) {
        {
            auto& p = s.people[static_cast<std::size_t>(x.first)];
            auto& q = s.people[static_cast<std::size_t>(x.second)];
            const auto ballA = p.fit->spot(x.a), ballB = q.fit->spot(x.b);
            const float between = XMVectorGetX(XMVector3Length(modelToScene(p, load(ballA.centre)) - modelToScene(q, load(ballB.centre))));
            s.lockGaps[static_cast<std::size_t>(x.lock - s.pack->locks.data())] = between - ballA.radius - ballB.radius;
        }
        if (x.first == x.second || x.lock->spacing <= 0.f || x.lock->mover == Lock::Mover::neither) continue;
        XMVECTOR firstGoal, secondGoal, firstAt, secondAt;
        goals(x, firstGoal, secondGoal, firstAt, secondAt);
        const auto missing = XMVectorSetY(firstGoal - firstAt, 0.f);
        if (XMVectorGetX(XMVector3Length(missing)) < .005f) continue;
        // Who comes over: the one who reaches, or both half way; the scene's first character stays when it can.
        const bool both = x.lock->mover == Lock::Mover::both;
        int mover = x.lock->mover == Lock::Mover::second ? x.second : x.first;
        if (both && x.first == 0) mover = x.second;
        const auto step = mover == x.first ? missing : -missing;
        pull[static_cast<std::size_t>(mover)] += step * x.weight;
        total[static_cast<std::size_t>(mover)] += x.weight;
        reach[static_cast<std::size_t>(mover)] = (std::min)(reach[static_cast<std::size_t>(mover)], x.lock->spacing);
    }
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        auto& p = s.people[i];
        auto offset = XMVectorSet(p.lockX, 0, p.lockZ, 0);
        if (total[i] > 0.f) {
            const auto step = pull[i] / total[i] * (1.f - std::exp(-passed / .2f));
            offset = XMVector3ClampLength(offset + step, 0.f, reach[i]);
        } else offset *= std::exp(-passed / (s.exact ? exactReturn : 1.5f));
        p.lockX = XMVectorGetX(offset);
        p.lockZ = XMVectorGetZ(offset);
    }
}

// ---- The simulated skeleton ---------------------------------------------------------------------------------------
// Holds are solved on simulated bodies (core/sim.h, docs/simulated-skeleton.md), each character's own skeleton at their
// own bone lengths; the game's skeleton then takes their pose exactly. [Debug] SimSkeleton=0 (or FAPS_SIM_SKELETON=0)
// goes back to solving holds on the fitted pose itself.
bool simulatedHolds() {
    static const int forced = [] {
        if (const char* value = std::getenv("FAPS_SIM_SKELETON")) return std::atoi(value) != 0 ? 1 : 0;
        return -1;
    }();
    return forced >= 0 ? forced == 1 : simSettings().on;
}

// The simulated bone a spot rides on: where on the body it is held.
int simSlotOf(int spot) {
    switch (spot) {
    case spHead: return sHead;
    case spNeck: return sNeck;
    case spChest: case spLBreast: case spRBreast: case spBack: return sSpine2;
    case spBelly: return sSpine;
    case spLShoulder: case spLUpperArm: case spLElbow: return sLUpperArm;
    case spRShoulder: case spRUpperArm: case spRElbow: return sRUpperArm;
    case spLForearm: case spLWrist: return sLForearm;
    case spRForearm: case spRWrist: return sRForearm;
    case spLHand: return sLHand;
    case spRHand: return sRHand;
    case spLThigh: case spLKnee: return sLThigh;
    case spRThigh: case spRKnee: return sRThigh;
    case spLCalf: case spLAnkle: return sLCalf;
    case spRCalf: case spRAnkle: return sRCalf;
    case spLFoot: return sLFoot;
    case spRFoot: return sRFoot;
    default: return sPelvis;
    }
}

// From the pivot to a held bone: the joints the hold has rather than the animation - the shoulder, elbow and wrist of a
// held hand, the hip, knee and ankle of a held foot, the neck of a held head.
std::vector<int> heldChain(int slot) {
    switch (slot) {
    case sLHand: return {sLUpperArm, sLForearm, sLHand};
    case sRHand: return {sRUpperArm, sRForearm, sRHand};
    case sLForearm: return {sLUpperArm, sLForearm};
    case sRForearm: return {sRUpperArm, sRForearm};
    case sLUpperArm: return {sLUpperArm};
    case sRUpperArm: return {sRUpperArm};
    case sLFoot: return {sLThigh, sLCalf, sLFoot, sLToe};
    case sRFoot: return {sRThigh, sRCalf, sRFoot, sRToe};
    case sLCalf: return {sLThigh, sLCalf};
    case sRCalf: return {sRThigh, sRCalf};
    case sLThigh: return {sLThigh};
    case sRThigh: return {sRThigh};
    case sHead: return {sNeck, sHead};
    case sNeck: return {sNeck};
    default: return {};
    }
}

// The simulated skeleton's settings, kept under [Simulation] (config.h: FAPS\Settings.ini over FAPS.ini); numbers as plain decimals, switches 0 or 1. One
// table for the file, the Settings window's names and the SDK: each with its key, what it is called, where it shows,
// and the range it takes. TrackPoses and SimSkeleton under [Debug] are read once too, for files written before.
struct SimField {
    const char* key;
    const char* label;
    const char* group;
    bool* flag;
    float* value;
    float low, high;
};
std::vector<SimField> simFields(SimSettings& s) {
    const char* holds = TR_MARK("Holds and bodies");
    const char* limits = TR_MARK("Advanced: rotation limits");
    const char* solve = TR_MARK("Advanced: solver");
    const char* buffers = TR_MARK("Advanced: buffers and thresholds");
    const char* easing = TR_MARK("Advanced: easing and blending");
    const char* fitting = TR_MARK("Advanced: fitting");
    const char* faces = TR_MARK("Advanced: faces");
    return {{"On", TR_MARK("Simulated skeletons"), holds, &s.on, nullptr, 0, 1},
            {"Speed", TR_MARK("Response speed"), holds, nullptr, &s.speed, .25f, 4.f},
            {"Gravity", TR_MARK("Gravity"), holds, &s.gravity, nullptr, 0, 1},
            {"GravityStrength", TR_MARK("Gravity strength"), holds, nullptr, &s.gravityScale, 0.f, 3.f},
            {"JointLimits", TR_MARK("Joint limits"), holds, &s.limits, nullptr, 0, 1},
            {"EndStiffness", TR_MARK("Stiff near the end of range"), holds, nullptr, &s.endStiffness, 0.f, 4.f},
            {"Damping", TR_MARK("Damping"), holds, &s.damping, nullptr, 0, 1},
            {"LimbDamping", TR_MARK("Limb damping"), holds, nullptr, &s.jointDamping, 0.f, 4.f},
            {"SwingDamping", TR_MARK("Swing damping"), holds, nullptr, &s.swingDamping, 0.f, 4.f},
            {"ReturnDamping", TR_MARK("Back to the animation"), holds, nullptr, &s.returnDamping, 0.f, 4.f},
            {"FloorCushion", TR_MARK("Floor cushion"), holds, &s.cushion, nullptr, 0, 1},
            {"KeepApart", TR_MARK("Bodies keep apart"), holds, &s.apart, nullptr, 0, 1},
            {"GripTurn", TR_MARK("Grip keeps the part's turn"), holds, nullptr, &s.gripTurn, 0.f, 3.f},
            {"ExactHolds", TR_MARK("Holds close exactly"), holds, &s.exact, nullptr, 0, 1},
            {"HolderWrist", TR_MARK("Holding wrist keeps its animation"), holds, nullptr, &s.holderWrist, 0.f, 1.f},
            {"HeldPlace", TR_MARK("Held body keeps its place"), holds, nullptr, &s.heldPlace, 0.f, 1.f},
            {"HeldLimb", TR_MARK("Held limb keeps its animation"), holds, nullptr, &s.heldLimb, 0.f, 1.f},
            {"LetGoTime", TR_MARK("Let go: simulated for"), holds, nullptr, &s.letGoTime, 0.f, 10.f},
            {"LogFrames", TR_MARK("Log every frame"), holds, &s.log, nullptr, 0, 1},
            // Translators: how far each may bend.
            {"RangeSpine", TR_MARK("Spine"), limits, nullptr, &s.rangeSpine, .1f, 3.f},
            {"RangeNeck", TR_MARK("Neck and head"), limits, nullptr, &s.rangeNeck, .1f, 3.f},
            {"RangeShoulders", TR_MARK("Shoulders"), limits, nullptr, &s.rangeShoulders, .1f, 3.f},
            {"RangeElbows", TR_MARK("Elbows"), limits, nullptr, &s.rangeElbows, .1f, 3.f},
            {"RangeWrists", TR_MARK("Wrists"), limits, nullptr, &s.rangeWrists, .1f, 3.f},
            {"RangeHips", TR_MARK("Hips"), limits, nullptr, &s.rangeHips, .1f, 3.f},
            {"RangeKnees", TR_MARK("Knees"), limits, nullptr, &s.rangeKnees, .1f, 3.f},
            {"RangeAnkles", TR_MARK("Ankles and toes"), limits, nullptr, &s.rangeAnkles, .1f, 3.f},
            {"RangeTwist", TR_MARK("Twist of every joint"), limits, nullptr, &s.rangeTwist, .1f, 3.f},
            {"SoftFrom", TR_MARK("Ends stiffen from"), limits, nullptr, &s.softFrom, .3f, 1.f},
            // Translators: how the simulation works each frame out: in so many rounds, none moving anything further than so much.
            {"Rounds", TR_MARK("Rounds a frame"), solve, nullptr, &s.rounds, 1.f, 20.f},
            {"StepLimit", TR_MARK("Largest step a round"), solve, nullptr, &s.stepLimit, .02f, .5f},
            {"HoldFirmness", TR_MARK("Hold firmness"), solve, nullptr, &s.holdFirmness, .1f, 5.f},
            {"KeepSpeed", TR_MARK("Speed kept a frame"), solve, nullptr, &s.keepSpeed, .5f, 1.f},
            // Translators: a cut is where an animation jumps from one pose to another.
            {"CutDistance", TR_MARK("A cut: joints jumping"), buffers, nullptr, &s.cutDistance, .1f, 2.f},
            {"LiftStart", TR_MARK("Weight lifts from"), buffers, nullptr, &s.liftStart, 0.f, .2f},
            {"LiftFull", TR_MARK("Weight fully lifted at"), buffers, nullptr, &s.liftFull, .02f, .5f},
            // Translators: when a hold counts as stuck, by how far apart it is, how far turned, and for how many frames.
            {"StuckGap", TR_MARK("Stuck: held parts apart"), buffers, nullptr, &s.stuckGap, .005f, .2f},
            {"StuckTurn", TR_MARK("Stuck: grip turned"), buffers, nullptr, &s.stuckTurn, 5.f, 90.f},
            {"StuckFrames", TR_MARK("Stuck: for frames"), buffers, nullptr, &s.stuckFrames, 1.f, 30.f},
            {"SettleDrift", TR_MARK("Let go: back within"), buffers, nullptr, &s.settleDrift, .002f, .1f},
            {"CushionZone", TR_MARK("Floor cushion depth"), buffers, nullptr, &s.cushionZone, .02f, .5f},
            {"TrunkSpacing", TR_MARK("Trunk spacing"), buffers, nullptr, &s.trunkSpacing, 0.f, 2.f},
            {"HoldEase", TR_MARK("Holds come and go"), easing, nullptr, &s.holdEase, 0.f, 4.f},
            {"JumpBlend", TR_MARK("After a jump, blend over"), easing, nullptr, &s.jumpBlend, 0.f, 2.f},
            {"JumpEase", TR_MARK("After a jump, blend along"), easing, nullptr, &s.jumpEase, 0.f, 4.f},
            {"LetGoBlend", TR_MARK("Let go far off, blend over"), easing, nullptr, &s.letGoBlend, 0.f, 2.f},
            {"FitFloor", TR_MARK("Feet meet the floor"), fitting, &s.fitFloor, nullptr, 0, 1},
            {"FitContacts", TR_MARK("Hands keep their contacts"), fitting, &s.fitContacts, nullptr, 0, 1},
            {"FitClearance", TR_MARK("Arms and thighs stay out of the body"), fitting, &s.fitClearance, nullptr, 0, 1},
            {"SharedScale", TR_MARK("Characters share one scale"), fitting, &s.sharedScale, nullptr, 0, 1},
            {"MeasureGirth", TR_MARK("Body shape from shaping mods"), fitting, &s.measureGirth, nullptr, 0, 1},
            {"Faces", TR_MARK("Expressions"), faces, &s.faces, nullptr, 0, 1},
            {"FaceStrength", TR_MARK("Expression strength"), faces, nullptr, &s.faceStrength, 0.f, 2.f},
            {"FaceChoice", TR_MARK("Faces play"), faces, nullptr, &s.faceChoice, 0.f, 2.f},
            {"FaceGentle", TR_MARK("Softer and Gentle: strength"), faces, nullptr, &s.faceGentle, .1f, 1.f}};
}

std::wstring wide(const char* text) { return std::wstring(text, text + std::strlen(text)); }

bool simLoaded = false;
void loadSimSettings() {
    if (simLoaded) return;
    simLoaded = true;
    auto& s = simSettings();
    s.on = config::number(L"Debug", L"SimSkeleton", 1) != 0;
    s.log = config::number(L"Debug", L"TrackPoses", 0) != 0;
    for (const auto& f : simFields(s)) {
        const auto text = config::text(L"Simulation", wide(f.key).c_str());
        if (text.empty()) continue;
        if (f.flag) *f.flag = _wtoi(text.c_str()) != 0;
        if (f.value) *f.value = std::clamp(static_cast<float>(_wtof(text.c_str())), f.low, f.high);
    }
}

// Saved to FAPS\Settings.ini, only what differs from the shipped FAPS.ini (config.h).
void saveSimSettings() {
    auto& s = simSettings();
    SimSettings made{};  // FAPS's own values, for a key FAPS.ini does not have
    const auto fields = simFields(s), defaults = simFields(made);
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto key = wide(fields[i].key);
        if (fields[i].flag) config::save(L"Simulation", key.c_str(), *fields[i].flag ? 1 : 0, *defaults[i].flag ? 1 : 0);
        else config::save(L"Simulation", key.c_str(), *fields[i].value, *defaults[i].value);
    }
    // The older names under [Debug] give way to On and LogFrames once saved.
    config::remove(L"Debug", L"SimSkeleton");
    config::remove(L"Debug", L"TrackPoses");
}

// Every hold of the scene: its pack's, then those added while it plays.
std::vector<Lock> allLocks(const Scene& s) {
    auto all = s.pack->locks;
    if (const auto lap = s.timeline.lap(); lap.carries())
        for (auto& hold : all) hold = carriedLock(s, hold, lap);
    // Added holds keep the live clock: put on the timeline's as far into them as they are now.
    const double now = s.timeline.time();
    for (auto hold : s.liveLocks) {
        hold.start = static_cast<float>(now - (s.liveClock - hold.start));
        all.push_back(hold);
    }
    return all;
}
// A hold's number for others: the pack's from 1, those added by their ids.
std::uint32_t holdNumber(const Scene& s, std::size_t index) {
    return index < s.pack->locks.size() ? static_cast<std::uint32_t>(index + 1) : s.liveLockIds[index - s.pack->locks.size()];
}
// Exact alignment lets go of the pack's holds. They keep their places in every list, so nobody else's hold changes its
// number.
bool letGoForExact(const Scene& s, std::size_t index) { return s.exact && index < s.pack->locks.size(); }

void simulateLocks(Scene& s, float passed) {
    const auto locks = allLocks(s);
    const int count = static_cast<int>(s.people.size());
    for (auto& p : s.people) {
        p.lockedArm = {};
        p.lockShare = 0.f;
        p.wasSimulated = p.simulated;
        p.simulated = false;
    }
    s.lockGaps.assign(locks.size(), std::numeric_limits<float>::quiet_NaN());
    if (s.simGrips.size() != locks.size()) s.simGrips.assign(locks.size(), {});
    s.simLine.clear();
    s.holdProbes.clear();
    const double now = s.timeline.time();
    // A jump in the timeline starts every body again from its animation.
    // (On the clock as played: a loop going round carries on, as its clip does.)
    const double flow = s.timeline.flow();
    const bool jumped = s.simAt < 0. || flow < s.simAt - 1e-6 || flow > s.simAt + .5;
    s.simAt = flow;

    // This moment's holds: who leads (whose part the other's follows) and who follows.
    struct Active {
        std::size_t index;
        const Lock* lock;
        int lead, follow, leadSpot, followSpot;
        float weight;      // how far it is on, coming in and letting go
        float in, grip;    // coming in, and letting go
        bool leads;  // the leader's animation is not bent for it (all but holds that meet half way)
    };
    std::vector<Active> active;
    {
        std::vector<bool> on(locks.size(), false);
        const auto usable = [](const Performer& p) { return p.cast.actor && p.sampled && p.fit && p.fit->measured() && p.binding; };
        for (std::size_t i = 0; i < locks.size(); ++i) {
            const auto& lock = locks[i];
            if (lock.mover == Lock::Mover::neither || letGoForExact(s, i)) continue;
            const float w = lockWeight(lock, now);
            const int a = spotIndex(lock.part), b = spotIndex(lock.otherPart);
            if (w <= 1e-3f || a < 0 || b < 0 || lock.role < 0 || lock.other < 0 || lock.role >= count || lock.other >= count) continue;
            if (lock.role == lock.other && a == b) continue;
            if (!usable(s.people[static_cast<std::size_t>(lock.role)]) || !usable(s.people[static_cast<std::size_t>(lock.other)])) continue;
            const bool firstLeads = lock.mover != Lock::Mover::first;
            float in = 1.f, grip = 1.f;
            lockPhases(lock, now, in, grip);
            active.push_back({i, &lock, firstLeads ? lock.role : lock.other, firstLeads ? lock.other : lock.role, firstLeads ? a : b,
                              firstLeads ? b : a, w, in, grip, lock.mover != Lock::Mover::both});
            on[i] = true;
        }
        // A hold in two blocks, one to the end of a lap and one from its start: the second goes on with the first's grip.
        if (s.seam)
            for (std::size_t i = 0; i < on.size(); ++i)
                for (std::size_t j = 0; j < on.size() && !on[i] && s.simGrips[i].have; ++j)
                    if (on[j] && !s.simGrips[j].have && locks[i].role == locks[j].role && locks[i].other == locks[j].other && locks[i].part == locks[j].part &&
                        locks[i].otherPart == locks[j].otherPart && locks[i].mover == locks[j].mover) {
                        s.simGrips[j] = s.simGrips[i];
                        s.events.push_back({FAPS_EVENT_HOLD_BEGAN, holdNumber(s, j)});
                        break;
                    }
        for (std::size_t i = 0; i < on.size(); ++i)
            if (!on[i] && s.simGrips[i].have) {
                s.simGrips[i].have = false;
                s.events.push_back({FAPS_EVENT_HOLD_ENDED, holdNumber(s, i)});
            }
    }

    // Characters joined by holds, directly or through others, are solved together.
    std::vector<int> root(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) root[static_cast<std::size_t>(i)] = i;
    const auto find = [&](int i) {
        while (root[static_cast<std::size_t>(i)] != i) i = root[static_cast<std::size_t>(i)] = root[static_cast<std::size_t>(root[static_cast<std::size_t>(i)])];
        return i;
    };
    std::vector<bool> involved(static_cast<std::size_t>(count), false);
    for (const auto& x : active) {
        root[static_cast<std::size_t>(find(x.lead))] = find(x.follow);
        involved[static_cast<std::size_t>(x.lead)] = involved[static_cast<std::size_t>(x.follow)] = true;
    }
    // A body let go goes on being simulated on its own - falling, if it is off the floor, till the floor has it, then
    // coming back to its animation over a moment - till it is within a centimetre of its animation (three seconds at
    // most); then its animation has it again.
    for (int i = 0; i < count; ++i) {
        auto& p = s.people[static_cast<std::size_t>(i)];
        if (involved[static_cast<std::size_t>(i)]) {
            p.simLetGo = 0.f;
            continue;
        }
        // (Not for exact alignment: that is over to the animation there and then, by a blend - see tick.)
        if (!p.wasSimulated || jumped || (s.exact && s.exactTurned) || !p.fit || !p.fit->measured() || !p.binding || !p.sim.started()) continue;
        p.simLetGo += (std::max)(passed, 0.f);
        if ((p.sim.support < .95f || p.simDrift > simSettings().settleDrift) && p.simLetGo < simSettings().letGoTime) involved[static_cast<std::size_t>(i)] = true;
    }
    const auto sceneFrame = [&](const Performer& p, int slot, XMVECTOR& place, XMVECTOR& turn) {
        place = modelToScene(p, load(p.fit->place(slot)));
        turn = XMQuaternionNormalize(XMQuaternionMultiply(load(p.fit->referenceTurn(slot)), yawTurn(p)));
    };
    const auto handSide = [](int spot) { return spot == spLHand ? 0 : spot == spRHand ? 1 : -1; };

    // The holding hand takes hold as a hand would of that part - palm onto it, fingers round it, the thumb whichever
    // way the animation's hand was nearer - when the hold begins, and keeps that turn at its wrist for the whole hold,
    // on top of the animation's own turn of the hand each frame.
    std::map<std::pair<int, int>, Quat> handBefore;
    for (const auto& x : active) {
        const int side = handSide(x.leadSpot);
        if (side < 0 || x.lead == x.follow || !gripsAround(x.followSpot)) continue;
        const int hand = side ? sRHand : sLHand;
        auto& lead = s.people[static_cast<std::size_t>(x.lead)];
        if (lead.binding->bone[hand] >= 0) handBefore.try_emplace({x.lead, hand}, lead.fit->localTurn(hand));
    }
    for (const auto& x : active) {
        auto& grip = s.simGrips[x.index];
        if (grip.have) continue;
        auto& lead = s.people[static_cast<std::size_t>(x.lead)];
        auto& follow = s.people[static_cast<std::size_t>(x.follow)];
        grip.slotA = simSlotOf(x.followSpot);
        grip.slotB = simSlotOf(x.leadSpot);
        if (follow.binding->at[grip.slotA] < 0) grip.slotA = sPelvis;
        if (lead.binding->at[grip.slotB] < 0) grip.slotB = sPelvis;
        const auto ballF = follow.fit->spot(x.followSpot), ballL = lead.fit->spot(x.leadSpot);
        const int side = handSide(x.leadSpot);
        const bool closes = side >= 0 && x.lead != x.follow && gripsAround(x.followSpot) && lead.binding->bone[side ? sRHand : sLHand] >= 0;
        grip.side = closes ? side : -1;
        grip.radius = ballF.radius;
        // The held spot exactly as it sits on its joints, and on the leading body: the closed hand's grip, or the
        // leading part's surface on the held part's side.
        grip.pointA = follow.fit->spotFrame(x.followSpot);
        if (closes) {
            const int hand = side ? sRHand : sLHand;
            const auto before = lead.fit->localTurn(hand);
            const auto axis = XMVector3Rotate(load(follow.fit->spotAxis(x.followSpot)), yawTurn(follow));
            const auto centre = sceneToModel(lead, modelToScene(follow, load(ballF.centre)));
            lead.fit->grip(side, storeVec(centre), storeVec(XMVector3InverseRotate(axis, yawTurn(lead))), ballF.radius, 1.f, true);
            grip.wrist = storeQuat(XMQuaternionNormalize(XMQuaternionMultiply(load(lead.fit->localTurn(hand)), XMQuaternionInverse(load(before)))));
            XMVECTOR handPlace, handTurn;
            sceneFrame(lead, hand, handPlace, handTurn);
            const auto held = modelToScene(lead, load(lead.fit->gripPoint(side, ballF.radius + x.lock->gap)));
            grip.pointB = pointOnJoint(hand, storeVec(XMVector3InverseRotate(held - handPlace, handTurn)));
            grip.turns = true;
        } else {
            // Surfaces meet: the held part's middle is kept one part's and one hand's (or other part's) size from the
            // leading part's middle, on the side it lay as the hold began - fixed to the leading part, so it follows it
            // and never flips from one side to the other - nudged as the hold asks. The held part may turn about its
            // own middle; the two never sink into each other.
            const auto leadCentre = modelToScene(lead, load(ballL.centre)), followCentre = modelToScene(follow, load(ballF.centre));
            auto apart = followCentre - leadCentre;
            const auto facing = yawTurn(s.people[static_cast<std::size_t>(x.lock->other)]);
            if (XMVectorGetX(XMVector3Length(apart)) < 1e-4f) apart = XMVector3Rotate(XMVectorSet(0, 0, 1, 0), facing);
            const auto way = XMVector3Normalize(apart);
            const auto nudge = XMVector3Rotate(XMVectorSet(x.lock->x, x.lock->y, -x.lock->z, 0), facing);
            // (The nudge is the first character's part's, from the second's.)
            const auto from = way * (ballL.radius + ballF.radius + x.lock->gap) + nudge * (x.follow == x.lock->role ? 1.f : -1.f);
            grip.pointB = lead.fit->spotFrame(x.leadSpot);
            XMVECTOR partPlace, partTurn;
            sceneFrame(lead, grip.pointB.turn, partPlace, partTurn);
            grip.pointB.offset = storeVec(load(grip.pointB.offset) + XMVector3InverseRotate(from, partTurn));
            // A hand on a head or a foot holds it as it holds a hand: it turns with the hand. Elsewhere a hand, or any
            // other part, only rests on what it holds.
            grip.turns = side >= 0 && x.lead != x.follow && fusedSlot(x.followSpot) >= 0;
        }
        XMVECTOR pa, ta, pb, tb;
        sceneFrame(follow, grip.slotA, pa, ta);
        sceneFrame(lead, grip.slotB, pb, tb);
        grip.turnB = storeQuat(XMQuaternionNormalize(XMQuaternionMultiply(ta, XMQuaternionInverse(tb))));
        grip.have = true;
        s.events.push_back({FAPS_EVENT_HOLD_BEGAN, holdNumber(s, x.index)});
        LOG("[sim] hold %zu begins: role %d's %s in role %d's %s, %s", x.index + 1, x.follow + 1, x.lock->mover == Lock::Mover::first ? x.lock->part.c_str() : x.lock->otherPart.c_str(),
            x.lead + 1, x.lock->mover == Lock::Mover::first ? x.lock->otherPart.c_str() : x.lock->part.c_str(), closes ? "the hand closing round it" : "resting");
    }
    for (const auto& x : active) {
        const auto& grip = s.simGrips[x.index];
        if (!grip.have || grip.side < 0) continue;
        const int hand = grip.side ? sRHand : sLHand;
        const auto found = handBefore.find({x.lead, hand});
        if (found == handBefore.end()) continue;
        // As the hold comes in, so does the grip.
        const auto wrist = XMQuaternionSlerp(XMQuaternionIdentity(), load(grip.wrist), x.weight);
        s.people[static_cast<std::size_t>(x.lead)].fit->setLocalTurn(hand, storeQuat(XMQuaternionMultiply(wrist, load(found->second))));
    }

    // Each simulated body takes its animation this frame.
    for (int i = 0; i < count; ++i) {
        if (!involved[static_cast<std::size_t>(i)]) continue;
        auto& p = s.people[static_cast<std::size_t>(i)];
        if (!p.sim.built() || p.simFit != p.fit.get()) {
            p.sim.build(*p.fit);
            p.simFit = p.fit.get();
        }
        if (!p.wasSimulated || jumped) {
            p.sim.reset();
            p.sim.support = 1.f;
        }
        SimPose anim;
        anim.hips = storeVec(modelToScene(p, load(p.fit->place(sPelvis))));
        for (int slot = 0; slot < sFingers; ++slot)
            anim.turn[static_cast<std::size_t>(slot)] = storeQuat(XMQuaternionNormalize(XMQuaternionMultiply(load(p.fit->referenceTurn(slot)), yawTurn(p))));
        const int cutsBefore = p.sim.cuts();
        p.sim.animate(anim, (std::max)(passed, 1.f / 240.f));
        if (p.sim.cuts() != cutsBefore) {
            // Started again from its animation, it stands (sits, lies) as its animation does: its weight on the floor.
            p.sim.support = 1.f;
            p.simStuck = 0;
            s.events.push_back({FAPS_EVENT_CUT, static_cast<std::uint32_t>(i + 1)});
            LOG("[sim] role %d's animation cut away: the body starts again from it", i + 1);
        }
    }

    // Who leads, how strongly each joint keeps to its animation, and how much of each body the floor holds up.
    const float dt = (std::max)(passed, 0.f);
    for (int i = 0; i < count; ++i) {
        if (!involved[static_cast<std::size_t>(i)]) continue;
        auto& p = s.people[static_cast<std::size_t>(i)];
        auto& body = p.sim;
        float heldShare = 0.f;
        bool holds = false;
        for (const auto& x : active) {
            if (x.lead == x.follow) continue;
            if (x.follow == i || (!x.leads && x.lead == i)) heldShare = (std::max)(heldShare, x.weight);
            if (x.lead == i && x.leads) holds = true;
        }
        body.leads = holds && heldShare <= 0.f;
        // Off the floor by as much as the holds lift its lowest part over where its animation has it.
        const float lift = (std::max)(0.f, body.lowest(false) - body.lowest(true));
        const float liftStart = simSettings().liftStart, liftSpan = (std::max)(simSettings().liftFull - liftStart, .005f);
        float floorHolds = std::clamp(1.f - (lift - liftStart) / liftSpan, 0.f, 1.f);
        floorHolds = floorHolds * floorHolds * (3.f - 2.f * floorHolds);
        // (no faster than over two thirds of a second, at the speed as first made)
        const float handOver = 1.5f * std::clamp(simSettings().speed, .05f, 20.f) * dt;
        body.support = body.leads ? 1.f : std::clamp(floorHolds, body.support - handOver, body.support + handOver);
        body.floor = body.lowest(true) - .01f;
        if (body.leads) {
            body.limbDamping = 1.f;
            body.authority.fill(1.f);
            // The holding wrists give a little first, when what they hold cannot turn as far as the hand does; the arms,
            // when they must, hold to their animation more firmly.
            for (const auto& x : active) {
                const int side = handSide(x.leadSpot);
                if (x.lead != i || side < 0) continue;
                body.authority[static_cast<std::size_t>(side ? sRUpperArm : sLUpperArm)] = 2.f;
                for (const int slot : {side ? sRHand : sLHand, side ? sRForearm : sLForearm})
                    body.authority[static_cast<std::size_t>(slot)] =
                        (std::min)(body.authority[static_cast<std::size_t>(slot)], 1.f - (1.f - simSettings().holderWrist) * x.weight);
            }
            continue;
        }
        // While a hold comes or goes, its held limb is handed between the hold and the animation; damped as a settled
        // hold is, it shook as the hold let go, frame by frame (a lifted ankle, up to 25 mm a frame). Half as much
        // damping again at a hold's halfway point, none extra once it is fully on or off.
        float changing = 0.f;
        for (const auto& x : active)
            if (x.follow == i || (!x.leads && x.lead == i)) changing = (std::max)(changing, 4.f * x.weight * (1.f - x.weight));
        body.limbDamping = 1.f + .5f * std::clamp(changing, 0.f, 1.f);
        const float own = .3f + .7f * body.support;
        body.authority.fill(own);
        // Its place is the holds' as much as its animation's, as far as it is held.
        body.authority[sPelvis] = 1.f - (1.f - simSettings().heldPlace) * heldShare;
        // From the pivot to the held part the hold has the limb.
        for (const auto& x : active) {
            for (const auto& [who, spot] : {std::pair{x.follow, x.followSpot}, std::pair{x.leads ? -1 : x.lead, x.leadSpot}}) {
                if (who != i) continue;
                for (const int slot : heldChain(simSlotOf(spot))) {
                    auto& a = body.authority[static_cast<std::size_t>(slot)];
                    a = (std::min)(a, own + (simSettings().heldLimb - own) * x.weight);
                }
            }
        }
    }

    // Each group solved together, and every body in it posed so.
    std::map<int, std::vector<int>> groups;
    for (int i = 0; i < count; ++i)
        if (involved[static_cast<std::size_t>(i)]) groups[find(i)].push_back(i);
    char part[200];
    for (auto& [top, members] : groups) {
        std::vector<SimBody*> bodies;
        std::map<int, int> at;
        for (const int i : members) {
            at[i] = static_cast<int>(bodies.size());
            bodies.push_back(&s.people[static_cast<std::size_t>(i)].sim);
        }
        std::vector<SimHold> holds;
        std::vector<std::size_t> holdNumbers;
        for (const auto& x : active) {
            const auto& grip = s.simGrips[x.index];
            if (!grip.have || find(x.lead) != top) continue;
            holdNumbers.push_back(x.index);
            SimHold h;
            h.a = at[x.follow];
            h.slotA = grip.slotA;
            h.pointA = grip.pointA;
            h.b = at[x.lead];
            h.slotB = grip.slotB;
            h.pointB = grip.pointB;
            h.turnB = grip.turnB;
            h.turns = grip.turns;
            h.weight = x.in;
            h.grip = x.grip;
            holds.push_back(h);
        }
        const auto began = std::chrono::steady_clock::now();
        const auto report = solveGroup(bodies, holds, dt > 0.f ? dt : 1.f / 60.f);
        const double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() * 1000.;
        std::snprintf(part, sizeof part, " | group of %zu: %zu holds, %.1f mm apart before the last step, turned %.1f deg, clamped %.2f, %d rounds, %.2f ms",
                      bodies.size(), holds.size(), report.worstMiss * 1000.f, XMConvertToDegrees(report.worstTurn), report.clamped, report.iterations, spent);
        s.simLine += part;
        // A solve that cannot bring fully held parts together - left from a pose far off, every joint against the wrong
        // side of its range - is not left to go on so: after three such frames, its held bodies start again from their
        // animation and come to the holds from there.
        bool allOn = !holds.empty();
        std::vector<std::size_t> fullyOn;
        for (std::size_t k = 0; k < holds.size(); ++k) {
            const bool on = holds[k].weight >= .999f && holds[k].grip >= .999f;
            allOn = allOn && on;
            if (on) fullyOn.push_back(holdNumbers[k]);
        }
        std::sort(fullyOn.begin(), fullyOn.end());
        const bool stuck = allOn && (report.worstMiss > simSettings().stuckGap || report.worstTurn > XMConvertToRadians(simSettings().stuckTurn));
        for (const int i : members) {
            auto& who = s.people[static_cast<std::size_t>(i)];
            // Other holds than those it was last started again under: it may be started again for these.
            if (!who.simRestartedFor.empty() && who.simRestartedFor != fullyOn) {
                who.simRestartedFor.clear();
                who.simToldUnreachable = false;
            }
            if (who.sim.leads || !stuck) {
                who.simStuck = 0;
                continue;
            }
            if (++who.simStuck < (std::max)(1, static_cast<int>(std::lround(simSettings().stuckFrames)))) continue;
            who.simStuck = 0;
            // Started again once under these very holds and still they do not close: its joints cannot bring them
            // together. The solve's closest is kept; starting again would only snap it back and forth.
            if (who.simRestartedFor == fullyOn) {
                if (!who.simToldUnreachable)
                    LOG("[sim] role %d: holds %.0f mm apart, turned %.0f deg, as close as its joints let them come - kept so, not started again",
                        i + 1, report.worstMiss * 1000.f, XMConvertToDegrees(report.worstTurn));
                who.simToldUnreachable = true;
                continue;
            }
            who.simRestartedFor = fullyOn;
            who.sim.reset();
            who.sim.support = 1.f;
            s.events.push_back({FAPS_EVENT_STUCK, static_cast<std::uint32_t>(i + 1)});
            LOG("[sim] role %d stuck (holds %.0f mm apart, turned %.0f deg): its body starts again from its animation", i + 1, report.worstMiss * 1000.f,
                XMConvertToDegrees(report.worstTurn));
        }
        for (const int i : members) {
            auto& who = s.people[static_cast<std::size_t>(i)];
            const auto& body = who.sim;
            who.simDrift = 0.f;
            for (int slot = 0; slot < sFingers; ++slot)
                who.simDrift = (std::max)(who.simDrift, XMVectorGetX(XMVector3Length(load(body.place(slot)) - load(body.animPlace(slot)))));
            std::snprintf(part, sizeof part, " | role %d %s support %.2f hips %.2f m from its animation", i + 1, body.leads ? "leads," : "held,", body.support,
                          XMVectorGetX(XMVector3Length(load(body.place(sPelvis)) - load(body.animPlace(sPelvis)))));
            s.simLine += part;
        }
    }

    // A held body dragged from where its animation stands it has its animation brought over, slowly and no further than
    // the hold allows, so its own feet come to stand under it; let go, it goes back. Done before the bodies are put on
    // the game's skeletons, so they are put where the scene now places them.
    std::vector<XMVECTOR> pull(static_cast<std::size_t>(count), XMVectorZero());
    std::vector<float> total(static_cast<std::size_t>(count), 0.f), reach(static_cast<std::size_t>(count), 3.f);
    for (const auto& x : active) {
        if (!x.leads || x.lead == x.follow || x.lock->spacing <= 0.f) continue;
        const auto& body = s.people[static_cast<std::size_t>(x.follow)].sim;
        const auto missing = XMVectorSetY(load(body.place(sPelvis)) - load(body.animPlace(sPelvis)), 0.f);
        if (XMVectorGetX(XMVector3Length(missing)) < .005f) continue;
        pull[static_cast<std::size_t>(x.follow)] += missing * x.weight;
        total[static_cast<std::size_t>(x.follow)] += x.weight;
        reach[static_cast<std::size_t>(x.follow)] = (std::min)(reach[static_cast<std::size_t>(x.follow)], x.lock->spacing);
    }
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        auto& p = s.people[i];
        const auto was = XMVectorSet(p.lockX, 0, p.lockZ, 0);
        auto offset = was;
        if (total[i] > 0.f) {
            const auto step = pull[i] / total[i] * (1.f - std::exp(-dt / .2f));
            offset = XMVector3ClampLength(offset + step, 0.f, reach[i]);
        } else offset *= std::exp(-dt / (s.exact ? exactReturn : 1.5f));
        p.lockX = XMVectorGetX(offset);
        p.lockZ = XMVectorGetZ(offset);
        // The animation brought over is not the animation moving: the simulated body is not carried along with it (it
        // would be carried as far as the hold allows, its animation after it, and on past where it was held).
        if (involved[i]) p.sim.animWas_.hips = storeVec(load(p.sim.animWas_.hips) + (offset - was));
    }

    // The game's skeleton takes each simulated body's pose: every standard joint turned and placed as the body has it.
    for (int i = 0; i < count; ++i) {
        if (!involved[static_cast<std::size_t>(i)]) continue;
        auto& p = s.people[static_cast<std::size_t>(i)];
        std::array<Quat, sCount> turns{};
        std::array<bool, sCount> set{};
        const auto back = XMQuaternionInverse(yawTurn(p));
        for (int slot = 0; slot < sFingers; ++slot) {
            if (!p.binding->has[static_cast<std::size_t>(slot)] || p.binding->at[static_cast<std::size_t>(slot)] < 0) continue;
            set[static_cast<std::size_t>(slot)] = true;
            turns[static_cast<std::size_t>(slot)] = storeQuat(XMQuaternionNormalize(XMQuaternionMultiply(load(p.sim.turn(slot)), back)));
        }
        p.fit->setReferenceTurns(turns, set, storeVec(sceneToModel(p, load(p.sim.place(sPelvis)))));
        p.simulated = true;
    }
    // The fingers close around what the hand holds.
    for (const auto& x : active) {
        const auto& grip = s.simGrips[x.index];
        if (!grip.have || grip.side < 0) continue;
        auto& lead = s.people[static_cast<std::size_t>(x.lead)];
        lead.fit->grip(grip.side, lead.fit->palm(grip.side), lead.fit->palmAcross(grip.side), grip.radius, x.weight, false);
    }
    // Diagnostics: how far each turning hold's parts have turned against each other since it began, on the bodies and
    // on the skeletons that will be drawn.
    for (const auto& x : active) {
        const auto& grip = s.simGrips[x.index];
        if (!grip.have || !grip.turns) continue;
        auto& lead = s.people[static_cast<std::size_t>(x.lead)];
        auto& follow = s.people[static_cast<std::size_t>(x.follow)];
        const auto apart = [&](FXMVECTOR ta, FXMVECTOR tb) {
            const auto fb = XMQuaternionMultiply(load(grip.turnB), tb);
            const float dot = std::abs(XMVectorGetX(XMQuaternionDot(XMQuaternionNormalize(ta), XMQuaternionNormalize(fb))));
            return XMConvertToDegrees(2.f * std::acos(std::clamp(dot, 0.f, 1.f)));
        };
        XMVECTOR pa, ta, pb, tb;
        sceneFrame(follow, grip.slotA, pa, ta);
        sceneFrame(lead, grip.slotB, pb, tb);
        std::snprintf(part, sizeof part, " | hold %zu turned %.1f deg on the bodies, %.1f on the skeletons", x.index + 1,
                      apart(load(follow.sim.turn(grip.slotA)), load(lead.sim.turn(grip.slotB))), apart(ta, tb));
        s.simLine += part;
    }
    for (const auto& x : active) {
        auto& lead = s.people[static_cast<std::size_t>(x.lead)];
        auto& follow = s.people[static_cast<std::size_t>(x.follow)];
        lead.lockShare = (std::max)(lead.lockShare, x.weight);
        follow.lockShare = (std::max)(follow.lockShare, x.weight);
        if (Fit::armOf(x.leadSpot) >= 0) lead.lockedArm[static_cast<std::size_t>(Fit::armOf(x.leadSpot))] = true;
        if (Fit::armOf(x.followSpot) >= 0) follow.lockedArm[static_cast<std::size_t>(Fit::armOf(x.followSpot))] = true;
    }

    // Diagnostics: how far apart each hold's surfaces are, and each held pair's joints where meant, to find where drawn.
    for (const auto& x : active) {
        const auto& lock = *x.lock;
        auto& p = s.people[static_cast<std::size_t>(lock.role)];
        auto& q = s.people[static_cast<std::size_t>(lock.other)];
        const int a = spotIndex(lock.part), b = spotIndex(lock.otherPart);
        const auto ballA = p.fit->spot(a), ballB = q.fit->spot(b);
        const float between = XMVectorGetX(XMVector3Length(modelToScene(p, load(ballA.centre)) - modelToScene(q, load(ballB.centre))));
        s.lockGaps[x.index] = between - ballA.radius - ballB.radius;
        const int slotA = jointOfSpot(a), slotB = jointOfSpot(b);
        if (p.binding->bone[slotA] < 0 || q.binding->bone[slotB] < 0) continue;
        const auto worldA = sceneToWorld(s, modelToScene(p, load(p.fit->place(slotA))));
        const auto worldB = sceneToWorld(s, modelToScene(q, load(q.fit->place(slotB))));
        Scene::HoldProbe probe{p.cast.actor, q.cast.actor, p.binding->bone[slotA], q.binding->bone[slotB], storeVec(worldA), storeVec(worldB),
                               XMVectorGetX(XMVector3Length(worldA - worldB))};
        const bool limbB = (slotB >= sLUpperArm && slotB <= sRHand && slotB != sRClavicle) || (slotB >= sLThigh && slotB <= sRToe);
        const std::array<int, 3> chainSlots{sPelvis, limbB ? slotB - 2 : sSpine2, limbB ? slotB - 1 : sNeck};
        for (std::size_t k = 0; k < 3; ++k) {
            const int slot = chainSlots[k];
            if (slot < 0 || q.binding->bone[slot] < 0) continue;
            probe.chain[k] = q.binding->bone[slot];
            probe.chainMeant[k] = storeVec(sceneToWorld(s, modelToScene(q, load(q.fit->place(slot)))));
        }
        s.holdProbes.push_back(probe);
    }

}

void meetPartners(Scene& s, float passed) {
    struct Reach { std::size_t who, whom; int side; Vec3 goal; float weight; };
    if (s.exact) {
        // Back to where the animation has them, soon but not in one frame: up to 0.4 m went at once would show.
        const float keep = std::exp(-passed / exactReturn);
        for (auto& p : s.people) {
            p.nearX = std::abs(p.nearX * keep) < 1e-4f ? 0.f : p.nearX * keep;
            p.nearZ = std::abs(p.nearZ * keep) < 1e-4f ? 0.f : p.nearZ * keep;
        }
        return;
    }
    if (!partnerContacts.load()) {
        for (auto& p : s.people) p.nearX = p.nearZ = 0.f;
        return;
    }
    // Where a point of a source's body (in its legs) is against another's source body, as their samples have them.
    // Characters animated together are compared in their file's own space; others at the size they have here.
    const auto against = [&](const Performer& p, const RoleSample& mine, const Performer& other, const RoleSample& yours,
                             FXMVECTOR at) -> std::optional<Fit::Touch> {
        const bool together = mine.shared && yours.shared;
        const float theirs = other.fit->scale(), apart = together ? 1.f / (std::max)(1e-3f, s.sharedScale) : 1.f;
        const auto up = XMVectorSet(0, 1, 0, 0);
        const auto inSource = XMVector3Rotate(at * (together ? mine.leg : p.fit->scale()), XMQuaternionRotationAxis(up, mine.yaw)) +
            XMVectorSet((mine.x - yours.x) * apart, 0, (mine.z - yours.z) * apart, 0);
        const auto point = XMVector3Rotate(inSource, XMQuaternionRotationAxis(up, -yours.yaw)) / (together ? yours.leg : theirs);
        return other.fit->sourceTouch(yours.sample, 1.f, storeVec(point));
    };
    const auto touchOf = [&](const Performer& p, const RoleSample& mine, const Performer& other, const RoleSample& yours,
                             int side) -> std::optional<Fit::Touch> {
        if (!mine.sample.has[side ? sRHand : sLHand]) return {};
        return against(p, mine, other, yours, load(Fit::sourcePalm(mine.sample, 1.f, side)));
    };
    // Whether two characters' sources stand clear of each other: 1 while the middle of each one's hips and chest is
    // outside the other's body, 0 once inside it. Bodies placed through each other - dancers set too close - touch
    // everywhere and nowhere; reaching there, their limbs fought round each other.
    const auto clearOf = [&](const Performer& p, const Performer& other) {
        float least = 1.f;
        for (const auto* pair : {&p, &other}) {
            const auto& a = *pair;
            const auto& b = pair == &p ? other : p;
            for (const int slot : {sPelvis, sSpine2}) {
                if (!a.sample.sample.has[slot] && slot != sPelvis) continue;
                const auto touch = against(a, a.sample, b, b.sample, load(a.sample.sample.place[slot]));
                if (touch) least = (std::min)(least, std::clamp(touch->gap / .05f, 0.f, 1.f));
            }
        }
        return least;
    };
    // How near that is to a touch, in the source's legs: a body touched up to 0.03 off (one fuller than the source's
    // is still touched) and not from 0.07; a hand, which is as full as it looks, up to 0.01 and not from 0.03. Taken as
    // touching up to 0.14 off once, a hand that only came near a partner in the file was taken there.
    // The pack's kind may take hands from further or nearer (Settings > Advanced > Animation).
    const float within = std::clamp(s.pack->reachDistance, .1f, 5.f);
    const auto nearness = [within](const std::optional<Fit::Touch>& touch) {
        if (!touch) return 0.f;
        const bool hand = touch->part >= 11;
        if (within != 1.f) return std::clamp(1.f - (touch->gap - (hand ? .01f : .03f) * within) / ((hand ? .02f : .04f) * within), 0.f, 1.f);
        return std::clamp(1.f - (touch->gap - (hand ? .01f : .03f)) / (hand ? .02f : .04f), 0.f, 1.f);
    };
    const auto smooth = [](float x) { return x * x * (3.f - 2.f * x); };
    // Each character's source a moment before and after this one. A hand that rests on a partner is near them all that
    // while; one that only passes them - a dancer's swinging past a partner's hand or hip - is near them for an instant,
    // and is left to its animation (reaching for every hand passing close, dancers' arms grabbed at each other, and
    // the pull below dragged them together).
    constexpr double around = .15;
    std::vector<std::array<RoleSample, 2>> beside(s.people.size());
    std::vector<std::array<bool, 2>> besideHad(s.people.size(), {false, false});
    if (s.people.size() > 1) {
        const double now = s.timeline.time(), finish = s.pack->duration();
        const auto lap = s.timeline.lap();
        const auto motion = [&](const std::string& name) { return motionOf(s, name); };
        for (std::size_t i = 0; i < s.people.size(); ++i) {
            if (!s.people[i].sampled || !s.people[i].fit || !s.people[i].fit->measured()) continue;
            for (int k = 0; k < 2; ++k) {
                double at = now + (k ? around : -around);
                // Round a stage that loops, as it plays.
                if (lap.wraps && lap.end > lap.start && at > lap.end) at = lap.start + (at - lap.end);
                if (lap.lapped && lap.end > lap.start && at < lap.start) at = lap.end - (lap.start - at);
                // And round a pack the player loops.
                if (lap.loops && !lap.wraps && at > finish) at -= finish;
                if (lap.round && !lap.lapped && at < 0.) at += finish;
                at = std::clamp(at, 0., (std::max)(0., finish));
                besideHad[i][static_cast<std::size_t>(k)] = sampleRole(*s.pack, static_cast<int>(i), roleAt(*s.pack, static_cast<int>(i), at, motion, &lap),
                                                                       s.sharedScale, motion, beside[i][static_cast<std::size_t>(k)]);
            }
        }
    }
    std::vector<Reach> reaches;
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        auto& p = s.people[i];
        if (!p.sampled || !p.fit || !p.fit->measured() || !p.sample.contacts) continue;
        for (int side = 0; side < 2; ++side) {
            const int hand = side ? sRHand : sLHand;
            if (!p.sample.sample.has[hand] || p.lockedArm[static_cast<std::size_t>(side)]) continue;
            for (std::size_t j = 0; j < s.people.size(); ++j) {
                auto& other = s.people[j];
                if (j == i || !other.sampled || !other.fit || !other.fit->measured()) continue;
                const float theirs = other.fit->scale();
                const auto touch = touchOf(p, p.sample, other, other.sample, side);
                const float closeness = nearness(touch);
                if (closeness <= 0.f) continue;
                const float standing = clearOf(p, other);
                if (standing <= 0.f) continue;
                // Near them a moment before and after too (a moment neither character has is taken as now).
                float stays = 1.f;
                for (std::size_t k = 0; k < 2; ++k)
                    if (besideHad[i][k] && besideHad[j][k]) stays = (std::min)(stays, nearness(touchOf(p, beside[i][k], other, beside[j][k], side)));
                // A palm deep inside their body (more than a hand pressing in) belongs to bodies placed through each
                // other - dancers set too close - rather than to a touch: brought out to their skin, it fought its way
                // round their body.
                const float clear = touch->part >= 11 ? 1.f : std::clamp((touch->gap + .04f) / .02f, 0.f, 1.f);
                float weight = smooth(closeness) * smooth(stays) * clear * smooth(standing);
                if (weight <= 0.f) continue;
                if (touch->part >= 11) weight *= .5f;  // Two hands meeting each go half way.
                if (s.pack->reachStrength != 1.f) weight = (std::min)(1.f, weight * (std::max)(0.f, s.pack->reachStrength));
                if (weight <= 0.f) continue;
                const auto goal = sceneToModel(p, modelToScene(other, load(other.fit->touchPoint(*touch, (std::max)(touch->gap, -.01f) * theirs))));
                if (XMVector3IsNaN(goal) || XMVector3IsInfinite(goal)) continue;
                reaches.push_back({i, j, side, storeVec(goal), weight * p.sample.weight});
            }
        }
    }
    for (const auto& reach : reaches) s.people[reach.who].fit->reach(reach.side, reach.goal, reach.weight);
    // Arms that end short bring the other character a little closer, slowly, as partners adjust to each other.
    std::vector<XMVECTOR> pull(s.people.size(), XMVectorZero());
    std::vector<float> total(s.people.size(), 0.f);
    for (const auto& reach : reaches) {
        if (reach.weight < .3f) continue;
        auto& p = s.people[reach.who];
        const auto short_ = XMVectorSetY(modelToScene(p, load(reach.goal)) - modelToScene(p, load(p.fit->palm(reach.side))), 0.f);
        // The first character anchors the scene; the other one moves.
        const bool mover = reach.who != 0;
        const auto who = mover ? reach.who : reach.whom;
        pull[who] += (mover ? short_ : -short_) * reach.weight;
        total[who] += reach.weight;
    }
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        auto& p = s.people[i];
        if (total[i] > 0.f) {
            const auto step = pull[i] / total[i] * (1.f - std::exp(-passed / .25f));
            auto offset = XMVector3ClampLength(XMVectorSet(p.nearX, 0, p.nearZ, 0) + step, 0.f, .4f);
            p.nearX = XMVectorGetX(offset);
            p.nearZ = XMVectorGetZ(offset);
        } else {
            const float keep = std::exp(-passed / 2.f);
            p.nearX *= keep;
            p.nearZ *= keep;
        }
    }
}

// Turns a pose in the scene into the character's own model space, wherever the game has them.
bool place(const Scene& s, const Performer& p, Fit::Output& out, Vec3* worldPlace = nullptr, Quat* worldTurn = nullptr) {
    // Against where the game draws them: just moved to their mark, an NPC can be drawn where they stood for seconds yet,
    // and the pose reaches the mark from there.
    Placement here;
    if (!readDrawnPlacement(p.cast.actor, here)) return false;
    const auto up = XMVectorSet(0, 1, 0, 0);
    const auto spot = spotOf(p);
    const auto toWorld = XMQuaternionRotationAxis(up, spot.yaw + s.anchorYaw);
    const auto back = XMQuaternionInverse(XMQuaternionNormalize(load(here.rotation)));
    const auto turn = XMQuaternionMultiply(toWorld, back);
    auto world = sceneToWorld(s, XMVectorSet(spot.x, 0, spot.z, 0));
    // Walking along, the ground under each walker is the game's: stairs, slopes, wherever they are.
    if (p.walk) world = XMVectorSetY(world, p.walkY);
    const auto offset = XMVector3Rotate(world - load(here.position), back) / load(Vec3{here.scale[0], here.scale[1], here.scale[2]});
    if (XMVectorGetX(XMVector3Length(offset)) > 60.f) return false;
    const auto sceneTurn = load(out.rootTurn), scenePlace = load(out.rootPlace);
    out.rootTurn = storeQuat(XMQuaternionMultiply(sceneTurn, turn));
    out.rootPlace = storeVec(XMVector3Rotate(scenePlace, turn) + XMVectorSetW(offset, 0.f));
    // The same root in the world, so the body is drawn there even if the game moves the character before it draws it.
    if (worldPlace) *worldPlace = storeVec(world + XMVector3Rotate(scenePlace, toWorld));
    if (worldTurn) *worldTurn = storeQuat(XMQuaternionMultiply(sceneTurn, toWorld));
    return true;
}

// Turns as rotation vectors: the axis, as long as the angle, the short way round.
XMVECTOR turnVector(FXMVECTOR q) {
    auto r = XMQuaternionNormalize(q);
    if (XMVectorGetW(r) < 0.f) r = XMVectorNegate(r);
    const float w = std::clamp(XMVectorGetW(r), -1.f, 1.f), s = std::sqrt((std::max)(0.f, 1.f - w * w));
    if (s < 1e-6f) return XMVectorZero();
    return XMVectorScale(XMVectorSetW(r, 0.f), 2.f * std::acos(w) / s);
}
XMVECTOR turnOfVector(FXMVECTOR v) {
    const float angle = XMVectorGetX(XMVector3Length(v));
    return angle < 1e-7f ? XMQuaternionIdentity() : XMQuaternionRotationAxis(XMVectorScale(v, 1.f / angle), angle);
}

// A hold coming in or going out takes that much of what it does to each joint.
void takeHolds(const Performer& p, Fit::Output& out) {
    if (p.lockShare >= 1.f || out.joints.size() != p.unlocked.joints.size()) return;
    const float share = (std::max)(0.f, p.lockShare);
    for (std::size_t i = 0; i < out.joints.size(); ++i) {
        const auto from = load(p.unlocked.joints[i].local);
        const auto change = XMQuaternionMultiply(XMQuaternionInverse(from), load(out.joints[i].local));
        out.joints[i].local = storeQuat(XMQuaternionMultiply(from, turnOfVector(XMVectorScale(turnVector(change), share))));
    }
    const auto from = load(p.unlocked.rootTurn);
    out.rootTurn = storeQuat(XMQuaternionMultiply(from, turnOfVector(XMVectorScale(turnVector(XMQuaternionMultiply(XMQuaternionInverse(from), load(out.rootTurn))), share))));
    out.rootPlace = storeVec(XMVectorLerp(load(p.unlocked.rootPlace), load(out.rootPlace), share));
}

// Where this frame's holds start from: last frame's held pose, eased a little back toward the animation so that what is
// no longer needed lets go, on this frame's animated pose.
void startFromBefore(Performer& p) {
    const auto& was = p.heldBefore;
    const auto& under = p.unlockedBefore;
    if (was.joints.size() != p.unlocked.joints.size() || under.joints.size() != was.joints.size()) return;
    constexpr float keep = .9f;
    // What the holds did on the last two frames, evened: a solve that overshoots one frame and comes back the next would
    // otherwise feed on itself and set the held body rocking between two poses, frame after frame.
    const bool earlier = p.heldEarlier.joints.size() == was.joints.size() && p.unlockedEarlier.joints.size() == was.joints.size();
    Fit::Output start = p.unlocked;
    for (std::size_t i = 0; i < start.joints.size(); ++i) {
        auto change = turnVector(XMQuaternionMultiply(XMQuaternionInverse(load(under.joints[i].local)), load(was.joints[i].local)));
        if (earlier) {
            const auto before = turnVector(XMQuaternionMultiply(XMQuaternionInverse(load(p.unlockedEarlier.joints[i].local)), load(p.heldEarlier.joints[i].local)));
            change = (change + before) * .5f;
        }
        start.joints[i].local = storeQuat(XMQuaternionMultiply(load(p.unlocked.joints[i].local), turnOfVector(XMVectorScale(change, keep))));
    }
    // The body itself starts where its animation has it: where the holds move it is found afresh each frame, never
    // added onto the last frame's, so it cannot build up and swing.
    p.fit->adopt(start);
}

// A turn part way from `from` to `to`, the way round both lie from `first` (the blend's first frame), however `to` has
// moved on since: decided again each frame, a pose nearly half a turn away flipped between the two ways round as its
// animation moved, and the body shook through the blend.
XMVECTOR turnToward(FXMVECTOR from, FXMVECTOR to, FXMVECTOR first, float share) {
    auto a = from, b = to;
    if (XMVectorGetX(XMVector4Dot(a, first)) < 0.f) a = XMVectorNegate(a);
    if (XMVectorGetX(XMVector4Dot(b, first)) < 0.f) b = XMVectorNegate(b);
    const auto mixed = XMVectorLerp(a, b, share);
    return XMVectorGetX(XMVector4Length(mixed)) > 1e-4f ? XMQuaternionNormalize(mixed) : b;
}
void blend(Fit::Output& out, const Fit::Output& from, const Fit::Output& first, float share) {
    if (from.joints.size() != out.joints.size() || first.joints.size() != out.joints.size() || share >= 1.f) return;
    for (std::size_t i = 0; i < out.joints.size(); ++i)
        out.joints[i].local = storeQuat(turnToward(load(from.joints[i].local), load(out.joints[i].local), load(first.joints[i].local), share));
    out.rootTurn = storeQuat(turnToward(load(from.rootTurn), load(out.rootTurn), load(first.rootTurn), share));
    out.rootPlace = storeVec(XMVectorLerp(load(from.rootPlace), load(out.rootPlace), share));
}

// The fit of the plain animation, as exact alignment has it: nobody moved for a partner or a fuller build.
FitOptions plainFit(const Performer& p) {
    FitOptions options;
    options.floor = p.sample.floor && simSettings().fitFloor;
    options.contacts = options.clearance = false;
    options.lift = p.sample.lift;
    return options;
}
void solvePlain(Performer& p, Fit::Output& out) {
    p.fit->solve(p.sample.sample, 1.f, p.sample.rest, plainFit(p));
    p.fit->finish(out);
}

// Exact alignment turned on or off in this frame: holds, reaches and the rest come or go at once. What they did to
// someone is kept as each joint's turn from the plain animation, and worn off on top of the animation as it plays on
// (turnedOver). Blended from the pose they were last seen in, as after a jump, a body stood still while the scene went
// on, and with a stage change in that half second its limbs were thrown up to a metre in one frame.
// Asked for before the frame is sampled: `sample` and `shown` are the last one's.
void noteTurned(Performer& p, double now) {
    p.turned = {};
    if (!p.hasShown || !p.sampled || p.child || !p.fit || !p.fit->measured()) return;
    Fit::Output plain;
    solvePlain(p, plain);
    auto& off = p.turned.off;
    off = p.shown;
    if (plain.joints.size() != off.joints.size()) return blendFromShown(p, now, exactBlend, 1.f);
    const auto between = [](const Quat& from, const Quat& to) { return storeQuat(XMQuaternionMultiply(XMQuaternionInverse(load(from)), load(to))); };
    for (std::size_t i = 0; i < off.joints.size(); ++i) off.joints[i].local = between(plain.joints[i].local, off.joints[i].local);
    off.rootTurn = between(plain.rootTurn, off.rootTurn);
    for (int axis = 0; axis < 3; ++axis) off.rootPlace[axis] -= plain.rootPlace[axis];
    p.turned.since = now;
    p.blendFrom = -1.;  // a blend under way is in the pose they were seen in
}
// This frame's pose on its way from the plain animation with what was done to it before, to what it is now.
void turnedOver(Performer& p, Fit::Output& out, double now) {
    auto& t = p.turned;
    if (t.since < 0.) return;
    const float into = static_cast<float>((now - t.since) / exactBlend);
    const auto count = out.joints.size();
    if (into >= 1.f || t.plain.joints.size() != count || t.off.joints.size() != count) {
        t = {};
        return;
    }
    const float share = faps::ease(Expression::Ease::smooth, into);
    const bool first = t.ways.size() != count + 1;
    if (first) t.ways.assign(count + 1, XMFLOAT4(0, 0, 0, 1));
    const auto over = [&](const Quat& plain, const Quat& off, Quat& to, XMFLOAT4& way) {
        const auto from = XMQuaternionMultiply(load(plain), load(off));
        // The way round it takes is kept from one frame to the next, the short one at first.
        auto turn = XMQuaternionMultiply(XMQuaternionInverse(from), load(to));
        if (XMVectorGetX(XMVector4Dot(turn, XMLoadFloat4(&way))) < 0.f) turn = XMVectorNegate(turn);
        XMStoreFloat4(&way, turn);
        const auto part = XMVectorLerp(XMQuaternionIdentity(), turn, share);
        if (XMVectorGetX(XMVector4Length(part)) > 1e-4f) to = storeQuat(XMQuaternionMultiply(from, XMQuaternionNormalize(part)));
    };
    for (std::size_t i = 0; i < count; ++i) over(t.plain.joints[i].local, t.off.joints[i].local, out.joints[i].local, t.ways[i]);
    over(t.plain.rootTurn, t.off.rootTurn, out.rootTurn, t.ways[count]);
    out.rootPlace = storeVec(XMVectorLerp(load(t.plain.rootPlace) + load(t.off.rootPlace), load(out.rootPlace), share));
}

// The face expressions put on a performer at a moment: every active expression's face changes, scaled by its strength
// through its fades, added together. Empty when none shows.
std::vector<BodyPose::FaceMove> faceOf(const Scene& s, const Performer& p, int role, double time);
void turnFaces(Scene& s, float passed);
// Whose own face clips the character with game key `key` has ("damian", "kliff"), or empty for their family's.
std::string ownFaceClips(std::uint32_t key);

// ---- Walking along -------------------------------------------------------------------------------------------------

// Whether the game is taking a walker's steps. It draws a body a frame behind what is written into it, so where it has
// them now is where the step before the last put them: within 10 cm, unless something of the game's (a wall, a crowd, a
// cart) held them back. Then they are where the game has them, read back and drawn, not walking on through the wall.
constexpr float stepsAgree = .1f;  // m
bool stepsTaken(const Vec3& before, unsigned beforeFrame, const Placement& drawn) {
    if (!beforeFrame) return true;  // the first step: nothing to judge by yet
    return std::hypot(drawn.position[0] - before[0], drawn.position[2] - before[2]) <= stepsAgree;
}

XMVECTOR worldToScene(const Scene& s, FXMVECTOR world) {
    return XMVector3Rotate(world - load(s.anchor), XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), -s.anchorYaw));
}

// A walk-along scene's roles where the game has them this frame - or where they were stepped to - in the scene's space;
// the scene's floor at its first character's.
void walkSpots(Scene& s) {
    if (!s.flags.walkAlong || !s.anchored) return;
    bool first = true;
    for (auto& p : s.people) {
        if (!p.cast.actor) {
            p.walk = false;
            continue;
        }
        Placement here, drawn;
        float facing = 0.f;
        const bool read = readDrawnPlacement(p.cast.actor, drawn);
        if (p.stepped && (!read || stepsTaken(p.stepBefore, p.stepFrameBefore, drawn))) {
            here.position = p.stepPlace;
            facing = p.stepYaw;
        } else {
            if (!read) continue;  // last frame's spot, till they can be read
            here = drawn;
            facing = facingOf(here.rotation);
        }
        const auto at = worldToScene(s, load(here.position));
        p.walkX = XMVectorGetX(at);
        p.walkZ = XMVectorGetZ(at);
        p.walkYaw = facing - s.anchorYaw;
        p.walkY = here.position[1];
        p.walk = true;
        if (first) s.anchor[1] = here.position[1];
        first = false;
    }
}

// ---- Holds from outside the scene -------------------------------------------------------------------------------------

// A point of a role's body (its model space) in the world, and back: as place() puts it.
XMVECTOR modelToWorld(const Scene& s, const Performer& p, FXMVECTOR model) {
    auto world = sceneToWorld(s, modelToScene(p, model));
    if (p.walk) world = XMVectorSetY(world, p.walkY + XMVectorGetY(model));
    return world;
}
XMVECTOR worldToModel(const Scene& s, const Performer& p, FXMVECTOR world) {
    auto at = worldToScene(s, world);
    if (p.walk) at = XMVectorSetY(at, XMVectorGetY(world) - p.walkY);
    return sceneToModel(p, at);
}
// A point of a character's model where they stood, in the world, and back.
XMVECTOR modelToWorldAt(const Placement& at, FXMVECTOR model) {
    const auto scale = XMVectorSet(at.scale[0], at.scale[1], at.scale[2], 1.f);
    return XMVector3Rotate(XMVectorMultiply(model, scale), XMQuaternionNormalize(load(at.rotation))) + load(at.position);
}
XMVECTOR worldToModelAt(const Placement& at, FXMVECTOR world) {
    const auto scale = XMVectorMax(XMVectorAbs(XMVectorSet(at.scale[0], at.scale[1], at.scale[2], 1.f)), XMVectorReplicate(1e-3f));
    return XMVectorDivide(XMVector3InverseRotate(world - load(at.position), XMQuaternionNormalize(load(at.rotation))), scale);
}

float outsideWeight(const Scene::Outside& h, double now) {
    Lock l;
    l.start = static_cast<float>(h.start);
    l.length = h.length;
    l.blendIn = h.blendIn;
    l.blendOut = h.blendOut;
    l.strength = h.strength;
    return lockWeight(l, now);
}

// The body of a character holding from outside: measured once, then stood in the game's own pose as it last posed them,
// and where they stood then. False while it can't be read.
Fit* outsideFit(Scene& s, std::uintptr_t actor, Placement& stood) {
    auto& body = s.outsideBodies[actor];
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> locals;
    if (!actorAlive(actor) || !actorOwnPose(actor, binding, locals, stood) || !binding) return nullptr;
    if (binding != body.binding || !body.fit || !body.fit->measured()) {
        body.binding = binding;
        body.fit = std::make_unique<Fit>(binding);
        // As full as the game draws them, as a cast character is: their hand's size is their own.
        Girth drawn;
        if (simSettings().measureGirth && actorGirth(actor, drawn)) body.fit->girth(drawn);
        if (!body.fit->measure(locals)) return nullptr;
        if (actor == playerActor() ? saysPlayedChild(body.who, *body.fit) : saysChild(body.who, *body.fit)) {
            LOG("[sim] a character holding from outside the scene can't be told to be an adult (%s); their holds end.", whyChild(body.who, *body.fit));
            for (auto& h : s.outside)
                if (h.actor == actor) h.length = (std::min)(h.length, static_cast<float>((std::max)(0., s.liveClock - h.start)));
            body.fit.reset();
            return nullptr;
        }
    }
    return body.fit->takePose(locals) ? body.fit.get() : nullptr;
}

// Each hold from outside the scene: the role's part goes to the holder's as the game has it this frame (read from their
// own pose, moved on by however far they've gone since it was taken). Its arm goes within its range, then the last bit
// exactly; its body stays where its animation (and, walking along, the game) has it, but for a small tug when the arm
// can't reach. With `reach`, the holder's arm reaches too, to half way, and only that arm is posed over their own pose.
void holdOutside(Scene& s) {
    for (auto& p : s.people) p.outsideShare = 0.f;
    const int count = static_cast<int>(s.people.size());
    for (auto& h : s.outside) {
        const float w = outsideWeight(h, s.liveClock);
        const bool over = s.liveClock >= h.start + h.length;
        h.share = w;
        const auto rest = [&] {
            h.gap = std::numeric_limits<float>::quiet_NaN();
            if (h.posed) setPose(h.actor, nullptr);
            h.posed = false;
        };
        if (over && h.began && !h.ended) {
            h.ended = true;
            s.events.push_back({FAPS_EVENT_HOLD_ENDED, h.id});
            LOG("[sim] hold %u ends: role %d let go of the hand from outside the scene", h.id, h.role + 1);
        }
        if (over || w <= 1e-3f || h.role < 0 || h.role >= count) {
            rest();
            continue;
        }
        auto& p = s.people[static_cast<std::size_t>(h.role)];
        Placement stood, now;
        Fit* other = p.cast.actor && p.sampled && p.fit && p.fit->measured() && !p.child && p.binding ? outsideFit(s, h.actor, stood) : nullptr;
        if (!other || !readPlacement(h.actor, now)) {
            // Told once a hold, after a second of it: why it rests (their own pose is read where the game poses them).
            if (h.waitingSince < 0.) h.waitingSince = s.liveClock;
            if (!h.toldWaiting && p.cast.actor && !p.child && s.liveClock - h.waitingSince > 1.) {
                h.toldWaiting = true;
                LOG("[sim] hold %u waits: the holding character's own pose %s.", h.id,
                    actorAlive(h.actor) ? "isn't read (the game hasn't posed them in the last quarter of a second)" : "can't be read: they're gone");
            }
            rest();
            continue;
        }
        h.waitingSince = -1.;
        // How far the holder has gone since their pose was taken.
        const auto carried = XMVectorSetW(load(now.position) - load(stood.position), 0.f);
        const auto ball = p.fit->spot(h.spot);
        const int roleSide = h.spot == spLHand ? 0 : h.spot == spRHand ? 1 : -1;
        const int side = h.actorSpot == spLHand ? 0 : h.actorSpot == spRHand ? 1 : -1;
        const auto roleTurn = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), spotOf(p).yaw + s.anchorYaw);
        auto holderWorld = modelToWorldAt(stood, load(other->spot(h.actorSpot).centre)) + carried;
        if (h.reach && side >= 0) {
            // The holder's arm reaches too: their hand to half way between the two hands, as far as the arm goes, its
            // fingers closing round the other's. Only that arm is posed, over the game's own pose of everything else.
            const auto roleWorld = modelToWorld(s, p, load(ball.centre));
            const auto meet = worldToModelAt(stood, (holderWorld + roleWorld) * .5f - carried);
            const auto palmFromSpot = load(other->palm(side)) - load(other->spot(h.actorSpot).centre);
            other->reach(side, storeVec(meet + palmFromSpot), w);
            const auto roleAxis = XMVector3InverseRotate(XMVector3Rotate(load(p.fit->spotAxis(h.spot)), roleTurn), XMQuaternionNormalize(load(stood.rotation)));
            other->grip(side, storeVec(worldToModelAt(stood, roleWorld - carried)), storeVec(XMVector3Normalize(roleAxis)), ball.radius, w, false);
            holderWorld = modelToWorldAt(stood, load(other->spot(h.actorSpot).centre)) + carried;
            Fit::Output out;
            other->finish(out);
            const auto& b = *s.outsideBodies[h.actor].binding;
            const int top = b.at[side ? sRClavicle : sLClavicle] >= 0 ? b.at[side ? sRClavicle : sLClavicle] : b.at[side ? sRUpperArm : sLUpperArm];
            std::vector<bool> inArm(b.core.size(), false);
            std::vector<bool> armBone(b.rig->bones.size(), false);
            for (std::size_t c = 0; c < b.core.size(); ++c) {
                inArm[c] = static_cast<int>(c) == top || (b.parent[c] >= 0 && inArm[static_cast<std::size_t>(b.parent[c])]);
                if (inArm[c]) armBone[static_cast<std::size_t>(b.core[c])] = true;
            }
            auto arm = std::make_shared<BodyPose>();
            arm->binding = s.outsideBodies[h.actor].binding;
            arm->jointsOnly = true;
            arm->fit.root = out.root;
            arm->fit.rootTurn = out.rootTurn;
            arm->fit.rootPlace = out.rootPlace;
            for (const auto& joint : out.joints)
                if (top >= 0 && joint.bone >= 0 && static_cast<std::size_t>(joint.bone) < armBone.size() && armBone[static_cast<std::size_t>(joint.bone)])
                    arm->fit.joints.push_back(joint);
            if (top >= 0 && !arm->fit.joints.empty()) {
                setPose(h.actor, std::move(arm));
                h.posed = true;
            }
        }
        // The role's part to the holder's, its body staying where it is but for a small tug. A hand held in a hand goes in
        // front of that palm, one palm and one part thick away, as in a scene's own hand holds: not onto the palm's middle,
        // where the two hands would sit inside each other.
        if (side >= 0) holderWorld = modelToWorldAt(stood, load(other->gripPoint(side, ball.radius))) + carried;
        const auto goal = worldToModel(s, p, holderWorld);
        p.fit->drive(h.spot, storeVec(goal), w, .2f, true, false);
        if (w >= .999f) {
            p.fit->drive(h.spot, storeVec(goal), 1.f, 0.f, false, false);
            const auto miss = XMVectorSetY(goal - load(p.fit->spot(h.spot).centre), 0.f);
            if (XMVectorGetX(XMVector3Length(miss)) > .002f) {
                p.fit->move(storeVec(XMVector3ClampLength(miss, 0.f, .25f)));
                p.fit->drive(h.spot, storeVec(goal), 1.f, 0.f, false, false);
            }
        }
        if (roleSide >= 0 && side >= 0) {
            const auto holderAxis = XMVector3InverseRotate(XMVector3Rotate(load(other->spotAxis(h.actorSpot)), XMQuaternionNormalize(load(stood.rotation))), roleTurn);
            p.fit->grip(roleSide, storeVec(goal), storeVec(XMVector3Normalize(holderAxis)), other->spot(h.actorSpot).radius, w, false);
        }
        h.gap = XMVectorGetX(XMVector3Length(goal - load(p.fit->spot(h.spot).centre)));
        if (!h.began) {
            h.began = true;
            s.events.push_back({FAPS_EVENT_HOLD_BEGAN, h.id});
            LOG("[sim] hold %u begins: role %d's %s in the %s of a character outside the scene%s", h.id, h.role + 1, h.spotName.c_str(),
                h.actorSpotName.c_str(), h.reach ? ", whose arm reaches too" : "");
        }
        p.outsideShare = (std::max)(p.outsideShare, w);
        if (Fit::armOf(h.spot) >= 0) p.lockedArm[static_cast<std::size_t>(Fit::armOf(h.spot))] = true;
    }
}

// Somebody else stands at the address of a character of the scene: the game lets a character go and gives their memory to
// the next it brings in, a child as soon as anyone. The scene's own is gone: let go at once, and nothing is done with
// the one there now.
void knowCast(Scene& s) {
    const auto player = playerActor();
    std::string id;
    for (auto& p : s.people) {
        const auto actor = p.cast.actor;
        // Out of the game's list for a moment, nothing is known of them: pose() counts how long.
        if (!actor || !actorAlive(actor) || !characterId(actor, id)) continue;
        if (p.cast.id.empty() || actor == player) p.cast.id = id;
        if (p.cast.id != id) {
            LOG("Somebody else (%s) stands where %s of the scene did, who has left it; nothing is done with them.", id.c_str(), p.cast.id.c_str());
            s.gearOf.erase(actor);
            setPose(actor, nullptr);
            if (p.held) holdCharacter(actor, false);
            stopWatching(actor);
            p = Performer{};
            s.leftAt = clockSeconds();
            continue;
        }
        if (p.grown < 0) {
            knowGrown(p);
            if (p.grown != 1) continue;
            readPlacement(actor, p.home);
        }
        if (p.owed.empty() || !seenGrown(p)) continue;
        due.insert(due.end(), p.owed.begin(), p.owed.end());
        p.owed.clear();
    }
    for (auto it = s.outsideBodies.begin(); it != s.outsideBodies.end();) {
        const auto actor = it->first;
        const bool there = actorAlive(actor) && characterId(actor, id);
        if (there && (it->second.who.empty() || actor == player)) it->second.who = id;
        if (!there || it->second.who == id) {
            ++it;
            continue;
        }
        LOG("[sim] somebody else stands where a character holding from outside the scene did; their holds end.");
        for (auto& h : s.outside) {
            if (h.actor != actor) continue;
            h.length = (std::min)(h.length, static_cast<float>((std::max)(0., s.liveClock - h.start)));
            h.posed = false;
        }
        setPose(actor, nullptr);
        wantOwnPose(actor, false);
        stopWatching(actor);
        it = s.outsideBodies.erase(it);
    }
}

void pose(Scene& s, float passed) {
    for (auto& p : s.people) ready(p);
    sampleEveryone(s);
    if (!s.flags.walkAlong) followFirst(s);
    anchor(s);
    walkSpots(s);
    constexpr const char* leftOut = TR_MARK("A child, or someone who can't be told to be an adult, is left out. Choose someone else for their part.");
    if (!s.anchored) {
        s.message = std::none_of(s.people.begin(), s.people.end(), filled) && std::any_of(s.people.begin(), s.people.end(), [](const Performer& p) { return p.child; })
            ? leftOut : TR_MARK("Waiting for a character to come into view.");
        return;
    }
    for (auto& p : s.people) {
        if (!p.sampled || !p.fit || !p.fit->measured()) continue;
        FitOptions options;
        options.floor = p.sample.floor && simSettings().fitFloor;
        options.contacts = p.sample.contacts && simSettings().fitContacts && !s.exact;
        options.clearance = p.sample.clearance && simSettings().fitClearance && !s.exact;
        options.lift = p.sample.lift;
        if (p.turned.since >= 0. && !s.exact) solvePlain(p, p.turned.plain);
        // Samples are in legs, so the source's leg is one.
        p.fit->solve(p.sample.sample, 1.f, p.sample.rest, options);
        if (p.turned.since >= 0. && s.exact) p.fit->finish(p.turned.plain);
        for (int limb = 0; limb < 4; ++limb) p.animLimbs[static_cast<std::size_t>(limb)] = p.fit->limbState(limb);
        p.animLowest = p.fit->lowest();
    }
    meetPartners(s, passed);
    loadSimSettings();
    if (simulatedHolds()) simulateLocks(s, passed);
    else holdLocks(s, passed);
    holdOutside(s);
    turnFaces(s, passed);
    const double now = clockSeconds();
    s.message.clear();
    if (now - s.leftAt < 6.) s.message = TR_MARK("A character left. Choose another to take their place.");
    for (auto& p : s.people) {
        if (!p.cast.actor) continue;
        if (!actorAlive(p.cast.actor)) {
            // Streaming can lose someone for a moment; only a lasting loss lets them go.
            if (!p.lostAt) p.lostAt = ticks();
            if (ticks() - p.lostAt > 3000) {
                stopWatching(p.cast.actor);
                p.cast.actor = 0;
                s.leftAt = now;
            }
            continue;
        }
        p.lostAt = 0;
        if (!p.sampled || !p.fit || !p.fit->measured() || p.child) {
            setPose(p.cast.actor, nullptr);
            if (!p.fit) s.message = TR_MARK("Waiting for a character to come into view.");
            if (p.child) s.message = leftOut;
            p.hasShown = false;
            continue;
        }
        Fit::Output out;
        p.fit->finish(out);
        // Let go by the simulated skeleton still far from its animation (it ran out of time), a body eases back to it.
        if (p.wasSimulated && !p.simulated && p.hasShown && !s.exactTurned && p.simDrift > 2.f * simSettings().settleDrift) {
            p.from = p.shown;
            p.blendFrom = now;
            p.blendFirst = {};
            p.blendSeconds = simSettings().letGoBlend;
            p.blendEase = 1.f;
        }
        if (p.lockShare > 0.f && !p.simulated) {
            p.heldEarlier = std::move(p.heldBefore);
            p.unlockedEarlier = std::move(p.unlockedBefore);
            p.heldBefore = out;
            p.unlockedBefore = p.unlocked;
            takeHolds(p, out);
        } else {
            p.heldBefore = {};
            p.unlockedBefore = {};
            p.heldEarlier = {};
            p.unlockedEarlier = {};
        }
        turnedOver(p, out, now);
        if (p.blendFrom >= 0. && p.from.joints.size() == out.joints.size()) {
            if (p.blendFirst.joints.size() != out.joints.size()) p.blendFirst = out;
            const float t = p.blendSeconds > 1e-3f ? static_cast<float>((now - p.blendFrom) / p.blendSeconds) : 1.f;
            if (t < 1.f) blend(out, p.from, p.blendFirst, faps::ease(static_cast<Expression::Ease>(std::clamp(static_cast<int>(std::lround(p.blendEase)), 0, 4)), t));
            else p.blendFrom = -1.;
        }
        p.shown = out;
        p.hasShown = p.everShown = true;
        Vec3 worldPlace{};
        Quat worldTurn{};
        if (!place(s, p, out, &worldPlace, &worldTurn)) continue;
        auto body = std::make_shared<BodyPose>();
        // Pinned in the world while it holds or is held, so a nudge between being posed and being drawn cannot part them;
        // and where it was stepped to this frame, which the game may not have drawn yet.
        if (p.lockShare > 0.f || p.outsideShare > 0.f || (p.walk && p.stepped)) {
            body->inWorld = true;
            body->worldPlace = worldPlace;
            body->worldTurn = worldTurn;
        }
        // So are both bodies an object passes between with its physics off, and both are posed again at the last moment
        // before they are drawn: the object is worked out from where each will be drawn, so it stays fixed in the hand.
        if (pinnedByObjects(s, static_cast<int>(&p - s.people.data()))) {
            body->inWorld = true;
            body->worldPlace = worldPlace;
            body->worldTurn = worldTurn;
            body->pinObjects = true;
        }
        body->binding = p.binding;
        body->fit = std::move(out);
        attachObjects(s, p, static_cast<int>(&p - s.people.data()), s.timeline.time(), body->fit, &body->objectBones, &body->pinObjects);
        body->weight = p.sample.weight;
        if (p.ownFacesOf != p.cast.actor) {
            // Who they are, once the game says: until then the family's faces.
            if (const auto key = characterKey(p.cast.actor)) {
                p.ownFacesOf = p.cast.actor;
                p.ownFaces = ownFaceClips(key);
            } else p.ownFaces.clear();
        }
        body->face = faceOf(s, p, static_cast<int>(&p - s.people.data()), s.timeline.time());
        if (s.pack->ending == Pack::Ending::stay && p.cast.actor != playerActor()) body->placeWeight = 1.f;
        if (p.cutIn && p.sample.weight > .999f) p.cutIn = false;
        if (p.cutIn) body->placeWeight = 1.f;
        // The scene began before the game had them on their mark (awaitingMarks): there at once, only the pose blending in,
        // or they slid there from where they are drawn. And pinned there, for the game's own move lands in between.
        if (p.moved && p.markSince && !p.markReached) {
            if (p.markAt) body->placeWeight = 1.f;
            body->inWorld = true;
            body->worldPlace = worldPlace;
            body->worldTurn = worldTurn;
        }
        setPose(p.cast.actor, std::move(body));
    }
    for (auto& p : s.people) p.stepped = false;  // a step is for the frame it was made in
    // Diagnostics: each held pair, where the scene means the two joints to be and where they were last drawn.
    const bool tracking = simSettings().log;
    // Only frames that moved on count, so a paused scene does not use the log up.
    static double loggedAt = -1.;
    const bool movedOn = s.timeline.time() != loggedAt;
    loggedAt = s.timeline.time();
    // Every frame of the scene, holding or not: each hold's share and how far apart its parts are, and how every
    // performer's limbs sit, against how the animation alone has them.
    constexpr int logLines = 400000;
    if (tracking && movedOn && s.holdLogged < logLines) {
        std::string locks;
        char part[160];
        for (std::size_t i = 0; i < s.pack->locks.size() && i < s.lockGaps.size(); ++i) {
            if (std::isnan(s.lockGaps[i])) continue;
            std::snprintf(part, sizeof part, " | hold %zu share %.2f surfaces %.0f mm", i + 1, packLockWeight(s, s.pack->locks[i], s.timeline.time()),
                          s.lockGaps[i] * 1000.f);
            locks += part;
        }
        LOG("[seq] t %.3f f%u%s", s.timeline.time(), drawnFrame(), locks.empty() ? " | no hold" : locks.c_str());
        ++s.holdLogged;
        if (!s.simLine.empty()) {
            LOG("[sim] t %.3f%s", s.timeline.time(), s.simLine.c_str());
            ++s.holdLogged;
        }
        static const char* const limbNames[4] = {"left arm", "right arm", "left leg", "right leg"};
        for (std::size_t r = 0; r < s.people.size(); ++r) {
            const auto& p = s.people[r];
            if (!p.fit || !p.fit->measured() || !p.cast.actor) continue;
            std::string limbs;
            for (int limb = 0; limb < 4; ++limb) {
                const auto now = p.fit->limbState(limb), was = p.animLimbs[static_cast<std::size_t>(limb)];
                if (!now.have) continue;
                std::snprintf(part, sizeof part, " | %s range %.2f (%.2f) bend %.0f (%.0f) sideways %.0f (%.0f) over %.0f (%.0f) twisted %.0f",
                              limbNames[limb], now.range, was.range, now.bend, was.bend, now.sideways, was.sideways, now.over, was.over,
                              Fit::twistFrom(now, was));
                limbs += part;
            }
            LOG("[limbs] t %.3f role %zu held %.2f%s", s.timeline.time(), r + 1, p.lockShare, limbs.c_str());
            ++s.holdLogged;
        }
    }
    if (tracking && movedOn && !s.holdProbes.empty() && s.holdLogged < logLines) {
        for (const auto& h : s.holdProbes) {
            probeJoint(h.actorA, h.boneA);
            probeJoint(h.actorB, h.boneB);
            Vec3 a{}, b{};
            unsigned fa = 0, fb = 0;
            const bool drawn = drawnJoint(h.actorA, h.boneA, a, fa) && drawnJoint(h.actorB, h.boneB, b, fb);
            const auto d = [](const Vec3& x, const Vec3& y) {
                return std::sqrt((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]));
            };
            ++s.holdLogged;
            if (!drawn) {
                DEV_LOG("[hold] t %.3f f%u meant gap %.3f, not drawn yet", s.timeline.time(), drawnFrame(), h.meantGap);
                continue;
            }
            // The held body, joint by joint up to the held one, and where the game has it.
            {
                float off[3]{-1.f, -1.f, -1.f};
                Vec3 chainAt[3]{};
                bool chainDrawn[3]{};
                for (std::size_t k = 0; k < 3; ++k) {
                    if (h.chain[k] < 0) continue;
                    probeJoint(h.actorB, h.chain[k]);
                    unsigned f = 0;
                    chainDrawn[k] = drawnJoint(h.actorB, h.chain[k], chainAt[k], f);
                    if (chainDrawn[k]) off[k] = d(chainAt[k], h.chainMeant[k]);
                }
                // The last bone up to the held joint, drawn and meant: its length, and its bend from the bone above.
                float lengthDrawn = -1.f, lengthMeant = -1.f, bendDrawn = -1.f, bendMeant = -1.f;
                const auto bend = [](const Vec3& a, const Vec3& m, const Vec3& z) {
                    const auto u = XMVector3Normalize(XMVectorSet(m[0] - a[0], m[1] - a[1], m[2] - a[2], 0));
                    const auto v = XMVector3Normalize(XMVectorSet(z[0] - m[0], z[1] - m[1], z[2] - m[2], 0));
                    return XMConvertToDegrees(std::acos(std::clamp(XMVectorGetX(XMVector3Dot(u, v)), -1.f, 1.f)));
                };
                if (chainDrawn[1] && chainDrawn[2]) {
                    lengthDrawn = d(b, chainAt[2]);
                    lengthMeant = d(h.meantB, h.chainMeant[2]);
                    bendDrawn = bend(chainAt[1], chainAt[2], b);
                    bendMeant = bend(h.chainMeant[1], h.chainMeant[2], h.meantB);
                }
                Placement here;
                const bool placed = readPlacement(h.actorB, here);
                LOG("[holdchain] t %.3f f%u hips %.3f upper %.3f lower %.3f held %.3f | last bone %.3f meant %.3f, bend %.1f meant %.1f | placed (%.3f %.3f %.3f)",
                    s.timeline.time(), drawnFrame(), off[0], off[1], off[2], d(b, h.meantB), lengthDrawn, lengthMeant, bendDrawn, bendMeant,
                    placed ? here.position[0] : 0.f, placed ? here.position[1] : 0.f, placed ? here.position[2] : 0.f);
            }
            DEV_LOG("[hold] t %.3f f%u meant gap %.3f drawn gap %.3f (f%u f%u); leader drawn %.3f from meant, follower %.3f; "
                "meant A (%.2f %.2f %.2f) B (%.2f %.2f %.2f) drawn A (%.2f %.2f %.2f) B (%.2f %.2f %.2f)",
                s.timeline.time(), drawnFrame(), h.meantGap, d(a, b), fa, fb, d(a, h.meantA), d(b, h.meantB),
                h.meantA[0], h.meantA[1], h.meantA[2], h.meantB[0], h.meantB[1], h.meantB[2], a[0], a[1], a[2], b[0], b[1], b[2]);
        }
    }
}

// ---- Endings --------------------------------------------------------------------------------------

// Each character the scene can move is stood where the animation left them, facing the way they ended, and stays there.
void stayWhereEnded(Scene& s) {
    if (!s.anchored) return;
    const auto up = XMVectorSet(0, 1, 0, 0);
    for (auto& p : s.people) {
        if (!p.cast.actor || p.shown.joints.empty() || p.cast.actor == playerActor() || !actorAlive(p.cast.actor)) continue;
        Placement here;
        if (!readPlacement(p.cast.actor, here)) continue;
        const auto& end = p.shown;
        // The hips' forward in the fit's space: +X is left, -Z forward.
        const auto left = load(end.place[sLThigh]) - load(end.place[sRThigh]);
        auto forward = XMVector3Cross(up, XMVectorSetY(left, 0.f));
        if (XMVectorGetX(XMVector3LengthSq(forward)) < 1e-6f) forward = XMVectorSet(0, 0, -1, 0);
        const float turned = std::atan2(-XMVectorGetX(forward), -XMVectorGetZ(forward));
        const auto world = sceneToWorld(s, modelToScene(p, XMVectorSetY(load(end.rootPlace), 0.f)));
        const Vec3 spot{XMVectorGetX(world), here.position[1], XMVectorGetZ(world)};
        if (moveCharacter(p.cast.actor, spot, s.anchorYaw + spotOf(p).yaw + turned)) {
            p.walked = true;
            LOG("A character stays where the animation ended.");
        }
    }
}

// ---- Marks and holds -----------------------------------------------------------------------

// The game takes a move longer than this as a teleport; a shorter one has to move every record of their place.
constexpr float shortMove = 3.f;  // m
// No one is moved farther than this. Everyone cast is chosen within 60 m of the scene, and its marks lie a few metres
// from where it stands; a mark farther off is a scene laid out elsewhere, and a body moved there - outside what the game
// has loaded around the player - is left apart from the rest of the character.
constexpr float farthestMove = 80.f;  // m

// A character the game draws: it has posed them in the last second. One it has set aside - near the scene, yet not
// drawn (gone into a tent, asleep somewhere) - is not being updated by it, and is left alone until it draws them again.
bool drawnNow(std::uintptr_t actor) { return actorSeenAgo(actor) < 1000; }
// Within this of the scene, a character the game does not draw has been set aside by it, not left undrawn for distance;
// they are given this long to be drawn before their one move.
constexpr float setAsideWithin = 30.f;  // m
constexpr unsigned long long setAsideWait = 1500;  // ms
// Standing this near their mark and turned this near its way, a character is not moved: the pose puts their body
// exactly there anyway (place), and every move writes their body's records again.
constexpr float closeEnough = .5f;  // m
constexpr float turnedEnough = .2f;  // radians

// Dev builds: [Debug] OldShortMoves=1 brings back the short moves as they were before 0.6.75 - anyone 5 cm or 0.03 rad
// off their mark moved, drawn within 0.5 m taken as on it, a short move sent up to eight times - so that the short
// moves' writes (with FirmMoves) can be tried in game again. Far moves and the undrawn keep today's rules.
bool oldShortMoves() {
#ifndef FAPS_RELEASE
    static unsigned long long readAt = 0;
    static bool on = false;
    const auto now = ticks();
    if (!readAt || now - readAt > 1000) {
        readAt = now;
        on = config::number(L"Debug", L"OldShortMoves", 0) != 0;
    }
    return on;
#else
    return false;
#endif
}

// Where a part takes its character, on average over the scene, in scene space. The dancers of a group dance all start on
// one spot, each metres from where they then dance; and the game draws, lights and shadows a character by where it has
// them, so with that spot out of the picture they were not drawn, in the middle of it. The pack's own spot for a part that
// stays about there, as nearly all do, and for one that starts there (somebody who walks off from it). Somebody whose part
// begins later waits where it begins, facing as they do there. Else the turn stays the pack's. Where that is not where their
// animation begins, they are drawn at its beginning from the first frame (Performer::cutIn), and nobody slides there.
constexpr float carriedLeast = .75f, carriedMost = 4.f;  // m
constexpr double beginsLater = 1.;                       // s
Spot standingSpot(Scene& s, std::size_t role, const Spot& at) {
    auto& p = s.people[role];
    const double length = s.pack->duration();
    if (!(length > 0.)) return at;
    const auto motion = [&](const std::string& name) { return motionOf(s, name); };
    RoleSample sample;
    // As if all blended in: a long Blend in leaves next to nothing of the part's first moments, and it is no less where
    // they are.
    const auto hipsAt = [&](double time, float& x, float& z) {
        auto layers = roleAt(*s.pack, static_cast<int>(role), time, motion);
        if (std::count_if(layers.begin(), layers.end(), [](const RoleLayer& layer) { return !layer.overlay; }) == 1)
            for (auto& layer : layers) if (!layer.overlay) layer.weight = 1.f;
        if (!sampleRole(*s.pack, static_cast<int>(role), layers, s.sharedScale, motion, sample)) return false;
        const float leg = p.fit && p.fit->measured() ? p.fit->leg() : sample.leg * s.sharedScale;
        const auto hips = XMVector3Rotate(XMVectorSet(sample.sample.place[sPelvis][0] * leg, 0.f, sample.sample.place[sPelvis][2] * leg, 0.f),
                                          XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), sample.yaw));
        x = sample.x + XMVectorGetX(hips);
        z = sample.z + XMVectorGetZ(hips);
        return true;
    };
    double begins = length;
    const Clip* earliest = nullptr;
    for (const auto& clip : s.pack->clips)
        if (clip.role == static_cast<int>(role) && (!earliest || clip.start < earliest->start)) begins = clip.start, earliest = &clip;
    float fromX = 0.f, fromZ = 0.f;
    if (!earliest || !hipsAt(begins + .02, fromX, fromZ)) return at;
    // The pack's own spot, that is, not `at`: for the dancers of one file `at` is already where their first moment is. A
    // pack can say it of the part or of its first clip.
    const auto& own = s.pack->roles[role];
    const Spot spot{own.x + earliest->x, own.z + earliest->z, at.yaw};
    const bool startsThere = std::hypot(fromX - spot.x, fromZ - spot.z) <= carriedLeast;
    const auto standAt = [&](const Spot& chosen) {
        p.cutIn = std::hypot(fromX - chosen.x, fromZ - chosen.z) > .5f;
        return chosen;
    };
    if (begins > beginsLater) {
        if (startsThere) return spot;
        if (!std::isfinite(fromX + fromZ + sample.yaw)) return at;
        DEV_LOG("[move] part %d begins %.1f s in, %.1f m from where the pack puts them; they wait there.", static_cast<int>(role) + 1, begins,
                std::hypot(fromX - at.x, fromZ - at.z));
        return {fromX, fromZ, sample.yaw};
    }
    if (startsThere) return spot;
    constexpr int moments = 48;
    float x = 0.f, z = 0.f;
    int counted = 0;
    for (int i = 0; i < moments; ++i) {
        float hx = 0.f, hz = 0.f;
        if (!hipsAt(length * (i + .5) / moments, hx, hz)) continue;
        x += hx;
        z += hz;
        ++counted;
    }
    if (!counted) return at;
    x = x / counted - at.x;
    z = z / counted - at.z;
    const float off = std::hypot(x, z);
    if (!(off > carriedLeast)) return standAt(at);  // nor for a number that is none
    const float keep = (std::min)(1.f, carriedMost / off);
    DEV_LOG("[move] part %d takes its character %.1f m from where the pack puts them, on average; they stand there.", static_cast<int>(role) + 1, off);
    return standAt({at.x + x * keep, at.z + z * keep, at.yaw});
}

void takeMarks(Scene& s) {
    if (!s.anchored) return;
    const auto first = std::find_if(s.people.begin(), s.people.end(), filled);
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        auto& p = s.people[i];
        if (!p.cast.actor || p.cast.actor == playerActor() || p.grown != 1) continue;
        if (s.flags.walkAlong) {
            // Walking along: nobody is moved to a mark, nor back at the end; their AI is held while they're cast.
            if (!p.held) {
                p.held = true;
                holdCharacter(p.cast.actor, true);
            }
            p.moved = p.walked = true;
            continue;
        }
        // The game lights, shadows and culls a character where it has them, so it gets them there too.
        // The scene's first character has it laid out round where they stand, and stays there.
        if (p.moved && p.held) continue;
        if (!p.stand || !p.sampled) {
            const auto& role = s.pack->roles[i];
            const auto put = p.sampled ? authoredSpot(p) : Spot{role.x, role.z, XMConvertToRadians(role.yaw)};
            const bool lead = first != s.people.end() && &p == &*first;
            const Performer::StandsBy by{s.pack.get(), p.cast.actor, lead, put.x, put.z, put.yaw, p.fit && p.fit->measured() ? p.fit->leg() : -1.f, s.sharedScale};
            if (!p.stand || !(by == p.standsBy)) {
                p.stand = lead ? put : standingSpot(s, i, put);
                p.standsBy = by;
            }
        }
        const auto at = *p.stand;
        const auto mark = sceneToWorld(s, XMVectorSet(at.x, 0, at.z, 0));
        const Vec3 spot = storeVec(mark);
        const float yaw = s.anchorYaw + at.yaw;
        const float away = XMVectorGetX(XMVector3Length(mark - load(p.home.position)));
        if (!p.moved && !drawnNow(p.cast.actor) && away < setAsideWithin) {
            // Not drawn by the game: left a moment, in case it draws them where they stand. Then moved once - never
            // again while it does not draw them (keepMarks): one it had set aside 10 m off was moved eight times over
            // 12 s while it never drew them, and the game crashed as the scene went on without them. Left alone for
            // good, though, someone the game did not draw where they stood (out of the camera's view, in a tent) was
            // never brought into the scene at all.
            const auto now = ticks();
            if (!p.setAsideSince) {
                p.setAsideSince = now;
                DEV_LOG("[move] actor %llx is %.1f m from their mark and not drawn by the game; moved once in %llu ms unless it draws them.",
                        static_cast<unsigned long long>(p.cast.actor), away, setAsideWait);
            }
            if (now - p.setAsideSince < setAsideWait) continue;
        }
        p.setAsideSince = 0;
        if (!p.held) {
            p.held = true;
            holdCharacter(p.cast.actor, true);
        }
        if (p.moved) continue;
        p.moved = true;
        p.stray = {};
        p.markDrawn = false;
        p.markSpot = spot;  // where they belong, moved there or already standing there
        p.markYaw = yaw;
        if (!(away <= farthestMove)) {
            static std::atomic<int> told{0};
            if (told.fetch_add(1) < 10)
                LOG("A character is %.0f m from their place in the scene, too far to bring them there; they stay where they are.", away);
            continue;
        }
        const bool old = oldShortMoves();
        if (away > (old ? .05f : closeEnough) || std::abs(std::remainder(yaw - facingOf(p.home.rotation), XM_2PI)) > (old ? .03f : turnedEnough))
            if (moveCharacter(p.cast.actor, spot, yaw, away < shortMove)) {
                p.markSpot = spot;
                p.markYaw = yaw;
                p.markAt = p.markSince = ticks();
                p.markTries = 1;
                p.markReached = false;
                p.markOff = -1.f;
            }
    }
}

// A character moved to their mark is watched until the game draws them there. The game takes a far move as a teleport
// and carries it out in its own time - seconds, for an NPC away from the player - and moved home by a scene that just
// ended and out again at once, it can take them back where it had them. So they are moved again now and then, and the
// scene's clock waits for them (awaitingMarks), a few seconds at most.
// Somebody it has not drawn at all since is not waited for as long: a soldier it kept posted out of sight stayed there for
// good, time and again, where others from as far off stood on their marks within two seconds (dev 0.6.106).
constexpr unsigned long long markPatience = 12000;  // ms
constexpr unsigned long long unseenPatience = 5000;  // ms
bool awaitingMarks(const Scene& s);
void keepMarks(Scene& s) {
    const auto now = ticks();
    for (auto& p : s.people) {
        if (!p.markAt || p.walked || !p.cast.actor || p.child) continue;
        Placement here;
        // Where the game draws them: its two records of a character's place can disagree for seconds after a far move.
        float off = -1.f;
        if (readDrawnPlacement(p.cast.actor, here)) {
            const float dx = here.position[0] - p.markSpot[0], dz = here.position[2] - p.markSpot[2];
            off = std::sqrt(dx * dx + dz * dz);
        }
        p.markOff = off;
        if (off >= 0.f && off < (oldShortMoves() ? .5f : 2.f * closeEnough)) {
            if (!p.markReached && (p.markTries > 1 || now - p.markSince > 1500))
                DEV_LOG("[move] actor %llx is drawn on the mark %llu ms after being moved (%d moves).", static_cast<unsigned long long>(p.cast.actor),
                    now - p.markSince, p.markTries);
            p.markReached = true;
            // Watched a moment longer: the game can still take them back where it had them.
            if (now - p.markSince > 1500) p.markAt = 0;
            continue;
        }
        p.markReached = false;
        p.markDrawn = p.markDrawn || drawnNow(p.cast.actor);
        if (now - p.markSince > (p.markDrawn ? markPatience : unseenPatience)) {
            DEV_LOG("[move] actor %llx is still drawn %.1f m from the mark after %llu ms; the scene goes on.", static_cast<unsigned long long>(p.cast.actor), off,
                now - p.markSince);
            p.markAt = 0;
            continue;
        }
        // Moved again only while the game draws them and can read where, and not into a far move still under way: the
        // game carries a teleport out in its own time, and writing their body again meanwhile - every 0.7 s, eight
        // times - wrote into a body the game was busy moving. A far move is sent once more, after 3 s; a short one up
        // to twice more, 0.7 s apart.
        const bool distant = !(off >= 0.f && off < shortMove);
        if (now - p.markAt < (distant ? 3000ull : 700ull)) continue;
        if (off >= 0.f && drawnNow(p.cast.actor) && p.markTries < (distant ? 2 : oldShortMoves() ? 8 : 3) && off < farthestMove) {
            DEV_LOG("[move] actor %llx is drawn %.1f m from the mark %llu ms after being moved; moving again.", static_cast<unsigned long long>(p.cast.actor), off,
                now - p.markSince);
            moveCharacter(p.cast.actor, p.markSpot, p.markYaw, !distant);
            ++p.markTries;
        }
        p.markAt = now;
    }
    if (!s.begun && s.message.empty() && awaitingMarks(s)) s.message = TR_MARK("Waiting for everyone to reach their place.");
}

// Somebody cast on their way somewhere can walk on under the pose, though held: their AI takes no notice of a hold sent
// before the game draws them, it seems. A citizen went 28 m from the scene in half a minute, and was lost to it once the
// game no longer drew them there (Hernand Town, dev 0.6.106). So they are held again, and once they stand they are brought
// back. A few times at most: every move writes their body's records again.
constexpr unsigned long long strayLook = 700;  // ms
constexpr float strayStep = .3f;               // m in that time: a stroll is twice as much, a nudge in passing less
constexpr int strayHolds = 5, strayMoves = 3;
void keepHeld(Scene& s) {
    const auto now = ticks();
    for (auto& p : s.people) {
        if (!p.held || !p.moved || p.walked || p.child || !p.cast.actor || p.cast.actor == playerActor()) continue;
        auto& stray = p.stray;
        if (stray.at && now - stray.at < strayLook) continue;
        Placement here;
        if (!readDrawnPlacement(p.cast.actor, here)) continue;
        const auto apart = [&](const Vec3& from) { return std::hypot(here.position[0] - from[0], here.position[2] - from[2]); };
        const float step = stray.at ? apart(stray.from) : 0.f, off = apart(p.markSpot);
        stray.at = now;
        stray.from = here.position;
        // On their way to the mark, they are for keepMarks.
        if (p.markAt) {
            stray.steps = 0;
            continue;
        }
        if (step > strayStep) {
            if (++stray.steps < 2 || off < closeEnough || stray.holds >= strayHolds) continue;
            stray.steps = 0;
            ++stray.holds;
            static std::atomic<int> told{0};
            if (told.fetch_add(1) < 20) LOG("A character walks on though held, %.1f m from their mark: held again.", off);
            holdAgain(p.cast.actor);
            continue;
        }
        stray.steps = 0;
        if (!stray.holds || stray.moves >= strayMoves || off < 2.f * closeEnough || !(off < farthestMove) || !drawnNow(p.cast.actor)) continue;
        ++stray.moves;
        static std::atomic<int> told{0};
        if (told.fetch_add(1) < 20) LOG("They stand, and are brought back to their mark from %.1f m off.", off);
        moveCharacter(p.cast.actor, p.markSpot, p.markYaw, off < shortMove);
        if (off < shortMove) continue;
        // The game carries a far one out in its own time, and is not to be written into meanwhile: watched as the first was,
        // and sent once more at the most.
        stray.moves = strayMoves;
        p.markAt = p.markSince = now;
        p.markTries = 1;
        p.markReached = p.markDrawn = false;
        p.markOff = -1.f;
    }
}

// Dev: every 2 s, how far each held NPC moved to a mark is drawn from it, and how far they went since - whether their
// own AI is walking them under the pose (camp NPCs' jobs). Not in release builds.
void logDrift(Scene& s) {
#ifndef FAPS_RELEASE
    const auto now = ticks();
    for (auto& p : s.people) {
        if (!p.moved || !p.held || p.walked || p.child || !p.cast.actor) continue;
        if (p.driftAt && now - p.driftAt < 2000) continue;
        Placement here;
        if (!readDrawnPlacement(p.cast.actor, here)) continue;
        const float dx = here.position[0] - p.markSpot[0], dz = here.position[2] - p.markSpot[2];
        const float mx = here.position[0] - p.driftFrom[0], mz = here.position[2] - p.driftFrom[2];
        if (p.driftAt)
            DEV_LOG("[hold] actor %llx is drawn %.2f m from the mark, %.2f m from where they were 2 s ago.", static_cast<unsigned long long>(p.cast.actor),
                std::sqrt(dx * dx + dz * dz), std::sqrt(mx * mx + mz * mz));
        p.driftAt = now;
        p.driftFrom = here.position;
    }
#else
    (void)s;
#endif
}

// Whether the scene waits for someone still on their way to their mark.
// Someone the game does not draw yet, given a moment before their one move, is awaited too: the scene began without
// them, and they appeared on their mark partway through it. So is one it has not drawn since they were chosen, who is
// not even moved before their build says they are grown - as long as a mark is waited for, then the scene goes on.
// Somebody the game has busy where they are - on a cart's seat, asleep at a table - is drawn there for seconds after they
// are moved: seven of them for a man on a cart 4 m off, with everyone else standing about. Their pose reaches the mark from
// where they are drawn (place()), so from close by the scene waits this long for them and no longer.
constexpr unsigned long long nearPatience = 1200;  // ms
constexpr float posedFrom = 8.f;                   // m: farther off the camera may well not have where they stand in view
bool awaitingMarks(const Scene& s) {
    for (const auto& p : s.people) {
        if (!filled(p)) continue;
        const bool posed = p.markAt && p.markOff >= 0.f && p.markOff < posedFrom && ticks() - p.markSince > nearPatience && drawnNow(p.cast.actor);
        if (((p.markAt && !p.markReached && !posed) || (p.setAsideSince && !p.moved)) && !p.walked) return true;
        if (p.grown < 0 && p.waitingSince && ticks() - p.waitingSince < markPatience) return true;
    }
    return false;
}

void leave(Scene& s) {
    // Fixed objects go back to the game's own sway.
    for (const auto& [key, fixed] : s.fixedObjects) if (fixed.sync) objects::unpin(fixed.sync);
    s.fixedObjects.clear();
    // Whoever held a role's hand from outside is the game's own again, all of them.
    for (auto& [actor, body] : s.outsideBodies) {
        setPose(actor, nullptr);
        wantOwnPose(actor, false);
        stopWatching(actor);
    }
    s.outsideBodies.clear();
    for (auto& p : s.people) {
        if (!p.cast.actor) continue;
        setPose(p.cast.actor, nullptr);
        // Let go where they stand: their AI takes them on from there. Moved back home by writing their place, an NPC
        // whose AI is running again can come apart - their body taken home, the character shown where the AI had them,
        // with nothing to bump into and gone from the game's lists.
        if (p.held) holdCharacter(p.cast.actor, false);
        stopWatching(p.cast.actor);
    }
}

// ---- Sound -----------------------------------------------------------------------------------

// A sound with no lap pattern: on every lap from the first, as F.A.P.S 1.0.5 played every sound.
bool everyLap(const Sound& item) { return item.every == 1 && item.after == 0; }

// A song's tail as F.A.P.S 1.0.5 laid it: playing through, on every lap, not looping. Only that plays on to its own end
// once the scene has finished; any other sound still playing then (a looping one, or an imported song or moan) ends
// with the scene.
bool playsPastEnd(const Sound& item) { return item.through && everyLap(item) && !item.loop; }

// How long a sound playing through its laps takes to fade out as the scene finishes.
constexpr float songFade = 1.f;  // seconds
// A decoded sound asked for within this long is still in use: a scene just stopped (played again, it starts at once), or
// a pack on show in the Studio, whose waves are drawn every frame.
constexpr double askedLately = 2.;  // seconds

// Whether a sound's block is due on this time round: its lap pattern, read against the laps of the section the clock is
// in. A block running on from an earlier section (a song laid over several stages) is due there only while its sound
// has not played to its end: a song that ended does not start again, midway, on a later stage's first lap, while one
// whose stage the clock was put in by hand (a seek, a start partway) starts at its own place in the file there.
// `sectionStart`: where the section the clock is in starts, or below any time outside them. `playedOut`: the sound has
// played to its end since the clock was last put anywhere by hand. A sound with no pattern is due wherever its block
// is, as in F.A.P.S 1.0.5.
bool dueOnLap(const Sound& item, int lap, double sectionStart, bool playedOut) {
    if (!item.playsOnLap(lap)) return false;
    return everyLap(item) || !playedOut || item.start >= sectionStart - 1e-4;
}

// Where the clock is, as the sounds' lap patterns read it.
struct LapPlace {
    double now = 0.;
    int lap = 0;                  // its time round the section it is in (Timeline::laps)
    double sectionStart = -1e30;  // where that section starts; below any time outside them
    double sectionEnd = 1e30;     // where it ends; past any time outside them
};
LapPlace lapPlace(const Scene& s) {
    LapPlace at;
    at.now = s.timeline.time();
    at.lap = s.timeline.laps();
    const int section = s.timeline.section();
    if (section >= 0 && at.now >= s.pack->sections[static_cast<std::size_t>(section)].start) {
        const auto& current = s.pack->sections[static_cast<std::size_t>(section)];
        at.sectionStart = current.start;
        if (at.now < current.end) at.sectionEnd = current.end;
    }
    return at;
}

// Whether the clock is in sound `i`'s block, on a lap it is due.
bool inBlock(const Scene& s, std::size_t i, const LapPlace& at) {
    const auto& item = s.pack->sounds[i];
    const double into = at.now - item.start;
    return into >= 0. && into < item.length && dueOnLap(item, at.lap, at.sectionStart, s.playedOut.count(i) > 0);
}

// Whether a sound playing through its laps, its block just moved, plays on: only as a song carried on past its own block,
// over the laps its pattern skips, or on from a stage before the clock's that its block lay in before the move and lies
// in still. Where its block is due now its voice is out of step with it, even with the clock outside it (the block moved
// past the playhead), and moved on into a stage after the clock's, nothing would have started it yet: either way it
// stops, and starts at its new place once the clock is in the block. Kept on, it went on from its old place, and on
// through its new block. `was`: the sound before the move. `playedOut` as for dueOnLap.
bool carriedOn(const Sound& item, const Sound& was, const LapPlace& at, bool playedOut) {
    // Ended by the start of the clock's stage, read as inBlock reads it: a block reaching even a hair into the stage can
    // start its sound there.
    const auto earlier = [&](const Sound& x) { return at.sectionStart - x.start >= x.length; };
    if (item.start >= at.sectionEnd - 1e-4) return false;  // moved on into a later stage
    if (earlier(item) && earlier(was)) return true;        // carried on from a stage before, both before the move and now
    return !dueOnLap(item, at.lap, at.sectionStart, playedOut);
}

// The same sound, field for field: one an edit left alone, wherever it is in the list now.
bool sameSound(const Sound& a, const Sound& b) {
    return a.file == b.file && a.name == b.name && a.start == b.start && a.length == b.length && a.in == b.in &&
           a.volume == b.volume && a.loop == b.loop && a.through == b.through && a.clock == b.clock && a.every == b.every &&
           a.phase == b.phase && a.after == b.after;
}

// Each sound's voice as the scene opens: 1000 + its place in the pack.
void firstVoices(Scene& s) {
    s.voices.clear();
    for (std::size_t i = 0; i < s.pack->sounds.size(); ++i) s.voices.push_back(1000 + i);
    s.nextVoice = 1000 + s.voices.size();
}

// An edit while the scene is open (the Studio's, every frame a block is dragged): a voice whose sound keeps its file,
// looping or not as before, plays on as it was, at the sound's new volume, so changing one block or moving another
// does not cut a song short. Stopping every voice, as before, left a song on a lap its pattern skips silent for the rest
// of the scene.
// Each sound is matched to itself before the edit: unchanged at its own place; else unchanged elsewhere, the nearest
// place first, as a block taken out or put back before it moves it along the list by one (matched by place alone, a
// song moved along was cut, and stayed silent on a lap its pattern skips; nearest, of two blocks alike the one taken
// out is the one that stops); else the sound that was at its place, as the block itself was changed. It keeps that
// sound's voice, where a pause left it and whether it has played out.
// A sound moved (its start, or where it starts in its file) stops, and starts again at its new place once the clock is in
// its block, as before; one playing through plays on only as a song carried on past its own block (carriedOn), which
// has no place on this lap to start from. `was`: the pack before the edit; the scene already has the new one and its
// clock.
void carryVoices(Scene& s, const Pack& was) {
    const auto& before = was.sounds;
    const auto& edited = s.pack->sounds;
    const auto at = lapPlace(s);
    constexpr auto none = static_cast<std::size_t>(-1);
    std::vector<std::size_t> self(edited.size(), none);  // by sound now: its place before the edit
    std::vector<bool> found(before.size(), false);
    const auto take = [&](std::size_t i, std::size_t k) {
        self[i] = k;
        found[k] = true;
    };
    for (std::size_t i = 0; i < edited.size() && i < before.size(); ++i)
        if (sameSound(edited[i], before[i])) take(i, i);
    for (std::size_t i = 0; i < edited.size(); ++i)
        for (std::size_t d = 1; self[i] == none && (d <= i || i + d < before.size()); ++d) {
            if (i + d < before.size() && !found[i + d] && sameSound(edited[i], before[i + d])) take(i, i + d);
            else if (d <= i && i - d < before.size() && !found[i - d] && sameSound(edited[i], before[i - d])) take(i, i - d);
        }
    for (std::size_t i = 0; i < edited.size() && i < before.size(); ++i)
        if (self[i] == none && !found[i]) take(i, i);
    std::vector<std::uint64_t> voices(edited.size());
    std::map<std::size_t, bool> sounding;
    std::map<std::size_t, double> resumeAt;
    std::set<std::size_t> playedOut;
    for (std::size_t i = 0; i < edited.size(); ++i) {
        const auto k = self[i];
        if (k == none) {
            voices[i] = s.nextVoice++;  // a sound the edit added
            continue;
        }
        voices[i] = s.voices[k];
        const auto& item = edited[i];
        const auto& old = before[k];
        bool keep = item.file == old.file && item.loop == old.loop;
        if (keep && (item.start != old.start || item.in != old.in))
            keep = item.through && carriedOn(item, old, at, s.playedOut.count(k) > 0);
        if (!keep) {
            sound::stop(voices[i], .05f);
            continue;
        }
        if (item.volume != old.volume) sound::setVolume(voices[i], item.volume);
        if (const auto on = s.sounding.find(k); on != s.sounding.end()) sounding[i] = on->second;
        if (const auto paused = s.resumeAt.find(k); paused != s.resumeAt.end()) resumeAt[i] = paused->second;
        if (s.playedOut.count(k)) playedOut.insert(i);
    }
    for (std::size_t k = 0; k < before.size(); ++k)
        if (!found[k]) sound::stop(s.voices[k], .05f);  // a sound the edit took out
    s.voices = std::move(voices);
    s.sounding = std::move(sounding);
    s.resumeAt = std::move(resumeAt);
    s.playedOut = std::move(playedOut);
}

// The files a scene's sounds play from.
std::vector<std::filesystem::path> soundFiles(const Scene& s) {
    std::vector<std::filesystem::path> files;
    if (s.pack && s.folder)
        for (const auto& item : s.pack->sounds) files.push_back(*s.folder / L"sounds" / std::filesystem::u8path(item.file));
    return files;
}

void updateSounds(Scene& s, const Timeline::Step& step) {
    const auto& sounds = s.pack->sounds;
    const bool running = s.timeline.playing(), finished = s.timeline.finished();
    const double offset = audioOffset.load() / 1000.;
    // Which time round its stage this is: read after the clock moved, so a wrap this frame already counts.
    const auto at = lapPlace(s);
    for (std::size_t i = 0; i < sounds.size(); ++i) {
        const auto& item = sounds[i];
        const auto file = *s.folder / L"sounds" / std::filesystem::u8path(item.file);
        sound::prepare(file);
        const auto id = s.voices[i];
        const double into = at.now - item.start;
        auto& on = s.sounding[i];
        if (!running) {
            if (on && !(finished && playsPastEnd(item))) {
                // Paused, a sound playing through its laps is picked up where it was, on whatever lap the clock is then.
                if (item.through && !finished) {
                    if (const auto heard = sound::position(id)) s.resumeAt[i] = *heard;
                    else s.playedOut.insert(i);  // it ended as the scene paused
                }
                sound::stop(id, finished && item.through ? songFade : .05f);
            }
            on = false;
            continue;
        }
        if (const auto paused = s.resumeAt.find(i); !on && paused != s.resumeAt.end()) {
            const double from = paused->second;
            s.resumeAt.erase(paused);
            on = sound::play(id, file, from, item.volume, item.loop);
            if (on) {
                sound::setRate(id, s.timeline.rate());
                continue;
            }
        }
        if (item.through && on) {
            // Plays on over loops until its own end or the scene's.
            if (sound::active(id)) {
                sound::setRate(id, s.timeline.rate());
                continue;
            }
            on = false;
            s.playedOut.insert(i);
        }
        // On a lap its pattern skips, a sound is outside its block: it stops, unless it plays through and is playing.
        if (!inBlock(s, i, at)) {
            if (on) sound::stop(id, .03f);
            on = false;
            continue;
        }
        const double length = sound::length(file);
        double want = item.in + into + offset;
        if (item.loop && length > 0.) want = std::fmod((std::max)(0., want), length);
        if (want < 0.) continue;
        bool restart = !on;
        if (on && (step.wrapped || step.jumped) && !item.through) {
            const auto heard = sound::position(id);
            restart = !heard || std::abs(*heard - want) > .03;
        }
        if (restart) {
            on = length > 0. && sound::play(id, file, want, item.volume, item.loop);
            if (on) s.playedOut.erase(i);  // started afresh (the pack went round to its start, say): it may end again
        }
        // At the stage's speed, keeping its pitch.
        if (on) sound::setRate(id, s.timeline.rate());
    }
}

// A moment of every sound the playhead is over while it is dragged: several in a second, each a little longer than the
// wait for the next, so a steady drag is heard without gaps. A place the pointer has left again is passed over.
void updateGrains(Scene& s, double now) {
    constexpr double apart = .07, lasts = .09;  // seconds
    if (s.grainEnds > 0. && (now >= s.grainEnds || s.timeline.playing())) {
        // Playing again, those in their blocks have been started afresh.
        for (std::size_t i = 0; i < s.voices.size(); ++i)
            if (!s.sounding[i]) sound::stop(s.voices[i], .03f);
        s.grainEnds = 0.;
    }
    if (s.timeline.playing()) s.grainDue = false;
    if (!s.grainDue || now < s.grainNext) return;
    s.grainDue = false;
    s.grainNext = now + apart;
    const auto at = lapPlace(s);
    for (std::size_t i = 0; i < s.pack->sounds.size(); ++i) {
        const auto& item = s.pack->sounds[i];
        if (!inBlock(s, i, at)) continue;
        const auto file = *s.folder / L"sounds" / std::filesystem::u8path(item.file);
        const double length = sound::length(file);
        double want = item.in + at.now - item.start + audioOffset.load() / 1000.;
        if (item.loop && length > 0.) want = std::fmod((std::max)(0., want), length);
        if (want >= 0. && want < length && sound::play(s.voices[i], file, want, item.volume, false)) s.grainEnds = now + lasts;
    }
}

// The clock put somewhere by hand. `heard`: what sounds there is heard for a moment, unless the scene plays on from it.
void putAt(Scene& s, double seconds, bool heard) {
    for (auto& p : s.people) p.carry.clear();
    const bool playing = s.timeline.playing();
    s.timeline.seek(seconds);
    if (playing) s.timeline.play();
    s.scrubbed = true;
    clockPut(s);
    // Only a moment heard from the last place is left to sound on. Paused and put elsewhere between two frames, as the
    // Studio does it, the scene's own sounds are still going: left, a song went on for as long as the scene stood still.
    if (s.grainEnds <= 0. || !heard || playing) sound::stopAll();
    s.grainDue = heard && !playing;
    s.sounding.clear();
    s.resumeAt.clear();
    s.playedOut.clear();
}

// The leading sound, while one plays, keeps the time.
void followSound(Scene& s) {
    for (std::size_t i = 0; i < s.pack->sounds.size(); ++i) {
        const auto& item = s.pack->sounds[i];
        if (!item.clock || item.loop || !s.sounding[i]) continue;
        const auto heard = sound::position(s.voices[i]);
        if (!heard) continue;
        s.timeline.follow(item.start + (*heard - item.in) - audioOffset.load() / 1000.);
        return;
    }
}

void fire(Scene& s, const std::vector<const Event*>& events) {
    for (const auto* event : events) {
        auto* p = event->role < static_cast<int>(s.people.size()) ? &s.people[event->role] : nullptr;
        Due one{event->action, event->value, event->extra, p ? p->cast.actor : 0, event->restore};
        // What is done to somebody - their clothes, another mod's doing - waits until their body was seen to be a grown one,
        // and is never done to a child: their part is an empty one. The camera's and Hex Appeal's own are done to no actor.
        if (one.actor && !seenGrown(*p) && one.action.rfind("camera.", 0) != 0 && one.action.rfind("hexappeal.", 0) != 0) {
            if (p->grown != 0) {
                // The last of each, as a scene played from midway has it (Timeline::stateAt); of parts, which are named by the
                // value, the last of each part.
                auto& owed = p->owed;
                const bool part = one.action.rfind("part.", 0) == 0;
                owed.erase(std::remove_if(owed.begin(), owed.end(), [&](const Due& o) { return o.action == one.action && o.extra == one.extra && (!part || o.value == one.value); }), owed.end());
                owed.push_back(std::move(one));
                continue;
            }
            one.actor = 0;
        }
        due.push_back(std::move(one));
    }
}

// ---- The game's skeletons and clips ------------------------------------------------------------

std::mutex rigLock;
std::string rigStatus = TR_MARK("Reading the game's skeletons...");
bool rigsDone = false;
std::vector<std::shared_ptr<const Rig>> rigs;
archive::Index gameClips;
archive::Index faceClips;  // the faces' expressions and actions

// ---- Faces ------------------------------------------------------------------------------------------------------
// An expression as a skeleton's face has it: its clip, the moment it holds when it is not played, which face bones it
// moves (the mouth alone, for the mouth open), the part of the face each is in, and how much of it each takes when the
// expression keeps to one part.
struct FaceSource {
    std::shared_ptr<const FaceClip> clip;
    unsigned hold = 0;
    std::vector<bool> use;
    std::vector<FaceArea> area;  // brows, eyes, mouth (jaw, lips, chin, teeth and tongue), or the cheeks and nose between
    std::vector<std::array<float, 4>> share;  // by FaceArea: the bone's share of a face kept to that part (see faceShareOf)
    // The bones the clip moves at all, at any of its frames. The game's clips key many bones they leave at rest - its
    // eyes-closed clip keys Damiane's nose, cheeks and lips beside her lids - and taking those to the skeleton's rest
    // undid the face the game draws for her there: a held blink pinched her nose and squashed her cheeks.
    std::vector<bool> moved;
    void describe(const Rig& rig) {
        const auto count = clip->bones.size();
        area.resize(count);
        share.resize(count);
        moved.assign(count, false);
        for (std::size_t b = 0; b < count; ++b) {
            area[b] = faceAreaOf(rig, clip->bones[b]);
            for (std::size_t part = 0; part < 4; ++part) share[b][part] = faceShareOf(rig, clip->bones[b], static_cast<FaceArea>(part));
            for (unsigned frame = 0; frame < clip->frames && !moved[b]; ++frame) {
                const auto& t = clip->turns[frame * count + b];
                const auto& m = clip->shifts[frame * count + b];
                const auto& s = clip->scales[frame * count + b];
                // A third of a millimetre, a degree, or a hundredth of its size.
                moved[b] = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] > .0003f * .0003f || std::abs(t[3]) < .99996f ||
                           std::abs(s[0] - 1.f) + std::abs(s[1] - 1.f) + std::abs(s[2] - 1.f) > .01f;
            }
        }
    }
};
std::mutex faceLock;
// By skeleton, whose own faces and expression; null when there is none.
std::map<std::string, std::shared_ptr<const FaceSource>> faceCache;

// Whose own face clips a character has, by their key. The game makes Damiane's and Kliff's expressions for their own
// faces (f_cd_phw_emo_smug_00_0001_damian, ..._kliff), and they move about half as far as the ones everyone else of
// their family shares: worn by Damiane, the shared smug face pushes her cheeks up and draws her brows in twice as far as
// her own does.
std::string ownFaceClips(std::uint32_t key) {
    switch (key) {
    case 1: return "kliff";
    case 4: return "damian";
    default: return {};
    }
}

// A face clip's change at a frame, as FaceClip::strengthAt measures it, leaving out the bones marked.
float strengthWithout(const FaceClip& clip, unsigned frame, const std::vector<bool>& leave) {
    if (frame >= clip.frames) return 0.f;
    float total = 0.f;
    for (std::size_t b = 0; b < clip.bones.size(); ++b) {
        if (leave[b]) continue;
        const auto& t = clip.turns[frame * clip.bones.size() + b];
        const auto& m = clip.shifts[frame * clip.bones.size() + b];
        total += 2.f * std::acos(std::clamp(std::abs(t[3]), 0.f, 1.f)) * .02f + std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    }
    return total;
}

// The mouth open as the character opens it saying "ah": of the spoken lines listed for its family, the moment whose lips
// part closest to an "ah" - opening about half the mouth's width, as wide as at rest, barely pushed out - measured by the
// inner lips and the corners. Natural shapes, rather than a shout held open, whose lower lip pulls up in the middle.
std::shared_ptr<FaceSource> spokenMouth(const Rig& rig, const std::string& folder) {
    const int marks[]{rig.find("B_LipInside_F_00"), rig.find("B_LipInside_F_01"), rig.find("B_Lip_03_L"), rig.find("B_Lip_03_R")};
    if (std::any_of(std::begin(marks), std::end(marks), [](int bone) { return bone < 0; })) return nullptr;
    const float width = std::abs(rig.bones[static_cast<std::size_t>(marks[2])].rest[2] - rig.bones[static_cast<std::size_t>(marks[3])].rest[2]);
    if (!(width > .01f)) return nullptr;
    std::vector<std::pair<std::string, archive::Entry>> lines;
    {
        std::lock_guard guard(rigLock);
        for (const auto& [path, entry] : faceClips)
            if (path.compare(0, folder.size(), folder) == 0) lines.emplace_back(path, entry);
    }
    std::sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::shared_ptr<const FaceClip> best;
    unsigned bestFrame = 0;
    float bestCost = std::numeric_limits<float>::infinity(), bestOpen = 0.f;
    for (const auto& [path, entry] : lines) {
        Bytes bytes;
        try { bytes = archive::read(entry); } catch (...) { continue; }
        std::string error;
        const auto clip = importFaceClip("mouth open", bytes, rig, error);
        if (!clip) continue;
        std::array<int, 4> at{-1, -1, -1, -1};
        for (std::size_t b = 0; b < clip->bones.size(); ++b)
            for (std::size_t m = 0; m < 4; ++m)
                if (clip->bones[b] == marks[m]) at[m] = static_cast<int>(b);
        if (at[0] < 0 || at[1] < 0) continue;
        const auto count = clip->bones.size();
        for (unsigned frame = 0; frame < clip->frames; ++frame) {
            const auto point = [&](std::size_t m) {
                auto p = rig.bones[static_cast<std::size_t>(marks[m])].rest;
                if (at[m] >= 0)
                    for (int i = 0; i < 3; ++i) p[i] += clip->shifts[frame * count + static_cast<std::size_t>(at[m])][i];
                return p;
            };
            const auto shift = [&](std::size_t m) { return at[m] >= 0 ? clip->shifts[frame * count + static_cast<std::size_t>(at[m])][0] : 0.f; };
            const float open = (std::max)(0.f, point(0)[1] - point(1)[1]) / width;
            const float wide = std::abs(point(2)[2] - point(3)[2]) / width;
            const float out = (shift(0) + shift(1)) / (2.f * width);
            const float cost = 2.f * (open - .46f) * (open - .46f) + (wide - 1.01f) * (wide - 1.01f) + (out - .02f) * (out - .02f);
            if (cost < bestCost) {
                bestCost = cost;
                best = clip;
                bestFrame = frame;
                bestOpen = open;
            }
        }
    }
    if (!best) return nullptr;
    auto made = std::make_shared<FaceSource>();
    made->clip = best;
    made->hold = bestFrame;
    made->describe(rig);
    made->use.resize(best->bones.size());
    for (std::size_t b = 0; b < best->bones.size(); ++b) made->use[b] = made->area[b] == FaceArea::mouth;
    LOG("[face] \"mouth open\" for %s: a spoken line's \"ah\" (%zu lines looked at), frame %u, lips apart %.2f of the mouth's width",
        rig.path.c_str(), lines.size(), bestFrame, bestOpen);
    return made;
}

// `own`: whose own clips to take when the game has them (see ownFaceClips), or empty for the family's.
std::shared_ptr<const FaceSource> faceSource(const Rig& rig, const std::string& face, const std::string& own) {
    // The mouth open is the family's own "ah", whoever says it.
    const auto whose = face == "mouth open" ? std::string() : own;
    const auto key = rig.path + "|" + whose + "|" + face;
    {
        std::lock_guard guard(faceLock);
        if (const auto found = faceCache.find(key); found != faceCache.end()) return found->second;
    }
    // character/model/1_pc/2_phw/phw_01.pab: its faces are under character/motion/1_pc/2_phw/99_facial, named f_cd_phw_.
    std::shared_ptr<FaceSource> made;
    const auto slash = rig.path.rfind('/');
    const std::string model = "character/model/";
    if (slash != std::string::npos && rig.path.compare(0, model.size(), model) == 0) {
        const auto folder = "character/motion/" + rig.path.substr(model.size(), slash - model.size()) + "/99_facial/";
        const auto file = rig.path.substr(slash + 1);
        const auto kind = file.substr(0, file.find('_'));
        const auto emotion = [&](const std::string& id) { return folder + "99_emotion/f_cd_" + kind + "_emo_" + id + "_00_0001.paa"; };
        const auto action = [&](const std::string& id, int take) { return folder + "00_action/f_cd_" + kind + "_act_" + id + "_00_000" + std::to_string(take) + ".paa"; };
        const bool mouth = face == "mouth open";
        if (mouth) {
            if (auto spoken = spokenMouth(rig, "character/motion/" + rig.path.substr(model.size(), slash - model.size()) + "/99_autofacial/")) {
                std::lock_guard guard(faceLock);
                faceCache[key] = spoken;
                return spoken;
            }
        }
        auto path = mouth ? action("attack", 2) : face == "pain" ? action("dam", 3) : face == "shout" ? action("attack", 3)
                  : face == "eyes closed" ? emotion("closeeye") : face == "get hit" ? emotion("get_hit") : emotion(face);
        Bytes bytes;
        {
            std::lock_guard guard(rigLock);
            // The character's own copy of the clip when the game has one, else the family's.
            auto found = whose.empty() ? faceClips.end() : faceClips.find(path.substr(0, path.size() - 4) + "_" + whose + ".paa");
            if (found == faceClips.end()) found = faceClips.find(path);
            if (found != faceClips.end()) {
                path = found->first;
                try { bytes = archive::read(found->second); } catch (...) { }
            }
        }
        std::string error;
        if (auto clip = bytes.empty() ? nullptr : importFaceClip(face, bytes, rig, error)) {
            made = std::make_shared<FaceSource>();
            made->clip = clip;
            made->use.assign(clip->bones.size(), true);
            made->describe(rig);
            if (mouth) {
                // The mouth alone: jaw, lips, chin, teeth and tongue; and its widest moment, by the lower teeth.
                int teeth = -1;
                for (std::size_t b = 0; b < clip->bones.size(); ++b) {
                    made->use[b] = made->area[b] == FaceArea::mouth;
                    if (rig.bones[static_cast<std::size_t>(clip->bones[b])].name == "B_Toothdown_C") teeth = static_cast<int>(b);
                }
                float widest = -1.f;
                for (unsigned frame = 0; teeth >= 0 && frame < clip->frames; ++frame) {
                    const float w = std::abs(clip->turns[frame * clip->bones.size() + static_cast<std::size_t>(teeth)][3]);
                    const float open = 1.f - w;
                    if (open > widest) {
                        widest = open;
                        made->hold = frame;
                    }
                }
            } else {
                // Its strongest moment, the eyelids aside: expressions blink while they hold, and a blink is no part of
                // a smile. The eyes closed face is all eyelids, so it counts them.
                std::vector<bool> lids(clip->bones.size(), false);
                if (face != "eyes closed")
                    for (std::size_t b = 0; b < clip->bones.size(); ++b)
                        lids[b] = rig.bones[static_cast<std::size_t>(clip->bones[b])].name.rfind("B_Eyeside", 0) == 0;
                float strongest = -1.f;
                for (unsigned frame = 0; frame < clip->frames; ++frame)
                    if (const float s = strengthWithout(*clip, frame, lids); s > strongest) {
                        strongest = s;
                        made->hold = frame;
                    }
            }
        } else LOG("No face \"%s\" for %s: %s", face.c_str(), rig.path.c_str(), bytes.empty() ? "the game has no such clip" : error.c_str());
        if (made) LOG("[face] \"%s\" for %s: %s, %zu face bones, %u frames, held at frame %u", face.c_str(), rig.path.c_str(), path.c_str(),
                      made->clip->bones.size(), made->clip->frames, made->hold);
    }
    std::lock_guard guard(faceLock);
    faceCache[key] = made;
    return made;
}

// The player's choice of faces (SimSettings::faceChoice).
enum class FaceChoice { asMade, softer, gentle };
FaceChoice faceChoice() { return static_cast<FaceChoice>(std::clamp(static_cast<int>(std::lround(simSettings().faceChoice)), 0, 2)); }
// How long a face takes to come to that choice when it is changed while a scene plays, seconds; and a mild face to come in.
constexpr float faceTurn = .5f;

// The mild face Gentle has for whoever the scene gives none: the mouth of the game's own calm. Their eyes and brows stay
// the game's, so they blink and look about as they did.
const Expression& mildFace() {
    static const Expression face = [] {
        Expression e;
        e.face = "calm";
        e.part = "mouth";
        return e;
    }();
    return face;
}

// Once a frame, before anyone's face is worked out. As the scene says, as made, the first is 1 and the others 0, so
// faceOf is what it was before there was a choice, and nobody without a face of their own has one written.
void turnFaces(Scene& s, float passed) {
    const auto toward = [&](float now, float to) { return now < to ? (std::min)(to, now + passed / faceTurn) : (std::max)(to, now - passed / faceTurn); };
    const auto choice = faceChoice();
    const float soft = choice == FaceChoice::asMade ? 1.f : std::clamp(simSettings().faceGentle, 0.f, 1.f);
    s.faceSoft = s.faceSoft < 0.f ? soft : toward(s.faceSoft, soft);
    for (std::size_t role = 0; role < s.people.size(); ++role) {
        const auto& own = s.pack->expressions;
        const bool none = choice == FaceChoice::gentle &&
                          std::none_of(own.begin(), own.end(), [&](const Expression& e) { return e.role == static_cast<int>(role); });
        s.people[role].mild = toward(s.people[role].mild, none ? 1.f : 0.f);
    }
}

Expression carriedFace(const Scene& s, const Expression& face, const Lap& lap) {
    return carriedBlock(s.pack->expressions, face, lap, &Expression::fadeIn, &Expression::fadeOut, [&](const Expression& other) {
        return other.role == face.role && other.face == face.face && other.part == face.part;
    });
}

std::vector<BodyPose::FaceMove> faceOf(const Scene& s, const Performer& p, int role, double time) {
    std::vector<BodyPose::FaceMove> moves;
    if (!s.pack || (s.pack->expressions.empty() && s.liveFaces.empty() && p.mild <= 0.f) || !p.binding || !p.binding->rig || !simSettings().faces) return moves;
    auto faces = s.pack->expressions;
    // Over the seam of a lap the player's Loop carries over, a face that lies on both sides of it stays on.
    if (const auto lap = s.timeline.lap(); lap.carries())
        for (auto& face : faces) face = carriedFace(s, face, lap);
    // Added faces keep the live clock: put on the timeline's as far into them as they are now.
    for (auto e : s.liveFaces) {
        e.start = static_cast<float>(time - (s.liveClock - e.start));
        faces.push_back(e);
    }
    // The faces on now, and how far the mouth is open.
    struct On {
        const Expression* expression;
        float weight;
        std::shared_ptr<const FaceSource> source;
        FaceArea part;  // the part of the face it keeps to; `other` for the whole face
    };
    std::vector<On> on;
    float mouth = 0.f, given = 0.f;
    for (const auto& e : faces) {
        if (e.role != role) continue;
        float weight = e.weightAt(static_cast<float>(time));
        given += weight;
        // Softened by the player's choice: what a face shows, not what it does. A mouth opened to sing or to meet
        // something, eyes shut and a blink are as wide as the scene has them, or lids would hang half closed.
        if (s.faceSoft != 1.f && e.face != "mouth open" && e.face != "eyes closed" && e.face != "blink") weight *= s.faceSoft;
        if (weight <= 1e-3f) continue;
        auto source = faceSource(*p.binding->rig, e.face, p.ownFaces);
        if (!source || !source->clip || source->clip->frames == 0) continue;
        const bool open = e.face == "mouth open";  // always the mouth, whatever part it names
        if (open) mouth += weight;
        on.push_back({&e, weight, std::move(source), open ? FaceArea::other : faceAreaNamed(e.part)});
    }
    mouth = (std::min)(mouth, 1.f);
    // The mild face gives way to one another mod puts on them meanwhile, as far as that one is in.
    if (const float weight = p.mild * s.faceSoft * (1.f - (std::min)(given, 1.f)); weight > 1e-3f) {
        const auto& mild = mildFace();
        auto source = faceSource(*p.binding->rig, mild.face, p.ownFaces);
        if (source && source->clip && source->clip->frames) on.push_back({&mild, weight, std::move(source), faceAreaNamed(mild.part)});
    }
    // How much of a face a bone takes: all of it for a whole face; for a face kept to one part, all of it in that part
    // and a share fading out across the skin around it, so the rest of the face stays the game's without a step between.
    const auto shareOf = [](const On& face, std::size_t b) {
        return face.part == FaceArea::other ? 1.f : face.source->share[b][static_cast<std::size_t>(face.part)];
    };
    const auto keeps = [&](const On& face, std::size_t b) { return face.source->use[b] && face.source->moved[b] && shareOf(face, b) > 0.f; };
    // Faces that move the same bone blend as whole shapes, never past the full move of any one of them: an open mouth on
    // a smile opens the jaw and parts the lips by shares of each, so no lip takes both moves at once, and eyes closed on
    // a smile close as far as either closes them. As far as the mouth is open, its bones are the open mouth's alone, and
    // the cheeks around it give way as far as they share the mouth's moves: held by a smile while the mouth below them
    // opened, they rose against it.
    const auto mouthShare = static_cast<std::size_t>(FaceArea::mouth);
    const auto weightOn = [&](const On& face, std::size_t b) {
        const float yields = face.expression->face == "mouth open" ? 0.f : face.source->share[b][mouthShare];
        return face.weight * shareOf(face, b) * (1.f - mouth * yields);
    };
    std::map<int, float> total;  // rig bone -> the weight of every face on it
    for (const auto& face : on)
        for (std::size_t b = 0; b < face.source->clip->bones.size(); ++b)
            if (keeps(face, b)) total[face.source->clip->bones[b]] += weightOn(face, b);
    const float strength = (std::max)(0.f, simSettings().faceStrength);
    // Each bone's shape: the faces' changes averaged by their weights, and how far towards it the face goes.
    struct Shape {
        XMVECTOR turn = XMVectorZero(), shift = XMVectorZero(), stretch = XMVectorZero();
        float weight = 0.f;
    };
    std::map<int, Shape> shapes;
    for (const auto& face : on) {
        const auto& e = *face.expression;
        const auto& clip = *face.source->clip;
        // Played, it runs through its own motion over and over from where it starts; otherwise its strongest moment.
        float frame = static_cast<float>(face.source->hold);
        if (e.play && clip.frames > 1) frame = std::fmod(static_cast<float>(time - e.start) * 30.f, static_cast<float>(clip.frames - 1));
        const auto first = static_cast<unsigned>(std::clamp(frame, 0.f, static_cast<float>(clip.frames - 1)));
        const auto second = (std::min)(first + 1, clip.frames - 1);
        const float between = frame - static_cast<float>(first);
        const auto count = clip.bones.size();
        for (std::size_t b = 0; b < count; ++b) {
            if (!keeps(face, b)) continue;
            const float sum = total[clip.bones[b]];
            const float weight = weightOn(face, b) / (std::max)(1.f, sum);
            if (weight <= 1e-4f) continue;
            auto turn = XMQuaternionSlerp(load(clip.turns[first * count + b]), load(clip.turns[second * count + b]), between);
            const auto shift = XMVectorLerp(load(clip.shifts[first * count + b]), load(clip.shifts[second * count + b]), between);
            const auto stretch = clip.scales.empty() ? XMVectorZero()
                : XMVectorLerp(load(clip.scales[first * count + b]), load(clip.scales[second * count + b]), between) - XMVectorSet(1, 1, 1, 0);
            auto& shape = shapes[clip.bones[b]];
            if (XMVectorGetX(XMVector4Dot(turn, shape.turn)) < 0.f) turn = -turn;
            shape.turn += turn * weight;
            shape.shift += shift * weight;
            shape.stretch += stretch * weight;
            shape.weight += weight;
        }
    }
    for (const auto& [bone, shape] : shapes) {
        if (shape.weight <= 1e-4f) continue;
        // Expression strength past 1 makes each shape stronger; the face still only goes as far as the weights say.
        const auto turn = XMQuaternionSlerp(XMQuaternionIdentity(), XMQuaternionNormalize(shape.turn), strength);
        const auto scale = XMVectorSet(1, 1, 1, 0) + shape.stretch / shape.weight * strength;
        moves.push_back({bone, storeQuat(turn), storeVec(shape.shift / shape.weight * strength), (std::min)(1.f, shape.weight), storeVec(scale)});
    }
    return moves;
}

constexpr std::string_view playedMotions = "character/motion/1_pc/";

// Of the faces' clips only their expressions, actions and spoken English lines (a few of which are kept, for the mouth's
// natural shapes).
bool faceClipFile(std::string_view path) {
    return path.size() > 4 && path.substr(path.size() - 4) == ".paa" && path.substr(0, playedMotions.size()) == playedMotions &&
           (path.find("/99_facial/99_emotion/") != path.npos || path.find("/99_facial/00_action/") != path.npos ||
            path.find("/99_autofacial/english(us)/") != path.npos);
}

// Takes the faces' clips out of `index`: every expression and action, and twelve spoken lines a family.
archive::Index takeFaceClips(archive::Index& index) {
    archive::Index faces;
    std::map<std::string, std::vector<std::pair<std::string, archive::Entry>>> spoken;  // by family folder
    for (auto it = index.begin(); it != index.end();) {
        const auto speech = it->first.find("/99_autofacial/");
        if (speech != it->first.npos) spoken[it->first.substr(0, speech)].emplace_back(it->first, it->second);
        else if (it->first.find("/99_facial/") != it->first.npos) faces.emplace(it->first, it->second);
        else {
            ++it;
            continue;
        }
        it = index.erase(it);
    }
    // Twelve spoken lines a family, spread over them all, are plenty to find each mouth shape in.
    for (auto& [family, lines] : spoken) {
        std::sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        const auto count = (std::min)(lines.size(), std::size_t{12});
        for (std::size_t i = 0; i < count; ++i) faces.emplace(lines[i * lines.size() / count]);
    }
    return faces;
}

// A pack as a scene plays it: its kind's settings on (core/tuning.h); and walking along, every clip in place, nobody put
// anywhere by the pack (the game has them where they are), and its ending a stay.
std::shared_ptr<const Pack> prepared(const std::shared_ptr<const Pack>& pack, const PlayFlags& flags) {
    auto made = tuning::tuned(pack);
    if (!made || !flags.walkAlong) return made;
    auto walking = std::make_shared<Pack>(*made);
    for (auto& role : walking->roles) role.x = role.z = role.yaw = 0.f;
    for (auto& clip : walking->clips) {
        clip.inPlace = true;
        clip.shared = false;
        clip.x = clip.z = clip.yaw = 0.f;
    }
    walking->ending = Pack::Ending::stay;
    walking->repeat = false;
    return walking;
}

// The SDK's frame listeners, called first in the frame with nothing held: they may call anything of the SDK, a step or
// a section included. Once a frame: the game's two frame calls a moment apart count as one.
void listenFrames() {
    gameThread.store(GetCurrentThreadId());
    static double listenedAt = -1.;
    std::vector<std::pair<FrameListener, void*>> calls;
    {
        std::lock_guard held(listenLock);
        calls = frameListeners;
    }
    const double now = clockSeconds();
    if (listenedAt >= 0. && now - listenedAt < .0005) return;
    const float seconds = listenedAt < 0. ? 0.f : static_cast<float>(std::clamp(now - listenedAt, 0., 1.));
    listenedAt = now;
    listenFrame.fetch_add(1);
    for (const auto& [callback, user] : calls) {
        try {
            callback(user, seconds);
        } catch (...) {
        }
    }
}

// Characters asked about for castable and not asked again for 10 s are watched no longer (unless a scene has them); the
// answers are kept for as long as they are there, so that one measured earlier can still be fetched from where the game
// does not draw them.
void forgetCastChecks() {
    static std::uint64_t lookedAt = 0;
    const auto now = ticks();
    if (now - lookedAt < 1000) return;
    lookedAt = now;
    std::vector<std::uintptr_t> stale;
    {
        std::lock_guard held(castLock);
        for (auto it = castChecks.begin(); it != castChecks.end();) {
            auto& c = it->second;
            if (c.watching && now - c.askedAt > 10000) {
                c.watching = false;
                stale.push_back(it->first);
            }
            it = now - c.askedAt > 120000 && !c.watching && (c.answer < 0 || !actorAlive(it->first)) ? castChecks.erase(it) : std::next(it);
        }
    }
    if (stale.empty()) return;
    std::lock_guard guard(lock);
    for (const auto actor : stale) {
        bool used = false;
        if (scene) {
            for (const auto& p : scene->people) used = used || p.cast.actor == actor;
            used = used || scene->outsideBodies.count(actor) > 0;
        }
        if (!used) watchActor(actor, false);
    }
}

void useBindings(const std::vector<std::shared_ptr<const Binding>>& found) {
    setBindings(found);
    // A part can be kept for a body: for any the installed game's people have (core/cast.h).
    std::vector<std::string> bodies;
    for (const auto& binding : found)
        if (standsAsPerson(*binding)) bodies.push_back(binding->rig->path);
    cast::alsoBodies(bodies);
}

// New people may be on a creature's skeleton of their own, as the harpies are. Who the game's people are is read meanwhile
// (game/people.cpp), and that can take its time: nobody else waits for it.
void readNewRigs(std::vector<std::shared_ptr<const Binding>> found) {
    while (censusUnderWay.load()) Sleep(100);
    const auto* census = liveCensus.load(std::memory_order_acquire);
    if (!census) return;
    const auto before = found.size();
    for (const auto& [path, entry] : census->skeletons) {
        if (std::any_of(found.begin(), found.end(), [&](const auto& had) { return had->rig->path == path; })) continue;
        try {
            std::string error;
            if (auto binding = bindRig(std::make_shared<const Rig>(readRig(path, archive::read(entry))), error)) found.push_back(std::move(binding));
            else LOG("The skeleton %s can't be used: %s.", path.c_str(), error.c_str());
        } catch (const std::exception& error) {
            LOG("The skeleton %s can't be read: %s.", path.c_str(), error.what());
        }
    }
    if (found.size() == before) return;
    useBindings(found);
    LOG("Read %zu skeletons of new people.", found.size() - before);
}

void readRigs(std::filesystem::path root) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    try {
        unsigned unreadable = 0;
        constexpr std::string_view models = "character/model/1_pc/", harpy = "character/model/2_mon/cd_m0047_00_karanda/";
        constexpr std::string_view variations = "character/binary/skeletonvariation/1_pc/";
        const auto headFile = [&](std::string_view path) {
            return path.size() > 5 && path.substr(path.size() - 5) == ".pabc" && path.substr(0, variations.size()) == variations &&
                   path.find("/head/head/") != path.npos;
        };
        const auto wanted = [&](std::string_view path) {
            const auto type = path.size() > 4 ? path.substr(path.size() - 4) : std::string_view();
            // The people's skeletons and the harpies', body clips, the faces' clips F.A.P.S uses, and the heads' variations.
            return (type == ".pab" && (path.substr(0, models.size()) == models || path.substr(0, harpy.size()) == harpy)) ||
                   (type == ".paa" && path.substr(0, playedMotions.size()) == playedMotions && path.find("/99_") == path.npos) ||
                   faceClipFile(path) || headFile(path);
        };
        archive::Index index;
        // What a DLC brings is in its own folder: a new people's skeleton, and clips.
        for (const auto& folder : archive::roots(root)) {
            unsigned failed = 0;
            for (auto& [path, entry] : archive::scan(folder, {".pab", ".paa", ".pabc"}, wanted, &failed)) index[path] = std::move(entry);
            unreadable += failed;
        }
        auto faces = takeFaceClips(index);
        archive::Index heads;
        for (auto it = index.begin(); it != index.end();) {
            if (!headFile(it->first)) {
                ++it;
                continue;
            }
            heads.emplace(it->first, it->second);
            it = index.erase(it);
        }
        std::vector<std::shared_ptr<const Binding>> found;
        std::vector<std::shared_ptr<const Rig>> read;
        for (auto it = index.begin(); it != index.end();) {
            if (it->first.compare(it->first.size() - 4, 4, ".pab") != 0) {
                ++it;
                continue;
            }
            try {
                auto rig = std::make_shared<const Rig>(readRig(it->first, archive::read(it->second)));
                std::string error;
                if (auto binding = bindRig(rig, error)) {
                    found.push_back(binding);
                    read.push_back(rig);
                }
            } catch (const std::exception&) {
                // Another skeleton may still do.
            }
            it = index.erase(it);
        }
        LOG("Read %zu character skeletons and listed %zu of the game's clips and %zu of its face clips.", found.size(), index.size(), faces.size());
        useBindings(found);
        // Each skeleton's heads: character/model/1_pc/2_phw/phw_01.pab wears those under
        // character/binary/skeletonvariation/1_pc/2_phw/head/head/.
        for (const auto& rig : read) {
            const auto slash = rig->path.rfind('/');
            const std::string model = "character/model/";
            if (slash == std::string::npos || rig->path.compare(0, model.size(), model) != 0) continue;
            const auto folder = "character/binary/skeletonvariation/" + rig->path.substr(model.size(), slash - model.size()) + "/head/head/";
            std::vector<FaceHead> worn;
            for (const auto& [path, entry] : heads) {
                if (path.compare(0, folder.size(), folder) != 0) continue;
                try {
                    auto head = readFaceHead(path.substr(folder.size()), archive::read(entry), *rig);
                    if (std::count(head.known.begin(), head.known.end(), true) >= 50) worn.push_back(std::move(head));
                } catch (const std::exception&) {
                    // Another head may still do.
                }
            }
            if (worn.empty()) continue;
            LOG("[face] %zu heads for %s.", worn.size(), rig->path.c_str());
            setFaceHeads(rig->path, std::move(worn));
        }
        {
            std::lock_guard guard(rigLock);
            rigs = std::move(read);
            gameClips = std::move(index);
            faceClips = std::move(faces);
            rigsDone = !found.empty();
            rigStatus = rigsDone ? "" : TR_MARK("The game's character skeletons could not be read.");
        }
        readNewRigs(std::move(found));
    } catch (const std::exception& error) {
        LOG_ERR("The game's skeletons could not be read: %s", error.what());
        std::lock_guard guard(rigLock);
        rigStatus = TR_MARK("The game's character skeletons could not be read.");
    }
}

}

void Motions::folder(const std::filesystem::path& value) {
    if (value == folder_) return;
    folder_ = value;
    loaded_.clear();
}

const Motion* Motions::get(const std::string& name) {
    for (const auto& [known, motion] : loaded_) if (known == name) return motion.get();
    if (!safeFile(name)) return nullptr;
    // A missing file is remembered as missing, so it is not looked for every frame.
    loaded_.emplace_back(name, readMotion(folder_ / L"motions" / std::filesystem::u8path(name)));
    return loaded_.back().second.get();
}

void Motions::lookAgain() {
    loaded_.erase(std::remove_if(loaded_.begin(), loaded_.end(), [](const auto& entry) { return !entry.second; }), loaded_.end());
}

// The pack's MMD cameras not read yet: each VMD under cameras/, its camera keys alone.
void readCameras(const Pack& pack, const std::filesystem::path& folder, std::map<std::string, MmdCameraTrack>& into) {
    for (const auto& camera : pack.cameras) {
        if (into.count(camera.file)) continue;
        std::ifstream in(folder / L"cameras" / std::filesystem::u8path(camera.file), std::ios::binary);
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), {});
        try {
            into[camera.file] = readMmd(bytes, false).camera;
        } catch (const std::exception& e) {
            LOG("The camera %s could not be read: %s", camera.file.c_str(), e.what());
            into[camera.file] = {};
        }
    }
}

namespace {
// Somebody chosen for a role, by the game's own id for them: another mod names none (api.cpp). Chosen by name and no
// longer there, nobody: who stands at their address now was never chosen.
Performer chosen(Cast cast) {
    std::string id;
    if (cast.actor && cast.actor != playerActor() && characterId(cast.actor, id)) {
        if (cast.id.empty()) cast.id = id;
        else if (cast.id != id) {
            LOG("%s, chosen for a part, is no longer there; %s stands in their place, who was not chosen.", cast.id.c_str(), id.c_str());
            cast.actor = 0;
        }
    }
    Performer p;
    p.cast = std::move(cast);
    watchActor(p.cast.actor, true);
    knowGrown(p);
    return p;
}
}

void open(std::shared_ptr<const Pack> pack, std::shared_ptr<const std::filesystem::path> folder, std::vector<Cast> cast, PlayFlags flags) {
    clearProbes();
    auto made = std::make_unique<Scene>();
    made->original = pack;
    made->flags = flags;
    pack = prepared(pack, flags);
    if (flags.playerFree || flags.walkAlong)
        LOG("A scene opens%s%s.", flags.playerFree ? ", leaving the player the game's" : "", flags.walkAlong ? ", walking along with its characters" : "");
    made->pack = pack;
    firstVoices(*made);
    made->folder = folder;
    made->motions.folder(*folder);
    // Read every motion before the scene starts, here rather than on the game's thread.
    for (const auto& clip : pack->clips) made->motions.get(clip.motion);
    for (const auto& item : pack->sounds) sound::prepare(*folder / L"sounds" / std::filesystem::u8path(item.file));
    readCameras(*pack, *folder, made->cameras);
    made->timeline.load(pack);
    made->exact = exactOn.load();
    made->people.resize(pack->roles.size());
    made->last = clockSeconds();
    for (std::size_t i = 0; i < made->people.size() && i < cast.size(); ++i) made->people[i] = chosen(cast[i]);
    std::lock_guard guard(lock);
    retire(scene);
    made->serial = ++serials;
    scene = std::move(made);
}

void edit(std::shared_ptr<const Pack> pack) {
    const auto original = pack;
    Motions motions;
    PlayFlags flags;
    {
        std::lock_guard guard(lock);
        if (!scene) return;
        motions = scene->motions;  // What is read already stays read.
        flags = scene->flags;
    }
    pack = prepared(pack, flags);
    motions.lookAgain();
    for (const auto& clip : pack->clips) motions.get(clip.motion);
    std::lock_guard guard(lock);
    if (!scene) return;
    const bool playing = scene->timeline.playing();
    const auto was = scene->pack;
    scene->pack = pack;
    scene->original = original;
    scene->motions = std::move(motions);
    if (scene->folder) readCameras(*pack, *scene->folder, scene->cameras);
    scene->cameraGrounds.clear();
    // At the same time, and on the same lap of the same stage: an edit is not a new start (Timeline::reload).
    scene->timeline.reload(pack);
    if (playing) scene->timeline.play();
    carryVoices(*scene, *was);
    const auto before = scene->people.size();
    for (std::size_t i = pack->roles.size(); i < before; ++i) {
        auto& p = scene->people[i];
        if (p.held) holdCharacter(p.cast.actor, false);
        setPose(p.cast.actor, nullptr);
        stopWatching(p.cast.actor);
    }
    scene->people.resize(pack->roles.size());
    for (auto& p : scene->people) {  // Marks may have changed.
        p.moved = false;
        p.stand.reset();
    }
}

void setCast(std::size_t role, const Cast& cast) {
    std::lock_guard guard(lock);
    if (!scene || role >= scene->people.size()) return;
    auto& p = scene->people[role];
    if (p.cast.actor == cast.actor && (cast.id.empty() || p.cast.id.empty() || cast.id == p.cast.id)) {
        const auto id = p.cast.id;
        p.cast = cast;
        if (p.cast.id.empty()) p.cast.id = id;
        p.measureIn = 0;
        return;
    }
    // Swapping two characters' roles comes as two changes, and after the first the character this role gives up already
    // plays the other role: that one keeps them watched, posed and held. Let go, they were never drawn for the scene again
    // and it waited for them for ever, posing no one.
    const auto stillCast = [&](std::uintptr_t actor) {
        for (std::size_t other = 0; other < scene->people.size(); ++other)
            if (other != role && scene->people[other].cast.actor == actor) return true;
        return false;
    };
    if (p.cast.actor && !stillCast(p.cast.actor)) {
        if (p.held) holdCharacter(p.cast.actor, false);
        setPose(p.cast.actor, nullptr);
        stopWatching(p.cast.actor);
    }
    p = chosen(cast);
    scene->leftAt = -1e9;
    if (p.cast.actor) readPlacement(p.cast.actor, p.home);
    if (role == 0) {
        scene->anchored = false;
        for (auto& other : scene->people) {
            other.moved = false;
            other.stand.reset();
        }
    }
}

void play() {
    std::lock_guard guard(lock);
    if (!scene) return;
    if (scene->timeline.finished() || scene->timeline.time() >= scene->timeline.duration() - 1e-3) {
        scene->timeline.seek(0.);
        scene->resumeAt.clear();
        scene->playedOut.clear();
        clockPut(*scene);
    }
    // Starting midway, the outfit and whatever else the scene changed by then are changed first.
    fire(*scene, scene->scrubbed ? scene->timeline.stateAt(scene->timeline.time()) : std::vector<const Event*>{});
    scene->scrubbed = false;
    scene->timeline.play();
    scene->last = clockSeconds();
}

void pause() {
    std::lock_guard guard(lock);
    if (scene) scene->timeline.pause();
}

void seek(double seconds) {
    std::lock_guard guard(lock);
    if (scene) putAt(*scene, seconds, false);
}

void scrub(double seconds) {
    std::lock_guard guard(lock);
    if (scene) putAt(*scene, seconds, true);
}

void step(int frames) {
    std::lock_guard guard(lock);
    if (!scene) return;
    auto& s = *scene;
    s.timeline.pause();
    const auto moved = s.timeline.step(frames / 30.);
    for (auto& p : s.people) p.carry.clear();
    fire(s, moved.fired);
    clockPut(s);
    // As after a scrub, sounds are found again from the clock once it runs.
    sound::stopAll();
    s.sounding.clear();
    s.resumeAt.clear();
}

bool goTo(std::size_t section) {
    float start = 0.f;
    {
        std::lock_guard guard(lock);
        if (!scene || section >= scene->pack->sections.size()) return false;
        start = scene->pack->sections[section].start;
    }
    seek(start);
    std::lock_guard guard(lock);
    if (!scene) return false;
    auto& s = *scene;
    // Everyone goes over to it as they do to a stage moved on to, and a scene that plays has what was changed by then.
    const double now = clockSeconds();
    for (auto& p : s.people) blendFromShown(p, now, simSettings().jumpBlend, simSettings().jumpEase);
    if (s.timeline.playing()) {
        fire(s, s.timeline.stateAt(start));
        s.scrubbed = false;
    }
    return true;
}

namespace {
// With the lock held: whether the toggle has this character's gear hidden. Never a child's, and nobody's before they are
// known to be grown.
bool gearHiddenOf(const Scene& s, const Performer& p) {
    if (!p.cast.actor || p.grown != 1) return false;
    const auto own = s.gearOf.find(p.cast.actor);
    return own != s.gearOf.end() ? own->second : s.gearHidden;
}
const Performer* castAs(const Scene& s, std::uintptr_t actor) {
    const auto found = std::find_if(s.people.begin(), s.people.end(), [&](const Performer& p) { return p.cast.actor == actor; });
    return actor && found != s.people.end() ? &*found : nullptr;
}

// Whether an action takes something off somebody, or puts something else on them; showing it again takes nothing.
bool undresses(const std::string& action, const std::string& value) {
    if (action == "part.hide" || action == "outfit.wear") return true;
    return action.rfind("outfit.", 0) == 0 && actions::yes(value);
}
// Somebody known by who they are is a yes at once, wherever they are (castable). Before anything is done to them all the same
// their body is looked at, if the game draws them: 0 when it is a child's, -1 for the moment it takes to be told.
int drawnGrown(std::uintptr_t actor, const std::string& id) {
    std::lock_guard held(castLock);
    auto& c = castChecks[actor];
    if (c.id != id) return -1;
    if (c.measured) return c.answer;
    const auto now = ticks();
    c.askedAt = now;
    if (!c.watching) {
        watchActor(actor, true);
        c.watching = true;
        c.watchedAt = now;
    }
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> locals;
    if (actorBuild(actor, binding, locals) && binding)
        if (Fit fit(binding); fit.measure(locals)) {
            c.measured = true;
            if (saysChild(id, fit)) {
                c.answer = 0;
                c.childs = childsBody(id, fit);
                c.answeredAt = now;
                LOG("A character known as grown is drawn with a child's body: left alone.");
            }
            return c.answer;
        }
    return now - c.watchedAt < 500 ? -1 : c.answer;
}
// The same of the player's character. The game's three are known; a later update's is looked at as well, and is a child by who
// they are or by a child's body, never by their height or face.
int playedGrown(std::uintptr_t actor) {
    std::string id;
    if (!characterId(actor, id)) return 1;
    if (playedChild(id)) return 0;
    if (listedGrown(id)) return 1;
    std::lock_guard held(castLock);
    auto& c = castChecks[actor];
    if (c.id != id) {
        c = {};
        c.id = id;
    }
    if (c.childs) return 0;
    const auto now = c.askedAt = ticks();
    if (!c.watching) {
        watchActor(actor, true);
        c.watching = true;
        c.watchedAt = now;
    }
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> locals;
    if (actorBuild(actor, binding, locals) && binding)
        if (Fit fit(binding); fit.measure(locals)) {
            if (!saysPlayedChild(id, fit)) return 1;
            c.answer = 0;
            c.measured = c.childs = true;
            c.answeredAt = now;
            return 0;
        }
    return now - c.watchedAt < 500 ? -1 : 1;
}
// Whether it may be done to them, in a scene or out of one: 1 to the player, a grown person or what is no person (a
// horse's tack), 0 never, -1 while it is not known yet.
int mayUndress(std::uintptr_t actor) {
    std::string id;
    if (!actor) return 1;
    if (actor == playerActor()) return playedGrown(actor);
    if (characterId(actor, id) && !humanId(id) && !childId(id)) return 1;
    const int may = castable(actor);
    return may == 1 ? drawnGrown(actor, id) : may;
}
}

bool hideGear(bool hidden) {
    std::lock_guard guard(lock);
    // A scene that has come to its end has given everything back: nothing would say when to give it back again.
    if (!scene || scene->timeline.finished()) return false;
    scene->gearHidden = hidden;
    scene->gearOf.clear();
    return true;
}

bool hideGear(std::uintptr_t actor, bool hidden) {
    std::lock_guard guard(lock);
    const auto* p = scene && !scene->timeline.finished() ? castAs(*scene, actor) : nullptr;
    if (!p || p->child) return false;
    scene->gearOf[actor] = hidden;
    return true;
}

bool gearHidden(std::uintptr_t actor) {
    std::lock_guard guard(lock);
    const auto* p = scene ? castAs(*scene, actor) : nullptr;
    return p && gearHiddenOf(*scene, *p);
}

bool runNow(const std::string& action, std::uintptr_t actor, const std::string& value, const std::string& extra) {
    if (undresses(action, value) && !mayUndress(actor)) {
        LOG("\"%s\" was asked for on someone who may not be undressed; it is not done.", action.c_str());
        return false;
    }
    std::lock_guard guard(lock);
    if (soon.size() < 256) soon.push_back({action, value, extra, actor, false, ticks()});
    return true;
}

bool trigger(const std::string& named) {
    std::lock_guard guard(lock);
    if (!scene || !scene->timeline.waiting()) return false;
    const auto* section = scene->timeline.waitingFor();
    const auto same = [&](const std::string& text) { return _stricmp(text.c_str(), named.c_str()) == 0; };
    if (!named.empty() && !same(section->name) && !same(scene->pack->buttonOf(*section)) &&
        !same(scene->pack->buttonFor(static_cast<std::size_t>(section - scene->pack->sections.data())))) return false;
    scene->timeline.trigger();
    ++scene->triggers;
    // Told as it is pressed, so a scene stopped in the same frame is still heard to have had it.
    scene->events.push_back({FAPS_EVENT_TRIGGERED, 0});
    return true;
}

void close() {
    std::lock_guard guard(lock);
    retire(scene);
}

bool hasCameras() {
    std::lock_guard guard(lock);
    return scene && !scene->pack->cameras.empty();
}

namespace {
// Out of everyone's fade zone, the subject's first: the camera backs out along its view, still on what it looks at,
// until it is as far from each head as the game needs to keep drawing them.
// Dev builds: [Debug] CameraKeepAwayCm (0, as made) keeps a directed view at least that far from every head, so no shot
// comes close to anyone - for telling whether close-ups (the game's nearest detail, cloth, hair and physics woken for
// whoever the camera nears) bear on the crashes seen with the camera directed. Read again at most once a second.
// Settings > Advanced > Animation > MMD: Camera keeps from heads.
float keptAway() {
    const float chosen = tuning::current(tuning::Group::mmd)[tuning::Key::cameraKeepAway] / 100.f;
#ifndef FAPS_RELEASE
    static unsigned long long readAt = 0;
    static float metres = 0.f;
    const auto now = ticks();
    if (!readAt || now - readAt > 1000) {
        readAt = now;
        metres = std::clamp(config::number(L"Debug", L"CameraKeepAwayCm", 0), 0, 3000) / 100.f;
    }
    return (std::max)(chosen, metres);
#else
    return chosen;
#endif
}

// Told by whoever asks the camera (stage.h, keepCloseCharacters): the game no longer hides who the camera comes close to.
std::atomic<bool> closeKept{false};
// With nobody hidden for being close, a directed view need only stay out of the head itself: the head's ball is some
// 0.1 m across each way from a point 0.1 m above the joint, and the game's lens cuts off what is nearer than its
// near plane.
constexpr float nearestWhenKept = .3f;

// `onward`: a head behind the eye - a shot from just before a face, looking away from it - has it go on the way it looks
// instead, where that takes it into nobody else's: backing out, it would go through the head and film the back of it.
void keepClear(const Scene& s, XMVECTOR& eye, FXMVECTOR forward, const Performer* subject, float fromSubject, float fromOthers, bool onward = false) {
    const auto there = [](const Performer& p) { return p.hasShown && p.cast.actor; };
    const auto headOf = [&](const Performer& p) { return sceneToWorld(s, modelToScene(p, load(p.shown.place[sHead]))); };
    const auto clear = [&](const Performer& who, float least) {
        const float reach = (std::max)(least, keptAway());
        const auto away = eye - headOf(who);
        const float along = XMVectorGetX(XMVector3Dot(away, forward)), near2 = XMVectorGetX(XMVector3LengthSq(away));
        if (near2 >= reach * reach) return;
        const float half = std::sqrt((std::max)(0.f, along * along - near2 + reach * reach));
        // (Not for the player's own distance, which is told as backing out, and can be metres.)
        if (onward && along > 0.f && reach <= least) {
            const auto on = eye + forward * (half - along);
            if (std::none_of(s.people.begin(), s.people.end(), [&](const Performer& p) {
                    return &p != &who && there(p) && XMVectorGetX(XMVector3Length(on - headOf(p))) < (&p == subject ? fromSubject : fromOthers);
                })) {
                eye = on;
                return;
            }
        }
        eye -= forward * (along + half);
    };
    for (const auto& other : s.people)
        if (&other != subject && there(other)) clear(other, fromOthers);
    if (subject && subject->hasShown) clear(*subject, fromSubject);
    // Never under the ground the scene stands on.
    eye = XMVectorSetY(eye, (std::max)(XMVectorGetY(eye), s.anchor[1] + .05f));
}
}  // namespace

void keepCloseCharacters(bool kept) { closeKept.store(kept, std::memory_order_relaxed); }
float nearestToSubject() { return closeKept.load(std::memory_order_relaxed) ? nearestWhenKept : mmdNearestShot; }
float nearestToOthers() { return closeKept.load(std::memory_order_relaxed) ? nearestWhenKept : mmdClearOthers; }

namespace {
// ---- The player's correction of MMD cameras (stage.h, CameraCorrection) ------------------------------

// As last told (correctCamera): any thread tells, the game's and the render thread read.
std::atomic<bool> correctionOn{false}, correctionAutomatic{true};
std::atomic<float> correctionOffset{0.f};

CameraCorrection correctionNow() {
    CameraCorrection now;
    now.on = correctionOn.load(std::memory_order_relaxed);
    now.automatic = correctionAutomatic.load(std::memory_order_relaxed);
    now.offset = correctionOffset.load(std::memory_order_relaxed);
    return now;
}

// The MMD camera block a moment of the pack is on, as filmAsMade chooses it: where blocks overlap, the last of them.
const Camera* cameraAt(const Scene& s, double t) {
    const Camera* chosen = nullptr;
    for (const auto& camera : s.pack->cameras)
        if (t >= camera.start && t < camera.start + camera.length) chosen = &camera;
    return chosen;
}
const Camera* cameraNow(const Scene& s) { return cameraAt(s, s.timeline.time()); }
// Its frame there, 30 a second.
float cameraFrame(const Camera& camera, double t) { return static_cast<float>((t - camera.start + camera.in) * 30.); }
// The role a camera block is laid over, of a scene with roles.
std::size_t filmedRole(const Scene& s, const Camera& camera) {
    return static_cast<std::size_t>(std::clamp(camera.role, 0, static_cast<int>(s.people.size()) - 1));
}

// The body a role's camera landmarks come from at a moment, as filmAsMade finds it: the clip they play (the strongest
// that is not an overlay), or between their clips the one they last played, held at its end - or, before their first,
// the one to come. `into`: how far into it, seconds. `together`: it is played in the space its file shares with the
// other dancers' (Clip::shared), so their bodies are where the camera's author saw them. Null with nothing to go by.
const Motion* cameraSource(Scene& s, std::size_t role, double now, const Lap* lap, double& into, bool* together = nullptr) {
    const auto layers = roleAt(*s.pack, static_cast<int>(role), now, [&](const std::string& name) { return motionOf(s, name); }, lap);
    const RoleLayer* strongest = nullptr;
    for (const auto& layer : layers)
        if (!layer.overlay && (!strongest || layer.weight > strongest->weight)) strongest = &layer;
    const Motion* source = strongest && strongest->clip ? motionOf(s, strongest->clip->motion) : nullptr;
    into = strongest ? strongest->seconds : 0.;
    if (together) *together = source && strongest->clip->shared;
    if (!source) {
        const Clip* last = nullptr;
        const Clip* next = nullptr;
        for (const auto& clip : s.pack->clips) {
            if (clip.role != static_cast<int>(role)) continue;
            const auto* m = motionOf(s, clip.motion);
            if (!m || m->overlays()) continue;
            if (clip.start + clip.length <= now) {
                if (!last || clip.start + clip.length > last->start + last->length) last = &clip;
            } else if (clip.start > now && (!next || clip.start < next->start)) {
                next = &clip;
            }
        }
        if (const Clip* use = last ? last : next) {
            source = motionOf(s, use->motion);
            const double length = source->duration();
            const double t = last ? use->in + use->length * use->speed : use->in;
            into = use->loop && length > 1e-3 ? std::fmod(t, length) : (std::min)(t, length);
            if (together) *together = use->shared;
        }
    }
    if (!source || source->places.empty() || !(source->leg > 0.f)) return nullptr;
    return source;
}

// MMD's ground against a motion's floor as the importer really put it, found once for each motion of the scene and
// kept: finding it reads every frame of the motion.
float cameraGround(Scene& s, const Motion& motion) {
    const auto known = s.cameraGrounds.find(&motion);
    if (known != s.cameraGrounds.end()) return known->second;
    const float ground = mmdGroundOf(motion);
    s.cameraGrounds.emplace(&motion, ground);
    return ground;
}

// Told by whoever drives the camera (stage.h, filmThroughOwnLens): MMD's field of view can be set in the game's lens.
std::atomic<bool> ownLens{false};

// An MMD camera's view. The camera was made for every dancer of its dance at once, each where the others see them; the
// characters are of other sizes, so it cannot stand right for all of them. It is laid over each dancer in turn, and
// stands where those say, each counting by how much the shot is of them (mmdShotShare): a portrait is laid over the one
// it is of. (Laid over the first role alone, as it was up to dev 0.6.106, a portrait of the fifth dancer in Roly Poly
// was aimed by where the first stood, and in the game's wider lens it went by the first's distance too: into the
// fifth's face, but for the 0.9 m it was kept off.) A dancer whose motion is not of the same dance has no such place,
// and a camera that films only one is laid over them alone.
bool film(Scene& s, float gameFieldOfView, const CameraCorrection& correction, CameraView& view) {
    const double now = s.timeline.time();
    const Camera* const chosen = cameraNow(s);
    if (!chosen) return false;
    const auto track = s.cameras.find(chosen->file);
    if (track == s.cameras.end() || track->second.empty() || s.people.empty()) return false;
    const auto role = filmedRole(s, *chosen);
    if (!s.people[role].fit || !s.people[role].fit->measured() || !s.people[role].everShown) return false;

    const float frame = cameraFrame(*chosen, now);
    auto key = sampleMmdCamera(track->second, frame);
    // Settings > Advanced > Animation > MMD: the camera's field of view and distance, as multiples of its own.
    const auto mmd = tuning::current(tuning::Group::mmd);
    if (mmd[tuning::Key::cameraFov] != 1.f) key.fieldOfView *= mmd[tuning::Key::cameraFov];
    const float distance = mmd[tuning::Key::cameraDistance] != 1.f ? chosen->distance * mmd[tuning::Key::cameraDistance] : chosen->distance;
    constexpr float unit = .08f;  // metres in an MMD unit
    // Through its own lens it stands where MMD has it. Otherwise the game's lens stays, and the camera moves along its
    // view until whoever it films is as large in the picture.
    const bool own = ownLens.load(std::memory_order_relaxed);
    const float lens = own ? mmdOwnLens(key, key.distance * unit * distance) : gameFieldOfView;
    // Its own lens puts it no nearer to anyone than MMD does, and a close-up may be close: it is only kept out of heads.
    // Not while the game hides whoever the camera comes close to, nor through the game's lens, which brings it nearer
    // than it was made to come.
    const bool closely = own && closeKept.load(std::memory_order_relaxed);

    const auto lap = s.timeline.lap();
    // Automatic: heights from MMD's ground as each dance really has it, and the chest landmark matched.
    const bool automatic = correction.on && correction.automatic;
    struct Laid {
        XMVECTOR eye, target, forward, up;
        float share = 0.f;
    };
    // Laid over one role's dancer: where their source body's landmarks are this moment, and where the character's are.
    // The camera was made for the body in the motion they play, in that motion's own space (an MMD motion keeps MMD's).
    // Between the clips, or after the last (a duet whose two dances end apart), it goes on over the clip they last
    // played, held at its end, and the pose they were last shown in (cameraSource).
    const auto lay = [&](std::size_t of, Laid& laid, bool* together, bool only) {
        const auto& p = s.people[of];
        double into = 0.;
        const Motion* source = cameraSource(s, of, now, &lap, into, together);
        if (!source || (!only && !*together)) return false;
        MotionSample sample;
        sampleMotion(*source, static_cast<float>(into), sample);
        const float ground = automatic ? cameraGround(s, *source) : mmdGroundOffset(*source);
        const auto marks = mmdBodyMarks(*source, sample.place, p.shown.place, p.fit->leg(), ground, automatic);
        laid.share = mmdShotShare(key, marks);
        if (!only && !(laid.share > 0.f)) return false;
        MmdView shot;
        if (!mmdShotOnBody(key, marks, lens, distance, shot, closely ? .05f : mmdNearestShot)) return false;
        const auto turn = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), spotOf(p).yaw + s.anchorYaw);
        laid.forward = XMVector3Normalize(XMVector3Rotate(load(shot.forward), turn));
        laid.up = XMVector3Normalize(XMVector3Rotate(load(shot.up), turn));
        laid.eye = sceneToWorld(s, modelToScene(p, load(shot.eye)));
        laid.target = sceneToWorld(s, modelToScene(p, load(shot.target)));
        return true;
    };
    bool together = false;
    Laid laid;
    if (!lay(role, laid, &together, true)) return false;
    int dancers = 1;
    if (together) {
        // (A shot of nobody - the stage, the sky - is laid over the first alone, as it was.)
        Laid sum = laid;
        const auto weigh = [](Laid& l) {
            for (auto* part : {&l.eye, &l.target, &l.forward, &l.up}) *part *= l.share;
        };
        weigh(sum);
        for (std::size_t k = 0; k < s.people.size(); ++k) {
            const auto& p = s.people[k];
            if (k == role || !p.cast.actor || p.child || !p.fit || !p.fit->measured() || !p.everShown || !p.hasShown) continue;
            Laid other;
            bool theirs = false;
            if (!lay(k, other, &theirs, false)) continue;
            weigh(other);
            sum.eye += other.eye;
            sum.target += other.target;
            sum.forward += other.forward;
            sum.up += other.up;
            sum.share += other.share;
            ++dancers;
        }
        if (dancers > 1 && XMVectorGetX(XMVector3Length(sum.forward)) > .5f * sum.share && XMVectorGetX(XMVector3Length(sum.up)) > .5f * sum.share) {
            laid.eye = sum.eye / sum.share;
            laid.target = sum.target / sum.share;
            laid.forward = XMVector3Normalize(sum.forward);
            laid.up = XMVector3Normalize(sum.up);
        }
    }
    auto eye = laid.eye, target = laid.target;
    // The player's own offset, by height alone, the eye and what it looks at together: before the eye is kept clear of
    // heads and of the ground, so both still hold.
    const float lift = correction.on && std::isfinite(correction.offset) ? std::clamp(correction.offset, -mmdLiftMost, mmdLiftMost) : 0.f;
    if (lift != 0.f) {
        const auto raise = XMVectorSet(0.f, lift, 0.f, 0.f);
        eye += raise;
        target += raise;
    }
    if (closely) keepClear(s, eye, laid.forward, nullptr, mmdOutsideHead, mmdOutsideHead, true);
    else keepClear(s, eye, laid.forward, dancers > 1 ? nullptr : &s.people[role], mmdNearestShot, mmdClearOthers);
    const auto finite = [](FXMVECTOR v) { return !XMVector3IsNaN(v) && !XMVector3IsInfinite(v); };
    if (!finite(eye) || !finite(laid.forward) || !finite(laid.up)) return false;
    view.eye = storeVec(eye);
    view.forward = storeVec(laid.forward);
    view.up = storeVec(laid.up);
    view.target = storeVec(target);
    view.fieldOfView = own ? lens : 0.f;
    view.frame = frame;
    view.shot = static_cast<int>(mmdShotAt(track->second, frame));
    view.name = chosen->name;
    return true;
}
}  // namespace

bool cameraView(float gameFieldOfView, CameraView& view) {
    std::lock_guard guard(lock);
    if (!scene || !scene->anchored || scene->pack->cameras.empty()) return false;
    return film(*scene, gameFieldOfView, correctionNow(), view);
}

void filmThroughOwnLens(bool possible) { ownLens.store(possible, std::memory_order_relaxed); }

void correctCamera(const CameraCorrection& correction) {
    correctionOn.store(correction.on, std::memory_order_relaxed);
    correctionAutomatic.store(correction.automatic, std::memory_order_relaxed);
    correctionOffset.store(std::isfinite(correction.offset) ? std::clamp(correction.offset, -mmdLiftMost, mmdLiftMost) : 0.f, std::memory_order_relaxed);
}

bool cameraAuto(CameraAuto& found) {
    found = {};
    const auto correction = correctionNow();
    std::lock_guard guard(lock);
    if (!correction.on || !correction.automatic || !scene || scene->pack->cameras.empty() || scene->people.empty()) return false;
    auto& s = *scene;
    const Camera* const on = cameraNow(s);
    const auto& camera = on ? *on : s.pack->cameras.front();
    const auto role = filmedRole(s, camera);
    const auto& p = s.people[role];
    if (!p.cast.actor || p.child || (!p.refused.empty() && !(p.fit && p.fit->measured()))) {
        found.nobody = true;
        return true;
    }
    if (!p.fit || !p.fit->measured()) {
        found.measuring = true;
        return true;
    }
    const auto lap = s.timeline.lap();
    double into = 0.;
    if (const Motion* source = cameraSource(s, role, on ? s.timeline.time() : camera.start, on ? &lap : nullptr, into))
        found.floor = (mmdGroundOffset(*source) - cameraGround(s, *source)) * p.fit->leg() / source->leg;
    if (!std::isfinite(found.floor)) found.floor = 0.f;
    found.known = true;
    return true;
}

// ---- Placed camera shots and rigs ----------------------------------------------------------------

namespace {
// Where a body spot sits on a character in their model space: from their body as the scene poses it, or, before that
// is known, at about the height a spot has on a person.
XMVECTOR bodySpot(const Performer* p, const std::string& spot) {
    if (spot == "feet") return XMVectorZero();
    const int index = spotIndex(spot);
    if (p && index >= 0 && p->fit && p->fit->measured() && p->hasShown) return load(p->fit->spot(index).centre);
    static constexpr std::pair<int, float> heights[]{{spHead, 1.62f}, {spNeck, 1.5f}, {spChest, 1.33f}, {spLBreast, 1.3f}, {spRBreast, 1.3f},
        {spBelly, 1.12f}, {spHips, .95f}, {spBack, 1.25f}, {spLButtock, .9f}, {spRButtock, .9f}, {spLShoulder, 1.42f}, {spRShoulder, 1.42f},
        {spLThigh, .7f}, {spRThigh, .7f}, {spLKnee, .5f}, {spRKnee, .5f}, {spLCalf, .32f}, {spRCalf, .32f}, {spLAnkle, .08f},
        {spRAnkle, .08f}, {spLFoot, .04f}, {spRFoot, .04f}};
    for (const auto& [which, height] : heights) if (which == index) return XMVectorSet(0, height, 0, 0);
    return XMVectorSet(0, 1.f, 0, 0);
}

// A shot's point in the game's world now.
XMVECTOR shotPoint(const Scene& s, const Shot::Point& point) {
    const auto offset = XMVectorSet(point.x, point.y, point.z, 0);
    if (point.role < 0 || point.role >= static_cast<int>(s.people.size())) return sceneToWorld(s, offset);
    const auto& p = s.people[static_cast<std::size_t>(point.role)];
    return sceneToWorld(s, modelToScene(p, bodySpot(&p, point.spot) + offset));
}

const Performer* performerOf(const Scene& s, std::uintptr_t actor) {
    for (const auto& p : s.people) if (actor && p.cast.actor == actor) return &p;
    return nullptr;
}

// A view from `eye` to `target`, the world's up kept upright.
bool lookFrom(const Scene& s, XMVECTOR eye, FXMVECTOR target, const Performer* subject, CameraView& view) {
    auto forward = target - eye;
    if (XMVectorGetX(XMVector3LengthSq(forward)) < 1e-4f) forward = XMVectorSet(0, 0, 1, 0);
    forward = XMVector3Normalize(forward);
    keepClear(s, eye, forward, subject, nearestToSubject(), nearestToOthers());
    forward = target - eye;
    if (XMVectorGetX(XMVector3LengthSq(forward)) < 1e-4f) return false;
    forward = XMVector3Normalize(forward);
    // Straight up or down has no "up"; tip it a hair.
    if (std::abs(XMVectorGetY(forward)) > .999f) forward = XMVector3Normalize(forward + XMVectorSet(0, 0, .02f, 0));
    const auto finite = [](FXMVECTOR v) { return !XMVector3IsNaN(v) && !XMVector3IsInfinite(v); };
    if (!finite(eye) || !finite(target)) return false;
    view.eye = storeVec(eye);
    view.forward = storeVec(forward);
    view.up = {0.f, 1.f, 0.f};
    view.target = storeVec(target);
    return true;
}

}  // namespace

int shotNow() {
    std::lock_guard guard(lock);
    if (!scene) return -1;
    const double now = scene->timeline.time();
    int found = -1;
    float latest = -1.f;
    const auto& shots = scene->pack->shots;
    for (std::size_t i = 0; i < shots.size(); ++i) {
        const auto& shot = shots[i];
        // Where shots overlap, the one that began last has the view.
        if (!shot.cue && now >= shot.start && now < shot.start + shot.length && shot.start >= latest) {
            found = static_cast<int>(i);
            latest = shot.start;
        }
    }
    return found;
}

int findShot(const std::string& wanted) {
    std::lock_guard guard(lock);
    if (!scene || wanted.empty()) return -1;
    const auto& shots = scene->pack->shots;
    for (std::size_t i = 0; i < shots.size(); ++i)
        if (_stricmp(shots[i].name.c_str(), wanted.c_str()) == 0) return static_cast<int>(i);
    char* end = nullptr;
    const long number = std::strtol(wanted.c_str(), &end, 10);
    return end && *end == 0 && number >= 1 && number <= static_cast<long>(shots.size()) ? static_cast<int>(number - 1) : -1;
}

bool shotOf(int index, Shot& out) {
    std::lock_guard guard(lock);
    if (!scene || index < 0 || index >= static_cast<int>(scene->pack->shots.size())) return false;
    out = scene->pack->shots[static_cast<std::size_t>(index)];
    return true;
}

bool shotView(int index, CameraView& view) {
    std::lock_guard guard(lock);
    if (!scene || !scene->anchored || index < 0 || index >= static_cast<int>(scene->pack->shots.size())) return false;
    const auto& s = *scene;
    const auto& shot = s.pack->shots[static_cast<std::size_t>(index)];
    const Performer* subject = shot.target.role >= 0 && shot.target.role < static_cast<int>(s.people.size())
        ? &s.people[static_cast<std::size_t>(shot.target.role)] : nullptr;
    if (!lookFrom(s, shotPoint(s, shot.eye), shotPoint(s, shot.target), subject, view)) return false;
    view.name = shot.name;
    view.shot = index;
    return true;
}

bool rigView(const RigPoint& eyePoint, const RigPoint& targetPoint, CameraView& view) {
    std::lock_guard guard(lock);
    if (!scene || !scene->anchored) return false;
    const auto& s = *scene;
    const auto where = [&](const RigPoint& point, XMVECTOR& out) {
        const auto offset = XMVectorSet(point.offset[0], point.offset[1], point.offset[2], 0);
        if (!point.actor) {
            out = offset;
            return true;
        }
        if (const auto* p = performerOf(s, point.actor)) {
            out = sceneToWorld(s, modelToScene(*p, bodySpot(p, point.spot) + offset));
            return true;
        }
        // Anyone else: from where they stand and the way they face.
        Placement place;
        if (!actorAlive(point.actor) || !readPlacement(point.actor, place)) return false;
        const auto turn = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), facingOf(place.rotation));
        out = load(place.position) + XMVector3Rotate(bodySpot(nullptr, point.spot) + offset, turn);
        return true;
    };
    XMVECTOR eye, target;
    if (!where(eyePoint, eye) || !where(targetPoint, target)) return false;
    return lookFrom(s, eye, target, performerOf(s, targetPoint.actor), view);
}

bool shotFromView(const std::array<float, 3>& eyeWorld, const std::array<float, 3>& forwardWorld, Shot& shot) {
    std::lock_guard guard(lock);
    if (!scene || !scene->anchored) return false;
    const auto& s = *scene;
    const auto toScene = [&](FXMVECTOR world) {
        return XMVector3Rotate(world - load(s.anchor), XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), -s.anchorYaw));
    };
    const auto eye = load(eyeWorld), forward = XMVector3Normalize(load(forwardWorld));
    const auto inScene = toScene(eye);
    shot.eye = {-1, "head", XMVectorGetX(inScene), XMVectorGetY(inScene), XMVectorGetZ(inScene)};
    // Whoever's head, chest or hips lies nearest the line of sight, within a metre and a half of it.
    float best = 1.5f;
    bool found = false;
    for (std::size_t role = 0; role < s.people.size(); ++role) {
        const auto& p = s.people[role];
        if (!p.cast.actor) continue;
        for (const char* spot : {"head", "chest", "hips"}) {
            const auto at = sceneToWorld(s, modelToScene(p, bodySpot(&p, spot)));
            const float along = XMVectorGetX(XMVector3Dot(at - eye, forward));
            if (along < .3f) continue;
            const float off = XMVectorGetX(XMVector3Length(at - (eye + forward * along)));
            // A little in favour of the head, the way a person looks at a person.
            const float score = off * (std::string(spot) == "head" ? .8f : 1.f);
            if (score < best) {
                best = score;
                shot.target = {static_cast<int>(role), spot, 0.f, 0.f, 0.f};
                found = true;
            }
        }
    }
    if (!found) {
        const auto ahead = toScene(eye + forward * 4.f);
        shot.target = {-1, "head", XMVectorGetX(ahead), XMVectorGetY(ahead), XMVectorGetZ(ahead)};
    }
    return true;
}

// ---- First person: the head a view rides -----------------------------------------------------------

namespace {
// The head as drawn is recorded each time the game draws its character (game/pose.cpp), and a view asks for it between
// frames, on another thread: what it gets is the newest recording, of the frame last drawn - a frame behind the pose
// the next picture will show, as everything read off what was drawn is. It is ridden while new recordings keep being
// seen. None for this long, seconds - or for three of the view's own frames, where those are longer - and the game has
// stopped drawing them: the head stays as last recorded while the body moves on, so the scene's own pose stands in.
// Judged by the recordings seen to change, never by counting the game's frames: its two frame calls can both come in
// one frame, and one recorded before the view looked may be of any age.
constexpr double povStale = .1;
// Not asked about for this long, seconds, what is recorded is of nobody knows when: it counts from the next one seen.
constexpr double povForget = .5;
// A drawn head that went stale is ridden again once new recordings have come without such a gap for this long,
// seconds: one drawn only now and then would have the view going to and fro between it and the scene's own pose.
constexpr double povBack = .5;
// No head is drawn further than this from where the scene's own pose has it, metres at the size they are drawn - not
// in a blend from another stage's pose, nor held, nor moved late by the game. What reads further is not their head
// (the game's memory read wrongly, a character the game has somewhere else), and a camera is never put on it.
constexpr float povHeadWithin = 10.f;

// Where the eye point sits from the head joint on this skeleton, in the head's own axes at rest (a model's: +X left,
// +Y up, -Z out through the face): the middle between its two eyeball joints, each found up the rig's rest pose to the
// head. False on a skeleton without both under its head.
bool restEyes(const Binding& binding, Vec3& out) {
    const auto& rig = *binding.rig;
    const int head = binding.bone[sHead], headCore = binding.at[sHead];
    if (head < 0 || headCore < 0 || static_cast<std::size_t>(headCore) >= binding.reference.size()) return false;
    auto sum = XMVectorZero();
    for (const char* name : {"B_Eyeball_L", "B_Eyeball_R"}) {
        int bone = rig.find(name);
        if (bone < 0) return false;
        // The eyeball in the head bone's own axes: its place against its parent, carried up through each bone between.
        auto within = XMMatrixIdentity();
        int steps = 0;
        for (; bone >= 0 && bone != head && steps < 64; bone = rig.bones[static_cast<std::size_t>(bone)].parent, ++steps) {
            const auto& b = rig.bones[static_cast<std::size_t>(bone)];
            within = within * (XMMatrixRotationQuaternion(XMQuaternionNormalize(load(b.bind))) * XMMatrixTranslationFromVector(load(b.rest)));
        }
        if (bone != head) return false;
        sum += XMVectorSetW(within.r[3], 0.f);
    }
    // Into the model's axes by the head's own turn at rest, which its turn from rest is measured against.
    const auto eye = XMVector3Rotate(XMVectorScale(sum, .5f), XMQuaternionNormalize(load(binding.reference[static_cast<std::size_t>(headCore)])));
    if (XMVector3IsNaN(eye) || !(XMVectorGetX(XMVector3Length(eye)) < .5f)) return false;
    out = storeVec(eye);
    return true;
}

// The same on a skeleton without eyeballs, from the Fit's head ball (core/fit.h): its middle, and three quarters of its
// radius out through the face, about where eyes sit in a head that size.
Vec3 ballEyes(const Fit& fit) {
    const auto middle = fit.spotFrame(spHead).offset;
    return {middle[0], middle[1], middle[2] - .75f * fit.spot(spHead).radius};
}

#ifndef FAPS_RELEASE
// Dev builds, read again at most once a second. The view is put at a Present and first seen in the frame after it. Read
// off the drawn head, it is then a pose behind the body in that picture - two, where the Present fell before the frame's
// own drawing - so the eye trails the skull by what the head moves in a frame, and by a frame more or less as the two
// threads fall. Not seen in game yet. [Debug] PovHead=fit rides the scene's own pose of the head whatever was drawn: the
// newest pose made, never older than the drawn head and at times a frame newer, but without the game's own late
// touches - for telling in game which of the two sits steadier in the body. [Debug] LogPov=1 tells once a second
// which a view rides, how long ago a new recording of the drawn head was seen, and how far apart the two are.
struct PovDebug {
    bool fitOnly = false, log = false;
};
PovDebug povDebug() {
    static std::uint64_t readAt = 0;
    static PovDebug now;
    const auto tick = ticks();
    if (!readAt || tick - readAt > 1000) {
        readAt = tick;
        now.fitOnly = _wcsicmp(config::text(L"Debug", L"PovHead", L"drawn").c_str(), L"fit") == 0;
        now.log = config::number(L"Debug", L"LogPov", 0) != 0;
    }
    return now;
}
#endif
}  // namespace

bool povHead(int role, PovHead& out) {
    std::lock_guard guard(lock);
    if (!scene || !scene->anchored || role < 0 || role >= static_cast<int>(scene->people.size())) return false;
    auto& s = *scene;
    auto& p = s.people[static_cast<std::size_t>(role)];
    // Somebody posed by the scene: an adult, measured, and given a pose already.
    if (!p.cast.actor || p.child || !p.binding || !p.binding->rig || !p.fit || !p.fit->measured() || !p.hasShown) return false;
    const int bone = p.binding->bone[sHead], core = p.binding->at[sHead];
    if (bone < 0 || core < 0 || static_cast<std::size_t>(core) >= p.binding->reference.size()) return false;
    if (p.eyeOf != p.binding.get()) {
        p.eyeOf = p.binding.get();
        p.eyeballs = restEyes(*p.binding, p.eyeFromHead);
    }
    const Vec3 eyes = p.eyeballs ? p.eyeFromHead : ballEyes(*p.fit);
    // The size they are drawn at: everything of them is that much further from where they stand, the eye from its
    // joint as well. Taken as one size, the mean of the three, as the game draws nobody stretched - and only a size a
    // character could have, as the scene's own pose of the head, which the drawn one is judged by below, goes by it.
    Placement here;
    if (readDrawnPlacement(p.cast.actor, here)) {
        const float read = (here.scale[0] + here.scale[1] + here.scale[2]) / 3.f;
        if (read > .2f && read < 5.f) p.drawnSize = read;
    }
    const float size = p.drawnSize;

    // The scene's own pose of the head, in the world as the scene places their body: the Fit's joint, and its turn
    // from the reference stance turned as the role stands.
    const auto mark = modelToWorld(s, p, XMVectorZero());
    const auto fitPlace = mark + (modelToWorld(s, p, load(p.fit->frame(sHead).place)) - mark) * size;
    const auto fitTurn = XMQuaternionNormalize(
        XMQuaternionMultiply(load(p.fit->referenceTurn(sHead)), XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), spotOf(p).yaw + s.anchorYaw)));
    // The head as drawn: asked for from now on, and what was last recorded of it.
    probeJoint(p.cast.actor, bone);
    Vec3 at{};
    Quat turned{0, 0, 0, 1};
    unsigned frame = 0;
    const bool recorded = drawnBone(p.cast.actor, bone, at, turned, frame);
    // Whether it is still being recorded, by the recordings this view has seen change.
    const double now = clockSeconds(), since = now - p.povAsked;
    p.povAsked = now;
    double age = -1.;
    bool fresh = false;
    if (since < 0. || since > povForget || p.povOf != p.cast.actor) {
        // Asked about for the first time, after a while, or with somebody else in the role: whatever is recorded now
        // is taken as old.
        p.povOf = p.cast.actor;
        p.povFrame = frame;
        p.povRecorded = p.povSteady = -1e9;
        p.povServed = p.povLapsed = false;
    } else {
        const double allowed = (std::max)(povStale, 3. * since);
        if (recorded && frame != p.povFrame) {
            if (now - p.povRecorded > allowed) p.povSteady = now;
            p.povFrame = frame;
            p.povRecorded = now;
        }
        age = now - p.povRecorded;
        fresh = recorded && age <= allowed;
    }
    // Its turn from rest is its drawn turn against the turn the rig's head has at rest. And it is theirs only near
    // where the scene's own pose has their head: that comes from the scene's place and the pose it made, nothing read
    // from the game this frame, so a place read wrongly cannot vouch for itself.
    XMVECTOR place = XMVectorZero(), turn = XMQuaternionIdentity();
    if (fresh) {
        place = load(at);
        turn = XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionInverse(XMQuaternionNormalize(load(p.binding->reference[static_cast<std::size_t>(core)]))),
                                                          load(turned)));
        const bool theirs = !XMVector3IsNaN(place) && !XMVector4IsNaN(turn) &&
                            XMVectorGetX(XMVector3Length(place - fitPlace)) < povHeadWithin * (std::max)(1.f, size);
        if (!theirs) {
            p.povSteady = now;
            fresh = false;
        }
    }
    // Once it has gone stale under a view, it is gone back to only when it has come steadily for a while.
    if (!fresh && p.povServed) p.povLapsed = true;
    bool drawn = fresh && (!p.povLapsed || now - p.povSteady >= povBack);
    p.povServed = drawn;
    if (drawn) p.povLapsed = false;
#ifndef FAPS_RELEASE
    const auto debug = povDebug();
    if (debug.log) {
        static std::uint64_t toldAt = 0;
        if (const auto tick = ticks(); tick - toldAt > 1000) {
            toldAt = tick;
            // The drawn head against the scene's own pose of it, whichever is ridden: while the scene plays that is how
            // far the head drawn last trails the pose made since, and paused, what the game adds to the scene's pose.
            const bool both = recorded && !XMVector3IsNaN(load(at)) && !XMVector4IsNaN(load(turned));
            const auto drawnTurn = XMQuaternionNormalize(XMQuaternionMultiply(
                XMQuaternionInverse(XMQuaternionNormalize(load(p.binding->reference[static_cast<std::size_t>(core)]))), load(turned)));
            const float apart = both ? XMVectorGetX(XMVector3Length(load(at) - fitPlace)) : 0.f;
            const float angle = both ? 2.f * std::acos((std::min)(1.f, std::abs(XMVectorGetX(XMVector4Dot(drawnTurn, fitTurn))))) : 0.f;
            DEV_LOG("[pov] role %d's head: %s%s; recorded in frame %u, now %u; a new recording last seen %.0f ms ago, asked %.0f ms after the last ask; "
                    "the drawn head is %.1f mm and %.2f degrees from the scene's own pose of it; eye point from %s, %.1f cm from the joint; drawn "
                    "at %.3f of their size.",
                    role + 1, drawn && !debug.fitOnly ? "the drawn bone" : "the scene's own pose", debug.fitOnly ? " ([Debug] PovHead=fit)" : "", frame,
                    drawnFrame(), age < 0. || age > 1e6 ? -1. : age * 1000., since < 0. || since > 1e6 ? -1. : since * 1000., apart * 1000.f,
                    XMConvertToDegrees(angle), p.eyeballs ? "the rig's eyeballs" : "the head ball", XMVectorGetX(XMVector3Length(load(eyes))) * 100.f, size);
        }
    }
    if (debug.fitOnly) drawn = false;
#else
    (void)age;
#endif
    if (!drawn) {
        place = fitPlace;
        turn = fitTurn;
    }
    out.head = {};
    out.head.place = storeVec(place);
    out.head.turn = storeQuat(turn);
    out.head.eyeFromJoint = {eyes[0] * size, eyes[1] * size, eyes[2] * size};
    // The floor the scene stands on; walking along, the ground under this walker.
    out.head.hasFloor = true;
    out.head.floor = p.walk ? p.walkY : s.anchor[1];
    out.actor = p.cast.actor;
    out.drawn = drawn;
    out.cuts = p.viewCuts;
    // Whether this head is of the clock as the last cut left it: the scene's own pose once it has been made since,
    // and the drawn head once it was recorded in that frame or a later one.
    out.settled = p.viewPosed == p.viewCuts && (!drawn || static_cast<int>(frame - p.viewPosedFrame) >= 0);
    return true;
}

std::vector<RoleInfo> roles() {
    std::vector<RoleInfo> out;
    const auto player = playerActor();
    std::lock_guard guard(lock);
    if (!scene) return out;
    for (std::size_t i = 0; i < scene->people.size(); ++i) {
        const auto& p = scene->people[i];
        RoleInfo info;
        if (i < scene->pack->roles.size()) info.name = scene->pack->roles[i].name;
        info.cast = filled(p);
        info.player = p.cast.actor != 0 && p.cast.actor == player;
        out.push_back(std::move(info));
    }
    return out;
}

void note(std::uint32_t event, std::uint32_t detail) {
    std::lock_guard guard(lock);
    if (scene) scene->events.push_back({event, detail});
}

Status status() {
    Status result;
    std::lock_guard guard(lock);
    if (!scene) return result;
    const auto& t = scene->timeline;
    result.open = true;
    result.playing = t.playing();
    result.finished = t.finished();
    result.time = t.time();
    result.duration = t.duration();
    result.section = t.section();
    result.waiting = t.playing() && t.waiting();
    result.pending = t.pending();
    if (t.waitingFor() && t.section() >= 0) result.button = scene->pack->buttonFor(static_cast<std::size_t>(t.section()));
    result.packId = scene->pack->id;
    result.packName = scene->pack->name;
    if (result.section >= 0 && result.section < static_cast<int>(scene->pack->sections.size()))
        result.sectionName = scene->pack->sections[static_cast<std::size_t>(result.section)].name;
    if (result.section >= 0 && result.section + 1 < static_cast<int>(scene->pack->sections.size()))
        result.nextSectionName = scene->pack->sections[static_cast<std::size_t>(result.section + 1)].name;
    result.serial = scene->serial;
    result.lockGaps = scene->lockGaps;
    result.triggers = scene->triggers;
    result.message = scene->message;
    result.flags = scene->flags;
    for (const auto& p : scene->people) {
        result.shown.push_back(p.cast.actor && poseShown(p.cast.actor));
        if (!filled(p)) continue;
        ++result.cast;
        result.gearHidden += gearHiddenOf(*scene, p);
    }
    result.rate = t.outsideRate();
    return result;
}

SimSettings simulation() {
    std::lock_guard guard(lock);
    loadSimSettings();
    return simSettings();
}

void setSimulation(const SimSettings& settings, bool save) {
    std::lock_guard guard(lock);
    loadSimSettings();
    simSettings() = settings;
    if (save) saveSimSettings();
}

std::vector<SettingInfo> simulationSettings() {
    std::lock_guard guard(lock);
    loadSimSettings();
    SimSettings defaults;
    const auto now = simFields(simSettings());
    const auto made = simFields(defaults);
    std::vector<SettingInfo> out;
    for (std::size_t i = 0; i < now.size(); ++i) {
        SettingInfo info;
        info.key = now[i].key;
        info.label = now[i].label;
        info.group = now[i].group;
        info.flag = now[i].flag != nullptr;
        info.low = now[i].low;
        info.high = now[i].high;
        info.fallback = made[i].flag ? (*made[i].flag ? 1.f : 0.f) : *made[i].value;
        info.value = now[i].flag ? (*now[i].flag ? 1.f : 0.f) : *now[i].value;
        out.push_back(info);
    }
    return out;
}

bool setSimulationSetting(const std::string& key, float value, bool save) {
    if (!std::isfinite(value)) return false;
    std::lock_guard guard(lock);
    loadSimSettings();
    for (const auto& f : simFields(simSettings())) {
        if (_stricmp(f.key, key.c_str()) != 0) continue;
        if (f.flag) *f.flag = value >= .5f;
        else *f.value = std::clamp(value, f.low, f.high);
        if (save) saveSimSettings();
        return true;
    }
    return false;
}

void resetSimulation(const std::string& group, bool save) {
    std::lock_guard guard(lock);
    loadSimSettings();
    SimSettings defaults;
    auto now = simFields(simSettings());
    const auto made = simFields(defaults);
    for (std::size_t i = 0; i < now.size(); ++i) {
        if (!group.empty() && _stricmp(now[i].group, group.c_str()) != 0) continue;
        if (now[i].flag) *now[i].flag = *made[i].flag;
        else *now[i].value = *made[i].value;
    }
    if (save) saveSimSettings();
}

std::uint32_t addHold(int holderRole, const std::string& holderSpot, int heldRole, const std::string& heldSpot, float blendIn, float seconds,
                      float strength) {
    std::lock_guard guard(lock);
    if (!scene) return 0;
    const int count = static_cast<int>(scene->people.size());
    if (holderRole < 0 || heldRole < 0 || holderRole >= count || heldRole >= count || spotIndex(holderSpot) < 0 || spotIndex(heldSpot) < 0) return 0;
    if (holderRole == heldRole && holderSpot == heldSpot) return 0;
    Lock hold;
    hold.role = holderRole;
    hold.part = holderSpot;
    hold.other = heldRole;
    hold.otherPart = heldSpot;
    hold.mover = Lock::Mover::second;
    hold.start = static_cast<float>(scene->liveClock);
    hold.length = seconds > 0.f ? seconds : 1e6f;
    hold.blendIn = std::clamp(blendIn, 0.f, 10.f);
    hold.blendOut = .3f;
    hold.strength = std::clamp(strength, 0.f, 1.f);
    hold.label = "added";
    const auto id = 0x10000u + scene->nextLive++;
    scene->liveLocks.push_back(hold);
    scene->liveLockIds.push_back(id);
    LOG("[sim] hold %u added: role %d's %s holds role %d's %s", id, holderRole + 1, holderSpot.c_str(), heldRole + 1, heldSpot.c_str());
    return id;
}

bool releaseHold(std::uint32_t id, float blendOut) {
    std::lock_guard guard(lock);
    if (!scene) return false;
    const float now = static_cast<float>(scene->liveClock);
    for (auto& hold : scene->outside) {
        if (hold.id != id) continue;
        if (hold.start + hold.length <= now) return false;  // let go already
        hold.blendOut = (std::max)(0.f, blendOut);
        hold.length = static_cast<float>((std::max)(0., now - hold.start)) + hold.blendOut;
        return true;
    }
    for (std::size_t i = 0; i < scene->liveLockIds.size(); ++i) {
        if (scene->liveLockIds[i] != id) continue;
        auto& hold = scene->liveLocks[i];
        if (hold.start + hold.length <= now) return false;  // let go already
        hold.blendOut = (std::max)(0.f, blendOut);
        hold.length = (std::max)(0.f, now - hold.start) + hold.blendOut;
        return true;
    }
    return false;
}

std::uint32_t holdFromOutside(int heldRole, const std::string& heldSpot, std::uintptr_t actor, const std::string& actorSpot, float blendIn,
                              float seconds, float strength, bool reach) {
    // Never a child, either side: the holder is the player, or an adult F.A.P.S would cast.
    if (!actor || !actorAlive(actor)) return 0;
    if (std::string id; actor == playerActor() ? !playedGrown(actor) : castable(actor) != 1 || !characterId(actor, id) || !drawnGrown(actor, id)) return 0;
    std::lock_guard guard(lock);
    if (!scene) return 0;
    const int count = static_cast<int>(scene->people.size());
    const int spot = spotIndex(heldSpot), other = spotIndex(actorSpot);
    if (heldRole < 0 || heldRole >= count || spot < 0 || other < 0) return 0;
    const auto& p = scene->people[static_cast<std::size_t>(heldRole)];
    if (!p.cast.actor || p.child || p.cast.actor == actor) return 0;
    for (const auto& q : scene->people)
        if (q.cast.actor == actor) return 0;  // cast in the scene: add_hold is for that
    Scene::Outside h;
    h.id = 0x10000u + scene->nextLive++;
    h.role = heldRole;
    h.spot = spot;
    h.spotName = heldSpot;
    h.actor = actor;
    h.actorSpot = other;
    h.actorSpotName = actorSpot;
    h.start = scene->liveClock;
    h.length = seconds > 0.f ? seconds : 1e6f;
    h.blendIn = std::clamp(blendIn, 0.f, 10.f);
    h.strength = std::clamp(strength, 0.f, 1.f);
    h.reach = reach;
    if (!scene->outsideBodies.count(actor)) {
        watchActor(actor, true);
        wantOwnPose(actor, true);
        characterId(actor, scene->outsideBodies[actor].who);
    }
    scene->outside.push_back(h);
    LOG("[sim] hold %u added: a character outside the scene holds role %d's %s with their %s%s", h.id, heldRole + 1, heldSpot.c_str(),
        actorSpot.c_str(), reach ? ", their arm reaching too" : "");
    return h.id;
}

bool setRate(double rate) {
    if (!std::isfinite(rate)) return false;
    std::lock_guard guard(lock);
    if (!scene) return false;
    scene->timeline.setRate(std::clamp(rate, .1, 4.));
    return true;
}

int castable(std::uintptr_t actor) {
    if (!actor || actor == playerActor() || !actorAlive(actor)) return 0;
    std::string id;
    if (!characterId(actor, id) || !humanId(id) || childId(id)) return 0;
    std::lock_guard held(castLock);
    auto& c = castChecks[actor];
    if (c.id != id) c = {id};  // another character there now
    c.askedAt = ticks();
    if (c.answer > 0) return c.answer;
    // A no came from their body as it was drawn. For their height it is asked for again after a while, for somebody made taller
    // since; a child's body stays one.
    if (!c.answer && (c.childs || c.askedAt - c.answeredAt < 30000)) return 0;
    // One of the game's own grown people, by the lists or by its files as they are now: known by who they are, at once and
    // wherever they are. (A scene measures everyone before it poses them all the same, and leaves out whoever is drawn
    // with a child's body: ready.)
    if (*grownsBuild(id)) {
        c.answeredAt = c.askedAt;
        return c.answer = 1;
    }
    c.answer = -1;
    // Once they're drawn: no child's body, and for somebody nothing at all is known of grown legs (0.70 m or more).
    if (!c.watching) {
        watchActor(actor, true);
        c.watching = true;
        c.watchedAt = c.askedAt;
    }
    if (c.looks && c.askedAt - c.lookedAt < betweenLooks) return -1;
    std::shared_ptr<const Binding> binding;
    std::vector<Matrix> locals;
    if (!actorBuild(actor, binding, locals) || !binding) return -1;
    Fit fit(binding);
    if (!fit.measure(locals)) return -1;
    const bool childs = saysChild(id, fit);
    if (!childs && seenOftenFirst(id, fit.leg())) {
        // Out of view their build stays the last one drawn: looked at again, that is the same moment once more.
        if (actorBuiltAgo(actor) > 1000) return -1;
        // The same person each time: a measure that is not the last one's begins it anew.
        if (std::abs(fit.leg() - c.leg) > .1f * fit.leg()) c.looks = 0;
        c.leg = fit.leg();
        c.lookedAt = c.askedAt;
        if (++c.looks < looksNeeded) return -1;
    }
    c.answer = childs ? 0 : 1;
    c.measured = true;
    c.childs = childs && childsBody(id, fit);
    c.answeredAt = c.askedAt;
    if (!c.answer) LOG("A character asked about for a scene can't be told to be an adult (%s, legs %.2f m): never cast.", whyChild(id, fit), fit.leg());
    return c.answer;
}

void getToKnow(std::uintptr_t actor) {
    std::string id;
    if (!characterId(actor, id) || !humanId(id) || childId(id) || *grownsBuild(id)) return;
    {
        std::lock_guard held(castLock);
        const auto found = castChecks.find(actor);
        if (found != castChecks.end() && found->second.id == id && found->second.answer >= 0) return;
    }
    castable(actor);
}

namespace {
// [Debug] StepNpcs=0 refuses every step, for bisecting in game; read at most once a second.
bool stepsAllowed() {
    static std::atomic<std::uint64_t> readAt{0};
    static std::atomic<bool> allowed{true};
    const auto now = ticks();
    if (const auto at = readAt.load(); !at || now - at > 1000) {
        readAt.store(now);
        allowed.store(config::number(L"Debug", L"StepNpcs", 1) != 0);
    }
    return allowed.load();
}
// Only someone the game drew a moment ago is stepped, as only they are posed (game/pose.cpp, InjectDrawnMs).
constexpr std::uint64_t stepDrawnWithin = 150;  // ms
constexpr float longestStep = .6f;               // m
}

// Dev builds: once a second while someone is stepped, how the steps went (the first [move] lines alone stop at 40).
struct StepTally {
    unsigned taken = 0, refused = 0, drifts = 0;
    double length = 0., drift = 0., worstDrift = 0.;
    unsigned long long since = 0;
};
std::mutex stepTallyLock;
StepTally stepTally;
void tallyStep(bool taken, float length, float drift) {
#ifndef FAPS_RELEASE
    std::lock_guard held(stepTallyLock);
    auto& t = stepTally;
    const auto now = GetTickCount64();
    if (!t.since) t.since = now;
    if (taken) {
        ++t.taken;
        t.length += length;
    } else ++t.refused;
    if (drift >= 0.f) {
        ++t.drifts;
        t.drift += drift;
        t.worstDrift = (std::max)(t.worstDrift, static_cast<double>(drift));
    }
    if (now - t.since < 1000) return;
    DEV_LOG("[step] the last %.1f s: %u steps of %.1f cm on average, %u refused; read back, they stood %.1f cm on average (at most %.1f) "
            "from the step before.", (now - t.since) / 1000., t.taken, t.taken ? 100. * t.length / t.taken : 0., t.refused,
            t.drifts ? 100. * t.drift / t.drifts : 0., 100. * t.worstDrift);
    t = {};
    t.since = now;
#else
    (void)taken;
    (void)length;
    (void)drift;
#endif
}

bool stepCharacter(std::uintptr_t actor, const Vec3& place, float yaw) {
    static std::atomic<int> told{0};
    const auto refuse = [&](const char* why) {
        if (told.fetch_add(1) < 20) DEV_LOG("[step] actor %llx not stepped: %s.", static_cast<unsigned long long>(actor), why);
        tallyStep(false, 0.f, -1.f);
        return false;
    };
    if (GetCurrentThreadId() != gameThread.load()) return refuse("not on the game's thread");
    if (!std::isfinite(place[0]) || !std::isfinite(place[2]) || !std::isfinite(yaw)) return refuse("not a number");
    if (!actor || actor == playerActor() || !actorAlive(actor)) return refuse("the player, or gone");
    if (!stepsAllowed()) return refuse("[Debug] StepNpcs=0");
    const unsigned frame = listenFrame.load();
    {
        std::lock_guard guard(lock);
        if (!scene || !scene->flags.walkAlong) return refuse("no walk-along scene");
        const auto found = std::find_if(scene->people.begin(), scene->people.end(), [&](const Performer& p) { return p.cast.actor == actor; });
        if (found == scene->people.end() || found->grown != 1) return refuse("not cast in it, or not known to be grown yet");
        if (found->stepFrame == frame && found->stepped) return refuse("stepped already this frame");
    }
    if (actorSeenAgo(actor) > stepDrawnWithin) return refuse("not drawn a moment ago");
    Placement here;
    if (!readPlacement(actor, here)) return refuse("their place can't be read");
    const float dx = place[0] - here.position[0], dz = place[2] - here.position[2];
    if (!(dx * dx + dz * dz <= longestStep * longestStep)) return refuse("too long a step");
    // The height is the game's, and never written: its gravity keeps them on the ground, stairs and slopes. 0.6.93 wrote
    // back the height they were last drawn at, a frame behind the body: that undid the game's own settling every frame, and
    // in game (HH-01 B) the walker sank faster each frame until their records parted ("the transform sync is elsewhere").
    const Vec3 to{place[0], here.position[1], place[2]};
    if (!stepBody(actor, place[0], place[2], yaw)) return refuse("the move was refused");
    std::lock_guard guard(lock);
    if (!scene) return true;
    for (auto& p : scene->people) {
        if (p.cast.actor != actor) continue;
        // Where the game had them, against the last step (a frame's lag, or the game's own pull).
        const float drift = p.stepFrame && p.stepFrame + 1 == frame
            ? std::hypot(here.position[0] - p.stepPlace[0], here.position[2] - p.stepPlace[2]) : -1.f;
        tallyStep(true, std::hypot(dx, dz), drift);
        if (p.stepFrame) {
            p.stepBefore = p.stepPlace;
            p.stepFrameBefore = p.stepFrame;
        }
        p.stepped = true;
        p.stepPlace = to;
        p.stepYaw = yaw;
        p.stepFrame = frame;
    }
    return true;
}

bool characterPlace(std::uintptr_t actor, Vec3& place, float& yaw) {
    // A walker F.A.P.S stepped this frame or the last: the step, while the game takes them (stepsTaken).
    bool stepped = false;
    Vec3 step{}, before{};
    float stepYaw = 0.f;
    unsigned beforeFrame = 0;
    {
        std::lock_guard guard(lock);
        if (scene && scene->flags.walkAlong) {
            const unsigned frame = listenFrame.load();
            for (const auto& p : scene->people)
                if (p.cast.actor == actor && p.stepFrame && p.stepFrame + 1 >= frame) {
                    stepped = true;
                    step = p.stepPlace;
                    stepYaw = p.stepYaw;
                    before = p.stepBefore;
                    beforeFrame = p.stepFrameBefore;
                }
        }
    }
    Placement at;
    const bool read = readPlacement(actor, at);
    if (stepped && (!read || stepsTaken(before, beforeFrame, at))) {
        place = step;
        yaw = stepYaw;
        return true;
    }
    if (!read) return false;
    place = at.position;
    yaw = facingOf(at.rotation);
    return true;
}

bool addFrameListener(FrameListener callback, void* user) {
    if (!callback) return false;
    std::lock_guard held(listenLock);
    for (const auto& [c, u] : frameListeners)
        if (c == callback && u == user) return true;
    if (frameListeners.size() >= 16) return false;
    frameListeners.emplace_back(callback, user);
    return true;
}
bool removeFrameListener(FrameListener callback, void* user) {
    std::lock_guard held(listenLock);
    const auto before = frameListeners.size();
    frameListeners.erase(std::remove_if(frameListeners.begin(), frameListeners.end(),
                                        [&](const auto& l) { return l.first == callback && l.second == user; }),
                         frameListeners.end());
    return frameListeners.size() != before;
}

int releaseAddedHolds(float blendOut) {
    std::vector<std::uint32_t> ids;
    {
        std::lock_guard guard(lock);
        if (!scene) return 0;
        ids = scene->liveLockIds;
        for (const auto& hold : scene->outside) ids.push_back(hold.id);
    }
    int released = 0;
    for (const auto id : ids) released += releaseHold(id, blendOut);
    return released;
}

std::uint32_t addAttachment(int role, const std::string& object, int other, const std::string& to, const Vec3& move, const Vec3& turn,
                            float blendIn, float seconds) {
    std::lock_guard guard(lock);
    const int count = scene ? static_cast<int>(scene->people.size()) : 0;
    if (!scene || role < 0 || other < 0 || role >= count || other >= count || carryIndex(object) < 0 ||
        (carryIndex(to) < 0 && spotIndex(to) < 0))
        return 0;
    const auto finite = [](float v) { return std::isfinite(v) ? v : 0.f; };
    Attachment a;
    a.role = role;
    a.object = object;
    a.other = other;
    a.to = to;
    a.x = std::clamp(finite(move[0]), -5.f, 5.f);
    a.y = std::clamp(finite(move[1]), -5.f, 5.f);
    a.z = std::clamp(finite(move[2]), -5.f, 5.f);
    a.yaw = finite(turn[0]);
    a.pitch = finite(turn[1]);
    a.roll = finite(turn[2]);
    a.start = static_cast<float>(scene->timeline.time());
    a.length = seconds > 0.f ? seconds : 1e6f;
    a.blendIn = std::clamp(finite(blendIn), 0.f, 10.f);
    a.blendOut = .3f;
    a.label = "added";
    const auto id = 0x20000u + scene->nextLive++;
    scene->liveAttachments.push_back(a);
    scene->liveAttachmentIds.push_back(id);
    return id;
}

bool moveAttachment(std::uint32_t id, const Vec3& move, const Vec3& turn, float size) {
    std::lock_guard guard(lock);
    if (!scene) return false;
    const auto finite = [](float v) { return std::isfinite(v) ? v : 0.f; };
    for (std::size_t i = 0; i < scene->liveAttachmentIds.size(); ++i) {
        if (scene->liveAttachmentIds[i] != id) continue;
        auto& a = scene->liveAttachments[i];
        a.x = std::clamp(finite(move[0]), -5.f, 5.f);
        a.y = std::clamp(finite(move[1]), -5.f, 5.f);
        a.z = std::clamp(finite(move[2]), -5.f, 5.f);
        a.yaw = finite(turn[0]);
        a.pitch = finite(turn[1]);
        a.roll = finite(turn[2]);
        a.size = std::isfinite(size) && size > 0.f ? std::clamp(size, .1f, 5.f) : 1.f;
        return true;
    }
    return false;
}

bool attachmentPart(const Attachment& a, std::array<float, 3>& placeWorld, std::array<float, 4>& turnWorld) {
    std::lock_guard guard(lock);
    if (!scene || !scene->anchored || a.other < 0 || a.other >= static_cast<int>(scene->people.size())) return false;
    const auto& s = *scene;
    const auto& q = s.people[static_cast<std::size_t>(a.other)];
    if (!q.fit || !q.fit->measured() || !q.binding || !q.binding->rig) return false;
    XMVECTOR place, turn;
    if (!partFrame(q, a.to, place, turn)) return false;
    const auto up = XMVectorSet(0, 1, 0, 0);
    turn = XMQuaternionNormalize(XMQuaternionMultiply(XMQuaternionMultiply(turn, XMQuaternionRotationAxis(up, spotOf(q).yaw)),
                                                      XMQuaternionRotationAxis(up, s.anchorYaw)));
    place = sceneToWorld(s, modelToScene(q, place));
    if (XMVector4IsNaN(turn) || XMVector3IsNaN(place)) return false;
    placeWorld = storeVec(place);
    turnWorld = storeQuat(turn);
    return true;
}

ScreenLook screenLook() {
    std::lock_guard guard(lookLock);
    return shownLook;
}

std::uint32_t addScreenEffect(const Effect& effect, float seconds) {
    std::lock_guard guard(lock);
    if (!scene || effectIndex(effect.kind) < 0) return 0;
    Effect e = effect;
    const auto& info = effectInfo(effectIndex(e.kind));
    e.amount = std::isfinite(e.amount) ? std::clamp(e.amount, info.low, info.high) : info.fallback;
    for (auto& c : e.colour) c = std::isfinite(c) ? std::clamp(c, 0.f, 1.f) : 0.f;
    e.role = std::clamp(e.role, 0, (std::max)(0, static_cast<int>(scene->people.size()) - 1));
    if (spotIndex(e.spot) < 0) e.spot = "head";
    e.radius = std::isfinite(e.radius) && e.radius > 0.f ? std::clamp(e.radius, .02f, 5.f) : .3f;
    e.fadeIn = std::isfinite(e.fadeIn) ? std::clamp(e.fadeIn, 0.f, 60.f) : 0.f;
    e.fadeOut = std::isfinite(e.fadeOut) ? std::clamp(e.fadeOut, 0.f, 60.f) : 0.f;
    e.start = static_cast<float>(scene->timeline.time());
    e.length = std::isfinite(seconds) && seconds > 0.f ? seconds : 1e6f;
    if (e.label.empty()) e.label = "added";
    const auto id = 0x30000u + scene->nextLive++;
    scene->liveEffects.push_back(e);
    scene->liveEffectIds.push_back(id);
    return id;
}

bool removeScreenEffect(std::uint32_t id, float fadeOut) {
    std::lock_guard guard(lock);
    if (!scene) return false;
    const float now = static_cast<float>(scene->timeline.time());
    for (std::size_t i = 0; i < scene->liveEffectIds.size(); ++i) {
        if (scene->liveEffectIds[i] != id) continue;
        auto& e = scene->liveEffects[i];
        if (e.start + e.length <= now) return false;
        e.fadeOut = std::isfinite(fadeOut) ? std::clamp(fadeOut, 0.f, 60.f) : 0.f;
        e.length = (std::max)(0.f, now - e.start) + e.fadeOut;
        return true;
    }
    return false;
}

int clearScreenEffects(float fadeOut) {
    std::vector<std::uint32_t> ids;
    {
        std::lock_guard guard(lock);
        if (!scene) return 0;
        ids = scene->liveEffectIds;
    }
    int removed = 0;
    for (const auto id : ids) removed += removeScreenEffect(id, fadeOut);
    return removed;
}

bool releaseAttachment(std::uint32_t id, float blendOut) {
    std::lock_guard guard(lock);
    if (!scene) return false;
    const float now = static_cast<float>(scene->timeline.time());
    for (std::size_t i = 0; i < scene->liveAttachmentIds.size(); ++i) {
        if (scene->liveAttachmentIds[i] != id) continue;
        auto& a = scene->liveAttachments[i];
        if (a.start + a.length <= now) return false;
        a.blendOut = (std::max)(0.f, std::isfinite(blendOut) ? blendOut : 0.f);
        a.length = (std::max)(0.f, now - a.start) + a.blendOut;
        return true;
    }
    return false;
}

int releaseAttachments(float blendOut) {
    std::vector<std::uint32_t> ids;
    {
        std::lock_guard guard(lock);
        if (!scene) return 0;
        ids = scene->liveAttachmentIds;
    }
    int released = 0;
    for (const auto id : ids) released += releaseAttachment(id, blendOut);
    return released;
}

std::uint32_t addExpression(int role, const std::string& face, float strength, float fadeIn, float seconds, float fadeOut, bool play) {
    std::lock_guard guard(lock);
    if (!scene || role < 0 || role >= static_cast<int>(scene->people.size())) return 0;
    const auto& names = faceNames();
    if (std::find(names.begin(), names.end(), face) == names.end()) return 0;
    Expression e;
    e.role = role;
    e.face = face;
    e.start = static_cast<float>(scene->liveClock);
    e.length = seconds > 0.f ? seconds : 1e6f;
    e.strength = std::clamp(strength, 0.f, 1.f);
    e.fadeIn = (std::max)(0.f, fadeIn);
    e.fadeOut = (std::max)(0.f, fadeOut);
    e.play = play;
    e.label = "added";
    const auto id = 0x20000u + scene->nextLive++;
    scene->liveFaces.push_back(e);
    scene->liveFaceIds.push_back(id);
    return id;
}

bool removeExpression(std::uint32_t id, float fadeOut) {
    std::lock_guard guard(lock);
    if (!scene) return false;
    const float now = static_cast<float>(scene->liveClock);
    for (std::size_t i = 0; i < scene->liveFaceIds.size(); ++i) {
        if (scene->liveFaceIds[i] != id) continue;
        auto& e = scene->liveFaces[i];
        if (e.start + e.length <= now) return false;
        e.fadeOut = (std::max)(0.f, fadeOut);
        e.length = (std::max)(0.f, now - e.start) + e.fadeOut;
        return true;
    }
    return false;
}

int clearExpressions(int role, float fadeOut) {
    std::vector<std::uint32_t> ids;
    {
        std::lock_guard guard(lock);
        if (!scene) return 0;
        for (std::size_t i = 0; i < scene->liveFaces.size(); ++i)
            if (role < 0 || scene->liveFaces[i].role == role) ids.push_back(scene->liveFaceIds[i]);
    }
    int removed = 0;
    for (const auto id : ids) removed += removeExpression(id, fadeOut);
    return removed;
}

std::vector<HoldInfo> holds() {
    std::lock_guard guard(lock);
    std::vector<HoldInfo> out;
    if (!scene) return out;
    const auto all = allLocks(*scene);
    const double now = scene->timeline.time();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const auto& l = all[i];
        HoldInfo info;
        info.id = holdNumber(*scene, i);
        info.live = i >= scene->pack->locks.size();
        info.holderRole = l.role;
        info.heldRole = l.other;
        info.holderSpot = l.part;
        info.heldSpot = l.otherPart;
        info.label = l.label;
        info.share = letGoForExact(*scene, i) ? 0.f : lockWeight(l, now);
        info.gap = i < scene->lockGaps.size() ? scene->lockGaps[i] : std::numeric_limits<float>::quiet_NaN();
        out.push_back(info);
    }
    for (const auto& h : scene->outside) {
        HoldInfo info;
        info.id = h.id;
        info.live = true;
        info.holderRole = -1;  // outside the scene
        info.heldRole = h.role;
        info.holderSpot = h.actorSpotName;
        info.heldSpot = h.spotName;
        info.label = "outside";
        info.share = h.share;
        info.gap = h.gap;
        out.push_back(info);
    }
    return out;
}

std::vector<std::string> sections() {
    std::lock_guard guard(lock);
    std::vector<std::string> out;
    if (scene)
        for (const auto& section : scene->pack->sections) out.push_back(section.name);
    return out;
}

bool goToSection(const std::string& name) {
    float start = -1.f;
    {
        std::lock_guard guard(lock);
        if (!scene || name.empty()) return false;
        for (std::size_t i = 0; i < scene->pack->sections.size(); ++i) {
            const auto& section = scene->pack->sections[i];
            if (_stricmp(section.name.c_str(), name.c_str()) == 0 || _stricmp(scene->pack->buttonFor(i).c_str(), name.c_str()) == 0) {
                start = section.start;
                break;
            }
        }
    }
    if (start < 0.f) return false;
    seek(start);
    return true;
}

bool body(int role, BodyInfo& out) {
    std::lock_guard guard(lock);
    if (!scene || role < 0 || role >= static_cast<int>(scene->people.size())) return false;
    const auto& p = scene->people[static_cast<std::size_t>(role)];
    out = {};
    out.simulated = p.simulated;
    out.leads = p.sim.leads;
    out.held = p.lockShare > 0.f && !p.sim.leads;
    out.support = p.sim.support;
    out.drift = p.simDrift;
    if (p.sim.started()) out.hipsOff = XMVectorGetX(XMVector3Length(load(p.sim.place(sPelvis)) - load(p.sim.animPlace(sPelvis))));
    return true;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> takeEvents() {
    std::lock_guard guard(lock);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    if (scene) out.swap(scene->events);
    return out;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> takeEndedEvents() {
    std::lock_guard guard(lock);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    out.swap(endedEvents);
    return out;
}

void setPartnerContacts(bool on) { partnerContacts.store(on); }
void setLooping(bool on) { loopOn.store(on); }
void setPace(float pace) { paceOn.store(std::isfinite(pace) ? std::clamp(pace, .1f, 4.f) : 1.f); }
void setMovesOn(int laps, float seconds) {
    movesOnLaps.store((std::max)(0, laps));
    movesOnSeconds.store(std::isfinite(seconds) ? (std::max)(0.f, seconds) : 0.f);
}
void setExactAlignment(bool on) { exactOn.store(on); }
bool exactAlignment() { return exactOn.load(); }

namespace {
// Whether turning the player's own Loop on or off now changes nothing at this moment (Timeline::setLooping): everyone's
// clips, holds, faces and what they carry weigh the same with it and without. A difference is somebody letting go for
// the end of the lap, or not, and taken at once they would drop out of the scene, or be back in it, in one frame.
bool loopSettled(Scene& s) {
    if (std::none_of(s.people.begin(), s.people.end(), [](const Performer& p) { return p.everShown; })) return true;
    const auto was = s.timeline.lap();
    auto then = was;
    then.loops = !was.loops;
    then.finish = static_cast<float>(s.timeline.duration());
    const float now = static_cast<float>(s.timeline.time());
    const auto same = [](float a, float b) { return std::abs(a - b) < 2e-3f; };
    const auto motion = [&](const std::string& name) { return motionOf(s, name); };
    for (std::size_t i = 0; i < s.people.size(); ++i) {
        const auto a = roleAt(*s.pack, static_cast<int>(i), now, motion, &was), b = roleAt(*s.pack, static_cast<int>(i), now, motion, &then);
        // (One of no weight counts as not there.)
        const auto weighs = [](const std::vector<RoleLayer>& layers, const Clip* clip) {
            float all = 0.f;
            for (const auto& layer : layers) if (layer.clip == clip) all += layer.weight;
            return all;
        };
        for (const auto* layers : {&a, &b})
            for (const auto& layer : *layers)
                if (!same(weighs(a, layer.clip), weighs(b, layer.clip))) return false;
    }
    const auto& pack = *s.pack;
    return std::all_of(pack.locks.begin(), pack.locks.end(), [&](const Lock& x) {
               return same(lockWeight(carriedLock(s, x, was), now), lockWeight(carriedLock(s, x, then), now));
           }) &&
           std::all_of(pack.expressions.begin(), pack.expressions.end(), [&](const Expression& x) {
               return same(carriedFace(s, x, was).weightAt(now), carriedFace(s, x, then).weightAt(now));
           }) &&
           std::all_of(pack.attachments.begin(), pack.attachments.end(), [&](const Attachment& x) {
               return same(carriedAttachment(s, x, was).weightAt(now), carriedAttachment(s, x, then).weightAt(now));
           });
}

// A scene playing takes its kind's settings on, as if its pack were edited.
void retune() {
    std::shared_ptr<const Pack> original;
    {
        std::lock_guard guard(lock);
        if (!scene || !scene->original) return;
        if (!scene->flags.walkAlong && tuning::tuned(scene->original) == scene->pack) return;  // as made then and now: the same pack
        original = scene->original;
    }
    edit(original);
}
void readTuning(tuning::Group group) {
    tuning::Values values;
    const auto section = wide(tuning::section(group));
    for (const auto& f : tuning::fields()) {
        if (!tuning::inGroup(f, group)) continue;
        const auto text = config::text(section.c_str(), wide(f.name).c_str());
        if (!text.empty()) values[f.key] = static_cast<float>(_wtof(text.c_str()));
    }
    tuning::set(group, values);
    if (group == tuning::Group::mmd) setMmdImportOptions(tuning::mmdOptions());
}
}

void loadTuning() {
    for (std::size_t g = 0; g < tuning::groupCount; ++g) readTuning(static_cast<tuning::Group>(g));
    for (std::size_t g = 0; g < tuning::groupCount; ++g) {
        const auto group = static_cast<tuning::Group>(g);
        if (!tuning::current(group).asMade(group)) LOG("Animation settings for %s differ from as made.", tuning::title(group));
    }
}

void setTuning(tuning::Group group, tuning::Key key, float value, bool save) {
    auto values = tuning::current(group);
    values[key] = value;
    tuning::set(group, values);
    if (group == tuning::Group::mmd) setMmdImportOptions(tuning::mmdOptions());
    if (!save) return;
    const auto& f = tuning::field(key);
    config::save(wide(tuning::section(group)).c_str(), wide(f.name).c_str(), tuning::current(group)[key], f.fallback);
    if (f.takes == tuning::Takes::live) retune();
}

void resetTuning(tuning::Group group) {
    const auto section = wide(tuning::section(group));
    for (const auto& f : tuning::fields())
        if (tuning::inGroup(f, group)) config::remove(section.c_str(), wide(f.name).c_str());
    readTuning(group);
    retune();
}
void setScreenEffects(bool on) { screenEffectsOn.store(on); }

void setClockForTests(double (*clock)()) { testClock = clock; }

std::size_t readFacesForTests(const std::filesystem::path& gameFolder) {
    auto index = archive::scan(gameFolder, {".paa"}, faceClipFile);
    auto faces = takeFaceClips(index);
    const auto count = faces.size();
    {
        std::lock_guard guard(rigLock);
        faceClips = std::move(faces);
    }
    std::lock_guard guard(faceLock);
    faceCache.clear();
    return count;
}
void setAudioOffset(float milliseconds) { audioOffset.store(std::clamp(milliseconds, -500.f, 500.f)); }

void tick() {
    listenFrames();
    forgetCastChecks();
    tickHolds();
    actions::tick();
    std::vector<Due> run, immediate;
    std::vector<std::uintptr_t> bare;  // whose gear the scene has hidden (hideGear)
    bool undo = false, cameToEnd = false;
    {
        std::lock_guard guard(lock);
        if (!leaving.empty()) {
            sound::stopAll();
            // Decoded sounds are let go with the scenes, but for the next scene's and any still in use.
            sound::forget(scene ? soundFiles(*scene) : std::vector<std::filesystem::path>{}, askedLately);
            for (auto& old : leaving) leave(*old);
            leaving.clear();
            due.clear();
            undo = true;
            // Whoever is in the next scene too is followed again.
            if (scene) {
                scene->sounding.clear();
                scene->resumeAt.clear();
                scene->playedOut.clear();
                for (auto& p : scene->people) {
                    watchActor(p.cast.actor, true);
                    p.measureIn = 0;
                }
            }
        }
        // A world that went away takes the scene with it.
        if (scene && !playerActor()) {
            sound::stopAll();
            releaseHolds();
            forgetActors();
            scene.reset();
            due.clear();
            undo = true;
        }
        if (scene) {
            auto& s = *scene;
            knowCast(s);
            const double now = clockSeconds();
            const double passed = (std::min)(now - s.last, .25);
            // Both of the game's frame calls can come in one frame: everyone must read the same moment in it.
            if (passed >= .0005) {
                s.last = now;
                const bool was = s.timeline.playing();
                // Everyone starts together: the clock and the sounds hold the first moment until the scene is laid out and
                // everyone moved to a mark is drawn on it. Only at the start: once running, the scene never stops for it.
                const bool waiting = !s.begun && (!s.anchored || awaitingMarks(s));
                if (!waiting) s.begun = true;
                if (!waiting && s.timeline.playing()) s.liveClock += passed;
                // What the player chose for scenes they play themselves; another mod's plays as it asked.
                const bool players = s.flags.byPlayer && !s.flags.walkAlong;
                const bool loops = loopOn.load() && players;
                s.timeline.setLooping(loops, loops == s.timeline.carrying() || loopSettled(s));
                s.timeline.setPace(players ? paceOn.load() : 1.);
                s.timeline.setMovesOn(players ? movesOnLaps.load() : 0, players ? movesOnSeconds.load() : 0.f);
                const auto step = s.timeline.advance(waiting ? 0. : passed);
                // The clock went elsewhere at once: a stage gone round, moved on from, or the pack starting again.
                if (step.jumped || (step.wrapped && !step.carried)) clockPut(s);
                else if (step.wrapped) ++s.cuts;
                if (!waiting) followSound(s);
                if (step.jumped)
                    for (auto& p : s.people) {
                        blendFromShown(p, now, simSettings().jumpBlend, simSettings().jumpEase);
                        p.carry.clear();
                    }
                s.seam = step.carried && !step.jumped;
                s.played = was && !waiting ? static_cast<float>(passed) : 0.f;
                // Exact alignment turned on or off: holds, reaches and the rest come or go in one frame, so everyone goes
                // over from what they did to them. Moved on in that same frame, from the pose they were last seen in.
                s.exactTurned = exactOn.load() != s.exact;
                if (s.exactTurned) {
                    s.exact = !s.exact;
                    for (auto& p : s.people) {
                        if (step.jumped) blendFromShown(p, now, exactBlend, 1.f);
                        else noteTurned(p, now);
                    }
                }
                fire(s, step.fired);
                if (!waiting) {
                    updateSounds(s, step);
                    updateGrains(s, now);
                }
                pose(s, static_cast<float>(passed));
                // These poses are of the clock as every cut so far left it; what is drawn from this frame on is too.
                for (auto& p : s.people)
                    if (p.viewPosed != p.viewCuts) {
                        p.viewPosed = p.viewCuts;
                        p.viewPosedFrame = drawnFrame();
                    }
                takeMarks(s);
                keepMarks(s);
                keepHeld(s);
                logDrift(s);
                if (was && s.timeline.finished()) {
                    LOG("The scene \"%s\" finished.", s.pack->name.c_str());
                    if (s.pack->ending == Pack::Ending::stay && !s.flags.walkAlong) stayWhereEnded(s);
                    // What it changed is put back as it ends (the outfit back on, weapons back in place), not only once
                    // it is stopped: going back to its start or staying where it ended, the scene is over. Played again,
                    // its actions run again from the start.
                    undo = cameToEnd = true;
                    s.gearHidden = false;
                    s.gearOf.clear();
                    for (auto& p : s.people) p.owed.clear();
                }
            }
        }
        if (scene)
            for (const auto& p : scene->people)
                if (gearHiddenOf(*scene, p) && seenGrown(p)) bare.push_back(p.cast.actor);
        run.swap(due);
        // Someone not known to be grown yet is undressed once they are, within ten seconds, and what is asked for them
        // after that comes after it.
        std::vector<Due> later;
        for (auto& one : soon) {
            const bool behind = std::any_of(later.begin(), later.end(), [&](const Due& o) { return o.actor == one.actor; });
            const int may = undresses(one.action, one.value) ? mayUndress(one.actor) : 1;
            if (may && (behind || may < 0) && ticks() - one.since < 10000) later.push_back(std::move(one));
            else if (may > 0) immediate.push_back(std::move(one));
        }
        soon.swap(later);
        if (screenEffectsOn.load() || shownLookUsed) {
            auto look = scene && screenEffectsOn.load() ? lookOf(*scene) : ScreenLook{};
            shownLookUsed = look.any();
            std::lock_guard shown(lookLock);
            shownLook = std::move(look);
        }
    }
    // What the scene does in its very last moment goes back with the rest of it: done after that, it left someone undressed
    // until the scene was stopped. What it is to leave as it is comes after.
    if (cameToEnd) {
        for (const auto& action : run)
            if (action.restore) actions::run(action.action, action.actor, action.value, action.extra, true);
        run.erase(std::remove_if(run.begin(), run.end(), [](const Due& one) { return one.restore; }), run.end());
    }
    if (undo) actions::undoAll();
    for (const auto& action : run) actions::run(action.action, action.actor, action.value, action.extra, action.restore);
    // Whoever is no longer in the scene has theirs back here too, whichever way they left it.
    actions::hideGear(bare);
    for (const auto& action : immediate) actions::runNow(action.action, action.actor, action.value, action.extra);
    const auto ended = takeEndedEvents();
    const auto happened = takeEvents();
    triggers::update(status(), happened, ended);
}

void prepareRigs(const std::filesystem::path& gameFolder) {
    static std::once_flag once;
    std::call_once(once, [&] {
        try { std::thread(readRigs, gameFolder).detach(); } catch (...) { }
    });
}

bool rigsReady(std::string& text) {
    std::lock_guard guard(rigLock);
    text = rigStatus;
    return rigsDone;
}

std::vector<std::string> findGameClips(const std::string& text, std::size_t limit) {
    std::vector<std::string> words;
    for (std::size_t at = 0; at < text.size();) {
        const auto end = (std::min)(text.find(' ', at), text.size());
        if (end > at) words.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    for (auto& word : words) for (auto& c : word) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    std::vector<std::string> result;
    std::lock_guard guard(rigLock);
    for (const auto& [path, entry] : gameClips) {
        const auto name = path.substr(path.rfind('/') + 1);
        if (std::all_of(words.begin(), words.end(), [&](const std::string& word) { return name.find(word) != name.npos || path.find(word) != path.npos; })) {
            result.push_back(path);
            if (result.size() >= limit) break;
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::shared_ptr<const Motion> loadGameClip(const std::string& path, std::string& error) {
    archive::Entry entry;
    std::vector<std::shared_ptr<const Rig>> known;
    {
        std::lock_guard guard(rigLock);
        const auto found = gameClips.find(path);
        if (found == gameClips.end()) {
            error = TR_MARK("The clip is no longer in the game.");
            return {};
        }
        entry = found->second;
        known = rigs;
    }
    try {
        const auto bytes = archive::read(entry);
        auto rigPath = gameClipRig(bytes);
        // Most of Kliff's clips name no skeleton: their folder says whose they are (character/motion/1_pc/1_phm/...
        // is for character/model/1_pc/1_phm/...).
        std::string folder;
        if (rigPath.empty()) {
            const auto at = path.find("1_pc/");
            const auto end = at == path.npos ? path.npos : path.find('/', at + 5);
            if (end != path.npos) folder = "character/model/" + path.substr(at, end + 1 - at);
        }
        for (const auto& rig : known)
            if (rigPath.empty() ? !folder.empty() && rig->path.compare(0, folder.size(), folder) == 0 : rig->path == rigPath) {
                auto name = path.substr(path.rfind('/') + 1);
                return importGameClip(name.substr(0, name.size() - 4), bytes, *rig, error);
            }
        // Translators: {skeleton} is the skeleton's file in the game.
        error = rigPath.empty() ? std::string(TR_MARK("The clip says no skeleton, and its folder is not a character's."))
                                : TR_SAY("The clip is for {skeleton}, a skeleton that is not a character's.", {"skeleton", rigPath});
    } catch (const std::exception& problem) {
        error = problem.what();
    }
    return {};
}

}
