#include "tuning.h"

#include "lang.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <mutex>

namespace faps::tuning {
namespace {

constexpr unsigned all = 7, skyrimOnly = 1u << 1, mmdOnly = 1u << 2;
constexpr float madeBlend = .25f;  // a clip's blend in and out as made (core/pack.h)

const std::array<Field, keyCount> table{{
    {Key::speed, "Speed", TR_MARK("Speed"),
     TR_MARK("How fast these scenes play, sounds and all, on top of each stage's own speed: 1 as made, 0.5 half as fast. Sounds keep "
             "their pitch."),
     "%.2fx", .25f, 3.f, 1.f, all, Takes::live},
    {Key::blendIn, "BlendIn", TR_MARK("Blend in"),
     TR_MARK("How long a clip takes to come in, for clips left at the usual 0.25 s: the scene's first, from what the character was "
             "doing, and each one after. Clips an animator timed themselves keep their time."),
     "%.2f s", 0.f, 3.f, madeBlend, all, Takes::live},
    {Key::blendOut, "BlendOut", TR_MARK("Blend out"),
     TR_MARK("How long a clip takes to let go, for clips left at the usual 0.25 s: into the next one, or back to the game at the "
             "end. Clips an animator timed themselves keep their time."),
     "%.2f s", 0.f, 3.f, madeBlend, all, Takes::live},
    {Key::travel, "Travel", TR_MARK("Travel"),
     TR_MARK("How far the hips carry the body across the floor: 1 as animated, 0.5 half as far, 0 keeps them over the spot they "
             "start on (a walk walks on the spot). Height is the animation's either way."),
     "%.2fx", 0.f, 2.f, 1.f, all, Takes::live},
    {Key::floor, "Floor", TR_MARK("Floor fit"),
     TR_MARK("Feet, knees and seats meet the floor where a clip asks for it. Off, these scenes keep the heights they were animated "
             "at, whatever their clips ask."),
     "", 0.f, 1.f, 1.f, all, Takes::live},
    {Key::contacts, "Contacts", TR_MARK("Contacts"),
     TR_MARK("Hands and feet that touch something in the animation keep touching it on bodies of any size, where a clip asks for "
             "it. Off, limbs go where the animation puts them."),
     "", 0.f, 1.f, 1.f, all, Takes::live},
    {Key::clearance, "Clearance", TR_MARK("Clearance"),
     TR_MARK("Limbs keep out of the bodies they'd pass into, where a clip asks for it. Off, they pass where the animation takes them."),
     "", 0.f, 1.f, 1.f, all, Takes::live},
    {Key::reachStrength, "ReachStrength", TR_MARK("Reach strength"),
     TR_MARK("Hands reach partners: how firmly a hand that touches a partner in the animation is taken to them here. 1 as made, 0 "
             "leaves hands where the animation puts them. Needs Hands reach partners on."),
     "%.2fx", 0.f, 2.f, 1.f, all, Takes::live},
    {Key::reachDistance, "ReachDistance", TR_MARK("Reach distance"),
     TR_MARK("Hands reach partners: how near a hand has to come to a partner in the animation to count as touching them. 2 takes "
             "hands from twice as far, 0.5 only the closest. Needs Hands reach partners on."),
     "%.2fx", .25f, 3.f, 1.f, all, Takes::live},
    {Key::face, "Face", TR_MARK("Face strength"),
     TR_MARK("How strongly these scenes' faces show: expressions, open mouths, MMD's morphs. 1 as made, 0 leaves faces to the game."),
     "%.2fx", 0.f, 2.f, 1.f, all, Takes::live},

    {Key::advanceLaps, "NextAfterLaps", TR_MARK("Next stage after laps"),
     TR_MARK("A stage that loops until Next stage moves on by itself after going round this many times. 0 waits for Next stage, as "
             "SexLab's own stages do. With seconds set too, whichever comes first."),
     "%.0f", 0.f, 20.f, 0.f, skyrimOnly, Takes::live},
    {Key::advanceSeconds, "NextAfterSeconds", TR_MARK("Next stage after seconds"),
     TR_MARK("A stage that loops until Next stage moves on by itself after this long, once the time round it's in has played out "
             "(as Next stage does on SexLab's stages). 0 waits for Next stage. With laps set too, whichever comes first."),
     "%.0f s", 0.f, 300.f, 0.f, skyrimOnly, Takes::live},
    {Key::offsets, "Offsets", TR_MARK("SexLab offsets"),
     TR_MARK("Each actor's stage offsets from the scene list (forward, to the side, up and turned) move them, as in SexLab. Off, "
             "everyone stands where their animation alone puts them."),
     "", 0.f, 1.f, 1.f, skyrimOnly, Takes::live},
    {Key::offsetScale, "OffsetScale", TR_MARK("Offset scale"),
     TR_MARK("How far those offsets move each actor: 1 as the scene list has them. Turns stay as they are."),
     "%.2fx", 0.f, 2.f, 1.f, skyrimOnly, Takes::live},
    {Key::spacing, "Spacing", TR_MARK("Actor spacing"),
     TR_MARK("How far apart actors animated together stand, as a multiple of their animation's own spacing: below 1 closer, above 1 "
             "further apart."),
     "%.2fx", .5f, 1.5f, 1.f, skyrimOnly, Takes::live},
    {Key::height, "Height", TR_MARK("Height"),
     TR_MARK("Raises or lowers Skyrim scenes as a whole, for animations that sit a little high or low on these bodies."),
     "%.0f cm", -30.f, 30.f, 0.f, skyrimOnly, Takes::live},

    {Key::legIk, "LegIk", TR_MARK("Leg IK"),
     TR_MARK("Legs follow MMD's foot IK where the motion uses it, so feet stay planted. Off, legs take their own keys alone. For VMDs "
             "imported from now on: import a dance again to change one you have."),
     "", 0.f, 1.f, 1.f, mmdOnly, Takes::import},
    {Key::armTwist, "ArmTwist", TR_MARK("Arm twist correction"),
     TR_MARK("Arm and wrist twist bones turn only about their limb, as MMD models lock them. Off, their keys turn as written. For "
             "VMDs imported from now on."),
     "", 0.f, 1.f, 1.f, mmdOnly, Takes::import},
    {Key::centre, "Centre", TR_MARK("Centre and groove"),
     TR_MARK("How far MMD's centre and groove bones move the body - its travel and its bounce: 1 as keyed, 0 dances on the spot at "
             "the model's own height. For VMDs imported from now on."),
     "%.2fx", 0.f, 2.f, 1.f, mmdOnly, Takes::import},
    {Key::lipSync, "LipSync", TR_MARK("Lip sync"),
     TR_MARK("How wide the mouth opens with MMD's vowel morphs, on top of the face strength: 1 as made, 0 keeps it shut."),
     "%.2fx", 0.f, 2.f, 1.f, mmdOnly, Takes::live},
    {Key::blinks, "Blinks", TR_MARK("Blinks"),
     TR_MARK("MMD's blink morphs close the eyes. Off, eyes stay open through the dance."),
     "", 0.f, 1.f, 1.f, mmdOnly, Takes::live},
    {Key::cameraFov, "CameraFov", TR_MARK("Camera field of view"),
     TR_MARK("MMD cameras' field of view, as a multiple of the VMD's own: above 1 wider, below 1 closer in."),
     "%.2fx", .5f, 2.f, 1.f, mmdOnly, Takes::live},
    {Key::cameraDistance, "CameraDistance", TR_MARK("Camera distance"),
     TR_MARK("How far MMD cameras stand from what they look at, as a multiple of each pack's own distance."),
     "%.2fx", .25f, 4.f, 1.f, mmdOnly, Takes::live},
    {Key::cameraKeepAway, "CameraKeepAway", TR_MARK("Camera keep-away"),
     TR_MARK("An MMD camera never comes nearer anyone's head than this; it backs out along its view instead. 0 as the VMD has it."),
     "%.0f cm", 0.f, 300.f, 0.f, mmdOnly, Takes::live},
}};

std::mutex lock;
std::array<Values, groupCount> now;

bool near(float a, float b) { return std::fabs(a - b) <= 1e-4f; }

}  // namespace

Group groupOf(const std::string& source) {
    std::string s = source;
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (s == "mmd") return Group::mmd;
    if (s == "skyrim hkx" || s == "sexlab" || s == "sexlab p+" || s == "ostim") return Group::skyrim;
    return Group::anim;
}
const char* section(Group group) { return group == Group::skyrim ? "Skyrim" : group == Group::mmd ? "Mmd" : "Anim"; }
const char* title(Group group) {
    return group == Group::skyrim ? TR_MARK("Skyrim (HKX, SexLab, OStim)") : group == Group::mmd ? TR_MARK("MMD (VMD, VPD)") : TR_MARK("Game and imported clips (FBX, GLB, glTF)");
}

const std::array<Field, keyCount>& fields() { return table; }
const Field& field(Key key) { return table[static_cast<std::size_t>(key)]; }
bool inGroup(const Field& f, Group group) { return (f.groups & (1u << static_cast<unsigned>(group))) != 0; }

Values::Values() {
    for (const auto& f : table) v[static_cast<std::size_t>(f.key)] = f.fallback;
}
bool Values::asMade(Group group) const {
    for (const auto& f : table)
        if (inGroup(f, group) && !near((*this)[f.key], f.fallback)) return false;
    return true;
}

Values current(Group group) {
    std::lock_guard held(lock);
    return now[static_cast<std::size_t>(group)];
}
void set(Group group, const Values& values) {
    Values clamped = values;
    for (const auto& f : table) {
        auto& value = clamped[f.key];
        if (!std::isfinite(value)) value = f.fallback;
        value = std::clamp(value, f.low, f.high);
        if (!*f.format) value = value >= .5f ? 1.f : 0.f;
    }
    std::lock_guard held(lock);
    now[static_cast<std::size_t>(group)] = clamped;
}

void tune(Pack& pack, Group group, const Values& t) {
    // The pack's clock.
    pack.tempo = t[Key::speed];
    pack.reachStrength = t[Key::reachStrength];
    pack.reachDistance = t[Key::reachDistance];
    if (group == Group::skyrim) {
        pack.advanceLaps = static_cast<int>(std::lround(t[Key::advanceLaps]));
        pack.advanceSeconds = t[Key::advanceSeconds];
    }
    const bool offsets = group == Group::skyrim && (!t.on(Key::offsets) || !near(t[Key::offsetScale], 1.f));
    const float offsetScale = group != Group::skyrim ? 1.f : t.on(Key::offsets) ? t[Key::offsetScale] : 0.f;
    for (auto& clip : pack.clips) {
        if (near(clip.blendIn, madeBlend)) clip.blendIn = t[Key::blendIn];
        if (near(clip.blendOut, madeBlend)) clip.blendOut = t[Key::blendOut];
        clip.travel = t[Key::travel];
        clip.floor = clip.floor && t.on(Key::floor);
        clip.contacts = clip.contacts && t.on(Key::contacts);
        clip.clearance = clip.clearance && t.on(Key::clearance);
        if (group != Group::skyrim) continue;
        if (offsets) {
            clip.x *= offsetScale;
            clip.z *= offsetScale;
            clip.lift *= offsetScale;
            if (!t.on(Key::offsets)) clip.yaw = 0.f;
        }
        clip.lift += t[Key::height] / 100.f;
        clip.spacing = t[Key::spacing];
    }
    for (auto& e : pack.expressions) {
        e.strength *= t[Key::face];
        if (group != Group::mmd) continue;
        if (e.face == "mouth open") e.strength *= t[Key::lipSync];
        if (e.face == "eyes closed" && !t.on(Key::blinks)) e.strength = 0.f;
    }
}

std::shared_ptr<const Pack> tuned(const std::shared_ptr<const Pack>& pack, const Values& values) {
    if (!pack) return pack;
    const auto group = groupOf(pack->source);
    if (values.asMade(group)) return pack;
    auto copy = std::make_shared<Pack>(*pack);
    tune(*copy, group, values);
    return copy;
}
std::shared_ptr<const Pack> tuned(const std::shared_ptr<const Pack>& pack) {
    return pack ? tuned(pack, current(groupOf(pack->source))) : pack;
}

MmdOptions mmdOptions() {
    const auto t = current(Group::mmd);
    MmdOptions options;
    options.legIk = t.on(Key::legIk);
    options.twistLock = t.on(Key::armTwist);
    options.centre = t[Key::centre];
    return options;
}

}
