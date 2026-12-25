#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "cast_panel.h"
#include "library_panel.h"
#include "menu.h"
#include "skin.h"
#include "studio.h"
#include "words.h"

#include "../game/actions.h"
#include "../game/camera.h"
#include "../game/config.h"
#include "../game/director.h"
#include "../game/keys.h"
#include "../game/sound.h"
#include "../game/wardrobe.h"
#include "../core/arrange.h"
#include "../core/cast.h"
#include "../core/edits.h"
#include "../core/holds.h"
#include "../core/mmd.h"
#include "../core/tags.h"
#include "../core/timedrag.h"
#include "../core/timeview.h"
#include "../overlay/hooks/input.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <set>

// The Studio: a timeline with a lane for each character, the sounds, the actions and the sections. Everything
// can be dragged, trimmed at its ends and scrubbed, and the characters show it at once.
namespace faps::ui {
namespace {

using edits::Kind;
using Selected = edits::Ref;
// All that is selected, and the one of it whose controls show under the lanes and whose handles are out: the last one
// selected. Several blocks can be selected at once; a stage or a character is always the only one. Changed only by the
// functions here, so that all three agree (`marked` is the same as a set: a dance from MMD can have thousands selected).
std::vector<Selected> selection;
std::set<Selected> marked;
Selected chosen;
// The arrow keys move the selected blocks, until the playhead is what was last taken hold of (scrubKeys).
bool arrowsScrub = false;
bool isSelected(Kind kind, std::size_t index) { return marked.count({kind, index}) != 0; }
bool several() { return selection.size() > 1; }
bool blocksSelected() { return edits::isBlock(chosen.kind); }
// These, the last of them the one whose controls show.
void selectAll(std::vector<Selected> these) {
    selection = std::move(these);
    marked = {selection.begin(), selection.end()};
    chosen = selection.empty() ? Selected{} : selection.back();
    arrowsScrub = false;
}
// This one alone, or with `also` beside the blocks that are selected already; Kind::none is nothing at all.
void select(Kind kind, std::size_t index = 0, bool also = false) {
    std::vector<Selected> these;
    if (also && edits::isBlock(kind) && blocksSelected()) these = selection;
    these.erase(std::remove(these.begin(), these.end(), Selected{kind, index}), these.end());
    if (kind != Kind::none) these.push_back({kind, index});
    selectAll(std::move(these));
}
// What is no longer in the pack is not selected, whatever took it out.
void dropGone(const Pack& d) {
    const auto gone = [&](const Selected& one) { return one.index >= edits::countOf(d, one.kind); };
    if (std::none_of(selection.begin(), selection.end(), gone)) return;
    auto these = selection;
    these.erase(std::remove_if(these.begin(), these.end(), gone), these.end());
    const bool scrubs = arrowsScrub;
    selectAll(std::move(these));
    arrowsScrub = scrubs;
}
// Beside the others, or no longer: a click with Shift held.
void toggle(Kind kind, std::size_t index) {
    if (!isSelected(kind, index)) return select(kind, index, true);
    auto these = selection;
    these.erase(std::remove(these.begin(), these.end(), Selected{kind, index}), these.end());
    selectAll(std::move(these));
}

timeview::Sight sight;  // the part of the timeline in view: the same seconds at any interface size or display
std::string clipSearch;
std::vector<std::string> clipResults;
std::string clipSearched = "\x01";

constexpr ImU32 laneColour = IM_COL32(58, 18, 64, 255), lineColour = IM_COL32(112, 52, 112, 150), textColour = IM_COL32(52, 10, 56, 255),
                labelColour = IM_COL32(255, 241, 232, 255), quietColour = IM_COL32(206, 172, 212, 255), playColour = IM_COL32(255, 205, 92, 255);
constexpr ImVec4 roleColours[]{skin::rgb(250, 118, 138), skin::rgb(200, 162, 226), skin::rgb(246, 182, 84), skin::rgb(240, 144, 196),
                               skin::rgb(255, 170, 130), skin::rgb(164, 146, 232), skin::rgb(226, 196, 130), skin::rgb(222, 110, 168)};
constexpr ImVec4 soundTone = skin::rgb(244, 214, 226), onceTone = skin::rgb(196, 160, 204), loopTone = skin::rgb(255, 205, 92), holdTone = skin::rgb(250, 140, 170),
                 eventTone = skin::rgb(255, 176, 150), lockTone = skin::rgb(214, 170, 255), lockReachTone = skin::rgb(160, 214, 255),
                 faceTone = skin::rgb(255, 224, 168), cameraTone = skin::rgb(170, 220, 236);

std::size_t pickedRole() {
    const auto& draft = studio().draft;
    if (chosen.kind == Kind::role && chosen.index < draft.roles.size()) return chosen.index;
    if (chosen.kind == Kind::clip && chosen.index < draft.clips.size()) return static_cast<std::size_t>(draft.clips[chosen.index].role);
    if (chosen.kind == Kind::face && chosen.index < draft.expressions.size()) return static_cast<std::size_t>(draft.expressions[chosen.index].role);
    return 0;
}

// ---- Undo -------------------------------------------------------------------------------------------------------------

// A step of Undo while it is being made. begin() keeps the pack as it stands, before what comes next changes it. Once
// the step is over it goes on Undo's list, and empties Redo, only if the pack is different then: a click that only
// selects, or a drag put back, is no step, and Redo is still there after it. A drag, or a number while it is changed,
// holds its step open from frame to frame and is one step however long it takes; the file is not written meanwhile.
class Step {
public:
    void begin() {
        if (open_) end();
        const auto& s = studio();
        before_ = s.draft;
        read_ = s.reads;
        changes_ = s.changes;
        unsaved_ = s.dirty;
        place_ = s.undo.size();
        open_ = true;
    }
    // Something still has it this frame.
    void hold() {
        held_ = true;
        if (open_ && studio().dirty && ImGui::IsMouseDown(0)) studio().savedAt = ImGui::GetTime();
    }
    // At the end of every frame: over, unless something still has it.
    void settle() {
        if (open_ && !held_) end();
        held_ = false;
    }
    bool open() const { return open_; }
    // Whether it has changed the pack so far: there is something to undo then, though it is not on the list yet.
    bool changed() const { return open_ && studio().reads == read_ && studio().changes != changes_; }
    const Pack& before() const { return before_; }

private:
    void end() {
        open_ = false;
        auto& s = studio();
        // Another pack by now, or this one read again from its file: this step is not of what is here.
        if (s.reads != read_ || s.undo.size() < place_) return;
        const auto now = packText(s.draft);
        if (packText(before_) != now) {
            // Before any step something else made meanwhile (an import that came in), as it happened.
            s.undo.insert(s.undo.begin() + static_cast<std::ptrdiff_t>(place_), std::move(before_));
            if (s.undo.size() > 100) s.undo.erase(s.undo.begin());
            s.redo.clear();
            return;
        }
        // Nor is there anything to write, when the file already says just this.
        if (s.dirty && !unsaved_)
            for (const auto& item : s.items)
                if (item.folder == s.chosen && packText(item.pack) == now) s.dirty = false;
    }
    Pack before_;
    unsigned read_ = 0, changes_ = 0;
    std::size_t place_ = 0;
    bool open_ = false, held_ = false, unsaved_ = false;
} step;

// ---- Times, snapping and beats, as the player has them ----------------------------------------------------------------

// Kept under [Studio] in FAPS\Settings.ini, beside the window's place.
struct Prefs {
    bool snap = config::number(L"Studio", L"Snap", 1) != 0;
    bool follow = config::number(L"Studio", L"Follow", 1) != 0;  // the view goes along with the playhead while it plays
    bool scrubSound = config::number(L"Studio", L"ScrubSound", 1) != 0;  // a moment of the sounds is heard as the playhead is dragged
    timedrag::Unit unit{std::clamp(config::number(L"Studio", L"Frames", 0), 0, 240)};  // 0: times show in seconds
};
Prefs& prefs() {
    static Prefs kept;
    return kept;
}
// The playhead put somewhere by hand: dragged, stepped with the arrows or typed.
void scrubTo(double seconds) {
    if (prefs().scrubSound) stage::scrub(seconds);
    else stage::seek(seconds);
}

// The music's beats in the pack on show, to drag to. A pack file has no place for a tempo, so this is the player's own,
// kept by the pack's id under [StudioBeats] in FAPS\Settings.ini: setting it changes nothing in the pack.
struct Music {
    std::filesystem::path pack;
    timedrag::Beats beats;
    bool on = false;           // drags are caught by them
    std::vector<double> taps;  // the presses of Tap so far, in the scene's seconds
    std::wstring key() const {
        const auto& s = studio();
        const auto name = s.draft.id.empty() ? s.chosen.filename().u8string() : s.draft.id;
        if (!name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char ch) { return ch < 128 && (std::isalnum(ch) || ch == '-'); }))
            return {name.begin(), name.end()};
        // An id with anything else in it could not be a key in an .ini: a number made from it stands in.
        unsigned long long mixed = 14695981039346656037ull;
        for (const unsigned char ch : name) mixed = (mixed ^ ch) * 1099511628211ull;
        return L"pack-" + std::to_wstring(mixed);
    }
    void save() const {
        if (beats.perMinute <= 0.f) return config::remove(L"StudioBeats", key().c_str());
        wchar_t text[64]{};
        std::swprintf(text, 64, L"%g %g %d", static_cast<double>(beats.perMinute), static_cast<double>(beats.first), on ? 1 : 0);
        config::write(L"StudioBeats", key().c_str(), text);
    }
};
Music& music() {
    static Music now;
    if (now.pack != studio().chosen) {
        now = {};
        now.pack = studio().chosen;
        float tempo = 0.f, first = 0.f;
        int on = 0;
        if (!now.pack.empty() && std::swscanf(config::text(L"StudioBeats", now.key().c_str()).c_str(), L"%f %f %d", &tempo, &first, &on) == 3 && tempo > 0.f && tempo <= 400.f &&
            first >= 0.f && first <= 7200.f) {
            now.beats = {tempo, first};
            now.on = on != 0;
        }
    }
    return now;
}

// ---- The pack's files -------------------------------------------------------------------------------------------------

// How long a clip's animation is, and whether it lies over the character's other animation (an MMD hand pose or head
// turn); how long an MMD camera's file is. Read once for each file of the pack shown, and those that are missing looked
// for again now and then, as someone may put them back.
struct Files {
    std::filesystem::path pack;
    std::map<std::string, arrange::Source> motions;
    std::map<std::string, double> cameras;
    double again = 0.;
};
Files& files() {
    static Files known;
    if (known.pack != studio().chosen) {
        known = {};
        known.pack = studio().chosen;
    }
    if (const double now = ImGui::GetTime(); now > known.again) {
        known.again = now + 3.;
        for (auto at = known.motions.begin(); at != known.motions.end();) at = at->second.there ? std::next(at) : known.motions.erase(at);
    }
    return known;
}
arrange::Source sourceOf(const Clip& clip) {
    auto& known = files().motions;
    if (const auto found = known.find(clip.motion); found != known.end()) return found->second;
    stage::Motions motions;
    motions.folder(studio().chosen);
    const auto* motion = motions.get(clip.motion);
    return known[clip.motion] = motion ? arrange::Source{true, motion->overlays(), motion->duration()} : arrange::Source{};
}
std::vector<arrange::Source> sourcesOf(const Pack& d) {
    std::vector<arrange::Source> sources;
    sources.reserve(d.clips.size());
    for (const auto& clip : d.clips) sources.push_back(sourceOf(clip));
    return sources;
}
// In seconds; 0 when it cannot be read.
double cameraLength(const Camera& camera) {
    auto& known = files().cameras;
    if (const auto found = known.find(camera.file); found != known.end()) return found->second;
    double length = 0.;
    try {
        std::ifstream in(studio().chosen / L"cameras" / std::filesystem::u8path(camera.file), std::ios::binary);
        const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(in), {}};
        const auto track = readMmd(bytes, false).camera;
        if (!track.empty()) length = track.back().frame / 30.;
    } catch (...) {}  // it is gone, or not one of MMD's
    return known[camera.file] = length;
}
std::filesystem::path soundFile(const Sound& x) { return studio().chosen / L"sounds" / std::filesystem::u8path(x.file); }

// ---- What the mouse holds on the timeline -----------------------------------------------------------------------------

// One thing's times where the pack keeps them, and the rules it is dragged by.
struct Item {
    timedrag::Times times;
    timedrag::Rules rules;
    // Null for one it does not have.
    float *start = nullptr, *length = nullptr, *in = nullptr, *speed = nullptr, *blendIn = nullptr, *blendOut = nullptr, *loopBlend = nullptr;
    int* role = nullptr;  // whose lane it is on, for one that can be taken to another's
    void put(const timedrag::Times& t) const {
        *start = t.start;
        for (const auto& [mine, value] : {std::pair<float*, float>{length, t.length}, {in, t.in}, {speed, t.speed}, {blendIn, t.blendIn}, {blendOut, t.blendOut}, {loopBlend, t.loopBlend}})
            if (mine) *mine = value;
    }
};
// False for what is not there, or cannot be dragged: an action that waits for a stage's button is at that stage's end.
bool itemOf(Pack& d, Kind kind, std::size_t i, Item& out) {
    out = {};
    const auto block = [&](auto& list) {
        if (i >= list.size()) return false;
        out.start = &list[i].start;
        out.length = &list[i].length;
        return true;
    };
    const auto comesAndGoes = [&](float& in, float* gone, float most) {
        out.blendIn = &in;
        out.blendOut = gone;
        out.rules.mostBlend = most;
    };
    switch (kind) {
    case Kind::clip: {
        if (!block(d.clips)) return false;
        auto& x = d.clips[i];
        out.in = &x.in;
        out.speed = &x.speed;
        out.loopBlend = &x.loopBlend;
        out.role = &x.role;
        comesAndGoes(x.blendIn, &x.blendOut, 10.f);
        out.rules.speed = x.speed;
        out.rules.loops = x.loop;
        out.rules.plays = sourceOf(x).length;
        break;
    }
    case Kind::sound:
        if (!block(d.sounds)) return false;
        out.in = &d.sounds[i].in;
        out.rules.least = timedrag::leastSound;
        out.rules.loops = d.sounds[i].loop;
        out.rules.plays = sound::length(soundFile(d.sounds[i]));
        break;
    case Kind::camera:
        if (!block(d.cameras)) return false;
        out.in = &d.cameras[i].in;
        out.rules.plays = cameraLength(d.cameras[i]);
        break;
    case Kind::shot:
        if (!block(d.shots)) return false;
        comesAndGoes(d.shots[i].glide, nullptr, 30.f);
        break;
    case Kind::object:
        if (!block(d.attachments)) return false;
        comesAndGoes(d.attachments[i].blendIn, &d.attachments[i].blendOut, 10.f);
        break;
    case Kind::effect:
        if (!block(d.effects)) return false;
        comesAndGoes(d.effects[i].fadeIn, &d.effects[i].fadeOut, 60.f);
        break;
    case Kind::lock:
        if (!block(d.locks)) return false;
        comesAndGoes(d.locks[i].blendIn, &d.locks[i].blendOut, 10.f);
        break;
    case Kind::face:
        if (!block(d.expressions)) return false;
        out.role = &d.expressions[i].role;
        comesAndGoes(d.expressions[i].fadeIn, &d.expressions[i].fadeOut, 30.f);
        break;
    case Kind::event:
        if (i >= d.events.size() || (d.events[i].section >= 0 && d.events[i].section < static_cast<int>(d.sections.size()))) return false;
        out.start = &d.events[i].time;
        out.rules.ends = false;
        break;
    case Kind::section: {
        if (i >= d.sections.size()) return false;
        // Its end alone is dragged, the join with the stage after it, and no further than that one leaves room for.
        const auto& x = d.sections[i];
        out.times = {x.start, x.end - x.start};
        out.rules.least = timedrag::leastStage;
        if (i + 1 < d.sections.size()) out.rules.last = static_cast<double>(d.sections[i + 1].end) - timedrag::leastStage;
        return true;
    }
    default: return false;
    }
    const auto value = [](const float* mine, float none) { return mine ? *mine : none; };
    out.times = {*out.start, value(out.length, 0.f), value(out.in, 0.f), value(out.speed, 1.f), value(out.blendIn, 0.f), value(out.blendOut, 0.f), value(out.loopBlend, 0.f)};
    out.rules.file = out.in != nullptr;
    return true;
}

std::string describeAttachment(const Pack& d, const Attachment& a);
float playedLength(const Section& x);

// An expression as it is read; the pack keeps the English (faceNames).
std::string faceShown(const std::string& face) { return lang::trc("expression", face.c_str()); }

// What it is called, as on its block.
std::string nameOf(const Pack& d, Kind kind, std::size_t i) {
    switch (kind) {
    case Kind::clip: return d.clips[i].name;
    case Kind::sound: return d.sounds[i].name;
    case Kind::camera: return d.cameras[i].name;
    case Kind::shot: return d.shots[i].name;
    case Kind::event: return d.events[i].label.empty() ? std::string(TR("Action")) : d.events[i].label;
    case Kind::object: return d.attachments[i].label.empty() ? describeAttachment(d, d.attachments[i]) : d.attachments[i].label;
    case Kind::effect: return d.effects[i].label.empty() ? effectName(d.effects[i]) : d.effects[i].label;
    case Kind::lock: return d.locks[i].label.empty() ? describeLock(d, d.locks[i]) : d.locks[i].label;
    case Kind::face: return d.expressions[i].label.empty() ? faceShown(d.expressions[i].face) : d.expressions[i].label;
    // Translators: a stage without a name, by its number.
    case Kind::section: return d.sections[i].name.empty() ? TRF("Stage {number}", {"number", i + 1}) : d.sections[i].name;
    default: return TR("Playhead");
    }
}

std::string timeSaid(double seconds) { return timedrag::timeText(seconds, prefs().unit); }

// How the lanes stack. On every lane blocks that overlap go on rows of their own (arrange::rowsFor), so none is under
// another. A character's overlays (a hand pose over a dance) have slimmer rows under its clips, and its expressions come
// under those. The window sizes the lanes from this before drawing them.
struct Rows {
    struct Group {
        std::size_t clips = 1, overlays = 0, faces = 1;
        float top = 0.f, over = 0.f, face = 0.f, bottom = 0.f;  // down from the top of the lanes
    };
    std::vector<Group> roles;
    std::vector<std::size_t> clip, face;  // by block: its row among its character's of that kind
    std::vector<bool> overlay;            // by clip
    arrange::Rows sounds, cameras, shots, events, objects, effects, locks;
    float lane = 0.f, thin = 0.f, slim = 0.f, strip = 0.f, height = 0.f;
    // The overview and the ruler, which stay at the top while the lanes go up and down under them.
    float head() const { return strip + thin; }
    bool fits(const Pack& d) const {
        return roles.size() == d.roles.size() && clip.size() == d.clips.size() && face.size() == d.expressions.size() && sounds.of.size() == d.sounds.size() && cameras.of.size() == d.cameras.size() &&
               shots.of.size() == d.shots.size() && events.of.size() == d.events.size() && objects.of.size() == d.attachments.size() && effects.of.size() == d.effects.size() && locks.of.size() == d.locks.size();
    }
};
constexpr float actionSpan = 1.f;  // seconds an action's label is given room for, or they would lie on top of each other
Rows rowsOf(const Pack& d) {
    const float scale = studio().scale;
    Rows r;
    r.lane = 30.f * scale;
    r.thin = 24.f * scale;
    r.slim = 20.f * scale;
    r.strip = 13.f * scale;
    const auto spans = [](const auto& list) {
        std::vector<std::pair<float, float>> out;
        for (const auto& x : list) out.push_back({x.start, x.length});
        return out;
    };
    r.sounds = arrange::rowsFor(spans(d.sounds));
    r.cameras = arrange::rowsFor(spans(d.cameras));
    r.shots = arrange::rowsFor(spans(d.shots));
    r.objects = arrange::rowsFor(spans(d.attachments));
    r.effects = arrange::rowsFor(spans(d.effects));
    r.locks = arrange::rowsFor(spans(d.locks));
    std::vector<std::pair<float, float>> actions;
    for (const auto& x : d.events) actions.push_back({x.section >= 0 && x.section < static_cast<int>(d.sections.size()) ? d.sections[static_cast<std::size_t>(x.section)].end : x.time, actionSpan});
    r.events = arrange::rowsFor(actions);
    for (const auto& clip : d.clips) r.overlay.push_back(sourceOf(clip).overlay);
    r.clip.resize(d.clips.size());
    r.face.resize(d.expressions.size());
    r.roles.resize(d.roles.size());
    float y = r.head() + r.thin;
    for (std::size_t role = 0; role < d.roles.size(); ++role) {
        // One character's blocks of one kind, on rows of their own.
        const auto lay = [&](const auto& list, std::vector<std::size_t>& rowOf, const auto& mine) {
            std::vector<std::size_t> which;
            std::vector<std::pair<float, float>> times;
            for (std::size_t i = 0; i < list.size(); ++i)
                if (list[i].role == static_cast<int>(role) && mine(i)) {
                    which.push_back(i);
                    times.push_back({list[i].start, list[i].length});
                }
            const auto rows = arrange::rowsFor(times);
            for (std::size_t k = 0; k < which.size(); ++k) rowOf[which[k]] = rows.of[k];
            return which.empty() ? std::size_t{0} : rows.count;
        };
        auto& group = r.roles[role];
        group.clips = (std::max)(std::size_t{1}, lay(d.clips, r.clip, [&](std::size_t i) { return !r.overlay[i]; }));
        group.overlays = lay(d.clips, r.clip, [&](std::size_t i) { return r.overlay[i]; });
        group.faces = (std::max)(std::size_t{1}, lay(d.expressions, r.face, [](std::size_t) { return true; }));
        group.top = y;
        group.over = group.top + r.lane * static_cast<float>(group.clips);
        group.face = group.over + r.slim * static_cast<float>(group.overlays);
        y = group.bottom = group.face + r.thin * static_cast<float>(group.faces);
    }
    y += r.lane * static_cast<float>(r.sounds.count);
    if (!d.cameras.empty()) y += r.thin * static_cast<float>(r.cameras.count);
    if (!d.shots.empty()) y += r.thin * static_cast<float>(r.shots.count);
    r.height = y + r.thin * static_cast<float>(r.events.count + r.objects.count + r.effects.count + r.locks.count);
    return r;
}

// What the mouse has hold of, from the press until the button comes up. Every lane, the stages' joins and the playhead
// are dragged by it, and all by the same sums (core/timedrag.h).
struct Held {
    bool on = false;
    bool back = false;          // put back by a right-click: nothing more happens until the button comes up
    bool changed = false;       // it has a step of Undo open
    bool resume = false;        // the playhead, taken while the scene played: it plays on once let go
    Kind kind = Kind::none;     // none: the playhead
    std::size_t index = 0;
    timedrag::Part part = timedrag::Part::whole;
    std::filesystem::path pack;
    std::string name;
    timedrag::Times from, now;  // as the button went down, and as it is
    timedrag::Rules rules;
    timedrag::Drag drag;
    timedrag::EdgeScroll edge;
    timedrag::Rounds rounds;                // where its file comes round, for the end of one that loops
    std::vector<timedrag::Target> targets;  // the second is the playhead
    std::vector<Section> stages;            // as the button went down,
    Rows rows;                              // as were the rows: they stay so till it is let go, or the lanes would jump about under it
    int role = -1, lane = -1;               // whose lane it was on, and whose it is on now; -1 for what has none
    // What letting go of it without having moved it does: a press with Shift held only then selects it beside the others,
    // or no longer, as it may be the start of a drag; and a plain one on one of several, which holds them all, selects it alone.
    enum class Tap { none, toggle, alone } tap = Tap::none;
    bool group = false;                     // the others selected are moved with it,
    int lowest = 0, highest = 0;            // whose lanes are from this one to that
    double first = 0., last = 0.;           // from the start of the first of them to the end of the last
    // What goes along with it: the others selected, or what a stage's end carries. While Shift is held, all that follows
    // as well; that is worked out when it first is.
    struct With {
        edits::Plan plan;
        double least = 0., most = 0.;           // how far they can all go,
        std::vector<timedrag::Target> targets;  // and by what they may be caught: nothing that goes along itself
        bool known = false;
    } plain, all;
    bool follows = false;                   // something can follow it: its start or its end is what is moved, not its blends
    bool ripple = false;                    // and it does
    float rest = 0.f;                       // where the pointer was when Shift was last held
    double change = 0.;                     // how far it has all gone,
    std::vector<edits::Block> put;          // and where that has put what goes along
    const With& with() const { return ripple ? all : plain; }
    float down = 0.f;                       // where the pointer was then, from the top of the lanes
    bool loose = false;                     // it has gone far enough up or down to change lanes
    int frame = 0;                          // when it was last followed
    bool gone() const { return drag.moved() || lane != role; }
    // The edge it is held by, as it is now; of the whole of it, its start and its end.
    std::pair<double, double> edges() const {
        const double start = now.start, end = start + now.length;
        switch (part) {
        case timedrag::Part::whole: return {start, end};
        case timedrag::Part::start: return {start, start};
        case timedrag::Part::blendIn: return {start + now.blendIn, start + now.blendIn};
        case timedrag::Part::blendOut: return {end - now.blendOut, end - now.blendOut};
        case timedrag::Part::loopBlend: return {rules.seam + now.loopBlend, rules.seam + now.loopBlend};
        default: return {end, end};
        }
    }
} grabbed;
bool holding(Kind kind, std::size_t index) { return grabbed.on && grabbed.kind == kind && grabbed.index == index; }
// It, or one of those selected with it.
bool carrying(Kind kind, std::size_t index) { return holding(kind, index) || (grabbed.on && grabbed.group && isSelected(kind, index)); }
Rows rowsNow(const Pack& d) { return grabbed.on && grabbed.kind != Kind::none && grabbed.rows.fits(d) ? grabbed.rows : rowsOf(d); }

float playhead() {
    // Where it is being dragged to: the scene catches up with it a frame later.
    if (grabbed.on && grabbed.kind == Kind::none && !grabbed.back && grabbed.drag.moved()) return grabbed.now.start;
    const auto& s = studio();
    return s.scene.open ? static_cast<float>(s.scene.time) : 0.f;
}
// Lets go of it all. A scene the playhead was taken out of plays on from where it was put, unless that is its end.
void letGo() {
    const auto& s = studio();
    const bool plays = grabbed.resume && s.scene.open && playhead() < s.draft.duration() - .01f;
    grabbed = {};
    if (plays) studio().play();
}

// What a drag may be caught by: the edges of every other block on every lane, the stages' ends, the playhead and the
// timeline's start. Each says what the readout does when it catches something. `moves`: what is moved itself.
std::vector<timedrag::Target> targetsOf(const Pack& d, const std::set<Selected>& moves = {}) {
    // Translators: "Meets" - the block being dragged has come to exactly that moment, and is caught there.
    std::vector<timedrag::Target> out{{0., TR("Meets the start of the scene.")}, {-1e9, TR("Meets the playhead.")}};
    const auto other = [&](Kind k, std::size_t i) { return !moves.count({k, i}); };
    for (std::size_t i = 0; i < d.sections.size(); ++i)
        if (other(Kind::section, i)) out.push_back({d.sections[i].end, TRF("Meets the end of the stage {stage}.", {"stage", nameOf(d, Kind::section, i)})});
    const auto edges = [&](Kind k, const auto& list) {
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (!other(k, i)) continue;
            const auto name = nameOf(d, k, i);
            out.push_back({list[i].start, TRF("Meets the start of {block}.", {"block", name})});
            out.push_back({static_cast<double>(list[i].start) + list[i].length, TRF("Meets the end of {block}.", {"block", name})});
        }
    };
    edges(Kind::clip, d.clips);
    edges(Kind::sound, d.sounds);
    edges(Kind::camera, d.cameras);
    edges(Kind::shot, d.shots);
    edges(Kind::object, d.attachments);
    edges(Kind::effect, d.effects);
    edges(Kind::lock, d.locks);
    for (std::size_t i = 0; i < d.events.size(); ++i)
        if (d.events[i].section < 0 && other(Kind::event, i)) out.push_back({d.events[i].time, TRF("Meets the action {action}.", {"action", nameOf(d, Kind::event, i)})});
    // A dance from MMD brings expressions by the hundred.
    const auto faces = out.size();
    edges(Kind::face, d.expressions);
    timedrag::crowd(out, faces);
    return out;
}

// ---- The view ---------------------------------------------------------------------------------------------------------

float pps() { return static_cast<float>(sight.now().perSecond) * studio().scale; }

struct Canvas {
    ImVec2 origin;
    float left, width;
    float x(double seconds) const { return static_cast<float>(left + (seconds - sight.now().scroll) * pps()); }
    double seconds(float px) const { return (px - left) / pps() + sight.now().scroll; }
    float right() const { return left + width; }
};

// Where the last thing on the timeline ends, whether it plays or not: what a view of everything shows.
double sceneEnd(const Pack& d) {
    double end = d.duration();
    const auto reach = [&](const auto& list) { for (const auto& x : list) end = (std::max)(end, static_cast<double>(x.start) + x.length); };
    reach(d.sounds);
    reach(d.shots);
    reach(d.attachments);
    reach(d.locks);
    return (std::max)(end, 1.);
}

// The view going somewhere at the player's own hand. While the scene plays it is then left there, and follows the
// playhead again once that is back in sight.
float lanesWide = 1000.f;  // the lanes' width as last drawn, at interface size 100%
bool lookedAway = false;
bool sceneRan = false;   // a scene was open a frame ago
bool firstLook = false;  // a pack not looked at before: how it is first seen turns on how wide the lanes are drawn
void look(const timeview::Look& to, bool atOnce = false) {
    if (atOnce) sight.set(to);
    else sight.go(to);
    lookedAway = studio().scene.playing;
}
// The view moved no more than it takes to show a moment, after a key or a number put the playhead, or a block, there.
void lookAtMoment(double seconds) {
    auto to = sight.going();
    const double scroll = timeview::showing(to, seconds, lanesWide, 24.);
    if (scroll == to.scroll) return;
    to.scroll = scroll;
    sight.go(to);
}
void lookAt(std::pair<double, double> span) { look(timeview::fitted(span.first, span.second, lanesWide)); }
// Of the stage selected, or the one the playhead is in; the whole scene when there is none.
std::pair<double, double> stageSpan() {
    const auto& d = studio().draft;
    if (chosen.kind == Kind::section && chosen.index < d.sections.size()) return {d.sections[chosen.index].start, d.sections[chosen.index].end};
    for (const auto& x : d.sections)
        if (playhead() >= x.start && playhead() < x.end) return {x.start, x.end};
    return {0., sceneEnd(d)};
}
// From the first of what is selected to the last; false when none of it is on the timeline.
bool selectionSpan(std::pair<double, double>& out) {
    auto& d = studio().draft;
    out = {1e9, -1e9};
    const auto add = [&](double start, double end) { out = {(std::min)(out.first, start), (std::max)(out.second, end)}; };
    for (const auto& one : selection) {
        Item item;
        if (one.kind == Kind::role) {
            for (const auto& x : d.clips) if (x.role == static_cast<int>(one.index)) add(x.start, static_cast<double>(x.start) + x.length);
            for (const auto& x : d.expressions) if (x.role == static_cast<int>(one.index)) add(x.start, static_cast<double>(x.start) + x.length);
        } else if (one.kind == Kind::event && one.index < d.events.size()) add(d.events[one.index].time - .5, d.events[one.index].time + 1.5);
        else if (itemOf(d, one.kind, one.index, item)) add(item.times.start, static_cast<double>(item.times.start) + item.times.length);
    }
    return out.first < out.second;
}

// ---- Dragging ---------------------------------------------------------------------------------------------------------

// What is known of the file a block plays, for what is worked out in core/edits.h.
edits::File fileOf(Selected what) {
    auto& d = studio().draft;
    Item item;
    if (!itemOf(d, what.kind, what.index, item)) return {};
    return {item.rules.plays, what.kind == Kind::clip && sourceOf(d.clips[what.index]).overlay};
}
// What goes along with what is held, how far it can all go and what may catch it: worked out from the pack as it was when
// the button went down, `was`. With `all`, everything that follows goes along too.
void goAlong(const Pack& was, bool all) {
    auto& with = all ? grabbed.all : grabbed.plain;
    with = {};
    with.known = true;
    const bool stage = grabbed.kind == Kind::section;
    std::set<Selected> moves{{grabbed.kind, grabbed.index}};
    if (grabbed.group) moves = marked;
    if (stage) with.plan = all ? edits::followingStage(was, grabbed.index, fileOf) : edits::carriedBy(was, grabbed.index, fileOf);
    else {
        const bool whole = grabbed.part == timedrag::Part::whole;
        if (grabbed.group) with.plan = edits::together(was, selection);
        // All that begins with it or after it; where its end is held, all that begins when it is over.
        if (all) with.plan = edits::following(was, whole ? grabbed.first : static_cast<double>(grabbed.from.start) + grabbed.from.length, {moves.begin(), moves.end()}, std::move(with.plan));
        // It is put where the drag says, and only the others by the plan.
        auto& blocks = with.plan.blocks;
        blocks.erase(std::remove_if(blocks.begin(), blocks.end(), [](const edits::Along& a) { return a.from.what == Selected{grabbed.kind, grabbed.index}; }), blocks.end());
    }
    auto rules = grabbed.rules;
    if (all && stage) rules.last = timedrag::lastSecond;  // the stages after it make way
    const auto hold = timedrag::holdOf(grabbed.from, rules, grabbed.part);
    with.least = (std::max)(hold.least, with.plan.least);
    with.most = (std::min)(hold.most, with.plan.most);
    for (const auto& along : with.plan.blocks) moves.insert(along.from.what);
    for (std::size_t i = with.plan.stages; i < was.sections.size(); ++i) moves.insert({Kind::section, i});
    with.targets = targetsOf(was, moves);
    if (grabbed.kind == Kind::none) timedrag::apart(with.targets);
    if (grabbed.part == timedrag::Part::end && grabbed.rules.plays > 0. && !grabbed.rules.loops && grabbed.rules.plays > grabbed.from.in)
        with.targets.push_back({grabbed.from.start + (grabbed.rules.plays - grabbed.from.in) / grabbed.rules.speed, TR("Meets the end of its own file.")});
}

// The left button went down on something: from here on it is held, though nothing moves before the pointer does. `seam`:
// for a loop blend, which of the places it comes round.
void take(const Canvas& c, Kind kind, std::size_t index, timedrag::Part part, const arrange::Seam* seam = nullptr) {
    // Space or Enter on what has the keyboard presses it too, but only a mouse can drag it.
    if (GImGui->ActiveIdSource != ImGuiInputSource_Mouse || !ImGui::IsMouseDown(0)) return;
    auto& s = studio();
    const auto mouse = ImGui::GetIO().MousePos;
    grabbed = {};
    // The view stops where it is, if it was on its way after the wheel or after the playhead: gone on, it would carry what
    // is held off with it.
    sight.set(sight.now());
    double already = 0.;
    if (kind == Kind::none) {
        arrowsScrub = true;
        grabbed.from.start = playhead();
        grabbed.rules.ends = false;
        grabbed.rules.last = (std::max)(s.draft.duration(), grabbed.from.start);
        // Taken by its handle the playhead goes with the pointer; pressed anywhere else on the ruler, it goes there.
        if (std::abs(mouse.x - c.x(grabbed.from.start)) > 6.f * s.scale) already = c.seconds(mouse.x) - grabbed.from.start;
        // Playing on under the hand, the scene would have to be put back to it over and over.
        grabbed.resume = s.scene.playing;
        if (grabbed.resume) stage::pause();
    } else {
        Item item;
        if (!itemOf(s.draft, kind, index, item)) return;
        grabbed.from = item.times;
        grabbed.rules = item.rules;
        if (item.role && part == timedrag::Part::whole) grabbed.role = grabbed.lane = *item.role;
        if (seam) {
            grabbed.rules.seam = seam->at;
            grabbed.rules.mostLoopBlend = (std::min)(1.f, seam->most);
        }
    }
    grabbed.on = true;
    grabbed.kind = kind;
    grabbed.index = index;
    grabbed.part = part;
    grabbed.pack = s.chosen;
    grabbed.now = grabbed.from;
    grabbed.name = nameOf(s.draft, kind, index);
    if (part == timedrag::Part::end && grabbed.rules.plays > 0. && grabbed.rules.loops)
        grabbed.rounds = arrange::roundsOf(grabbed.from.start, grabbed.from.in, grabbed.rules.speed, grabbed.rules.plays);
    grabbed.stages = s.draft.sections;
    grabbed.first = grabbed.from.start;
    grabbed.last = static_cast<double>(grabbed.from.start) + grabbed.from.length;
    grabbed.lowest = grabbed.highest = (std::max)(grabbed.role, 0);
    grabbed.follows = kind != Kind::none && (part == timedrag::Part::whole || part == timedrag::Part::end || part == timedrag::Part::stretch);
    grabbed.group = part == timedrag::Part::whole && several() && isSelected(kind, index);
    if (grabbed.group)
        for (const auto& one : selection) {
            edits::Block block;
            if (!edits::blockOf(s.draft, one, block) || block.fixed) continue;
            grabbed.first = (std::min)(grabbed.first, static_cast<double>(block.times.start));
            grabbed.last = (std::max)(grabbed.last, block.end());
            if (block.role < 0) continue;
            grabbed.lowest = grabbed.role < 0 ? 0 : (std::min)(grabbed.lowest, block.role);
            grabbed.highest = (std::max)(grabbed.highest, block.role);
        }
    goAlong(s.draft, false);
    if (kind != Kind::none) grabbed.rows = rowsOf(s.draft);
    grabbed.down = mouse.y - c.origin.y;
    grabbed.frame = ImGui::GetFrameCount();
    // Of several, what is caught is the one held, or either end of them all: with every end of every one of them there
    // would always be something to catch.
    auto hold = timedrag::holdOf(grabbed.from, grabbed.rules, part);
    if (grabbed.group) hold.edges.insert(hold.edges.end(), {grabbed.first, grabbed.last});
    hold.least = grabbed.plain.least;
    hold.most = grabbed.plain.most;
    grabbed.drag.begin(c.seconds(mouse.x), mouse.x, std::move(hold), already);
    grabbed.edge.begin(mouse.x, c.left, c.right(), 24.f * s.scale);
}

// Near the top or the bottom of what shows of them the lanes move on, to bring in those out of sight.
void lanesOn(float head) {
    const auto& io = ImGui::GetIO();
    const float scale = studio().scale, top = ImGui::GetWindowPos().y + head, bottom = ImGui::GetWindowPos().y + ImGui::GetWindowHeight(), near_ = 18.f * scale;
    const float way = io.MousePos.y < top + near_ ? -1.f : io.MousePos.y > bottom - near_ ? 1.f : 0.f;
    if (way != 0.f && ImGui::GetScrollMaxY() > 0.f)
        ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() + way * 500.f * scale * (std::min)(io.DeltaTime, .1f), 0.f, ImGui::GetScrollMaxY()));
}

// Which character's lanes the pointer has taken a clip or an expression to: those it is over, once it has gone up or
// down by more than half a lane, so a hand that wavers a little on its way along changes nothing.
void changeLane(const Canvas& c) {
    const auto& rows = grabbed.rows;
    const auto& io = ImGui::GetIO();
    const float y = io.MousePos.y - c.origin.y;
    if (std::abs(y - grabbed.down) > rows.lane * .5f) grabbed.loose = true;
    if (!grabbed.loose || !rows.fits(studio().draft)) return;
    // Several go as many characters up or down together, no further than all of them can.
    for (std::size_t role = 0; role < rows.roles.size(); ++role)
        if (y >= rows.roles[role].top && y < rows.roles[role].bottom)
            grabbed.lane = grabbed.role + std::clamp(static_cast<int>(role) - grabbed.role, -grabbed.lowest, static_cast<int>(rows.roles.size()) - 1 - grabbed.highest);
    lanesOn(rows.head());
}

// Puts what is held where the pointer has taken it. True when that changed the pack.
bool carry(const Canvas& c) {
    if (!grabbed.on) return false;
    auto& s = studio();
    auto& d = s.draft;
    const auto& io = ImGui::GetIO();
    const bool down = ImGui::IsMouseDown(0), head = grabbed.kind == Kind::none;
    // The Studio was closed under it: it stays where it had come to.
    if (ImGui::GetFrameCount() > grabbed.frame + 1) {
        letGo();
        return false;
    }
    grabbed.frame = ImGui::GetFrameCount();
    if (grabbed.back) {
        if (!down) letGo();
        return false;
    }
    Item item;
    if (!head) {
        // An import that came in, or another mod, may have changed the pack meanwhile: what was held is then let go.
        const auto same = [&](const timedrag::Times& a, const timedrag::Times& b) {
            for (const auto& [x, y] : {std::pair<float, float>{a.start, b.start}, {a.length, b.length}, {a.in, b.in}, {a.speed, b.speed}, {a.blendIn, b.blendIn}, {a.blendOut, b.blendOut}, {a.loopBlend, b.loopBlend}})
                if (std::abs(x - y) > 5e-4f) return false;
            return true;
        };
        const auto there = [&](const edits::Block& put) {
            edits::Block block;
            return edits::blockOf(d, put.what, block) && !block.fixed && same(block.times, put.times) && block.role == put.role;
        };
        if (grabbed.pack != s.chosen || grabbed.stages.size() != d.sections.size() || !itemOf(d, grabbed.kind, grabbed.index, item) || !same(item.times, grabbed.now) ||
            (grabbed.lane >= 0 && *item.role != grabbed.lane) || !std::all_of(grabbed.put.begin(), grabbed.put.end(), there)) {
            grabbed = {};
            return false;
        }
    }
    auto to = grabbed.now;
    const int lane = grabbed.lane;
    const double change = grabbed.change;
    const bool rippled = grabbed.ripple;
    // While Shift is held all that follows goes along. Let go of a moment before the button it still does, till the
    // pointer moves on, as Alt does (timedrag::Drag).
    if (grabbed.follows && !grabbed.back && ImGui::IsMousePosValid()) {
        if (io.KeyShift) {
            if (!grabbed.all.known) goAlong(grabbed.changed ? step.before() : d, true);
            grabbed.ripple = true;
            grabbed.rest = io.MousePos.x;
        } else if (std::abs(io.MousePos.x - grabbed.rest) > 4.f * s.scale) grabbed.ripple = false;
        grabbed.drag.limits(grabbed.with().least, grabbed.with().most);
    }
    if (ImGui::IsMouseClicked(1)) {
        grabbed.back = true;
        grabbed.lane = grabbed.role;
        grabbed.change = 0.;
        to = grabbed.from;
    } else if (ImGui::IsMousePosValid()) {  // it is not while another window has the mouse
        if (grabbed.role >= 0) changeLane(c);
        // Near an edge the view moves on, the faster the nearer, and what is held goes with it: a tenth as fast while the
        // drag is fine, and only till it can go no further and is all in sight, or the view would leave it behind.
        if (grabbed.drag.moved() && grabbed.part != timedrag::Part::slip) {
            const double scroll = sight.now().scroll, way = grabbed.edge.follow(io.MousePos.x, c.left, c.right(), 24.f * s.scale);
            const double on = way * (io.KeyAlt || grabbed.drag.fine() ? 90. : 900.) * s.scale * (std::min)(io.DeltaTime, .1f) / pps();
            const auto [first, last] = grabbed.edges();
            const double lead = timeview::lead / sight.now().perSecond, hidden = scroll - first + lead, beyond = last - c.seconds(c.right());
            const double by = std::clamp(on, -(std::max)(grabbed.drag.room(false), hidden), (std::max)(grabbed.drag.room(true), beyond));
            const double view = by < 0. ? (std::max)(scroll + by, (std::min)(scroll, -lead)) : scroll + by;
            grabbed.drag.along(view - scroll);
            sight.along(view - scroll);
        }
        auto& targets = (grabbed.ripple ? grabbed.all : grabbed.plain).targets;
        targets[1].at = s.scene.open && !s.scene.playing && !head ? playhead() : -1e9;
        timedrag::Catch by;
        by.on = prefs().snap;
        by.targets = &targets;
        by.beats = music().on ? &music().beats : nullptr;
        // The playhead is freer: on its way it goes over everything there is.
        by.reach = timedrag::reachOf((head ? 4.f : 8.f) * s.scale, pps());
        by.apart = (head ? 16.f : 24.f) * s.scale / pps();
        by.rounds = grabbed.rounds.every > 0. ? &grabbed.rounds : nullptr;
        by.home = grabbed.lane != grabbed.role ? 16.f * s.scale / pps() : 0.;
        const auto& landed = grabbed.drag.follow({c.seconds(io.MousePos.x), io.MousePos.x, 4.f * s.scale, io.KeyAlt}, prefs().unit, by);
        grabbed.change = landed.change;
        to = timedrag::placed(grabbed.from, grabbed.rules, grabbed.part, landed.change);
    }
    const bool moved = to != grabbed.now || lane != grabbed.lane || change != grabbed.change || (rippled != grabbed.ripple && change != 0.);
    grabbed.now = to;
    if (head) {
        if (moved) {
            s.openScene();
            scrubTo(to.start);
        }
    } else {
        if (moved) {
            if (!grabbed.changed) {
                step.begin();
                // One pressed with Shift held, which turns out to be dragged and not clicked, is dragged by itself.
                if (!isSelected(grabbed.kind, grabbed.index)) select(grabbed.kind, grabbed.index);
            }
            grabbed.changed = true;
            const bool stage = grabbed.kind == Kind::section;
            const auto& with = grabbed.with().plan;
            // From the stages as they were, so any that were moved come back as the join, or what they follow, does.
            if (stage || (grabbed.all.known && grabbed.all.plan.stages != edits::nowhere)) edits::moveStages(d, grabbed.stages, stage ? grabbed.index : edits::nowhere, with.stages, grabbed.change);
            if (!stage) {
                item.put(to);
                if (grabbed.lane >= 0) *item.role = grabbed.lane;
            }
            // Those that went along till now and no longer do go back first.
            if (rippled != grabbed.ripple)
                for (const auto& along : (rippled ? grabbed.all : grabbed.plain).plan.blocks) edits::put(d, along.from);
            grabbed.put.clear();
            for (const auto& along : with.blocks) {
                auto block = edits::moved(along, grabbed.change);
                if (grabbed.group && grabbed.role >= 0 && block.role >= 0 && isSelected(block.what.kind, block.what.index)) block.role += grabbed.lane - grabbed.role;
                edits::put(d, block);
                grabbed.put.push_back(block);
            }
        }
        if (grabbed.changed && !grabbed.back && down) step.hold();
    }
    if (!down) {
        const auto tap = grabbed.gone() || grabbed.back ? Held::Tap::none : grabbed.tap;
        const Selected what{grabbed.kind, grabbed.index};
        letGo();
        if (tap == Held::Tap::toggle) toggle(what.kind, what.index);
        if (tap == Held::Tap::alone) select(what.kind, what.index);
    }
    return moved && !head;
}

// ---- Drawing blocks, and the drag that is on --------------------------------------------------------------------------

// The row of what is selected, down from the top of the lanes, and where the lanes stood. Its controls may need more
// room than the last selection's, which the lanes give up: the row is then kept in sight (drawStudio).
struct Shown {
    float top = 0.f, bottom = 0.f, scroll = 0.f;  // `top` leaves room for the ruler, which lies over the lanes
    int frame = -1;
} selectedRow;
void showsAt(float y, float height, float head) {
    const float top = y - ImGui::GetWindowPos().y + ImGui::GetScrollY();
    selectedRow = {top - head, top + height, ImGui::GetScrollY(), ImGui::GetFrameCount()};
}

// What the pointer rests on, said beside it: once it stands still, so that a hand on its way does not trail words.
void remark(const std::string& text) {
    if (!text.empty() && !grabbed.on && ImGui::IsItemHovered(ImGuiHoveredFlags_Stationary | ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_NoNavOverride))
        showTip(text.c_str());
}

// A box drawn over the lanes with Shift held: every block it touches is selected, beside those that were.
struct Boxing {
    bool on = false, moved = false;
    bool back = false;             // put back by a right-click: nothing more happens until the button comes up
    double second = 0.;            // where it began, on the timeline
    float down = 0.f;              // and down the lanes, from their top
    ImVec2 from;                   // and where that was on the screen
    ImRect now;                    // the box, on the screen
    std::vector<Selected> before;  // what was selected then
    std::vector<Selected> found;   // what it touches this frame
    timedrag::EdgeScroll edge;
} boxing;
void boxBegin(const Canvas& c) {
    const auto mouse = ImGui::GetIO().MousePos;
    boxing = {};
    boxing.on = true;
    boxing.second = c.seconds(mouse.x);
    boxing.down = mouse.y - c.origin.y;
    boxing.from = mouse;
    if (blocksSelected()) boxing.before = selection;
    boxing.edge.begin(mouse.x, c.left, c.right(), 24.f * studio().scale);
}
// Before the blocks are drawn, which say whether they are in it (blocks).
void boxFollow(const Canvas& c, float head) {
    if (!boxing.on) return;
    const auto& io = ImGui::GetIO();
    const float scale = studio().scale;
    boxing.found.clear();
    if (!ImGui::IsMouseDown(0)) {
        boxing = {};
        return;
    }
    if (ImGui::IsMouseClicked(1) && !boxing.back) {
        boxing.back = true;
        if (boxing.moved) selectAll(boxing.before);
    }
    if (boxing.back || !ImGui::IsMousePosValid()) return;
    boxing.moved = boxing.moved || std::abs(io.MousePos.x - boxing.from.x) > 4.f * scale || std::abs(io.MousePos.y - boxing.from.y) > 4.f * scale;
    if (!boxing.moved) return;
    // Held at an edge of the lanes it goes on past what shows of them.
    const double way = boxing.edge.follow(io.MousePos.x, c.left, c.right(), 24.f * scale) * 900. * scale * (std::min)(io.DeltaTime, .1f) / pps();
    if (way != 0.) sight.along(timeview::kept(sight.now().scroll + way, sight.now().perSecond, sceneEnd(studio().draft), lanesWide) - sight.now().scroll);
    lanesOn(head);
    const float x = c.x(boxing.second), y = c.origin.y + boxing.down;
    boxing.now = {ImVec2{(std::min)(x, io.MousePos.x), (std::min)(y, io.MousePos.y)}, ImVec2{(std::max)(x, io.MousePos.x), (std::max)(y, io.MousePos.y)}};
}
// After they are drawn.
void boxSelect(const Canvas& c, float top, float bottom) {
    if (!boxing.on || !boxing.moved || boxing.back) return;
    auto these = boxing.before;
    const std::set<Selected> had{these.begin(), these.end()};
    for (const auto& one : boxing.found) if (!had.count(one)) these.push_back(one);
    if (!(these == selection)) selectAll(std::move(these));
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({c.left, top}, {c.right(), bottom}, true);
    draw->AddRectFilled(boxing.now.Min, boxing.now.Max, IM_COL32(255, 205, 92, 40));
    draw->AddRect(boxing.now.Min, boxing.now.Max, playColour, 0.f, 0, 1.4f * studio().scale);
    draw->PopClipRect();
}

constexpr ImU32 veilColour = IM_COL32(58, 12, 62, 96), hatchColour = IM_COL32(58, 12, 62, 110), foldColour = IM_COL32(58, 12, 62, 170);

// A block on a row.
struct Block {
    int key = 0;  // with `id`, what it is among the window's items
    const char* id = "";
    Kind kind = Kind::none;
    std::size_t index = 0;
    float y = 0.f, height = 0.f, start = 0.f, length = 0.f;
    ImVec4 colour;
    std::string label;
    bool fixed = false;  // it shows where something happens, and is not dragged
};
// What a lane adds to its blocks.
struct Dressing {
    std::function<void(const Block&, float x0, float x1)> inside, after;  // drawn on it, under its label; and over the whole row
    std::function<std::string(const Block&, double)> says;                // about the moment of it the pointer is on
    std::function<arrange::Seam(const Block&)> seam;                      // where its loop blend shows; `most` 0 when nowhere
    std::function<bool(const Block&, timedrag::Part)> counts;             // whether that blend of its own is used
};

// The darker part over a block where it is not all there: above the line of how far in it is.
void veil(const Canvas& c, float x0, float x1, float top, float bottom, const std::function<float(float)>& shareAt) {
    auto* draw = ImGui::GetWindowDrawList();
    // On whole pixels, or the pieces would show where they meet.
    const float step_ = (std::max)(1.f, std::floor(2.f * studio().scale));
    x0 = std::floor((std::max)(x0, c.left));
    x1 = std::ceil((std::min)(x1, c.right()));
    ImVec2 last{};
    bool line = false;
    for (float px = x0; px < x1; px += step_) {
        const float to = (std::min)(px + step_, x1), share = std::clamp(shareAt(static_cast<float>(c.seconds((px + to) * .5f))), 0.f, 1.f);
        const float y = bottom - (bottom - top) * share;
        const ImVec2 point{(px + to) * .5f, y};
        if (share < .995f) draw->AddRectFilled({px, top}, {to, y}, veilColour);
        if (line && (share < .995f || last.y > top + .5f)) draw->AddLine(last, point, foldColour, 1.2f * studio().scale);
        last = point;
        line = true;
    }
}
// Where nothing new happens to the end of the block: a file that has run out.
void hatch(const Canvas& c, float x0, float x1, float top, float bottom) {
    auto* draw = ImGui::GetWindowDrawList();
    const float gap = 7.f * studio().scale, tall = bottom - top;
    const float from = (std::max)(x0, c.left), to = (std::min)(x1, c.right());
    if (to - from < 1.f) return;
    draw->PushClipRect({from, top}, {to, bottom}, true);
    // Counted from the block's own time, so the lines go along with it as the view moves.
    for (float x = x0 + std::floor((from - tall - x0) / gap) * gap; x < to; x += gap) draw->AddLine({x, bottom}, {x + tall, top}, hatchColour, 1.2f * studio().scale);
    draw->AddLine({x0, top}, {x0, bottom}, foldColour, 1.4f * studio().scale);
    draw->PopClipRect();
}

// The handles a block has while it is selected (core/arrange.h says where they go), and what each is called.
const char* gripId(timedrag::Part part) {
    switch (part) {
    case timedrag::Part::blendIn: return "blendin";
    case timedrag::Part::blendOut: return "blendout";
    case timedrag::Part::loopBlend: return "loopblend";
    case timedrag::Part::slip: return "slip";
    default: return "stretch";
    }
}
bool isGrip(timedrag::Part part) { return part != timedrag::Part::whole && part != timedrag::Part::start && part != timedrag::Part::end; }
const char* gripSays(Kind kind, timedrag::Part part) {
    const bool fade = kind == Kind::face || kind == Kind::effect;
    switch (part) {
    case timedrag::Part::blendIn:
        return kind == Kind::shot ? TR("Glide in: drag to set how long the camera moves over from the view before it.")
             : fade ? TR("Fade in: drag to set how long it takes to come.")
             : TR("Blend in: drag to set how long it takes to come in.");
    case timedrag::Part::blendOut: return fade ? TR("Fade out: drag to set how long it takes to go.") : TR("Blend out: drag to set how long it takes to go.");
    case timedrag::Part::loopBlend: return TR("Loop blend: drag to set how long it eases over from its last pose each time it comes round.");
    case timedrag::Part::slip:
        return kind == Kind::sound ? TR("Slip: drag to change which part of the sound plays. The block stays where it is.")
             : kind == Kind::camera ? TR("Slip: drag to change which part of the camera's file plays. The block stays where it is.")
             : TR("Slip: drag to change which part of the animation plays. The block stays where it is.");
    default: return TR("Stretch: drag to play the same part slower or faster. Longer is slower.");
    }
}
struct Grips {
    std::vector<arrange::Grip> all;
    arrange::Seam seam;
};
Grips gripsOf(const Canvas& c, const Block& b, float x0, float x1, const Dressing& dressing) {
    Grips out;
    Item item;
    if (b.fixed || !itemOf(studio().draft, b.kind, b.index, item) || !item.length) return out;
    const auto& t = item.times;
    const float end = t.start + t.length;
    if (dressing.seam) out.seam = dressing.seam(b);
    if (holding(b.kind, b.index) && grabbed.part == timedrag::Part::loopBlend) out.seam = {static_cast<float>(grabbed.rules.seam), grabbed.rules.mostLoopBlend};
    arrange::Handles has;
    has.blendIn = item.blendIn != nullptr;
    has.blendOut = item.blendOut != nullptr;
    has.loopBlend = item.loopBlend && out.seam.most > 0.f;
    has.slip = item.in != nullptr;
    has.stretch = item.speed != nullptr;
    has.blendInAt = c.x(static_cast<double>(t.start) + t.blendIn);
    has.blendOutAt = c.x(static_cast<double>(end) - t.blendOut);
    has.loopBlendAt = c.x(static_cast<double>(out.seam.at) + (std::min)(t.loopBlend, out.seam.most));
    out.all = arrange::gripsOf(x0, x1, c.left, c.right(), studio().scale, 8.f * studio().scale, has);
    return out;
}
// A round one is filled where its number counts, and hollow where a neighbour's blend is used instead of it.
void drawGrip(const arrange::Grip& grip, float top, float bottom, bool used, bool hot) {
    auto* draw = ImGui::GetWindowDrawList();
    const float scale = studio().scale, x = static_cast<float>(grip.from + grip.to) * .5f, r = (hot ? 5.2f : 4.4f) * scale;
    const float tall = (std::min)(static_cast<float>(arrange::gripTall) * scale, (bottom - top) * .44f), y = grip.top ? top + tall * .5f + 1.f * scale : bottom - tall * .5f - 1.f * scale;
    const ImU32 ink = ImGui::GetColorU32(skin::outline), fill = hot ? playColour : labelColour;
    if (grip.part == timedrag::Part::loopBlend) {
        const float d = r * 1.25f;
        draw->AddQuadFilled({x, y - d}, {x + d, y}, {x, y + d}, {x - d, y}, playColour);
        draw->AddQuad({x, y - d}, {x + d, y}, {x, y + d}, {x - d, y}, ink, 1.4f * scale);
        return;
    }
    if (grip.top) {
        draw->AddCircleFilled({x, y}, r, used ? fill : ink);
        draw->AddCircle({x, y}, r, used ? ink : fill, 0, 1.5f * scale);
        return;
    }
    const ImVec2 from{static_cast<float>(grip.from), y - tall * .5f}, to{static_cast<float>(grip.to), y + tall * .5f};
    draw->AddRectFilled(from, to, ink, tall * .5f);
    const float a = tall * .26f, gap = grip.part == timedrag::Part::slip ? 5.5f * scale : 2.6f * scale;
    const auto arrow = [&](float at, float way) { draw->AddTriangleFilled({at + a * way, y}, {at - a * way, y - a * 1.3f}, {at - a * way, y + a * 1.3f}, fill); };
    if (grip.part == timedrag::Part::slip) {
        // Both ways, about the piece of film between them.
        arrow(x - gap - a, -1.f);
        arrow(x + gap + a, 1.f);
        draw->AddRectFilled({x - 2.f * scale, y - a * 1.2f}, {x + 2.f * scale, y + a * 1.2f}, fill);
    } else {
        arrow(x - gap, 1.f);
        arrow(x + gap, 1.f);
    }
}

// Where the scene goes back to: from the right end of what goes round to its left.
void goesBack(float x0, float x1, float y) {
    auto* draw = ImGui::GetWindowDrawList();
    const float scale = studio().scale, a = (std::min)(5.f * scale, (x1 - x0) * .4f);
    if (x1 - x0 < 6.f * scale) return;
    const ImU32 colour = IM_COL32(255, 205, 92, 190);
    draw->AddLine({x0 + a, y}, {x1 - 2.f * scale, y}, colour, 1.4f * scale);
    draw->AddLine({x1 - 2.f * scale, y}, {x1 - 2.f * scale, y - 5.f * scale}, colour, 1.4f * scale);
    draw->AddTriangleFilled({x0 + 1.f, y}, {x0 + 1.f + a, y - a * .7f}, {x0 + 1.f + a, y + a * .7f}, colour);
}

// Draws them, a later one over an earlier, and takes the mouse for them: a press selects a block and takes hold of it.
void blocks(const Canvas& c, const std::vector<Block>& row, float head, const Dressing& dressing = {}) {
    auto* draw = ImGui::GetWindowDrawList();
    const float scale = studio().scale, right = c.right(), handle = 8.f * scale;
    const auto& io = ImGui::GetIO();
    std::vector<std::pair<float, float>> times;
    for (const auto& b : row) times.push_back({b.start, b.length});
    auto order = timedrag::layered(times);
    // What is being dragged is on top of all of it.
    std::stable_partition(order.begin(), order.end(), [&](auto i) { return !carrying(row[i].kind, row[i].index); });
    const auto span = [&](const Block& b) {
        const float x0 = c.x(b.start);
        return std::pair<float, float>{x0, (std::max)(c.x(static_cast<double>(b.start) + b.length), x0 + 4.f * scale)};
    };
    if (boxing.on && boxing.moved && !boxing.back)
        for (const auto& b : row) {
            const auto [x0, x1] = span(b);
            if (x1 > boxing.now.Min.x && x0 < boxing.now.Max.x && b.y + b.height > boxing.now.Min.y && b.y < boxing.now.Max.y) boxing.found.push_back({b.kind, b.index});
        }
    const auto isChosen = [](const Block& b) { return chosen.kind == b.kind && chosen.index == b.index; };
    // Several selected are taken hold of anywhere on them, and all move: none is trimmed till it is the only one again.
    const auto hasEnds = [](const Block& b) { return b.kind != Kind::event && !(several() && isSelected(b.kind, b.index)); };
    // Where its ends are taken hold of. Only a narrow block's depend on those beside it, and only near the pointer, or on
    // the one selected, does it matter.
    const auto zonesOf = [&](const Block& b, float x0, float x1) {
        timedrag::Room room;
        const bool matters = (io.MousePos.x >= x0 - handle - 1.f && io.MousePos.x <= x1 + handle + 1.f) || isSelected(b.kind, b.index);
        if (matters && hasEnds(b) && timedrag::narrow(x0, x1, handle))
            for (const auto& other : row) {
                if (&other == &b || other.y != b.y) continue;
                const auto [from, to] = span(other);
                timedrag::leaveRoom(room, x0, x1, from, to, handle);
            }
        return timedrag::zonesOf(x0, x1, handle, hasEnds(b), room);
    };
    // The mouse first, from the top one down: Dear ImGui gives it to the first of the buttons under it, and it should
    // be the one seen there.
    std::vector<bool> hot(row.size());
    Grips grips;  // the selected one's
    int hotGrip = -1;
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const auto& b = row[*it];
        const auto [x0, x1] = span(b);
        const bool mine = holding(b.kind, b.index);
        // One that is held keeps its button when it is out of sight, or Dear ImGui would let go of it.
        if (!mine && (x1 < c.left || x0 > right)) continue;
        ImGui::PushID(b.key);
        // The handles lie over their block, once it is the one selected: the first press on a block always moves or trims
        // it. While something is held only its own handle stays.
        if (isChosen(b) && !several()) {
            grips = gripsOf(c, b, x0, x1, dressing);
            if (grabbed.on) {
                grips.all.erase(std::remove_if(grips.all.begin(), grips.all.end(), [&](const auto& g) { return !mine || g.part != grabbed.part; }), grips.all.end());
                // Held, it keeps its button where there is no room to show it.
                if (mine && isGrip(grabbed.part) && grips.all.empty()) grips.all.push_back({grabbed.part, io.MousePos.x - 1., io.MousePos.x + 1., true});
            }
            const float tall = (std::min)(static_cast<float>(arrange::gripTall) * scale, b.height * .44f);
            for (std::size_t g = 0; g < grips.all.size(); ++g) {
                const auto& grip = grips.all[g];
                ImGui::SetCursorScreenPos({static_cast<float>(grip.from), grip.top ? b.y : b.y + b.height - tall - 1.f});
                ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
                ImGui::InvisibleButton(gripId(grip.part), {static_cast<float>(grip.to - grip.from), tall + 1.f});
                ImGui::PopItemFlag();
                if (ImGui::IsItemActivated()) take(c, b.kind, b.index, grip.part, &grips.seam);
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
                    hotGrip = static_cast<int>(g);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                }
                if (!grabbed.on)
                    tip(!dressing.counts || dressing.counts(b, grip.part) ? gripSays(b.kind, grip.part)
                        : grip.part == timedrag::Part::blendIn ? TR("Blend in is not used here: two clips overlap, and cross over for as long as they do.")
                                                               : TR("Blend out is not used here: another clip takes over from this one."));
            }
        }
        const auto zones = zonesOf(b, x0, x1);
        const float from = std::clamp(static_cast<float>(zones.from), c.left, right - 1.f), to = std::clamp(static_cast<float>(zones.to), from + 1.f, right);
        ImGui::SetCursorScreenPos({from, b.y});
        ImGui::InvisibleButton(b.id, {to - from, b.height});
        const bool over = ImGui::IsItemHovered();
        const auto part = zones.at(io.MousePos.x);
        if (ImGui::IsItemActivated()) {
            // With Shift a click selects it beside the others, or no longer, and a drag takes along all that follows it: which
            // of the two it is shows once it is let go, or moves. A press on one of several selected holds all of them.
            const bool mouse = GImGui->ActiveIdSource == ImGuiInputSource_Mouse, more = mouse && io.KeyShift, one = mouse && !b.fixed && several() && isSelected(b.kind, b.index);
            if (more && b.fixed) toggle(b.kind, b.index);
            else if (!more && !one) select(b.kind, b.index);
            arrowsScrub = false;
            if (!b.fixed) take(c, b.kind, b.index, part);
            if (holding(b.kind, b.index)) grabbed.tap = more ? Held::Tap::toggle : one ? Held::Tap::alone : Held::Tap::none;
        }
        if (mine ? grabbed.part != timedrag::Part::whole : over && !b.fixed && part != timedrag::Part::whole) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (b.fixed) tip(TR("Fires with this stage's button. Change When below to give it a time."));
        else if (over && dressing.says) remark(dressing.says(b, c.seconds(io.MousePos.x)));
        ImGui::PopID();
        hot[*it] = (over && !b.fixed) || mine;
    }
    for (const auto i : order) {
        const auto& b = row[i];
        const auto [x0, x1] = span(b);
        if (x1 < c.left || x0 > right) continue;
        const bool selected = isSelected(b.kind, b.index);
        draw->PushClipRect({c.left, b.y}, {right, b.y + b.height}, true);
        skin::block(draw, {x0, b.y + 1}, {x1, b.y + b.height - 1}, b.colour, selected);
        if (dressing.inside) {
            const float in = 1.6f * scale;
            draw->PushClipRect({x0 + in, b.y + 1.f + in}, {x1 - in, b.y + b.height - 1.f - in}, true);
            dressing.inside(b, x0, x1);
            draw->PopClipRect();
        }
        if (!b.label.empty()) {
            draw->PushClipRect({x0 + 5, b.y}, {x1 - 4, b.y + b.height}, true);
            draw->AddText({(std::max)(x0, c.left) + 10.f * scale, b.y + (b.height - ImGui::GetFontSize()) * .5f}, textColour, b.label.c_str());
            draw->PopClipRect();
        }
        if (isChosen(b)) showsAt(b.y, b.height, head);
        // Its ends' handles, once the pointer is on it or it is the one selected: two short lines on each, or one where
        // blocks beside a narrow one leave it less room.
        if ((hot[i] || selected) && !b.fixed && hasEnds(b)) {
            const auto zones = zonesOf(b, x0, x1);
            const float tall = b.height * .2f, middle = b.y + b.height * .5f;
            const auto ends = [&](float edge, double to, bool outside) {
                const float wide = static_cast<float>(to) - edge;
                const auto line = [&](float share) {
                    const float x = edge + wide * share;
                    draw->AddLine({x, middle - tall}, {x, middle + tall}, outside ? playColour : textColour, 1.5f * scale);
                };
                if (std::abs(wide) < 1.f) return;
                if (std::abs(wide) < 6.f * scale) return line(.5f);
                line(outside ? .31f : .5f);
                line(outside ? .63f : .81f);
            };
            const bool before = zones.from < x0, after = zones.to > x1;
            ends(x0, before ? zones.from : zones.startTo, before);
            ends(x1, after ? zones.to : (std::min)(zones.endFrom, static_cast<double>(x1)), after);
        }
        if (isChosen(b) && !several())
            for (std::size_t g = 0; g < grips.all.size(); ++g) {
                const auto part = grips.all[g].part;
                drawGrip(grips.all[g], b.y, b.y + b.height, !dressing.counts || dressing.counts(b, part), hotGrip == static_cast<int>(g));
            }
        draw->PopClipRect();
    }
    if (dressing.after) {
        draw->PushClipRect({c.left, ImGui::GetWindowPos().y}, {right, ImGui::GetWindowPos().y + ImGui::GetWindowHeight()}, true);
        for (const auto i : order) {
            const auto [x0, x1] = span(row[i]);
            if (x1 >= c.left && x0 <= right) dressing.after(row[i], x0, x1);
        }
        draw->PopClipRect();
    }
}

// The line down every lane at the edge being dragged: gold where it has been caught, faint where it has not.
void guide(const Canvas& c, float top, float bottom) {
    if (!grabbed.on || grabbed.back || !grabbed.gone() || grabbed.part == timedrag::Part::slip) return;
    const auto& landed = grabbed.drag.landed();
    const float x = c.x(landed.caught ? landed.at : grabbed.part == timedrag::Part::end || grabbed.part == timedrag::Part::stretch ? grabbed.edges().second : grabbed.edges().first);
    if (x < c.left || x > c.right()) return;
    ImGui::GetWindowDrawList()->AddLine({x, top}, {x, bottom}, landed.caught ? playColour : IM_COL32(255, 241, 232, 90), (landed.caught ? 2.f : 1.f) * studio().scale);
}

// What the drag is doing, beside the pointer: where the block starts and ends, how long it is, how far it has gone and
// what caught it; of several, where the first starts and the last ends; for a handle, its own number; and in a word what
// goes along with it and what Shift, Alt and a right-click do.
void readout() {
    using timedrag::Part;
    if (!grabbed.on || grabbed.back || !grabbed.gone()) return;
    const auto& d = studio().draft;
    const float scale = studio().scale;
    const auto unit = prefs().unit;
    const auto& landed = grabbed.drag.landed();
    struct Line {
        const char* label;
        std::string value;
    };
    std::vector<Line> lines;
    const auto &from = grabbed.from, &now = grabbed.now;
    const double start = now.start, end = start + now.length;
    const bool stage = grabbed.kind == Kind::section, fade = grabbed.kind == Kind::face || grabbed.kind == Kind::effect;
    const auto speed = [](float value) {
        char text[16];
        std::snprintf(text, sizeof text, "%.2fx", value);
        return std::string(text);
    };
    double moved = landed.change;
    std::vector<std::string> goes;
    const auto& along = grabbed.with().plan.blocks;
    const auto title = grabbed.group ? TRNF(selection.size(), "{count} block", "{count} blocks", {"count", selection.size()}) : grabbed.name;
    switch (grabbed.part) {
    case Part::blendIn:
        lines.push_back({grabbed.kind == Kind::shot ? TR("Glide in") : fade ? TR("Fade in") : TR("Blend in"), timeSaid(now.blendIn)});
        moved = static_cast<double>(now.blendIn) - from.blendIn;
        break;
    case Part::blendOut:
        lines.push_back({fade ? TR("Fade out") : TR("Blend out"), timeSaid(now.blendOut)});
        moved = static_cast<double>(now.blendOut) - from.blendOut;
        break;
    case Part::loopBlend:
        lines.push_back({TR("Loop blend"), timeSaid(now.loopBlend)});
        moved = static_cast<double>(now.loopBlend) - from.loopBlend;
        break;
    case Part::slip:
        lines.push_back({TRC("file", "From"), timeSaid(now.in)});
        // Translators: how long the whole file is; the time comes behind it.
        if (grabbed.rules.plays > 0.) lines.push_back({TR("File"), timeSaid(grabbed.rules.plays)});
        moved = -landed.change * grabbed.rules.speed;
        break;
    default:
        if (grabbed.group) {
            // Translators: Starts, Ends, Lasts: a word before a time, for when a block starts and ends and how long it is.
            lines.push_back({TR("Starts"), timeSaid(grabbed.first + landed.change)});
            lines.push_back({TR("Ends"), timeSaid(grabbed.last + landed.change)});
            // Translators: before a time: when an action happens.
        } else if (!grabbed.rules.ends) lines.push_back({TRC("time", "At"), timeSaid(start)});
        else {
            if (!stage && grabbed.part != Part::stretch) lines.push_back({TR("Starts"), timeSaid(start)});
            lines.push_back({TR("Ends"), timeSaid(end)});
            lines.push_back({TR("Lasts"), timeSaid(now.length)});
            if (grabbed.part == Part::stretch) lines.push_back({TR("Speed"), speed(now.speed)});
            if (grabbed.rules.file && grabbed.part == Part::start) lines.push_back({TRC("file", "From"), timeSaid(now.in)});
            if (grabbed.rounds.every > 0.) {
                char times[24];
                std::snprintf(times, sizeof times, "%.2f", arrange::timesRound(now.length, now.speed, grabbed.rules.plays));
                // Translators: the number has decimals: 2.50 times.
                goes.push_back(TRF("Its file plays {number} times.", {"number", times}));
            }
            if (stage && grabbed.index < d.sections.size() && (d.sections[grabbed.index].speed != 1.f || !d.sections[grabbed.index].curve.empty()))
                // Translators: before a time: how long the stage takes at its speed.
                lines.push_back({TR("Plays in"), timedrag::timeText(std::round(playedLength(d.sections[grabbed.index]) * 100.f) / 100., {})});
        }
        if (grabbed.lane != grabbed.role && grabbed.lane >= 0 && static_cast<std::size_t>(grabbed.lane) < d.roles.size())
            goes.push_back(grabbed.lowest != grabbed.highest ? std::string(TR("They go to other characters.")) : TRF("Goes to {name}.", {"name", d.roles[static_cast<std::size_t>(grabbed.lane)].name}));
    }
    // Held back by a block that goes along: which, or it would seem stuck.
    const auto& with = grabbed.with();
    const bool least = with.plan.least == with.least && landed.change <= 0. && grabbed.drag.room(false) <= 0.;
    const bool most = with.plan.most == with.most && landed.change >= 0. && grabbed.drag.room(true) <= 0.;
    if (const auto stop = least ? with.plan.stopsBack : most ? with.plan.stopsOn : Selected{}; stop.kind != Kind::none)
        goes.push_back(TRF("It goes no further: {block} can be no shorter.", {"block", nameOf(d, stop.kind, stop.index)}));
    if (grabbed.ripple) goes.push_back(TR("All that follows goes along."));
    else if (stage && !along.empty())
        goes.push_back(TRNF(along.size(), "{block} goes along with it.", "The {count} blocks that begin or end here go along with it.",
                            {"block", nameOf(d, along[0].from.what.kind, along[0].from.what.index)}, {"count", along.size()}));
    // Translators: before a time: how far it has been moved.
    lines.push_back({TR("Moved"), timedrag::timeText(moved, unit, true)});
    std::string met;
    if (grabbed.drag.fine()) met = TR("Fine: a tenth of the speed, no snapping");
    else if (landed.by == timedrag::Caught::target) met = landed.name;
    else if (landed.by == timedrag::Caught::beat) met = TR("Meets a beat.");
    else if (landed.by == timedrag::Caught::round) met = TR("Its file has just come round.");
    else if (landed.by == timedrag::Caught::home) met = TR("At the same time as before.");
    const bool more = grabbed.follows && !grabbed.ripple, finer = !grabbed.drag.fine();
    std::string keys;
    if (more) (keys += TR("Shift: with all that follows.")) += "  ";
    if (finer) (keys += TR("Alt: finer, no snapping.")) += "  ";
    keys += TR("Right-click: put it back.");

    const float tall = ImGui::GetTextLineHeight() + 2.f * scale, pad = 9.f * scale;
    float labels = 0.f, wide = 0.f;
    for (const auto& line : lines) labels = (std::max)(labels, ImGui::CalcTextSize(line.label).x);
    for (const auto& line : lines) wide = (std::max)(wide, labels + 12.f * scale + ImGui::CalcTextSize(line.value.c_str()).x);
    for (const auto* text : {title.c_str(), met.c_str(), keys.c_str()}) wide = (std::max)(wide, ImGui::CalcTextSize(text).x);
    for (const auto& text : goes) wide = (std::max)(wide, ImGui::CalcTextSize(text.c_str()).x);
    // A long name is cut off rather than let the panel grow over the lanes.
    wide = (std::min)(wide, (std::max)(380.f * scale, ImGui::CalcTextSize(keys.c_str()).x));
    const float height = pad * 2.f + tall * static_cast<float>(lines.size() + 2 + goes.size() + (met.empty() ? 0 : 1));
    // Above the pointer, clear of the lane it is on; on the other side of it where the screen ends.
    const auto& io = ImGui::GetIO();
    ImVec2 at{io.MousePos.x + 16.f * scale, io.MousePos.y - height - 18.f * scale};
    if (at.x + wide + pad * 2.f > io.DisplaySize.x - 4.f) at.x = io.MousePos.x - wide - pad * 2.f - 16.f * scale;
    at.x = (std::max)(4.f, (std::min)(at.x, io.DisplaySize.x - wide - pad * 2.f - 4.f));
    if (at.y < 4.f) at.y = (std::min)(io.MousePos.y + 26.f * scale, io.DisplaySize.y - height - 4.f);
    auto* draw = ImGui::GetForegroundDrawList();
    const ImVec2 corner{at.x + wide + pad * 2.f, at.y + height};
    draw->AddRectFilled(at, corner, IM_COL32(44, 12, 52, 244), 8.f * scale);
    draw->AddRect(at, corner, landed.caught ? playColour : IM_COL32(206, 172, 212, 160), 8.f * scale, 0, 1.4f * scale);
    draw->PushClipRect(at, {corner.x - pad * .5f, corner.y}, true);
    float y = at.y + pad;
    const auto text = [&](float x, ImU32 colour, const char* what) { draw->AddText({x, y}, colour, what); };
    text(at.x + pad, labelColour, title.c_str());
    y += tall;
    for (const auto& line : lines) {
        text(at.x + pad, quietColour, line.label);
        text(at.x + pad + labels + 12.f * scale, labelColour, line.value.c_str());
        y += tall;
    }
    for (const auto& one : goes) {
        text(at.x + pad, labelColour, one.c_str());
        y += tall;
    }
    if (!met.empty()) {
        text(at.x + pad, playColour, met.c_str());
        y += tall;
    }
    text(at.x + pad, quietColour, keys.c_str());
    draw->PopClipRect();
}

// ---- Numbers ----------------------------------------------------------------------------------------------------------

// After a slider: when it reads again what it read as the mouse took it, it is that number again, to the last digit.
// Without this a click on its knob would round what an import had set finer.
bool unrounded(bool changed, float& value, float was, const char* format) {
    static ImGuiID item = 0;
    static float from = 0.f;
    const auto id = ImGui::GetItemID();
    if (ImGui::IsItemActivated()) {
        item = id;
        from = was;
    }
    if (!changed || item != id || ImGui::TempInputIsActive(id)) return changed;
    char now[64], then[64];
    std::snprintf(now, sizeof now, format, value);
    std::snprintf(then, sizeof then, format, from);
    if (std::strcmp(now, then) == 0) value = from;
    return value != was;
}

// A number to drag or to type. Dragged, it is counted from where it was pressed, as a block is: Alt is a tenth of the
// speed and Shift ten times it, past a limit and back it is at the limit no longer than the pointer is past it, and back
// where it began it is what it was to the last digit. (Dear ImGui's own counts from frame to frame, and Alt a hundredth.)
// `finer` is the format while it goes finely, for one that has more digits then.
template<class T> bool number(const char* id, T& value, float speed, T low, T high, const char* format, const char* finer = nullptr) {
    constexpr bool whole = std::is_integral_v<T>;
    static ImGuiID pressed = 0;
    static double from = 0., gone = 0.;  // what it was then, and how far the pointer has gone since, in its pixels
    static bool fine = false;
    static float rest = 0.f;             // where the pointer was when Alt was last held
    auto& g = *ImGui::GetCurrentContext();
    const auto item = ImGui::GetID(id);
    const T was = value;
    ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp;
    if (g.ActiveId == item && pressed == item && g.ActiveIdSource == ImGuiInputSource_Mouse && !ImGui::TempInputIsActive(item)) {
        // Fine starts from what it reads, and stays till the pointer moves on: Alt let go a moment before the button
        // must not put it back on a whole step. As on the timeline (timedrag::Drag).
        if (g.IO.KeyAlt) {
            if (!fine) gone = (static_cast<double>(value) - from) / speed;
            fine = true;
            rest = g.IO.MousePos.x;
        } else if (fine && ImGui::IsMousePosValid() && std::abs(g.IO.MousePos.x - rest) > 4.f * studio().scale) fine = false;
        if (fine && finer) format = finer;
        const float went = g.IO.MouseDown[0] ? g.IO.MouseDelta.x : 0.f;
        gone += went * (fine ? .1 : 1.) * (g.IO.KeyShift ? 10. : 1.);
        // Only the pointer changes it: pressing or letting go of a key does not.
        if (went != 0.f && ImGui::IsMouseDragPastThreshold(0, g.IO.MouseDragThreshold * .5f)) {
            const double by = whole ? 1. : std::pow(10., ImParseFormatPrecision(format, 3)), to = std::round((from + gone * speed) * by);
            value = static_cast<T>(to == std::round(from * by) ? from : std::clamp(to / by, static_cast<double>(low), static_cast<double>(high)));
        }
        // Nothing left for Dear ImGui to add, and nothing for it to round.
        speed = 1e-20f;
        flags |= ImGuiSliderFlags_NoRoundToFormat;
    }
    if constexpr (whole) ImGui::DragInt(id, &value, speed, low, high, format, flags);
    else ImGui::DragFloat(id, &value, speed, low, high, format, flags);
    if (ImGui::IsItemActivated()) {
        pressed = item;
        from = static_cast<double>(was);
        gone = 0.;
        fine = false;
    }
    if (value != was) ImGui::MarkItemEdited(item);
    return value != was;
}

// A time, shown and typed as times show, and stored in seconds. Dragged, it goes in the same steps as a block does.
bool timeNumber(const char* id, float& seconds, float low, float high) {
    const auto unit = prefs().unit;
    const auto item = ImGui::GetID(id);
    const int plain = unit.frames > 0 ? 0 : 2;
    const bool dragged = ImGui::GetActiveID() == item && !ImGui::TempInputIsActive(item) && ImGui::IsMouseDragging(0, ImGui::GetIO().MouseDragThreshold * .5f);
    char format[16], finer[16];
    std::snprintf(format, sizeof format, "%%.%df %s", dragged ? plain : timedrag::decimalsFor(seconds, unit), unit.frames > 0 ? "f" : "s");
    std::snprintf(finer, sizeof finer, "%%.%df %s", plain + 1, unit.frames > 0 ? "f" : "s");
    if (unit.frames <= 0) return number(id, seconds, .01f, low, high, format, finer);
    const float by = static_cast<float>(unit.frames);
    float shown = seconds * by;
    if (!number(id, shown, .01f * by, low * by, high * by, format, finer)) return false;
    seconds = shown / by;
    return true;
}

// Items laid out left to right, onto a new line when the next would run past the right edge: rows that fit a window
// of any width, at any interface size.
struct Flow {
    bool fresh = true;  // the next item starts a line of its own
    // Before an item `width` wide.
    void place(float width) {
        if (fresh) {
            fresh = false;
            return;
        }
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right) ImGui::SameLine();
    }
    // The next item starts a new line.
    void line() { fresh = true; }
};

void addMenu(Flow& flow) {
    auto& s = studio();
    const auto item = [&] { return library::Item{s.chosen, s.draft}; };
    const float at = playhead();
    // Translators: + Animation and the like are buttons in a row: each adds one of these to the timeline.
    flow.place(skin::buttonWidth(TRL("+ Animation")));
    if (skin::button(TRL("+ Animation"))) {
        const int role = static_cast<int>(pickedRole());
        pickFiles(TRW("Add an animation").c_str(), TRW("Animations (FBX, GLB, glTF, VMD, VPD, Skyrim HKX)").c_str(), L"*.fbx;*.glb;*.gltf;*.vmd;*.vpd;*.hkx", false, [=](auto files) {
            if (files.empty() || studio().chosen.empty()) return;
            auto& now = studio();
            now.save();
            now.start(TR_SAY("Importing {name}", {"name", mmdName(files[0], true)}),
                [item = library::Item{now.chosen, now.draft}, file = files[0], role, at] { return library::addAnimation(item, file, role, at); });
        });
    }
    tip(TR("Added at the playhead, to the selected character."));
    flow.place(skin::buttonWidth(TRL("+ Game clip")));
    if (skin::button(TRL("+ Game clip"))) ImGui::OpenPopup("clips");
    if (ImGui::BeginPopup("clips")) {
        ImGui::SetNextItemWidth(420.f * s.scale);
        inputText("##find", clipSearch, TR("Search the game's own animations, such as: phw dance"));
        if (clipSearch != clipSearched && clipSearch.size() > 2) {
            clipSearched = clipSearch;
            clipResults = stage::findGameClips(clipSearch, 200);
        }
        if (ImGui::BeginChild("results", {420.f * s.scale, 260.f * s.scale}, ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened))
            for (const auto& path : clipResults) {
                const auto name = path.substr(path.rfind('/') + 1);
                if (ImGui::Selectable((name + "##" + path).c_str()) && !s.busy()) {
                    s.save();
                    s.start(TR_SAY("Adding {name}", {"name", name}), [it = item(), path, role = static_cast<int>(pickedRole()), at] { return library::addGameClip(it, path, role, at); });
                    ImGui::CloseCurrentPopup();
                }
            }
        ImGui::EndChild();
        ImGui::EndPopup();
    }
    flow.place(skin::buttonWidth(TRL("+ Sound")));
    if (skin::button(TRL("+ Sound")))
        pickFiles(TRW("Add a sound").c_str(), TRW("Sounds (WAV, MP3, M4A, AAC, WMA, FLAC, and Skyrim's XWM and FUZ)").c_str(), sound::pickFilter, false, [=](auto files) {
            if (files.empty() || studio().chosen.empty()) return;
            auto& now = studio();
            now.save();
            now.start(TR_SAY("Adding {name}", {"name", files[0].filename().u8string()}),
                [item = library::Item{now.chosen, now.draft}, file = files[0], at] { return library::addSound(item, file, at); });
        });
    flow.place(skin::buttonWidth(TRL("+ Action")));
    if (skin::button(TRL("+ Action"))) {
        step.begin();
        Event event;
        event.role = static_cast<int>(pickedRole());
        event.time = at;
        event.action = "part.hide";
        event.label = "Action";
        s.draft.events.push_back(event);
        select(Kind::event, s.draft.events.size() - 1);
        s.changed();
    }
    tip(TR("Change an outfit, hide a part, or anything another mod offers, at the playhead."));
    flow.place(skin::buttonWidth(TRL("+ Expression")));
    if (skin::button(TRL("+ Expression"))) {
        step.begin();
        Expression face;
        face.role = static_cast<int>(pickedRole());
        face.start = at;
        face.length = 2.f;
        s.draft.expressions.push_back(face);
        select(Kind::face, s.draft.expressions.size() - 1);
        s.changed();
    }
    tip(TR("A face for the selected character at the playhead: smiling, angry, eyes closed, mouth open... at a strength, fading in "
           "and out. Expressions that overlap add together."));
    flow.place(skin::buttonWidth(TRL("+ Section")));
    if (skin::button(TRL("+ Section"))) {
        step.begin();
        auto& sections = s.draft.sections;
        const float end = (std::max)(s.draft.duration(), .2f);
        if (sections.empty()) {
            // The playhead divides the scene; at the very start or end the whole scene is one section.
            if (at > .1f && at < end - .1f) sections.push_back({"Section 1", 0.f, at});
            sections.push_back({"Section " + std::to_string(sections.size() + 1), sections.empty() ? 0.f : at, end});
        } else {
            const auto inside = std::find_if(sections.begin(), sections.end(), [&](const Section& x) { return at > x.start + .1f && at < x.end - .1f; });
            if (inside != sections.end()) {
                auto second = *inside;
                second.start = at;
                second.mode = Section::Mode::once;
                second.name = "Section " + std::to_string(sections.size() + 1);
                inside->end = at;
                sections.insert(inside + 1, second);
            } else sections.push_back({"Section " + std::to_string(sections.size() + 1), sections.back().end, sections.back().end + 4.f});
        }
        s.changed();
    }
    tip(TR("Splits the timeline at the playhead. A section can loop or hold until its button is pressed."));
    flow.place(skin::buttonWidth(TRL("+ Shot")));
    if (skin::button(TRL("+ Shot"))) {
        step.begin();
        Shot shot;
        std::array<float, 3> eye{}, forward{}, up{};
        const bool here = s.scene.open && camera::view(eye, forward, up) && stage::shotFromView(eye, forward, shot);
        shot.name = "Shot " + std::to_string(s.draft.shots.size() + 1);
        shot.start = at;
        shot.length = 4.f;
        s.draft.shots.push_back(shot);
        select(Kind::shot, s.draft.shots.size() - 1);
        s.changed();
        s.say(here ? TR_MARK("The shot stands where the camera is, looking at who is in front of it.")
                   : TR_MARK("The shot stands in front of the first character. Play the scene, fly the camera, and press Stand here to move it."));
    }
    tip(TR("A camera placed in the scene at the playhead, standing where the free camera is now and looking at whoever is in front "
           "of it. It can stand still, or follow someone and keep them in view, and cut or glide in."));
    flow.place(skin::buttonWidth(TRL("+ Object")));
    if (skin::button(TRL("+ Object"))) {
        step.begin();
        Attachment a;
        a.role = a.other = static_cast<int>(pickedRole());
        a.start = at;
        a.length = 3.f;
        s.draft.attachments.push_back(a);
        select(Kind::object, s.draft.attachments.size() - 1);
        s.changed();
    }
    tip(TR("Something the character carries - the sword on the hip, the shield on the back, what a hand holds - put in a hand or "
           "on any part of them or of someone else, from the playhead: a sword drawn, a shield taken up, a weapon handed over. "
           "It starts as the sword on their left hip going to their right hand."));
    flow.place(skin::buttonWidth(TRL("+ Effect")));
    if (skin::button(TRL("+ Effect"))) ImGui::OpenPopup("effects");
    tip(TR("Something done to the whole picture from the playhead: a fade to black or white and back, a flash, colour drained or "
           "heightened, a tint, a blur, the focus held on a part of someone, film bars. F.A.P.S's own windows stay as they are."));
    if (ImGui::BeginPopup("effects")) {
        for (const auto& preset : effectPresets())
            if (ImGui::Selectable(lang::label(preset.name))) {
                step.begin();
                Effect e = preset.effect;
                e.start = at;
                e.role = static_cast<int>(pickedRole());
                s.draft.effects.push_back(e);
                select(Kind::effect, s.draft.effects.size() - 1);
                s.changed();
            }
        ImGui::EndPopup();
    }
    flow.place(skin::buttonWidth(TRL("+ Lock")));
    if (skin::button(TRL("+ Lock"))) {
        step.begin();
        Lock lock;
        lock.role = static_cast<int>(pickedRole());
        lock.other = s.draft.roles.size() > 1 ? (lock.role == 0 ? 1 : 0) : lock.role;
        if (lock.other == lock.role) lock.otherPart = "hips";
        lock.start = at;
        lock.length = 2.f;
        s.draft.locks.push_back(lock);
        select(Kind::lock, s.draft.locks.size() - 1);
        s.changed();
    }
    tip(TR("Holds two body parts together at the playhead: a hand on a wrist, two palms, a hand on a hip. It fits every body."));
    flow.place(skin::buttonWidth(TRL("Find holds")));
    ImGui::BeginDisabled(s.draft.roles.size() < 2);
    if (skin::button(TRL("Find holds"))) {
        stage::Motions motions;
        motions.folder(s.chosen);
        auto found = findHolds(s.draft, [&](const std::string& name) { return motions.get(name); });
        std::size_t added = 0;
        step.begin();
        for (auto& lock : found) {
            const bool known = std::any_of(s.draft.locks.begin(), s.draft.locks.end(), [&](const Lock& l) {
                return l.role == lock.role && l.part == lock.part && l.other == lock.other && l.otherPart == lock.otherPart &&
                       l.start < lock.start + lock.length && lock.start < l.start + l.length;
            });
            if (known) continue;
            s.draft.locks.push_back(std::move(lock));
            ++added;
        }
        if (added) s.changed();
        s.say(added ? TRN_SAY(added, "Found {count} hold.", "Found {count} holds.", {"count", added}) : std::string(TR_MARK("No holds found that are not locked already.")));
    }
    ImGui::EndDisabled();
    tip(TR("Looks through the animations for hands and feet that rest on a partner, and locks each one, so it holds whatever the bodies."));
    ImGui::BeginDisabled(s.draft.roles.size() >= 8);
    flow.place(skin::buttonWidth(TRL("+ Character")));
    if (skin::button(TRL("+ Character"))) {
        step.begin();
        s.draft.roles.push_back({"Character " + std::to_string(s.draft.roles.size() + 1), .8f * s.draft.roles.size()});
        select(Kind::role, s.draft.roles.size() - 1);
        s.changed();
        s.fillCast();
    }
    ImGui::EndDisabled();
}

// A body part as it is read (core/spots.h), and the same for a list's item, "##..." behind it or not.
const char* spotShown(int spot) { return lang::trc("body part", spotInfo(spot).label); }
const char* spotLabel(int spot) { return lang::labelc("body part", spotInfo(spot).label); }
// What a carrying bone or spot is called, as a place on someone.
std::string partLabel(const std::string& id) {
    if (const int carry = carryIndex(id); carry >= 0) return lang::tr(carryInfo(carry).label);
    if (const int spot = spotIndex(id); spot >= 0) return spotShown(spot);
    return id;
}
std::string describeAttachment(const Pack& d, const Attachment& a) {
    const auto name = [&](int role) { return role >= 0 && role < static_cast<int>(d.roles.size()) ? d.roles[static_cast<std::size_t>(role)].name : std::string("?"); };
    // Translators: something carried, and where it is put: "Kliff: Left hip (the right hand's) to their Right hand's grip". Both
    // places read as in their lists. The second is for somebody else's: "Kliff: Upper back to Lyselia's Left hand's grip".
    if (a.other == a.role) return TRF("{name}: {object} to their {place}", {"name", name(a.role)}, {"object", partLabel(a.object)}, {"place", partLabel(a.to)});
    return TRF("{name}: {object} to {other}'s {place}", {"name", name(a.role)}, {"object", partLabel(a.object)}, {"other", name(a.other)}, {"place", partLabel(a.to)});
}

// What the pack on show is filed by: its place on the player's shelf (packKey).
std::string shelfKey() {
    library::Item item;
    item.folder = studio().chosen;
    item.pack.id = studio().draft.id;
    return packKey(item);
}

// The player's own rules for somebody else's pack are kept by the place and the name of the part each is for (core/cast.h).
// When a part has come or gone, `was` being the pack before, each stays with its own part: left where they are, the one on
// a part that is gone would pass to the part that has its place. It is kept here, for when Undo brings that part back.
struct Lost {
    std::filesystem::path pack;
    std::string part;
    RoleRule rule;
};
std::vector<Lost> lostRules;
void rulesFollow(const Pack& was) {
    auto& s = studio();
    auto& d = s.draft;
    const auto from = packFrom(s.chosen);
    const bool fewer = was.roles.size() == d.roles.size() + 1;
    if (from == cast::From::player || (!fewer && was.roles.size() + 1 != d.roles.size()) || !panelShelf()) return;
    auto& shelf = *panelShelf();
    const auto key = shelfKey();
    // The first that is not in both is the one that has come or gone.
    const auto& more = fewer ? was.roles : d.roles;
    const auto& less = fewer ? d.roles : was.roles;
    std::size_t at = 0;
    while (at < less.size() && more[at].name == less[at].name && more[at].x == less[at].x && more[at].z == less[at].z && more[at].yaw == less[at].yaw) ++at;
    const auto parts = cast::partsFor(cast::partsOf(was), key, shelf, from);
    bool changed = false;
    for (std::size_t i = 0; i < parts.size(); ++i) if (parts[i].changed) changed |= cast::resetRule(was, key, shelf, i);
    std::string why;
    auto pack = d;  // which this leaves as it is, not being the player's
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (!parts[i].changed) continue;
        if (fewer && i == at) lostRules.push_back({s.chosen, parts[i].name, parts[i].rule});
        else cast::setRule(pack, key, shelf, from, fewer ? i - (i > at) : i + (i >= at), parts[i].rule, why);
    }
    if (!fewer)
        for (std::size_t i = lostRules.size(); i-- > 0;)
            if (lostRules[i].pack == s.chosen && lostRules[i].part == d.roles[at].name) {
                changed |= cast::setRule(pack, key, shelf, from, at, lostRules[i].rule, why) == cast::Kept::onShelf;
                lostRules.erase(lostRules.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
    if (changed) shelfChanged(key);
}

// The selection taken away: every block of it, or the stage or the character it is.
void removeSelected() {
    auto& s = studio();
    auto& d = s.draft;
    if (blocksSelected()) {
        step.begin();
        edits::remove(d, selection);
        select(Kind::none);
        s.changed();
        return;
    }
    const auto erase = [&](auto& list) {
        if (chosen.index >= list.size()) return;
        step.begin();
        const auto was = s.draft;
        list.erase(list.begin() + static_cast<std::ptrdiff_t>(chosen.index));
        if (chosen.kind == Kind::section)
            for (auto& event : d.events) {
                if (event.section == static_cast<int>(chosen.index)) event.section = -1;
                else if (event.section > static_cast<int>(chosen.index)) --event.section;
            }
        if (chosen.kind == Kind::role) {
            const int gone = static_cast<int>(chosen.index);
            d.locks.erase(std::remove_if(d.locks.begin(), d.locks.end(), [&](const Lock& l) { return l.role == gone || l.other == gone; }), d.locks.end());
            for (auto& l : d.locks) {
                if (l.role > gone) --l.role;
                if (l.other > gone) --l.other;
            }
            d.clips.erase(std::remove_if(d.clips.begin(), d.clips.end(), [&](const Clip& c) { return c.role == gone; }), d.clips.end());
            d.events.erase(std::remove_if(d.events.begin(), d.events.end(), [&](const Event& e) { return e.role == gone; }), d.events.end());
            d.expressions.erase(std::remove_if(d.expressions.begin(), d.expressions.end(), [&](const Expression& e) { return e.role == gone; }),
                                d.expressions.end());
            for (auto& c : d.clips) if (c.role > gone) --c.role;
            for (auto& e : d.events) if (e.role > gone) --e.role;
            for (auto& e : d.expressions) if (e.role > gone) --e.role;
            for (auto& c : d.cameras) if (c.role >= gone && c.role > 0) --c.role;
            d.attachments.erase(std::remove_if(d.attachments.begin(), d.attachments.end(),
                                               [&](const Attachment& a) { return a.role == gone || a.other == gone; }),
                                d.attachments.end());
            for (auto& a : d.attachments) {
                if (a.role > gone) --a.role;
                if (a.other > gone) --a.other;
            }
            // A focus on the character who went falls on the first.
            for (auto& e : d.effects) {
                if (e.role == gone) e.role = 0;
                else if (e.role > gone) --e.role;
            }
            // A shot on the character who went stands where it was in the scene's own terms: fixed, at the first's place.
            for (auto& shot : d.shots)
                for (auto* point : {&shot.eye, &shot.target}) {
                    if (point->role == gone) point->role = -1;
                    else if (point->role > gone) --point->role;
                }
            castWithout(chosen.index);
        }
        select(Kind::none);
        s.changed();
        rulesFollow(was);
    };
    if (chosen.kind == Kind::section) erase(d.sections);
    else if (chosen.kind == Kind::role && d.roles.size() > 1) erase(d.roles);
}

// ---- Copied, pasted, split and nudged ---------------------------------------------------------------------------------

// The blocks copied last, and the pack they are from: kept while another pack is opened, to be pasted there.
struct Clipboard {
    edits::Piece piece;
    std::filesystem::path folder;
} clipboard;
// Blocks on their way into a pack they are not from: the files they play are copied first, away from the window.
struct Bringing {
    std::future<edits::Brought> files;
    edits::Piece piece;
    std::filesystem::path to;
    double at = 0.;
    int picked = -1;
} bringing;

// The playhead, as a pack keeps times.
double playheadKept() { return std::round(static_cast<double>(playhead()) * 1e4) / 1e4; }

void copySelected() {
    auto& s = studio();
    auto piece = blocksSelected() ? edits::copied(s.draft, selection) : edits::Piece{};
    if (!piece.count) return s.say(TR_MARK("Select the blocks to copy first."), true);
    s.say(TRN_SAY(piece.count, "Copied {count} block. Paste puts it at the playhead.", "Copied {count} blocks. Paste puts them at the playhead.", {"count", piece.count}));
    clipboard = {std::move(piece), s.chosen};
}
// Into the pack on show, with the first of them at `at`. Nothing is put in unless all of it can be.
void putIn(const edits::Piece& piece, double at, const std::vector<int>& whom, std::string why = {}) {
    auto& s = studio();
    auto after = s.draft;
    auto added = edits::paste(after, piece, at, whom, why);
    if (added.empty()) {
        if (!why.empty()) s.say(why, true);
        return;
    }
    step.begin();
    s.draft = std::move(after);
    selectAll(std::move(added));
    s.changed();
    lookAtMoment(at);
}
// Whom the blocks go to: when all of them are one character's, the character that is selected.
int pastedTo() { return chosen.kind == Kind::role ? static_cast<int>(chosen.index) : -1; }
void pasteCopied() {
    auto& s = studio();
    if (!clipboard.piece.count) return s.say(TR_MARK("Nothing is copied yet. Select some blocks and copy them first."), true);
    if (bringing.files.valid()) return s.say(TR_MARK("The blocks pasted before these are still on their way."), true);
    const double at = playheadKept();
    std::string why;
    const auto whom = edits::rolesFor(s.draft, clipboard.piece.blocks, pastedTo(), why);
    const auto& blocks = clipboard.piece.blocks;
    if (whom.empty()) return s.say(why, true);
    if (clipboard.folder == s.chosen || (blocks.clips.empty() && blocks.sounds.empty() && blocks.cameras.empty())) return putIn(clipboard.piece, at, whom);
    // What the pack could not hold is not fetched for it.
    auto trial = s.draft;
    if (edits::paste(trial, clipboard.piece, at, whom, why).empty()) return s.say(why, true);
    bringing = {std::async(std::launch::async, [from = clipboard.folder, to = s.chosen, blocks] { return edits::bring(from, to, blocks); }), clipboard.piece, s.chosen, at, pastedTo()};
    s.say(TR_MARK("Copying what the blocks play into this pack..."));
}
// Once their files are there, every frame. Another pack may have been opened, or this one changed, meanwhile.
void bringIn() {
    auto& s = studio();
    if (!bringing.files.valid() || bringing.files.wait_for(std::chrono::seconds(0)) != std::future_status::ready || grabbed.on || step.open()) return;
    auto brought = bringing.files.get();
    if (!brought.why.empty()) return s.say(brought.why, true);
    std::string why;
    const auto whom = edits::rolesFor(s.draft, bringing.piece.blocks, bringing.picked, why);
    if (bringing.to != s.chosen || whom.empty()) {
        edits::takeBack(brought);
        return s.say(bringing.to != s.chosen ? TR_MARK("The blocks were not pasted, as another pack was opened meanwhile.") : why, true);
    }
    edits::rename(bringing.piece.blocks, brought);
    const auto had = s.undo.size();
    putIn(bringing.piece, bringing.at, whom);
    if (!step.open() && s.undo.size() == had) edits::takeBack(brought);
    else s.say(TRN_SAY(bringing.piece.count, "Pasted {count} block, with what it plays.", "Pasted {count} blocks, with what they play.", {"count", bringing.piece.count}));
}
// The same again right after them.
void duplicateSelected() {
    auto& s = studio();
    const auto piece = blocksSelected() ? edits::copied(s.draft, selection) : edits::Piece{};
    if (!piece.count) return s.say(TR_MARK("Select the blocks to duplicate first."), true);
    std::vector<int> same;
    for (std::size_t i = 0; i < s.draft.roles.size(); ++i) same.push_back(static_cast<int>(i));
    putIn(piece, piece.from + edits::after(piece), same);
}
bool canSplit() {
    const double at = playheadKept();
    return std::any_of(selection.begin(), selection.end(), [&](const Selected& one) { return edits::cuts(studio().draft, one, at); });
}
void splitSelected() {
    auto& s = studio();
    if (!blocksSelected()) return s.say(TR_MARK("Select the blocks to split first."), true);
    if (!canSplit()) return s.say(TR_MARK("Move the playhead to where a selected block is to be split. Actions and cues cannot be."), true);
    std::string why;
    const double at = playheadKept();
    const bool loses = std::any_of(selection.begin(), selection.end(), [&](const Selected& one) { return edits::losesLoopBlend(s.draft, one, at); });
    auto after = s.draft;
    auto later = edits::split(after, selection, at, fileOf, why);
    if (later.empty()) return s.say(why, true);
    step.begin();
    s.draft = std::move(after);
    selectAll(std::move(later));
    s.changed();
    if (loses) s.say(TR_MARK("Split. A Loop blend needs one animation all the way across what loops, so the pose may now jump each time it goes round. Undo joins the halves again."));
}
// Every block that begins in a stage, or that is a character's.
void selectBlocksOf(Selected what) {
    const auto& d = studio().draft;
    std::vector<Selected> these;
    for (const auto& block : edits::blocksOf(d)) {
        if (what.kind == Kind::section) {
            const auto& stage = d.sections[what.index];
            // An action that waits for a stage's button is at that stage's end, and is its own.
            const bool in = block.fixed ? d.events[block.what.index].section == static_cast<int>(what.index) : block.times.start >= stage.start - edits::touching && block.times.start < stage.end - edits::touching;
            if (in) these.push_back(block.what);
        } else if (block.role == static_cast<int>(what.index)) these.push_back(block.what);
    }
    if (these.empty()) return studio().say(TR_MARK("There are no blocks here to select."), true);
    selectAll(std::move(these));
}
// Undo and Redo. Where a list has grown or shrunk with it, the places in it no longer mean what was selected.
void goBack(bool forward) {
    auto& s = studio();
    std::vector<std::size_t> before, after;
    const auto count = [&](std::vector<std::size_t>& sizes) {
        for (const auto kind : edits::blockKinds) sizes.push_back(edits::countOf(s.draft, kind));
        sizes.push_back(s.draft.sections.size());
        sizes.push_back(s.draft.roles.size());
    };
    count(before);
    const auto was = s.draft;
    s.back(forward);
    count(after);
    if (before != after) select(Kind::none);
    rulesFollow(was);
}
// The selected blocks moved a step by an arrow key: `way` 1 later, -1 earlier. The first of them lands on a step, and
// the others keep their distance. As in a drag they are placed from how they were when the key went down, each time it
// repeats: a held key is many small steps, and rounding every one of them would let the blocks drift apart.
struct Nudging {
    bool on = false;                 // an arrow is held, and moves them
    edits::Plan plan;                // the blocks as it went down,
    double first = 0., change = 0.;  // where the first of them began, how far they have gone since,
    std::vector<edits::Block> put;   // and where that has put them
} nudging;
void nudge(int way) {
    auto& s = studio();
    const auto& io = ImGui::GetIO();
    const auto there = [&](const edits::Block& put) {
        edits::Block now;
        return edits::blockOf(s.draft, put.what, now) && now.times == put.times && now.role == put.role;
    };
    if (nudging.put.empty() || !std::all_of(nudging.put.begin(), nudging.put.end(), there)) {
        nudging.plan = edits::together(s.draft, selection);
        nudging.first = timedrag::lastSecond;
        nudging.change = 0.;
        nudging.put.clear();
        for (const auto& along : nudging.plan.blocks) nudging.first = (std::min)(nudging.first, static_cast<double>(along.from.times.start));
    }
    const auto& plan = nudging.plan;
    if (plan.blocks.empty()) return;
    const double to = edits::nudged(nudging.first + nudging.change, way, prefs().unit, io.KeyShift, io.KeyAlt);
    const double change = std::clamp(to - nudging.first, (std::min)(plan.least, 0.), (std::max)(plan.most, 0.));
    if (change == nudging.change) return;
    nudging.change = change;
    nudging.put.clear();
    for (const auto& along : plan.blocks) {
        nudging.put.push_back(edits::moved(along, change));
        edits::put(s.draft, nudging.put.back());
    }
    s.changed();
    lookAtMoment(nudging.first + change);
}

// How wide a list is to be, at 100%: as made, or as another language's words for its items need, with the arrow beside
// them. `item` gives what is read of each.
template<class Item> float roomFor(int count, const Item& item, float made) {
    if (lang::english()) return made;
    float widest = 0.f;
    for (int i = 0; i < count; ++i) widest = (std::max)(widest, ImGui::CalcTextSize(item(i), nullptr, true).x);
    return (std::max)(made, (widest + ImGui::GetStyle().FramePadding.x * 2.f + ImGui::GetFrameHeight()) / studio().scale);
}
template<int count> float roomFor(const char* const (&items)[count], float made) {
    return roomFor(count, [&](int i) { return lang::tr(items[i]); }, made);
}

// An edited value: one step of Undo from when it starts changing until its field is let go. Its fields flow along rows
// that wrap.
struct Edit {
    Flow& flow;
    bool changed = false;
    explicit Edit(Flow& rows) : flow(rows) {}
    // After a field: `was` is what it held before this frame, which is what Undo goes back to.
    template<class T> void watch(T& value, const T& was) {
        if (ImGui::IsItemActivated() || (value != was && !step.open())) {
            const T now = value;
            value = was;
            step.begin();
            value = now;
        }
        if (ImGui::IsItemActive()) step.hold();
    }
    // A label and its field, kept together: labels come first, so a row reads left to right. The label is the English one
    // (TR_MARK), here and in the fields below: the field's ID is made of it, and what is read is it translated. A blank at
    // its end tells two fields of one name apart. `context` is that of a TRC_MARK.
    std::string lead(const char* label, float width, const char* context = nullptr) {
        const float s = studio().scale, field = width * s, gap = 5.f * s;
        std::string words = label;
        if (!lang::english()) {
            while (!words.empty() && words.back() == ' ') words.pop_back();
            words = context ? lang::trc(context, words.c_str()) : lang::tr(words.c_str());
        }
        flow.place(ImGui::CalcTextSize(words.c_str(), nullptr, true).x + gap + field);
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", words.c_str());
        ImGui::SameLine(0.f, gap);
        ImGui::SetNextItemWidth(field);
        return std::string("##") + label;
    }
    void slider(const char* label, float& value, float low, float high, const char* format, const char* context = nullptr) {
        const auto id = lead(label, 140.f, context);
        const float was = value;
        changed |= unrounded(ImGui::SliderFloat(id.c_str(), &value, low, high, format), value, was, format);
        watch(value, was);
    }
    void drag(const char* label, float& value, float speed, float low, float high, const char* format, const char* context = nullptr) {
        const auto id = lead(label, 84.f, context);
        const float was = value;
        changed |= number(id.c_str(), value, speed, low, high, format);
        watch(value, was);
    }
    void time(const char* label, float& value, float low, float high, const char* context = nullptr) {
        const auto id = lead(label, 84.f, context);
        const float was = value;
        changed |= timeNumber(id.c_str(), value, low, high);
        watch(value, was);
    }
    void check(const char* english, bool& value, const char* help = nullptr) {
        const char* const label = lang::label(english);
        flow.place(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x);
        const bool was = value;
        if (ImGui::Checkbox(label, &value)) changed = true;
        watch(value, was);
        if (help) tip(help);
    }
    void text(const char* label, std::string& value, float width = 170.f, const char* hint = nullptr) {
        const auto id = lead(label, width);
        const auto was = value;
        changed |= inputText(id.c_str(), value, hint);
        watch(value, was);
    }
    // A note in the row.
    void note(const ImVec4& colour, const char* text) {
        flow.place(ImGui::CalcTextSize(text).x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(colour, "%s", text);
    }
    // A sentence on a row of its own, over several lines where the window is narrow.
    void tell(const ImVec4& colour, const std::string& text) {
        row();
        flow.place(0.f);
        ImGui::AlignTextToFramePadding();
        ImGui::PushTextWrapPos(0.f);
        ImGui::TextColored(colour, "%s", text.c_str());
        ImGui::PopTextWrapPos();
    }
    // The fields after this start a new row.
    void row() { flow.line(); }
};

// ---- The pack's tags ---------------------------------------------------------------------------------------------------

// A small rounded label in a row of controls, as the Play window draws a pack's tags. With a cross at its end when it can
// be taken away, and then true when that is pressed; else true when it is pressed itself. One too long for its row is cut
// as it is drawn, and says all of itself when the pointer rests on it.
bool chip(Edit& e, const char* id, const std::string& whole, bool faint, bool cross, const char* help, const char* crossHelp = nullptr) {
    const float s = studio().scale, height = ImGui::GetFrameHeight(), end = cross ? 22.f * s : 0.f, widest = 260.f * s;
    auto text = whole;
    if (ImGui::CalcTextSize(text.c_str()).x > widest) {
        const char* rest = text.c_str();
        ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), widest - ImGui::CalcTextSize("...").x, 0.f, text.c_str(), text.c_str() + text.size(), &rest);
        text = std::string(whole.c_str(), static_cast<std::size_t>(rest - text.c_str())) + "...";
    }
    const float width = ImGui::CalcTextSize(text.c_str()).x + (cross ? 16.f + 22.f : 20.f) * s;
    e.flow.place(width);
    const auto from = ImGui::GetCursorScreenPos();
    const ImVec2 to{from.x + width, from.y + height};
    ImGui::PushID(id);
    ImGui::BeginGroup();
    bool pressed = ImGui::InvisibleButton("label", {width - end, height}, ImGuiButtonFlags_EnableNav) && !cross;
    const auto lit = [] { return ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible); };
    const bool over = lit();
    tip(text == whole ? help : (whole + "\n" + help).c_str());
    bool overCross = false;
    if (cross) {
        ImGui::SameLine(0.f, 0.f);
        pressed = ImGui::InvisibleButton("cross", {end, height}, ImGuiButtonFlags_EnableNav);
        overCross = lit();
        tip(crossHelp);
    }
    ImGui::EndGroup();
    ImGui::PopID();
    auto* draw = ImGui::GetWindowDrawList();
    const auto ink = [](ImVec4 colour, float strength = 1.f) {
        colour.w *= strength;
        return ImGui::GetColorU32(colour);
    };
    const float strength = faint ? .5f : 1.f;
    draw->AddRectFilled(from, to, ink((over && !cross && !faint) || overCross ? skin::plum : skin::night), height * .5f);
    draw->AddRect(from, to, ink(skin::lavender, strength * .8f), height * .5f, 0, 1.2f * s);
    draw->AddText({from.x + 10.f * s, from.y + (height - ImGui::GetTextLineHeight()) * .5f}, ink(skin::cream, strength), text.c_str());
    if (cross) {
        const ImVec2 c{to.x - 13.f * s, (from.y + to.y) * .5f};
        const float arm = 3.6f * s;
        draw->AddLine({c.x - arm, c.y - arm}, {c.x + arm, c.y + arm}, ink(overCross ? skin::gold : skin::quiet), 1.6f * s);
        draw->AddLine({c.x - arm, c.y + arm}, {c.x + arm, c.y - arm}, ink(overCross ? skin::gold : skin::quiet), 1.6f * s);
    }
    return pressed;
}

// Something said or offered below what is being typed or chosen: where it first shows out of sight, the controls move up
// to it, the once, though over a few frames: the scroll bar it brings may move the rest about. After that they are the
// player's to scroll.
void bringUp(int& shown, bool has) {
    if (has && shown < 4 && ImGui::GetItemRectMax().y > ImGui::GetWindowPos().y + ImGui::GetWindowHeight()) ImGui::SetScrollHereY(1.f);
    shown = has ? (std::min)(shown + 1, 4) : 0;
}

// The question before a pack is said to be the player's own, as the library asks it: a pack's author may have locked who
// plays its parts, and one signed name stands for every pack that has it.
struct Claiming {
    bool open = false;
    std::filesystem::path pack;
    int others = 0;  // packs signed with the same name that count as the player's from then on
} claiming;
void claimPack() {
    const auto& s = studio();
    claiming = {true, s.chosen, 0};
    const auto* shelf = panelShelf();
    const auto key = shelfKey(), signature = tags::orderOf(s.draft.author);
    if (!shelf || signature.empty()) return;
    for (const auto& pack : libraryCatalogue().entries()) {
        cast::From from{};
        // One noted by itself, as the player's or as somebody else's, stays what it is.
        claiming.others += pack.key != key && pack.from != cast::From::player && !cast::noted(*shelf, pack.key, from) && tags::orderOf(pack.author) == signature;
    }
}
void claimPopup() {
    const auto& s = studio();
    if (claiming.open) ImGui::OpenPopup("whose pack");
    claiming.open = false;
    if (!ImGui::BeginPopup("whose pack")) return;
    keepOnScreen();
    if (claiming.pack != s.chosen) ImGui::CloseCurrentPopup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 380.f * s.scale);
    ImGui::TextUnformatted(TRF("Is \"{pack}\" your own pack?", {"pack", s.draft.name}).c_str());
    ImGui::TextColored(skin::quiet, TR("Say so for a pack you made or imported yourself. Rules you have set for who may play its parts are then written into the pack, and so "
                                       "are the tags and rules you give it from then on. They go with it when you share it, and a part its author locked is open to you."));
    if (packFrom(s.chosen) == cast::From::elsewhere) ImGui::TextColored(skin::gold, TR("As far as F.A.P.S can tell, someone else made it."));
    if (claiming.others) {
        const auto said = TRNF(claiming.others, "Another pack in your library is signed {author}. It counts as yours from then on too.",
                               "{count} other packs in your library are signed {author}. They count as yours from then on too.", {"count", claiming.others}, {"author", s.draft.author});
        ImGui::TextColored(skin::gold, "%s", said.c_str());
    }
    ImGui::PopTextWrapPos();
    const bool yes = skin::button(TRL("It is mine"), {0, 0}, skin::Candy::coral);
    ImGui::SameLine();
    if (skin::button(TRL("Cancel")) || yes) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    if (yes && claiming.pack == s.chosen) sayMine({s.chosen}, true);  // last: it may read the library again
}
// What is changed here stays with the player while the pack is not known to be theirs: said, with the way to change that.
void notYours(Edit& e, const char* said, std::function<void()>& then) {
    e.tell(skin::gold, said);
    e.flow.place(skin::buttonWidth(TRL("This pack is mine")));
    if (skin::button(TRL("This pack is mine"))) then = claimPack;
    tip(TR("For a pack you made or imported yourself. The tags and rules you give it are then written into it, and go with it when you share it."));
}

// What is typed for a pack's tags, and what is known of them already.
struct Tagging {
    std::filesystem::path pack;
    std::string typed, why;
    std::vector<std::string> authors;     // the pack's own, as last looked at,
    std::vector<tags::Word> authorWords;  // and the word each stands for
    std::vector<std::string> owns;        // the player's, kept on their shelf,
    std::vector<tags::Word> ownWords;     // likewise
    std::vector<tags::Word> worked;       // those F.A.P.S works out from the pack,
    double workedAt = -1.;                // looked at again now and then: the pack changes under them
    std::vector<tags::Word> inUse;        // those on the packs in the library, each once, to suggest,
    std::string suggestedFor;             // and what they were last looked through for,
    std::vector<tags::Word> suggested;    // with what was found
    int suggests = 0, says = 0;           // for how long that, or a word on what was typed, has shown (bringUp)
} tagging;
bool hasWord(const std::vector<tags::Word>& words, const std::string& key) {
    return std::any_of(words.begin(), words.end(), [&](const tags::Word& had) { return had.key == key; });
}

// Puts what was typed on the pack, with commas between several: into it when it is the player's own, else on their shelf,
// as in the library, where the pack is not changed. As it is typed: only what is compared goes through the vocabulary, so
// that "doggy" is not added beside "Doggystyle".
// A tag as the pack or the player has spelt it; one that is spelt as F.A.P.S's own list has it, in the player's language.
std::string tagShown(const std::string& tag, const tags::Word& word) { return tag == word.label ? tags::shownAs(word) : tag; }

void addTags(Edit& e, Pack& d, const std::string& typed, bool mine) {
    tagging.typed.clear();
    tagging.why.clear();
    auto now = d.tags;
    auto had = tagging.authorWords;
    const auto key = shelfKey();
    std::set<std::string> hidden;
    if (!mine) {
        if (!shelfReady() || !panelShelf()) return;
        had.insert(had.end(), tagging.ownWords.begin(), tagging.ownWords.end());
    }
    if (const auto* shelf = panelShelf())
        for (const auto& tag : tags::hiddenOf(*shelf, key)) hidden.insert(tags::word(tag).key);
    bool any = false, changed = false;
    for (const auto& one : parsePackTags(typed)) {
        const auto tag = tags::meant(one);
        const auto word = tags::word(tag);
        if (word.key.empty()) continue;
        any = true;
        if (hidden.count(word.key)) changed |= shelfReady() && tags::show(*panelShelf(), key, word.key);
        else if (hasWord(had, word.key)) tagging.why = TR_SAY("The pack has the tag \"{tag}\" already.", {"tag", tags::shownAs(word)});
        else if (hasWord(tagging.worked, word.key)) tagging.why = TR_SAY("F.A.P.S gives this pack the tag \"{tag}\" by itself.", {"tag", tags::shownAs(word)});
        else {
            had.push_back(word);
            if (mine) now.push_back(tag);
            else changed |= tags::add(*panelShelf(), key, tag, &tagging.why);
        }
    }
    if (!any) tagging.why = TR_MARK("Type a word for the tag. Several go in at once with commas between them.");
    if (changed) shelfChanged(key);
    if (now == d.tags) return;
    step.begin();
    d.tags = std::move(now);
    e.changed = true;
}

void tagControls(Edit& e, Pack& d, std::function<void()>& then) {
    auto& s = studio();
    if (tagging.pack != s.chosen) {
        tagging = {};
        tagging.pack = s.chosen;
    }
    const bool mine = packFrom(s.chosen) == cast::From::player;
    const auto key = shelfKey();
    if (tagging.workedAt < 0. || ImGui::GetTime() > tagging.workedAt + .5) {
        tagging.worked = tags::worked(d);
        tagging.workedAt = ImGui::GetTime();
    }
    if (tagging.authors != d.tags) {
        tagging.authors = d.tags;
        tagging.authorWords = tags::words(d.tags);
    }
    std::set<std::string> hidden;
    std::vector<std::string> owns;
    if (const auto* shelf = panelShelf()) {
        owns = tags::ownOf(*shelf, key);
        for (const auto& tag : tags::hiddenOf(*shelf, key)) hidden.insert(tags::word(tag).key);
    }
    if (tagging.owns != owns) {
        tagging.owns = std::move(owns);
        tagging.ownWords = tags::words(tagging.owns);
    }
    // The shelf's side of it, for one of the player's own tags or the author's.
    const auto onShelf = [&](const auto& change) {
        tagging.why.clear();
        if (shelfReady() && panelShelf() && change(*panelShelf())) shelfChanged(key);
    };
    e.row();
    e.note(ImGui::GetStyle().Colors[ImGuiCol_TextDisabled], TR("Tags"));
    std::size_t gone = d.tags.size();
    for (std::size_t i = 0; i < d.tags.size(); ++i) {
        const auto& word = tagging.authorWords[i];
        const bool away = hidden.count(word.key) != 0;
        const auto help = away                                          ? std::string(TR("One of the pack's own tags. You have hidden it: click it to have it back."))
                          : word.label == d.tags[i] || word.label.empty() ? std::string(TR("One of the pack's own tags. They go with it when you share it."))
                                                                          : TRF("One of the pack's own tags. The library shows it as \"{tag}\".", {"tag", tags::shownAs(word)});
        ImGui::PushID(static_cast<int>(i));
        if (chip(e, "tag", tagShown(d.tags[i], word), away, !away, help.c_str(), mine ? TR("Takes this tag off the pack.") : TR("Hides the author's tag, for you alone."))) {
            if (away) onShelf([&](shelf::Shelf& shelf) { return tags::show(shelf, key, word.key); });
            else if (mine) gone = i;
            else onShelf([&](shelf::Shelf& shelf) { return tags::takeOff(shelf, key, {word, tags::author | tags::own}, &tagging.why); });
        }
        ImGui::PopID();
    }
    for (std::size_t i = 0; i < tagging.worked.size(); ++i) {
        if (hasWord(tagging.authorWords, tagging.worked[i].key)) continue;
        ImGui::PushID(static_cast<int>(i));
        chip(e, "worked", tags::shownAs(tagging.worked[i]), true, false, TR("F.A.P.S works this one out from what is in the pack, and keeps it right by itself."));
        ImGui::PopID();
    }
    bool first = true;
    for (std::size_t i = 0; i < tagging.owns.size(); ++i) {
        const auto& word = tagging.ownWords[i];
        if (hasWord(tagging.authorWords, word.key)) continue;
        // Translators: before the player's own tags, in a row behind the pack's.
        if (first) e.note(ImGui::GetStyle().Colors[ImGuiCol_TextDisabled], TR("Your own"));
        first = false;
        ImGui::PushID(static_cast<int>(i));
        const bool off = chip(e, "own", tagShown(tagging.owns[i], word), false, true, TR("A tag of your own, kept for you alone. It does not go with the pack."), TR("Takes your tag off."));
        ImGui::PopID();
        if (!off) continue;
        onShelf([&](shelf::Shelf& shelf) { return tags::takeOff(shelf, key, {word, tags::own}, &tagging.why); });
        break;
    }
    e.flow.place(230.f * s.scale + ImGui::GetStyle().ItemSpacing.x + skin::buttonWidth(TRL("Add")));
    ImGui::SetNextItemWidth(230.f * s.scale);
    if (inputText("##addtag", tagging.typed, TR("Add a tag, or several with commas"))) tagging.why.clear();
    if (ImGui::IsItemActivated()) {
        tagging.inUse.clear();
        tagging.suggestedFor.clear();
        std::set<std::string> known;
        for (const auto& entry : libraryCatalogue().entries())
            for (const auto* words : {&entry.authorWords, &entry.ownWords})
                for (const auto& word : *words)
                    if (known.insert(word.key).second) tagging.inUse.push_back(word);
    }
    const bool entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
    ImGui::SameLine();
    ImGui::BeginDisabled(tagging.typed.empty());
    const bool add = skin::button(TRL("Add")) || (entered && !tagging.typed.empty());
    ImGui::EndDisabled();
    if (mine) {
        e.flow.place(skin::buttonWidth(TRL("This pack is not mine")));
        if (skin::button(TRL("This pack is not mine"))) then = [] { sayMine({studio().chosen}, false); };
        tip(TR("For a pack somebody else made. The tags and rules you give it from then on are kept for you alone, and not written into it."));
    }
    // What goes on from what is being typed: the last of several.
    std::string wanted;
    int suggested = 0;
    if (!tagging.typed.empty()) {
        const auto comma = tagging.typed.rfind(',');
        const auto before = comma == tagging.typed.npos ? std::string() : tagging.typed.substr(0, comma + 1);
        const auto last = tagging.typed.substr(before.size());
        if (last.find_first_not_of(' ') != last.npos) {
            if (tagging.suggestedFor != last) {
                tagging.suggestedFor = last;
                tagging.suggested = tags::suggest(last, tagging.inUse, 8);
            }
            e.row();
            for (const auto& word : tagging.suggested) {
                if (hasWord(tagging.authorWords, word.key) || hasWord(tagging.worked, word.key) || hasWord(tagging.ownWords, word.key)) continue;
                ImGui::PushID(suggested++);
                if (chip(e, "suggested", tags::shownAs(word), false, false, TR("Adds this tag."))) wanted = before + word.label;
                ImGui::PopID();
            }
        }
    }
    bringUp(tagging.suggests, suggested > 0);
    if (!tagging.why.empty()) e.tell(skin::bad, lang::shown(tagging.why));
    bringUp(tagging.says, !tagging.why.empty());
    if (gone < d.tags.size()) {
        step.begin();
        d.tags.erase(d.tags.begin() + static_cast<std::ptrdiff_t>(gone));
        e.changed = true;
        tagging.why.clear();
    } else if (!wanted.empty()) addTags(e, d, wanted, mine);
    else if (add) addTags(e, d, std::string(tagging.typed), mine);
    if (mine) return;
    notYours(e, TR("This pack is not marked as yours: the tags you give it here are kept for you alone, and are not written into the pack. Undo leaves them; their crosses take them off."), then);
    shelfLine();
}

// ---- Who may play a part ----------------------------------------------------------------------------------------------

// The rule on a part being changed in the Studio. A rule only ever narrows who may be cast (core/cast.h): children are
// left out before any rule is asked, whatever it says.
struct Ruling {
    std::filesystem::path pack;
    std::size_t role = 0;
    std::string of;       // the rule the rest is about: with another in its place, by Undo or in the Play window, it is past
    bool naming = false;  // "Characters I name" is picked, though nobody is named yet
    bool locked = false;  // and the part was locked before that
    std::string typed, why, note;
    int says = 0;         // for how long either of them has shown (bringUp)
    double nearSince = -1.;  // when the list of people near was opened
} ruling;
// A part's rule as it stands for the player.
std::string ruleNow(std::size_t role) {
    static const shelf::Shelf none;
    const auto& s = studio();
    const auto parts = cast::partsFor(cast::partsOf(s.draft), shelfKey(), panelShelf() ? *panelShelf() : none, packFrom(s.chosen));
    return role < parts.size() ? ruleText(parts[role].rule) : std::string();
}

// Sets it: into the pack when it is the player's own, else on their shelf, where the pack is not changed.
void setRule(std::size_t role, const RoleRule& rule) {
    auto& s = studio();
    ruling.why.clear();
    if (!shelfReady() || !panelShelf()) return;
    const auto key = shelfKey();
    const auto from = packFrom(s.chosen);
    const bool had = cast::partsFor(cast::partsOf(s.draft), key, *panelShelf(), from)[role].changed;
    auto pack = s.draft;
    switch (cast::setRule(pack, key, *panelShelf(), from, role, rule, ruling.why)) {
    case cast::Kept::refused: return;
    case cast::Kept::inPack:
        step.begin();
        s.draft = std::move(pack);
        s.changed();
        if (had) shelfChanged(key);
        break;
    case cast::Kept::onShelf: shelfChanged(key); break;
    }
    ruling.of = ruleNow(role);
    // Whoever may not have the part now gives it up. A scene keeps those it has.
    if (!s.scene.open) s.fillCast();
}

// Whether two are the same character: by the game's own name for them, or by its number where one has no name.
bool samePerson(const RoleRule::Person& a, const RoleRule::Person& b) {
    return !a.id.empty() && !b.id.empty() ? _stricmp(a.id.c_str(), b.id.c_str()) == 0 : a.key && a.key == b.key;
}
bool isAmong(const std::vector<RoleRule::Person>& people, const RoleRule::Person& one) {
    return std::any_of(people.begin(), people.end(), [&](const RoleRule::Person& other) { return samePerson(one, other); });
}
// What to call one of several: two of one name are told apart by the game's own names for them.
std::string calledAmong(const std::vector<RoleRule::Person>& people, const RoleRule::Person& one) {
    if (one.name.empty()) return one.id;
    const bool twice = std::any_of(people.begin(), people.end(), [&](const RoleRule::Person& other) { return !samePerson(one, other) && _stricmp(one.name.c_str(), other.name.c_str()) == 0; });
    return twice && !one.id.empty() ? one.name + " (" + one.id + ")" : one.name;
}
// Everyone near, those who can never be cast too, with whether each is grown. The game measures that once it has drawn
// them, and is asked here about all of them, not only those close enough to be cast by themselves (castPeople). Until it
// has said yes of somebody they are not named for a part either: a child's name does not always say that it is one.
std::vector<cast::Person> everyoneNear() {
    auto people = castPeople(true);  // one for one with Studio::nearby
    const auto& nearby = studio().nearby;
    for (std::size_t i = 0; i < people.size() && i < nearby.size(); ++i) {
        auto& person = people[i];
        if (person.player || person.grown != cast::Person::Grown::unknown) continue;
        const int answer = stage::castable(nearby[i].actor);
        // It says no as well of somebody who has just left the world, and of whoever is played by now.
        const bool gone = !actorAlive(nearby[i].actor) || nearby[i].actor == playerActor();
        person.grown = answer > 0 ? cast::Person::Grown::yes : answer < 0 || gone ? cast::Person::Grown::unknown : cast::Person::Grown::no;
    }
    return people;
}
bool knownGrown(const cast::Person& person) { return person.player || person.grown == cast::Person::Grown::yes; }

// Somebody typed: by the name the game has for them, or by the one they are shown by while they are near.
void nameTyped(std::size_t role, RoleRule rule) {
    const auto first = ruling.typed.find_first_not_of(" \t"), last = ruling.typed.find_last_not_of(" \t");
    if (first == ruling.typed.npos) return;
    const auto typed = ruling.typed.substr(first, last - first + 1);
    ruling.why.clear();
    ruling.note.clear();
    if (_stricmp(typed.c_str(), "player") == 0 || _stricmp(typed.c_str(), "the player") == 0) {
        // Translators: "The player only" is the choice of that name in the list Who may play it.
        ruling.why = TR_MARK("To keep the part for whoever you are playing, choose The player only above.");
        return;
    }
    const auto people = everyoneNear();
    std::vector<RoleRule::Person> found;  // each once, however often they are near
    const cast::Person *never = nullptr, *unseen = nullptr;
    const auto look = [&](std::string cast::Person::*by) {
        for (const auto& person : people) {
            if (_stricmp((person.*by).c_str(), typed.c_str()) != 0) continue;
            const auto one = cast::named(person);
            if (cast::mayBeCast(person).verdict == cast::Answer::Verdict::no) never = &person;
            else if (!knownGrown(person) || (!one.key && one.id.empty())) unseen = &person;
            else if (!isAmong(found, one)) found.push_back(one);
        }
    };
    look(&cast::Person::id);
    if (never || unseen) found.clear();  // that is who would be named, whoever else the game calls so
    else if (found.empty()) look(&cast::Person::name);
    if (found.size() > 1) {
        ruling.why = TR_SAY("Several people near are called {name}. Pick the one you mean under Someone near.", {"name", typed});
        return;
    }
    if (found.empty() && never) {
        ruling.why = cast::mayBeCast(*never).reason != cast::Answer::Reason::child ? TR_SAY("Only people can be cast, so {name} cannot be named for a part.", {"name", typed})
            : cast::childId(never->id) || cast::childId(never->name) ? TR_SAY("Children are never cast, so {name} cannot be named for a part.", {"name", typed})
                                                         : TR_SAY("F.A.P.S can't tell that {name} is an adult, so they cannot be named for a part.", {"name", typed});
        return;
    }
    if (found.empty() && unseen) {
        ruling.why = TR_SAY("{name} is near, but the game has not shown yet that they are grown. Go closer, look at them, and add them again.", {"name", typed});
        return;
    }
    // The most a pack keeps of one (readRule). Cut short it would be nobody's.
    if (found.empty() && typed.size() > 128) {
        ruling.why = TR_MARK("The game has no name as long as that.");
        return;
    }
    const auto who = found.empty() ? RoleRule::Person{0, typed, {}} : found.front();
    if (isAmong(rule.people, who)) {
        ruling.why = TR_SAY("{name} is named already.", {"name", typed});
        return;
    }
    rule.who = RoleRule::Who::named;
    rule.locked |= ruling.locked;
    rule.people.push_back(who);
    setRule(role, rule);
    if (!ruling.why.empty()) return;
    ruling.typed.clear();
    if (found.empty()) ruling.note = TR_SAY("Nobody near is called {name}, so it is kept as you typed it. It must be the game's own name for them.", {"name", typed});
}

// Who may play it, for a part's controls. What is pressed is done afterwards, by `then`: it can put another pack in the
// place of the one these controls are drawn from.
void ruleControls(Edit& e, std::size_t role, std::function<void()>& then) {
    auto& s = studio();
    if (ruling.pack != s.chosen || ruling.role != role) {
        ruling = {};
        ruling.pack = s.chosen;
        ruling.role = role;
    }
    static const shelf::Shelf none;
    const auto from = packFrom(s.chosen);
    const auto parts = cast::partsFor(cast::partsOf(s.draft), shelfKey(), panelShelf() ? *panelShelf() : none, from);
    if (role >= parts.size()) return;
    const auto& part = parts[role];
    const auto& rule = part.rule;
    if (auto now = ruleText(rule); ruling.of != now) {
        ruling.of = std::move(now);
        ruling.naming = ruling.locked = false;
        ruling.why.clear();
        ruling.note.clear();
    }
    for (const auto& person : rule.people) noteText(person.name);
    const auto set = [&](RoleRule wanted) {
        ruling.note.clear();
        ruling.why.clear();
        if (!wanted.asks()) wanted.locked = false;  // there is nothing left to lock
        if (ruleText(wanted) == ruleText(rule)) return;
        then = [role, wanted = std::move(wanted)] { setRule(role, wanted); };
    };
    e.row();
    if (part.bound) {
        // Translators: {rule} is one such as "a woman, never the player" or "Lyselia only".
        e.tell(skin::quiet, TRF("Who may play it: {rule}. The pack's author has locked this.", {"rule", lang::shown(cast::describe(rule))}));
    } else {
        static const char* const whos[]{TR_MARK("Anyone"), TR_MARK("The player only"), TR_MARK("Anyone but the player"), TR_MARK("Characters I name")};
        const bool named = ruling.naming || (rule.who == RoleRule::Who::named && !rule.people.empty());
        int who = named ? 3 : rule.who == RoleRule::Who::named ? 0 : static_cast<int>(rule.who);
        if (const auto id = e.lead(TR_MARK("Who may play it"), roomFor(whos, 190.f)); combo(id.c_str(), &who, whos)) {
            ruling.naming = who == 3;
            ruling.locked = who == 3 && rule.locked;
            auto wanted = rule;
            wanted.people.clear();
            wanted.who = who == 3 ? RoleRule::Who::anyone : static_cast<RoleRule::Who>(who);  // nobody is named yet
            set(std::move(wanted));
        }
        tip(TR("Only these people can be given the part. Children never can, whatever is chosen here."));
        static const char* const sexes[]{TR_MARK("Men and women"), TR_MARK("Men only"), TR_MARK("Women only")};
        int sex = rule.sex == "male" ? 1 : rule.sex == "female" ? 2 : 0;
        if (const auto id = e.lead(TR_MARK("Men or women"), roomFor(sexes, 150.f)); combo(id.c_str(), &sex, sexes)) {
            auto wanted = rule;
            wanted.sex = sex == 1 ? "male" : sex == 2 ? "female" : "";
            set(std::move(wanted));
        }
        tip(TR("Goes by the body the game draws them with. \"Part for\" only says who is given the part first; this keeps the others out."));
        const auto capital = [](std::string text) {
            if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] -= 'a' - 'A';
            return text;
        };
        std::string builds = TR("Any build");
        if (rule.bodies.size() == 1) builds = capital(lang::shown(cast::buildOf(rule.bodies[0])));
        else if (rule.bodies.size() > 1) builds = TRNF(rule.bodies.size(), "{count} build", "{count} builds", {"count", rule.bodies.size()});
        if (const auto id = e.lead(TR_MARK("Body"), 170.f); ImGui::BeginCombo(id.c_str(), builds.c_str())) {
            const auto offered = cast::bodiesFor(rule);
            for (std::size_t i = 0; i < offered.size(); ++i) {
                const auto& body = offered[i];
                bool on = std::find(rule.bodies.begin(), rule.bodies.end(), body) != rule.bodies.end();
                const auto english = cast::buildOf(body);
                // The ID is the English; two that are not known here read alike, so theirs is their name.
                const auto steady = i < cast::bodies().size() ? capital(english) : body, words = capital(lang::shown(english));
                if (!ImGui::Checkbox((words == steady ? words : words + "###" + steady).c_str(), &on)) continue;
                auto wanted = rule;
                wanted.bodies.erase(std::remove(wanted.bodies.begin(), wanted.bodies.end(), body), wanted.bodies.end());
                if (on) wanted.bodies.push_back(body);
                set(std::move(wanted));
            }
            ImGui::EndCombo();
        }
        tip(TR("Which builds it takes. Goblins, dwarves and orcs have a man's or a woman's build; trolls and ogres a giant's."));
        if (named) {
            e.row();
            for (std::size_t i = 0; i < rule.people.size(); ++i) {
                const auto& person = rule.people[i];
                const auto help = person.id.empty() ? std::string(TR("The game knows them by a number.")) : TRF("The game's name for them is {name}.", {"name", person.id});
                ImGui::PushID(static_cast<int>(i));
                if (chip(e, "named", calledAmong(rule.people, person), false, true, help.c_str(), TR("Takes them off the list."))) {
                    auto wanted = rule;
                    wanted.people.erase(wanted.people.begin() + static_cast<std::ptrdiff_t>(i));
                    ruling.naming = true;
                    ruling.locked = rule.locked;
                    set(std::move(wanted));
                }
                ImGui::PopID();
            }
            // As many as a pack keeps (readRule).
            const bool room = rule.people.size() < 64;
            ImGui::BeginDisabled(!room);
            e.flow.place(190.f * s.scale);
            ImGui::SetNextItemWidth(190.f * s.scale);
            if (ImGui::BeginCombo("##near", TR("Someone near"))) {
                if (ImGui::IsWindowAppearing()) ruling.nearSince = ImGui::GetTime();
                std::vector<RoleRule::Person> grown;
                bool unseen = false;
                for (const auto& person : everyoneNear()) {
                    const auto one = cast::named(person);  // nobody, for a child
                    if (!one.key && one.id.empty()) continue;
                    if (!knownGrown(person)) unseen = true;
                    else if (!isAmong(rule.people, one) && !isAmong(grown, one)) grown.push_back(one);
                }
                auto all = grown;
                all.insert(all.end(), rule.people.begin(), rule.people.end());
                int n = 0;
                for (const auto& one : grown) {
                    ImGui::PushID(n++);
                    if (ImGui::Selectable(calledAmong(all, one).c_str())) {
                        auto wanted = rule;
                        wanted.who = RoleRule::Who::named;
                        wanted.locked |= ruling.locked;
                        wanted.people.push_back(one);
                        set(std::move(wanted));
                    }
                    if (!one.id.empty()) tip(TRF("The game's name for them is {name}.", {"name", one.id}).c_str());
                    ImGui::PopID();
                }
                if (grown.empty() && !unseen) ImGui::TextColored(skin::quiet, TR("Nobody else is near."));
                // Those in sight are measured within a moment of the list opening.
                if (unseen && ImGui::GetTime() - ruling.nearSince > 1.5) ImGui::TextColored(skin::quiet, TR("Somebody near is not listed: turn the camera to them first."));
                ImGui::EndCombo();
            }
            const auto id = e.lead(TR_MARK("or the game's name for them"), 220.f);
            if (inputText(id.c_str(), ruling.typed, "NHW_Lyselia_Unique")) {
                ruling.why.clear();
                ruling.note.clear();
            }
            const bool entered = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter));
            tip(TR("Rest the pointer on somebody under Someone near to see the game's name for them."));
            ImGui::SameLine();
            ImGui::BeginDisabled(ruling.typed.find_first_not_of(" \t") == ruling.typed.npos);
            if (skin::button(TRL("Add##named")) || entered) then = [role, rule] { nameTyped(role, rule); };
            ImGui::EndDisabled();
            ImGui::EndDisabled();
            if (!room) e.note(skin::quiet, TR("A part can have 64 names at most. Take one off to add another."));
            if (rule.people.empty()) e.note(skin::quiet, rule.asks() ? TR("Nobody is named yet, so nobody is left out by name.") : TR("Nobody is named yet, so anyone may play it."));
        }
        if (from == cast::From::player && rule.asks()) {
            e.row();
            bool locked = rule.locked;
            if (ImGui::Checkbox(TRL("Lock this for people who download the pack"), &locked)) {
                auto wanted = rule;
                wanted.locked = locked;
                set(std::move(wanted));
            }
            e.flow.fresh = false;
            tip(TR("They cannot change who may play this part. Without it they can, for themselves."));
        }
    }
    if (!ruling.why.empty()) e.tell(skin::bad, lang::shown(ruling.why));
    else if (!ruling.note.empty()) e.tell(skin::quiet, lang::shown(ruling.note));
    bringUp(ruling.says, !ruling.why.empty() || !ruling.note.empty());
    if (from == cast::From::player) return;
    if (part.changed) {
        const auto theirs = cast::describe(s.draft.roles[role].rule);
        e.tell(skin::quiet, theirs.empty() ? std::string(TR("This is your own rule. The pack's author lets anyone play it."))
                                           : TRF("This is your own rule. The pack's author has: {rule}.", {"rule", lang::shown(theirs)}));
        e.flow.place(skin::buttonWidth(TRL("Back to the author's")));
        if (skin::button(TRL("Back to the author's")))
            then = [role] {
                auto& s = studio();
                const auto key = shelfKey();
                ruling = {};
                if (!shelfReady() || !panelShelf()) return;
                if (cast::resetRule(s.draft, key, *panelShelf(), role)) shelfChanged(key);
                if (!s.scene.open) s.fillCast();
            };
    }
    // Translators: "Back to the author's" is the button of that name.
    notYours(e, part.bound ? TR("This pack is not marked as yours, so its author's choice stands.")
                           : TR("This pack is not marked as yours: who may play it is kept for you alone, and is not written into the pack. Undo leaves it; Back to the author's takes it off."), then);
    shelfLine();
}

// Moving and turning a carried object as the camera sees it, by these steps a press (held, a button repeats). They need
// the scene playing or paused with the free camera, which says which way is left and the part's turn this moment.
float nudgeMove = .02f, nudgeTurn = 15.f;
void nudgePad(Edit& e, Attachment& x) {
    auto& s = studio();
    std::array<float, 3> eye{}, forward{}, up{}, right{}, place{};
    std::array<float, 4> part{};
    const bool live = s.scene.open && camera::view(eye, forward, up, right) && stage::attachmentPart(x, place, part);
    const auto scaled = [](std::array<float, 3> v, float k) {
        for (auto& f : v) f *= k;
        return v;
    };
    const auto press = [&](const char* label, const char* help) {
        e.flow.place(skin::buttonWidth(label));
        ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
        const bool pressed = skin::button(label);
        ImGui::PopItemFlag();
        if (live && ImGui::IsItemActivated()) step.begin();
        if (ImGui::IsItemActive()) step.hold();
        tip(help);
        if (pressed && !live) s.say(TR_MARK("Play or pause the scene with the free camera on to move it as you see it."), true);
        return pressed && live;
    };
    const auto move = [&](const std::array<float, 3>& way) {
        nudgeAttachment(x, part, scaled(way, nudgeMove), {0, 0, 0, 1});
        e.changed = true;
    };
    const auto turn = [&](const std::array<float, 3>& from, const std::array<float, 3>& to) {
        nudgeAttachment(x, part, {0, 0, 0}, turnTowards(from, to, nudgeTurn));
        e.changed = true;
    };
    const auto back = scaled(forward, -1.f), left = scaled(right, -1.f), down = scaled(up, -1.f);
    e.note(skin::quiet, TR("Move as you see it:"));
    if (press(TRLC("direction", "Left"), TR("Moves it left as the camera sees it. Hold to keep moving."))) move(left);
    if (press(TRLC("direction", "Right"), TR("Moves it right as the camera sees it. Hold to keep moving."))) move(right);
    if (press(TRLC("direction", "Up"), TR("Moves it up the screen. Hold to keep moving."))) move(up);
    if (press(TRLC("direction", "Down"), TR("Moves it down the screen. Hold to keep moving."))) move(down);
    if (press(TRLC("direction", "Nearer"), TR("Moves it toward the camera. Hold to keep moving."))) move(back);
    if (press(TRLC("direction", "Farther"), TR("Moves it away from the camera. Hold to keep moving."))) move(forward);
    {
        // Translators: reads on from the buttons before it: Move as you see it: [Left] [Right] ... by [0.020 m]. The same for turning.
        const auto id = e.lead(TRC_MARK("step", "by"), 70.f, "step");
        number(id.c_str(), nudgeMove, .001f, .001f, .5f, "%.3f m");
    }
    e.row();
    e.note(skin::quiet, TR("Turn as you see it:"));
    if (press(TRL("Turn left"), TR("Turns its side facing the camera to the left, about its own place."))) turn(back, left);
    if (press(TRL("Turn right"), TR("Turns its side facing the camera to the right, about its own place."))) turn(back, right);
    if (press(TRL("Tip toward"), TR("Tips its top toward the camera."))) turn(up, back);
    if (press(TRL("Tip away"), TR("Tips its top away from the camera."))) turn(up, forward);
    if (press(TRL("Roll left"), TR("Rolls it anticlockwise as you see it."))) turn(up, left);
    if (press(TRL("Roll right"), TR("Rolls it clockwise as you see it."))) turn(up, right);
    {
        const auto id = e.lead(TRC_MARK("step", "by") " ", 70.f, "step");
        number(id.c_str(), nudgeTurn, .5f, 1.f, 180.f, "%.0f deg");
    }
    e.row();
}

// How long a stage takes to play at its speed, in real seconds.
float playedLength(const Section& x) {
    const float span = x.end - x.start;
    float total = 0.f;
    constexpr int steps = 200;
    for (int i = 0; i < steps; ++i) total += span / steps / x.speedAt((i + .5f) / steps);
    return total;
}

// The stage's speed curve: across, the stage from start to end; up, how fast. Drag a point; double-click to add one;
// right-click one to take it away.
void curveEditor(Section& x, bool& changed) {
    auto& s = studio();
    const ImVec2 size{360.f * s.scale, 96.f * s.scale};
    constexpr float low = .1f, high = 2.5f;
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled(TR("Speed curve"));
    for (const auto& preset : Section::presets()) {
        ImGui::SameLine();
        if (skin::button(lang::labelc("speed curve", preset.name))) {
            step.begin();
            x.curve = preset.keys;
            changed = true;
        }
    }
    // Translators: Even, Build up, Wind down and Swell are the buttons beside this.
    tip(TR("Even plays the stage at one speed. Build up starts slow and ends fast, Wind down the other way, and Swell speeds up in the middle."));
    auto* draw = ImGui::GetWindowDrawList();
    const auto at = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("curve", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const auto px = [&](float along) { return at.x + along * size.x; };
    const auto py = [&](float speed) { return at.y + size.y * (1.f - (speed - low) / (high - low)); };
    const auto mouse = ImGui::GetIO().MousePos;
    const auto alongOf = [&](float x0) { return std::clamp((x0 - at.x) / size.x, 0.f, 1.f); };
    const auto speedOf = [&](float y0) { return std::clamp(low + (1.f - (y0 - at.y) / size.y) * (high - low), low, 4.f); };
    draw->AddRectFilled(at, {at.x + size.x, at.y + size.y}, IM_COL32(44, 12, 52, 255), 6.f * s.scale);
    for (const float v : {.5f, 1.f, 1.5f, 2.f}) {
        draw->AddLine({at.x, py(v)}, {at.x + size.x, py(v)}, v == 1.f ? IM_COL32(206, 172, 212, 140) : lineColour);
        char label[8];
        std::snprintf(label, sizeof label, "%.1fx", v);
        draw->AddText({at.x + 3, py(v) - ImGui::GetFontSize()}, quietColour, label);
    }
    for (const float u : {.25f, .5f, .75f}) draw->AddLine({px(u), at.y}, {px(u), at.y + size.y}, lineColour);
    // The shape, as played: the stage's speed times the curve.
    ImVec2 last{};
    for (int i = 0; i <= 120; ++i) {
        const float u = i / 120.f;
        const ImVec2 point{px(u), py((std::min)(high, x.speedAt(u)))};
        if (i) draw->AddLine(last, point, playColour, 2.f);
        last = point;
    }
    static int dragging = -1;
    static bool putBack = false;  // by a right-click: nothing more happens until the button comes up
    static Section::Key from;
    static timedrag::Travel across, along;
    int under = -1;
    for (std::size_t k = 0; k < x.curve.size(); ++k) {
        const ImVec2 point{px(x.curve[k].at), py((std::min)(high, x.curve[k].speed * x.speed))};
        const bool onIt = std::abs(point.x - mouse.x) < 8.f * s.scale && std::abs(point.y - mouse.y) < 8.f * s.scale;
        if (onIt && hovered) under = static_cast<int>(k);
        draw->AddCircleFilled(point, (onIt || dragging == static_cast<int>(k) ? 6.f : 4.5f) * s.scale, IM_COL32(255, 241, 232, 255));
    }
    const float scaleBy = (std::max)(.1f, x.speed);
    if (hovered && ImGui::IsMouseDoubleClicked(0) && under < 0) {
        step.begin();
        if (x.curve.empty()) x.curve = {{0.f, 1.f}, {1.f, 1.f}};
        x.curve.push_back({alongOf(mouse.x), speedOf(mouse.y) / scaleBy});
        std::stable_sort(x.curve.begin(), x.curve.end(), [](const Section::Key& a, const Section::Key& b) { return a.at < b.at; });
        changed = true;
    } else if (ImGui::IsItemActivated() && ImGui::IsMouseClicked(0) && under >= 0) {
        step.begin();
        dragging = under;
        putBack = false;
        from = x.curve[static_cast<std::size_t>(under)];
        across.begin(mouse.x, mouse.x);
        along.begin(mouse.y, mouse.y);
    }
    const bool holds = dragging >= 0 && dragging < static_cast<int>(x.curve.size()) && ImGui::IsMouseDown(0);
    if (!holds && hovered && under >= 0 && ImGui::IsMouseClicked(1)) {
        step.begin();
        x.curve.erase(x.curve.begin() + under);
        if (x.curve.size() == 1) x.curve.clear();
        changed = true;
    }
    if (holds) {
        // As a block is dragged: from where the point was, a tenth as fast with Alt, and put back by a right-click.
        const bool fine = ImGui::GetIO().KeyAlt;
        if (ImGui::IsMousePosValid()) {
            across.follow(mouse.x, mouse.x, fine, 4. * s.scale);
            along.follow(mouse.y, mouse.y, fine, 4. * s.scale);
        }
        putBack |= ImGui::IsMouseClicked(1);
        auto& key = x.curve[static_cast<std::size_t>(dragging)];
        auto to = from;
        if (!putBack && (across.moved() || along.moved())) {
            const float before = dragging > 0 ? x.curve[static_cast<std::size_t>(dragging - 1)].at + .01f : 0.f;
            const float after = dragging + 1 < static_cast<int>(x.curve.size()) ? x.curve[static_cast<std::size_t>(dragging + 1)].at - .01f : 1.f;
            to.at = std::clamp(from.at + static_cast<float>(across.gone()) / size.x, before, (std::max)(before, after));
            to.speed = std::clamp(from.speed - static_cast<float>(along.gone()) / size.y * (high - low) / scaleBy, .1f, 4.f);
        }
        if (to.at != key.at || to.speed != key.speed) {
            key = to;
            changed = true;
        }
        step.hold();
    } else dragging = -1;
    if (hovered) tip(TR("Drag a point to change how fast this part of the stage plays. Double-click to add a point; right-click one to take it away.\n"
                        "While dragging, Alt is finer and a right-click puts it back."));
    ImGui::EndGroup();
}

// The selection's own controls, below the lanes. Every row wraps to the room there is; the area scrolls when they need
// more height than it has.
void properties() {
    auto& s = studio();
    auto& d = s.draft;
    Flow flow;
    Edit e(flow);
    const auto roleBox = [&](const char* label, int& role, float width, const char* context = nullptr) {
        const auto id = e.lead(label, width, context);
        if (ImGui::BeginCombo(id.c_str(), d.roles[static_cast<std::size_t>(role)].name.c_str())) {
            for (std::size_t i = 0; i < d.roles.size(); ++i)
                if (ImGui::Selectable((d.roles[i].name + "##" + std::to_string(i)).c_str(), static_cast<int>(i) == role)) {
                    step.begin();
                    role = static_cast<int>(i);
                    e.changed = true;
                }
            ImGui::EndCombo();
        }
    };
    std::function<void()> then;  // what a button does that may leave another pack or selection than the controls are for
    if (several()) {
        e.tell(skin::gold, TRNF(selection.size(), "{count} block is selected. The controls below are for it, {block}.",
                                "{count} blocks are selected. The controls below are for the last one, {block}.", {"count", selection.size()}, {"block", nameOf(d, chosen.kind, chosen.index)}));
        e.row();
    }
    if (chosen.kind == Kind::clip && chosen.index < d.clips.size()) {
        auto& c = d.clips[chosen.index];
        e.text(TR_MARK("Name"), c.name);
        roleBox(TR_MARK("Character"), c.role, 150.f);
        if (sourceOf(c).overlay) {
            e.row();
            e.note(skin::quiet, TR("Lies over the character's other animation and moves only the parts it keys: fingers, hands, arms or head."));
            e.row();
        }
        // Translators: ticked, the animation starts over and over again.
        e.check(TR_MARK("Loop"), c.loop);
        e.check(TR_MARK("Stay in place"), c.inPlace, TR("Takes steady travel out, so a walk walks on the spot."));
        e.check(TR_MARK("Shared space"), c.shared, TR("Stands where the file puts them, so characters animated together stay together."));
        e.row();
        e.time(TR_MARK("Starts"), c.start, 0, 7200);
        e.time(TR_MARK("Lasts"), c.length, timedrag::leastBlock, 7200);
        // Translators: how far into its own file it starts.
        e.time(TRC_MARK("file", "From"), c.in, 0, 7200, "file");
        e.drag(TR_MARK("Speed"), c.speed, .005f, .05f, 8, "%.2fx");
        // Translators: "out" is short for Blend out, which stands before it: Blend in [0.50 s] out [0.50 s].
        e.time(TR_MARK("Blend in"), c.blendIn, 0, 10);
        e.time(TRC_MARK("blend", "out"), c.blendOut, 0, 10, "blend");
        e.time(TR_MARK("Loop blend"), c.loopBlend, 0, 1);
        tip(TR("Ease from the last pose when this clip loops or spans a looping stage or pack. Zero plays the cut as authored."));
        e.check(TR_MARK("Hold last pose"), c.holdLast, TR("When the next clip starts at this one's end, blend from this clip's last pose."));
        e.row();
        // Translators: how far to the left and to the back somebody is moved, in metres, and how far turned, in degrees.
        e.drag(TRC_MARK("direction", "Left"), c.x, .005f, -50, 50, "%.2f m", "direction");
        e.drag(TRC_MARK("direction", "Back"), c.z, .005f, -50, 50, "%.2f m", "direction");
        e.drag(TRC_MARK("angle", "Turn"), c.yaw, .5f, -360, 360, "%.0f deg", "angle");
        e.drag(TR_MARK("Height"), c.lift, .005f, -5, 5, "%.2f m");
        // Translators: three ticks for what is put right of an animation: the body's height over the floor, what the hands touch,
        // and room between limbs and body.
        e.check(TR_MARK("Floor"), c.floor, TR("Whatever holds the body up in the animation - feet, hands, knees, back - meets the floor here."));
        e.check(TR_MARK("Contacts"), c.contacts, TR("Hands keep touching what they touch: their own body and their partner."));
        e.check(TR_MARK("Clearance"), c.clearance, TR("Arms and thighs stay out of a fuller body."));
    } else if (chosen.kind == Kind::sound && chosen.index < d.sounds.size()) {
        auto& x = d.sounds[chosen.index];
        e.text(TR_MARK("Name"), x.name);
        e.slider(TR_MARK("Volume"), x.volume, 0, 2, "%.2f");
        e.check(TR_MARK("Loop"), x.loop);
        e.check(TR_MARK("Keeps the time"), x.clock, TR("The animation follows this sound exactly. Use it for the music."));
        e.check(TR_MARK("Plays through loops"), x.through, TR("Goes on when a section loops, instead of starting again with it."));
        // Its lap pattern: which times round its looping stage it plays, so a pattern can be longer than one lap.
        {
            // Translators: "Every [2 laps]": how often a sound plays while its stage goes round; a lap is one time round.
            const auto id = e.lead(TR_MARK("Every"), roomFor(1, [](int) { return TR("0 (first only)"); }, 80.f));
            const int was = x.every;
            e.changed |= number(id.c_str(), x.every, .1f, 0, 64, x.every == 0 ? TR("0 (first only)") : TRN(x.every, "%d lap", "%d laps"));
            e.watch(x.every, was);
            tip(TR("Plays on every Nth lap of its stage; 1 = every lap, 0 = only the first."));
        }
        ImGui::BeginDisabled(x.every < 2);
        {
            // Translators: which of the laps in "Every [2 laps]" it plays on.
            const auto id = e.lead(TR_MARK("Lap"), 50.f);
            const int was = x.phase;
            e.changed |= number(id.c_str(), x.phase, .1f, 0, (std::max)(0, x.every - 1), "%d");
            e.watch(x.phase, was);
        }
        ImGui::EndDisabled();
        tip(TR("Which lap of the N it plays on, from 0."));
        // A sound on the first lap only has no later lap to wait for: sitting the first out, it would never play (tidy
        // puts it back to 0).
        ImGui::BeginDisabled(x.every == 0);
        {
            const auto id = e.lead(TR_MARK("From lap"), 50.f);
            const int was = x.after;
            e.changed |= number(id.c_str(), x.after, .1f, 0, 64, "%d");
            e.watch(x.after, was);
            tip(TR("The first lap of its stage it may play on, from 0: it sits out the laps before. Its pattern still counts from "
                   "the stage's first lap. Off when Every is 0."));
        }
        ImGui::EndDisabled();
        e.row();
        e.time(TR_MARK("Starts"), x.start, 0, 7200);
        e.time(TR_MARK("Lasts"), x.length, timedrag::leastSound, 7200);
        e.time(TRC_MARK("file", "From"), x.in, 0, 7200, "file");
        // MMD's music offset: the song against a dance that starts at 0, in MMD's frames. Later is above 0; below 0
        // the song starts that far in.
        float frames = std::round((x.start - x.in) * 30.f);
        const bool before = e.changed;
        e.changed = false;
        e.drag(TR_MARK("Offset"), frames, .25f, -216000, 216000, TR("%+.0f frames"));
        if (e.changed) {
            // Back at the offset it had, both are what they were, on a frame or not.
            const bool same = step.open() && chosen.index < step.before().sounds.size();
            const auto* was = same ? &step.before().sounds[chosen.index] : nullptr;
            if (was && std::round((was->start - was->in) * 30.f) == frames) {
                x.start = was->start;
                x.in = was->in;
            } else {
                x.start = (std::max)(0.f, frames) / 30.f;
                x.in = (std::max)(0.f, -frames) / 30.f;
            }
        }
        e.changed |= before;
        tip(TR("The music against the dance in MMD's frames, 30 a second: 0 starts the song with the dance's first frame, as MMD "
               "does; above 0 starts it that many frames later; below 0 starts that far into the song."));
    } else if (chosen.kind == Kind::object && chosen.index < d.attachments.size()) {
        auto& x = d.attachments[chosen.index];
        roleBox(TR_MARK("Carried by"), x.role, 150.f);
        {
            const auto id = e.lead(TR_MARK("Object"), roomFor(carryCount(), [](int i) { return lang::tr(carryInfo(i).label); }, 210.f));
            if (ImGui::BeginCombo(id.c_str(), partLabel(x.object).c_str())) {
                for (int i = 0; i < carryCount(); ++i)
                    if (ImGui::Selectable(lang::label(carryInfo(i).label), x.object == carryInfo(i).id)) {
                        step.begin();
                        x.object = carryInfo(i).id;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
            tip(TR("The bone the game hangs it on. The player's sword hangs on the left hip and his shield on the upper back; what "
                   "a hand holds is on its grip. What each character has where depends on what they carry: an empty bone moves nothing."));
        }
        e.row();
        // Translators: reads across the fields: Goes to [Lyselia] on [Left hand].
        roleBox(TR_MARK("Goes to"), x.other, 150.f);
        {
            const auto id = e.lead(TRC_MARK("place", "on"), roomFor(carryCount(), [](int i) { return lang::tr(carryInfo(i).label); }, roomFor(spCount, spotShown, 210.f)), "place");
            if (ImGui::BeginCombo(id.c_str(), partLabel(x.to).c_str())) {
                ImGui::TextDisabled(TR("Where things are carried"));
                for (int i = 0; i < carryCount(); ++i)
                    if (ImGui::Selectable(lang::label(carryInfo(i).label), x.to == carryInfo(i).id)) {
                        step.begin();
                        x.to = carryInfo(i).id;
                        e.changed = true;
                    }
                ImGui::Separator();
                ImGui::TextDisabled(TR("Parts of the body"));
                for (int i = 0; i < spCount; ++i)
                    if (ImGui::Selectable(lang::labelc("body part", (std::string(spotInfo(i).label) + "##spot").c_str()), x.to == spotInfo(i).id)) {
                        step.begin();
                        x.to = spotInfo(i).id;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
            tip(TR("A hand's grip holds it as the game holds a drawn weapon. A carrying bone hangs it there as it would hang its own; "
                   "a part of the body puts it on that part, turned with it."));
        }
        e.row();
        // Translators: X, Y and Z are the three directions; Turn yaw, pitch and roll the three ways to turn.
        e.drag(TR_MARK("Move X"), x.x, .005f, -5, 5, "%.3f m");
        e.drag("Y", x.y, .005f, -5, 5, "%.3f m");
        e.drag("Z", x.z, .005f, -5, 5, "%.3f m");
        e.drag(TR_MARK("Turn yaw"), x.yaw, .5f, -360, 360, "%.0f deg");
        e.drag(TR_MARK("pitch"), x.pitch, .5f, -360, 360, "%.0f deg");
        e.drag(TR_MARK("roll"), x.roll, .5f, -360, 360, "%.0f deg");
        e.drag(TR_MARK("Size"), x.size, .005f, .1f, 5.f, "%.2fx");
        tip(TR("How big it is drawn: 1 as the game draws it."));
        flow.place(skin::buttonWidth(TRLC("button", "Reset")));
        if (skin::button(TRLC("button", "Reset"))) {
            step.begin();
            x.x = x.y = x.z = 0.f;
            x.yaw = x.pitch = x.roll = 0.f;
            x.size = 1.f;
            e.changed = true;
        }
        tip(TR("Back to where the part holds it, unturned, at its own size."));
#ifndef FAPS_RELEASE
        // Dev builds: physics off pins the item (game/objects.h), which release builds leave out (the World objects work).
        e.check("Physics", x.physics,
                "On: it sways and swings with the game's own physics as it moves. Off: fixed to the part it goes to, "
                "exactly still against it - a held weapon, a pin, a clip.");
#endif
        e.row();
        nudgePad(e, x);
        e.time(TR_MARK("Starts"), x.start, 0, 7200);
        e.time(TR_MARK("Lasts"), x.length, timedrag::leastBlock, 7200);
        e.time(TR_MARK("Blend in"), x.blendIn, 0, 10);
        e.time(TRC_MARK("blend", "out"), x.blendOut, 0, 10, "blend");
        e.text(TR_MARK("Label"), x.label, 170.f, describeAttachment(d, x).c_str());
        e.row();
        e.note(skin::quiet, TR("Move X, Y, Z and the turns are in that part's own axes. Pause where it shows and move it as you see it; "
                               "another block of the same object later on carries it on from there."));
    } else if (chosen.kind == Kind::effect && chosen.index < d.effects.size()) {
        auto& x = d.effects[chosen.index];
        {
            const auto id = e.lead(TR_MARK("Effect"), roomFor(effectCount(), [](int i) { return lang::tr(effectInfo(i).label); }, 200.f));
            const int kind = (std::max)(0, effectIndex(x.kind));
            if (ImGui::BeginCombo(id.c_str(), lang::tr(effectInfo(kind).label))) {
                for (int i = 0; i < effectCount(); ++i)
                    if (ImGui::Selectable(lang::label(effectInfo(i).label), i == kind) && i != kind) {
                        step.begin();
                        x.kind = effectInfo(i).id;
                        x.amount = effectInfo(i).fallback;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
        }
        const auto& info = effectInfo((std::max)(0, effectIndex(x.kind)));
        e.slider(info.amount, x.amount, info.low, info.high, lang::tr(info.format), "effect");
        if (info.colour) {
            const auto id = e.lead(TR_MARK("Colour"), ImGui::GetFrameHeight() / studio().scale);
            const auto was = x.colour;
            if (ImGui::ColorEdit3(id.c_str(), x.colour.data(), ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel)) e.changed = true;
            e.watch(x.colour, was);
            for (const auto& [name, value] : {std::pair<const char*, float>{TR_MARK("Black"), 0.f}, {TR_MARK("White"), 1.f}}) {
                flow.place(skin::buttonWidth(lang::label(name)));
                if (skin::button(lang::label(name))) {
                    step.begin();
                    x.colour = {value, value, value};
                    e.changed = true;
                }
            }
        }
        if (x.kind == "focus") {
            e.row();
            // Translators: reads across the fields: On [Lyselia] part [Head]: who and what stays sharp.
            roleBox(TRC_MARK("focus", "On"), x.role, 150.f, "focus");
            {
                const auto id = e.lead(TRC_MARK("focus", "part"), roomFor(spCount, spotShown, 170.f), "focus");
                const int spot = spotIndex(x.spot);
                if (ImGui::BeginCombo(id.c_str(), spotShown(spot))) {
                    for (int i = 0; i < spCount; ++i)
                        if (ImGui::Selectable(spotLabel(i), i == spot)) {
                            step.begin();
                            x.spot = spotInfo(i).id;
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            }
            e.drag(TR_MARK("Sharp within"), x.radius, .005f, .02f, 5.f, "%.2f m");
            tip(TR("How far around that part stays sharp, in metres: the picture blurs beyond it, more toward the edges."));
        }
        e.row();
        e.time(TR_MARK("Starts"), x.start, 0, 7200);
        e.time(TR_MARK("Lasts"), x.length, timedrag::leastBlock, 7200);
        e.time(TR_MARK("Fade in"), x.fadeIn, 0, 60);
        // Translators: short for Fade out, after Fade in: Fade in [0.50 s] out [0.50 s].
        e.time(TRC_MARK("fade", "out"), x.fadeOut, 0, 60, "fade");
        e.text(TR_MARK("Label"), x.label, 170.f, effectName(x).c_str());
        e.row();
        e.note(skin::quiet, x.kind == "focus"
            ? TR("The focus is where that part shows through the free camera; F.A.P.S cannot see the game's depth, so it blurs by distance on the screen.")
            // Translators: "Settings > Screen effects" is the setting of that name.
            : TR("Over the game's picture, under F.A.P.S's windows. Effects that overlap add up. Settings > Screen effects turns them all off."));
    } else if (chosen.kind == Kind::shot && chosen.index < d.shots.size()) {
        auto& x = d.shots[chosen.index];
        e.text(TR_MARK("Name"), x.name);
        // Translators: a cue is a shot that waits to be called, as an actor waits for theirs. "Cut to a camera shot" is the action
        // of that name.
        e.check(TR_MARK("Cue"), x.cue, TR("Plays only when called - a \"Cut to a camera shot\" action (at a stage's trigger, say) or another mod - "
                                 "for its length. Off, it plays at its place on the timeline."));
        e.row();
        e.time(TR_MARK("Starts"), x.start, 0, 7200);
        e.time(TR_MARK("Lasts"), x.length, timedrag::leastBlock, 7200);
        // Translators: the camera moves over smoothly from the view before, rather than cutting to its own.
        e.time(TR_MARK("Glide in"), x.glide, 0, 30);
        tip(TR("Seconds it moves over from the view before it, as a crane or a dolly would; 0 cuts straight to it."));
        // Translators: how long the camera trails behind what it follows.
        e.time(TR_MARK("Lag"), x.lag, 0, 5);
        tip(TR("Seconds it trails what it follows, as a person holding a camera would; 0 keeps exactly with it."));
        // Where it stands and what it looks at: fixed in the scene, or on someone.
        const auto point = [&](const char* label, Shot::Point& p, bool stands) {
            e.row();
            ImGui::PushID(label);
            const auto id = e.lead(label, 150.f);
            const auto who = p.role < 0 ? std::string(TR("A place in the scene")) : d.roles[static_cast<std::size_t>(p.role)].name;
            // Offsets mean something else on a character than in the scene: a switch between the two starts from a
            // sensible place - in front of the face, or level with the first character's chest.
            const auto choose = [&](int role) {
                if (role == p.role) return;
                step.begin();
                if ((role < 0) != (p.role < 0)) {
                    if (role >= 0) {
                        p.spot = stands ? "head" : p.spot;
                        p.x = 0.f;
                        p.y = stands ? .1f : 0.f;
                        p.z = stands ? -1.4f : 0.f;
                    } else {
                        p.x = 0.f;
                        p.y = stands ? 1.6f : 1.3f;
                        p.z = stands ? -3.f : 0.f;
                    }
                }
                p.role = role;
                e.changed = true;
            };
            if (ImGui::BeginCombo(id.c_str(), who.c_str())) {
                if (ImGui::Selectable(TRL("A place in the scene"), p.role < 0)) choose(-1);
                for (std::size_t i = 0; i < d.roles.size(); ++i)
                    if (ImGui::Selectable((d.roles[i].name + "##" + std::to_string(i)).c_str(), static_cast<int>(i) == p.role)) choose(static_cast<int>(i));
                ImGui::EndCombo();
            }
            if (p.role >= 0) {
                const auto spotId = e.lead(TRC_MARK("place", "at"), roomFor(spCount, spotShown, 120.f), "place");
                const int now = spotIndex(p.spot);
                if (ImGui::BeginCombo(spotId.c_str(), p.spot == "feet" ? TRC("body part", "Feet") : spotShown(now))) {
                    if (ImGui::Selectable(TRLC("body part", "Feet"), p.spot == "feet")) {
                        step.begin();
                        p.spot = "feet";
                        e.changed = true;
                    }
                    for (int i = 0; i < spCount; ++i)
                        if (ImGui::Selectable(spotLabel(i), i == now)) {
                            step.begin();
                            p.spot = spotInfo(i).id;
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            }
            e.drag(TRC_MARK("direction", "Left"), p.x, .01f, -200, 200, "%.2f m", "direction");
            e.drag(TRC_MARK("direction", "Up"), p.y, .01f, -200, 200, "%.2f m", "direction");
            e.drag(TRC_MARK("direction", "Back"), p.z, .01f, -200, 200, "%.2f m", "direction");
            ImGui::PopID();
        };
        // Translators: reads across the fields: Stands [Lyselia] at [Head]: where the camera stands, and below it what it Looks at.
        point(TR_MARK("Stands"), x.eye, true);
        tip(TR("Where the camera stands: a fixed place, from the first character's spot (left, up and behind them), or on someone, "
               "from a part of them in their own directions, so it follows them."));
        point(TR_MARK("Looks at"), x.target, false);
        tip(TR("What it keeps in view: a fixed place, or a part of someone, wherever they go."));
        e.row();
        const auto fromView = [&](Shot& made) {
            std::array<float, 3> eye{}, forward{}, up{};
            if (s.scene.open && camera::view(eye, forward, up) && stage::shotFromView(eye, forward, made)) return true;
            s.say(TR_MARK("Play the scene and fly the camera to where you want it first."), true);
            return false;
        };
        flow.place(skin::buttonWidth(TRL("Stand here")));
        if (skin::button(TRL("Stand here"))) {
            Shot made;
            if (fromView(made)) {
                step.begin();
                x.eye = made.eye;
                e.changed = true;
            }
        }
        tip(TR("Puts the camera where the free camera is now, fixed in the scene."));
        flow.place(skin::buttonWidth(TRL("Look where I look")));
        if (skin::button(TRL("Look where I look"))) {
            Shot made;
            if (fromView(made)) {
                step.begin();
                x.target = made.target;
                e.changed = true;
            }
        }
        tip(TR("Makes it look at whoever the free camera looks at now (their head, chest or hips), or at the place ahead."));
        flow.place(skin::buttonWidth(TRL("Look through it")));
        if (skin::button(TRL("Look through it"))) {
            if (!s.scene.open) s.openScene();
            if (!director::cut(std::to_string(chosen.index + 1), x.length)) s.say(TR_MARK("Save and play the scene to look through its shots."), true);
        }
        tip(TR("Shows the scene through this shot now, for its length, wherever the timeline is."));
        e.row();
        // Translators: "Camera shots direct the free camera" is the setting of that name.
        e.note(skin::quiet, TR("Films the scene when Settings > Camera shots direct the free camera is on. Moving or looking takes the camera."));
    } else if (chosen.kind == Kind::camera && chosen.index < d.cameras.size()) {
        auto& x = d.cameras[chosen.index];
        e.text(TR_MARK("Name"), x.name);
        // Translators: Frames [Lyselia]: whom the camera films, has in its picture.
        roleBox(TRC_MARK("camera", "Frames"), x.role, 150.f, "camera");
        tip(TR("The character this MMD camera films: each shot is laid over their body, so a close-up stays on their face whatever their proportions."));
        // Translators: the camera's, from what it looks at.
        e.slider(TR_MARK("Distance"), x.distance, .25f, 4.f, "%.2fx");
        tip(TR("How far the camera stands from what it looks at, as a multiple of the MMD camera's own distance."));
        e.row();
        e.time(TR_MARK("Starts"), x.start, 0, 7200);
        e.time(TR_MARK("Lasts"), x.length, timedrag::leastBlock, 7200);
        e.time(TRC_MARK("file", "From"), x.in, 0, 7200, "file");
        // Translators: "MMD cameras direct the free camera" is the setting of that name.
        e.note(skin::quiet, TR("Plays when Settings > MMD cameras direct the free camera is on."));
    } else if (chosen.kind == Kind::event && chosen.index < d.events.size()) {
        auto& x = d.events[chosen.index];
        const auto list = actions::list();
        const auto current = std::find_if(list.begin(), list.end(), [&](const auto& a) { return a.id == x.action; });
        const auto id = e.lead(TR_MARK("Action"), roomFor(static_cast<int>(list.size()), [&](int i) { return lang::tr(list[static_cast<std::size_t>(i)].label.c_str()); }, 240.f));
        if (ImGui::BeginCombo(id.c_str(), current == list.end() ? TRF("{action} (its mod is not loaded)", {"action", x.action}).c_str() : lang::tr(current->label).c_str())) {
            std::string group;
            for (const auto& a : list) {
                if (a.group != group) ImGui::TextDisabled("%s", lang::tr(group = a.group).c_str());
                if (ImGui::Selectable(lang::label(a.label + "##" + a.id).c_str(), a.id == x.action)) {
                    step.begin();
                    x.action = a.id;
                    if (x.label == "Action" || x.label.empty()) x.label = a.label;
                    e.changed = true;
                }
                if (!a.available) tip(lang::tr(a.why).c_str());
            }
            ImGui::EndCombo();
        }
        roleBox(TR_MARK("Character"), x.role, 150.f);
        e.check(TR_MARK("Put back after"), x.restore, TR("The change is undone when the scene ends."));
        if (current != list.end() && !current->valueLabel.empty()) {
            e.text(current->valueLabel.c_str(), x.value, 240.f, lang::tr(current->valueHint).c_str());
            // The parts this character really has, from the game.
            const auto actor = x.role >= 0 && static_cast<std::size_t>(x.role) < s.cast.size() ? s.cast[static_cast<std::size_t>(x.role)] : 0;
            if ((x.action == "part.hide" || x.action == "part.show") && actor) {
                flow.place(170.f * s.scale);
                ImGui::SetNextItemWidth(170.f * s.scale);
                if (ImGui::BeginCombo("##partlist", TR("Their parts"))) {
                    for (const auto& part : wardrobe::parts(actor))
                        if (part.group != wardrobe::Group::body && ImGui::Selectable((part.name + "##" + std::to_string(part.key)).c_str(), part.name == x.value)) {
                            step.begin();
                            x.value = part.name;
                            if (x.label == "Action" || x.label.empty() || x.label.rfind("Hide ", 0) == 0 || x.label.rfind("Show ", 0) == 0)
                                x.label = (x.action == "part.hide" ? "Hide " : "Show ") + part.name;
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            }
            if (!current->extraChoices.empty()) {
                const int at = x.extra.empty() ? static_cast<int>(current->extraChoices.size()) - 1 : std::clamp(std::atoi(x.extra.c_str()), 0, static_cast<int>(current->extraChoices.size()) - 1);
                const auto who = e.lead(current->extraLabel.c_str(), 150.f);
                if (ImGui::BeginCombo(who.c_str(), lang::tr(current->extraChoices[static_cast<std::size_t>(at)]).c_str())) {
                    for (std::size_t i = 0; i < current->extraChoices.size(); ++i)
                        if (ImGui::Selectable(lang::label(current->extraChoices[i]).c_str(), static_cast<int>(i) == at)) {
                            step.begin();
                            x.extra = std::to_string(i);
                            e.changed = true;
                        }
                    ImGui::EndCombo();
                }
            } else if (!current->extraLabel.empty()) e.text(current->extraLabel.c_str(), x.extra);
        }
        e.text(TR_MARK("Label"), x.label);
        e.row();
        const auto when = x.section >= 0 && x.section < static_cast<int>(d.sections.size()) ? TRF("When the button of {stage} is pressed", {"stage", d.sections[static_cast<std::size_t>(x.section)].name}) : std::string(TR("At a time"));
        const auto whenId = e.lead(TR_MARK("When"), (std::min)(420.f, roomFor(1, [&](int) { return when.c_str(); }, 260.f)));
        if (ImGui::BeginCombo(whenId.c_str(), when.c_str())) {
            if (ImGui::Selectable(TRL("At a time"), x.section < 0)) {
                step.begin();
                x.section = -1;
                e.changed = true;
            }
            for (std::size_t i = 0; i < d.sections.size(); ++i)
                if (d.sections[i].mode != Section::Mode::once && ImGui::Selectable(TRLF("When the button of {stage} is pressed##{number}", {"stage", d.sections[i].name}, {"number", i}).c_str(), x.section == static_cast<int>(i))) {
                    step.begin();
                    x.section = static_cast<int>(i);
                    e.changed = true;
                }
            ImGui::EndCombo();
        }
        if (x.section < 0) e.time(TR_MARK("Time"), x.time, 0, 7200);
    } else if (chosen.kind == Kind::lock && chosen.index < d.locks.size()) {
        auto& x = d.locks[chosen.index];
        const auto partBox = [&](const char* label, std::string& part) {
            const auto id = e.lead(label, roomFor(spCount, spotShown, 150.f), "hold");
            const int now = (std::max)(0, spotIndex(part));
            if (ImGui::BeginCombo(id.c_str(), spotShown(now))) {
                for (int i = 0; i < spCount; ++i)
                    if (ImGui::Selectable(spotLabel(i), i == now)) {
                        step.begin();
                        part = spotInfo(i).id;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
        };
        // Translators: five fields in a row that read as one sentence: Who [Kliff] with [Left hand] holds [Lyselia] by [Right wrist]
        // and [the first leads, the second follows]. Each word stands before its field, and their order cannot be changed.
        roleBox(TRC_MARK("hold", "Who"), x.role, 130.f, "hold");
        partBox(TRC_MARK("hold", "with"), x.part);
        roleBox(TRC_MARK("hold", "holds"), x.other, 130.f, "hold");
        partBox(TRC_MARK("hold", "by"), x.otherPart);
        // Translators: ends that sentence. The one who leads moves as animated, the one who follows is moved after them.
        static const char* const movers[]{TR_MARK("the second leads, the first follows"), TR_MARK("the first leads, the second follows"), TR_MARK("they meet half way"),
                                          TR_MARK("neither moves, only spacing")};
        int mover = static_cast<int>(x.mover);
        const auto moverId = e.lead(TRC_MARK("hold", "and"), roomFor(movers, 230.f), "hold");
        if (combo(moverId.c_str(), &mover, movers)) {
            step.begin();
            x.mover = static_cast<Lock::Mover>(mover);
            e.changed = true;
        }
        tip(TR("Who leads. The one who follows has that part of their body taken over: its arm, leg, neck or body goes wherever the "
               "leader's part goes, every moment, instead of where its own animation would put it."));
        if (s.scene.open && chosen.index < s.scene.lockGaps.size()) {
            const float gap = s.scene.lockGaps[chosen.index];
            char apart[32];
            if (std::isnan(gap)) e.note(skin::quiet, TR("Not holding at this moment."));
            else {
                std::snprintf(apart, sizeof apart, "%.0f", gap * 1000.f);
                e.note(std::abs(gap - x.gap) < .015f ? skin::good : skin::bad, TRF("Holding: {gap} mm apart", {"gap", apart}).c_str());
            }
        }
        e.row();
        e.time(TR_MARK("Starts"), x.start, 0, 7200);
        e.time(TR_MARK("Lasts"), x.length, timedrag::leastBlock, 7200);
        e.time(TR_MARK("Blend in"), x.blendIn, 0, 10);
        e.time(TRC_MARK("blend", "out"), x.blendOut, 0, 10, "blend");
        e.slider(TR_MARK("Strength"), x.strength, 0, 1, "%.2f");
        // Translators: how far the body gives way to the pull of a hold.
        e.slider(TR_MARK("Body gives"), x.give, 0, 1, "%.2f");
        tip(TR("Once the held arm or leg reaches the end of its range, how much the rest of the body goes with it. 0: the limb "
               "stops there. 1: the collarbone and back bend as a person's would; someone lying down arches, hips lifting, "
               "when a leg is lifted over them."));
        e.row();
        float gapMm = x.gap * 1000.f;
        const float gapWas = x.gap;
        // Translators: the space left between what holds and what is held.
        const auto gapId = e.lead(TR_MARK("Gap"), 84.f);
        if (number(gapId.c_str(), gapMm, .5f, -100.f, 500.f, "%.0f mm")) {
            x.gap = gapMm / 1000.f;
            e.changed = true;
        }
        e.watch(x.gap, gapWas);
        tip(TR("Space left between the two surfaces. 0 touches; more hovers; less presses in."));
        e.drag(TR_MARK("Spacing up to"), x.spacing, .01f, 0, 3, "%.2f m");
        tip(TR("How far the scene may move a character so the parts can meet when an arm or leg is too short. 0 keeps everyone where the pack puts them."));
        // Translators: three fields that read on: Nudge left [0.010 m] up [0.000 m] forward [0.000 m].
        e.drag(TR_MARK("Nudge left"), x.x, .002f, -1, 1, "%.3f m");
        e.drag(TRC_MARK("direction", "up"), x.y, .002f, -1, 1, "%.3f m", "direction");
        e.drag(TRC_MARK("direction", "forward"), x.z, .002f, -1, 1, "%.3f m", "direction");
        tip(TR("Moves where they meet, seen from the second character."));
        e.text(TR_MARK("Label"), x.label, 300.f, describeLock(d, x).c_str());
    } else if (chosen.kind == Kind::face && chosen.index < d.expressions.size()) {
        auto& x = d.expressions[chosen.index];
        // Translators: three fields that read as one sentence: Who [Lyselia] looks [happy] moving [whole face].
        roleBox(TRC_MARK("expression", "Who"), x.role, 130.f, "expression");
        {
            const auto& all = faceNames();
            const auto id = e.lead(TRC_MARK("expression", "looks"), roomFor(static_cast<int>(all.size()), [&](int i) { return lang::trc("expression", all[static_cast<std::size_t>(i)].c_str()); }, 150.f), "expression");
            if (ImGui::BeginCombo(id.c_str(), faceShown(x.face).c_str())) {
                for (const auto& name : all)
                    if (ImGui::Selectable(lang::labelc("expression", name.c_str()), name == x.face)) {
                        step.begin();
                        x.face = name;
                        if (name == "mouth open") x.part.clear();  // always the mouth
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
        }
        tip(TR("One of the game's own expressions, as that character's face makes it. Mouth open moves the jaw and lips alone, so it "
               "goes with any other expression."));
        if (x.face != "mouth open") {
            const auto& all = faceParts();
            const auto shown = [](const std::string& part) { return part.empty() ? TRC("part of the face", "whole face") : lang::trc("part of the face", part.c_str()); };
            const auto id = e.lead(TRC_MARK("expression", "moving"), roomFor(static_cast<int>(all.size()), [&](int i) { return shown(all[static_cast<std::size_t>(i)]); }, 120.f), "expression");
            if (ImGui::BeginCombo(id.c_str(), shown(x.part))) {
                for (const auto& part : all)
                    if (ImGui::Selectable(part.empty() ? TRLC("part of the face", "whole face") : lang::labelc("part of the face", part.c_str()), part == x.part)) {
                        step.begin();
                        x.part = part;
                        e.changed = true;
                    }
                ImGui::EndCombo();
            }
            tip(TR("The whole face, or its brows, its eyes or its mouth alone, the rest of the face staying as the game has it. "
                   "An MMD morph's face moves the part the morph moves: a smirk the mouth, smiling brows the brows."));
        }
        e.slider(TR_MARK("Strength"), x.strength, 0, 1, "%.2f");
        tip(TR("How much of the expression shows at its fullest: 0 none, 1 all of it. Overlapping expressions add together."));
        e.check(TR_MARK("Play its motion"), x.play, TR("Plays the expression's own movement - its blinks and twitches - over and over. Off, the face holds the "
                                              "expression at its strongest."));
        e.row();
        e.time(TR_MARK("Starts"), x.start, 0, 7200);
        e.time(TR_MARK("Lasts"), x.length, timedrag::leastBlock, 7200);
        const auto easeBox = [&](const char* label, Expression::Ease& how) {
            const auto shown = [](int i) { return lang::trc("easing", easeName(static_cast<Expression::Ease>(i))); };
            const auto id = e.lead(label, roomFor(5, shown, 110.f));
            if (ImGui::BeginCombo(id.c_str(), shown(static_cast<int>(how)))) {
                for (int i = 0; i <= 4; ++i) {
                    const auto option = static_cast<Expression::Ease>(i);
                    if (ImGui::Selectable(lang::labelc("easing", easeName(option)), option == how)) {
                        step.begin();
                        how = option;
                        e.changed = true;
                    }
                }
                ImGui::EndCombo();
            }
        };
        e.time(TR_MARK("Fade in"), x.fadeIn, 0, 30);
        // Translators: reads on from the field before it: Fade in [0.50 s] eased [Smooth].
        easeBox(TR_MARK("eased"), x.easeIn);
        e.time(TR_MARK("Fade out"), x.fadeOut, 0, 30);
        easeBox(TR_MARK("eased") " ", x.easeOut);
        // Translators: Even, Smooth, Slow start, Slow end and Snap are the choices in that list.
        tip(TR("How it comes and goes: Even at a steady pace, Smooth easing at both ends, Slow start creeping in, Slow end settling, Snap "
               "quick then easing to its fullest."));
        e.text(TR_MARK("Label"), x.label, 220.f, faceShown(x.face).c_str());
        // The expression's strength over its length, as it will play.
        {
            const ImVec2 size{260.f * s.scale, 86.f * s.scale};
            flow.place(size.x);
            const auto at = ImGui::GetCursorScreenPos();
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddRectFilled(at, {at.x + size.x, at.y + size.y}, IM_COL32(44, 12, 52, 255), 8.f * s.scale);
            const float high = at.y + 8.f * s.scale, low = at.y + size.y - 8.f * s.scale;
            draw->AddLine({at.x + 6, low}, {at.x + size.x - 6, low}, lineColour);
            draw->AddLine({at.x + 6, high}, {at.x + size.x - 6, high}, IM_COL32(112, 52, 112, 90));
            ImVec2 last{};
            for (int k = 0; k <= 80; ++k) {
                const float t = x.start + x.length * static_cast<float>(k) / 80.f;
                const float w = x.weightAt(t);
                const ImVec2 point{at.x + 6 + (size.x - 12) * static_cast<float>(k) / 80.f, low - (low - high) * w};
                if (k) draw->AddLine(last, point, IM_COL32(255, 205, 92, 255), 2.f);
                last = point;
            }
            // Translators: over a small graph of how strongly an expression shows from its start to its end.
            draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {at.x + 10, at.y + 6}, quietColour, TR("strength over its length"), nullptr, size.x - 16.f);
            ImGui::Dummy(size);
        }
    } else if (chosen.kind == Kind::section && chosen.index < d.sections.size()) {
        auto& x = d.sections[chosen.index];
        e.text(TR_MARK("Name"), x.name);
        // Translators: "It" is the stage, and the list behind it ends the sentence: It [plays once].
        static const char* const modes[]{TR_MARK("plays once"), TR_MARK("loops until its button"), TR_MARK("holds until its button")};
        const auto modeId = e.lead(TRC_MARK("stage", "It"), roomFor(modes, 200.f), "stage");
        int mode = static_cast<int>(x.mode);
        if (combo(modeId.c_str(), &mode, modes)) {
            step.begin();
            x.mode = static_cast<Section::Mode>(mode);
            e.changed = true;
        }
        if (x.mode != Section::Mode::once) {
            e.text(TR_MARK("Button"), x.button, 140.f, d.button == "Next stage" ? TRC("button", "Next stage") : d.button.c_str());
            // Translators: {next} and {this} are typed just so, in any language.
            tip(TR("What its button says. Left empty, it says what the pack's buttons say. {next} puts in the next stage's name and "
                   "{this} this one's, so \"Play {next}\" reads \"Play Groove\"."));
        }
        e.row();
        {
            const bool before = e.changed;
            e.changed = false;
            e.time(TR_MARK("Ends"), x.end, x.start + timedrag::leastStage, 7200);
            tip(TR("Moves the stage's end by itself. Dragged on the timeline, it takes along the blocks that begin or end there."));
            // Set past the stages after it, it pushes them along. Taken back in the same go, they come back with it.
            if (e.changed && step.open() && step.before().sections.size() == d.sections.size())
                for (std::size_t i = chosen.index + 1; i < d.sections.size(); ++i) d.sections[i].end = step.before().sections[i].end;
            e.changed |= before;
        }
        if (x.mode == Section::Mode::loop) {
            e.check(TR_MARK("Finish the loop first"), x.finish, TR("The button lets this turn of the loop play out. Otherwise the scene blends on at once."));
            const auto needsBlend = [&](const Clip& clip) {
                return clip.loopBlend == 0.f && clip.start <= x.start + 1e-4f && clip.start + clip.length >= x.end - 1e-4f;
            };
            flow.place(skin::buttonWidth(TRL("Smooth stage loop")));
            ImGui::BeginDisabled(std::none_of(d.clips.begin(), d.clips.end(), needsBlend));
            if (skin::button(TRL("Smooth stage loop"))) {
                step.begin();
                for (auto& clip : d.clips)
                    if (needsBlend(clip)) clip.loopBlend = .12f;
                e.changed = true;
            }
            ImGui::EndDisabled();
            tip(TR("Add a 0.12 s loop blend to clips that span this stage and have no loop blend set."));
        }
        e.slider(TR_MARK("Speed"), x.speed, .1f, 4.f, "%.2fx");
        tip(TR("How fast the whole stage plays: its animations, holds, actions and sounds alike. Sounds keep their pitch."));
        char length[32], played[32];
        std::snprintf(length, sizeof length, "%.2f", x.end - x.start);
        std::snprintf(played, sizeof played, "%.2f", playedLength(x));
        e.note(skin::quiet, TRF("{length} s long, plays in {played} s", {"length", length}, {"played", played}).c_str());
        e.row();
        e.note(skin::quiet, TR("Click a stage's name on the timeline to rename it; drag its right edge to move the join."));
        // The speed curve beside, or below when there is no room.
        float wide = 360.f * s.scale, presets = ImGui::CalcTextSize(TR("Speed curve")).x;
        for (const auto& preset : Section::presets()) presets += ImGui::GetStyle().ItemSpacing.x + skin::buttonWidth(lang::labelc("speed curve", preset.name));
        flow.place((std::max)(wide, presets));
        curveEditor(x, e.changed);
    } else if (chosen.kind == Kind::role && chosen.index < d.roles.size()) {
        auto& x = d.roles[chosen.index];
        e.text(TR_MARK("Name"), x.name);
        {
            // Translators: ends the sentence "Part for [a woman]": whom a character of the pack is meant for.
            static const char* const kinds[]{TR_MARK("anyone"), TR_MARK("a man"), TR_MARK("a woman")};
            int kind = x.sex == "male" ? 1 : x.sex == "female" ? 2 : 0;
            const auto id = e.lead(TR_MARK("Part for"), roomFor(kinds, 110.f));
            if (combo(id.c_str(), &kind, kinds)) {
                step.begin();
                x.sex = kind == 1 ? "male" : kind == 2 ? "female" : "";
                e.changed = true;
                s.fillCast();
            }
            const auto guessed = roleSex(d, chosen.index);
            tip(x.sex.empty() && !guessed.empty()
                    ? (guessed == "male" ? TR("Whose part this is, for the cast. Its name or clips say a man's, so men are cast in it first.")
                                         : TR("Whose part this is, for the cast. Its name or clips say a woman's, so women are cast in it first."))
                    : TR("Whose part this is, for the cast: the player and the people nearby are given parts made for them first."));
        }
        e.drag(TRC_MARK("direction", "Left"), x.x, .005f, -50, 50, "%.2f m", "direction");
        e.drag(TRC_MARK("direction", "Back"), x.z, .005f, -50, 50, "%.2f m", "direction");
        e.drag(TRC_MARK("angle", "Turn"), x.yaw, .5f, -360, 360, "%.0f deg", "angle");
        e.note(skin::quiet, TR("Where they stand, from the first character."));
        ruleControls(e, chosen.index, then);
    } else {
        e.text(TR_MARK("Pack name"), d.name, 220.f);
        e.text(TR_MARK("Author"), d.author, 150.f);
        e.text(TR_MARK("Version"), d.version, 70.f);
        {
            // Translators: ends the sentence "At the end [go back to the start]": what the pack does.
            static const char* const endings[]{TR_MARK("go back to the start"), TR_MARK("stay where it ends"), TR_MARK("loop")};
            int ending = static_cast<int>(d.ending);
            const auto id = e.lead(TR_MARK("At the end"), roomFor(endings, 170.f));
            if (combo(id.c_str(), &ending, endings)) {
                step.begin();
                d.ending = static_cast<Pack::Ending>(ending);
                e.changed = true;
            }
        }
        // Translators: what is written on the pack's buttons: Buttons say [Next stage].
        e.text(TR_MARK("Buttons say"), d.button, 150.f, TRC("button", "Next stage"));
        tip(TR("The wording of every section's button, unless a section has its own."));
        e.row();
        // As wide as there is room for, up to a long line.
        const float label = ImGui::CalcTextSize(TR("About")).x + 5.f * s.scale;
        // Translators: what its author says about the pack.
        e.text(TR_MARK("About"), d.about, std::clamp((ImGui::GetContentRegionAvail().x - label) / s.scale - 8.f, 160.f, 900.f));
        tagControls(e, d, then);
    }
    if (chosen.kind != Kind::none) {
        // What is done to the selection.
        const auto press = [&](const char* label, const char* help, bool can = true) {
            flow.place(skin::buttonWidth(label));
            ImGui::BeginDisabled(!can);
            const bool pressed = skin::button(label);
            ImGui::EndDisabled();
            tip(help);
            return pressed;
        };
        const bool only = chosen.kind == Kind::role && d.roles.size() == 1;
        e.row();
        if (blocksSelected()) {
            if (press(TRLC("button", "Split"), TR("Cuts what is selected in two at the playhead. Ctrl+K does the same."), canSplit())) then = splitSelected;
            if (press(TRLC("button", "Copy"), TR("Copies what is selected, to paste at the playhead: here, or in another pack. Ctrl+C copies too, and Ctrl+X takes it away as well."))) then = copySelected;
            if (press(TRLC("button", "Duplicate##blocks"), TR("Puts the same again right after what is selected. Ctrl+J does the same."))) then = duplicateSelected;
        } else if (chosen.kind == Kind::section) {
            if (press(TRL("Select its blocks"), TR("Selects every block that begins in this stage, to move, copy or delete them together."))) then = [] { selectBlocksOf(chosen); };
        } else if (press(TRL("Select their blocks"), TR("Selects every animation and expression of this character, to move, copy or delete them together."))) then = [] { selectBlocksOf(chosen); };
        if (!only && press(TRLC("button", "Delete"), TR("Takes the selection away. Delete on the keyboard does the same; Ctrl+Z brings it back."))) then = removeSelected;
    }
    if (e.changed) s.changed();
    if (then) then();
    claimPopup();
}

// The playhead as a number, beside Play: where it is, to drag or to type.
void playheadBox(Flow& flow) {
    auto& s = studio();
    const auto unit = prefs().unit;
    const float last = (std::max)(s.draft.duration(), .01f), wide = 88.f * s.scale;
    // Translators: behind the playhead's time, how long the scene is: [3.20 s] of 12.00 s.
    const auto whole = TRF("of {time}", {"time", timedrag::timeText(s.draft.duration(), unit)});
    flow.place(wide + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(whole.c_str()).x);
    ImGui::SetNextItemWidth(wide);
    // What is typed waits until it is done, or the scene would run through every time on the way to it.
    static float at = 0.f;
    static bool typing = false;
    if (!typing) at = playhead();
    const bool moved = timeNumber("##playhead", at, 0.f, last);
    typing = ImGui::TempInputIsActive(ImGui::GetItemID());
    if ((moved && !typing) || ImGui::IsItemDeactivatedAfterEdit()) {
        s.openScene();
        scrubTo(at);
        lookAtMoment(at);
    }
    if (ImGui::IsItemActivated()) arrowsScrub = true;
    tip(TR("Where the playhead is. Drag it, or double-click to type a time."));
    ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::TextDisabled("%s", whole.c_str());
}

// Snapping, the music's beats, and whether times show in seconds or frames. The player's own: none of it is in the pack.
void snapTools(Flow& flow) {
    auto& s = studio();
    auto& kept = prefs();
    const auto tick = [&](const char* label, bool& on) {
        flow.place(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x);
        return ImGui::Checkbox(label, &on);
    };
    // Translators: what is dragged on the timeline jumps to edges near it and stays there.
    if (tick(TRLC("timeline", "Snap"), kept.snap)) config::save(L"Studio", L"Snap", kept.snap ? 1 : 0, 1);
    tip(TR("What you drag is caught by the edges of blocks on every lane, the stages' ends, the playhead and the start, and lands on whole "
           "frames while times show as frames. Expressions crowded together catch once you zoom in on them. Hold Alt to drag past them all."));
    // Translators: the view goes along with the playhead.
    if (tick(TRLC("timeline", "Follow"), kept.follow)) config::save(L"Studio", L"Follow", kept.follow ? 1 : 0, 1);
    tip(TR("While the scene plays, the view goes along with the playhead. Move the view yourself and it stays there until the playhead is back in it."));
    // Translators: to scrub is to drag the playhead back and forth.
    if (tick(TRL("Scrub sound"), kept.scrubSound)) config::save(L"Studio", L"ScrubSound", kept.scrubSound ? 1 : 0, 1);
    tip(TR("While you drag the playhead, or step it with the arrow keys, a moment of the pack's sounds there is heard. Off, the playhead moves in silence."));
    auto& m = music();
    char tempo[16];
    std::snprintf(tempo, sizeof tempo, "%.4g", m.beats.perMinute);
    // Translators: the beats of the music; behind them how many a minute.
    const auto name = m.on && m.beats.perMinute > 0.f ? TRLF("Beats {tempo}###beats", {"tempo", tempo}) : std::string(TRL("Beats###beats"));
    flow.place(skin::buttonWidth(name.c_str()));
    if (skin::button(name.c_str())) ImGui::OpenPopup("beats");
    tip(TR("The music's beats, to drag blocks to."));
    if (ImGui::BeginPopup("beats")) {
        const auto label = [&](const char* text) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", text);
            beside(110.f);
            ImGui::SetNextItemWidth(130.f * s.scale);
        };
        ImGui::BeginDisabled(m.beats.perMinute <= 0.f);
        if (ImGui::Checkbox(TRL("Snap to the beats"), &m.on)) m.save();
        ImGui::EndDisabled();
        label(TR("Tempo"));
        if (number("##tempo", m.beats.perMinute, .1f, 0.f, 400.f, TR("%.1f a minute"))) m.on = m.beats.perMinute > 0.f;
        if (ImGui::IsItemDeactivatedAfterEdit()) m.save();
        label(TR("First beat at"));
        timeNumber("##first", m.beats.first, 0.f, 7200.f);
        if (ImGui::IsItemDeactivatedAfterEdit()) m.save();
        // The moment the button goes down, not up, is the beat.
        // Translators: a button to press in time with the music, and how often it has been.
        skin::button(m.taps.empty() ? TRL("Tap###tap") : TRLF("Tap ({count})###tap", {"count", m.taps.size()}).c_str());
        if (ImGui::IsItemActivated()) {
            if (!s.scene.playing) s.say(TR_MARK("Play the music, then press Tap on each beat."), true);
            else {
                const double now = s.scene.time;
                if (!m.taps.empty() && (now <= m.taps.back() || now > m.taps.back() + 3.)) m.taps.clear();
                m.taps.push_back(now);
                if (timedrag::beatsFromTaps(m.taps, m.beats)) {
                    m.on = true;
                    m.save();
                }
            }
        }
        ImGui::SameLine();
        if (skin::button(TRL("First beat at the playhead"))) {
            m.beats.first = playhead();
            m.save();
        }
        // Said here rather than in a tip, which would lie over the panel while Tap is pressed.
        // Translators: Tap is the button of that name. Break the line where about half of it has been said.
        const std::string how = TR("Tap: play the music and press it on each beat. After four it has the\ntempo; the longer you go on, the closer it comes.");
        const auto half = how.find('\n');
        ImGui::TextColored(skin::quiet, "%s", how.substr(0, half).c_str());
        if (half != how.npos) ImGui::TextColored(skin::quiet, "%s", how.c_str() + half + 1);
        ImGui::TextColored(skin::quiet, TR("Kept for this pack on your computer, not in the pack."));
        ImGui::EndPopup();
    }
    // Translators: how times are shown: in seconds, or in frames, so many a second.
    const auto shown = [](int frames) { return frames > 0 ? TRF("Frames ({rate})", {"rate", frames}) : std::string(TR("Seconds")); };
    const float wide = (std::max)(ImGui::CalcTextSize(shown(30).c_str()).x, ImGui::CalcTextSize(shown(0).c_str()).x) + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 2.f;
    flow.place(wide);
    ImGui::SetNextItemWidth(wide);
    if (ImGui::BeginCombo("##times", shown(kept.unit.frames).c_str())) {
        for (const int frames : {0, 24, 30, 60})
            if (ImGui::Selectable(shown(frames).c_str(), frames == kept.unit.frames)) {
                kept.unit.frames = frames;
                config::save(L"Studio", L"Frames", frames, 0);
            }
        ImGui::EndCombo();
    }
    tip(TR("How times show and are typed all over the Studio: in seconds, or in frames, so many a second (MMD has 30). Packs keep seconds either way."));
}

// The view taken along by hand: by the lanes where they are empty, or from anywhere on them with the middle button.
struct Pan {
    int button = -1;  // the one that holds it; -1 for none
    bool moved = false, along = true;
    double at = 0.;   // the second under the pointer as it went down,
    ImVec2 from;      // where that was,
    float down = 0.f; // and how far down the lanes stood
} pan;
void panBegin(const Canvas& c, int button) {
    const auto mouse = ImGui::GetIO().MousePos;
    pan = {button, false, mouse.x >= c.left, c.seconds(mouse.x), mouse, ImGui::GetScrollY()};
}
void panFollow(const Canvas& c) {
    if (pan.button < 0) return;
    const auto& io = ImGui::GetIO();
    if (!ImGui::IsMouseDown(pan.button)) {
        pan = {};
        return;
    }
    if (!ImGui::IsMousePosValid()) return;
    const float slack = pan.button == 0 ? 4.f * studio().scale : 1.f;
    pan.moved = pan.moved || std::abs(io.MousePos.x - pan.from.x) > slack || std::abs(io.MousePos.y - pan.from.y) > slack;
    if (!pan.moved) return;
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    // What was under the pointer stays under it, as far as the view goes.
    auto to = sight.now();
    if (pan.along) {
        to.scroll = timeview::kept(pan.at - (io.MousePos.x - c.left) / pps(), to.perSecond, sceneEnd(studio().draft), lanesWide);
        look(to, true);
    }
    ImGui::SetScrollY(std::clamp(pan.down - (io.MousePos.y - pan.from.y), 0.f, ImGui::GetScrollMaxY()));
}

// The overview's box while it is dragged.
struct Overviewed {
    bool on = false, moved = false;
    timedrag::Part part = timedrag::Part::whole;
    timeview::Look was;
    double extent = 1.;
    float from = 0.f;  // where the pointer went down
} overviewed;

// Along the top of the lanes, and always in sight there: zooming and fitting over the names; the whole scene in a strip,
// with the part in view as a box to drag; and the ruler, to scrub on.
void header(const Canvas& c, const Rows& rows, float y) {
    auto& s = studio();
    auto& d = s.draft;
    auto* draw = ImGui::GetWindowDrawList();
    const auto& io = ImGui::GetIO();
    const float scale = s.scale, thin = rows.thin, strip = rows.strip, right = c.right();
    {
        const int first = draw->VtxBuffer.Size;
        draw->AddRectFilled({c.origin.x, y}, {right, y + rows.head()}, IM_COL32(34, 8, 42, 255), 12.f * scale, ImDrawFlags_RoundCornersTop);
        draw->AddRectFilled({c.left, y + 2.f * scale}, {right, y + strip - 1.f * scale}, IM_COL32(58, 18, 64, 255), 4.f * scale);
        for (std::size_t i = 1; i < d.sections.size(); i += 2) {
            const timeview::Overview all{c.left, c.width, sceneEnd(d)};
            draw->AddRectFilled({static_cast<float>(all.x(d.sections[i].start)), y + 2.f * scale}, {static_cast<float>(all.x(d.sections[i].end)), y + strip - 1.f * scale}, IM_COL32(88, 34, 94, 255));
        }
        skin::backdrop(draw, first, draw->VtxBuffer.Size);
    }

    // Zoom and fit, in the corner over the names.
    {
        const float gap = 3.f * scale, tall = rows.head() - 8.f * scale, narrow = 24.f * scale, fit = c.left - c.origin.x - (narrow + gap) * 2.f - 12.f * scale;
        const auto place = [&](float x) { ImGui::SetCursorScreenPos({x, y + 4.f * scale}); };
        const auto zoom = [&](double factor) {
            // About the playhead while it shows, or the middle of the view.
            const double x = sight.going().x(playhead());
            look(timeview::zoomed(sight.now(), sight.going(), factor, x >= 0. && x <= lanesWide ? x : lanesWide * .5, sceneEnd(d), lanesWide));
        };
        place(c.origin.x + 6.f * scale);
        if (skin::button("-##zoom", {narrow, tall})) zoom(1. / 1.5);
        tip(TR("Zoom out. The wheel over the timeline zooms too, about the pointer."));
        place(c.origin.x + 6.f * scale + narrow + gap);
        if (skin::button(TRLC("timeline", "Fit"), {fit, tall})) ImGui::OpenPopup("fit");
        tip(TR("Fit the whole scene, a stage or the selection into view."));
        place(c.origin.x + 6.f * scale + narrow + gap + fit + gap);
        if (skin::button("+##zoom", {narrow, tall})) zoom(1.5);
        tip(TR("Zoom in. The wheel over the timeline zooms too, about the pointer."));
        if (ImGui::BeginPopup("fit")) {
            // Translators: what is fitted into view.
            if (ImGui::Selectable(TRL("Everything"))) lookAt({0., sceneEnd(d)});
            if (ImGui::Selectable(TRL("This stage"), false, d.sections.empty() ? ImGuiSelectableFlags_Disabled : 0)) lookAt(stageSpan());
            tip(TR("The stage selected, or the one the playhead is in."));
            std::pair<double, double> span;
            const bool any = selectionSpan(span);
            if (ImGui::Selectable(TRL("The selection"), false, any ? 0 : ImGuiSelectableFlags_Disabled)) lookAt(span);
            ImGui::EndPopup();
        }
    }

    // The overview.
    {
        const double extent = overviewed.on ? overviewed.extent : sceneEnd(d);
        const timeview::Overview all{c.left, c.width, extent};
        float x0 = 0.f, x1 = 0.f;
        const auto box = [&] {
            x0 = static_cast<float>(all.x(sight.now().scroll));
            x1 = static_cast<float>(all.x(sight.now().seconds(lanesWide)));
        };
        box();
        ImGui::SetCursorScreenPos({c.left, y});
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
        ImGui::InvisibleButton("overview", {c.width, strip});
        ImGui::PopItemFlag();
        const float mouse = io.MousePos.x, end = 6.f * scale;
        const auto partAt = [&](float x) {
            // The ends of a box too narrow for them lie just outside it.
            const float in = x1 - x0 > end * 4.f ? end : 0.f;
            if (x >= x0 - end && x <= x0 + in) return timedrag::Part::start;
            if (x >= x1 - in && x <= x1 + end) return timedrag::Part::end;
            return timedrag::Part::whole;
        };
        const bool over = ImGui::IsItemHovered();
        if (ImGui::IsItemActivated()) {
            overviewed = {true, false, partAt(mouse), sight.now(), extent, mouse};
            if (overviewed.part == timedrag::Part::whole && (mouse < x0 || mouse > x1)) {
                // Beside the box the view goes there, and on with the pointer.
                auto to = sight.now();
                to.scroll = timeview::kept(all.seconds(mouse) - lanesWide * .5 / to.perSecond, to.perSecond, extent, lanesWide);
                look(to);
                overviewed.was = to;
            } else if (overviewed.part != timedrag::Part::whole) {
                // By an end, it is the box as seen: no more than the scene.
                const double from = (std::max)(0., sight.now().scroll), to = (std::min)(extent, sight.now().seconds(lanesWide));
                if (to > from) overviewed.was = {lanesWide / (to - from), from};
            }
        }
        if (overviewed.on && !ImGui::IsItemActive()) overviewed = {};
        if (overviewed.on) {
            overviewed.moved = overviewed.moved || std::abs(mouse - overviewed.from) > 2.f * scale;
            if (overviewed.moved) look(timeview::pulled(overviewed.was, overviewed.part, (mouse - overviewed.from) / c.width * extent, extent, lanesWide), true);
        }
        if (over && ImGui::IsMouseDoubleClicked(0)) {
            overviewed = {};
            lookAt({0., sceneEnd(d)});
        }
        const auto part = overviewed.on ? overviewed.part : partAt(mouse);
        if (over || overviewed.on) ImGui::SetMouseCursor(part == timedrag::Part::whole ? ImGuiMouseCursor_Hand : ImGuiMouseCursor_ResizeEW);
        if (!overviewed.on) tip(TR("The whole scene. Drag the box to move the view and its ends to zoom, click beside it to go there, double-click for everything."));
        box();
        x1 = (std::max)(x1, x0 + 3.f * scale);
        const float top = y + 1.f * scale, bottom = y + strip;
        // Where there is something: every block a hair on the strip.
        const auto trace = [&](const auto& list, float at, ImU32 colour) {
            for (const auto& x : list) {
                const float a = static_cast<float>(all.x(x.start)), b = static_cast<float>(all.x(static_cast<double>(x.start) + x.length));
                draw->AddRectFilled({a, at}, {(std::max)(b, a + 1.f), at + 2.f * scale}, colour);
            }
        };
        trace(d.clips, y + 3.5f * scale, IM_COL32(250, 118, 138, 190));
        trace(d.sounds, y + 6.f * scale, IM_COL32(244, 214, 226, 170));
        trace(d.expressions, y + 8.5f * scale, IM_COL32(255, 224, 168, 150));
        const bool lit = over || overviewed.on;
        draw->AddRectFilled({x0, top}, {x1, bottom}, IM_COL32(255, 241, 232, lit ? 60 : 38), 3.f * scale);
        draw->AddRect({x0, top}, {x1, bottom}, lit ? playColour : quietColour, 3.f * scale, 0, 1.4f * scale);
        const float at = static_cast<float>(all.x(playhead()));
        draw->AddLine({at, top}, {at, bottom}, playColour, 1.5f * scale);
    }
    y += strip;

    // Ruler. Click or drag to scrub: the playhead goes to the pointer, or with it when it is taken by its handle.
    ImGui::SetCursorScreenPos({c.left, y});
    ImGui::InvisibleButton("ruler", {c.width, thin});
    if (ImGui::IsItemActivated()) {
        take(c, Kind::none, 0, timedrag::Part::whole);
        carry(c);
    }
    if (holding(Kind::none, 0) || (ImGui::IsItemHovered() && std::abs(io.MousePos.x - c.x(playhead())) <= 6.f * scale)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    const float finish = d.duration();
    if (finish > 0.f && std::abs(io.MousePos.x - c.x(finish)) <= 5.f * scale)
        remark(d.repeat ? TRF("The scene ends here, at {time}, and goes back to its start.", {"time", timeSaid(finish)})
                        : TRF("The scene ends here, at {time}. Nothing plays past this line.", {"time", timeSaid(finish)}));
    draw->PushClipRect({c.left, y}, {right, y + thin}, true);
    const auto unit = prefs().unit;
    const auto ticks = timedrag::ticksFor(pps(), 60.f * scale, 7.f * scale, unit);
    const double mark = ticks.step / ticks.parts, scroll = (std::max)(0., sight.now().scroll);
    for (auto k = static_cast<long long>(std::floor(scroll / mark)); c.x(static_cast<double>(k) * mark) < right; ++k) {
        const double t = static_cast<double>(k) * mark;
        const float x = c.x(t);
        if (k % ticks.parts != 0) {
            draw->AddLine({x, y + thin * .78f}, {x, y + thin}, lineColour);
            continue;
        }
        char text[24];
        if (unit.frames > 0) std::snprintf(text, sizeof text, "%.0f f", t * unit.frames);
        else if (t >= 60) std::snprintf(text, sizeof text, "%d:%04.1f", static_cast<int>(t + 1e-6) / 60, std::fmod(t + 1e-6, 60.));
        else std::snprintf(text, sizeof text, ticks.step < 1 ? "%.2f" : "%.0f", t);
        draw->AddLine({x, y + thin * .6f}, {x, y + thin}, lineColour);
        draw->AddText({x + 4, y + 3}, quietColour, text);
    }
    // The music's beats, while drags are caught by them and they are not too close to tell apart.
    if (const auto& m = music(); m.on && m.beats.period() * pps() >= 5.f * scale)
        for (double t = m.beats.nearest(scroll); c.x(t) < right; t += m.beats.period()) draw->AddCircleFilled({c.x(t), y + thin * .86f}, 2.2f * scale, ImGui::GetColorU32(skin::coral));
    // Where the scene ends, and that it goes back to its start from there.
    if (finish > 0.f) {
        const float x = c.x(finish);
        draw->AddLine({x, y}, {x, y + thin}, labelColour, 2.f * scale);
        if (d.repeat) goesBack(c.x(0.), x, y + thin - 2.5f * scale);
        else draw->AddTriangleFilled({x, y}, {x - 7.f * scale, y + 4.f * scale}, {x, y + 8.f * scale}, labelColour);
    }
    const float px = c.x(playhead());
    draw->AddLine({px, y}, {px, y + thin}, playColour, 1.5f * scale);
    draw->AddTriangleFilled({px - 6.f * scale, y}, {px + 6.f * scale, y}, {px, y + 9.f * scale}, playColour);
    draw->PopClipRect();
}

// How a clip begins, ends and holds, in words, for the part of it the pointer is on: what roleAt plays, so nobody has to
// know it by heart.
std::string clipSays(const Pack& d, const Clip& x, const arrange::Source& source, const arrange::ClipRules& rules, double at, double close) {
    using arrange::Ease;
    const float end = arrange::endOf(x);
    const auto name = [&](std::size_t i) { return d.clips[i].name; };
    if (!source.there) return TR("Its animation is not in the pack, so nothing plays here.");
    for (const auto& stage : d.sections)
        if (stage.mode == Section::Mode::loop && stage.end > x.start + .02f && stage.end < end - .02f && std::abs(at - stage.end) <= close)
            return TRF("The stage {stage} goes back to its start here. The rest of this clip plays once the scene moves on.", {"stage", stage.name});
    if (rules.gap > 0.f && at >= end - close)
        return TRF("There is a gap of {time} before {clip}, and in it the body starts back to the game's own pose. Move the two together to close it.", {"time", timeSaid(rules.gap)}, {"clip", name(rules.after)});
    if (at <= (std::max)(static_cast<double>(rules.in.to), x.start + close) && at < rules.out.from) {
        switch (rules.in.ease) {
        case Ease::game:
            // Translators: "for {time}" is how long the change takes, here and below.
            return source.overlay ? TRF("It comes in over the character's other animation, for {time}.", {"time", timeSaid(x.blendIn)})
                                  : TRF("It comes in from the game's own pose, for {time}.", {"time", timeSaid(x.blendIn)});
        case Ease::clip:
            return d.clips[rules.in.other].holdLast ? TRF("It takes over from {clip}, for {time}. That one holds its last pose meanwhile.", {"clip", name(rules.in.other)}, {"time", timeSaid(x.blendIn)})
                                                    : TRF("It takes over from {clip}, for {time}. That one plays on underneath meanwhile.", {"clip", name(rules.in.other)}, {"time", timeSaid(x.blendIn)});
        case Ease::cross:
            return TRF("It overlaps {clip} and crosses over from it for as long as they do, {time}. Neither one's own blend is used.", {"clip", name(rules.in.other)},
                       {"time", timeSaid(static_cast<double>(rules.in.to) - rules.in.from)});
        default: break;
        }
    }
    if (rules.heldFrom < end && at >= rules.heldFrom) return TR("Its animation has run out here, and it holds its last pose to its end.");
    if (at >= (std::min)(static_cast<double>(rules.out.from), end - close)) {
        switch (rules.out.ease) {
        case Ease::game:
            return source.overlay ? TRF("It leaves the character's other animation as it is, over {time}.", {"time", timeSaid(x.blendOut)})
                                  : TRF("It goes back to the game's own pose, over {time}.", {"time", timeSaid(x.blendOut)});
        case Ease::round: return TR("It carries on from here at the start as the scene goes round, with no blend out until it moves on.");
        case Ease::clip: return TRF("{clip} takes over here with its own Blend in. This clip's Blend out is not used.", {"clip", name(rules.out.other)});
        case Ease::cut:
            if (rules.out.other == static_cast<std::size_t>(&x - d.clips.data())) break;
            return d.clips[rules.out.other].start < x.start ? TRF("It ends at once here, and {clip} goes on by itself.", {"clip", name(rules.out.other)})
                                                            : TRF("It ends at once here: its Blend out is not used, as {clip} begins while it plays.", {"clip", name(rules.out.other)});
        case Ease::cross:
            return TRF("{clip} overlaps it and crosses over from it for as long as they do, {time}. Neither one's own blend is used.", {"clip", name(rules.out.other)},
                       {"time", timeSaid(static_cast<double>(rules.out.to) - rules.out.from)});
        default: break;
        }
    }
    return {};
}

// How wide the column with their names is: as made, or wider for another language's words and for its Fit, which stands
// over them between two buttons (header).
float laneNames(std::initializer_list<const char*> names) {
    const float scale = studio().scale, made = 120.f * scale;
    if (lang::english()) return made;
    float needs = skin::buttonWidth(TRLC("timeline", "Fit")) + 66.f * scale;
    for (const auto* name : names) needs = (std::max)(needs, ImGui::CalcTextSize(name).x + 24.f * scale);
    return std::clamp(needs, made, made * 1.5f);
}

void timeline() {
    auto& s = studio();
    auto& d = s.draft;
    const auto& io = ImGui::GetIO();
    const struct { const char *stages, *overlay, *face, *sound, *camera, *shots, *actions, *objects, *effects, *locks; } lanes{
        // Translators: the lanes' names, in a narrow column at the left of the timeline. "overlay" and "face" are a character's own
        // lanes under their animations: hand poses laid over a dance, and expressions.
        TR("Stages"), TRC("lane", "overlay"), TRC("lane", "face"), TR("Sound"), TR("Camera"), TR("Shots"), TR("Actions"), TR("Objects"), TR("Effects"), TR("Locks")};
    const float scale = s.scale, labels = laneNames({lanes.stages, lanes.overlay, lanes.face, lanes.sound, lanes.camera, lanes.shots, lanes.actions, lanes.objects, lanes.effects, lanes.locks}), available = ImGui::GetContentRegionAvail().x;
    const auto origin = ImGui::GetCursorScreenPos();
    const Canvas c{origin, origin.x + labels, (std::max)(50.f, available - labels)};
    const float right = c.right();
    lanesWide = c.width / scale;
    if (firstLook) sight.set(timelineOpensAt > 0. ? timeview::Look{timelineOpensAt, -timeview::lead / timelineOpensAt} : timeview::opening(d.duration() > 0.f ? sceneEnd(d) : 0., lanesWide));
    firstLook = false;
    sight.step(io.DeltaTime);
    // What is being dragged first, so all that follows shows it where it is now.
    bool changed = carry(c);
    const auto rows = rowsNow(d);
    boxFollow(c, rows.head());
    const float lane = rows.lane, thin = rows.thin, height = rows.height, head = rows.head(), finish = d.duration();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 corner{origin.x + available, origin.y + height};
    draw->AddRectFilled(origin, corner, IM_COL32(34, 8, 42, 255), 12.f * scale);
    // The lanes' own background and this one fade away entirely while the windows fade (skin::fade).
    skin::backdrop(draw, 0, draw->VtxBuffer.Size);
    // The top stays where it is while the lanes go up and down: first for the mouse, and drawn over all of them.
    const float top = origin.y + ImGui::GetScrollY();
    draw->ChannelsSplit(2);
    draw->ChannelsSetCurrent(1);
    header(c, rows, top);
    draw->ChannelsSetCurrent(0);
    draw->PushClipRect({origin.x, top + head}, {corner.x, (std::max)(top + head, ImGui::GetWindowPos().y + ImGui::GetWindowHeight())}, true);
    float y = origin.y + head;

    const auto label = [&](const char* text, float at, float tall, ImU32 colour) {
        draw->PushClipRect({origin.x, at}, {c.left - 4, at + tall}, true);
        draw->AddText({origin.x + 10, at + (tall - ImGui::GetFontSize()) * .5f}, colour, text);
        draw->PopClipRect();
    };
    // Each stage is a band down the whole timeline, every other one brighter, and the lanes alternate too: a checker
    // that shows at a glance which stage anything belongs to. Past the scene's end, where nothing plays, it is dark.
    int row = 0;
    const auto laneBack = [&](float tall) {
        const int first = draw->VtxBuffer.Size;
        struct Marked {
            ImDrawList* list;
            int first;
            ~Marked() { skin::backdrop(list, first, list->VtxBuffer.Size); }
        } behind{draw, first};
        const int lift = (row++ % 2) ? 7 : 0;
        const auto tone = [](int extra) { return IM_COL32(58 + extra, 18 + extra / 2, 64 + extra, 255); };
        draw->AddRectFilled({c.left, y + 1}, {right, y + tall - 1}, tone(lift));
        for (std::size_t i = 0; i < d.sections.size(); ++i) {
            const float x0 = (std::max)(c.x(d.sections[i].start), c.left), x1 = (std::min)(c.x(d.sections[i].end), right);
            if (x1 > x0) draw->AddRectFilled({x0, y + 1}, {x1, y + tall - 1}, tone(lift + (i % 2 ? 22 : -6)));
        }
        if (const float x = c.x(0.); x > c.left) draw->AddRectFilled({c.left, y + 1}, {x, y + tall - 1}, IM_COL32(24, 5, 30, 150));
        if (const float x = (std::max)(c.x(finish), c.left); x < right) draw->AddRectFilled({x, y + 1}, {right, y + tall - 1}, IM_COL32(24, 5, 30, 150));
    };
    // A lane's rows, with its name at the first.
    const auto rowsBack = [&](const char* name, std::size_t count, float tall) {
        const float at = y;
        for (std::size_t i = 0; i < count; ++i) {
            laneBack(tall);
            if (!i) label(name, y, tall, quietColour);
            y += tall;
        }
        return at;
    };
    // On what a stage's end cuts off: the rest of a block that reaches past the end of a stage that goes round.
    const auto cuts = [&](const Block& b, float, float) {
        for (const auto& stage : d.sections) {
            if (stage.mode != Section::Mode::loop || stage.end <= b.start + .02f || stage.end >= b.start + b.length - .02f) continue;
            const float x = c.x(stage.end), tall = 4.5f * scale, bottom = b.y + b.height;
            for (float at = b.y; at < bottom; at += 6.f * scale) draw->AddLine({x, at}, {x, (std::min)(at + 3.f * scale, bottom)}, foldColour, 1.5f * scale);
            draw->AddTriangleFilled({x - tall, b.y}, {x + tall, b.y}, {x, b.y + tall * 1.4f}, foldColour);
            draw->AddTriangleFilled({x - tall, bottom}, {x, bottom - tall * 1.4f}, {x + tall, bottom}, foldColour);
        }
    };
    const auto cutSays = [&](const Block& b, double at) -> std::string {
        if (finish > 0.f && at > finish && arrange::pastEnd(b.start, b.length, finish) > 0.f) return TRF("This is past the scene's end, at {time}, and never plays.", {"time", timeSaid(finish)});
        for (const auto& stage : d.sections)
            if (stage.mode == Section::Mode::loop && stage.end > b.start + .02f && stage.end < b.start + b.length - .02f && std::abs(at - stage.end) <= 6.f * scale / pps())
                return TRF("The stage {stage} goes back to its start here. The rest of this block plays once the scene moves on.", {"stage", stage.name});
        return {};
    };
    // What of a block lies past the scene's end: a hold, something carried or a looping sound does not make it longer.
    const auto lost = [&](const Block& b, float x1) {
        if (arrange::pastEnd(b.start, b.length, finish) > 0.f) draw->AddRectFilled({(std::max)(c.x(finish), c.left), b.y}, {(std::min)(x1, right), b.y + b.height}, IM_COL32(40, 10, 48, 170));
    };
    const auto fades = [&](const Block& b, float x0, float x1, const std::function<float(float)>& weightAt) { veil(c, x0, x1, b.y + 1.f, b.y + b.height - 1.f, weightAt); };
    // Where a file comes round, and where it has run out.
    const auto file = [&](const Block& b, float x0, float x1, float in, float speed, double plays, bool loops) {
        if (plays <= 0.) return;
        if (!loops) {
            const double out = b.start + (plays - in) / speed;
            if (out < b.start + b.length - arrange::meeting) hatch(c, (std::max)(x0, c.x(out)), x1, b.y + 1.f, b.y + b.height - 1.f);
            return;
        }
        const auto rounds = arrange::roundsOf(b.start, in, speed, plays);
        if (rounds.every * pps() < 6.f * scale) return;
        const double first = (std::max)(rounds.first, rounds.first + std::ceil((c.seconds(c.left) - rounds.first) / rounds.every) * rounds.every);
        for (double t = first; t < static_cast<double>(b.start) + b.length - 1e-3; t += rounds.every) {
            const float x = c.x(t), notch = 3.5f * scale;
            if (x > right) break;
            draw->AddLine({x, b.y}, {x, b.y + b.height}, foldColour, 1.2f * scale);
            draw->AddTriangleFilled({x - notch, b.y + 1.f}, {x + notch, b.y + 1.f}, {x, b.y + 1.f + notch * 1.4f}, foldColour);
        }
    };

    // Stages: named at the top of their bands. Click a name to rename it; click elsewhere in a band for the stage's own
    // controls; drag the line at a band's right end to move the join.
    laneBack(thin);
    label(lanes.stages, y, thin, quietColour);
    // The stage whose name is being typed, for as long as it is that stage: another pack may come in meanwhile, as when an
    // import is done, and its stages keep their names.
    static struct {
        int stage = -1;
        std::filesystem::path pack;
        std::string was, typed;
        bool focused = false;
    } naming;
    if (naming.stage >= 0 && (naming.pack != s.chosen || naming.stage >= static_cast<int>(d.sections.size()) || d.sections[static_cast<std::size_t>(naming.stage)].name != naming.was))
        naming = {};
    for (std::size_t i = 0; i < d.sections.size(); ++i) {
        auto& x = d.sections[i];
        const float x0 = c.x(x.start), x1 = c.x(x.end);
        if (x1 < c.left || x0 > right) continue;
        const float left = (std::max)(x0, c.left) + 6.f * scale;
        ImGui::PushID(static_cast<int>(i));
        if (isSelected(Kind::section, i)) draw->AddRectFilled({(std::max)(x0, c.left), y + 1}, {(std::min)(x1, right), y + thin - 1}, IM_COL32(170, 52, 100, 200));
        // One that loops goes back to its start from its end, and one that holds stops there, till its button is pressed.
        draw->PushClipRect({c.left, y}, {right, y + thin}, true);
        if (x.mode == Section::Mode::loop) goesBack(x0, x1, y + thin - 3.f * scale);
        else if (x.mode == Section::Mode::hold)
            for (const float at : {11.f, 7.f}) draw->AddRectFilled({x1 - at * scale, y + thin * .3f}, {x1 - (at - 2.4f) * scale, y + thin * .7f}, playColour);
        draw->PopClipRect();
        if (naming.stage == static_cast<int>(i)) {
            ImGui::SetCursorScreenPos({left, y + 1});
            ImGui::SetNextItemWidth((std::max)(80.f * scale, (std::min)(x1, right) - left - 8.f));
            if (!naming.focused) {
                ImGui::SetKeyboardFocusHere();
                naming.focused = true;
            }
            inputText("##rename", naming.typed);
            // Enter, a click elsewhere or Escape ends it; Escape keeps the old name.
            const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            if (cancel) naming.typed = x.name;
            if (ImGui::IsItemDeactivated() || cancel) {
                if (!naming.typed.empty() && naming.typed != x.name) {
                    step.begin();
                    x.name = naming.typed;
                    changed = true;
                }
                naming = {};
            }
        } else {
            std::string extra;
            // Translators: small words behind a stage's name: it loops, it holds its last moment, it has a speed of its own.
            if (x.mode == Section::Mode::loop) (extra += "  ") += TRC("stage", "loop");
            if (x.mode == Section::Mode::hold) (extra += "  ") += TRC("stage", "hold");
            if (x.speed != 1.f || !x.curve.empty()) (extra += "  ") += TRC("stage", "speed");
            const auto name = nameOf(d, Kind::section, i);
            const auto wide = ImGui::CalcTextSize(name.c_str()).x;
            draw->PushClipRect({(std::max)(x0, c.left), y}, {(std::min)(x1, right) - (x.mode == Section::Mode::hold ? 13.f * scale : 6.f), y + thin}, true);
            draw->AddText({left, y + (thin - ImGui::GetFontSize()) * .5f}, labelColour, name.c_str());
            if (!extra.empty()) draw->AddText({left + wide, y + (thin - ImGui::GetFontSize()) * .5f}, quietColour, extra.c_str());
            draw->PopClipRect();
            // The name itself: a click renames. It stops short of the join, which a very narrow stage has room for alone.
            const float room = (std::min)(x1, right) - 6.f * scale - left;
            if (room >= 8.f * scale) {
                ImGui::SetCursorScreenPos({left, y});
                ImGui::InvisibleButton("name", {std::clamp(wide, 8.f, room), thin});
                if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
                if (ImGui::IsItemClicked()) {
                    select(Kind::section, i);
                    naming = {static_cast<int>(i), s.chosen, x.name, x.name, false};
                }
            }
        }
        ImGui::PopID();
    }
    // The joins between them, and the last one's end: stronger where the scene waits for a button.
    for (std::size_t i = 0; i < d.sections.size(); ++i) {
        const auto& x = d.sections[i];
        const float x1 = c.x(x.end);
        const bool shows = x1 > c.left && x1 < right, mine = holding(Kind::section, i), waits = x.mode != Section::Mode::once;
        if (shows) draw->AddLine({x1, y}, {x1, origin.y + height}, IM_COL32(255, 205, 92, waits ? 210 : 110), (waits ? 2.4f : 1.4f) * scale);
        if (!shows && !mine) continue;
        ImGui::PushID(static_cast<int>(i));
        const float from = std::clamp(x1, c.left, right) - 5.f * scale;
        ImGui::SetCursorScreenPos({from, y});
        ImGui::InvisibleButton("join", {(std::min)(10.f * scale, right - from), thin});  // no further than the lanes go
        if (ImGui::IsItemHovered() || mine) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsItemActivated()) {
            select(Kind::section, i);
            take(c, Kind::section, i, timedrag::Part::end);
        }
        const lang::Value stage{"stage", nameOf(d, Kind::section, i)};
        remark(x.mode == Section::Mode::loop ? TRF("{stage} goes back to its start here until its button is pressed. Drag to move its end.", stage)
               : x.mode == Section::Mode::hold ? TRF("The scene waits here, at the end of {stage}, until its button is pressed. Drag to move its end.", stage)
                                               : TRF("{stage} ends here, and the scene plays straight on. Drag to move its end.", stage));
        ImGui::PopID();
    }
    y += thin;

    // Characters.
    const auto sources = sourcesOf(d);
    std::map<std::size_t, arrange::ClipRules> rules;  // of the clips in view
    const auto rulesFor = [&](std::size_t i) -> const arrange::ClipRules& {
        const auto found = rules.find(i);
        return found != rules.end() ? found->second : rules.emplace(i, arrange::rulesOf(d, i, finish, sources)).first->second;
    };
    const auto seamsFor = [&](const Clip& x, std::size_t i) { return arrange::seamsOf(d, x, finish, sources[i], static_cast<float>(c.seconds(c.left)), static_cast<float>(c.seconds(right))); };
    Dressing clips;
    clips.inside = [&](const Block& b, float x0, float x1) {
        const auto& x = d.clips[b.index];
        const auto& played = rulesFor(b.index);
        file(b, x0, x1, x.in, x.speed, sources[b.index].length, x.loop);
        if (sources[b.index].there) fades(b, x0, x1, [&](float t) { return played.weightAt(t); });
        // Over its loop blend it is still coming away from its last pose.
        if (x.loopBlend > 0.f)
            for (const auto& seam : seamsFor(x, b.index)) {
                const float to = seam.at + (std::min)(x.loopBlend, seam.most);
                if (c.x(to) - c.x(seam.at) >= 2.f) fades(b, c.x(seam.at), c.x(to), [&](float t) { return arrange::eased(seam.at, to, t); });
            }
    };
    clips.after = [&](const Block& b, float x0, float x1) {
        const auto& played = rulesFor(b.index);
        cuts(b, x0, x1);
        // A stitch where it takes over from the clip it meets; a gap too small to be meant is marked instead.
        if (played.in.ease == arrange::Ease::clip) {
            const float at = b.y + b.height - 5.f * scale, reach = 6.f * scale;
            draw->AddLine({x0 - reach, at}, {x0 + reach, at}, playColour, 2.f * scale);
            for (const float x : {x0 - reach, x0 + reach}) draw->AddCircleFilled({x, at}, 2.4f * scale, playColour);
        }
        if (played.gap > 0.f) {
            const float end = c.x(d.clips[played.after].start), middle = (x1 + end) * .5f, d_ = 5.f * scale, at = b.y + b.height * .5f;
            draw->AddRectFilled({x1, b.y + 1.f}, {end, b.y + b.height - 1.f}, IM_COL32(255, 96, 84, 150));
            draw->AddTriangleFilled({middle, at - d_}, {middle + d_ * 1.1f, at + d_ * .9f}, {middle - d_ * 1.1f, at + d_ * .9f}, IM_COL32(255, 96, 84, 255));
            draw->AddTriangle({middle, at - d_}, {middle + d_ * 1.1f, at + d_ * .9f}, {middle - d_ * 1.1f, at + d_ * .9f}, ImGui::GetColorU32(skin::outline), 1.2f * scale);
        }
    };
    clips.says = [&](const Block& b, double at) { return clipSays(d, d.clips[b.index], sources[b.index], rulesFor(b.index), at, 7.f * scale / pps()); };
    clips.seam = [&](const Block& b) {
        const auto seams = seamsFor(d.clips[b.index], b.index);
        return seams.empty() ? arrange::Seam{0.f, 0.f} : seams.front();
    };
    clips.counts = [&](const Block& b, timedrag::Part part) {
        const auto& played = rulesFor(b.index);
        if (part == timedrag::Part::blendIn) return played.in.ease != arrange::Ease::cross;
        return part != timedrag::Part::blendOut || played.out.other == b.index;
    };
    Dressing faces;
    faces.inside = [&](const Block& b, float x0, float x1) {
        // Its strength over its length.
        const auto& x = d.expressions[b.index];
        ImVec2 last{};
        bool first = true;
        for (float px = (std::max)(x0, c.left); px <= (std::min)(x1, right); px += 2.f) {
            const ImVec2 point{px, b.y + b.height - 2.f - (b.height - 4.f) * x.weightAt(static_cast<float>(c.seconds(px)))};
            if (!first) draw->AddLine(last, point, IM_COL32(180, 84, 40, 200), 1.5f);
            last = point;
            first = false;
        }
    };
    faces.after = cuts;
    faces.says = cutSays;
    std::vector<Block> laid;
    for (std::size_t role = 0; role < d.roles.size(); ++role) {
        const auto& group = rows.roles[role];
        const float clipTop = y;
        for (std::size_t line = 0; line < group.clips; ++line, y += lane) laneBack(lane);
        ImGui::PushID(static_cast<int>(1000 + role));
        ImGui::SetCursorScreenPos({origin.x, clipTop});
        ImGui::InvisibleButton("role", {labels, y - clipTop});
        if (ImGui::IsItemClicked()) select(Kind::role, role);
        ImGui::PopID();
        if (isSelected(Kind::role, role)) {
            draw->AddRectFilled({origin.x + 4, clipTop + 2}, {c.left - 4, clipTop + lane - 2}, IM_COL32(170, 52, 100, 255), 9.f * scale);
            if (chosen.kind == Kind::role && chosen.index == role) showsAt(clipTop, lane, head);
        }
        const bool shown = s.scene.open && role < s.scene.shown.size() && s.scene.shown[role];
        label(d.roles[role].name.c_str(), clipTop, lane, shown ? IM_COL32(255, 214, 120, 255) : labelColour);
        // Overlays (a hand pose over a dance) as slimmer blocks under the clips they lie over.
        const float overTop = y;
        for (std::size_t line = 0; line < group.overlays; ++line, y += rows.slim) {
            laneBack(rows.slim);
            if (!line) label((std::string("  ") + lanes.overlay).c_str(), y, rows.slim, quietColour);
        }
        // Those held from another character's lane are on the first row here till they are let go.
        const auto rowIn = [&](Kind kind, std::size_t i, std::size_t mine) { return carrying(kind, i) && grabbed.lane != grabbed.role ? std::size_t{0} : mine; };
        const auto over = [&](std::size_t i) { return rows.overlay[i] && group.overlays > 0; };
        for (const bool overlays : {false, true}) {
            laid.clear();
            for (std::size_t i = 0; i < d.clips.size(); ++i) {
                const auto& x = d.clips[i];
                if (x.role != static_cast<int>(role) || over(i) != overlays) continue;
                const float tall = overlays ? rows.slim : lane;
                laid.push_back({static_cast<int>(2000 + i), "clip", Kind::clip, i, (overlays ? overTop : clipTop) + tall * static_cast<float>(rowIn(Kind::clip, i, rows.clip[i])), tall, x.start, x.length,
                               rows.overlay[i] ? skin::rgb(252, 214, 140) : roleColours[role % std::size(roleColours)], x.name});
            }
            blocks(c, laid, head, clips);
        }
        // Its face: each expression with its strength drawn over it.
        const float faceTop = rowsBack((std::string("  ") + lanes.face).c_str(), group.faces, thin);
        laid.clear();
        for (std::size_t i = 0; i < d.expressions.size(); ++i) {
            const auto& x = d.expressions[i];
            if (x.role != static_cast<int>(role)) continue;
            // "smug (mouth) 100%": a face kept to one part says which.
            auto text = x.label.empty() ? faceShown(x.face) : x.label;
            if (x.label.empty() && !x.part.empty()) text += std::string(" (") + lang::trc("part of the face", x.part.c_str()) + ")";
            char strength[16];
            std::snprintf(strength, sizeof strength, " %.0f%%", x.strength * 100.f);
            text += strength;
            laid.push_back({static_cast<int>(10000 + i), "face", Kind::face, i, faceTop + thin * static_cast<float>(rowIn(Kind::face, i, rows.face[i])), thin, x.start, x.length, faceTone, text});
        }
        blocks(c, laid, head, faces);
        // Where what is held goes when it is let go here.
        if (grabbed.on && grabbed.lane != grabbed.role && grabbed.lane == static_cast<int>(role)) draw->AddRect({origin.x + 2, clipTop}, {right, y}, playColour, 6.f * scale, 0, 2.f * scale);
    }

    // Sounds.
    const float soundTop = rowsBack(lanes.sound, rows.sounds.count, lane);
    laid.clear();
    for (std::size_t i = 0; i < d.sounds.size(); ++i) {
        sound::prepare(soundFile(d.sounds[i]));
        laid.push_back({static_cast<int>(4000 + i), "sound", Kind::sound, i, soundTop + lane * static_cast<float>(rows.sounds.of[i]), lane, d.sounds[i].start, d.sounds[i].length, soundTone});
    }
    Dressing sounds;
    sounds.inside = [&](const Block& b, float x0, float x1) {
        const auto& x = d.sounds[b.index];
        // The wave, so hits can be lined up by eye.
        const auto from = soundFile(x);
        std::size_t count = 0;
        const auto* peaks = sound::peaks(from, count);
        const double total = sound::length(from);
        if (peaks && total > 0)
            for (float px = (std::max)(x0, c.left); px < (std::min)(x1, right); px += 2.f) {
                double at = x.in + c.seconds(px) - x.start;
                if (x.loop) at = std::fmod(at, total);
                if (at < 0 || at >= total) continue;
                const float tall = peaks[static_cast<std::size_t>(at / total * count) % count] * lane * .42f;
                draw->AddLine({px, b.y + lane * .5f - tall}, {px, b.y + lane * .5f + tall}, IM_COL32(206, 52, 104, 170));
            }
        file(b, x0, x1, x.in, 1.f, total, x.loop);
        lost(b, x1);
        const ImVec2 at{(std::max)(x0, c.left) + 14.f * scale, b.y + (lane - ImGui::GetFontSize()) * .5f};
        const auto wide = ImGui::CalcTextSize(x.name.c_str()).x;
        draw->AddRectFilled({at.x - 4, at.y}, {at.x + wide + 4, at.y + ImGui::GetFontSize() + 1}, IM_COL32(252, 232, 238, 225), 5.f * scale);
        draw->AddText(at, textColour, x.name.c_str());
    };
    // One that plays through loops is not cut by them.
    sounds.after = [&](const Block& b, float x0, float x1) { if (!d.sounds[b.index].through) cuts(b, x0, x1); };
    sounds.says = [&](const Block& b, double at) -> std::string {
        const auto& x = d.sounds[b.index];
        const double total = sound::length(soundFile(x));
        if (!x.loop && total > 0. && at >= x.start + total - x.in) return TR("The sound is over here, and the rest of its block is silent.");
        return x.through && !(finish > 0.f && at > finish) ? std::string() : cutSays(b, at);
    };
    blocks(c, laid, head, sounds);

    // MMD cameras, then placed shots on a lane of their own (a cue in a paler block: it plays only when called).
    if (!d.cameras.empty()) {
        const float at = rowsBack(lanes.camera, rows.cameras.count, thin);
        laid.clear();
        for (std::size_t i = 0; i < d.cameras.size(); ++i)
            laid.push_back({static_cast<int>(7000 + i), "camera", Kind::camera, i, at + thin * static_cast<float>(rows.cameras.of[i]), thin, d.cameras[i].start, d.cameras[i].length, cameraTone, d.cameras[i].name});
        Dressing cameras;
        cameras.inside = [&](const Block& b, float x0, float x1) { file(b, x0, x1, d.cameras[b.index].in, 1.f, cameraLength(d.cameras[b.index]), false); };
        cameras.after = cuts;
        cameras.says = [&](const Block& b, double at) -> std::string {
            const auto& x = d.cameras[b.index];
            const double total = cameraLength(x);
            return total > 0. && at >= x.start + total - x.in ? TR("The camera's file is over here, and it stays on its last view.") : cutSays(b, at);
        };
        blocks(c, laid, head, cameras);
    }
    if (!d.shots.empty()) {
        const float at = rowsBack(lanes.shots, rows.shots.count, thin);
        laid.clear();
        for (std::size_t i = 0; i < d.shots.size(); ++i) {
            const auto& x = d.shots[i];
            laid.push_back({static_cast<int>(7500 + i), "shot", Kind::shot, i, at + thin * static_cast<float>(rows.shots.of[i]), thin, x.start, x.length, x.cue ? skin::rgb(214, 226, 236) : skin::rgb(132, 214, 196),
                            // Translators: behind a shot's name: it waits to be called.
                            x.cue ? x.name + "  " + TR("(cue)") : x.name});
        }
        Dressing shots;
        shots.inside = [&](const Block& b, float x0, float x1) {
            const auto& x = d.shots[b.index];
            if (x.glide > 0.f) fades(b, x0, x1, [&](float t) { return arrange::eased(x.start, x.start + x.glide, t); });
        };
        shots.after = [&](const Block& b, float x0, float x1) { if (!d.shots[b.index].cue) cuts(b, x0, x1); };
        shots.says = [&](const Block& b, double at) -> std::string {
            const auto& x = d.shots[b.index];
            if (x.cue) return TR("A cue: it plays when it is called, not at its place here.");
            if (x.glide > 0.f && at < x.start + x.glide) return TRF("The camera moves over from the view before it, for {time}.", {"time", timeSaid(x.glide)});
            return cutSays(b, at);
        };
        blocks(c, laid, head, shots);
    }

    // Actions.
    const float eventTop = rowsBack(lanes.actions, rows.events.count, thin);
    laid.clear();
    // As long as its label is wide, an action having no length of its own, but not over the next one on its row.
    std::vector<std::pair<std::pair<std::size_t, float>, std::size_t>> along;
    for (std::size_t i = 0; i < d.events.size(); ++i) {
        const auto& x = d.events[i];
        const bool button = x.section >= 0 && x.section < static_cast<int>(d.sections.size());
        const float at = button ? d.sections[static_cast<std::size_t>(x.section)].end : x.time;
        laid.push_back({static_cast<int>(6000 + i), "event", Kind::event, i, eventTop + thin * static_cast<float>(rows.events.of[i]), thin, at,
                        (std::max)(16.f * scale, ImGui::CalcTextSize(x.label.c_str()).x + 18.f * scale) / pps(), button ? loopTone : eventTone, x.label, button});
        along.push_back({{rows.events.of[i], at}, i});
    }
    std::sort(along.begin(), along.end());
    for (std::size_t k = 0; k + 1 < along.size(); ++k)
        if (along[k].first.first == along[k + 1].first.first && !carrying(Kind::event, along[k + 1].second))
            laid[along[k].second].length = (std::min)(laid[along[k].second].length, (std::max)(along[k + 1].first.second - along[k].first.second, 4.f * scale / pps()));
    blocks(c, laid, head);

    // Objects carried.
    const float objectTop = rowsBack(lanes.objects, rows.objects.count, thin);
    laid.clear();
    for (std::size_t i = 0; i < d.attachments.size(); ++i)
        laid.push_back({static_cast<int>(9000 + i), "object", Kind::object, i, objectTop + thin * static_cast<float>(rows.objects.of[i]), thin, d.attachments[i].start, d.attachments[i].length,
                        skin::rgb(236, 196, 120), nameOf(d, Kind::object, i)});
    Dressing objects;
    objects.inside = [&](const Block& b, float x0, float x1) {
        fades(b, x0, x1, [&](float t) { return d.attachments[b.index].weightAt(t); });
        lost(b, x1);
    };
    objects.after = cuts;
    objects.says = cutSays;
    blocks(c, laid, head, objects);

    // Screen effects.
    const float effectTop = rowsBack(lanes.effects, rows.effects.count, thin);
    laid.clear();
    for (std::size_t i = 0; i < d.effects.size(); ++i)
        laid.push_back({static_cast<int>(9500 + i), "effect", Kind::effect, i, effectTop + thin * static_cast<float>(rows.effects.of[i]), thin, d.effects[i].start, d.effects[i].length,
                        skin::rgb(168, 150, 236), nameOf(d, Kind::effect, i)});
    Dressing effects;
    effects.inside = [&](const Block& b, float x0, float x1) { fades(b, x0, x1, [&](float t) { return d.effects[b.index].weightAt(t); }); };
    effects.after = cuts;
    effects.says = cutSays;
    blocks(c, laid, head, effects);

    // Locks.
    const float lockTop = rowsBack(lanes.locks, rows.locks.count, thin);
    laid.clear();
    for (std::size_t i = 0; i < d.locks.size(); ++i)
        laid.push_back({static_cast<int>(8000 + i), "lock", Kind::lock, i, lockTop + thin * static_cast<float>(rows.locks.of[i]), thin, d.locks[i].start, d.locks[i].length,
                        d.locks[i].mover == Lock::Mover::both ? lockTone : lockReachTone, nameOf(d, Kind::lock, i)});
    Dressing locks;
    locks.inside = [&](const Block& b, float x0, float x1) {
        const auto& x = d.locks[b.index];
        fades(b, x0, x1, [&](float t) { return arrange::eased(x.start, x.start + x.blendIn, t) * (1.f - arrange::eased(x.start + x.length - x.blendOut, x.start + x.length, t)); });
        lost(b, x1);
    };
    locks.after = cuts;
    locks.says = cutSays;
    blocks(c, laid, head, locks);

    // The scene's end, down every lane, and the playhead.
    const float bottom = corner.y;
    if (const float x = c.x(finish); finish > 0.f && x >= c.left && x <= right) draw->AddLine({x, origin.y + head}, {x, bottom}, IM_COL32(255, 241, 232, 150), 1.6f * scale);
    if (const float px = c.x(playhead()); px >= c.left && px <= right) draw->AddLine({px, origin.y + head}, {px, bottom}, playColour, 1.5f * scale);
    guide(c, origin.y + head, bottom);
    draw->PopClipRect();
    draw->ChannelsMerge();
    boxSelect(c, top + head, bottom);
    readout();

    // What is left of the lanes takes the mouse as well, or a press that just missed a block would drag the whole window
    // about. Dragged, it takes the view along, or with Shift held draws a box to select by. A click there, inside a stage,
    // brings up that stage's own controls; outside any, the pack's.
    ImGui::SetCursorScreenPos(origin);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::InvisibleButton("empty", {available, height}, static_cast<ImGuiButtonFlags>(ImGuiButtonFlags_NoNavFocus));
    ImGui::PopItemFlag();
    if (ImGui::IsItemActivated()) {
        if (io.KeyShift && io.MousePos.x >= c.left) boxBegin(c);
        else panBegin(c, 0);
        ImGui::SetNavCursorVisible(false);  // the arrows are the playhead's again (scrubKeys)
    }
    if (ImGui::IsItemDeactivated() && pan.button == 0 && !pan.moved) {
        const double at = pan.at;
        const bool over = pan.along;
        select(Kind::none);
        for (std::size_t i = 0; i < d.sections.size(); ++i)
            if (over && at >= d.sections[i].start && at < d.sections[i].end) select(Kind::section, i);
    }
    // In the middle of a drag as well: to zoom in for the last of it, or on to where the block is going.
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | (grabbed.on ? ImGuiHoveredFlags_AllowWhenBlockedByActiveItem : 0)) && ImGui::IsMouseHoveringRect(origin, corner)) {
        const auto along_ = [&](float notches) {
            auto to = sight.going();
            to.scroll = timeview::kept(to.scroll - notches * 80. / to.perSecond, to.perSecond, sceneEnd(d), lanesWide);
            look(to);
        };
        if (io.MouseWheel != 0.f) {
            if (io.KeyCtrl || io.MousePos.x < c.left) ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - io.MouseWheel * lane * 2.f, 0.f, ImGui::GetScrollMaxY()));
            else if (io.KeyShift) along_(io.MouseWheel);
            else look(timeview::zoomed(sight.now(), sight.going(), std::pow(1.2, io.MouseWheel), (io.MousePos.x - c.left) / scale, sceneEnd(d), lanesWide));
        }
        if (io.MouseWheelH != 0.f) along_(io.MouseWheelH);
        if (ImGui::IsMouseClicked(2)) panBegin(c, 2);
    }
    panFollow(c);
    // The view follows the playhead while it plays: not away from something being dragged, nor from where the player has
    // moved it by hand since, until the playhead is in sight again.
    static bool played = false;
    if (s.scene.playing != played) lookedAway = false;
    played = s.scene.playing;
    // Stopped, the playhead is back at the start, and the view goes with it.
    if (sceneRan && !s.scene.open && prefs().follow && !grabbed.on && !boxing.on && pan.button < 0) lookAtMoment(0.);
    sceneRan = s.scene.open;
    const bool strays = timeview::strayed(sight.going(), playhead(), lanesWide);
    if (!strays) lookedAway = false;
    if (played && prefs().follow && strays && !lookedAway && !grabbed.on && !boxing.on && pan.button < 0 && !overviewed.on) {
        auto to = sight.going();
        to.scroll = timeview::caughtUp(to, playhead(), lanesWide);
        sight.go(to);
    }
    if (changed) s.changed();
}

// A letter of one of the Studio's shortcuts pressed just now. One the player has given one of F.A.P.S's own actions
// (game/keys.h) does that and nothing else.
bool letterPressed(ImGuiKey key) {
    if (!ImGui::IsKeyPressed(key, false)) return false;
    const int letter = 'A' + (key - ImGuiKey_A);
    const auto own = keys::read(config::own(), config::shipped()).keys;
    return std::find(own.begin(), own.end(), letter) == own.end();
}

// Copying, cutting, pasting, splitting and duplicating from the keyboard, while the Studio has it and nobody is typing.
// The letters are ones the free camera does not move by.
void copyKeys() {
    const auto& io = ImGui::GetIO();
    if (!io.KeyCtrl || io.KeyAlt || io.KeyShift || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
    if (letterPressed(ImGuiKey_C)) copySelected();
    if (letterPressed(ImGuiKey_X) && blocksSelected()) {
        copySelected();
        removeSelected();
    }
    if (letterPressed(ImGuiKey_V)) pasteCopied();
    if (letterPressed(ImGuiKey_K)) splitSelected();
    if (letterPressed(ImGuiKey_J)) duplicateSelected();
}

// The arrow keys, while the Studio has the keyboard and nobody is typing. Left and Right move the selected blocks a step;
// with none selected, or once the playhead was the last thing taken hold of, they move the playhead. Up and Down always
// take the playhead from one place where something begins or ends to the next. The arrows are taken from Dear ImGui's own
// way of going from control to control, which Tab starts and which has them back for as long as it shows where it is.
void scrubKeys(bool busy) {
    auto& s = studio();
    const auto& io = ImGui::GetIO();
    // A key held down moves the blocks on and on, and is one step of Undo. It ends where the mouse takes hold of something:
    // moved from under it, that would be let go of at once.
    if (nudging.on && (!step.open() || grabbed.on || boxing.on || (!ImGui::IsKeyDown(ImGuiKey_LeftArrow) && !ImGui::IsKeyDown(ImGuiKey_RightArrow)))) nudging = {};
    if (nudging.on) step.hold();
    if (io.NavVisible || io.KeyCtrl || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
    const auto owner = ImGui::GetID("scrub");
    const auto pressed = [&](ImGuiKey key) {
        ImGui::SetKeyOwner(key, owner);
        return ImGui::IsKeyPressed(key, ImGuiInputFlags_Repeat, owner);
    };
    const int along = (pressed(ImGuiKey_RightArrow) ? 1 : 0) - (pressed(ImGuiKey_LeftArrow) ? 1 : 0), edge = (pressed(ImGuiKey_DownArrow) ? 1 : 0) - (pressed(ImGuiKey_UpArrow) ? 1 : 0);
    if ((!along && !edge) || (busy && !nudging.on)) return;
    if (along && blocksSelected() && !arrowsScrub) {
        if (!nudging.on) {
            step.begin();
            nudging = {};
            nudging.on = true;
        }
        step.hold();
        return nudge(along);
    }
    if (busy) return;
    // The scene is a frame behind what it was last told.
    static double asked = 0.;
    static int when = -10;
    const double last = s.draft.duration(), at = ImGui::GetFrameCount() <= when + 2 ? asked : static_cast<double>(playhead());
    double to = at;
    if (along) to = timeview::stepped(at, along, prefs().unit, io.KeyShift, io.KeyAlt, last);
    else if (io.KeyShift) to = edge > 0 ? last : 0.;
    else {
        std::vector<double> stops;
        for (const auto& target : targetsOf(s.draft)) stops.push_back(target.at);
        to = timeview::nextStop(stops, at, edge, last);
    }
    if (s.scene.playing) stage::pause();
    asked = to;
    when = ImGui::GetFrameCount();
    if (static_cast<float>(to) == static_cast<float>(at)) return;
    s.openScene();
    scrubTo(to);
    lookAtMoment(to);
}

}

const std::vector<edits::Ref>& selectedInStudio() { return selection; }

double timelineOpensAt = 0.;

void drawStudio() {
    auto& s = studio();
    const auto& io = ImGui::GetIO();
    const auto display = io.DisplaySize;
    // Where it was left, kept as shares of the screen: it comes back alike on any display, and is placed again when
    // the resolution changes. The first time, along the bottom of the screen.
    static ImVec2 placedFor{0.f, 0.f};
    // The F.A.P.S and Play windows' lowest edge, once it has stayed put a few frames: windows opened in the same frame
    // as this one are not measured yet.
    static float aboveWas = -1.f;
    static int aboveSteady = 0;
    const float above = upperWindowsBottom();
    aboveSteady = std::fabs(above - aboveWas) < 1.f ? aboveSteady + 1 : 0;
    aboveWas = above;
    if (display.x != placedFor.x || display.y != placedFor.y) {
        float x = 0.f, y = 0.f, w = 0.f, h = 0.f;
        ImVec2 at, size;
        bool settled = true;
        if (studioPlace(x, y, w, h)) {
            size = {w * display.x, h * display.y};
            at = {x * display.x, y * display.y};
        } else {
            // Below the F.A.P.S and Play windows when there is room for it there, so it hides neither; over them when not.
            const float least = (std::min)(380.f * s.scale, display.y - 48.f * s.scale);
            float tall = (std::min)(std::clamp(display.y * .52f, 380.f * s.scale, 780.f * s.scale), display.y - 48.f * s.scale);
            settled = above <= 0.f || aboveSteady >= 3;
            if (above > 0.f && settled) tall = (std::max)(least, (std::min)(tall, display.y - above - 38.f * s.scale));
            size = {display.x - 48.f * s.scale, tall};
            at = {24.f * s.scale, display.y - tall - 24.f * s.scale};
        }
        // Till the windows above are measured it stands as it would without them, and is placed again then.
        if (settled) placedFor = display;
        ImGui::SetNextWindowPos(at, ImGuiCond_Always);
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    }
    const ImVec2 least{(std::min)(560.f * s.scale, display.x), (std::min)(320.f * s.scale, display.y)};
    ImGui::SetNextWindowSizeConstraints(least, display);
    if (skin::begin("###faps-studio", TR("Studio"), &s.studioOpen, 2, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        // Its place is kept once the mouse lets go of a move or a resize - the player's own, not its placing itself.
        {
            static ImVec2 keptAt{-1.f, -1.f}, keptSize{-1.f, -1.f};
            static bool held = false;
            const auto at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
            const bool down = ImGui::IsMouseDown(0), letGo = held && !down;
            held = down;
            if (!down && (at.x != keptAt.x || at.y != keptAt.y || size.x != keptSize.x || size.y != keptSize.y)) {
                if (letGo && keptAt.x >= 0.f && display.x > 0.f && display.y > 0.f)
                    saveStudioPlace(at.x / display.x, at.y / display.y, size.x / display.x, size.y / display.y);
                keptAt = at;
                keptSize = size;
            }
        }
        // Another pack than a frame ago, picked here or come in by itself when an import is done: what was selected was of
        // the one before, and a name still being typed or a number still held would go on into this one.
        static std::filesystem::path shownPack;
        static unsigned shownRead = 0;
        if (shownPack != s.chosen || shownRead != s.reads) {
            // Each pack comes back as it was last looked at, until the game is closed; a new one from its start.
            static std::map<std::filesystem::path, timeview::Look> looks;
            looks[shownPack] = sight.going();
            shownPack = s.chosen;
            shownRead = s.reads;
            const auto was = looks.find(shownPack);
            firstLook = was == looks.end();
            sceneRan = false;
            if (!firstLook) sight.set(was->second);
            select(Kind::none);
            boxing = {};
            if (auto* active = GImGui->ActiveIdWindow; GImGui->ActiveId != 0 && active && ImGui::IsWindowChildOf(active, ImGui::GetCurrentWindow(), true, false)) {
                ImGui::ClearActiveID();
                // A text field let go of still hands in what was typed when it is next drawn, and it is the new pack's by then.
                GImGui->InputTextDeactivatedState.ID = 0;
            }
        }
        // Which pack, what is done with the whole of it, and what Studio has to say.
        Flow top;
        top.place(0.f);
        ImGui::SetNextItemWidth((std::min)(300.f * s.scale, ImGui::GetContentRegionAvail().x));
        if (ImGui::BeginCombo("##pack", s.chosen.empty() ? TR("Choose a pack to edit") : s.draft.name.c_str())) {
            // In the player's own folders, as the Play window has them, then those in no folder.
            const auto& lib = packFolders();
            const auto pick = [&](const library::Item& item) {
                if (ImGui::Selectable((item.pack.name + "##" + item.folder.u8string()).c_str(), item.folder == s.chosen)) {
                    select(Kind::none);
                    s.choose(item.folder);
                }
            };
            bool any = false;
            for (const auto& folder : lib.folders) {
                const auto inside = std::count_if(s.items.begin(), s.items.end(), [&](const auto& i) { return folders::folderOf(lib, packKey(i)) == folder; });
                if (!inside) continue;
                any = true;
                std::string title = folder;
                for (std::size_t at = 0; (at = title.find('/', at)) != std::string::npos; at += 3) title.replace(at, 1, " / ");
                ImGui::SeparatorText(title.c_str());
                for (const auto& item : s.items)
                    if (folders::folderOf(lib, packKey(item)) == folder) pick(item);
            }
            if (any) ImGui::SeparatorText(TR("No folder"));
            for (const auto& item : s.items)
                if (folders::folderOf(lib, packKey(item)).empty()) pick(item);
            ImGui::EndCombo();
        }
        top.place(skin::buttonWidth(TRLC("button", "New")));
        if (skin::button(TRLC("button", "New"))) {
            const auto made = library::newPack("New pack");
            if (made.folder.empty()) s.say(made.error, true);
            else {
                libraryArrived(made, Arrival::made);  // the player's own, from the start
                s.refresh();
                select(Kind::none);
                s.choose(made.folder);
            }
        }
        tip(TR("An empty pack."));
        if (!s.chosen.empty()) {
            top.place(skin::buttonWidth(TRLC("button", "Duplicate")));
            if (skin::button(TRLC("button", "Duplicate"))) {
                s.save();
                s.start(TR_MARK("Copying"), [item = library::Item{s.chosen, s.draft}] { return library::duplicatePack(item); });
            }
            top.place(skin::buttonWidth(TRLC("button", "Export")));
            if (skin::button(TRLC("button", "Export"), {0, 0}, skin::Candy::gold)) {
                s.save();
                std::error_code ignored;
                std::filesystem::create_directories(library::exportsFolder(), ignored);
                const auto target = library::exportsFolder() / std::filesystem::u8path(safeName(s.draft.name) + ".fapspack");
                s.start(TR_MARK("Exporting"), [folder = s.chosen, pack = s.draft, target] {
                    library::Result result;
                    if (exportPack(folder, pack, target, result.error)) {
                        result.folder = folder;
                        result.pack = pack;
                        result.only = true;
                        result.note = TR_SAY("Saved to {file}", {"file", target.u8string()});
                    }
                    return result;
                });
            }
            tip(TR("One file to share, with every animation and sound inside."));
        }
        {
            if (!s.busy() && !s.mainOpen) s.ageMessage(ImGui::GetIO().DeltaTime);  // else the first window does
            const std::string note = s.busy() ? lang::shown(s.jobName) + "..." : lang::shown(s.message);
            if (!note.empty()) {
                // Beside the buttons while some of it fits there, wrapped onto the lines below.
                top.place((std::min)(ImGui::CalcTextSize(note.c_str()).x, 220.f * s.scale));
                ImGui::AlignTextToFramePadding();
                ImGui::PushStyleColor(ImGuiCol_Text, s.busy() ? skin::gold : s.messageBad ? skin::bad : skin::quiet);
                ImGui::TextWrapped("%s", note.c_str());
                ImGui::PopStyleColor();
            }
        }
        unsavedPacks();
        if (!s.mainOpen && !s.playOpen) damagedFiles();
        if (!s.chosen.empty()) {
            // Playing, and adding: one row that wraps where the window is narrow.
            Flow tools;
            const float playWide = (std::max)(skin::buttonWidth(TRLC("button", "Play"), 82.f * s.scale), skin::buttonWidth(TRLC("button", "Pause"), 82.f * s.scale));
            tools.place(playWide);
            if (s.scene.playing) {
                if (skin::playButton(TRLC("button", "Pause"), {playWide, 0})) stage::pause();
            } else if (skin::playButton(TRLC("button", "Play"), {playWide, 0})) s.play();
            tools.place(skin::buttonWidth("|<"));
            if (skin::button("|<")) {
                s.openScene();
                stage::seek(0.);
                lookAtMoment(0.);
            }
            tip(TR("Back to the start"));
            playheadBox(tools);
            if (s.scene.waiting || s.scene.pending) {
                const auto next = (s.scene.button == "Next stage" ? std::string(TRC("button", "Next stage")) : s.scene.button) + "###next";
                tools.place(skin::buttonWidth(next.c_str()));
                ImGui::BeginDisabled(s.scene.pending);
                if (skin::button(next.c_str(), {0, 0}, skin::Candy::gold)) stage::trigger();
                ImGui::EndDisabled();
            }
            addMenu(tools);
            tools.place(skin::buttonWidth(TRLC("button", "Paste")));
            ImGui::BeginDisabled(!clipboard.piece.count || bringing.files.valid());
            if (skin::button(TRLC("button", "Paste"))) pasteCopied();
            ImGui::EndDisabled();
            tip(TR("Puts the blocks copied last at the playhead, for the characters they were for. Blocks of one character go to the character you "
                   "have selected. Copied in another pack, they bring the files they play. Ctrl+V does the same."));
            tools.place(skin::buttonWidth(TRLC("button", "Undo")));
            // A field typed in is a step already, and is let go of as the button is pressed: Undo then takes that back.
            ImGui::BeginDisabled(s.undo.empty() && !step.changed());
            if (skin::button(TRLC("button", "Undo"))) goBack(false);
            ImGui::EndDisabled();
            tools.place(skin::buttonWidth(TRLC("button", "Redo")));
            ImGui::BeginDisabled(s.redo.empty());
            if (skin::button(TRLC("button", "Redo"))) goBack(true);
            ImGui::EndDisabled();
            snapTools(tools);
            tools.place(skin::buttonWidth("?"));
            skin::button("?");
            static const char* const helps[]{
                // Translators: from here on the Studio's mouse and keys, a line or two each. Two spaces stand between what one line has.
                TR_MARK("Wheel: zoom the timeline, about the pointer.  Shift+wheel: along it.  Ctrl+wheel, or the wheel over the names: up and down."),
                TR_MARK("Drag the lanes where they are empty, or anywhere with the middle button: move the view."),
                TR_MARK("The strip over the ruler is the whole scene: drag its box to move the view, and the box's ends to zoom."),
                TR_MARK("Click or drag the ruler: scrub.  Up, Down: the playhead goes to where the next thing begins or ends."),
                TR_MARK("Drag a block to move it, a clip or an expression to another character's lanes too, and its ends to trim it.  Click it for its handles:\n"
                        "its blends along its top, and at its lower right which part of its file plays and how fast."),
                TR_MARK("Shift+click blocks, or drag a box over the empty lanes with Shift held: select several.  Drag one of them and they all move."),
                TR_MARK("Hold Shift while you drag a block, its right end or a stage's end: all that follows goes along."),
                TR_MARK("Left, Right: move the selected blocks a hundredth of a second, or a frame.  With none selected, or after a click on the ruler, they move\n"
                        "the playhead: a tenth of a second, or a frame."),
                TR_MARK("Hold Alt for finer: a tenth of the speed or the step, and nothing snaps.  Right-click while dragging on the timeline: put it back."),
                TR_MARK("Shift is more: ten times the speed in a number, ten steps with Left and Right, the very start and end with Up and Down."),
                TR_MARK("Space: play or pause.  Delete: remove the selection.  Ctrl+Z, Ctrl+Y: undo, redo."),
                TR_MARK("Ctrl+C, Ctrl+X, Ctrl+V: copy, cut, paste at the playhead.  Ctrl+J: duplicate.  Ctrl+K: split at the playhead."),
                TR_MARK("The bar under the lanes shares the room between them and the controls; double-click it for as the lanes need."),
                TR_MARK("Drag the window's edges or its corner to size it.")};
            std::string help;
            for (const auto* line : helps) (help += help.empty() ? "" : "\n") += lang::tr(line);
            tip(help.c_str());

            // The lanes take the room they need, the selection's controls the rest - or the share the bar was dragged to.
            const auto rows = rowsNow(s.draft);
            const float room = ImGui::GetContentRegionAvail().y, bar = 12.f * s.scale;
            static float split = -1.f;   // the lanes' share of the room, once the bar is moved
            static float wanted = 0.f;   // how tall the controls were last frame
            const float lanesNeed = rows.height + 2.f, leastControls = (std::min)(80.f * s.scale, room * .3f);
            float lanes = split > 0.f ? room * split : (std::min)(lanesNeed, (std::max)(room * .45f, room - bar - wanted));
            const float lo = (std::min)((std::min)(lanesNeed, rows.head() + 58.f * s.scale), room * .5f), hi = (std::max)(lo, room - bar - leastControls);
            // While something on them is held the lanes stay as they were when it was pressed. If they then give way to its
            // controls, they move up under it, so what was pressed does not go out of sight.
            static float lanesWere = 0.f;
            if (grabbed.on && lanesWere > 0.f) lanes = lanesWere;
            lanes = std::clamp(lanes, lo, hi);
            if (lanes < lanesWere && selectedRow.frame >= ImGui::GetFrameCount() - 1 && selectedRow.bottom <= selectedRow.scroll + lanesWere + 1.f &&
                selectedRow.bottom > selectedRow.scroll + lanes)
                ImGui::SetNextWindowScroll({-1.f, (std::min)(selectedRow.bottom - lanes, selectedRow.top)});
            lanesWere = lanes;
            dropGone(s.draft);
            if (ImGui::BeginChild("lanes", {0, lanes}, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollWithMouse)) timeline();
            ImGui::EndChild();
            {
                ImGui::InvisibleButton("##split", {ImGui::GetContentRegionAvail().x, bar});
                const bool over = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
                if (over || held) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
                if (held && io.MouseDelta.y != 0.f && room > 1.f) split = std::clamp((lanes + io.MouseDelta.y) / room, .08f, .92f);
                if (over && ImGui::IsMouseDoubleClicked(0)) split = -1.f;
                tip(TR("Drag to share the room between the lanes and the controls. Double-click: as the lanes need."));
                const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                const float middle = (a.y + b.y) * .5f, centre = (a.x + b.x) * .5f;
                auto* draw = ImGui::GetWindowDrawList();
                draw->AddLine({a.x + 8.f * s.scale, middle}, {b.x - 8.f * s.scale, middle}, over || held ? IM_COL32(236, 112, 140, 200) : lineColour, 1.f * s.scale);
                draw->AddRectFilled({centre - 28.f * s.scale, middle - 2.5f * s.scale}, {centre + 28.f * s.scale, middle + 2.5f * s.scale},
                                    ImGui::GetColorU32(over || held ? skin::gold : skin::coral), 3.f * s.scale);
            }
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0.f, 0.f, 0.f, 0.f});
            if (ImGui::BeginChild("controls", {0, 0}, ImGuiChildFlags_NavFlattened)) {
                properties();
                wanted = ImGui::GetCursorPosY() + ImGui::GetStyle().ItemSpacing.y;
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            const auto& keys = ImGui::GetIO();
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !keys.WantTextInput) {
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false) && !keys.NavVisible) s.scene.playing ? stage::pause() : s.play();
                // Not from under what is being dragged: a right-click puts that back.
                const bool busy = grabbed.on || boxing.on || step.open();
                if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && chosen.kind != Kind::none && !busy) removeSelected();
                if (keys.KeyCtrl && !busy && letterPressed(ImGuiKey_Z)) goBack(keys.KeyShift);
                if (keys.KeyCtrl && !busy && letterPressed(ImGuiKey_Y)) goBack(true);
                if (!busy) copyKeys();
                scrubKeys(busy);
            }
            bringIn();
        } else {
            ImGui::TextColored(skin::quiet, TR("Choose a pack to edit above, or make a New one."));
        }
        skin::sizeGrip();
    }
    skin::end();
    // The right button turns the free camera too (menu.cpp, later in this frame). Pressed to put a drag back, it does not,
    // till it is let go: the mouse's movement is taken here first.
    {
        static bool spent = false;
        spent = ml::input::RightButtonDown() && (spent || grabbed.on || boxing.on || step.open());
        float dx = 0.f, dy = 0.f;
        if (spent) ml::input::TakeMouseDelta(dx, dy);
    }
    step.settle();
}

}
